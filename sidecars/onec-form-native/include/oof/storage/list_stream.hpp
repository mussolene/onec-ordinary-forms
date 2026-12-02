#pragma once

#include <charconv>
#include <cmath>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace oof::storage::list_stream {

inline constexpr std::size_t max_list_depth = 256;
inline constexpr std::size_t max_list_values = 1024 * 1024;

struct ListValue {
    enum class AtomKind { raw, string };

    bool is_list = false;
    AtomKind atom_kind = AtomKind::raw;
    std::string atom;
    std::vector<ListValue> items;

    static ListValue raw_atom(std::string value) {
        ListValue node;
        node.atom = std::move(value);
        return node;
    }

    static ListValue string_atom(std::string value) {
        ListValue node;
        node.atom_kind = AtomKind::string;
        node.atom = std::move(value);
        return node;
    }

    static ListValue list(std::vector<ListValue> value) {
        ListValue node;
        node.is_list = true;
        node.items = std::move(value);
        return node;
    }
};

inline std::string quote_string(std::string_view value) {
    std::string out = "\"";
    for (const char ch : value) {
        if (ch == '"') {
            out += "\"\"";
        } else if (ch == '\r') {
            out += R"("\000D)";
        } else if (ch == '\n') {
            out += R"("\000A)";
        } else {
            out += ch;
        }
    }
    out += "\"";
    return out;
}

namespace detail {

inline bool is_raw_atom(const ListValue& value) {
    return !value.is_list && value.atom_kind == ListValue::AtomKind::raw;
}

inline bool starts_base64_payload(const ListValue& value) {
    return is_raw_atom(value) && value.atom.starts_with("#base64:");
}

inline void append_stream(std::string& out, const ListValue& value, bool formatted) {
    if (!value.is_list) {
        if (is_raw_atom(value)) out += value.atom;
        else out += quote_string(value.atom);
        return;
    }

    const bool base64 = !value.items.empty() && starts_base64_payload(value.items.front());
    out += '{';
    for (std::size_t index = 0; index < value.items.size(); ++index) {
        const auto& item = value.items[index];
        if (index != 0) {
            // Перенос между частями Base64 не является разделителем значений.
            const auto& previous = value.items[index - 1];
            if (base64 && is_raw_atom(item) && !item.atom.empty() &&
                is_raw_atom(previous) && !previous.atom.empty()) out += "\r\n\r\n";
            else out += ',';
        }
        if (formatted && !base64 && item.is_list) out += "\r\n";
        append_stream(out, item, formatted);
    }
    if (formatted && !base64 && !value.items.empty() && value.items.back().is_list) out += "\r\n";
    out += '}';
}

inline bool is_ascii_hex_digit(char ch) {
    return (ch >= '0' && ch <= '9') ||
           (ch >= 'a' && ch <= 'f') ||
           (ch >= 'A' && ch <= 'F');
}

inline bool is_canonical_guid(std::string_view value) {
    if (value.size() != 36) {
        return false;
    }
    for (std::size_t index = 0; index < value.size(); ++index) {
        const bool hyphen = index == 8 || index == 13 || index == 18 || index == 23;
        if (hyphen ? value[index] != '-' : !is_ascii_hex_digit(value[index])) {
            return false;
        }
    }
    return true;
}

template <typename Integer>
inline Integer parse_integer(std::string_view atom, std::string_view type_name) {
    Integer parsed{};
    const char* const begin = atom.data();
    const char* const end = begin + atom.size();
    const auto result = std::from_chars(begin, end, parsed, 10);
    if (atom.empty() || result.ec != std::errc{} || result.ptr != end) {
        throw std::runtime_error("ListInStream invalid " + std::string(type_name) + " atom");
    }
    return parsed;
}

struct Token {
    enum class Kind { open, close, comma, raw_atom, string_atom };
    Kind kind;
    std::string value;
    std::size_t offset = 0;
    bool preceded_by_whitespace = false;
};

inline bool is_token_separator(char ch) {
    return ch == '{' || ch == '}' || ch == ',';
}

class ListLexer {
public:
    explicit ListLexer(std::string_view text) : text_(text) {}

    std::optional<Token> next() {
        const auto text = text_;
        auto& index = index_;
        bool preceded_by_whitespace = false;
        while (index < text.size() && std::isspace(static_cast<unsigned char>(text[index]))) {
            preceded_by_whitespace = true;
            ++index;
        }
        if (index == text.size()) {
            return std::nullopt;
        }
        const std::size_t start = index;
        if (text[index] == '{') {
            ++index;
            return Token{Token::Kind::open, {}, start, preceded_by_whitespace};
        }
        if (text[index] == '}') {
            ++index;
            return Token{Token::Kind::close, {}, start, preceded_by_whitespace};
        }
        if (text[index] == ',') {
            ++index;
            return Token{Token::Kind::comma, {}, start, preceded_by_whitespace};
        }
        if (text[index] == '"') {
            ++index;
            std::string value;
            while (index < text.size()) {
                const char current = text[index++];
                if (current == '"') {
                    if (index < text.size() && text[index] == '"') {
                        value += '"';
                        ++index;
                        continue;
                    }
                    if (index < text.size() && text[index] == '\\') {
                        // Platform strings continue with a quoted UTF-16 code unit.
                        const auto read_code_unit = [&]() -> std::uint32_t {
                            if (text.size() - index < 5 || text[index] != '\\') {
                                throw std::runtime_error("ListInStream truncated UTF-16 string escape");
                            }
                            std::uint32_t unit = 0;
                            for (std::size_t digit = 1; digit <= 4; ++digit) {
                                const char ch = text[index + digit];
                                if (!is_ascii_hex_digit(ch)) {
                                    throw std::runtime_error("ListInStream invalid UTF-16 string escape");
                                }
                                unit = (unit << 4) | static_cast<std::uint32_t>(
                                    ch <= '9' ? ch - '0' :
                                    ch <= 'F' ? ch - 'A' + 10 : ch - 'a' + 10);
                            }
                            index += 5;
                            return unit;
                        };
                        std::uint32_t code_point = read_code_unit();
                        if (code_point >= 0xd800 && code_point <= 0xdbff) {
                            if (index == text.size() || text[index] != '"') {
                                throw std::runtime_error("ListInStream missing UTF-16 low surrogate");
                            }
                            ++index;
                            const auto low = read_code_unit();
                            if (low < 0xdc00 || low > 0xdfff) {
                                throw std::runtime_error("ListInStream invalid UTF-16 surrogate pair");
                            }
                            code_point = 0x10000 + ((code_point - 0xd800) << 10) + (low - 0xdc00);
                        } else if (code_point >= 0xdc00 && code_point <= 0xdfff) {
                            throw std::runtime_error("ListInStream unpaired UTF-16 low surrogate");
                        }
                        if (code_point < 0x80) {
                            value += static_cast<char>(code_point);
                        } else if (code_point < 0x800) {
                            value += static_cast<char>(0xc0 | (code_point >> 6));
                            value += static_cast<char>(0x80 | (code_point & 0x3f));
                        } else if (code_point < 0x10000) {
                            value += static_cast<char>(0xe0 | (code_point >> 12));
                            value += static_cast<char>(0x80 | ((code_point >> 6) & 0x3f));
                            value += static_cast<char>(0x80 | (code_point & 0x3f));
                        } else {
                            value += static_cast<char>(0xf0 | (code_point >> 18));
                            value += static_cast<char>(0x80 | ((code_point >> 12) & 0x3f));
                            value += static_cast<char>(0x80 | ((code_point >> 6) & 0x3f));
                            value += static_cast<char>(0x80 | (code_point & 0x3f));
                        }
                        continue;
                    }
                    if (index < text.size()) {
                        const unsigned char next = static_cast<unsigned char>(text[index]);
                        if (!std::isspace(next) && !is_token_separator(text[index])) {
                            throw std::runtime_error(
                                "ListInStream invalid character after quoted string at offset " +
                                std::to_string(index));
                        }
                    }
                    return Token{Token::Kind::string_atom, std::move(value), start, preceded_by_whitespace};
                }
                if (current == '\r' && index < text.size() && text[index] == '\n') {
                    continue;
                }
                value += current;
            }
            throw std::runtime_error("ListInStream unterminated string at offset " + std::to_string(start));
        }
        while (index < text.size()) {
            const unsigned char current = static_cast<unsigned char>(text[index]);
            if (std::isspace(current) || is_token_separator(text[index])) {
                break;
            }
            if (text[index] == '"') {
                throw std::runtime_error(
                    "ListInStream unexpected quote in raw atom at offset " + std::to_string(index));
            }
            ++index;
        }
        return Token{
            Token::Kind::raw_atom,
            std::string(text.substr(start, index - start)),
            start,
            preceded_by_whitespace,
        };
    }

private:
    std::string_view text_;
    std::size_t index_ = 0;
};

class ListParser {
public:
    explicit ListParser(std::string_view text) : lexer_(text), token_(lexer_.next()) {}

    ListValue parse_document() {
        ListValue value = parse_value(0);
        if (token_) {
            throw std::runtime_error("ListInStream trailing token at offset " + std::to_string(token_->offset));
        }
        return value;
    }

private:
    void count_value() {
        if (values_ >= max_list_values) {
            throw std::runtime_error("ListInStream resource limit: value count exceeds " + std::to_string(max_list_values));
        }
        ++values_;
    }

    ListValue parse_value(std::size_t depth) {
        if (!token_) {
            throw std::runtime_error("ListInStream unexpected end of input");
        }
        const auto kind = token_->kind;
        if (kind == Token::Kind::open) {
            if (depth >= max_list_depth) {
                throw std::runtime_error("ListInStream resource limit: list nesting exceeds 256 levels");
            }
            count_value();
            token_ = lexer_.next();
            return parse_list(depth + 1);
        }
        if (kind == Token::Kind::raw_atom || kind == Token::Kind::string_atom) {
            count_value();
            auto value = std::move(token_->value);
            token_ = lexer_.next();
            return kind == Token::Kind::raw_atom ?
                ListValue::raw_atom(std::move(value)) : ListValue::string_atom(std::move(value));
        }
        throw std::runtime_error("ListInStream unexpected token at offset " + std::to_string(token_->offset));
    }

    ListValue parse_list(std::size_t depth) {
        std::vector<ListValue> items;
        bool expecting_value = true;
        bool saw_separator = false;
        while (token_) {
            const auto& token = *token_;
            if (token.kind == Token::Kind::close) {
                if (expecting_value && saw_separator) {
                    count_value();
                    items.push_back(ListValue::raw_atom(""));
                }
                token_ = lexer_.next();
                return ListValue::list(std::move(items));
            }
            if (token.kind == Token::Kind::comma) {
                if (expecting_value) {
                    count_value();
                    items.push_back(ListValue::raw_atom(""));
                }
                token_ = lexer_.next();
                expecting_value = true;
                saw_separator = true;
                continue;
            }
            if (!expecting_value) {
                const bool is_base64_chunk =
                    !items.empty() &&
                    starts_base64_payload(items.front()) &&
                    is_raw_atom(items.back()) &&
                    token.kind == Token::Kind::raw_atom &&
                    token.preceded_by_whitespace;
                if (!is_base64_chunk) {
                    throw std::runtime_error(
                        "ListInStream missing comma before value at offset " + std::to_string(token.offset));
                }
            }
            items.push_back(parse_value(depth));
            expecting_value = false;
            saw_separator = false;
        }
        throw std::runtime_error("ListInStream missing closing list delimiter");
    }

    ListLexer lexer_;
    std::optional<Token> token_;
    std::size_t values_ = 0;
};

}  // namespace detail

inline std::string dump_compact(const ListValue& value) {
    std::string out;
    detail::append_stream(out, value, false);
    return out;
}

inline std::string dump_listout(const ListValue& value) {
    std::string out;
    detail::append_stream(out, value, true);
    return out;
}

class ListOutStream {
public:
    void begin_list() {
        stack_.push_back(ListValue::list({}));
    }

    void end_list() {
        if (stack_.empty()) {
            throw std::runtime_error("ListOutStream end_list without begin_list");
        }
        ListValue value = std::move(stack_.back());
        stack_.pop_back();
        append(std::move(value));
    }

    void write_uint32(std::uint32_t value) {
        append(ListValue::raw_atom(std::to_string(value)));
    }

    void write_int64(std::int64_t value) {
        append(ListValue::raw_atom(std::to_string(value)));
    }

    void write_double(double value) {
        if (!std::isfinite(value)) {
            throw std::runtime_error("ListOutStream cannot write non-finite double");
        }
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::setprecision(17) << value;
        append(ListValue::raw_atom(out.str()));
    }

    void write_bool(bool value) {
        append(ListValue::raw_atom(value ? "1" : "0"));
    }

    void write_guid(std::string value) {
        if (!detail::is_canonical_guid(value)) {
            throw std::runtime_error("ListOutStream expected canonical guid");
        }
        append(ListValue::raw_atom(std::move(value)));
    }

    void write_raw_atom(std::string value) {
        append(ListValue::raw_atom(std::move(value)));
    }

    void write_string(std::string value) {
        append(ListValue::string_atom(std::move(value)));
    }

    const ListValue& root() const {
        if (!root_ready_ || !stack_.empty()) {
            throw std::runtime_error("ListOutStream root requested before stream is closed");
        }
        return root_;
    }

    std::string text() const {
        return dump_compact(root());
    }

private:
    void append(ListValue value) {
        if (!stack_.empty()) {
            stack_.back().items.push_back(std::move(value));
            return;
        }
        if (root_ready_) {
            throw std::runtime_error("ListOutStream cannot write multiple root values");
        }
        root_ = std::move(value);
        root_ready_ = true;
    }

    ListValue root_;
    bool root_ready_ = false;
    std::vector<ListValue> stack_;
};

inline ListValue parse(std::string_view text) {
    return detail::ListParser(text).parse_document();
}

inline void normalize_guid_atoms(ListValue& value) {
    if (value.is_list) {
        for (auto& item : value.items) normalize_guid_atoms(item);
    } else if (detail::is_raw_atom(value) && detail::is_canonical_guid(value.atom)) {
        for (auto& ch : value.atom)
            if (ch >= 'A' && ch <= 'F') ch = static_cast<char>(ch - 'A' + 'a');
    }
}

class ListInStream {
public:
    explicit ListInStream(ListValue root) : root_(std::move(root)) {}
    explicit ListInStream(std::string_view text) : root_(parse(text)) {}

    void begin_list() {
        const ListValue& value = take_value();
        if (!value.is_list) {
            throw std::runtime_error("ListInStream expected list");
        }
        stack_.push_back(Frame{&value, 0});
    }

    void end_list() {
        if (stack_.empty()) {
            throw std::runtime_error("ListInStream end_list without begin_list");
        }
        const Frame& frame = stack_.back();
        if (frame.index != frame.value->items.size()) {
            throw std::runtime_error("ListInStream list has unread items");
        }
        stack_.pop_back();
    }

    bool has_next() const {
        if (stack_.empty()) {
            return !root_consumed_;
        }
        const Frame& frame = stack_.back();
        return frame.index < frame.value->items.size();
    }

    [[nodiscard]] const ListValue& peek_value() const {
        if (stack_.empty()) {
            if (root_consumed_) throw std::runtime_error("ListInStream root already consumed");
            return root_;
        }
        const Frame& frame = stack_.back();
        if (frame.index >= frame.value->items.size())
            throw std::runtime_error("ListInStream unexpected end of list");
        return frame.value->items[frame.index];
    }

    std::uint32_t read_uint32() {
        const ListValue& value = take_raw_atom("uint32");
        return detail::parse_integer<std::uint32_t>(value.atom, "uint32");
    }

    std::int64_t read_int64() {
        const ListValue& value = take_raw_atom("int64");
        return detail::parse_integer<std::int64_t>(value.atom, "int64");
    }

    double read_double() {
        const ListValue& value = take_raw_atom("double");
        double parsed = 0.0;
        const char* const begin = value.atom.data();
        const char* const end = begin + value.atom.size();
        const auto result = std::from_chars(begin, end, parsed, std::chars_format::general);
        if (value.atom.empty() || result.ec != std::errc{} || result.ptr != end || !std::isfinite(parsed)) {
            throw std::runtime_error("ListInStream invalid double atom");
        }
        return parsed;
    }

    bool read_bool() {
        const std::uint32_t value = read_uint32();
        if (value > 1) {
            throw std::runtime_error("ListInStream expected bool atom");
        }
        return value != 0;
    }

    std::string read_guid() {
        const ListValue& value = take_raw_atom("guid");
        if (!detail::is_canonical_guid(value.atom)) {
            throw std::runtime_error("ListInStream invalid guid atom");
        }
        return value.atom;
    }

    std::string read_raw_atom() {
        return take_raw_atom("raw").atom;
    }

    std::string read_string() {
        const ListValue& value = take_value();
        if (value.is_list || value.atom_kind != ListValue::AtomKind::string) {
            throw std::runtime_error("ListInStream expected string atom");
        }
        return value.atom;
    }

private:
    struct Frame {
        const ListValue* value;
        std::size_t index;
    };

    const ListValue& take_raw_atom(std::string_view type_name) {
        const ListValue& value = take_value();
        if (value.is_list || value.atom_kind != ListValue::AtomKind::raw) {
            throw std::runtime_error("ListInStream expected " + std::string(type_name) + " atom");
        }
        return value;
    }

    const ListValue& take_value() {
        const ListValue& value = peek_value();
        if (stack_.empty()) {
            root_consumed_ = true;
        } else {
            ++stack_.back().index;
        }
        return value;
    }

    ListValue root_;
    bool root_consumed_ = false;
    std::vector<Frame> stack_;
};

}  // namespace oof::storage::list_stream

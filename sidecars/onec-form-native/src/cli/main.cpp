#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <libxml/parser.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "oof/diagnostic.hpp"
#include "oof/form_bin.hpp"
#include "oof/model/metamodel.hpp"
#include "oof/source/form_xml.hpp"
#include "oof/source/metadata_xml.hpp"

namespace {

namespace fs = std::filesystem;

constexpr std::string_view version = OOF_VERSION;
constexpr std::uintmax_t max_input_bytes = 64U * 1024U * 1024U;

fs::path utf8_path(std::string_view text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string path_text(const fs::path& path) {
    const auto text = path.generic_u8string();
    return {text.begin(), text.end()};
}

void print_usage(std::ostream& output) {
    output
        << "Usage: oof dump <Form.bin> <Form.xml> [--draft] [--json] [--type-schema <types.xsd>] [--metadata <configuration-root>]\n"
        << "       oof build <Form.xml> <Form.bin> [--draft] [--json] [--type-schema <types.xsd>] [--metadata <configuration-root>] (requires <XML-stem>/Module.bsl)\n"
        << "       oof dump <platform-tree> <new-source-tree> [--draft] [--json] [--type-schema <types.xsd>] [--metadata <configuration-root>]\n"
        << "       oof build <source-tree> <new-platform-tree> [--draft] [--json] [--type-schema <types.xsd>] [--metadata <configuration-root>]\n"
        << "       oof --coverage [--json]\n"
        << "       oof --version\n";
}

bool requests_json(std::span<const std::string_view> argv) {
    return std::ranges::find(argv, "--json") != argv.end();
}

std::vector<std::string_view> positional_arguments(std::span<const std::string_view> argv, bool& draft) {
    std::vector<std::string_view> result;
    for (std::size_t index = 0; index < argv.size(); ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--metadata" || argument == "--type-schema") {
            if (++index >= argv.size() || argv[index].starts_with("--"))
                throw std::invalid_argument(std::string(argument) + " requires an input path");
        } else if (argument == "--draft") {
            if (draft) throw std::invalid_argument("Specify --draft at most once");
            draft = true;
        } else if (argument != "--json") {
            result.push_back(argument);
        }
    }
    return result;
}

void print_json_string(std::ostream& output, std::string_view value) {
    output << '"';
    constexpr char hex[] = "0123456789ABCDEF";
    const auto byte_at = [&value](std::size_t index) {
        return static_cast<unsigned char>(value[index]);
    };
    const auto continuation = [&value, &byte_at](std::size_t index) {
        return index < value.size() && (byte_at(index) & 0xc0U) == 0x80U;
    };
    for (std::size_t index = 0; index < value.size(); ++index) {
        const unsigned char byte = byte_at(index);
        if (byte >= 0x80U) {
            std::size_t length = 0;
            if (byte >= 0xc2U && byte <= 0xdfU && continuation(index + 1)) {
                length = 2;
            } else if (byte >= 0xe0U && byte <= 0xefU && continuation(index + 1) &&
                       continuation(index + 2) && (byte != 0xe0U || byte_at(index + 1) >= 0xa0U) &&
                       (byte != 0xedU || byte_at(index + 1) <= 0x9fU)) {
                length = 3;
            } else if (byte >= 0xf0U && byte <= 0xf4U && continuation(index + 1) &&
                       continuation(index + 2) && continuation(index + 3) &&
                       (byte != 0xf0U || byte_at(index + 1) >= 0x90U) &&
                       (byte != 0xf4U || byte_at(index + 1) <= 0x8fU)) {
                length = 4;
            }
            if (length != 0) {
                output.write(value.data() + index, static_cast<std::streamsize>(length));
                index += length - 1;
            } else {
                // Preserve invalid filesystem and argv bytes as visibly escaped text.
                output << "\\\\x" << hex[byte >> 4] << hex[byte & 0x0fU];
            }
            continue;
        }
        switch (byte) {
            case '"': output << "\\\""; break;
            case '\\': output << "\\\\"; break;
            case '\b': output << "\\b"; break;
            case '\f': output << "\\f"; break;
            case '\n': output << "\\n"; break;
            case '\r': output << "\\r"; break;
            case '\t': output << "\\t"; break;
            default:
                if (byte < 0x20) {
                    constexpr char json_hex[] = "0123456789abcdef";
                    output << "\\u00" << json_hex[byte >> 4] << json_hex[byte & 0x0f];
                } else {
                    output << static_cast<char>(byte);
                }
        }
    }
    output << '"';
}

void print_json_diagnostics(const oof::Diagnostics& diagnostics) {
    for (std::size_t index = 0; index < diagnostics.size(); ++index) {
        if (index != 0) {
            std::cout << ',';
        }
        const auto& item = diagnostics[index];
        std::cout << "{\"code\":";
        print_json_string(std::cout, item.code);
        std::cout << ",\"severity\":";
        print_json_string(std::cout, oof::to_string(item.severity));
        std::cout << ",\"objectId\":";
        print_json_string(std::cout, item.object_id);
        std::cout << ",\"path\":";
        print_json_string(std::cout, item.path);
        std::cout << ",\"property\":";
        print_json_string(std::cout, item.property);
        std::cout << ",\"expected\":";
        print_json_string(std::cout, item.expected);
        std::cout << ",\"actual\":";
        print_json_string(std::cout, item.actual);
        std::cout << ",\"message\":";
        print_json_string(std::cout, item.message);
        std::cout << '}';
    }
}

void print_diagnostics(const oof::Diagnostics& diagnostics, bool json) {
    if (!json) {
        for (const auto& item : diagnostics) {
            std::cerr << item.code << ": " << item.message;
            if (!item.path.empty()) {
                std::cerr << " [" << item.path << ']';
            }
            std::cerr << '\n';
        }
        return;
    }
    std::cout << "{\"ok\":false,\"diagnostics\":[";
    print_json_diagnostics(diagnostics);
    std::cout << "]}\n";
}

void print_conversion_result(
    std::string_view command,
    const std::filesystem::path& output,
    const oof::Diagnostics& diagnostics,
    bool json,
    std::optional<std::size_t> converted_forms = std::nullopt, std::size_t failed_forms = 0) {
    if (!json) {
        if (converted_forms) {
            std::cout << "Converted ordinary forms: " << *converted_forms;
            if (failed_forms) std::cout << ", failed: " << failed_forms;
            if (!output.empty()) std::cout << " [" << path_text(output) << ']';
            else std::cout << " (output tree not published)";
            std::cout << '\n';
        }
        for (const auto& item : diagnostics) {
            std::cerr << oof::to_string(item.severity) << ' ' << item.code << ": " << item.message;
            if (!item.path.empty()) std::cerr << " [" << item.path << ']';
            std::cerr << '\n';
        }
        return;
    }
    std::cout << "{\"ok\":" << (failed_forms ? "false" : "true") << ",\"command\":";
    print_json_string(std::cout, command);
    if (!output.empty()) {
        std::cout << ",\"output\":";
        print_json_string(std::cout, path_text(output));
    }
    if (converted_forms) std::cout << ",\"convertedForms\":" << *converted_forms;
    if (failed_forms) std::cout << ",\"failedForms\":" << failed_forms;
    std::cout << ",\"diagnostics\":[";
    print_json_diagnostics(diagnostics);
    std::cout << "]}\n";
}

void print_coverage(bool json) {
    const auto& coverage = oof::model::metamodel::metamodel_coverage();
    if (!json) {
        std::cout << "Descriptor coverage for target platform " << coverage.target_platform_version
                  << ": " << coverage.target_control_count << '/' << coverage.control_count
                  << " controls (ActiveXControl excluded; " << coverage.excluded_control_property_occurrences
                  << " property occurrences excluded). Remaining classifications: "
                  << coverage.unclassified_properties << " properties, "
                  << coverage.unclassified_events << " events, "
                  << coverage.unknown_defaults << " unknown defaults, "
                  << coverage.missing_storage_codecs << " missing storage codecs, "
                  << coverage.unknown_value_kinds << " unknown value kinds, "
                  << coverage.unclassified_value_codecs << " unclassified value codecs.\n";
        return;
    }
    std::cout << "{\"ok\":true,\"targetPlatformVersion\":";
    print_json_string(std::cout, coverage.target_platform_version);
    std::cout << ",\"catalogControlCount\":" << coverage.control_count
              << ",\"targetControlCount\":" << coverage.target_control_count
              << ",\"excludedControls\":[\"ActiveXControl\"]"
              << ",\"catalogControlPropertyOccurrences\":" << coverage.control_property_occurrences
              << ",\"excludedControlPropertyOccurrences\":" << coverage.excluded_control_property_occurrences
              << ",\"descriptorCoverageComplete\":" << (coverage.release_ready ? "true" : "false")
              << ",\"remaining\":{\"properties\":" << coverage.unclassified_properties
              << ",\"events\":" << coverage.unclassified_events
              << ",\"unknownDefaults\":" << coverage.unknown_defaults
              << ",\"missingStorageCodecs\":" << coverage.missing_storage_codecs
              << ",\"unknownValueKinds\":" << coverage.unknown_value_kinds
              << ",\"unclassifiedValueCodecs\":" << coverage.unclassified_value_codecs
              << "}}\n";
}

oof::Diagnostics cli_failure(
    std::string code,
    std::string path,
    std::string expected,
    std::string actual,
    std::string message) {
    return {oof::Diagnostic{
        std::move(code),
        oof::DiagnosticSeverity::error,
        {},
        std::move(path),
        {},
        std::move(expected),
        std::move(actual),
        std::move(message),
    }};
}

std::vector<std::uint8_t> read_bytes(
    const std::filesystem::path& path, std::uintmax_t limit = max_input_bytes) {
    if (!std::filesystem::is_regular_file(path)) {
        throw std::runtime_error("input must be a regular file: " + path_text(path));
    }
    const auto size = std::filesystem::file_size(path);
    if (size > limit) {
        throw std::runtime_error("input exceeds the 64 MiB file or remaining picture package limit: " + path_text(path));
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot open input file: " + path_text(path));
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size != 0) file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!file || file.peek() != std::char_traits<char>::eof() || file.bad()) {
        throw std::runtime_error("input changed or could not be read completely: " + path_text(path));
    }
    return bytes;
}

std::string read_text(const std::filesystem::path& path) {
    const auto bytes = read_bytes(path);
    const bool has_bom = bytes.size() >= 3 && bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf;
    return std::string(bytes.begin() + (has_bom ? 3 : 0), bytes.end());
}

void check_output_file(const std::filesystem::path& path) {
    const auto status = std::filesystem::symlink_status(path);
    if (std::filesystem::is_symlink(status) ||
        (std::filesystem::exists(status) && !std::filesystem::is_regular_file(status))) {
        throw std::runtime_error("output must be a regular file, not a symbolic link: " + path_text(path));
    }
    if (std::filesystem::is_regular_file(status)) {
        const auto permissions = status.permissions();
        constexpr auto writable = std::filesystem::perms::owner_write |
            std::filesystem::perms::group_write | std::filesystem::perms::others_write;
        if ((permissions & writable) == std::filesystem::perms::none) {
            throw std::runtime_error("output file is read-only: " + path_text(path));
        }
    }
    if (std::filesystem::is_regular_file(status) && std::filesystem::hard_link_count(path) != 1) {
        throw std::runtime_error("output cannot replace a file with multiple hard links: " + path_text(path));
    }
}

std::filesystem::path module_path_for(const std::filesystem::path& xml_path) {
    auto root = xml_path;
    root.replace_extension();
    return root / "Module.bsl";
}

std::filesystem::path package_root_for(const std::filesystem::path& xml_path) {
    auto root = xml_path;
    root.replace_extension();
    if (std::filesystem::is_symlink(std::filesystem::symlink_status(root))) {
        throw std::runtime_error("source package directory cannot be a symbolic link: " + path_text(root));
    }
    return root;
}

bool path_is_within(const std::filesystem::path& root, const std::filesystem::path& path) {
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && *relative.begin() != ".." && !relative.is_absolute();
}

void reject_input_output_overlap(const std::filesystem::path& input, const std::filesystem::path& output) {
    const auto canonical_input = std::filesystem::canonical(input);
    const auto canonical_output = std::filesystem::weakly_canonical(output);
    if (canonical_input == canonical_output ||
        (std::filesystem::exists(output) && std::filesystem::equivalent(input, output))) {
        throw std::runtime_error("output cannot overwrite an input file: " + path_text(output));
    }
}

struct PendingWrite {
    PendingWrite(std::filesystem::path target, const std::vector<std::uint8_t>* contents)
        : output(std::move(target)), bytes(contents) {}

    std::filesystem::path output;
    const std::vector<std::uint8_t>* bytes{};
    std::filesystem::path staged;
    std::filesystem::path backup;
    bool backed_up{};
    bool installed{};
};

std::filesystem::perms default_output_permissions() {
#ifdef _WIN32
    return std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;
#else
    const auto mask = ::umask(0);
    ::umask(mask);
    return static_cast<std::filesystem::perms>(0666 & ~mask);
#endif
}

std::filesystem::path write_staged_file(
    const std::filesystem::path& output, const std::vector<std::uint8_t>& bytes,
    std::string_view role = "stage") {
    const auto parent = output.parent_path().empty() ? std::filesystem::path(".") : output.parent_path();
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    static std::atomic<std::uint64_t> sequence{};
    std::filesystem::path staged;
    int descriptor = -1;
#ifdef _WIN32
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        const auto id = sequence.fetch_add(1, std::memory_order_relaxed);
        staged = parent / (".oof-" + std::string(role) + "-" + std::to_string(stamp) + "-" + std::to_string(id));
        descriptor = ::_wopen(staged.c_str(), _O_CREAT | _O_EXCL | _O_BINARY | _O_WRONLY, _S_IREAD | _S_IWRITE);
        if (descriptor >= 0) break;
        if (errno != EEXIST) throw std::runtime_error("cannot create staged output file: " + path_text(staged) + ": " + std::strerror(errno));
    }
#else
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        const auto id = sequence.fetch_add(1, std::memory_order_relaxed);
        std::string pattern = (parent / (".oof-" + std::string(role) + "-" + std::to_string(stamp) + "-" + std::to_string(id) + "-XXXXXX")).string();
        descriptor = ::mkstemp(pattern.data());
        if (descriptor >= 0) {
            staged = pattern;
            break;
        }
        if (errno != EEXIST) throw std::runtime_error("cannot create staged output file: " + pattern + ": " + std::strerror(errno));
    }
#endif
    if (descriptor < 0) throw std::runtime_error("cannot allocate exclusive staged output beside: " + path_text(output));

    try {
        std::size_t offset = 0;
        while (offset < bytes.size()) {
#ifdef _WIN32
            const auto chunk = static_cast<unsigned>(std::min<std::size_t>(bytes.size() - offset, 1024U * 1024U));
            const int written = ::_write(descriptor, bytes.data() + offset, chunk);
#else
            const auto written = ::write(descriptor, bytes.data() + offset, bytes.size() - offset);
#endif
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) throw std::runtime_error("cannot write staged output file: " + path_text(staged) + ": " + std::strerror(errno));
            offset += static_cast<std::size_t>(written);
        }
#ifdef _WIN32
        if (::_close(descriptor) != 0) {
#else
        if (::close(descriptor) != 0) {
#endif
            descriptor = -1;
            throw std::runtime_error("cannot close staged output file: " + path_text(staged) + ": " + std::strerror(errno));
        }
        descriptor = -1;
    } catch (...) {
        if (descriptor >= 0) {
#ifdef _WIN32
            ::_close(descriptor);
#else
            ::close(descriptor);
#endif
        }
        std::error_code ignored;
        std::filesystem::remove(staged, ignored);
        throw;
    }
    return staged;
}

void write_file_set(std::vector<PendingWrite> writes) {
    std::set<std::filesystem::path> outputs;
    for (auto& write : writes) {
        check_output_file(write.output);
        const auto normalized = std::filesystem::weakly_canonical(write.output);
        if (!outputs.insert(normalized).second) {
            throw std::runtime_error("multiple package outputs resolve to the same file: " + path_text(write.output));
        }
    }
    const auto cleanup = [&writes](bool preserve_backups = false) {
        std::string failure;
        for (auto& write : writes) {
            std::error_code error;
            if (!write.staged.empty()) {
                std::filesystem::remove(write.staged, error);
                if (error && failure.empty()) failure = "cannot remove staged file " + path_text(write.staged) + ": " + error.message();
            }
            if (!preserve_backups && !write.backup.empty()) {
                error.clear();
                std::filesystem::remove(write.backup, error);
                if (error && failure.empty()) failure = "cannot remove backup file " + path_text(write.backup) + ": " + error.message();
            }
        }
        return failure;
    };
    try {
        for (auto& write : writes) {
            const auto parent = write.output.parent_path();
            if (!parent.empty()) std::filesystem::create_directories(parent);
            write.staged = write_staged_file(write.output, *write.bytes);
        }
        for (auto& write : writes) {
            const auto status = std::filesystem::symlink_status(write.output);
            const bool output_existed = std::filesystem::exists(status);
            const auto output_permissions = output_existed ? status.permissions() : default_output_permissions();
            if (output_existed) {
                write.backup = write_staged_file(write.output, {}, "backup");
                std::filesystem::rename(write.output, write.backup);
                write.backed_up = true;
            }
            std::filesystem::rename(write.staged, write.output);
            write.staged.clear();
            write.installed = true;
            std::filesystem::permissions(write.output, output_permissions, std::filesystem::perm_options::replace);
        }
    } catch (...) {
        const auto failure = std::current_exception();
        std::string rollback_failure;
        for (auto it = writes.rbegin(); it != writes.rend(); ++it) {
            std::error_code error;
            if (it->installed) {
                std::filesystem::remove(it->output, error);
                if (error && rollback_failure.empty()) rollback_failure = "cannot remove partially installed output: " + error.message();
            }
            if (it->backed_up) {
                error.clear();
                std::filesystem::rename(it->backup, it->output, error);
                if (!error) it->backup.clear();
                else if (rollback_failure.empty()) rollback_failure = "cannot restore previous output: " + error.message();
            }
        }
        const auto cleanup_failure = cleanup(!rollback_failure.empty());
        if (!cleanup_failure.empty() && rollback_failure.empty()) {
            throw std::runtime_error("output transaction failed and temporary cleanup was incomplete: " + cleanup_failure);
        }
        if (!rollback_failure.empty()) {
            if (!cleanup_failure.empty()) rollback_failure += "; " + cleanup_failure;
            throw std::runtime_error("output installation failed and rollback was incomplete: " + rollback_failure);
        }
        std::rethrow_exception(failure);
    }
    const auto cleanup_failure = cleanup();
    if (!cleanup_failure.empty()) {
        throw std::runtime_error("outputs were installed, but temporary cleanup failed: " + cleanup_failure);
    }
}

std::filesystem::path checked_sidecar_path(
    const std::filesystem::path& package_root,
    std::string_view relative_path,
    bool must_exist) {
    const auto root = std::filesystem::canonical(package_root);
    const auto candidate = root / utf8_path(relative_path);
    if (must_exist) {
        const auto resolved = std::filesystem::canonical(candidate);
        if (!path_is_within(root, resolved) || !std::filesystem::is_regular_file(resolved) ||
            std::filesystem::hard_link_count(resolved) != 1) {
            throw std::runtime_error("sidecar path escapes the source package or is not a file: " + std::string(relative_path));
        }
        return resolved;
    }
    const auto proposed_parent = std::filesystem::weakly_canonical(candidate.parent_path());
    const auto proposed = std::filesystem::weakly_canonical(candidate);
    if (!path_is_within(root, proposed_parent) || !path_is_within(root, proposed)) {
        throw std::runtime_error("sidecar output path escapes the source package: " + std::string(relative_path));
    }
    if (std::filesystem::is_symlink(std::filesystem::symlink_status(candidate))) {
        throw std::runtime_error("sidecar output cannot replace a symbolic link: " + std::string(relative_path));
    }
    std::filesystem::create_directories(candidate.parent_path());
    const auto parent = std::filesystem::canonical(candidate.parent_path());
    const auto resolved = std::filesystem::weakly_canonical(candidate);
    if (!path_is_within(root, parent) || !path_is_within(root, resolved)) {
        throw std::runtime_error("sidecar output path escapes the source package: " + std::string(relative_path));
    }
    return resolved;
}

void load_picture_assets(oof::model::OrdinaryFormDocument& document, const std::filesystem::path& xml_path,
                         const std::filesystem::path& output, std::vector<fs::path>& source_files) {
    if (document.assets().empty()) return;
    const auto root = package_root_for(xml_path);
    if (!std::filesystem::is_directory(root)) {
        throw std::runtime_error("picture source package directory is missing: " + path_text(root));
    }
    std::uintmax_t remaining = max_input_bytes;
    for (const auto& asset : document.assets()) {
        const auto asset_path = checked_sidecar_path(root, asset.relative_path, true);
        reject_input_output_overlap(asset_path, output);
        auto bytes = read_bytes(asset_path, remaining);
        remaining -= bytes.size();
        document.set_asset_bytes(asset.id, std::move(bytes));
        source_files.push_back(asset_path);
    }
}

std::vector<PendingWrite> picture_asset_writes(
    const oof::model::OrdinaryFormDocument& document, const std::filesystem::path& xml_path) {
    std::vector<PendingWrite> writes;
    if (document.assets().empty()) return writes;
    const auto root = package_root_for(xml_path);
    for (const auto& asset : document.assets()) {
        if (asset.bytes.empty()) throw std::runtime_error("decoded picture asset has no bytes: " + asset.relative_path);
        writes.push_back({checked_sidecar_path(root, asset.relative_path, false), &asset.bytes});
    }
    return writes;
}

bool is_form_location(const fs::path& relative) {
    const auto extension = relative.parent_path();
    const auto form = extension.parent_path();
    const auto collection = form.parent_path().filename();
    return extension.filename() == "Ext" && (collection == "Forms" || collection == "CommonForms");
}

std::optional<fs::path> configuration_root_for(const fs::path& input) {
    const auto path = fs::absolute(input).lexically_normal();
    std::error_code error;
    auto root = path;
    if (!fs::is_directory(path, error)) {
        if ((path.filename() != "Form.bin" && path.filename() != "Form.xml") || !is_form_location(path))
            return std::nullopt;
        const auto form = path.parent_path().parent_path();
        const auto collection = form.parent_path();
        root = collection.parent_path();
        auto descriptor = form;
        if (collection.filename() == "Forms") {
            descriptor = root;
            root = root.parent_path().parent_path();
        }
        descriptor += ".xml";
        if (!fs::is_regular_file(fs::symlink_status(descriptor, error))) return std::nullopt;
    }
    if (!root.empty() && fs::exists(fs::symlink_status(root / "Configuration.xml", error))) return root;
    return std::nullopt;
}

std::shared_ptr<const oof::MetadataContext> load_metadata_context(std::span<const std::string_view> argv,
    const fs::path& input, const fs::path& output) {
    std::optional<std::filesystem::path> root;
    for (std::size_t index = 0; index < argv.size(); ++index) {
        if (argv[index] != "--metadata") continue;
        if (root || index + 1 >= argv.size()) throw std::invalid_argument("Specify --metadata once with a directory");
        root = utf8_path(argv[++index]);
    }
    if (!root) root = configuration_root_for(input);
    if (!root) return {};
    if (std::filesystem::is_symlink(std::filesystem::symlink_status(*root)) ||
        !std::filesystem::is_directory(*root))
        throw std::invalid_argument("Metadata root must be a directory, without a symbolic link");
    const auto canonical_root = std::filesystem::canonical(*root);
    std::vector<std::filesystem::path> files;
    const auto collect = [&](const std::filesystem::path& path) {
        const auto status = std::filesystem::symlink_status(path);
        if (std::filesystem::is_symlink(status))
            throw std::invalid_argument("Symbolic links are forbidden in metadata input");
        if (std::filesystem::is_regular_file(status) && path.extension() == ".xml") {
            if (files.size() >= oof::source::metadata_xml_max_documents) throw std::invalid_argument("Metadata document count exceeds limit");
            files.push_back(path);
        }
    };
    collect(canonical_root / "Configuration.xml");
    for (const auto& entry : std::filesystem::directory_iterator(canonical_root)) {
        const auto status = entry.symlink_status();
        if (std::filesystem::is_symlink(status))
            throw std::invalid_argument("Symbolic links are forbidden in metadata input");
        if (!std::filesystem::is_directory(status)) continue;
        const auto name = entry.path().filename();
        if (name == "Ext" || name == "Forms" || name == "Templates") continue;
        for (const auto& child : std::filesystem::directory_iterator(entry.path())) collect(child.path());
    }
    std::sort(files.begin(), files.end());
    std::vector<std::string> documents;
    std::uintmax_t remaining = oof::source::metadata_xml_max_total_bytes;
    for (const auto& file : files) {
        reject_input_output_overlap(file, output);
        const auto bytes = read_bytes(file, std::min<std::uintmax_t>(remaining, oof::source::metadata_xml_max_document_bytes));
        remaining -= bytes.size();
        documents.emplace_back(bytes.begin(), bytes.end());
    }
    auto parsed = oof::source::parse_metadata_context(documents);
    if (!parsed) {
        // The caller prints structured diagnostics without retaining source XML.
        throw std::invalid_argument(parsed.diagnostics().empty() ? "Invalid metadata context" :
            parsed.diagnostics().front().message);
    }
    return std::make_shared<const oof::MetadataContext>(parsed.take_value());
}

struct TypeSchemaInput {
    oof::source::ConfigurationTypeSchema schema;
    std::filesystem::path source;
};

std::optional<TypeSchemaInput> load_type_schema(
    std::span<const std::string_view> argv, const std::filesystem::path& output) {
    std::optional<std::filesystem::path> path;
    for (std::size_t index = 0; index < argv.size(); ++index) {
        if (argv[index] != "--type-schema") continue;
        if (path || index + 1 >= argv.size()) throw std::invalid_argument("Specify --type-schema once with a file");
        path = utf8_path(argv[++index]);
    }
    if (!path) return std::nullopt;
    reject_input_output_overlap(*path, output);
    const auto bytes = read_bytes(*path, oof::source::metadata_xml_max_document_bytes);
    const std::string_view xml(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    auto parsed = oof::source::parse_configuration_type_schema(xml);
    if (!parsed) throw std::invalid_argument(parsed.diagnostics().empty()
        ? "Invalid configuration type schema" : parsed.diagnostics().front().message);
    return TypeSchemaInput{parsed.take_value(), std::move(*path)};
}

oof::Result<void> dump_form(
    const std::filesystem::path& input,
    const std::filesystem::path& output,
    std::shared_ptr<const oof::MetadataContext> metadata_context,
    const TypeSchemaInput* types,
    bool draft) {
    const auto loaded = oof::load_form_bin(read_bytes(input), "Form", std::move(metadata_context),
        draft ? oof::FormReadMode::draft : oof::FormReadMode::strict);
    if (!loaded) {
        return oof::Result<void>::failure(loaded.diagnostics());
    }
    if (!draft && !loaded.value().reconstruction_complete()) {
        auto diagnostics = loaded.diagnostics();
        diagnostics.push_back({"OOF1140", oof::DiagnosticSeverity::error, {}, "$", "reconstructionComplete",
            "true", "false", "Cannot export an incomplete form as an editable source package. No output files were written."});
        return oof::Result<void>::failure(std::move(diagnostics));
    }
    const auto xml = oof::source::serialize_form_xml(loaded.value(), types ? &types->schema : nullptr);
    if (!xml) {
        return oof::Result<void>::failure(xml.diagnostics());
    }
    reject_input_output_overlap(input, output);
    const auto root = package_root_for(output);
    reject_input_output_overlap(input, root / "Module.bsl");
    if (types) reject_input_output_overlap(types->source, root / "Module.bsl");
    for (const auto& asset : loaded.value().assets()) {
        reject_input_output_overlap(input, root / utf8_path(asset.relative_path));
        if (types) reject_input_output_overlap(types->source, root / utf8_path(asset.relative_path));
    }
    check_output_file(output);
    std::filesystem::create_directories(root);
    const auto module_path = checked_sidecar_path(root, "Module.bsl", false);
    const std::vector<std::uint8_t> xml_bytes(xml.value().begin(), xml.value().end());
    const std::vector<std::uint8_t> module_bytes(
        loaded.value().module().text.begin(), loaded.value().module().text.end());
    std::vector<PendingWrite> writes{{output, &xml_bytes}, {module_path, &module_bytes}};
    auto pictures = picture_asset_writes(loaded.value(), output);
    writes.insert(writes.end(), pictures.begin(), pictures.end());
    write_file_set(std::move(writes));
    auto diagnostics = loaded.diagnostics();
    diagnostics.insert(diagnostics.end(), xml.diagnostics().begin(), xml.diagnostics().end());
    return oof::Result<void>::success(std::move(diagnostics));
}

oof::Result<std::vector<std::uint8_t>> build_available_model(oof::model::OrdinaryFormDocument& document) {
    using Binary = oof::Result<std::vector<std::uint8_t>>;
    // По UUID сравниваются идентичности. Тип конечного поля, который контрол получает из индекса, тоже служит аннотацией.
    const auto metadata_annotations = document.metadata_context() ? oof::source::FormXmlMetadataAnnotations::include
        : oof::source::FormXmlMetadataAnnotations::omit;
    // A draft writes a new form from the supplied named projection. The source
    // XML and its incomplete marker remain the input of record.
    document.set_reconstruction_complete(true);
    auto encoded = oof::save_form_bin(document);
    document.set_reconstruction_complete(false);
    if (!encoded) return encoded;

    auto reopened = oof::load_form_bin(encoded.value(), document.form().name, document.metadata_context());
    if (!reopened) return Binary::failure(reopened.diagnostics());
    const auto verified = oof::source::verify_form_xml_readback(document, reopened.value(), metadata_annotations);
    if (!verified) return Binary::failure(verified.diagnostics());
    return encoded;
}

oof::Result<std::vector<fs::path>> build_form(
    const std::filesystem::path& input,
    const std::filesystem::path& output,
    std::string_view xml,
    std::shared_ptr<const oof::MetadataContext> metadata_context,
    const TypeSchemaInput* types,
    bool draft) {
    using BuildResult = oof::Result<std::vector<fs::path>>;
    reject_input_output_overlap(input, output);
    auto parsed = oof::source::parse_form_xml(xml, std::move(metadata_context),
        types ? &types->schema : nullptr);
    if (!parsed) {
        return BuildResult::failure(parsed.diagnostics());
    }
    std::vector<fs::path> sidecars;
    try {
        load_picture_assets(parsed.value(), input, output, sidecars);
    } catch (const std::exception& error) {
        return BuildResult::failure(cli_failure(
            "OOF0006", path_text(input), "accessible picture assets inside source package", {}, error.what()));
    }
    const auto module_path = module_path_for(input);
    if (!std::filesystem::exists(module_path)) {
        return BuildResult::failure(cli_failure(
            "OOF0005",
            path_text(module_path),
            "existing Module.bsl sidecar (an empty file is allowed)",
            "missing file",
            "Build requires the module sidecar to avoid silently dropping module code"));
    }
    const auto checked_module_path = checked_sidecar_path(package_root_for(input), "Module.bsl", true);
    reject_input_output_overlap(checked_module_path, output);
    parsed.value().set_module(oof::model::FormModule{read_text(checked_module_path)});
    sidecars.push_back(checked_module_path);
    const bool incomplete_draft = draft && !parsed.value().reconstruction_complete();
    const auto encoded = incomplete_draft ? build_available_model(parsed.value()) : oof::save_form_bin(parsed.value());
    if (!encoded) {
        if (incomplete_draft) {
            auto diagnostics = encoded.diagnostics();
            diagnostics.insert(diagnostics.end(), parsed.diagnostics().begin(), parsed.diagnostics().end());
            return BuildResult::failure(std::move(diagnostics));
        }
        return BuildResult::failure(encoded.diagnostics());
    }
    write_file_set({PendingWrite{output, &encoded.value()}});
    auto diagnostics = parsed.diagnostics();
    diagnostics.insert(diagnostics.end(), encoded.diagnostics().begin(), encoded.diagnostics().end());
    return BuildResult::success(std::move(sidecars), std::move(diagnostics));
}

class StagedTree {
public:
    explicit StagedTree(const fs::path& parent) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 128; ++attempt) {
            auto candidate = parent / (".oof-tree-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            std::error_code error;
            if (fs::create_directory(candidate, error)) {
                path = std::move(candidate);
                return;
            }
            if (error && error != std::errc::file_exists) {
                throw fs::filesystem_error("cannot stage output tree", candidate, error);
            }
        }
        throw std::runtime_error("cannot allocate a staging directory beside the output tree");
    }

    StagedTree(const StagedTree&) = delete;
    StagedTree& operator=(const StagedTree&) = delete;

    ~StagedTree() {
        if (path.empty()) return;
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }

    void publish(const fs::path& output) {
        if (fs::exists(fs::symlink_status(output))) {
            throw std::runtime_error("output tree already exists: " + path_text(output));
        }
        fs::rename(path, output);
        path.clear();
    }

    fs::path path;
};

bool is_ordinary_form_xml(std::string_view xml) {
    const std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> document(xmlReadMemory(
        xml.data(), static_cast<int>(xml.size()), "Form.xml", nullptr,
        XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING), xmlFreeDoc);
    const auto* root = document ? xmlDocGetRootElement(document.get()) : nullptr;
    if (!root) throw std::runtime_error("Form.xml is not well-formed XML");
    return xmlHasNsProp(root, BAD_CAST "ordinaryFormVersion", nullptr) ||
        (!root->ns && xmlStrEqual(root->name, BAD_CAST "Form"));
}

void append_form_diagnostics(oof::Diagnostics& diagnostics, const oof::Diagnostics& form_diagnostics,
                             const fs::path& relative) {
    for (auto item : form_diagnostics) {
        if (item.path.empty()) {
            item.path = path_text(relative);
        } else {
            item.path = path_text(relative) + ": " + item.path;
        }
        diagnostics.push_back(std::move(item));
    }
}

int convert_tree(std::string_view command, const fs::path& input, const fs::path& output,
                 bool json, const std::shared_ptr<const oof::MetadataContext>& metadata,
                 const TypeSchemaInput* types, bool draft) {
    const auto input_entry = input.has_filename() ? input : input.parent_path();
    if (fs::is_symlink(fs::symlink_status(input_entry))) {
        throw std::runtime_error("input tree cannot be a symbolic link");
    }
    const auto root = fs::canonical(input);
    const auto output_entry = output.has_filename() ? output : output.parent_path();
    if (fs::exists(fs::symlink_status(output_entry))) {
        throw std::runtime_error("output tree already exists: " + path_text(output));
    }
    const auto target = fs::weakly_canonical(output_entry);
    if (!fs::is_directory(target.parent_path())) {
        throw std::runtime_error("output tree parent must be an existing directory: " + path_text(target.parent_path()));
    }
    for (auto ancestor = target.parent_path(); ; ancestor = ancestor.parent_path()) {
        if (fs::equivalent(root, ancestor)) {
            throw std::runtime_error("output tree cannot be inside the input tree");
        }
        if (ancestor == ancestor.parent_path()) break;
    }

    std::vector<fs::path> files;
    std::vector<std::pair<fs::path, bool>> directories;
    for (auto entry = fs::recursive_directory_iterator(root); entry != fs::recursive_directory_iterator(); ++entry) {
        const auto relative = entry->path().lexically_relative(root);
        if (relative.filename() == ".git") {
            entry.disable_recursion_pending();
            continue;
        }
        const auto status = entry->symlink_status();
        if (fs::is_directory(status)) {
            directories.emplace_back(relative, fs::is_empty(entry->path()));
        } else if (fs::is_regular_file(status) && fs::hard_link_count(entry->path()) == 1) {
            files.push_back(relative);
        } else {
            throw std::runtime_error("input tree entry must be a directory or a regular file without links: " +
                                     path_text(relative));
        }
    }
    std::sort(files.begin(), files.end());
    StagedTree stage(target.parent_path());
    for (const auto& [relative, originally_empty] : directories) {
        if (!fs::create_directory(stage.path / relative)) {
            throw std::runtime_error("input directories collide in the output tree: " +
                                     path_text(relative));
        }
    }
    std::set<fs::path> consumed;
    std::set<fs::path> failed_forms;
    oof::Diagnostics diagnostics;
    const bool exporting = command == "dump";
    std::size_t converted = 0;
    for (const auto& relative : files) {
        const auto name = relative.filename();
        if (!is_form_location(relative) || (name != "Form.bin" && name != "Form.xml") ||
            (exporting && name != "Form.bin")) continue;
        const auto form_dir = relative.parent_path().parent_path();
        if (draft && failed_forms.contains(form_dir)) continue;
        const auto source = root / relative;
        const auto converted_path = relative.parent_path() / (exporting ? "Form.xml" : "Form.bin");
        const auto destination = stage.path / converted_path;
        try {
            if (!exporting && name == "Form.bin") {
                throw std::runtime_error("source tree contains Form.bin; use oof dump before building the editable tree");
            }
            if (exporting && fs::exists(root / converted_path)) {
                throw std::runtime_error("cannot export Form.bin when " + path_text(converted_path) +
                                         " is present beside it");
            }
            const auto xml = exporting ? std::string{} : read_text(source);
            if (!exporting && !is_ordinary_form_xml(xml)) continue;
            if (fs::exists(fs::symlink_status(destination))) {
                throw std::runtime_error("converted form output collides with another form: " +
                                         path_text(converted_path));
            }
            if (exporting) {
                const auto result = dump_form(source, destination, metadata, types, draft);
                append_form_diagnostics(diagnostics, result.diagnostics(), relative);
                if (!result) {
                    failed_forms.insert(form_dir);
                    continue;
                }
            } else {
                const auto result = build_form(source, destination, xml, metadata, types, draft);
                append_form_diagnostics(diagnostics, result.diagnostics(), relative);
                if (!result) {
                    failed_forms.insert(form_dir);
                    continue;
                }
                for (const auto& sidecar : result.value()) consumed.insert(sidecar.lexically_relative(root));
            }
        } catch (const std::exception& error) {
            const auto issues = cli_failure("OOF0004", path_text(relative), "convertible form", {}, error.what());
            diagnostics.insert(diagnostics.end(), issues.begin(), issues.end());
            failed_forms.insert(form_dir);
            continue;
        }
        consumed.insert(relative);
        ++converted;
    }
    if (!failed_forms.empty() && (!draft || converted == 0)) {
        print_conversion_result(command, {}, diagnostics, json, converted, failed_forms.size());
        return 1;
    }

    for (const auto& failed : failed_forms) {
        // The failing form and its metadata are outside the diagnostic output.
        fs::remove_all(stage.path / failed);
        auto metadata_file = failed;
        metadata_file += ".xml";
        consumed.insert(std::move(metadata_file));
    }
    for (const auto& relative : files) {
        if (consumed.contains(relative)) continue;
        const auto destination = stage.path / relative;
        if (!failed_forms.empty() && !fs::is_directory(destination.parent_path())) continue;
        fs::copy_file(root / relative, destination);
    }
    // Drop directories emptied by replacing XML sidecars, while retaining empty input directories.
    for (auto directory = directories.rbegin(); directory != directories.rend(); ++directory) {
        const auto& [relative, originally_empty] = *directory;
        const auto path = stage.path / relative;
        if (!originally_empty && fs::is_directory(path) && fs::is_empty(path)) fs::remove(path);
    }
    stage.publish(target);
    print_conversion_result(command, output, diagnostics, json, converted, failed_forms.size());
    return failed_forms.empty() ? 0 : 1;
}

int run(std::span<const std::string_view> argv) {
    if (argv.size() == 1 && argv[0] == "--version") {
        std::cout << "oof " << version << '\n';
        return 0;
    }
    if (argv.empty() || (argv.size() == 1 && argv[0] == "--help")) {
        print_usage(std::cout);
        return argv.empty() ? 64 : 0;
    }

    const bool json = requests_json(argv);
    try {
        bool draft = false;
        const auto arguments = positional_arguments(argv, draft);
        if (arguments.empty()) {
            print_usage(std::cerr);
            return 64;
        }
        const std::string_view command = arguments[0];
        if ((command == "dump" || command == "build") && arguments.size() != 3) {
            print_diagnostics(
                cli_failure(
                    "OOF0003",
                    {},
                    std::string(command) + " <input> <output>",
                    std::to_string(arguments.size() - 1) + " operands",
                    "Wrong command arity"),
                json);
            return 64;
        }
        if (command == "--coverage") {
            if (arguments.size() != 1 || draft) {
                print_diagnostics(
                    cli_failure("OOF0003", {}, "--coverage [--json]", "extra operands", "Wrong command arity"),
                    json);
                return 64;
            }
            print_coverage(json);
            return 0;
        }
        if (command == "dump" || command == "build") {
            const auto input = utf8_path(arguments[1]);
            const auto output = utf8_path(arguments[2]);
            const auto types = load_type_schema(argv, output);
            const auto* schema = types ? &*types : nullptr;
            auto metadata = load_metadata_context(argv, input, output);
            if (fs::is_directory(input)) return convert_tree(command, input, output, json, metadata, schema, draft);
            const auto result = command == "dump"
                ? dump_form(input, output, std::move(metadata), schema, draft)
                : [&] {
                    const auto built = build_form(input, output, read_text(input), std::move(metadata), schema, draft);
                    return built ? oof::Result<void>::success(built.diagnostics())
                                 : oof::Result<void>::failure(built.diagnostics());
                }();
            if (!result) {
                print_diagnostics(result.diagnostics(), json);
                return 1;
            }
            print_conversion_result(command, output, result.diagnostics(), json);
            return 0;
        }
        print_diagnostics(
            cli_failure(
                "OOF0002",
                {},
                "--coverage|dump|build",
                std::string(command),
                "Unknown command"),
            json);
        return 64;
    } catch (const std::exception& error) {
        print_diagnostics(
            cli_failure("OOF0004", {}, "successful file operation", {}, error.what()),
            json);
        return 1;
    }
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> utf8_arguments;
    utf8_arguments.reserve(static_cast<std::size_t>(argc - 1));
    for (int index = 1; index < argc; ++index) {
        const auto text = fs::path(argv[index]).u8string();
        utf8_arguments.emplace_back(text.begin(), text.end());
    }
    return run(std::vector<std::string_view>(utf8_arguments.begin(), utf8_arguments.end()));
}
#else
int main(int argc, char** argv) {
    return run(std::vector<std::string_view>(argv + 1, argv + argc));
}
#endif

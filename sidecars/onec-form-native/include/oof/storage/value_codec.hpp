#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oof/model/ordinary_form.hpp"
#include "oof/storage/list_stream.hpp"

namespace oof::storage::value_codec {

// Canonical xs:decimal lexical form shared by XML and typed numeric stream values.
[[nodiscard]] std::string canonical_decimal(std::string_view text);
// Число платформенного потока с допустимой экспонентой, без потери десятичной точности.
[[nodiscard]] std::string canonical_platform_decimal(std::string_view text);
// Точная компактная запись xs:decimal для числового атома платформы.
[[nodiscard]] std::string compact_platform_decimal(std::string_view text);

struct SpreadsheetFormatResources {
    std::vector<model::FontValue> fonts;
    std::vector<std::optional<model::LineValue>> lines;
    std::vector<model::ColorValue> colors;
    std::vector<model::LocalizedStringValue> strings;
    std::vector<model::TypeDomainPatternValue> types;
    std::vector<model::UuidValue> control_types;
    std::vector<model::LocalizedStringValue> masks;
    std::vector<model::PictureRef> pictures;
};

[[nodiscard]] list_stream::ListValue encode_spreadsheet_format(
    const model::SpreadsheetDocumentFormat& value, SpreadsheetFormatResources& resources,
    std::optional<model::SpreadsheetDrawingKind> drawing = std::nullopt);
[[nodiscard]] model::SpreadsheetDocumentFormat decode_spreadsheet_format(
    const list_stream::ListValue& value, const SpreadsheetFormatResources& resources,
    std::optional<model::SpreadsheetDrawingKind> drawing = std::nullopt);

// Calendar dates use 1C's local, second-precision YYYYMMDDHHMMSS atoms.
[[nodiscard]] std::string date_to_platform(std::string_view canonical);
[[nodiscard]] std::string date_from_platform(std::string_view atom);

void write_localized_string(
    list_stream::ListOutStream& out,
    const model::LocalizedStringValue& value);
[[nodiscard]] model::LocalizedStringValue read_localized_string(
    list_stream::ListInStream& in);

void write_formatted_string(
    list_stream::ListOutStream& out,
    const model::FormattedStringValue& value);
[[nodiscard]] model::FormattedStringValue read_formatted_string(
    list_stream::ListInStream& in);

void write_composite_id(
    list_stream::ListOutStream& out,
    const model::CompositeIdValue& value);
[[nodiscard]] model::CompositeIdValue read_composite_id(
    list_stream::ListInStream& in);

void write_type_domain(
    list_stream::ListOutStream& out,
    const model::TypeDomainPatternValue& value);
[[nodiscard]] model::TypeDomainPatternValue read_type_domain(
    list_stream::ListInStream& in);

void write_style_reference(
    list_stream::ListOutStream& out,
    const model::StyleReference& value);
[[nodiscard]] model::StyleReference read_style_reference(
    list_stream::ListInStream& in);

void write_color(list_stream::ListOutStream& out, const model::ColorValue& value);
[[nodiscard]] model::ColorValue read_color(list_stream::ListInStream& in);

[[nodiscard]] std::string encode_line(const model::LineValue& value);
[[nodiscard]] model::LineValue decode_line(std::string_view text);

void write_font(list_stream::ListOutStream& out, const model::FontValue& value);
[[nodiscard]] model::FontValue read_font(list_stream::ListInStream& in);

void write_shortcut(list_stream::ListOutStream& out, const model::ShortcutValue& value);
[[nodiscard]] model::ShortcutValue read_shortcut(list_stream::ListInStream& in);

[[nodiscard]] std::string encode_localized_string(
    const model::LocalizedStringValue& value);
[[nodiscard]] model::LocalizedStringValue decode_localized_string(std::string_view text);
[[nodiscard]] std::string encode_formatted_string(
    const model::FormattedStringValue& value);
[[nodiscard]] model::FormattedStringValue decode_formatted_string(std::string_view text);
[[nodiscard]] std::string encode_composite_id(const model::CompositeIdValue& value);
[[nodiscard]] model::CompositeIdValue decode_composite_id(std::string_view text);
[[nodiscard]] std::string encode_type_domain(const model::TypeDomainPatternValue& value);
[[nodiscard]] model::TypeDomainPatternValue decode_type_domain(std::string_view text);
[[nodiscard]] std::string encode_style_reference(const model::StyleReference& value);
[[nodiscard]] model::StyleReference decode_style_reference(std::string_view text);
[[nodiscard]] std::string encode_color(const model::ColorValue& value);
[[nodiscard]] model::ColorValue decode_color(std::string_view text);
[[nodiscard]] std::string encode_font(const model::FontValue& value);
[[nodiscard]] model::FontValue decode_font(std::string_view text);
[[nodiscard]] std::string encode_shortcut(const model::ShortcutValue& value);
[[nodiscard]] model::ShortcutValue decode_shortcut(std::string_view text);

}  // namespace oof::storage::value_codec

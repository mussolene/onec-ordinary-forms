#include "chart_type.hpp"
#include "table_properties.hpp"
#include "oof/model/ordinary_form.hpp"

#include <array>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <random>
#include <ranges>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

#include "oof/model/metamodel.hpp"
#include "oof/metadata_context.hpp"
#include "oof/storage/value_codec.hpp"

namespace oof::model {

SpreadsheetCellNote::SpreadsheetCellNote(const SpreadsheetCellNote& other)
    : contents_(other ? std::make_unique<Contents>(*other.contents_) : nullptr) {}

SpreadsheetCellNote& SpreadsheetCellNote::operator=(const SpreadsheetCellNote& other) {
    if (this != &other) {
        contents_ = other ? std::make_unique<Contents>(*other.contents_) : nullptr;
    }
    return *this;
}

const PropertyEntry* SpreadsheetDocument::inherited_cell_property(
    const SpreadsheetDocumentCell& cell, PropertyId id) const {
    for (const auto& row : rows) if (row.index == cell.row)
        if (const auto* entry = row.format.properties.find(id)) return entry;
    const SpreadsheetDocumentColumnSet* selected_set = nullptr;
    for (const auto& binding : row_column_set_refs) if (binding.row == cell.row) {
        const auto found = std::ranges::find(column_sets, binding.column_set_uuid, &SpreadsheetDocumentColumnSet::uuid);
        if (found != column_sets.end()) selected_set = &*found;
        break;
    }
    const auto& selected_columns = selected_set ? selected_set->columns : columns;
    for (const auto& column : selected_columns) if (column.index == cell.column)
        if (const auto* entry = column.format.properties.find(id)) return entry;
    const auto& selected_default = selected_set ? selected_set->default_column_format : default_column_format;
    if (const auto* entry = selected_default.properties.find(id)) return entry;
    return default_format.properties.find(id);
}


std::int64_t ValueListValue::effective_last_assigned_id() const {
    constexpr auto limit = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    std::int64_t maximum = -1;
    for (const auto& item : items) {
        if (item.id > limit) throw std::invalid_argument("ValueList item ID exceeds the signed 64-bit range");
        maximum = std::max(maximum, static_cast<std::int64_t>(item.id));
    }
    if (!last_assigned_id) return maximum;
    if (*last_assigned_id > limit || static_cast<std::int64_t>(*last_assigned_id) < maximum)
        throw std::invalid_argument("ValueList lastAssignedId must cover all item IDs in the signed 64-bit range");
    return static_cast<std::int64_t>(*last_assigned_id);
}

bool operator==(const ValueListValue& left, const ValueListValue& right) {
    try {
        if (left.effective_last_assigned_id() != right.effective_last_assigned_id()) return false;
    } catch (const std::invalid_argument&) { return false; }
    return left.items == right.items && left.value_type == right.value_type && left.available_values == right.available_values;
}

bool valid_border_value(const BorderValue& value) noexcept {
    if (static_cast<unsigned>(value.border_type) > static_cast<unsigned>(ControlBorderType::rounded) ||
        value.width > 5) return false;
    switch (value.kind) {
        case BorderKind::absolute:
            return std::holds_alternative<std::monostate>(value.style) && !value.override_type && !value.override_width &&
                (!value.family || *value.family == BorderFamily::controls || *value.family == BorderFamily::group_box) &&
                (value.border_type != ControlBorderType::rounded || value.width == 1);
        case BorderKind::style_reference:
            if (value.family || (value.border_type == ControlBorderType::rounded && value.width != 1)) return false;
            if (std::holds_alternative<std::monostate>(value.style)) return true;
            if (const auto* name = std::get_if<QualifiedName>(&value.style)) return !name->value.empty();
            if (const auto* composite = std::get_if<CompositeIdValue>(&value.style)) {
                const auto& uuid = composite->uuid.canonical;
                if (composite->is_null || uuid.size() != 36 ||
                    (composite->object_id == 0 && uuid == "00000000-0000-0000-0000-000000000000")) return false;
                for (std::size_t index = 0; index < uuid.size(); ++index) {
                    if (index == 8 || index == 13 || index == 18 || index == 23) {
                        if (uuid[index] != '-') return false;
                    } else if (!((uuid[index] >= '0' && uuid[index] <= '9') ||
                                 (uuid[index] >= 'a' && uuid[index] <= 'f') ||
                                 (uuid[index] >= 'A' && uuid[index] <= 'F'))) return false;
                }
                return true;
            }
            return false;
    }
    return false;
}

void ChartPayload::use_automatic_series(std::size_t count) {
    series_design = false;
    series.assign(count, ChartSeries{});
    for (std::size_t index = 0; index < count; ++index) series[index].id = ObjectId{index + 2};
}

void ChartPayload::use_automatic_points(std::size_t count) {
    points_design = false;
    points.assign(count, ChartPoint{});
    for (std::size_t index = 0; index < count; ++index) points[index].id = ObjectId{index + 1};
}

bool valid_chart_gauge_quality_band_range(const DecimalValue& begin, const DecimalValue& end) noexcept {
    try {
        const std::string left = storage::value_codec::canonical_decimal(begin.canonical);
        const std::string right = storage::value_codec::canonical_decimal(end.canonical);
        const auto magnitude_compare = [](std::string_view a, std::string_view b) {
            const auto a_dot = a.find('.');
            const auto b_dot = b.find('.');
            const auto a_integer = a.substr(0, a_dot);
            const auto b_integer = b.substr(0, b_dot);
            if (a_integer.size() != b_integer.size()) return a_integer.size() < b_integer.size() ? -1 : 1;
            if (a_integer != b_integer) return a_integer < b_integer ? -1 : 1;
            const auto a_fraction = a_dot == std::string_view::npos ? std::string_view{} : a.substr(a_dot + 1);
            const auto b_fraction = b_dot == std::string_view::npos ? std::string_view{} : b.substr(b_dot + 1);
            const auto count = std::max(a_fraction.size(), b_fraction.size());
            for (std::size_t i = 0; i < count; ++i) {
                const char ac = i < a_fraction.size() ? a_fraction[i] : '0';
                const char bc = i < b_fraction.size() ? b_fraction[i] : '0';
                if (ac != bc) return ac < bc ? -1 : 1;
            }
            return 0;
        };
        const bool left_negative = left.starts_with('-');
        const bool right_negative = right.starts_with('-');
        if (left_negative != right_negative) return left_negative;
        const std::string_view left_abs = left_negative ? std::string_view(left).substr(1) : std::string_view(left);
        const std::string_view right_abs = right_negative ? std::string_view(right).substr(1) : std::string_view(right);
        return magnitude_compare(left_abs, right_abs) * (left_negative ? -1 : 1) <= 0;
    } catch (const std::exception&) {
        return false;
    }
}

namespace {

bool value_list_attribute(const Attribute* attribute) {
    return attribute && attribute->type.entries.size() == 1 &&
        attribute->type.entries.front().term == TypeDomainTerm::value_list &&
        !attribute->type.entries.front().type_uuid;
}

std::optional<std::chrono::sys_days> calendar_day(const DateValue& date) {
    try {
        const auto digits = storage::value_codec::date_to_platform(date.canonical);
        const int year = std::stoi(digits.substr(0, 4));
        const unsigned month = static_cast<unsigned>(std::stoi(digits.substr(4, 2)));
        const unsigned day = static_cast<unsigned>(std::stoi(digits.substr(6, 2)));
        return std::chrono::sys_days{std::chrono::year{year}/month/day};
    } catch (const std::exception&) { return std::nullopt; }
}

DateValue calendar_date_at(std::chrono::sys_days day, const DateValue& time_source) {
    const std::chrono::year_month_day parts{day};
    std::array<char, 11> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%04d-%02u-%02u", int(parts.year()),
        unsigned(parts.month()), unsigned(parts.day()));
    return DateValue{std::string(buffer.data()) + time_source.canonical.substr(10)};
}

std::optional<std::string_view> calendar_selection_mode(const ControlNode& control) {
    if (const auto* entry = control.properties().find(PropertyId::from_name("SelectionMode"))) {
        const auto* mode = std::get_if<EnumerationValue>(&entry->value);
        if (!mode || mode->type_name != "DateSelectionMode" ||
            (mode->member != "Single" && mode->member != "Multiple" && mode->member != "Interval")) return std::nullopt;
        return mode->member;
    }
    return "Single";
}

void change_calendar_selection_mode(std::vector<std::pair<DateValue, DateValue>>& spans,
    std::optional<std::string_view> old_mode, std::string_view new_mode) {
    if (spans.empty() || (old_mode && *old_mode == new_mode)) return;
    if (new_mode == "Single") {
        const auto selected = spans.back().second;
        spans.assign(1, {selected, selected});
    } else if (new_mode == "Interval") {
        auto first = spans.front().first, last = spans.front().second;
        for (const auto& span : spans) {
            if (span.first.canonical.substr(0, 10) < first.canonical.substr(0, 10)) first = span.first;
            if (span.second.canonical.substr(0, 10) > last.canonical.substr(0, 10)) last = span.second;
        }
        last.canonical.replace(10, 9, first.canonical.substr(10));
        spans.assign(1, {first, last});
    }
}

bool valid_localized_language_code(std::string_view language) noexcept {
    if (language.empty()) return false;
    std::size_t segment_length = 0;
    bool first_segment = true;
    for (const unsigned char character : language) {
        if (character == '-' || character == '_') {
            if (segment_length == 0 || segment_length > 8) return false;
            segment_length = 0;
            first_segment = false;
        } else {
            const bool alpha = (character >= 'A' && character <= 'Z') ||
                (character >= 'a' && character <= 'z');
            const bool digit = character >= '0' && character <= '9';
            if ((!alpha && !digit) || (first_segment && segment_length == 0 && !alpha) || segment_length == 8) return false;
            ++segment_length;
        }
    }
    return segment_length != 0;
}

bool valid_localized_string(const LocalizedStringValue& value) noexcept {
    if (value.items.size() > max_localized_text_items) return false;
    try {
        std::set<std::string_view> languages;
        for (const auto& item : value.items) {
            if ((!item.language.empty() && item.language != "#" && !valid_localized_language_code(item.language)) ||
                !languages.insert(item.language).second) return false;
        }
    } catch (...) {
        return false;
    }
    return true;
}

void add_violation(
    ValidationReport& report,
    InvariantCode code,
    ObjectId source,
    ObjectId target,
    std::string message
) {
    report.violations.push_back({code, source, target, std::move(message)});
}

std::optional<std::int32_t> normalize_positive_int32(std::string_view text) noexcept {
    try {
        const auto canonical = storage::value_codec::canonical_decimal(text);
        const auto dot = canonical.find('.');
        const std::string_view integral(canonical.data(), dot == std::string::npos ? canonical.size() : dot);
        std::int64_t result = 0;
        const auto parsed = std::from_chars(integral.data(), integral.data() + integral.size(), result);
        if (parsed.ec != std::errc{} || parsed.ptr != integral.data() + integral.size() ||
            result < 1 || result > std::numeric_limits<std::int32_t>::max()) return std::nullopt;
        return static_cast<std::int32_t>(result);
    } catch (const std::exception&) { return std::nullopt; }
}

bool is_positive_int32_property(const metamodel::PropertyDescriptor& descriptor) noexcept {
    return (descriptor.control_kind == ControlKind::gantt_chart && descriptor.api_name == "PeriodicVariantRepetition") ||
        (descriptor.control_kind == ControlKind::geographical_schema_field && descriptor.api_name == "Scale");
}

bool type_domain_numeric_precision_normalized(const TypeDomainPatternValue& type) {
    return std::ranges::none_of(type.entries, [](const auto& entry) {
        return entry.term == TypeDomainTerm::numeric && entry.numeric.length == 0 && entry.numeric.precision != 0;
    });
}

bool canonical_nonzero_uuid(std::string_view uuid) noexcept {
    if (uuid.size() != 36) return false;
    bool nonzero = false;
    for (std::size_t index = 0; index < uuid.size(); ++index) {
        const char character = uuid[index];
        if (index == 8 || index == 13 || index == 18 || index == 23) {
            if (character != '-') return false;
        } else if ((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f')) {
            nonzero = nonzero || character != '0';
        } else return false;
    }
    return nonzero;
}

bool valid_constants_content(std::span<const UuidValue> constants) {
    std::unordered_set<std::string_view> ids;
    return std::ranges::all_of(constants, [&](const auto& constant) {
        return canonical_nonzero_uuid(constant.canonical) && ids.insert(constant.canonical).second;
    });
}

bool has_concrete_member_root(const TypeDomainPatternValue& type) noexcept {
    if (type.entries.size() != 1) return false;
    const auto& entry = type.entries.front();
    return (entry.term == TypeDomainTerm::object || entry.term == TypeDomainTerm::reference) &&
        entry.type_uuid && canonical_nonzero_uuid(entry.type_uuid->canonical);
}

bool property_value_matches(
    const metamodel::PropertyDescriptor& descriptor,
    const PropertyValue& value
) noexcept {
    if (descriptor.value_codec == metamodel::ValueCodec::typed_value) {
        TypedValueBudget budget;
        return (descriptor.default_value.kind != metamodel::DefaultKind::empty_value_list ||
                std::holds_alternative<ValueListValue>(value)) && validate_typed_value(value, budget);
    }
    if (descriptor.value_codec == metamodel::ValueCodec::runtime_value)
        return validate_runtime_value(value) == RuntimeValueValidation::valid;
    return std::visit(
        [&descriptor](const auto& typed_value) {
            const auto expected = descriptor.value_codec;
            using Value = std::remove_cvref_t<decltype(typed_value)>;
            if constexpr (std::is_same_v<Value, UndefinedValue>) {
                return descriptor.allows_undefined ||
                       expected == metamodel::ValueCodec::date ||
                       expected == metamodel::ValueCodec::value_list_item_reference ||
                       expected == metamodel::ValueCodec::action_source_reference ||
                       expected == metamodel::ValueCodec::context_menu_reference ||
                       (descriptor.surface == metamodel::PropertySurface::form_extension &&
                        descriptor.extension_kind == FormExtensionKind::report && descriptor.api_name == "ReportResult" &&
                        expected == metamodel::ValueCodec::control_reference) ||
                       (descriptor.control_kind == ControlKind::chart && descriptor.api_name == "ActivePoint" &&
                        expected == metamodel::ValueCodec::chart_point_reference);
            } else if constexpr (std::is_same_v<Value, MissingActionSource>) {
                return expected == metamodel::ValueCodec::action_source_reference;
            } else if constexpr (std::is_same_v<Value, bool>) {
                return expected == metamodel::ValueCodec::boolean;
            } else if constexpr (std::is_same_v<Value, std::int64_t>) {
                if (descriptor.control_kind == ControlKind::input_field && descriptor.api_name == "TypeLinkItem")
                    return expected == metamodel::ValueCodec::integer32 && typed_value >= 1 &&
                        typed_value <= std::numeric_limits<std::int32_t>::max();
                if (is_positive_int32_property(descriptor))
                    return typed_value >= 1 && typed_value <= std::numeric_limits<std::int32_t>::max();
                if (expected == metamodel::ValueCodec::unsigned32)
                    return typed_value >= 0 && typed_value <= std::numeric_limits<std::uint32_t>::max();
                return expected == metamodel::ValueCodec::integer ||
                       (expected == metamodel::ValueCodec::integer32 &&
                        typed_value >= std::numeric_limits<std::int32_t>::min() &&
                        typed_value <= std::numeric_limits<std::int32_t>::max()) ||
                       expected == metamodel::ValueCodec::decimal;
            } else if constexpr (std::is_same_v<Value, DecimalValue>) {
                if (is_positive_int32_property(descriptor)) {
                    const auto normalized = normalize_positive_int32(typed_value.canonical);
                    if (!normalized) return false;
                    try { return storage::value_codec::canonical_decimal(typed_value.canonical) == std::to_string(*normalized); }
                    catch (const std::exception&) { return false; }
                }
                return expected == metamodel::ValueCodec::decimal;
            } else if constexpr (std::is_same_v<Value, std::string>) {
                return expected == metamodel::ValueCodec::string ||
                       expected == metamodel::ValueCodec::localized_text;
            } else if constexpr (std::is_same_v<Value, LocalizedStringValue>) {
                return expected == metamodel::ValueCodec::localized_string ||
                       (expected == metamodel::ValueCodec::localized_text &&
                        valid_localized_string(typed_value));
            } else if constexpr (std::is_same_v<Value, FormattedStringValue>) {
                if (expected != metamodel::ValueCodec::formatted_string) return false;
                try {
                    (void)storage::value_codec::encode_formatted_string(typed_value);
                    return true;
                } catch (...) { return false; }
            } else if constexpr (std::is_same_v<Value, DateValue>) {
                return expected == metamodel::ValueCodec::date;
            } else if constexpr (std::is_same_v<Value, UuidValue>) {
                return expected == metamodel::ValueCodec::uuid &&
                    (canonical_nonzero_uuid(typed_value.canonical) ||
                     typed_value.canonical == "00000000-0000-0000-0000-000000000000");
            } else if constexpr (std::is_same_v<Value, StyleValue>) {
                return expected == metamodel::ValueCodec::style &&
                    (!typed_value.configuration_style ||
                     (!typed_value.unassigned && canonical_nonzero_uuid(typed_value.configuration_style->canonical)));
            } else if constexpr (std::is_same_v<Value, CompositeIdValue>) {
                return expected == metamodel::ValueCodec::composite_id;
            } else if constexpr (std::is_same_v<Value, TypeDomainPatternValue>) {
                return expected == metamodel::ValueCodec::type_domain &&
                    (descriptor.api_name != "ValueListItemType" || !typed_value.entries.empty()) &&
                    type_domain_numeric_precision_normalized(typed_value);
            } else if constexpr (std::is_same_v<Value, EnumerationValue>) {
                if (expected != metamodel::ValueCodec::enumeration) return false;
                if (!descriptor.enumeration_type.empty()) {
                    return typed_value.type_name == descriptor.enumeration_type &&
                        std::ranges::find(descriptor.enumeration_members, typed_value.member) !=
                            descriptor.enumeration_members.end();
                }
                if (descriptor.surface == metamodel::PropertySurface::panel_placement && descriptor.api_name == "Collapse")
                    return typed_value.type_name == "ControlCollapseMode" &&
                        (typed_value.member == "None" || typed_value.member == "Left" || typed_value.member == "Right" ||
                         typed_value.member == "Top" || typed_value.member == "Bottom");
                if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "EnterKeyBehavior")
                    return typed_value.type_name == "EnterKeyBehaviorType" &&
                        (typed_value.member == "ControlNavigation" || typed_value.member == "DefaultButton");
                if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "SizeChange")
                    return typed_value.type_name == "WindowSizeChange" &&
                        (typed_value.member == "Change" || typed_value.member == "DontChange");
                if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "ChangeWindowAppearanceMode")
                    return typed_value.type_name == "WindowAppearanceModeChange" &&
                        (typed_value.member == "Auto" || typed_value.member == "Enable" || typed_value.member == "Disable");
                if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "WindowLocation")
                    return typed_value.type_name == "WindowLocationVariant" &&
                        (typed_value.member == "Auto" || typed_value.member == "Center" || typed_value.member == "DontOverlapOwner");
                if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "WindowState")
                    return typed_value.type_name == "WindowStateVariant" &&
                        (typed_value.member == "Normal" || typed_value.member == "Docked" || typed_value.member == "Autohide" || typed_value.member == "Float");
                if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "WindowAppearanceMode")
                    return typed_value.type_name == "WindowAppearanceModeVariant" &&
                        (typed_value.member == "Normal" || typed_value.member == "Minimized" || typed_value.member == "Maximized");
                if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "WindowDockLocation")
                    return typed_value.type_name == "WindowDockVariant" &&
                        (typed_value.member == "Left" || typed_value.member == "Right" || typed_value.member == "Top" || typed_value.member == "Bottom");
                if (descriptor.control_kind == ControlKind::geographical_schema_field && descriptor.api_name == "ScaleKeeping")
                    return typed_value.type_name == "GeographicalSchemaShowMode" &&
                        (typed_value.member == "AllData" || typed_value.member == "ScaleDefined" || typed_value.member == "SpecifiedArea");
                if (descriptor.control_kind == ControlKind::gantt_chart && descriptor.api_name == "PeriodicVariantUnit") {
                    constexpr std::array<std::string_view, 8> members{"Second", "Minute", "Hour", "Day", "Week", "Month", "Quarter", "Year"};
                    return typed_value.type_name == "TimeScaleUnitType" &&
                        std::ranges::find(members, typed_value.member) != members.end();
                }
                if (descriptor.control_kind == ControlKind::pivot_chart && descriptor.api_name == "PivotChartType")
                    return typed_value.type_name == "PivotChartType" &&
                        (typed_value.member == "Column" || typed_value.member == "Column3D");
                if (descriptor.control_kind == ControlKind::chart && descriptor.api_name == "ChartType") {
                    return typed_value.type_name == "ChartType" &&
                        std::ranges::any_of(detail::chart_type_members, [&](const auto& member) { return member.first == typed_value.member; });
                }
                if (descriptor.control_kind == ControlKind::chart) {
                    const auto spec = std::ranges::find(detail::chart_enum_specs, descriptor.api_name, &detail::ChartEnumSpec::property);
                    if (spec != detail::chart_enum_specs.end()) {
                        return typed_value.type_name == spec->type_name &&
                            std::ranges::find(spec->members, typed_value.member) != spec->members.end();
                    }
                }
                if (descriptor.control_kind == ControlKind::table) {
                    const auto spec = std::ranges::find(detail::table_enum_specs, descriptor.api_name, &detail::ControlEnumSpec::property);
                    if (spec != detail::table_enum_specs.end()) {
                        return typed_value.type_name == spec->type_name &&
                            std::ranges::find(spec->members, typed_value.member) != spec->members.end();
                    }
                }
                if (descriptor.control_kind == ControlKind::spreadsheet_document_field && descriptor.api_name == "ShowSelection") {
                    return typed_value.type_name == "SpreadsheetDocumentSelectionShowModeType" &&
                        (typed_value.member == "WhenActive" || typed_value.member == "Always");
                }
                if (descriptor.control_kind == ControlKind::input_field && descriptor.api_name == "IncompleteChoiceMode") {
                    return typed_value.type_name == "IncompleteChoiceMode" &&
                        (typed_value.member == "OnEnterPressed" || typed_value.member == "OnActivate");
                }
                if (descriptor.control_kind == ControlKind::panel && descriptor.api_name == "ShowTabs") {
                    constexpr std::array<std::string_view, 13> members{"DontUse", "Top", "Bottom", "LeftVertical",
                        "RightVertical", "LeftHorizontal", "RightHorizontal", "TopScrolling", "TopMultiLine",
                        "TopMultilineTransposition", "BottomScrolling", "BottomMultiLine", "BottomMultilineTransposition"};
                    return typed_value.type_name == "ShowTabs" &&
                        std::ranges::find(members, typed_value.member) != members.end();
                }
                if (descriptor.control_kind == ControlKind::command_bar &&
                    descriptor.api_name == "ButtonsAlignment") {
                    return typed_value.type_name == "CommandBarButtonAlignment" &&
                        (typed_value.member == "Left" || typed_value.member == "Center" ||
                         typed_value.member == "Right");
                }
                if ((descriptor.control_kind == ControlKind::command_bar ||
                     descriptor.control_kind == ControlKind::progress_bar ||
                     descriptor.control_kind == ControlKind::track_bar) && descriptor.api_name == "Orientation") {
                    return typed_value.type_name == "Orientation" &&
                        (typed_value.member == "Auto" || typed_value.member == "Horizontal" ||
                         typed_value.member == "Vertical");
                }
                if (descriptor.control_kind == ControlKind::progress_bar && descriptor.api_name == "ShowStyle") {
                    return typed_value.type_name == "ProgressBarSmoothingMode" &&
                        (typed_value.member == "Smooth" || typed_value.member == "Broken" || typed_value.member == "BrokenTilt");
                }
                if (descriptor.control_kind == ControlKind::track_bar && descriptor.api_name == "MarkingAppearance") {
                    return typed_value.type_name == "TrackBarMarkingAppearance" &&
                        (typed_value.member == "DontShow" || typed_value.member == "TopLeft" ||
                         typed_value.member == "BottomRight" || typed_value.member == "BothSides");
                }
                if (descriptor.control_kind == ControlKind::check_box || descriptor.control_kind == ControlKind::radio_button) {
                    if (descriptor.api_name == "HorizontalAlign")
                        return typed_value.type_name == "HorizontalAlign" &&
                            (typed_value.member == "Left" || typed_value.member == "Center" || typed_value.member == "Right");
                    if (descriptor.api_name == "VerticalAlign")
                        return typed_value.type_name == "VerticalAlign" &&
                            (typed_value.member == "Top" || typed_value.member == "Center" || typed_value.member == "Bottom");
                    if (descriptor.api_name == "TitleLocation")
                        return typed_value.type_name == "TitleLocation" &&
                            (typed_value.member == "TitleLeft" || typed_value.member == "TitleRight");
                }
                if (descriptor.control_kind == ControlKind::label_decoration && descriptor.api_name == "ScrollingText")
                    return typed_value.type_name == "ScrollingTextMode" &&
                        (typed_value.member == "DontUse" || typed_value.member == "VerySlow" ||
                         typed_value.member == "Slow" || typed_value.member == "Normal" ||
                         typed_value.member == "Fast" || typed_value.member == "VeryFast");
                if (descriptor.control_kind == ControlKind::label_decoration && descriptor.api_name == "VerticalAlign")
                    return typed_value.type_name == "VerticalAlign" &&
                        (typed_value.member == "Top" || typed_value.member == "Center" || typed_value.member == "Bottom");
                if (descriptor.control_kind == ControlKind::panel && descriptor.api_name == "PanelPictureLocation")
                    return typed_value.type_name == "PanelPictureLocation" &&
                        (typed_value.member == "Left" || typed_value.member == "Top" || typed_value.member == "Right" ||
                         typed_value.member == "Bottom" || typed_value.member == "Center");
                if (descriptor.control_kind == ControlKind::label_decoration && descriptor.api_name == "LabelPictureLocation")
                    return typed_value.type_name == "LabelPictureLocation" &&
                        (typed_value.member == "Left" || typed_value.member == "Top" || typed_value.member == "Right" ||
                         typed_value.member == "Bottom" || typed_value.member == "Center");
                if ((descriptor.control_kind == ControlKind::picture_decoration || descriptor.control_kind == ControlKind::label_decoration || descriptor.control_kind == ControlKind::panel) && descriptor.api_name == "PictureSize")
                    return typed_value.type_name == "PictureSize" &&
                        (typed_value.member == "RealSize" || typed_value.member == "Stretch" ||
                         typed_value.member == "Proportionally" || typed_value.member == "Tile" ||
                         typed_value.member == "AutoSize" || typed_value.member == "ByFontSize");
                if (descriptor.control_kind == ControlKind::calendar_field && descriptor.api_name == "SelectionMode") {
                    return typed_value.type_name == "DateSelectionMode" &&
                        (typed_value.member == "Single" || typed_value.member == "Multiple" || typed_value.member == "Interval");
                }
                return true;
            } else if constexpr (std::is_same_v<Value, LineValue>) {
                if (expected != metamodel::ValueCodec::line) return false;
                try { (void)storage::value_codec::encode_line(typed_value); return true; }
                catch (const std::exception&) { return false; }
            } else if constexpr (std::is_same_v<Value, BorderValue>) {
                if (expected != metamodel::ValueCodec::border || !valid_border_value(typed_value)) return false;
                return typed_value.kind != BorderKind::absolute || typed_value.border_type != ControlBorderType::rounded ||
                    descriptor.owner != metamodel::DescriptorOwner::control || descriptor.control_kind == ControlKind::usual_group;
            } else if constexpr (std::is_same_v<Value, ColorValue>) {
                return expected == metamodel::ValueCodec::color;
            } else if constexpr (std::is_same_v<Value, FontValue>) {
                return expected == metamodel::ValueCodec::font;
            } else if constexpr (std::is_same_v<Value, ShortcutValue>) {
                return expected == metamodel::ValueCodec::shortcut &&
                       metamodel::find_shortcut_key(typed_value.key) != nullptr;
            } else if constexpr (std::is_same_v<Value, PictureRef>) {
                return expected == metamodel::ValueCodec::picture && typed_value.transparent_x >= -1 && typed_value.transparent_y >= -1 &&
                    (!typed_value.asset.id() || (typed_value.transparent_x == -1 && typed_value.transparent_y == -1 && !typed_value.transparent));
            } else if constexpr (std::is_same_v<Value, ControlRef>) {
                return expected == metamodel::ValueCodec::control_reference ||
                       expected == metamodel::ValueCodec::action_source_reference ||
                       expected == metamodel::ValueCodec::context_menu_reference;
            } else if constexpr (std::is_same_v<Value, PageRef>) {
                return expected == metamodel::ValueCodec::page_reference;
            } else if constexpr (std::is_same_v<Value, CommandBarButtonRef>) {
                return expected == metamodel::ValueCodec::context_menu_reference;
            } else if constexpr (std::is_same_v<Value, ChartCollectionRef>) {
                return (expected == metamodel::ValueCodec::chart_series_collection && typed_value.kind == ChartCollectionKind::series) ||
                    (expected == metamodel::ValueCodec::chart_points_collection && typed_value.kind == ChartCollectionKind::points) ||
                    (expected == metamodel::ValueCodec::chart_gauge_quality_bands && typed_value.kind == ChartCollectionKind::gauge_quality_bands);
            } else if constexpr (std::is_same_v<Value, FormItemCollectionRef>) {
                return (expected == metamodel::ValueCodec::form_controls && typed_value.kind == FormItemCollectionKind::controls) ||
                    (expected == metamodel::ValueCodec::panel_pages && typed_value.kind == FormItemCollectionKind::pages);
            } else if constexpr (std::is_same_v<Value, ValueListRef>) {
                return expected == metamodel::ValueCodec::value_list_reference && typed_value.get();
            } else if constexpr (std::is_same_v<Value, ValueListItemRef>) {
                return expected == metamodel::ValueCodec::value_list_item_reference && typed_value.get();
            } else if constexpr (std::is_same_v<Value, TableColumnsRef>) {
                return expected == metamodel::ValueCodec::table_columns;
            } else if constexpr (std::is_same_v<Value, CalendarSelectedDatesRef>) {
                return expected == metamodel::ValueCodec::calendar_selected_dates;
            } else if constexpr (std::is_same_v<Value, ChartSeriesRef>) {
                return expected == metamodel::ValueCodec::chart_series_reference;
            } else if constexpr (std::is_same_v<Value, ChartPointRef>) {
                return expected == metamodel::ValueCodec::chart_point_reference;
            } else if constexpr (std::is_same_v<Value, FormRef>) {
                return expected == metamodel::ValueCodec::action_source_reference || expected == metamodel::ValueCodec::form_reference;
            } else if constexpr (std::is_same_v<Value, AttributeRef>) {
                return expected == metamodel::ValueCodec::attribute_reference;
            } else if constexpr (std::is_same_v<Value, CommandRef>) {
                return expected == metamodel::ValueCodec::command_reference;
            }
            return false;
        },
        value);
}

bool property_api_enumeration_matches(
    const metamodel::PropertyDescriptor& descriptor,
    const EnumerationValue& value
) noexcept {
    if (descriptor.value_codec != metamodel::ValueCodec::enumeration) return false;
    if (!descriptor.enumeration_type.empty())
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.surface == metamodel::PropertySurface::panel_placement && descriptor.api_name == "Collapse")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "EnterKeyBehavior")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "SizeChange")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "ChangeWindowAppearanceMode")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "WindowLocation")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "WindowState")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "WindowAppearanceMode")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.owner == metamodel::DescriptorOwner::form && descriptor.api_name == "WindowDockLocation")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.control_kind == ControlKind::geographical_schema_field && descriptor.api_name == "ScaleKeeping")
        return property_value_matches(descriptor, PropertyValue{value});
    if (descriptor.control_kind == ControlKind::gantt_chart && descriptor.api_name == "PeriodicVariantUnit")
        return property_value_matches(descriptor, PropertyValue{value});
    if ((descriptor.control_kind == ControlKind::chart &&
            (descriptor.api_name == "ChartType" || std::ranges::find(detail::chart_enum_specs, descriptor.api_name,
                &detail::ChartEnumSpec::property) != detail::chart_enum_specs.end())) ||
        (descriptor.control_kind == ControlKind::pivot_chart && descriptor.api_name == "PivotChartType") ||
        (descriptor.control_kind == ControlKind::table &&
            std::ranges::find(detail::table_enum_specs, descriptor.api_name, &detail::ControlEnumSpec::property) != detail::table_enum_specs.end()) ||
        (descriptor.control_kind == ControlKind::spreadsheet_document_field && descriptor.api_name == "ShowSelection") ||
        (descriptor.control_kind == ControlKind::panel && descriptor.api_name == "ShowTabs") ||
        (descriptor.control_kind == ControlKind::input_field && descriptor.api_name == "IncompleteChoiceMode") ||
        (descriptor.control_kind == ControlKind::command_bar &&
         (descriptor.api_name == "ButtonsAlignment" || descriptor.api_name == "Orientation")) ||
        ((descriptor.control_kind == ControlKind::check_box || descriptor.control_kind == ControlKind::radio_button) &&
         (descriptor.api_name == "HorizontalAlign" || descriptor.api_name == "VerticalAlign" || descriptor.api_name == "TitleLocation")) ||
        (descriptor.control_kind == ControlKind::label_decoration && descriptor.api_name == "ScrollingText") ||
        (descriptor.control_kind == ControlKind::panel && descriptor.api_name == "PanelPictureLocation") ||
        (descriptor.control_kind == ControlKind::label_decoration && descriptor.api_name == "LabelPictureLocation") ||
        ((descriptor.control_kind == ControlKind::picture_decoration || descriptor.control_kind == ControlKind::label_decoration || descriptor.control_kind == ControlKind::panel) && descriptor.api_name == "PictureSize") ||
        (descriptor.control_kind == ControlKind::calendar_field && descriptor.api_name == "SelectionMode") ||
        (descriptor.control_kind == ControlKind::progress_bar &&
         (descriptor.api_name == "Orientation" || descriptor.api_name == "ShowStyle")) ||
        (descriptor.control_kind == ControlKind::track_bar &&
         (descriptor.api_name == "Orientation" || descriptor.api_name == "MarkingAppearance"))) {
        return property_value_matches(descriptor, PropertyValue{value});
    }
    if (descriptor.api_name == "HorizontalAlign") {
        return value.type_name == "HorizontalAlign" &&
            (value.member == "Left" || value.member == "Center" || value.member == "Right" ||
             value.member == "Justify" || value.member == "Auto");
    }
    if (descriptor.api_name == "VerticalAlign") {
        return value.type_name == "VerticalAlign" &&
            (value.member == "Top" || value.member == "Center" || value.member == "Bottom");
    }
    if (descriptor.control_kind == ControlKind::button) {
        if (descriptor.api_name == "PictureLocation")
            return value.type_name == "PictureLocation" && (value.member == "Left" || value.member == "Right");
        if (descriptor.api_name == "PictureSize")
            return value.type_name == "PictureSize" &&
                (value.member == "RealSize" || value.member == "Stretch" || value.member == "Proportionally" ||
                 value.member == "Tile" || value.member == "AutoSize" || value.member == "ByFontSize");
        if (descriptor.api_name == "MenuMode")
            return value.type_name == "MenuMode" &&
                (value.member == "DontUse" || value.member == "Use" || value.member == "UseExtra");
    }
    if ((descriptor.control_kind == ControlKind::html_document_field ||
         descriptor.control_kind == ControlKind::geographical_schema_field ||
         descriptor.control_kind == ControlKind::graphical_schema_field) && descriptor.api_name == "Output")
        return value.type_name == "Output" &&
            (value.member == "Auto" || value.member == "Enable" || value.member == "Disable");
    if (descriptor.control_kind == ControlKind::splitter && descriptor.api_name == "Orientation")
        return value.type_name == "Orientation" &&
            (value.member == "Auto" || value.member == "Horizontal" || value.member == "Vertical");
    if (descriptor.control_kind == ControlKind::dendrogram &&
        descriptor.api_name == "Orientation") {
        return value.type_name == "DendrogramOrientation" &&
            (value.member == "Up" || value.member == "Down");
    }
    return false;
}

bool submenu_reference_resolves(const OrdinaryFormDocument& document, const CommandBarButtonRef& reference,
    std::optional<ObjectId> source_id = std::nullopt) noexcept {
    if (reference.collection_identity) return false;
    if (reference.source) {
        if (reference.path.empty() || source_id) return false;
        source_id = reference.source;
    }
    const auto* owner = document.find_control(reference.owner.id());
    if (owner == nullptr || (!source_id && reference.path.empty())) return false;
    const auto* bar = std::get_if<CommandBarPayload>(&owner->payload);
    if (bar == nullptr) return false;
    const auto* items = &bar->buttons;
    if (source_id) {
        const auto source = std::ranges::find(bar->command_sources, *source_id, &CommandSource::id);
        if (source == bar->command_sources.end()) return false;
        if (reference.path.empty())
            return source->standard_context || source->buttons_state.platform_group.has_value();
        items = &source->buttons;
    }
    for (const auto& name : reference.path) {
        if (name.empty()) return false;
        const auto match = std::ranges::find(*items, name, &CommandBarButton::name);
        if (match == items->end() || match->type != CommandBarButtonKind::submenu) return false;
        items = &match->buttons;
        if (match->command_source) {
            const auto source = std::ranges::find(bar->command_sources, *match->command_source, &CommandSource::id);
            if (source == bar->command_sources.end()) return false;
            items = &source->buttons;
        }
    }
    return true;
}

bool context_menu_reference_valid(const OrdinaryFormDocument& document, const CommandBarButtonRef& reference) noexcept {
    if (!reference.collection_identity) return submenu_reference_resolves(document, reference);
    const auto& identity = *reference.collection_identity;
    const auto* owner = document.find_control(reference.owner.id());
    return owner && owner->kind() == ControlKind::command_bar && reference.path.empty() && !reference.source &&
        !identity.is_null && identity.object_id > 0 && identity.object_id <= std::numeric_limits<std::uint32_t>::max() &&
        canonical_nonzero_uuid(identity.uuid.canonical);
}

bool valid_typed_uuid(std::string_view uuid) noexcept;

bool valid_named_picture_reference(const PictureRef& picture) noexcept {
    if (picture.asset.id() || picture.transparent_x < -1 || picture.transparent_y < -1) return false;
    if (picture.resource)
        return !picture.standard_name && !picture.common_picture && picture.resource->has_platform_uri();
    if (picture.common_picture)
        return !picture.standard_name && valid_typed_uuid(picture.common_picture->canonical) &&
            picture.common_picture->canonical != "00000000-0000-0000-0000-000000000000";
    return picture.standard_name && metamodel::find_standard_picture(picture.standard_name->value);
}

bool property_value_references_resolve(
    const OrdinaryFormDocument& document,
    const PropertyValue& value) noexcept {
    return std::visit(
        [&document](const auto& typed_value) {
            using Value = std::remove_cvref_t<decltype(typed_value)>;
            if constexpr (std::is_same_v<Value, ControlRef>) {
                return document.find_control(typed_value.id()) != nullptr;
            } else if constexpr (std::is_same_v<Value, PageRef>) {
                return document.find_page(typed_value.id()) != nullptr;
            } else if constexpr (std::is_same_v<Value, CalendarSelectedDatesRef>) {
                const auto* control = document.find_control(typed_value.owner);
                return control && control->kind() == ControlKind::calendar_field;
            } else if constexpr (std::is_same_v<Value, CommandBarButtonRef>) {
                return context_menu_reference_valid(document, typed_value);
            } else if constexpr (std::is_same_v<Value, FormRef>) {
                return typed_value.id() == document.form().id;
            } else if constexpr (std::is_same_v<Value, AttributeRef>) {
                return typed_value.has_value() && document.find_attribute(typed_value.id()) != nullptr;
            } else if constexpr (std::is_same_v<Value, CommandRef>) {
                return document.find_command(typed_value.id()) != nullptr;
            } else if constexpr (std::is_same_v<Value, PictureRef>) {
                if (typed_value.has_named_target()) return valid_named_picture_reference(typed_value);
                return static_cast<bool>(typed_value.asset.id()) &&
                    document.find_asset(typed_value.asset.id()) != nullptr;
            }
            return true;
        },
        value);
}

bool is_typed_collection_property(const metamodel::PropertyDescriptor& descriptor) noexcept {
    using metamodel::ValueCodec;
    return descriptor.value_kind == metamodel::ValueKind::collection ||
        descriptor.value_codec == ValueCodec::command_bar_buttons ||
        descriptor.value_codec == ValueCodec::owned_panel ||
        descriptor.value_codec == ValueCodec::form_controls ||
        descriptor.value_codec == ValueCodec::panel_pages ||
        descriptor.value_codec == ValueCodec::chart_plot_area ||
        descriptor.value_codec == ValueCodec::chart_title_area ||
        descriptor.value_codec == ValueCodec::chart_legend_area ||
        descriptor.value_codec == ValueCodec::chart_gauge_quality_bands ||
        (descriptor.control_kind == ControlKind::chart && descriptor.api_name == "SummarySeries") ||
        descriptor.value_codec == ValueCodec::dendrogram_items ||
        descriptor.value_codec == ValueCodec::dendrogram_links;
}

std::optional<PropertyValue> materialize_default(
    const metamodel::PropertyDescriptor& descriptor) {
    using metamodel::DefaultKind;
    const auto& value = descriptor.default_value;
    switch (value.kind) {
        case DefaultKind::undefined:
            if (value.canonical == "undefined") return PropertyValue{UndefinedValue{}};
            return std::nullopt;
        case DefaultKind::boolean:
            if (value.canonical == "true") return PropertyValue{true};
            if (value.canonical == "false") return PropertyValue{false};
            return std::nullopt;
        case DefaultKind::integer: {
            std::int64_t parsed = 0;
            const auto [end, error] = std::from_chars(
                value.canonical.data(), value.canonical.data() + value.canonical.size(), parsed);
            if (error == std::errc{} && end == value.canonical.data() + value.canonical.size()) {
                return PropertyValue{parsed};
            }
            return std::nullopt;
        }
        case DefaultKind::decimal:
            if (!value.canonical.empty()) return PropertyValue{DecimalValue{std::string(value.canonical)}};
            return std::nullopt;
        case DefaultKind::string:
            if (descriptor.value_codec == metamodel::ValueCodec::string ||
                descriptor.value_codec == metamodel::ValueCodec::localized_text) {
                return PropertyValue{std::string(value.canonical)};
            }
            return std::nullopt;
        case DefaultKind::color:
            if (value.canonical == "automatic") return PropertyValue{ColorValue{}};
            if (value.canonical.starts_with("RGB(") && value.canonical.ends_with(')')) {
                std::array<std::uint8_t, 3> components{};
                std::size_t count = 0;
                const auto rgb = value.canonical.substr(4, value.canonical.size() - 5);
                for (const auto part : std::views::split(rgb, ',')) {
                    if (part.empty() || count == components.size()) return std::nullopt;
                    const auto* const last = part.data() + part.size();
                    unsigned component = 0;
                    const auto [end, error] = std::from_chars(part.data(), last, component);
                    if (error != std::errc{} || end != last || component > 255) return std::nullopt;
                    components[count++] = static_cast<std::uint8_t>(component);
                }
                if (count != components.size()) return std::nullopt;
                ColorValue color;
                color.kind = ColorKind::absolute;
                color.red = components[0]; color.green = components[1]; color.blue = components[2];
                return PropertyValue{color};
            }
            if (value.canonical == "StyleColors.ButtonTextColor" ||
                value.canonical == "StyleColors.ButtonBackColor" ||
                value.canonical == "StyleColors.FormBackColor" ||
                value.canonical == "StyleColors.FormTextColor" ||
                value.canonical == "StyleColors.ButtonBorderColor" ||
                value.canonical == "StyleColors.BorderColor" ||
                value.canonical == "StyleColors.SpecialTextColor" ||
                value.canonical == "StyleColors.FieldSelectionBackColor" ||
                value.canonical == "StyleColors.FieldSelectedTextColor" ||
                value.canonical == "StyleColors.FieldAlternativeBackColor") {
                ColorValue color;
                color.kind = ColorKind::style_reference;
                color.style = QualifiedName{std::string(value.canonical)};
                return PropertyValue{color};
            }
            return std::nullopt;
        case DefaultKind::font:
            if (value.canonical == "automatic") return PropertyValue{FontValue{}};
            if (value.canonical == "StyleFonts.TextFont") {
                FontValue font;
                font.kind = FontKind::style_reference;
                font.style = QualifiedName{"StyleFonts.TextFont"};
                return PropertyValue{font};
            }
            if (value.canonical == "automatic,bold=true") {
                FontValue font;
                font.bold = true;
                return PropertyValue{font};
            }
            return std::nullopt;
        case DefaultKind::enumeration: {
            const auto separator = value.canonical.find('.');
            if (value.canonical.empty() || separator == 0 ||
                (separator != std::string_view::npos && separator + 1 == value.canonical.size())) return std::nullopt;
            const auto type_name = separator == std::string_view::npos
                ? descriptor.api_name : value.canonical.substr(0, separator);
            const auto member = separator == std::string_view::npos
                ? value.canonical : value.canonical.substr(separator + 1);
            EnumerationValue parsed{std::string(type_name), std::string(member)};
            if (!property_api_enumeration_matches(descriptor, parsed)) return std::nullopt;
            return PropertyValue{std::move(parsed)};
        }
        case DefaultKind::border:
            if (value.canonical == "WithoutBorder:0") return PropertyValue{BorderValue{}};
            if (value.canonical == "WithoutBorder:1") {
                BorderValue border;
                border.width = 1;
                return PropertyValue{border};
            }
            if (value.canonical == "Single:1") {
                BorderValue border;
                border.border_type = ControlBorderType::single;
                border.width = 1;
                return PropertyValue{border};
            }
            if (value.canonical == "Rounded:1") {
                BorderValue border;
                border.border_type = ControlBorderType::rounded;
                border.width = 1;
                return PropertyValue{border};
            }
            if (value.canonical == "StyleBorders.ControlBorder") {
                BorderValue border;
                border.kind = BorderKind::style_reference;
                border.style = QualifiedName{std::string(value.canonical)};
                return PropertyValue{border};
            }
            return std::nullopt;
        case DefaultKind::shortcut:
            if (value.canonical == "None") return PropertyValue{ShortcutValue{}};
            return std::nullopt;
        case DefaultKind::uuid:
            return PropertyValue{UuidValue{std::string(value.canonical)}};
        case DefaultKind::empty_value_list:
            return PropertyValue{ValueListValue{}};
        case DefaultKind::style:
            if (value.canonical == "auto" && descriptor.value_codec == metamodel::ValueCodec::style)
                return PropertyValue{StyleValue{}};
            return std::nullopt;
        case DefaultKind::unknown:
        case DefaultKind::none:
            return std::nullopt;
    }
    return std::nullopt;
}

bool canonical_chart_decimal(std::string_view value) {
    if (value.empty()) return false;
    if (value.front() == '-') value.remove_prefix(1);
    if (value.empty()) return false;
    const auto point = value.find('.');
    if (point != std::string_view::npos && value.find('.', point + 1) != std::string_view::npos) return false;
    const auto integer = point == std::string_view::npos ? value : value.substr(0, point);
    const auto fraction = point == std::string_view::npos ? std::string_view{} : value.substr(point + 1);
    const auto digits = [](std::string_view part) {
        return std::ranges::all_of(part, [](unsigned char c) { return c >= '0' && c <= '9'; });
    };
    if ((!integer.empty() && !digits(integer)) || (!fraction.empty() && !digits(fraction)) ||
        (integer.empty() && fraction.empty())) return false;
    if (integer.size() > 1 && integer.front() == '0') return false;
    if (!fraction.empty() && fraction.back() == '0') return false;
    if (fraction.empty() && point != std::string_view::npos) return false;
    return !(value == "-0");
}

struct PlacementControlGroup {
    OrdinaryFormDocument::ObjectKey owner;
    std::vector<ObjectId> controls;
};

std::optional<PlacementControlGroup> placement_control_group(const OrdinaryFormDocument& document, ObjectId target) {
    struct Owner {
        const std::vector<ChildItemRef>* children = nullptr;
        const ControlNode* control = nullptr;
        const Page* page = nullptr;
    };
    struct Ownership { Owner owner; std::size_t count = 0; };
    std::unordered_map<std::uint64_t, Ownership> control_owners;
    std::unordered_map<std::uint64_t, Ownership> page_owners;
    const auto index_owner = [&](Owner owner) {
        for (const auto& item : *owner.children) {
            const auto* control = std::get_if<ControlRef>(&item);
            const auto id = control ? control->id() : std::get<PageRef>(item).id();
            auto& entry = (control ? control_owners : page_owners)[id.value()];
            entry.owner = owner;
            ++entry.count;
        }
    };
    index_owner(Owner{&document.form().children});
    for (const auto& control : document.collections().controls) index_owner(Owner{&control.children, &control});
    for (const auto& page : document.collections().pages) index_owner(Owner{&page.children, nullptr, &page});
    const auto find_owner = [&](const ChildItemRef& reference) -> std::optional<Owner> {
        const auto* control = std::get_if<ControlRef>(&reference);
        const auto id = control ? control->id() : std::get<PageRef>(reference).id();
        const auto& owners = control ? control_owners : page_owners;
        const auto found = owners.find(id.value());
        if (found == owners.end() || found->second.count != 1) return std::nullopt;
        return found->second.owner;
    };
    const auto owner = find_owner(ControlRef{target});
    if (!owner) return std::nullopt;
    const ControlNode* panel = owner->control;
    if (owner->page) {
        const auto page_owner = find_owner(PageRef{owner->page->id});
        if (!page_owner || page_owner->page ||
            (page_owner->control && page_owner->control->kind() != ControlKind::panel)) return std::nullopt;
        panel = page_owner->control;
    }
    bool shared_pages = false;
    if (!panel || panel->kind() == ControlKind::panel) {
        const auto& properties = panel ? panel->properties() : document.form().panel.properties;
        const auto* separate = properties.find(PropertyId::from_name("SeparateByPage"));
        if (separate) {
            const auto* boolean = std::get_if<bool>(&separate->value);
            if (!boolean) return std::nullopt;
            shared_pages = !*boolean;
        }
    } else if (panel && metamodel::descriptor_for(panel->kind()).child_policy == metamodel::ChildPolicy::forbidden) {
        return std::nullopt;
    }
    std::vector<ObjectId> result;
    const auto collect = [&](const Owner& group_owner) {
        for (const auto& child : *group_owner.children) {
            const auto* reference = std::get_if<ControlRef>(&child);
            if (!reference) continue;
            const auto resolved_owner = find_owner(child);
            if (!document.find_control(reference->id()) || !resolved_owner ||
                resolved_owner->children != group_owner.children) return false;
            result.push_back(reference->id());
        }
        return true;
    };
    if (shared_pages) {
        const auto& children = panel ? panel->children : document.form().children;
        if (!collect(Owner{&children, panel})) return std::nullopt;
        for (const auto& child : children) {
            const auto* reference = std::get_if<PageRef>(&child);
            if (!reference) continue;
            const auto* page = document.find_page(reference->id());
            const auto page_owner = find_owner(child);
            if (!page || !page_owner || page_owner->control != panel ||
                !collect(Owner{&page->children, nullptr, page})) return std::nullopt;
        }
    } else if (!collect(*owner)) return std::nullopt;
    const auto key = !shared_pages && owner->page
        ? OrdinaryFormDocument::ObjectKey{ObjectCategory::page, owner->page->id}
        : panel ? OrdinaryFormDocument::ObjectKey{ObjectCategory::control, panel->id}
                : OrdinaryFormDocument::ObjectKey{ObjectCategory::form, document.form().id};
    return PlacementControlGroup{key, std::move(result)};
}

struct TabOrderGroup {
    std::vector<ObjectId> ids;
    std::vector<std::int32_t> orders;
    std::size_t target_index = 0;
};

std::optional<TabOrderGroup> tab_order_group(const OrdinaryFormDocument& document, ObjectId target) {
    auto placement = placement_control_group(document, target);
    if (!placement || placement->controls.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
        return std::nullopt;
    const auto found = std::ranges::find(placement->controls, target);
    if (found == placement->controls.end()) return std::nullopt;
    TabOrderGroup group;
    group.target_index = static_cast<std::size_t>(found - placement->controls.begin());
    group.ids = std::move(placement->controls);
    for (std::size_t index = 0; index < group.ids.size(); ++index) {
        const auto* control = document.find_control(group.ids[index]);
        if (!control) return std::nullopt;
        const auto& property = control->position.tab_order;
        const auto value = property.is_explicit() ? property.value() : std::optional<std::int32_t>{static_cast<std::int32_t>(index + 1)};
        if (!value || *value <= 0) return std::nullopt;
        group.orders.push_back(*value);
    }
    return group;
}

using PositionPropertyRef = std::variant<Property<std::int32_t>*, Property<bool>*>;
using ConstPositionPropertyRef = std::variant<const Property<std::int32_t>*, const Property<bool>*>;

std::optional<PositionPropertyRef> find_position_property(Position& position, std::string_view name) {
    if (name == "Left") return PositionPropertyRef{&position.left};
    if (name == "Top") return PositionPropertyRef{&position.top};
    if (name == "Width") return PositionPropertyRef{&position.width};
    if (name == "Height") return PositionPropertyRef{&position.height};
    if (name == "Visible") return PositionPropertyRef{&position.visible};
    return std::nullopt;
}

std::optional<ConstPositionPropertyRef> find_position_property(
    const Position& position, std::string_view name) {
    if (name == "Left") return ConstPositionPropertyRef{&position.left};
    if (name == "Top") return ConstPositionPropertyRef{&position.top};
    if (name == "Width") return ConstPositionPropertyRef{&position.width};
    if (name == "Height") return ConstPositionPropertyRef{&position.height};
    if (name == "Visible") return ConstPositionPropertyRef{&position.visible};
    return std::nullopt;
}

bool valid_typed_uuid(std::string_view uuid) noexcept {
    if (uuid.size() != 36) return false;
    for (std::size_t index = 0; index < uuid.size(); ++index) {
        const char character = uuid[index];
        if (index == 8 || index == 13 || index == 18 || index == 23) {
            if (character != '-') return false;
        } else if (!((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f'))) return false;
    }
    return true;
}

bool valid_typed_utf8(std::string_view name) noexcept {
    for (std::size_t offset = 0; offset < name.size();) {
        const auto first = static_cast<unsigned char>(name[offset++]);
        if (first < 0x80) continue;
        std::uint32_t code_point = 0;
        std::size_t remaining = 0;
        std::uint32_t minimum = 0;
        if (first >= 0xc2 && first <= 0xdf) { code_point = first & 0x1f; remaining = 1; minimum = 0x80; }
        else if (first >= 0xe0 && first <= 0xef) { code_point = first & 0x0f; remaining = 2; minimum = 0x800; }
        else if (first >= 0xf0 && first <= 0xf4) { code_point = first & 0x07; remaining = 3; minimum = 0x10000; }
        else return false;
        if (remaining > name.size() - offset) return false;
        while (remaining-- != 0) {
            const auto next = static_cast<unsigned char>(name[offset++]);
            if ((next & 0xc0) != 0x80) return false;
            code_point = (code_point << 6) | (next & 0x3f);
        }
        if (code_point < minimum || code_point > 0x10ffff || (code_point >= 0xd800 && code_point <= 0xdfff)) return false;
    }
    return true;
}


bool validate_typed_description(const TypeDomainPatternValue& value, TypedValueBudget& budget) {
    if (value.entries.size() > max_typed_value_nodes - budget.nodes) return false;
    budget.nodes += value.entries.size();
    return storage::value_codec::decode_type_domain(storage::value_codec::encode_type_domain(value)) == value;
}

bool validate_typed_value_node(const PropertyValue& value, TypedValueBudget& budget, std::size_t depth);

bool validate_value_list_contents(const ValueListValue& value, TypedValueBudget& budget, std::size_t depth) {
    if (value.available_values.size() > 1 || value.items.size() > (max_typed_value_nodes - budget.nodes) / 3) return false;
    const auto minimum_item_nodes = value.items.size() * 3;
    (void)value.effective_last_assigned_id();
    if (value.value_type.entries.size() > max_typed_value_nodes - budget.nodes - minimum_item_nodes ||
        !validate_typed_description(value.value_type, budget)) return false;
    std::set<std::uint64_t> ids;
    for (const auto& item : value.items) {
        if (depth + 2 > max_typed_value_depth || budget.nodes >= max_typed_value_nodes || !ids.insert(item.id).second) return false;
        ++budget.nodes;
        const auto* formatted = std::get_if<FormattedStringValue>(&item.presentation);
        if (!std::holds_alternative<std::string>(item.presentation) &&
            !(formatted && formatted->formatted && std::holds_alternative<std::string>(formatted->value))) return false;
        if (!validate_typed_value_node(item.value, budget, depth + 2) ||
            !validate_typed_value_node(item.presentation, budget, depth + 2)) return false;
        if (item.picture) {
            if (budget.nodes >= max_typed_value_nodes || !valid_named_picture_reference(*item.picture)) return false;
            ++budget.nodes;
        }
    }
    for (const auto& available : value.available_values) {
        if (depth >= max_typed_value_depth || budget.nodes >= max_typed_value_nodes) return false;
        ++budget.nodes;
        if (!validate_value_list_contents(available, budget, depth + 1)) return false;
    }
    return true;
}

bool validate_typed_value_node(const PropertyValue& value, TypedValueBudget& budget, std::size_t depth) {
    if (depth > max_typed_value_depth || budget.nodes >= max_typed_value_nodes) return false;
    ++budget.nodes;
    return std::visit([&](const auto& item) -> bool {
        using Value = std::remove_cvref_t<decltype(item)>;
        if constexpr (std::is_same_v<Value, UndefinedValue> || std::is_same_v<Value, NullValue> ||
            std::is_same_v<Value, bool> || std::is_same_v<Value, std::int64_t>) return true;
        else if constexpr (std::is_same_v<Value, std::string>) return valid_typed_utf8(item);
        else if constexpr (std::is_same_v<Value, FormattedStringValue>) {
            const auto* text = std::get_if<std::string>(&item.value);
            return text && valid_typed_utf8(*text);
        }
        else if constexpr (std::is_same_v<Value, DecimalValue>) return storage::value_codec::canonical_decimal(item.canonical) == item.canonical;
        else if constexpr (std::is_same_v<Value, DateValue>) {
            (void)storage::value_codec::date_to_platform(item.canonical);
            return true;
        } else if constexpr (std::is_same_v<Value, UuidValue>) return valid_typed_uuid(item.canonical);
        else if constexpr (std::is_same_v<Value, EnumerationReferenceValue>)
            return canonical_nonzero_uuid(item.type_uuid.canonical) &&
                (!item.value_uuid || canonical_nonzero_uuid(item.value_uuid->canonical));
        else if constexpr (std::is_same_v<Value, PlatformTypeValue>) {
            const auto types = metamodel::platform_value_type_descriptors();
            return std::ranges::find(types, item.name, &metamodel::PlatformValueTypeDescriptor::name) != types.end();
        } else if constexpr (std::is_same_v<Value, ColorValue>) {
            if (item.alpha != 255) return false;
            if (item.kind == ColorKind::absolute) return std::holds_alternative<std::monostate>(item.style);
            if (item.red != 0 || item.green != 0 || item.blue != 0) return false;
            if (item.kind == ColorKind::automatic) return std::holds_alternative<std::monostate>(item.style);
            const auto* name = std::get_if<QualifiedName>(&item.style);
            return item.kind == ColorKind::style_reference && name && metamodel::find_named_color(name->value);
        } else if constexpr (std::is_same_v<Value, FontValue>) {
            (void)storage::value_codec::encode_font(item);
            return true;
        } else if constexpr (std::is_same_v<Value, BorderValue>) {
            if (!valid_border_value(item)) return false;
            if (item.kind == BorderKind::absolute) return true;
            const auto* name = std::get_if<QualifiedName>(&item.style);
            return name && name->value == "StyleBorders.ControlBorder";
        } else if constexpr (std::is_same_v<Value, TypeDomainPatternValue>) {
            return validate_typed_description(item, budget);
        } else if constexpr (std::is_same_v<Value, ValueListValue>) {
            return validate_value_list_contents(item, budget, depth);
        } else if constexpr (std::is_same_v<Value, ArrayValue>) {
            if (item.items.size() > max_typed_value_nodes - budget.nodes) return false;
            for (const auto& child : item.items)
                if (!validate_typed_value_node(child, budget, depth + 1)) return false;
            return true;
        } else if constexpr (std::is_same_v<Value, StructureValue>) {
            if (item.fields.size() > max_typed_value_nodes - budget.nodes) return false;
            std::set<std::string> names;
            for (const auto& field : item.fields) {
                if (field.name.empty() || !valid_typed_utf8(field.name) || !names.insert(field.name).second || !validate_typed_value_node(field.value, budget, depth + 1)) return false;
            }
            return true;
        } else if constexpr (std::is_same_v<Value, MapValue>) {
            if (item.entries.size() > (max_typed_value_nodes - budget.nodes) / 2) return false;
            std::set<std::string> keys;
            for (const auto& entry : item.entries) {
                if (!validate_typed_value_node(entry.key, budget, depth + 1)) return false;
                const auto key = typed_map_key(entry.key);
                if (!key || !keys.insert(*key).second || !validate_typed_value_node(entry.value, budget, depth + 1)) return false;
            }
            return true;
        } else return false;
    }, value);
}

}  // namespace

std::optional<std::string> typed_map_key(const PropertyValue& value) {
    return std::visit([](const auto& item) -> std::optional<std::string> {
        using Value = std::remove_cvref_t<decltype(item)>;
        if constexpr (std::is_same_v<Value, UndefinedValue>) return "U";
        else if constexpr (std::is_same_v<Value, NullValue>) return "L";
        else if constexpr (std::is_same_v<Value, bool>) return item ? "B1" : "B0";
        else if constexpr (std::is_same_v<Value, std::int64_t>) return "N" + std::to_string(item);
        else if constexpr (std::is_same_v<Value, DecimalValue>) return "N" + item.canonical;
        else if constexpr (std::is_same_v<Value, std::string>) return "S" + item;
        else if constexpr (std::is_same_v<Value, DateValue>) return "D" + item.canonical;
        else if constexpr (std::is_same_v<Value, UuidValue>) return "#" + item.canonical;
        else if constexpr (std::is_same_v<Value, EnumerationReferenceValue>)
            return "E" + item.type_uuid.canonical + "/" +
                (item.value_uuid ? item.value_uuid->canonical : std::string{});
        else if constexpr (std::is_same_v<Value, PlatformTypeValue>) return "T" + item.name;
        else return std::nullopt;
    }, value);
}

bool operator==(const MapValue& left, const MapValue& right) {
    if (left.fixed != right.fixed || left.entries.size() != right.entries.size()) return false;
    const auto index_entries = [](const MapValue& value, std::map<std::string, const PropertyValue*>& index) {
        for (const auto& entry : value.entries) {
            const auto key = typed_map_key(entry.key);
            TypedValueBudget budget;
            if (!key || !validate_typed_value(entry.key, budget) || !index.emplace(*key, &entry.value).second) return false;
        }
        return true;
    };
    std::map<std::string, const PropertyValue*> left_index, right_index;
    if (!index_entries(left, left_index) || !index_entries(right, right_index)) return false;
    auto right_entry = right_index.begin();
    for (const auto& [key, value] : left_index) {
        if (key != right_entry->first || *value != *right_entry->second) return false;
        ++right_entry;
    }
    return true;
}

bool validate_typed_value(const PropertyValue& value, TypedValueBudget& budget) noexcept {
    try {
        return validate_typed_value_node(value, budget, 0);
    } catch (...) {
        return false;
    }
}

RuntimeValueValidation validate_runtime_value(const PropertyValue& value) noexcept {
    if (value.valueless_by_exception()) return RuntimeValueValidation::invalid;
    return std::visit([&](const auto& item) -> RuntimeValueValidation {
        using Value = std::remove_cvref_t<decltype(item)>;
        if constexpr (std::is_same_v<Value, RuntimeCollectionRef>)
            return item.valid() ? RuntimeValueValidation::valid : RuntimeValueValidation::invalid;
        else if constexpr (std::is_same_v<Value, ValueListRef>)
            return item.get() ? RuntimeValueValidation::valid : RuntimeValueValidation::invalid;
        else if constexpr (std::is_same_v<Value, EnumerationValue>)
            return !item.type_name.empty() && !item.member.empty() && valid_typed_utf8(item.type_name) &&
                valid_typed_utf8(item.member) ? RuntimeValueValidation::valid : RuntimeValueValidation::invalid;
        else if constexpr (std::is_same_v<Value, UndefinedValue> || std::is_same_v<Value, NullValue> ||
            std::is_same_v<Value, bool> || std::is_same_v<Value, std::int64_t> ||
            std::is_same_v<Value, DecimalValue> || std::is_same_v<Value, std::string> ||
            std::is_same_v<Value, FormattedStringValue> || std::is_same_v<Value, DateValue> ||
            std::is_same_v<Value, UuidValue> || std::is_same_v<Value, EnumerationReferenceValue> ||
            std::is_same_v<Value, PlatformTypeValue> ||
            std::is_same_v<Value, ColorValue> || std::is_same_v<Value, FontValue> ||
            std::is_same_v<Value, BorderValue> || std::is_same_v<Value, TypeDomainPatternValue>) {
            TypedValueBudget budget;
            return validate_typed_value(value, budget) ? RuntimeValueValidation::valid : RuntimeValueValidation::invalid;
        } else return RuntimeValueValidation::unsupported;
    }, value);
}

struct ValueListRef::ItemIdentity {
    std::uint64_t id = 0;
    std::shared_ptr<const ValueListItem> payload;
};

struct ValueListRef::IdentityState {
    std::unordered_map<std::uint64_t, std::shared_ptr<ItemIdentity>> items;
};

std::optional<ValueListRef> ValueListRef::create(const ValueListValue& value) {
    try {
        TypedValueBudget budget{1};
        if (!validate_value_list_contents(value, budget, 0)) return std::nullopt;
    } catch (const std::exception&) { return std::nullopt; }
    ValueListRef result;
    result.value_ = std::make_shared<ValueListValue>(value);
    result.identity_state_ = std::make_shared<IdentityState>();
    return result;
}

bool ValueListRef::replace(const ValueListValue& value) const {
    if (!value_ || !identity_state_) return false;
    try {
        TypedValueBudget budget{1};
        if (!validate_value_list_contents(value, budget, 0)) return false;
    } catch (const std::exception&) { return false; }
    try {
        ValueListValue replacement = value;
        std::unordered_map<std::uint64_t, std::shared_ptr<ItemIdentity>> replacement_identities;
        replacement_identities.reserve(identity_state_->items.size());
        std::vector<std::pair<std::shared_ptr<ItemIdentity>, std::shared_ptr<const ValueListItem>>> payload_updates;
        payload_updates.reserve(identity_state_->items.size());
        for (const auto& item : value.items) {
            const auto existing = identity_state_->items.find(item.id);
            if (existing != identity_state_->items.end()) {
                auto payload = std::make_shared<ValueListItem>(item);
                replacement_identities.emplace(item.id, existing->second);
                payload_updates.emplace_back(existing->second, std::move(payload));
            }
        }
        *value_ = std::move(replacement);
        for (auto& [identity, payload] : payload_updates) identity->payload = std::move(payload);
        identity_state_->items.swap(replacement_identities);
    } catch (const std::exception&) { return false; }
    return true;
}

std::optional<ValueListItemRef> ValueListItemRef::create(ValueListRef value_list, std::uint64_t id) {
    if (!value_list.value_ || !value_list.identity_state_) return std::nullopt;
    const auto item = std::ranges::find(value_list.value_->items, id, &ValueListItem::id);
    if (item == value_list.value_->items.end()) return std::nullopt;
    auto identity = value_list.identity_state_->items.find(id);
    if (identity == value_list.identity_state_->items.end()) {
        auto payload = std::make_shared<ValueListItem>(*item);
        identity = value_list.identity_state_->items.emplace(id,
            std::make_shared<ValueListRef::ItemIdentity>(ValueListRef::ItemIdentity{id, std::move(payload)})).first;
    }
    ValueListItemRef result;
    result.value_list_ = std::move(value_list);
    result.identity_ = identity->second;
    return result;
}

std::optional<std::uint64_t> ValueListItemRef::id() const noexcept {
    return identity_ ? std::optional<std::uint64_t>{identity_->id} : std::nullopt;
}

bool ValueListItemRef::is_attached() const noexcept {
    if (!identity_ || !value_list_.value_ || !value_list_.identity_state_) return false;
    const auto identity = value_list_.identity_state_->items.find(identity_->id);
    return identity != value_list_.identity_state_->items.end() && identity->second == identity_;
}

const ValueListItem* ValueListItemRef::get() const noexcept {
    return identity_ ? identity_->payload.get() : nullptr;
}

bool operator==(const ValueListItemRef& left, const ValueListItemRef& right) noexcept {
    return left.identity_ == right.identity_;
}

const PropertyEntry* PropertySet::find(PropertyId id) const noexcept {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

PropertyEntry* PropertySet::find(PropertyId id) noexcept {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

bool PropertySet::contains(PropertyId id) const noexcept {
    return entries_.contains(id);
}

std::size_t PropertySet::size() const noexcept {
    return entries_.size();
}

bool PropertySet::empty() const noexcept {
    return entries_.empty();
}

void PropertySet::set_explicit(PropertyId id, PropertyValue value) {
    if (!id) {
        throw std::invalid_argument("ordinary-form property ID must be nonzero");
    }
    entries_.insert_or_assign(
        id,
        PropertyEntry{id, PropertyState::explicit_value, std::move(value)});
}

bool PropertySet::unset(PropertyId id) {
    return entries_.erase(id) != 0;
}

void PropertySet::clear() noexcept {
    entries_.clear();
}

ControlKind payload_kind(const ControlPayload& payload) noexcept {
    return std::visit(
        [](const auto& value) noexcept {
            using Payload = std::remove_cvref_t<decltype(value)>;
            return Payload::kind;
        },
        payload);
}

PropertySet& payload_properties(ControlPayload& payload) noexcept {
    return std::visit([](auto& value) -> PropertySet& { return value.properties; }, payload);
}

const PropertySet& payload_properties(const ControlPayload& payload) noexcept {
    return std::visit(
        [](const auto& value) -> const PropertySet& { return value.properties; },
        payload);
}

ControlNode::ControlNode(
    ObjectId object_id,
    std::string object_name,
    ControlPayload control_payload
)
    : id(object_id), name(std::move(object_name)), payload(std::move(control_payload)) {}

ControlKind ControlNode::kind() const noexcept {
    return payload_kind(payload);
}

PropertySet& ControlNode::properties() noexcept {
    return payload_properties(payload);
}

const PropertySet& ControlNode::properties() const noexcept {
    return payload_properties(payload);
}

namespace {
template<class Payload>
auto owned_chart_slot(Payload& payload) noexcept
    -> std::conditional_t<std::is_const_v<Payload>, const std::optional<ChartPayload>*, std::optional<ChartPayload>*> {
    if (auto* gantt = std::get_if<GanttChartPayload>(&payload)) return &gantt->chart;
    if (auto* dendrogram = std::get_if<DendrogramPayload>(&payload)) return &dendrogram->chart;
    if (auto* pivot = std::get_if<PivotChartPayload>(&payload)) return &pivot->chart;
    return nullptr;
}
}  // namespace

std::optional<ChartPayload>* ControlNode::owned_chart() noexcept {
    return owned_chart_slot(payload);
}

const std::optional<ChartPayload>* ControlNode::owned_chart() const noexcept {
    return owned_chart_slot(payload);
}

bool ValidationReport::has(InvariantCode code) const noexcept {
    for (const auto& violation : violations) {
        if (violation.code == code) {
            return true;
        }
    }
    return false;
}

namespace {
bool is_input_field_scalar_term(TypeDomainTerm term) noexcept {
    return term == TypeDomainTerm::string || term == TypeDomainTerm::boolean ||
        term == TypeDomainTerm::numeric || term == TypeDomainTerm::date;
}

bool is_nominal_input_type(const TypeDomainEntry& entry) noexcept {
    return entry.term == TypeDomainTerm::object && entry.type_uuid &&
        canonical_nonzero_uuid(entry.type_uuid->canonical);
}

template <typename Visitor>
bool visit_input_field_types(const TypeDomainPatternValue& type, const ::oof::MetadataContext* metadata,
    const Visitor& visit) {
    std::size_t visited = 0;
    const auto resolve = [&](const auto& self, const TypeDomainEntry& entry, std::size_t depth) -> bool {
        if (depth > ::oof::MetadataContext::max_type_set_depth ||
            ++visited > ::oof::MetadataContext::max_type_domain_entries) return false;
        if (!is_nominal_input_type(entry)) return visit(entry, nullptr, std::string_view{});
        const auto* known = metadata ? metadata->lookup_type(*entry.type_uuid) : nullptr;
        const std::string_view name = known ? known->name :
            entry.type_name ? std::string_view(entry.type_name->value) : std::string_view{};
        if (const auto* family = metamodel::input_field_controller_for_type(entry.type_uuid->canonical, name))
            return visit(entry, family, name);
        if (known && known->type_set)
            return std::ranges::all_of(known->type_set->entries, [&](const auto& member) {
                return self(self, member, depth + 1);
            });
        return visit(entry, nullptr, name);
    };
    return std::ranges::all_of(type.entries, [&](const auto& entry) { return resolve(resolve, entry, 0); });
}
}

bool input_field_defined_type_value_list(const TypeDomainPatternValue& type,
    const ::oof::MetadataContext* metadata) noexcept {
    if (type.entries.size() != 2 ||
        std::ranges::count(type.entries, TypeDomainEntry{.term = TypeDomainTerm::value_list}) != 1)
        return false;
    const auto alias = std::ranges::find(type.entries, TypeDomainTerm::object, &TypeDomainEntry::term);
    if (alias == type.entries.end() || !is_nominal_input_type(*alias)) return false;
    if (metadata) {
        const auto* declaration = metadata->lookup_type(*alias->type_uuid);
        return declaration && declaration->name.starts_with("DefinedType.") && declaration->type_set &&
            declaration->type_set->entries.size() == 1 &&
            declaration->type_set->entries.front().term == TypeDomainTerm::string;
    }
    // A detached source can preserve this nominal domain when its scalar controller is explicit.
    return !alias->type_name || alias->type_name->value.starts_with("DefinedType.");
}

bool input_field_type_has_scalar(const TypeDomainPatternValue& type, const ::oof::MetadataContext* metadata,
    bool allow_unresolved_nominal) noexcept {
    if (std::ranges::any_of(type.entries, [](const auto& entry) { return is_input_field_scalar_term(entry.term); }))
        return true;
    if (!metadata && !allow_unresolved_nominal) return false;
    bool has_scalar = false;
    const auto resolved = visit_input_field_types(type, metadata, [&](const TypeDomainEntry& entry,
        const metamodel::InputFieldExtensionDescriptor* family, std::string_view name) {
        has_scalar |= is_input_field_scalar_term(entry.term) ||
            (allow_unresolved_nominal && !family && is_nominal_input_type(entry) &&
                ((name.empty() && type.entries.size() == 1) ||
                 name.starts_with("Characteristic.") || name.starts_with("DefinedType.")));
        return true;
    });
    return resolved && has_scalar;
}

bool input_field_reference_type_compatible(
    const TypeDomainPatternValue& type,
    const InputFieldExtensions& extensions,
    bool allow_string_context,
    const ::oof::MetadataContext* metadata
) noexcept {
    if (type.entries.empty()) return false;
    if (extensions.size() == 1) {
        const auto extension = extensions.front().kind;
        if (extension == InputFieldExtensionKind::type_description ||
            extension == InputFieldExtensionKind::data_composition_appearance_fields) {
            if (extension == InputFieldExtensionKind::data_composition_appearance_fields &&
                !extensions.front().properties.empty()) return false;
            const auto guid = extension == InputFieldExtensionKind::type_description
                ? metamodel::type_description_value_guid : metamodel::data_composition_appearance_fields_value_guid;
            return type.entries.size() == 1 && is_nominal_input_type(type.entries.front()) &&
                type.entries.front().type_uuid->canonical == guid;
        }
        if (extension == InputFieldExtensionKind::data_composition_field) {
            if (!extensions.front().properties.empty()) return false;
            const auto is_field = [&](const TypeDomainEntry& entry) {
                return is_nominal_input_type(entry) && entry.type_uuid->canonical == metamodel::data_composition_field_value_guid;
            };
            return std::ranges::count_if(type.entries, is_field) == 1 &&
                std::ranges::all_of(type.entries, [&](const TypeDomainEntry& entry) {
                    return is_field(entry) || entry.term == TypeDomainTerm::string || entry.term == TypeDomainTerm::boolean ||
                        entry.term == TypeDomainTerm::numeric || entry.term == TypeDomainTerm::date;
                });
        }
    }
    auto editor_entries = type.entries | std::views::filter([allow_string_context](const auto& entry) {
        return entry != TypeDomainEntry{.term = TypeDomainTerm::list} &&
            (!allow_string_context || entry.term != TypeDomainTerm::value_list);
    });
    if (extensions.empty()) {
        if (std::ranges::distance(editor_entries) > (allow_string_context ? 2 : 1)) return false;
        const auto object = std::ranges::find_if(editor_entries, is_nominal_input_type);
        return object != editor_entries.end() && std::ranges::all_of(editor_entries, [&](const auto& entry) {
            return &entry == &*object || entry.term == TypeDomainTerm::string;
        });
    }

    // FldEdit creates one reference controller per family of types, even when the
    // type description contains several references to that family.
    using metamodel::InputFieldExtensionDescriptor;
    constexpr std::span families{metamodel::input_field_extensions};
    std::array<bool, families.size()> declared{};
    bool system_enumeration = false;
    for (const auto& extension : extensions) {
        if (extension.kind == InputFieldExtensionKind::value_list) {
            if (!allow_string_context || !extension.properties.empty() ||
                std::ranges::count(extensions, extension.kind, &InputFieldExtension::kind) != 1 ||
                std::ranges::find(type.entries, TypeDomainTerm::value_list, &TypeDomainEntry::term) == type.entries.end())
                return false;
            continue;
        }
        if (extension.kind == InputFieldExtensionKind::system_enumeration) {
            if (!allow_string_context || system_enumeration) return false;
            system_enumeration = true;
            continue;
        }
        const auto family = std::ranges::find(families, extension.kind, &InputFieldExtensionDescriptor::kind);
        if (family == families.end() || declared[family - families.begin()]) return false;
        declared[family - families.begin()] = true;
    }
    std::array<bool, families.size()> matched{};
    bool unresolved_type_set = false;
    bool matched_system_enumeration = false;
    const auto match_entry = [&](const TypeDomainEntry& entry, const InputFieldExtensionDescriptor* family,
                                 std::string_view name) {
        if (allow_string_context && entry.term == TypeDomainTerm::value_list) return true;
        if (entry == TypeDomainEntry{.term = TypeDomainTerm::list}) return true;
        if (family) {
            const auto index = static_cast<std::size_t>(family - families.data());
            if (!declared[index]) return false;
            matched[index] = true;
            return true;
        }
        if (is_nominal_input_type(entry)) {
            if (name.starts_with("CatalogObject.") || name.starts_with("DocumentObject."))
                return true;
            if (system_enumeration && (name.empty() ||
                    input_field_has_default_system_enum(TypeDomainPatternValue{{entry}}))) {
                matched_system_enumeration = true;
                if (!name.empty()) return true;
            }
            if (name.empty() || name.starts_with("Characteristic.") || name.starts_with("DefinedType.")) {
                // A portable stream carries the nominal UUID and the actual
                // controllers. An unresolved nominal type can stand for a set.
                unresolved_type_set = true;
                return true;
            }
            return false;
        }
        return entry.term == TypeDomainTerm::string || entry.term == TypeDomainTerm::boolean ||
            entry.term == TypeDomainTerm::numeric || entry.term == TypeDomainTerm::date;
    };
    if (!visit_input_field_types(type, metadata, match_entry)) return false;
    return (!system_enumeration || matched_system_enumeration) && (unresolved_type_set || matched == declared);
}

bool input_field_has_default_system_enum(const TypeDomainPatternValue& type) noexcept {
    if (metamodel::uses_composed_system_enum_controller(type)) return true;
    // Types whose ordinary editor activates EnumSysController in Designer 8.5.
    static constexpr std::string_view system_enumerations[]{
        "27d7d459-265e-4fac-9685-d86b957f211f", "43f9c095-40e8-441a-8fad-20a45798c71b",
        "52616226-8ccf-4d1d-a3da-827eeb4f9cf9", "5a49abd5-936d-4f46-8499-9cb204efe378",
        "741ae838-6e42-4ac0-b6a4-17e5604b0669", "872f7198-7083-4e3e-b57e-a2a9802c769e",
        "8acd280e-c29c-4543-8be7-7f78cad52c06", "90d4887a-f541-490b-b51b-c8a00bb332de",
        "9d0d2436-bf2a-4dab-8b8c-30a3c52c569e",
        "a090004e-b706-453f-aa10-090a77b53757", "af4a19b5-da3d-406f-be0c-81143e400452",
        "b1668747-cd01-442e-84b7-15a47d05c599", "b1b064f3-ae38-49bf-8c6d-390c65fd94af",
    };
    return std::ranges::any_of(type.entries, [&](const TypeDomainEntry& entry) {
        return entry.term == TypeDomainTerm::object && entry.type_uuid &&
            std::ranges::binary_search(system_enumerations, entry.type_uuid->canonical);
    });
}

bool input_field_list_choice_type_compatible(const TypeDomainPatternValue& type) noexcept {
    return std::ranges::all_of(type.entries, [](const auto& entry) {
        switch (entry.term) {
            case TypeDomainTerm::string:
            case TypeDomainTerm::boolean:
            case TypeDomainTerm::value_list:
            case TypeDomainTerm::value_table:
            case TypeDomainTerm::value_tree:
                return true;
            case TypeDomainTerm::numeric:
                return entry.numeric.length <= 64 && entry.numeric.precision <= entry.numeric.length;
            case TypeDomainTerm::date:
                return entry.date.date || entry.date.time;
            default:
                return is_nominal_input_type(entry);
        }
    });
}

bool input_field_has_independent_text_length(const TypeDomainPatternValue& type) noexcept {
    if (type.entries.size() != 1) return true;
    const auto term = type.entries.front().term;
    return term != TypeDomainTerm::numeric && term != TypeDomainTerm::date;
}

std::uint32_t input_field_default_text_length(const TypeDomainPatternValue& type, bool has_mask) noexcept {
    if (!has_mask && type.entries.size() == 1 && type.entries.front().term == TypeDomainTerm::string)
        return type.entries.front().string.length;
    return 0;
}

NumericQualifiers input_field_default_qualifiers(const TypeDomainPatternValue& type, bool has_mask) noexcept {
    if (type.entries.size() == 1 && type.entries.front().term == TypeDomainTerm::numeric) {
        auto qualifiers = type.entries.front().numeric;
        if (qualifiers.length == 0) qualifiers.precision = 0;
        return qualifiers;
    }
    return {input_field_default_text_length(type, has_mask), 0, false};
}

bool table_column_supports_input_qualifiers(const TypeDomainPatternValue& type) noexcept {
    const TypeDomainEntry list_term{.term = TypeDomainTerm::list};
    return std::ranges::count(type.entries, TypeDomainTerm::numeric, &TypeDomainEntry::term) == 1 &&
        (type.entries.size() == 1 ||
            (type.entries.size() == 2 && std::ranges::find(type.entries, list_term) != type.entries.end()));
}

NumericQualifiers spreadsheet_cell_default_input_qualifiers(const TypeDomainPatternValue& type, bool has_mask) noexcept {
    auto qualifiers = input_field_default_qualifiers(type, has_mask);
    if (type.entries.size() == 1 && type.entries.front().term == TypeDomainTerm::numeric && qualifiers.length == 0)
        qualifiers.length = 10;
    return qualifiers;
}

InvariantError::InvariantError(ValidationReport report)
    : std::logic_error(
          "ordinary-form document violates " +
          std::to_string(report.violations.size()) + " invariant(s)"),
      report_(std::move(report)) {}

OrdinaryFormDocument::OrdinaryFormDocument() {
    rebuild_index();
}

OrdinaryFormDocument::OrdinaryFormDocument(
    Form form, std::shared_ptr<const ::oof::MetadataContext> metadata_context)
    : metadata_context_(std::move(metadata_context)), form_(std::move(form)) {
    rebuild_index();
}

bool TablePayload::value_table_type_clears_columns(const TypeDomainPatternValue& type, const DataPath* path) noexcept {
    if (!path) return type.entries.empty();
    return path->attribute() && !path->column && path->members.empty() && type.entries.size() == 1 &&
        type.entries.front().term == TypeDomainTerm::string && !type.entries.front().type_uuid;
}

std::optional<TableColumnLocalId> TablePayload::reference_id(const TableColumn& column) const {
    if (!column.local_id || std::ranges::count(columns, column.name, &TableColumn::name) < 2) return std::nullopt;
    return TableColumnLocalId{*column.local_id};
}

const TableColumn* TablePayload::find_column(
    std::string_view name, std::optional<TableColumnLocalId> local_id) const {
    const TableColumn* result = nullptr;
    for (const auto& column : columns) {
        if (local_id ? column.local_id != local_id->value : (name.empty() || column.name != name)) continue;
        if (result) return nullptr;
        result = &column;
    }
    return result;
}

std::optional<TableColumnDataTarget> OrdinaryFormDocument::find_current_data_column(
    const ControlNode& owner, std::string_view name, std::optional<TableColumnLocalId> local_id) const {
    const auto* table = std::get_if<TablePayload>(&owner.payload);
    if (!table || table->source_extension)
        return std::nullopt;
    const auto source = table_source_type(owner);
    if (!source || source->entries.size() != 1) return std::nullopt;
    const auto term = source->entries.front().term;
    if (term != TypeDomainTerm::value_table && term != TypeDomainTerm::value_tree) return std::nullopt;
    const bool tree_source = term == TypeDomainTerm::value_tree;
    const auto& columns = table->columns;
    const auto* named_column = local_id ? nullptr : table->find_column(name);
    if (!local_id && !named_column) return std::nullopt;
    const auto key = local_id ? local_id->value
        : named_column->local_key(static_cast<std::size_t>(named_column - columns.data()), tree_source);
    const TableColumn* selected = nullptr;
    for (std::size_t ordinal = 0; ordinal < columns.size(); ++ordinal) {
        if (columns[ordinal].local_key(ordinal, tree_source) != key) continue;
        if (selected) return std::nullopt;
        selected = &columns[ordinal];
    }
    if (!selected) return std::nullopt;
    return TableColumnDataTarget{selected, key};
}

bool InputFieldLinks::has_independent_column_target(const DataPath& path) noexcept {
    if (path.column || !std::ranges::all_of(path.members, [](const DataPathMember& member) {
            return member.uuid && canonical_nonzero_uuid(member.uuid->canonical) &&
                !member.type && !member.has_accounting_qualifiers();
        })) return false;
    constexpr auto max_id = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (const auto table = path.table()) return table.id().value() <= max_id && !path.members.empty();
    return path.attribute() && path.attribute().id().value() <= max_id;
}

std::optional<FormExtensionKind> OrdinaryFormDocument::composite_binding_extension(AttributeRef root) const {
    if (form_.main_attribute == root) return form_.extension;
    if (std::ranges::any_of(collections_.controls, [&](const auto& control) {
            const auto* table = std::get_if<TablePayload>(&control.payload);
            const auto& path = control.data_path;
            return table && table->source_extension == TableSourceExtensionKind::information_register_list &&
                path && path->attribute() == root && path->members.empty() && !path->column;
        }))
        return FormExtensionKind::information_register_record_list;
    if (form_.extension != FormExtensionKind::catalog_list || !form_.main_attribute) return std::nullopt;

    const auto* main = find_attribute(form_.main_attribute.id());
    const auto* bound = find_attribute(root.id());
    if (!main || !bound || !has_concrete_member_root(main->type) || !has_concrete_member_root(bound->type))
        return std::nullopt;
    const auto& main_type = main->type.entries.front();
    const auto& bound_type = bound->type.entries.front();
    if (main_type.term == TypeDomainTerm::object && bound_type.term == TypeDomainTerm::object &&
        main_type.type_uuid == bound_type.type_uuid) return form_.extension;
    return std::nullopt;
}

std::optional<TypeDomainPatternValue> OrdinaryFormDocument::resolve_data_path_type(const DataPath& path) const {
    const auto attribute_ref = path.attribute();
    const auto* attribute = attribute_ref ? find_attribute(attribute_ref.id()) : nullptr;
    std::optional<TypeDomainPatternValue> table_source;
    if (const auto table_ref = path.table()) {
        const auto* table = find_control(table_ref.id());
        if (path.column) {
            const auto target = table ? find_current_data_column(*table, path.column->name, path.column->local_id) : std::nullopt;
            if (!target || !path.members.empty()) return std::nullopt;
            if (path.column->type) return path.column->type;
            const auto* column = target->column;
            if (path.column->role == TableColumnDataRole::check_data)
                return TypeDomainPatternValue{{TypeDomainEntry{.term = TypeDomainTerm::boolean}}};
            if (path.column->role == TableColumnDataRole::data_path)
                return column->value_type ? column->value_type : column->control ? column->control->value_type : std::nullopt;
            return std::nullopt;
        }
        if (!table || table->kind() != ControlKind::table || path.members.empty()) return std::nullopt;
        const auto source = std::get<TablePayload>(table->payload).source_extension;
        if (const auto filter = MetadataContext::resolve_table_row_filter(source, path.members)) {
            if (!*filter) return std::nullopt;
            return filter->value().leaf_type ? filter->value().leaf_type : path.members.back().type;
        }
        if (const auto current = MetadataContext::resolve_table_current_data(source, path.members))
            return *current ? current->value().leaf_type : std::nullopt;
        if (path.members.back().type) return path.members.back().type;
        if (path.members.size() == 1 && !path.members.front().uuid) {
            const auto fields = metamodel::table_source_fields(source, metamodel::table_row_kind(*this, *table));
            const auto field = std::ranges::find(fields, path.members.front().name,
                &metamodel::TableSourceFieldDescriptor::name);
            if (field != fields.end() && field->leaf_term)
                return TypeDomainPatternValue{{TypeDomainEntry{.term = *field->leaf_term}}};
        }
        table_source = table_source_type(*table);
    }
    const auto* source_type = attribute ? &attribute->type : table_source ? &*table_source : nullptr;
    if (!source_type) return std::nullopt;
    if (path.members.empty()) return *source_type;
    if (std::ranges::any_of(path.members, [](const auto& member) { return member.uuid.has_value(); }) &&
        !has_concrete_member_root(*source_type)) return std::nullopt;
    if (attribute) {
        auto composite = MetadataContext::resolve_composite_path(*source_type, path.members,
            composite_binding_extension(attribute_ref), metadata_context_.get());
        if (composite) {
            if (!*composite) return std::nullopt;
            return composite->value().leaf_type ? composite->value().leaf_type : path.members.back().type;
        }
    }
    if (path.members.back().type) return path.members.back().type;
    std::vector<std::string> names;
    names.reserve(path.members.size());
    for (const auto& member : path.members) names.push_back(member.name);
    const auto& context = metadata_context_ ? *metadata_context_ : MetadataContext::platform_bindings();
    const auto resolved = context.resolve_names(*source_type, names);
    return resolved ? resolved.value().leaf_type : std::nullopt;
}

bool OrdinaryFormDocument::supports_table_source_binding_path(const DataPath& path) const {
    if (std::ranges::any_of(path.members, &DataPathMember::has_accounting_qualifiers)) return false;
    if (path.members.size() < 2 || std::none_of(path.members.begin(), path.members.end() - 1,
        [](const auto& member) { return !member.uuid; })) return true;
    const auto reference = path.attribute();
    const auto* attribute = reference ? find_attribute(reference.id()) : nullptr;
    if (!attribute) return false;
    if (form_.extension == FormExtensionKind::catalog_item && form_.main_attribute == reference &&
        std::ranges::all_of(path.members, [](const auto& member) {
            return !member.uuid && !member.type && member.name == "Parent";
        })) return true;
    const auto composite = MetadataContext::resolve_composite_path(attribute->type, path.members,
        composite_binding_extension(reference), metadata_context_.get());
    return composite && *composite;
}

std::optional<TypeDomainPatternValue> OrdinaryFormDocument::input_field_editor_type(const ControlNode& control) const {
    if (control.kind() != ControlKind::input_field) return std::nullopt;
    const auto* local = control.extension_properties.find(PropertyId::from_name("ValueType"));
    if (local) {
        const auto* type = std::get_if<TypeDomainPatternValue>(&local->value);
        return type ? std::optional{*type} : std::nullopt;
    }
    return control.data_path ? resolve_data_path_type(*control.data_path) : std::nullopt;
}

std::optional<TypeDomainPatternValue> OrdinaryFormDocument::table_source_type(const ControlNode& control) const {
    if (control.kind() != ControlKind::table) return std::nullopt;
    if (const auto* local = control.extension_properties.find(PropertyId::from_name("ValueType"))) {
        const auto* type = std::get_if<TypeDomainPatternValue>(&local->value);
        return type ? std::optional{*type} : std::nullopt;
    }
    return control.data_path && control.data_path->attribute() ? resolve_data_path_type(*control.data_path) : std::nullopt;
}

void OrdinaryFormDocument::set_form(Form form) {
    form_ = std::move(form);
    window_permissions_.clear();
    runtime_form_values_.clear();
    runtime_attribute_value_lists_.clear();
    runtime_list_current_rows_.clear();
    runtime_calendars_.clear();
    runtime_choice_lists_.clear();
    rebuild_index();
}

void OrdinaryFormDocument::set_module(FormModule module) {
    module_ = std::move(module);
}

std::optional<ValueListRef> OrdinaryFormDocument::attribute_value_list(AttributeRef attribute) const {
    if (!attribute.has_value()) return std::nullopt;
    if (!value_list_attribute(find_attribute(attribute.id()))) return std::nullopt;
    const auto value = runtime_attribute_value_lists_.find(attribute.id());
    if (value == runtime_attribute_value_lists_.end()) return std::nullopt;
    return value->second;
}

PropertyMutationStatus OrdinaryFormDocument::bind_attribute_value_list(AttributeRef attribute, ValueListRef value) {
    if (!attribute.has_value()) return PropertyMutationStatus::unknown_owner;
    const auto* source = find_attribute(attribute.id());
    if (!source) return PropertyMutationStatus::unknown_owner;
    if (!value_list_attribute(source) || !value.get()) return PropertyMutationStatus::invalid_value;
    std::optional<ValueListItemRef> first;
    if (!value.get()->items.empty()) first = ValueListItemRef::create(value, value.get()->items.front().id);
    runtime_attribute_value_lists_.insert_or_assign(attribute.id(), std::move(value));
    for (const auto& control : collections_.controls) {
        if (control.kind() != ControlKind::list_box || !control.data_path || !control.data_path->members.empty() ||
            control.data_path->attribute() != attribute) continue;
        if (first) runtime_list_current_rows_.insert_or_assign(control.id, first->identity_);
        else runtime_list_current_rows_.erase(control.id);
    }
    return PropertyMutationStatus::applied_runtime_only;
}

PropertyMutationStatus OrdinaryFormDocument::initialize_calendar_runtime(ObjectId calendar, DateValue local_date) {
    const auto* control = find_control(calendar);
    if (!control || control->kind() != ControlKind::calendar_field) return PropertyMutationStatus::unknown_owner;
    if (!calendar_day(local_date) || !calendar_selection_mode(*control)) return PropertyMutationStatus::invalid_value;
    local_date.canonical.replace(11, 8, "00:00:00");
    runtime_calendars_.insert_or_assign(calendar, CalendarRuntimeState{local_date, {{local_date, local_date}}});
    return PropertyMutationStatus::applied_runtime_only;
}

std::optional<std::size_t> OrdinaryFormDocument::calendar_selected_date_count(CalendarSelectedDatesRef reference) const {
    const auto* control = find_control(reference.owner);
    const auto state = runtime_calendars_.find(reference.owner);
    if (!control || control->kind() != ControlKind::calendar_field || state == runtime_calendars_.end()) return std::nullopt;
    std::size_t count = 0;
    for (const auto& span : state->second.selected_date_spans)
        count += static_cast<std::size_t>((*calendar_day(span.second) - *calendar_day(span.first)).count()) + 1;
    return count;
}

std::optional<DateValue> OrdinaryFormDocument::calendar_selected_date_at(CalendarSelectedDatesRef reference, std::int64_t index) const {
    const auto* control = find_control(reference.owner);
    const auto state = runtime_calendars_.find(reference.owner);
    if (!control || control->kind() != ControlKind::calendar_field || state == runtime_calendars_.end() || index < 0) return std::nullopt;
    for (const auto& span : state->second.selected_date_spans) {
        const auto first = *calendar_day(span.first), last = *calendar_day(span.second);
        const auto count = (last - first).count() + 1;
        if (index < count) return calendar_date_at(first + std::chrono::days{index}, span.first);
        index -= count;
    }
    return std::nullopt;
}

std::optional<bool> OrdinaryFormDocument::calendar_selected_dates_contains(CalendarSelectedDatesRef reference, const DateValue& date) const {
    const auto* control = find_control(reference.owner);
    const auto state = runtime_calendars_.find(reference.owner);
    const auto day = calendar_day(date);
    if (!control || control->kind() != ControlKind::calendar_field || state == runtime_calendars_.end() || !day)
        return std::nullopt;
    return std::ranges::any_of(state->second.selected_date_spans, [&](const auto& span) {
        return *day >= *calendar_day(span.first) && *day <= *calendar_day(span.second);
    });
}

PropertyMutationStatus OrdinaryFormDocument::add_calendar_selected_date(CalendarSelectedDatesRef reference, DateValue date) {
    const auto* control = find_control(reference.owner);
    if (!control || control->kind() != ControlKind::calendar_field) return PropertyMutationStatus::unknown_owner;
    const auto day = calendar_day(date);
    if (!day) return PropertyMutationStatus::invalid_value;
    const auto state = runtime_calendars_.find(reference.owner);
    if (state == runtime_calendars_.end()) return PropertyMutationStatus::unsupported_surface;
    auto& spans = state->second.selected_date_spans;
    const auto mode = calendar_selection_mode(*control);
    if (!mode) return PropertyMutationStatus::invalid_value;
    if (*mode == "Single") spans.assign(1, {date, date});
    else if (!std::ranges::any_of(spans, [&](const auto& span) {
            return *day >= *calendar_day(span.first) && *day <= *calendar_day(span.second);
        })) {
        if (*mode == "Multiple" || spans.empty()) spans.emplace_back(date, date);
        else {
            const auto first = *calendar_day(spans.front().first), last = *calendar_day(spans.back().second);
            if (*day < first)
                spans.insert(spans.begin(), {date, calendar_date_at(first - std::chrono::days{1}, date)});
            else if (*day > last)
                spans.emplace_back(calendar_date_at(last + std::chrono::days{1}, date), date);
        }
    }
    return PropertyMutationStatus::applied_runtime_only;
}

PropertyMutationStatus OrdinaryFormDocument::delete_calendar_selected_date(CalendarSelectedDatesRef reference, const DateValue& date) {
    const auto* control = find_control(reference.owner);
    if (!control || control->kind() != ControlKind::calendar_field) return PropertyMutationStatus::unknown_owner;
    const auto day = calendar_day(date);
    const auto mode = calendar_selection_mode(*control);
    if (!day || !mode) return PropertyMutationStatus::invalid_value;
    const auto state = runtime_calendars_.find(reference.owner);
    if (state == runtime_calendars_.end()) return PropertyMutationStatus::unsupported_surface;
    auto& spans = state->second.selected_date_spans;
    const auto found = std::ranges::find_if(spans, [&](const auto& span) {
        return *day >= *calendar_day(span.first) && *day <= *calendar_day(span.second);
    });
    if (found != spans.end()) {
        const auto first = *calendar_day(found->first), last = *calendar_day(found->second);
        if (*mode == "Interval") {
            if (*day == first) spans.erase(found, spans.end());
            else {
                found->second = calendar_date_at(*day - std::chrono::days{1}, found->first);
                spans.erase(found + 1, spans.end());
            }
        } else if (first == last) spans.erase(found);
        else if (*day == first) found->first = calendar_date_at(first + std::chrono::days{1}, found->first);
        else if (*day == last) found->second = calendar_date_at(last - std::chrono::days{1}, found->first);
        else {
            const auto tail = std::pair{calendar_date_at(*day + std::chrono::days{1}, found->first), found->second};
            const auto index = found - spans.begin();
            const auto end = calendar_date_at(*day - std::chrono::days{1}, found->first);
            spans.insert(found + 1, tail);
            spans[static_cast<std::size_t>(index)].second = end;
        }
    }
    return PropertyMutationStatus::applied_runtime_only;
}

PropertyMutationStatus OrdinaryFormDocument::clear_calendar_selected_dates(CalendarSelectedDatesRef reference) {
    const auto* control = find_control(reference.owner);
    if (!control || control->kind() != ControlKind::calendar_field) return PropertyMutationStatus::unknown_owner;
    const auto state = runtime_calendars_.find(reference.owner);
    if (state == runtime_calendars_.end()) return PropertyMutationStatus::unsupported_surface;
    state->second.selected_date_spans.clear();
    return PropertyMutationStatus::applied_runtime_only;
}

void OrdinaryFormDocument::add_asset(PictureAsset asset) {
    const std::size_t index = assets_.size();
    assets_.push_back(std::move(asset));
    index_first(assets_.back().id, ObjectCategory::picture_asset, index);
}

void OrdinaryFormDocument::set_asset_bytes(ObjectId id, std::vector<std::uint8_t> bytes) {
    const auto found = std::find_if(assets_.begin(), assets_.end(), [id](const PictureAsset& asset) {
        return asset.id == id;
    });
    if (found == assets_.end()) {
        throw std::invalid_argument("picture asset ID does not exist");
    }
    found->bytes = std::move(bytes);
}

void OrdinaryFormDocument::add_control(ControlNode control) {
    if (control.kind() == ControlKind::spreadsheet_document_field) {
        std::ranges::sort(control.children, {}, [](const ChildItemRef& child) {
            return std::visit([](const auto& reference) { return reference.id(); }, child);
        });
    }
    const std::size_t index = collections_.controls.size();
    collections_.controls.push_back(std::move(control));
    index_first(collections_.controls.back().id, ObjectCategory::control, index);
}

void OrdinaryFormDocument::add_page(Page page) {
    const std::size_t index = collections_.pages.size();
    collections_.pages.push_back(std::move(page));
    index_first(collections_.pages.back().id, ObjectCategory::page, index);
}

void OrdinaryFormDocument::add_attribute(Attribute attribute) {
    const std::size_t index = collections_.attributes.size();
    collections_.attributes.push_back(std::move(attribute));
    index_first(collections_.attributes.back().id, ObjectCategory::attribute, index);
}

void OrdinaryFormDocument::add_command(Command command) {
    const std::size_t index = collections_.commands.size();
    collections_.commands.push_back(std::move(command));
    index_first(collections_.commands.back().id, ObjectCategory::command, index);
}

void OrdinaryFormDocument::add_event(Event event) {
    const std::size_t index = collections_.events.size();
    collections_.events.push_back(std::move(event));
    index_first(collections_.events.back().id, ObjectCategory::event, index);
}

std::optional<OrdinaryFormDocument::ObjectView> OrdinaryFormDocument::find(ObjectId id) const {
    constexpr std::array categories{
        ObjectCategory::form,
        ObjectCategory::control,
        ObjectCategory::page,
        ObjectCategory::attribute,
        ObjectCategory::command,
        ObjectCategory::event,
        ObjectCategory::picture_asset,
    };
    std::optional<ObjectLocation> location;
    for (const ObjectCategory category : categories) {
        const auto candidate = find_location(category, id);
        if (!candidate) {
            continue;
        }
        if (location) {
            return std::nullopt;
        }
        location = candidate;
    }
    if (!location) {
        return std::nullopt;
    }

    switch (location->category) {
        case ObjectCategory::form:
            return ObjectView{std::cref(form_)};
        case ObjectCategory::control:
            return ObjectView{std::cref(collections_.controls.at(location->index))};
        case ObjectCategory::page:
            return ObjectView{std::cref(collections_.pages.at(location->index))};
        case ObjectCategory::attribute:
            return ObjectView{std::cref(collections_.attributes.at(location->index))};
        case ObjectCategory::command:
            return ObjectView{std::cref(collections_.commands.at(location->index))};
        case ObjectCategory::event:
            return ObjectView{std::cref(collections_.events.at(location->index))};
        case ObjectCategory::picture_asset:
            return ObjectView{std::cref(assets_.at(location->index))};
    }
    return std::nullopt;
}

const ControlNode* OrdinaryFormDocument::find_control(ObjectId id) const noexcept {
    const auto found = find_location(ObjectCategory::control, id);
    if (!found) {
        return nullptr;
    }
    return &collections_.controls[found->index];
}

const Page* OrdinaryFormDocument::find_page(ObjectId id) const noexcept {
    const auto found = find_location(ObjectCategory::page, id);
    if (!found) {
        return nullptr;
    }
    return &collections_.pages[found->index];
}

const Attribute* OrdinaryFormDocument::find_attribute(ObjectId id) const noexcept {
    const auto found = find_location(ObjectCategory::attribute, id);
    if (!found) {
        return nullptr;
    }
    return &collections_.attributes[found->index];
}

const Command* OrdinaryFormDocument::find_command(ObjectId id) const noexcept {
    const auto found = find_location(ObjectCategory::command, id);
    if (!found) {
        return nullptr;
    }
    return &collections_.commands[found->index];
}

const Event* OrdinaryFormDocument::find_event(ObjectId id) const noexcept {
    const auto found = find_location(ObjectCategory::event, id);
    if (!found) {
        return nullptr;
    }
    return &collections_.events[found->index];
}

const PictureAsset* OrdinaryFormDocument::find_asset(ObjectId id) const noexcept {
    const auto found = find_location(ObjectCategory::picture_asset, id);
    if (!found) {
        return nullptr;
    }
    return &assets_[found->index];
}

std::optional<OrdinaryFormDocument::ObjectLocation> OrdinaryFormDocument::find_location(
    ObjectCategory category,
    ObjectId id) const noexcept {
    const auto found = index_.find(ObjectKey{category, id});
    return found == index_.end() ? std::nullopt : std::optional<ObjectLocation>{found->second};
}

std::size_t OrdinaryFormDocument::indexed_id_count() const noexcept {
    return index_.size();
}

const std::vector<TableColumn>* OrdinaryFormDocument::table_columns(TableColumnsRef reference) const noexcept {
    const auto* control = find_control(reference.owner.id());
    const auto* table = control ? std::get_if<TablePayload>(&control->payload) : nullptr;
    return table ? &table->columns : nullptr;
}

std::optional<std::vector<ChildItemRef>> OrdinaryFormDocument::form_item_refs(FormItemCollectionRef reference) const {
    const ControlNode* panel = nullptr;
    if (reference.kind == FormItemCollectionKind::controls) {
        if (!form_.id || reference.owner != form_.id) return std::nullopt;
    } else if (reference.kind == FormItemCollectionKind::pages) {
        panel = find_control(reference.owner);
        if (panel == nullptr || panel->kind() != ControlKind::panel) return std::nullopt;
    } else {
        return std::nullopt;
    }

    std::vector<ChildItemRef> pending(form_.children.rbegin(), form_.children.rend());
    std::unordered_set<ObjectKey, ObjectKeyHash> visited;
    std::vector<ChildItemRef> controls;
    std::size_t page_count = 0;
    while (!pending.empty()) {
        const auto child = pending.back();
        pending.pop_back();
        const std::vector<ChildItemRef>* children = nullptr;
        auto policy = metamodel::ChildPolicy::ordered_controls;
        if (const auto* control_ref = std::get_if<ControlRef>(&child)) {
            const auto* control = find_control(control_ref->id());
            if (control == nullptr || !control->id ||
                !visited.insert({ObjectCategory::control, control->id}).second) return std::nullopt;
            controls.push_back(child);
            children = &control->children;
            policy = metamodel::descriptor_for(control->kind()).child_policy;
        } else {
            const auto page_ref = std::get<PageRef>(child);
            const auto* page = find_page(page_ref.id());
            if (page == nullptr || !page->id ||
                !visited.insert({ObjectCategory::page, page->id}).second) return std::nullopt;
            ++page_count;
            children = &page->children;
        }
        if ((policy == metamodel::ChildPolicy::forbidden && !children->empty()) ||
            (policy == metamodel::ChildPolicy::ordered_controls &&
                std::ranges::any_of(*children, [](const ChildItemRef& item) { return std::holds_alternative<PageRef>(item); })))
            return std::nullopt;
        pending.insert(pending.end(), children->rbegin(), children->rend());
    }
    if (controls.size() != collections_.controls.size() || page_count != collections_.pages.size()) return std::nullopt;
    if (reference.kind == FormItemCollectionKind::controls) return controls;

    std::vector<ChildItemRef> pages;
    for (const auto& child : panel->children)
        if (std::holds_alternative<PageRef>(child)) pages.push_back(child);
    if (pages.empty()) return std::nullopt;
    return pages;
}

namespace {
bool is_string_input_property(const metamodel::PropertyDescriptor& descriptor) noexcept {
    return descriptor.control_kind == ControlKind::input_field &&
        (descriptor.api_name == "Mask" || descriptor.api_name == "MultiLine" ||
         descriptor.api_name == "ExtendedEdit" || descriptor.api_name == "PasswordMode");
}

std::optional<TypeDomainPatternValue> effective_input_type(
    const OrdinaryFormDocument& document, const ControlNode& control) {
    if (control.kind() != ControlKind::input_field) return std::nullopt;
    if (control.data_path) return document.resolve_data_path_type(*control.data_path);
    const auto* local = control.extension_properties.find(PropertyId::from_name("ValueType"));
    const auto* type = local == nullptr ? nullptr : std::get_if<TypeDomainPatternValue>(&local->value);
    return type ? std::optional{*type} : std::nullopt;
}

bool list_item_type_applicable(const TypeDomainPatternValue& type, const PropertySet& properties) {
    const auto* list_mode = properties.find(PropertyId::from_name("ListChoiceMode"));
    return (!list_mode || list_mode->value != PropertyValue{true}) &&
        std::ranges::find(type.entries, TypeDomainTerm::value_list, &TypeDomainEntry::term) != type.entries.end();
}

template <typename Editor>
PropertyMutationStatus select_input_field_controllers(Editor& editor, PropertySet& properties,
    const TypeDomainPatternValue& type, const ::oof::MetadataContext* metadata, bool table_column) {
    using Descriptor = metamodel::InputFieldExtensionDescriptor;
    TypedValueBudget budget;
    if (!validate_typed_value(PropertyValue{type}, budget)) return PropertyMutationStatus::invalid_value;

    const auto* list_mode = properties.find(PropertyId::from_name("ListChoiceMode"));
    const bool list_choice = list_mode && list_mode->value == PropertyValue{true};
    if (list_choice && !input_field_list_choice_type_compatible(type))
        return PropertyMutationStatus::unsupported_surface;
    const auto has_type = [&](TypeDomainTerm term) {
        return std::ranges::find(type.entries, term, &TypeDomainEntry::term) != type.entries.end();
    };
    const bool value_list = has_type(TypeDomainTerm::value_list);
    const bool system_enum = !list_choice && input_field_has_default_system_enum(type);
    std::vector<const Descriptor*> selected;
    const auto accept_type = [&](const TypeDomainEntry& entry, const Descriptor* descriptor, std::string_view) {
        if (list_choice) return true;
        if (descriptor) {
            if (descriptor->column_only && !table_column) return false;
            selected.push_back(descriptor);
            return true;
        }
        if (is_nominal_input_type(entry)) {
            return system_enum && input_field_has_default_system_enum(TypeDomainPatternValue{{entry}});
        }
        switch (entry.term) {
            case TypeDomainTerm::string:
            case TypeDomainTerm::boolean:
                return true;
            case TypeDomainTerm::numeric:
                return entry.numeric.length <= 64;
            case TypeDomainTerm::date:
                return entry.date.date || entry.date.time;
            case TypeDomainTerm::value_list:
                return true;
            case TypeDomainTerm::list:
                return table_column && table_column_supports_input_qualifiers(type);
            default:
                return false;
        }
    };
    if (!visit_input_field_types(type, metadata, accept_type))
        return PropertyMutationStatus::unsupported_surface;
    std::ranges::sort(selected, {}, &Descriptor::guid);
    selected.erase(std::ranges::unique(selected).begin(), selected.end());
    if (system_enum && (!selected.empty() ||
            has_input_field_extension(editor.extensions, InputFieldExtensionKind::system_enumeration))) {
        const auto descriptor = std::ranges::find(metamodel::input_field_extensions,
            InputFieldExtensionKind::system_enumeration, &Descriptor::kind);
        selected.insert(std::ranges::lower_bound(selected, descriptor->guid, {}, &Descriptor::guid), descriptor);
    }
    if (const auto* mask = properties.find(PropertyId::from_name("Mask"));
        mask && mask->value != PropertyValue{std::string{}} &&
        (list_choice || type.entries.size() != 1 || !has_type(TypeDomainTerm::string)))
        return PropertyMutationStatus::unsupported_surface;
    if (properties.contains(PropertyId::from_name("DefaultStringLength")) &&
        !input_field_has_independent_text_length(type))
        return PropertyMutationStatus::unsupported_surface;
    if ((properties.contains(PropertyId::from_name("MinValue")) ||
         properties.contains(PropertyId::from_name("MaxValue"))) &&
        (list_choice || type.entries.size() != 1 || !has_type(TypeDomainTerm::numeric)))
        return PropertyMutationStatus::unsupported_surface;

    InputFieldExtensions extensions;
    extensions.reserve(selected.size());
    for (const auto* descriptor : selected) {
        const auto previous = std::ranges::find(editor.extensions, descriptor->kind, &InputFieldExtension::kind);
        if (previous != editor.extensions.end()) extensions.push_back(*previous);
        else extensions.emplace_back(descriptor->kind);
    }
    if (!extensions.empty() && !input_field_reference_type_compatible(type, extensions, true, metadata))
        return PropertyMutationStatus::unsupported_surface;
    if (!has_input_field_extension(extensions, InputFieldExtensionKind::catalog))
        editor.links.choice_by_owner.reset();
    if (!value_list) properties.unset(PropertyId::from_name("ValueListItemType"));
    const bool retain_nominal_scalar = !list_choice && !input_field_type_has_scalar(type) &&
        input_field_type_has_scalar(type, metadata);
    editor.scalar_controller = retain_nominal_scalar
        ? std::optional{ScalarControllerPlacement{default_scalar_controller_anchor(extensions)}} : std::nullopt;
    editor.extensions = std::move(extensions);
    return PropertyMutationStatus::applied;
}

bool valid_input_extension_scope(const OrdinaryFormDocument::ObjectKey& owner) {
    return !owner.input_field_extension ||
        (owner.category == ObjectCategory::control && owner.chart_area == ChartAreaKind::none &&
         owner.chart_scale == ChartScaleKind::none && !owner.chart_series &&
         !owner.chart_trendline && !owner.chart_equation_area);
}

template <typename Control>
auto input_extension_property(Control& control, std::optional<InputFieldExtensionKind> kind, PropertyId property) {
    auto* input = std::get_if<InputFieldPayload>(&control.payload);
    using Properties = decltype(&input->extensions.front().properties);
    std::pair<Properties, const metamodel::PropertyDescriptor*> result{};
    if (!input) return result;
    const auto selected = kind.value_or(InputFieldExtensionKind::catalog);
    const auto extension = std::ranges::find(input->extensions, selected, &InputFieldExtension::kind);
    if (extension == input->extensions.end()) return result;
    const auto descriptors = metamodel::input_field_extension_property_descriptors(selected);
    const auto descriptor = std::ranges::find(descriptors, property, &metamodel::PropertyDescriptor::id);
    if (descriptor == descriptors.end()) return result;
    return decltype(result){&extension->properties, &*descriptor};
}

bool input_typed_property_applicable(const OrdinaryFormDocument& document, const ControlNode& control,
    const metamodel::PropertyDescriptor& descriptor) {
    if (control.kind() == ControlKind::input_field && descriptor.api_name == "ValueListItemType") {
        const auto type = effective_input_type(document, control);
        return type && list_item_type_applicable(*type, control.properties());
    }
    if (control.kind() != ControlKind::input_field ||
        (descriptor.api_name != "MinValue" && descriptor.api_name != "MaxValue" &&
            descriptor.api_name != "DefaultStringLength")) return true;
    const auto type = descriptor.api_name == "DefaultStringLength"
        ? document.input_field_editor_type(control) : effective_input_type(document, control);
    if (!type) return false;
    if (descriptor.api_name == "DefaultStringLength")
        return input_field_has_independent_text_length(*type);
    const auto* list_mode = control.properties().find(PropertyId::from_name("ListChoiceMode"));
    if (list_mode && list_mode->value == PropertyValue{true}) return false;
    return type->entries.size() == 1 && type->entries.front().term == TypeDomainTerm::numeric;
}

bool supports_string_input_property(const TypeDomainPatternValue& type, std::string_view property) {
    if (type.entries.size() == 1) return type.entries.front().term == TypeDomainTerm::string;
    if (type.entries.size() != 2 || property == "Mask") return false;
    const auto object = std::ranges::find(type.entries, TypeDomainTerm::object, &TypeDomainEntry::term);
    const auto string = std::ranges::find(type.entries, TypeDomainTerm::string, &TypeDomainEntry::term);
    return object != type.entries.end() && string != type.entries.end() && object->type_uuid &&
        canonical_nonzero_uuid(object->type_uuid->canonical);
}

bool table_tree_property_available(const OrdinaryFormDocument& document, const ControlNode& control) {
    if (const auto* table = std::get_if<TablePayload>(&control.payload);
        table && table->source_extension) {
        const auto* extension = metamodel::find_table_source_extension(*table->source_extension);
        if (extension && extension->hierarchical_layout) return true;
    }
    const auto type = document.table_source_type(control);
    TypeDomainEntry expected;
    expected.term = TypeDomainTerm::value_tree;
    return type && type->entries.size() == 1 && type->entries.front() == expected;
}

ChartArea default_chart_area(ChartAreaKind kind, bool show_legend) {
    ChartArea area;
    for (const auto& descriptor : metamodel::chart_area_property_descriptors()) {
        if (descriptor.coordinate != nullptr)
            area.*(descriptor.coordinate) = DecimalValue{std::string(kind == ChartAreaKind::plot
                ? descriptor.plot_default : kind == ChartAreaKind::title ? descriptor.title_default : descriptor.legend_default)};
    }
    if ((kind == ChartAreaKind::legend || kind == ChartAreaKind::title) && !show_legend) area.placement = "None";
    return area;
}

bool chart_area_visible(const ChartPayload& chart, ChartAreaKind kind) {
    const auto* entry = chart.properties.find(PropertyId::from_name(kind == ChartAreaKind::title ? "ShowTitle" : "ShowLegend"));
    return entry == nullptr || (std::get_if<bool>(&entry->value) && std::get<bool>(entry->value));
}

const ChartPayload* persisted_chart(const ControlNode& control) {
    if (const auto* chart = std::get_if<ChartPayload>(&control.payload)) return chart;
    const auto* chart = control.owned_chart();
    return chart && *chart ? &**chart : nullptr;
}

bool valid_chart_style(metamodel::ValueCodec codec, const PropertyValue& value) {
    try {
        if (codec == metamodel::ValueCodec::line) {
            if (std::holds_alternative<UndefinedValue>(value)) return true;
            const auto* line = std::get_if<LineValue>(&value);
            if (!line) return false;
            (void)storage::value_codec::encode_line(*line);
            return true;
        }
        if (codec == metamodel::ValueCodec::color) {
            const auto* color = std::get_if<ColorValue>(&value);
            if (!color) return false;
            if (const auto* ref = std::get_if<CompositeIdValue>(&color->style)) {
                // Цвет свойства диаграммы может ссылаться на стиль конфигурации.
                return color->kind == ColorKind::style_reference && color->red == 0 && color->green == 0 && color->blue == 0 &&
                    color->alpha == 255 && !ref->is_null && canonical_nonzero_uuid(ref->uuid.canonical);
            }
        } else if (codec != metamodel::ValueCodec::font || !std::holds_alternative<FontValue>(value)) return false;
        TypedValueBudget budget;
        return validate_typed_value(value, budget);
    } catch (const std::exception&) { return false; }
}

bool normalize_chart_scale_property_value(const metamodel::ChartScalePropertyDescriptor& field, PropertyValue& value) {
    if (field.numeric_policy != metamodel::ChartScaleNumericPolicy::none) {
        std::string text;
        if (const auto* n = std::get_if<DecimalValue>(&value)) text = n->canonical;
        else if (const auto* n = std::get_if<std::int64_t>(&value)) text = std::to_string(*n);
        else if (const auto* b = std::get_if<bool>(&value)) text = *b ? "1" : "0";
        else if (const auto* t = std::get_if<std::string>(&value)) text = *t;
        else return false;
        const auto first = text.find_first_not_of(" \t\r\n\f\v");
        if (first == std::string::npos) return false;
        text = text.substr(first, text.find_last_not_of(" \t\r\n\f\v") - first + 1);
        std::replace(text.begin(), text.end(), ',', '.');
        try { text = storage::value_codec::canonical_decimal(text); }
        catch (const std::exception&) { return false; }
        if (field.numeric_policy == metamodel::ChartScaleNumericPolicy::nonnegative_decimal && text.starts_with('-')) text = "0";
        if (field.numeric_policy == metamodel::ChartScaleNumericPolicy::unit_decimal) {
            if (text.starts_with('-')) text = "0";
            else if (text != "0" && text != "1" && !text.starts_with("0.")) text = "1";
        }
        if (field.numeric_policy == metamodel::ChartScaleNumericPolicy::rounded_wrapped_int32) {
            const bool negative = text.starts_with('-');
            const auto begin = negative ? std::size_t{1} : std::size_t{0};
            const auto point = text.find('.');
            const auto end = point == std::string::npos ? text.size() : point;
            std::uint32_t magnitude = 0;
            for (auto i = begin; i < end; ++i) magnitude = magnitude * 10U + static_cast<std::uint32_t>(text[i] - '0');
            if (point != std::string::npos && text[point + 1] >= '5') ++magnitude;
            const std::uint32_t bits = negative ? 0U - magnitude : magnitude;
            value = static_cast<std::int64_t>(bits <= static_cast<std::uint32_t>(INT32_MAX) ? static_cast<std::int64_t>(bits) : static_cast<std::int64_t>(bits) - 4294967296LL);
        } else value = DecimalValue{std::move(text)};
    } else if (field.value_codec == metamodel::ValueCodec::enumeration) {
        const auto* enumeration = std::get_if<EnumerationValue>(&value);
        if (!enumeration || enumeration->type_name != field.enumeration_type ||
            std::ranges::find(field.members, enumeration->member) == field.members.end())
            return false;
    } else if (field.value_codec == metamodel::ValueCodec::boolean) {
        if (!std::holds_alternative<bool>(value)) return false;
    } else if (field.value_codec == metamodel::ValueCodec::border) {
        const auto* border = std::get_if<BorderValue>(&value);
        if (!border || !valid_border_value(*border)) return false;
    } else if (field.value_codec == metamodel::ValueCodec::line || field.value_codec == metamodel::ValueCodec::color || field.value_codec == metamodel::ValueCodec::font) {
        if (!valid_chart_style(field.value_codec, value)) return false;
    } else if (!std::holds_alternative<std::string>(value) &&
        !(std::holds_alternative<LocalizedStringValue>(value) && valid_localized_string(std::get<LocalizedStringValue>(value))))
        return false;
    return true;
}

bool chart_budget_fits(const std::vector<ControlNode>& controls, ObjectId resized = {},
    std::size_t new_series = 0, std::size_t new_points = 0, std::size_t extra_trendlines = 0) {
    std::size_t budget = 0;
    const auto add = [&](std::size_t count) {
        if (count > max_chart_collection_items - budget) return false;
        budget += count;
        return true;
    };
    for (const auto& control : controls) {
        const auto* chart = persisted_chart(control);
        if (!chart) continue;
        const bool changed = resized && control.id == resized && control.kind() == ControlKind::chart;
        const auto series = changed ? new_series : chart->series.size();
        const auto points = changed ? new_points : chart->points.size();
        const bool source_mode = chart->data_mode == ChartDataMode::source;
        if (series > max_chart_collection_items || points > max_chart_collection_items ||
            (!source_mode && points && series > max_chart_collection_items / points) ||
            !add(series) || !add(points) || (!source_mode && !add(series * points)) || !add(chart->gauge_quality_bands.size()) ||
            !add(chart->summary_series.trendlines.size())) return false;
        const auto retained = std::min(series, chart->series.size());
        for (std::size_t i = 0; i < retained; ++i)
            if (!add(chart->series[i].trendlines.size())) return false;
    }
    return add(extra_trendlines);
}

template<class Chart>
auto chart_series_object(Chart& chart, ObjectId series) -> std::optional<std::conditional_t<std::is_const_v<Chart>, metamodel::ConstChartSeriesObject, metamodel::ChartSeriesObject>> {
    using View = std::conditional_t<std::is_const_v<Chart>, metamodel::ConstChartSeriesObject, metamodel::ChartSeriesObject>;
    if (series == ObjectId{1}) return View{&chart.summary_series};
    const auto found = std::ranges::find(chart.series, series, &ChartSeries::id);
    if (found == chart.series.end()) return std::nullopt;
    return View{&*found};
}
bool normalize_chart_series_property_value(const metamodel::ChartSeriesPropertyDescriptor& field, PropertyValue& value) {
    if (field.value_codec == metamodel::ValueCodec::enumeration) {
        const auto* enumeration = std::get_if<EnumerationValue>(&value);
        return enumeration && enumeration->type_name == field.enumeration_type && std::ranges::find(field.members, enumeration->member) != field.members.end();
    }
    if (field.value_codec == metamodel::ValueCodec::line)
        return std::holds_alternative<LineValue>(value) && valid_chart_style(field.value_codec, value);
    if (field.value_codec == metamodel::ValueCodec::color || field.value_codec == metamodel::ValueCodec::font)
        return valid_chart_style(field.value_codec, value);
    if (field.value_codec == metamodel::ValueCodec::boolean) return std::holds_alternative<bool>(value);
    if (field.value_codec == metamodel::ValueCodec::integer32) {
        std::string text;
        if (const auto* number = std::get_if<std::int64_t>(&value)) text = std::to_string(*number);
        else if (const auto* number = std::get_if<DecimalValue>(&value)) text = number->canonical;
        else if (const auto* boolean = std::get_if<bool>(&value)) text = *boolean ? "1" : "0";
        else if (const auto* string = std::get_if<std::string>(&value)) { text = *string; std::replace(text.begin(), text.end(), ',', '.'); }
        else return false;
        try { text = storage::value_codec::canonical_decimal(text); } catch (const std::exception&) { return false; }
        text.resize(text.find('.') == std::string::npos ? text.size() : text.find('.'));
        std::int32_t number = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) return false;
        value = static_cast<std::int64_t>(std::max(number, 1));
        return true;
    }
    if (field.value_codec == metamodel::ValueCodec::string) return std::holds_alternative<std::string>(value);
    if (field.value_codec == metamodel::ValueCodec::localized_text)
        return std::holds_alternative<std::string>(value) || (std::holds_alternative<LocalizedStringValue>(value) && valid_localized_string(std::get<LocalizedStringValue>(value)));
    if (field.value_codec == metamodel::ValueCodec::typed_value) {
        metamodel::PropertyDescriptor scalar;
        scalar.value_codec = metamodel::ValueCodec::typed_value;
        return property_value_matches(scalar, value);
    }
    return false;
}

const DecimalValue* chart_area_coordinate(const ChartArea& area, PropertyId property) {
    const auto* descriptor = metamodel::find_chart_area_property(property);
    return descriptor && descriptor->coordinate ? &(area.*(descriptor->coordinate)) : nullptr;
}
}

PropertyReadResult OrdinaryFormDocument::get_prop_val(ObjectKey owner, PropertyId property) const {
    if (!valid_input_extension_scope(owner)) return {PropertyReadStatus::unknown_owner, std::nullopt};
    if (owner.chart_series || owner.chart_trendline || owner.chart_equation_area) {
        if (owner.category != ObjectCategory::control || !owner.chart_series || owner.chart_area != ChartAreaKind::none || owner.chart_scale != ChartScaleKind::none || (owner.chart_equation_area && !owner.chart_trendline)) return {PropertyReadStatus::unknown_owner, std::nullopt};
        const auto* control = find_control(owner.id);
        if (!control || control->kind() != ControlKind::chart) return {PropertyReadStatus::unknown_owner, std::nullopt};
        const auto object = chart_series_object(std::get<ChartPayload>(control->payload), owner.chart_series);
        if (!object) return {PropertyReadStatus::unknown_owner, std::nullopt};
        if (owner.chart_trendline) {
            const ChartTrendline* trend = std::visit([&](auto* item) -> const ChartTrendline* {
                const auto found = std::ranges::find(item->trendlines, owner.chart_trendline, &ChartTrendline::id);
                return found == item->trendlines.end() ? nullptr : &*found;
            }, *object);
            if (!trend) return {PropertyReadStatus::unknown_owner, std::nullopt};
            if (owner.chart_equation_area) {
                for (const auto& field : metamodel::chart_label_area_property_descriptors()) if (field.id == property) {
                    const auto* entry = trend->equation_area.find(property);
                    return {entry ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default, entry ? entry->value : metamodel::chart_scale_property_default(field)};
                }
            } else for (const auto& field : metamodel::chart_trendline_property_descriptors()) if (field.id == property) {
                if (field.value_codec == metamodel::ValueCodec::chart_equation_area) return {PropertyReadStatus::computed_value, PropertyValue{ChartEquationAreaRef{owner.id, owner.chart_series, owner.chart_trendline}}};
                const auto* entry = trend->properties.find(property);
                return {entry ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default, entry ? entry->value : field.default_value};
            }
            return {PropertyReadStatus::unknown_property, std::nullopt};
        }
        for (const auto& field : metamodel::chart_series_property_descriptors()) if (field.id == property) {
            if (field.name == "SummarySeries") return {PropertyReadStatus::computed_value, PropertyValue{owner.chart_series == ObjectId{1}}};
            if (field.name == "Trendlines") return {PropertyReadStatus::computed_value, PropertyValue{ChartTrendlinesRef{owner.id, owner.chart_series}}};
            if (field.name == "Indicator") {
                const auto fields = metamodel::chart_series_property_descriptors();
                const auto graph = std::ranges::find(fields, std::string_view{"GraphicalRepresentationType"}, &metamodel::ChartSeriesPropertyDescriptor::name);
                const auto value = metamodel::chart_series_property_value(*object, *graph).value_or(graph->default_value);
                return {PropertyReadStatus::computed_value, PropertyValue{std::get<EnumerationValue>(value).member == "Line"}};
            }
            const auto value = metamodel::chart_series_property_value(*object, field);
            const auto default_value = field.name == "Text" && owner.chart_series == ObjectId{1} ? PropertyValue{std::string{"Сводная"}} : field.default_value;
            return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default, value.value_or(default_value)};
        }
        return {PropertyReadStatus::unknown_property, std::nullopt};
    }
    if (owner.chart_scale != ChartScaleKind::none) {
        const auto owners = metamodel::chart_scale_owner_descriptors();
        const auto scale_owner = std::ranges::find(owners, owner.chart_scale, &metamodel::ChartScaleOwnerDescriptor::kind);
        const auto* scale_control = find_control(owner.id);
        if (owner.category != ObjectCategory::control || (owner.chart_area != ChartAreaKind::plot && owner.chart_area != ChartAreaKind::title) || scale_owner == owners.end() || !scale_control || scale_control->kind() != ControlKind::chart) return {PropertyReadStatus::unknown_owner, std::nullopt};
        const auto& plot = std::get<ChartPayload>(scale_control->payload).plot_area;
        if (owner.chart_area == ChartAreaKind::plot && property == PropertyId::from_name("TitleArea"))
            return {PropertyReadStatus::computed_value, PropertyValue{ChartAreaRef{owner.id, ChartAreaKind::title, owner.chart_scale}}};
        for (const auto& field : owner.chart_area == ChartAreaKind::title ? metamodel::chart_label_area_property_descriptors() : metamodel::chart_scale_property_descriptors()) if (field.id == property) {
            const auto* value = plot ? metamodel::chart_scale_property_value((*plot).*(scale_owner->member), field) : nullptr;
            return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                value ? *value : metamodel::chart_scale_property_default(field)};
        }
        return {PropertyReadStatus::unknown_property, std::nullopt};
    }
    if (owner.chart_area != ChartAreaKind::none) {
        if (owner.category != ObjectCategory::control ||
            (owner.chart_area != ChartAreaKind::plot && owner.chart_area != ChartAreaKind::legend && owner.chart_area != ChartAreaKind::title))
            return {PropertyReadStatus::unknown_owner, std::nullopt};
        const auto* control = find_control(owner.id);
        if (control == nullptr || control->kind() != ControlKind::chart)
            return {PropertyReadStatus::unknown_owner, std::nullopt};
        const auto& chart = std::get<ChartPayload>(control->payload);
        if (owner.chart_area == ChartAreaKind::plot)
            for (const auto& scale : metamodel::chart_scale_owner_descriptors()) if (scale.id == property)
                return {PropertyReadStatus::computed_value, PropertyValue{ChartScaleRef{owner.id, scale.kind}}};
        const auto& stored = owner.chart_area == ChartAreaKind::plot ? chart.plot_area : owner.chart_area == ChartAreaKind::title ? chart.title_area : chart.legend_area;
        const ChartArea implicit = default_chart_area(owner.chart_area, chart_area_visible(chart, owner.chart_area));
        const ChartArea& area = stored ? *stored : implicit;
        if (owner.chart_area == ChartAreaKind::title && property == PropertyId::from_name("Text"))
            return get_prop_val({ObjectCategory::control, owner.id}, PropertyId::from_name("Title"));
        if (property == PropertyId::from_name("Placement"))
            return {(area.explicit_geometry[0] || area.placement != implicit.placement) ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                PropertyValue{EnumerationValue{owner.chart_area == ChartAreaKind::plot
                ? "ChartPlotAreaPlacement" : owner.chart_area == ChartAreaKind::title ? "ChartTitleAreaPlacement" : "ChartLegendPlacement", area.placement}}};
        if (const auto* coordinate = chart_area_coordinate(area, property)) {
            const auto* descriptor = metamodel::find_chart_area_property(property);
            const auto* default_value = chart_area_coordinate(implicit, property);
            return {(area.explicit_geometry[1 + descriptor->coordinate_offset] || *coordinate != *default_value)
                ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default, PropertyValue{*coordinate}};
        }
        if (const auto* descriptor = metamodel::find_chart_area_boolean(owner.chart_area, property)) {
            const auto& value = area.*(descriptor->member);
            return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                PropertyValue{value.value_or(descriptor->default_value)}};
        }
        if (const auto* descriptor = metamodel::find_chart_area_color(owner.chart_area, property)) {
            const auto& value = area.*(descriptor->member);
            return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                PropertyValue{value.value_or(metamodel::chart_area_color_default(descriptor->default_kind))}};
        }
        if (owner.chart_area == ChartAreaKind::plot) {
            if (const auto* descriptor = metamodel::find_chart_plot_format(property)) {
                if (descriptor->text) {
                    const auto& value = area.*(descriptor->text);
                    return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                        value.value_or(PropertyValue{std::string{}})};
                }
                const auto& value = area.*(descriptor->enumeration);
                const auto fallback = EnumerationValue{std::string(descriptor->enumeration_type), std::string(descriptor->members[descriptor->default_ordinal])};
                return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                    PropertyValue{value.value_or(fallback)}};
            }
        }
        if (const auto* descriptor = metamodel::find_chart_area_style(owner.chart_area, property)) {
            if (descriptor->border) {
                const auto& value = area.*(descriptor->border);
                return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                    PropertyValue{value.value_or(BorderValue{})}};
            }
            if (descriptor->font) {
                const auto& value = area.*(descriptor->font);
                return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                    PropertyValue{value.value_or(FontValue{})}};
            }
            const auto& value = area.*(descriptor->line);
            return {value ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                PropertyValue{value.value_or(LineValue{})}};
        }
        return {PropertyReadStatus::unknown_property, std::nullopt};
    }
    const metamodel::PropertyDescriptor* descriptor = nullptr;
    const PropertySet* properties = nullptr;
    const ControlNode* position_control = nullptr;
    if (owner.category == ObjectCategory::form) {
        if (owner.id != form_.id) return {PropertyReadStatus::unknown_owner, std::nullopt};
        if (form_.extension == FormExtensionKind::constants) {
            if (property == PropertyId::from_name("AllConstants"))
                return {PropertyReadStatus::computed_value, PropertyValue{form_.constants_content.empty()}};
            if (property == PropertyId::from_name("Content")) {
                ArrayValue content;
                content.items.reserve(form_.constants_content.size());
                for (const auto& id : form_.constants_content) content.items.emplace_back(id);
                return {form_.constants_content.empty() ? PropertyReadStatus::proven_default : PropertyReadStatus::explicit_value,
                    PropertyValue{std::move(content)}};
            }
        }
        if (property == PropertyId::from_name("CurrentControl") || property == PropertyId::from_name("FormOwner"))
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        if (property == PropertyId::from_name("Controls"))
            return {PropertyReadStatus::computed_value, PropertyValue{FormItemCollectionRef{form_.id, FormItemCollectionKind::controls}}};
        if (property == PropertyId::from_name("ThisForm"))
            return {PropertyReadStatus::computed_value, PropertyValue{FormRef{form_.id}}};
        if (property == PropertyId::from_name("UniqueKey") || property == PropertyId::from_name("ChoiceInitialValue")) {
            if (const auto* entry = runtime_form_values_.find(property))
                return {PropertyReadStatus::computed_value, entry->value};
            return {PropertyReadStatus::computed_value, PropertyValue{UndefinedValue{}}};
        }
        if (property == PropertyId::from_name("WindowOptionsName") || property == PropertyId::from_name("WindowOptionsKey")) {
            if (const auto* entry = runtime_form_values_.find(PropertyId::from_name("WindowOptionsName")))
                return {PropertyReadStatus::computed_value, entry->value};
        }
        if (property == PropertyId::from_name("ReadOnly") || property == PropertyId::from_name("MultipleChoice")) {
            if (const auto* entry = runtime_form_values_.find(property))
                return {PropertyReadStatus::computed_value, entry->value};
        }
        const bool is_permission = property == PropertyId::from_name("AllowNormalState") ||
            property == PropertyId::from_name("AllowDockedState") || property == PropertyId::from_name("AllowAutohideState") ||
            property == PropertyId::from_name("AllowFloatState") || property == PropertyId::from_name("AllowJoinWindow");
        if (is_permission) {
            if (const auto* entry = window_permissions_.find(property))
                return {PropertyReadStatus::computed_value, entry->value};
        }
        if (is_permission || (opening_started_ && property == PropertyId::from_name("ConnectableWindow"))) {
            std::string_view state = "Normal";
            if (const auto* entry = form_.properties.find(PropertyId::from_name("WindowState"))) {
                const auto* value = std::get_if<EnumerationValue>(&entry->value);
                if (!value || value->type_name != "WindowStateVariant" ||
                    (value->member != "Normal" && value->member != "Docked" && value->member != "Autohide" && value->member != "Float"))
                    return {PropertyReadStatus::unsupported_surface, std::nullopt};
                state = value->member;
            }
            bool connectable = false;
            if (const auto* entry = form_.properties.find(PropertyId::from_name("ConnectableWindow"))) {
                const auto* value = std::get_if<bool>(&entry->value);
                if (!value) return {PropertyReadStatus::unsupported_surface, std::nullopt};
                connectable = *value;
            }
            if (opening_started_ && (state == "Docked" || state == "Autohide")) connectable = true;
            if (!is_permission) return {PropertyReadStatus::computed_value, PropertyValue{connectable}};
            const bool value = property == PropertyId::from_name("AllowNormalState") || state != "Normal" ||
                (property == PropertyId::from_name("AllowJoinWindow") && connectable);
            return {PropertyReadStatus::computed_value, PropertyValue{value}};
        }
        const auto* extension_descriptor = form_.extension
            ? metamodel::find_form_extension_property(*form_.extension, property) : nullptr;
        if (!extension_descriptor && std::ranges::any_of(metamodel::form_extension_property_descriptors(),
                [&](const auto& candidate) { return candidate.id == property; }))
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        if (extension_descriptor) {
            if (extension_descriptor->extension_kind != form_.extension)
                return {PropertyReadStatus::unsupported_surface, std::nullopt};
            descriptor = extension_descriptor;
            properties = &form_.extension_properties;
        } else {
            descriptor = metamodel::find_form_property(property);
            properties = &form_.properties;
        }
    } else if (owner.category == ObjectCategory::control) {
        const auto location = find_location(ObjectCategory::control, owner.id);
        if (!location) return {PropertyReadStatus::unknown_owner, std::nullopt};
        const auto& control = collections_.controls[location->index];
        const auto [extension_properties, extension_descriptor] =
            input_extension_property(control, owner.input_field_extension, property);
        if (owner.input_field_extension && !extension_descriptor) return {PropertyReadStatus::unknown_property, std::nullopt};
        if (control.kind() == ControlKind::list_box && property == PropertyId::from_name("CurrentRow")) {
            const auto selected = runtime_list_current_rows_.find(control.id);
            if (selected != runtime_list_current_rows_.end() && control.data_path && control.data_path->members.empty()) {
                const auto source = attribute_value_list(control.data_path->attribute());
                if (source) {
                    ValueListItemRef row;
                    row.value_list_ = *source;
                    row.identity_ = selected->second.lock();
                    if (row.is_attached()) return {PropertyReadStatus::computed_value, PropertyValue{std::move(row)}};
                }
                runtime_list_current_rows_.erase(selected);
            }
            return {PropertyReadStatus::proven_default, PropertyValue{UndefinedValue{}}};
        }
        if (control.kind() == ControlKind::calendar_field) {
            if (property == PropertyId::from_name("SelectedDates"))
                return {PropertyReadStatus::computed_value, PropertyValue{CalendarSelectedDatesRef{control.id}}};
            if (property == PropertyId::from_name("CurrentDate")) {
                const auto state = runtime_calendars_.find(control.id);
                if (state == runtime_calendars_.end() || !state->second.current_date)
                    return {PropertyReadStatus::no_default, std::nullopt};
                return {PropertyReadStatus::computed_value, PropertyValue{*state->second.current_date}};
            }
        }
        if (control.kind() == ControlKind::table && property == PropertyId::from_name("Columns"))
            return {PropertyReadStatus::computed_value, PropertyValue{TableColumnsRef{ControlRef{control.id}}}};
        if (const auto* table = std::get_if<TablePayload>(&control.payload);
            table && !control.properties().contains(property)) {
            if (detail::table_tree_appearance_property(property))
                return {PropertyReadStatus::proven_default, PropertyValue{detail::table_tree_appearance_default(*this, control)}};
            if (property == PropertyId::from_name(detail::table_activate_initial_row_in_auto_mode))
                return {PropertyReadStatus::proven_default, PropertyValue{detail::table_auto_activation_default(*table)}};
        }
        if ((control.kind() == ControlKind::input_field || control.kind() == ControlKind::choice_field) &&
            property == PropertyId::from_name("ChoiceList")) {
            auto found = runtime_choice_lists_.find(control.id);
            if (found == runtime_choice_lists_.end()) {
                ValueListValue initial;
                if (const auto* field = std::get_if<ChoiceFieldPayload>(&control.payload); field && field->choices) {
                    const auto& choices = *field->choices;
                    initial.last_assigned_id = choices.last_assigned_id;
                    initial.items.reserve(choices.items.size());
                    for (const auto& item : choices.items) {
                        const auto& translations = item.presentation.items;
                        auto caption = std::ranges::find(translations, "ru", &LocalizedStringItem::language);
                        if (caption == translations.end()) caption = translations.begin();
                        initial.items.push_back({item.id, item.value,
                            caption == translations.end() ? std::string{} : caption->text, false, std::nullopt});
                    }
                }
                const auto list = ValueListRef::create(initial);
                if (!list) return {PropertyReadStatus::unsupported_surface, std::nullopt};
                found = runtime_choice_lists_.emplace(control.id, *list).first;
            }
            return {PropertyReadStatus::computed_value, PropertyValue{found->second}};
        }
        if (control.kind() == ControlKind::panel && property == PropertyId::from_name("Pages"))
            return {PropertyReadStatus::computed_value, PropertyValue{FormItemCollectionRef{control.id, FormItemCollectionKind::pages}}};
        if (control.kind() == ControlKind::chart && property == PropertyId::from_name("SummarySeries"))
            return {PropertyReadStatus::computed_value, PropertyValue{ChartSeriesRef{owner.id, ObjectId{1}}}};
        if (control.kind() == ControlKind::chart &&
            (property == PropertyId::from_name("SeriesCount") || property == PropertyId::from_name("PointCount"))) {
            const auto& chart = std::get<ChartPayload>(control.payload);
            const auto count = property == PropertyId::from_name("SeriesCount") ? chart.series.size() : chart.points.size();
            if (count > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max()))
                return {PropertyReadStatus::unsupported_surface, std::nullopt};
            return {PropertyReadStatus::computed_value, PropertyValue{static_cast<std::int64_t>(count)}};
        }
        if (control.kind() == ControlKind::chart &&
            (property == PropertyId::from_name("Series") || property == PropertyId::from_name("Points") ||
             property == PropertyId::from_name("GaugeChartQualityBands")))
            return {PropertyReadStatus::computed_value, PropertyValue{ChartCollectionRef{control.id,
                property == PropertyId::from_name("Series") ? ChartCollectionKind::series :
                    property == PropertyId::from_name("Points") ? ChartCollectionKind::points : ChartCollectionKind::gauge_quality_bands}}};
        if (control.kind() == ControlKind::chart && property == PropertyId::from_name("ActiveSeries")) {
            if (const auto* entry = control.properties().find(property)) return {PropertyReadStatus::explicit_value, entry->value};
            const auto& chart = std::get<ChartPayload>(control.payload);
            if (chart.series.empty()) return {PropertyReadStatus::computed_value, PropertyValue{UndefinedValue{}}};
            return {PropertyReadStatus::computed_value, PropertyValue{ChartSeriesRef{control.id, chart.series.front().id}}};
        }
        if (control.kind() == ControlKind::chart && property == PropertyId::from_name("ActivePoint")) {
            if (const auto* entry = control.properties().find(property)) return {PropertyReadStatus::explicit_value, entry->value};
            const auto& chart = std::get<ChartPayload>(control.payload);
            if (chart.points.empty()) return {PropertyReadStatus::computed_value, PropertyValue{UndefinedValue{}}};
            return {PropertyReadStatus::computed_value, PropertyValue{ChartPointRef{control.id, chart.points.front().id}}};
        }
        if (control.kind() == ControlKind::chart &&
            (property == PropertyId::from_name("PlotArea") || property == PropertyId::from_name("LegendArea") || property == PropertyId::from_name("TitleArea"))) {
            const auto kind = property == PropertyId::from_name("PlotArea") ? ChartAreaKind::plot : property == PropertyId::from_name("TitleArea") ? ChartAreaKind::title : ChartAreaKind::legend;
            return {PropertyReadStatus::computed_value, PropertyValue{ChartAreaRef{control.id, kind}}};
        }
        descriptor = extension_descriptor ? extension_descriptor : metamodel::find_property(control, property);
        if (descriptor == nullptr) return {PropertyReadStatus::unknown_property, std::nullopt};
        if (descriptor->surface == metamodel::PropertySurface::control_extension && descriptor->api_name == "Value")
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        if (control.kind() == ControlKind::pivot_chart &&
            (descriptor->api_name == "DataSource" || descriptor->api_name == "Fields"))
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        if ((control.kind() == ControlKind::html_document_field && descriptor->api_name == "Document") ||
            (control.kind() == ControlKind::graphical_schema_field && descriptor->api_name == "CurrentItem") ||
            (control.kind() == ControlKind::geographical_schema_field && descriptor->api_name == "ShowedArea") ||
            (control.kind() == ControlKind::table && descriptor->api_name == "CurrentParent"))
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        if (descriptor->api_name == "Name")
            return {PropertyReadStatus::computed_value, PropertyValue{control.name}};
        if (!input_typed_property_applicable(*this, control, *descriptor))
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        if (control.kind() == ControlKind::input_field && descriptor->api_name == "DefaultStringLength" &&
            !control.properties().contains(property)) {
            const auto* mask = control.properties().find(PropertyId::from_name("Mask"));
            return {PropertyReadStatus::proven_default, PropertyValue{
                static_cast<std::int64_t>(input_field_default_text_length(*input_field_editor_type(control),
                    mask && mask->value != PropertyValue{std::string{}}))}};
        }
        if (is_string_input_property(*descriptor) ||
            (control.kind() == ControlKind::input_field && descriptor->api_name == "TypeRestriction")) {
            const auto type = effective_input_type(*this, control);
            if (!type || (descriptor->api_name == "TypeRestriction" ? type->entries.size() != 1 :
                !supports_string_input_property(*type, descriptor->api_name)))
                return {PropertyReadStatus::unsupported_surface, std::nullopt};
            const auto term = type->entries.front().term;
            const auto* list_mode = control.properties().find(PropertyId::from_name("ListChoiceMode"));
            if (is_string_input_property(*descriptor) && list_mode &&
                std::get_if<bool>(&list_mode->value) && std::get<bool>(list_mode->value))
                return {PropertyReadStatus::unsupported_surface, std::nullopt};
            if (descriptor->api_name == "TypeRestriction") {
                if (term != TypeDomainTerm::string && term != TypeDomainTerm::numeric && term != TypeDomainTerm::date)
                    return {PropertyReadStatus::unsupported_surface, std::nullopt};
                if (!control.properties().contains(property))
                    return {PropertyReadStatus::computed_value, PropertyValue{TypeDomainPatternValue{}}};
            } else {
                if (descriptor->api_name == "Mask" && !control.properties().contains(property))
                    return {PropertyReadStatus::proven_default, PropertyValue{std::string{}}};
            }
        }
        if (control.kind() == ControlKind::panel && descriptor->api_name == "CurrentPage") {
            const auto& selected = std::get<PanelPayload>(control.payload).current_page;
            for (const auto& child : control.children) {
                const auto* page = std::get_if<PageRef>(&child);
                if (page == nullptr) continue;
                if (selected && *selected != *page) continue;
                if (find_page(page->id()) == nullptr) return {PropertyReadStatus::unsupported_surface, std::nullopt};
                return {PropertyReadStatus::computed_value, PropertyValue{*page}};
            }
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        }
        if (descriptor->api_name == "ZOrder") {
            const auto group = tab_order_group(*this, control.id);
            if (!group) return {PropertyReadStatus::unsupported_surface, std::nullopt};
            if (std::ranges::any_of(group->ids, [&](ObjectId id) {
                    return find_control(id)->position.z_order.is_explicit();
                })) return {PropertyReadStatus::unsupported_surface, std::nullopt};
            return {PropertyReadStatus::computed_value, PropertyValue{static_cast<std::int64_t>(group->target_index + 1)}};
        }
        if (descriptor->api_name == "TabOrder") {
            const auto group = tab_order_group(*this, control.id);
            if (!group) return {PropertyReadStatus::unsupported_surface, std::nullopt};
            return {PropertyReadStatus::computed_value, PropertyValue{static_cast<std::int64_t>(group->orders[group->target_index])}};
        }
        if (descriptor->api_name == "Data") {
            if (!control.data_path && control.kind() == ControlKind::radio_button)
                return {PropertyReadStatus::unsupported_surface, std::nullopt};
            if (!control.data_path) return {PropertyReadStatus::computed_value, PropertyValue{std::string{}}};
            std::string name;
            if (const auto table_ref = control.data_path->table()) {
                const auto* table = find_control(table_ref.id());
                if (!table || table->kind() != ControlKind::table || table->name.empty())
                    return {PropertyReadStatus::unsupported_surface, std::nullopt};
                name = "Controls." + table->name + ".CurrentData";
            } else {
                const auto reference = control.data_path->attribute();
                const auto* attribute = reference ? find_attribute(reference.id()) : nullptr;
                if (!attribute || attribute->name.empty() ||
                    (!control.data_path->members.empty() && !has_concrete_member_root(attribute->type) &&
                        !resolve_data_path_type(*control.data_path)))
                    return {PropertyReadStatus::unsupported_surface, std::nullopt};
                name = attribute->name;
            }
            for (const auto& member : control.data_path->members) {
                if (member.name.empty()) return {PropertyReadStatus::unsupported_surface, std::nullopt};
                name += "." + member.name;
            }
            return {PropertyReadStatus::computed_value, PropertyValue{std::move(name)}};
        }
        if (descriptor->api_name == "ValueType") {
            if (control.data_path) {
                const auto type = resolve_data_path_type(*control.data_path);
                if (!type) return {PropertyReadStatus::unsupported_surface, std::nullopt};
                return {PropertyReadStatus::computed_value, PropertyValue{*type}};
            }
            if (control.kind() == ControlKind::choice_field)
                return {PropertyReadStatus::computed_value, PropertyValue{TypeDomainPatternValue{}}};
            if (control.kind() == ControlKind::input_field || control.kind() == ControlKind::radio_button ||
                control.kind() == ControlKind::table) {
                const auto* local = control.extension_properties.find(property);
                if (local && std::holds_alternative<TypeDomainPatternValue>(local->value))
                    return {PropertyReadStatus::computed_value, local->value};
            }
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        }
        if (control.kind() == ControlKind::table && descriptor->api_name == "Tree" &&
            !table_tree_property_available(*this, control)) return {PropertyReadStatus::unsupported_surface, std::nullopt};
        if (is_typed_collection_property(*descriptor)) {
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        }
        if (descriptor->surface == metamodel::PropertySurface::panel_placement) {
            position_control = &control;
        } else if (descriptor->surface == metamodel::PropertySurface::control_payload) {
            properties = extension_properties ? extension_properties : &control.properties();
        } else if (descriptor->surface == metamodel::PropertySurface::control_extension) {
            properties = &control.extension_properties;
        } else {
            return {PropertyReadStatus::unsupported_surface, std::nullopt};
        }
    } else {
        if (!find_location(owner.category, owner.id)) {
            return {PropertyReadStatus::unknown_owner, std::nullopt};
        }
        return {PropertyReadStatus::unsupported_surface, std::nullopt};
    }

    if (descriptor == nullptr || (properties == nullptr && position_control == nullptr)) {
        return {PropertyReadStatus::unknown_property, std::nullopt};
    }
    if (is_typed_collection_property(*descriptor)) {
        return {PropertyReadStatus::unsupported_surface, std::nullopt};
    }
    if (descriptor->api_access == metamodel::ApiAccess::write_only) {
        return {PropertyReadStatus::write_only, std::nullopt};
    }
    if (descriptor->persistence == metamodel::PersistenceClass::unsupported_by_platform) {
        return {PropertyReadStatus::unsupported_surface, std::nullopt};
    }
    if (position_control != nullptr) {
        if (descriptor->api_name == "DefaultControl") {
            const auto& selected = position_control->position.default_control;
            return {selected.is_explicit() ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                PropertyValue{selected.value().value_or(false)}};
        }
        if (descriptor->api_name == "Collapse") {
            const auto& collapse = position_control->position.collapse;
            if (collapse.is_explicit() && collapse.value())
                return {PropertyReadStatus::explicit_value, PropertyValue{*collapse.value()}};
            return {PropertyReadStatus::proven_default, PropertyValue{EnumerationValue{"ControlCollapseMode", "None"}}};
        }
        const auto position_property = find_position_property(position_control->position, descriptor->api_name);
        if (!position_property) return {PropertyReadStatus::unsupported_surface, std::nullopt};
        return std::visit([](const auto* property_value) -> PropertyReadResult {
            using Value = std::remove_cvref_t<decltype(property_value->value())>;
            if constexpr (std::is_same_v<Value, std::int32_t>) {
                return {property_value->is_explicit() ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                    PropertyValue{static_cast<std::int64_t>(property_value->value())}};
            } else {
                return {property_value->is_explicit() ? PropertyReadStatus::explicit_value : PropertyReadStatus::proven_default,
                    PropertyValue{property_value->value()}};
            }
        }, *position_property);
    }
    if (const PropertyEntry* entry = properties->find(descriptor->id)) {
        if (std::holds_alternative<MissingActionSource>(entry->value))
            return {PropertyReadStatus::computed_value, PropertyValue{UndefinedValue{}}};
        return {PropertyReadStatus::explicit_value, entry->value};
    }
    if (descriptor->owner == metamodel::DescriptorOwner::control &&
        descriptor->control_kind == ControlKind::panel && descriptor->api_name == "ShowTabs") {
        const auto* scroll = properties->find(PropertyId::from_name("ScrollPageMode"));
        if (scroll && std::get_if<bool>(&scroll->value) && std::get<bool>(scroll->value)) {
            return {PropertyReadStatus::computed_value, PropertyValue{UndefinedValue{}}};
        }
    }
    if (descriptor->owner == metamodel::DescriptorOwner::form && descriptor->api_name == "CaptionPicture")
        return {PropertyReadStatus::proven_default, PropertyValue{PictureRef{}}};
    if (descriptor->default_value.kind == metamodel::DefaultKind::none) {
        return {PropertyReadStatus::no_default, std::nullopt};
    }
    const auto value = materialize_default(*descriptor);
    if (!value || !property_value_matches(*descriptor, *value)) {
        return {PropertyReadStatus::unknown_default, std::nullopt};
    }
    return {PropertyReadStatus::proven_default, value};
}

PropertyMutationStatus OrdinaryFormDocument::assign_input_field_type(ControlRef owner, TypeDomainPatternValue type) {
    const auto location = find_location(ObjectCategory::control, owner.id());
    if (!location) return PropertyMutationStatus::unknown_owner;
    auto& control = collections_.controls[location->index];
    if (control.kind() != ControlKind::input_field) return PropertyMutationStatus::unsupported_surface;
    if (input_field_editor_type(control) == type) return PropertyMutationStatus::applied;

    auto candidate = control;
    const auto status = select_input_field_controllers(std::get<InputFieldPayload>(candidate.payload),
        candidate.properties(), type, metadata_context_.get(), false);
    if (status != PropertyMutationStatus::applied) return status;
    const auto value_type = PropertyId::from_name("ValueType");
    if (candidate.data_path && resolve_data_path_type(*candidate.data_path) == type)
        candidate.extension_properties.unset(value_type);
    else
        candidate.extension_properties.set_explicit(value_type, std::move(type));
    control = std::move(candidate);
    return PropertyMutationStatus::applied;
}

PropertyMutationStatus OrdinaryFormDocument::assign_input_field_type(
    TableColumnControlRef owner, TypeDomainPatternValue type) {
    const auto location = find_location(ObjectCategory::control, owner.table.id());
    if (!location) return PropertyMutationStatus::unknown_owner;
    auto* table = std::get_if<TablePayload>(&collections_.controls[location->index].payload);
    if (!table) return PropertyMutationStatus::unknown_owner;
    const auto* selected = table->find_column(owner.column, owner.local_id);
    if (!selected || !selected->control) return PropertyMutationStatus::unknown_owner;
    auto* column = table->columns.data() + (selected - table->columns.data());
    if (column->control->kind != ControlKind::input_field) return PropertyMutationStatus::unsupported_surface;
    if (column->control->value_type == type ||
        (!column->control->value_type && type.entries.empty())) return PropertyMutationStatus::applied;

    auto candidate = *column;
    auto& editor = *candidate.control;
    auto previous = std::move(editor.scalar_controller);
    const auto status = select_input_field_controllers(editor, editor.properties, type, metadata_context_.get(), true);
    if (status != PropertyMutationStatus::applied) return status;
    if (previous && input_field_type_has_scalar(type, metadata_context_.get())) {
        if (!table_column_supports_input_qualifiers(type)) previous->input_qualifiers.reset();
        if (!previous->field_settings.empty() || previous->input_qualifiers) {
            if (!editor.scalar_controller)
                editor.scalar_controller.emplace(default_scalar_controller_anchor(editor.extensions));
            editor.scalar_controller->field_settings = std::move(previous->field_settings);
            editor.scalar_controller->input_qualifiers = previous->input_qualifiers;
        }
    }
    if (!candidate.source) candidate.value_type.reset();
    if (type.entries.empty()) editor.value_type.reset();
    else editor.value_type = std::move(type);
    *column = std::move(candidate);
    return PropertyMutationStatus::applied;
}

PropertyMutationStatus OrdinaryFormDocument::set_prop_val(
    ObjectKey owner,
    PropertyId property,
    PropertyValue value) {
    if (!valid_input_extension_scope(owner)) return PropertyMutationStatus::unknown_owner;
    if (owner.chart_series || owner.chart_trendline || owner.chart_equation_area) {
        if (owner.category != ObjectCategory::control || !owner.chart_series || owner.chart_area != ChartAreaKind::none || owner.chart_scale != ChartScaleKind::none || (owner.chart_equation_area && !owner.chart_trendline)) return PropertyMutationStatus::unknown_owner;
        const auto location = find_location(ObjectCategory::control, owner.id);
        if (!location || collections_.controls[location->index].kind() != ControlKind::chart) return PropertyMutationStatus::unknown_owner;
        auto& chart = std::get<ChartPayload>(collections_.controls[location->index].payload);
        auto object = chart_series_object(chart, owner.chart_series);
        if (!object) return PropertyMutationStatus::unknown_owner;
        if (!chart.series_design) return PropertyMutationStatus::read_only;
        if (owner.chart_trendline) {
            auto* trend = std::visit([&](auto* item) -> ChartTrendline* {
                const auto found = std::ranges::find(item->trendlines, owner.chart_trendline, &ChartTrendline::id);
                return found == item->trendlines.end() ? nullptr : &*found;
            }, *object);
            if (!trend) return PropertyMutationStatus::unknown_owner;
            if (owner.chart_equation_area) {
                for (const auto& field : metamodel::chart_label_area_property_descriptors()) if (field.id == property) {
                    if (!normalize_chart_scale_property_value(field, value)) return PropertyMutationStatus::invalid_value;
                    trend->equation_area.set_explicit(property, std::move(value));
                    return PropertyMutationStatus::applied;
                }
            } else for (const auto& field : metamodel::chart_trendline_property_descriptors()) if (field.id == property) {
                if (field.value_codec == metamodel::ValueCodec::chart_equation_area) {
                    if (std::holds_alternative<UndefinedValue>(value)) return PropertyMutationStatus::applied;
                    const auto* reference = std::get_if<ChartEquationAreaRef>(&value);
                    if (!reference) return PropertyMutationStatus::invalid_value;
                    if (!chart_trendline_index(ChartTrendlineRef{reference->owner, reference->series, reference->trendline})) return PropertyMutationStatus::invalid_reference;
                    return PropertyMutationStatus::applied;
                }
                if (!normalize_chart_series_property_value(field, value)) return PropertyMutationStatus::invalid_value;
                trend->properties.set_explicit(property, std::move(value));
                return PropertyMutationStatus::applied;
            }
            return PropertyMutationStatus::unknown_property;
        }
        for (const auto& field : metamodel::chart_series_property_descriptors()) if (field.id == property) {
            if (field.read_only) return PropertyMutationStatus::read_only;
            if (field.name == "Indicator") {
                const auto* boolean = std::get_if<bool>(&value);
                if (!boolean) return PropertyMutationStatus::invalid_value;
                const auto fields = metamodel::chart_series_property_descriptors();
                const auto graph = std::ranges::find(fields, std::string_view{"GraphicalRepresentationType"}, &metamodel::ChartSeriesPropertyDescriptor::name);
                metamodel::set_chart_series_property_value(*object, *graph, EnumerationValue{"ChartSeriesGraphicalRepresentationType", *boolean ? "Line" : "Auto"});
                return PropertyMutationStatus::applied;
            }
            if (!normalize_chart_series_property_value(field, value)) return PropertyMutationStatus::invalid_value;
            metamodel::set_chart_series_property_value(*object, field, std::move(value));
            return field.normal_runtime_only && owner.chart_series != ObjectId{1} ? PropertyMutationStatus::applied_runtime_only : PropertyMutationStatus::applied;
        }
        return PropertyMutationStatus::unknown_property;
    }
    if (owner.chart_scale != ChartScaleKind::none) {
        const auto owners = metamodel::chart_scale_owner_descriptors();
        const auto scale_owner = std::ranges::find(owners, owner.chart_scale, &metamodel::ChartScaleOwnerDescriptor::kind);
        const auto* scale_control = find_control(owner.id);
        if (owner.category != ObjectCategory::control || (owner.chart_area != ChartAreaKind::plot && owner.chart_area != ChartAreaKind::title) || scale_owner == owners.end() || !scale_control || scale_control->kind() != ControlKind::chart) return PropertyMutationStatus::unknown_owner;
        if (owner.chart_area == ChartAreaKind::plot && property == PropertyId::from_name("TitleArea")) return PropertyMutationStatus::read_only;
        for (const auto& field : owner.chart_area == ChartAreaKind::title ? metamodel::chart_label_area_property_descriptors() : metamodel::chart_scale_property_descriptors()) if (field.id == property) {
            if (!normalize_chart_scale_property_value(field, value)) return PropertyMutationStatus::invalid_value;
            const auto location = find_location(ObjectCategory::control, owner.id);
            auto& plot = std::get<ChartPayload>(collections_.controls[location->index].payload).plot_area;
            if (!plot) plot = default_chart_area(ChartAreaKind::plot, true);
            metamodel::set_chart_scale_property_value((*plot).*(scale_owner->member), field, std::move(value));
            return PropertyMutationStatus::applied_unclassified_storage;
        }
        return PropertyMutationStatus::unknown_property;
    }
    if (owner.chart_area != ChartAreaKind::none) {
        if (owner.category != ObjectCategory::control ||
            (owner.chart_area != ChartAreaKind::plot && owner.chart_area != ChartAreaKind::legend && owner.chart_area != ChartAreaKind::title))
            return PropertyMutationStatus::unknown_owner;
        const auto location = find_location(ObjectCategory::control, owner.id);
        if (!location) return PropertyMutationStatus::unknown_owner;
        auto& control = collections_.controls[location->index];
        if (control.kind() != ControlKind::chart) return PropertyMutationStatus::unknown_owner;
        auto& chart = std::get<ChartPayload>(control.payload);
        if (owner.chart_area == ChartAreaKind::plot)
            for (const auto& scale : metamodel::chart_scale_owner_descriptors()) if (scale.id == property)
                return PropertyMutationStatus::read_only;
        auto& stored = owner.chart_area == ChartAreaKind::plot ? chart.plot_area : owner.chart_area == ChartAreaKind::title ? chart.title_area : chart.legend_area;
        ChartArea updated = stored ? *stored : default_chart_area(owner.chart_area, chart_area_visible(chart, owner.chart_area));
        if (owner.chart_area == ChartAreaKind::title && property == PropertyId::from_name("Text"))
            return set_prop_val({ObjectCategory::control, owner.id}, PropertyId::from_name("Title"), std::move(value));
        if (property == PropertyId::from_name("Placement")) {
            const auto* mode = std::get_if<EnumerationValue>(&value);
            if (mode == nullptr) return PropertyMutationStatus::invalid_value;
            const auto placements = metamodel::chart_area_placements(owner.chart_area);
            const auto expected_type = owner.chart_area == ChartAreaKind::plot ? "ChartPlotAreaPlacement" : owner.chart_area == ChartAreaKind::title ? "ChartTitleAreaPlacement" : "ChartLegendPlacement";
            if (mode->type_name != expected_type || std::ranges::find(placements, mode->member) == placements.end())
                return PropertyMutationStatus::invalid_value;
            updated.placement = mode->member;
            updated.explicit_geometry[0] = true;
        } else if (const auto* descriptor = metamodel::find_chart_area_boolean(owner.chart_area, property)) {
            const auto* boolean = std::get_if<bool>(&value);
            if (boolean == nullptr) return PropertyMutationStatus::invalid_value;
            updated.*(descriptor->member) = *boolean;
        } else if (const auto* descriptor = metamodel::find_chart_area_color(owner.chart_area, property)) {
            const auto* color = std::get_if<ColorValue>(&value);
            if (color == nullptr || !valid_chart_style(metamodel::ValueCodec::color, value)) return PropertyMutationStatus::invalid_value;
            updated.*(descriptor->member) = *color;
        } else if (const auto* descriptor = metamodel::find_chart_area_style(owner.chart_area, property)) {
            if (descriptor->border) {
                const auto* border = std::get_if<BorderValue>(&value);
                if (border == nullptr || !valid_border_value(*border)) return PropertyMutationStatus::invalid_value;
                updated.*(descriptor->border) = *border;
            } else if (descriptor->font) {
                const auto* font = std::get_if<FontValue>(&value);
                if (font == nullptr) return PropertyMutationStatus::invalid_value;
                if (!valid_chart_style(metamodel::ValueCodec::font, value)) return PropertyMutationStatus::invalid_value;
                updated.*(descriptor->font) = *font;
            } else {
                const auto* line = std::get_if<LineValue>(&value);
                if (!line) return PropertyMutationStatus::invalid_value;
                try { static_cast<void>(storage::value_codec::encode_line(*line)); }
                catch (const std::exception&) { return PropertyMutationStatus::invalid_value; }
                updated.*(descriptor->line) = *line;
            }
        } else if (owner.chart_area == ChartAreaKind::plot && metamodel::find_chart_plot_format(property) != nullptr) {
            const auto* descriptor = metamodel::find_chart_plot_format(property);
            if (descriptor->text) {
                if (!std::holds_alternative<std::string>(value) &&
                    !(std::holds_alternative<LocalizedStringValue>(value) && valid_localized_string(std::get<LocalizedStringValue>(value))))
                    return PropertyMutationStatus::invalid_value;
                updated.*(descriptor->text) = value;
            } else {
                const auto* enumeration = std::get_if<EnumerationValue>(&value);
                if (enumeration == nullptr || enumeration->type_name != descriptor->enumeration_type ||
                    std::ranges::find(descriptor->members, enumeration->member) == descriptor->members.end())
                    return PropertyMutationStatus::invalid_value;
                updated.*(descriptor->enumeration) = *enumeration;
            }
        } else if (chart_area_coordinate(updated, property) != nullptr) {
            std::string canonical;
            if (const auto* decimal = std::get_if<DecimalValue>(&value)) {
                try { canonical = oof::storage::value_codec::canonical_decimal(decimal->canonical); }
                catch (const std::exception&) { return PropertyMutationStatus::invalid_value; }
            } else if (const auto* integer = std::get_if<std::int64_t>(&value)) {
                canonical = std::to_string(*integer);
            } else return PropertyMutationStatus::invalid_value;
            if (canonical != "0" && canonical != "1" && !canonical.starts_with("0."))
                return PropertyMutationStatus::invalid_value;
            const auto* descriptor = metamodel::find_chart_area_property(property);
            updated.*(descriptor->coordinate) = DecimalValue{std::move(canonical)};
            updated.explicit_geometry[1 + descriptor->coordinate_offset] = true;
        } else return PropertyMutationStatus::unknown_property;
        if (owner.chart_area == ChartAreaKind::legend && property == PropertyId::from_name("Placement")) {
            chart.properties.set_explicit(PropertyId::from_name("ShowLegend"), updated.placement != "None");
        }
        if (owner.chart_area == ChartAreaKind::title && property == PropertyId::from_name("Placement"))
            chart.properties.set_explicit(PropertyId::from_name("ShowTitle"), updated.placement != "None");
        stored = std::move(updated);
        return PropertyMutationStatus::applied_unclassified_storage;
    }
    const metamodel::PropertyDescriptor* descriptor = nullptr;
    PropertySet* properties = nullptr;
    ControlNode* position_control = nullptr;
    ControlNode* property_control = nullptr;
    if (owner.category == ObjectCategory::form) {
        if (owner.id != form_.id) return PropertyMutationStatus::unknown_owner;
        if (form_.extension == FormExtensionKind::constants) {
            if (property == PropertyId::from_name("AllConstants")) {
                const auto* all = std::get_if<bool>(&value);
                if (!all || (!*all && form_.constants_content.empty())) return PropertyMutationStatus::invalid_value;
                if (*all) form_.constants_content.clear();
                return PropertyMutationStatus::applied;
            }
            if (property == PropertyId::from_name("Content")) {
                const auto* content = std::get_if<ArrayValue>(&value);
                if (!content) return PropertyMutationStatus::invalid_value;
                if (content->items.size() > max_constants_content) return PropertyMutationStatus::resource_limit;
                std::vector<UuidValue> constants;
                constants.reserve(content->items.size());
                for (const auto& item : content->items) {
                    const auto* id = std::get_if<UuidValue>(&item);
                    if (!id) return PropertyMutationStatus::invalid_value;
                    constants.push_back(*id);
                }
                if (!valid_constants_content(constants)) return PropertyMutationStatus::invalid_value;
                form_.constants_content = std::move(constants);
                return PropertyMutationStatus::applied;
            }
        }
        if (property == PropertyId::from_name("CurrentControl") || property == PropertyId::from_name("FormOwner")) return PropertyMutationStatus::unsupported_surface;
        if (property == PropertyId::from_name("Controls")) return PropertyMutationStatus::read_only;
        if (property == PropertyId::from_name("UniqueKey") || property == PropertyId::from_name("ChoiceInitialValue")) {
            const auto validation = validate_runtime_value(value);
            if (validation != RuntimeValueValidation::valid)
                return validation == RuntimeValueValidation::invalid ? PropertyMutationStatus::invalid_value :
                    PropertyMutationStatus::unsupported_surface;
            runtime_form_values_.set_explicit(property, std::move(value));
            return PropertyMutationStatus::applied_runtime_only;
        }
        if (property == PropertyId::from_name("WindowOptionsName") || property == PropertyId::from_name("WindowOptionsKey")) {
            if (std::holds_alternative<UndefinedValue>(value) || std::holds_alternative<NullValue>(value)) value = std::string{};
            if (!std::holds_alternative<std::string>(value)) return PropertyMutationStatus::unsupported_surface;
            runtime_form_values_.set_explicit(PropertyId::from_name("WindowOptionsName"), std::move(value));
            return PropertyMutationStatus::applied_runtime_only;
        }
        if (property == PropertyId::from_name("ReadOnly") || property == PropertyId::from_name("MultipleChoice")) {
            if (!std::holds_alternative<bool>(value)) return PropertyMutationStatus::invalid_value;
            runtime_form_values_.set_explicit(property, std::move(value));
            return PropertyMutationStatus::applied_runtime_only;
        }
        if (opening_started_ && (property == PropertyId::from_name("WindowState") ||
                                  property == PropertyId::from_name("WindowAppearanceMode") ||
                                  property == PropertyId::from_name("ChangeWindowAppearanceMode") ||
                                  property == PropertyId::from_name("WindowLocation") ||
                                  property == PropertyId::from_name("WindowDockLocation") ||
                                  property == PropertyId::from_name("ConnectableWindow") ||
                                  property == PropertyId::from_name("AllowNormalState") ||
                                  property == PropertyId::from_name("AllowDockedState") ||
                                  property == PropertyId::from_name("AllowAutohideState") ||
                                  property == PropertyId::from_name("AllowFloatState") ||
                                  property == PropertyId::from_name("AllowJoinWindow")))
            return PropertyMutationStatus::forbidden_after_opening_started;
        const bool is_permission = property == PropertyId::from_name("AllowNormalState") ||
            property == PropertyId::from_name("AllowDockedState") || property == PropertyId::from_name("AllowAutohideState") ||
            property == PropertyId::from_name("AllowFloatState") || property == PropertyId::from_name("AllowJoinWindow");
        const bool is_state = property == PropertyId::from_name("WindowState");
        const bool is_connectable = property == PropertyId::from_name("ConnectableWindow");
        if (is_permission || is_state || is_connectable) {
            if (is_state) {
                const auto* v = std::get_if<EnumerationValue>(&value);
                if (!v || v->type_name != "WindowStateVariant" || (v->member != "Normal" && v->member != "Docked" &&
                    v->member != "Autohide" && v->member != "Float")) return PropertyMutationStatus::invalid_value;
            } else if (!std::holds_alternative<bool>(value)) return PropertyMutationStatus::invalid_value;
            if (window_permissions_.empty()) {
                for (const auto name : {"AllowNormalState", "AllowDockedState", "AllowAutohideState", "AllowFloatState", "AllowJoinWindow"}) {
                    const auto id = PropertyId::from_name(name);
                    const auto initial = get_prop_val(owner, id);
                    if (!initial.value || !std::holds_alternative<bool>(*initial.value)) {
                        window_permissions_.clear();
                        return PropertyMutationStatus::unsupported_surface;
                    }
                    window_permissions_.set_explicit(id, *initial.value);
                }
            }
            if (is_permission) window_permissions_.set_explicit(property, value);
            else form_.properties.set_explicit(property, value);
            const auto state_result = get_prop_val(owner, PropertyId::from_name("WindowState"));
            const auto connect_result = get_prop_val(owner, PropertyId::from_name("ConnectableWindow"));
            if (!state_result.value || !connect_result.value) return PropertyMutationStatus::unsupported_surface;
            const auto* state = std::get_if<EnumerationValue>(&*state_result.value);
            const auto* connect = std::get_if<bool>(&*connect_result.value);
            if (!state || !connect) return PropertyMutationStatus::unsupported_surface;
            const auto state_permission = state->member == "Normal" ? "AllowNormalState" : state->member == "Docked" ? "AllowDockedState" :
                state->member == "Autohide" ? "AllowAutohideState" : "AllowFloatState";
            const bool permitted = std::get<bool>(window_permissions_.find(PropertyId::from_name(state_permission))->value);
            const bool join = std::get<bool>(window_permissions_.find(PropertyId::from_name("AllowJoinWindow"))->value);
            if ((is_state || (is_permission && property != PropertyId::from_name("AllowJoinWindow"))) && !permitted)
                return PropertyMutationStatus::window_state_disallowed_after_assignment;
            if ((is_connectable || property == PropertyId::from_name("AllowJoinWindow")) && *connect && !join)
                return PropertyMutationStatus::window_join_disallowed_after_assignment;
            if ((is_state || is_connectable) && (state->member == "Docked" || state->member == "Autohide") && !*connect)
                return PropertyMutationStatus::window_requires_connectable_after_assignment;
            return is_permission ? PropertyMutationStatus::applied_runtime_only : PropertyMutationStatus::applied;
        }
        const auto* extension_descriptor = form_.extension
            ? metamodel::find_form_extension_property(*form_.extension, property) : nullptr;
        if (!extension_descriptor && std::ranges::any_of(metamodel::form_extension_property_descriptors(),
                [&](const auto& candidate) { return candidate.id == property; }))
            return PropertyMutationStatus::unsupported_surface;
        if (extension_descriptor) {
            if (extension_descriptor->extension_kind != form_.extension)
                return PropertyMutationStatus::unsupported_surface;
            descriptor = extension_descriptor;
            properties = &form_.extension_properties;
        } else {
            descriptor = metamodel::find_form_property(property);
            properties = &form_.properties;
        }
    } else if (owner.category == ObjectCategory::control) {
        const auto location = find_location(ObjectCategory::control, owner.id);
        if (!location) return PropertyMutationStatus::unknown_owner;
        auto& control = collections_.controls[location->index];
        const auto [extension_properties, extension_descriptor] =
            input_extension_property(control, owner.input_field_extension, property);
        if (owner.input_field_extension && !extension_descriptor) return PropertyMutationStatus::unknown_property;
        property_control = &control;
        if (control.kind() == ControlKind::table && property == PropertyId::from_name("Columns"))
            return PropertyMutationStatus::read_only;
        if (control.kind() == ControlKind::list_box && property == PropertyId::from_name("CurrentRow")) {
            const auto* row = std::get_if<ValueListItemRef>(&value);
            if (!row || !row->get()) return PropertyMutationStatus::invalid_value;
            if (!row->is_attached()) return PropertyMutationStatus::applied_runtime_only;
            if (!control.data_path || !control.data_path->members.empty()) return PropertyMutationStatus::unsupported_surface;
            const auto source = attribute_value_list(control.data_path->attribute());
            if (!source) return PropertyMutationStatus::unsupported_surface;
            const auto own = ValueListItemRef::create(*source, *row->id());
            if (own) runtime_list_current_rows_.insert_or_assign(control.id, own->identity_);
            return PropertyMutationStatus::applied_runtime_only;
        }
        if ((control.kind() == ControlKind::input_field || control.kind() == ControlKind::choice_field) &&
            property == PropertyId::from_name("ChoiceList")) {
            const auto* reference = std::get_if<ValueListRef>(&value);
            if (!reference || !reference->get()) return PropertyMutationStatus::invalid_value;
            runtime_choice_lists_.insert_or_assign(control.id, *reference);
            return PropertyMutationStatus::applied_runtime_only;
        }
        if (control.kind() == ControlKind::chart &&
            (property == PropertyId::from_name("SeriesCount") || property == PropertyId::from_name("PointCount")))
            return resize_chart(owner.id, property, value);
        if (control.kind() == ControlKind::chart && property == PropertyId::from_name("ActiveSeries")) {
            const auto* ref = std::get_if<ChartSeriesRef>(&value);
            if (!ref) return PropertyMutationStatus::invalid_value;
            const auto& chart = std::get<ChartPayload>(control.payload);
            if (ref->owner != control.id || std::ranges::none_of(chart.series, [&](const auto& series) { return series.id == ref->series; }))
                return PropertyMutationStatus::invalid_reference;
            control.properties().set_explicit(property, value);
            return PropertyMutationStatus::applied;
        }
        if (control.kind() == ControlKind::chart && property == PropertyId::from_name("ActivePoint"))
            return PropertyMutationStatus::unsupported_surface;
        descriptor = extension_descriptor ? extension_descriptor : metamodel::find_property(control, property);
        if (descriptor == nullptr) return PropertyMutationStatus::unknown_property;
        if (descriptor->surface == metamodel::PropertySurface::control_extension && descriptor->api_name == "Value")
            return PropertyMutationStatus::unsupported_surface;
        if (control.kind() == ControlKind::pivot_chart &&
            (descriptor->api_name == "DataSource" || descriptor->api_name == "Fields"))
            return descriptor->api_name == "Fields" ? PropertyMutationStatus::read_only : PropertyMutationStatus::unsupported_surface;
        if (control.kind() == ControlKind::calendar_field && descriptor->api_name == "SelectedDates")
            return PropertyMutationStatus::read_only;
        if (control.kind() == ControlKind::calendar_field && descriptor->api_name == "CurrentDate") {
            const auto* date = std::get_if<DateValue>(&value);
            if (!date || !calendar_day(*date) || !calendar_selection_mode(control)) return PropertyMutationStatus::invalid_value;
            auto current = *date;
            current.canonical.replace(11, 8, "00:00:00");
            runtime_calendars_.insert_or_assign(control.id, CalendarRuntimeState{std::move(current), {{*date, *date}}});
            return PropertyMutationStatus::applied_runtime_only;
        }
        if ((control.kind() == ControlKind::chart && descriptor->api_name == "DataSource") ||
            (control.kind() == ControlKind::graphical_schema_field && descriptor->api_name == "CurrentItem") ||
            (control.kind() == ControlKind::geographical_schema_field && descriptor->api_name == "ShowedArea") ||
            (control.kind() == ControlKind::table && descriptor->api_name == "CurrentParent"))
            return PropertyMutationStatus::unsupported_surface;
        if (is_string_input_property(*descriptor)) {
            const auto type = effective_input_type(*this, control);
            const auto* list_mode = control.properties().find(PropertyId::from_name("ListChoiceMode"));
            if (!type || !supports_string_input_property(*type, descriptor->api_name) ||
                (list_mode && std::get_if<bool>(&list_mode->value) && std::get<bool>(list_mode->value)))
                return PropertyMutationStatus::unsupported_surface;
        }
        if (control.kind() == ControlKind::panel && descriptor->api_name == "CurrentPage") {
            const auto* page_ref = std::get_if<PageRef>(&value);
            if (page_ref == nullptr) return PropertyMutationStatus::invalid_value;
            const auto* page = find_page(page_ref->id());
            if (page == nullptr) return PropertyMutationStatus::invalid_reference;
            const auto belongs = std::ranges::any_of(control.children, [&](const ChildItemRef& child) {
                const auto* candidate = std::get_if<PageRef>(&child);
                return candidate != nullptr && *candidate == *page_ref;
            });
            const auto* scroll = control.properties().find(PropertyId::from_name("ScrollPageMode"));
            if (!belongs || !page->visible.value() ||
                (scroll != nullptr && std::get_if<bool>(&scroll->value) && std::get<bool>(scroll->value)))
                return PropertyMutationStatus::applied_runtime_only;
            std::get<PanelPayload>(control.payload).current_page = *page_ref;
            return PropertyMutationStatus::applied_runtime_only;
        }
        if (descriptor->api_name == "ZOrder") {
            const auto group = tab_order_group(*this, control.id);
            if (!group) return PropertyMutationStatus::unsupported_surface;
            if (std::ranges::any_of(group->ids, [&](ObjectId id) {
                    return find_control(id)->position.z_order.is_explicit();
                })) return PropertyMutationStatus::unsupported_surface;
            std::int64_t requested = 0;
            if (const auto* integer = std::get_if<std::int64_t>(&value)) requested = *integer;
            else if (const auto* decimal = std::get_if<DecimalValue>(&value)) {
                if (!canonical_chart_decimal(decimal->canonical)) return PropertyMutationStatus::invalid_value;
                const auto whole = std::string_view(decimal->canonical).substr(0, decimal->canonical.find('.'));
                if (whole != "-" && !whole.empty()) {
                    const auto parsed = std::from_chars(whole.data(), whole.data() + whole.size(), requested);
                    if (parsed.ec == std::errc::result_out_of_range)
                        requested = whole.front() == '-' ? std::numeric_limits<std::int64_t>::min() : std::numeric_limits<std::int64_t>::max();
                    else if (parsed.ec != std::errc{} || parsed.ptr != whole.data() + whole.size())
                        return PropertyMutationStatus::invalid_value;
                }
            } else return PropertyMutationStatus::invalid_value;
            const auto bounded = std::clamp(requested, std::int64_t{1}, static_cast<std::int64_t>(group->ids.size()));
            const auto target = static_cast<std::size_t>(bounded - 1);
            if (target == group->target_index) return PropertyMutationStatus::applied;
            std::vector<ChildItemRef>* siblings = nullptr;
            const auto consider = [&](std::vector<ChildItemRef>& children) {
                if (std::ranges::any_of(children, [&](const ChildItemRef& item) {
                        const auto* ref = std::get_if<ControlRef>(&item);
                        return ref != nullptr && ref->id() == control.id;
                    })) siblings = &children;
            };
            consider(form_.children);
            for (auto& page : collections_.pages) consider(page.children);
            for (auto& candidate : collections_.controls) consider(candidate.children);
            if (siblings && siblings->size() != group->ids.size()) siblings = nullptr;
            if (!siblings) {
                std::vector<std::pair<const PropertySet*, std::vector<ChildItemRef>*>> owners{
                    {&form_.panel.properties, &form_.children}};
                for (auto& panel : collections_.controls) {
                    if (panel.kind() != ControlKind::panel) continue;
                    owners.emplace_back(&panel.properties(), &panel.children);
                }
                for (const auto& [properties, children] : owners) {
                    const auto* separate = properties->find(PropertyId::from_name("SeparateByPage"));
                    if (!separate || !std::get_if<bool>(&separate->value) || std::get<bool>(separate->value)) continue;
                    std::vector<Page*> pages;
                    std::vector<ChildItemRef> merged;
                    for (const auto& item : *children) {
                        const auto* page = std::get_if<PageRef>(&item);
                        const auto location = page ? find_location(ObjectCategory::page, page->id()) : std::nullopt;
                        if (!location) { pages.clear(); break; }
                        auto& owned = collections_.pages[location->index];
                        pages.push_back(&owned);
                        merged.insert(merged.end(), owned.children.begin(), owned.children.end());
                    }
                    if (pages.empty() || merged.size() != group->ids.size() ||
                        !std::equal(merged.begin(), merged.end(), group->ids.begin(), [](const auto& item, ObjectId id) {
                            const auto* reference = std::get_if<ControlRef>(&item);
                            return reference && reference->id() == id;
                        })) continue;
                    pages.front()->children = std::move(merged);
                    for (std::size_t index = 1; index < pages.size(); ++index) pages[index]->children.clear();
                    siblings = &pages.front()->children;
                    break;
                }
            }
            if (!siblings) return PropertyMutationStatus::unsupported_surface;
            if (target < group->target_index)
                std::rotate(siblings->begin() + static_cast<std::ptrdiff_t>(target),
                    siblings->begin() + static_cast<std::ptrdiff_t>(group->target_index),
                    siblings->begin() + static_cast<std::ptrdiff_t>(group->target_index + 1));
            else
                std::rotate(siblings->begin() + static_cast<std::ptrdiff_t>(group->target_index),
                    siblings->begin() + static_cast<std::ptrdiff_t>(group->target_index + 1),
                    siblings->begin() + static_cast<std::ptrdiff_t>(target + 1));
            for (std::size_t index = 0; index < siblings->size(); ++index) {
                const auto id = std::get<ControlRef>((*siblings)[index]).id();
                const auto old = std::ranges::find(group->ids, id);
                const auto ordinal = group->orders[static_cast<std::size_t>(old - group->ids.begin())];
                const auto sibling = find_location(ObjectCategory::control, id);
                auto& tab = collections_.controls[sibling->index].position.tab_order;
                if (ordinal == static_cast<std::int32_t>(index + 1)) tab.reset();
                else tab.set(std::optional<std::int32_t>{ordinal});
            }
            return PropertyMutationStatus::applied;
        }
        if (descriptor->api_name == "TabOrder") {
            const auto group = tab_order_group(*this, control.id);
            if (!group) return PropertyMutationStatus::unsupported_surface;
            std::int64_t requested = 0;
            if (const auto* integer = std::get_if<std::int64_t>(&value)) requested = *integer;
            else if (const auto* decimal = std::get_if<DecimalValue>(&value)) {
                if (!canonical_chart_decimal(decimal->canonical)) return PropertyMutationStatus::invalid_value;
                const auto dot = decimal->canonical.find('.');
                const auto whole = std::string_view(decimal->canonical).substr(0, dot);
                if (whole.empty() || whole == "-") requested = 0;
                else {
                    const auto parsed = std::from_chars(whole.data(), whole.data() + whole.size(), requested);
                    if (parsed.ec == std::errc::result_out_of_range) return PropertyMutationStatus::applied;
                    if (parsed.ec != std::errc{} || parsed.ptr != whole.data() + whole.size()) return PropertyMutationStatus::invalid_value;
                }
            } else return PropertyMutationStatus::invalid_value;
            if (requested < 1 || requested > static_cast<std::int64_t>(group->ids.size())) return PropertyMutationStatus::applied;
            std::vector<std::size_t> traversal;
            traversal.reserve(group->ids.size());
            for (std::size_t index = 0; index < group->ids.size(); ++index)
                if (index != group->target_index) traversal.push_back(index);
            std::ranges::stable_sort(traversal, {}, [&](std::size_t index) { return group->orders[index]; });
            traversal.insert(traversal.begin() + static_cast<std::ptrdiff_t>(requested - 1), group->target_index);
            for (std::size_t rank = 0; rank < traversal.size(); ++rank) {
                const auto index = traversal[rank];
                const auto order = static_cast<std::int32_t>(rank + 1);
                if (order == group->orders[index]) continue;
                const auto sibling = find_location(ObjectCategory::control, group->ids[index]);
                auto& position = collections_.controls[sibling->index].position.tab_order;
                if (order == static_cast<std::int32_t>(index + 1)) position.reset();
                else position.set(std::optional<std::int32_t>{order});
            }
            return PropertyMutationStatus::applied;
        }
        if (control.kind() == ControlKind::input_field && descriptor->api_name == "TypeRestriction") {
            TypedValueBudget budget;
            if (!std::holds_alternative<TypeDomainPatternValue>(value) || !validate_typed_value(value, budget))
                return PropertyMutationStatus::invalid_value;
        }
        if (descriptor->api_name == "Data") return PropertyMutationStatus::unsupported_surface;
        if (descriptor->api_name == "ValueType") {
            if (control.data_path) return PropertyMutationStatus::read_only;
            if (control.kind() != ControlKind::choice_field && control.kind() != ControlKind::table)
                return PropertyMutationStatus::unsupported_surface;
            TypedValueBudget budget;
            if (!std::holds_alternative<TypeDomainPatternValue>(value) || !validate_typed_value(value, budget))
                return PropertyMutationStatus::invalid_value;
            if (control.kind() == ControlKind::table) {
                const auto& type = std::get<TypeDomainPatternValue>(value);
                const auto& table = std::get<TablePayload>(control.payload);
                const auto* source = table.source_extension ? metamodel::find_table_source_extension(*table.source_extension) : nullptr;
                const bool valid = source ? source->accepts_type(type) :
                    type.entries.size() == 1 && (type.entries.front() == TypeDomainEntry{.term = TypeDomainTerm::value_table} ||
                        type.entries.front() == TypeDomainEntry{.term = TypeDomainTerm::value_tree});
                if (!valid) return PropertyMutationStatus::invalid_value;
                control.extension_properties.set_explicit(property, std::move(value));
            }
            return PropertyMutationStatus::applied;
        }
        if (control.kind() == ControlKind::table && descriptor->api_name == "Tree" &&
            !table_tree_property_available(*this, control)) return PropertyMutationStatus::unsupported_surface;
        if (is_typed_collection_property(*descriptor)) {
            return (descriptor->value_codec == metamodel::ValueCodec::panel_pages || descriptor->value_codec == metamodel::ValueCodec::chart_series_collection || descriptor->value_codec == metamodel::ValueCodec::chart_points_collection || descriptor->value_codec == metamodel::ValueCodec::chart_gauge_quality_bands ||
                descriptor->value_codec == metamodel::ValueCodec::chart_plot_area || descriptor->value_codec == metamodel::ValueCodec::chart_title_area || descriptor->value_codec == metamodel::ValueCodec::chart_legend_area || descriptor->api_name == "SummarySeries") ? PropertyMutationStatus::read_only : PropertyMutationStatus::unsupported_surface;
        }
        if (descriptor->surface == metamodel::PropertySurface::panel_placement) {
            position_control = &control;
        } else if (descriptor->surface == metamodel::PropertySurface::control_payload) {
            properties = extension_properties ? extension_properties : &control.properties();
        } else if (descriptor->surface == metamodel::PropertySurface::control_extension) {
            properties = &control.extension_properties;
        } else {
            return PropertyMutationStatus::unsupported_surface;
        }
    } else {
        if (!find_location(owner.category, owner.id)) return PropertyMutationStatus::unknown_owner;
        return PropertyMutationStatus::unsupported_surface;
    }
    if (descriptor == nullptr || (properties == nullptr && position_control == nullptr)) return PropertyMutationStatus::unknown_property;
    if (is_typed_collection_property(*descriptor)) return PropertyMutationStatus::unsupported_surface;
    if (descriptor->api_access == metamodel::ApiAccess::read_only) {
        return PropertyMutationStatus::read_only;
    }
    if (descriptor->api_access == metamodel::ApiAccess::unknown && !descriptor->designer_only) {
        return PropertyMutationStatus::unknown_access;
    }
    if (descriptor->persistence == metamodel::PersistenceClass::unsupported_by_platform ||
        descriptor->persistence == metamodel::PersistenceClass::version_specific) {
        return PropertyMutationStatus::unsupported_surface;
    }
    if (property_control && !input_typed_property_applicable(*this, *property_control, *descriptor))
        return PropertyMutationStatus::unsupported_surface;
    if (is_positive_int32_property(*descriptor)) {
        std::optional<std::int32_t> normalized;
        if (const auto* integer = std::get_if<std::int64_t>(&value)) normalized = normalize_positive_int32(std::to_string(*integer));
        else if (const auto* decimal = std::get_if<DecimalValue>(&value)) normalized = normalize_positive_int32(decimal->canonical);
        if (!normalized) return PropertyMutationStatus::invalid_value;
        value = DecimalValue{std::to_string(*normalized)};
    }
    if (!property_value_matches(*descriptor, value)) return PropertyMutationStatus::invalid_value;
    if (property_control != nullptr && property_control->kind() == ControlKind::panel &&
        descriptor->api_name == "ScrollPageMode" && !std::get<bool>(value)) {
        const auto* current = property_control->properties().find(descriptor->id);
        if (current != nullptr && std::get_if<bool>(&current->value) && std::get<bool>(current->value))
            return PropertyMutationStatus::applied;
    }
    if (const auto* enumeration = std::get_if<EnumerationValue>(&value);
        enumeration != nullptr && !property_api_enumeration_matches(*descriptor, *enumeration)) {
        return PropertyMutationStatus::invalid_value;
    }
    if (descriptor->owner == metamodel::DescriptorOwner::form && descriptor->api_name == "CaptionPicture") {
        const auto& picture = std::get<PictureRef>(value);
        if (picture.asset.id()) return PropertyMutationStatus::invalid_value;
        if (picture.has_named_target() && !property_value_references_resolve(*this, value))
            return PropertyMutationStatus::invalid_reference;
        ObjectId old_asset{};
        if (const auto* old = properties->find(descriptor->id))
            if (const auto* old_picture = std::get_if<PictureRef>(&old->value)) old_asset = old_picture->asset.id();
        if (picture.has_named_target()) properties->set_explicit(descriptor->id, std::move(value));
        else properties->unset(descriptor->id);
        remove_unreferenced_caption_asset(old_asset);
        return PropertyMutationStatus::applied;
    }
    if (!property_value_references_resolve(*this, value)) {
        return PropertyMutationStatus::invalid_reference;
    }
    if (descriptor->surface == metamodel::PropertySurface::form_extension &&
        descriptor->extension_kind == FormExtensionKind::report && descriptor->api_name == "ReportResult") {
        if (const auto* target = std::get_if<ControlRef>(&value)) {
            const auto* control = find_control(target->id());
            if (control == nullptr || control->kind() != ControlKind::spreadsheet_document_field)
                return PropertyMutationStatus::invalid_reference;
        }
    }
    if (descriptor->value_codec == metamodel::ValueCodec::context_menu_reference) {
        if (const auto* target = std::get_if<ControlRef>(&value)) {
            const auto* control = find_control(target->id());
            if (control == nullptr || control->kind() != ControlKind::command_bar)
                return PropertyMutationStatus::invalid_reference;
        }
    }
    if (position_control != nullptr) {
        if (descriptor->api_name == "DefaultControl") {
            const auto group = placement_control_group(*this, position_control->id);
            if (!group) return PropertyMutationStatus::unsupported_surface;
            if (std::get<bool>(value)) {
                if (group->owner.category == ObjectCategory::form) {
                    form_.panel.unavailable_default_control.reset();
                } else if (group->owner.category == ObjectCategory::page) {
                    const auto location = find_location(ObjectCategory::page, group->owner.id);
                    collections_.pages[location->index].unavailable_default_control.reset();
                } else {
                    const auto location = find_location(ObjectCategory::control, group->owner.id);
                    if (auto* panel = std::get_if<PanelPayload>(&collections_.controls[location->index].payload))
                        panel->unavailable_default_control.reset();
                }
                for (const auto id : group->controls) {
                    const auto location = find_location(ObjectCategory::control, id);
                    collections_.controls[location->index].position.default_control.reset();
                }
                position_control->position.default_control.set(true);
            } else position_control->position.default_control.reset();
            return PropertyMutationStatus::applied;
        }
        if (descriptor->api_name == "Collapse") {
            const auto& collapse = std::get<EnumerationValue>(value);
            position_control->position.collapse.set(collapse);
            return PropertyMutationStatus::applied_runtime_only;
        }
        const auto position_property = find_position_property(position_control->position, descriptor->api_name);
        if (!position_property) return PropertyMutationStatus::unsupported_surface;
        const bool nonnegative_dimension = descriptor->api_name == "Width" || descriptor->api_name == "Height";
        const bool applied = std::visit([&](auto* property_value) {
            using Value = std::remove_cvref_t<decltype(property_value->value())>;
            if constexpr (std::is_same_v<Value, std::int32_t>) {
                const auto* integer = std::get_if<std::int64_t>(&value);
                if (integer == nullptr || *integer < std::numeric_limits<std::int32_t>::min() ||
                    *integer > std::numeric_limits<std::int32_t>::max() ||
                    (nonnegative_dimension && *integer < 0)) return false;
                property_value->set(static_cast<std::int32_t>(*integer));
            } else {
                const auto* boolean = std::get_if<bool>(&value);
                if (boolean == nullptr) return false;
                property_value->set(*boolean);
            }
            return true;
        }, *position_property);
        return applied ? PropertyMutationStatus::applied : PropertyMutationStatus::invalid_value;
    }
    if (descriptor->value_codec == metamodel::ValueCodec::action_source_reference) {
        if (std::holds_alternative<MissingActionSource>(value)) return PropertyMutationStatus::invalid_reference;
        if (const auto* target = std::get_if<ControlRef>(&value)) {
            const ControlNode* source_control = find_control(target->id());
            if (source_control != nullptr && source_control->kind() != ControlKind::table &&
                source_control->kind() != ControlKind::html_document_field) {
                return PropertyMutationStatus::invalid_reference;
            }
        }
    }
    if (owner.category == ObjectCategory::control && descriptor->control_kind == ControlKind::input_field &&
        descriptor->api_name == "Mask" && !std::get<std::string>(value).empty())
        properties->set_explicit(PropertyId::from_name("Wrap"), false);
    if (owner.category == ObjectCategory::control && descriptor->control_kind == ControlKind::input_field &&
        descriptor->api_name == "ListChoiceMode") {
        properties->set_explicit(PropertyId::from_name("ChoiceListButton"), std::get<bool>(value));
    }
    if (property_control != nullptr && descriptor->control_kind == ControlKind::chart &&
        descriptor->api_name == "ShowLegend") {
        auto& chart = std::get<ChartPayload>(property_control->payload);
        if (chart.legend_area) {
            chart.legend_area->placement = std::get<bool>(value) ? "Auto" : "None";
            chart.legend_area->explicit_geometry[0] = false;
        }
    }
    if (property_control != nullptr && descriptor->control_kind == ControlKind::chart && descriptor->api_name == "ShowTitle") {
        auto& chart = std::get<ChartPayload>(property_control->payload);
        if (chart.title_area) {
            chart.title_area->placement = std::get<bool>(value) ? "Auto" : "None";
            chart.title_area->explicit_geometry[0] = false;
        }
    }
    if (property_control != nullptr && property_control->kind() == ControlKind::button &&
        descriptor->api_name == "DefaultButton") {
        const bool selected = std::get<bool>(value);
        // Assign first: allocation failure must not clear the existing selection.
        properties->set_explicit(descriptor->id, selected);
        if (selected) {
            for (auto& control : collections_.controls) {
                if (control.kind() == ControlKind::button && control.id != owner.id) {
                    control.extension_properties.unset(descriptor->id);
                }
                if (auto* bar = std::get_if<CommandBarPayload>(&control.payload)) {
                    if (bar->stored_default_action) {
                        if (bar->stored_default_action->path.empty()) bar->stored_default_action.reset();
                        else bar->stored_default_action->selected = false;
                    }
                    const auto active = std::ranges::find(bar->buttons, true, &CommandBarButton::default_button);
                    if (active != bar->buttons.end()) {
                        bar->stored_default_action = StoredDefaultAction{std::nullopt, {active->name}, false};
                        active->default_button = false;
                    }
                }
            }
        }
        return PropertyMutationStatus::applied;
    }
    if (property_control && property_control->kind() == ControlKind::calendar_field && descriptor->api_name == "SelectionMode") {
        if (auto state = runtime_calendars_.find(owner.id); state != runtime_calendars_.end())
            change_calendar_selection_mode(state->second.selected_date_spans, calendar_selection_mode(*property_control),
                std::get<EnumerationValue>(value).member);
    }
    properties->set_explicit(descriptor->id, std::move(value));
    if (descriptor->persistence == metamodel::PersistenceClass::runtime_only) {
        return PropertyMutationStatus::applied_runtime_only;
    }
    if (descriptor->persistence == metamodel::PersistenceClass::unclassified ||
        descriptor->storage_codec == metamodel::StorageCodec::unclassified ||
        descriptor->storage_codec == metamodel::StorageCodec::none) {
        return PropertyMutationStatus::applied_unclassified_storage;
    }
    return PropertyMutationStatus::applied;
}

PropertyMutationStatus OrdinaryFormDocument::reset_prop_val(ObjectKey owner, PropertyId property) {
    if (!valid_input_extension_scope(owner)) return PropertyMutationStatus::unknown_owner;
    if (owner.chart_series || owner.chart_trendline || owner.chart_equation_area) {
        if (owner.category != ObjectCategory::control || !owner.chart_series || owner.chart_area != ChartAreaKind::none || owner.chart_scale != ChartScaleKind::none || (owner.chart_equation_area && !owner.chart_trendline)) return PropertyMutationStatus::unknown_owner;
        const auto location = find_location(ObjectCategory::control, owner.id);
        if (!location || collections_.controls[location->index].kind() != ControlKind::chart) return PropertyMutationStatus::unknown_owner;
        auto& chart = std::get<ChartPayload>(collections_.controls[location->index].payload);
        auto object = chart_series_object(chart, owner.chart_series);
        if (!object) return PropertyMutationStatus::unknown_owner;
        if (!chart.series_design) return PropertyMutationStatus::read_only;
        if (owner.chart_trendline) {
            auto* trend = std::visit([&](auto* item) -> ChartTrendline* {
                const auto found = std::ranges::find(item->trendlines, owner.chart_trendline, &ChartTrendline::id);
                return found == item->trendlines.end() ? nullptr : &*found;
            }, *object);
            if (!trend) return PropertyMutationStatus::unknown_owner;
            if (owner.chart_equation_area) {
                for (const auto& field : metamodel::chart_label_area_property_descriptors()) if (field.id == property) {
                    trend->equation_area.unset(property);
                    return PropertyMutationStatus::reset;
                }
            } else for (const auto& field : metamodel::chart_trendline_property_descriptors()) if (field.id == property) {
                if (field.value_codec == metamodel::ValueCodec::chart_equation_area) return PropertyMutationStatus::reset;
                trend->properties.unset(property);
                return PropertyMutationStatus::reset;
            }
            return PropertyMutationStatus::unknown_property;
        }
        for (const auto& field : metamodel::chart_series_property_descriptors()) if (field.id == property) {
            if (field.read_only) return PropertyMutationStatus::read_only;
            if (field.name == "Indicator") {
                const auto fields = metamodel::chart_series_property_descriptors();
                const auto graph = std::ranges::find(fields, std::string_view{"GraphicalRepresentationType"}, &metamodel::ChartSeriesPropertyDescriptor::name);
                metamodel::reset_chart_series_property_value(*object, *graph);
                return PropertyMutationStatus::reset;
            }
            metamodel::reset_chart_series_property_value(*object, field);
            return field.normal_runtime_only && owner.chart_series != ObjectId{1} ? PropertyMutationStatus::reset_runtime_only : PropertyMutationStatus::reset;
        }
        return PropertyMutationStatus::unknown_property;
    }
    if (owner.chart_scale != ChartScaleKind::none) {
        const auto owners = metamodel::chart_scale_owner_descriptors();
        const auto scale_owner = std::ranges::find(owners, owner.chart_scale, &metamodel::ChartScaleOwnerDescriptor::kind);
        const auto* scale_control = find_control(owner.id);
        if (owner.category != ObjectCategory::control || (owner.chart_area != ChartAreaKind::plot && owner.chart_area != ChartAreaKind::title) || scale_owner == owners.end() || !scale_control || scale_control->kind() != ControlKind::chart) return PropertyMutationStatus::unknown_owner;
        if (owner.chart_area == ChartAreaKind::plot && property == PropertyId::from_name("TitleArea")) return PropertyMutationStatus::read_only;
        for (const auto& field : owner.chart_area == ChartAreaKind::title ? metamodel::chart_label_area_property_descriptors() : metamodel::chart_scale_property_descriptors()) if (field.id == property) {
            const auto location = find_location(ObjectCategory::control, owner.id);
            auto& plot = std::get<ChartPayload>(collections_.controls[location->index].payload).plot_area;
            if (plot) metamodel::reset_chart_scale_property_value((*plot).*(scale_owner->member), field);
            return PropertyMutationStatus::reset_unclassified_storage;
        }
        return PropertyMutationStatus::unknown_property;
    }
    if (owner.chart_area != ChartAreaKind::none) {
        if (owner.category != ObjectCategory::control ||
            (owner.chart_area != ChartAreaKind::plot && owner.chart_area != ChartAreaKind::legend && owner.chart_area != ChartAreaKind::title))
            return PropertyMutationStatus::unknown_owner;
        const auto* control = find_control(owner.id);
        if (control == nullptr || control->kind() != ControlKind::chart) return PropertyMutationStatus::unknown_owner;
        if (owner.chart_area == ChartAreaKind::plot)
            for (const auto& scale : metamodel::chart_scale_owner_descriptors()) if (scale.id == property)
                return PropertyMutationStatus::read_only;
        if (owner.chart_area == ChartAreaKind::title && property == PropertyId::from_name("Text"))
            return reset_prop_val({ObjectCategory::control, owner.id}, PropertyId::from_name("Title"));
        if (const auto* descriptor = metamodel::find_chart_area_boolean(owner.chart_area, property)) {
            const auto location = find_location(ObjectCategory::control, owner.id);
            auto& chart = std::get<ChartPayload>(collections_.controls[location->index].payload);
            auto& area = owner.chart_area == ChartAreaKind::plot ? chart.plot_area : owner.chart_area == ChartAreaKind::title ? chart.title_area : chart.legend_area;
            if (area) ((*area).*(descriptor->member)).reset();
            return PropertyMutationStatus::reset_unclassified_storage;
        }
        if (const auto* descriptor = metamodel::find_chart_area_color(owner.chart_area, property)) {
            const auto location = find_location(ObjectCategory::control, owner.id);
            auto& chart = std::get<ChartPayload>(collections_.controls[location->index].payload);
            auto& area = owner.chart_area == ChartAreaKind::plot ? chart.plot_area : owner.chart_area == ChartAreaKind::title ? chart.title_area : chart.legend_area;
            if (area) ((*area).*(descriptor->member)).reset();
            return PropertyMutationStatus::reset_unclassified_storage;
        }
        if (const auto* descriptor = metamodel::find_chart_area_style(owner.chart_area, property)) {
            const auto location = find_location(ObjectCategory::control, owner.id);
            auto& chart = std::get<ChartPayload>(collections_.controls[location->index].payload);
            auto& area = owner.chart_area == ChartAreaKind::plot ? chart.plot_area : owner.chart_area == ChartAreaKind::title ? chart.title_area : chart.legend_area;
            if (area && descriptor->border) ((*area).*(descriptor->border)).reset();
            if (area && descriptor->font) ((*area).*(descriptor->font)).reset();
            if (area && descriptor->line) ((*area).*(descriptor->line)).reset();
            return PropertyMutationStatus::reset_unclassified_storage;
        }
        if (owner.chart_area == ChartAreaKind::plot) {
            if (const auto* descriptor = metamodel::find_chart_plot_format(property)) {
                const auto location = find_location(ObjectCategory::control, owner.id);
                auto& area = std::get<ChartPayload>(collections_.controls[location->index].payload).plot_area;
                if (area && descriptor->text) ((*area).*(descriptor->text)).reset();
                if (area && descriptor->enumeration) ((*area).*(descriptor->enumeration)).reset();
                return PropertyMutationStatus::reset_unclassified_storage;
            }
        }
        const auto defaults = default_chart_area(owner.chart_area, true);
        PropertyValue value;
        if (property == PropertyId::from_name("Placement"))
            value = EnumerationValue{owner.chart_area == ChartAreaKind::plot ? "ChartPlotAreaPlacement" : owner.chart_area == ChartAreaKind::title ? "ChartTitleAreaPlacement" : "ChartLegendPlacement", "Auto"};
        else if (const auto* coordinate = chart_area_coordinate(defaults, property)) value = *coordinate;
        else return PropertyMutationStatus::unknown_property;
        const auto result = set_prop_val(owner, property, std::move(value));
        if (result == PropertyMutationStatus::applied_unclassified_storage) {
            const auto location = find_location(ObjectCategory::control, owner.id);
            auto& chart = std::get<ChartPayload>(collections_.controls[location->index].payload);
            auto& area = owner.chart_area == ChartAreaKind::plot ? chart.plot_area : owner.chart_area == ChartAreaKind::title ? chart.title_area : chart.legend_area;
            const auto* descriptor = metamodel::find_chart_area_property(property);
            area->explicit_geometry[descriptor->coordinate == nullptr ? 0 : 1 + descriptor->coordinate_offset] = false;
            return PropertyMutationStatus::reset_unclassified_storage;
        }
        return result;
    }
    const metamodel::PropertyDescriptor* descriptor = nullptr;
    PropertySet* properties = nullptr;
    ControlNode* position_control = nullptr;
    ControlNode* property_control = nullptr;
    if (owner.category == ObjectCategory::form) {
        if (owner.id != form_.id) return PropertyMutationStatus::unknown_owner;
        if (form_.extension == FormExtensionKind::constants &&
            (property == PropertyId::from_name("Content") || property == PropertyId::from_name("AllConstants"))) {
            form_.constants_content.clear();
            return PropertyMutationStatus::reset;
        }
        if (property == PropertyId::from_name("CurrentControl") || property == PropertyId::from_name("FormOwner")) return PropertyMutationStatus::unsupported_surface;
        if (property == PropertyId::from_name("Controls")) return PropertyMutationStatus::read_only;
        if (property == PropertyId::from_name("UniqueKey") || property == PropertyId::from_name("ChoiceInitialValue")) {
            runtime_form_values_.unset(property);
            return PropertyMutationStatus::reset_runtime_only;
        }
        if (property == PropertyId::from_name("WindowOptionsName") || property == PropertyId::from_name("WindowOptionsKey")) {
            runtime_form_values_.unset(PropertyId::from_name("WindowOptionsName"));
            return PropertyMutationStatus::reset_runtime_only;
        }
        if (property == PropertyId::from_name("ReadOnly") || property == PropertyId::from_name("MultipleChoice")) {
            runtime_form_values_.unset(property);
            return PropertyMutationStatus::reset_runtime_only;
        }
        if (opening_started_ && (property == PropertyId::from_name("WindowState") ||
                                  property == PropertyId::from_name("WindowAppearanceMode") ||
                                  property == PropertyId::from_name("ChangeWindowAppearanceMode") ||
                                  property == PropertyId::from_name("WindowLocation") ||
                                  property == PropertyId::from_name("WindowDockLocation") ||
                                  property == PropertyId::from_name("ConnectableWindow") ||
                                  property == PropertyId::from_name("AllowNormalState") ||
                                  property == PropertyId::from_name("AllowDockedState") ||
                                  property == PropertyId::from_name("AllowAutohideState") ||
                                  property == PropertyId::from_name("AllowFloatState") ||
                                  property == PropertyId::from_name("AllowJoinWindow")))
            return PropertyMutationStatus::forbidden_after_opening_started;
        if (property == PropertyId::from_name("WindowState") || property == PropertyId::from_name("ConnectableWindow") ||
            property == PropertyId::from_name("AllowNormalState") || property == PropertyId::from_name("AllowDockedState") ||
            property == PropertyId::from_name("AllowAutohideState") || property == PropertyId::from_name("AllowFloatState") ||
            property == PropertyId::from_name("AllowJoinWindow")) return PropertyMutationStatus::unsupported_surface;
        const auto* extension_descriptor = form_.extension
            ? metamodel::find_form_extension_property(*form_.extension, property) : nullptr;
        if (!extension_descriptor && std::ranges::any_of(metamodel::form_extension_property_descriptors(),
                [&](const auto& candidate) { return candidate.id == property; }))
            return PropertyMutationStatus::unsupported_surface;
        if (extension_descriptor) {
            if (extension_descriptor->extension_kind != form_.extension)
                return PropertyMutationStatus::unsupported_surface;
            descriptor = extension_descriptor;
            properties = &form_.extension_properties;
        } else {
            descriptor = metamodel::find_form_property(property);
            properties = &form_.properties;
        }
    } else if (owner.category == ObjectCategory::control) {
        const auto location = find_location(ObjectCategory::control, owner.id);
        if (!location) return PropertyMutationStatus::unknown_owner;
        auto& control = collections_.controls[location->index];
        const auto [extension_properties, extension_descriptor] =
            input_extension_property(control, owner.input_field_extension, property);
        if (owner.input_field_extension && !extension_descriptor) return PropertyMutationStatus::unknown_property;
        property_control = &control;
        if (control.kind() == ControlKind::table && property == PropertyId::from_name("Columns"))
            return PropertyMutationStatus::read_only;
        if (control.kind() == ControlKind::list_box && property == PropertyId::from_name("CurrentRow")) {
            runtime_list_current_rows_.erase(control.id);
            return PropertyMutationStatus::reset_runtime_only;
        }
        if ((control.kind() == ControlKind::input_field || control.kind() == ControlKind::choice_field) &&
            property == PropertyId::from_name("ChoiceList"))
            return PropertyMutationStatus::unsupported_surface;
        if (control.kind() == ControlKind::chart &&
            (property == PropertyId::from_name("SeriesCount") || property == PropertyId::from_name("PointCount"))) {
            const auto status = resize_chart(owner.id, property, std::int64_t{0});
            return status == PropertyMutationStatus::applied ? PropertyMutationStatus::reset : status;
        }
        if (control.kind() == ControlKind::chart && property == PropertyId::from_name("ActivePoint"))
            return PropertyMutationStatus::unsupported_surface;
        descriptor = extension_descriptor ? extension_descriptor : metamodel::find_property(control, property);
        if (descriptor == nullptr) return PropertyMutationStatus::unknown_property;
        if (descriptor->surface == metamodel::PropertySurface::control_extension && descriptor->api_name == "Value")
            return PropertyMutationStatus::unsupported_surface;
        if (control.kind() == ControlKind::pivot_chart &&
            (descriptor->api_name == "DataSource" || descriptor->api_name == "Fields"))
            return descriptor->api_name == "Fields" ? PropertyMutationStatus::read_only : PropertyMutationStatus::unsupported_surface;
        if (control.kind() == ControlKind::calendar_field && descriptor->api_name == "SelectedDates")
            return PropertyMutationStatus::read_only;
        if (control.kind() == ControlKind::calendar_field && descriptor->api_name == "CurrentDate") {
            if (auto state = runtime_calendars_.find(control.id); state != runtime_calendars_.end())
                state->second.current_date.reset();
            return PropertyMutationStatus::reset_runtime_only;
        }
        if ((control.kind() == ControlKind::chart && descriptor->api_name == "DataSource") ||
            (control.kind() == ControlKind::graphical_schema_field && descriptor->api_name == "CurrentItem") ||
            (control.kind() == ControlKind::geographical_schema_field && descriptor->api_name == "ShowedArea") ||
            (control.kind() == ControlKind::table && descriptor->api_name == "CurrentParent"))
            return PropertyMutationStatus::unsupported_surface;
        if (is_string_input_property(*descriptor)) {
            const auto type = effective_input_type(*this, control);
            const auto* list_mode = control.properties().find(PropertyId::from_name("ListChoiceMode"));
            if (!type || !supports_string_input_property(*type, descriptor->api_name) ||
                (list_mode && std::get_if<bool>(&list_mode->value) && std::get<bool>(list_mode->value)))
                return PropertyMutationStatus::unsupported_surface;
        }
        if (control.kind() == ControlKind::panel && descriptor->api_name == "CurrentPage")
            return PropertyMutationStatus::unsupported_surface;
        if (descriptor->api_name == "TabOrder") {
            const auto group = tab_order_group(*this, control.id);
            if (!group) return PropertyMutationStatus::unsupported_surface;
            const auto status = set_prop_val(owner, property, static_cast<std::int64_t>(group->target_index + 1));
            return status == PropertyMutationStatus::applied ? PropertyMutationStatus::reset : status;
        }
        if (descriptor->api_name == "Data") return PropertyMutationStatus::unsupported_surface;
        if (descriptor->api_name == "ValueType")
            return control.data_path ? PropertyMutationStatus::read_only : PropertyMutationStatus::unsupported_surface;
        if (control.kind() == ControlKind::table && descriptor->api_name == "Tree" &&
            !table_tree_property_available(*this, control)) return PropertyMutationStatus::unsupported_surface;
        if (is_typed_collection_property(*descriptor)) {
            return (descriptor->value_codec == metamodel::ValueCodec::panel_pages || descriptor->value_codec == metamodel::ValueCodec::chart_series_collection || descriptor->value_codec == metamodel::ValueCodec::chart_points_collection || descriptor->value_codec == metamodel::ValueCodec::chart_gauge_quality_bands ||
                descriptor->value_codec == metamodel::ValueCodec::chart_plot_area || descriptor->value_codec == metamodel::ValueCodec::chart_title_area || descriptor->value_codec == metamodel::ValueCodec::chart_legend_area || descriptor->api_name == "SummarySeries") ? PropertyMutationStatus::read_only : PropertyMutationStatus::unsupported_surface;
        }
        if (descriptor->surface == metamodel::PropertySurface::panel_placement) {
            position_control = &control;
        } else if (descriptor->surface == metamodel::PropertySurface::control_payload) {
            properties = extension_properties ? extension_properties : &control.properties();
        } else if (descriptor->surface == metamodel::PropertySurface::control_extension) {
            properties = &control.extension_properties;
        } else {
            return PropertyMutationStatus::unsupported_surface;
        }
    } else {
        if (!find_location(owner.category, owner.id)) return PropertyMutationStatus::unknown_owner;
        return PropertyMutationStatus::unsupported_surface;
    }
    if (descriptor == nullptr || (properties == nullptr && position_control == nullptr)) return PropertyMutationStatus::unknown_property;
    if (is_typed_collection_property(*descriptor)) return PropertyMutationStatus::unsupported_surface;
    if (descriptor->api_access == metamodel::ApiAccess::read_only) {
        return PropertyMutationStatus::read_only;
    }
    if (descriptor->api_access == metamodel::ApiAccess::unknown && !descriptor->designer_only) {
        return PropertyMutationStatus::unknown_access;
    }
    if (descriptor->persistence == metamodel::PersistenceClass::unsupported_by_platform ||
        descriptor->persistence == metamodel::PersistenceClass::version_specific) {
        return PropertyMutationStatus::unsupported_surface;
    }

    if (property_control && !input_typed_property_applicable(*this, *property_control, *descriptor))
        return PropertyMutationStatus::unsupported_surface;

    if (position_control != nullptr) {
        if (descriptor->api_name == "DefaultControl") {
            if (!placement_control_group(*this, position_control->id)) return PropertyMutationStatus::unsupported_surface;
            position_control->position.default_control.reset();
            return PropertyMutationStatus::reset;
        }
        if (descriptor->api_name == "Collapse") {
            position_control->position.collapse.reset();
            return PropertyMutationStatus::reset_runtime_only;
        }
        const auto position_property = find_position_property(position_control->position, descriptor->api_name);
        if (!position_property) return PropertyMutationStatus::unsupported_surface;
        std::visit([](auto* property_value) { property_value->reset(); }, *position_property);
        return PropertyMutationStatus::reset;
    }

    if (property_control != nullptr && descriptor->control_kind == ControlKind::chart &&
        descriptor->api_name == "ShowLegend") {
        auto& chart = std::get<ChartPayload>(property_control->payload);
        if (chart.legend_area) {
            chart.legend_area->placement = "Auto";
            chart.legend_area->explicit_geometry[0] = false;
        }
    }
    if (property_control != nullptr && descriptor->control_kind == ControlKind::chart && descriptor->api_name == "ShowTitle") {
        auto& chart = std::get<ChartPayload>(property_control->payload);
        if (chart.title_area) {
            chart.title_area->placement = "Auto";
            chart.title_area->explicit_geometry[0] = false;
        }
    }
    ObjectId old_caption_asset{};
    if (descriptor->owner == metamodel::DescriptorOwner::form && descriptor->api_name == "CaptionPicture") {
        if (const auto* old = properties->find(descriptor->id))
            if (const auto* picture = std::get_if<PictureRef>(&old->value)) old_caption_asset = picture->asset.id();
    }
    if (property_control && property_control->kind() == ControlKind::calendar_field && descriptor->api_name == "SelectionMode") {
        if (auto state = runtime_calendars_.find(owner.id); state != runtime_calendars_.end())
            change_calendar_selection_mode(state->second.selected_date_spans, calendar_selection_mode(*property_control), "Single");
    }
    properties->unset(descriptor->id);
    remove_unreferenced_caption_asset(old_caption_asset);
    if (descriptor->persistence == metamodel::PersistenceClass::runtime_only) {
        return PropertyMutationStatus::reset_runtime_only;
    }
    if (descriptor->persistence == metamodel::PersistenceClass::unclassified ||
        descriptor->storage_codec == metamodel::StorageCodec::unclassified ||
        descriptor->storage_codec == metamodel::StorageCodec::none) {
        return PropertyMutationStatus::reset_unclassified_storage;
    }
    return PropertyMutationStatus::reset;
}

ValidationReport OrdinaryFormDocument::validate() const {
    ValidationReport report;
    if (!chart_budget_fits(collections_.controls))
        add_violation(report, InvariantCode::invalid_property, form_.id, {}, "Chart collections exceed the document resource budget");
    TypedValueBudget typed_budget;
    bool typed_values_valid = true;
    const auto check_typed_value = [&](const PropertyValue& value) {
        if (typed_values_valid && !validate_typed_value(value, typed_budget)) typed_values_valid = false;
    };
    const auto check_composite_value = [&](const PropertyValue& value) {
        if (std::holds_alternative<ArrayValue>(value) || std::holds_alternative<StructureValue>(value) || std::holds_alternative<MapValue>(value) ||
            std::holds_alternative<ValueListValue>(value))
            check_typed_value(value);
    };
    const auto check_property_values = [&](const PropertySet& properties, auto&& resolve) {
        properties.for_each_explicit([&](const PropertyEntry& entry) {
            const auto* descriptor = resolve(entry.id);
            if (descriptor && descriptor->value_codec == metamodel::ValueCodec::typed_value) check_typed_value(entry.value);
            else check_composite_value(entry.value);
        });
    };
    check_property_values(form_.properties, [](PropertyId id) { return metamodel::find_form_property(id); });
    check_property_values(form_.extension_properties,
        [&](PropertyId id) { return form_.extension
            ? metamodel::find_form_extension_property(*form_.extension, id) : nullptr; });
    check_property_values(form_.panel.properties, [](PropertyId id) { return metamodel::find_property(ControlKind::panel, id); });
    const auto check_choice_list = [&](ObjectId owner, const ChoiceFieldList& choices) {
        std::set<std::uint32_t> ids;
        bool valid = choices.value_column_width >= 0 && choices.presentation_column_width >= 0;
        for (const auto& item : choices.items) {
            check_typed_value(item.value);
            valid = valid && ids.insert(item.id).second && valid_localized_string(item.presentation) &&
                (!choices.last_assigned_id || *choices.last_assigned_id >= item.id);
        }
        if (!valid)
            add_violation(report, InvariantCode::invalid_property, owner, {},
                "ChoiceList has invalid column widths, item IDs or presentations");
    };
    for (const auto& control : collections_.controls) {
        const auto resolve = [&](PropertyId id) { return metamodel::find_property(control, id); };
        check_property_values(control.properties(), resolve);
        check_property_values(control.extension_properties, resolve);
        if (const auto* field = std::get_if<ChoiceFieldPayload>(&control.payload); field && field->choices)
            check_choice_list(control.id, *field->choices);
        if (const auto* chart = persisted_chart(control)) {
            if (control.kind() != ControlKind::chart)
                check_property_values(chart->properties, [](PropertyId id) {
                    return metamodel::find_property(ControlKind::chart, id);
                });
            const auto check_series = [&](const auto& series) {
                check_typed_value(series.value);
                const auto fields = metamodel::chart_series_property_descriptors();
                check_property_values(series.properties, [&](PropertyId id) -> const metamodel::ChartSeriesPropertyDescriptor* {
                    const auto found = std::ranges::find(fields, id, &metamodel::ChartSeriesPropertyDescriptor::id);
                    return found == fields.end() ? nullptr : &*found;
                });
                for (const auto& trend : series.trendlines) {
                    const auto trend_fields = metamodel::chart_trendline_property_descriptors();
                    check_property_values(trend.properties, [&](PropertyId id) -> const metamodel::ChartSeriesPropertyDescriptor* {
                        const auto found = std::ranges::find(trend_fields, id, &metamodel::ChartSeriesPropertyDescriptor::id);
                        return found == trend_fields.end() ? nullptr : &*found;
                    });
                    trend.equation_area.for_each_explicit([&](const PropertyEntry& entry) { check_composite_value(entry.value); });
                }
            };
            check_series(chart->summary_series);
            if (chart->summary_series.text) check_composite_value(*chart->summary_series.text);
            for (const auto& series : chart->series) {
                check_series(series);
                check_composite_value(series.text);
            }
            for (const auto& point : chart->points) {
                check_composite_value(point.text);
                check_typed_value(point.value);
            }
            for (const auto& cell : chart->values) {
                check_typed_value(cell.value);
                check_typed_value(cell.details);
            }
            for (const auto* area : {chart->plot_area ? &*chart->plot_area : nullptr, chart->title_area ? &*chart->title_area : nullptr,
                    chart->legend_area ? &*chart->legend_area : nullptr}) {
                if (!area) continue;
                if (area->data_table_format) check_composite_value(*area->data_table_format);
                for (const auto* scale : {&area->points_scale, &area->values_scale, &area->additional_values_scale, &area->series_scale}) {
                    for (const auto* value : {&scale->scale_step, &scale->title_text, &scale->label_format})
                        if (*value) check_composite_value(**value);
                    scale->properties.for_each_explicit([&](const PropertyEntry& entry) { check_composite_value(entry.value); });
                }
            }
        } else if (const auto* field = std::get_if<SpreadsheetDocumentFieldPayload>(&control.payload)) {
            const auto* spreadsheet = &field->document;
            check_typed_value(spreadsheet->language_settings.current_language);
            check_typed_value(spreadsheet->language_settings.default_language);
            for (const auto& language : spreadsheet->language_settings.languages) {
                check_typed_value(language.id);
                check_typed_value(language.code);
                check_typed_value(language.description);
            }
            const auto check_format = [&](const SpreadsheetDocumentFormat& format,
                                          metamodel::SpreadsheetFormatRole role = metamodel::SpreadsheetFormatRole::area) {
                check_property_values(format.properties, [role](PropertyId id) -> const metamodel::PropertyDescriptor* {
                    const auto descriptors = metamodel::spreadsheet_format_properties(role);
                    const auto found = std::ranges::find(descriptors, id, &metamodel::PropertyDescriptor::id);
                    return found == descriptors.end() ? nullptr : &*found;
                });
            };
            check_format(spreadsheet->default_format);
            check_format(spreadsheet->default_column_format);
            for (const auto& part : spreadsheet->header_footer_parts) {
                if (part.format) check_format(*part.format);
                if (part.text) check_composite_value(*part.text);
            }
            for (const auto& row : spreadsheet->rows) check_format(row.format);
            for (const auto& column : spreadsheet->columns) check_format(column.format);
            for (const auto& set : spreadsheet->column_sets) {
                check_format(set.default_column_format);
                for (const auto& column : set.columns) check_format(column.format);
            }
            visit_spreadsheet_document_drawings(*spreadsheet, [&](const auto& drawing) {
                check_format(drawing.format, metamodel::SpreadsheetFormatRole::drawing);
                if (drawing.text) check_composite_value(*drawing.text);
                if (drawing.value) check_typed_value(*drawing.value);
                if (drawing.detail_parameter) check_typed_value(*drawing.detail_parameter);
            });
            for (const auto& item : spreadsheet->named_items) check_typed_value(item.name);
            for (const auto& table : spreadsheet->embedded_tables) {
                check_typed_value(table.name);
                check_typed_value(table.area_name);
            }
            for (const auto& cell : spreadsheet->cells) {
                check_composite_value(cell.text);
                if (cell.note) check_composite_value(cell.note->text);
                check_format(cell.format);
                if (cell.typed_value) check_typed_value(cell.typed_value->value);
                if (cell.control) {
                    const auto properties = metamodel::spreadsheet_cell_editor_properties(cell.control->kind);
                    check_property_values(cell.control->properties, [&](PropertyId id) -> const metamodel::PropertyDescriptor* {
                        const auto descriptor = std::ranges::find(properties, id, &metamodel::PropertyDescriptor::id);
                        return descriptor == properties.end() ? nullptr : &*descriptor;
                    });
                    if (cell.control->choices && typed_values_valid &&
                        !validate_value_list_contents(*cell.control->choices, typed_budget, 0)) typed_values_valid = false;
                    for (const auto& event : cell.control->events) {
                        check_typed_value(event.handler);
                        if (event.action_metadata) {
                            check_typed_value(event.action_metadata->name);
                            check_composite_value(event.action_metadata->text);
                            check_composite_value(event.action_metadata->tooltip);
                            check_composite_value(event.action_metadata->description);
                        }
                    }
                }
            }
        } else if (const auto* table = std::get_if<TablePayload>(&control.payload)) {
            for (const auto& column : table->columns) {
                if (!column.control) continue;
                check_property_values(column.control->properties,
                    [&](PropertyId id) { return metamodel::find_property(column.control->kind, id); });
                if (column.control->choices) {
                    if (column.control->kind != ControlKind::choice_field)
                        add_violation(report, InvariantCode::invalid_property, control.id, {},
                            "Table Column ChoiceList requires a ChoiceField editor");
                    check_choice_list(control.id, *column.control->choices);
                }
            }
        }
    }
    if (!typed_values_valid) {
        add_violation(report, InvariantCode::invalid_property, form_.id, {}, "Typed values are invalid or exceed the document depth or node budget");
        return report;
    }
    std::unordered_set<ObjectKey, ObjectKeyHash> seen;

    const auto record_id = [&](ObjectId id, ObjectCategory category) {
        if (!id && category != ObjectCategory::attribute) {
            add_violation(
                report,
                InvariantCode::invalid_id,
                id,
                id,
                "ordinary-form IDs must be nonzero except for Attributes");
        }
        if (!seen.insert(ObjectKey{category, id}).second) {
            add_violation(
                report,
                InvariantCode::duplicate_id,
                id,
                id,
                "ordinary-form object ID is duplicated");
        }
    };

    record_id(form_.id, ObjectCategory::form);
    if (form_.main_attribute.has_value() && find_attribute(form_.main_attribute.id()) == nullptr) {
        add_violation(report, InvariantCode::dangling_reference, form_.id, form_.main_attribute.id(),
            "main form attribute must reference an existing Attribute");
    }
    if (form_.extension && std::ranges::find(metamodel::form_extensions, *form_.extension,
            &metamodel::FormExtensionDescriptor::kind) == metamodel::form_extensions.end()) {
        add_violation(report, InvariantCode::invalid_property, form_.id, form_.id,
            "form extension is not declared by the executable metamodel");
    }
    if (!form_.saved_values.empty() && form_.extension != FormExtensionKind::data_processor &&
        form_.extension != FormExtensionKind::report)
        add_violation(report, InvariantCode::invalid_property, form_.id, {},
            "saved values require a Report or DataProcessor extension");
    if (!form_.constants_content.empty() && (form_.extension != FormExtensionKind::constants ||
        form_.constants_content.size() > max_constants_content || !valid_constants_content(form_.constants_content)))
        add_violation(report, InvariantCode::invalid_property, form_.id, {}, "Invalid Constants form content");
    if (form_.saved_values.size() > max_saved_value_bindings)
        add_violation(report, InvariantCode::invalid_property, form_.id, {}, "too many saved value bindings");
    for (const auto& saved : form_.saved_values) {
        const bool invalid_xml_character = std::ranges::any_of(saved.name, [](unsigned char ch) {
            return ch < 0x20 && ch != '\t' && ch != '\r' && ch != '\n';
        }) || saved.name.find("\xef\xbf\xbe") != std::string::npos ||
            saved.name.find("\xef\xbf\xbf") != std::string::npos;
        if (!valid_typed_uuid(saved.source_id.canonical) || saved.name.find_first_not_of(" \t\r\n") == std::string::npos ||
            invalid_xml_character || !valid_typed_utf8(saved.name))
            add_violation(report, InvariantCode::invalid_property, form_.id, {}, "invalid named saved value binding");
        if (saved.attribute.has_value() && !find_attribute(saved.attribute.id()))
            add_violation(report, InvariantCode::dangling_reference, form_.id, saved.attribute.id(),
                "saved value binding must reference an existing Attribute");
    }
    for (const auto& control : collections_.controls) {
        record_id(control.id, ObjectCategory::control);
    }
    for (const auto& page : collections_.pages) {
        record_id(page.id, ObjectCategory::page);
    }
    for (const auto& attribute : collections_.attributes) {
        record_id(attribute.id, ObjectCategory::attribute);
        if (attribute.keep_on_unbind.value() && !attribute.main.value())
            add_violation(report, InvariantCode::invalid_property, attribute.id, attribute.id,
                "KeepOnUnbind requires an automatically created Attribute");
        if (!type_domain_numeric_precision_normalized(attribute.type))
            add_violation(report, InvariantCode::invalid_property, attribute.id, attribute.id,
                "numeric type-domain precision must be zero when length is zero");
    }
    for (const auto& command : collections_.commands) {
        record_id(command.id, ObjectCategory::command);
    }
    for (const auto& event : collections_.events) {
        record_id(event.id, ObjectCategory::event);
    }
    for (const auto& asset : assets_) {
        record_id(asset.id, ObjectCategory::picture_asset);
        if (asset.transparent_x < -1 || asset.transparent_y < -1 ||
            (asset.uuid && !valid_typed_uuid(asset.uuid->canonical)))
            add_violation(report, InvariantCode::invalid_property, asset.id, {},
                "Invalid picture asset transparency coordinates or UUID");
    }

    const auto require_control = [&](ObjectId source, ControlRef reference) {
        if (find_control(reference.id()) == nullptr) {
            add_violation(
                report,
                InvariantCode::dangling_reference,
                source,
                reference.id(),
                "control reference does not resolve to a control");
        }
    };
    const auto require_page = [&](ObjectId source, PageRef reference) {
        if (find_page(reference.id()) == nullptr) {
            add_violation(
                report,
                InvariantCode::dangling_reference,
                source,
                reference.id(),
                "page reference does not resolve to a page");
        }
    };
    const auto require_attribute = [&](ObjectId source, AttributeRef reference) {
        if (!reference.has_value() || find_attribute(reference.id()) == nullptr) {
            add_violation(
                report,
                InvariantCode::dangling_reference,
                source,
                reference.id(),
                "attribute reference does not resolve to an attribute");
        }
    };
    const auto require_command = [&](ObjectId source, CommandRef reference) {
        if (find_command(reference.id()) == nullptr) {
            add_violation(
                report,
                InvariantCode::dangling_reference,
                source,
                reference.id(),
                "command reference does not resolve to a command");
        }
    };
    const auto require_event = [&](ObjectId source, EventRef reference) {
        if (find_event(reference.id()) == nullptr) {
            add_violation(
                report,
                InvariantCode::dangling_reference,
                source,
                reference.id(),
                "event reference does not resolve to an event");
        }
    };

    std::unordered_map<ObjectId, std::size_t, ObjectIdHash> event_reference_counts;
    const auto require_owned_event = [&]<typename OwnerRef>(
                                         ObjectId source,
                                         EventRef reference,
                                         OwnerRef expected_owner,
                                         auto&& descriptor_lookup) {
        require_event(source, reference);
        const Event* event = find_event(reference.id());
        if (event == nullptr) {
            return;
        }
        ++event_reference_counts[event->id];
        const OwnerRef* actual_owner = std::get_if<OwnerRef>(&event->owner);
        if (actual_owner == nullptr || *actual_owner != expected_owner) {
            add_violation(
                report,
                InvariantCode::invalid_property,
                source,
                event->id,
                "event is listed by an owner different from Event.owner");
        }
        const auto* descriptor = descriptor_lookup(event->name);
        if constexpr (std::is_same_v<OwnerRef, FormRef>) {
            if (descriptor && !descriptor->extension_kinds.empty() &&
                !metamodel::form_event_uses_table(*descriptor, form_.extension)) {
                add_violation(report, InvariantCode::invalid_property, source, event->id,
                    "event requires its declared form extension");
            }
        }
        if (descriptor != nullptr && descriptor->persistence == metamodel::PersistenceClass::unsupported_by_platform) {
            add_violation(report, InvariantCode::invalid_property, source, event->id,
                "event is unavailable as an action on the target ordinary-form owner");
        }
        if (descriptor == nullptr) {
            add_violation(
                report,
                InvariantCode::invalid_property,
                source,
                event->id,
                "event name is not declared for its ordinary-form owner");
        }
    };
    const auto require_picture = [&](ObjectId source, const PictureRef& reference) {
        if (reference.transparent_x < -1 || reference.transparent_y < -1 ||
            (reference.asset.id() && (reference.transparent_x != -1 || reference.transparent_y != -1 || reference.transparent)))
            add_violation(report, InvariantCode::invalid_property, source, {}, "Invalid picture transparency coordinates");
        if (reference.has_named_target()) {
            if (!valid_named_picture_reference(reference)) {
                add_violation(report, InvariantCode::invalid_property, source, reference.asset.id(),
                    "named picture reference requires exactly one valid target");
            }
            return;
        }
        if (!reference.asset.id()) {
            add_violation(report, InvariantCode::dangling_reference, source, reference.asset.id(),
                "picture reference is missing its asset or named target");
            return;
        }
        if (find_asset(reference.asset.id()) == nullptr) {
            add_violation(
                report,
                InvariantCode::dangling_reference,
                source,
                reference.asset.id(),
                "picture reference does not resolve to an asset");
        }
    };

    const auto validate_data_path_target = [&](ObjectId source, const DataPath& path, bool choice_by_owner = false) {
        const ControlNode* table = nullptr;
        if (const auto* table_ref = std::get_if<ControlRef>(&path.source)) {
            table = find_control(table_ref->id());
            if (!*table_ref || !table || table->kind() != ControlKind::table)
                add_violation(report, InvariantCode::dangling_reference, source, table_ref->id(),
                    "DataPath must resolve to a Table");
        } else require_attribute(source, path.attribute());
        if (path.column && (!path.members.empty() ||
            static_cast<std::size_t>(path.column->role) >= metamodel::table_column_data_role_names.size() ||
            !table || !find_current_data_column(*table, path.column->name, path.column->local_id))) {
            add_violation(report, InvariantCode::invalid_property, source, path.table().id(),
                "Column data path requires a unique collection column and one named role");
        }
        if (path.column && path.column->type) {
            try { (void)storage::value_codec::encode_type_domain(*path.column->type); }
            catch (const std::exception&) {
                add_violation(report, InvariantCode::invalid_property, source, path.table().id(),
                    "Column data path has an invalid TypeDomain");
            }
        }
        if (std::ranges::any_of(path.members, &DataPathMember::has_accounting_qualifiers)) {
            const auto* payload = table ? std::get_if<TablePayload>(&table->payload) : nullptr;
            if (!choice_by_owner || path.column || path.members.size() != 1 || !path.members.front().is_accounting_dimension() ||
                !payload || !metamodel::is_accounting_table_source(payload->source_extension))
                add_violation(report, InvariantCode::invalid_property, source, path.table().id(),
                    "Accounting dimension requires a numbered debit or credit ChoiceByOwner link to an accounting table");
            return true;
        }
        if (table && !path.column) {
            const auto* payload = std::get_if<TablePayload>(&table->payload);
            if (payload) {
                if (const auto filter = MetadataContext::resolve_table_row_filter(payload->source_extension, path.members)) {
                    if (!*filter)
                        add_violation(report, InvariantCode::invalid_property, source, table->id,
                            filter->diagnostics().front().message);
                    return true;
                }
                if (const auto current = MetadataContext::resolve_table_current_data(payload->source_extension, path.members)) {
                    if (!*current)
                        add_violation(report, InvariantCode::invalid_property, source, table->id,
                            current->diagnostics().front().message);
                    return true;
                }
            }
        }
        return false;
    };
    const auto validate_input_field_link = [&](ObjectId source, const DataPath& link, bool type_link,
            bool column_editor = false) {
        const auto* table = link.table() ? find_control(link.table().id()) : nullptr;
        const bool target_unavailable = link.table() ? !table || table->kind() != ControlKind::table
            : !link.attribute() || !find_attribute(link.attribute().id());
        const bool independent_target = column_editor && target_unavailable &&
            InputFieldLinks::has_independent_column_target(link);
        const bool current_data = !independent_target && validate_data_path_target(source, link, !type_link);
        if (!current_data && link.table() && std::ranges::any_of(link.members, [](const auto& member) { return !member.uuid; })) {
            const auto* owner = find_control(link.table().id());
            const auto* payload = owner ? std::get_if<TablePayload>(&owner->payload) : nullptr;
            const auto fields = payload ? metamodel::table_source_fields(payload->source_extension,
                metamodel::table_row_kind(*this, *owner)) : std::span<const metamodel::TableSourceFieldDescriptor>{};
            if (link.members.size() != 1 || std::ranges::none_of(fields,
                    [&](const auto& field) { return field.name == link.members.front().name; }))
                add_violation(report, InvariantCode::invalid_property, source, link.table().id(),
                    "Table link requires a named standard field of its source");
        }
        if ((link.column && link.column->type) || link.members.size() > MetadataContext::max_path_depth ||
            std::ranges::any_of(link.members, [&](const auto& member) {
                return member.type || (member.uuid ? !canonical_nonzero_uuid(member.uuid->canonical) : member.name.empty());
            })) {
            add_violation(report, InvariantCode::invalid_property, source, {},
                "InputField link members require a named identity within the supported path");
        }
        if (type_link && link.attribute()) {
            const auto type = resolve_data_path_type(link);
            if (type && (type->entries.size() != 1 ||
                type->entries.front().term != TypeDomainTerm::object || !type->entries.front().type_uuid ||
                !canonical_nonzero_uuid(type->entries.front().type_uuid->canonical))) {
                add_violation(report, InvariantCode::invalid_property, source, link.attribute().id(),
                    "InputField TypeLink source must have one external object type UUID");
            }
        }
    };
    const auto validate_type_link = [&](ObjectId owner, const InputFieldLinks& links, const PropertySet& properties,
            bool column_editor = false) {
        const auto* item = properties.find(PropertyId::from_name("TypeLinkItem"));
        const bool nondefault_item = item && std::holds_alternative<std::int64_t>(item->value) &&
            std::get<std::int64_t>(item->value) != 1;
        if (links.type_link) {
            if (const auto* path = std::get_if<DataPath>(&*links.type_link)) {
                validate_input_field_link(owner, *path, true, column_editor);
            } else {
                const auto& source = std::get<TableEventSource>(*links.type_link);
                const auto* form_ref = std::get_if<FormRef>(&source.owner);
                if (!form_ref || form_ref->id() != form_.id || source.event != type_link_form_event_name || nondefault_item)
                    add_violation(report, InvariantCode::invalid_property, owner, {},
                        "Event TypeLink requires the current Form's ObjectActivationProcessing and item 1");
            }
        } else if (nondefault_item) {
            add_violation(report, InvariantCode::invalid_property, owner, {},
                "InputField TypeLinkItem requires a named TypeLink source");
        }
    };

    const auto validate_property_value = [&](ObjectId source, const PropertyValue& value) {
        std::visit(
            [&](const auto& typed_value) {
                using Value = std::remove_cvref_t<decltype(typed_value)>;
                if constexpr (std::is_same_v<Value, ControlRef>) {
                    require_control(source, typed_value);
                } else if constexpr (std::is_same_v<Value, PageRef>) {
                    require_page(source, typed_value);
                } else if constexpr (std::is_same_v<Value, CommandBarButtonRef>) {
                    if (!context_menu_reference_valid(*this, typed_value)) {
                        add_violation(report, InvariantCode::dangling_reference, source,
                            typed_value.owner.id(), "context menu button path does not resolve");
                    }
                } else if constexpr (std::is_same_v<Value, FormRef>) {
                    if (typed_value.id() != form_.id) {
                        add_violation(report, InvariantCode::dangling_reference, source,
                            typed_value.id(), "form reference does not resolve to this form");
                    }
                } else if constexpr (std::is_same_v<Value, AttributeRef>) {
                    require_attribute(source, typed_value);
                } else if constexpr (std::is_same_v<Value, CommandRef>) {
                    require_command(source, typed_value);
                } else if constexpr (std::is_same_v<Value, PictureRef>) {
                    require_picture(source, typed_value);
                }
            },
            value);
    };

    const auto validate_property_set = [&]<typename Resolve>(
                                           ObjectId source,
                                           const PropertySet& properties,
                                           Resolve&& resolve,
                                           auto surface_is_allowed) {
        properties.for_each_explicit([&](const PropertyEntry& property) {
            if (!property.id || property.state != PropertyState::explicit_value) {
                add_violation(
                    report,
                    InvariantCode::invalid_property,
                    source,
                    {},
                    "stored property entries must have an ID and explicit state");
            }
            const metamodel::PropertyDescriptor* descriptor = resolve(property.id);
            if (descriptor == nullptr || !surface_is_allowed(*descriptor)) {
                add_violation(
                    report,
                    InvariantCode::invalid_property,
                    source,
                    {},
                    "property is not declared for this ordinary-form object surface");
            } else if (property.id != descriptor->id) {
                add_violation(report, InvariantCode::invalid_property, source, {},
                    "stored property must use its canonical metamodel ID");
            } else if (descriptor->persistence == metamodel::PersistenceClass::unsupported_by_platform) {
                add_violation(report, InvariantCode::invalid_property, source, {},
                    "property is unavailable on the ordinary-form platform owner");
            } else if (descriptor->value_codec == metamodel::ValueCodec::form_controls ||
                descriptor->value_codec == metamodel::ValueCodec::panel_pages ||
                descriptor->value_codec == metamodel::ValueCodec::value_list_reference ||
                descriptor->value_codec == metamodel::ValueCodec::value_list_item_reference ||
                descriptor->value_codec == metamodel::ValueCodec::calendar_selected_dates ||
                descriptor->value_codec == metamodel::ValueCodec::table_columns) {
                add_violation(report, InvariantCode::invalid_property, source, {},
                    "form item collections are owned objects and cannot be stored as properties");
            } else if (!property_value_matches(*descriptor, property.value)) {
                add_violation(
                    report,
                    InvariantCode::invalid_property,
                    source,
                    {},
                    std::string(descriptor->xml_name) + " property value does not match its metamodel value kind");
            }
            if (descriptor != nullptr && descriptor->value_codec == metamodel::ValueCodec::context_menu_reference) {
                if (const auto* target = std::get_if<ControlRef>(&property.value)) {
                    const auto* control = find_control(target->id());
                    if (control != nullptr && control->kind() != ControlKind::command_bar)
                        add_violation(report, InvariantCode::invalid_property, source,
                            target->id(), "ContextMenu control reference must resolve to a CommandBar");
                }
            }
            if (descriptor && descriptor->surface == metamodel::PropertySurface::form_extension &&
                descriptor->extension_kind == FormExtensionKind::report && descriptor->api_name == "ReportResult") {
                if (const auto* target = std::get_if<ControlRef>(&property.value)) {
                    // Designer preserves the stored ReportResult identity even after its target is removed.
                    if (!target->id() || target->id().value() >= std::numeric_limits<std::uint32_t>::max())
                        add_violation(report, InvariantCode::invalid_property, source, target->id(),
                            "ReportResult requires a positive uint32 control identity distinct from Undefined");
                    return;
                }
            }
            validate_property_value(source, property.value);
        });
    };

    const auto validate_position = [&](ObjectId source, const Position& position, bool page_boundaries) {
        if (const auto& sheet = position.spreadsheet) {
            if (!sheet->begin.row || !sheet->begin.column || !sheet->end.row || !sheet->end.column)
                add_violation(report, InvariantCode::invalid_property, source, {},
                    "Spreadsheet anchors require positive row and column coordinates");
            if (position.left.value() || position.top.value() || position.width.value() || position.height.value() ||
                position.default_control.is_explicit() || position.tab_order.is_explicit() ||
                position.z_order.is_explicit() || position.collapse.is_explicit() ||
                !position.bindings.anchors.empty() || !position.bindings.dimensions.empty() ||
                position.bindings.manual_horizontal.value() || position.bindings.manual_vertical.value())
                add_violation(report, InvariantCode::invalid_property, source, {},
                    "SpreadsheetPosition conflicts with window geometry");
        }
        if (position.collapse.value() && !property_value_matches(
                *metamodel::find_property(ControlKind::panel, PropertyId::from_name("Collapse")),
                PropertyValue{*position.collapse.value()}))
            add_violation(report, InvariantCode::invalid_property, source, {}, "Position Collapse must use a known ControlCollapseMode member");
        if (!page_boundaries && (position.width.value() < 0 || position.height.value() < 0)) {
            add_violation(
                report,
                InvariantCode::invalid_property,
                source,
                {},
                "Position dimensions must be non-negative");
        }
        std::array<bool, 6> anchor_coordinates{};
        for (const auto& binding : position.bindings.anchors) {
            const auto coordinate = static_cast<std::size_t>(binding.coordinate);
            if (coordinate >= anchor_coordinates.size() || anchor_coordinates[coordinate]) {
                add_violation(
                    report,
                    InvariantCode::invalid_property,
                    source,
                    {},
                    "Position contains a duplicate binding coordinate");
            } else {
                anchor_coordinates[coordinate] = true;
            }
            if (binding.target.has_value()) {
                require_control(source, *binding.target);
            }
            const auto target_coordinate = static_cast<std::size_t>(binding.target_coordinate);
            if (target_coordinate >= anchor_coordinates.size()) {
                add_violation(
                    report,
                    InvariantCode::invalid_property,
                    source,
                    {},
                    "Position contains an invalid target binding coordinate");
            }
            if (binding.proportional.has_value()) {
                const auto& target = *binding.proportional;
                const auto proportional_coordinate = static_cast<std::size_t>(target.coordinate);
                if (proportional_coordinate >= anchor_coordinates.size()) {
                    add_violation(
                        report,
                        InvariantCode::invalid_property,
                        source,
                        {},
                        "Position contains an invalid proportional target coordinate");
                }
                if (target.target.has_value()) {
                    require_control(source, *target.target);
                }
            }
        }
        std::array<bool, 5> binding_dimensions{};
        for (const auto& binding : position.bindings.dimensions) {
            const auto dimension = static_cast<std::size_t>(binding.dimension);
            if (dimension >= binding_dimensions.size() || binding_dimensions[dimension]) {
                add_violation(
                    report,
                    InvariantCode::invalid_property,
                    source,
                    {},
                    "Position contains a duplicate dimension binding");
            } else {
                binding_dimensions[dimension] = true;
            }
        }
    };

    const auto child_id = [](const ChildItemRef& child) {
        return std::visit([](const auto& reference) { return reference.id(); }, child);
    };
    const auto child_key = [](const ChildItemRef& child) {
        return std::visit(
            [](const auto& reference) {
                using ReferenceType = std::remove_cvref_t<decltype(reference)>;
                if constexpr (std::is_same_v<ReferenceType, ControlRef>) {
                    return ObjectKey{ObjectCategory::control, reference.id()};
                } else {
                    return ObjectKey{ObjectCategory::page, reference.id()};
                }
            },
            child);
    };
    const auto require_child = [&](ObjectId source, const ChildItemRef& child) {
        std::visit(
            [&](const auto& reference) {
                using ReferenceType = std::remove_cvref_t<decltype(reference)>;
                if constexpr (std::is_same_v<ReferenceType, ControlRef>) {
                    require_control(source, reference);
                } else {
                    require_page(source, reference);
                }
            },
            child);
    };

    for (const ChildItemRef& child : form_.children) {
        require_child(form_.id, child);
    }
    std::set<std::string_view> form_event_names;
    for (const EventRef event : form_.events) {
        require_owned_event(
            form_.id,
            event,
            FormRef{form_.id},
            [](std::string_view name) { return metamodel::find_form_event(name); });
        if (const Event* resolved = find_event(event.id());
            resolved != nullptr && !form_event_names.insert(resolved->name).second) {
            add_violation(
                report,
                InvariantCode::invalid_property,
                form_.id,
                resolved->id,
                "event name occurs more than once for the same owner");
        }
    }
    std::set<std::string_view> panel_event_names;
    for (const EventRef event : form_.panel_events) {
        require_owned_event(form_.id, event, FormPanelRef{FormRef{form_.id}},
            [](std::string_view name) { return metamodel::find_event(ControlKind::panel, name); });
        if (const Event* resolved = find_event(event.id());
            resolved != nullptr && !panel_event_names.insert(resolved->name).second) {
            add_violation(report, InvariantCode::invalid_property, form_.id, resolved->id,
                "event name occurs more than once for the same owner");
        }
    }
    const auto validate_input_extension_properties = [&](ObjectId owner, const InputFieldExtensions& extensions) {
        for (const auto& extension : extensions) {
            const auto descriptors = metamodel::input_field_extension_property_descriptors(extension.kind);
            validate_property_set(owner, extension.properties, [&](PropertyId id) -> const metamodel::PropertyDescriptor* {
                const auto descriptor = std::ranges::find(descriptors, id, &metamodel::PropertyDescriptor::id);
                return descriptor == descriptors.end() ? nullptr : &*descriptor;
            }, [](const auto&) { return true; });
        }
    };

    enum class ScalarControllerOwner { input_field, table_column, spreadsheet_cell };
    const auto validate_scalar_controller = [&](ObjectId owner, const std::optional<ScalarControllerPlacement>& placement,
        const InputFieldExtensions& extensions, const std::optional<TypeDomainPatternValue>& type,
        const PropertySet& properties, ScalarControllerOwner controller_owner) {
        if (!placement) return;
        const auto* list_choice = properties.find(PropertyId::from_name("ListChoiceMode"));
        const bool scalar_type = type && (input_field_type_has_scalar(*type, metadata_context_.get(), true) ||
            (controller_owner == ScalarControllerOwner::input_field && extensions.empty() &&
                input_field_defined_type_value_list(*type, metadata_context_.get())));
        if (!scalar_type || (list_choice && list_choice->value == PropertyValue{true}) ||
            (placement->after && !has_input_field_extension(extensions, *placement->after)) ||
            (placement->input_qualifiers && controller_owner != ScalarControllerOwner::spreadsheet_cell &&
                !(controller_owner == ScalarControllerOwner::table_column && type &&
                    table_column_supports_input_qualifiers(*type))))
            add_violation(report, InvariantCode::invalid_property, owner, {},
                "Scalar controller requires a compatible ValueType and a valid placement");
        if (!placement->mask.empty() && (controller_owner != ScalarControllerOwner::input_field ||
            !extensions.empty() || !type || type->entries.size() != 1 ||
            type->entries.front().term != TypeDomainTerm::date ||
            type->entries.front().date != DateQualifiers{true, false}))
            add_violation(report, InvariantCode::invalid_property, owner, {},
                "Scalar controller Mask requires a standalone calendar-date InputField");
        validate_property_set(owner, placement->field_settings, [](PropertyId id) -> const metamodel::PropertyDescriptor* {
            const auto* descriptor = metamodel::find_property(ControlKind::input_field, id);
            return descriptor && std::ranges::find(metamodel::scalar_input_field_settings, descriptor->api_name) !=
                metamodel::scalar_input_field_settings.end() ? descriptor : nullptr;
        }, [](const auto&) { return true; });
    };

    validate_property_set(
        form_.id,
        form_.properties,
        [](PropertyId id) { return metamodel::find_form_property(id); },
        [](const metamodel::PropertyDescriptor& descriptor) {
            return descriptor.surface == metamodel::PropertySurface::form;
        });
    validate_property_set(form_.id, form_.extension_properties,
        [&](PropertyId id) { return form_.extension
            ? metamodel::find_form_extension_property(*form_.extension, id) : nullptr; },
        [&](const metamodel::PropertyDescriptor& descriptor) {
            return descriptor.surface == metamodel::PropertySurface::form_extension &&
                form_.extension && descriptor.extension_kind == form_.extension;
        });

    const auto validate_level_lines = [&](ObjectId owner, const std::vector<LevelLine>& lines) {
        if (std::ranges::any_of(lines, [](const auto& line) {
                return line.orientation != LevelLineOrientation::horizontal &&
                    line.orientation != LevelLineOrientation::vertical;
            }))
            add_violation(report, InvariantCode::invalid_property, owner, {},
                "LevelLines requires Horizontal or Vertical orientation");
    };
    validate_level_lines(form_.id, form_.panel.level_lines);
    validate_property_set(form_.id, form_.panel.properties,
        [](PropertyId id) -> const metamodel::PropertyDescriptor* {
            return metamodel::Metamodel::instance().root_panel_property(id);
        },
        [](const metamodel::PropertyDescriptor& descriptor) { return descriptor.surface == metamodel::PropertySurface::control_payload &&
            descriptor.persistence == metamodel::PersistenceClass::persisted_editable; });

    for (const auto& command : collections_.commands) {
        if (const auto& picture = command.picture.value(); picture.has_value()) {
            require_picture(command.id, *picture);
        }
    }

    const auto validate_standard_action = [&](const StandardMenuAction& standard, const ControlNode& control,
        bool command_bar_root, const auto& invalid) {
        if (metamodel::find_standard_menu_command(standard.command) == nullptr) {
            invalid("unknown StandardAction command");
        }
        if (standard.context_source.has_value() != (standard.context == StandardMenuActionContext::command_source))
            invalid("StandardAction contextSourceId requires CommandSource context");
        if (standard.context_group.has_value() != (standard.context == StandardMenuActionContext::platform_group))
            invalid("StandardAction contextGroup requires CommandGroup context");
        if (!standard.automatic_context && (standard.context != StandardMenuActionContext::platform_group ||
            !metamodel::allows_explicit_standard_menu_group(standard.command, standard.source, standard.context_group)))
            invalid("StandardAction explicit context requires a supported platform command group");
        switch (standard.context) {
            case StandardMenuActionContext::platform_group:
                if (!standard.context_group || !metamodel::find_platform_command_group(*standard.context_group) ||
                    (standard.command == StandardMenuCommand::close &&
                     standard.context_group != PlatformCommandGroup::actions) ||
                    standard.command_bar.id() || standard.submenu)
                    invalid("StandardAction requires a supported platform command group");
                break;
            case StandardMenuActionContext::command_bar: {
                const auto* command_bar = find_control(standard.command_bar.id());
                if (!command_bar || command_bar->kind() != ControlKind::command_bar || standard.submenu)
                    invalid("StandardAction commandBarId must resolve to a CommandBar control");
                break;
            }
            case StandardMenuActionContext::submenu:
            case StandardMenuActionContext::command_source:
                if (!standard.submenu || standard.submenu->source || standard.submenu->owner.id() != control.id ||
                    standard.command_bar.id().value() != 0 ||
                    !submenu_reference_resolves(*this, *standard.submenu, standard.context_source))
                    invalid("StandardAction collection must resolve in the same CommandBar");
                break;
            case StandardMenuActionContext::default_context:
            case StandardMenuActionContext::form:
            case StandardMenuActionContext::unassigned:
                if (standard.command_bar.id().value() != 0 || standard.submenu)
                    invalid("StandardAction context cannot have a menu reference");
                break;
            default: invalid("unknown StandardAction context");
        }
        if (standard.source == StandardMenuActionSource::control) {
            const auto id = standard.source_control.id();
            if (id.value() == 0 || id.value() > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) ||
                find_control(id) == nullptr)
                invalid("StandardAction sourceControlId must be a positive int32 reference to an existing control");
        } else if (standard.source == StandardMenuActionSource::unavailable_control) {
            const auto id = standard.source_control.id().value();
            if (!command_bar_root || standard.command != StandardMenuCommand::close ||
                standard.context != StandardMenuActionContext::default_context || id == 0 ||
                id > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()))
                invalid("StandardAction UnavailableControl requires a positive int32 source on a CommandBar root Close action with Default context");
        } else {
            if (standard.source == StandardMenuActionSource::missing_control) {
                if (standard.context != StandardMenuActionContext::default_context)
                    invalid("StandardAction MissingControl requires Default context");
            } else if (standard.source != StandardMenuActionSource::form && standard.source != StandardMenuActionSource::all_sources) {
                invalid("unknown StandardAction source");
            }
            if (standard.source_control.id().value() != 0)
                invalid("StandardAction sourceControlId requires source Control");
        }
    };

    for (const auto& event : collections_.events) {
        if (event.handler.empty() && !event.standard_action) {
            add_violation(
                report,
                InvariantCode::invalid_property,
                event.id,
                event.id,
                "event handler must not be empty");
        }
        if (event.standard_action) {
            const auto& action = *event.standard_action;
            const auto* owner = std::get_if<ControlRef>(&event.owner);
            const auto* control = owner ? find_control(owner->id()) : nullptr;
            const auto invalid = [&](std::string message) {
                add_violation(report, InvariantCode::invalid_property, event.id, event.id, std::move(message));
            };
            if (!event.handler.empty() || event.action_metadata || !control ||
                control->kind() != ControlKind::button || event.name != "Click") {
                invalid("Standard actions for events require an owned Button.Click");
            } else if (action.context == StandardMenuActionContext::submenu ||
                       action.context == StandardMenuActionContext::command_source) {
                invalid("Button.Click requires a context resolvable outside its menu collections");
            } else {
                validate_standard_action(action, *control, false, invalid);
            }
        }
        std::visit(
            [&](const auto& owner) {
                using Owner = std::remove_cvref_t<decltype(owner)>;
                if constexpr (std::is_same_v<Owner, FormRef>) {
                    if (owner.id() != form_.id) {
                        add_violation(
                            report,
                            InvariantCode::dangling_reference,
                            event.id,
                            owner.id(),
                            "event owner does not resolve to the form");
                    }
                } else if constexpr (std::is_same_v<Owner, ControlRef>) {
                    require_control(event.id, owner);
                } else if constexpr (std::is_same_v<Owner, FormPanelRef>) {
                    if (owner.form.id() != form_.id)
                        add_violation(report, InvariantCode::dangling_reference, event.id, owner.form.id(),
                            "event owner does not resolve to the root Panel");
                } else {
                    require_control(event.id, owner.table);
                    const auto* table = find_control(owner.table.id());
                    const auto* payload = table ? std::get_if<TablePayload>(&table->payload) : nullptr;
                    if (!payload || std::ranges::none_of(payload->columns, [&](const auto& column) {
                            return column.name == owner.column && column.control.has_value();
                        }))
                        add_violation(report, InvariantCode::dangling_reference, event.id, owner.table.id(),
                            "event owner does not resolve to a Table Column editor");
                }
            },
            event.owner);
    }

    std::unordered_map<ObjectKey, std::size_t, ObjectKeyHash> parent_counts;
    const auto register_parent = [&](ObjectId source, const ChildItemRef& child, bool inside_spreadsheet) {
        const ObjectId id = child_id(child);
        const ObjectKey key = child_key(child);
        const bool resolves = std::visit(
            [&](const auto& reference) {
                using ReferenceType = std::remove_cvref_t<decltype(reference)>;
                if constexpr (std::is_same_v<ReferenceType, ControlRef>) {
                    return find_control(reference.id()) != nullptr;
                } else {
                    return find_page(reference.id()) != nullptr;
                }
            },
            child);
        if (!resolves) {
            return;
        }
        if (const auto* ref = std::get_if<ControlRef>(&child)) {
            const auto* control = find_control(ref->id());
            if (control->position.spreadsheet.has_value() != inside_spreadsheet)
                add_violation(report, InvariantCode::invalid_property, id, source,
                    "SpreadsheetPosition belongs to a direct child of SpreadsheetDocumentField");
        }
        const std::size_t count = ++parent_counts[key];
        if (count > 1) {
            add_violation(
                report,
                InvariantCode::multiple_parents,
                source,
                id,
                "child item appears in more than one authoritative child sequence");
        }
    };
    for (const ChildItemRef& child : form_.children) {
        register_parent(form_.id, child, false);
    }

    std::size_t default_button_count = 0;
    for (const auto& control : collections_.controls) {
        if (const auto* panel = std::get_if<PanelPayload>(&control.payload))
            validate_level_lines(control.id, panel->level_lines);
        if (control.kind() == ControlKind::button) {
            const auto* selected = control.extension_properties.find(PropertyId::from_name("DefaultButton"));
            if (selected != nullptr && std::holds_alternative<bool>(selected->value) &&
                std::get<bool>(selected->value) && ++default_button_count > 1) {
                add_violation(report, InvariantCode::invalid_property, control.id, {},
                    "the form may have only one DefaultButton");
            }
        }
        const std::vector<CommandBarButton>* owned_buttons = nullptr;
        const CommandBarButtonsState* owned_buttons_state = nullptr;
        if (const auto* button = std::get_if<ButtonPayload>(&control.payload)) {
            owned_buttons = &button->buttons;
            owned_buttons_state = &button->buttons_state;
        }
        const auto* command_bar = std::get_if<CommandBarPayload>(&control.payload);
        if (command_bar != nullptr) {
            const auto* secondary = control.properties().find(PropertyId::from_name("Secondary"));
            if (control.name.empty() && secondary && secondary->value == PropertyValue{false})
                add_violation(report, InvariantCode::invalid_property, control.id, {},
                    "Primary CommandBar requires a name");
            owned_buttons = &command_bar->buttons;
            owned_buttons_state = &command_bar->buttons_state;
        }
        if (owned_buttons != nullptr) {
            std::map<ObjectId, std::vector<ObjectId>> source_edges;
            std::set<ObjectId> source_ids;
            std::set<ObjectId> standard_source_ids;
            std::set<PlatformCommandGroup> platform_groups;
            std::set<PlatformCommandGroup> unowned_platform_groups;
            std::map<std::string_view, const CommandBarButton*> action_definitions;
            std::vector<const CommandBarButton*> action_references;
            using CommandIdentityKey = std::pair<std::string_view, std::int64_t>;
            std::set<CommandIdentityKey> command_identities;
            std::set<CommandIdentityKey> menu_reference_targets;
            ObjectId current_source;
            if (owned_buttons_state->platform_group)
                add_violation(report, InvariantCode::invalid_property, control.id, {},
                    "A platform command group belongs to a submenu or a named CommandSource");
            if (command_bar) {
                for (const auto& source : command_bar->command_sources) {
                    if (!source.id || source.id.value() > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) ||
                        !source_ids.insert(source.id).second)
                        add_violation(report, InvariantCode::invalid_property, control.id, {},
                            "CommandSource IDs must be unique positive int32 values");
                    const auto* group = source.buttons_state.platform_group
                        ? metamodel::find_platform_command_group(*source.buttons_state.platform_group) : nullptr;
                    if (source.standard_context || (group && group->storage_namespace == metamodel::form_command_namespace)) {
                        if (source.standard_context && (source.id.value() == 4 || group ||
                            metamodel::find_platform_command_group(metamodel::form_command_namespace, source.id.value())))
                            add_violation(report, InvariantCode::invalid_property, control.id, {},
                                "A custom standard context must have a distinct ID and cannot specify a platform command group");
                        standard_source_ids.insert(source.id);
                    }
                }
            }
            const auto validate_buttons = [&](const auto& self, const std::vector<CommandBarButton>& items,
                                              const CommandBarButtonsState& state, std::size_t depth) -> void {
                if (depth > 256) {
                    add_violation(report, InvariantCode::invalid_property, control.id, {}, "button menu nesting is too deep");
                    return;
                }
                if (const auto& group = state.platform_group;
                    group && (!metamodel::find_platform_command_group(*group) || !platform_groups.insert(*group).second))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "A platform command group must be known and owned by a single menu collection");
                std::set<std::string> names;
                for (const auto& item : items) names.insert(item.name);
                const auto invalid_state = [&](std::string reason) {
                    add_violation(report, InvariantCode::invalid_property, control.id, {}, std::move(reason));
                };
                if (state.placement && state.placement->before_button &&
                    (state.placement->before_button->empty() || !names.contains(*state.placement->before_button)))
                    invalid_state("AutomaticButtons BeforeButton must name a sibling button");
                if (state.placement && state.placement->additional_buttons != 0 &&
                    (state.placement->before_button || items.size() + state.placement->additional_buttons >
                        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())))
                    invalid_state("AutomaticButtons additionalButtons requires AfterLastButton and a valid placement");
                std::set<std::string> included;
                for (const auto& name : state.included_buttons)
                    if (name.empty() || !names.contains(name) || !included.insert(name).second)
                        invalid_state("AutomaticButtons ButtonRef names must be non-empty, unique sibling references");
                for (const auto& item : items) {
                    const auto invalid = [&](std::string reason) {
                        add_violation(report, InvariantCode::invalid_property, control.id, {}, std::move(reason));
                    };
                    if (item.default_button) {
                        const auto* secondary = control.properties().find(PropertyId::from_name("Secondary"));
                        if (control.kind() != ControlKind::command_bar || secondary == nullptr ||
                            !std::holds_alternative<bool>(secondary->value) || std::get<bool>(secondary->value) ||
                            item.type != CommandBarButtonKind::action || depth != 0 || current_source ||
                            (command_bar != nullptr && command_bar->stored_default_action))
                            invalid("DefaultButton requires a top-level Action on a primary CommandBar (Secondary=false)");
                        if (++default_button_count > 1) invalid("the form may have only one DefaultButton");
                    }
                    if (item.type != CommandBarButtonKind::action && item.type != CommandBarButtonKind::submenu && item.type != CommandBarButtonKind::separator) invalid("unknown menu item type");
                    const auto& priority = item.placement_priority.canonical;
                    double native_priority = 0.0;
                    const auto parsed_priority = std::from_chars(priority.data(), priority.data() + priority.size(),
                        native_priority, std::chars_format::general);
                    if (parsed_priority.ec != std::errc{} || parsed_priority.ptr != priority.data() + priority.size() ||
                        !std::isfinite(native_priority) || priority.find_first_of("eE") != std::string::npos ||
                        storage::value_codec::canonical_decimal(priority) != priority)
                        invalid("PlacementPriority must be a canonical decimal representable by the platform");
                    if (item.representation != ButtonRepresentation::automatic && item.representation != ButtonRepresentation::picture && item.representation != ButtonRepresentation::text && item.representation != ButtonRepresentation::picture_text) invalid("unknown menu representation");
                    if (item.client_interface_theme && *item.client_interface_theme != ClientInterfaceTheme::light &&
                        *item.client_interface_theme != ClientInterfaceTheme::dark) invalid("unknown client interface theme");
                    if (item.command_control_kind != CommandControlKind::from_source &&
                        item.command_control_kind != CommandControlKind::button) invalid("unknown command control kind");
                    if (item.name.empty()) invalid("button menu item names must be non-empty");
                    if (const auto& link = item.action_link) {
                        if (link->name.empty() || item.type == CommandBarButtonKind::submenu)
                            invalid("Shared action links require a non-empty name and an Action or Separator item");
                        switch (link->role) {
                            case CommandBarActionLink::Role::definition:
                                if (!action_definitions.emplace(link->name, &item).second)
                                    invalid("Shared action identifiers must be unique within the menu");
                                break;
                            case CommandBarActionLink::Role::reference:
                                if (static_cast<const CommandBarButtonActionState&>(item) != CommandBarButtonActionState{})
                                    invalid("An actionRef cannot have its own action properties");
                                action_references.push_back(&item);
                                break;
                            default: invalid("Unknown shared action link role");
                        }
                    }
                    const auto action_count = static_cast<unsigned>(item.action.has_value()) +
                        static_cast<unsigned>(item.standard_action.has_value()) +
                        static_cast<unsigned>(item.missing_local_command.has_value()) +
                        static_cast<unsigned>(item.menu_reference.has_value());
                    if (action_count > 1) invalid("Action menu item cannot combine action values");
                    if (item.missing_local_command && item.missing_local_command->empty())
                        invalid("MissingLocalCommand requires a local name");
                    if (item.action && item.action->related_information_register) {
                        const auto& target = *item.action->related_information_register;
                        if (!item.action->handler.empty() || !canonical_nonzero_uuid(target.reference_type.canonical) ||
                            !canonical_nonzero_uuid(target.dimension.canonical))
                            invalid("RelatedInformationRegisterAction requires a reference type and dimension UUID");
                    }
                    if (item.type != CommandBarButtonKind::action && action_count != 0)
                        invalid("only Action menu items may have an action value");
                    for (const auto* identity : {&item.menu_reference, &item.command_identity}) {
                        if (*identity && ((*identity)->is_null || (*identity)->object_id <= 0 ||
                                (*identity)->object_id > std::numeric_limits<std::int32_t>::max() ||
                                !canonical_nonzero_uuid((*identity)->uuid.canonical)))
                            invalid("Menu command identity requires a nonzero UUID and a positive command ID");
                    }
                    if (item.command_identity && item.type != CommandBarButtonKind::action)
                        invalid("CommandIdentity belongs to an Action item");
                    if (const auto& reference = item.menu_reference)
                        menu_reference_targets.emplace(reference->uuid.canonical, reference->object_id);
                    if (const auto& identity = item.command_identity; identity &&
                        !command_identities.emplace(identity->uuid.canonical, identity->object_id).second)
                        invalid("CommandIdentity must be unique within the menu");
                    if (item.standard_action)
                        validate_standard_action(*item.standard_action, control,
                            command_bar != nullptr && depth == 0 && !current_source, invalid);
                    if (item.order != CommandBarButtonOrder::none && item.order != CommandBarButtonOrder::ascending && item.order != CommandBarButtonOrder::descending) invalid("unknown menu order");
                    if (item.type != CommandBarButtonKind::submenu && item.order != CommandBarButtonOrder::none) invalid("only Submenu menu items may have an order");
                    if (item.type != CommandBarButtonKind::submenu && (!item.buttons.empty() || item.buttons_state != CommandBarButtonsState{})) invalid("only Submenu items may contain buttons or automatic collection state");
                    if (item.command_source) {
                        if (item.type != CommandBarButtonKind::submenu || !item.buttons.empty() ||
                            item.buttons_state != CommandBarButtonsState{} || !source_ids.contains(*item.command_source))
                            invalid("CommandSourceRef must name an existing source and replace the submenu's inline Buttons");
                        else
                            source_edges[current_source].push_back(*item.command_source);
                    }
                    if (const auto& generation = item.generation) {
                        if (item.type != CommandBarButtonKind::submenu)
                            invalid("Generation is available only on Submenu items");
                        if (generation->standard_context && (item.command_source || item.buttons_state.platform_group))
                            invalid("The referenced CommandSource declares its own standard context");
                        if (generation->context != SubmenuGenerationContext::command_source && generation->source)
                            invalid("Only CommandSource generation accepts sourceId");
                        if ((generation->context == SubmenuGenerationContext::platform_group) != generation->context_group.has_value())
                            invalid("CommandGroup generation requires contextGroup");
                        if (generation->context_group) {
                            const auto* descriptor = metamodel::find_platform_command_group(*generation->context_group);
                            if (descriptor && descriptor->storage_namespace != metamodel::form_command_namespace)
                                invalid("Generation contextGroup must be in the form command namespace");
                        }
                        for (const auto kind : {generation->context_group, generation->target_group}) {
                            if (!kind) continue;
                            if (!metamodel::find_platform_command_group(*kind))
                                invalid("Generation must reference a known platform command group");
                            else
                                unowned_platform_groups.insert(*kind);
                        }
                        if (generation->target_group && (generation->standard_context || item.command_source ||
                                !item.buttons.empty() || item.buttons_state != CommandBarButtonsState{}))
                            invalid("Generation targetGroup replaces the submenu's local collection");
                        switch (generation->context) {
                            case SubmenuGenerationContext::form:
                            case SubmenuGenerationContext::platform_group:
                                break;
                            case SubmenuGenerationContext::command_bar:
                                if (!command_bar) invalid("CommandBar generation must belong to a command bar");
                                break;
                            case SubmenuGenerationContext::command_source:
                                if (!generation->source || !standard_source_ids.contains(*generation->source))
                                    invalid("Generation sourceId must refer to a standard context CommandSource");
                                break;
                            default: invalid("Unknown submenu generation context");
                        }
                    }
                    if (!item.automatic_text.items.empty() && (item.text || item.action ||
                            item.type == CommandBarButtonKind::separator || !valid_localized_string(item.automatic_text)))
                        invalid("AutomaticText requires valid localized text without an explicit caption or handler action");
                    if (item.type == CommandBarButtonKind::separator &&
                        (item.changes_data ||
                         item.representation != ButtonRepresentation::automatic || item.shortcut != ShortcutValue{} ||
                         item.picture || item.action || item.standard_action))
                        invalid("Separator contains unsupported action or display properties");
                    if (metamodel::find_shortcut_key(item.shortcut.key) == nullptr) invalid("button menu Shortcut has unsupported key");
                    if (item.picture && item.clear_picture) invalid("Picture cannot be both cleared and assigned");
                    if (item.picture) require_picture(control.id, *item.picture);
                    self(self, item.buttons, item.buttons_state, depth + 1);
                }
            };
            validate_buttons(validate_buttons, *owned_buttons, *owned_buttons_state, 0);
            if (command_bar != nullptr) {
                for (const auto& source : command_bar->command_sources) {
                    current_source = source.id;
                    validate_buttons(validate_buttons, source.buttons, source.buttons_state, 0);
                }
            }
            if (!std::ranges::includes(menu_reference_targets, command_identities))
                add_violation(report, InvariantCode::invalid_property, control.id, {},
                    "CommandIdentity must be the target of a MenuReference within the menu");
            for (const auto* item : action_references) {
                const auto definition = action_definitions.find(item->action_link->name);
                if (definition == action_definitions.end() || definition->second->type != item->type)
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "actionRef must resolve to an item of the same kind within the menu");
                else if (definition->second->action && !item->automatic_text.items.empty())
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "The referenced handler supplies the automatic caption");
            }
            for (const auto group : unowned_platform_groups)
                if (platform_groups.contains(group))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "A Generation group reference without a collection cannot name a local collection");
            if (command_bar != nullptr) {
                std::map<ObjectId, bool> checked_sources;
                const auto acyclic = [&](const auto& self, ObjectId id, std::size_t depth) -> bool {
                    if (depth > 256) return false;
                    const auto [mark, inserted] = checked_sources.emplace(id, false);
                    if (!inserted) return mark->second;
                    const auto edges = source_edges.find(id);
                    if (edges != source_edges.end())
                        for (const auto target : edges->second)
                            if (!self(self, target, depth + 1)) return false;
                    mark->second = true;
                    return true;
                };
                for (const auto id : source_ids)
                    if (!acyclic(acyclic, id, 0)) {
                        add_violation(report, InvariantCode::invalid_property, control.id, {},
                            "CommandSourceRef links must form an acyclic graph");
                        break;
                    }
                if (const auto& action = command_bar->stored_default_action) {
                    const auto* entries = &command_bar->buttons;
                    if (action->command_source) {
                        const auto source = std::ranges::find(command_bar->command_sources, *action->command_source, &CommandSource::id);
                        entries = source == command_bar->command_sources.end() ? nullptr : &source->buttons;
                    }
                    bool resolved = action->path.empty() && action->selected && !action->command_source;
                    for (std::size_t index = 0; entries && index < action->path.size(); ++index) {
                        const bool last = index + 1 == action->path.size();
                        const auto kind = last ? CommandBarButtonKind::action : CommandBarButtonKind::submenu;
                        const auto item = std::ranges::find_if(*entries, [&](const auto& button) {
                            return button.name == action->path[index] && button.type == kind;
                        });
                        if (item == entries->end()) break;
                        resolved = last;
                        // Links have their own source identity for canonical action paths.
                        entries = item->command_source ? nullptr : &item->buttons;
                    }
                    if (!resolved)
                        add_violation(report, InvariantCode::invalid_property, control.id, {},
                            "StoredDefaultAction must select its CommandBar alone or resolve to an Action in its named collection");
                    if (action->selected && ++default_button_count > 1)
                        add_violation(report, InvariantCode::invalid_property, control.id, {},
                            "the form may have only one selected default action");
                }
            }
        }
        if (const auto* field = std::get_if<GraphicalSchemaFieldPayload>(&control.payload)) {
            const auto& graph = field->graphical_schema;
            std::unordered_set<std::int32_t> ids;
            std::unordered_set<std::int32_t> decorations;
            if (graph.last_assigned_id < 0)
                add_violation(report, InvariantCode::invalid_property, control.id, {},
                    "GraphicalSchema LastAssignedId must be nonnegative");
            for (const auto& item : graph.items) {
                if (item.id <= 0 || !ids.insert(item.id).second)
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "GraphicalSchema item IDs must be positive and unique within the graph");
                if (const auto* shape = std::get_if<GraphicalSchemaDecoration>(&item.geometry)) {
                    decorations.insert(item.id);
                    if (shape->picture) require_picture(control.id, *shape->picture);
                }
            }
            for (const auto& item : graph.items) {
                const auto* connector = std::get_if<GraphicalSchemaConnector>(&item.geometry);
                if (!connector) continue;
                if (!decorations.contains(connector->begin_item_id) || !decorations.contains(connector->end_item_id))
                    add_violation(report, InvariantCode::dangling_reference, control.id, {},
                        "GraphicalSchema connection endpoints must resolve to local Decoration items");
                if (connector->points.size() < 2 || connector->line.type.type_name != "ConnectorLineType")
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "GraphicalSchema connections require at least two points and a ConnectorLineType");
            }
        }
        const auto& descriptor = metamodel::descriptor_for(control.kind());
        if (const auto* input = std::get_if<InputFieldPayload>(&control.payload)) {
            const auto item_type = PropertyId::from_name("ValueListItemType");
            const bool has_item_type = control.properties().contains(item_type);
            const auto type = has_item_type || !input->extensions.empty() || input->scalar_controller
                ? input_field_editor_type(control) : std::nullopt;
            validate_scalar_controller(control.id, input->scalar_controller, input->extensions, type, control.properties(),
                ScalarControllerOwner::input_field);
            if (has_item_type) {
                if (!type || !list_item_type_applicable(*type, control.properties()))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "ValueListItemType requires a ValueList editor");
            }
            const auto length_id = PropertyId::from_name("DefaultStringLength");
            if (control.properties().contains(length_id) &&
                !input_typed_property_applicable(*this, control, *metamodel::find_property(control, length_id)))
                add_violation(report, InvariantCode::invalid_property, control.id, {},
                    "DefaultStringLength requires a text editor");
            if (!input->extensions.empty()) {
                validate_input_extension_properties(control.id, input->extensions);
                if (std::ranges::any_of(input->extensions, [](const auto& value) {
                    const auto extension = std::ranges::find(metamodel::input_field_extensions, value.kind,
                            &metamodel::InputFieldExtensionDescriptor::kind);
                        return extension == std::end(metamodel::input_field_extensions) || extension->column_only;
                    }))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "InputField extension is unavailable outside a Table column");
                const auto* list_mode = control.properties().find(PropertyId::from_name("ListChoiceMode"));
                if (list_mode && std::get_if<bool>(&list_mode->value) && std::get<bool>(list_mode->value))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "InputField reference extension is inapplicable in active list-choice mode");
                if (!type || !input_field_reference_type_compatible(*type, input->extensions, true, metadata_context_.get()))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "InputField ValueType must be compatible with its reference extension");
            }
            validate_type_link(control.id, input->links, control.properties());
            if (input->links.choice_by_owner) {
                if (!has_input_field_extension(input->extensions, InputFieldExtensionKind::catalog))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "ChoiceByOwner requires a CatalogInputFieldExtension");
                validate_input_field_link(control.id, *input->links.choice_by_owner, false);
            }
        }
        if (const auto* field = std::get_if<SpreadsheetDocumentFieldPayload>(&control.payload)) {
            const auto* spreadsheet = &field->document;
            if (field->serialization_version != SpreadsheetDocumentFieldSerializationVersion::v14 &&
                field->serialization_version != SpreadsheetDocumentFieldSerializationVersion::v16 &&
                field->serialization_version != SpreadsheetDocumentFieldSerializationVersion::v18)
                add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                    "Версия сериализации SpreadsheetDocumentField должна быть 14, 16 или 18");
            const auto valid_language_text = [](std::string_view text) {
                return valid_typed_utf8(text) && std::ranges::none_of(text, [](unsigned char character) {
                    return character < 0x20 && character != '\t' && character != '\r' && character != '\n';
                }) && text.find("\xef\xbf\xbe") == std::string_view::npos && text.find("\xef\xbf\xbf") == std::string_view::npos;
            };
            const auto& language_settings = spreadsheet->language_settings;
            bool valid_languages = valid_language_text(language_settings.current_language) &&
                valid_language_text(language_settings.default_language);
            for (const auto& language : language_settings.languages)
                valid_languages = valid_languages && valid_language_text(language.id) && valid_language_text(language.code) &&
                    valid_language_text(language.description);
            if (!valid_languages)
                add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                    "Spreadsheet LanguageSettings must contain valid XML strings");
            const auto invalid_print_setting = [&] {
                add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                    "Spreadsheet PrintSettings require named, correctly typed settings with one paper specification");
            };
            const auto print_properties = std::span(metamodel::spreadsheet_print_properties);
            std::set<unsigned> print_keys;
            spreadsheet->print_settings.for_each_explicit([&](const PropertyEntry& entry) {
                using metamodel::SpreadsheetPrintValue;
                const auto option = std::ranges::find_if(print_properties, [&](const auto& candidate) {
                    return PropertyId::from_name(candidate.name) == entry.id;
                });
                if (option == print_properties.end() || !print_keys.insert(option->key).second) {
                    invalid_print_setting();
                    return;
                }
                bool valid = false;
                switch (option->value) {
                    case SpreadsheetPrintValue::text:
                        if (const auto* text = std::get_if<std::string>(&entry.value))
                            valid = valid_language_text(*text);
                        break;
                    case SpreadsheetPrintValue::flag:
                        valid = std::holds_alternative<bool>(entry.value);
                        break;
                    case SpreadsheetPrintValue::enumeration:
                        if (const auto* value = std::get_if<EnumerationValue>(&entry.value))
                            valid = value->type_name == option->name &&
                                std::ranges::any_of(option->members, [&](const auto& member) { return member.first == value->member; });
                        break;
                    case SpreadsheetPrintValue::number:
                    case SpreadsheetPrintValue::length:
                        valid = property_value_matches(metamodel::PropertyDescriptor{.value_codec = metamodel::ValueCodec::decimal}, entry.value);
                        break;
                }
                if (!valid) invalid_print_setting();
            });
            const auto validate_format = [&](const SpreadsheetDocumentFormat& format,
                                             metamodel::SpreadsheetFormatRole role = metamodel::SpreadsheetFormatRole::area) {
                std::optional<PropertySet> referenced_properties;
                const auto picture_id = PropertyId::from_name("Picture");
                if (const auto* entry = format.properties.find(picture_id))
                    if (const auto* picture = std::get_if<PictureRef>(&entry->value); picture && *picture == PictureRef{}) {
                        referenced_properties = format.properties;
                        referenced_properties->unset(picture_id);
                    }
                validate_property_set(control.id, referenced_properties ? *referenced_properties : format.properties,
                    [role](PropertyId id) -> const metamodel::PropertyDescriptor* {
                        const auto descriptors = metamodel::spreadsheet_format_properties(role);
                        const auto found = std::ranges::find(descriptors, id, &metamodel::PropertyDescriptor::id);
                        return found == descriptors.end() ? nullptr : &*found;
                    }, [](const metamodel::PropertyDescriptor&) { return true; });
            };
            validate_format(spreadsheet->default_format);
            validate_format(spreadsheet->default_column_format);
            for (const auto& part : spreadsheet->header_footer_parts) {
                if (part.format) validate_format(*part.format);
                if (part.text && !std::holds_alternative<std::string>(*part.text) &&
                        !std::holds_alternative<LocalizedStringValue>(*part.text)) {
                    add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                        "Spreadsheet header and footer text must be plain or localized text");
                }
            }
            const auto validate_indexed_formats = [&](const auto& items, bool allow_zero = false) {
                std::optional<std::uint32_t> previous;
                for (const auto& item : items) {
                    if ((!allow_zero && item.index == 0) || (previous && item.index <= *previous))
                        add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                            "Spreadsheet formats require unique in-range indices in ascending order");
                    previous = item.index;
                    validate_format(item.format);
                }
            };
            validate_indexed_formats(spreadsheet->rows);
            validate_indexed_formats(spreadsheet->columns);
            std::set<std::string> set_ids;
            for (const auto& set : spreadsheet->column_sets) {
                if (!canonical_nonzero_uuid(set.uuid.canonical) || !set_ids.insert(set.uuid.canonical).second)
                    add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                        "Spreadsheet ColumnSet requires a unique nonzero UUID");
                validate_format(set.default_column_format);
                validate_indexed_formats(set.columns, true);
            }
            const auto invalid_spreadsheet = [&](std::string message) {
                add_violation(report, InvariantCode::invalid_property, control.id, control.id, std::move(message));
            };
            const auto validate_range = [&](const SpreadsheetRange& range, bool ordered) {
                const auto valid_axis = [&](std::uint32_t first, std::uint32_t last) {
                    return (first > 0 && last > 0 && (!ordered || last >= first)) || (first == 0 && last == 0);
                };
                if (!valid_axis(range.first_row, range.last_row) || !valid_axis(range.first_column, range.last_column) ||
                    (range.column_set && !set_ids.contains(range.column_set->canonical)))
                    invalid_spreadsheet("Spreadsheet range requires valid endpoints and an existing ColumnSet");
            };
            if (static_cast<std::size_t>(spreadsheet->step_direction) >= metamodel::spreadsheet_step_directions.size())
                invalid_spreadsheet("Spreadsheet StepDirection is invalid");
            const auto& print = spreadsheet->print_layout;
            if (print.area) {
                validate_range(print.area->range, false);
                if (std::ranges::none_of(metamodel::spreadsheet_area_kinds,
                    [&](const auto& item) { return item.second == print.area->kind; }))
                    invalid_spreadsheet("Spreadsheet print area has an invalid area kind");
            }
            for (const auto* repeat : {&print.repeat_rows, &print.repeat_columns})
                if (*repeat && (!(*repeat)->first || std::uint64_t((*repeat)->first) + (*repeat)->count - 1 > UINT32_MAX))
                    invalid_spreadsheet("Spreadsheet print repeat coordinates are out of range");
            if (print.repeat_column_set && print.repeat_column_set->uuid &&
                !set_ids.contains(print.repeat_column_set->uuid->canonical))
                invalid_spreadsheet("Spreadsheet print repeat must reference an existing column set");
            for (const auto* collection : {&spreadsheet->merges, &spreadsheet->vertical_unmerges, &spreadsheet->horizontal_unmerges})
                for (const auto& range : *collection) {
                    validate_range(range, true);
                    if ((!range.first_row && !range.first_column) || (range.first_row && range.column_set))
                        invalid_spreadsheet("Spreadsheet merge requires at least one bounded axis and names a ColumnSet only for whole columns");
                }
            std::set<std::uint32_t> drawing_ids;
            const auto validate_drawing = [&](const auto& drawing) {
                if (!drawing.begin.row || !drawing.begin.column || !drawing.end.row || !drawing.end.column)
                    invalid_spreadsheet("Spreadsheet Drawing requires one-based anchors");
                if (drawing.text && drawing.value)
                    invalid_spreadsheet("Spreadsheet Drawing can have one content value");
                const metamodel::PropertyDescriptor text_descriptor{.value_codec = metamodel::ValueCodec::localized_text};
                if (drawing.text && !property_value_matches(text_descriptor, *drawing.text))
                    invalid_spreadsheet("Spreadsheet Drawing Text requires a localized string or plain text");
                if (drawing.picture) require_picture(control.id, *drawing.picture);
                if (drawing.kind != SpreadsheetDrawingKind::picture && (drawing.picture || drawing.picture_size != "Stretch"))
                    invalid_spreadsheet("Spreadsheet Picture properties require a picture drawing");
                if (std::ranges::find(metamodel::spreadsheet_picture_sizes, drawing.picture_size) ==
                    std::end(metamodel::spreadsheet_picture_sizes))
                    invalid_spreadsheet("Spreadsheet PictureSize is invalid");
                if (drawing.kind != SpreadsheetDrawingKind::group && !drawing.drawings.empty())
                    invalid_spreadsheet("Spreadsheet nested drawings require a group");
                if ((drawing.kind == SpreadsheetDrawingKind::chart) != drawing.chart.has_value())
                    invalid_spreadsheet("Spreadsheet Chart drawing requires one Chart object");
                validate_format(drawing.format, metamodel::SpreadsheetFormatRole::drawing);
            };
            visit_spreadsheet_drawings(spreadsheet->drawings, [&](const auto& drawing) {
                if (drawing.id == 0 || !drawing_ids.insert(drawing.id).second)
                    invalid_spreadsheet("Spreadsheet Drawing requires a unique nonzero ID");
                validate_drawing(drawing);
            });
            if (spreadsheet->last_drawing_id && std::ranges::any_of(spreadsheet->drawings, [&](const auto& drawing) {
                return drawing.id > *spreadsheet->last_drawing_id;
            })) invalid_spreadsheet("Spreadsheet lastAssignedId must cover its top-level drawing IDs");
            const SpreadsheetViewSettings default_view;
            for (const auto& property : metamodel::spreadsheet_view_flags)
                if (property.document_only && field->view.*property.member != default_view.*property.member)
                    invalid_spreadsheet("Spreadsheet field display options belong to its authoring properties");
            for (const auto* view : {&field->view, &spreadsheet->default_view}) {
                if (!valid_language_text(view->current_language))
                    invalid_spreadsheet("Spreadsheet view language must be a valid XML string");
                for (const auto& selection : view->selection) {
                    if (std::ranges::none_of(metamodel::spreadsheet_area_kinds,
                        [&](const auto& item) { return item.second == selection.kind; }))
                        invalid_spreadsheet("Spreadsheet view selection has an invalid area kind");
                    if (selection.range.column_set && !set_ids.contains(selection.range.column_set->canonical))
                        invalid_spreadsheet("Spreadsheet selection references a missing column set");
                }
                for (const auto id : view->selected_drawings)
                    if (id > UINT32_MAX || !drawing_ids.contains(static_cast<std::uint32_t>(id)))
                        invalid_spreadsheet("Spreadsheet view references a missing drawing");
            }
            for (const auto& table : spreadsheet->embedded_tables) {
                table.pivot_table.for_each_explicit([&](const auto& entry) {
                    const auto property = std::ranges::find_if(metamodel::spreadsheet_pivot_properties,
                        [&](const auto& option) { return PropertyId::from_name(option.name) == entry.id; });
                    if (property == metamodel::spreadsheet_pivot_properties.end() || !property->storage_value(entry.value))
                        invalid_spreadsheet("Invalid spreadsheet PivotTable property");
                });
            }
            std::set<std::string> named_items;
            for (const auto& item : spreadsheet->named_items) {
                if (item.design_only_area && (spreadsheet->embedded_tables.empty() || !std::holds_alternative<SpreadsheetRange>(item.target)))
                    invalid_spreadsheet("A design-only NamedArea requires an embedded table in the sheet");
                if (item.name.empty() || !named_items.insert(item.name).second)
                    invalid_spreadsheet("Spreadsheet named items require unique nonempty names");
                if (const auto* range = std::get_if<SpreadsheetRange>(&item.target))
                    validate_range(*range, false);
                else if (!drawing_ids.contains(std::get<std::uint32_t>(item.target)))
                    invalid_spreadsheet("Spreadsheet NamedDrawing references a missing drawing");
            }
            std::uint32_t previous_binding_row = 0;
            for (const auto& binding : spreadsheet->row_column_set_refs) {
                if (binding.row == 0 || binding.row <= previous_binding_row ||
                    !set_ids.contains(binding.column_set_uuid.canonical) ||
                    (spreadsheet->height && binding.row > *spreadsheet->height))
                    add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                        "Spreadsheet RowColumnSetRef must reference an existing set and ascending row");
                previous_binding_row = binding.row;
            }
            for (const auto& page_break : spreadsheet->horizontal_page_breaks)
                if (page_break.column_set_uuid && !set_ids.contains(page_break.column_set_uuid->canonical))
                    add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                        "Spreadsheet HorizontalPageBreak must reference an existing ColumnSet");
            std::set<std::pair<std::uint32_t, std::uint32_t>> coordinates;
            std::optional<std::pair<std::uint32_t, std::uint32_t>> previous;
            for (const auto& cell : spreadsheet->cells) {
                const metamodel::PropertyDescriptor text_descriptor{.value_codec = metamodel::ValueCodec::localized_text};
                if (!property_value_matches(text_descriptor, cell.text))
                    add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                        "Spreadsheet Cell Text requires a String or a valid LocalizedString value");
                if (!cell.typed_value && !cell.text_present &&
                    ((!cell.detail_parameter && !cell.note) || !std::holds_alternative<std::string>(cell.text) ||
                     !std::get<std::string>(cell.text).empty()))
                    add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                        "Spreadsheet Cell without Text requires DetailParameter or Note and an empty Text default");
                if (cell.note) {
                    if (!property_value_matches(text_descriptor, cell.note->text))
                        invalid_spreadsheet("Spreadsheet Cell Note requires plain or localized text");
                    if (cell.note->drawing) {
                        const auto& drawing = *cell.note->drawing;
                        if (drawing.kind != SpreadsheetDrawingKind::comment || drawing.text)
                            invalid_spreadsheet("Spreadsheet Cell Note requires a Comment whose text is owned by the Note");
                        validate_drawing(drawing);
                    }
                }
                validate_format(cell.format);
                if (!cell.typed_value && !cell.format.properties.contains(PropertyId::from_name("ContainsValue"))) {
                    const auto* inherited = spreadsheet->inherited_cell_property(cell, PropertyId::from_name("ContainsValue"));
                    if (inherited && std::holds_alternative<bool>(inherited->value) && std::get<bool>(inherited->value))
                        add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                            "Spreadsheet text cell must explicitly override inherited ContainsValue=true");
                }
                if (const auto* entry = cell.format.properties.find(PropertyId::from_name("ContainsValue"));
                    entry && std::holds_alternative<bool>(entry->value) && std::get<bool>(entry->value) != cell.typed_value.has_value())
                    add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                        "Spreadsheet Cell Format.ContainsValue must agree with its text or typed value representation");
                if (const auto* entry = cell.format.properties.find(PropertyId::from_name("ValueType"));
                    entry && cell.typed_value && std::holds_alternative<TypeDomainPatternValue>(entry->value) &&
                    std::get<TypeDomainPatternValue>(entry->value) != cell.typed_value->type)
                    add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                        "Spreadsheet Cell Format.ValueType must match the typed cell ValueType");
                const auto coordinate = std::pair{cell.row, cell.column};
                if (cell.row == 0 || cell.column == 0 || !coordinates.emplace(coordinate).second ||
                    (previous && coordinate <= *previous)) {
                    add_violation(
                        report,
                        InvariantCode::invalid_property,
                        control.id,
                        control.id,
                        "Spreadsheet Document cells require unique positive uint32 row and column coordinates in row-major order");
                    break;
                }
                if (cell.typed_value.has_value()) {
                    const auto& typed = *cell.typed_value;
                    bool supported = false;
                    if (typed.type.entries.size() == 1) {
                        const auto& entry = typed.type.entries.front();
                        if (entry.term == TypeDomainTerm::string) {
                            const bool unrelated_qualifiers_default = !entry.type_uuid.has_value() &&
                                entry.numeric == NumericQualifiers{} && entry.binary == LengthQualifiers{} &&
                                entry.date == DateQualifiers{};
                            supported = unrelated_qualifiers_default;
                        } else if (entry.term == TypeDomainTerm::numeric) {
                            const bool unrelated_qualifiers_default = !entry.type_uuid.has_value() &&
                                entry.string == LengthQualifiers{} && entry.binary == LengthQualifiers{} &&
                                entry.date == DateQualifiers{};
                            supported = unrelated_qualifiers_default &&
                                (entry.numeric.length == 0 || entry.numeric.precision <= entry.numeric.length);
                        } else if (entry.term == TypeDomainTerm::boolean) {
                            supported = entry == TypeDomainEntry{.term = TypeDomainTerm::boolean};
                        } else if (entry.term == TypeDomainTerm::date) {
                            supported = !entry.type_uuid.has_value() && entry.numeric == NumericQualifiers{} &&
                                entry.string == LengthQualifiers{} && entry.binary == LengthQualifiers{} &&
                                (entry.date.date || entry.date.time);
                        }
                    }
                    const auto* text = std::get_if<std::string>(&cell.text);
                    const bool scalar = std::holds_alternative<std::string>(typed.value) ||
                        std::holds_alternative<DecimalValue>(typed.value) ||
                        std::holds_alternative<bool>(typed.value) ||
                        std::holds_alternative<DateValue>(typed.value);
                    if (!text || !text->empty() || !supported || !scalar) {
                        add_violation(
                            report,
                            InvariantCode::invalid_property,
                            control.id,
                            control.id,
                            "Spreadsheet typed cells require an empty Text and a supported ValueType/Value pair");
                        break;
                    }
                }
                if (cell.control.has_value()) {
                    const auto kind = cell.control->kind;
                    const auto properties = metamodel::spreadsheet_cell_editor_properties(kind);
                    bool supported = cell.typed_value.has_value() && !properties.empty() &&
                        (!cell.control->choices || kind == ControlKind::choice_field);
                    if (cell.control->scalar_controller) {
                        const auto* editor_type = cell.control->properties.find(PropertyId::from_name("ValueType"));
                        auto effective_type = cell.typed_value
                            ? std::optional{cell.typed_value->type} : std::nullopt;
                        if (editor_type) {
                            if (const auto* domain = std::get_if<TypeDomainPatternValue>(&editor_type->value))
                                effective_type = *domain;
                        }
                        supported = supported && kind == ControlKind::input_field;
                        validate_scalar_controller(control.id, cell.control->scalar_controller, {},
                            effective_type, cell.control->properties, ScalarControllerOwner::spreadsheet_cell);
                    }
                    cell.control->properties.for_each_explicit([&](const PropertyEntry& entry) {
                        const auto property = std::ranges::find(properties, entry.id, &metamodel::PropertyDescriptor::id);
                        if (property == properties.end() || !property_value_matches(*property, entry.value)) {
                            supported = false;
                        } else if (property->api_name == "ValueType") {
                            const auto& domain = std::get<TypeDomainPatternValue>(entry.value);
                            if (domain.entries.size() != 1) {
                                supported = false;
                                return;
                            }
                            const auto& type = domain.entries.front();
                            supported = supported && (type.term == TypeDomainTerm::string ||
                                type.term == TypeDomainTerm::boolean ||
                                (type.term == TypeDomainTerm::numeric && type.numeric.length <= 64) ||
                                (type.term == TypeDomainTerm::date && (type.date.date || type.date.time)));
                        }
                        validate_property_value(control.id, entry.value);
                    });
                    const auto events = metamodel::event_descriptors(kind);
                    std::set<std::string> event_names;
                    for (const auto& event : cell.control->events) {
                        const auto descriptor = std::ranges::find(events, event.name, &metamodel::EventDescriptor::api_name);
                        if (descriptor == events.end() || !descriptor->storage_event_id ||
                            descriptor->persistence != metamodel::PersistenceClass::persisted_editable ||
                            descriptor->storage_codec != metamodel::StorageCodec::event_record ||
                            event.handler.empty() || !event_names.insert(event.name).second)
                            supported = false;
                        if (event.action_metadata) {
                            for (const auto* text : {&event.action_metadata->text, &event.action_metadata->tooltip,
                                    &event.action_metadata->description})
                                if (!valid_localized_string(*text)) supported = false;
                        }
                    }
                    if (!supported) {
                        add_violation(report, InvariantCode::invalid_property, control.id, control.id,
                            "Spreadsheet Cell.Control requires a typed cell and properties and events valid for its editor");
                        break;
                    }
                }
                previous = coordinate;
            }
        }
        if (!control.children.empty() && descriptor.child_policy == metamodel::ChildPolicy::forbidden) {
            add_violation(
                report,
                InvariantCode::illegal_children,
                control.id,
                child_id(control.children.front()),
                "control kind does not permit child controls");
        }

        for (const ChildItemRef& child : control.children) {
            require_child(control.id, child);
            if (descriptor.child_policy == metamodel::ChildPolicy::ordered_controls &&
                std::holds_alternative<PageRef>(child)) {
                add_violation(
                    report,
                    InvariantCode::illegal_children,
                    control.id,
                    child_id(child),
                    "control kind accepts controls but not panel pages");
            }
            register_parent(control.id, child, control.kind() == ControlKind::spreadsheet_document_field);
        }
        std::set<std::string_view> control_event_names;
        for (const EventRef event : control.events) {
            require_owned_event(
                control.id,
                event,
                ControlRef{control.id},
                [&](std::string_view name) {
                    return metamodel::find_event(control, name);
                });
            if (const Event* resolved = find_event(event.id());
                resolved != nullptr && !control_event_names.insert(resolved->name).second) {
                add_violation(
                    report,
                    InvariantCode::invalid_property,
                    control.id,
                    resolved->id,
                    "event name occurs more than once for the same owner");
            }
        }
        validate_position(control.id, control.position, false);
        if (control.data_path.has_value()) {
            const bool current_data = validate_data_path_target(control.id, *control.data_path);
            if (control.data_path->table() && !current_data) {
                const auto& members = control.data_path->members;
                const bool standard_field = members.size() == 1 && !members.front().name.empty();
                if (!control.data_path->column && !standard_field && (members.empty() || std::ranges::any_of(members, [](const auto& member) {
                        return !member.uuid;
                    })))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "Table DataPath requires a standard field or a path of metadata UUIDs");
            }
            if (control.data_path->members.size() > MetadataContext::max_path_depth)
                add_violation(report, InvariantCode::invalid_property, control.id, {}, "DataPath exceeds the supported depth");
            if (std::ranges::any_of(control.data_path->members,
                [](const auto& member) { return member.uuid.has_value(); })) {
                const auto* root = control.data_path->attribute().has_value()
                    ? find_attribute(control.data_path->attribute().id()) : nullptr;
                if (root && !has_concrete_member_root(root->type))
                    add_violation(report, InvariantCode::invalid_property, control.id, {},
                        "Metadata member UUID requires a concrete object or reference root type");
            }
            for (const auto& member : control.data_path->members) {
                if ((member.name.empty() && !member.uuid) ||
                    (member.uuid && !canonical_nonzero_uuid(member.uuid->canonical)))
                    add_violation(report, InvariantCode::invalid_property, control.id, {}, "DataPath member requires a name or a nonzero UUID");
                if (member.type) {
                    try {
                        TypedValueBudget budget;
                        if (!validate_typed_description(*member.type, budget))
                            add_violation(report, InvariantCode::invalid_property, control.id, {}, "DataPath member has an invalid field type");
                    } catch (const std::exception&) {
                        add_violation(report, InvariantCode::invalid_property, control.id, {}, "DataPath member has an invalid field type");
                    }
                }
            }
        }
        if (const auto* gantt = std::get_if<GanttChartPayload>(&control.payload)) {
            const auto invalid_gantt = [&](std::string message) {
                add_violation(report, InvariantCode::invalid_property, control.id, {}, std::move(message));
            };
            if (gantt->time_scale) {
                const auto& scale = *gantt->time_scale;
                if (scale.levels.size() > max_chart_collection_items ||
                    std::ranges::find(metamodel::gantt_time_scale_placements, scale.placement) ==
                        metamodel::gantt_time_scale_placements.end())
                    invalid_gantt("Gantt time scale has an invalid placement or too many levels");
                for (const auto& level : scale.levels) {
                    if (std::ranges::find(metamodel::gantt_time_units, level.unit) == metamodel::gantt_time_units.end() ||
                        std::ranges::find(metamodel::gantt_time_scale_date_formats, level.day_format) ==
                            metamodel::gantt_time_scale_date_formats.end() ||
                        !property_value_matches(metamodel::PropertyDescriptor{.value_codec = metamodel::ValueCodec::localized_text}, level.format) ||
                        !property_value_matches(metamodel::PropertyDescriptor{.value_codec = metamodel::ValueCodec::line}, level.line))
                        invalid_gantt("Gantt time scale level has an invalid unit, date format, or line");
                }
            }
            std::unordered_set<std::uint64_t> series_ids;
            std::unordered_set<std::uint64_t> point_ids;
            for (const auto& item : gantt->series) {
                if (!item.id || !series_ids.insert(item.id.value()).second) {
                    invalid_gantt("Gantt Series IDs must be non-empty and unique in their domain");
                }
            }
            for (const auto& item : gantt->points) {
                if (!item.id || !point_ids.insert(item.id.value()).second) {
                    invalid_gantt("Gantt Point IDs must be non-empty and unique in their domain");
                }
            }
            const auto platform_date_key = [](const DateValue& date) {
                const std::string encoded = storage::value_codec::date_to_platform(date.canonical);
                std::uint64_t key = 0;
                const auto parsed = std::from_chars(encoded.data(), encoded.data() + encoded.size(), key, 10);
                if (encoded.empty() || parsed.ec != std::errc{} || parsed.ptr != encoded.data() + encoded.size())
                    throw std::invalid_argument("invalid encoded platform date");
                return key;
            };
            for (const auto& interval : gantt->intervals) {
                if (!series_ids.contains(interval.series_ref.value()) || !point_ids.contains(interval.point_ref.value())) {
                    invalid_gantt("Gantt Interval references must resolve to a Series and Point in the same control");
                }
                try {
                    if (platform_date_key(interval.start_date) > platform_date_key(interval.end_date)) {
                        invalid_gantt("Gantt Interval start date must not follow its end date");
                    }
                } catch (const std::exception&) {
                    invalid_gantt("Gantt Interval dates must be valid local date-times");
                }
            }
            bool auto_full_interval = true;
            const auto* auto_entry = control.properties().find(PropertyId::from_name("AutoFullInterval"));
            if (auto_entry != nullptr) {
                if (const auto* value = std::get_if<bool>(&auto_entry->value)) auto_full_interval = *value;
            }
            const auto date_property = [&](std::string_view name) -> const DateValue* {
                const auto* entry = control.properties().find(PropertyId::from_name(name));
                return entry == nullptr ? nullptr : std::get_if<DateValue>(&entry->value);
            };
            const DateValue* begin = date_property("FullIntervalBegin");
            const DateValue* end = date_property("FullIntervalEnd");
            if (!auto_full_interval && (begin == nullptr || end == nullptr)) {
                invalid_gantt("Manual Gantt full interval requires both FullIntervalBegin and FullIntervalEnd");
            }
            std::optional<std::uint64_t> begin_key;
            std::optional<std::uint64_t> end_key;
            try {
                if (begin != nullptr) begin_key = platform_date_key(*begin);
                if (end != nullptr) end_key = platform_date_key(*end);
            } catch (const std::exception&) {
                invalid_gantt("Gantt full interval properties must be valid local date-times");
            }
            if (begin_key.has_value() && end_key.has_value() && *begin_key >= *end_key) {
                invalid_gantt("Gantt FullIntervalBegin must precede FullIntervalEnd");
            }
        }
        if (const auto* table = std::get_if<TablePayload>(&control.payload)) {
            const auto invalid_table = [&](std::string reason) {
                add_violation(report, InvariantCode::invalid_property, control.id, {}, std::move(reason));
            };
            bool tree_source = false;
            const bool has_source_extension = table->source_extension.has_value();
            const auto* source_descriptor = has_source_extension
                ? metamodel::find_table_source_extension(*table->source_extension) : nullptr;
            const bool hierarchical_source = source_descriptor && source_descriptor->hierarchical_layout;
            const bool requires_column_owner = source_descriptor && !source_descriptor->column_owner_categories.empty();
            const MetadataTypeDescriptor* column_owner = nullptr;
            const auto supported_roles = source_descriptor ? source_descriptor->binding_roles()
                : std::span<const TableSourceBindingRole>{};
            const auto source_properties = source_descriptor ? metamodel::table_source_property_descriptors(source_descriptor->kind)
                : std::span<const metamodel::PropertyDescriptor>{};
            std::set<TableSourceBindingRole> binding_roles;
            for (const auto& binding : table->source_bindings) {
                if (std::ranges::find(supported_roles, binding.role) == supported_roles.end() ||
                    !binding_roles.insert(binding.role).second)
                    invalid_table("Table source binding role is unknown or duplicated");
                if (const auto* path = std::get_if<DataPath>(&binding.source)) {
                    (void)validate_data_path_target(control.id, *path);
                    if (path->members.size() > MetadataContext::max_path_depth)
                        invalid_table("Table source binding DataPath exceeds its depth limit");
                    for (const auto& member : path->members) {
                        if ((member.name.empty() && !member.uuid) ||
                            (member.uuid && !valid_typed_uuid(member.uuid->canonical)))
                            invalid_table("Table source binding DataPath member requires a name or nonzero UUID");
                        const bool terminal_filter_item = path->members.size() == 2 &&
                            path->members.front().name == "Filter" && !path->members.front().uuid &&
                            &member == &path->members.back() && member.uuid;
                        if (member.type && !terminal_filter_item)
                            invalid_table("Table source binding member types belong to the metadata context");
                    }
                    if (!supports_table_source_binding_path(*path))
                        invalid_table("Table source DataPath cannot continue through this standard member");
                } else {
                    const auto& source = std::get<TableEventSource>(binding.source);
                    const metamodel::EventDescriptor* descriptor = nullptr;
                    if (const auto* form = std::get_if<FormRef>(&source.owner)) {
                        if (form->id() != form_.id)
                            add_violation(report, InvariantCode::dangling_reference, control.id, form->id(),
                                "Table event source must reference its Form");
                        descriptor = metamodel::find_form_event(source.event);
                    } else {
                        const auto target = std::get<ControlRef>(source.owner);
                        require_control(control.id, target);
                        if (const auto* owner = find_control(target.id())) descriptor = metamodel::find_event(*owner, source.event);
                    }
                    if (!descriptor || descriptor->storage_codec != metamodel::StorageCodec::event_record ||
                        !descriptor->storage_event_id ||
                        (std::holds_alternative<FormRef>(source.owner) && !descriptor->extension_kinds.empty() &&
                            !metamodel::form_event_uses_table(*descriptor, form_.extension)))
                        invalid_table("Table event source must name a persisted event descriptor of its owner");
                }
            }
            if (has_source_extension && !source_descriptor) {
                invalid_table("Table source extension is not declared");
            }
            auto type = table_source_type(control);
            if (control.data_path) {
                const auto bound_type = resolve_data_path_type(*control.data_path);
                if (!bound_type || (type && *type != *bound_type))
                    invalid_table("Table DataPath must agree with the source ValueType");
                if (!type) type = bound_type;
            }
            if (!type) {
                invalid_table("Table requires a supported source ValueType");
            } else {
                const TypeDomainEntry value_table{.term = TypeDomainTerm::value_table};
                const TypeDomainEntry value_tree{.term = TypeDomainTerm::value_tree};
                if (has_source_extension) {
                    if (source_descriptor && (!type || !source_descriptor->accepts_type(*type))) {
                        invalid_table("Table DataPath requires the type declared by its source");
                    } else if (type && source_descriptor && type->entries.front().type_uuid) {
                        const auto& entry = type->entries.front();
                        if (!valid_typed_uuid(entry.type_uuid->canonical))
                            invalid_table("Table DataPath source type GUID is invalid");
                        const auto* metadata = metadata_context_ ? metadata_context_->lookup_type(*entry.type_uuid) : nullptr;
                        const std::string_view name = metadata ? metadata->name : entry.type_name ? entry.type_name->value : std::string_view{};
                        if (!source_descriptor->generated_type_prefix.empty() && !name.empty() &&
                            !name.starts_with(source_descriptor->generated_type_prefix))
                            invalid_table("Table source requires its matching generated type family");
                        if (requires_column_owner && metadata_context_) {
                            column_owner = metadata;
                            if ((!column_owner && control.data_path) ||
                                (column_owner && std::ranges::find(source_descriptor->column_owner_categories,
                                    column_owner->category) == source_descriptor->column_owner_categories.end()))
                                invalid_table("Table source must match the generated metadata type of its column owner");
                        } else if (source_descriptor->list_layout) column_owner = metadata;
                    }
                } else if (TablePayload::value_table_type_clears_columns(*type,
                               control.data_path ? &*control.data_path : nullptr)) {
                    if (!table->columns.empty())
                        invalid_table("A ValueTable grid with an incompatible ValueType cannot own columns");
                } else if (type->entries.size() != 1 ||
                    (type->entries.front() != value_table && type->entries.front() != value_tree)) {
                    invalid_table("Table DataPath must reference the named ValueTable or ValueTree type");
                } else {
                    tree_source = type->entries.front() == value_tree;
                }
            }
            if (!tree_source && !hierarchical_source && control.properties().find(PropertyId::from_name("Tree")) &&
                std::ranges::find(source_properties, "Tree", &metamodel::PropertyDescriptor::api_name) == source_properties.end()) {
                invalid_table("Table Tree property requires a hierarchical source");
            }
            if (!tree_source && !has_source_extension) {
                const auto tree_events = metamodel::table_event_descriptors(metamodel::TableEventRecord::value_tree);
                for (const auto reference : control.events) {
                    if (const auto* event = find_event(reference.id()); event &&
                        std::ranges::find(tree_events, event->name, &metamodel::EventDescriptor::api_name) != tree_events.end())
                        invalid_table("Table BeforeExpand and BeforeCollapse require a ValueTree source");
                }
            }
            const auto change_row_order = PropertyId::from_name(detail::table_change_row_order);
            if (control.properties().find(change_row_order) && !metamodel::find_property(control, change_row_order))
                invalid_table("ChangeRowOrder requires a Table source declaring the property");
            const bool row_fields = source_descriptor && source_descriptor->column_layout == metamodel::TableSourceColumnLayout::row_fields;
            const auto standard_fields = metamodel::table_source_fields(table->source_extension,
                metamodel::table_row_kind(*this, control));
            for (const auto& column : table->columns) {
                if (column.show_totals_in_footer && has_source_extension && !row_fields)
                    invalid_table("ShowTotalsInFooter requires a collection or a Table source with editable row fields");
                for (const auto& property : metamodel::table_column_presentation_descriptors()) {
                    const auto member = std::get_if<metamodel::TableColumnPictureMember>(&property.member);
                    if (member && column.*(*member)) require_picture(control.id, *(column.*(*member)));
                }
                if (column.layout_width) {
                    try {
                        const auto width = storage::value_codec::canonical_decimal(column.layout_width->canonical);
                        if (width != column.layout_width->canonical || width.starts_with('-')) {
                            invalid_table("Table Column layout width must be a canonical nonnegative decimal");
                        }
                    } catch (const std::exception&) {
                        invalid_table("Table Column layout width is invalid");
                    }
                }
                for (const auto& property : metamodel::table_column_enumeration_descriptors()) {
                    const auto& value = column.*property.member;
                    if (value.type_name != property.enumeration_type || std::ranges::none_of(property.members,
                        [&](const auto& member) { return member.name == value.member; }))
                        invalid_table("Table Column enumeration is outside its named property contract");
                }
                try { (void)storage::value_codec::encode_font(column.text_font); }
                catch (const std::exception&) { invalid_table("Table Column TextFont is invalid"); }
                const auto local_id = table->reference_id(column);
                if (column.name.empty() || table->find_column(column.name, local_id) != &column)
                    invalid_table("Table Column requires a non-empty name and a unique local ID when that name repeats");
                if (has_source_extension && !column.source) invalid_table("Table columns require the selected source's named bindings");
                if (!has_source_extension && column.source) invalid_table("Table column source requires a named Table extension");
                if (column.source && (!column.data_path.empty() || !column.check_data.empty() || !column.picture_data.empty()))
                    invalid_table("Table Column collection paths must be empty when a named source is present");
                if (column.source) {
                    const bool value_list_column = source_descriptor &&
                        source_descriptor->column_layout == metamodel::TableSourceColumnLayout::value_list;
                    if (value_list_column && std::holds_alternative<TableStandardPictureColumn>(*column.source))
                        invalid_table("ValueList column uses PictureData to bind a picture field");
                    std::visit([&](const TableMetadataColumnField& source) {
                        const auto valid_field = [&](const TableColumnSourceMember& member, bool is_data_field = false) {
                            if (member.type) invalid_table("Table metadata field type belongs to the column or editor ValueType");
                            if (member.accounting_side || member.dimension_number) {
                                if (!metamodel::is_accounting_table_source(table->source_extension) ||
                                    !member.accounting_side ||
                                    static_cast<std::size_t>(*member.accounting_side) >= metamodel::accounting_field_side_names.size()) {
                                    invalid_table("Accounting field qualifiers require an accounting source and a named side");
                                    return;
                                }
                                if (member.dimension_number) {
                                    if (!member.is_accounting_dimension())
                                        invalid_table("An accounting dimension requires its name, side, and positive position");
                                    return;
                                }
                                if (!member.uuid)
                                    invalid_table("A configured debit or credit field requires a metadata UUID");
                            }
                            if (member.uuid) {
                                if (value_list_column)
                                    invalid_table("ValueList column source requires a named standard field");
                                if (!valid_typed_uuid(member.uuid->canonical))
                                    invalid_table("Table metadata field GUID is invalid");
                                if (column_owner) {
                                    const auto* field = metadata_context_->lookup_member(column_owner->owner_id,
                                        MetadataMemberKey{*member.uuid});
                                    const bool keeps_unavailable_field = !field && member.name.empty() && is_data_field &&
                                        table->source_extension == TableSourceExtensionKind::tabular_section &&
                                        metadata_context_->is_unavailable_tabular_section_field(*column_owner, *member.uuid);
                                    if (field ? !member.name.empty() && field->name != member.name :
                                            !member.name.empty() || (requires_column_owner && !keeps_unavailable_field))
                                        invalid_table("Table column field must match the metadata owner and name");
                                }
                            } else if (std::ranges::find(standard_fields, member.name,
                                &metamodel::TableSourceFieldDescriptor::name) == standard_fields.end()) {
                                invalid_table("Table metadata field without GUID must match its source family");
                            }
                        };
                        if (source.field != TableColumnSourceMember{}) valid_field(source.field, true);
                        if (source.check_data) valid_field(*source.check_data);
                        if (source.picture_data) {
                            if (!value_list_column) invalid_table("PictureData requires a ValueList column");
                            valid_field(*source.picture_data);
                        }
                    }, *column.source);
                }
                for (const auto* localized : {&column.header, &column.header_tool_tip, &column.format}) {
                    std::set<std::string> languages;
                    for (const auto& item : localized->items) {
                        if (item.language.empty() || !languages.insert(item.language).second)
                            invalid_table("Table Column localized languages must be non-empty and unique");
                    }
                }
                if (column.value_type) {
                    if (!column.source && column.control && column.control->kind == ControlKind::input_field) {
                        const auto& editor_type = column.control->value_type;
                        if (editor_type ? *column.value_type != *editor_type : !column.value_type->entries.empty())
                            invalid_table("Collection column and InputField share one ValueType");
                    }
                    try {
                        (void)storage::value_codec::encode_type_domain(*column.value_type);
                    } catch (const std::exception&) {
                        invalid_table("Table Column ValueType is not supported by the typed codec");
                    }
                }
                if (!column.control) continue;
                const auto& links = column.control->links;
                if (links.type_link || links.choice_by_owner) {
                    if (column.control->kind != ControlKind::input_field ||
                        (links.choice_by_owner && !has_input_field_extension(column.control->extensions, InputFieldExtensionKind::catalog)))
                        invalid_table("Table Column link is incompatible with its editor");
                    if (links.choice_by_owner) validate_input_field_link(control.id, *links.choice_by_owner, false, true);
                }
                validate_type_link(control.id, links, column.control->properties, true);
                validate_scalar_controller(control.id, column.control->scalar_controller,
                    column.control->extensions, column.control->value_type, column.control->properties,
                    ScalarControllerOwner::table_column);
                if (!column.control->extensions.empty()) {
                    validate_input_extension_properties(control.id, column.control->extensions);
                    const auto& type = column.control->value_type;
                    if (column.control->kind != ControlKind::input_field ||
                        !type || !input_field_reference_type_compatible(*type, column.control->extensions, true,
                            metadata_context_.get()))
                        invalid_table("Table Column reference extension requires a compatible nominal ValueType");
                }
                std::set<std::string_view> editor_event_names;
                for (const auto reference : column.control->events) {
                    require_owned_event(control.id, reference, TableColumnControlRef{ControlRef{control.id}, column.name, local_id},
                        [&](std::string_view name) { return metamodel::find_event(column.control->kind, name); });
                    if (const auto* event = find_event(reference.id()); event && !editor_event_names.insert(event->name).second)
                        invalid_table("Table Column editor event names must be unique");
                }
                if (column.control->value_type.has_value()) {
                    if (column.control->kind != ControlKind::input_field) {
                        invalid_table("Table Column ValueType is supported only for an InputField editor");
                    } else {
                        try {
                            (void)storage::value_codec::encode_type_domain(*column.control->value_type);
                        } catch (const std::exception&) {
                            invalid_table("Table Column InputField ValueType is not supported by the typed codec");
                        }
                    }
                }
                if (column.control->default_string_length) {
                    if (column.control->kind != ControlKind::input_field)
                        invalid_table("DefaultStringLength requires an InputField editor");
                    if (column.control->scalar_controller && column.control->scalar_controller->input_qualifiers)
                        invalid_table("DefaultStringLength and InputQualifiers cannot both set the editor length");
                }
                if (column.control->properties.contains(PropertyId::from_name("ValueListItemType")) &&
                    (!column.control->value_type ||
                     !list_item_type_applicable(*column.control->value_type, column.control->properties)))
                    invalid_table("ValueListItemType requires a ValueList editor");
                column.control->properties.for_each_explicit([&](const PropertyEntry& entry) {
                    const auto* property = metamodel::find_property(column.control->kind, entry.id);
                    const auto names = metamodel::table_column_editor_property_names(column.control->kind);
                    if (!property || std::ranges::find(names, property->api_name) == names.end() ||
                        !property_value_matches(*property, entry.value)) {
                        invalid_table("Table Column editor has an incompatible property");
                        return;
                    }
                    validate_property_value(control.id, entry.value);
                });
                if (column.control->kind != ControlKind::input_field &&
                    column.control->kind != ControlKind::choice_field &&
                    column.control->kind != ControlKind::check_box) {
                    invalid_table("Table Column Control kind is unsupported");
                }
            }
            for (const auto name : {"FixedLeft", "FixedRight"}) {
                const auto* entry = control.properties().find(PropertyId::from_name(name));
                if (!entry) continue;
                const auto* value = std::get_if<std::int64_t>(&entry->value);
                if (value && (*value < 0 || *value > 256))
                    invalid_table("Table fixed column counts must be between 0 and 256");
            }
        }
        validate_property_set(
            control.id,
            control.extension_properties,
            [&](PropertyId id) { return metamodel::find_property(control.kind(), id); },
            [](const metamodel::PropertyDescriptor& descriptor) {
                return descriptor.surface == metamodel::PropertySurface::control_extension &&
                       descriptor.api_name != "Name" && descriptor.api_name != "Data";
            });
        validate_property_set(
            control.id,
            control.properties(),
            [&](PropertyId id) {
                return control.kind() == ControlKind::input_field
                    ? metamodel::find_property(control.kind(), id) : metamodel::find_property(control, id);
            },
            [](const metamodel::PropertyDescriptor& descriptor) {
                return descriptor.surface == metamodel::PropertySurface::control_payload;
            });
        const auto validate_chart = [&](const ChartPayload* chart, std::optional<ObjectId> drawing_id) {
            const auto invalid_chart = [&](std::string reason) {
                add_violation(report, InvariantCode::invalid_property, control.id, {}, std::move(reason));
            };
            if (control.kind() != ControlKind::chart) {
                validate_property_set(control.id, chart->properties,
                    [](PropertyId id) { return metamodel::find_property(ControlKind::chart, id); },
                    [&](const metamodel::PropertyDescriptor& descriptor) {
                        return descriptor.surface == metamodel::PropertySurface::control_payload &&
                            (drawing_id || descriptor.api_name != "BackColor") &&
                            (control.kind() != ControlKind::pivot_chart || descriptor.api_name != "ChartType");
                    });
            }
            for (const auto& band : chart->gauge_quality_bands) {
                bool valid_text = false;
                bool valid_tool_tip = false;
                const auto check_band_text = [](const PropertyValue& value) {
                    if (const auto* text = std::get_if<std::string>(&value)) return valid_typed_utf8(*text);
                    if (const auto* localized = std::get_if<LocalizedStringValue>(&value)) return valid_localized_string(*localized);
                    return false;
                };
                valid_text = check_band_text(band.text);
                valid_tool_tip = check_band_text(band.tool_tip);
                if (!valid_chart_gauge_quality_band_range(band.begin, band.end) ||
                    storage::value_codec::canonical_decimal(band.begin.canonical) != band.begin.canonical ||
                    storage::value_codec::canonical_decimal(band.end.canonical) != band.end.canonical ||
                    !valid_chart_style(metamodel::ValueCodec::color, PropertyValue{band.back_color}) ||
                    !valid_text || !valid_tool_tip)
                    invalid_chart("Invalid GaugeChartQualityBand value");
            }
            for (const auto& field : metamodel::chart_area_color_descriptors()) {
                const auto& area = field.kind == ChartAreaKind::plot ? chart->plot_area : field.kind == ChartAreaKind::title ? chart->title_area : chart->legend_area;
                if (area && ((*area).*(field.member)) && !valid_chart_style(metamodel::ValueCodec::color, PropertyValue{*((*area).*(field.member))}))
                    invalid_chart("Invalid Chart area Color value");
            }
            for (const auto& field : metamodel::chart_area_style_descriptors()) {
                if (!field.font) continue;
                const auto& area = field.kind == ChartAreaKind::plot ? chart->plot_area : field.kind == ChartAreaKind::title ? chart->title_area : chart->legend_area;
                if (area && ((*area).*(field.font)) && !valid_chart_style(metamodel::ValueCodec::font, PropertyValue{*((*area).*(field.font))}))
                    invalid_chart("Invalid Chart area Font value");
            }
            for (const auto* area : {chart->plot_area ? &*chart->plot_area : nullptr, chart->title_area ? &*chart->title_area : nullptr, chart->legend_area ? &*chart->legend_area : nullptr}) {
                if (!area || !area->scale_lines) continue;
                if (area != (chart->plot_area ? &*chart->plot_area : nullptr)) invalid_chart("ScaleLines belongs only to PlotArea");
                try { (void)storage::value_codec::encode_line(*area->scale_lines); }
                catch (const std::exception&) { invalid_chart("ScaleLines contains invalid line"); }
            }
            for (const auto& owner : metamodel::chart_scale_owner_descriptors()) {
                if (chart->properties.contains(owner.id)) invalid_chart("Chart scales cannot be stored in scalar property bags");
                for (const auto* area : {chart->plot_area ? &*chart->plot_area : nullptr, chart->title_area ? &*chart->title_area : nullptr, chart->legend_area ? &*chart->legend_area : nullptr}) {
                    if (!area) continue;
                    const auto& scale = area->*(owner.member);
                    scale.properties.for_each_explicit([&](const PropertyEntry& entry) {
                        const auto fields = metamodel::chart_scale_property_descriptors();
                        const auto field = std::ranges::find(fields, entry.id, &metamodel::ChartScalePropertyDescriptor::id);
                        const auto title_fields = metamodel::chart_label_area_property_descriptors();
                        const auto title_field = std::ranges::find(title_fields, entry.id, &metamodel::ChartScalePropertyDescriptor::id);
                        if ((field == fields.end() && title_field == title_fields.end()) || (field != fields.end() && field->member != nullptr))
                            invalid_chart("Chart scale sparse properties contain an unknown or fixed property");
                    });
                    for (const auto fields : {metamodel::chart_scale_property_descriptors(), metamodel::chart_label_area_property_descriptors()})
                    for (const auto& field : fields) {
                        if (chart->properties.contains(field.id) && metamodel::find_property(ControlKind::chart, field.id) == nullptr) invalid_chart("Chart scale fields cannot be stored in scalar property bags");
                        const auto* value = metamodel::chart_scale_property_value(scale, field);
                        if (!value) continue;
                        if (area != (chart->plot_area ? &*chart->plot_area : nullptr)) invalid_chart("Chart scales belong only to PlotArea");
                        auto normalized = *value;
                        if (!normalize_chart_scale_property_value(field, normalized) || normalized != *value)
                            invalid_chart("Chart scale property has invalid type, value, or canonical representation");
                    }
                }
            }
            if (chart->properties.contains(PropertyId::from_name("Series")) ||
                chart->properties.contains(PropertyId::from_name("Points")) ||
                chart->properties.contains(PropertyId::from_name("SummarySeries")) ||
                chart->properties.contains(PropertyId::from_name("GaugeChartQualityBands")))
                invalid_chart("Chart collections are owned objects and cannot be stored as properties");
            if (chart->properties.contains(PropertyId::from_name("SeriesCount")) ||
                chart->properties.contains(PropertyId::from_name("PointCount")))
                invalid_chart("Chart counts are derived from collections and cannot be stored as properties");
            if (!chart->series_design) {
                if (chart->summary_series != ChartSummarySeries{}) invalid_chart("Automatic Chart Series cannot have SummarySeries settings");
                for (std::size_t index = 0; index < chart->series.size(); ++index) {
                    ChartSeries generated;
                    generated.id = ObjectId{index + 2};
                    if (chart->series[index] != generated) invalid_chart("Automatic Chart Series cannot have explicit Series settings");
                }
            }
            if (!chart->points_design) {
                for (std::size_t index = 0; index < chart->points.size(); ++index) {
                    ChartPoint generated;
                    generated.id = ObjectId{index + 1};
                    if (chart->points[index] != generated) invalid_chart("Automatic Chart Points cannot have explicit Point settings");
                }
            }
            const bool source_mode = chart->data_mode == ChartDataMode::source;
            if (source_mode) {
                if (!chart->values.empty()) invalid_chart("Source-mode Chart cannot contain dense Values cells");
                if (!valid_typed_utf8(chart->data_source_description)) invalid_chart("Chart source description is not valid UTF-8");
            } else {
                if (!chart->data_source_description.empty()) invalid_chart("Chart source description requires Source mode");
                if (!chart->points.empty() && chart->series.size() >
                    std::numeric_limits<std::size_t>::max() / chart->points.size()) {
                    invalid_chart("Chart dense Values dimensions overflow");
                } else if (chart->values.size() != chart->series.size() * chart->points.size()) {
                    invalid_chart("Chart Values must be a dense Series by Point matrix");
                }
            }
            if (chart->data_mode && *chart->data_mode != ChartDataMode::sample && *chart->data_mode != ChartDataMode::explicit_values &&
                *chart->data_mode != ChartDataMode::source)
                invalid_chart("Chart Values dataMode is invalid");
            if (chart->summary_series.text && !std::holds_alternative<std::string>(*chart->summary_series.text) &&
                !(std::holds_alternative<LocalizedStringValue>(*chart->summary_series.text) && valid_localized_string(std::get<LocalizedStringValue>(*chart->summary_series.text))))
                invalid_chart("Chart SummarySeries Text must be plain or localized text");
            metamodel::PropertyDescriptor scalar_descriptor;
            scalar_descriptor.value_codec = metamodel::ValueCodec::typed_value;
            if (!property_value_matches(scalar_descriptor, chart->summary_series.value))
                invalid_chart("Chart SummarySeries Value must be a supported typed scalar");
            const auto validate_series_object = [&](metamodel::ConstChartSeriesObject object) {
                std::visit([&](auto* item) {
                    item->properties.for_each_explicit([&](const PropertyEntry& entry) {
                        const auto fields = metamodel::chart_series_property_descriptors();
                        const auto field = std::ranges::find(fields, entry.id, &metamodel::ChartSeriesPropertyDescriptor::id);
                        if (field == fields.end() || field->fixed != metamodel::ChartSeriesFixed::none || field->storage == metamodel::ChartSeriesStorage::computed)
                            invalid_chart("Series sparse properties contain an unknown, fixed, or computed property");
                    });
                    if (item->trendlines.size() > max_chart_collection_items) invalid_chart("Trendlines collection exceeds supported size");
                    std::unordered_set<ObjectId, ObjectIdHash> ids;
                    for (const auto& trend : item->trendlines) {
                        if (!trend.id || !ids.insert(trend.id).second || trend.id.value() >= item->next_trendline_id) invalid_chart("Trendline runtime identities are invalid");
                        trend.properties.for_each_explicit([&](const PropertyEntry& entry) {
                            const auto fields = metamodel::chart_trendline_property_descriptors();
                            const auto field = std::ranges::find(fields, entry.id, &metamodel::ChartSeriesPropertyDescriptor::id);
                            auto normalized = entry.value;
                            if (field == fields.end() || !normalize_chart_series_property_value(*field, normalized) || normalized != entry.value)
                                invalid_chart("Trendline property is unknown or invalid");
                        });
                        trend.equation_area.for_each_explicit([&](const PropertyEntry& entry) {
                            const auto fields = metamodel::chart_label_area_property_descriptors();
                            const auto field = std::ranges::find(fields, entry.id, &metamodel::ChartScalePropertyDescriptor::id);
                            auto normalized = entry.value;
                            if (field == fields.end() || !normalize_chart_scale_property_value(*field, normalized) || normalized != entry.value)
                                invalid_chart("Trendline EquationArea property is unknown or invalid");
                        });
                    }
                }, object);
                for (const auto& field : metamodel::chart_series_property_descriptors()) {
                    if (field.storage == metamodel::ChartSeriesStorage::computed) continue;
                    const auto value = metamodel::chart_series_property_value(object, field);
                    if (!value) continue;
                    auto normalized = *value;
                    if (!normalize_chart_series_property_value(field, normalized) || normalized != *value) invalid_chart("Series named property is invalid");
                }
            };
            validate_series_object(metamodel::ConstChartSeriesObject{&chart->summary_series});
            for (const auto& series : chart->series) validate_series_object(metamodel::ConstChartSeriesObject{&series});
            std::unordered_set<ObjectId, ObjectIdHash> series_ids;
            for (const auto& series : chart->series) {
                if (!series.id || series.id.value() == 1 || !series_ids.insert(series.id).second) {
                    invalid_chart("Chart Series IDs must be unique, positive, and distinct from reserved summary ID 1");
                }
                if (series.marker.type_name != "ChartMarkerType" ||
                    (series.marker.member != "Auto" && series.marker.member != "Alternation" &&
                     series.marker.member != "Rect" && series.marker.member != "Circle" &&
                     series.marker.member != "None" && series.marker.member != "Rhomb")) {
                    invalid_chart("Chart Series Marker must name a supported ТипМаркераДиаграммы member");
                }
            }
            std::unordered_set<ObjectId, ObjectIdHash> point_ids;
            for (const auto& point : chart->points) {
                if (!point.id || !point_ids.insert(point.id).second) {
                    invalid_chart("Chart Point IDs must be positive and unique");
                }
                if (!std::holds_alternative<std::string>(point.text) &&
                    !(std::holds_alternative<LocalizedStringValue>(point.text) &&
                      valid_localized_string(std::get<LocalizedStringValue>(point.text)))) {
                    invalid_chart("Chart Point Text must be plain or localized text");
                }
                const bool absolute_color = point.color.kind == ColorKind::absolute && point.color.alpha == 255 &&
                    std::holds_alternative<std::monostate>(point.color.style);
                const bool automatic_color = point.color == ColorValue{};
                const bool style_color = point.color.kind == ColorKind::style_reference &&
                    valid_chart_style(metamodel::ValueCodec::color, PropertyValue{point.color});
                if (!absolute_color && !automatic_color && !style_color) {
                    invalid_chart("Chart Point Color must be automatic, an absolute opaque RGB value or a style reference");
                }
            }
            if (const auto* active_point = chart->properties.find(PropertyId::from_name("ActivePoint")); active_point != nullptr) {
                if (std::holds_alternative<UndefinedValue>(active_point->value)) {
                    // Explicit Undefined is a valid persisted ActivePoint value.
                } else if (const auto* reference = std::get_if<ChartPointRef>(&active_point->value)) {
                    if (reference->owner != drawing_id.value_or(control.id) || !point_ids.contains(reference->point))
                        invalid_chart("Chart ActivePoint must reference an existing Point in the same Chart");
                } else {
                    invalid_chart("Chart ActivePoint must be Undefined or a named Point reference");
                }
            }
            std::uint64_t max_series_id = 1;
            for (const auto& series : chart->series) max_series_id = std::max(max_series_id, series.id.value());
            std::uint64_t max_point_id = 0;
            for (const auto& point : chart->points) max_point_id = std::max(max_point_id, point.id.value());
            constexpr auto chart_id_limit = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
            if (max_series_id > chart_id_limit || max_point_id > chart_id_limit ||
                (chart->last_series_id && *chart->last_series_id > chart_id_limit) ||
                (chart->last_point_id && *chart->last_point_id > chart_id_limit))
                invalid_chart("Chart allocated IDs must fit in signed 64-bit storage");
            if (chart->last_series_id && *chart->last_series_id < max_series_id)
                invalid_chart("Chart Series lastAssignedId must cover all series and reserved summary ID");
            if (chart->last_point_id && *chart->last_point_id < max_point_id)
                invalid_chart("Chart Points lastAssignedId must cover all points");
            std::set<std::pair<ObjectId, ObjectId>> value_pairs;
            for (const auto& value : chart->values) {
                if (!series_ids.contains(value.series_ref) || !point_ids.contains(value.point_ref)) {
                    invalid_chart("Chart Value references must resolve to a Series and a Point");
                }
                if (!value_pairs.emplace(value.series_ref, value.point_ref).second) {
                    invalid_chart("Chart Value pairs must be unique");
                }
                if (const auto* number = std::get_if<DecimalValue>(&value.value);
                    number != nullptr && !canonical_chart_decimal(number->canonical)) {
                    invalid_chart("Chart Value Number must contain a decimal value");
                }
            }
        };
        if (const auto* chart = persisted_chart(control)) validate_chart(chart, std::nullopt);
        if (const auto* sheet = std::get_if<SpreadsheetDocumentFieldPayload>(&control.payload))
            visit_spreadsheet_drawings(sheet->document.drawings, [&](const SpreadsheetDrawing& drawing) {
                if (drawing.chart) validate_chart(&*drawing.chart, ObjectId{drawing.id});
            });
    }

    for (const auto& page : collections_.pages) {
        if (page.position.value().spreadsheet)
            add_violation(report, InvariantCode::invalid_property, page.id, {},
                "Page uses window geometry");
        validate_position(page.id, page.position.value(), true);
        validate_level_lines(page.id, page.level_lines);
        if (page.title_picture) require_picture(page.id, *page.title_picture);
        for (const ChildItemRef& child : page.children) {
            require_child(page.id, child);
            if (std::holds_alternative<PageRef>(child)) {
                add_violation(
                    report,
                    InvariantCode::illegal_children,
                    page.id,
                    child_id(child),
                    "panel page accepts controls but not nested pages");
            }
            register_parent(page.id, child, false);
        }
    }

    const bool valid_focus_ownership = std::ranges::none_of(report.violations,
        [](const auto& violation) { return violation.code != InvariantCode::invalid_property; });
    std::unordered_set<std::uint64_t> checked_focus_controls;
    for (const auto& control : collections_.controls) {
        if (!valid_focus_ownership) break;
        if (!control.position.default_control.value().value_or(false) || checked_focus_controls.contains(control.id.value())) continue;
        const auto group = placement_control_group(*this, control.id);
        if (!group) continue;
        for (const auto id : group->controls) checked_focus_controls.insert(id.value());
        if (std::ranges::count_if(group->controls, [&](ObjectId id) {
                return find_control(id)->position.default_control.value().value_or(false);
            }) > 1)
            add_violation(report, InvariantCode::invalid_property, control.id, {},
                "DefaultControl must select at most one control in its focus group");
    }
    if (valid_focus_ownership) {
        const auto shared_focus = [](const PanelPayload& panel) {
            const auto* entry = panel.properties.find(PropertyId::from_name("SeparateByPage"));
            return entry != nullptr && entry->value == PropertyValue{false};
        };
        const auto validate_focus_ref = [&](ObjectId owner, const std::optional<ControlRef>& reference,
                                            bool owns_focus, const auto& children, bool include_pages) {
            if (!reference) return;
            const auto target = reference->id();
            if (!owns_focus || !target || target.value() >= std::numeric_limits<std::uint32_t>::max()) {
                add_violation(report, InvariantCode::invalid_property, owner, target,
                    "Owner DefaultControl requires a focus group and a positive uint32 target distinct from the absent sentinel");
                return;
            }
            const auto contradicts = [&](const auto& items) {
                return std::ranges::any_of(items, [&](const ChildItemRef& item) {
                    const auto* child_ref = std::get_if<ControlRef>(&item);
                    if (!child_ref) return false;
                    const auto* child = find_control(child_ref->id());
                    return child && (child->id == target || child->position.default_control.value().value_or(false));
                });
            };
            const auto page_conflict = [&](const ChildItemRef& item) {
                const auto* page_ref = std::get_if<PageRef>(&item);
                const auto* page = page_ref ? find_page(page_ref->id()) : nullptr;
                return page && contradicts(page->children);
            };
            if (contradicts(children) || (include_pages && std::ranges::any_of(children, page_conflict)))
                add_violation(report, InvariantCode::invalid_property, owner, target,
                    "Owner DefaultControl requires an unavailable target and no selected child in its focus group");
        };
        const auto validate_panel_focus = [&](ObjectId owner, const PanelPayload& panel,
                                               const auto& children, bool implicit_page) {
            const bool shared = shared_focus(panel);
            validate_focus_ref(owner, panel.unavailable_default_control, shared || implicit_page, children, shared);
            for (const auto& child : children) {
                const auto* page_ref = std::get_if<PageRef>(&child);
                if (const auto* page = page_ref ? find_page(page_ref->id()) : nullptr)
                    validate_focus_ref(page->id, page->unavailable_default_control, !shared, page->children, false);
            }
        };
        const bool implicit_root = std::ranges::none_of(form_.children, [](const auto& child) {
            return std::holds_alternative<PageRef>(child);
        });
        validate_panel_focus(form_.id, form_.panel, form_.children, implicit_root);
        for (const auto& control : collections_.controls)
            if (const auto* panel = std::get_if<PanelPayload>(&control.payload))
                validate_panel_focus(control.id, *panel, control.children, false);
    }

    for (const auto& event : collections_.events) {
        const std::size_t count = event_reference_counts[event.id];
        if (count == 0) {
            add_violation(
                report,
                InvariantCode::orphan,
                form_.id,
                event.id,
                "event is not present in its owner's authoritative event sequence");
        } else if (count > 1) {
            add_violation(
                report,
                InvariantCode::multiple_parents,
                form_.id,
                event.id,
                "event appears more than once in authoritative event sequences");
        }
    }

    for (const auto& control : collections_.controls) {
        if (!parent_counts.contains(ObjectKey{ObjectCategory::control, control.id})) {
            add_violation(
                report,
                InvariantCode::orphan,
                form_.id,
                control.id,
                "control is not present in the authoritative child tree");
        }
    }
    for (const auto& page : collections_.pages) {
        if (!parent_counts.contains(ObjectKey{ObjectCategory::page, page.id})) {
            add_violation(
                report,
                InvariantCode::orphan,
                form_.id,
                page.id,
                "panel page is not present in the authoritative child tree");
        }
    }

    enum class VisitState : std::uint8_t {
        visiting,
        complete,
    };
    std::unordered_map<ObjectKey, VisitState, ObjectKeyHash> visit_states;
    std::function<void(ObjectKey, const std::vector<ChildItemRef>&)> visit =
        [&](ObjectKey source, const std::vector<ChildItemRef>& children) {
        visit_states[source] = VisitState::visiting;
        for (const ChildItemRef& child_ref : children) {
            const ObjectId id = child_id(child_ref);
            const ObjectKey key = child_key(child_ref);
            const auto state = visit_states.find(key);
            if (state != visit_states.end() && state->second == VisitState::visiting) {
                add_violation(
                    report,
                    InvariantCode::cycle,
                    source.id,
                    id,
                    "form child graph contains a cycle");
                continue;
            }
            if (state == visit_states.end()) {
                std::visit(
                    [&](const auto& reference) {
                        using ReferenceType = std::remove_cvref_t<decltype(reference)>;
                        if constexpr (std::is_same_v<ReferenceType, ControlRef>) {
                            if (const ControlNode* child = find_control(reference.id())) {
                                visit(key, child->children);
                            }
                        } else if (const Page* child = find_page(reference.id())) {
                            visit(key, child->children);
                        }
                    },
                    child_ref);
            }
        }
        visit_states[source] = VisitState::complete;
    };

    for (const auto& control : collections_.controls) {
        if (!visit_states.contains(ObjectKey{ObjectCategory::control, control.id})) {
            visit(ObjectKey{ObjectCategory::control, control.id}, control.children);
        }
    }
    for (const auto& page : collections_.pages) {
        if (!visit_states.contains(ObjectKey{ObjectCategory::page, page.id})) {
            visit(ObjectKey{ObjectCategory::page, page.id}, page.children);
        }
    }

    return report;
}

void OrdinaryFormDocument::validate_or_throw() const {
    ValidationReport report = validate();
    if (!report.ok()) {
        throw InvariantError(std::move(report));
    }
}

std::optional<ChartTrendlineRef> OrdinaryFormDocument::add_chart_trendline(ObjectId chart_id, ObjectId series_id) {
    const auto location = find_location(ObjectCategory::control, chart_id);
    if (!location || collections_.controls[location->index].kind() != ControlKind::chart) return std::nullopt;
    auto& chart = std::get<ChartPayload>(collections_.controls[location->index].payload);
    if (!chart.series_design) return std::nullopt;
    auto object = chart_series_object(chart, series_id);
    if (!object || !chart_budget_fits(collections_.controls, {}, 0, 0, 1)) return std::nullopt;
    return std::visit([&](auto* item) -> std::optional<ChartTrendlineRef> {
        if (item->trendlines.size() >= max_chart_collection_items || item->next_trendline_id == 0 || item->next_trendline_id == std::numeric_limits<std::uint64_t>::max()) return std::nullopt;
        ChartTrendline trend;
        trend.id = ObjectId{item->next_trendline_id};
        const auto reference = ChartTrendlineRef{chart_id, series_id, trend.id};
        item->trendlines.push_back(std::move(trend));
        ++item->next_trendline_id;
        return reference;
    }, *object);
}
PropertyReadResult OrdinaryFormDocument::insert_chart_trendline(ObjectId chart_id, ObjectId series_id, const PropertyValue&) {
    if (!chart_trendline_count(chart_id, series_id)) return {PropertyReadStatus::unknown_owner, std::nullopt};
    return {PropertyReadStatus::computed_value, PropertyValue{UndefinedValue{}}};
}
PropertyMutationStatus OrdinaryFormDocument::delete_chart_trendline(ObjectId chart_id, ObjectId series_id, std::int64_t index) {
    const auto location = find_location(ObjectCategory::control, chart_id);
    if (!location || collections_.controls[location->index].kind() != ControlKind::chart) return PropertyMutationStatus::unknown_owner;
    auto object = chart_series_object(std::get<ChartPayload>(collections_.controls[location->index].payload), series_id);
    if (!object) return PropertyMutationStatus::unknown_owner;
    return std::visit([&](auto* item) {
        if (index < 0 || static_cast<std::uint64_t>(index) >= item->trendlines.size()) return PropertyMutationStatus::invalid_value;
        item->trendlines.erase(item->trendlines.begin() + index);
        return PropertyMutationStatus::applied;
    }, *object);
}
std::optional<std::size_t> OrdinaryFormDocument::chart_trendline_count(ObjectId chart_id, ObjectId series_id) const {
    const auto* control = find_control(chart_id);
    if (!control || control->kind() != ControlKind::chart) return std::nullopt;
    const auto object = chart_series_object(std::get<ChartPayload>(control->payload), series_id);
    if (!object) return std::nullopt;
    return std::visit([](auto* item) { return item->trendlines.size(); }, *object);
}
std::optional<ChartTrendlineRef> OrdinaryFormDocument::chart_trendline_at(ObjectId chart_id, ObjectId series_id, std::int64_t index) const {
    const auto* control = find_control(chart_id);
    if (!control || control->kind() != ControlKind::chart || index < 0) return std::nullopt;
    const auto object = chart_series_object(std::get<ChartPayload>(control->payload), series_id);
    if (!object) return std::nullopt;
    return std::visit([&](auto* item) -> std::optional<ChartTrendlineRef> {
        if (static_cast<std::uint64_t>(index) >= item->trendlines.size()) return std::nullopt;
        return ChartTrendlineRef{chart_id, series_id, item->trendlines[static_cast<std::size_t>(index)].id};
    }, *object);
}
std::optional<std::int64_t> OrdinaryFormDocument::chart_trendline_index(ChartTrendlineRef reference) const {
    const auto* control = find_control(reference.owner);
    if (!control || control->kind() != ControlKind::chart) return std::nullopt;
    const auto object = chart_series_object(std::get<ChartPayload>(control->payload), reference.series);
    if (!object) return std::nullopt;
    return std::visit([&](auto* item) -> std::optional<std::int64_t> {
        const auto found = std::ranges::find(item->trendlines, reference.trendline, &ChartTrendline::id);
        if (found == item->trendlines.end()) return std::nullopt;
        return static_cast<std::int64_t>(std::distance(item->trendlines.begin(), found));
    }, *object);
}

PropertyMutationStatus OrdinaryFormDocument::resize_chart(ObjectId id, PropertyId property, const PropertyValue& value) {
    const auto location = find_location(ObjectCategory::control, id);
    if (!location) return PropertyMutationStatus::unsupported_surface;
    auto& control = collections_.controls[location->index];
    auto* chart = std::get_if<ChartPayload>(&control.payload);
    if (!chart) return PropertyMutationStatus::unsupported_surface;
    if (chart->data_mode == ChartDataMode::source) return PropertyMutationStatus::read_only;
    if (!reconstruction_complete_ || control.data_path || control.properties().contains(PropertyId::from_name("DataSource")))
        return PropertyMutationStatus::unsupported_surface;
    try {
        std::string text;
        if (const auto* number = std::get_if<std::int64_t>(&value)) text = std::to_string(*number);
        else if (const auto* number = std::get_if<DecimalValue>(&value)) text = number->canonical;
        else if (const auto* boolean = std::get_if<bool>(&value)) text = *boolean ? "1" : "0";
        else if (const auto* string = std::get_if<std::string>(&value)) { text = *string; std::replace(text.begin(), text.end(), ',', '.'); }
        else return PropertyMutationStatus::invalid_value;
        std::string canonical;
        try { canonical = storage::value_codec::canonical_decimal(text); }
        catch (const std::exception&) { return PropertyMutationStatus::invalid_value; }
        if (!canonical.empty() && canonical.front() == '-') return PropertyMutationStatus::invalid_value;
        const auto dot = canonical.find('.');
        const auto integral = std::string_view(canonical).substr(0, dot);
        std::uint64_t requested = 0;
        const auto parsed = std::from_chars(integral.data(), integral.data() + integral.size(), requested);
        if (parsed.ec == std::errc::result_out_of_range) return PropertyMutationStatus::resource_limit;
        if (parsed.ec != std::errc{} || parsed.ptr != integral.data() + integral.size()) return PropertyMutationStatus::invalid_value;
        if (requested > max_chart_collection_items) return PropertyMutationStatus::resource_limit;
        const bool series_axis = property == PropertyId::from_name("SeriesCount");
        const auto new_series_count = series_axis ? static_cast<std::size_t>(requested) : chart->series.size();
        const auto new_point_count = series_axis ? chart->points.size() : static_cast<std::size_t>(requested);
        if (!chart_budget_fits(collections_.controls, id, new_series_count, new_point_count))
            return PropertyMutationStatus::resource_limit;
        const auto report = validate();
        if (std::ranges::any_of(report.violations, [id](const InvariantViolation& violation) { return violation.source == id; }))
            return PropertyMutationStatus::unsupported_surface;
        const auto old_count = series_axis ? chart->series.size() : chart->points.size();
        if (requested == old_count) return PropertyMutationStatus::applied;
        if (!series_axis && requested < old_count) {
            if (const auto* active = control.properties().find(PropertyId::from_name("ActivePoint")); active != nullptr) {
                if (const auto* reference = std::get_if<ChartPointRef>(&active->value)) {
                    const auto retained_end = chart->points.begin() + static_cast<std::ptrdiff_t>(requested);
                    if (std::ranges::none_of(chart->points.begin(), retained_end,
                            [&](const ChartPoint& point) { return point.id == reference->point; }))
                        return PropertyMutationStatus::invalid_reference;
                }
            }
        }
        std::uint64_t last_series = chart->last_series_id.value_or(1);
        std::uint64_t last_point = chart->last_point_id.value_or(0);
        for (const auto& series : chart->series) last_series = std::max(last_series, series.id.value());
        for (const auto& point : chart->points) last_point = std::max(last_point, point.id.value());
        const auto added = requested > old_count ? requested - old_count : 0;
        const auto last = series_axis ? last_series : last_point;
        const auto max_id = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        const bool design = series_axis ? chart->series_design : chart->points_design;
        if (last > max_id || (design && added > max_id - last)) return PropertyMutationStatus::resource_limit;
        const auto effective_mode = chart->data_mode.value_or(chart->series.empty() || chart->points.empty() ? ChartDataMode::sample : ChartDataMode::explicit_values);
        const auto selected = get_prop_val({ObjectCategory::control, id}, PropertyId::from_name("ActiveSeries"));
        ChartPayload result = *chart;
        result.data_mode = effective_mode;
        const auto auto_text = [&](std::string_view name) {
            const auto* entry = result.properties.find(PropertyId::from_name(name));
            return entry == nullptr || (std::get_if<bool>(&entry->value) && std::get<bool>(entry->value));
        };
        if (series_axis) {
            if (design) {
                result.series.resize(std::min(result.series.size(), new_series_count));
                while (result.series.size() < new_series_count) {
                    ChartSeries series; series.id = ObjectId{++last_series}; series.marker = {"ChartMarkerType", "Auto"};
                    if (auto_text("AutoSeriesText")) series.text = "Серия " + std::to_string(result.series.size() + 1);
                    result.series.push_back(std::move(series));
                }
            } else {
                result.use_automatic_series(new_series_count);
                last_series = std::max(last_series, static_cast<std::uint64_t>(new_series_count + 1));
            }
            result.last_series_id = last_series;
            if (result.series.empty()) result.properties.unset(PropertyId::from_name("ActiveSeries"));
            else if (selected.value) {
                if (const auto* ref = std::get_if<ChartSeriesRef>(&*selected.value);
                    ref && std::ranges::none_of(result.series, [&](const auto& series) { return series.id == ref->series; }))
                    result.properties.set_explicit(PropertyId::from_name("ActiveSeries"), ChartSeriesRef{id, result.series.back().id});
            }
        } else {
            if (design) {
                result.points.resize(std::min(result.points.size(), new_point_count));
                while (result.points.size() < new_point_count) {
                    ChartPoint point; point.id = ObjectId{++last_point};
                    if (auto_text("AutoPointText")) point.text = "Точка " + std::to_string(result.points.size() + 1);
                    result.points.push_back(std::move(point));
                }
            } else {
                result.use_automatic_points(new_point_count);
                last_point = std::max(last_point, static_cast<std::uint64_t>(new_point_count));
            }
            result.last_point_id = last_point;
        }
        std::map<std::pair<std::uint64_t, std::uint64_t>, ChartValue> previous;
        for (const auto& cell : chart->values) previous.emplace(std::pair{cell.series_ref.value(), cell.point_ref.value()}, cell);
        result.values.clear(); result.values.reserve(new_series_count * new_point_count);
        for (const auto& series : result.series) for (const auto& point : result.points) {
            const auto found = previous.find({series.id.value(), point.id.value()});
            if (found != previous.end()) result.values.push_back(found->second);
            else {
                ChartValue cell; cell.series_ref = series.id; cell.point_ref = point.id;
                if (effective_mode == ChartDataMode::explicit_values) cell.value = UndefinedValue{};
                else {
                    thread_local std::mt19937 engine(std::random_device{}());
                    const auto amount = std::uniform_int_distribution<unsigned>{0, 2000}(engine);
                    cell.value = DecimalValue{storage::value_codec::canonical_decimal(std::to_string(amount / 100) + "." + std::to_string(100 + amount % 100).substr(1))};
                }
                result.values.push_back(std::move(cell));
            }
        }
        *chart = std::move(result);
        return PropertyMutationStatus::applied;
    } catch (const std::bad_alloc&) { return PropertyMutationStatus::resource_limit; }
      catch (const std::length_error&) { return PropertyMutationStatus::resource_limit; }
}

void OrdinaryFormDocument::remove_unreferenced_caption_asset(ObjectId id) {
    if (!id) return;
    const auto matches = [id](const PictureRef& picture) { return picture.asset.id() == id; };
    const auto has_picture = [&](const PropertySet& properties) {
        bool found = false;
        properties.for_each_explicit([&](const PropertyEntry& entry) {
            if (const auto* picture = std::get_if<PictureRef>(&entry.value); picture && matches(*picture)) found = true;
        });
        return found;
    };
    if (has_picture(form_.properties) || has_picture(form_.panel.properties) ||
        has_picture(window_permissions_) || has_picture(runtime_form_values_)) return;
    for (const auto& command : collections_.commands)
        if (command.picture.value() && matches(*command.picture.value())) return;
    for (const auto& page : collections_.pages)
        if (page.title_picture && matches(*page.title_picture)) return;
    const auto menu_has_picture = [&](const auto& self, const std::vector<CommandBarButton>& buttons) -> bool {
        for (const auto& button : buttons)
            if ((button.picture && matches(*button.picture)) || self(self, button.buttons)) return true;
        return false;
    };
    for (const auto& control : collections_.controls) {
        if (has_picture(control.properties()) || has_picture(control.extension_properties)) return;
        if (const auto* table = std::get_if<TablePayload>(&control.payload)) {
            for (const auto& column : table->columns) {
                if (column.control && has_picture(column.control->properties)) return;
                for (const auto& property : metamodel::table_column_presentation_descriptors()) {
                    const auto member = std::get_if<metamodel::TableColumnPictureMember>(&property.member);
                    if (member && column.*(*member) && matches(*(column.*(*member)))) return;
                }
            }
        }
        if (const auto* field = std::get_if<GraphicalSchemaFieldPayload>(&control.payload)) {
            for (const auto& item : field->graphical_schema.items) {
                const auto* shape = std::get_if<GraphicalSchemaDecoration>(&item.geometry);
                if (shape && shape->picture && matches(*shape->picture)) return;
            }
        }
        if (const auto* field = std::get_if<SpreadsheetDocumentFieldPayload>(&control.payload)) {
            const auto* spreadsheet = &field->document;
            if (has_picture(spreadsheet->default_format.properties) || has_picture(spreadsheet->default_column_format.properties)) return;
            for (const auto& part : spreadsheet->header_footer_parts)
                if (part.format && has_picture(part.format->properties)) return;
            for (const auto& row : spreadsheet->rows) if (has_picture(row.format.properties)) return;
            for (const auto& column : spreadsheet->columns) if (has_picture(column.format.properties)) return;
            for (const auto& set : spreadsheet->column_sets) {
                if (has_picture(set.default_column_format.properties)) return;
                for (const auto& column : set.columns) if (has_picture(column.format.properties)) return;
            }
            for (const auto& cell : spreadsheet->cells)
                if (has_picture(cell.format.properties) ||
                    (cell.control && has_picture(cell.control->properties))) return;
            bool drawing_has_picture = false;
            visit_spreadsheet_document_drawings(*spreadsheet, [&](const auto& drawing) {
                drawing_has_picture = drawing_has_picture || has_picture(drawing.format.properties) ||
                    (drawing.picture && matches(*drawing.picture));
            });
            if (drawing_has_picture) return;
        }
        if (const auto* button = std::get_if<ButtonPayload>(&control.payload); button && menu_has_picture(menu_has_picture, button->buttons)) return;
        if (const auto* bar = std::get_if<CommandBarPayload>(&control.payload)) {
            if (menu_has_picture(menu_has_picture, bar->buttons)) return;
            for (const auto& source : bar->command_sources)
                if (menu_has_picture(menu_has_picture, source.buttons)) return;
        }
    }
    const auto asset = std::ranges::find(assets_, id, &PictureAsset::id);
    if (asset != assets_.end()) {
        assets_.erase(asset);
        rebuild_index();
    }
}

void OrdinaryFormDocument::rebuild_index() {
    index_.clear();
    index_first(form_.id, ObjectCategory::form, 0);
    for (std::size_t index = 0; index < collections_.controls.size(); ++index) {
        index_first(collections_.controls[index].id, ObjectCategory::control, index);
    }
    for (std::size_t index = 0; index < collections_.pages.size(); ++index) {
        index_first(collections_.pages[index].id, ObjectCategory::page, index);
    }
    for (std::size_t index = 0; index < collections_.attributes.size(); ++index) {
        index_first(collections_.attributes[index].id, ObjectCategory::attribute, index);
    }
    for (std::size_t index = 0; index < collections_.commands.size(); ++index) {
        index_first(collections_.commands[index].id, ObjectCategory::command, index);
    }
    for (std::size_t index = 0; index < collections_.events.size(); ++index) {
        index_first(collections_.events[index].id, ObjectCategory::event, index);
    }
    for (std::size_t index = 0; index < assets_.size(); ++index) {
        index_first(assets_[index].id, ObjectCategory::picture_asset, index);
    }
}

void OrdinaryFormDocument::index_first(
    ObjectId id,
    ObjectCategory category,
    std::size_t index
) {
    index_.try_emplace(ObjectKey{category, id}, ObjectLocation{category, index});
}

}  // namespace oof::model

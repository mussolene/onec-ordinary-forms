#pragma once

#include <algorithm>
#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace oof { class MetadataContext; }

namespace oof::model {

class ObjectId {
public:
    constexpr ObjectId() noexcept = default;
    explicit constexpr ObjectId(std::uint64_t value) noexcept : value_(value) {}

    [[nodiscard]] constexpr std::uint64_t value() const noexcept {
        return value_;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return value_ != 0;
    }

    friend constexpr auto operator<=>(ObjectId, ObjectId) noexcept = default;

private:
    std::uint64_t value_ = 0;
};

struct ObjectIdHash {
    [[nodiscard]] std::size_t operator()(ObjectId id) const noexcept {
        return std::hash<std::uint64_t>{}(id.value());
    }
};

class PropertyId {
public:
    constexpr PropertyId() noexcept = default;

    [[nodiscard]] static constexpr PropertyId from_name(std::string_view name) noexcept {
        std::uint64_t hash = 14695981039346656037ULL;
        for (const unsigned char byte : name) {
            hash ^= byte;
            hash *= 1099511628211ULL;
        }
        return PropertyId(hash == 0 ? 1 : hash);
    }

    [[nodiscard]] constexpr std::uint64_t value() const noexcept {
        return value_;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return value_ != 0;
    }

    friend constexpr auto operator<=>(PropertyId, PropertyId) noexcept = default;

private:
    explicit constexpr PropertyId(std::uint64_t value) noexcept : value_(value) {}

    std::uint64_t value_ = 0;
};

struct PropertyIdHash {
    [[nodiscard]] std::size_t operator()(PropertyId id) const noexcept {
        return std::hash<std::uint64_t>{}(id.value());
    }
};

enum class PropertyState : std::uint8_t {
    implicit_default,
    explicit_value,
};

template <typename T>
class Property {
public:
    Property() = default;

    explicit Property(T implicit_default)
        : default_(std::move(implicit_default)), value_(default_) {}

    [[nodiscard]] static Property explicit_value(T value) {
        Property property;
        property.set(std::move(value));
        return property;
    }

    [[nodiscard]] static Property explicit_value(T value, T implicit_default) {
        Property property(std::move(implicit_default));
        property.set(std::move(value));
        return property;
    }

    [[nodiscard]] PropertyState state() const noexcept {
        return state_;
    }

    [[nodiscard]] bool is_explicit() const noexcept {
        return state_ == PropertyState::explicit_value;
    }

    [[nodiscard]] const T& value() const noexcept {
        return value_;
    }

    [[nodiscard]] const T& default_value() const noexcept {
        return default_;
    }

    void set(T value) {
        value_ = std::move(value);
        state_ = PropertyState::explicit_value;
    }

    void reset() {
        value_ = default_;
        state_ = PropertyState::implicit_default;
    }

private:
    T default_{};
    T value_{};
    PropertyState state_ = PropertyState::implicit_default;
};

struct Form;
struct ControlNode;
struct Page;
struct Attribute;
struct Command;
struct Event;
struct PictureAsset;

template <typename Target>
class Reference {
public:
    constexpr Reference() noexcept = default;
    explicit constexpr Reference(ObjectId id) noexcept : id_(id) {}

    [[nodiscard]] constexpr ObjectId id() const noexcept {
        return id_;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return static_cast<bool>(id_);
    }

    friend constexpr auto operator<=>(Reference, Reference) noexcept = default;

private:
    ObjectId id_{};
};

template <>
class Reference<Attribute> {
public:
    constexpr Reference() noexcept = default;
    explicit constexpr Reference(ObjectId id) noexcept : id_(id), present_(true) {}

    [[nodiscard]] constexpr ObjectId id() const noexcept {
        return id_;
    }

    [[nodiscard]] constexpr bool has_value() const noexcept {
        return present_;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return present_;
    }

    friend constexpr auto operator<=>(Reference, Reference) noexcept = default;

private:
    ObjectId id_{};
    bool present_ = false;
};

using FormRef = Reference<Form>;
using ControlRef = Reference<ControlNode>;

using PageRef = Reference<Page>;
using AttributeRef = Reference<Attribute>;
using CommandRef = Reference<Command>;
using EventRef = Reference<Event>;
using PictureAssetRef = Reference<PictureAsset>;
using ChildItemRef = std::variant<ControlRef, PageRef>;

enum class FormItemCollectionKind : std::uint8_t { controls, pages };

struct FormItemCollectionRef {
    ObjectId owner{};
    FormItemCollectionKind kind = FormItemCollectionKind::controls;
    friend bool operator==(const FormItemCollectionRef&, const FormItemCollectionRef&) = default;
};

struct TableColumnsRef {
    ControlRef owner;
    friend bool operator==(const TableColumnsRef&, const TableColumnsRef&) = default;
};

struct CalendarSelectedDatesRef {
    ObjectId owner{};
    friend bool operator==(const CalendarSelectedDatesRef&, const CalendarSelectedDatesRef&) = default;
};

enum class ChartScaleKind : std::uint8_t { none, points, values, additional_values, series };
struct ChartScaleRef {
    ObjectId owner{};
    ChartScaleKind kind = ChartScaleKind::none;
    friend bool operator==(const ChartScaleRef&, const ChartScaleRef&) = default;
};

enum class ChartAreaKind : std::uint8_t { none, plot, legend, title };

struct ChartAreaRef {
    ObjectId owner{};
    ChartAreaKind kind = ChartAreaKind::none;
    ChartScaleKind chart_scale = ChartScaleKind::none;
    friend bool operator==(const ChartAreaRef&, const ChartAreaRef&) = default;
};

enum class ChartCollectionKind : std::uint8_t { series, points, gauge_quality_bands };

struct ChartCollectionRef {
    ObjectId owner{};
    ChartCollectionKind kind = ChartCollectionKind::series;
    friend bool operator==(const ChartCollectionRef&, const ChartCollectionRef&) = default;
};

struct ChartSeriesRef {
    ObjectId owner{};
    ObjectId series{};
    friend bool operator==(const ChartSeriesRef&, const ChartSeriesRef&) = default;
};

struct ChartPointRef {
    ObjectId owner{};
    ObjectId point{};
    friend bool operator==(const ChartPointRef&, const ChartPointRef&) = default;
};

struct ChartTrendlinesRef {
    ObjectId owner{};
    ObjectId series{};
    friend bool operator==(const ChartTrendlinesRef&, const ChartTrendlinesRef&) = default;
};
struct ChartTrendlineRef {
    ObjectId owner{};
    ObjectId series{};
    ObjectId trendline{};
    friend bool operator==(const ChartTrendlineRef&, const ChartTrendlineRef&) = default;
};
struct ChartEquationAreaRef {
    ObjectId owner{};
    ObjectId series{};
    ObjectId trendline{};
    friend bool operator==(const ChartEquationAreaRef&, const ChartEquationAreaRef&) = default;
};

struct UndefinedValue {
    friend bool operator==(UndefinedValue, UndefinedValue) = default;
};

struct MissingActionSource {
    friend bool operator==(MissingActionSource, MissingActionSource) = default;
};

struct NullValue {
    friend bool operator==(NullValue, NullValue) = default;
};

struct UuidValue {
    std::string canonical = "00000000-0000-0000-0000-000000000000";

    friend bool operator==(const UuidValue&, const UuidValue&) = default;
};

struct StyleValue {
    std::optional<UuidValue> configuration_style;
    bool unassigned = false;

    friend bool operator==(const StyleValue&, const StyleValue&) = default;
};

struct LocalizedStringItem {
    std::string language;
    std::string text;

    friend bool operator==(const LocalizedStringItem&, const LocalizedStringItem&) = default;
};

inline constexpr std::size_t max_localized_text_items = 65536;
inline constexpr std::size_t max_chart_collection_items = 1000000;

struct LocalizedStringValue {
    std::vector<LocalizedStringItem> items;

    friend bool operator==(const LocalizedStringValue&, const LocalizedStringValue&) = default;
};

struct FormattedStringValue {
    std::variant<std::string, LocalizedStringValue> value{LocalizedStringValue{}};
    bool formatted = false;

    friend bool operator==(const FormattedStringValue&, const FormattedStringValue&) = default;
};

struct DecimalValue {
    std::string canonical;

    friend bool operator==(const DecimalValue&, const DecimalValue&) = default;
};

struct DateValue {
    std::string canonical;

    friend bool operator==(const DateValue&, const DateValue&) = default;
};

struct EnumerationValue {
    std::string type_name;
    std::string member;

    friend bool operator==(const EnumerationValue&, const EnumerationValue&) = default;
};

struct EnumerationReferenceValue {
    UuidValue type_uuid;
    std::optional<UuidValue> value_uuid;

    friend bool operator==(const EnumerationReferenceValue&, const EnumerationReferenceValue&) = default;
};

struct LineValue {
    EnumerationValue type{"ChartLineType", "Solid"};
    std::int32_t width = 1;
    bool gap = false;
    friend bool operator==(const LineValue&, const LineValue&) = default;
};

struct PlatformTypeValue {
    std::string name;

    friend bool operator==(const PlatformTypeValue&, const PlatformTypeValue&) = default;
};

struct CompositeIdValue {
    std::int64_t object_id = 0;
    UuidValue uuid;
    bool is_null = true;

    friend bool operator==(const CompositeIdValue&, const CompositeIdValue&) = default;
};

struct CommandBarButtonRef {
    ControlRef owner;
    std::vector<std::string> path;
    std::optional<ObjectId> source{};
    std::optional<CompositeIdValue> collection_identity{};
    friend bool operator==(const CommandBarButtonRef&, const CommandBarButtonRef&) = default;
};

enum class TypeDomainTerm : std::uint8_t {
    unknown,
    list,
    boolean,
    binary,
    date,
    numeric,
    reference,
    string,
    type,
    value_list,
    value_table,
    object,
    value_tree,
};

struct NumericQualifiers {
    std::uint32_t length = 0;
    std::uint32_t precision = 0;
    bool non_negative = false;

    friend bool operator==(const NumericQualifiers&, const NumericQualifiers&) = default;
};

struct LengthQualifiers {
    std::uint32_t length = 0;
    bool variable = true;

    friend bool operator==(const LengthQualifiers&, const LengthQualifiers&) = default;
};

struct DateQualifiers {
    bool date = true;
    bool time = true;

    friend bool operator==(const DateQualifiers&, const DateQualifiers&) = default;
};

struct QualifiedName {
    std::string value;

    friend bool operator==(const QualifiedName&, const QualifiedName&) = default;
};

struct TypeDomainEntry {
    TypeDomainTerm term = TypeDomainTerm::unknown;
    std::optional<UuidValue> type_uuid;
    NumericQualifiers numeric;
    LengthQualifiers string;
    LengthQualifiers binary;
    DateQualifiers date;

    std::optional<QualifiedName> type_name;

    // Имя описывает прикладной тип; его идентичность и бинарное значение задает GUID.
    friend bool operator==(const TypeDomainEntry& a, const TypeDomainEntry& b) {
        return a.term == b.term && a.type_uuid == b.type_uuid && a.numeric == b.numeric &&
            a.string == b.string && a.binary == b.binary && a.date == b.date;
    }
};

struct TypeDomainPatternValue {
    std::vector<TypeDomainEntry> entries;

    friend bool operator==(const TypeDomainPatternValue&, const TypeDomainPatternValue&) = default;
};



using StyleReference = std::variant<std::monostate, CompositeIdValue, QualifiedName>;

enum class BorderKind : std::uint8_t {
    absolute,
    style_reference,
};

enum class ControlBorderType : std::uint8_t {
    without_border,
    single,
    double_line,
    embossed,
    indented,
    underline,
    double_underline,
    overline,
    rounded,
};

enum class BorderFamily : std::uint8_t { controls, group_box };

struct BorderValue {
    BorderKind kind = BorderKind::absolute;
    ControlBorderType border_type = ControlBorderType::without_border;
    std::uint32_t width = 0;
    StyleReference style;
    std::optional<BorderFamily> family;
    bool override_type = false;
    bool override_width = false;
    bool without_overrides = false;

    friend bool operator==(const BorderValue&, const BorderValue&) = default;
};

[[nodiscard]] bool valid_border_value(const BorderValue& value) noexcept;

enum class ColorKind : std::uint8_t {
    absolute,
    automatic,
    style_reference,
};

struct ColorValue {
    ColorKind kind = ColorKind::automatic;
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 255;
    StyleReference style;

    friend bool operator==(const ColorValue&, const ColorValue&) = default;
};

enum class FontKind : std::uint8_t {
    absolute,
    windows_font,
    style_reference,
    automatic,
};

enum class WindowsFont : std::uint8_t { default_gui, oem_fixed, ansi_fixed, ansi_variable, system };

struct FontValue {
    FontKind kind = FontKind::automatic;
    // A style font can have no assigned style.
    StyleReference style;
    std::optional<std::string> face_name;
    bool face_name_explicit = true;
    std::optional<double> height;
    bool height_explicit = true;
    std::optional<bool> bold;
    bool bold_explicit = true;
    std::optional<bool> italic;
    bool italic_explicit = true;
    std::optional<bool> underline;
    bool underline_explicit = true;
    std::optional<bool> strikeout;
    bool strikeout_explicit = true;
    double scale = 100.0;
    bool scale_override = false;
    std::optional<WindowsFont> windows_font;
    bool auto_char_set = true;
    std::uint8_t char_set = 0;
    bool char_set_override = false;
    std::uint8_t out_precision = 0;
    std::uint8_t clip_precision = 0;
    std::uint8_t quality = 0;
    std::uint8_t pitch_and_family = 0;

    friend bool operator==(const FontValue&, const FontValue&) = default;
};

enum class AccountingFieldSide : std::uint8_t { debit, credit };

struct DataPathMember {
    std::string name;
    std::optional<UuidValue> uuid;
    std::optional<TypeDomainPatternValue> type;
    std::optional<AccountingFieldSide> accounting_side;
    std::optional<std::uint32_t> dimension_number;

    [[nodiscard]] bool has_accounting_qualifiers() const noexcept {
        return accounting_side.has_value() || dimension_number.has_value();
    }

    [[nodiscard]] bool is_accounting_dimension() const noexcept {
        return name == "ExtDimension" && !uuid && !type && dimension_number && *dimension_number > 0 &&
            (accounting_side == AccountingFieldSide::debit || accounting_side == AccountingFieldSide::credit);
    }

    DataPathMember() = default;
    DataPathMember(std::string name_value) : name(std::move(name_value)) {}
    DataPathMember(const char* name_value) : name(name_value) {}
    DataPathMember(std::string name_value, std::optional<UuidValue> uuid_value,
        std::optional<TypeDomainPatternValue> type_value = {})
        : name(std::move(name_value)), uuid(std::move(uuid_value)), type(std::move(type_value)) {}

    friend bool operator==(const DataPathMember&, const DataPathMember&) = default;
};

enum class TableColumnDataRole : std::uint8_t { data_path, check_data, picture_data };

struct TableColumnLocalId {
    std::uint32_t value{};
    friend bool operator==(const TableColumnLocalId&, const TableColumnLocalId&) = default;
};

struct TableColumnDataRef {
    std::string name;
    TableColumnDataRole role = TableColumnDataRole::data_path;
    std::optional<TypeDomainPatternValue> type{};
    std::optional<TableColumnLocalId> local_id{};

    friend bool operator==(const TableColumnDataRef&, const TableColumnDataRef&) = default;
};

struct DataPath {
    std::variant<AttributeRef, ControlRef> source;
    std::vector<DataPathMember> members;
    std::optional<TableColumnDataRef> column{};

    [[nodiscard]] AttributeRef attribute() const noexcept {
        if (const auto* attribute = std::get_if<AttributeRef>(&source)) return *attribute;
        return {};
    }

    [[nodiscard]] ControlRef table() const noexcept {
        if (const auto* table = std::get_if<ControlRef>(&source)) return *table;
        return {};
    }

    friend bool operator==(const DataPath&, const DataPath&) = default;
};

struct TableEventSource {
    std::variant<FormRef, ControlRef> owner;
    std::string event;
    friend bool operator==(const TableEventSource&, const TableEventSource&) = default;
};

using TypeLinkSource = std::variant<DataPath, TableEventSource>;
inline constexpr std::string_view type_link_form_event_name = "ObjectActivationProcessing";

struct InputFieldLinks {
    std::optional<TypeLinkSource> type_link;
    std::optional<DataPath> choice_by_owner;

    [[nodiscard]] static bool has_independent_column_target(const DataPath& path) noexcept;
};

enum class PictureFormat : std::uint8_t {
    gif,
    png,
    jpeg,
    bmp,
    ico,
    tiff,
};

struct PictureAsset {
    ObjectId id{};
    std::string relative_path;
    PictureFormat format = PictureFormat::gif;
    std::vector<std::uint8_t> bytes{};
    bool transparent = false;
    std::int64_t transparent_x = -1;
    std::int64_t transparent_y = -1;
    std::optional<UuidValue> uuid = std::nullopt;
};

struct ResourcePictureRef {
    struct Fragment {
        std::int64_t x = 0;
        std::int64_t y = 0;

        friend bool operator==(const Fragment&, const Fragment&) = default;
    };

    std::string uri;
    std::optional<Fragment> fragment;

    [[nodiscard]] bool has_platform_uri() const noexcept {
        return uri.starts_with("v8res://") && uri.size() > std::string_view{"v8res://"}.size();
    }

    friend bool operator==(const ResourcePictureRef&, const ResourcePictureRef&) = default;
};

struct PictureRef {
    PictureAssetRef asset;
    std::optional<QualifiedName> standard_name = std::nullopt;
    std::optional<UuidValue> common_picture = std::nullopt;
    std::int64_t transparent_x = -1;
    std::int64_t transparent_y = -1;
    bool transparent = false;
    std::optional<ResourcePictureRef> resource = std::nullopt;

    [[nodiscard]] bool has_named_target() const noexcept {
        return standard_name || common_picture || resource;
    }

    friend bool operator==(const PictureRef&, const PictureRef&) = default;
};

struct ShortcutValue {
    std::string key = "None";
    bool alt = false;
    bool ctrl = false;
    bool shift = false;

    friend bool operator==(const ShortcutValue&, const ShortcutValue&) = default;
};

enum class CommandBarButtonKind : std::uint8_t { action, submenu, separator };
enum class CommandBarButtonOrder : std::uint8_t { none, ascending, descending };
enum class ButtonRepresentation : std::uint8_t { automatic, picture, text, picture_text };
enum class ClientInterfaceVariant : std::uint8_t { version8_0, version8_2, version8_2_ordinary_app };
enum class ClientInterfaceTheme : std::uint8_t { light, dark };
enum class CommandControlKind : std::uint8_t { from_source, button };
enum class StandardMenuCommand : std::uint8_t {
    close, save_values, restore_values, finish_editing, sort_descending, sort_ascending,
    move_down, move_up, change, delete_item, add, help, copy, select, find_in_list,
    write_and_close, back, write,
    mark_for_deletion, create_based_on, related_filter_criteria,
    register_records, set_list_filter_and_sort, sort_fields,
    filter_history, filter_list, create_initial_image,
    save_exchange_changes, read_exchange_changes, new_group,
    locate_in_tree, move_to_group, hierarchical_view,
    view_by_owner, subordinate_catalogs, set_date_range,
    search_by_number, linked_information_registers, post,
    toggle_activity, filter_by_document_kind, clear_posting,
    set_document_time, all_documents, edit_in_dialog,
    add_report_field, add_report_order, generate_report,
    report_settings, refresh, filter_by_current_value,
    disable_filter, list_settings, output_list,
    level_down, level_up, check_all,
    uncheck_all, copy_object, reread_object,
    forward,
    add_grouping, add_report_table, add_report_chart, add_nested_report, group_settings_items,
    ungroup_settings_items, add_selected_field, add_selected_fields_group,
    set_selected_field_title, add_filter_item, add_filter_group, add_user_field_case,
    add_user_field_expression, select_available_field, add_automatic_selected_field,
    add_order_item, add_automatic_order_item, open_composition_settings_wizard,
    add_grouping_field, add_automatic_grouping_field, select_all_available_fields,
    set_item_presentation, toggle_named_item_representation, edit_current_settings_item,
    edit_current_report_settings, execute_task_interactive, start_business_process,
    start_business_process_in_list, activate_business_process_interactive,
    set_business_process_time, set_task_time, open_concerned_tasks, stop_download,
};
enum class StandardMenuActionSource : std::uint8_t { form, all_sources, control, missing_control, unavailable_control };
enum class StandardMenuActionContext : std::uint8_t {
    command_bar, default_context, form, submenu, command_source, unassigned, platform_group
};
enum class PlatformCommandGroup;

struct StandardMenuAction {
    StandardMenuCommand command = StandardMenuCommand::close;
    ControlRef command_bar;
    StandardMenuActionSource source = StandardMenuActionSource::all_sources;
    StandardMenuActionContext context = StandardMenuActionContext::command_bar;
    ControlRef source_control;
    std::optional<CommandBarButtonRef> submenu = std::nullopt;
    std::optional<ObjectId> context_source = std::nullopt;
    std::optional<PlatformCommandGroup> context_group = std::nullopt;
    std::optional<DecimalValue> source_placement_priority = std::nullopt;
    bool automatic_context = true;
    friend bool operator==(const StandardMenuAction&, const StandardMenuAction&) = default;
};

struct RelatedInformationRegisterTarget {
    UuidValue reference_type;
    UuidValue dimension;
    friend bool operator==(const RelatedInformationRegisterTarget&, const RelatedInformationRegisterTarget&) = default;
};

struct CommandBarAction {
    std::string handler;
    std::string name;
    LocalizedStringValue text;
    LocalizedStringValue tooltip;
    LocalizedStringValue description;
    std::optional<RelatedInformationRegisterTarget> related_information_register = std::nullopt;
    friend bool operator==(const CommandBarAction&, const CommandBarAction&) = default;
};

struct AutomaticButtonsPlacement {
    std::optional<std::string> before_button;
    std::uint32_t additional_buttons = 0;
    friend bool operator==(const AutomaticButtonsPlacement&, const AutomaticButtonsPlacement&) = default;
};

enum class PlatformCommandGroup {
    actions,
    create_based_on,
    go_to,
    sorting,
    filter_history,
    filter_by_kind,
    document_time,
    business_process_time,
    task_time,
    add,
};

struct CommandBarButtonsState {
    bool auto_fill = false;
    std::optional<AutomaticButtonsPlacement> placement;
    std::vector<std::string> included_buttons;
    std::optional<PlatformCommandGroup> platform_group;
    friend bool operator==(const CommandBarButtonsState&, const CommandBarButtonsState&) = default;
};

enum class SubmenuGenerationContext { form, command_bar, command_source, platform_group };

struct SubmenuGeneration {
    SubmenuGenerationContext context = SubmenuGenerationContext::form;
    std::optional<ObjectId> source;
    bool automatic_context = true;
    bool standard_context = false;
    std::optional<PlatformCommandGroup> context_group;
    std::optional<PlatformCommandGroup> target_group;
    friend bool operator==(const SubmenuGeneration&, const SubmenuGeneration&) = default;
};

struct StoredDefaultAction {
    std::optional<ObjectId> command_source;
    // An empty path with selected=true stores the form's owner selection alone.
    std::vector<std::string> path;
    bool selected = false;
};

struct PropertyValue;
struct StructureEntry;
struct MapEntry;
struct ValueListItem;

struct ArrayValue {
    std::vector<PropertyValue> items;
    bool fixed = false;
    friend bool operator==(const ArrayValue&, const ArrayValue&) = default;
};

struct StructureValue {
    std::vector<StructureEntry> fields;
    bool fixed = false;
    friend bool operator==(const StructureValue&, const StructureValue&) = default;
};

struct MapValue {
    std::vector<MapEntry> entries;
    bool fixed = false;
    friend bool operator==(const MapValue&, const MapValue&);
};

struct ValueListValue {
    std::vector<ValueListItem> items;
    TypeDomainPatternValue value_type;
    std::vector<ValueListValue> available_values;
    std::optional<std::uint64_t> last_assigned_id;
    [[nodiscard]] std::int64_t effective_last_assigned_id() const;
    friend bool operator==(const ValueListValue&, const ValueListValue&);
};

class ValueListRef {
public:
    ValueListRef() = default;
    [[nodiscard]] static std::optional<ValueListRef> create(const ValueListValue& value);
    [[nodiscard]] const ValueListValue* get() const noexcept { return value_.get(); }
    [[nodiscard]] bool replace(const ValueListValue& value) const;
    friend bool operator==(const ValueListRef&, const ValueListRef&) = default;

private:
    struct ItemIdentity;
    struct IdentityState;
    friend class ValueListItemRef;
    friend class OrdinaryFormDocument;

    std::shared_ptr<ValueListValue> value_;
    std::shared_ptr<IdentityState> identity_state_;
};

class ValueListItemRef {
public:
    ValueListItemRef() = default;
    [[nodiscard]] static std::optional<ValueListItemRef> create(ValueListRef value_list, std::uint64_t id);
    [[nodiscard]] std::optional<std::uint64_t> id() const noexcept;
    [[nodiscard]] bool is_attached() const noexcept;
    [[nodiscard]] const ValueListItem* get() const noexcept;
    friend bool operator==(const ValueListItemRef& left, const ValueListItemRef& right) noexcept;

private:
    friend class OrdinaryFormDocument;
    ValueListRef value_list_;
    std::shared_ptr<ValueListRef::ItemIdentity> identity_;
};

inline constexpr std::size_t max_runtime_collection_nodes = 100000;
inline constexpr std::size_t max_runtime_collection_entries = 1000000;
enum class RuntimeCollectionKind : std::uint8_t { array, structure, map };

class RuntimeCollectionRef {
public:
    RuntimeCollectionRef() = default;
    RuntimeCollectionRef(const RuntimeCollectionRef& other);
    RuntimeCollectionRef(RuntimeCollectionRef&& other) noexcept;
    RuntimeCollectionRef& operator=(const RuntimeCollectionRef& other);
    RuntimeCollectionRef& operator=(RuntimeCollectionRef&& other) noexcept;
    ~RuntimeCollectionRef();

    [[nodiscard]] static std::optional<RuntimeCollectionRef> create(RuntimeCollectionKind kind);
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] std::optional<RuntimeCollectionKind> kind() const noexcept;
    [[nodiscard]] bool fixed() const noexcept;
    [[nodiscard]] std::optional<std::size_t> size() const noexcept;
    [[nodiscard]] std::optional<PropertyValue> at(std::size_t index) const;
    [[nodiscard]] std::optional<PropertyValue> field(std::string_view name) const;
    [[nodiscard]] std::optional<PropertyValue> find_key(const PropertyValue& key) const;
    [[nodiscard]] bool append(PropertyValue value) const;
    [[nodiscard]] bool set_at(std::size_t index, PropertyValue value) const;
    [[nodiscard]] bool set_field(std::string name, PropertyValue value) const;
    [[nodiscard]] bool set_key(PropertyValue key, PropertyValue value) const;
    [[nodiscard]] bool erase_at(std::size_t index) const;
    [[nodiscard]] bool erase_field(std::string_view name) const;
    [[nodiscard]] bool erase_key(const PropertyValue& key) const;
    [[nodiscard]] bool clear() const;
    [[nodiscard]] std::optional<RuntimeCollectionRef> fixed_copy() const;

    // A non-owning lifetime observer for bindings and resource verification.
    [[nodiscard]] std::weak_ptr<const void> observe_lifetime() const noexcept;
    friend bool operator==(const RuntimeCollectionRef& left, const RuntimeCollectionRef& right) noexcept;

private:
    struct State;
    std::shared_ptr<State> state_;
    std::uint64_t id_ = 0;
    RuntimeCollectionRef(std::shared_ptr<State> state, std::uint64_t id);
    void release() noexcept;
};

using PropertyValueVariant = std::variant<
    UndefinedValue,
    NullValue,
    bool,
    std::int64_t,
    DecimalValue,
    std::string,
    LocalizedStringValue,
    FormattedStringValue,
    DateValue,
    UuidValue,
    StyleValue,
    PlatformTypeValue,
    CompositeIdValue,
    TypeDomainPatternValue,
    EnumerationValue,
    LineValue,
    BorderValue,
    ColorValue,
    FontValue,
    PictureRef,
    ShortcutValue,
    ControlRef,
    PageRef,
    FormRef,
    AttributeRef,
    CommandRef,
    ChartAreaRef,
    ChartScaleRef,
    ChartSeriesRef,
    ChartPointRef,
    ChartTrendlinesRef,
    ChartTrendlineRef,
    ChartEquationAreaRef,
    ChartCollectionRef,
    FormItemCollectionRef,
    CommandBarButtonRef,
    ArrayValue,
    StructureValue,
    MapValue,
    ValueListValue,
    ValueListRef,
    TableColumnsRef,
    CalendarSelectedDatesRef,
    ValueListItemRef,
    RuntimeCollectionRef,
    EnumerationReferenceValue,
    MissingActionSource>;

struct PropertyValue : PropertyValueVariant {
    using Variant = PropertyValueVariant;
    using Variant::Variant;
    using Variant::operator=;
};

// These properties belong to the action referenced by a button. The button's
// text, display and placement properties are independent of this record.
struct CommandBarButtonActionState {
    std::optional<PropertyValue> explanation;
    std::optional<PropertyValue> tooltip;
    ShortcutValue shortcut{};
    std::optional<PictureRef> picture;
    bool clear_picture = false;
    std::optional<CommandBarAction> action;
    std::optional<StandardMenuAction> standard_action;
    std::optional<std::string> missing_local_command;
    std::optional<CompositeIdValue> menu_reference;
    ClientInterfaceVariant client_interface_variant = ClientInterfaceVariant::version8_2_ordinary_app;
    std::optional<ClientInterfaceTheme> client_interface_theme;
    friend bool operator==(const CommandBarButtonActionState&, const CommandBarButtonActionState&) = default;
};

struct CommandBarActionLink {
    enum class Role { definition, reference };
    std::string name;
    Role role;
    friend bool operator==(const CommandBarActionLink&, const CommandBarActionLink&) = default;
};

struct CommandBarButton : CommandBarButtonActionState {
    std::string name;
    CommandBarButtonKind type = CommandBarButtonKind::action;
    CommandBarButtonOrder order = CommandBarButtonOrder::none;
    std::optional<PropertyValue> text;
    LocalizedStringValue automatic_text;
    bool enabled = true;
    bool checked = false;
    bool changes_data = false;
    ButtonRepresentation representation = ButtonRepresentation::automatic;
    std::vector<CommandBarButton> buttons;
    CommandBarButtonsState buttons_state;
    std::optional<ObjectId> command_source;
    std::optional<SubmenuGeneration> generation;
    std::optional<CommandBarActionLink> action_link;
    std::optional<CompositeIdValue> command_identity;
    std::uint64_t automatic_insertion_locks = 1;
    DecimalValue placement_priority{"100"};
    bool default_button = false;
    CommandControlKind command_control_kind = CommandControlKind::from_source;
    friend bool operator==(const CommandBarButton&, const CommandBarButton&) = default;
};

struct CommandSource {
    ObjectId id;
    std::vector<CommandBarButton> buttons;
    CommandBarButtonsState buttons_state;
    bool standard_context = false;
};

struct StructureEntry {
    std::string name;
    PropertyValue value;
    friend bool operator==(const StructureEntry&, const StructureEntry&) = default;
};

struct MapEntry {
    PropertyValue key;
    PropertyValue value;
    friend bool operator==(const MapEntry&, const MapEntry&) = default;
};

struct ValueListItem {
    std::uint64_t id = 0;
    PropertyValue value{UndefinedValue{}};
    PropertyValue presentation{std::string{}};
    bool checked = false;
    std::optional<PictureRef> picture;
    friend bool operator==(const ValueListItem&, const ValueListItem&) = default;
};

inline constexpr std::size_t max_typed_value_depth = 64;
inline constexpr std::size_t max_typed_value_nodes = 1000000;

struct TypedValueBudget {
    std::size_t nodes = 0;
};

[[nodiscard]] bool validate_typed_value(const PropertyValue& value, TypedValueBudget& budget) noexcept;
[[nodiscard]] std::optional<std::string> typed_map_key(const PropertyValue& value);

enum class RuntimeValueValidation : std::uint8_t { valid, invalid, unsupported };
[[nodiscard]] RuntimeValueValidation validate_runtime_value(const PropertyValue& value) noexcept;

struct PropertyEntry {
    PropertyId id{};
    PropertyState state = PropertyState::explicit_value;
    PropertyValue value{false};

    friend bool operator==(const PropertyEntry&, const PropertyEntry&) = default;
};

class PropertySet {
public:
    friend bool operator==(const PropertySet&, const PropertySet&) = default;
    [[nodiscard]] const PropertyEntry* find(PropertyId id) const noexcept;
    [[nodiscard]] PropertyEntry* find(PropertyId id) noexcept;
    [[nodiscard]] bool contains(PropertyId id) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;

    void set_explicit(PropertyId id, PropertyValue value);
    bool unset(PropertyId id);
    void clear() noexcept;

    template <typename Visitor>
    void for_each_explicit(Visitor&& visitor) const {
        for (const auto& [id, entry] : entries_) {
            static_cast<void>(id);
            std::invoke(visitor, entry);
        }
    }

private:
    std::unordered_map<PropertyId, PropertyEntry, PropertyIdHash> entries_;
};

enum class PropertyReadStatus : std::uint8_t {
    explicit_value,
    proven_default,
    unknown_default,
    no_default,
    write_only,
    unknown_owner,
    unknown_property,
    unsupported_surface,
    computed_value,
};

struct PropertyReadResult {
    PropertyReadStatus status = PropertyReadStatus::unknown_property;
    std::optional<PropertyValue> value;
};

enum class PropertyMutationStatus : std::uint8_t {
    applied,
    applied_runtime_only,
    applied_unclassified_storage,
    reset,
    reset_runtime_only,
    reset_unclassified_storage,
    unknown_owner,
    unknown_property,
    unsupported_surface,
    read_only,
    unknown_access,
    invalid_value,
    invalid_reference,
    resource_limit,
    forbidden_after_opening_started,
    window_state_disallowed_after_assignment,
    window_join_disallowed_after_assignment,
    window_requires_connectable_after_assignment,
};

enum class BindingCoordinate : std::uint8_t {
    left,
    top,
    right,
    bottom,
    vertical_center,
    horizontal_center,
};

enum class BindingDimension : std::uint8_t {
    width,
    height,
    minimum_width,
    minimum_height,
    stretch,
};

struct AnchorBindingTarget {
    // An absent target denotes the current Form.
    std::optional<ControlRef> target;
    BindingCoordinate coordinate = BindingCoordinate::left;
    Property<std::int32_t> offset{0};
};

struct AnchorBinding {
    BindingCoordinate coordinate = BindingCoordinate::left;
    // An absent target denotes the current Form.
    std::optional<ControlRef> target;
    Property<std::int32_t> offset{0};
    BindingCoordinate target_coordinate = BindingCoordinate::left;
    std::optional<AnchorBindingTarget> proportional;
};

struct DimensionBinding {
    BindingDimension dimension = BindingDimension::width;
    Property<std::int32_t> value{0};
};

struct Bindings {
    std::vector<AnchorBinding> anchors;
    std::vector<DimensionBinding> dimensions;
    Property<bool> manual_horizontal{false};
    Property<bool> manual_vertical{false};
};

struct SpreadsheetDrawingAnchor final {
    std::uint32_t row{};
    std::uint32_t column{};
    std::int32_t row_offset{};
    std::int32_t column_offset{};
    friend bool operator==(const SpreadsheetDrawingAnchor&, const SpreadsheetDrawingAnchor&) = default;
};
struct SpreadsheetPosition final {
    SpreadsheetDrawingAnchor begin;
    SpreadsheetDrawingAnchor end;
    std::uint64_t drawing_id{};
    bool embedded_into_cell{};
};

struct Position {
    Property<std::optional<bool>> default_control{std::nullopt};
    Property<std::int32_t> left{0};
    Property<std::int32_t> top{0};
    Property<std::int32_t> width{0};
    Property<std::int32_t> height{0};
    Property<bool> visible{true};
    Property<std::optional<std::int32_t>> tab_order{std::nullopt};
    Property<std::optional<std::int32_t>> z_order{std::nullopt};
    Property<std::optional<EnumerationValue>> collapse{std::nullopt};
    Bindings bindings;
    std::optional<SpreadsheetPosition> spreadsheet;
};

enum class AttributeType : std::uint8_t {
    boolean,
    number,
    string,
    date,
    picture,
    object,
};

struct Attribute {
    ObjectId id{};
    std::string name;
    TypeDomainPatternValue type;
    Property<bool> main{false};
    Property<bool> stored_data{false};
    Property<bool> keep_on_unbind{false};
};

struct Command {
    ObjectId id{};
    std::string name;
    std::string handler;
    Property<LocalizedStringValue> title{LocalizedStringValue{}};
    Property<bool> changes_data{false};
    Property<std::optional<PictureRef>> picture{std::nullopt};
};

struct TableColumnControlRef {
    ControlRef table;
    std::string column;
    std::optional<TableColumnLocalId> local_id{};
    friend bool operator==(const TableColumnControlRef&, const TableColumnControlRef&) = default;
};
struct FormPanelRef {
    FormRef form;
    friend bool operator==(const FormPanelRef&, const FormPanelRef&) = default;
};
using EventOwner = std::variant<FormRef, ControlRef, TableColumnControlRef, FormPanelRef>;

struct EventActionMetadata {
    std::string name;
    LocalizedStringValue text;
    LocalizedStringValue tooltip;
    LocalizedStringValue description;
    friend bool operator==(const EventActionMetadata&, const EventActionMetadata&) = default;
};

struct Event {
    ObjectId id{};
    std::string name;
    std::string handler;
    EventOwner owner{FormRef{}};
    std::optional<EventActionMetadata> action_metadata = std::nullopt;
    std::optional<StandardMenuAction> standard_action = std::nullopt;
};

enum class ControlKind : std::uint8_t {
    panel,
    command_bar,
    button,
    picture_decoration,
    check_box,
    choice_field,
    radio_button,
    input_field,
    usual_group,
    splitter,
    chart,
    pivot_chart,
    gantt_chart,
    dendrogram,
    html_document_field,
    list_box,
    progress_bar,
    track_bar,
    calendar_field,
    text_document_field,
    geographical_schema_field,
    graphical_schema_field,
    table,
    spreadsheet_document_field,
    label_decoration,
    active_x_control,
    count,
};

inline constexpr std::size_t control_kind_count =
    static_cast<std::size_t>(ControlKind::count);

template <ControlKind Kind>
struct TypedControlPayload {
    static constexpr ControlKind kind = Kind;
    PropertySet properties;
    friend bool operator==(const TypedControlPayload&, const TypedControlPayload&) = default;
};

enum class LevelLineOrientation : std::uint8_t { horizontal, vertical };

struct LevelLine {
    LevelLineOrientation orientation = LevelLineOrientation::horizontal;
    std::int32_t coordinate = 0;
};

struct PanelPayload final : TypedControlPayload<ControlKind::panel> {
    std::optional<PageRef> current_page;
    std::vector<LevelLine> level_lines;
    // Focus references with no selectable child in this owner's group.
    std::optional<ControlRef> unavailable_default_control;
};
struct CommandBarPayload final : TypedControlPayload<ControlKind::command_bar> {
    std::vector<CommandBarButton> buttons;
    CommandBarButtonsState buttons_state;
    std::vector<CommandSource> command_sources;
    std::optional<StoredDefaultAction> stored_default_action;
    bool own_command_collection = false;
};
struct ButtonPayload final : TypedControlPayload<ControlKind::button> {
    std::vector<CommandBarButton> buttons;
    CommandBarButtonsState buttons_state;
};
struct PictureDecorationPayload final
    : TypedControlPayload<ControlKind::picture_decoration> {};
struct CheckBoxPayload final : TypedControlPayload<ControlKind::check_box> {};
struct ChoiceFieldItem {
    std::uint32_t id = 0;
    PropertyValue value{UndefinedValue{}};
    LocalizedStringValue presentation;
};
struct ChoiceFieldList {
    std::vector<ChoiceFieldItem> items;
    std::int32_t value_column_width = 10;
    std::int32_t presentation_column_width = 10;
    std::optional<std::uint32_t> last_assigned_id;
};
struct ChoiceFieldPayload final : TypedControlPayload<ControlKind::choice_field> {
    std::optional<ChoiceFieldList> choices;
};
struct RadioButtonPayload final : TypedControlPayload<ControlKind::radio_button> {};
enum class InputFieldExtensionKind : std::uint8_t {
    catalog,
    chart_of_accounts,
    chart_of_characteristic_types,
    enumeration,
    document,
    type_description,
    data_composition_field,
    data_composition_appearance_fields,
    data_exchange_endpoint,
    calculation_kind,
    business_process_task,
    business_process_route_point,
    data_composition_filter,
    data_composition_parameters,
    business_process,
    value_list,
    system_enumeration,
    standard_period,
    standard_beginning_date,
    color,
    font,
    report_builder_filter,
    report_builder_appearance_areas,
    report_builder_appearance,
};
struct InputFieldExtension {
    InputFieldExtensionKind kind;
    PropertySet properties;

    InputFieldExtension(InputFieldExtensionKind kind) : kind(kind) {}
    friend bool operator==(const InputFieldExtension&, const InputFieldExtension&) = default;
};
using InputFieldExtensions = std::vector<InputFieldExtension>;
struct ScalarControllerPlacement {
    std::optional<InputFieldExtensionKind> after;
    PropertySet field_settings{};
    std::optional<NumericQualifiers> input_qualifiers{};
    std::string mask{};
    friend bool operator==(const ScalarControllerPlacement&, const ScalarControllerPlacement&) = default;
};
[[nodiscard]] inline bool has_input_field_extension(
    const InputFieldExtensions& extensions, InputFieldExtensionKind kind) noexcept {
    return std::ranges::find(extensions, kind, &InputFieldExtension::kind) != extensions.end();
}
[[nodiscard]] inline std::optional<InputFieldExtensionKind> default_scalar_controller_anchor(
    const InputFieldExtensions& extensions) noexcept {
    if (has_input_field_extension(extensions, InputFieldExtensionKind::data_composition_field))
        return InputFieldExtensionKind::data_composition_field;
    return std::nullopt;
}
[[nodiscard]] bool input_field_defined_type_value_list(const TypeDomainPatternValue& type,
    const ::oof::MetadataContext* metadata) noexcept;
[[nodiscard]] bool input_field_type_has_scalar(const TypeDomainPatternValue& type,
    const ::oof::MetadataContext* metadata = nullptr, bool allow_unresolved_nominal = false) noexcept;
[[nodiscard]] bool input_field_reference_type_compatible(
    const TypeDomainPatternValue& type,
    const InputFieldExtensions& extensions = {},
    bool allow_string_context = true,
    const ::oof::MetadataContext* metadata = nullptr
) noexcept;
[[nodiscard]] bool input_field_has_default_system_enum(const TypeDomainPatternValue& type) noexcept;
[[nodiscard]] bool input_field_list_choice_type_compatible(const TypeDomainPatternValue& type) noexcept;
[[nodiscard]] bool input_field_has_independent_text_length(const TypeDomainPatternValue& type) noexcept;
[[nodiscard]] std::uint32_t input_field_default_text_length(const TypeDomainPatternValue& type, bool has_mask = false) noexcept;
[[nodiscard]] NumericQualifiers input_field_default_qualifiers(const TypeDomainPatternValue& type, bool has_mask = false) noexcept;
[[nodiscard]] bool table_column_supports_input_qualifiers(const TypeDomainPatternValue& type) noexcept;
[[nodiscard]] NumericQualifiers spreadsheet_cell_default_input_qualifiers(
    const TypeDomainPatternValue& type, bool has_mask) noexcept;

struct InputFieldPayload final : TypedControlPayload<ControlKind::input_field> {
    InputFieldExtensions extensions;
    InputFieldLinks links{};
    std::optional<ScalarControllerPlacement> scalar_controller;
};
struct UsualGroupPayload final : TypedControlPayload<ControlKind::usual_group> {};
struct SplitterPayload final : TypedControlPayload<ControlKind::splitter> {};
struct ChartTrendline {
    ObjectId id{};
    PropertySet properties;
    PropertySet equation_area;
    friend bool operator==(const ChartTrendline&, const ChartTrendline&) = default;
};

struct ChartSeries {
    ObjectId id{};
    PropertyValue text{std::string{}};
    ColorValue color;
    EnumerationValue marker{"ChartMarkerType", "Auto"};
    PropertyValue value{UndefinedValue{}};
    PropertySet properties;
    std::vector<ChartTrendline> trendlines;
    std::uint64_t next_trendline_id = 1;
    bool automatic_text = false;
    friend bool operator==(const ChartSeries&, const ChartSeries&) = default;
};

struct ChartPoint {
    ObjectId id{};
    PropertyValue text{std::string{}};
    ColorValue color;
    PropertyValue value{UndefinedValue{}};
    std::variant<UndefinedValue, LineValue> line{LineValue{{"ChartLineType", "Solid"}, 2, false}};
    EnumerationValue marker{"ChartMarkerType", "Auto"};
    bool automatic_text = false;
    bool separate = false;
    friend bool operator==(const ChartPoint&, const ChartPoint&) = default;
};

struct ChartGaugeQualityBand {
    DecimalValue begin{"0"};
    DecimalValue end{"10"};
    ColorValue back_color{ColorKind::absolute, 50, 205, 50, 255, std::monostate{}};
    PropertyValue text{std::string{}};
    PropertyValue tool_tip{std::string{}};

    friend bool operator==(const ChartGaugeQualityBand&, const ChartGaugeQualityBand&) = default;
};

[[nodiscard]] bool valid_chart_gauge_quality_band_range(const DecimalValue& begin, const DecimalValue& end) noexcept;

struct ChartValue {
    ObjectId series_ref{};
    ObjectId point_ref{};
    PropertyValue value{DecimalValue{}};
    std::string tooltip{};
    PropertyValue details{UndefinedValue{}};
    friend bool operator==(const ChartValue&, const ChartValue&) = default;
};

struct ChartSummarySeries {
    std::optional<PropertyValue> text;
    PropertyValue value{UndefinedValue{}};
    ColorValue color;
    EnumerationValue marker{"ChartMarkerType", "Auto"};
    PropertySet properties;
    std::vector<ChartTrendline> trendlines;
    std::uint64_t next_trendline_id = 1;
    friend bool operator==(const ChartSummarySeries&, const ChartSummarySeries&) = default;
};

struct ChartScale {
    std::optional<PropertyValue> scale_step;
    std::optional<PropertyValue> title_text;
    std::optional<PropertyValue> label_format;
    PropertySet properties;
    friend bool operator==(const ChartScale& left, const ChartScale& right) {
        if (left.scale_step != right.scale_step || left.title_text != right.title_text ||
            left.label_format != right.label_format || left.properties.size() != right.properties.size()) return false;
        bool equal = true;
        left.properties.for_each_explicit([&](const PropertyEntry& entry) {
            const auto* other = right.properties.find(entry.id);
            if (!other || entry.value != other->value) equal = false;
        });
        return equal;
    }
};

struct ChartArea {
    ChartScale points_scale;
    ChartScale values_scale;
    ChartScale additional_values_scale;
    ChartScale series_scale;
    std::string placement{"Auto"};
    DecimalValue left{"0"};
    DecimalValue top{"0"};
    DecimalValue right{"1"};
    DecimalValue bottom{"1"};
    std::array<bool, 5> explicit_geometry{};
    std::optional<bool> transparent;
    std::optional<bool> scrolling;
    std::optional<bool> show_data_table;
    std::optional<bool> show_scales;
    std::optional<bool> vertical_lines_data_table;
    std::optional<bool> horizontal_lines_in_data_table;
    std::optional<bool> keys_in_data_table;
    std::optional<bool> initialized;
    std::optional<ColorValue> back_color;
    std::optional<ColorValue> border_color;
    std::optional<ColorValue> text_color;
    std::optional<ColorValue> surface_color;
    std::optional<ColorValue> scale_color;
    std::optional<BorderValue> border;
    std::optional<FontValue> font;
    std::optional<LineValue> scale_lines;
    std::optional<PropertyValue> data_table_format;
    std::optional<EnumerationValue> align_data_table;
    std::optional<EnumerationValue> radar_chart_scale_type;

    friend bool operator==(const ChartArea&, const ChartArea&) = default;
};

enum class ChartDataMode : std::uint8_t { sample, explicit_values, source };

struct ChartPayload final : TypedControlPayload<ControlKind::chart> {
    std::optional<ChartArea> plot_area;
    std::optional<ChartArea> legend_area;
    std::optional<ChartArea> title_area;
    ChartSummarySeries summary_series;
    bool series_design = true;
    bool points_design = true;
    std::optional<ChartDataMode> data_mode;
    std::string data_source_description;
    std::optional<std::uint64_t> last_series_id;
    std::optional<std::uint64_t> last_point_id;
    std::vector<ChartSeries> series;
    std::vector<ChartPoint> points;
    std::vector<ChartGaugeQualityBand> gauge_quality_bands;
    std::vector<ChartValue> values;

    void use_automatic_series(std::size_t count);
    void use_automatic_points(std::size_t count);
    friend bool operator==(const ChartPayload&, const ChartPayload&) = default;
};
struct PivotChartPayload final : TypedControlPayload<ControlKind::pivot_chart> {
    std::optional<ChartPayload> chart;
};
struct GanttSeries {
    ObjectId id;
    std::string value;
    std::string text;
    std::optional<ColorValue> color;

    friend bool operator==(const GanttSeries&, const GanttSeries&) = default;
};

struct GanttPoint {
    ObjectId id;
    std::string value;
    std::string text;
    std::optional<ColorValue> color;

    friend bool operator==(const GanttPoint&, const GanttPoint&) = default;
};

struct GanttInterval {
    ObjectId point_ref;
    ObjectId series_ref;
    DateValue start_date;
    DateValue end_date;
    std::string text;

    friend bool operator==(const GanttInterval&, const GanttInterval&) = default;
};

struct GanttTimeScaleLevel {
    std::string unit;
    std::uint32_t interval = 1;
    bool show = true;
    LineValue line;
    ColorValue scale_color;
    std::string day_format;
    PropertyValue format{std::string{}};
    ColorValue back_color;
    ColorValue text_color;
    bool show_periodical_labels = true;
    friend bool operator==(const GanttTimeScaleLevel&, const GanttTimeScaleLevel&) = default;
};

struct GanttTimeScale {
    std::string placement;
    std::vector<GanttTimeScaleLevel> levels;
    bool transparent = false;
    ColorValue back_color;
    ColorValue text_color;
    std::int32_t current_level = 0;
    friend bool operator==(const GanttTimeScale&, const GanttTimeScale&) = default;
};

struct GanttDimensionSettings {
    bool auto_text = true;
    bool use_values_reverse_behavior = false;
    friend bool operator==(const GanttDimensionSettings&, const GanttDimensionSettings&) = default;
};

struct GanttChartPayload final : TypedControlPayload<ControlKind::gantt_chart> {
    std::vector<GanttSeries> series;
    std::vector<GanttPoint> points;
    std::vector<GanttInterval> intervals;
    GanttDimensionSettings series_settings;
    GanttDimensionSettings point_settings;
    std::optional<GanttTimeScale> time_scale;
    // Агрегированный Chart сохраняется платформой через собственный Load/Save.
    // BackColor и события принадлежат интерфейсу владельца.
    std::optional<ChartPayload> chart;
};
struct DendrogramItem {
    std::string value;
    LocalizedStringValue text;

    friend bool operator==(const DendrogramItem&, const DendrogramItem&) = default;
};

struct DendrogramLink {
    std::string first_item;
    std::string second_item;
    LocalizedStringValue title;
    DecimalValue distance{"0"};

    friend bool operator==(const DendrogramLink&, const DendrogramLink&) = default;
};

struct DendrogramPayload final : TypedControlPayload<ControlKind::dendrogram> {
    std::vector<DendrogramItem> items;
    std::vector<DendrogramLink> links;
    std::optional<ChartPayload> chart;
};
struct HtmlDocumentFieldPayload final
    : TypedControlPayload<ControlKind::html_document_field> {};
struct ListBoxPayload final : TypedControlPayload<ControlKind::list_box> {};
struct ProgressBarPayload final : TypedControlPayload<ControlKind::progress_bar> {};
struct TrackBarPayload final : TypedControlPayload<ControlKind::track_bar> {};
struct CalendarFieldPayload final : TypedControlPayload<ControlKind::calendar_field> {};
struct TextDocumentFieldPayload final
    : TypedControlPayload<ControlKind::text_document_field> {};
struct GeographicalSchema {
    bool show_title = true;
    bool show_legend = true;
    std::int64_t legend_left = 75;
    std::int64_t legend_top = 5;
    std::int64_t drawing_right = 25;
    std::int64_t drawing_top = 5;

    friend bool operator==(const GeographicalSchema&, const GeographicalSchema&) = default;
};

struct GeographicalSchemaFieldPayload final : TypedControlPayload<ControlKind::geographical_schema_field> {
    GeographicalSchema geographical_schema;
};
enum class GraphicalSchemaGridDrawMode : std::uint8_t { none, dots, chess, lines };

inline constexpr std::array<std::string_view, 4> graphical_schema_grid_draw_mode_names{
    "None", "Dots", "Chess", "Lines"};

enum class GraphicalSchemaPictureLocation { left, top, right, bottom, center };
enum class GraphicalSchemaPictureSize { real_size, stretch, proportionally, tile, auto_size };
enum class GraphicalSchemaArrowStyle { none, filled, blank };
enum class GraphicalSchemaSide { left, top, right, bottom, center };
enum class GraphicalSchemaShape {
    none, file, folder, right_arrow, left_arrow, up_arrow, down_arrow, left_right_arrow,
    up_down_arrow, vertical_brackets, document, block, horizontal_brackets, ellipse
};

inline constexpr std::array<std::string_view, 5> graphical_schema_side_names{
    "Left", "Top", "Right", "Bottom", "Center"};
inline constexpr std::array<std::string_view, 5> graphical_schema_picture_size_names{
    "RealSize", "Stretch", "Proportionally", "Tile", "AutoSize"};
inline constexpr std::array<std::string_view, 3> graphical_schema_arrow_names{"None", "Filled", "Blank"};
inline constexpr std::array<std::string_view, 14> graphical_schema_shape_names{
    "None", "File", "Folder", "RightArrow", "LeftArrow", "UpArrow", "DownArrow", "LeftRightArrow",
    "UpDownArrow", "VerticalBrackets", "Document", "Block", "HorizontalBrackets", "Ellipse"};

struct GraphicalSchemaPoint {
    std::int32_t x{};
    std::int32_t y{};
    friend bool operator==(const GraphicalSchemaPoint&, const GraphicalSchemaPoint&) = default;
};

struct GraphicalSchemaDecoration {
    GraphicalSchemaPoint top_left;
    GraphicalSchemaPoint bottom_right;
    GraphicalSchemaShape shape = GraphicalSchemaShape::block;
    GraphicalSchemaPictureSize picture_size = GraphicalSchemaPictureSize::auto_size;
    std::optional<PictureRef> picture;
    friend bool operator==(const GraphicalSchemaDecoration&, const GraphicalSchemaDecoration&) = default;
};

struct GraphicalSchemaConnector {
    bool decorative = false;
    std::int32_t begin_item_id{};
    std::int32_t end_item_id{};
    std::optional<GraphicalSchemaSide> begin_side;
    std::optional<GraphicalSchemaSide> end_side;
    GraphicalSchemaArrowStyle begin_arrow = GraphicalSchemaArrowStyle::none;
    GraphicalSchemaArrowStyle end_arrow = GraphicalSchemaArrowStyle::filled;
    std::vector<GraphicalSchemaPoint> points;
    LineValue line{{"ConnectorLineType", "Solid"}, 1, false};
    friend bool operator==(const GraphicalSchemaConnector&, const GraphicalSchemaConnector&) = default;
};

struct GraphicalSchemaItem {
    std::int32_t id{};
    LocalizedStringValue title;
    std::string code;
    std::int32_t tab_order = -1;
    std::int32_t z_order{};
    ColorValue back_color;
    ColorValue text_color{ColorKind::style_reference, 0, 0, 0, 255, QualifiedName{"StyleColors.FormTextColor"}};
    ColorValue line_color{ColorKind::style_reference, 0, 0, 0, 255, QualifiedName{"StyleColors.BorderColor"}};
    FontValue font;
    LocalizedStringValue tool_tip;
    GraphicalSchemaPictureLocation picture_location = GraphicalSchemaPictureLocation::left;
    bool transparent = false;
    std::int32_t group_num{};
    std::variant<GraphicalSchemaDecoration, GraphicalSchemaConnector> geometry;
    friend bool operator==(const GraphicalSchemaItem&, const GraphicalSchemaItem&) = default;
};

struct GraphicalSchema {
    ColorValue back_color{ColorKind::style_reference, 0, 0, 0, 255, QualifiedName{"StyleColors.FieldBackColor"}};
    bool grid_enabled = true;
    std::int32_t grid_horizontal_step = 20;
    std::int32_t grid_vertical_step = 20;
    GraphicalSchemaGridDrawMode draw_grid_mode = GraphicalSchemaGridDrawMode::lines;
    std::vector<GraphicalSchemaItem> items;
    std::int64_t last_assigned_id{};

    friend bool operator==(const GraphicalSchema&, const GraphicalSchema&) = default;
};

struct GraphicalSchemaFieldPayload final : TypedControlPayload<ControlKind::graphical_schema_field> {
    GraphicalSchema graphical_schema;
};
struct SpreadsheetDocumentFormat final {
    PropertySet properties;
    friend bool operator==(const SpreadsheetDocumentFormat&, const SpreadsheetDocumentFormat&) = default;
};
struct SpreadsheetRange final {
    std::uint32_t first_row{};
    std::uint32_t first_column{};
    std::uint32_t last_row{};
    std::uint32_t last_column{};
    std::optional<UuidValue> column_set;
    friend bool operator==(const SpreadsheetRange&, const SpreadsheetRange&) = default;
};
enum class SpreadsheetAreaKind { table, rows, columns, rectangle };
struct SpreadsheetArea final {
    SpreadsheetAreaKind kind = SpreadsheetAreaKind::rectangle;
    SpreadsheetRange range;
    friend bool operator==(const SpreadsheetArea&, const SpreadsheetArea&) = default;
};
using SpreadsheetViewSelection = SpreadsheetArea;

struct SpreadsheetPrintSpan final {
    std::uint32_t first{};
    std::uint32_t count{};
};
struct SpreadsheetPrintColumnSetRef final {
    // An explicit reference without a UUID selects the main set.
    std::optional<UuidValue> uuid;
};
struct SpreadsheetPrintLayout final {
    std::optional<SpreadsheetArea> area;
    std::optional<SpreadsheetPrintSpan> repeat_rows;
    std::optional<SpreadsheetPrintSpan> repeat_columns;
    std::optional<SpreadsheetPrintColumnSetRef> repeat_column_set;
};
struct SpreadsheetViewSettings final {
    SpreadsheetViewSettings() = default;
    explicit SpreadsheetViewSettings(std::string_view language) : current_language(language) {}
    std::int64_t current_column{};
    std::int64_t current_row{};
    std::int64_t scale = 100;
    std::int64_t fixed_column{};
    std::int64_t fixed_column_row{};
    std::int64_t fixed_row{};
    std::int64_t fixation_point_column{};
    std::int64_t fixation_point_row{};
    std::int64_t top_fixation_point_column{};
    std::int64_t top_fixation_point_row{};
    std::int64_t screen_begin_point_column{};
    std::int64_t screen_begin_point_row{};
    // The field gets these five display options from its authoring properties.
    bool show_grid = true;
    bool show_headers = true;
    bool show_groups = true;
    bool show_groups_text = true;
    bool black_and_white{};
    bool show_names{};
    bool show_page_breaks{};
    bool show_named_rows_and_columns{};
    bool show_named_rows_and_columns_text{};
    bool show_comments{};
    std::string current_language;
    std::vector<SpreadsheetViewSelection> selection;
    std::vector<std::uint64_t> selected_drawings;
    friend bool operator==(const SpreadsheetViewSettings&, const SpreadsheetViewSettings&) = default;
};
enum class SpreadsheetDrawingKind { line, rectangle, text, object, picture, ellipse, group, comment, chart };
struct SpreadsheetDrawing final {
    std::uint32_t id{};
    SpreadsheetDrawingKind kind = SpreadsheetDrawingKind::line;
    SpreadsheetDrawingAnchor begin;
    SpreadsheetDrawingAnchor end;
    SpreadsheetDocumentFormat format;
    std::optional<PropertyValue> text;
    std::optional<PropertyValue> value;
    std::optional<std::string> detail_parameter;
    std::optional<PictureRef> picture;
    std::string picture_size = "Stretch";
    bool auto_size = false;
    std::vector<SpreadsheetDrawing> drawings;
    std::optional<ChartPayload> chart;
    friend bool operator==(const SpreadsheetDrawing&, const SpreadsheetDrawing&) = default;
};
template <class Drawings, class Visitor>
void visit_spreadsheet_drawings(Drawings& drawings, const Visitor& visitor) {
    for (auto& drawing : drawings) {
        visitor(drawing);
        visit_spreadsheet_drawings(drawing.drawings, visitor);
    }
}
struct SpreadsheetNamedItem final {
    std::string name;
    std::variant<SpreadsheetRange, std::uint32_t> target;
    bool design_only_area = false;
};

struct SpreadsheetEmbeddedTable final {
    std::string area_name;
    std::string name;
    PropertySet pivot_table;
};
struct SpreadsheetDocumentRow final {
    std::uint32_t index{};
    SpreadsheetDocumentFormat format;
    friend bool operator==(const SpreadsheetDocumentRow&, const SpreadsheetDocumentRow&) = default;
};
struct SpreadsheetDocumentColumn final {
    std::uint32_t index{};
    SpreadsheetDocumentFormat format;
    friend bool operator==(const SpreadsheetDocumentColumn&, const SpreadsheetDocumentColumn&) = default;
};
struct SpreadsheetDocumentColumnSet final {
    UuidValue uuid;
    std::uint32_t width{};
    SpreadsheetDocumentFormat default_column_format;
    std::vector<SpreadsheetDocumentColumn> columns;
    friend bool operator==(const SpreadsheetDocumentColumnSet&, const SpreadsheetDocumentColumnSet&) = default;
};
struct SpreadsheetDocumentRowColumnSetRef final {
    std::uint32_t row{};
    UuidValue column_set_uuid;
    friend bool operator==(const SpreadsheetDocumentRowColumnSetRef&, const SpreadsheetDocumentRowColumnSetRef&) = default;
};
struct SpreadsheetDocumentHorizontalPageBreak final {
    std::int32_t position{};
    std::optional<UuidValue> column_set_uuid;
    friend bool operator==(const SpreadsheetDocumentHorizontalPageBreak&, const SpreadsheetDocumentHorizontalPageBreak&) = default;
};
struct SpreadsheetDocumentCellValue final {
    TypeDomainPatternValue type;
    PropertyValue value;

    friend bool operator==(const SpreadsheetDocumentCellValue&, const SpreadsheetDocumentCellValue&) = default;
};
struct SpreadsheetCellEditorEvent final {
    std::string name;
    std::string handler;
    std::optional<EventActionMetadata> action_metadata;
    friend bool operator==(const SpreadsheetCellEditorEvent&, const SpreadsheetCellEditorEvent&) = default;
};

struct SpreadsheetDocumentCellControl final {
    ControlKind kind = ControlKind::input_field;
    PropertySet properties;
    std::vector<SpreadsheetCellEditorEvent> events;
    std::optional<ValueListValue> choices;
    std::optional<ScalarControllerPlacement> scalar_controller{};

    friend bool operator==(const SpreadsheetDocumentCellControl& left,
                           const SpreadsheetDocumentCellControl& right) {
        if (left.kind != right.kind || left.properties.size() != right.properties.size() ||
            left.events != right.events || left.choices != right.choices ||
            left.scalar_controller != right.scalar_controller) return false;
        bool equal = true;
        left.properties.for_each_explicit([&](const PropertyEntry& entry) {
            const auto* other = right.properties.find(entry.id);
            if (other == nullptr || *other != entry) equal = false;
        });
        return equal;
    }
};
class SpreadsheetCellNote final {
public:
    struct Contents final {
        PropertyValue text{std::string{}};
        std::optional<SpreadsheetDrawing> drawing;
        friend bool operator==(const Contents&, const Contents&) = default;
    };

    SpreadsheetCellNote() = default;
    SpreadsheetCellNote(const SpreadsheetCellNote& other);
    SpreadsheetCellNote& operator=(const SpreadsheetCellNote& other);
    SpreadsheetCellNote(SpreadsheetCellNote&&) noexcept = default;
    SpreadsheetCellNote& operator=(SpreadsheetCellNote&&) noexcept = default;

    void emplace() { contents_ = std::make_unique<Contents>(); }
    [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(contents_); }
    [[nodiscard]] Contents* operator->() noexcept { return contents_.get(); }
    [[nodiscard]] const Contents* operator->() const noexcept { return contents_.get(); }
    friend bool operator==(const SpreadsheetCellNote& left, const SpreadsheetCellNote& right) {
        if (!left || !right) return !left && !right;
        return *left.contents_ == *right.contents_;
    }

private:
    std::unique_ptr<Contents> contents_;
};
struct SpreadsheetDocumentCell final {
    std::uint32_t row{};
    std::uint32_t column{};
    PropertyValue text{std::string{}};
    std::optional<SpreadsheetDocumentCellValue> typed_value;
    std::optional<SpreadsheetDocumentCellControl> control{};
    SpreadsheetDocumentFormat format{};
    std::optional<std::string> detail_parameter{};
    bool text_present = true;
    SpreadsheetCellNote note{};
    friend bool operator==(const SpreadsheetDocumentCell&, const SpreadsheetDocumentCell&) = default;
};
struct TableColumnControl {
    ControlKind kind = ControlKind::input_field;
    std::optional<TypeDomainPatternValue> value_type;
    PropertySet properties;
    std::vector<EventRef> events;
    InputFieldExtensions extensions;
    InputFieldLinks links{};
    std::optional<std::uint32_t> default_string_length;
    std::optional<ScalarControllerPlacement> scalar_controller;
    std::optional<ChoiceFieldList> choices{};
    bool inherit_client_window_context = false;
};

enum class TableSourceExtensionKind : std::uint8_t {
    document_list, catalog_list, tabular_section, information_register_list, accumulation_register_list,
    characteristic_type_list, report_filter, report_available_fields, report_order, report_selected_fields,
    composition_settings, composition_parameters, composition_filter, composition_available_fields,
    composition_selection, composition_order, composition_conditional_appearance, composition_user_fields,
    report_dimensions, value_list, information_register_record_set, accumulation_register_record_set, accounting_register_record_set,
    exchange_plan_list, chart_of_accounts_list, calculation_type_list, task_list, business_process_list,
    accounting_register_list, calculation_register_list, filter_criterion_list, enum_list,
    composition_group_fields, report_conditional_appearance,
};

struct TableColumnSourceMember : DataPathMember {
    TableColumnSourceMember() = default;
    TableColumnSourceMember(DataPathMember member) : DataPathMember(std::move(member)) {}

    friend bool operator==(const TableColumnSourceMember&, const TableColumnSourceMember&) = default;
};

struct TableMetadataColumnField {
    TableColumnSourceMember field;
    std::optional<TableColumnSourceMember> check_data{};
    std::optional<TableColumnSourceMember> picture_data{};
    friend bool operator==(const TableMetadataColumnField&, const TableMetadataColumnField&) = default;
};
struct TableStandardPictureColumn : TableMetadataColumnField {
    friend bool operator==(const TableStandardPictureColumn&, const TableStandardPictureColumn&) = default;
};
using TableColumnSource = std::variant<TableMetadataColumnField, TableStandardPictureColumn>;

struct TableColumn {
    static constexpr std::uint32_t default_cell_height = 1;
    std::string name;
    std::optional<std::uint32_t> local_id;
    std::string data_path;
    std::string check_data;
    std::string picture_data;
    std::optional<TableColumnSource> source;
    [[nodiscard]] std::uint32_t local_key(std::size_t ordinal, bool tree_source) const noexcept {
        return local_id.value_or(tree_source || source ? static_cast<std::uint32_t>(ordinal) : 0);
    }
    LocalizedStringValue header;
    LocalizedStringValue header_tool_tip;
    LocalizedStringValue format;
    std::optional<TableColumnControl> control = TableColumnControl{};
    // Отдельный тип колонки метаданных или колонки без собственного типа редактора.
    // У колонки коллекции с InputField тип общий. Отсутствие значения использует тип редактора.
    std::optional<TypeDomainPatternValue> value_type;
    // Ширина сохраняемого макета в единицах формы; API Width использует символы.
    std::optional<DecimalValue> layout_width;
    std::uint32_t position = 0;
    std::uint32_t cell_height = default_cell_height;
    FontValue text_font;
    FontValue header_font;
    FontValue footer_font;
    LocalizedStringValue footer_text;
    ColorValue field_back_color;
    ColorValue field_text_color;
    ColorValue header_back_color;
    ColorValue header_text_color;
    ColorValue footer_back_color;
    ColorValue footer_text_color;
    std::optional<PictureRef> header_picture;
    std::optional<PictureRef> rows_pictures;
    std::optional<PictureRef> footer_picture;
    EnumerationValue horizontal_align_in_column{"HorizontalAlign", "Auto"};
    EnumerationValue header_horizontal_align{"HorizontalAlign", "Left"};
    EnumerationValue footer_horizontal_align{"HorizontalAlign", "Left"};
    EnumerationValue edit_mode{"ColumnEditMode", "Enter"};
    EnumerationValue size_change{"ColumnSizeChange", "Change"};
    bool visible = true;
    bool change_visible = true;
    bool enabled = true;
    bool auto_mark_incomplete = false;
    bool change_setting = true;
    bool auto_cell_height = false;
    bool mark_negatives = false;
    bool hyperlink = false;
    bool show_hierarchy = false;
    bool skip_on_input = false;
    bool check_box_three_state = false;
    bool read_only = false;
    bool change_position = true;
    bool additional_mark = false;
    bool show_in_header = true;
    bool show_in_footer = true;
    bool activate_by_default = false;
    bool show_totals_in_footer = false;
};

enum class TableSourceBindingRole : std::uint8_t { owner, parent, active_row, recorder, filter_criterion };

struct TableSourceBinding {
    TableSourceBindingRole role = TableSourceBindingRole::owner;
    std::variant<DataPath, TableEventSource> source;
    friend bool operator==(const TableSourceBinding&, const TableSourceBinding&) = default;
};

struct TablePayload final : TypedControlPayload<ControlKind::table> {
    std::vector<TableColumn> columns;
    std::optional<TableSourceExtensionKind> source_extension;
    std::vector<TableSourceBinding> source_bindings;

    [[nodiscard]] static bool value_table_type_clears_columns(
        const TypeDomainPatternValue& type, const DataPath* path) noexcept;
    [[nodiscard]] std::optional<TableColumnLocalId> reference_id(const TableColumn& column) const;
    [[nodiscard]] const TableColumn* find_column(
        std::string_view name, std::optional<TableColumnLocalId> local_id = {}) const;
};

struct TableColumnDataTarget {
    const TableColumn* column;
    std::uint32_t local_key;
};
enum class SpreadsheetDocumentFieldSerializationVersion : std::uint8_t {
    v14 = 14,
    v16 = 16,
    v18 = 18,
};

struct SpreadsheetLanguageInfo final {
    std::string id;
    std::string code;
    std::string description;
    friend bool operator==(const SpreadsheetLanguageInfo&, const SpreadsheetLanguageInfo&) = default;
};
struct SpreadsheetLanguageSettings final {
    std::string current_language = "ru";
    std::string default_language = "ru";
    std::vector<SpreadsheetLanguageInfo> languages{{"ru", "Русский", "Русский"}};
    friend bool operator==(const SpreadsheetLanguageSettings&, const SpreadsheetLanguageSettings&) = default;
};

struct SpreadsheetHeaderFooterPart final {
    std::optional<SpreadsheetDocumentFormat> format;
    std::optional<PropertyValue> text;
};

enum class SpreadsheetDocumentStepDirection { by_rows, by_columns, without_move };

struct SpreadsheetDocument final {
    SpreadsheetViewSettings default_view;
    PropertySet print_settings;
    SpreadsheetPrintLayout print_layout;
    std::vector<SpreadsheetDocumentCell> cells;
    std::vector<SpreadsheetDocumentRow> rows;
    std::vector<SpreadsheetDocumentColumn> columns;
    std::vector<SpreadsheetDocumentColumnSet> column_sets;
    std::vector<SpreadsheetDocumentRowColumnSetRef> row_column_set_refs;
    std::vector<std::int32_t> vertical_page_breaks;
    std::vector<SpreadsheetDocumentHorizontalPageBreak> horizontal_page_breaks;
    std::vector<SpreadsheetDrawing> drawings;
    std::optional<std::uint32_t> last_drawing_id;
    std::vector<SpreadsheetRange> merges;
    std::vector<SpreadsheetRange> vertical_unmerges;
    std::vector<SpreadsheetRange> horizontal_unmerges;
    std::vector<SpreadsheetNamedItem> named_items;
    std::vector<SpreadsheetEmbeddedTable> embedded_tables;
    SpreadsheetDocumentFormat default_format;
    SpreadsheetDocumentFormat default_column_format;
    std::optional<std::uint32_t> height;
    std::optional<std::uint32_t> width;
    SpreadsheetLanguageSettings language_settings;
    std::array<SpreadsheetHeaderFooterPart, 6> header_footer_parts;
    bool template_mode = false;
    SpreadsheetDocumentStepDirection step_direction = SpreadsheetDocumentStepDirection::by_columns;
    [[nodiscard]] const PropertyEntry* inherited_cell_property(
        const SpreadsheetDocumentCell& cell, PropertyId id) const;
};

template <class Document, class Visitor>
void visit_spreadsheet_document_drawings(Document& document, const Visitor& visitor) {
    visit_spreadsheet_drawings(document.drawings, visitor);
    for (auto& cell : document.cells)
        if (cell.note && cell.note->drawing) visitor(*cell.note->drawing);
}

struct SpreadsheetDocumentFieldPayload final
    : TypedControlPayload<ControlKind::spreadsheet_document_field> {
    SpreadsheetDocument document;
    SpreadsheetViewSettings view{"ru"};
    SpreadsheetDocumentFieldSerializationVersion serialization_version =
        SpreadsheetDocumentFieldSerializationVersion::v18;
};
struct LabelDecorationPayload final
    : TypedControlPayload<ControlKind::label_decoration> {};
struct ActiveXControlPayload final
    : TypedControlPayload<ControlKind::active_x_control> {};

using ControlPayload = std::variant<
    PanelPayload,
    CommandBarPayload,
    ButtonPayload,
    PictureDecorationPayload,
    CheckBoxPayload,
    ChoiceFieldPayload,
    RadioButtonPayload,
    InputFieldPayload,
    UsualGroupPayload,
    SplitterPayload,
    ChartPayload,
    PivotChartPayload,
    GanttChartPayload,
    DendrogramPayload,
    HtmlDocumentFieldPayload,
    ListBoxPayload,
    ProgressBarPayload,
    TrackBarPayload,
    CalendarFieldPayload,
    TextDocumentFieldPayload,
    GeographicalSchemaFieldPayload,
    GraphicalSchemaFieldPayload,
    TablePayload,
    SpreadsheetDocumentFieldPayload,
    LabelDecorationPayload,
    ActiveXControlPayload>;

static_assert(std::variant_size_v<ControlPayload> == control_kind_count);

[[nodiscard]] ControlKind payload_kind(const ControlPayload& payload) noexcept;
[[nodiscard]] PropertySet& payload_properties(ControlPayload& payload) noexcept;
[[nodiscard]] const PropertySet& payload_properties(const ControlPayload& payload) noexcept;

struct ControlNode {
    ControlNode() = default;
    ControlNode(ObjectId object_id, std::string object_name, ControlPayload control_payload);

    [[nodiscard]] ControlKind kind() const noexcept;
    [[nodiscard]] PropertySet& properties() noexcept;
    [[nodiscard]] const PropertySet& properties() const noexcept;
    [[nodiscard]] std::optional<ChartPayload>* owned_chart() noexcept;
    [[nodiscard]] const std::optional<ChartPayload>* owned_chart() const noexcept;

    ObjectId id{};
    std::string name;
    std::optional<DataPath> data_path;
    PropertySet extension_properties;
    Position position;
    std::vector<EventRef> events;
    std::vector<ChildItemRef> children;
    ControlPayload payload{PanelPayload{}};
};

struct Page {
    ObjectId id{};
    std::string name;
    Property<LocalizedStringValue> title{LocalizedStringValue{}};
    std::optional<PictureRef> title_picture{};
    Property<bool> visible{true};
    Property<bool> enabled{true};
    Property<bool> is_open{true};
    Property<Position> position{Position{}};
    std::vector<ChildItemRef> children;
    std::vector<LevelLine> level_lines;
    ClientInterfaceVariant client_interface_variant = ClientInterfaceVariant::version8_0;
    std::optional<ControlRef> unavailable_default_control;
};

enum class FormExtensionKind : std::uint8_t {
    data_processor,
    catalog_item,
    catalog_list,
    report,
    document_list,
    information_register_record_list,
    document,
    accumulation_register_record_list,
    characteristic_type_list,
    enumeration_list,
    exchange_plan_node,
    exchange_plan_list,
    business_process,
    business_process_list,
    task,
    task_list,
    information_register_record,
    information_register_record_set,
    characteristic_item,
    filter_criterion_list,
    constants,
    calculation_type_list,
    calculation_register_record_list,
    chart_of_accounts_list,
    accounting_register_record_list,
    calculation_type_item,
    chart_of_accounts_item,
};

inline constexpr std::size_t max_saved_value_bindings = 100000;
inline constexpr std::size_t max_constants_content = 100000;

struct SavedValueBinding {
    UuidValue source_id;
    std::string name;
    AttributeRef attribute;

    friend bool operator==(const SavedValueBinding&, const SavedValueBinding&) = default;
};

struct Form {
    ObjectId id{};
    std::string name;
    PropertySet properties;
    std::vector<EventRef> events;
    std::vector<ChildItemRef> children;
    std::optional<FormExtensionKind> extension;
    PropertySet extension_properties;
    std::vector<SavedValueBinding> saved_values;
    std::vector<UuidValue> constants_content;
    AttributeRef main_attribute;
    PanelPayload panel;
    std::vector<EventRef> panel_events;
};

struct FormModule {
    std::string text;
};

struct ObjectCollections {
    std::vector<ControlNode> controls;
    std::vector<Page> pages;
    std::vector<Attribute> attributes;
    std::vector<Command> commands;
    std::vector<Event> events;
};

enum class ObjectCategory : std::uint8_t {
    form,
    control,
    page,
    attribute,
    command,
    event,
    picture_asset,
};

enum class InvariantCode : std::uint8_t {
    invalid_id,
    duplicate_id,
    dangling_reference,
    cycle,
    illegal_children,
    multiple_parents,
    orphan,
    invalid_property,
};

struct InvariantViolation {
    InvariantCode code = InvariantCode::invalid_id;
    ObjectId source{};
    ObjectId target{};
    std::string message;
};

struct ValidationReport {
    std::vector<InvariantViolation> violations;

    [[nodiscard]] bool ok() const noexcept {
        return violations.empty();
    }

    [[nodiscard]] bool has(InvariantCode code) const noexcept;
};

class InvariantError : public std::logic_error {
public:
    explicit InvariantError(ValidationReport report);

    [[nodiscard]] const ValidationReport& report() const noexcept {
        return report_;
    }

private:
    ValidationReport report_;
};

class OrdinaryFormDocument {
public:
    using ObjectView = std::variant<
        std::reference_wrapper<const Form>,
        std::reference_wrapper<const ControlNode>,
        std::reference_wrapper<const Page>,
        std::reference_wrapper<const Attribute>,
        std::reference_wrapper<const Command>,
        std::reference_wrapper<const Event>,
        std::reference_wrapper<const PictureAsset>>;

    struct ObjectKey {
        ObjectCategory category = ObjectCategory::form;
        ObjectId id{};
        ChartAreaKind chart_area = ChartAreaKind::none;
        ChartScaleKind chart_scale = ChartScaleKind::none;

        ObjectId chart_series{};
        ObjectId chart_trendline{};
        bool chart_equation_area = false;
        std::optional<InputFieldExtensionKind> input_field_extension{};

        friend bool operator==(const ObjectKey&, const ObjectKey&) = default;
    };

    OrdinaryFormDocument();
    explicit OrdinaryFormDocument(
        Form form, std::shared_ptr<const ::oof::MetadataContext> metadata_context = {});

    [[nodiscard]] const std::shared_ptr<const ::oof::MetadataContext>& metadata_context() const noexcept {
        return metadata_context_;
    }

    [[nodiscard]] std::optional<FormExtensionKind> composite_binding_extension(AttributeRef root) const;
    [[nodiscard]] std::optional<TypeDomainPatternValue> resolve_data_path_type(const DataPath& path) const;
    [[nodiscard]] bool supports_table_source_binding_path(const DataPath& path) const;
    [[nodiscard]] std::optional<TypeDomainPatternValue> input_field_editor_type(const ControlNode& control) const;
    [[nodiscard]] std::optional<TypeDomainPatternValue> table_source_type(const ControlNode& control) const;
    [[nodiscard]] PropertyMutationStatus assign_input_field_type(ControlRef owner, TypeDomainPatternValue type);
    [[nodiscard]] PropertyMutationStatus assign_input_field_type(TableColumnControlRef owner, TypeDomainPatternValue type);

    [[nodiscard]] const Form& form() const noexcept {
        return form_;
    }

    [[nodiscard]] bool reconstruction_complete() const noexcept {
        return reconstruction_complete_;
    }

    // Runtime transition: call before dispatching the platform's BeforeOpen event.
    void mark_opening_started() noexcept {
        opening_started_ = true;
    }

    [[nodiscard]] bool opening_started() const noexcept {
        return opening_started_;
    }

    void set_reconstruction_complete(bool value) noexcept {
        reconstruction_complete_ = value;
    }

    [[nodiscard]] const FormModule& module() const noexcept {
        return module_;
    }

    [[nodiscard]] const std::vector<PictureAsset>& assets() const noexcept {
        return assets_;
    }

    [[nodiscard]] const ObjectCollections& collections() const noexcept {
        return collections_;
    }

    void set_form(Form form);
    void set_module(FormModule module);
    void add_asset(PictureAsset asset);
    void set_asset_bytes(ObjectId id, std::vector<std::uint8_t> bytes);
    void add_control(ControlNode control);
    void add_page(Page page);
    void add_attribute(Attribute attribute);
    void add_command(Command command);
    void add_event(Event event);

    [[nodiscard]] std::optional<ObjectView> find(ObjectId id) const;
    [[nodiscard]] const ControlNode* find_control(ObjectId id) const noexcept;
    [[nodiscard]] const Page* find_page(ObjectId id) const noexcept;
    [[nodiscard]] const Attribute* find_attribute(ObjectId id) const noexcept;
    [[nodiscard]] std::optional<TableColumnDataTarget> find_current_data_column(
        const ControlNode& owner, std::string_view name, std::optional<TableColumnLocalId> local_id = {}) const;
    [[nodiscard]] const Command* find_command(ObjectId id) const noexcept;
    [[nodiscard]] const Event* find_event(ObjectId id) const noexcept;
    [[nodiscard]] const PictureAsset* find_asset(ObjectId id) const noexcept;
    [[nodiscard]] std::size_t indexed_id_count() const noexcept;
    [[nodiscard]] std::optional<std::vector<ChildItemRef>> form_item_refs(FormItemCollectionRef reference) const;
    [[nodiscard]] const std::vector<TableColumn>* table_columns(TableColumnsRef reference) const noexcept;
    [[nodiscard]] std::optional<ValueListRef> attribute_value_list(AttributeRef attribute) const;
    [[nodiscard]] PropertyMutationStatus bind_attribute_value_list(AttributeRef attribute, ValueListRef value);

    // Supplies the local date of the runtime which owns this source document.
    [[nodiscard]] PropertyMutationStatus initialize_calendar_runtime(ObjectId calendar, DateValue local_date);
    [[nodiscard]] std::optional<std::size_t> calendar_selected_date_count(CalendarSelectedDatesRef reference) const;
    [[nodiscard]] std::optional<DateValue> calendar_selected_date_at(CalendarSelectedDatesRef reference, std::int64_t index) const;
    [[nodiscard]] std::optional<bool> calendar_selected_dates_contains(CalendarSelectedDatesRef reference, const DateValue& date) const;
    [[nodiscard]] PropertyMutationStatus add_calendar_selected_date(CalendarSelectedDatesRef reference, DateValue date);
    [[nodiscard]] PropertyMutationStatus delete_calendar_selected_date(CalendarSelectedDatesRef reference, const DateValue& date);
    [[nodiscard]] PropertyMutationStatus clear_calendar_selected_dates(CalendarSelectedDatesRef reference);

    [[nodiscard]] std::optional<ChartTrendlineRef> add_chart_trendline(ObjectId chart, ObjectId series);
    [[nodiscard]] PropertyReadResult insert_chart_trendline(ObjectId chart, ObjectId series, const PropertyValue& argument);
    [[nodiscard]] PropertyMutationStatus delete_chart_trendline(ObjectId chart, ObjectId series, std::int64_t index);
    [[nodiscard]] std::optional<ChartTrendlineRef> chart_trendline_at(ObjectId chart, ObjectId series, std::int64_t index) const;
    [[nodiscard]] std::optional<std::int64_t> chart_trendline_index(ChartTrendlineRef reference) const;
    [[nodiscard]] std::optional<std::size_t> chart_trendline_count(ObjectId chart, ObjectId series) const;

    [[nodiscard]] PropertyReadResult get_prop_val(ObjectKey owner, PropertyId property) const;
    [[nodiscard]] PropertyMutationStatus set_prop_val(
        ObjectKey owner,
        PropertyId property,
        PropertyValue value);
    [[nodiscard]] PropertyMutationStatus reset_prop_val(ObjectKey owner, PropertyId property);

    [[nodiscard]] ValidationReport validate() const;
    void validate_or_throw() const;

private:
    std::shared_ptr<const ::oof::MetadataContext> metadata_context_;
    bool reconstruction_complete_ = true;
    bool opening_started_ = false;
    PropertySet window_permissions_;
    PropertySet runtime_form_values_;
    std::unordered_map<ObjectId, ValueListRef, ObjectIdHash> runtime_attribute_value_lists_;
    mutable std::unordered_map<ObjectId, std::weak_ptr<ValueListRef::ItemIdentity>, ObjectIdHash> runtime_list_current_rows_;
    struct CalendarRuntimeState {
        std::optional<DateValue> current_date;
        // Inclusive spans retain selection order and the time shared by their dates.
        std::vector<std::pair<DateValue, DateValue>> selected_date_spans;
    };
    std::unordered_map<ObjectId, CalendarRuntimeState, ObjectIdHash> runtime_calendars_;
    mutable std::unordered_map<ObjectId, ValueListRef, ObjectIdHash> runtime_choice_lists_;
    struct ObjectKeyHash {
        [[nodiscard]] std::size_t operator()(const ObjectKey& key) const noexcept {
            const std::size_t category_hash = std::hash<std::uint8_t>{}(
                static_cast<std::uint8_t>(key.category));
            const std::size_t id_hash = ObjectIdHash{}(key.id);
            return category_hash ^ (id_hash + 0x9e3779b9U + (category_hash << 6U) + (category_hash >> 2U));
        }
    };

    struct ObjectLocation {
        ObjectCategory category = ObjectCategory::form;
        std::size_t index = 0;
    };

    [[nodiscard]] PropertyMutationStatus resize_chart(ObjectId id, PropertyId property, const PropertyValue& value);
    void remove_unreferenced_caption_asset(ObjectId id);
    void rebuild_index();
    void index_first(ObjectId id, ObjectCategory category, std::size_t index);
    [[nodiscard]] std::optional<ObjectLocation> find_location(
        ObjectCategory category,
        ObjectId id) const noexcept;

    Form form_{};
    FormModule module_{};
    std::vector<PictureAsset> assets_;
    ObjectCollections collections_;
    std::unordered_map<ObjectKey, ObjectLocation, ObjectKeyHash> index_;
};

}  // namespace oof::model

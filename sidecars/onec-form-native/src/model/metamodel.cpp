#include "oof/model/metamodel.hpp"
#include "oof/metadata_context.hpp"
#include "chart_type.hpp"
#include "table_properties.hpp"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <type_traits>
#include <vector>

namespace oof::model::metamodel {

namespace {

constexpr TableSourceFieldDescriptor catalog_ref_field{"Ref", -8, u8"Ссылка"};
constexpr TableSourceFieldDescriptor characteristic_ref_field{"Ref", -2, u8"Ссылка"};
constexpr auto document_object_fields = [] {
    std::array fields{document_list_fields[0], document_list_fields[1],
        TableSourceFieldDescriptor{"Ref", -5, u8"Ссылка"}};
    fields[1].leaf_term = TypeDomainTerm::date;
    return fields;
}();
constexpr std::array task_object_fields{
    task_list_fields[0], task_list_fields[1], task_list_fields[2], task_list_fields[3], task_list_fields[4],
    // The configuration determines both the BusinessProcess and RoutePoint domains.
    TableSourceFieldDescriptor{"RoutePoint", -8, u8"ТочкаМаршрута"},
    TableSourceFieldDescriptor{"DeletionMark", -4, u8"ПометкаУдаления", {}, TypeDomainTerm::boolean},
    TableSourceFieldDescriptor{"Ref", -5, u8"Ссылка"},
};

}  // namespace

std::span<const TableSourceFieldDescriptor> standard_binding_members(
    std::optional<FormExtensionKind> extension) noexcept {
    if (!extension) return {};
    static constexpr TableSourceFieldDescriptor catalog[]{
        catalog_list_fields[0], catalog_list_fields[1], catalog_list_fields[2], catalog_list_fields[3],
        {"DeletionMark", -7, u8"ПометкаУдаления"}, catalog_ref_field,
    };
    static constexpr TableSourceFieldDescriptor exchange_plan[]{
        {"Code", -2}, {"Description", -3}, {"SentNo", -9}, {"ReceivedNo", -10},
    };
    static constexpr TableSourceFieldDescriptor characteristic_type[]{
        characteristic_ref_field, {"Parent", -6}, {"Code", -8}, {"Description", -9}, {"ValueType", -11},
    };
    static constexpr TableSourceFieldDescriptor calculation_type[]{
        catalog_list_fields[0], catalog_list_fields[1],
        {"ActionPeriodIsBasic", -4, u8"ПериодДействияБазовый"},
        {"DeletionMark", -5, u8"ПометкаУдаления"}, {"Ref", -6, u8"Ссылка"},
        {"Predefined", -8, u8"Предопределенный"}, {"PredefinedDataName", -11, u8"ИмяПредопределенныхДанных"},
        {"BaseCalculationTypes", -10, u8"БазовыеВидыРасчета"},
        {"DisplacingCalculationTypes", -20, u8"ВытесняющиеВидыРасчета"},
        {"LeadingCalculationTypes", -30, u8"ВедущиеВидыРасчета"},
    };
    static constexpr TableSourceFieldDescriptor chart_of_accounts[]{
        chart_of_accounts_fields[0], chart_of_accounts_fields[1], chart_of_accounts_fields[2], chart_of_accounts_fields[3],
        {"Parent", -6, u8"Родитель"}, {"ExtDimensionTypes", -12, u8"ВидыСубконто"}, chart_of_accounts_fields[4],
    };
    switch (*extension) {
        case FormExtensionKind::catalog_item: return catalog;
        case FormExtensionKind::document: return document_object_fields;
        case FormExtensionKind::business_process: return business_process_fields;
        case FormExtensionKind::exchange_plan_node: return exchange_plan;
        case FormExtensionKind::characteristic_item: return characteristic_type;
        case FormExtensionKind::task: return task_object_fields;
        case FormExtensionKind::information_register_record: return std::span(register_list_fields).first<1>();
        case FormExtensionKind::calculation_type_item: return calculation_type;
        case FormExtensionKind::chart_of_accounts_item: return chart_of_accounts;
        default: return {};
    }
}

std::span<const TableSourceFieldDescriptor> standard_object_fields(
    std::string_view type_name, std::optional<std::string_view> category) noexcept {
    static constexpr std::array catalog{catalog_list_fields[0], catalog_list_fields[1], catalog_ref_field};
    struct Profile {
        std::string_view prefix;
        std::string_view category;
        std::span<const TableSourceFieldDescriptor> fields;
    };
    static constexpr std::array profiles{
        Profile{"DocumentObject.", "Object", document_object_fields},
        Profile{"CatalogObject.", "Object", catalog},
        Profile{"ChartOfCharacteristicTypesObject.", "Object", std::span{&characteristic_ref_field, 1}},
        Profile{"InformationRegisterRecordManager.", "RecordManager", std::span(register_list_fields).first<1>()},
        Profile{"TaskObject.", "Object", task_object_fields},
    };
    const auto profile = std::ranges::find_if(profiles, [&](const auto& candidate) {
        return (!category || candidate.category == *category) && type_name.size() > candidate.prefix.size() &&
            type_name.starts_with(candidate.prefix);
    });
    return profile != profiles.end() ? profile->fields : std::span<const TableSourceFieldDescriptor>{};
}

TableRowKind table_row_kind(std::optional<TableSourceExtensionKind> source,
    const TypeDomainPatternValue* type, const ::oof::MetadataContext* metadata,
    std::optional<FormExtensionKind> main_extension, std::string_view main_member) {
    if (source != TableSourceExtensionKind::tabular_section) return TableRowKind::standard;
    constexpr std::array<std::string_view, 3> calculation_collections{
        "BaseCalculationTypes", "DisplacingCalculationTypes", "LeadingCalculationTypes"};
    std::string_view category;
    if (type && type->entries.size() == 1) {
        const auto& entry = type->entries.front();
        const auto* indexed = metadata && entry.type_uuid ? metadata->lookup_type(*entry.type_uuid) : nullptr;
        if (indexed) category = indexed->category;
        else if (entry.type_name) {
            std::string_view name = entry.type_name->value;
            category = name.substr(0, name.find('.'));
        }
    }
    if (!category.empty()) {
        if (std::ranges::find(calculation_collections, category) != calculation_collections.end())
            return TableRowKind::calculation_type;
        if (category == "ExtDimensionTypes" || category == "ChartOfAccountsExtDimensionTypes")
            return TableRowKind::ext_dimension;
        return TableRowKind::standard;
    }
    if (main_extension == FormExtensionKind::calculation_type_item &&
        std::ranges::find(calculation_collections, main_member) != calculation_collections.end())
        return TableRowKind::calculation_type;
    if (main_extension == FormExtensionKind::chart_of_accounts_item && main_member == "ExtDimensionTypes")
        return TableRowKind::ext_dimension;
    return TableRowKind::standard;
}

TableRowKind table_row_kind(const OrdinaryFormDocument& document, const ControlNode& control) {
    const auto* table = std::get_if<TablePayload>(&control.payload);
    if (!table || table->source_extension != TableSourceExtensionKind::tabular_section)
        return TableRowKind::standard;
    const auto& form = document.form();
    const auto& path = control.data_path;
    const bool main_member = path && form.main_attribute && path->attribute() == form.main_attribute &&
        path->members.size() == 1 && !path->members.front().uuid;
    const auto type = document.table_source_type(control);
    return table_row_kind(table->source_extension, type ? &*type : nullptr, document.metadata_context().get(),
        form.extension, main_member ? std::string_view{path->members.front().name} : std::string_view{});
}

std::span<const TableSourceFieldDescriptor> table_source_fields(
    std::optional<TableSourceExtensionKind> source, TableRowKind rows) noexcept {
    static constexpr std::array calculation_fields{
        tabular_section_fields.front(), TableSourceFieldDescriptor{"CalculationType", -101, u8"ВидРасчета"}};
    static constexpr std::array ext_dimension_fields{
        tabular_section_fields.front(), TableSourceFieldDescriptor{"ExtDimensionType", -13, u8"ВидСубконто"},
        TableSourceFieldDescriptor{"Predefined", -14, u8"Предопределенный", {}, TypeDomainTerm::boolean},
        TableSourceFieldDescriptor{"TurnoversOnly", -15, u8"ТолькоОбороты", {}, TypeDomainTerm::boolean}};
    if (source == TableSourceExtensionKind::tabular_section) {
        if (rows == TableRowKind::calculation_type) return calculation_fields;
        if (rows == TableRowKind::ext_dimension) return ext_dimension_fields;
    }
    const auto* descriptor = source ? find_table_source_extension(*source) : nullptr;
    return descriptor ? descriptor->standard_fields : std::span<const TableSourceFieldDescriptor>{};
}

namespace {

struct ControlIdentity {
    ControlKind kind;
    std::string_view guid;
    std::string_view storage_tag;
    VersionMask version_mask;
    ClassificationStatus classification;
    ChildPolicy child_policy;
};

struct HelpControlName {
    ControlKind kind;
    std::string_view public_name;
    std::string_view api_name;
    std::u8string_view russian_name;
};

constexpr std::array<PlatformValueTypeDescriptor, 12> platform_value_types{{
    {"String", "9b6abf8b-0173-48e5-b0a0-83b21fcf63c5"},
    {"Number", "b0be78f2-0ee6-4d31-a3bb-77dd32ba5bec"},
    {"Boolean", "5d4125ad-f6e7-4313-be32-f71d0ab60915"},
    {"Date", "aae38c48-a877-411c-a6d3-fbaa1f83c4bd"},
    {"UUID", "fc01b5df-97fe-449b-83d4-218a090e681e"},
    {"Array", "51e7a0d2-530b-11d4-b98a-008048da3034"},
    {"Structure", "4238019d-7e49-4fc9-91db-b6b951d5cf8e"},
    {"Map", "3d48feae-a9c6-4c5a-a099-9eb6477630c6"},
    {"ValueTable", "acf6192e-81ca-46ef-93a6-5a6968b78663"},
    {"Color", "9cd510c7-abfc-11d4-9434-004095e12fc7"},
    {"Font", "9cd510c8-abfc-11d4-9434-004095e12fc7"},
    {"Type", "d47d59f8-73f0-481c-8b5e-f6384c0a4804"},
}};

constexpr auto all_versions = VersionMask::all_supported;

constexpr PropertyDescriptor change_row_order{
    PropertyId::from_name(detail::table_change_row_order), DescriptorOwner::control,
    PropertySurface::control_payload, ControlKind::table, 50,
    detail::table_change_row_order, detail::table_change_row_order, u8"ИзменятьПорядокСтрок", u8"Булево",
    ValueKind::boolean, ValueCodec::boolean, ApiAccess::read_write, VersionMask::platform_8_5,
    PersistenceClass::persisted_editable, StorageCodec::control_info, {DefaultKind::boolean, "true"}};

constexpr std::array<std::string_view, 2> row_checks{"DontCheck", "FilterMismatchMessage"};
constexpr PropertyDescriptor new_row_show_check{
    PropertyId::from_name("NewRowShowCheck"), DescriptorOwner::control,
    PropertySurface::control_payload, ControlKind::table, 7,
    "NewRowShowCheck", "NewRowShowCheck", u8"ПроверкаОтображенияНовойСтроки", u8"ВариантПроверкиОтображенияНовойСтроки",
    ValueKind::enumeration, ValueCodec::enumeration, ApiAccess::read_write, VersionMask::platform_8_5,
    PersistenceClass::persisted_editable, StorageCodec::control_info,
    {DefaultKind::enumeration, "NewRowShowCheckVariant.FilterMismatchMessage"}, "NewRowShowCheckVariant", row_checks};

constexpr PropertyDescriptor value_list_item_type{
    .id = PropertyId::from_name("ValueListItemType"),
    .xml_name = "ValueListItemType",
    .api_name = "ValueListItemType",
    .russian_name = u8"Тип элементов списка значений",
    .platform_type = u8"ОписаниеТипов",
    .value_kind = ValueKind::object,
    .value_codec = ValueCodec::type_domain,
    .version_mask = VersionMask::platform_8_5,
    .persistence = PersistenceClass::persisted_editable,
    .storage_codec = StorageCodec::control_info,
    .default_value = {DefaultKind::none, {}},
    .designer_only = true,
};

constexpr std::array<ShortcutKeyDescriptor, 80> shortcut_keys{{
    {"None", 0}, {"BackSpace", 8}, {"Space", 32}, {"PageUp", 33}, {"PageDown", 34},
    {"Home", 36}, {"End", 35}, {"Left", 37}, {"Up", 38}, {"Right", 39}, {"Down", 40},
    {"Ins", 45}, {"Del", 46}, {"Tab", 9}, {"Enter", 13}, {"Esc", 27},
    {"_0", 48}, {"_1", 49}, {"_2", 50}, {"_3", 51}, {"_4", 52}, {"_5", 53},
    {"_6", 54}, {"_7", 55}, {"_8", 56}, {"_9", 57},
    {"A", 65}, {"B", 66}, {"C", 67}, {"D", 68}, {"E", 69}, {"F", 70}, {"G", 71},
    {"H", 72}, {"I", 73}, {"J", 74}, {"K", 75}, {"L", 76}, {"M", 77}, {"N", 78},
    {"O", 79}, {"P", 80}, {"Q", 81}, {"R", 82}, {"S", 83}, {"T", 84}, {"U", 85},
    {"V", 86}, {"W", 87}, {"X", 88}, {"Y", 89}, {"Z", 90},
    {"Num0", 96}, {"Num1", 97}, {"Num2", 98}, {"Num3", 99}, {"Num4", 100},
    {"Num5", 101}, {"Num6", 102}, {"Num7", 103}, {"Num8", 104}, {"Num9", 105},
    {"NumMultiply", 106}, {"NumAdd", 107}, {"NumSubtract", 109}, {"NumDecimal", 110},
    {"NumDivide", 111}, {"F1", 112}, {"F2", 113}, {"F3", 114}, {"F4", 115},
    {"F5", 116}, {"F6", 117}, {"F7", 118}, {"F8", 119}, {"F9", 120}, {"F10", 121},
    {"F11", 122}, {"F12", 123}, {"Break", 3},
}};

ValueCodec initial_value_codec(ValueKind kind, std::u8string_view platform_type) noexcept {
    switch (kind) {
        case ValueKind::boolean:
            return ValueCodec::boolean;
        case ValueKind::number:
            return ValueCodec::decimal;
        case ValueKind::string:
            return ValueCodec::string;
        case ValueKind::date_time:
            return ValueCodec::date;
        case ValueKind::picture:
            return ValueCodec::picture;
        case ValueKind::color:
            return ValueCodec::color;
        case ValueKind::font:
            return ValueCodec::font;
        case ValueKind::border:
            return ValueCodec::border;
        case ValueKind::shortcut:
            return ValueCodec::shortcut;
        case ValueKind::identifier:
            return ValueCodec::uuid;
        case ValueKind::enumeration:
            return ValueCodec::enumeration;
        case ValueKind::object:
            return platform_type == u8"ОписаниеТипов" ? ValueCodec::type_domain
                                                       : ValueCodec::unclassified;
        case ValueKind::unknown:
        case ValueKind::binary:
        case ValueKind::collection:
        case ValueKind::variant:
            return ValueCodec::unclassified;
    }
    return ValueCodec::unclassified;
}

ValueCodec panel_placement_value_codec(
    ValueKind kind,
    std::u8string_view platform_type
) noexcept {
    return kind == ValueKind::number ? ValueCodec::integer32
                                     : initial_value_codec(kind, platform_type);
}

constexpr std::array<ControlIdentity, control_kind_count> control_identities{{
    {ControlKind::panel, "09ccdc77-ea1a-4a6d-ab1c-3435eada2433", "pnl", all_versions, ClassificationStatus::platform_resource_backed, ChildPolicy::ordered_controls_and_pages},
    {ControlKind::command_bar, "e69bf21d-97b2-4f37-86db-675aea9ec2cb", "cmdb", all_versions, ClassificationStatus::platform_resource_backed, ChildPolicy::forbidden},
    {ControlKind::button, "6ff79819-710e-4145-97cd-1618da79e3e2", "btn", all_versions, ClassificationStatus::platform_resource_backed, ChildPolicy::forbidden},
    {ControlKind::picture_decoration, "151ef23e-6bb2-4681-83d0-35bc2217230c", "img", all_versions, ClassificationStatus::platform_resource_backed, ChildPolicy::forbidden},
    {ControlKind::check_box, "35af3d93-d7c7-4a2e-a8eb-bac87a1a3f26", "chk", all_versions, ClassificationStatus::corpus_xsd_resource_correlated, ChildPolicy::forbidden},
    {ControlKind::choice_field, "64483e7f-3833-48e2-8c75-2c31aac49f6e", "txt", all_versions, ClassificationStatus::corpus_xsd_resource_correlated, ChildPolicy::forbidden},
    {ControlKind::radio_button, "782e569a-79a7-4a4f-a936-b48d013936ec", "rbtn", all_versions, ClassificationStatus::corpus_xsd_resource_correlated, ChildPolicy::forbidden},
    {ControlKind::input_field, "381ed624-9217-4e63-85db-c4c3cb87daae", "txt", all_versions, ClassificationStatus::platform_resource_backed, ChildPolicy::forbidden},
    {ControlKind::usual_group, "90db814a-c75f-4b54-bc96-df62e554d67d", "grpb", all_versions, ClassificationStatus::corpus_xsd_correlated, ChildPolicy::ordered_controls},
    {ControlKind::splitter, "36e52348-5d60-4770-8e89-a16ed50a2006", "sep", all_versions, ClassificationStatus::corpus_xsd_correlated, ChildPolicy::forbidden},
    {ControlKind::chart, "a8b97779-1a4b-4059-b09c-807f86d2a461", "chrt", all_versions, ClassificationStatus::corpus_xsd_correlated, ChildPolicy::forbidden},
    {ControlKind::pivot_chart, "a26da99e-184a-4823-b0d6-62816d38dc4e", "", all_versions, ClassificationStatus::platform_ui_guid_table_backed, ChildPolicy::forbidden},
    {ControlKind::gantt_chart, "e5fdc112-5c84-4a16-9728-72b85692b6e2", "gchrt", all_versions, ClassificationStatus::corpus_xsd_correlated, ChildPolicy::forbidden},
    {ControlKind::dendrogram, "984981b1-622d-4ebc-94f7-885f0cdfb59a", "dndrgm", all_versions, ClassificationStatus::corpus_xsd_correlated, ChildPolicy::forbidden},
    {ControlKind::html_document_field, "d92a805c-98ae-4750-9158-d9ce7cec2f20", "html", all_versions, ClassificationStatus::platform_resource_backed, ChildPolicy::forbidden},
    {ControlKind::list_box, "19f8b798-314e-4b4e-8121-905b2a7a03f5", "txt", all_versions, ClassificationStatus::corpus_xsd_resource_correlated, ChildPolicy::forbidden},
    {ControlKind::progress_bar, "b1db1f86-abbb-4cf0-8852-fe6ae21650c2", "prgb", all_versions, ClassificationStatus::corpus_xsd_resource_correlated, ChildPolicy::forbidden},
    {ControlKind::track_bar, "6c06cd5d-8481-4b6f-a90a-7a97a8bb8bef", "trckb", all_versions, ClassificationStatus::corpus_xsd_resource_correlated, ChildPolicy::forbidden},
    {ControlKind::calendar_field, "e3c063d8-ef92-41be-9c89-b70290b5368b", "clndr", all_versions, ClassificationStatus::corpus_xsd_resource_correlated, ChildPolicy::forbidden},
    {ControlKind::text_document_field, "14c4a229-bfc3-42fe-9ce1-2da049fd0109", "txtd", all_versions, ClassificationStatus::corpus_xsd_correlated, ChildPolicy::forbidden},
    {ControlKind::geographical_schema_field, "ad37194e-555e-4305-b718-5dca84baf145", "gm", all_versions, ClassificationStatus::corpus_xsd_correlated, ChildPolicy::forbidden},
    {ControlKind::graphical_schema_field, "42248403-7748-49da-b782-e4438fd7bff3", "flwchrt", all_versions, ClassificationStatus::corpus_xsd_correlated, ChildPolicy::forbidden},
    {ControlKind::table, "ea83fe3a-ac3c-4cce-8045-3dddf35b28b1", "tbl", all_versions, ClassificationStatus::platform_resource_backed, ChildPolicy::forbidden},
    {ControlKind::spreadsheet_document_field, "236a17b3-7f44-46d9-a907-75f9cdc61ab5", "sprdsht", all_versions, ClassificationStatus::binary_guid_corpus_xsd_correlated, ChildPolicy::ordered_controls},
    {ControlKind::label_decoration, "0fc7e20d-f241-460c-bdf4-5ad88e5474a5", "lbl", all_versions, ClassificationStatus::platform_resource_backed, ChildPolicy::forbidden},
    {ControlKind::active_x_control, "621e95f1-064f-11d4-9400-008048da11f9", "", all_versions, ClassificationStatus::windows_harness_required, ChildPolicy::forbidden},
}};

constexpr std::array panel_picture_style_layouts{
    StorageRecordLayout{"3", 3},
    StorageRecordLayout{"4", 5}, StorageRecordLayout{"7", 8},
    StorageRecordLayout{"8", 9}, StorageRecordLayout{"10", 11},
};
constexpr std::array control_picture_style_layouts{
    StorageRecordLayout{"3", 3}, StorageRecordLayout{"4", 5}, StorageRecordLayout{"5", 6},
    StorageRecordLayout{"6", 7}, StorageRecordLayout{"7", 8}, StorageRecordLayout{"8", 9},
    StorageRecordLayout{"9", 10}, StorageRecordLayout{"10", 11},
};
constexpr std::array command_bar_layouts{StorageRecordLayout{"8", 12}, StorageRecordLayout{"9", 14}};
constexpr std::array button_layouts{
    StorageRecordLayout{"10", 12}, StorageRecordLayout{"10", 13},
    StorageRecordLayout{"13", 15}, StorageRecordLayout{"13", 16},
    StorageRecordLayout{"14", 0},
};
constexpr std::array picture_decoration_layouts{
    StorageRecordLayout{"15", 11}, StorageRecordLayout{"17", 12}, StorageRecordLayout{"18", 13},
    StorageRecordLayout{"19", 14}, StorageRecordLayout{"20", 15},
};
constexpr std::array check_box_layouts{StorageRecordLayout{"6", 9}, StorageRecordLayout{"7", 9}};
constexpr std::array choice_field_layouts{
    StorageRecordLayout{"21", 39}, StorageRecordLayout{"21", 40},
    StorageRecordLayout{"29", 43}, StorageRecordLayout{"29", 44},
    StorageRecordLayout{"30", 44}, StorageRecordLayout{"30", 45},
    StorageRecordLayout{"31", 46}, StorageRecordLayout{"31", 47},
};
constexpr std::array input_field_layouts{
    StorageRecordLayout{"19", 38}, StorageRecordLayout{"21", 39}, StorageRecordLayout{"29", 43}, StorageRecordLayout{"30", 44},
    StorageRecordLayout{"30", 45}, StorageRecordLayout{"31", 46},
};
constexpr std::array usual_group_layouts{StorageRecordLayout{"7", 4}, StorageRecordLayout{"8", 5}};
constexpr std::array html_document_field_layouts{StorageRecordLayout{"4", 6}, StorageRecordLayout{"5", 7}};
constexpr std::array track_bar_layouts{StorageRecordLayout{"4", 9}, StorageRecordLayout{"5", 10}};
constexpr std::array calendar_field_layouts{StorageRecordLayout{"7", 12}, StorageRecordLayout{"9", 14}};
constexpr std::array gantt_chart_layouts{
    StorageRecordLayout{"17", 0}, StorageRecordLayout{"18", 0}, StorageRecordLayout{"19", 0}};
constexpr std::array table_layouts{
    StorageRecordLayout{"8", 24}, StorageRecordLayout{"10", 24}, StorageRecordLayout{"11", 24}, StorageRecordLayout{"12", 25},
    StorageRecordLayout{"14", 28}, StorageRecordLayout{"15", 28}, StorageRecordLayout{"17", 31},
    StorageRecordLayout{"18", 34}, StorageRecordLayout{"19", 34},
    StorageRecordLayout{"23", 39},
};
constexpr std::array list_box_layouts{
    StorageRecordLayout{"10", 23}, StorageRecordLayout{"11", 23}, StorageRecordLayout{"12", 24},
    StorageRecordLayout{"14", 27}, StorageRecordLayout{"15", 27}, StorageRecordLayout{"17", 30},
    StorageRecordLayout{"18", 33},
    StorageRecordLayout{"19", 33}, StorageRecordLayout{"23", 38},
};
constexpr std::array spreadsheet_field_layouts{
    StorageRecordLayout{"11", 25}, StorageRecordLayout{"12", 27}, StorageRecordLayout{"13", 28},
    StorageRecordLayout{"14", 29}, StorageRecordLayout{"15", 31}, StorageRecordLayout{"16", 30},
    StorageRecordLayout{"17", 31}, StorageRecordLayout{"18", 33},
};
constexpr std::array label_layouts{
    StorageRecordLayout{"7", 14}, StorageRecordLayout{"8", 15},
    StorageRecordLayout{"10", 17}, StorageRecordLayout{"11", 21},
};
constexpr std::array active_x_control_layouts{StorageRecordLayout{"3", 10}};
constexpr std::array<std::string_view, 2> web_browser_folder_views{"Default", "LargeIcons"};

constexpr std::array<std::span<const StorageRecordLayout>, control_kind_count> property_layouts_by_control = [] {
    std::array<std::span<const StorageRecordLayout>, control_kind_count> layouts{};
    layouts[static_cast<std::size_t>(ControlKind::command_bar)] = command_bar_layouts;
    layouts[static_cast<std::size_t>(ControlKind::button)] = button_layouts;
    layouts[static_cast<std::size_t>(ControlKind::picture_decoration)] = picture_decoration_layouts;
    layouts[static_cast<std::size_t>(ControlKind::check_box)] = check_box_layouts;
    layouts[static_cast<std::size_t>(ControlKind::choice_field)] = choice_field_layouts;
    layouts[static_cast<std::size_t>(ControlKind::radio_button)] = check_box_layouts;
    layouts[static_cast<std::size_t>(ControlKind::input_field)] = input_field_layouts;
    layouts[static_cast<std::size_t>(ControlKind::usual_group)] = usual_group_layouts;
    layouts[static_cast<std::size_t>(ControlKind::html_document_field)] = html_document_field_layouts;
    layouts[static_cast<std::size_t>(ControlKind::track_bar)] = track_bar_layouts;
    layouts[static_cast<std::size_t>(ControlKind::calendar_field)] = calendar_field_layouts;
    layouts[static_cast<std::size_t>(ControlKind::gantt_chart)] = gantt_chart_layouts;
    layouts[static_cast<std::size_t>(ControlKind::table)] = table_layouts;
    layouts[static_cast<std::size_t>(ControlKind::list_box)] = list_box_layouts;
    layouts[static_cast<std::size_t>(ControlKind::spreadsheet_document_field)] = spreadsheet_field_layouts;
    layouts[static_cast<std::size_t>(ControlKind::label_decoration)] = label_layouts;
    layouts[static_cast<std::size_t>(ControlKind::active_x_control)] = active_x_control_layouts;
    return layouts;
}();

constexpr std::array<StandardPictureDescriptor, 294> standard_picture_catalog{{
    {"PictureLib.AccountingRegister", u8"РегистрБухгалтерии", "20175a6d-7510-46a8-9077-75a5d0d97802", 0},
    {"PictureLib.AccumulationRegister", u8"РегистрНакопления", "70f51581-87b6-41cb-a21b-c9dcdcc7fa93", 0},
    {"PictureLib.ActivateTask", u8"АктивироватьЗадачу", "093dd4ed-e03c-4fc6-a95a-01f51379cccf", 0},
    {"PictureLib.ActiveUsers", u8"АктивныеПользователи", "47f01799-7968-4f44-9acc-fe1bdde8beb2", 0},
    {"PictureLib.AddToFavorites", u8"ДобавитьВИзбранное", "1001ae3e-9289-4303-9699-3c0c17e20e61", 0},
    {"PictureLib.AppearanceBoxesEmpty", u8"ОформлениеКвадратыПустые", "879ca050-8650-4135-b799-f3ef9e00a65a", 0},
    {"PictureLib.AppearanceBoxesFilled", u8"ОформлениеКвадратыЗаполненные", "ba592483-bc90-4e26-ba4d-2126359c6529", 0},
    {"PictureLib.AppearanceBoxesOneFilled", u8"ОформлениеКвадратыЗаполненныеОдин", "7026a8e6-f973-4fab-88f3-1047734d787f", 0},
    {"PictureLib.AppearanceBoxesThreeFilled", u8"ОформлениеКвадратыЗаполненныеТри", "8c18ce73-0840-4f64-b76c-89d2356b1a41", 0},
    {"PictureLib.AppearanceBoxesTwoFilled", u8"ОформлениеКвадратыЗаполненныеДва", "f164fa2a-0a20-48df-9816-e2d6cbe0aee9", 0},
    {"PictureLib.AppearanceCheckBox", u8"ОформлениеФлажок", "7a9cd2fd-6372-4342-9a9e-3ebbd754fd83", 0},
    {"PictureLib.AppearanceCheckIcon", u8"ОформлениеЗнакФлажок", "85998f14-805b-4e2b-ba19-9d79b0464042", 0},
    {"PictureLib.AppearanceCircleBlack", u8"ОформлениеКругЧерный", "cf10e497-9779-44a7-82d8-811b88193215", 0},
    {"PictureLib.AppearanceCircleEmpty", u8"ОформлениеКругПустой", "2721abfb-fbff-4a3a-98ac-b7c9eb29cd85", 0},
    {"PictureLib.AppearanceCircleFilled", u8"ОформлениеКругЗаполненный", "788667db-61c9-45f3-9c4f-5f660ecdf3e1", 0},
    {"PictureLib.AppearanceCircleGreen", u8"ОформлениеКругЗеленый", "71cbcb5c-f3f0-4ffd-a4d0-19b802b5ed6b", 0},
    {"PictureLib.AppearanceCircleOneFourthFilled", u8"ОформлениеКругЗаполненныйНаОднуЧетверть", "fc058833-e57f-4f93-ba7a-803992a65c3e", 0},
    {"PictureLib.AppearanceCircleRed", u8"ОформлениеКругКрасный", "c1a61df2-f280-49d0-a8b3-7e5fc6f56ff7", 0},
    {"PictureLib.AppearanceCircleThreeFourthFilled", u8"ОформлениеКругЗаполненныйНаТриЧетверти", "08a03482-420e-4faa-af9d-e0138c53bfff", 0},
    {"PictureLib.AppearanceCircleTwoFourthFilled", u8"ОформлениеКругЗаполненныйНаДвеЧетверти", "dc9b46a9-905b-4baa-9e53-4d824e291a5b", 0},
    {"PictureLib.AppearanceCircleYellow", u8"ОформлениеКругЖелтый", "8d7e5026-9c1c-4542-bec0-2b729c84e139", 0},
    {"PictureLib.AppearanceCross", u8"ОформлениеКрест", "b2202798-23e0-4165-9982-24878f432488", 0},
    {"PictureLib.AppearanceCrossIcon", u8"ОформлениеЗнакКрест", "9ef73565-2250-4a35-9fb3-470bd19ca9ca", 0},
    {"PictureLib.AppearanceDashYellow", u8"ОформлениеДефисЖелтый", "e0ad5543-df7f-423c-8f59-8caf200cca0a", 0},
    {"PictureLib.AppearanceDownArrowGray", u8"ОформлениеСтрелкаВнизСерая", "e3b29b1d-4694-4f56-8d55-922f83afed7a", 0},
    {"PictureLib.AppearanceDownArrowRed", u8"ОформлениеСтрелкаВнизКрасная", "0880808c-5146-42b2-87a3-e5a9693ad256", 0},
    {"PictureLib.AppearanceDownInclineArrowGray", u8"ОформлениеСтрелкаНаклоннаяВнизСерая", "a30ab2ef-6076-457d-9293-44edc7c6767e", 0},
    {"PictureLib.AppearanceDownInclineArrowRed", u8"ОформлениеСтрелкаНаклоннаяВнизКрасная", "80a31eac-8df6-49c0-ba84-b53c4631d09f", 0},
    {"PictureLib.AppearanceDownInclineArrowYellow", u8"ОформлениеСтрелкаНаклоннаяВнизЖелтая", "ce1c3d6b-7825-4cac-a58c-58bac18cefc9", 0},
    {"PictureLib.AppearanceDownTriangleRed", u8"ОформлениеТреугольникВнизКрасный", "7a2a6f5c-7677-45e1-a2d3-ce2444d99a63", 0},
    {"PictureLib.AppearanceExclamationMark", u8"ОформлениеВосклицательныйЗнак", "501b8c1d-8062-408e-bde8-b6549324713e", 0},
    {"PictureLib.AppearanceExclamationMarkIcon", u8"ОформлениеЗнакВосклицательныйЗнак", "b39aa431-a32f-4447-984a-45606474c82d", 0},
    {"PictureLib.AppearanceFlagGreen", u8"ОформлениеФлагЗеленый", "bbd37b6b-2742-48f3-9efa-d7c245f125b0", 0},
    {"PictureLib.AppearanceFlagRed", u8"ОформлениеФлагКрасный", "b0dd988f-2d9f-4364-b1f4-a4d5f45ffb78", 0},
    {"PictureLib.AppearanceFlagYellow", u8"ОформлениеФлагЖелтый", "16e4a14a-f38b-453d-908a-41fb9479c3f6", 0},
    {"PictureLib.AppearanceRightArrowGray", u8"ОформлениеСтрелкаВправоСерая", "20b82e97-5fcc-4c68-8e0d-d01060847520", 0},
    {"PictureLib.AppearanceRightArrowYellow", u8"ОформлениеСтрелкаВправоЖелтая", "697e00c5-4a1d-4367-90e8-ddb734069ad5", 0},
    {"PictureLib.AppearanceStarEmpty", u8"ОформлениеЗвездаПустая", "f8d11b3a-a72b-4ee3-ad44-d401472e4b7c", 0},
    {"PictureLib.AppearanceStarFilled", u8"ОформлениеЗвездаЗаполненная", "3689585c-a3e2-45d0-a302-caeb31b78835", 0},
    {"PictureLib.AppearanceStarHalfFilled", u8"ОформлениеЗвездаЗаполненнаяНаполовину", "26abd244-8dd5-417e-aed0-247a573394ca", 0},
    {"PictureLib.AppearanceUpArrowGray", u8"ОформлениеСтрелкаВверхСерая", "a5d108f7-17d6-42dc-a789-45d71fb50ecd", 0},
    {"PictureLib.AppearanceUpArrowGreen", u8"ОформлениеСтрелкаВверхЗеленая", "87d032df-0956-47e9-bead-4e15330f1983", 0},
    {"PictureLib.AppearanceUpInclineArrowGray", u8"ОформлениеСтрелкаНаклоннаяВверхСерая", "92e24ce1-3917-4ee4-bbde-adce48b6c96b", 0},
    {"PictureLib.AppearanceUpInclineArrowGreen", u8"ОформлениеСтрелкаНаклоннаяВверхЗеленая", "0a688f53-2f13-4833-b340-c604cb1d3eb1", 0},
    {"PictureLib.AppearanceUpInclineArrowYellow", u8"ОформлениеСтрелкаНаклоннаяВверхЖелтая", "09547c21-3f15-4a6d-ba87-e5f289dc1a6d", 0},
    {"PictureLib.AppearanceUpTriangleGreen", u8"ОформлениеТреугольникВверхЗеленый", "8da615a0-65a5-4511-a8d4-00dc156478fb", 0},
    {"PictureLib.Attach", u8"Прикрепить", "f6e88116-03d8-4400-9d88-791895d7031a", 0},
    {"PictureLib.Attribute", u8"Реквизит", "0c1f7756-6143-4903-a94c-8f22c85e44de", 0},
    {"PictureLib.Back", u8"Назад", "3c904ff7-1195-4a7c-9a38-7b1f6ca49cce", 0},
    {"PictureLib.BusinessProcess", u8"БизнесПроцесс", "509c4a7f-6406-4388-bb8c-bc81fb5131aa", 0},
    {"PictureLib.BusinessProcessObject", u8"БизнесПроцессОбъект", "a24cff7f-a1a5-4403-af82-a7b31852cde9", 0},
    {"PictureLib.BusinessProcessStart", u8"СтартБизнесПроцесса", "9fecbaff-2a05-4da6-9ef1-807e754b928d", 0},
    {"PictureLib.CalculationRegister", u8"РегистрРасчета", "f3b8f300-5a54-4eea-8136-5798413a479c", 0},
    {"PictureLib.CalculationType", u8"ВидРасчета", "80837aab-ad67-4811-9d83-88344439c721", 0},
    {"PictureLib.Calculator", u8"Калькулятор", "fada8a16-8b14-4151-87a9-775099f37832", 0},
    {"PictureLib.Calendar", u8"Календарь", "97c5a6d5-47ed-43f9-8c8c-10e9903c23d2", 0},
    {"PictureLib.CancelSearch", u8"ОтменитьПоиск", "9e808d29-787b-4825-863a-13c6844ce91d", 0},
    {"PictureLib.Catalog", u8"Справочник", "069b8324-7c51-4c73-a6a8-c06d4fc383b5", 0},
    {"PictureLib.CatalogObject", u8"СправочникОбъект", "d971ec77-85e4-4e8d-a20a-8b130eedeb29", 0},
    {"PictureLib.Change", u8"Изменить", "97b2cc97-d5c6-45fb-9824-9d6d73db21fe", 0},
    {"PictureLib.Char", u8"Символ", "4781692b-60eb-47e4-acfb-2caf0f49e977", 0},
    {"PictureLib.Chart", u8"Диаграмма", "f3c1376a-d2ee-46c4-9e44-aa2f7dae31c4", 0},
    {"PictureLib.ChartOfAccounts", u8"ПланСчетов", "ccb3d8f7-6da2-4c65-aba6-17b2ffbba78c", 0},
    {"PictureLib.ChartOfAccountsObject", u8"ПланСчетовОбъект", "6d4277ee-b29b-4790-8c3c-c4f868311c96", 0},
    {"PictureLib.ChartOfCalculationTypes", u8"ПланВидовРасчета", "b58ea40e-819b-4d07-bd9f-5fbf42e01f55", 0},
    {"PictureLib.ChartOfCalculationTypesObject", u8"ПланВидовРасчетаОбъект", "64400154-ca4c-4a05-8028-83434fda5bef", 0},
    {"PictureLib.ChartOfCharacteristicTypes", u8"ПланВидовХарактеристик", "2bfafd1e-6d07-4609-8010-6c1c605cefd2", 0},
    {"PictureLib.ChartOfCharacteristicTypesObject", u8"ПланВидовХарактеристикОбъект", "45921467-71f2-4176-97e8-7df1d31d9e87", 0},
    {"PictureLib.CheckAll", u8"УстановитьФлажки", "", -10},
    {"PictureLib.CheckSyntax", u8"СинтаксическийКонтроль", "dcd23a32-5c7c-43f2-9021-80d98128556f", 0},
    {"PictureLib.ChooseTopLevel", u8"ВыбратьВерхнийУровень", "38a5a658-ec2b-4ddf-8088-c6d2169d3181", 0},
    {"PictureLib.ChooseType", u8"ВыбратьТип", "", -1400},
    {"PictureLib.ChooseValue", u8"ВыбратьЗначение", "2f130057-bb2a-4e22-bba5-e108fac26940", 0},
    {"PictureLib.Clear", u8"Очистить", "", -200},
    {"PictureLib.ClearFilter", u8"ОтключитьОтбор", "479470e0-ea0f-4266-8549-e2b1e8c06534", 0},
    {"PictureLib.CloneListItem", u8"СкопироватьЭлементСписка", "448d6f55-d885-496c-870d-d1bd78374745", 0},
    {"PictureLib.CloneObject", u8"СкопироватьОбъект", "f6532868-30b9-44ab-803c-78f0f0b06b02", 0},
    {"PictureLib.Close", u8"Закрыть", "1377931c-5744-4948-bade-cb35117b5f63", 0},
    {"PictureLib.CollaborationSystemExternalUser", u8"ВнешнийПользовательСистемыВзаимодействия", "66c18df5-d7a6-465e-92b5-bcc6c1032504", 0},
    {"PictureLib.CollaborationSystemIntegrationUser", u8"ПользовательИнтеграцииСистемыВзаимодействия", "05b8ccd1-f644-4e2e-87de-9683410c7038", 0},
    {"PictureLib.CollaborationSystemUser", u8"ПользовательСистемыВзаимодействия", "a722bc14-4edb-4eed-84b9-5d9b2b443e04", 0},
    {"PictureLib.CollapseAll", u8"СвернутьВсе", "27ee3053-952c-49e5-8261-9215098e0e9c", 0},
    {"PictureLib.Constant", u8"Константа", "e93f538e-dfaf-4a91-a9b6-c053555bcf60", 0},
    {"PictureLib.Conversations", u8"Обсуждения", "6a248caf-0a7b-46ad-a595-74890ea202f7", 0},
    {"PictureLib.CreateFolder", u8"СоздатьГруппу", "4ab0e87f-7d9b-4aa8-ac4b-680a78522da8", 0},
    {"PictureLib.CreateInitialImage", u8"СоздатьНачальныйОбраз", "4d2570b5-205f-413c-b4cc-b2097f61684f", 0},
    {"PictureLib.CreateListItem", u8"СоздатьЭлементСписка", "977e831a-0e73-4d60-af51-091a6fa8612e", 0},
    {"PictureLib.Credit", u8"Кредит", "55bc1099-a7df-4d0a-b332-a45f0473b368", 0},
    {"PictureLib.CustomExpression", u8"ПроизвольноеВыражение", "f695666a-bad9-49f6-ab7c-5198d7ea4739", 0},
    {"PictureLib.CustomizeForm", u8"ИзменитьФорму", "6511326b-20c3-4bf8-8503-c2c2c9072c6c", 0},
    {"PictureLib.CustomizeList", u8"НастроитьСписок", "f04794cb-c198-4172-86c3-649386013c85", 0},
    {"PictureLib.DataCompositionConditionalAppearance", u8"УсловноеОформлениеКомпоновкиДанных", "984b0a3e-daa2-4a9e-b75c-1f230a6e592a", 0},
    {"PictureLib.DataCompositionConditionalAppearanceDisabled", u8"УсловноеОформлениеКомпоновкиДанныхНедоступное", "5ff5bf50-1f3c-46b6-b4ef-a4973dd610aa", 0},
    {"PictureLib.DataCompositionDataParameters", u8"ПараметрыДанныхКомпоновкиДанных", "a075c3ef-bc4e-4c96-bdad-2245ec09c28e", 0},
    {"PictureLib.DataCompositionFilter", u8"ОтборКомпоновкиДанных", "d90a7482-9a1d-4d3d-ae96-6db440214d96", 0},
    {"PictureLib.DataCompositionFilterDisabled", u8"ОтборКомпоновкиДанныхНедоступный", "d35bd799-1cc3-44d1-8ae3-09755a09d44b", 0},
    {"PictureLib.DataCompositionGroupFields", u8"ПоляГруппировкиКомпоновкиДанных", "ad8cb448-a6bb-43b4-886a-7d6a8367eef2", 0},
    {"PictureLib.DataCompositionGroupFieldsDisabled", u8"ПоляГруппировкиКомпоновкиДанныхНедоступные", "afbaed82-4b8e-4970-8ac6-97a3bff796d3", 0},
    {"PictureLib.DataCompositionNewChart", u8"НоваяДиаграммаКомпоновкиДанных", "732f9dd3-5baf-47ff-af7b-edfe16dac2a1", 0},
    {"PictureLib.DataCompositionNewGroup", u8"НоваяГруппировкаКомпоновкиДанных", "77180b5e-8faa-4712-a788-e9f8903e3419", 0},
    {"PictureLib.DataCompositionNewNestedScheme", u8"НоваяВложеннаяСхемаКомпоновкиДанных", "8ac19694-383a-457a-b050-0a3ee937f5f3", 0},
    {"PictureLib.DataCompositionNewTable", u8"НоваяТаблицаКомпоновкиДанных", "6c2759b1-2b63-4fa5-8d13-75786c7e1e89", 0},
    {"PictureLib.DataCompositionOrder", u8"ПорядокКомпоновкиДанных", "efda7350-6cd7-4416-b188-f5ca9baf66c2", 0},
    {"PictureLib.DataCompositionOrderDisabled", u8"ПорядокКомпоновкиДанныхНедоступный", "c8923bc1-6ea9-456b-829f-3f979dc98420", 0},
    {"PictureLib.DataCompositionOutputParameters", u8"ПараметрыВыводаКомпоновкиДанных", "ee7c4a5b-2d9b-4087-ae3e-947792085f09", 0},
    {"PictureLib.DataCompositionOutputParametersDisabled", u8"ПараметрыВыводаКомпоновкиДанныхНедоступные", "1522a72e-11d1-41e3-ba0e-e0780c4ba543", 0},
    {"PictureLib.DataCompositionSelection", u8"ВыборКомпоновкиДанных", "2c732bfa-f734-48bc-a18b-7554db8a3888", 0},
    {"PictureLib.DataCompositionSelectionDisabled", u8"ВыборКомпоновкиДанныхНедоступный", "a0b879df-db58-4cba-b76e-9bbc4391f3d9", 0},
    {"PictureLib.DataCompositionSettingsWizard", u8"КонструкторНастроекКомпоновкиДанных", "affb1617-24bc-4170-9c84-0902cc3ef206", 0},
    {"PictureLib.DataCompositionStandardSettings", u8"СтандартнаяНастройкаКомпоновкиДанных", "251aaa98-0127-44c3-a163-6f5ab4367ee2", 0},
    {"PictureLib.DataCompositionUserFields", u8"ПользовательскиеПоляКомпоновкиДанных", "b68eb29c-2372-46e1-b84e-13843899ccf6", 0},
    {"PictureLib.DataHistory", u8"ИсторияДанных", "e8a49985-fef7-45a9-b6bb-ddd2b9028172", 0},
    {"PictureLib.DataProcessor", u8"Обработка", "a6cbfd77-fcf0-40f4-a8de-ee0d3e580fe6", 0},
    {"PictureLib.DataSearch", u8"ПоискДанных", "35bc8caa-f7ce-4158-87da-d9bf785afa39", 0},
    {"PictureLib.Debit", u8"Дебет", "196622f7-0941-435b-992b-722f3082adf4", 0},
    {"PictureLib.DebitCredit", u8"ДебетКредит", "ed067d76-b144-4d00-bb36-d1833dd1350c", 0},
    {"PictureLib.Delete", u8"Удалить", "08a45a70-c221-4339-b3b1-9f11cb22147d", 0},
    {"PictureLib.DeleteDirectly", u8"УдалитьНепосредственно", "60643198-e4b2-4c39-9de1-53cca3fff382", 0},
    {"PictureLib.Dendrogram", u8"Дендрограмма", "4bf9fbb5-53c5-4b09-bab2-d69bbfab945b", 0},
    {"PictureLib.DialogExclamation", u8"ДиалогВосклицание", "5289d9a4-b012-4d54-9bce-50473fe29b57", 0},
    {"PictureLib.DialogInformation", u8"ДиалогИнформация", "8bdf1079-8fad-4d21-ad7f-4b2e4ecdce3d", 0},
    {"PictureLib.DialogQuestion", u8"ДиалогВопрос", "ef27ae9e-7040-4374-b93c-0d276de2ea23", 0},
    {"PictureLib.DialogStop", u8"ДиалогСтоп", "83db1f8a-41bd-4016-bdb2-a28e3a8d6dcc", 0},
    {"PictureLib.Dimension", u8"Измерение", "c78c9f3d-e92c-4f38-bb72-d8bd7fa5dbe3", 0},
    {"PictureLib.Document", u8"Документ", "894afc03-9904-465d-b671-f555ffb9b21c", 0},
    {"PictureLib.DocumentJournal", u8"ЖурналДокументов", "e51185a4-d915-45b8-b201-1c46cc2d8104", 0},
    {"PictureLib.DocumentObject", u8"ДокументОбъект", "2209b937-6f41-4153-b1ac-ef7e170ad3a7", 0},
    {"PictureLib.DontDisturb", u8"НеБеспокоить", "a55455d6-be06-4da3-9a4f-62fbefd1aded", 0},
    {"PictureLib.DontNotify", u8"НеОповещать", "517ed1af-55eb-42da-a1d4-a9960ef7c1f3", 0},
    {"PictureLib.EditInDialog", u8"РедактироватьВДиалоге", "021c20a0-071b-4a60-8e44-12487adde0c8", 0},
    {"PictureLib.EndEdit", u8"ЗакончитьРедактирование", "ed0bec43-4633-416c-8c08-0384ca444e32", 0},
    {"PictureLib.Enum", u8"Перечисление", "80d1a756-13a8-4281-86cc-eaaf84da4cf9", 0},
    {"PictureLib.EventLog", u8"ЖурналРегистрации", "723765ab-0b92-4745-a621-1ba0f77c92c9", 0},
    {"PictureLib.EventLogByUser", u8"ЖурналРегистрацииПоПользователю", "4fddea39-5129-4b4c-83fe-4e443cd61940", 0},
    {"PictureLib.ExchangePlan", u8"ПланОбмена", "544fdbe8-5956-4512-bc62-93b4c022d291", 0},
    {"PictureLib.ExchangePlanObject", u8"ПланОбменаОбъект", "743cc773-12e6-4ee6-9c57-5f5800bac427", 0},
    {"PictureLib.ExecuteTask", u8"ВыполнитьЗадачу", "003024ed-fa25-42ac-9f53-f5014e383801", 0},
    {"PictureLib.ExpandAll", u8"РазвернутьВсе", "fb7e9fb5-110b-41cb-adc6-753969ae1c81", 0},
    {"PictureLib.ExternalDataSource", u8"ВнешнийИсточникДанных", "3a32aa35-c679-4c5b-91bd-72ae038e5bb4", 0},
    {"PictureLib.ExternalDataSourceCube", u8"ВнешнийИсточникДанныхКуб", "fad46a2b-2e56-47cc-b90c-3c2d4b061937", 0},
    {"PictureLib.ExternalDataSourceCubeDimensionTable", u8"ВнешнийИсточникДанныхКубТаблицаИзмерения", "32b63e58-c1fa-4f59-b874-bf4a077f816e", 0},
    {"PictureLib.ExternalDataSourceFunction", u8"ВнешнийИсточникДанныхФункция", "2954e819-f3fc-40de-9769-292efce9a355", 0},
    {"PictureLib.ExternalDataSourceTable", u8"ВнешнийИсточникДанныхТаблица", "5b612c21-e223-4997-9e61-86f7a67ec945", 0},
    {"PictureLib.Favorites", u8"Избранное", "c38cc4cf-111d-4bc8-8dcb-4464e2ddfb25", 0},
    {"PictureLib.FilterAndSort", u8"ОтборИСортировка", "73af51dd-6cda-48be-a093-5a7161c60c77", 0},
    {"PictureLib.FilterByCurrentValue", u8"ОтборПоТекущемуЗначению", "b1406535-6cc2-4410-95ea-753556e8460f", 0},
    {"PictureLib.FilterByType", u8"ОтборПоВиду", "0bac63da-5b4e-48af-b593-7c5d29663e83", 0},
    {"PictureLib.FilterCriterion", u8"КритерийОтбора", "2ef82795-06fe-4365-bd0c-44b486264620", 0},
    {"PictureLib.FilterHistory", u8"ИсторияОтборов", "8729a534-9f88-47b0-8d6b-ec213689580d", 0},
    {"PictureLib.Find", u8"Найти", "ffab30f1-da11-44b5-b34c-24da22badcf4", 0},
    {"PictureLib.FindByNumber", u8"НайтиПоНомеру", "4eb938cb-7d69-4f3d-ac17-1f20f1212d49", 0},
    {"PictureLib.FindInList", u8"НайтиВСписке", "c7cdd3c0-3879-436a-b145-5e2615e9b3e1", 0},
    {"PictureLib.FindInTree", u8"НайтиВДереве", "38bbcebe-e456-461b-8457-07c9a72344a3", 0},
    {"PictureLib.FindNext", u8"НайтиСледующий", "05612131-3e11-49c0-9592-07e6d9318ef7", 0},
    {"PictureLib.FindPrevious", u8"НайтиПредыдущий", "e3b38083-0191-4a10-8f5b-51571f2419b4", 0},
    {"PictureLib.FixTable", u8"ЗафиксироватьТаблицу", "5182f57f-e834-4d11-9c9f-4aedc002b6e9", 0},
    {"PictureLib.Form", u8"Форма", "fc34a694-e99b-4d1c-a526-63f5571bdb09", 0},
    {"PictureLib.FormHelp", u8"СправкаФормы", "b7c81c62-d6ad-4eae-9cea-0e203182db67", 0},
    {"PictureLib.FormattedString", u8"ФорматированнаяСтрока", "a636287d-8d6f-4ef3-94bb-a8f986ab52bb", 0},
    {"PictureLib.Forward", u8"Вперед", "f874b0cc-db1d-4577-8c77-d4ba206eb05d", 0},
    {"PictureLib.FunctionMenuCommand", u8"КомандаМенюФункций", "dfcd2d21-24ea-4b27-ab9a-6bf754577536", 0},
    {"PictureLib.GanttChart", u8"ДиаграммаГанта", "fa67cb81-8d56-4534-90bd-b62fb0dbf5f0", 0},
    {"PictureLib.GenerateReport", u8"СформироватьОтчет", "0ce78048-0196-4f80-a781-9829cdb7f43e", 0},
    {"PictureLib.GeographicalSchema", u8"ГеографическаяСхема", "a9152be7-62cf-4523-be34-a23f018f497e", 0},
    {"PictureLib.GetURL", u8"ПолучитьНавигационнуюСсылку", "1a4342a5-fa06-4556-8a85-e8738fc25821", 0},
    {"PictureLib.GoBack", u8"ПерейтиНазад", "892196a9-c94f-4e50-8224-3c0cea4ea6b8", 0},
    {"PictureLib.GoForward", u8"ПерейтиВперед", "7562cef7-0e57-4f63-a754-b61128a4f3ae", 0},
    {"PictureLib.GoToBegin", u8"ПерейтиКНачалу", "85cc7dd0-44fc-41aa-967f-f52f202ee2e6", 0},
    {"PictureLib.GoToEnd", u8"ПерейтиККонцу", "14b24498-e49c-4713-be64-75101d0abfb9", 0},
    {"PictureLib.GotoExternalURL", u8"ПерейтиПоВнешнейНавигационнойСсылке", "31bf709f-3b50-4137-9b51-ebc7fb802a7c", 0},
    {"PictureLib.GotoURL", u8"ПерейтиПоНавигационнойСсылке", "3b2a508b-f36e-4e0b-9dc0-70b2b56276a9", 0},
    {"PictureLib.GraphicalSchema", u8"ГрафическаяСхема", "e96de06b-fa83-48cf-b033-190a249855c9", 0},
    {"PictureLib.GrayedAll", u8"ЗатенитьФлажки", "", -12},
    {"PictureLib.GroupConversation", u8"ГрупповоеОбсуждение", "2a7e58e2-a6c5-4387-a459-5249c441947a", 0},
    {"PictureLib.Help", u8"Справка", "6ecee038-9722-4d80-bb91-7ee7046ec4c7", 0},
    {"PictureLib.HidePassword", u8"СкрытьПароль", "0e2da390-5c04-46a2-a74b-1b7e13a40f2b", 0},
    {"PictureLib.HierarchicalView", u8"ИерархическийПросмотр", "a119150f-6c0c-4a94-97b0-5f08d7ebd6f5", 0},
    {"PictureLib.History", u8"История", "c283cd1c-3187-451d-8ef2-7df55daeef06", 0},
    {"PictureLib.Information", u8"Информация", "4b54770b-d069-4c0e-9b17-5cc2a01134d9", 0},
    {"PictureLib.InformationRegister", u8"РегистрСведений", "5b87ad1b-d8cc-43c1-b5c4-dc43613c518c", 0},
    {"PictureLib.InformationRegisterRecord", u8"РегистрСведенийЗапись", "4128e6b6-e4ef-48d4-a523-99dc6b613054", 0},
    {"PictureLib.InputFieldCalculator", u8"ПолеВводаКалькулятор", "", -6},
    {"PictureLib.InputFieldCalendar", u8"ПолеВводаКалендарь", "", -5},
    {"PictureLib.InputFieldChooseType", u8"ПолеВводаВыбратьТип", "", -14},
    {"PictureLib.InputFieldClear", u8"ПолеВводаОчистить", "", -2},
    {"PictureLib.InputFieldOpen", u8"ПолеВводаОткрыть", "", -7},
    {"PictureLib.InputFieldSelect", u8"ПолеВводаВыбрать", "", -1},
    {"PictureLib.InputOnBasis", u8"ВводНаОсновании", "01ec9d9a-7497-4d88-b93f-066c633a4866", 0},
    {"PictureLib.LevelDown", u8"УровеньВниз", "01743054-d102-4e7c-bf15-5ed7fd84441b", 0},
    {"PictureLib.LevelUp", u8"УровеньВверх", "cb34c423-3d6a-4202-a809-3b3f45fb14ab", 0},
    {"PictureLib.ListSettings", u8"НастройкаСписка", "31b93f03-0ba2-4631-a171-0d3a3d2ecc48", 0},
    {"PictureLib.ListViewMode", u8"РежимПросмотраСписка", "549a2c45-4fce-493f-94ee-9a3a4f426551", 0},
    {"PictureLib.ListViewModeHierarchicalList", u8"РежимПросмотраСпискаИерархическийСписок", "3d4ad3b1-17de-4cf1-a2e4-0c2c83a5b5c2", 0},
    {"PictureLib.ListViewModeList", u8"РежимПросмотраСпискаСписок", "c757209d-a87f-4410-b1a3-76000178f1f0", 0},
    {"PictureLib.ListViewModeTree", u8"РежимПросмотраСпискаДерево", "da9ac044-0ff7-4bcf-a441-3187bd1d951f", 0},
    {"PictureLib.LoadReportSettings", u8"ЗагрузитьНастройкиОтчета", "283ecabd-aaed-41d1-ad46-6cca91c29120", 0},
    {"PictureLib.Magnifier", u8"Лупа", "", -700},
    {"PictureLib.MarkToDelete", u8"ПометитьНаУдаление", "18492a87-2fe4-44af-b218-304897fed020", 0},
    {"PictureLib.Message", u8"Сообщение", "78da2c47-172f-4d57-ab52-a06e40548136", 0},
    {"PictureLib.MessageHistory", u8"ИсторияСообщений", "d08abfb8-44b6-4b0f-bad2-e235c6a718c3", 0},
    {"PictureLib.MoveDown", u8"ПереместитьВниз", "", -4},
    {"PictureLib.MoveItem", u8"ПеренестиЭлемент", "37e91e77-93ce-4c3b-8d30-a9d8cfd3d3b0", 0},
    {"PictureLib.MoveLeft", u8"ПереместитьВлево", "", -8},
    {"PictureLib.MoveRight", u8"ПереместитьВправо", "", -9},
    {"PictureLib.MoveUp", u8"ПереместитьВверх", "", -3},
    {"PictureLib.NestedTable", u8"ВложеннаяТаблица", "52b637e5-f95f-4c70-9a72-2a4b5a9df449", 0},
    {"PictureLib.NewConversation", u8"НовоеОбсуждение", "9c7f3c8c-a4b4-4a0a-84c8-d60d9feeca16", 0},
    {"PictureLib.NewWindow", u8"НовоеОкно", "eb47324b-85f9-4172-9315-bba8015d9970", 0},
    {"PictureLib.Next", u8"Следующий", "9cf611dc-2370-4357-910d-a2b49c7a1ec6", 0},
    {"PictureLib.Notifications", u8"Оповещения", "928075d1-b90b-416c-b0b2-c3104cf084aa", 0},
    {"PictureLib.Notify", u8"Оповещать", "d66b6f73-53b8-49b9-8efc-33c54aa06e3f", 0},
    {"PictureLib.OpenFile", u8"ОткрытьФайл", "785362cb-3756-48ed-87d2-292ded17054a", 0},
    {"PictureLib.OpenFromMainServer", u8"ОткрытьСОсновногоСервера", "b4ea245b-70ce-4777-a321-c7eb09839643", 0},
    {"PictureLib.OpenFromStandaloneServer", u8"ОткрытьСАвтономногоСервера", "3bf7bd14-2232-4f53-b3b3-59a8c683f9b0", 0},
    {"PictureLib.OutputList", u8"ВывестиСписок", "c2e2d966-5b7f-4699-903b-28a6f50d5471", 0},
    {"PictureLib.Parameters", u8"Параметры", "835db646-1531-494b-b7c1-3239b0080bcb", 0},
    {"PictureLib.Picture", u8"Картинка", "64837726-d2a2-4682-a788-737423e80013", 0},
    {"PictureLib.PivotChart", u8"СводнаяДиаграмма", "79bf535f-2256-4ebb-bb8d-c26f3dd1a3de", 0},
    {"PictureLib.Post", u8"Провести", "20ebc47b-f4d9-439c-acd3-fdc624fbac2a", 0},
    {"PictureLib.Previous", u8"Предыдущий", "584b470d-ba34-4b25-9620-8de4066ffeaa", 0},
    {"PictureLib.Print", u8"Печать", "", -13},
    {"PictureLib.PrintImmediately", u8"ПечатьСразу", "0abdab67-5c90-4296-8168-239d22024d11", 0},
    {"PictureLib.Properties", u8"Свойства", "b4c7ab2c-bcda-4468-a28f-5fee93838c4e", 0},
    {"PictureLib.QueryWizard", u8"КонструкторЗапроса", "1f046bc2-d6c5-46a3-a459-b2c0508f86fb", 0},
    {"PictureLib.QueryWizardCreateNestedQuery", u8"КонструкторЗапросаСоздатьВложенныйЗапрос", "18bca3d7-a7a5-41df-a180-4dff9c217f43", 0},
    {"PictureLib.QueryWizardCreateTempTableDescription", u8"КонструкторЗапросаСоздатьОписаниеВременнойТаблицы", "7604cff7-5cc6-4f88-8d16-504f01b92a3c", 0},
    {"PictureLib.QueryWizardCreateTempTableDropQuery", u8"КонструкторЗапросаСоздатьЗапросУничтоженияВременнойТаблицы", "7df3febb-2640-41b7-ad8b-7a23b7ad4aec", 0},
    {"PictureLib.QueryWizardNestedQuery", u8"КонструкторЗапросаВложенныйЗапрос", "c5501b77-0070-46e3-8ebd-f04a61eb9a73", 0},
    {"PictureLib.QueryWizardReplaceTable", u8"КонструкторЗапросаЗаменитьТаблицу", "a9481ba4-dc85-4112-9c50-f9f340a61298", 0},
    {"PictureLib.QueryWizardShowChangesTables", u8"КонструкторЗапросаОтображатьТаблицыИзменений", "270de5f0-f2df-4845-9fde-30b1ec486217", 0},
    {"PictureLib.QueryWizardTableParameters", u8"КонструкторЗапросаПараметрыТаблицы", "fe740df0-d828-4241-a12f-7414e12302e8", 0},
    {"PictureLib.QueryWizardTempTable", u8"КонструкторЗапросаВременнаяТаблица", "64ca52ee-f1a3-468f-8055-311935077515", 0},
    {"PictureLib.QueryWizardTempTableDescription", u8"КонструкторЗапросаОписаниеВременнойТаблицы", "6b322d7c-3fa2-437d-b311-fd70c4c7ed46", 0},
    {"PictureLib.QueryWizardTempTablesGroup", u8"КонструкторЗапросаГруппаВременныхТаблиц", "49369551-39dc-4adb-8795-5ab619c6c2bd", 0},
    {"PictureLib.ReadChanges", u8"ПрочитатьИзменения", "83c8f18d-8701-41f3-bef4-53f88adbb868", 0},
    {"PictureLib.Refresh", u8"Обновить", "fc4f29e0-d168-4fe0-8e64-e982fabf2595", 0},
    {"PictureLib.Rename", u8"Переименовать", "c8a269ff-5b6d-4f42-9fa6-369d7b492aa7", 0},
    {"PictureLib.Replace", u8"Заменить", "6cb69e7f-fe19-4f64-bfb5-1a4fad6c2ef9", 0},
    {"PictureLib.Report", u8"Отчет", "db817ee1-fd28-4e7f-bb4a-53686b2b153c", 0},
    {"PictureLib.ReportSettings", u8"НастройкиОтчета", "942e0303-a3ec-4fe8-887c-5aea8516d424", 0},
    {"PictureLib.Reread", u8"Перечитать", "8f29e0e2-d5e6-41e8-a34d-9a0288156322", 0},
    {"PictureLib.Resource", u8"Ресурс", "d6eefec0-792a-4720-8933-e2a57f9e312c", 0},
    {"PictureLib.RestoreValues", u8"ВосстановитьЗначения", "a7707ed1-39b0-418f-974d-4d500d27a9c6", 0},
    {"PictureLib.RotateClockwise", u8"ПовернутьПоЧасовойСтрелке", "c7f70aa3-b944-4efe-97e3-0fa3bda3cd88", 0},
    {"PictureLib.RotateCounterclockwise", u8"ПовернутьПротивЧасовойСтрелки", "a43fcd1b-ad8d-4318-9d55-fd1ba086e65b", 0},
    {"PictureLib.SaveFile", u8"СохранитьФайл", "818ab7d0-4654-4542-bd5e-fd9d1352b5a1", 0},
    {"PictureLib.SaveReportSettings", u8"СохранитьНастройкиОтчета", "b5a0aaba-3a83-4a71-b6f9-24aae1574681", 0},
    {"PictureLib.SaveValues", u8"СохранитьЗначения", "23f940bf-7381-4c2b-85a1-e541ed428042", 0},
    {"PictureLib.ScheduledJob", u8"РегламентноеЗадание", "1970a480-9b38-405e-9d9e-8209f3fad5f1", 0},
    {"PictureLib.ScheduledJobs", u8"РегламентныеЗадания", "6206a729-16e5-4e32-b53c-122de4e30c8d", 0},
    {"PictureLib.SearchControl", u8"УправлениеПоиском", "fc6a06a8-1308-4385-b1b2-9d302d2054ed", 0},
    {"PictureLib.Select", u8"Выбрать", "", -100},
    {"PictureLib.SendMessage", u8"ОтправитьСообщение", "be23a908-fe1b-44df-be94-d0f6e8353abe", 0},
    {"PictureLib.SetDateInterval", u8"УстановитьИнтервал", "58174855-39be-462e-8723-cb2d95182146", 0},
    {"PictureLib.SetTime", u8"УстановитьВремя", "55ef0776-5ee4-4daf-9a9b-70d63643ab8d", 0},
    {"PictureLib.Setting", u8"Настройка", "caf2e58b-ca3d-4b63-82c9-f21f1c9bc9eb", 0},
    {"PictureLib.SettingsStorage", u8"ХранилищеНастроек", "6b909f65-95a4-4697-8ca0-c8f331227b9a", 0},
    {"PictureLib.ShowData", u8"ПоказатьДанные", "a064544f-6037-48ca-b19f-8ad63e43af23", 0},
    {"PictureLib.ShowInList", u8"ПоказатьВСписке", "9c96aa25-d656-4b3d-ab3e-81d9718da238", 0},
    {"PictureLib.ShowPassword", u8"ПоказатьПароль", "97f87955-b88a-4225-a0d8-03af981ecd86", 0},
    {"PictureLib.Sort", u8"Сортировка", "a594c8a1-7218-420a-860f-7b493c5e65c4", 0},
    {"PictureLib.SortList", u8"СортироватьСписок", "fafe4c1f-c265-4220-a0e1-8f82af26b72e", 0},
    {"PictureLib.SortListAsc", u8"СортироватьСписокПоВозрастанию", "91022b99-b610-48ad-954e-a297848081ce", 0},
    {"PictureLib.SortListDesc", u8"СортироватьСписокПоУбыванию", "1fa32fdb-a180-418f-a6eb-db7516b7a30b", 0},
    {"PictureLib.SortedAsc", u8"ОтсортированоПоВозрастанию", "e4c49dfb-ef8e-4f4a-9d01-9536ba61f944", 0},
    {"PictureLib.SortedDesc", u8"ОтсортированоПоУбыванию", "34c981c1-f0bd-43e0-a0cf-c2a9cd648b91", 0},
    {"PictureLib.SpreadsheetDeleteComment", u8"ТабличныйДокументУдалитьПримечание", "7c75b1df-1fdc-471f-aae6-6b7870318cd4", 0},
    {"PictureLib.SpreadsheetDeletePageBreak", u8"ТабличныйДокументУдалитьРазрывСтраницы", "aa96f4bb-cf28-4dad-bc42-5ed53de95c0c", 0},
    {"PictureLib.SpreadsheetInsertComment", u8"ТабличныйДокументВставитьПримечание", "03665ff1-3a05-41d1-96d3-04bda2d8ede3", 0},
    {"PictureLib.SpreadsheetInsertPageBreak", u8"ТабличныйДокументВставитьРазрывСтраницы", "26518e18-e364-475a-8026-e41134658b2a", 0},
    {"PictureLib.SpreadsheetReadOnly", u8"ТабличныйДокументТолькоПросмотр", "2846af8d-af84-47e3-82b9-01b01f960426", 0},
    {"PictureLib.SpreadsheetShowComments", u8"ТабличныйДокументОтображатьПримечания", "bc61d1e7-2d40-4e93-8630-cce840bdcf99", 0},
    {"PictureLib.SpreadsheetShowGrid", u8"ТабличныйДокументОтображатьСетку", "3646acb9-a91e-4163-bbe1-2006041cd65d", 0},
    {"PictureLib.SpreadsheetShowGroups", u8"ТабличныйДокументОтображатьГруппировки", "702a9e16-0bb6-4efb-af11-10faf1e6ee87", 0},
    {"PictureLib.SpreadsheetShowHeaders", u8"ТабличныйДокументОтображатьЗаголовки", "46598f81-5f95-4485-9b33-bfe4fd1276d0", 0},
    {"PictureLib.StartVideoconference", u8"НачатьВидеоконференцию", "e7f605f9-53d4-4e07-b56a-4715dc3a3e50", 0},
    {"PictureLib.Stop", u8"Остановить", "1cd7b762-ec6a-4e92-ac9a-1832be228ec3", 0},
    {"PictureLib.SwitchActivity", u8"ПереключитьАктивность", "6e3687cf-a8d1-446a-833a-bfaf38516353", 0},
    {"PictureLib.SyncContents", u8"НайтиВСодержании", "3bdc16c8-6a96-4467-9442-a8e4804b3fa2", 0},
    {"PictureLib.Task", u8"Задача", "37cf7cc0-abad-4385-b597-6fd2d8dc085a", 0},
    {"PictureLib.TaskObject", u8"ЗадачаОбъект", "b9e2dae2-b205-4442-aee5-802cd82f5199", 0},
    {"PictureLib.Today", u8"Сегодня", "6ca1af75-2aa5-48a6-820d-efa0ccb8f4f1", 0},
    {"PictureLib.UncheckAll", u8"СнятьФлажки", "", -11},
    {"PictureLib.UndoPosting", u8"ОтменаПроведения", "8ca4ea33-603d-4992-8a41-c7924b5bd40b", 0},
    {"PictureLib.User", u8"Пользователь", "6ff3ddbd-56e3-4ddf-a5bf-048c1e2dfb2f", 0},
    {"PictureLib.UserWithAuthentication", u8"ПользовательСАутентификацией", "75a40cc4-c719-4c3f-91ea-fc5787bc34ca", 0},
    {"PictureLib.UserWithoutNecessaryProperties", u8"ПользовательБезНеобходимыхСвойств", "f16ab927-3ac6-4cdd-bcf1-d8acf005a255", 0},
    {"PictureLib.ViewByOwner", u8"ПросмотрПоВладельцу", "683fc04f-e189-49b7-92a9-f835c36f5fb2", 0},
    {"PictureLib.Write", u8"Записать", "894cf65b-4109-4533-a1d7-c87b1fcc80a3", 0},
    {"PictureLib.WriteAndClose", u8"ЗаписатьИЗакрыть", "e6fc55a0-3d58-4b15-bdd3-717453929598", 0},
    {"PictureLib.WriteChanges", u8"ЗаписатьИзменения", "f62488ee-f90c-47f7-929d-f42ec11a1e63", 0},
    {"PictureLib.Zoom", u8"ИзменитьМасштаб", "b9cb1339-815d-4e11-84d3-aebfa5a58459", 0},
    {"PictureLib.ZoomIn", u8"УвеличитьМасштаб", "", -16},
    {"PictureLib.ZoomOut", u8"УменьшитьМасштаб", "", -15},
}};

static_assert(control_identities.size() == 26);

std::vector<HelpControlName> make_help_control_names() {
    return {
#define OOF_HELP_CONTROL(kind_token, public_name_value, api_name_value, russian_name_value) \
        {ControlKind::kind_token, public_name_value, api_name_value, russian_name_value},
#define OOF_HELP_PROPERTY(...)
#define OOF_HELP_EVENT(...)
#define OOF_HELP_FORM_PROPERTY(...)
#define OOF_HELP_FORM_EVENT(...)
#define OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY(...)
#define OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY(...)
#include "generated_help_catalog.inc"
#undef OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_EVENT
#undef OOF_HELP_FORM_PROPERTY
#undef OOF_HELP_EVENT
#undef OOF_HELP_PROPERTY
#undef OOF_HELP_CONTROL
    };
}

std::vector<PropertyDescriptor> make_control_property_descriptors() {
    return {
#define OOF_HELP_CONTROL(...)
#define OOF_HELP_PROPERTY(kind_token, order_value, xml_name_value, api_name_value, russian_name_value, platform_type_value, value_kind_token, api_access_token, version_token) \
        {PropertyId::from_name(api_name_value), DescriptorOwner::control, PropertySurface::control_payload, ControlKind::kind_token, order_value, xml_name_value, api_name_value, russian_name_value, platform_type_value, ValueKind::value_kind_token, initial_value_codec(ValueKind::value_kind_token, platform_type_value), ApiAccess::api_access_token, VersionMask::version_token, PersistenceClass::unclassified, StorageCodec::unclassified, {}},
#define OOF_HELP_EVENT(...)
#define OOF_HELP_FORM_PROPERTY(...)
#define OOF_HELP_FORM_EVENT(...)
#define OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY(...)
#define OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY(...)
#include "generated_help_catalog.inc"
#undef OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_EVENT
#undef OOF_HELP_FORM_PROPERTY
#undef OOF_HELP_EVENT
#undef OOF_HELP_PROPERTY
#undef OOF_HELP_CONTROL
    };
}

std::vector<EventDescriptor> make_control_event_descriptors() {
    return {
#define OOF_HELP_CONTROL(...)
#define OOF_HELP_PROPERTY(...)
#define OOF_HELP_EVENT(kind_token, order_value, xml_name_value, api_name_value, russian_name_value, version_token) \
        {DescriptorOwner::control, ControlKind::kind_token, order_value, xml_name_value, api_name_value, russian_name_value, VersionMask::version_token, PersistenceClass::unclassified, StorageCodec::unclassified, {}},
#define OOF_HELP_FORM_PROPERTY(...)
#define OOF_HELP_FORM_EVENT(...)
#define OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY(...)
#define OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY(...)
#include "generated_help_catalog.inc"
#undef OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_EVENT
#undef OOF_HELP_FORM_PROPERTY
#undef OOF_HELP_EVENT
#undef OOF_HELP_PROPERTY
#undef OOF_HELP_CONTROL
    };
}

std::vector<PropertyDescriptor> make_form_property_descriptors() {
    auto descriptors = std::vector<PropertyDescriptor>{
#define OOF_HELP_CONTROL(...)
#define OOF_HELP_PROPERTY(...)
#define OOF_HELP_EVENT(...)
#define OOF_HELP_FORM_PROPERTY(order_value, xml_name_value, api_name_value, russian_name_value, platform_type_value, value_kind_token, api_access_token, version_token) \
        {PropertyId::from_name(api_name_value), DescriptorOwner::form, PropertySurface::form, ControlKind::panel, order_value, xml_name_value, api_name_value, russian_name_value, platform_type_value, ValueKind::value_kind_token, initial_value_codec(ValueKind::value_kind_token, platform_type_value), ApiAccess::api_access_token, VersionMask::version_token, PersistenceClass::unclassified, StorageCodec::unclassified, {}},
#define OOF_HELP_FORM_EVENT(...)
#define OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY(...)
#define OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY(...)
#include "generated_help_catalog.inc"
#undef OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_EVENT
#undef OOF_HELP_FORM_PROPERTY
#undef OOF_HELP_EVENT
#undef OOF_HELP_PROPERTY
#undef OOF_HELP_CONTROL
    };
    descriptors.push_back({PropertyId::from_name("AutoContextMenu"), DescriptorOwner::form,
        PropertySurface::form, ControlKind::panel, 37, "AutoContextMenu", "AutoContextMenu",
        u8"АвтоКонтекстноеМеню", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
        ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::root_record, {DefaultKind::boolean, "true"}});
    descriptors.push_back({PropertyId::from_name("ContextMenu"), DescriptorOwner::form,
        PropertySurface::form, ControlKind::panel, 38, "ContextMenu", "ContextMenu",
        u8"КонтекстноеМеню", u8"Неопределено ; КоманднаяПанель ; КнопкаКоманднойПанели",
        ValueKind::variant, ValueCodec::context_menu_reference, ApiAccess::read_write,
        VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::root_record, {DefaultKind::undefined, "undefined"}});
    for (const auto& [name, russian_name, default_value, authoring_id] : std::array{
             std::tuple{"EnableGrid", u8"ИспользоватьСетку", "false", 5U},
             std::tuple{"EnableLevelLines", u8"ИспользоватьВыравнивающиеЛинии", "true", 4U}}) {
        PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::form,
            PropertySurface::form, ControlKind::panel, descriptors.size(), name, name,
            russian_name, u8"Булево", ValueKind::boolean, ValueCodec::boolean,
            ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::root_record, {DefaultKind::boolean, default_value}};
        property.designer_only = true;
        property.authoring_id = authoring_id;
        descriptors.push_back(property);
    }
    for (const auto& [name, russian_name, authoring_id] : std::array{
             std::tuple{"GridStepHor", u8"ШагСеткиПоГоризонтали", 6U},
             std::tuple{"GridStepVer", u8"ШагСеткиПоВертикали", 7U}}) {
        PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::form,
            PropertySurface::form, ControlKind::panel, descriptors.size(), name, name,
            russian_name, u8"Число", ValueKind::number, ValueCodec::integer,
            ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::root_record, {DefaultKind::integer, "4"}};
        property.designer_only = true;
        property.authoring_id = authoring_id;
        descriptors.push_back(property);
    }
    descriptors.push_back({PropertyId::from_name("AutoFillCheck"), DescriptorOwner::form,
        PropertySurface::form, ControlKind::panel, descriptors.size(), "AutoFillCheck", "AutoFillCheck",
        u8"АвтоПроверкаЗаполнения", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
        ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::root_record, {DefaultKind::boolean, "true"}});
    return descriptors;
}

std::vector<PropertyDescriptor> make_form_extension_property_descriptors() {
    static constexpr std::array autonumeration_members{
        std::string_view{"Auto"}, std::string_view{"DontUse"}};
    static constexpr std::array folders_and_items_members{
        std::string_view{"Items"}, std::string_view{"Folders"}, std::string_view{"FoldersAndItems"}};
    static constexpr std::array posting_mode_members{
        std::string_view{"Regular"}, std::string_view{"RealTime"},
        std::string_view{"Ask"}, std::string_view{"Auto"}};
    static constexpr std::array auto_time_members{
        std::string_view{"DontUse"}, std::string_view{"Last"}, std::string_view{"First"},
        std::string_view{"CurrentOrLast"}, std::string_view{"CurrentOrFirst"}};
    const auto make_descriptor = [](std::size_t order, std::string_view xml_name,
        std::string_view api_name, std::u8string_view russian_name,
        std::u8string_view platform_type, std::string_view enumeration_type,
        std::span<const std::string_view> members, std::string_view default_value,
        FormExtensionKind kind = FormExtensionKind::catalog_item) {
        PropertyDescriptor descriptor{
            PropertyId::from_name(api_name), DescriptorOwner::form, PropertySurface::form_extension,
            ControlKind::panel, order, xml_name, api_name, russian_name, platform_type,
            ValueKind::enumeration, ValueCodec::enumeration, ApiAccess::read_write,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable, StorageCodec::root_record,
            {DefaultKind::enumeration, default_value}};
        descriptor.enumeration_type = enumeration_type;
        descriptor.enumeration_members = members;
        descriptor.extension_kind = kind;
        return descriptor;
    };
    std::vector<PropertyDescriptor> descriptors;
    for (const auto kind : {FormExtensionKind::catalog_item, FormExtensionKind::characteristic_item,
                            FormExtensionKind::business_process, FormExtensionKind::task}) {
        descriptors.push_back(make_descriptor(0, "Autonumeration", "Autonumeration", u8"Автонумерация",
            u8"АвтонумерацияВФорме", "AutonumerationInForm", autonumeration_members, "AutonumerationInForm.Auto", kind));
    }
    for (const auto kind : {FormExtensionKind::catalog_item, FormExtensionKind::characteristic_item}) {
        descriptors.push_back(make_descriptor(1, "UseForFoldersAndItems", "UseForFoldersAndItems",
            u8"ИспользованиеДляГруппИЭлементов", u8"ИспользованиеГруппИЭлементов",
            "FoldersAndItemsUse", folders_and_items_members, "FoldersAndItemsUse.Items", kind));
    }
    PropertyDescriptor repost{PropertyId::from_name("RepostOnWrite"), DescriptorOwner::form,
        PropertySurface::form_extension, ControlKind::panel, 0, "RepostOnWrite", "RepostOnWrite",
        u8"ПриЗаписиПерепроводить", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
        ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::root_record, {DefaultKind::boolean, "true"}};
    repost.extension_kind = FormExtensionKind::document;
    descriptors.push_back(repost);
    descriptors.push_back(make_descriptor(1, "UsePostingMode", "UsePostingMode",
        u8"ИспользоватьРежимПроведения", u8"ИспользованиеРежимаПроведения",
        "PostingModeUse", posting_mode_members, "PostingModeUse.Auto", FormExtensionKind::document));
    descriptors.push_back(make_descriptor(2, "AutoTime", "AutoTime", u8"АвтоВремя",
        u8"РежимАвтоВремя", "AutoTimeMode", auto_time_members,
        "AutoTimeMode.CurrentOrLast", FormExtensionKind::document));
    descriptors.push_back(make_descriptor(3, "Autonumeration", "Autonumeration", u8"Автонумерация",
        u8"АвтонумерацияВФорме", "AutonumerationInForm", autonumeration_members,
        "AutonumerationInForm.Auto", FormExtensionKind::document));
    for (const auto kind : {FormExtensionKind::data_processor, FormExtensionKind::report}) {
        PropertyDescriptor save{PropertyId::from_name("SaveValues"), DescriptorOwner::form,
            PropertySurface::form_extension, ControlKind::panel, 0, "SaveValues", "SaveValues",
            u8"Сохранять значения", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
            ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::root_record, {DefaultKind::boolean, "false"}};
        save.extension_kind = kind;
        save.designer_only = true;
        descriptors.push_back(save);
        PropertyDescriptor restore{PropertyId::from_name("RestoreValuesOnOpen"), DescriptorOwner::form,
            PropertySurface::form_extension, ControlKind::panel, 1, "RestoreValuesOnOpen", "RestoreValuesOnOpen",
            u8"ВосстанавливатьЗначенияПриОткрытии", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
            ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::root_record, {DefaultKind::boolean, "true"}};
        restore.extension_kind = kind;
        descriptors.push_back(restore);
    }
    PropertyDescriptor result{PropertyId::from_name("ReportResult"), DescriptorOwner::form,
        PropertySurface::form_extension, ControlKind::panel, 2, "ReportResult", "ReportResult",
        u8"РезультатОтчета", u8"ПолеТабличногоДокумента ; Неопределено", ValueKind::variant,
        ValueCodec::control_reference, ApiAccess::read_write, VersionMask::platform_8_5,
        PersistenceClass::persisted_editable, StorageCodec::root_record,
        {DefaultKind::undefined, "undefined"}};
    result.extension_kind = FormExtensionKind::report;
    descriptors.push_back(result);
    return descriptors;
}

std::vector<EventDescriptor> make_form_event_descriptors() {
    auto descriptors = std::vector<EventDescriptor>{
#define OOF_HELP_CONTROL(...)
#define OOF_HELP_PROPERTY(...)
#define OOF_HELP_EVENT(...)
#define OOF_HELP_FORM_PROPERTY(...)
#define OOF_HELP_FORM_EVENT(order_value, xml_name_value, api_name_value, russian_name_value, version_token) \
        {DescriptorOwner::form, ControlKind::panel, order_value, xml_name_value, api_name_value, russian_name_value, VersionMask::version_token, PersistenceClass::unclassified, StorageCodec::unclassified, {}},
#define OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY(...)
#define OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY(...)
#include "generated_help_catalog.inc"
#undef OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_EVENT
#undef OOF_HELP_FORM_PROPERTY
#undef OOF_HELP_EVENT
#undef OOF_HELP_PROPERTY
#undef OOF_HELP_CONTROL
    };
    struct ExtensionEvent {
        std::string_view name;
        std::u8string_view russian_name;
        std::uint32_t storage_id;
        FormExtensionKind extension;
    };
    constexpr std::array<ExtensionEvent, 6> extension_events{{
        {"BeforeWrite", u8"ПередЗаписью", 80000U, FormExtensionKind::catalog_item},
        {"OnWrite", u8"ПриЗаписи", 80001U, FormExtensionKind::catalog_item},
        {"AfterWrite", u8"ПослеЗаписи", 80002U, FormExtensionKind::catalog_item},
        {"OnDataChange", u8"ПриИзмененииДанных", 80003U, FormExtensionKind::catalog_item},
        {"BeforeSaveValues", u8"ПередСохранениемЗначений", 80000U, FormExtensionKind::data_processor},
        {"AfterRestoreValues", u8"ПослеВосстановленияЗначений", 80001U, FormExtensionKind::data_processor},
    }};
    static constexpr std::array object_scope{FormExtensionKind::catalog_item, FormExtensionKind::document,
        FormExtensionKind::characteristic_item, FormExtensionKind::exchange_plan_node,
        FormExtensionKind::business_process, FormExtensionKind::task,
        FormExtensionKind::information_register_record, FormExtensionKind::information_register_record_set,
        FormExtensionKind::constants, FormExtensionKind::calculation_type_item, FormExtensionKind::chart_of_accounts_item};
    static constexpr std::array data_change_scope{FormExtensionKind::catalog_item, FormExtensionKind::document,
        FormExtensionKind::characteristic_item, FormExtensionKind::business_process};
    static constexpr std::array settings_scope{FormExtensionKind::data_processor, FormExtensionKind::report};
    for (const auto& event : extension_events) {
        descriptors.push_back({DescriptorOwner::form, ControlKind::panel, descriptors.size(),
            event.name, event.name, event.russian_name, VersionMask::platform_8_5,
            PersistenceClass::persisted_editable, StorageCodec::event_record,
            "e1692cc2-605b-4535-84dd-28440238746c", event.storage_id,
            event.extension == FormExtensionKind::data_processor ? std::span<const FormExtensionKind>{settings_scope} :
            event.name == "OnDataChange" ? std::span<const FormExtensionKind>{data_change_scope} :
            std::span<const FormExtensionKind>{object_scope}});
    }
    return descriptors;
}

std::vector<PropertyDescriptor> make_control_extension_property_descriptors() {
    auto descriptors = std::vector<PropertyDescriptor>{
#define OOF_HELP_CONTROL(...)
#define OOF_HELP_PROPERTY(...)
#define OOF_HELP_EVENT(...)
#define OOF_HELP_FORM_PROPERTY(...)
#define OOF_HELP_FORM_EVENT(...)
#define OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY(order_value, xml_name_value, api_name_value, russian_name_value, platform_type_value, value_kind_token, api_access_token, version_token) \
        {PropertyId::from_name(api_name_value), DescriptorOwner::control, PropertySurface::control_extension, ControlKind::panel, order_value, xml_name_value, api_name_value, russian_name_value, platform_type_value, ValueKind::value_kind_token, initial_value_codec(ValueKind::value_kind_token, platform_type_value), ApiAccess::api_access_token, VersionMask::version_token, PersistenceClass::unclassified, StorageCodec::unclassified, {}},
#define OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY(...)
#include "generated_help_catalog.inc"
#undef OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_EVENT
#undef OOF_HELP_FORM_PROPERTY
#undef OOF_HELP_EVENT
#undef OOF_HELP_PROPERTY
#undef OOF_HELP_CONTROL
    };
    for (const auto name : {"ModifiesData", "SkipOnInput", "FirstInGroup"}) {
        const auto property = std::ranges::find(descriptors, std::string_view{name}, &PropertyDescriptor::api_name);
        if (property == descriptors.end()) {
            throw std::logic_error("missing common Boolean control extension descriptor");
        }
        property->default_value = {DefaultKind::boolean, "false"};
        property->persistence = PersistenceClass::persisted_editable;
        property->storage_codec = StorageCodec::control_info;
    }
    auto control_name = std::ranges::find(descriptors, "Name", &PropertyDescriptor::api_name);
    if (control_name == descriptors.end()) throw std::logic_error("missing control Name");
    control_name->api_access = ApiAccess::read_only;
    control_name->persistence = PersistenceClass::persisted_readonly;
    control_name->storage_codec = StorageCodec::control_info;
    control_name->default_value = {DefaultKind::none, {}};
    const auto data = std::ranges::find(descriptors, "Data", &PropertyDescriptor::api_name);
    const auto value_type = std::ranges::find(descriptors, "ValueType", &PropertyDescriptor::api_name);
    if (data == descriptors.end() || value_type == descriptors.end()) throw std::logic_error("missing control binding descriptor");
    data->persistence = PersistenceClass::persisted_editable;
    data->storage_codec = StorageCodec::binding_record;
    data->default_value = {DefaultKind::string, ""};
    value_type->persistence = PersistenceClass::persisted_editable;
    value_type->storage_codec = StorageCodec::control_info;
    value_type->default_value = {DefaultKind::none, {}};
    const auto auto_context = std::ranges::find(descriptors, std::string_view{"AutoContextMenu"}, &PropertyDescriptor::api_name);
    const auto context = std::ranges::find(descriptors, std::string_view{"ContextMenu"}, &PropertyDescriptor::api_name);
    if (auto_context == descriptors.end() || context == descriptors.end()) {
        throw std::logic_error("missing control context menu descriptor");
    }
    auto_context->default_value = {DefaultKind::boolean, "true"};
    auto_context->persistence = PersistenceClass::persisted_editable;
    auto_context->storage_codec = StorageCodec::root_record;
    context->default_value = {DefaultKind::undefined, "undefined"};
    context->value_codec = ValueCodec::context_menu_reference;
    context->persistence = PersistenceClass::persisted_editable;
    context->storage_codec = StorageCodec::root_record;
    const auto value = std::ranges::find(descriptors, "Value", &PropertyDescriptor::api_name);
    if (value == descriptors.end()) throw std::logic_error("missing control Value descriptor");
    value->value_kind = ValueKind::variant;
    value->persistence = PersistenceClass::runtime_only;
    value->storage_codec = StorageCodec::none;
    value->default_value = {DefaultKind::none, {}};
    const auto default_button = std::ranges::find(
        descriptors, std::string_view{"DefaultButton"}, &PropertyDescriptor::api_name);
    if (default_button == descriptors.end()) {
        throw std::logic_error("missing DefaultButton control extension descriptor");
    }
    default_button->control_kind = ControlKind::button;
    default_button->default_value = {DefaultKind::boolean, "false"};
    default_button->persistence = PersistenceClass::persisted_editable;
    default_button->storage_codec = StorageCodec::control_info;
    const auto action_source = std::ranges::find(
        descriptors, std::string_view{"ActionSource"}, &PropertyDescriptor::api_name);
    if (action_source == descriptors.end()) {
        throw std::logic_error("missing ActionSource control extension descriptor");
    }
    action_source->control_kind = model::ControlKind::command_bar;
    action_source->value_kind = ValueKind::object;
    action_source->value_codec = ValueCodec::action_source_reference;
    action_source->default_value = {DefaultKind::undefined, "undefined"};
    action_source->persistence = PersistenceClass::persisted_editable;
    action_source->storage_codec = StorageCodec::control_info;
    return descriptors;
}

std::vector<PropertyDescriptor> make_panel_placement_property_descriptors() {
    return {
#define OOF_HELP_CONTROL(...)
#define OOF_HELP_PROPERTY(...)
#define OOF_HELP_EVENT(...)
#define OOF_HELP_FORM_PROPERTY(...)
#define OOF_HELP_FORM_EVENT(...)
#define OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY(...)
#define OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY(order_value, xml_name_value, api_name_value, russian_name_value, platform_type_value, value_kind_token, api_access_token, version_token) \
        {PropertyId::from_name(api_name_value), DescriptorOwner::control, PropertySurface::panel_placement, ControlKind::panel, order_value, xml_name_value, api_name_value, russian_name_value, platform_type_value, ValueKind::value_kind_token, panel_placement_value_codec(ValueKind::value_kind_token, platform_type_value), ApiAccess::api_access_token, VersionMask::version_token, PersistenceClass::unclassified, StorageCodec::unclassified, {}},
#include "generated_help_catalog.inc"
#undef OOF_HELP_PANEL_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_CONTROL_EXTENSION_PROPERTY
#undef OOF_HELP_FORM_EVENT
#undef OOF_HELP_FORM_PROPERTY
#undef OOF_HELP_EVENT
#undef OOF_HELP_PROPERTY
#undef OOF_HELP_CONTROL
    };
}

template <typename Descriptor>
void sort_and_validate_order(std::vector<Descriptor>& descriptors, std::string_view owner) {
    std::ranges::sort(descriptors, {}, &Descriptor::order);
    for (std::size_t index = 1; index < descriptors.size(); ++index) {
        if (descriptors[index - 1].order == descriptors[index].order) {
            throw std::logic_error(
                "duplicate ordinary-form help order for " + std::string(owner));
        }
    }
}

bool requires_storage(PersistenceClass classification) noexcept {
    return classification == PersistenceClass::unclassified ||
           classification == PersistenceClass::persisted_editable ||
           classification == PersistenceClass::persisted_readonly ||
           classification == PersistenceClass::version_specific;
}

bool requires_default(const PropertyDescriptor& descriptor) noexcept {
    return requires_storage(descriptor.persistence) &&
           descriptor.api_access != ApiAccess::read_only;
}

void classify_property(
    std::vector<PropertyDescriptor>& descriptors,
    std::string_view name,
    StorageCodec storage_codec,
    DefaultKind default_kind,
    std::string_view default_value) {
    const auto descriptor = std::ranges::find(
        descriptors,
        name,
        &PropertyDescriptor::api_name);
    if (descriptor == descriptors.end()) {
        throw std::logic_error("missing property for proven storage override: " + std::string(name));
    }
    descriptor->persistence = PersistenceClass::persisted_editable;
    descriptor->storage_codec = storage_codec;
    descriptor->default_value = {default_kind, default_value};
}

void add_gantt_chart_data_properties(
    std::array<std::vector<PropertyDescriptor>, control_kind_count>& properties) {
    auto& gantt = properties[static_cast<std::size_t>(ControlKind::gantt_chart)];
    gantt.push_back({
        PropertyId::from_name("AutoFullInterval"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::gantt_chart, 5,
        "AutoFullInterval", "AutoFullInterval", u8"АвтоОпределениеПолногоИнтервала", u8"Булево",
        ValueKind::boolean, ValueCodec::boolean, ApiAccess::read_write,
        VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_editable,
        StorageCodec::control_info, {DefaultKind::boolean, "true"}});
    gantt.push_back({
        PropertyId::from_name("FullIntervalBegin"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::gantt_chart, 6,
        "FullIntervalBegin", "FullIntervalBegin", u8"НачалоПолногоИнтервала", u8"Дата",
        ValueKind::date_time, ValueCodec::date, ApiAccess::read_only,
        VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_readonly,
        StorageCodec::control_info, {DefaultKind::undefined, "undefined"}});
    gantt.push_back({
        PropertyId::from_name("FullIntervalEnd"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::gantt_chart, 7,
        "FullIntervalEnd", "FullIntervalEnd", u8"КонецПолногоИнтервала", u8"Дата",
        ValueKind::date_time, ValueCodec::date, ApiAccess::read_only,
        VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_readonly,
        StorageCodec::control_info, {DefaultKind::undefined, "undefined"}});
    gantt.push_back({
        PropertyId::from_name("VisualBegin"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::gantt_chart, 8,
        "VisualBegin", "VisualBegin", u8"Начало видимой области", u8"Дата",
        ValueKind::date_time, ValueCodec::date, ApiAccess::unknown,
        VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_editable,
        StorageCodec::control_info, {DefaultKind::undefined, "undefined"}});
    gantt.back().designer_only = true;
    for (const auto& field : gantt_shell_properties) {
        gantt.push_back({
            field.id(), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::gantt_chart, gantt.size(),
            field.name, field.name, field.russian_name, field.russian_type,
            field.kind, field.codec, field.designer_only ? ApiAccess::unknown : ApiAccess::read_write,
            VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, field.default_value});
        auto& property = gantt.back();
        property.enumeration_type = field.enumeration_type;
        property.enumeration_members = field.members;
        property.designer_only = field.designer_only;
    }
}

void apply_proven_storage_overrides(
    std::array<std::vector<PropertyDescriptor>, control_kind_count>& properties,
    std::vector<PropertyDescriptor>& panel_placement_properties,
    std::vector<PropertyDescriptor>& form_properties,
    std::array<std::vector<EventDescriptor>, control_kind_count>& events) {
    // These inherited colors are exposed by the platform even if the help omits them.
    const auto inherit_colors = [&](ControlKind kind, ControlKind source, std::initializer_list<std::string_view> names) {
        auto& target = properties[static_cast<std::size_t>(kind)];
        const auto& source_properties = properties[static_cast<std::size_t>(source)];
        for (const auto name : names) {
            if (std::ranges::find(target, name, &PropertyDescriptor::api_name) != target.end()) continue;
            const auto inherited = std::ranges::find(source_properties, name, &PropertyDescriptor::api_name);
            if (inherited == source_properties.end()) throw std::logic_error("missing inherited control color descriptor");
            auto descriptor = *inherited;
            descriptor.control_kind = kind;
            descriptor.order = target.size();
            target.push_back(descriptor);
        }
    };
    for (const auto kind : {ControlKind::button, ControlKind::input_field, ControlKind::choice_field})
        inherit_colors(kind, ControlKind::label_decoration, {"BackColor", "TextColor"});
    inherit_colors(ControlKind::check_box, ControlKind::input_field, {"ButtonBackColor", "ButtonTextColor"});
    const auto classify_shared_control_property = [&](std::string_view name,
                                                      StorageCodec storage_codec,
                                                      DefaultKind default_kind,
                                                      std::string_view default_value,
                                                      std::initializer_list<ControlKind> controls) {
        for (const ControlKind kind : controls) {
            classify_property(properties[static_cast<std::size_t>(kind)], name, storage_codec,
                default_kind, default_value);
        }
    };

    auto& active_x = properties[static_cast<std::size_t>(ControlKind::active_x_control)];
    classify_property(active_x, "CLSID", StorageCodec::control_info, DefaultKind::none, {});
    const auto active_x_state = std::ranges::find(active_x, "State", &PropertyDescriptor::api_name);
    if (active_x_state == active_x.end()) throw std::logic_error("missing ActiveX State descriptor");
    active_x_state->persistence = PersistenceClass::unsupported_by_platform;
    for (const auto& [name, russian] : std::array{
             std::pair{"ExtentX", u8"Горизонтальный размер"},
             std::pair{"ExtentY", u8"Вертикальный размер"},
             std::pair{"ViewMode", u8"Режим просмотра"}}) {
        active_x.push_back({PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::active_x_control, active_x.size(),
            name, name, russian, u8"Число", ValueKind::number, ValueCodec::integer32, ApiAccess::read_write,
            VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_editable, StorageCodec::control_info,
            {DefaultKind::integer, "0"}});
    }
    active_x.push_back({PropertyId::from_name("FolderView"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::active_x_control, active_x.size(),
        "FolderView", "FolderView", u8"Представление папки", u8"РежимПросмотраПапки",
        ValueKind::enumeration, ValueCodec::enumeration, ApiAccess::read_write,
        VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_editable, StorageCodec::control_info,
        {DefaultKind::enumeration, "WebBrowserFolderView.Default"}, "WebBrowserFolderView",
        web_browser_folder_views});
    for (const auto& [name, russian] : std::array{
             std::pair{"Offline", u8"Автономный режим"},
             std::pair{"Silent", u8"Без диалоговых окон"},
             std::pair{"RegisterAsBrowser", u8"Регистрация окна браузера"},
             std::pair{"RegisterAsDropTarget", u8"Регистрация получателя перетаскивания"}}) {
        active_x.push_back({PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::active_x_control, active_x.size(),
            name, name, russian, u8"Булево", ValueKind::boolean, ValueCodec::boolean, ApiAccess::read_write,
            VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_editable, StorageCodec::control_info,
            {DefaultKind::boolean, "false"}});
    }

    const auto add_morph_property = [&](std::string_view name, std::u8string_view russian,
        std::u8string_view russian_type, ValueCodec codec, ValueKind kind, DefaultValue default_value) {
        active_x.push_back({PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::active_x_control, active_x.size(),
            name, name, russian, russian_type, kind, codec, ApiAccess::read_write,
            VersionMask::platform_8_2_and_8_5, PersistenceClass::persisted_editable, StorageCodec::control_info,
            default_value});
    };
    const auto add_morph_flag = [&](const FormsTextBoxBoolean& flag) {
        add_morph_property(flag.name, flag.russian_name, u8"Булево", ValueCodec::boolean, ValueKind::boolean,
            {DefaultKind::boolean, flag.factory_default() ? "true" : "false"});
    };
    add_morph_property("MaxLength", u8"Максимальная длина", u8"Число", ValueCodec::unsigned32,
        ValueKind::number, {DefaultKind::integer, "0"});
    // Keep the relative order of existing properties in the public XML sequence.
    constexpr auto existing_flags = 3;
    for (const auto& flag : std::span{forms_text_box_booleans}.first<existing_flags>()) add_morph_flag(flag);
    add_morph_property("BackColor", u8"Цвет фона", u8"Цвет", ValueCodec::color, ValueKind::color, {DefaultKind::none, {}});
    add_morph_property("ForeColor", u8"Цвет текста", u8"Цвет", ValueCodec::color, ValueKind::color, {DefaultKind::none, {}});
    add_morph_property("Font", u8"Шрифт", u8"Шрифт", ValueCodec::font, ValueKind::font, {DefaultKind::none, {}});
    add_morph_property("PasswordChar", u8"Символ маски пароля", u8"Строка", ValueCodec::string, ValueKind::string,
        {DefaultKind::string, ""});
    for (const auto& flag : std::span{forms_text_box_booleans}.subspan<existing_flags>()) add_morph_flag(flag);
    add_morph_property("Caption", u8"Заголовок", u8"Строка", ValueCodec::string, ValueKind::string,
        {DefaultKind::none, {}});
    // The inherited Value is the runtime value of the 1C control.
    add_morph_property("InitialValue", u8"Начальное значение", u8"Строка", ValueCodec::string, ValueKind::string,
        {DefaultKind::none, {}});

    auto& spreadsheet_properties = properties[static_cast<std::size_t>(ControlKind::spreadsheet_document_field)];
    // SpreadsheetDocumentField inherits the document API; these members are absent from its own help list.
    for (const auto& [name, russian, default_value] : std::array{
        std::tuple{"ReadOnly", u8"ТолькоПросмотр", "false"},
        std::tuple{"ShowGrid", u8"ОтображатьСетку", "false"},
        std::tuple{"ShowHeaders", u8"ОтображатьЗаголовки", "false"},
        std::tuple{"ShowGroups", u8"ОтображатьГруппировки", "true"},
        std::tuple{"BlackAndWhiteView", u8"ЧерноБелыйПросмотр", "false"}}) {
        spreadsheet_properties.push_back(PropertyDescriptor{
            PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::spreadsheet_document_field,
            static_cast<std::uint32_t>(spreadsheet_properties.size()), name, name, russian, u8"Булево",
            ValueKind::boolean, ValueCodec::boolean, ApiAccess::read_write,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::boolean, default_value}});
    }
    for (const auto& [name, russian, default_value, authoring_id, designer_only] : std::array{
        std::tuple{"Protection", u8"Защита", "false", 20U, false},
        std::tuple{"SavePosition", u8"Сохранять позицию", "false", 22U, true},
        std::tuple{"SaveFixedPosition", u8"Сохранять позицию фиксации", "true", 25U, true}}) {
        PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::spreadsheet_document_field,
            spreadsheet_properties.size(), name, name, russian, u8"Булево",
            ValueKind::boolean, ValueCodec::boolean, designer_only ? ApiAccess::unknown : ApiAccess::read_write,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::boolean, default_value}};
        property.authoring_id = authoring_id;
        property.designer_only = designer_only;
        spreadsheet_properties.push_back(property);
    }
    for (const auto name : {"Enabled", "VerticalScrollBar", "HorizontalScrollBar", "EnableStartDrag", "EnableDrag"}) {
        classify_property(spreadsheet_properties, name, StorageCodec::control_info, DefaultKind::boolean, "true");
    }
    classify_property(spreadsheet_properties, "BorderColor", StorageCodec::control_info, DefaultKind::color, "automatic");
    classify_property(spreadsheet_properties, "Border", StorageCodec::control_info, DefaultKind::border, "StyleBorders.ControlBorder");
    classify_property(spreadsheet_properties, "ShowSelection", StorageCodec::control_info, DefaultKind::enumeration,
        "SpreadsheetDocumentSelectionShowModeType.WhenActive");
    spreadsheet_properties.push_back(PropertyDescriptor{
        PropertyId::from_name("UseEnlargedDisplayMetrics"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::spreadsheet_document_field, spreadsheet_properties.size(),
        "UseEnlargedDisplayMetrics", "UseEnlargedDisplayMetrics", u8"Увеличенные экранные метрики", u8"Булево",
        ValueKind::boolean, ValueCodec::boolean, ApiAccess::unknown, VersionMask::platform_8_5,
        PersistenceClass::persisted_editable, StorageCodec::control_info, {DefaultKind::boolean, "false"}});
    spreadsheet_properties.back().designer_only = true;

    auto& gantt_properties = properties[static_cast<std::size_t>(ControlKind::gantt_chart)];
    classify_property(gantt_properties, "PeriodicVariantUnit", StorageCodec::control_info, DefaultKind::enumeration, "TimeScaleUnitType.Month");
    classify_property(gantt_properties, "PeriodicVariantRepetition", StorageCodec::control_info, DefaultKind::decimal, "1");

    auto& chart_properties = properties[static_cast<std::size_t>(ControlKind::chart)];
    for (const auto name : {"Series", "Points", "GaugeChartQualityBands"}) {
        auto property = std::ranges::find(chart_properties, name, &PropertyDescriptor::api_name);
        if (property == chart_properties.end()) throw std::logic_error("missing Chart collection descriptor");
        property->api_access = ApiAccess::read_only;
        property->persistence = PersistenceClass::persisted_readonly;
        property->storage_codec = StorageCodec::collection_record;
        property->value_codec = name == std::string_view{"Series"} ? ValueCodec::chart_series_collection :
            name == std::string_view{"Points"} ? ValueCodec::chart_points_collection : ValueCodec::chart_gauge_quality_bands;
        property->default_value = {DefaultKind::none, {}};
        if (name == std::string_view{"GaugeChartQualityBands"}) property->value_kind = ValueKind::collection;
    }
    for (const auto& [name, codec] : {std::pair{"PlotArea", ValueCodec::chart_plot_area}, std::pair{"TitleArea", ValueCodec::chart_title_area}, std::pair{"LegendArea", ValueCodec::chart_legend_area}}) {
        auto property = std::ranges::find(chart_properties, name, &PropertyDescriptor::api_name);
        if (property == chart_properties.end()) throw std::logic_error("missing owned Chart area descriptor");
        property->api_access = ApiAccess::read_only;
        property->persistence = PersistenceClass::persisted_readonly;
        property->storage_codec = StorageCodec::control_info;
        property->value_codec = codec;
        property->default_value = {DefaultKind::none, {}};
    }
    {
        auto property = std::ranges::find(chart_properties, "SummarySeries", &PropertyDescriptor::api_name);
        if (property == chart_properties.end()) throw std::logic_error("missing owned Chart SummarySeries descriptor");
        property->api_access = ApiAccess::read_only;
        property->persistence = PersistenceClass::persisted_readonly;
        property->storage_codec = StorageCodec::control_info;
        property->value_codec = ValueCodec::chart_series_reference;
        property->default_value = {DefaultKind::none, {}};
    }
    for (const auto name : {"SeriesCount", "PointCount"}) {
        auto property = std::ranges::find(chart_properties, name, &PropertyDescriptor::api_name);
        if (property == chart_properties.end()) throw std::logic_error("missing Chart count descriptor");
        property->persistence = PersistenceClass::persisted_editable;
        property->value_codec = ValueCodec::integer;
        property->storage_codec = StorageCodec::collection_record;
        property->default_value = {DefaultKind::integer, "0"};
    }
    {
        auto source = std::ranges::find(chart_properties, "DataSource", &PropertyDescriptor::api_name);
        if (source == chart_properties.end()) throw std::logic_error("missing Chart DataSource descriptor");
        source->persistence = PersistenceClass::runtime_only;
        source->storage_codec = StorageCodec::none;
        source->default_value = {DefaultKind::none, {}};
    }
    if (const auto refresh = std::ranges::find(chart_properties, "RefreshEnabled", &PropertyDescriptor::api_name);
        refresh != chart_properties.end()) {
        refresh->persistence = PersistenceClass::runtime_only;
        refresh->storage_codec = StorageCodec::none;
        refresh->default_value = {DefaultKind::boolean, "true"};
    }
    for (const auto name : {"ShowTitle", "ShowLegend"}) {
        classify_property(chart_properties, name, StorageCodec::control_info, DefaultKind::boolean, "true");
        const auto property = std::ranges::find(chart_properties, name, &PropertyDescriptor::api_name);
        if (property == chart_properties.end()) throw std::logic_error("missing Chart display descriptor");
        property->version_mask = VersionMask::platform_8_2_and_8_5;
    }
    classify_property(chart_properties, "BaseValue", StorageCodec::control_info, DefaultKind::decimal, "0");
    for (const auto name : {"MaxValue", "MinValue"})
        classify_property(chart_properties, name, StorageCodec::control_info, DefaultKind::decimal, "0");
    classify_property(chart_properties, "ActiveSeries", StorageCodec::control_info, DefaultKind::none, "");
    std::ranges::find(chart_properties, "ActiveSeries", &PropertyDescriptor::api_name)->value_codec = ValueCodec::chart_series_reference;
    classify_property(chart_properties, "ActivePoint", StorageCodec::control_info, DefaultKind::none, "");
    std::ranges::find(chart_properties, "ActivePoint", &PropertyDescriptor::api_name)->value_codec = ValueCodec::chart_point_reference;
    classify_property(chart_properties, "ChartType", StorageCodec::control_info, DefaultKind::enumeration, "ChartType.Column");
    std::ranges::find(chart_properties, "ChartType", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    chart_properties.push_back(PropertyDescriptor{
        .id = PropertyId::from_name("CircleLabelType"), .owner = DescriptorOwner::control,
        .surface = PropertySurface::control_payload, .control_kind = ControlKind::chart,
        .order = chart_properties.size(), .xml_name = "CircleLabelType", .api_name = "CircleLabelType",
        .russian_name = u8"ВидПодписейККруговойДиаграмме", .platform_type = u8"ВидПодписейКДиаграмме",
        .value_kind = ValueKind::enumeration, .value_codec = ValueCodec::enumeration,
        .api_access = ApiAccess::unknown, .version_mask = VersionMask::platform_8_5,
        .persistence = PersistenceClass::persisted_editable, .storage_codec = StorageCodec::control_info,
        .default_value = {DefaultKind::enumeration, "ChartLabelType.None"},
        .enumeration_type = "ChartLabelType", .enumeration_members = detail::chart_label_type, .designer_only = true});
    chart_properties.push_back(PropertyDescriptor{
        .id = PropertyId::from_name("ElementsInitialized"), .owner = DescriptorOwner::control,
        .surface = PropertySurface::control_payload, .control_kind = ControlKind::chart,
        .order = chart_properties.size(), .xml_name = "ElementsInitialized", .api_name = "ElementsInitialized",
        .russian_name = u8"Области диаграммы инициализированы", .platform_type = u8"Булево",
        .value_kind = ValueKind::boolean, .value_codec = ValueCodec::boolean,
        .api_access = ApiAccess::unknown, .version_mask = VersionMask::platform_8_5,
        .persistence = PersistenceClass::persisted_editable, .storage_codec = StorageCodec::control_info,
        .default_value = {DefaultKind::boolean, "false"}, .designer_only = true});
    for (const auto& spec : detail::chart_enum_specs) {
        classify_property(chart_properties, spec.property, StorageCodec::control_info, DefaultKind::enumeration, spec.default_qualified);
        std::ranges::find(chart_properties, spec.property, &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    }
    for (const auto name : {"Transparent", "Outline", "Gradient", "HideBaseValue", "AutoTransposition",
             "GaugeChartValuesScaleLabelsArcDirection"}) {
        classify_property(chart_properties, name, StorageCodec::control_info, DefaultKind::boolean, "false");
    }
    for (const auto name : {"AutoMaxValue", "AutoMinValue", "AutoSeriesText", "AutoPointText", "Light",
             "SeriesInRows", "TransparentLabel"}) {
        classify_property(chart_properties, name, StorageCodec::control_info, DefaultKind::boolean, "true");
    }
    for (const auto& [name, value] : {std::pair{"Border", "WithoutBorder:0"},
             std::pair{"LabelBorder", "Single:1"}}) {
        classify_property(chart_properties, name, StorageCodec::control_info, DefaultKind::border, value);
        std::ranges::find(chart_properties, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::border;
    }
    for (const auto& [name, value] : {std::pair{"BorderColor", "StyleColors.BorderColor"},
             std::pair{"LabelBorderColor", "automatic"}, std::pair{"LabelTextColor", "StyleColors.FormTextColor"},
             std::pair{"LabelBackColor", "automatic"}, std::pair{"GaugeBushColor", "RGB(169,169,169)"}}) {
        classify_property(chart_properties, name, StorageCodec::control_info, DefaultKind::color, value);
        std::ranges::find(chart_properties, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::color;
    }
    classify_property(chart_properties, "LabelFont", StorageCodec::control_info, DefaultKind::font, "automatic");

    classify_property(chart_properties, "LabelDelimiter", StorageCodec::control_info, DefaultKind::string, ", ");
    for (const auto name : {"ValueLabelFormat", "PercentLabelFormat"}) {
        classify_property(chart_properties, name, StorageCodec::control_info, DefaultKind::string, "");
        std::ranges::find(chart_properties, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::localized_text;
    }
    for (const auto& [name, default_value] : {std::pair{"MaxSeriesCount", "4"}, std::pair{"MaxSeriesPercent", "30"},
             std::pair{"BeginGaugeAngle", "0"}, std::pair{"EndGaugeAngle", "180"},
             std::pair{"GaugeThickness", "5"}, std::pair{"GaugeBushThickness", "4"}}) {
        classify_property(chart_properties, name, StorageCodec::control_info, DefaultKind::integer, default_value);
        std::ranges::find(chart_properties, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    }

    classify_shared_control_property("Enabled", StorageCodec::control_base, DefaultKind::boolean, "true", {
        ControlKind::command_bar, ControlKind::button, ControlKind::picture_decoration,
        ControlKind::check_box, ControlKind::choice_field, ControlKind::radio_button,
        ControlKind::usual_group, ControlKind::splitter, ControlKind::list_box,
        ControlKind::calendar_field, ControlKind::text_document_field, ControlKind::input_field,
        ControlKind::label_decoration, ControlKind::progress_bar, ControlKind::track_bar, ControlKind::table, ControlKind::panel,
    });
    const std::initializer_list<ControlKind> tool_tip_controls{
        ControlKind::command_bar, ControlKind::button, ControlKind::picture_decoration,
        ControlKind::check_box, ControlKind::choice_field, ControlKind::radio_button,
        ControlKind::usual_group, ControlKind::splitter, ControlKind::list_box,
        ControlKind::input_field, ControlKind::calendar_field, ControlKind::label_decoration,
        ControlKind::progress_bar, ControlKind::track_bar, ControlKind::table, ControlKind::panel,
    };
    classify_shared_control_property("ToolTip", StorageCodec::control_base, DefaultKind::string, "",
        tool_tip_controls);
    for (const ControlKind kind : tool_tip_controls) {
        std::ranges::find(properties[static_cast<std::size_t>(kind)], "ToolTip",
            &PropertyDescriptor::api_name)->value_codec = ValueCodec::localized_text;
    }
    classify_shared_control_property("BorderColor", StorageCodec::control_base, DefaultKind::color,
        "automatic", {ControlKind::panel, ControlKind::command_bar, ControlKind::button, ControlKind::check_box,
            ControlKind::splitter, ControlKind::label_decoration, ControlKind::choice_field,
            ControlKind::text_document_field, ControlKind::radio_button, ControlKind::picture_decoration, ControlKind::list_box,
            ControlKind::input_field, ControlKind::calendar_field, ControlKind::usual_group,
            ControlKind::progress_bar, ControlKind::track_bar, ControlKind::table,
            ControlKind::html_document_field, ControlKind::geographical_schema_field,
            ControlKind::graphical_schema_field});
    classify_shared_control_property("TextColor", StorageCodec::control_base, DefaultKind::color,
        "automatic", {ControlKind::button, ControlKind::input_field, ControlKind::check_box, ControlKind::choice_field, ControlKind::usual_group, ControlKind::label_decoration,
            ControlKind::picture_decoration, ControlKind::radio_button, ControlKind::track_bar});
    classify_shared_control_property("FieldTextColor", StorageCodec::control_base, DefaultKind::color,
        "automatic", {ControlKind::check_box, ControlKind::choice_field, ControlKind::input_field,
            ControlKind::list_box, ControlKind::radio_button, ControlKind::calendar_field});
    classify_shared_control_property("BackColor", StorageCodec::control_base, DefaultKind::color,
        "automatic", {ControlKind::button, ControlKind::input_field, ControlKind::check_box, ControlKind::choice_field, ControlKind::usual_group, ControlKind::label_decoration,
            ControlKind::picture_decoration, ControlKind::progress_bar, ControlKind::radio_button,
            ControlKind::track_bar});
    classify_shared_control_property("BackColor", StorageCodec::control_base, DefaultKind::color,
        "StyleColors.FormBackColor", {ControlKind::chart, ControlKind::gantt_chart,
            ControlKind::dendrogram, ControlKind::pivot_chart});
    classify_shared_control_property("FieldBackColor", StorageCodec::control_base, DefaultKind::color,
        "automatic", {ControlKind::check_box, ControlKind::choice_field, ControlKind::input_field,
            ControlKind::list_box, ControlKind::radio_button, ControlKind::calendar_field, ControlKind::table});
    classify_shared_control_property("ButtonTextColor", StorageCodec::control_base, DefaultKind::color,
        "StyleColors.ButtonTextColor", {ControlKind::choice_field, ControlKind::check_box, ControlKind::input_field,
            ControlKind::calendar_field});
    classify_shared_control_property("ButtonBackColor", StorageCodec::control_base, DefaultKind::color,
        "StyleColors.ButtonBackColor", {ControlKind::choice_field, ControlKind::check_box, ControlKind::input_field,
            ControlKind::track_bar, ControlKind::calendar_field});
    classify_shared_control_property("Font", StorageCodec::control_base, DefaultKind::font, "automatic", {
        ControlKind::button, ControlKind::check_box, ControlKind::text_document_field,
        ControlKind::choice_field, ControlKind::command_bar, ControlKind::radio_button, ControlKind::picture_decoration,
        ControlKind::input_field, ControlKind::calendar_field, ControlKind::progress_bar, ControlKind::table, ControlKind::panel,
    });

    for (const auto kind : {ControlKind::calendar_field, ControlKind::check_box, ControlKind::choice_field,
             ControlKind::input_field, ControlKind::label_decoration, ControlKind::list_box,
             ControlKind::panel, ControlKind::picture_decoration, ControlKind::progress_bar, ControlKind::radio_button,
             ControlKind::splitter, ControlKind::table,
             ControlKind::track_bar, ControlKind::text_document_field}) {
        const auto default_value = kind == ControlKind::calendar_field || kind == ControlKind::choice_field ||
                kind == ControlKind::input_field || kind == ControlKind::list_box ||
                kind == ControlKind::progress_bar || kind == ControlKind::table
            ? "StyleBorders.ControlBorder" : "WithoutBorder:0";
        auto& control = properties[static_cast<std::size_t>(kind)];
        classify_property(control, "Border", StorageCodec::control_base, DefaultKind::border, default_value);
        std::ranges::find(control, "Border", &PropertyDescriptor::api_name)->value_codec = ValueCodec::border;
    }
    auto& html_document_field_border = properties[static_cast<std::size_t>(ControlKind::html_document_field)];
    classify_property(html_document_field_border, "Border", StorageCodec::control_info,
        DefaultKind::border, "StyleBorders.ControlBorder");
    std::ranges::find(html_document_field_border, "Border", &PropertyDescriptor::api_name)->value_codec = ValueCodec::border;
    auto& usual_group_border = properties[static_cast<std::size_t>(ControlKind::usual_group)];
    classify_property(usual_group_border, "Border", StorageCodec::control_info,
        DefaultKind::border, "Rounded:1");
    std::ranges::find(usual_group_border, "Border", &PropertyDescriptor::api_name)->value_codec = ValueCodec::border;

    auto& usual_group = properties[static_cast<std::size_t>(ControlKind::usual_group)];
    classify_property(usual_group, "Font", StorageCodec::control_base, DefaultKind::font, "automatic,bold=true");
    classify_property(usual_group, "Caption", StorageCodec::control_info, DefaultKind::string, "");
    std::ranges::find(usual_group, "Caption", &PropertyDescriptor::api_name)->value_codec = ValueCodec::localized_text;
    classify_property(usual_group, "Transparent", StorageCodec::control_base, DefaultKind::boolean, "false");
    for (const auto kind : {ControlKind::check_box, ControlKind::choice_field, ControlKind::label_decoration,
             ControlKind::picture_decoration, ControlKind::radio_button, ControlKind::panel}) {
        classify_property(properties[static_cast<std::size_t>(kind)], "Transparent",
            StorageCodec::control_base, DefaultKind::boolean, "false");
    }
    for (const auto& [kind, authoring_id, transparent_default] : std::array{
             std::tuple{ControlKind::splitter, 16U, "true"},
             std::tuple{ControlKind::calendar_field, 16U, "false"},
             std::tuple{ControlKind::progress_bar, 16U, "false"},
             std::tuple{ControlKind::table, 16U, "false"},
             std::tuple{ControlKind::graphical_schema_field, 24U, "false"},
             std::tuple{ControlKind::geographical_schema_field, 16U, "false"},
             std::tuple{ControlKind::list_box, 0U, "false"}}) {
        auto& target = properties[static_cast<std::size_t>(kind)];
        PropertyDescriptor descriptor{PropertyId::from_name("Transparent"), DescriptorOwner::control,
            PropertySurface::control_payload, kind,
            std::ranges::max_element(target, {}, &PropertyDescriptor::order)->order + 1,
            "Transparent", "Transparent", u8"Прозрачный фон", u8"Булево", ValueKind::boolean,
            ValueCodec::boolean, ApiAccess::read_write, VersionMask::platform_8_5,
            PersistenceClass::persisted_editable, StorageCodec::control_base,
            {DefaultKind::boolean, transparent_default}};
        if (authoring_id != 0) descriptor.authoring_id = authoring_id;
        target.push_back(descriptor);
    }
    auto& button = properties[static_cast<std::size_t>(ControlKind::button)];
    classify_property(button, "Buttons", StorageCodec::control_info, DefaultKind::none, "");
    std::ranges::find(button, "Buttons", &PropertyDescriptor::api_name)->value_codec = ValueCodec::command_bar_buttons;
    classify_property(properties[static_cast<std::size_t>(ControlKind::panel)], "ScrollPageMode",
        StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(properties[static_cast<std::size_t>(ControlKind::panel)], "SeparateByPage",
        StorageCodec::control_info, DefaultKind::boolean, "true");
    classify_property(properties[static_cast<std::size_t>(ControlKind::panel)], "AutoTabOrder",
        StorageCodec::control_info, DefaultKind::boolean, "true");
    classify_property(properties[static_cast<std::size_t>(ControlKind::panel)], "ShowTabs",
        StorageCodec::control_info, DefaultKind::enumeration, "ShowTabs.Top");
    std::ranges::find(properties[static_cast<std::size_t>(ControlKind::panel)], "ShowTabs",
        &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    for (const auto name : {"TextColor", "BackColor"})
        classify_property(properties[static_cast<std::size_t>(ControlKind::panel)], name,
            StorageCodec::control_base, DefaultKind::color, "automatic");
    auto main_panel = std::ranges::find(form_properties, "Panel", &PropertyDescriptor::api_name);
    if (main_panel == form_properties.end()) throw std::logic_error("missing Form.Panel descriptor");
    main_panel->value_codec = ValueCodec::owned_panel;
    main_panel->persistence = PersistenceClass::persisted_editable;
    main_panel->storage_codec = StorageCodec::root_record;
    auto& panel_properties = properties[static_cast<std::size_t>(ControlKind::panel)];
    auto form_controls = std::ranges::find(form_properties, "Controls", &PropertyDescriptor::api_name);
    auto panel_pages = std::ranges::find(panel_properties, "Pages", &PropertyDescriptor::api_name);
    auto current_page = std::ranges::find(panel_properties, "CurrentPage", &PropertyDescriptor::api_name);
    if (form_controls == form_properties.end() || panel_pages == panel_properties.end() || current_page == panel_properties.end())
        throw std::logic_error("missing form item collection or current page descriptor");
    for (const auto& [collection, codec] : {
            std::pair{&*form_controls, ValueCodec::form_controls},
            std::pair{&*panel_pages, ValueCodec::panel_pages}}) {
        collection->value_kind = ValueKind::collection;
        collection->api_access = ApiAccess::read_only;
        collection->persistence = PersistenceClass::persisted_readonly;
        collection->storage_codec = StorageCodec::collection_record;
        collection->value_codec = codec;
        collection->default_value = {DefaultKind::none, {}};
    }
    current_page->value_kind = ValueKind::object;
    current_page->persistence = PersistenceClass::runtime_only;
    current_page->storage_codec = StorageCodec::none;
    current_page->value_codec = ValueCodec::page_reference;
    current_page->default_value = {DefaultKind::none, {}};
    auto& command_bar = properties[static_cast<std::size_t>(ControlKind::command_bar)];
    classify_property(command_bar, "AutoFill", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(command_bar, "Border", StorageCodec::control_base, DefaultKind::border, "WithoutBorder:0");
    classify_property(command_bar, "Secondary", StorageCodec::control_info, DefaultKind::boolean, "true");
    classify_property(command_bar, "Transparent", StorageCodec::control_base, DefaultKind::boolean, "false");
    classify_property(command_bar, "ButtonsAlignment", StorageCodec::control_info,
        DefaultKind::enumeration, "CommandBarButtonAlignment.Left");
    std::ranges::find(command_bar, "ButtonsAlignment", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(command_bar, "Orientation", StorageCodec::control_info,
        DefaultKind::enumeration, "Orientation.Auto");
    std::ranges::find(command_bar, "Orientation", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(command_bar, "BackColor", StorageCodec::control_base, DefaultKind::color, "automatic");
    classify_property(command_bar, "ButtonBackColor", StorageCodec::control_base,
        DefaultKind::color, "automatic");
    classify_property(command_bar, "ButtonTextColor", StorageCodec::control_base,
        DefaultKind::color, "StyleColors.ButtonTextColor");
    classify_property(command_bar, "Buttons", StorageCodec::control_info, DefaultKind::none, "");
    std::ranges::find(command_bar, "Buttons", &PropertyDescriptor::api_name)->value_codec = ValueCodec::command_bar_buttons;
    PropertyDescriptor button_transparent{PropertyId::from_name("Transparent"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::button,
        std::ranges::max_element(button, {}, &PropertyDescriptor::order)->order + 1,
        "Transparent", "Transparent", u8"Прозрачный фон", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
        ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::control_base, {DefaultKind::boolean, "false"}};
    button_transparent.designer_only = true;
    button_transparent.authoring_id = 16;
    button.push_back(button_transparent);
    for (const auto& [kind, name, russian_name] : std::array{
             std::tuple{ControlKind::command_bar, "TextColor", u8"Цвет текста"},
             std::tuple{ControlKind::command_bar, "FieldBackColor", u8"Цвет фона поля"},
             std::tuple{ControlKind::command_bar, "FieldTextColor", u8"Цвет текста поля"},
             std::tuple{ControlKind::command_bar, "PictureColor", u8"Цвет картинки"},
             std::tuple{ControlKind::button, "FieldBackColor", u8"Цвет фона поля"},
             std::tuple{ControlKind::button, "FieldTextColor", u8"Цвет текста поля"},
             std::tuple{ControlKind::usual_group, "FieldBackColor", u8"Цвет фона поля"},
             std::tuple{ControlKind::usual_group, "FieldTextColor", u8"Цвет текста поля"}}) {
        auto& owner = properties[static_cast<std::size_t>(kind)];
        PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, kind,
            std::ranges::max_element(owner, {}, &PropertyDescriptor::order)->order + 1,
            name, name, russian_name, u8"Цвет", ValueKind::color, ValueCodec::color,
            ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_base, {DefaultKind::color, "automatic"}};
        property.designer_only = true;
        owner.push_back(property);
    }
    classify_property(
        button,
        "Caption",
        StorageCodec::control_info,
        DefaultKind::string,
        "");
    std::ranges::find(button, "Caption", &PropertyDescriptor::api_name)->value_codec = ValueCodec::localized_text;
    classify_property(
        button,
        "MultiLine",
        StorageCodec::control_info,
        DefaultKind::boolean,
        "false");
    classify_property(
        button,
        "HorizontalAlign",
        StorageCodec::control_info,
        DefaultKind::enumeration,
        "Center");
    classify_property(
        button,
        "VerticalAlign",
        StorageCodec::control_info,
        DefaultKind::enumeration,
        "Center");
    classify_property(
        button,
        "PictureLocation",
        StorageCodec::control_info,
        DefaultKind::enumeration,
        "Left");
    classify_property(
        button,
        "PictureSize",
        StorageCodec::control_info,
        DefaultKind::enumeration,
        "RealSize");
    classify_property(
        button,
        "MenuMode",
        StorageCodec::control_info,
        DefaultKind::enumeration,
        "DontUse");
    classify_property(
        button,
        "Picture",
        StorageCodec::picture_record,
        DefaultKind::none,
        "");
    classify_property(
        button,
        "ButtonTextColor",
        StorageCodec::control_base,
        DefaultKind::color,
        "StyleColors.ButtonTextColor");
    classify_property(
        button,
        "ButtonBackColor",
        StorageCodec::control_base,
        DefaultKind::color,
        "StyleColors.ButtonBackColor");
    classify_property(
        button,
        "Shortcut",
        StorageCodec::control_info,
        DefaultKind::shortcut,
        "None");

    auto& radio_button = properties[static_cast<std::size_t>(ControlKind::radio_button)];
    classify_property(radio_button, "Caption", StorageCodec::control_info, DefaultKind::string, "");
    std::ranges::find(radio_button, "Caption", &PropertyDescriptor::api_name)->value_codec = ValueCodec::localized_text;
    classify_property(radio_button, "SelectionValue", StorageCodec::control_info, DefaultKind::undefined, "undefined");
    std::ranges::find(radio_button, "SelectionValue", &PropertyDescriptor::api_name)->value_codec = ValueCodec::typed_value;
    classify_property(radio_button, "TitleLocation", StorageCodec::control_info,
        DefaultKind::enumeration, "TitleRight");
    classify_property(radio_button, "HorizontalAlign", StorageCodec::control_info,
        DefaultKind::enumeration, "Left");
    classify_property(radio_button, "VerticalAlign", StorageCodec::control_info,
        DefaultKind::enumeration, "Center");
    for (const auto name : {"TitleLocation", "HorizontalAlign", "VerticalAlign"})
        std::ranges::find(radio_button, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;

    auto& pivot_chart = properties[static_cast<std::size_t>(ControlKind::pivot_chart)];
    classify_property(pivot_chart, "PivotChartType", StorageCodec::control_info,
        DefaultKind::enumeration, "PivotChartType.Column3D");
    pivot_chart.push_back(PropertyDescriptor{
        PropertyId::from_name("HorizontalScaleKeeping"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::pivot_chart, pivot_chart.size(),
        "HorizontalScaleKeeping", "HorizontalScaleKeeping", u8"ГоризонтальнаяПоддержкаМасштаба",
        u8"ПоддержкаМасштабаСводнойДиаграммы", ValueKind::enumeration, ValueCodec::enumeration,
        ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::control_info, {DefaultKind::enumeration, "PivotChartScaleKeeping.ValueCount"},
        "PivotChartScaleKeeping", pivot_chart_scale_keeping});
    for (const auto& [name, russian, codec, default_value] : std::array{
             std::tuple{"HorizontalScaleValueCount", u8"КоличествоЗначенийГоризонтальнойШкалы",
                 ValueCodec::unsigned32, DefaultValue{DefaultKind::integer, "6"}},
             std::tuple{"HorizontalScaleValueMinWidth", u8"МинимальнаяШиринаЗначенияГоризонтальнойШкалы",
                 ValueCodec::decimal, DefaultValue{DefaultKind::decimal, "12"}}}) {
        pivot_chart.push_back(PropertyDescriptor{PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::pivot_chart, pivot_chart.size(), name, name,
            russian, u8"Число", ValueKind::number, codec, ApiAccess::read_write, VersionMask::platform_8_5,
            PersistenceClass::persisted_editable, StorageCodec::control_info, default_value});
    }

    auto& html_document_field = properties[static_cast<std::size_t>(ControlKind::html_document_field)];
    classify_property(
        html_document_field,
        "Output",
        StorageCodec::control_info,
        DefaultKind::enumeration,
        "Auto");
    static constexpr std::string_view html_modes[]{"Browse", "Design"};
    html_document_field.push_back(PropertyDescriptor{
        .id = PropertyId::from_name("Mode"), .owner = DescriptorOwner::control,
        .surface = PropertySurface::control_payload, .control_kind = ControlKind::html_document_field,
        .order = std::ranges::max_element(html_document_field, {}, &PropertyDescriptor::order)->order + 1,
        .xml_name = "Mode", .api_name = "Mode", .russian_name = u8"Режим", .platform_type = u8"РежимПоляHTMLДокумента",
        .value_kind = ValueKind::enumeration, .value_codec = ValueCodec::enumeration,
        .api_access = ApiAccess::read_write, .version_mask = VersionMask::all_supported,
        .persistence = PersistenceClass::persisted_editable, .storage_codec = StorageCodec::control_info,
        .default_value = {DefaultKind::enumeration, "HTMLDocumentFieldMode.Browse"},
        .enumeration_type = "HTMLDocumentFieldMode", .enumeration_members = html_modes});
    auto sheet_output = *std::ranges::find(html_document_field, "Output", &PropertyDescriptor::api_name);
    static constexpr std::string_view output_modes[]{"Auto", "Enable", "Disable"};
    sheet_output.control_kind = ControlKind::spreadsheet_document_field;
    sheet_output.order = spreadsheet_properties.size();
    sheet_output.value_codec = ValueCodec::enumeration;
    sheet_output.enumeration_type = "Output";
    sheet_output.enumeration_members = output_modes;
    sheet_output.authoring_id = 31;
    spreadsheet_properties.push_back(sheet_output);

    for (const auto kind : {ControlKind::geographical_schema_field, ControlKind::graphical_schema_field}) {
        auto& control_properties = properties[static_cast<std::size_t>(kind)];
        classify_property(control_properties, "Output", StorageCodec::control_info,
            DefaultKind::enumeration, "Auto");
        std::ranges::find(control_properties, "Output", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
        PropertyDescriptor enabled{PropertyId::from_name("Enabled"), DescriptorOwner::control,
            PropertySurface::control_payload, kind,
            std::ranges::max_element(control_properties, {}, &PropertyDescriptor::order)->order + 1,
            "Enabled", "Enabled", u8"Доступность", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
            ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_base, {DefaultKind::boolean, "true"}};
        if (kind == ControlKind::graphical_schema_field) enabled.authoring_id = 23;
        control_properties.push_back(enabled);
    }
    auto& geographical_tool_tip = properties[static_cast<std::size_t>(ControlKind::geographical_schema_field)];
    PropertyDescriptor tool_tip{PropertyId::from_name("ToolTip"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::geographical_schema_field,
        std::ranges::max_element(geographical_tool_tip, {}, &PropertyDescriptor::order)->order + 1,
        "ToolTip", "ToolTip", u8"Подсказка", u8"Строка", ValueKind::string, ValueCodec::localized_text,
        ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::control_base, {DefaultKind::string, ""}};
    tool_tip.authoring_id = 20;
    geographical_tool_tip.push_back(tool_tip);

    auto& graphical_schema = properties[static_cast<std::size_t>(ControlKind::graphical_schema_field)];
    auto current_item = std::ranges::find(graphical_schema, "CurrentItem", &PropertyDescriptor::api_name);
    if (current_item == graphical_schema.end()) throw std::logic_error("missing GraphicalSchemaField CurrentItem");
    current_item->persistence = PersistenceClass::runtime_only;
    current_item->storage_codec = StorageCodec::none;
    current_item->default_value = {DefaultKind::undefined, "undefined"};
    for (const auto& [name, russian_name, russian_type, value_kind, value_codec,
                         storage_codec, default_kind, default_value, authoring_id] : std::array{
             std::tuple{"ReadOnly", u8"ТолькоПросмотр", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
                 StorageCodec::control_info, DefaultKind::boolean, "false", 7U},
             std::tuple{"Border", u8"Рамка", u8"Рамка", ValueKind::border, ValueCodec::border,
                 StorageCodec::control_base, DefaultKind::border, "StyleBorders.ControlBorder", 5U}}) {
        PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::graphical_schema_field,
            std::ranges::max_element(graphical_schema, {}, &PropertyDescriptor::order)->order + 1,
            name, name, russian_name, russian_type, value_kind, value_codec,
            ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            storage_codec, {default_kind, default_value}};
        property.authoring_id = authoring_id;
        graphical_schema.push_back(property);
    }

    auto& geographical_schema = properties[static_cast<std::size_t>(ControlKind::geographical_schema_field)];
    geographical_schema.push_back(PropertyDescriptor{PropertyId::from_name("Border"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::geographical_schema_field,
        std::ranges::max_element(geographical_schema, {}, &PropertyDescriptor::order)->order + 1,
        "Border", "Border", u8"Рамка", u8"Рамка", ValueKind::border, ValueCodec::border,
        ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::control_base, {DefaultKind::border, "WithoutBorder:1"}});
    geographical_schema.back().designer_only = true;
    const auto showed_area = std::ranges::find(geographical_schema, "ShowedArea", &PropertyDescriptor::api_name);
    if (showed_area == geographical_schema.end()) throw std::logic_error("missing geographical ShowedArea descriptor");
    showed_area->persistence = PersistenceClass::runtime_only;
    showed_area->storage_codec = StorageCodec::none;
    showed_area->value_kind = ValueKind::object;
    showed_area->default_value = {DefaultKind::none, {}};
    for (const auto name : {"Scale", "ScaleKeeping"}) {
        auto property = std::ranges::find(geographical_schema, name, &PropertyDescriptor::api_name);
        if (property == geographical_schema.end()) throw std::logic_error("missing geographical schema property");
        property->persistence = PersistenceClass::runtime_only;
        property->storage_codec = StorageCodec::none;
        if (name == std::string_view{"Scale"}) {
            property->value_codec = ValueCodec::decimal;
            property->default_value = {DefaultKind::decimal, "1"};
        } else {
            property->value_codec = ValueCodec::enumeration;
            property->default_value = {DefaultKind::enumeration, "GeographicalSchemaShowMode.AllData"};
        }
    }

    auto& picture_decoration = properties[static_cast<std::size_t>(ControlKind::picture_decoration)];
    classify_property(
        picture_decoration,
        "Picture",
        StorageCodec::picture_record,
        DefaultKind::none,
        "");
    classify_property(picture_decoration, "Hyperlink", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(picture_decoration, "UseContextMenu", StorageCodec::control_info, DefaultKind::boolean, "true");
    classify_property(picture_decoration, "Zoomable", StorageCodec::control_info, DefaultKind::boolean, "true");
    classify_property(picture_decoration, "EnableStartDrag", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(picture_decoration, "EnableDrag", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(picture_decoration, "Shortcut", StorageCodec::control_info,
        DefaultKind::shortcut, "None");
    classify_property(picture_decoration, "NonselectedPictureText", StorageCodec::control_info,
        DefaultKind::string, "");
    std::ranges::find(picture_decoration, "NonselectedPictureText", &PropertyDescriptor::api_name)->value_codec =
        ValueCodec::localized_text;
    classify_property(picture_decoration, "PictureSize", StorageCodec::control_info,
        DefaultKind::enumeration, "RealSize");
    std::ranges::find(picture_decoration, "PictureSize", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    static constexpr std::string_view file_drop_value_types[]{"File", "FileRef"};
    PropertyDescriptor file_drop_value_type{
        PropertyId::from_name("FileDropValueType"), DescriptorOwner::control, PropertySurface::control_payload,
        ControlKind::picture_decoration, std::ranges::max_element(picture_decoration, {}, &PropertyDescriptor::order)->order + 1,
        "FileDropValueType", "FileDropValueType", u8"ТипЗначенияПеретаскиваемогоФайла",
        u8"ТипЗначенияПеретаскиваемогоФайла", ValueKind::enumeration, ValueCodec::enumeration,
        ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::control_info, {DefaultKind::enumeration, "FileDropValueType.FileRef"}};
    file_drop_value_type.designer_only = true;
    file_drop_value_type.enumeration_type = "FileDropValueType";
    file_drop_value_type.enumeration_members = file_drop_value_types;
    picture_decoration.push_back(file_drop_value_type);
    constexpr std::array interface_properties{
             std::tuple{"ClientInterfaceVariant", u8"ВариантИнтерфейсаКлиентскогоПриложения",
                std::span{detail::client_interface_variants}, "ClientInterfaceVariant.Version8_2_OrdinaryApp"},
             std::tuple{"ClientInterfaceTheme", u8"ТемаИнтерфейсаКлиентскогоПриложения",
                std::span{detail::client_interface_themes}, "ClientInterfaceTheme.Light"},
             std::tuple{"ClientInterfaceScale", u8"МасштабИнтерфейсаКлиентскогоПриложения",
                std::span{detail::client_interface_scales}, "ClientInterfaceScale.Normal"}};
    for (const auto& [name, russian_name, members, default_value] : interface_properties) {
        PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::picture_decoration,
            std::ranges::max_element(picture_decoration, {}, &PropertyDescriptor::order)->order + 1,
            name, name, russian_name, russian_name, ValueKind::enumeration, ValueCodec::enumeration,
            ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::picture_record, {DefaultKind::enumeration, default_value}};
        property.designer_only = true;
        property.enumeration_type = name;
        property.enumeration_members = members;
        property.storage_record = StorageRecordFamily::picture_style;
        property.storage_generations = control_picture_style_layouts;
        picture_decoration.push_back(property);
    }

    const auto add_inherited_appearance = [&](ControlKind kind, std::string_view name,
        std::optional<std::uint32_t> authoring_id = {}) {
        const auto& common = properties[static_cast<std::size_t>(ControlKind::button)];
        const auto source = std::ranges::find(common, name, &PropertyDescriptor::api_name);
        if (source == common.end())
            throw std::logic_error("missing shared appearance property " + std::string(name));
        auto field = *source;
        auto& control = properties[static_cast<std::size_t>(kind)];
        field.order = control.back().order + 1;
        field.control_kind = kind;
        field.api_access = ApiAccess::unknown;
        field.designer_only = true;
        field.authoring_id = authoring_id;
        control.push_back(field);
    };
    for (const auto name : {"FieldBackColor", "FieldTextColor"})
        add_inherited_appearance(ControlKind::picture_decoration, name);
    auto& splitter = properties[static_cast<std::size_t>(ControlKind::splitter)];
    classify_property(splitter, "Orientation", StorageCodec::control_info, DefaultKind::enumeration, "Auto");
    std::ranges::find(splitter, "Orientation", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(splitter, "BackColor", StorageCodec::control_base, DefaultKind::color, "automatic");
    for (const auto& [name, authoring_id] : std::array{
             std::pair{"TextColor", 18U}, std::pair{"FieldBackColor", 19U},
             std::pair{"FieldTextColor", 20U}, std::pair{"Font", 25U}})
        add_inherited_appearance(ControlKind::splitter, name, authoring_id);

    auto& panel = properties[static_cast<std::size_t>(ControlKind::panel)];
    classify_property(panel, "TabOrder", StorageCodec::position_record, DefaultKind::none, "");
    std::ranges::find(panel, "TabOrder", &PropertyDescriptor::api_name)->surface = PropertySurface::panel_placement;
    classify_property(panel_placement_properties, "TabOrder", StorageCodec::position_record, DefaultKind::none, "");
    classify_property(panel_placement_properties, "ZOrder", StorageCodec::position_record, DefaultKind::none, "");
    for (const auto name : {"Picture", "PanelPictureLocation", "PictureSize"}) {
        auto property = std::ranges::find(panel, name, &PropertyDescriptor::api_name);
        if (property == panel.end()) throw std::logic_error("missing Panel picture property");
        property->api_access = ApiAccess::read_write;
        if (name != std::string_view{"Picture"}) property->value_codec = ValueCodec::enumeration;
    }
    classify_property(panel, "Picture", StorageCodec::picture_record, DefaultKind::none, "");
    classify_property(panel, "PictureSize", StorageCodec::control_info, DefaultKind::enumeration, "PictureSize.Stretch");
    classify_property(panel, "PanelPictureLocation", StorageCodec::control_info, DefaultKind::enumeration, "PanelPictureLocation.Center");

    auto& label_decoration = properties[static_cast<std::size_t>(ControlKind::label_decoration)];
    std::ranges::find(label_decoration, "Picture", &PropertyDescriptor::api_name)->api_access = ApiAccess::read_write;
    classify_property(label_decoration, "Picture", StorageCodec::picture_record, DefaultKind::none, "");
    classify_property(label_decoration, "Format", StorageCodec::control_info, DefaultKind::string, "");
    std::ranges::find(label_decoration, "Format", &PropertyDescriptor::api_name)->value_codec = ValueCodec::localized_text;
    for (const auto name : {"LabelPictureLocation", "PictureSize"}) {
        auto property = std::ranges::find(label_decoration, name, &PropertyDescriptor::api_name);
        if (property == label_decoration.end()) throw std::logic_error("missing Label picture property");
        property->api_access = ApiAccess::read_write;
        property->value_codec = ValueCodec::enumeration;
    }
    classify_property(label_decoration, "LabelPictureLocation", StorageCodec::control_info, DefaultKind::enumeration, "LabelPictureLocation.Left");
    classify_property(label_decoration, "PictureSize", StorageCodec::control_info, DefaultKind::enumeration, "PictureSize.AutoSize");
    classify_property(label_decoration, "VerticalAlign", StorageCodec::control_info, DefaultKind::enumeration, "Center");
    classify_property(label_decoration, "MarkNegatives", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(label_decoration, "ScrollingText", StorageCodec::control_info, DefaultKind::enumeration,
        "ScrollingTextMode.DontUse");
    for (const auto name : {"VerticalAlign", "ScrollingText"})
        std::ranges::find(label_decoration, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(label_decoration, "Hyperlink", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(label_decoration, "Shortcut", StorageCodec::control_info,
        DefaultKind::shortcut, "None");
    classify_property(label_decoration, "Caption", StorageCodec::control_info,
        DefaultKind::string, "");
    std::ranges::find(label_decoration, "Caption", &PropertyDescriptor::api_name)->value_codec =
        ValueCodec::localized_text;
    classify_property(label_decoration, "Font", StorageCodec::control_base,
        DefaultKind::font, "automatic");
    for (const auto& [name, russian_name, authoring_id] : std::array{
             std::tuple{"FieldBackColor", u8"Цвет фона поля", 19U},
             std::tuple{"FieldTextColor", u8"Цвет текста поля", 20U}}) {
        PropertyDescriptor color{PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::label_decoration,
            std::ranges::max_element(label_decoration, {}, &PropertyDescriptor::order)->order + 1,
            name, name, russian_name, u8"Цвет", ValueKind::color, ValueCodec::color,
            ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_base, {DefaultKind::color, "automatic"}};
        color.designer_only = true;
        color.authoring_id = authoring_id;
        label_decoration.push_back(color);
        color.control_kind = ControlKind::panel;
        color.order = std::ranges::max_element(panel, {}, &PropertyDescriptor::order)->order + 1;
        color.authoring_id.reset();
        panel.push_back(color);
    }
    classify_property(
        label_decoration,
        "HorizontalAlign",
        StorageCodec::control_info,
        DefaultKind::none,
        "");

    auto& choice_field = properties[static_cast<std::size_t>(ControlKind::choice_field)];
    auto text_edit = std::ranges::find(choice_field, "TextEdit", &PropertyDescriptor::api_name);
    if (text_edit == choice_field.end()) {
        choice_field.push_back(PropertyDescriptor{
            PropertyId::from_name("TextEdit"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::choice_field,
            static_cast<std::uint32_t>(choice_field.size()), "TextEdit", "TextEdit", u8"РедактированиеТекста", u8"Булево",
            ValueKind::boolean, ValueCodec::boolean, ApiAccess::unknown, VersionMask::platform_8_5,
            PersistenceClass::persisted_editable, StorageCodec::control_info, {DefaultKind::boolean, "true"}});
        text_edit = std::prev(choice_field.end());
    }
    classify_property(choice_field, "TextEdit", StorageCodec::control_info, DefaultKind::boolean, "true");
    text_edit->designer_only = true;
    text_edit->authoring_id = 21;
    for (const auto name : {"Picture", "ChoiceButtonPicture", "SelButtonPicture"}) {
        classify_property(choice_field, name, StorageCodec::picture_record, DefaultKind::none, "");
    }
    for (const auto name : {"ChoiceButton", "ClearButton", "SpinButton", "OpenButton", "ReadOnly"})
        classify_property(choice_field, name, StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(choice_field, "ChoiceListHeight", StorageCodec::control_info, DefaultKind::integer, "0");
    std::ranges::find(choice_field, "ChoiceListHeight", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(choice_field, "ChoiceListWidth", StorageCodec::control_info, DefaultKind::integer, "0");
    std::ranges::find(choice_field, "ChoiceListWidth", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    if (const auto choice_list = std::ranges::find(choice_field, "ChoiceList", &PropertyDescriptor::api_name);
        choice_list != choice_field.end()) {
        choice_list->persistence = PersistenceClass::runtime_only;
        choice_list->storage_codec = StorageCodec::none;
        choice_list->value_codec = ValueCodec::value_list_reference;
        choice_list->default_value = {DefaultKind::none, {}};
    }

    auto& check_box = properties[static_cast<std::size_t>(ControlKind::check_box)];
    classify_property(check_box, "ThreeState", StorageCodec::control_info, DefaultKind::boolean, "false");
    check_box.push_back(PropertyDescriptor{
        PropertyId::from_name("UseNumericValue"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::check_box,
        std::ranges::max_element(check_box, {}, &PropertyDescriptor::order)->order + 1,
        "UseNumericValue", "UseNumericValue", u8"Числовое значение", u8"Булево",
        ValueKind::boolean, ValueCodec::boolean, ApiAccess::unknown, VersionMask::platform_8_5,
        PersistenceClass::persisted_editable, StorageCodec::control_info, {DefaultKind::boolean, "false"}});
    classify_property(
        check_box,
        "Caption",
        StorageCodec::control_info,
        DefaultKind::string,
        "");
    std::ranges::find(check_box, "Caption", &PropertyDescriptor::api_name)->value_codec = ValueCodec::localized_text;
    classify_property(check_box, "TitleLocation", StorageCodec::control_info,
        DefaultKind::enumeration, "TitleRight");
    classify_property(check_box, "HorizontalAlign", StorageCodec::control_info,
        DefaultKind::enumeration, "Left");
    classify_property(check_box, "VerticalAlign", StorageCodec::control_info,
        DefaultKind::enumeration, "Center");
    for (const auto name : {"TitleLocation", "HorizontalAlign", "VerticalAlign"})
        std::ranges::find(check_box, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;

    auto& calendar_field = properties[static_cast<std::size_t>(ControlKind::calendar_field)];
    classify_property(
        calendar_field,
        "BeginOfDisplayPeriod",
        StorageCodec::control_info,
        DefaultKind::undefined,
        "undefined");
    classify_property(calendar_field, "HolidayColor", StorageCodec::control_info,
        DefaultKind::color, "StyleColors.SpecialTextColor");
    classify_property(calendar_field, "SelectionBackColor", StorageCodec::control_info,
        DefaultKind::color, "StyleColors.FieldSelectionBackColor");
    classify_property(calendar_field, "SelectionTextColor", StorageCodec::control_info,
        DefaultKind::color, "StyleColors.FieldSelectedTextColor");
    classify_property(
        calendar_field,
        "EndOfDisplayPeriod",
        StorageCodec::control_info,
        DefaultKind::undefined,
        "undefined");
    classify_property(calendar_field, "SelectionMode", StorageCodec::control_info,
        DefaultKind::enumeration, "DateSelectionMode.Single");
    std::ranges::find(calendar_field, "SelectionMode", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    if (const auto selected_dates = std::ranges::find(
            calendar_field, "SelectedDates", &PropertyDescriptor::api_name);
        selected_dates != calendar_field.end()) {
        selected_dates->persistence = PersistenceClass::runtime_only;
        selected_dates->storage_codec = StorageCodec::none;
        selected_dates->default_value = {DefaultKind::none, {}};
        selected_dates->value_codec = ValueCodec::calendar_selected_dates;
    }
    classify_property(
        calendar_field,
        "ShowCurrentDate",
        StorageCodec::control_info,
        DefaultKind::boolean,
        "true");
    classify_property(
        calendar_field,
        "CalendarNavigation",
        StorageCodec::control_info,
        DefaultKind::boolean,
        "true");
    classify_property(
        calendar_field,
        "EnableStartDrag",
        StorageCodec::control_info,
        DefaultKind::boolean,
        "false");
    classify_property(
        calendar_field,
        "EnableDrag",
        StorageCodec::control_info,
        DefaultKind::boolean,
        "false");
    if (const auto current_date = std::ranges::find(
            calendar_field, "CurrentDate", &PropertyDescriptor::api_name);
        current_date != calendar_field.end()) {
        current_date->persistence = PersistenceClass::runtime_only;
        current_date->storage_codec = StorageCodec::none;
        current_date->default_value = {DefaultKind::none, {}};
    }

    auto& pivot_runtime = properties[static_cast<std::size_t>(ControlKind::pivot_chart)];
    for (const auto name : {"DataSource", "Fields"}) {
        auto property = std::ranges::find(pivot_runtime, name, &PropertyDescriptor::api_name);
        if (property == pivot_runtime.end()) throw std::logic_error("missing PivotChart source property");
        property->persistence = PersistenceClass::runtime_only;
        property->storage_codec = StorageCodec::none;
        property->default_value = name == std::string_view{"DataSource"}
            ? DefaultValue{DefaultKind::undefined, "undefined"} : DefaultValue{DefaultKind::none, {}};
    }

    auto& list_box = properties[static_cast<std::size_t>(ControlKind::list_box)];
    classify_property(list_box, "ShowPicture", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(list_box, "ShowCheckBox", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(list_box, "ReadOnly", StorageCodec::control_info, DefaultKind::boolean, "true");
    auto current_row = std::ranges::find(list_box, "CurrentRow", &PropertyDescriptor::api_name);
    if (current_row == list_box.end()) throw std::logic_error("missing ListBox CurrentRow");
    current_row->persistence = PersistenceClass::runtime_only;
    current_row->storage_codec = StorageCodec::none;
    current_row->default_value = {DefaultKind::undefined, "undefined"};
    current_row->value_kind = ValueKind::variant;
    current_row->value_codec = ValueCodec::value_list_item_reference;

    auto& html_document = properties[static_cast<std::size_t>(ControlKind::html_document_field)];
    auto document = std::ranges::find(html_document, "Document", &PropertyDescriptor::api_name);
    if (document == html_document.end()) throw std::logic_error("missing HTMLDocumentField Document");
    document->persistence = PersistenceClass::runtime_only;
    document->storage_codec = StorageCodec::none;
    document->default_value = {DefaultKind::none, {}};
    document->platform_type = u8"ВнешнийОбъект";


    add_inherited_appearance(ControlKind::table, "BackColor");
    auto& table = properties[static_cast<std::size_t>(ControlKind::table)];
    for (const auto name : {"ChoiceMode", "CurrentRow", "CurrentData", "SelectedRows", "CurrentColumn", "CurrentParent"}) {
        if (const auto property = std::ranges::find(table, name, &PropertyDescriptor::api_name);
            property != table.end()) {
            property->persistence = PersistenceClass::runtime_only;
            property->storage_codec = StorageCodec::none;
            property->default_value = {DefaultKind::none, {}};
        }
    }
    for (const auto name : {"CurrentRow", "CurrentData", "CurrentParent"}) {
        std::ranges::find(table, name, &PropertyDescriptor::api_name)->value_kind = ValueKind::variant;
    }
    for (const auto& spec : detail::table_enum_specs) {
        classify_property(table, spec.property, StorageCodec::control_info, DefaultKind::enumeration, spec.default_qualified);
        auto& property = *std::ranges::find(table, spec.property, &PropertyDescriptor::api_name);
        property.value_codec = ValueCodec::enumeration;
        property.allows_undefined = spec.allows_undefined;
    }
    for (const auto kind : {ControlKind::table, ControlKind::button, ControlKind::input_field, ControlKind::list_box,
             ControlKind::label_decoration, ControlKind::picture_decoration, ControlKind::check_box,
             ControlKind::choice_field, ControlKind::usual_group, ControlKind::radio_button, ControlKind::splitter,
             ControlKind::command_bar}) {
        auto& owner_properties = properties[static_cast<std::size_t>(kind)];
        auto order = std::ranges::max_element(owner_properties, {}, &PropertyDescriptor::order)->order + 1;
        for (const auto& [name, russian_name, members, default_value] : interface_properties) {
            const bool variant = std::string_view(name) == detail::control_base_interface_variant.property;
            if (variant && kind != ControlKind::input_field) continue;
            auto property_name = std::string_view{name};
            if (kind == ControlKind::picture_decoration) {
                const auto& specs = detail::picture_control_base_window_enum_specs;
                const auto matched = std::ranges::find(specs, name, &detail::ControlEnumSpec::type_name);
                property_name = matched->property;
            }
            PropertyDescriptor property{PropertyId::from_name(property_name), DescriptorOwner::control,
                PropertySurface::control_payload, kind, order++,
                property_name, property_name, russian_name, russian_name, ValueKind::enumeration, ValueCodec::enumeration,
                ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
                StorageCodec::control_base, {DefaultKind::enumeration,
                    variant ? detail::control_base_interface_variant.default_qualified : default_value}};
            property.designer_only = true;
            property.enumeration_type = variant ? detail::control_base_interface_variant.type_name : name;
            property.enumeration_members = variant ? detail::control_base_interface_variant.members : members;
            owner_properties.push_back(property);
        }
        if (detail::has_named_client_os_info(kind)) {
            constexpr auto name = detail::client_os_info;
            PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::control,
                PropertySurface::control_payload, kind, order++,
                name, name, u8"Сведения об ОС клиента", u8"Сведения об ОС клиента", ValueKind::enumeration,
                ValueCodec::enumeration, ApiAccess::unknown, VersionMask::platform_8_5,
                PersistenceClass::persisted_editable, StorageCodec::control_base,
                {DefaultKind::enumeration, "ClientOSInfo.Linux"}};
            property.designer_only = true;
            property.enumeration_type = name;
            property.enumeration_members = detail::client_os_info_members;
            owner_properties.push_back(property);
        }
        if (kind == ControlKind::table || kind == ControlKind::button || kind == ControlKind::input_field ||
            kind == ControlKind::list_box) {
            constexpr auto name = detail::inherit_client_os_info;
            PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::control,
                PropertySurface::control_payload, kind, order++,
                name, name, u8"Наследовать сведения об ОС клиента", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
                ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
                StorageCodec::control_base, {DefaultKind::boolean, "false"}};
            property.designer_only = true;
            owner_properties.push_back(property);
        }
    }
    for (const auto& [kind, name, localized] : std::array{
             std::tuple{ControlKind::table, "TextColor", u8"Цвет текста"},
             std::tuple{ControlKind::table, "FieldTextColor", u8"Цвет текста поля"},
             std::tuple{ControlKind::progress_bar, "TextColor", u8"Цвет текста"},
             std::tuple{ControlKind::progress_bar, "FieldBackColor", u8"Цвет фона поля"},
             std::tuple{ControlKind::progress_bar, "FieldTextColor", u8"Цвет текста поля"}}) {
        auto& owner_properties = properties[static_cast<std::size_t>(kind)];
        PropertyDescriptor property{PropertyId::from_name(name), DescriptorOwner::control,
            PropertySurface::control_payload, kind, owner_properties.back().order + 1,
            name, name, localized, u8"Цвет", ValueKind::color, ValueCodec::color,
            ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_base, {DefaultKind::color, "automatic"}};
        property.designer_only = true;
        owner_properties.push_back(property);
    }
    std::ranges::find(table, "RowSelectionMode", &PropertyDescriptor::api_name)->api_access = ApiAccess::read_write;
    for (const auto name : {"HeaderHeight", "FooterHeight"}) {
        classify_property(table, name, StorageCodec::control_info, DefaultKind::integer, "1");
        std::ranges::find(table, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    }
    for (const auto name : {"FixedLeft", "FixedRight"}) {
        classify_property(table, name, StorageCodec::control_info, DefaultKind::integer, "0");
        std::ranges::find(table, name, &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    }
    classify_property(table, "ReadOnly", StorageCodec::control_info, DefaultKind::boolean, "true");
    for (const auto name : {"HeaderBackColor", "HeaderTextColor", "FooterBackColor", "FooterTextColor"})
        classify_property(table, name, StorageCodec::control_info, DefaultKind::color, "automatic");
    classify_property(table, "SelectionBackColor", StorageCodec::control_info, DefaultKind::color, "RGB(83,106,194)");
    classify_property(table, "SelectionTextColor", StorageCodec::control_info, DefaultKind::color, "StyleColors.FieldSelectedTextColor");
    classify_property(table, "AlternationRowBackColor", StorageCodec::control_info, DefaultKind::color, "StyleColors.FieldAlternativeBackColor");
    for (const auto name : {"HeaderFont", "FooterFont"})
        classify_property(table, name, StorageCodec::control_info, DefaultKind::font, "StyleFonts.TextFont");
    // The ListBox owns the same persisted Grid settings without exposing Table's API.
    const auto add_list_box_grid_property = [&](std::string_view name) -> PropertyDescriptor& {
        auto property = *std::ranges::find(table, name, &PropertyDescriptor::api_name);
        property.control_kind = ControlKind::list_box;
        property.order = list_box.back().order + 1;
        property.api_access = ApiAccess::unknown;
        property.designer_only = true;
        property.authoring_id.reset();
        return list_box.emplace_back(property);
    };
    for (const auto& property : detail::grid_appearance_properties)
        add_list_box_grid_property(property.name);
    const auto& initial_list_view = detail::grid_initial_list_view;
    auto& list_box_initial_view = add_list_box_grid_property(initial_list_view.property);
    list_box_initial_view.enumeration_type = initial_list_view.type_name;
    list_box_initial_view.enumeration_members = initial_list_view.members;
    constexpr auto search_by_value = detail::list_box_search_by_value;
    list_box.push_back(PropertyDescriptor{
        PropertyId::from_name(search_by_value), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::list_box, list_box.back().order + 1,
        search_by_value, search_by_value, u8"Поиск по значению", u8"Булево",
        ValueKind::boolean, ValueCodec::boolean, ApiAccess::unknown, VersionMask::platform_8_5,
        PersistenceClass::persisted_editable, StorageCodec::control_info, {DefaultKind::boolean, "true"}});
    list_box.back().designer_only = true;
    for (const auto name : {"Header", "HorizontalLines", "VerticalLines"}) {
        auto& property = add_list_box_grid_property(name);
        property.persistence = PersistenceClass::persisted_editable;
        property.storage_codec = StorageCodec::control_info;
        property.default_value = {DefaultKind::boolean, "false"};
    }
    for (const auto name : {"AutoInsertNewRow", "Footer", "EnableStartDrag", "EnableDrag", "UseAlternationRowColor"})
        classify_property(table, name, StorageCodec::control_info, DefaultKind::boolean, "false");
    for (const auto name : {"Header", "ChangeSettingOfColumns", "ChangePositionOfColumns", "ChangeRowSet", "HorizontalLines", "VerticalLines"})
        classify_property(table, name, StorageCodec::control_info, DefaultKind::boolean, "true");
    auto columns = std::ranges::find(table, "Columns", &PropertyDescriptor::api_name);
    if (columns == table.end()) throw std::logic_error("missing Table Columns");
    columns->persistence = PersistenceClass::persisted_readonly;
    columns->storage_codec = StorageCodec::collection_record;
    columns->value_codec = ValueCodec::table_columns;
    columns->default_value = {DefaultKind::none, {}};

    auto& progress_bar = properties[static_cast<std::size_t>(ControlKind::progress_bar)];
    classify_property(progress_bar, "MaxValue", StorageCodec::control_info, DefaultKind::integer, "100");
    std::ranges::find(progress_bar, "MaxValue", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(progress_bar, "MinValue", StorageCodec::control_info, DefaultKind::integer, "0");
    std::ranges::find(progress_bar, "MinValue", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(progress_bar, "Step", StorageCodec::control_info, DefaultKind::integer, "1");
    std::ranges::find(progress_bar, "Step", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(progress_bar, "ShowStyle", StorageCodec::control_info,
        DefaultKind::enumeration, "ProgressBarSmoothingMode.Smooth");
    std::ranges::find(progress_bar, "ShowStyle", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(progress_bar, "ShowPercent", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(progress_bar, "Orientation", StorageCodec::control_info,
        DefaultKind::enumeration, "Orientation.Auto");
    std::ranges::find(progress_bar, "Orientation", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;

    auto& track_bar = properties[static_cast<std::size_t>(ControlKind::track_bar)];
    classify_property(track_bar, "MaxValue", StorageCodec::control_info, DefaultKind::integer, "100");
    std::ranges::find(track_bar, "MaxValue", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(track_bar, "MinValue", StorageCodec::control_info, DefaultKind::integer, "0");
    std::ranges::find(track_bar, "MinValue", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(track_bar, "Step", StorageCodec::control_info, DefaultKind::integer, "1");
    std::ranges::find(track_bar, "Step", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(track_bar, "LargeStep", StorageCodec::control_info, DefaultKind::integer, "10");
    std::ranges::find(track_bar, "LargeStep", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(track_bar, "MarkingStep", StorageCodec::control_info, DefaultKind::integer, "5");
    std::ranges::find(track_bar, "MarkingStep", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(track_bar, "Transparent", StorageCodec::control_base, DefaultKind::boolean, "false");
    classify_property(track_bar, "MarkingAppearance", StorageCodec::control_info,
        DefaultKind::enumeration, "TrackBarMarkingAppearance.BottomRight");
    std::ranges::find(track_bar, "MarkingAppearance", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(track_bar, "Orientation", StorageCodec::control_info,
        DefaultKind::enumeration, "Orientation.Auto");
    std::ranges::find(track_bar, "Orientation", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;

    for (const auto name : {"BackColor", "TextColor", "FieldBackColor", "FieldTextColor"})
        add_inherited_appearance(ControlKind::text_document_field, name);
    auto& text_document_field = properties[static_cast<std::size_t>(ControlKind::text_document_field)];
    if (const auto selected_text = std::ranges::find(text_document_field, "SelectedText", &PropertyDescriptor::api_name);
        selected_text != text_document_field.end()) {
        selected_text->persistence = PersistenceClass::runtime_only;
        selected_text->storage_codec = StorageCodec::none;
        selected_text->default_value = {DefaultKind::none, {}};
    }
    text_document_field.push_back(PropertyDescriptor{
        PropertyId::from_name("ReadOnly"), DescriptorOwner::control,
        PropertySurface::control_payload, ControlKind::text_document_field,
        std::ranges::max_element(text_document_field, {}, &PropertyDescriptor::order)->order + 1,
        "ReadOnly", "ReadOnly", u8"ТолькоПросмотр", u8"Булево",
        ValueKind::boolean, ValueCodec::boolean, ApiAccess::read_write, VersionMask::platform_8_5,
        PersistenceClass::persisted_editable, StorageCodec::control_info, {DefaultKind::boolean, "false"}});
    text_document_field.push_back(PropertyDescriptor{
        .id = PropertyId::from_name("EditorExtension"), .owner = DescriptorOwner::control,
        .surface = PropertySurface::control_payload, .control_kind = ControlKind::text_document_field,
        .order = std::ranges::max_element(text_document_field, {}, &PropertyDescriptor::order)->order + 1,
        .xml_name = "EditorExtension", .api_name = "EditorExtension",
        .russian_name = u8"Расширение редактора", .platform_type = u8"Расширение текстового редактора",
        .value_kind = ValueKind::enumeration, .value_codec = ValueCodec::enumeration,
        .api_access = ApiAccess::unknown, .version_mask = VersionMask::platform_8_5,
        .persistence = PersistenceClass::persisted_editable, .storage_codec = StorageCodec::control_info,
        .default_value = {DefaultKind::enumeration, "TextDocumentEditorExtension.None"},
        .enumeration_type = "TextDocumentEditorExtension", .enumeration_members = text_document_editor_extensions,
        .designer_only = true});
    text_document_field.push_back(PropertyDescriptor{
        .id = PropertyId::from_name("EditorExtensionId"), .owner = DescriptorOwner::control,
        .surface = PropertySurface::control_payload, .control_kind = ControlKind::text_document_field,
        .order = std::ranges::max_element(text_document_field, {}, &PropertyDescriptor::order)->order + 1,
        .xml_name = "EditorExtensionId", .api_name = "EditorExtensionId",
        .russian_name = u8"Идентификатор расширения редактора", .platform_type = u8"УникальныйИдентификатор",
        .value_kind = ValueKind::identifier, .value_codec = ValueCodec::uuid,
        .api_access = ApiAccess::unknown, .version_mask = VersionMask::platform_8_5,
        .persistence = PersistenceClass::persisted_editable, .storage_codec = StorageCodec::control_info,
        .default_value = {DefaultKind::none, {}}, .designer_only = true});

    auto& input_field = properties[static_cast<std::size_t>(ControlKind::input_field)];
    const auto mask = std::ranges::find(input_field, "Mask", &PropertyDescriptor::api_name);
    const auto restriction = std::ranges::find(input_field, "TypeRestriction", &PropertyDescriptor::api_name);
    const auto type_link_item = std::ranges::find(input_field, "TypeLinkItem", &PropertyDescriptor::api_name);
    if (mask == input_field.end() || restriction == input_field.end() || type_link_item == input_field.end())
        throw std::logic_error("missing InputField editor descriptor");
    classify_property(input_field, "Mask", StorageCodec::control_info, DefaultKind::string, "");
    restriction->persistence = PersistenceClass::runtime_only;
    restriction->storage_codec = StorageCodec::none;
    restriction->default_value = {DefaultKind::none, {}};
    type_link_item->value_kind = ValueKind::number;
    type_link_item->value_codec = ValueCodec::integer32;
    type_link_item->persistence = PersistenceClass::persisted_readonly;
    type_link_item->storage_codec = StorageCodec::control_info;
    type_link_item->default_value = {DefaultKind::integer, "1"};
    for (const auto name : {"MinValue", "MaxValue"}) {
        auto property = std::ranges::find(input_field, name, &PropertyDescriptor::api_name);
        if (property == input_field.end()) throw std::logic_error("missing InputField bound");
        property->persistence = PersistenceClass::persisted_editable;
        property->value_codec = ValueCodec::typed_value;
        property->storage_codec = StorageCodec::control_info;
        property->default_value = {DefaultKind::undefined, "undefined"};
    }
    classify_property(input_field, "TextEdit", StorageCodec::control_info, DefaultKind::boolean, "true");
    if (const auto choice_list = std::ranges::find(input_field, "ChoiceList", &PropertyDescriptor::api_name);
        choice_list != input_field.end()) {
        choice_list->persistence = PersistenceClass::runtime_only;
        choice_list->storage_codec = StorageCodec::none;
        choice_list->value_codec = ValueCodec::value_list_reference;
        choice_list->default_value = {DefaultKind::none, {}};
    }
    for (const auto name : {"Picture", "ChoiceButtonPicture", "SelButtonPicture"}) {
        classify_property(input_field, name, StorageCodec::picture_record, DefaultKind::none, "");
    }
    classify_property(input_field, "IncompleteChoiceMode", StorageCodec::control_info,
        DefaultKind::enumeration, "IncompleteChoiceMode.OnEnterPressed");
    std::ranges::find(input_field, "IncompleteChoiceMode", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(input_field, "ListChoiceMode", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "Shortcut", StorageCodec::control_info, DefaultKind::shortcut, "None");
    classify_property(input_field, "Format", StorageCodec::control_info, DefaultKind::string, "");
    std::ranges::find(input_field, "Format", &PropertyDescriptor::api_name)->value_codec = ValueCodec::localized_text;
    classify_property(input_field, "ReadOnly", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "HorizontalAlign", StorageCodec::control_info, DefaultKind::enumeration, "Auto");
    classify_property(input_field, "VerticalAlign", StorageCodec::control_info, DefaultKind::enumeration, "Top");
    classify_property(input_field, "ChoiceListHeight", StorageCodec::control_info, DefaultKind::integer, "0");
    std::ranges::find(input_field, "ChoiceListHeight", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(input_field, "ChoiceListWidth", StorageCodec::control_info, DefaultKind::integer, "0");
    std::ranges::find(input_field, "ChoiceListWidth", &PropertyDescriptor::api_name)->value_codec = ValueCodec::integer32;
    classify_property(
        input_field,
        "AutoChoiceIncomplete",
        StorageCodec::control_info,
        DefaultKind::boolean,
        "false");
    classify_property(input_field, "Wrap", StorageCodec::control_info, DefaultKind::boolean, "true");
    classify_property(input_field, "ChooseType", StorageCodec::control_info, DefaultKind::boolean, "true");
    classify_property(input_field, "MarkNegatives", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "ChoiceButton", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "OpenButton", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "ClearButton", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "SpinButton", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "ChoiceListButton", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "Transparent", StorageCodec::control_base, DefaultKind::boolean, "false");
    classify_property(input_field, "MultiLine", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "ExtendedEdit", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(input_field, "PasswordMode", StorageCodec::control_info, DefaultKind::boolean, "false");
    classify_property(
        input_field,
        "AutoMarkIncomplete",
        StorageCodec::control_info,
        DefaultKind::boolean,
        "false");
    for (const auto property_name : {"ChoiceIncomplete", "MarkIncomplete", "SelectedText"}) {
        if (const auto property = std::ranges::find(input_field, property_name, &PropertyDescriptor::api_name);
            property != input_field.end()) {
            property->persistence = PersistenceClass::runtime_only;
            property->storage_codec = StorageCodec::none;
            if (property_name == std::string_view{"SelectedText"})
                property->default_value = {DefaultKind::none, {}};
        }
    }
    auto scroll_bar_order = std::ranges::max(input_field, {}, &PropertyDescriptor::order).order + 1;
    for (const auto& spec : detail::input_field_scroll_bar_specs) {
        auto property = *std::ranges::find(table, spec.property, &PropertyDescriptor::api_name);
        property.control_kind = ControlKind::input_field;
        property.order = scroll_bar_order++;
        property.api_access = ApiAccess::read_write;
        property.default_value = {DefaultKind::enumeration, spec.default_qualified};
        property.enumeration_type = spec.type_name;
        property.enumeration_members = spec.members;
        property.designer_only = false;
        input_field.push_back(property);
    }
    auto list_item_type = value_list_item_type;
    list_item_type.control_kind = ControlKind::input_field;
    list_item_type.order = scroll_bar_order;
    input_field.push_back(list_item_type);
    input_field.push_back(PropertyDescriptor{
        .id = PropertyId::from_name("DefaultStringLength"),
        .control_kind = ControlKind::input_field,
        .order = scroll_bar_order + 1,
        .xml_name = "DefaultStringLength",
        .api_name = "DefaultStringLength",
        .russian_name = u8"Длина строкового режима",
        .platform_type = u8"Число",
        .value_kind = ValueKind::number,
        .value_codec = ValueCodec::unsigned32,
        .api_access = ApiAccess::read_write,
        .version_mask = VersionMask::platform_8_5,
        .persistence = PersistenceClass::persisted_editable,
        .storage_codec = StorageCodec::control_info,
        // The editor type and mask determine the default at read time.
        .default_value = {DefaultKind::none, {}},
        .designer_only = true,
    });

    input_field.push_back(PropertyDescriptor{
        .id = PropertyId::from_name("FixFractionalLength"),
        .control_kind = ControlKind::input_field,
        .order = scroll_bar_order + 2,
        .xml_name = "FixFractionalLength",
        .api_name = "FixFractionalLength",
        .russian_name = u8"Фикс. длина дробной части",
        .platform_type = u8"Булево",
        .value_kind = ValueKind::boolean,
        .value_codec = ValueCodec::boolean,
        .api_access = ApiAccess::read_write,
        .version_mask = VersionMask::platform_8_5,
        .persistence = PersistenceClass::persisted_editable,
        .storage_codec = StorageCodec::control_info,
        .default_value = {DefaultKind::boolean, "true"},
        .designer_only = true,
    });

    // Эти имена принадлежат расширениям полей формы и недоступны обычным контролам 8.5.1.1343.
    constexpr std::array unavailable_extension_properties{
        std::pair{ControlKind::dendrogram, std::string_view{"AutoMaxHeight"}},
        std::pair{ControlKind::dendrogram, std::string_view{"AutoMaxWidth"}},
        std::pair{ControlKind::dendrogram, std::string_view{"MaxHeight"}},
        std::pair{ControlKind::dendrogram, std::string_view{"MaxWidth"}},
        std::pair{ControlKind::dendrogram, std::string_view{"VerticalStretch"}},
        std::pair{ControlKind::dendrogram, std::string_view{"HorizontalStretch"}},
        std::pair{ControlKind::geographical_schema_field, std::string_view{"AutoMaxHeight"}},
        std::pair{ControlKind::geographical_schema_field, std::string_view{"AutoMaxWidth"}},
        std::pair{ControlKind::geographical_schema_field, std::string_view{"MaxHeight"}},
        std::pair{ControlKind::geographical_schema_field, std::string_view{"MaxWidth"}},
        std::pair{ControlKind::geographical_schema_field, std::string_view{"VerticalStretch"}},
        std::pair{ControlKind::geographical_schema_field, std::string_view{"HorizontalStretch"}},
        std::pair{ControlKind::graphical_schema_field, std::string_view{"VerticalStretch"}},
        std::pair{ControlKind::graphical_schema_field, std::string_view{"HorizontalStretch"}},
        std::pair{ControlKind::graphical_schema_field, std::string_view{"Edit"}},
        std::pair{ControlKind::gantt_chart, std::string_view{"AutoMaxWidth"}},
        std::pair{ControlKind::gantt_chart, std::string_view{"MaxWidth"}},
    };
    for (const auto& [kind, name] : unavailable_extension_properties) {
        auto& control_properties = properties[static_cast<std::size_t>(kind)];
        auto property = std::ranges::find(control_properties, name, &PropertyDescriptor::api_name);
        if (property == control_properties.end())
            throw std::logic_error("unavailable ordinary-form property is missing from the help catalog");
        property->persistence = PersistenceClass::unsupported_by_platform;
        property->storage_codec = StorageCodec::none;
        property->default_value = {DefaultKind::none, {}};
    }

    for (const auto kind : {ControlKind::dendrogram, ControlKind::geographical_schema_field,
                            ControlKind::graphical_schema_field}) {
        auto& control_properties = properties[static_cast<std::size_t>(kind)];
        for (const auto name : {"Width", "Height"}) {
            classify_property(control_properties, name, StorageCodec::position_record, DefaultKind::integer, "0");
            auto property = std::ranges::find(control_properties, name, &PropertyDescriptor::api_name);
            property->surface = PropertySurface::panel_placement;
            property->value_codec = ValueCodec::integer32;
        }
    }

    classify_property(
        panel_placement_properties,
        "Left",
        StorageCodec::position_record,
        DefaultKind::integer,
        "0");
    classify_property(
        panel_placement_properties,
        "Top",
        StorageCodec::position_record,
        DefaultKind::integer,
        "0");
    classify_property(
        panel_placement_properties,
        "Width",
        StorageCodec::position_record,
        DefaultKind::integer,
        "0");
    classify_property(
        panel_placement_properties,
        "Height",
        StorageCodec::position_record,
        DefaultKind::integer,
        "0");
    classify_property(
        panel_placement_properties,
        "Visible",
        StorageCodec::position_record,
        DefaultKind::boolean,
        "true");

    classify_property(panel_placement_properties, "DefaultControl", StorageCodec::position_record,
        DefaultKind::boolean, "false");
    std::ranges::find(panel_placement_properties, "DefaultControl", &PropertyDescriptor::api_name)->api_access = ApiAccess::read_write;

    auto collapse = std::ranges::find(panel_placement_properties, "Collapse", &PropertyDescriptor::api_name);
    if (collapse == panel_placement_properties.end()) throw std::logic_error("missing runtime Collapse property");
    collapse->persistence = PersistenceClass::runtime_only;
    collapse->storage_codec = StorageCodec::none;
    collapse->default_value = {DefaultKind::enumeration, "ControlCollapseMode.None"};

    for (const auto name : {"ModalMode", "Modified", "CloseOnChoice", "CloseOnOwnerClose", "ChoiceMode", "ThisForm",
                            "AllowNormalState", "AllowDockedState", "AllowAutohideState", "AllowFloatState", "AllowJoinWindow",
                            "ReadOnly", "MultipleChoice", "WindowOptionsName", "WindowOptionsKey", "UniqueKey", "ChoiceInitialValue", "CurrentControl"}) {
        auto property = std::ranges::find(form_properties, name, &PropertyDescriptor::api_name);
        if (property == form_properties.end()) throw std::logic_error("missing runtime Form property");
        property->persistence = PersistenceClass::runtime_only;
        property->storage_codec = StorageCodec::none;
        property->default_value = name == std::string_view{"CloseOnChoice"}
            ? DefaultValue{DefaultKind::boolean, "true"} :
            (name == std::string_view{"ReadOnly"} || name == std::string_view{"MultipleChoice"})
                ? DefaultValue{DefaultKind::boolean, "false"} :
            (name == std::string_view{"WindowOptionsName"} || name == std::string_view{"WindowOptionsKey"})
                ? DefaultValue{DefaultKind::string, ""} : DefaultValue{DefaultKind::none, {}};
        if (name == std::string_view{"CurrentControl"}) property->value_kind = ValueKind::object;
        if (name == std::string_view{"UniqueKey"} || name == std::string_view{"ChoiceInitialValue"})
            property->value_codec = ValueCodec::runtime_value;
    }
    auto form_owner = std::ranges::find(form_properties, "FormOwner", &PropertyDescriptor::api_name);
    if (form_owner == form_properties.end()) throw std::logic_error("missing runtime FormOwner property");
    form_owner->persistence = PersistenceClass::runtime_only;
    form_owner->storage_codec = StorageCodec::none;
    form_owner->default_value = {DefaultKind::undefined, "undefined"};
    if (auto property = std::ranges::find(form_properties, "CaptionPicture", &PropertyDescriptor::api_name);
        property != form_properties.end()) {
        property->persistence = PersistenceClass::persisted_editable;
        property->storage_codec = StorageCodec::root_record;
        property->default_value = {DefaultKind::none, {}};
    }
    classify_property(form_properties, "EnterKeyBehavior", StorageCodec::root_record,
        DefaultKind::enumeration, "EnterKeyBehaviorType.ControlNavigation");
    std::ranges::find(form_properties, "EnterKeyBehavior", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(form_properties, "SizeChange", StorageCodec::root_record,
        DefaultKind::enumeration, "WindowSizeChange.Change");
    std::ranges::find(form_properties, "SizeChange", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(form_properties, "ChangeWindowAppearanceMode", StorageCodec::root_record,
        DefaultKind::enumeration, "WindowAppearanceModeChange.Auto");
    std::ranges::find(form_properties, "ChangeWindowAppearanceMode", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(form_properties, "WindowLocation", StorageCodec::root_record,
        DefaultKind::enumeration, "WindowLocationVariant.Auto");
    std::ranges::find(form_properties, "WindowLocation", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(form_properties, "WindowState", StorageCodec::root_record,
        DefaultKind::enumeration, "WindowStateVariant.Normal");
    classify_property(form_properties, "WindowAppearanceMode", StorageCodec::root_record,
        DefaultKind::enumeration, "WindowAppearanceModeVariant.Normal");
    std::ranges::find(form_properties, "WindowAppearanceMode", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(form_properties, "ConnectableWindow", StorageCodec::root_record,
        DefaultKind::boolean, "false");
    std::ranges::find(form_properties, "WindowState", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    classify_property(form_properties, "WindowDockLocation", StorageCodec::root_record,
        DefaultKind::enumeration, "WindowDockVariant.Left");
    std::ranges::find(form_properties, "WindowDockLocation", &PropertyDescriptor::api_name)->value_codec = ValueCodec::enumeration;
    std::ranges::find(form_properties, "ThisForm", &PropertyDescriptor::api_name)->value_codec = ValueCodec::form_reference;

    classify_property(form_properties, "Style", StorageCodec::root_record, DefaultKind::style, "auto");
    auto form_style = std::ranges::find(form_properties, "Style", &PropertyDescriptor::api_name);
    if (form_style == form_properties.end()) throw std::logic_error("missing Form.Style descriptor");
    form_style->value_codec = ValueCodec::style;
    form_style->value_kind = ValueKind::object;

    classify_property(
        form_properties,
        "Caption",
        StorageCodec::root_record,
        DefaultKind::string,
        "");
    std::ranges::find(form_properties, "Caption", &PropertyDescriptor::api_name)->value_codec =
        ValueCodec::localized_text;
    classify_property(
        form_properties,
        "AutoTitle",
        StorageCodec::root_record,
        DefaultKind::boolean,
        "true");
    classify_property(
        form_properties,
        "AllowClose",
        StorageCodec::root_record,
        DefaultKind::boolean,
        "true");
    classify_property(
        form_properties,
        "DesktopMode",
        StorageCodec::root_record,
        DefaultKind::boolean,
        "false");
    classify_property(
        form_properties,
        "Width",
        StorageCodec::root_record,
        DefaultKind::integer,
        "400");
    classify_property(
        form_properties,
        "Height",
        StorageCodec::root_record,
        DefaultKind::integer,
        "300");

    auto& button_events = events[static_cast<std::size_t>(ControlKind::button)];
    const auto click = std::ranges::find(
        button_events,
        std::string_view{"Click"},
        &EventDescriptor::api_name);
    if (click == button_events.end()) {
        throw std::logic_error("missing Button.Click event for proven storage override");
    }
    click->persistence = PersistenceClass::persisted_editable;
    click->storage_codec = StorageCodec::event_record;
    click->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";

    auto& active_x_events = events[static_cast<std::size_t>(ControlKind::active_x_control)];
    // Designer stores the class event index, not the COM DISPID. The 1C host event has its own ID.
    for (const auto& [name, russian, storage_id] : std::array{
             std::tuple{"Change", u8"Изменение", 2U},
             std::tuple{"BeforeDragOver", u8"Перед перетаскиванием", 0U},
             std::tuple{"BeforeDropOrPaste", u8"Перед сбросом или вставкой", 1U},
             std::tuple{"DblClick", u8"Двойное нажатие мыши", 3U},
             std::tuple{"DropButtonClick", u8"Нажатие кнопки раскрытия", 4U},
             std::tuple{"Error", u8"Ошибка", 5U},
             std::tuple{"KeyDown", u8"Нажатие клавиши", 6U},
             std::tuple{"KeyPress", u8"Ввод символа", 7U},
             std::tuple{"KeyUp", u8"Отпускание клавиши", 8U},
             std::tuple{"MouseDown", u8"Нажатие кнопки мыши", 9U},
             std::tuple{"MouseMove", u8"Перемещение мыши", 10U},
             std::tuple{"MouseUp", u8"Отпускание кнопки мыши", 11U},
             std::tuple{"OnChange", u8"ПриИзменении", 2147483647U}}) {
        active_x_events.push_back({DescriptorOwner::control, ControlKind::active_x_control,
            active_x_events.size(), name, name, russian, VersionMask::platform_8_5,
            PersistenceClass::persisted_editable, StorageCodec::event_record,
            "e1692cc2-605b-4535-84dd-28440238746c", storage_id});
    }
    active_x_events.push_back({DescriptorOwner::control, ControlKind::active_x_control,
        active_x_events.size(), "Click", "Click", u8"Нажатие", VersionMask::platform_8_5,
        PersistenceClass::persisted_editable, StorageCodec::event_record,
        "e1692cc2-605b-4535-84dd-28440238746c"});

    auto& label_events = events[static_cast<std::size_t>(ControlKind::label_decoration)];
    const auto label_click = std::ranges::find(
        label_events,
        std::string_view{"Click"},
        &EventDescriptor::api_name);
    if (label_click == label_events.end()) {
        throw std::logic_error("missing LabelDecoration.Click event for proven storage override");
    }
    label_click->persistence = PersistenceClass::persisted_editable;
    label_click->storage_codec = StorageCodec::event_record;
    label_click->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
    label_click->storage_event_id = 0U;

    auto& picture_events = events[static_cast<std::size_t>(ControlKind::picture_decoration)];
    const auto picture_click = std::ranges::find(
        picture_events,
        std::string_view{"Click"},
        &EventDescriptor::api_name);
    if (picture_click == picture_events.end()) {
        throw std::logic_error("missing PictureDecoration.Click event for proven storage override");
    }
    picture_click->persistence = PersistenceClass::persisted_editable;
    picture_click->storage_codec = StorageCodec::event_record;
    picture_click->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
    picture_click->storage_event_id = 0U;

    constexpr std::array picture_drag_events{
        std::pair{"DragStart", 3U}, std::pair{"DragCheck", 4U},
        std::pair{"DragEnd", 5U}, std::pair{"Drag", 6U},
    };
    constexpr std::array list_box_events{
        std::pair{"Selection", 34U}, std::pair{"OnActivateRow", 37U},
        std::pair{"OnCheckChange", 17U},
    };
    const auto classify_control_events = [&](ControlKind kind, const auto& entries) {
        auto& descriptors = events[static_cast<std::size_t>(kind)];
        for (const auto& [name, id] : entries) {
            const auto event = std::ranges::find(descriptors, std::string_view{name}, &EventDescriptor::api_name);
            if (event == descriptors.end()) throw std::logic_error("missing proven control event");
            event->persistence = PersistenceClass::persisted_editable;
            event->storage_codec = StorageCodec::event_record;
            event->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
            event->storage_event_id = id;
        }
    };
    const auto append_authoring_event = [&](ControlKind kind, std::string_view name,
                                           std::u8string_view designer_name, std::uint32_t id) {
        auto& descriptors = events[static_cast<std::size_t>(kind)];
        const auto order = std::ranges::max_element(descriptors, {}, &EventDescriptor::order)->order + 1;
        descriptors.push_back({DescriptorOwner::control, kind, order, name, name, designer_name,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable, StorageCodec::event_record,
            "e1692cc2-605b-4535-84dd-28440238746c", id});
    };
    // HTMLDocumentField хранит упорядоченную таблицу событий DOM. Имена совпадают с Designer.
    constexpr std::array dom_events{
        u8"onhelp", u8"onclick", u8"ondblclick", u8"onkeypress",
        u8"onkeydown", u8"onkeyup", u8"onmouseout", u8"onmouseover",
        u8"onmousemove", u8"onmousedown", u8"onmouseup", u8"onmousewheel",
        u8"onselectstart", u8"onfilterchange", u8"ondragstart", u8"onbeforeupdate",
        u8"onafterupdate", u8"onerrorupdate", u8"onrowexit", u8"onrowenter",
        u8"ondatasetchanged", u8"ondataavailable", u8"ondatasetcomplete", u8"onlosecapture",
        u8"onproperychange", u8"onscroll", u8"onfocus", u8"onblur",
        u8"ondrag", u8"ondragend", u8"ondragenter", u8"ondragover",
        u8"ondragleave", u8"ondrop", u8"onbeforecut", u8"oncut",
        u8"onbeforecopy", u8"oncopy", u8"onbeforepaste", u8"onpaste",
        u8"oncontextmenu", u8"onrowsdelete", u8"onrowsinserted", u8"oncellchange",
        u8"onreadystatechange", u8"onlayoutcomplete", u8"onpage", u8"onmouseenter",
        u8"onmouseleave", u8"onactivate", u8"ondeactivate", u8"onbeforedeactivate",
        u8"onbeforeactivate", u8"onfocusin", u8"onfocusout", u8"onmove",
        u8"oncontrolselect", u8"onmovestart", u8"onmoveend", u8"onresizestart",
        u8"onresizeend",
    };
    for (std::uint32_t index = 0; index < dom_events.size(); ++index) {
        const std::u8string_view label = dom_events[index];
        const std::string_view name{reinterpret_cast<const char*>(label.data()), label.size()};
        append_authoring_event(ControlKind::html_document_field, name, label, index + 1);
    }
    append_authoring_event(ControlKind::gantt_chart, "Selection", u8"Выбор", 0);
    append_authoring_event(ControlKind::gantt_chart, "DetailProcessing", u8"Обработка расшифровки", 1);
    append_authoring_event(ControlKind::gantt_chart, "OnActivateValue", u8"При активизации значения", 3);
    append_authoring_event(ControlKind::gantt_chart, "OnActivateInterval", u8"При активизации интервала", 4);
    append_authoring_event(ControlKind::gantt_chart, "BeforeCollapse", u8"Перед сворачиванием", 7);
    append_authoring_event(ControlKind::gantt_chart, "BeforeExpand", u8"Перед разворачиванием", 8);
    append_authoring_event(ControlKind::geographical_schema_field, "DetailProcessing", u8"Обработка расшифровки", 1);
    append_authoring_event(ControlKind::choice_field, "TextEditEnd", u8"Окончание ввода текста", 10);
    append_authoring_event(ControlKind::choice_field, "AutoCompleteText", u8"Автоподбор текста", 11);
    append_authoring_event(ControlKind::chart, "OnActivate", u8"При активизации содержимого", 2);
    append_authoring_event(ControlKind::chart, "OnValueEdit", u8"При редактировании значения", 3);

    // Недоступны как назначаемые действия обычной формы в 8.5.1.1343 Linux.
    for (const auto& [kind, name] : std::array{
            std::pair{ControlKind::pivot_chart, std::string_view{"Selection"}},
            std::pair{ControlKind::pivot_chart, std::string_view{"DetailProcessing"}}}) {
        auto& descriptors = events[static_cast<std::size_t>(kind)];
        const auto event = std::ranges::find(descriptors, name, &EventDescriptor::api_name);
        if (event == descriptors.end()) throw std::logic_error("unavailable event is missing from the help catalog");
        event->persistence = PersistenceClass::unsupported_by_platform;
        event->storage_codec = StorageCodec::none;
        event->storage_tag = {};
        event->storage_event_id.reset();
    }
    // Designer читает OnActivateArea через IProperties (36), хотя GetAction его не возвращает.
    constexpr std::array spreadsheet_events{
        std::pair{"Selection", 0U}, std::pair{"DetailProcessing", 1U}, std::pair{"OnActivateArea", 2U},
        std::pair{"DragStart", 3U},
        std::pair{"DragCheck", 4U}, std::pair{"DragEnd", 5U}, std::pair{"Drag", 6U},
        std::pair{"OnChangeAreaContent", 7U},
    };
    constexpr std::array chart_events{std::pair{"Selection", 0U}, std::pair{"DetailProcessing", 1U}};
    classify_control_events(ControlKind::chart, chart_events);
    classify_control_events(ControlKind::dendrogram, chart_events);
    classify_control_events(ControlKind::gantt_chart, std::array{std::pair{"OnIntervalEditEnd", 2U}});
    classify_control_events(ControlKind::html_document_field, std::array{std::pair{"DocumentComplete", 0U}});
    classify_control_events(ControlKind::geographical_schema_field, std::array{std::pair{"Selection", 0U}});
    classify_control_events(ControlKind::graphical_schema_field,
        std::array{std::pair{"Selection", 0U}, std::pair{"OnActivate", 1U}});
    classify_control_events(ControlKind::spreadsheet_document_field, spreadsheet_events);
    classify_control_events(ControlKind::picture_decoration, picture_drag_events);
    classify_control_events(ControlKind::list_box, list_box_events);

    constexpr std::array calendar_event_storage{
        std::pair{"Selection", 1U},
        std::pair{"DragStart", 3U},
        std::pair{"DragEnd", 5U},
        std::pair{"Drag", 6U},
        std::pair{"OnActivateDate", 0U},
        std::pair{"OnPeriodOutput", 2U},
        std::pair{"OnChange", 2147483647U},
        std::pair{"DragCheck", 4U},
    };
    auto& calendar_events = events[static_cast<std::size_t>(ControlKind::calendar_field)];
    for (const auto& [name, storage_id] : calendar_event_storage) {
        const auto event = std::ranges::find(calendar_events, std::string_view{name}, &EventDescriptor::api_name);
        if (event == calendar_events.end()) {
            throw std::logic_error("missing CalendarField event for proven storage override");
        }
        event->persistence = PersistenceClass::persisted_editable;
        event->storage_codec = StorageCodec::event_record;
        event->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
        event->storage_event_id = storage_id;
    }

    auto& panel_events = events[static_cast<std::size_t>(ControlKind::panel)];
    const auto page_change = std::ranges::find(panel_events, std::string_view{"OnCurrentPageChange"}, &EventDescriptor::api_name);
    if (page_change == panel_events.end()) throw std::logic_error("missing Panel page change event");
    page_change->persistence = PersistenceClass::persisted_editable;
    page_change->storage_codec = StorageCodec::event_record;
    page_change->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
    page_change->storage_event_id = 0U;

    constexpr std::array table_event_storage{
        std::pair{"Selection", 34U}, std::pair{"ValueChoice", 48U}, std::pair{"DragStart", 900U},
        std::pair{"OnCurrentParentChange", 46U},
        std::pair{"ChoiceProcessing", 52U}, std::pair{"NewObjectWriteProcessing", 50U},
        std::pair{"DragEnd", 902U}, std::pair{"BeforeAddRow", 40U}, std::pair{"BeforeRowChange", 41U},
        std::pair{"BeforeEditEnd", 44U}, std::pair{"BeforeDeleteRow", 42U}, std::pair{"Drag", 903U},
        std::pair{"AfterDeleteLine", 51U}, std::pair{"OnActivateColumn", 36U}, std::pair{"OnActivateRow", 35U},
        std::pair{"OnActivateCell", 37U}, std::pair{"OnRowOutput", 47U}, std::pair{"OnCheckChange", 45U},
        std::pair{"OnStartEdit", 43U}, std::pair{"OnEditEnd", 49U}, std::pair{"OnDataGet", 53U},
        std::pair{"DragCheck", 901U},
    };
    auto& table_events = events[static_cast<std::size_t>(ControlKind::table)];
    for (const auto& [name, id] : table_event_storage) {
        const auto event = std::ranges::find(table_events, std::string_view{name}, &EventDescriptor::api_name);
        if (event == table_events.end()) throw std::logic_error("missing Table event");
        event->persistence = PersistenceClass::persisted_editable;
        event->storage_codec = StorageCodec::event_record;
        event->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
        event->storage_event_id = id;
    }
    // The ValueTree source stores its handlers after the grid's event descriptors.
    append_authoring_event(ControlKind::table, "BeforeExpand", u8"ПередРазворачиванием", 10000U);
    append_authoring_event(ControlKind::table, "BeforeCollapse", u8"ПередСворачиванием", 10001U);

    constexpr std::array choice_input_events{
        std::pair{"StartListChoice", 1U}, std::pair{"StartChoice", 2U}, std::pair{"Clearing", 3U},
        std::pair{"Tuning", 4U}, std::pair{"Opening", 5U}, std::pair{"ChoiceProcessing", 7U},
        std::pair{"OnChange", 2147483647U}, std::pair{"TextEditEnd", 10U}, std::pair{"AutoCompleteText", 11U},
    };
    for (const auto kind : {ControlKind::choice_field, ControlKind::input_field}) {
        auto& descriptors = events[static_cast<std::size_t>(kind)];
        for (const auto& [name, id] : choice_input_events) {
            const auto event = std::ranges::find(descriptors, std::string_view{name}, &EventDescriptor::api_name);
            if (event == descriptors.end()) throw std::logic_error("missing ChoiceField or InputField event");
            event->persistence = PersistenceClass::persisted_editable;
            event->storage_codec = StorageCodec::event_record;
            event->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
            event->storage_event_id = id;
        }
    }

    for (const ControlKind kind : {ControlKind::check_box, ControlKind::radio_button, ControlKind::track_bar}) {
        auto& control_events = events[static_cast<std::size_t>(kind)];
        const auto event = std::ranges::find(control_events, std::string_view{"OnChange"},
            &EventDescriptor::api_name);
        if (event == control_events.end()) {
            throw std::logic_error("missing control OnChange event for proven storage override");
        }
        event->persistence = PersistenceClass::persisted_editable;
        event->storage_codec = StorageCodec::event_record;
        event->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
        event->storage_event_id = 2147483647U;
    }
}

}  // namespace

std::span<const PropertyDescriptor> spreadsheet_cell_editor_properties(std::optional<ControlKind> kind) {
    static const auto descriptors = [] {
        std::array<std::vector<PropertyDescriptor>, spreadsheet_cell_editor_kinds.size() + 1> result;
        auto& all = result.back();
        for (std::size_t index = 0; index < spreadsheet_cell_editor_kinds.size(); ++index) {
            const auto editor = spreadsheet_cell_editor_kinds[index];
            const auto append = [&](std::string_view name) {
                const auto* property = find_property(editor, name);
                if (!property) throw std::logic_error("missing cell editor property descriptor");
                result[index].push_back(*property);
                if (std::ranges::find(all, name, &PropertyDescriptor::api_name) == all.end()) all.push_back(*property);
            };
            for (const auto name : table_column_editor_property_names(editor)) {
                if (editor == ControlKind::check_box &&
                    (name == "ThreeState" || name == "TitleLocation" || name == "Transparent" ||
                     name == "HorizontalAlign" || name == "VerticalAlign")) continue;
                if (name != "ValueListItemType" && name != "TypeLinkItem" && name != detail::client_os_info &&
                    std::ranges::find(detail::control_base_window_enum_specs, name, &detail::ControlEnumSpec::property) ==
                        detail::control_base_window_enum_specs.end())
                    append(name);
            }
            if (editor == ControlKind::input_field) append("ValueType");
            if (editor == ControlKind::check_box)
                for (const auto name : {"ThreeState", "Transparent", "TitleLocation", "HorizontalAlign", "VerticalAlign"})
                    append(name);
        }
        return result;
    }();
    if (!kind) return descriptors.back();
    const auto found = std::ranges::find(spreadsheet_cell_editor_kinds, *kind);
    if (found == spreadsheet_cell_editor_kinds.end()) return {};
    return descriptors[static_cast<std::size_t>(found - spreadsheet_cell_editor_kinds.begin())];
}

std::span<const EventDescriptor> spreadsheet_cell_editor_events() {
    static const auto events = [] {
        std::vector<EventDescriptor> result;
        for (const auto kind : spreadsheet_cell_editor_kinds) {
            for (const auto& event : event_descriptors(kind)) {
                if (event.persistence != PersistenceClass::persisted_editable || event.storage_codec != StorageCodec::event_record ||
                    !event.storage_event_id || event.storage_tag.empty() ||
                    std::ranges::find(result, event.xml_name, &EventDescriptor::xml_name) != result.end()) continue;
                result.push_back(event);
            }
        }
        return result;
    }();
    return events;
}

std::span<const PropertyDescriptor> spreadsheet_format_properties(SpreadsheetFormatRole role) {
    static constexpr std::array<std::string_view, 5> HorizontalAlign_members{"Auto", "Center", "Justify", "Left", "Right"};
    static constexpr std::array<std::string_view, 8> PictureSize_members{"AutoSize", "AutoSizeIgnoreScale", "ByFontSize", "Proportionally", "RealSize", "RealSizeIgnoreScale", "Stretch", "Tile"};
    static constexpr std::array<std::string_view, 2> SizeChangeMode_members{"Normal", "QuickChange"};
    static constexpr std::array<std::string_view, 3> SpreadsheetDocumentAreaFillType_members{"Parameter", "Template", "Text"};
    static constexpr std::array<std::string_view, 4> SpreadsheetDocumentCellHighlightMode_members{"Auto", "Cell", "DontHighlight", "Row"};
    static constexpr std::array<std::string_view, 3> SpreadsheetDocumentDetailUse_members{"Cell", "Row", "WithoutProcessing"};
    static constexpr std::array<std::string_view, 3> SpreadsheetDocumentEditableCellShowType_members{"AsInputField", "Auto", "Regular"};
    static constexpr std::array<std::string_view, 19> SpreadsheetDocumentPatternType_members{"Pattern1", "Pattern10", "Pattern11", "Pattern12", "Pattern13", "Pattern14", "Pattern15", "Pattern16", "Pattern17", "Pattern2", "Pattern3", "Pattern4", "Pattern5", "Pattern6", "Pattern7", "Pattern8", "Pattern9", "Solid", "WithoutPattern"};
    static constexpr std::array<std::string_view, 4> SpreadsheetDocumentTextPlacementType_members{"Auto", "Block", "Cut", "Wrap"};
    static constexpr std::array<std::string_view, 6> TextPositionRelativeToPicture_members{"Auto", "Bottom", "Left", "OnTop", "Right", "Top"};
    static constexpr std::array<std::string_view, 3> VerticalAlign_members{"Bottom", "Center", "Top"};
    static const std::array<PropertyDescriptor, 48> descriptors = [] {
        std::array<PropertyDescriptor, 48> result{};
        result[0] = PropertyDescriptor{.id = PropertyId::from_name("Font"), .control_kind = ControlKind::spreadsheet_document_field, .order = 0, .xml_name = "Font", .api_name = "Font", .russian_name = u8"Шрифт", .value_codec = ValueCodec::font, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[1] = PropertyDescriptor{.id = PropertyId::from_name("LeftBorder"), .control_kind = ControlKind::spreadsheet_document_field, .order = 1, .xml_name = "LeftBorder", .api_name = "LeftBorder", .russian_name = u8"ГраницаСлева", .value_codec = ValueCodec::line, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[2] = PropertyDescriptor{.id = PropertyId::from_name("TopBorder"), .control_kind = ControlKind::spreadsheet_document_field, .order = 2, .xml_name = "TopBorder", .api_name = "TopBorder", .russian_name = u8"ГраницаСверху", .value_codec = ValueCodec::line, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[3] = PropertyDescriptor{.id = PropertyId::from_name("RightBorder"), .control_kind = ControlKind::spreadsheet_document_field, .order = 3, .xml_name = "RightBorder", .api_name = "RightBorder", .russian_name = u8"ГраницаСправа", .value_codec = ValueCodec::line, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[4] = PropertyDescriptor{.id = PropertyId::from_name("BottomBorder"), .control_kind = ControlKind::spreadsheet_document_field, .order = 4, .xml_name = "BottomBorder", .api_name = "BottomBorder", .russian_name = u8"ГраницаСнизу", .value_codec = ValueCodec::line, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[5] = PropertyDescriptor{.id = PropertyId::from_name("BorderColor"), .control_kind = ControlKind::spreadsheet_document_field, .order = 5, .xml_name = "BorderColor", .api_name = "BorderColor", .russian_name = u8"ЦветРамки", .value_codec = ValueCodec::color, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[6] = PropertyDescriptor{.id = PropertyId::from_name("Height"), .control_kind = ControlKind::spreadsheet_document_field, .order = 6, .xml_name = "Height", .api_name = "Height", .russian_name = u8"Высота", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[7] = PropertyDescriptor{.id = PropertyId::from_name("Width"), .control_kind = ControlKind::spreadsheet_document_field, .order = 7, .xml_name = "Width", .api_name = "Width", .russian_name = u8"Ширина", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[8] = PropertyDescriptor{.id = PropertyId::from_name("HorizontalAlignment"), .control_kind = ControlKind::spreadsheet_document_field, .order = 8, .xml_name = "HorizontalAlignment", .api_name = "HorizontalAlignment", .russian_name = u8"ГоризонтальноеПоложение", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "HorizontalAlign", .enumeration_members = HorizontalAlign_members};
        result[9] = PropertyDescriptor{.id = PropertyId::from_name("VerticalAlignment"), .control_kind = ControlKind::spreadsheet_document_field, .order = 9, .xml_name = "VerticalAlignment", .api_name = "VerticalAlignment", .russian_name = u8"ВертикальноеПоложение", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "VerticalAlign", .enumeration_members = VerticalAlign_members};
        result[10] = PropertyDescriptor{.id = PropertyId::from_name("TextColor"), .control_kind = ControlKind::spreadsheet_document_field, .order = 10, .xml_name = "TextColor", .api_name = "TextColor", .russian_name = u8"ЦветТекста", .value_codec = ValueCodec::color, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[11] = PropertyDescriptor{.id = PropertyId::from_name("BackColor"), .control_kind = ControlKind::spreadsheet_document_field, .order = 11, .xml_name = "BackColor", .api_name = "BackColor", .russian_name = u8"ЦветФона", .value_codec = ValueCodec::color, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[12] = PropertyDescriptor{.id = PropertyId::from_name("Pattern"), .control_kind = ControlKind::spreadsheet_document_field, .order = 12, .xml_name = "Pattern", .api_name = "Pattern", .russian_name = u8"Узор", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "SpreadsheetDocumentPatternType", .enumeration_members = SpreadsheetDocumentPatternType_members};
        result[13] = PropertyDescriptor{.id = PropertyId::from_name("PatternColor"), .control_kind = ControlKind::spreadsheet_document_field, .order = 13, .xml_name = "PatternColor", .api_name = "PatternColor", .russian_name = u8"ЦветУзора", .value_codec = ValueCodec::color, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[14] = PropertyDescriptor{.id = PropertyId::from_name("TextPlacement"), .control_kind = ControlKind::spreadsheet_document_field, .order = 14, .xml_name = "TextPlacement", .api_name = "TextPlacement", .russian_name = u8"РазмещениеТекста", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "SpreadsheetDocumentTextPlacementType", .enumeration_members = SpreadsheetDocumentTextPlacementType_members};
        result[15] = PropertyDescriptor{.id = PropertyId::from_name("FillType"), .control_kind = ControlKind::spreadsheet_document_field, .order = 15, .xml_name = "FillType", .api_name = "FillType", .russian_name = u8"Заполнение", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "SpreadsheetDocumentAreaFillType", .enumeration_members = SpreadsheetDocumentAreaFillType_members};
        result[16] = PropertyDescriptor{.id = PropertyId::from_name("Protection"), .control_kind = ControlKind::spreadsheet_document_field, .order = 16, .xml_name = "Protection", .api_name = "Protection", .russian_name = u8"Защита", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[17] = PropertyDescriptor{.id = PropertyId::from_name("Hidden"), .control_kind = ControlKind::spreadsheet_document_field, .order = 17, .xml_name = "Hidden", .api_name = "Hidden", .russian_name = u8"Скрыта", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[18] = PropertyDescriptor{.id = PropertyId::from_name("TextOrientation"), .control_kind = ControlKind::spreadsheet_document_field, .order = 18, .xml_name = "TextOrientation", .api_name = "TextOrientation", .russian_name = u8"ОриентацияТекста", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[19] = PropertyDescriptor{.id = PropertyId::from_name("DetailsUse"), .control_kind = ControlKind::spreadsheet_document_field, .order = 19, .xml_name = "DetailsUse", .api_name = "DetailsUse", .russian_name = u8"ИспользованиеРасшифровки", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "SpreadsheetDocumentDetailUse", .enumeration_members = SpreadsheetDocumentDetailUse_members};
        result[20] = PropertyDescriptor{.id = PropertyId::from_name("BySelectedColumns"), .control_kind = ControlKind::spreadsheet_document_field, .order = 20, .xml_name = "BySelectedColumns", .api_name = "BySelectedColumns", .russian_name = u8"ПоВыделеннымКолонкам", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[21] = PropertyDescriptor{.id = PropertyId::from_name("MarkNegatives"), .control_kind = ControlKind::spreadsheet_document_field, .order = 21, .xml_name = "MarkNegatives", .api_name = "MarkNegatives", .russian_name = u8"ВыделятьОтрицательные", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[22] = PropertyDescriptor{.id = PropertyId::from_name("ContainsValue"), .control_kind = ControlKind::spreadsheet_document_field, .order = 22, .xml_name = "ContainsValue", .api_name = "ContainsValue", .russian_name = u8"СодержитЗначение", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[23] = PropertyDescriptor{.id = PropertyId::from_name("ValueType"), .control_kind = ControlKind::spreadsheet_document_field, .order = 23, .xml_name = "ValueType", .api_name = "ValueType", .russian_name = u8"ТипЗначения", .value_codec = ValueCodec::type_domain, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[24] = PropertyDescriptor{.id = PropertyId::from_name("Format"), .control_kind = ControlKind::spreadsheet_document_field, .order = 24, .xml_name = "Format", .api_name = "Format", .russian_name = u8"Формат", .value_codec = ValueCodec::localized_string, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[25] = PropertyDescriptor{.id = PropertyId::from_name("ControlType"), .control_kind = ControlKind::spreadsheet_document_field, .order = 25, .xml_name = "ControlType", .api_name = "ControlType", .russian_name = u8"ТипЭлементаУправления", .value_codec = ValueCodec::uuid, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[26] = PropertyDescriptor{.id = PropertyId::from_name("HyperLink"), .control_kind = ControlKind::spreadsheet_document_field, .order = 26, .xml_name = "HyperLink", .api_name = "HyperLink", .russian_name = u8"Гиперссылка", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[27] = PropertyDescriptor{.id = PropertyId::from_name("QuickDrag"), .control_kind = ControlKind::spreadsheet_document_field, .order = 27, .xml_name = "QuickDrag", .api_name = "QuickDrag", .russian_name = u8"БыстроеПеретаскивание", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[28] = PropertyDescriptor{.id = PropertyId::from_name("AutoMarkIncomplete"), .control_kind = ControlKind::spreadsheet_document_field, .order = 28, .xml_name = "AutoMarkIncomplete", .api_name = "AutoMarkIncomplete", .russian_name = u8"АвтоОтметкаНезаполненного", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[29] = PropertyDescriptor{.id = PropertyId::from_name("MarkIncomplete"), .control_kind = ControlKind::spreadsheet_document_field, .order = 29, .xml_name = "MarkIncomplete", .api_name = "MarkIncomplete", .russian_name = u8"ОтметкаНезаполненного", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[30] = PropertyDescriptor{.id = PropertyId::from_name("Indent"), .control_kind = ControlKind::spreadsheet_document_field, .order = 30, .xml_name = "Indent", .api_name = "Indent", .russian_name = u8"Отступ", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[31] = PropertyDescriptor{.id = PropertyId::from_name("AutoIndent"), .control_kind = ControlKind::spreadsheet_document_field, .order = 31, .xml_name = "AutoIndent", .api_name = "AutoIndent", .russian_name = u8"АвтоОтступ", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[32] = PropertyDescriptor{.id = PropertyId::from_name("EditFormat"), .control_kind = ControlKind::spreadsheet_document_field, .order = 32, .xml_name = "EditFormat", .api_name = "EditFormat", .russian_name = u8"ФорматРедактирования", .value_codec = ValueCodec::localized_string, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[33] = PropertyDescriptor{.id = PropertyId::from_name("ColumnSizeChange"), .control_kind = ControlKind::spreadsheet_document_field, .order = 33, .xml_name = "ColumnSizeChange", .api_name = "ColumnSizeChange", .russian_name = u8"РежимИзмененияРазмераКолонки", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "SizeChangeMode", .enumeration_members = SizeChangeMode_members};
        result[34] = PropertyDescriptor{.id = PropertyId::from_name("Mask"), .control_kind = ControlKind::spreadsheet_document_field, .order = 34, .xml_name = "Mask", .api_name = "Mask", .russian_name = u8"Маска", .value_codec = ValueCodec::localized_string, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[35] = PropertyDescriptor{.id = PropertyId::from_name("Picture"), .control_kind = ControlKind::spreadsheet_document_field, .order = 35, .xml_name = "Picture", .api_name = "Picture", .russian_name = u8"Картинка", .value_codec = ValueCodec::picture, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[36] = PropertyDescriptor{.id = PropertyId::from_name("PictureHorizontalAlignment"), .control_kind = ControlKind::spreadsheet_document_field, .order = 36, .xml_name = "PictureHorizontalAlignment", .api_name = "PictureHorizontalAlignment", .russian_name = u8"ГоризонтальноеПоложениеКартинки", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "HorizontalAlign", .enumeration_members = HorizontalAlign_members};
        result[37] = PropertyDescriptor{.id = PropertyId::from_name("PictureVerticalAlignment"), .control_kind = ControlKind::spreadsheet_document_field, .order = 37, .xml_name = "PictureVerticalAlignment", .api_name = "PictureVerticalAlignment", .russian_name = u8"ВертикальноеПоложениеКартинки", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "VerticalAlign", .enumeration_members = VerticalAlign_members};
        result[38] = PropertyDescriptor{.id = PropertyId::from_name("PictureSize"), .control_kind = ControlKind::spreadsheet_document_field, .order = 38, .xml_name = "PictureSize", .api_name = "PictureSize", .russian_name = u8"РазмерКартинки", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "PictureSize", .enumeration_members = PictureSize_members};
        result[39] = PropertyDescriptor{.id = PropertyId::from_name("TextPosition"), .control_kind = ControlKind::spreadsheet_document_field, .order = 39, .xml_name = "TextPosition", .api_name = "TextPosition", .russian_name = u8"ПоложениеТекста", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "TextPositionRelativeToPicture", .enumeration_members = TextPositionRelativeToPicture_members};
        result[40] = PropertyDescriptor{.id = PropertyId::from_name("AutoWidthCalculation"), .control_kind = ControlKind::spreadsheet_document_field, .order = 40, .xml_name = "AutoWidthCalculation", .api_name = "AutoWidthCalculation", .russian_name = u8"АвтоПодборШирины", .value_codec = ValueCodec::boolean, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[41] = PropertyDescriptor{.id = PropertyId::from_name("WidthWeightFactor"), .control_kind = ControlKind::spreadsheet_document_field, .order = 41, .xml_name = "WidthWeightFactor", .api_name = "WidthWeightFactor", .russian_name = u8"ВесовойКоэффициентШирины", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[42] = PropertyDescriptor{.id = PropertyId::from_name("LeftMargin"), .control_kind = ControlKind::spreadsheet_document_field, .order = 42, .xml_name = "LeftMargin", .api_name = "LeftMargin", .russian_name = u8"ОтступСлева", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[43] = PropertyDescriptor{.id = PropertyId::from_name("TopMargin"), .control_kind = ControlKind::spreadsheet_document_field, .order = 43, .xml_name = "TopMargin", .api_name = "TopMargin", .russian_name = u8"ОтступСверху", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[44] = PropertyDescriptor{.id = PropertyId::from_name("RightMargin"), .control_kind = ControlKind::spreadsheet_document_field, .order = 44, .xml_name = "RightMargin", .api_name = "RightMargin", .russian_name = u8"ОтступСправа", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[45] = PropertyDescriptor{.id = PropertyId::from_name("BottomMargin"), .control_kind = ControlKind::spreadsheet_document_field, .order = 45, .xml_name = "BottomMargin", .api_name = "BottomMargin", .russian_name = u8"ОтступСнизу", .value_codec = ValueCodec::decimal, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5};
        result[46] = PropertyDescriptor{.id = PropertyId::from_name("HighlightMode"), .control_kind = ControlKind::spreadsheet_document_field, .order = 46, .xml_name = "HighlightMode", .api_name = "HighlightMode", .russian_name = u8"РежимПодсветки", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "SpreadsheetDocumentCellHighlightMode", .enumeration_members = SpreadsheetDocumentCellHighlightMode_members};
        result[47] = PropertyDescriptor{.id = PropertyId::from_name("ShowEditMode"), .control_kind = ControlKind::spreadsheet_document_field, .order = 47, .xml_name = "ShowEditMode", .api_name = "ShowEditMode", .russian_name = u8"ТипОтображенияРедактируемойЯчейки", .value_codec = ValueCodec::enumeration, .api_access = ApiAccess::read_write, .version_mask = VersionMask::platform_8_5, .enumeration_type = "SpreadsheetDocumentEditableCellShowType", .enumeration_members = SpreadsheetDocumentEditableCellShowType_members};
        return result;
    }();
    if (role == SpreadsheetFormatRole::area) return descriptors;
    static const auto drawing = [] {
        std::vector<PropertyDescriptor> result;
        result.reserve(descriptors.size() + 2);
        result.push_back(descriptors.front());
        const auto append = [&](std::size_t slot, std::string_view name, std::u8string_view russian, ValueCodec codec) {
            auto property = descriptors[slot];
            property.id = PropertyId::from_name(name);
            property.xml_name = name;
            property.api_name = name;
            property.russian_name = russian;
            property.value_codec = codec;
            result.push_back(property);
        };
        append(1, "Line", u8"Линия", ValueCodec::line);
        for (const auto& border : spreadsheet_drawing_borders)
            append(3, border.name, border.russian_name, ValueCodec::boolean);
        append(4, "Print", u8"ВыводитьНаПечать", ValueCodec::boolean);
        append(5, "LineColor", u8"ЦветЛинии", ValueCodec::color);
        result.insert(result.end(), descriptors.begin() + 6, descriptors.end());
        return result;
    }();
    return drawing;
}

struct Metamodel::Impl {
    std::array<ControlDescriptor, control_kind_count> controls{};
    std::array<std::vector<PropertyDescriptor>, control_kind_count> properties;
    std::array<std::vector<EventDescriptor>, control_kind_count> events;
    std::vector<PropertyDescriptor> control_extension_properties;
    std::vector<PropertyDescriptor> panel_placement_properties;
    std::vector<PropertyDescriptor> form_properties;
    std::vector<PropertyDescriptor> root_panel_properties;
    std::vector<PropertyDescriptor> form_extension_properties;
    std::vector<EventDescriptor> form_events;

    std::unordered_map<std::string_view, const ControlDescriptor*> controls_by_guid;
    std::unordered_map<std::string_view, const ControlDescriptor*> controls_by_public_name;
    std::unordered_map<std::string_view, const ControlDescriptor*> controls_by_api_name;
    std::unordered_map<std::u8string_view, const ControlDescriptor*> controls_by_russian_name;
    std::array<std::unordered_map<std::string_view, const PropertyDescriptor*>, control_kind_count>
        properties_by_name;
    std::array<std::unordered_map<PropertyId, const PropertyDescriptor*, PropertyIdHash>, control_kind_count>
        properties_by_id;
    std::array<std::unordered_map<std::string_view, const EventDescriptor*>, control_kind_count>
        events_by_name;
    std::unordered_map<std::string_view, const PropertyDescriptor*> form_properties_by_name;
    std::unordered_map<PropertyId, const PropertyDescriptor*, PropertyIdHash> form_properties_by_id;
    std::unordered_map<FormExtensionKind, std::vector<PropertyDescriptor>> form_extension_properties_by_kind;
    std::unordered_map<std::string_view, const EventDescriptor*> form_events_by_name;
    MetamodelCoverage coverage;

    Impl() {
        const auto help_names = make_help_control_names();
        std::array<bool, control_kind_count> help_name_seen{};
        for (const auto& help : help_names) {
            const auto index = static_cast<std::size_t>(help.kind);
            if (index >= control_kind_count || help_name_seen[index]) {
                throw std::logic_error("duplicate or invalid ordinary-form help control");
            }
            help_name_seen[index] = true;
            const auto& identity = control_identities[index];
            if (identity.kind != help.kind) {
                throw std::logic_error("ordinary-form control identity order is invalid");
            }
            controls[index] = {
                identity.kind,
                identity.guid,
                identity.storage_tag,
                help.public_name,
                help.api_name,
                help.russian_name,
                identity.version_mask,
                identity.classification,
                identity.child_policy,
                identity.kind == ControlKind::chart || identity.kind == ControlKind::geographical_schema_field ? 4U : 3U,
                control_geometry_generations,
                property_layouts_by_control[index],
            };
            if (identity.kind == ControlKind::panel)
                controls[index].picture_style_generations = panel_picture_style_layouts;
            else if (identity.kind == ControlKind::picture_decoration || identity.kind == ControlKind::label_decoration)
                controls[index].picture_style_generations = control_picture_style_layouts;
            controls[index].data_path_leaf_type_from_metadata =
                identity.kind == ControlKind::label_decoration || identity.kind == ControlKind::choice_field ||
                identity.kind == ControlKind::input_field || identity.kind == ControlKind::progress_bar ||
                identity.kind == ControlKind::radio_button || identity.kind == ControlKind::check_box ||
                identity.kind == ControlKind::track_bar || identity.kind == ControlKind::calendar_field;
        }
        if (!std::ranges::all_of(help_name_seen, [](bool seen) { return seen; })) {
            throw std::logic_error("ordinary-form help catalog does not cover all controls");
        }

        for (auto descriptor : make_control_property_descriptors()) {
            properties[static_cast<std::size_t>(descriptor.control_kind)].push_back(descriptor);
        }
        auto& table_properties = properties[static_cast<std::size_t>(ControlKind::table)];
        table_properties.push_back(PropertyDescriptor{
            PropertyId::from_name("Tree"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::table, 46,
            "Tree", "Tree", u8"Дерево", u8"Булево",
            ValueKind::boolean, ValueCodec::boolean, ApiAccess::read_write,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::boolean, "true"}});
        table_properties.push_back(change_row_order);
        for (const auto& [name, caption, default_value, order] : std::array{
                 std::tuple{detail::table_tree_cell_appearance, u8"Оформление ячейки дерева", DefaultValue{DefaultKind::none, {}}, 47U},
                 std::tuple{detail::table_tree_row_appearance, u8"Оформление строки дерева", DefaultValue{DefaultKind::none, {}}, 48U},
                 std::tuple{detail::table_drag_auto_scroll, u8"Прокрутка при перетаскивании", DefaultValue{DefaultKind::boolean, "true"}, 49U},
                 std::tuple{detail::table_activate_initial_row_in_auto_mode, u8"Начальная активация строки в автоматическом режиме", DefaultValue{DefaultKind::none, {}}, 51U}}) {
            table_properties.push_back(PropertyDescriptor{
                PropertyId::from_name(name), DescriptorOwner::control,
                PropertySurface::control_payload, ControlKind::table, order,
                name, name, caption, u8"Булево", ValueKind::boolean, ValueCodec::boolean,
                ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
                StorageCodec::control_info, default_value, {}, {}, {}, true});
        }
        auto& dendrogram_properties = properties[static_cast<std::size_t>(ControlKind::dendrogram)];
        dendrogram_properties.push_back(PropertyDescriptor{
            PropertyId::from_name("Items"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::dendrogram, 998,
            "Items", "Items", u8"Элементы", u8"ЭлементыДендрограммы",
            ValueKind::collection, ValueCodec::dendrogram_items, ApiAccess::read_write,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::collection_record, {DefaultKind::none, ""}});
        dendrogram_properties.push_back(PropertyDescriptor{
            PropertyId::from_name("Links"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::dendrogram, 999,
            "Links", "Links", u8"Связи", u8"СвязиДендрограммы",
            ValueKind::collection, ValueCodec::dendrogram_links, ApiAccess::read_write,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::collection_record, {DefaultKind::none, ""}});
        dendrogram_properties.push_back(PropertyDescriptor{
            PropertyId::from_name("Orientation"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::dendrogram, 1000,
            "Orientation", "Orientation", u8"Ориентация", u8"ОриентацияДендрограммы",
            ValueKind::enumeration, ValueCodec::enumeration, ApiAccess::read_write,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::value_record, {DefaultKind::enumeration, "DendrogramOrientation.Up"}});
        for (auto descriptor : make_control_event_descriptors()) {
            events[static_cast<std::size_t>(descriptor.control_kind)].push_back(descriptor);
        }
        add_gantt_chart_data_properties(properties);
        auto& panel_properties = properties[static_cast<std::size_t>(ControlKind::panel)];
        PropertyDescriptor auto_link{
            PropertyId::from_name("AutoLink"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::panel,
            std::ranges::max_element(panel_properties, {}, &PropertyDescriptor::order)->order + 1,
            "AutoLink", "AutoLink", u8"АвтоПравила", u8"Булево",
            ValueKind::boolean, ValueCodec::boolean, ApiAccess::unknown,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::boolean, "false"}};
        auto_link.designer_only = true;
        auto_link.authoring_id = 16;
        panel_properties.push_back(auto_link);
        PropertyDescriptor visible_area{
            PropertyId::from_name("UseOnlyVisibleArea"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::panel, auto_link.order + 1,
            "UseOnlyVisibleArea", "UseOnlyVisibleArea", u8"Исп. только видимую область", u8"Булево",
            ValueKind::boolean, ValueCodec::boolean, ApiAccess::unknown,
            VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::boolean, "true"}};
        visible_area.designer_only = true;
        visible_area.authoring_id = 19;
        panel_properties.push_back(visible_area);
        panel_properties.push_back(PropertyDescriptor{
            .id = PropertyId::from_name("TabSize"), .owner = DescriptorOwner::control,
            .surface = PropertySurface::control_payload, .control_kind = ControlKind::panel,
            .order = visible_area.order + 1,
            .xml_name = "TabSize", .api_name = "TabSize",
            .russian_name = u8"Размер закладок", .platform_type = u8"Число",
            .value_kind = ValueKind::number, .value_codec = ValueCodec::integer32,
            .api_access = ApiAccess::unknown, .version_mask = VersionMask::platform_8_5,
            .persistence = PersistenceClass::persisted_editable, .storage_codec = StorageCodec::control_info,
            .default_value = {DefaultKind::integer, "64"}, .designer_only = true});
        control_extension_properties = make_control_extension_property_descriptors();
        panel_placement_properties = make_panel_placement_property_descriptors();
        form_properties = make_form_property_descriptors();
        form_extension_properties = make_form_extension_property_descriptors();
        form_events = make_form_event_descriptors();
        constexpr std::array form_event_storage{
            std::pair{"BeforeOpen", 70000U}, std::pair{"OnOpen", 70001U},
            std::pair{"BeforeClose", 70002U}, std::pair{"OnClose", 70003U},
            std::pair{"ChoiceProcessing", 70004U}, std::pair{"ObjectActivationProcessing", 70005U},
            std::pair{"NewObjectWriteProcessing", 70006U}, std::pair{"NotificationProcessing", 70007U},
            std::pair{"OnReopen", 70008U}, std::pair{"RefreshDisplay", 70009U},
            std::pair{"ExternalEvent", 70010U}, std::pair{"AddInDetachmentOnError", 70011U},
            std::pair{"FillCheckProcessing", 70012U},
        };
        for (const auto& [name, id] : form_event_storage) {
            auto event = std::ranges::find(form_events, std::string_view{name}, &EventDescriptor::api_name);
            if (event == form_events.end()) throw std::logic_error("missing Form event descriptor");
            event->persistence = PersistenceClass::persisted_editable;
            event->storage_codec = StorageCodec::event_record;
            event->storage_tag = "e1692cc2-605b-4535-84dd-28440238746c";
            event->storage_event_id = id;
        }


        apply_proven_storage_overrides(
            properties,
            panel_placement_properties,
            form_properties,
            events);
        auto& chart_properties = properties[static_cast<std::size_t>(ControlKind::chart)];
        // Текст области заголовка хранится в модели диаграммы и выводится внутри TitleArea.
        chart_properties.push_back({
            PropertyId::from_name("Title"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::chart, chart_properties.size(), "Title", "TitleArea.Text",
            u8"ОбластьЗаголовка.Текст", u8"Строка", ValueKind::string, ValueCodec::localized_text,
            ApiAccess::read_write, VersionMask::platform_8_5,
            PersistenceClass::persisted_editable, StorageCodec::control_info,
            {DefaultKind::string, ""}});

        // Help may repeat an inherited extension property on one concrete control.
        // The executable model keeps the shared extension as the single owner.
        for (auto& control_properties : properties) {
            for (const auto& shared : control_extension_properties) {
                const auto duplicate = std::ranges::find(
                    control_properties,
                    shared.api_name,
                    &PropertyDescriptor::api_name);
                if (duplicate == control_properties.end()) {
                    continue;
                }
                if (duplicate->xml_name != shared.xml_name ||
                    duplicate->russian_name != shared.russian_name ||
                    duplicate->platform_type != shared.platform_type ||
                    duplicate->value_kind != shared.value_kind ||
                    duplicate->value_codec != shared.value_codec ||
                    duplicate->api_access != shared.api_access ||
                    duplicate->version_mask != shared.version_mask) {
                    throw std::logic_error(
                        "conflicting inherited ordinary-form control property");
                }
                control_properties.erase(duplicate);
            }
        }

        const auto action_source = std::ranges::find(control_extension_properties,
            std::string_view{"ActionSource"}, &PropertyDescriptor::api_name);
        if (action_source == control_extension_properties.end())
            throw std::logic_error("missing shared ActionSource descriptor");
        auto& button_properties = properties[static_cast<std::size_t>(ControlKind::button)];
        auto button_action_source = *action_source;
        button_action_source.control_kind = ControlKind::button;
        button_action_source.order = std::ranges::max_element(button_properties, {}, &PropertyDescriptor::order)->order + 1;
        button_properties.push_back(std::move(button_action_source));

        for (const auto& layout : detail::window_control_base_paths) {
            const auto name = detail::inherit_client_window_context;
            auto& owner = properties[static_cast<std::size_t>(layout.kind)];
            const auto order = std::ranges::max_element(owner, {}, &PropertyDescriptor::order)->order + 1;
            owner.push_back(PropertyDescriptor{PropertyId::from_name(name), DescriptorOwner::control,
                PropertySurface::control_payload, layout.kind, order, name, name,
                u8"Наследовать настройки окна клиента", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
                ApiAccess::unknown, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
                StorageCodec::control_base, {DefaultKind::boolean, "false"}});
            owner.back().designer_only = true;
        }

        for (std::size_t index = 0; index < control_kind_count; ++index) {
            const auto& control = controls[index];
            for (auto& property : properties[index]) {
                if ((!control.picture_style_generations.empty() && property.api_name == "Picture") ||
                    (control.kind == ControlKind::panel && property.api_name == "PictureSize")) {
                    property.storage_record = StorageRecordFamily::picture_style;
                    property.storage_generations = control.picture_style_generations;
                } else if (property.storage_codec == StorageCodec::control_base) {
                    property.storage_record = StorageRecordFamily::common_control_base;
                    property.storage_generations = common_control_base_generations;
                } else if (property.storage_codec == StorageCodec::position_record && !control.geometry_generations.empty()) {
                    property.storage_record = StorageRecordFamily::geometry;
                    property.storage_generations = control.geometry_generations;
                } else if (property.storage_codec == StorageCodec::control_info && !control.property_generations.empty()) {
                    property.storage_record = StorageRecordFamily::control_properties;
                    property.storage_generations = control.property_generations;
                }
            }
            sort_and_validate_order(properties[index], controls[index].public_name);
            sort_and_validate_order(events[index], controls[index].public_name);
        }
        sort_and_validate_order(control_extension_properties, "Form control extension");
        sort_and_validate_order(panel_placement_properties, "Panel control extension");
        sort_and_validate_order(form_properties, "Form properties");
        constexpr std::array root_panel_names{
            std::string_view{"AutoTabOrder"}, std::string_view{"BorderColor"},
            std::string_view{"TextColor"}, std::string_view{"BackColor"},
            std::string_view{"SeparateByPage"}, std::string_view{"AutoLink"},
            std::string_view{"UseOnlyVisibleArea"}, std::string_view{"Picture"}, std::string_view{"PictureSize"},
            std::string_view{"Font"}, std::string_view{"Border"}, std::string_view{"FieldBackColor"},
            std::string_view{"FieldTextColor"}, std::string_view{"ShowTabs"}, std::string_view{"PanelPictureLocation"},
            std::string_view{"TabSize"}, std::string_view{"Enabled"}, std::string_view{"ToolTip"}};
        for (const auto& descriptor : panel_properties) {
            if (std::ranges::find(root_panel_names, descriptor.api_name) == root_panel_names.end())
                continue;
            root_panel_properties.push_back(descriptor);
            root_panel_properties.back().authoring_id.reset();
            if (descriptor.api_name == "AutoLink")
                root_panel_properties.back().default_value = {DefaultKind::boolean, "true"};
            if (descriptor.api_name == "ShowTabs")
                root_panel_properties.back().default_value = {DefaultKind::none, {}};
        }
        if (root_panel_properties.size() != root_panel_names.size())
            throw std::logic_error("missing Form.Panel property descriptor");
        std::ranges::sort(form_extension_properties, [](const auto& left, const auto& right) {
            return std::tie(left.extension_kind, left.order) < std::tie(right.extension_kind, right.order);
        });
        for (std::size_t index = 1; index < form_extension_properties.size(); ++index) {
            if (form_extension_properties[index - 1].extension_kind == form_extension_properties[index].extension_kind &&
                form_extension_properties[index - 1].order == form_extension_properties[index].order)
                throw std::logic_error("duplicate ordinary-form help order for Form extension");
        }
        sort_and_validate_order(form_events, "Form events");

        for (const auto& descriptor : controls) {
            const auto add_unique = [](auto& index, auto key, const ControlDescriptor* value) {
                if (key.empty() || !index.emplace(key, value).second) {
                    throw std::logic_error("ordinary-form control name/GUID is empty or duplicated");
                }
            };
            add_unique(controls_by_guid, descriptor.guid, &descriptor);
            add_unique(controls_by_public_name, descriptor.public_name, &descriptor);
            add_unique(controls_by_api_name, descriptor.api_name, &descriptor);
            add_unique(controls_by_russian_name, descriptor.russian_name, &descriptor);
        }

        std::set<std::string_view> unique_property_names;
        std::set<std::string_view> unique_event_names;
        std::unordered_map<PropertyId, std::string_view, PropertyIdHash> property_ids;

        const auto index_property = []<typename NameIndex, typename IdIndex>(
                                        NameIndex& name_index,
                                        IdIndex& id_index,
                                        const PropertyDescriptor& descriptor) {
            const auto add_alias = [&](std::string_view name) {
                const auto [position, inserted] = name_index.emplace(name, &descriptor);
                if (!inserted && position->second != &descriptor &&
                    (position->second->id != descriptor.id ||
                     position->second->api_name != descriptor.api_name ||
                     position->second->value_kind != descriptor.value_kind)) {
                    throw std::logic_error("conflicting property name for ordinary-form owner");
                }
            };
            add_alias(descriptor.xml_name);
            add_alias(descriptor.api_name);
            const auto [id_position, id_inserted] = id_index.emplace(descriptor.id, &descriptor);
            if (!id_inserted && id_position->second->api_name != descriptor.api_name) {
                throw std::logic_error("conflicting property ID for ordinary-form owner");
            }
        };

        const auto account_property = [&](const PropertyDescriptor& descriptor) {
            const auto [position, inserted] = property_ids.emplace(descriptor.id, descriptor.api_name);
            if (!inserted && position->second != descriptor.api_name) {
                ++coverage.property_id_collisions;
            }
            if (descriptor.persistence == PersistenceClass::unclassified) {
                ++coverage.unclassified_properties;
            }
            if (descriptor.value_kind == ValueKind::unknown) {
                ++coverage.unknown_value_kinds;
            }
            if (descriptor.value_codec == ValueCodec::unclassified) {
                ++coverage.unclassified_value_codecs;
            }
            if (requires_default(descriptor) &&
                descriptor.default_value.kind == DefaultKind::unknown) {
                ++coverage.unknown_defaults;
            }
            if (requires_storage(descriptor.persistence) &&
                descriptor.storage_codec == StorageCodec::unclassified) {
                ++coverage.missing_storage_codecs;
            }
        };

        const auto index_event = [](auto& index, const EventDescriptor& descriptor) {
            const auto add_alias = [&](std::string_view name) {
                const auto [position, inserted] = index.emplace(name, &descriptor);
                if (!inserted && position->second != &descriptor) {
                    throw std::logic_error("duplicate event name for ordinary-form owner");
                }
            };
            add_alias(descriptor.xml_name);
            add_alias(descriptor.api_name);
        };

        const auto account_event = [&](const EventDescriptor& descriptor) {
            if (descriptor.persistence == PersistenceClass::unclassified) {
                ++coverage.unclassified_events;
            }
            if (requires_storage(descriptor.persistence) &&
                descriptor.storage_codec == StorageCodec::unclassified) {
                ++coverage.missing_storage_codecs;
            }
        };

        coverage.control_count = controls.size();
        for (std::size_t index = 0; index < control_kind_count; ++index) {
            // Поддержка Shell.Explorer.2 не определяет покрытие всего семейства ActiveX.
            const bool excluded = controls[index].kind == ControlKind::active_x_control;
            if (excluded) {
                ++coverage.excluded_control_count;
                coverage.excluded_control_property_occurrences += properties[index].size();
            } else {
                ++coverage.target_control_count;
            }
            coverage.control_property_occurrences += properties[index].size();
            coverage.control_event_occurrences += events[index].size();
            for (const auto& descriptor : properties[index]) {
                index_property(properties_by_name[index], properties_by_id[index], descriptor);
                if (!excluded) account_property(descriptor);
                unique_property_names.insert(descriptor.api_name);
            }
            if (controls[index].kind == ControlKind::choice_field ||
                controls[index].kind == ControlKind::input_field) {
                const auto canonical = properties_by_name[index].find("ChoiceButtonPicture");
                if (canonical == properties_by_name[index].end() ||
                    properties_by_name[index].find("SelButtonPicture") == properties_by_name[index].end()) {
                    throw std::logic_error("missing ChoiceButtonPicture alias descriptors");
                }
                properties_by_name[index].at("SelButtonPicture") = canonical->second;
                properties_by_id[index].at(PropertyId::from_name("SelButtonPicture")) = canonical->second;
            }
            for (const auto& descriptor : events[index]) {
                index_event(events_by_name[index], descriptor);
                if (!excluded) account_event(descriptor);
                unique_event_names.insert(descriptor.api_name);
            }
        }
        coverage.unique_control_property_names = unique_property_names.size();
        coverage.unique_control_event_names = unique_event_names.size();
        coverage.control_extension_property_count = control_extension_properties.size();
        coverage.panel_placement_property_count = panel_placement_properties.size();
        coverage.form_property_count = form_properties.size();
        coverage.form_event_count = form_events.size();
        for (const auto& descriptor : control_extension_properties) {
            account_property(descriptor);
        }
        for (const auto& descriptor : panel_placement_properties) {
            account_property(descriptor);
        }
        for (std::size_t index = 0; index < control_kind_count; ++index) {
            for (const auto& descriptor : control_extension_properties) {
                if (descriptor.control_kind != ControlKind::panel &&
                    descriptor.control_kind != controls[index].kind) {
                    continue;
                }
                index_property(properties_by_name[index], properties_by_id[index], descriptor);
            }
            for (const auto& descriptor : panel_placement_properties) {
                index_property(properties_by_name[index], properties_by_id[index], descriptor);
            }
        }
        for (const auto& descriptor : form_properties) {
            index_property(form_properties_by_name, form_properties_by_id, descriptor);
            account_property(descriptor);
        }
        for (const auto& descriptor : form_extension_properties) {
            if (!descriptor.extension_kind || std::ranges::find(form_extensions, *descriptor.extension_kind,
                    &FormExtensionDescriptor::kind) == form_extensions.end() ||
                (descriptor.value_codec == ValueCodec::enumeration &&
                    (descriptor.enumeration_type.empty() || descriptor.enumeration_members.empty())))
                throw std::logic_error("incomplete form extension property descriptor");
            form_extension_properties_by_kind[*descriptor.extension_kind].push_back(descriptor);
            account_property(descriptor);
        }
        std::set<std::pair<std::optional<FormExtensionKind>, std::uint32_t>> form_event_storage_ids;
        for (const auto& descriptor : form_events) {
            std::set<FormExtensionKind> scopes;
            for (const auto kind : descriptor.extension_kinds) {
                if (std::ranges::find(form_extensions, kind, &FormExtensionDescriptor::kind) ==
                        form_extensions.end() || !scopes.insert(kind).second)
                    throw std::logic_error("form event extension scope is invalid or duplicated");
                if (descriptor.storage_event_id && !form_event_storage_ids.emplace(kind, *descriptor.storage_event_id).second)
                    throw std::logic_error("duplicate form event ID in the same extension table");
            }
            if (descriptor.extension_kinds.empty() && descriptor.storage_event_id &&
                !form_event_storage_ids.emplace(std::nullopt, *descriptor.storage_event_id).second)
                throw std::logic_error("duplicate form event ID in the common table");
            index_event(form_events_by_name, descriptor);
            account_event(descriptor);
        }
        coverage.release_ready = coverage.target_control_count == control_kind_count - 1 &&
                                 coverage.excluded_control_count == 1 &&
                                 coverage.property_id_collisions == 0 &&
                                 coverage.unclassified_properties == 0 &&
                                 coverage.unclassified_events == 0 &&
                                 coverage.unknown_value_kinds == 0 &&
                                 coverage.unclassified_value_codecs == 0 &&
                                 coverage.unknown_defaults == 0 &&
                                 coverage.missing_storage_codecs == 0;
    }
};

bool form_event_uses_table(const EventDescriptor& event,
    std::optional<FormExtensionKind> extension) noexcept {
    if (!extension) return event.extension_kinds.empty();
    return std::ranges::find(event.extension_kinds, *extension) != event.extension_kinds.end();
}

Metamodel::Metamodel() : impl_(std::make_unique<Impl>()) {}

Metamodel::~Metamodel() = default;

const Metamodel& Metamodel::instance() {
    static const Metamodel metamodel;
    return metamodel;
}

std::span<const ControlDescriptor> Metamodel::controls() const noexcept {
    return impl_->controls;
}

std::span<const PropertyDescriptor> Metamodel::form_properties() const noexcept {
    return impl_->form_properties;
}

std::span<const PropertyDescriptor> Metamodel::root_panel_properties() const noexcept {
    return impl_->root_panel_properties;
}

std::span<const PropertyDescriptor> Metamodel::form_extension_properties() const noexcept {
    return impl_->form_extension_properties;
}

std::span<const PropertyDescriptor> Metamodel::form_extension_properties(FormExtensionKind kind) const noexcept {
    const auto found = impl_->form_extension_properties_by_kind.find(kind);
    return found == impl_->form_extension_properties_by_kind.end()
        ? std::span<const PropertyDescriptor>{}
        : std::span<const PropertyDescriptor>{found->second};
}

std::span<const EventDescriptor> Metamodel::form_events() const noexcept {
    return impl_->form_events;
}

std::span<const PropertyDescriptor> Metamodel::control_extension_properties() const noexcept {
    return impl_->control_extension_properties;
}

std::span<const PropertyDescriptor> Metamodel::panel_placement_properties() const noexcept {
    return impl_->panel_placement_properties;
}

std::span<const PropertyDescriptor> Metamodel::properties_for(ControlKind kind) const noexcept {
    const auto index = static_cast<std::size_t>(kind);
    return index < control_kind_count ? std::span<const PropertyDescriptor>(impl_->properties[index])
                                      : std::span<const PropertyDescriptor>{};
}

std::span<const EventDescriptor> Metamodel::events_for(ControlKind kind) const noexcept {
    const auto index = static_cast<std::size_t>(kind);
    return index < control_kind_count ? std::span<const EventDescriptor>(impl_->events[index])
                                      : std::span<const EventDescriptor>{};
}

const ControlDescriptor& Metamodel::control(ControlKind kind) const {
    const auto index = static_cast<std::size_t>(kind);
    if (index >= control_kind_count) {
        throw std::out_of_range("unknown ordinary-form control kind");
    }
    return impl_->controls[index];
}

const ControlDescriptor* Metamodel::control_by_guid(std::string_view guid) const noexcept {
    const auto found = impl_->controls_by_guid.find(guid);
    return found == impl_->controls_by_guid.end() ? nullptr : found->second;
}

const ControlDescriptor* Metamodel::control_by_public_name(std::string_view name) const noexcept {
    const auto found = impl_->controls_by_public_name.find(name);
    return found == impl_->controls_by_public_name.end() ? nullptr : found->second;
}

const ControlDescriptor* Metamodel::control_by_api_name(std::string_view name) const noexcept {
    const auto found = impl_->controls_by_api_name.find(name);
    return found == impl_->controls_by_api_name.end() ? nullptr : found->second;
}

const ControlDescriptor* Metamodel::control_by_russian_name(std::u8string_view name) const noexcept {
    const auto found = impl_->controls_by_russian_name.find(name);
    return found == impl_->controls_by_russian_name.end() ? nullptr : found->second;
}

const PropertyDescriptor* Metamodel::property(
    ControlKind kind,
    std::string_view name) const noexcept {
    const auto index = static_cast<std::size_t>(kind);
    if (index >= control_kind_count) {
        return nullptr;
    }
    const auto found = impl_->properties_by_name[index].find(name);
    return found == impl_->properties_by_name[index].end() ? nullptr : found->second;
}

const PropertyDescriptor* Metamodel::form_property(std::string_view name) const noexcept {
    const auto found = impl_->form_properties_by_name.find(name);
    return found == impl_->form_properties_by_name.end() ? nullptr : found->second;
}

const PropertyDescriptor* Metamodel::property(ControlKind kind, PropertyId id) const noexcept {
    const auto index = static_cast<std::size_t>(kind);
    if (index >= control_kind_count) {
        return nullptr;
    }
    const auto found = impl_->properties_by_id[index].find(id);
    return found == impl_->properties_by_id[index].end() ? nullptr : found->second;
}

const PropertyDescriptor* Metamodel::form_property(PropertyId id) const noexcept {
    const auto found = impl_->form_properties_by_id.find(id);
    return found == impl_->form_properties_by_id.end() ? nullptr : found->second;
}

const PropertyDescriptor* Metamodel::root_panel_property(std::string_view name) const noexcept {
    const auto properties = root_panel_properties();
    const auto found = std::ranges::find(properties, name, &PropertyDescriptor::api_name);
    return found == properties.end() ? nullptr : &*found;
}

const PropertyDescriptor* Metamodel::root_panel_property(PropertyId id) const noexcept {
    const auto properties = root_panel_properties();
    const auto found = std::ranges::find(properties, id, &PropertyDescriptor::id);
    return found == properties.end() ? nullptr : &*found;
}

const PropertyDescriptor* Metamodel::form_extension_property(FormExtensionKind kind, std::string_view name) const noexcept {
    const auto properties = form_extension_properties(kind);
    const auto found = std::ranges::find(properties, name, &PropertyDescriptor::api_name);
    return found == properties.end() ? nullptr : &*found;
}

const PropertyDescriptor* Metamodel::form_extension_property(FormExtensionKind kind, PropertyId id) const noexcept {
    const auto properties = form_extension_properties(kind);
    const auto found = std::ranges::find(properties, id, &PropertyDescriptor::id);
    return found == properties.end() ? nullptr : &*found;
}

const EventDescriptor* Metamodel::event(ControlKind kind, std::string_view name) const noexcept {
    const auto index = static_cast<std::size_t>(kind);
    if (index >= control_kind_count) {
        return nullptr;
    }
    const auto found = impl_->events_by_name[index].find(name);
    return found == impl_->events_by_name[index].end() ? nullptr : found->second;
}

const EventDescriptor* Metamodel::form_event(std::string_view name) const noexcept {
    const auto found = impl_->form_events_by_name.find(name);
    return found == impl_->form_events_by_name.end() ? nullptr : found->second;
}

const MetamodelCoverage& Metamodel::coverage() const noexcept {
    return impl_->coverage;
}

std::span<const PlatformValueTypeDescriptor> platform_value_type_descriptors() noexcept {
    return platform_value_types;
}

std::span<const ControlDescriptor> control_descriptors() noexcept {
    return Metamodel::instance().controls();
}

std::span<const PropertyDescriptor> form_property_descriptors() noexcept {
    return Metamodel::instance().form_properties();
}

std::span<const PropertyDescriptor> form_extension_property_descriptors() noexcept {
    return Metamodel::instance().form_extension_properties();
}

std::span<const EventDescriptor> form_event_descriptors() noexcept {
    return Metamodel::instance().form_events();
}

std::span<const PropertyDescriptor> control_extension_property_descriptors() noexcept {
    return Metamodel::instance().control_extension_properties();
}

std::span<const PropertyDescriptor> panel_placement_property_descriptors() noexcept {
    return Metamodel::instance().panel_placement_properties();
}

std::span<const PropertyDescriptor> property_descriptors(ControlKind kind) noexcept {
    return Metamodel::instance().properties_for(kind);
}

std::span<const EventDescriptor> event_descriptors(ControlKind kind) noexcept {
    return Metamodel::instance().events_for(kind);
}

std::span<const StandardPictureDescriptor> standard_picture_descriptors() noexcept {
    return standard_picture_catalog;
}

const StandardPictureDescriptor* find_standard_picture(std::string_view runtime_name) noexcept {
    const auto found = std::ranges::find(standard_picture_catalog, runtime_name,
        &StandardPictureDescriptor::runtime_name);
    return found == standard_picture_catalog.end() ? nullptr : &*found;
}

const StandardPictureDescriptor* find_standard_picture_by_guid(std::string_view guid) noexcept {
    if (guid.empty()) return nullptr;
    const auto found = std::ranges::find(standard_picture_catalog, guid,
        &StandardPictureDescriptor::guid);
    return found == standard_picture_catalog.end() ? nullptr : &*found;
}

const StandardPictureDescriptor* find_standard_picture_by_storage_id(std::int32_t storage_id) noexcept {
    if (storage_id >= 0) return nullptr;
    const auto found = std::ranges::find(standard_picture_catalog, storage_id,
        &StandardPictureDescriptor::storage_id);
    return found == standard_picture_catalog.end() ? nullptr : &*found;
}

PropertyValue SpreadsheetPivotProperty::model_value(std::int64_t value) const {
    if (value_codec == ValueCodec::boolean) return value != 0;
    if (value_codec == ValueCodec::enumeration)
        return EnumerationValue{std::string(enumeration_type), std::string(members[static_cast<std::size_t>(value)])};
    return value;
}

std::optional<std::int64_t> SpreadsheetPivotProperty::storage_value(const PropertyValue& value) const {
    if (value_codec == ValueCodec::boolean) {
        if (const auto* flag = std::get_if<bool>(&value)) return *flag;
    } else if (value_codec == ValueCodec::integer || value_codec == ValueCodec::integer32) {
        if (const auto* number = std::get_if<std::int64_t>(&value);
            number && (value_codec != ValueCodec::integer32 || (*number >= INT32_MIN && *number <= INT32_MAX))) return *number;
    } else if (const auto* enumeration = std::get_if<EnumerationValue>(&value);
        enumeration && enumeration->type_name == enumeration_type) {
        const auto member = std::ranges::find(members, enumeration->member);
        if (member != members.end()) return member - members.begin();
    }
    return std::nullopt;
}

const ControlDescriptor& descriptor_for(ControlKind kind) {
    return Metamodel::instance().control(kind);
}

const ControlDescriptor* find_by_guid(std::string_view guid) noexcept {
    return Metamodel::instance().control_by_guid(guid);
}

const ControlDescriptor* find_by_public_name(std::string_view name) noexcept {
    return Metamodel::instance().control_by_public_name(name);
}

const ControlDescriptor* find_by_api_name(std::string_view name) noexcept {
    return Metamodel::instance().control_by_api_name(name);
}

const ControlDescriptor* find_by_russian_name(std::u8string_view name) noexcept {
    return Metamodel::instance().control_by_russian_name(name);
}

std::span<const ChartPlotFormatDescriptor> chart_plot_format_descriptors() noexcept {
    static constexpr std::array<std::string_view, 3> alignment{"Left", "Center", "Right"};
    static constexpr std::array<std::string_view, 2> radar{"Circle", "Polygon"};
    static constexpr std::array descriptors{
        ChartPlotFormatDescriptor{PropertyId::from_name("DataTableFormat"), "DataTableFormat", u8"ФорматВТаблицеДанных", ValueCodec::localized_text, &ChartArea::data_table_format, nullptr, {}, {}, 0, 61},
        ChartPlotFormatDescriptor{PropertyId::from_name("AlignDataTable"), "AlignDataTable", u8"ВыравниваниеВТаблицеДанных", ValueCodec::enumeration, nullptr, &ChartArea::align_data_table, "HorizontalAlign", alignment, 2, 60},
        ChartPlotFormatDescriptor{PropertyId::from_name("RadarChartScaleType"), "RadarChartScaleType", u8"ТипШкалыРадарнойДиаграммы", ValueCodec::enumeration, nullptr, &ChartArea::radar_chart_scale_type, "RadarChartScaleType", radar, 0, 67},
    };
    return descriptors;
}

const ChartPlotFormatDescriptor* find_chart_plot_format(PropertyId id) noexcept {
    const auto descriptors = chart_plot_format_descriptors();
    const auto found = std::ranges::find(descriptors, id, &ChartPlotFormatDescriptor::id);
    return found == descriptors.end() ? nullptr : &*found;
}

std::span<const LineFamilyDescriptor> line_family_descriptors() noexcept {
    static constexpr std::string_view chart[] = {"None", "Solid", "Dotted", "Dashed", "DashDotted", "DashDottedDotted"};
    static constexpr std::string_view drawing[] = {"None", "Solid", "Dashed", "Dotted", "DashDotted", "DashDottedDotted"};
    static constexpr std::string_view cell[] = {"None", "Solid", "Dotted", "Double", "ThinDashed", "ThickDashed", "LargeDashed"};
    static constexpr LineFamilyDescriptor families[] = {
        {"ChartLineType", "e5cabe59-d992-4d31-8086-3116931aff81", chart},
        {"SpreadsheetDocumentDrawingLineType", "b7438842-27cc-42a3-846f-2250cd9c1bc3", drawing},
        {"SpreadsheetDocumentCellLineType", "f527dc88-1d39-40b3-bcbb-d98b690ead68", cell},
        {"GeographicalSchemaLineType", "e7bbf659-5435-44b8-b759-461ee479e513", chart},
        {"ConnectorLineType", "e45c0cd8-a878-4bcb-8e1a-af934481e1cc", drawing},
    };
    return families;
}

std::span<const ChartAreaStyleDescriptor> chart_area_style_descriptors() noexcept {
    static constexpr std::array descriptors{
        ChartAreaStyleDescriptor{PropertyId::from_name("Border"), "Border", u8"Рамка", ChartAreaKind::title, &ChartArea::border, nullptr, 14},
        ChartAreaStyleDescriptor{PropertyId::from_name("Font"), "Font", u8"Шрифт", ChartAreaKind::title, nullptr, &ChartArea::font, 31},
        ChartAreaStyleDescriptor{PropertyId::from_name("Border"), "Border", u8"Рамка", ChartAreaKind::legend, &ChartArea::border, nullptr, 16},
        ChartAreaStyleDescriptor{PropertyId::from_name("Font"), "Font", u8"Шрифт", ChartAreaKind::legend, nullptr, &ChartArea::font, 32},
        ChartAreaStyleDescriptor{PropertyId::from_name("Border"), "Border", u8"Рамка", ChartAreaKind::plot, &ChartArea::border, nullptr, 18},
        ChartAreaStyleDescriptor{PropertyId::from_name("Font"), "Font", u8"Шрифт", ChartAreaKind::plot, nullptr, &ChartArea::font, 33},
        ChartAreaStyleDescriptor{PropertyId::from_name("ScaleLines"), "ScaleLines", u8"ЛинииШкал", ChartAreaKind::plot, nullptr, nullptr, 41, &ChartArea::scale_lines},
    };
    return descriptors;
}

const ChartAreaStyleDescriptor* find_chart_area_style(ChartAreaKind kind, PropertyId id) noexcept {
    const auto descriptors = chart_area_style_descriptors();
    const auto found = std::ranges::find_if(descriptors, [&](const auto& descriptor) {
        return descriptor.kind == kind && descriptor.id == id;
    });
    return found == descriptors.end() ? nullptr : &*found;
}

std::span<const ChartAreaColorDescriptor> chart_area_color_descriptors() noexcept {
    static constexpr std::array descriptors{
        ChartAreaColorDescriptor{PropertyId::from_name("BackColor"), "BackColor", u8"ЦветФона", ChartAreaKind::title, &ChartArea::back_color, 23, 6, ChartAreaColorDefault::form_back},
        ChartAreaColorDescriptor{PropertyId::from_name("BorderColor"), "BorderColor", u8"ЦветРамки", ChartAreaKind::title, &ChartArea::border_color, 15, 0, ChartAreaColorDefault::border},
        ChartAreaColorDescriptor{PropertyId::from_name("TextColor"), "TextColor", u8"ЦветТекста", ChartAreaKind::title, &ChartArea::text_color, 28, 4, ChartAreaColorDefault::form_text},
        ChartAreaColorDescriptor{PropertyId::from_name("BackColor"), "BackColor", u8"ЦветФона", ChartAreaKind::legend, &ChartArea::back_color, 25, 5, ChartAreaColorDefault::form_back},
        ChartAreaColorDescriptor{PropertyId::from_name("BorderColor"), "BorderColor", u8"ЦветРамки", ChartAreaKind::legend, &ChartArea::border_color, 17, 0, ChartAreaColorDefault::border},
        ChartAreaColorDescriptor{PropertyId::from_name("TextColor"), "TextColor", u8"ЦветТекста", ChartAreaKind::legend, &ChartArea::text_color, 29, 3, ChartAreaColorDefault::form_text},
        ChartAreaColorDescriptor{PropertyId::from_name("SurfaceColor"), "SurfaceColor", u8"ЦветПоверхности", ChartAreaKind::plot, &ChartArea::surface_color, 66, 0, ChartAreaColorDefault::surface},
        ChartAreaColorDescriptor{PropertyId::from_name("BorderColor"), "BorderColor", u8"ЦветРамки", ChartAreaKind::plot, &ChartArea::border_color, 19, 0, ChartAreaColorDefault::border},
        ChartAreaColorDescriptor{PropertyId::from_name("TextColor"), "TextColor", u8"ЦветТекста", ChartAreaKind::plot, &ChartArea::text_color, 30, 2, ChartAreaColorDefault::form_text},
        ChartAreaColorDescriptor{PropertyId::from_name("BackColor"), "BackColor", u8"ЦветФона", ChartAreaKind::plot, &ChartArea::back_color, 27, 7, ChartAreaColorDefault::white},
        ChartAreaColorDescriptor{PropertyId::from_name("ScaleColor"), "ScaleColor", u8"ЦветШкал", ChartAreaKind::plot, &ChartArea::scale_color, 42, 0, ChartAreaColorDefault::automatic},
    };
    return descriptors;
}

const ChartAreaColorDescriptor* find_chart_area_color(ChartAreaKind kind, PropertyId id) noexcept {
    const auto descriptors = chart_area_color_descriptors();
    const auto found = std::ranges::find_if(descriptors, [&](const auto& descriptor) {
        return descriptor.kind == kind && descriptor.id == id;
    });
    return found == descriptors.end() ? nullptr : &*found;
}

ColorValue chart_area_color_default(ChartAreaColorDefault kind) {
    ColorValue value;
    switch (kind) {
        case ChartAreaColorDefault::automatic: break;
        case ChartAreaColorDefault::white: value.kind = ColorKind::absolute; value.red = value.green = value.blue = 255; break;
        case ChartAreaColorDefault::surface: value.kind = ColorKind::absolute; value.red = 169; break;
        case ChartAreaColorDefault::form_back: value.kind = ColorKind::style_reference; value.style = QualifiedName{"StyleColors.FormBackColor"}; break;
        case ChartAreaColorDefault::form_text: value.kind = ColorKind::style_reference; value.style = QualifiedName{"StyleColors.FormTextColor"}; break;
        case ChartAreaColorDefault::border: value.kind = ColorKind::style_reference; value.style = QualifiedName{"StyleColors.BorderColor"}; break;
    }
    return value;
}

std::span<const ChartAreaBooleanDescriptor> chart_area_boolean_descriptors() noexcept {
    static constexpr std::array descriptors{
        ChartAreaBooleanDescriptor{PropertyId::from_name("Transparent"), "Transparent", u8"ПрозрачныйФон", ChartAreaKind::title, &ChartArea::transparent, 22, true},
        ChartAreaBooleanDescriptor{PropertyId::from_name("Transparent"), "Transparent", u8"ПрозрачныйФон", ChartAreaKind::legend, &ChartArea::transparent, 24, true},
        ChartAreaBooleanDescriptor{PropertyId::from_name("Scrolling"), "Scrolling", u8"Прокрутка", ChartAreaKind::legend, &ChartArea::scrolling, 65, false},
        ChartAreaBooleanDescriptor{PropertyId::from_name("Transparent"), "Transparent", u8"ПрозрачныйФон", ChartAreaKind::plot, &ChartArea::transparent, 26, false},
        ChartAreaBooleanDescriptor{PropertyId::from_name("ShowDataTable"), "ShowDataTable", u8"ОтображатьТаблицуДанных", ChartAreaKind::plot, &ChartArea::show_data_table, 57, false},
        ChartAreaBooleanDescriptor{PropertyId::from_name("ShowScales"), "ShowScales", u8"ОтображатьШкалы", ChartAreaKind::plot, &ChartArea::show_scales, 34, true},
        ChartAreaBooleanDescriptor{PropertyId::from_name("VerticalLinesDataTable"), "VerticalLinesDataTable", u8"ВертикальныеЛинииВТаблицеДанных", ChartAreaKind::plot, &ChartArea::vertical_lines_data_table, 58, true},
        ChartAreaBooleanDescriptor{PropertyId::from_name("HorizontalLinesInDataTable"), "HorizontalLinesInDataTable", u8"ГоризонтальныеЛинииВТаблицеДанных", ChartAreaKind::plot, &ChartArea::horizontal_lines_in_data_table, 59, true},
        ChartAreaBooleanDescriptor{PropertyId::from_name("KeysInDataTable"), "KeysInDataTable", u8"КлючиВТаблицеДанных", ChartAreaKind::plot, &ChartArea::keys_in_data_table, 62, true},
        ChartAreaBooleanDescriptor{PropertyId::from_name("Initialized"), "Initialized", u8"Инициализирована", ChartAreaKind::plot, &ChartArea::initialized, 7, true, true},
        ChartAreaBooleanDescriptor{PropertyId::from_name("Initialized"), "Initialized", u8"Инициализирована", ChartAreaKind::legend, &ChartArea::initialized, 8, true, true},
        ChartAreaBooleanDescriptor{PropertyId::from_name("Initialized"), "Initialized", u8"Инициализирована", ChartAreaKind::title, &ChartArea::initialized, 9, true, true},
    };
    return descriptors;
}

const ChartAreaBooleanDescriptor* find_chart_area_boolean(ChartAreaKind kind, PropertyId id) noexcept {
    const auto descriptors = chart_area_boolean_descriptors();
    const auto found = std::ranges::find_if(descriptors, [&](const auto& descriptor) {
        return descriptor.kind == kind && descriptor.id == id;
    });
    return found == descriptors.end() ? nullptr : &*found;
}

std::span<const ChartSeriesPropertyDescriptor> chart_series_property_descriptors() noexcept {
    static constexpr std::array<std::string_view, 3> visibility{"Auto","Show","DontShow"};
    static constexpr std::array<std::string_view, 6> graph{"Auto","Line","Step","Area","Column","Column3D"};
    static constexpr std::array<std::string_view, 3> axis{"Auto","Main","Additional"};
    static constexpr std::array<std::string_view, 4> stack{"Auto","Unstacked","Stacked","StackedNormalized"};
    static constexpr std::array<std::string_view, 3> edit{"Auto","Use","DontUse"};
    static constexpr std::array<std::string_view, 6> marker{"None","Rect","Circle","Rhomb","Auto","Alternation"};
    static const std::array descriptors{
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Color"), "Color", u8"Цвет", ValueCodec::color, u8"Цвет", ChartSeriesStorage::style, 0, ChartSeriesFixed::color, {}, {}, PropertyValue{ColorValue{}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ShowGraphicalDataRepresentationInChartLegend"), "ShowGraphicalDataRepresentationInChartLegend", u8"ОтображатьГрафическоеПредставлениеДанныхВЛегендеДиаграммы", ValueCodec::enumeration, u8"ОтображениеВЛегендеДиаграммы", ChartSeriesStorage::companion, 0, ChartSeriesFixed::none, "ShowInChartLegend", visibility, PropertyValue{EnumerationValue{"ShowInChartLegend", "Auto"}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Trendlines"), "Trendlines", u8"ЛинииТренда", ValueCodec::chart_trendlines, u8"ЛинииТрендаДиаграммы", ChartSeriesStorage::computed, 0, ChartSeriesFixed::none, {}, {}, PropertyValue{UndefinedValue{}}, true},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ShowGraphicalDataRepresentationInChart"), "ShowGraphicalDataRepresentationInChart", u8"ОтображатьГрафическоеПредставлениеДанныхВДиаграмме", ValueCodec::enumeration, u8"ОтображениеВДиаграмме", ChartSeriesStorage::companion, 1, ChartSeriesFixed::none, "ShowInChart", visibility, PropertyValue{EnumerationValue{"ShowInChart", "Auto"}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Details"), "Details", u8"Расшифровка", ValueCodec::typed_value, u8"Произвольный", ChartSeriesStorage::row, 8, ChartSeriesFixed::none, {}, {}, PropertyValue{UndefinedValue{}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("LabelPercentFormat"), "LabelPercentFormat", u8"ФорматПроцентовВПодписях", ValueCodec::localized_text, u8"Строка", ChartSeriesStorage::style, 7, ChartSeriesFixed::none, {}, {}, PropertyValue{std::string{}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Text"), "Text", u8"Текст", ValueCodec::localized_text, u8"Строка", ChartSeriesStorage::row, 3, ChartSeriesFixed::text, {}, {}, PropertyValue{std::string{}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("LabelValueFormat"), "LabelValueFormat", u8"ФорматЗначенийВПодписях", ValueCodec::localized_text, u8"Строка", ChartSeriesStorage::style, 6, ChartSeriesFixed::none, {}, {}, PropertyValue{std::string{}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Line"), "Line", u8"Линия", ValueCodec::line, u8"Линия", ChartSeriesStorage::row, 1, ChartSeriesFixed::none, {}, {}, PropertyValue{LineValue{{"ChartLineType", "Solid"}, 2, false}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("DataTableFormat"), "DataTableFormat", u8"ФорматВТаблицеДанных", ValueCodec::localized_text, u8"Строка", ChartSeriesStorage::style, 8, ChartSeriesFixed::none, {}, {}, PropertyValue{std::string{}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Marker"), "Marker", u8"Маркер", ValueCodec::enumeration, u8"ТипМаркераДиаграммы", ChartSeriesStorage::style, 1, ChartSeriesFixed::marker, "ChartMarkerType", marker, PropertyValue{EnumerationValue{"ChartMarkerType", "Auto"}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("SummarySeries"), "SummarySeries", u8"СводнаяСерия", ValueCodec::boolean, u8"Булево", ChartSeriesStorage::computed, 0, ChartSeriesFixed::none, {}, {}, PropertyValue{false}, true},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("GraphicalRepresentationType"), "GraphicalRepresentationType", u8"ТипГрафическогоПредставления", ValueCodec::enumeration, u8"ТипГрафическогоПредставленияСерииДиаграммы", ChartSeriesStorage::style, 3, ChartSeriesFixed::none, "ChartSeriesGraphicalRepresentationType", graph, PropertyValue{EnumerationValue{"ChartSeriesGraphicalRepresentationType", "Auto"}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("UsedValueAxis"), "UsedValueAxis", u8"ИспользуемаяОсьЗначений", ValueCodec::enumeration, u8"ИспользуемаяОсьЗначенийДиаграммы", ChartSeriesStorage::style, 4, ChartSeriesFixed::none, "UsedChartValuesAxis", axis, PropertyValue{EnumerationValue{"UsedChartValuesAxis", "Auto"}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("StackType"), "StackType", u8"ТипНакопления", ValueCodec::enumeration, u8"ТипНакопленияСерииДиаграммы", ChartSeriesStorage::style, 2, ChartSeriesFixed::none, "ChartSeriesStackType", stack, PropertyValue{EnumerationValue{"ChartSeriesStackType", "Auto"}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Separate"), "Separate", u8"Раздвигать", ValueCodec::boolean, u8"Булево", ChartSeriesStorage::row, 5, ChartSeriesFixed::none, {}, {}, PropertyValue{false}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Indicator"), "Indicator", u8"Индикатор", ValueCodec::boolean, u8"Булево", ChartSeriesStorage::computed, 0, ChartSeriesFixed::none, {}, {}, PropertyValue{false}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ValuesEditMode"), "ValuesEditMode", u8"РежимРедактированияЗначений", ValueCodec::enumeration, u8"РежимРедактированияЗначенийДиаграммы", ChartSeriesStorage::style, 9, ChartSeriesFixed::none, "ChartValuesEditMode", edit, PropertyValue{EnumerationValue{"ChartValuesEditMode", "Auto"}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("StackGroup"), "StackGroup", u8"ГруппаНакопления", ValueCodec::string, u8"Строка", ChartSeriesStorage::style, 5, ChartSeriesFixed::none, {}, {}, PropertyValue{std::string{}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Value"), "Value", u8"Значение", ValueCodec::typed_value, u8"Произвольный", ChartSeriesStorage::row, 9, ChartSeriesFixed::value, {}, {}, PropertyValue{UndefinedValue{}}, false},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ColorPriority"), "ColorPriority", u8"ПриоритетЦвета", ValueCodec::boolean, u8"Булево", ChartSeriesStorage::row, 10, ChartSeriesFixed::none, {}, {}, PropertyValue{false}, false, true},
    };
    return descriptors;
}
std::span<const ChartSeriesPropertyDescriptor> chart_trendline_property_descriptors() noexcept {
    static constexpr std::array<std::string_view, 5> approximation{"Linear", "Exponential", "Logarithmic", "Power", "Polynomial"};
    static constexpr std::array<std::string_view, 6> markers{"None", "Rect", "Circle", "Rhomb", "Auto", "Alternation"};
    static constexpr std::array<std::string_view, 5> stock{"Open", "High", "Low", "Close", "OpenCloseAverage"};
    static constexpr std::array<std::string_view, 3> factors{"PointNumber", "PointValue", "Auto"};
    static const std::array descriptors{
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ApproximationType"), "ApproximationType", u8"ТипАппроксимации", ValueCodec::enumeration, u8"ТипАппроксимацииЛинииТрендаДиаграммы", ChartSeriesStorage::row, 1, ChartSeriesFixed::none, "ChartTrendlineApproximationType", approximation, PropertyValue{EnumerationValue{"ChartTrendlineApproximationType", "Linear"}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ApproximationDegree"), "ApproximationDegree", u8"ПорядокАппроксимации", ValueCodec::integer32, u8"Число", ChartSeriesStorage::row, 2, ChartSeriesFixed::none, {}, {}, PropertyValue{std::int64_t{3}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Line"), "Line", u8"Линия", ValueCodec::line, u8"Линия", ChartSeriesStorage::row, 3, ChartSeriesFixed::none, {}, {}, PropertyValue{LineValue{}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Factor"), "Factor", u8"Фактор", ValueCodec::enumeration, u8"ФакторЛинииТрендаДиаграммы", ChartSeriesStorage::row, 4, ChartSeriesFixed::none, "ChartTrendlineFactor", factors, PropertyValue{EnumerationValue{"ChartTrendlineFactor", "Auto"}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Color"), "Color", u8"Цвет", ValueCodec::color, u8"Цвет", ChartSeriesStorage::row, 5, ChartSeriesFixed::none, {}, {}, PropertyValue{ColorValue{}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Text"), "Text", u8"Текст", ValueCodec::localized_text, u8"Строка", ChartSeriesStorage::row, 6, ChartSeriesFixed::none, {}, {}, PropertyValue{std::string{}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ShowInLegend"), "ShowInLegend", u8"ОтображатьВЛегенде", ValueCodec::boolean, u8"Булево", ChartSeriesStorage::row, 7, ChartSeriesFixed::none, {}, {}, PropertyValue{false}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ShowEquation"), "ShowEquation", u8"ОтображатьУравнение", ValueCodec::boolean, u8"Булево", ChartSeriesStorage::row, 8, ChartSeriesFixed::none, {}, {}, PropertyValue{false}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("ShowDeterminationFactor"), "ShowDeterminationFactor", u8"ОтображатьКоэффициентДетерминации", ValueCodec::boolean, u8"Булево", ChartSeriesStorage::row, 9, ChartSeriesFixed::none, {}, {}, PropertyValue{false}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Marker"), "Marker", u8"Маркер", ValueCodec::enumeration, u8"ТипМаркераДиаграммы", ChartSeriesStorage::row, 10, ChartSeriesFixed::none, "ChartMarkerType", markers, PropertyValue{EnumerationValue{"ChartMarkerType", "Auto"}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("Details"), "Details", u8"Расшифровка", ValueCodec::typed_value, u8"Произвольный", ChartSeriesStorage::row, 11, ChartSeriesFixed::none, {}, {}, PropertyValue{UndefinedValue{}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("StockChartUsedPointValue"), "StockChartUsedPointValue", u8"ИспользуемоеЗначениеТочкиБиржевойДиаграммы", ValueCodec::enumeration, u8"ИспользуемоеЗначениеТочкиБиржевойДиаграммы", ChartSeriesStorage::row, 12, ChartSeriesFixed::none, "StockChartUsedPointValue", stock, PropertyValue{EnumerationValue{"StockChartUsedPointValue", "OpenCloseAverage"}}},
        ChartSeriesPropertyDescriptor{PropertyId::from_name("EquationArea"), "EquationArea", u8"ОбластьУравнения", ValueCodec::chart_equation_area, u8"ОбластьПодписиДиаграммы", ChartSeriesStorage::row, 13, ChartSeriesFixed::none, {}, {}, PropertyValue{UndefinedValue{}}},
    };
    return descriptors;
}

std::optional<PropertyValue> chart_series_property_value(ConstChartSeriesObject object, const ChartSeriesPropertyDescriptor& field) {
    return std::visit([&](auto* item) -> std::optional<PropertyValue> {
        switch (field.fixed) {
            case ChartSeriesFixed::text:
                return item->text;
            case ChartSeriesFixed::value: return item->value;
            case ChartSeriesFixed::color: return PropertyValue{item->color};
            case ChartSeriesFixed::marker: return PropertyValue{item->marker};
            case ChartSeriesFixed::none:
                if (const auto* entry = item->properties.find(field.id)) return entry->value;
                return std::nullopt;
        }
        return std::nullopt;
    }, object);
}
void set_chart_series_property_value(ChartSeriesObject object, const ChartSeriesPropertyDescriptor& field, PropertyValue value) {
    std::visit([&](auto* item) {
        switch (field.fixed) {
            case ChartSeriesFixed::text: item->text = std::move(value); break;
            case ChartSeriesFixed::value: item->value = std::move(value); break;
            case ChartSeriesFixed::color: item->color = std::get<ColorValue>(std::move(value)); break;
            case ChartSeriesFixed::marker: item->marker = std::get<EnumerationValue>(std::move(value)); break;
            case ChartSeriesFixed::none: item->properties.set_explicit(field.id, std::move(value)); break;
        }
    }, object);
}
void reset_chart_series_property_value(ChartSeriesObject object, const ChartSeriesPropertyDescriptor& field) {
    std::visit([&](auto* item) {
        if (field.fixed == ChartSeriesFixed::none) item->properties.unset(field.id);
        else if constexpr (std::is_same_v<std::remove_cvref_t<decltype(*item)>, ChartSummarySeries>) {
            if (field.fixed == ChartSeriesFixed::text) item->text.reset();
            else set_chart_series_property_value(ChartSeriesObject{item}, field, field.default_value);
        } else set_chart_series_property_value(ChartSeriesObject{item}, field, field.default_value);
    }, object);
}

std::span<const ChartScaleOwnerDescriptor> chart_scale_owner_descriptors() noexcept {
    static const std::array descriptors{
        ChartScaleOwnerDescriptor{PropertyId::from_name("PointsScale"), "PointsScale", u8"ШкалаТочек", ChartScaleKind::points, &ChartArea::points_scale, false, 13},
        ChartScaleOwnerDescriptor{PropertyId::from_name("ValuesScale"), "ValuesScale", u8"ШкалаЗначений", ChartScaleKind::values, &ChartArea::values_scale, false, 14},
        ChartScaleOwnerDescriptor{PropertyId::from_name("AdditionalValuesScale"), "AdditionalValuesScale", u8"ДополнительнаяШкалаЗначений", ChartScaleKind::additional_values, &ChartArea::additional_values_scale, true, 2},
        ChartScaleOwnerDescriptor{PropertyId::from_name("SeriesScale"), "SeriesScale", u8"ШкалаСерий", ChartScaleKind::series, &ChartArea::series_scale, false, 15},
    };
    return descriptors;
}
std::span<const ChartScalePropertyDescriptor> chart_scale_property_descriptors() noexcept {
    static constexpr std::array<std::string_view, 3> scale_location{"Auto","BaseValue","Edge"};
    static constexpr std::array<std::string_view, 5> scale_mark_location{"Auto","Outside","Inside","Center","None"};
    static constexpr std::array<std::string_view, 3> show_title{"Auto","DontShow","Show"};
    static constexpr std::array<std::string_view, 3> title_text_mode{"Auto","UseText","AutoText"};
    static constexpr std::array<std::string_view, 4> scale_label_location{"Auto","None","Inside","Outside"};
    static constexpr std::array<std::string_view, 4> label_orientation{"Horizontal","Vertical","Auto","CustomAngle"};
    static constexpr std::array<std::string_view, 3> grid_lines_show_mode{"Show","DontShow","Auto"};
    static constexpr std::array<std::string_view, 3> title_placement{"WithAxis","PlotArea","SpecialArea"};
    static constexpr std::array<std::string_view, 3> show_in_chart{"Auto","Show","DontShow"};
    static const std::array descriptors{
        ChartScalePropertyDescriptor{PropertyId::from_name("ScaleStep"), "ScaleStep", u8"ШагШкалы", ValueCodec::decimal, &ChartScale::scale_step, 16, {}, {}, 0, u8"Число", ChartScaleNumericPolicy::nonnegative_decimal},
        ChartScalePropertyDescriptor{PropertyId::from_name("LabelAngle"), "LabelAngle", u8"УголНаклонаПодписей", ValueCodec::decimal, nullptr, 17, {}, {}, 0, u8"Число", ChartScaleNumericPolicy::signed_decimal},
        ChartScalePropertyDescriptor{PropertyId::from_name("MaxLabelRows"), "MaxLabelRows", u8"МаксимальноеКоличествоРядовПодписей", ValueCodec::integer32, nullptr, 19, {}, {}, 0, u8"Число", ChartScaleNumericPolicy::rounded_wrapped_int32},
        ChartScalePropertyDescriptor{PropertyId::from_name("TitleText"), "TitleText", u8"ТекстЗаголовка", ValueCodec::localized_text, &ChartScale::title_text, 4, {}, {}, 0, u8"Строка"},
        ChartScalePropertyDescriptor{PropertyId::from_name("LabelFormat"), "LabelFormat", u8"ФорматПодписей", ValueCodec::localized_text, &ChartScale::label_format, 13, {}, {}, 0, u8"Строка"},
        ChartScalePropertyDescriptor{PropertyId::from_name("ScaleLocation"), "ScaleLocation", u8"ПоложениеШкалы", ValueCodec::enumeration, nullptr, 18, "ChartScaleLocation", scale_location, 0, u8"ПоложениеШкалыДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("ScaleMarkLocation"), "ScaleMarkLocation", u8"ПоложениеОтметокШкалы", ValueCodec::enumeration, nullptr, 20, "ChartScaleMarkLocation", scale_mark_location, 0, u8"ПоложениеОтметокШкалыДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("ShowTitle"), "ShowTitle", u8"ОтображениеЗаголовка", ValueCodec::enumeration, nullptr, 1, "ShowChartScaleTitle", show_title, 0, u8"ОтображениеЗаголовкаШкалыДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("TitleTextMode"), "TitleTextMode", u8"СпособЗаполненияТекстаЗаголовка", ValueCodec::enumeration, nullptr, 2, "ChartScaleTitleTextSource", title_text_mode, 0, u8"СпособЗаполненияТекстаЗаголовкаШкалыДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("ScaleLabelLocation"), "ScaleLabelLocation", u8"ПоложениеПодписейШкалы", ValueCodec::enumeration, nullptr, 7, "ChartScaleLabelLocation", scale_label_location, 0, u8"ПоложениеПодписейШкалыДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("LabelOrientation"), "LabelOrientation", u8"ОриентацияПодписей", ValueCodec::enumeration, nullptr, 12, "ChartLabelsOrientation", label_orientation, 2, u8"ОриентацияПодписейДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("GridLinesShowMode"), "GridLinesShowMode", u8"ОтображениеЛинийСетки", ValueCodec::enumeration, nullptr, 6, "ChartGridLinesShowMode", grid_lines_show_mode, 2, u8"ОтображениеЛинийСеткиДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("TitlePlacement"), "TitlePlacement", u8"РасположениеЗаголовка", ValueCodec::enumeration, nullptr, 3, "ChartScaleTitlePlacement", title_placement, 2, u8"РасположениеЗаголовкаШкалыДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("ShowInChart"), "ShowInChart", u8"Отображение", ValueCodec::enumeration, nullptr, 21, "ShowInChart", show_in_chart, 0, u8"ОтображениеВДиаграмме"},
        ChartScalePropertyDescriptor{PropertyId::from_name("GridLine"), "GridLine", u8"ЛинияСетки", ValueCodec::line, nullptr, 8, {}, {}, 0, u8"Линия, Неопределено"},
        ChartScalePropertyDescriptor{PropertyId::from_name("ScaleLine"), "ScaleLine", u8"ЛинияШкалы", ValueCodec::line, nullptr, 14, {}, {}, 0, u8"Линия, Неопределено"},
        ChartScalePropertyDescriptor{PropertyId::from_name("GridLineColor"), "GridLineColor", u8"ЦветЛинииСетки", ValueCodec::color, nullptr, 9, {}, {}, 0, u8"Цвет"},
        ChartScalePropertyDescriptor{PropertyId::from_name("ScaleLineColor"), "ScaleLineColor", u8"ЦветЛинииШкалы", ValueCodec::color, nullptr, 15, {}, {}, 0, u8"Цвет"},
        ChartScalePropertyDescriptor{PropertyId::from_name("LabelColor"), "LabelColor", u8"ЦветПодписей", ValueCodec::color, nullptr, 11, {}, {}, 0, u8"Цвет"},
        ChartScalePropertyDescriptor{PropertyId::from_name("LabelFont"), "LabelFont", u8"ШрифтПодписей", ValueCodec::font, nullptr, 10, {}, {}, 0, u8"Шрифт"},
    };
    return descriptors;
}

std::span<const ChartScalePropertyDescriptor> chart_label_area_property_descriptors() noexcept {
    static constexpr std::array<std::string_view, 6> markers{"None", "Rect", "Circle", "Rhomb", "Auto", "Alternation"};
    static constexpr std::array<std::string_view, 4> orientations{"Horizontal", "Vertical", "Auto", "CustomAngle"};
    static const std::array descriptors{
        ChartScalePropertyDescriptor{PropertyId::from_name("Location"), "Location", u8"Положение", ValueCodec::enumeration, nullptr, 1, "ChartLabelLocation", detail::chart_label_location, 4, u8"ПоложениеПодписейКДиаграмме"},
        ChartScalePropertyDescriptor{PropertyId::from_name("Left"), "Left", u8"Лево", ValueCodec::decimal, nullptr, 2, {}, {}, 0, u8"Число", ChartScaleNumericPolicy::unit_decimal, PropertyValue{DecimalValue{"0.5"}}},
        ChartScalePropertyDescriptor{PropertyId::from_name("Top"), "Top", u8"Верх", ValueCodec::decimal, nullptr, 3, {}, {}, 0, u8"Число", ChartScaleNumericPolicy::unit_decimal, PropertyValue{DecimalValue{"0.5"}}},
        ChartScalePropertyDescriptor{PropertyId::from_name("Font"), "Font", u8"Шрифт", ValueCodec::font, nullptr, 4, {}, {}, 0, u8"Шрифт"},
        ChartScalePropertyDescriptor{PropertyId::from_name("TextColor"), "TextColor", u8"ЦветТекста", ValueCodec::color, nullptr, 5, {}, {}, 0, u8"Цвет"},
        ChartScalePropertyDescriptor{PropertyId::from_name("BackColor"), "BackColor", u8"ЦветФона", ValueCodec::color, nullptr, 6, {}, {}, 0, u8"Цвет"},
        ChartScalePropertyDescriptor{PropertyId::from_name("Transparent"), "Transparent", u8"ПрозрачныйФон", ValueCodec::boolean, nullptr, 7, {}, {}, 0, u8"Булево", ChartScaleNumericPolicy::none, PropertyValue{true}},
        ChartScalePropertyDescriptor{PropertyId::from_name("Border"), "Border", u8"Рамка", ValueCodec::border, nullptr, 8, {}, {}, 0, u8"Рамка", ChartScaleNumericPolicy::none, PropertyValue{BorderValue{BorderKind::absolute, ControlBorderType::without_border, 1, {}}}},
        ChartScalePropertyDescriptor{PropertyId::from_name("BorderColor"), "BorderColor", u8"ЦветРамки", ValueCodec::color, nullptr, 9, {}, {}, 0, u8"Цвет"},
        ChartScalePropertyDescriptor{PropertyId::from_name("Marker"), "Marker", u8"Маркер", ValueCodec::enumeration, nullptr, 10, "ChartMarkerType", markers, 4, u8"ТипМаркераДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("Orientation"), "Orientation", u8"Ориентация", ValueCodec::enumeration, nullptr, 11, "ChartLabelsOrientation", orientations, 2, u8"ОриентацияПодписейДиаграммы"},
        ChartScalePropertyDescriptor{PropertyId::from_name("Angle"), "Angle", u8"УголНаклона", ValueCodec::decimal, nullptr, 12, {}, {}, 0, u8"Число", ChartScaleNumericPolicy::signed_decimal},
    };
    return descriptors;
}

PropertyValue chart_scale_property_default(const ChartScalePropertyDescriptor& field) {
    if (field.native_default) return *field.native_default;
    switch (field.value_codec) {
        case ValueCodec::enumeration: return EnumerationValue{std::string(field.enumeration_type), std::string(field.members[field.default_ordinal])};
        case ValueCodec::decimal: return DecimalValue{"0"};
        case ValueCodec::integer32: return std::int64_t{0};
        case ValueCodec::line: return UndefinedValue{};
        case ValueCodec::color: return ColorValue{};
        case ValueCodec::font: return FontValue{};
        case ValueCodec::localized_text: return std::string{};
        default: throw std::logic_error("Unsupported Chart scale property default");
    }
}

const PropertyValue* chart_scale_property_value(const ChartScale& scale, const ChartScalePropertyDescriptor& field) noexcept {
    if (field.member) {
        const auto& value = scale.*(field.member);
        return value ? &*value : nullptr;
    }
    const auto* entry = scale.properties.find(field.id);
    return entry ? &entry->value : nullptr;
}
void set_chart_scale_property_value(ChartScale& scale, const ChartScalePropertyDescriptor& field, PropertyValue value) {
    if (field.member) scale.*(field.member) = std::move(value);
    else scale.properties.set_explicit(field.id, std::move(value));
}
void reset_chart_scale_property_value(ChartScale& scale, const ChartScalePropertyDescriptor& field) {
    if (field.member) (scale.*(field.member)).reset();
    else scale.properties.unset(field.id);
}

std::span<const ChartScaleCompanionDescriptor> chart_scale_companion_descriptors() noexcept {
    static const std::array descriptors{
        ChartScaleCompanionDescriptor{ChartScaleKind::points, PropertyId::from_name("ScaleLabelLocation"), ChartScaleCompanionBase::middle, 37, ChartScaleCompanionValue::differs, 1},
        ChartScaleCompanionDescriptor{ChartScaleKind::values, PropertyId::from_name("ScaleLabelLocation"), ChartScaleCompanionBase::middle, 38, ChartScaleCompanionValue::differs, 1},
        ChartScaleCompanionDescriptor{ChartScaleKind::series, PropertyId::from_name("ScaleLabelLocation"), ChartScaleCompanionBase::middle, 36, ChartScaleCompanionValue::differs, 1},
        ChartScaleCompanionDescriptor{ChartScaleKind::points, PropertyId::from_name("LabelOrientation"), ChartScaleCompanionBase::middle, 40, ChartScaleCompanionValue::equals, 1},
        ChartScaleCompanionDescriptor{ChartScaleKind::points, PropertyId::from_name("LabelOrientation"), ChartScaleCompanionBase::cells_end, 1, ChartScaleCompanionValue::ordinal, 0},
        ChartScaleCompanionDescriptor{ChartScaleKind::values, PropertyId::from_name("GridLinesShowMode"), ChartScaleCompanionBase::middle, 35, ChartScaleCompanionValue::differs, 1},
    };
    return descriptors;
}

std::span<const GeographicalSchemaAreaDescriptor> geographical_schema_areas() noexcept {
    static constexpr GeographicalSchemaAreaPropertyDescriptor title[]{
        {"Show", u8"Отображать", 0, &GeographicalSchema::show_title}};
    static constexpr GeographicalSchemaAreaPropertyDescriptor legend[]{
        {"Show", u8"Отображать", 0, &GeographicalSchema::show_legend},
        {"Left", u8"Лево", 9, &GeographicalSchema::legend_left},
        {"Top", u8"Верх", 11, &GeographicalSchema::legend_top}};
    static constexpr GeographicalSchemaAreaPropertyDescriptor drawing[]{
        {"Right", u8"Право", 5, &GeographicalSchema::drawing_right},
        {"Top", u8"Верх", 6, &GeographicalSchema::drawing_top}};
    static constexpr GeographicalSchemaAreaDescriptor descriptors[]{
        {"Title", u8"Заголовок", 2, title}, {"Legend", u8"Легенда", 3, legend},
        {"DrawingArea", u8"ОбластьРисования", 4, drawing}};
    return descriptors;
}

std::span<const ChartAreaPropertyDescriptor> chart_area_property_descriptors() noexcept {
    static constexpr std::array descriptors{
        ChartAreaPropertyDescriptor{PropertyId::from_name("Placement"), "Placement", u8"Расположение", ValueCodec::enumeration, nullptr, 0, "Auto", "Auto", "Auto"},
        ChartAreaPropertyDescriptor{PropertyId::from_name("Left"), "Left", u8"Лево", ValueCodec::decimal, &ChartArea::left, 0, "0", "0.83", "0.83"},
        ChartAreaPropertyDescriptor{PropertyId::from_name("Top"), "Top", u8"Верх", ValueCodec::decimal, &ChartArea::top, 1, "0", "0.08", "0"},
        ChartAreaPropertyDescriptor{PropertyId::from_name("Right"), "Right", u8"Право", ValueCodec::decimal, &ChartArea::right, 2, "0.83", "1", "1"},
        ChartAreaPropertyDescriptor{PropertyId::from_name("Bottom"), "Bottom", u8"Низ", ValueCodec::decimal, &ChartArea::bottom, 3, "1", "1", "0.08"},
    };
    return descriptors;
}

std::span<const std::string_view> chart_area_placements(ChartAreaKind kind) noexcept {
    static constexpr std::array<std::string_view, 3> plot{"Auto", "UseCoordinates", "EmptySpace"};
    static constexpr std::array<std::string_view, 7> legend{"Auto", "Left", "Right", "Top", "Bottom", "UseCoordinates", "None"};
    static constexpr std::array<std::string_view, 9> title{"Auto", "UseCoordinates", "LeftTop", "Top", "RightTop", "LeftBottom", "Bottom", "RightBottom", "None"};
    if (kind == ChartAreaKind::title) return title;
    if (kind == ChartAreaKind::plot) return plot;
    if (kind == ChartAreaKind::legend) return legend;
    return {};
}

const ChartAreaPropertyDescriptor* find_chart_area_property(PropertyId id) noexcept {
    const auto descriptors = chart_area_property_descriptors();
    const auto found = std::ranges::find(descriptors, id, &ChartAreaPropertyDescriptor::id);
    return found == descriptors.end() ? nullptr : &*found;
}

const PropertyDescriptor* find_property(ControlKind kind, std::string_view name) noexcept {
    return Metamodel::instance().property(kind, name);
}

const PropertyDescriptor* find_form_property(std::string_view name) noexcept {
    return Metamodel::instance().form_property(name);
}

const PropertyDescriptor* find_property(ControlKind kind, PropertyId id) noexcept {
    return Metamodel::instance().property(kind, id);
}

namespace {

constexpr PropertyDescriptor source_setting(std::size_t order, std::string_view name,
    std::u8string_view russian_name, std::string_view default_value,
    std::string_view enum_type = {}, std::span<const std::string_view> members = {},
    std::u8string_view platform_type = u8"Булево") {
    const bool boolean = enum_type.empty();
    return {PropertyId::from_name(name), DescriptorOwner::control, PropertySurface::control_payload,
        ControlKind::table, order, name, name, russian_name, platform_type,
        boolean ? ValueKind::boolean : ValueKind::enumeration,
        boolean ? ValueCodec::boolean : ValueCodec::enumeration,
        ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
        StorageCodec::control_info, {boolean ? DefaultKind::boolean : DefaultKind::enumeration, default_value},
        enum_type, members};
}

constexpr std::array<std::string_view, 2> composition_view_modes{"All", "QuickAccess"};
constexpr std::array<std::string_view, 2> inaccessible_data_actions{"DisableControl", "HidePage"};
constexpr std::array report_available_fields_properties{
    source_setting(0, "ShowFields", u8"Отображать поля", "true"),
    source_setting(1, "ShowDimensions", u8"Отображать измерения", "true"),
    source_setting(2, "ShowConditions", u8"Отображать условия", "true"),
    source_setting(3, "ShowOrder", u8"Отображать порядок", "true"),
};
constexpr std::array composition_settings_properties{
    source_setting(0, "OnDataInaccessibility", u8"При недоступности данных",
        "DataCompositionInaccessibilityAction.DisableControl", "DataCompositionInaccessibilityAction",
        inaccessible_data_actions, u8"ДействиеПриНедоступностиДанных"),
    source_setting(1, "DetailedSettings", u8"Подробная настройка", "false"),
};
constexpr std::array composition_filter_properties{
    source_setting(0, "DetailedView", u8"Подробное отображение", "false"),
    source_setting(1, "ViewMode", u8"Режим отображения", "DataCompositionFilterViewMode.All",
        "DataCompositionFilterViewMode", composition_view_modes, u8"РежимОтображенияОтбора"),
};
constexpr std::array composition_conditional_appearance_properties{
    source_setting(0, "DetailedView", u8"Подробное отображение", "false"),
};

constexpr std::array report_filter_fields{
    TableSourceFieldDescriptor{"Use", 0, u8"Использование", 0},
    TableSourceFieldDescriptor{"Name", 1, u8"Имя"},
    TableSourceFieldDescriptor{"ComparisonType", 2, u8"ВидСравнения"},
    TableSourceFieldDescriptor{"Value", 3, u8"Значение"},
    TableSourceFieldDescriptor{"ValueFrom", 4, u8"ЗначениеС"},
    TableSourceFieldDescriptor{"ValueTo", 5, u8"ЗначениеПо"},
};

constexpr std::array report_available_fields_fields{
    TableSourceFieldDescriptor{"Field", 0, u8"Поле"},
};

constexpr std::array report_order_fields{
    TableSourceFieldDescriptor{"Name", 0, u8"Имя"},
    TableSourceFieldDescriptor{"SortDirection", 1, u8"НаправлениеСортировки"},
};

constexpr std::array report_selected_fields_fields{
    TableSourceFieldDescriptor{"Field", 0, u8"Поле"},
};

constexpr std::array report_dimensions_fields{
    TableSourceFieldDescriptor{"Field", 0, u8"Поле"},
    TableSourceFieldDescriptor{"Type", 1, u8"Тип"},
};

constexpr std::array report_conditional_appearance_fields{
    TableSourceFieldDescriptor{"Use", 0, u8"Использование", 0},
    TableSourceFieldDescriptor{"Areas", 2, u8"Области"},
    TableSourceFieldDescriptor{"Filter", 3, u8"Отбор"},
    TableSourceFieldDescriptor{"Appearance", 4, u8"Оформление"},
};

constexpr std::array composition_settings_fields{
    TableSourceFieldDescriptor{"Title", 0, u8"Заголовок"},
    TableSourceFieldDescriptor{"Selection", 1, u8"Выбор"},
    TableSourceFieldDescriptor{"Filter", 2, u8"Отбор"},
    TableSourceFieldDescriptor{"Order", 3, u8"Порядок"},
    TableSourceFieldDescriptor{"ConditionalAppearance", 4, u8"УсловноеОформление"},
    TableSourceFieldDescriptor{"OutputParameters", 5, u8"ПараметрыВывода"},
    TableSourceFieldDescriptor{"Use", 6, u8"Использование", 6},
};

constexpr std::array composition_parameters_fields{
    TableSourceFieldDescriptor{"Use", 0, u8"Использование", 0},
    TableSourceFieldDescriptor{"Parameter", 1, u8"Параметр"},
    TableSourceFieldDescriptor{"Value", 2, u8"Значение"},
    TableSourceFieldDescriptor{"DatedParameter", 3, u8"ПараметрСДатой"},
    TableSourceFieldDescriptor{"DatedValue", 4, u8"ЗначениеСДатой"},
    TableSourceFieldDescriptor{"ValueDate", 5, u8"ДатаЗначениеСДатой"},
    TableSourceFieldDescriptor{"StartDate", 6, u8"ДатаНачала"},
    TableSourceFieldDescriptor{"EndDate", 7, u8"ДатаОкончания"},
};

constexpr std::array composition_filter_fields{
    TableSourceFieldDescriptor{"Use", 0, u8"Использование", 0},
    TableSourceFieldDescriptor{"DetailedItemLeftValue", 1, u8"ЛевоеЗначениеДляПодробногоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"DetailedItemComparisonType", 2, u8"ВидыСравненияДляПодробногоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"DetailedItemRightValue", 3, u8"ПравоеЗначениеДляПодробногоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"DetailedItemPresentation", 4, u8"ПредставлениеДляПодробногоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"CompactItemPresentation", 5, u8"ПредставлениеДляКраткогоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"CompactItemLeftValue", 6, u8"ЛевоеЗначениеДляКраткогоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"CompactItemComparisonType", 7, u8"ВидыСравненияДляКраткогоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"CompactItemRightValue", 8, u8"ПравоеЗначениеДляКраткогоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"DetailedGroupType", 9, u8"ТипДляПодробногоОтображенияГруппы"},
    TableSourceFieldDescriptor{"DetailedGroupPresentation", 10, u8"ПредставлениеДляПодробногоОтображенияГруппы"},
    TableSourceFieldDescriptor{"CompactGroupType", 11, u8"ТипДляКраткогоОтображенияГруппы"},
    TableSourceFieldDescriptor{"DetailedLocalItemLeftValue", 12, u8"ЛевоеЗначениеДляПодробногоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"DetailedLocalItemComparisonType", 13, u8"ВидыСравненияДляПодробногоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"DetailedLocalItemRightValue", 14, u8"ПравоеЗначениеДляПодробногоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"DetailedLocalItemApplication", 15, u8"ПрименениеДляПодробногоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"DetailedLocalItemPresentation", 16, u8"ПредставлениеДляПодробногоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"CompactLocalItemLeftValue", 17, u8"ЛевоеЗначениеДляКраткогоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"CompactLocalItemComparisonType", 18, u8"ВидыСравненияДляКраткогоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"CompactLocalItemRightValue", 19, u8"ПравоеЗначениеДляКраткогоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"CompactLocalItemApplication", 20, u8"ПрименениеДляКраткогоОтображенияЭлементаЛокальногоОтбора"},
    TableSourceFieldDescriptor{"DetailedLocalGroupType", 21, u8"ТипДляПодробногоОтображенияГруппыЛокальногоОтбора"},
    TableSourceFieldDescriptor{"DetailedLocalGroupApplication", 22, u8"ПрименениеДляПодробногоОтображенияГруппыЛокальногоОтбора"},
    TableSourceFieldDescriptor{"DetailedLocalGroupPresentation", 23, u8"ПредставлениеДляПодробногоОтображенияГруппыЛокальногоОтбора"},
    TableSourceFieldDescriptor{"CompactLocalGroupType", 24, u8"ТипДляКраткогоОтображенияГруппыЛокальногоОтбора"},
    TableSourceFieldDescriptor{"CompactLocalGroupApplication", 25, u8"ПрименениеДляКраткогоОтображенияГруппыЛокальногоОтбора"},
    TableSourceFieldDescriptor{"DetailedMainItemLeftValue", 26, u8"ЛевоеЗначениеДляПодробногоОтображенияЭлементаГлавногоОтбора"},
    TableSourceFieldDescriptor{"DetailedMainItemComparisonType", 27, u8"ВидыСравненияДляПодробногоОтображенияЭлементаГлавногоОтбора"},
    TableSourceFieldDescriptor{"DetailedMainItemRightValue", 28, u8"ПравоеЗначениеДляПодробногоОтображенияЭлементаГлавногоОтбора"},
    TableSourceFieldDescriptor{"DetailedMainItemViewMode", 29, u8"РежимОтображенияДляПодробногоОтображенияЭлементаГлавногоОтбора"},
    TableSourceFieldDescriptor{"DetailedMainItemPresentation", 30, u8"ПредставлениеДляПодробногоОтображенияЭлементаГлавногоОтбора"},
    TableSourceFieldDescriptor{"DetailedMainGroupType", 31, u8"ТипДляПодробногоОтображенияГруппыГлавногоОтбора"},
    TableSourceFieldDescriptor{"DetailedMainGroupViewMode", 32, u8"РежимОтображенияДляПодробногоОтображенияГруппыГлавногоОтбора"},
    TableSourceFieldDescriptor{"DetailedMainGroupPresentation", 33, u8"ПредставлениеДляПодробногоОтображенияГруппыГлавногоОтбора"},
    TableSourceFieldDescriptor{"DetailedDatedItemLeftValue", 34, u8"ЛевоеЗначениеДляПодробногоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedItemComparisonType", 35, u8"ВидыСравненияДляПодробногоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedItemRightValue", 36, u8"ПравоеЗначениеДляПодробногоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedItemRightValueDate", 37, u8"ДатаПравоеЗначениеДляПодробногоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedItemPresentation", 38, u8"ПредставлениеДляПодробногоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"CompactDatedItemLeftValue", 39, u8"ЛевоеЗначениеДляКраткогоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"CompactDatedItemComparisonType", 40, u8"ВидыСравненияДляКраткогоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"CompactDatedItemRightValue", 41, u8"ПравоеЗначениеДляКраткогоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"CompactDatedItemRightValueDate", 42, u8"ДатаПравоеЗначениеДляКраткогоОтображенияЭлементаСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedLocalItemLeftValue", 43, u8"ЛевоеЗначениеДляПодробногоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedLocalItemComparisonType", 44, u8"ВидыСравненияДляПодробногоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedLocalItemRightValue", 45, u8"ПравоеЗначениеДляПодробногоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedLocalItemRightValueDate", 46, u8"ДатаПравоеЗначениеДляПодробногоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedLocalItemApplication", 47, u8"ПрименениеДляПодробногоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedLocalItemPresentation", 48, u8"ПредставлениеДляПодробногоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"CompactDatedLocalItemLeftValue", 49, u8"ЛевоеЗначениеДляКраткогоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"CompactDatedLocalItemComparisonType", 50, u8"ВидыСравненияДляКраткогоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"CompactDatedLocalItemRightValue", 51, u8"ПравоеЗначениеДляКраткогоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"CompactDatedLocalItemRightValueDate", 52, u8"ДатаПравоеЗначениеДляКраткогоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"CompactDatedLocalItemApplication", 53, u8"ПрименениеДляКраткогоОтображенияЭлементаЛокальногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedMainItemLeftValue", 54, u8"ЛевоеЗначениеДляПодробногоОтображенияЭлементаГлавногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedMainItemComparisonType", 55, u8"ВидыСравненияДляПодробногоОтображенияЭлементаГлавногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedMainItemRightValue", 56, u8"ПравоеЗначениеДляПодробногоОтображенияЭлементаГлавногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedMainItemRightValueDate", 57, u8"ДатаПравоеЗначениеДляПодробногоОтображенияЭлементаГлавногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedMainItemViewMode", 58, u8"РежимОтображенияДляПодробногоОтображенияЭлементаГлавногоОтбораСДатой"},
    TableSourceFieldDescriptor{"DetailedDatedMainItemPresentation", 59, u8"ПредставлениеДляПодробногоОтображенияЭлементаГлавногоОтбораСДатой"},
};

constexpr std::array composition_available_fields_fields{
    TableSourceFieldDescriptor{"Title", 0, u8"Заголовок"},
};

constexpr std::array composition_selection_fields{
    TableSourceFieldDescriptor{"Use", 0, u8"Использование", 0},
    TableSourceFieldDescriptor{"Title", 1, u8"Заголовок"},
    TableSourceFieldDescriptor{"Placement", 2, u8"Расположение"},
    TableSourceFieldDescriptor{"Field", 3, u8"Поле"},
};

constexpr std::array composition_order_fields{
    TableSourceFieldDescriptor{"Use", 0, u8"Использование", 0},
    TableSourceFieldDescriptor{"Field", 1, u8"Поле"},
    TableSourceFieldDescriptor{"OrderType", 2, u8"ТипУпорядочивания"},
};

constexpr std::array composition_conditional_appearance_fields{
    TableSourceFieldDescriptor{"Use", 0, u8"Использование", 0},
    TableSourceFieldDescriptor{"CompactItemAreas", 1, u8"ОбластиДляКраткогоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"CompactItemFilter", 2, u8"ОтборДляКраткогоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"CompactItemAppearance", 3, u8"ОформлениеДляКраткогоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"CompactItemPresentation", 4, u8"ПредставлениеДляКраткогоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"DetailedItemAreas", 5, u8"ОбластиДляПодробногоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"DetailedItemFilter", 6, u8"ОтборДляПодробногоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"DetailedItemAppearance", 7, u8"ОформлениеДляПодробногоОтображенияЭлемента"},
    TableSourceFieldDescriptor{"DetailedItemPresentation", 8, u8"ПредставлениеДляПодробногоОтображенияЭлемента"},
};

constexpr std::array composition_user_fields_fields{
    TableSourceFieldDescriptor{"Title", 0, u8"Заголовок"},
};

constexpr std::array composition_grouping_fields{
    TableSourceFieldDescriptor{"Use", 0, u8"Использование", 0},
    TableSourceFieldDescriptor{"Field", 1, u8"Поле"},
    TableSourceFieldDescriptor{"GroupType", 2, u8"ТипГруппировки"},
    TableSourceFieldDescriptor{"FieldForDate", 3, u8"ПолеДляДаты"},
    TableSourceFieldDescriptor{"AdditionType", 4, u8"ТипДополнения"},
    TableSourceFieldDescriptor{"BeginOfPeriod", 5, u8"НачалоПериода"},
    TableSourceFieldDescriptor{"EndOfPeriod", 6, u8"КонецПериода"},
};

}  // namespace

std::span<const TableSourceExtensionDescriptor> table_source_extension_descriptors() noexcept {
    static constexpr std::array<std::string_view, 1> record_set_column_owners{"RecordSet"};
    static constexpr std::array value_list_fields{
        TableSourceFieldDescriptor{"Value", 0, u8"Значение"}, TableSourceFieldDescriptor{"Presentation", 1, u8"Представление"},
        TableSourceFieldDescriptor{"Check", 2, u8"Пометка", 0}, TableSourceFieldDescriptor{"Picture", 3, u8"Картинка"},
    };
    static constexpr std::array accounting_register_record_set_fields{
        register_list_fields[0], register_list_fields[1], register_list_fields[2], register_list_fields[3],
        TableSourceFieldDescriptor{"AccountDr", -6, u8"СчетДт"}, TableSourceFieldDescriptor{"AccountCr", -7, u8"СчетКт"},
    };
    static constexpr auto value_list_properties = [] {
        std::array result{value_list_item_type, change_row_order};
        result[0].surface = PropertySurface::control_payload;
        result[0].control_kind = ControlKind::table;
        result[0].order = 0;
        result[1].order = 1;
        return result;
    }();
    static constexpr auto record_set_properties = [] {
        std::array result{
            PropertyDescriptor{PropertyId::from_name("UpdateOnFilterChange"), DescriptorOwner::control,
                PropertySurface::control_payload, ControlKind::table, 0,
                "UpdateOnFilterChange", "UpdateOnFilterChange", u8"ОбновлятьПриИзмененииОтбора", u8"Булево",
                ValueKind::boolean, ValueCodec::boolean, ApiAccess::read_write, VersionMask::platform_8_5,
                PersistenceClass::persisted_editable, StorageCodec::control_info, {DefaultKind::boolean, "false"}},
            change_row_order, new_row_show_check};
        result[1].order = 1;
        result[2].order = 2;
        return result;
    }();
    constexpr auto grid_automatic_row_activation = detail::table_activate_initial_row_flag;
    constexpr auto list_extension = [](TableSourceExtensionKind kind, std::string_view guid,
        std::string_view xml_name, std::u8string_view russian_name, std::string_view type_prefix,
        std::span<const TableSourceFieldDescriptor> fields, TableListSourceLayout layout,
        std::uint32_t grid_initial_flags_to_clear = 0) {
        return TableSourceExtensionDescriptor{.kind = kind, .guid = guid, .xml_name = xml_name,
            .russian_name = russian_name, .standard_fields = fields, .generated_type_prefix = type_prefix,
            .list_layout = layout, .grid_initial_flags_to_clear = grid_initial_flags_to_clear};
    };
    using enum TableListFieldKind;
    using enum TableSourceExtensionKind;
    static constexpr std::array code_and_description{
        TableSourceFieldDescriptor{"Code", -2, u8"Код"},
        TableSourceFieldDescriptor{"Description", -3, u8"Наименование"},
    };
    static constexpr std::array exchange_fields{code_and_description[0], code_and_description[1],
        TableSourceFieldDescriptor{"SentNo", -9, u8"НомерОтправленного"},
        TableSourceFieldDescriptor{"ReceivedNo", -10, u8"НомерПринятого"},
    };
    static constexpr std::array accounting_list_fields{register_list_fields[0], register_list_fields[1],
        register_list_fields[2], register_list_fields[3], accounting_register_record_set_fields[4],
        accounting_register_record_set_fields[5],
    };
    static constexpr std::array calculation_list_fields{
        TableSourceFieldDescriptor{"Recorder", -2, u8"Регистратор"},
        TableSourceFieldDescriptor{"LineNumber", -3, u8"НомерСтроки"},
        TableSourceFieldDescriptor{"CalculationType", -4, u8"ВидРасчета"},
        TableSourceFieldDescriptor{"BegOfActionPeriod", -6, u8"ПериодДействияНачало"},
        TableSourceFieldDescriptor{"EndOfActionPeriod", -7, u8"ПериодДействияКонец"},
        TableSourceFieldDescriptor{"BegOfBasePeriod", -8, u8"БазовыйПериодНачало"},
        TableSourceFieldDescriptor{"EndOfBasePeriod", -9, u8"БазовыйПериодКонец"},
        TableSourceFieldDescriptor{"ReversingEntry", -11, u8"Сторно"},
        TableSourceFieldDescriptor{"RegistrationPeriod", -13, u8"ПериодРегистрации"},
    };
    static constexpr std::array criterion_fields{TableSourceFieldDescriptor{"Value", -2, u8"Значение"}};
    static constexpr std::array enum_fields{TableSourceFieldDescriptor{"Ref", -2, u8"Ссылка"}};
    static constexpr std::array exchange_plan_generations{StorageRecordLayout{"1", 6}};
    static constexpr std::array accounts_generations{StorageRecordLayout{"1", 8}, StorageRecordLayout{"2", 9}};
    static constexpr std::array calculation_type_generations{StorageRecordLayout{"2", 6}};
    static constexpr std::array task_generations{StorageRecordLayout{"3", 7}};
    static constexpr std::array process_generations{StorageRecordLayout{"1", 5}};
    static constexpr std::array register_generations{StorageRecordLayout{"1", 3}};
    static constexpr std::array criterion_generations{StorageRecordLayout{"2", 2}};
    static constexpr std::array enum_generations{StorageRecordLayout{"4", 5}};
    static constexpr std::array edit_mode_fields{
        TableListField{property, "EditType"}, TableListField{property, "ChangeEditingMode"},
        TableListField{events},
    };
    static constexpr std::array exchange_list_layout{edit_mode_fields[0], edit_mode_fields[1], edit_mode_fields[2],
        TableListField{constant, "{1,0}"}, TableListField{row_check, "3"},
    };
    static constexpr std::array account_list_layout{
        TableListField{property, "Tree"}, edit_mode_fields[0],
        TableListField{property, "HierarchicalView"}, TableListField{property, "ChangeHierarchicalView"},
        TableListField{property, "ChangeCurrentParent"}, edit_mode_fields[1], edit_mode_fields[2],
        TableListField{row_check, "3"},
    };
    static constexpr std::array process_list_layout{edit_mode_fields[0], edit_mode_fields[1], edit_mode_fields[2],
        TableListField{period_settings},
    };
    static constexpr std::array task_list_layout{edit_mode_fields[0], edit_mode_fields[1], edit_mode_fields[2],
        TableListField{property, "TaskViewMode"}, TableListField{period_settings}, TableListField{property, "Autonumeration"},
    };
    static constexpr std::array criterion_list_layout{register_list_fields_layout[0]};
    static constexpr std::array criterion_binding_roles{TableSourceBindingRole::filter_criterion};
    static constexpr std::array enum_list_layout{TableListField{constant, "{1,0}"}, TableListField{property, "UseValueList"},
        TableListField{constant, "{0,0}"}, TableListField{row_check, "0"},
    };
    static constexpr std::array descriptors{
        document_list_table_extension, catalog_list_table_extension, tabular_section_table_extension,
        information_register_list_table_extension, accumulation_register_list_table_extension,
        characteristic_type_list_table_extension,
        list_extension(exchange_plan_list, "ed6303ae-cf75-43a2-a6c9-eba5e30352a7",
            "ExchangePlanListTableExtension", u8"Расширение табличного поля списка узлов", "ExchangePlanList.",
            exchange_fields, {exchange_plan_generations, exchange_list_layout}),
        list_extension(chart_of_accounts_list, "29740085-e60d-473b-9547-7cce00f1a9be",
            "ChartOfAccountsListTableExtension", u8"Расширение табличного поля списка счетов", "ChartOfAccountsList.",
            chart_of_accounts_fields, {accounts_generations, account_list_layout}),
        list_extension(calculation_type_list, "c6f12194-16b7-44bd-b89f-b20cbf809622",
            "CalculationTypeListTableExtension", u8"Расширение табличного поля списка видов расчета",
            "ChartOfCalculationTypesList.", code_and_description, {calculation_type_generations, exchange_list_layout}),
        list_extension(task_list, "6438f3ff-436d-4690-a134-d62bf247035b",
            "TaskListTableExtension", u8"Расширение табличного поля списка задач", "TaskList.",
            task_list_fields, {task_generations, task_list_layout}),
        list_extension(business_process_list, "109b0a45-5431-4266-be4a-5c8730d37331",
            "BusinessProcessListTableExtension", u8"Расширение табличного поля списка бизнес-процессов", "BusinessProcessList.",
            business_process_fields, {process_generations, process_list_layout}),
        list_extension(accounting_register_list, "3d98de7a-e9b4-4676-b7b0-78bf54cea449",
            "AccountingRegisterListTableExtension", u8"Расширение табличного поля списка записей регистра бухгалтерии",
            "AccountingRegisterList.", accounting_list_fields,
            {register_generations, register_list_fields_layout, register_list_binding_roles}),
        list_extension(calculation_register_list, "9c119911-0df3-493d-a3f3-ffa47201c783",
            "CalculationRegisterListTableExtension", u8"Расширение табличного поля списка записей регистра расчета",
            "CalculationRegisterList.", calculation_list_fields,
            {register_generations, register_list_fields_layout, register_list_binding_roles}),
        list_extension(filter_criterion_list, "f3e3cfa1-1ae3-11d6-a3c7-0050bae0a776",
            "FilterCriterionListTableExtension", u8"Расширение табличного поля списка критерия отбора", "FilterCriterionList.",
            criterion_fields, {criterion_generations, criterion_list_layout, criterion_binding_roles},
            grid_automatic_row_activation),
        list_extension(enum_list, "700565fa-6005-499e-864c-7fd1cbfb38db",
            "EnumListTableExtension", u8"Расширение табличного поля списка перечисления", "EnumList.",
            enum_fields, {enum_generations, enum_list_layout}, grid_automatic_row_activation),
        TableSourceExtensionDescriptor{TableSourceExtensionKind::value_list, "1a8e49a1-4dad-4421-8145-6b379f9935c7",
            "ValueListTableExtension", u8"Расширение табличного поля списка значений", value_list_fields, {}, {},
            TableSourcePropertyLayout{{}, 2, value_list_properties}, TypeDomainTerm::value_list, TableSourceColumnLayout::value_list},
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::information_register_record_set,
            .guid = "889101b1-b195-4125-88a8-4c7d6ed6d12b",
            .xml_name = "InformationRegisterRecordSetTableExtension",
            .russian_name = u8"Расширение табличного поля набора записей регистра сведений",
            .standard_fields = register_list_fields,
            .generated_type_prefix = "InformationRegisterRecordSet.",
            .property_layout = TableSourcePropertyLayout{{}, 7, record_set_properties, 0, 0, 0},
            .column_layout = TableSourceColumnLayout::row_fields,
            .column_owner_categories = record_set_column_owners,
            .grid_initial_flags_to_clear = grid_automatic_row_activation,
        },
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::accumulation_register_record_set,
            .guid = "ab2ec9e3-2af6-11d6-a3c7-0050bae0a776",
            .xml_name = "AccumulationRegisterRecordSetTableExtension",
            .russian_name = u8"Расширение табличного поля набора записей регистра накопления",
            .standard_fields = register_list_fields,
            .generated_type_prefix = "AccumulationRegisterRecordSet.",
            .property_layout = TableSourcePropertyLayout{{}, 6, record_set_properties, 0, 0, 0},
            .column_layout = TableSourceColumnLayout::row_fields,
            .column_owner_categories = record_set_column_owners,
            .grid_initial_flags_to_clear = grid_automatic_row_activation,
        },
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::accounting_register_record_set,
            .guid = "63a08578-32d4-41fc-ae5b-89b36c2d1302",
            .xml_name = "AccountingRegisterRecordSetTableExtension",
            .russian_name = u8"Расширение табличного поля набора записей регистра бухгалтерии",
            .standard_fields = accounting_register_record_set_fields,
            .generated_type_prefix = "AccountingRegisterRecordSet.",
            .property_layout = TableSourcePropertyLayout{{}, 2, record_set_properties, 0, 0, 0},
            .column_layout = TableSourceColumnLayout::row_fields,
            .column_owner_categories = record_set_column_owners,
            .grid_initial_flags_to_clear = grid_automatic_row_activation,
        },
        TableSourceExtensionDescriptor{TableSourceExtensionKind::report_filter, "0e9cdf36-6766-4c9d-b31b-08edb1404abb",
            "ReportFilterTableExtension", u8"Отбор построителя отчета", report_filter_fields, {}, {},
            TableSourcePropertyLayout{{"4652c4ec-1d1d-4af4-b835-e33fcb43af8c"}, 2}},
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::report_available_fields,
            .guid = "faf09f19-d53d-4c77-b74f-c58f57530346",
            .xml_name = "ReportAvailableFieldsTableExtension",
            .russian_name = u8"Доступные поля построителя отчета",
            .standard_fields = report_available_fields_fields,
            .property_layout = TableSourcePropertyLayout{{"4d599114-9432-447f-ab67-2d9aafbce68e"}, 2, report_available_fields_properties},
            .grid_flags_outside_authoring_model = 0x100000U,
        },
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::report_order,
            .guid = "de673751-81ff-41a8-8de6-39bc49971960",
            .xml_name = "ReportOrderTableExtension",
            .russian_name = u8"Порядок построителя отчета",
            .standard_fields = report_order_fields,
            .property_layout = TableSourcePropertyLayout{{"0bbd3a56-3629-40a6-bf30-f3ea76d721a5"}, 1},
            .grid_flags_outside_authoring_model = 0x100000U,
        },
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::report_selected_fields,
            .guid = "72ef1f4c-2696-40ac-ac9a-9aee494a1b07",
            .xml_name = "ReportSelectedFieldsTableExtension",
            .russian_name = u8"Выбранные поля построителя отчета",
            .standard_fields = report_selected_fields_fields,
            .property_layout = TableSourcePropertyLayout{{"12cf13c1-b5a6-4d5b-b089-f8faad42f56d"}, 1},
            .grid_flags_outside_authoring_model = 0x100000U,
        },
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::report_dimensions,
            .guid = "788d52cc-d78d-4830-bf07-f880b1a63efe",
            .xml_name = "ReportDimensionsTableExtension",
            .russian_name = u8"Измерения построителя отчета",
            .standard_fields = report_dimensions_fields,
            .property_layout = TableSourcePropertyLayout{{"c7a7b7cd-91cd-41cc-9790-e0e9fa39e766"}, 1},
            .grid_flags_outside_authoring_model = 0x100000U,
        },
        TableSourceExtensionDescriptor{TableSourceExtensionKind::report_conditional_appearance, "add2dce3-ca1f-4e62-ba6a-dfa47bda01d6",
            "ReportConditionalAppearanceTableExtension", u8"Условное оформление построителя отчета", report_conditional_appearance_fields, {}, {},
            TableSourcePropertyLayout{{"7dd764b6-b22f-4712-8edc-c0d634340e60"}, 1}},
        TableSourceExtensionDescriptor{TableSourceExtensionKind::composition_settings, "64bbd0e1-5ca6-4df7-aeb6-7a8e825ea9d1",
            "DataCompositionSettingsTableExtension", u8"Настройки компоновки данных", composition_settings_fields, {}, {},
            TableSourcePropertyLayout{{"3c72ff56-7e04-4385-bc03-92d4bd6c351c"}, 3, composition_settings_properties}},
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::composition_parameters,
            .guid = "b803753d-24b9-46e1-8a96-74cc73cb1b5d",
            .xml_name = "DataCompositionParametersTableExtension",
            .russian_name = u8"Параметры компоновки данных",
            .standard_fields = composition_parameters_fields,
            .property_layout = TableSourcePropertyLayout{{"3300f132-2b00-4f2d-a0bc-a1495d02d706", "6217eee1-6289-49d2-9315-d87888cd2d62"}, 2, {}, 1, 1},
            .grid_initial_flags_to_set = 0x80000U,
            .grid_flags_outside_authoring_model = 0x80000U,
        },
        TableSourceExtensionDescriptor{TableSourceExtensionKind::composition_filter, "44c6793c-98d3-4635-bbfe-58bbded2bb4e",
            "DataCompositionFilterTableExtension", u8"Отбор компоновки данных", composition_filter_fields, {}, {},
            TableSourcePropertyLayout{{"f6841c6b-6c71-4c82-ae9e-d08b49db326c"}, 3, composition_filter_properties}},
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::composition_available_fields,
            .guid = "52443d85-454a-4d26-8c5d-e0fc71a8e23b",
            .xml_name = "DataCompositionAvailableFieldsTableExtension",
            .russian_name = u8"Доступные поля компоновки данных",
            .standard_fields = composition_available_fields_fields,
            .property_layout = TableSourcePropertyLayout{{"9d9f5b23-a154-4b09-8a43-d8f7cbcff42e"}, 2, {}, 1},
            .grid_initial_flags_to_set = 0x100000U,
        },
        TableSourceExtensionDescriptor{TableSourceExtensionKind::composition_selection, "7e0c08b7-bc6b-4422-9d63-d6cae918e5d2",
            "DataCompositionSelectionTableExtension", u8"Выбор компоновки данных", composition_selection_fields, {}, {},
            TableSourcePropertyLayout{{"a549d202-3b0a-420b-ab2b-6b396fd38da2"}, 1}},
        TableSourceExtensionDescriptor{
            .kind = TableSourceExtensionKind::composition_order,
            .guid = "ee5b5ab5-3a8d-41ae-b8a3-a18d4f7ef07c",
            .xml_name = "DataCompositionOrderTableExtension",
            .russian_name = u8"Порядок компоновки данных",
            .standard_fields = composition_order_fields,
            .property_layout = TableSourcePropertyLayout{{"11743ff3-2db3-4cfc-9404-90ed8209437f"}, 1},
            .grid_flags_outside_authoring_model = 0x80000U,
        },
        TableSourceExtensionDescriptor{TableSourceExtensionKind::composition_conditional_appearance, "de52c514-c814-4fe9-9ce1-6c80734b7bc2",
            "DataCompositionConditionalAppearanceTableExtension", u8"Условное оформление компоновки данных", composition_conditional_appearance_fields, {}, {},
            TableSourcePropertyLayout{{"93de27ad-a2d8-4b10-a82b-483c9b0648fe"}, 2, composition_conditional_appearance_properties}},
        TableSourceExtensionDescriptor{TableSourceExtensionKind::composition_user_fields, "93c7a11a-e116-40d6-a99d-5ef45c7d3ca6",
            "DataCompositionUserFieldsTableExtension", u8"Пользовательские поля компоновки данных", composition_user_fields_fields, {}, {},
            TableSourcePropertyLayout{{"58f85874-8948-4976-b0a6-b1b5fee095ba"}, 1}},
        TableSourceExtensionDescriptor{TableSourceExtensionKind::composition_group_fields, "5d52334a-6752-4bd6-9544-f879216de4d9",
            "DataCompositionGroupFieldsTableExtension", u8"Поля группировки компоновки данных", composition_grouping_fields, {}, {},
            TableSourcePropertyLayout{{"e2e2f2e9-e309-4212-9c70-3ab32dd93b4d"}, 1}},
    };
    return descriptors;
}

bool TableSourceExtensionDescriptor::accepts_type(const TypeDomainPatternValue& type) const noexcept {
    if (type.entries.size() != 1) return false;
    const auto& entry = type.entries.front();
    if (source_term != TypeDomainTerm::object) return entry == TypeDomainEntry{.term = source_term};
    return entry.term == source_term && entry.type_uuid &&
        (!property_layout || property_layout->type_ids.front().empty() ||
            std::ranges::find(property_layout->type_ids, entry.type_uuid->canonical) != property_layout->type_ids.end()) &&
        entry.numeric == NumericQualifiers{} && entry.string == LengthQualifiers{} &&
        entry.binary == LengthQualifiers{} && entry.date == DateQualifiers{};
}

const TableSourceExtensionDescriptor* find_table_source_extension(TableSourceExtensionKind kind) noexcept {
    const auto extensions = table_source_extension_descriptors();
    const auto found = std::ranges::find(extensions, kind, &TableSourceExtensionDescriptor::kind);
    return found == extensions.end() ? nullptr : &*found;
}

std::span<const TableColumnEnumerationDescriptor> table_column_enumeration_descriptors() noexcept {
    static constexpr std::array alignment{
        TableColumnEnumerationMember{"Left", 0}, TableColumnEnumerationMember{"Center", 1},
        TableColumnEnumerationMember{"Right", 2}, TableColumnEnumerationMember{"Auto", 4}};
    static constexpr std::array edit_modes{
        TableColumnEnumerationMember{"Directly", 0}, TableColumnEnumerationMember{"Enter", 1},
        TableColumnEnumerationMember{"EnterOnInput", 2}, TableColumnEnumerationMember{"Auto", 3}};
    static constexpr std::array size_change_modes{
        TableColumnEnumerationMember{"Change", 0}, TableColumnEnumerationMember{"DontChange", 1}};
    static const std::array descriptors{
        TableColumnEnumerationDescriptor{"EditMode", u8"РежимРедактирования",
            &TableColumn::edit_mode, "ColumnEditMode", u8"РежимРедактированияКолонки", "Enter", edit_modes, 47,
            TableColumnLegacyEnumerationProjection{25, 2}},
        TableColumnEnumerationDescriptor{"HorizontalAlignInColumn", u8"ГоризонтальноеПоложениеВКолонке",
            &TableColumn::horizontal_align_in_column, "HorizontalAlign", u8"ГоризонтальноеПоложение", "Auto", alignment, 28},
        TableColumnEnumerationDescriptor{"HeaderHorizontalAlign", u8"ГоризонтальноеПоложениеВШапке",
            &TableColumn::header_horizontal_align, "HorizontalAlign", u8"ГоризонтальноеПоложение", "Left", std::span{alignment}.first(3), 27},
        TableColumnEnumerationDescriptor{"FooterHorizontalAlign", u8"ГоризонтальноеПоложениеВПодвале",
            &TableColumn::footer_horizontal_align, "HorizontalAlign", u8"ГоризонтальноеПоложение", "Left", std::span{alignment}.first(3), 29},
        TableColumnEnumerationDescriptor{"SizeChange", u8"ИзменениеРазмера",
            &TableColumn::size_change, "ColumnSizeChange", u8"ИзменениеРазмераКолонки", "Change", size_change_modes, 33,
            std::nullopt, "DontChange"}};
    return descriptors;
}

std::span<const TableColumnBooleanDescriptor> table_column_boolean_descriptors() noexcept {
    static constexpr std::array descriptors{
        TableColumnBooleanDescriptor{"Visible", u8"Видимость", &TableColumn::visible, true, 0x400U, false},
        TableColumnBooleanDescriptor{"ChangeVisible", u8"ИзменятьВидимость", &TableColumn::change_visible, true, 0x40000U, true},
        TableColumnBooleanDescriptor{"Enabled", u8"Доступность", &TableColumn::enabled, true, 0x200U, false},
        TableColumnBooleanDescriptor{"AutoMarkIncomplete", u8"АвтоОтметкаНезаполненного", &TableColumn::auto_mark_incomplete, false, 0x80000U, false},
        TableColumnBooleanDescriptor{"ChangeSetting", u8"ИзменятьНастройку", &TableColumn::change_setting, true, 0x400000U, false},
        TableColumnBooleanDescriptor{"AutoCellHeight", u8"АвтоВысотаЯчейки", &TableColumn::auto_cell_height, false, 0x100000U, false},
        TableColumnBooleanDescriptor{"MarkNegatives", u8"ВыделятьОтрицательные", &TableColumn::mark_negatives, false, 0x8000U, false},
        TableColumnBooleanDescriptor{"Hyperlink", u8"Гиперссылка", &TableColumn::hyperlink, false, 0x200000U, false},
        TableColumnBooleanDescriptor{"ShowHierarchy", u8"ОтображатьИерархию", &TableColumn::show_hierarchy, false, 0x1U, false},
        TableColumnBooleanDescriptor{"SkipOnInput", u8"ПропускатьПриВводе", &TableColumn::skip_on_input, false, 0x10000U, false},
        TableColumnBooleanDescriptor{"CheckBoxThreeState", u8"ТриСостоянияФлажка", &TableColumn::check_box_three_state, false, 0x8U, false},
        TableColumnBooleanDescriptor{"ReadOnly", u8"ТолькоПросмотр", &TableColumn::read_only, false, 0x2U, false},
        TableColumnBooleanDescriptor{"ChangePosition", u8"ИзменятьПозицию", &TableColumn::change_position, true, 0x800000U, false},
        TableColumnBooleanDescriptor{"AdditionalMark", u8"Дополнительная пометка", &TableColumn::additional_mark, false, 0x4U, false, 13},
        TableColumnBooleanDescriptor{"ShowInHeader", u8"Отображать в шапке", &TableColumn::show_in_header, true, 0x800U, false, 26},
        TableColumnBooleanDescriptor{"ShowInFooter", u8"Отображать в подвале", &TableColumn::show_in_footer, true, 0x1000U, false, 27},
        TableColumnBooleanDescriptor{"ActivateByDefault", u8"Активизировать по умолчанию", &TableColumn::activate_by_default, false, 0x2000U, false, 35},
        TableColumnBooleanDescriptor{"ShowTotalsInFooter", u8"ОтображатьИтогиВПодвале", &TableColumn::show_totals_in_footer, false, std::nullopt},
    };
    return descriptors;
}

std::span<const TableColumnPresentationDescriptor> table_column_presentation_descriptors() noexcept {
    static constexpr std::array descriptors{
        TableColumnPresentationDescriptor{"CellHeight", u8"ВысотаЯчейки",
            TableColumnUnsignedField{&TableColumn::cell_height, TableColumn::default_cell_height, 42},
            ValueCodec::integer, u8"Число", 37},
        TableColumnPresentationDescriptor{"TextFont", u8"ШрифтТекста", &TableColumn::text_font, ValueCodec::font, u8"Шрифт", 22},
        TableColumnPresentationDescriptor{"HeaderFont", u8"ШрифтШапки", &TableColumn::header_font, ValueCodec::font, u8"Шрифт", 23},
        TableColumnPresentationDescriptor{"FooterFont", u8"ШрифтПодвала", &TableColumn::footer_font, ValueCodec::font, u8"Шрифт", 24},
        TableColumnPresentationDescriptor{"FooterText", u8"ТекстПодвала", &TableColumn::footer_text, ValueCodec::localized_string, u8"Строка", 2},
        TableColumnPresentationDescriptor{"FieldBackColor", u8"ЦветФонаПоля", &TableColumn::field_back_color, ValueCodec::color, u8"Цвет", 16},
        TableColumnPresentationDescriptor{"FieldTextColor", u8"ЦветТекстаПоля", &TableColumn::field_text_color, ValueCodec::color, u8"Цвет", 17},
        TableColumnPresentationDescriptor{"HeaderBackColor", u8"ЦветФонаШапки", &TableColumn::header_back_color, ValueCodec::color, u8"Цвет", 18},
        TableColumnPresentationDescriptor{"HeaderTextColor", u8"ЦветТекстаШапки", &TableColumn::header_text_color, ValueCodec::color, u8"Цвет", 19},
        TableColumnPresentationDescriptor{"FooterBackColor", u8"ЦветФонаПодвала", &TableColumn::footer_back_color, ValueCodec::color, u8"Цвет", 20},
        TableColumnPresentationDescriptor{"FooterTextColor", u8"ЦветТекстаПодвала", &TableColumn::footer_text_color, ValueCodec::color, u8"Цвет", 21},
        TableColumnPresentationDescriptor{"HeaderPicture", u8"КартинкаШапки", &TableColumn::header_picture, ValueCodec::picture, u8"Картинка", 10},
        TableColumnPresentationDescriptor{"RowsPictures", u8"КартинкиСтрок", &TableColumn::rows_pictures, ValueCodec::picture, u8"Картинка", 11},
        TableColumnPresentationDescriptor{"FooterPicture", u8"КартинкаПодвала", &TableColumn::footer_picture, ValueCodec::picture, u8"Картинка", 12},
    };
    return descriptors;
}

std::span<const PropertyDescriptor> table_source_property_descriptors(TableSourceExtensionKind kind) noexcept {
    if (const auto* descriptor = find_table_source_extension(kind); descriptor && descriptor->property_layout)
        return descriptor->property_layout->properties;
    static const std::array document_properties{
        PropertyDescriptor{PropertyId::from_name("EnablePeriodSetting"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::table, 0, "EnablePeriodSetting", "EnablePeriodSetting",
            u8"РазрешитьНастройкуПериода", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
            ApiAccess::read_write, VersionMask::all_supported, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::boolean, "true"}},
        [] { auto property = new_row_show_check; property.order = 1; return property; }(),
    };
    static constexpr std::array<std::string_view, 2> edit_modes{"InList", "InDialog"};
    static constexpr std::array<std::string_view, 3> folder_modes{"Items", "Folders", "FoldersAndItems"};
    static constexpr std::array<std::string_view, 2> autonumeration{"Auto", "DontUse"};
    static constexpr std::array<std::string_view, 3> slice_modes{"DontUse", "First", "Last"};
    static const auto catalog_properties = [] {
        std::array<PropertyDescriptor, 9> result{};
        struct Spec { std::string_view name; std::u8string_view russian; DefaultKind kind; std::string_view value; };
        constexpr std::array specs{
            Spec{"Tree", u8"Дерево", DefaultKind::boolean, "false"},
            Spec{"EditType", u8"СпособРедактирования", DefaultKind::enumeration, "ListEditMode.InDialog"},
            Spec{"HierarchicalView", u8"ИерархическийПросмотр", DefaultKind::boolean, "true"},
            Spec{"ChangeHierarchicalView", u8"ИзменятьИерархическийПросмотр", DefaultKind::boolean, "true"},
            Spec{"ViewFoldersAndItems", u8"ПросмотрГруппИЭлементов", DefaultKind::enumeration, "FoldersAndItemsUse.FoldersAndItems"},
            Spec{"ChangeCurrentParent", u8"ИзменятьТекущегоРодителя", DefaultKind::boolean, "true"},
            Spec{"ChangeEditingMode", u8"ИзменятьСпособРедактирования", DefaultKind::boolean, "false"},
            Spec{new_row_show_check.api_name, new_row_show_check.russian_name, new_row_show_check.default_value.kind,
                new_row_show_check.default_value.canonical},
            Spec{"Autonumeration", u8"Автонумерация", DefaultKind::enumeration, "AutonumerationInForm.Auto"}};
        for (std::size_t index = 0; index < specs.size(); ++index) {
            const auto& spec = specs[index];
            const bool boolean = spec.kind == DefaultKind::boolean;
            result[index] = {PropertyId::from_name(spec.name), DescriptorOwner::control,
                PropertySurface::control_payload, ControlKind::table, index, spec.name, spec.name,
                spec.russian, boolean ? u8"Булево" : u8"Перечисление", boolean ? ValueKind::boolean : ValueKind::enumeration,
                boolean ? ValueCodec::boolean : ValueCodec::enumeration, ApiAccess::read_write,
                VersionMask::platform_8_5, PersistenceClass::persisted_editable, StorageCodec::control_info,
                {spec.kind, spec.value}};
        }
        result[1].platform_type = u8"СпособРедактированияСписка";
        result[4].platform_type = u8"ИспользованиеГруппИЭлементов";
        result[7] = new_row_show_check;
        result[8].platform_type = u8"АвтонумерацияВФорме";
        result[1].enumeration_type = "ListEditMode"; result[1].enumeration_members = edit_modes;
        result[4].enumeration_type = "FoldersAndItemsUse"; result[4].enumeration_members = folder_modes;
        result[8].enumeration_type = "AutonumerationInForm"; result[8].enumeration_members = autonumeration;
        return result;
    }();
    static const auto tabular_section_properties = [] {
        std::array result{change_row_order, catalog_properties[7]};
        result[0].order = 0;
        result[0].default_value.canonical = "false";
        result[1].order = 1;
        return result;
    }();
    static const auto characteristic_type_properties = [] {
        auto result = catalog_properties;
        result[1].default_value.canonical = "ListEditMode.InList";
        result[6].default_value.canonical = "true";
        return result;
    }();
    static const auto accumulation_register_properties = [] {
        std::array result{catalog_properties[7], document_properties[0]};
        result[0].order = 0;
        result[1].order = 1;
        return result;
    }();
    static const auto information_register_properties = [] {
        std::array result{catalog_properties[1], catalog_properties[1], catalog_properties[6],
            accumulation_register_properties[0], accumulation_register_properties[1]};
        result[0].default_value.canonical = "ListEditMode.InList";
        auto& slice = result[1];
        slice.id = PropertyId::from_name("SelectSlice");
        slice.api_name = slice.xml_name = "SelectSlice";
        slice.russian_name = u8"ВыбиратьСрез";
        slice.platform_type = u8"ИспользованиеСреза";
        slice.default_value.canonical = "SliceUse.DontUse";
        slice.enumeration_type = "SliceUse";
        slice.enumeration_members = slice_modes;
        result[2].default_value.canonical = "true";
        for (std::size_t index = 0; index < result.size(); ++index) result[index].order = index;
        return result;
    }();
    static const auto exchange_properties = [] {
        std::array result{catalog_properties[1], catalog_properties[6], catalog_properties[7]};
        result[0].default_value.canonical = "ListEditMode.InList";
        result[1].default_value.canonical = "true";
        for (std::size_t index = 0; index < result.size(); ++index) result[index].order = index;
        return result;
    }();
    static const auto accounts_properties = [] {
        std::array result{catalog_properties[0], catalog_properties[1], catalog_properties[2], catalog_properties[3],
            catalog_properties[5], catalog_properties[6], catalog_properties[7]};
        result[1].default_value.canonical = "ListEditMode.InList";
        result[2].default_value.canonical = "false";
        result[5].default_value.canonical = "true";
        for (std::size_t index = 0; index < result.size(); ++index) result[index].order = index;
        return result;
    }();
    static const auto process_properties = [] {
        std::array result{exchange_properties[0], exchange_properties[1], exchange_properties[2], document_properties[0]};
        for (std::size_t index = 0; index < result.size(); ++index) result[index].order = index;
        return result;
    }();
    static const auto task_properties = [] {
        static constexpr std::array<std::string_view, 2> task_view_modes{"AllTasks", "ByPerformer"};
        std::array result{process_properties[0], process_properties[1], process_properties[2],
            source_setting(3, "TaskViewMode", u8"ОтображениеЗадач", "TaskListMode.AllTasks",
                "TaskListMode", task_view_modes, u8"РежимСпискаЗадач"),
            process_properties[3], catalog_properties[8]};
        result[4].order = 4;
        result[5].order = 5;
        return result;
    }();
    static constexpr std::array enum_properties{
        source_setting(0, "UseValueList", u8"Использовать список значений", "false"),
        new_row_show_check,
    };
    if (kind == TableSourceExtensionKind::document_list) return document_properties;
    if (kind == TableSourceExtensionKind::catalog_list) return catalog_properties;
    if (kind == TableSourceExtensionKind::characteristic_type_list) return characteristic_type_properties;
    if (kind == TableSourceExtensionKind::tabular_section) return tabular_section_properties;
    if (kind == TableSourceExtensionKind::information_register_list) return information_register_properties;
    if (kind == TableSourceExtensionKind::accumulation_register_list) return accumulation_register_properties;
    if (kind == TableSourceExtensionKind::accounting_register_list || kind == TableSourceExtensionKind::calculation_register_list)
        return accumulation_register_properties;
    if (kind == TableSourceExtensionKind::exchange_plan_list || kind == TableSourceExtensionKind::calculation_type_list)
        return exchange_properties;
    if (kind == TableSourceExtensionKind::chart_of_accounts_list) return accounts_properties;
    if (kind == TableSourceExtensionKind::business_process_list) return process_properties;
    if (kind == TableSourceExtensionKind::task_list) return task_properties;
    if (kind == TableSourceExtensionKind::enum_list) return enum_properties;
    return {};
}

std::span<const PropertyDescriptor> input_field_extension_property_descriptors(InputFieldExtensionKind kind) noexcept {
    static const std::array type_description_properties{
        PropertyDescriptor{PropertyId::from_name("EnableDomain"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::input_field, 0, "EnableDomain", "EnableDomain",
            u8"Разрешить описание типов", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
            ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::boolean, "true"}},
        PropertyDescriptor{PropertyId::from_name("LikeTree"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::input_field, 1, "LikeTree", "LikeTree",
            u8"В виде дерева", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
            ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::boolean, "false"}},
    };
    static const std::array system_enumeration_properties{
        PropertyDescriptor{PropertyId::from_name("AvailableValues"), DescriptorOwner::control,
            PropertySurface::control_payload, ControlKind::input_field, 0, "AvailableValues", "AvailableValues",
            u8"ДоступныеЗначения", u8"СписокЗначений", ValueKind::collection, ValueCodec::typed_value,
            ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::control_info, {DefaultKind::empty_value_list, {}}},
    };
    if (kind == InputFieldExtensionKind::type_description) return type_description_properties;
    if (kind == InputFieldExtensionKind::system_enumeration) return system_enumeration_properties;
    static constexpr std::array<std::string_view, 3> folder_modes{"Items", "Folders", "FoldersAndItems"};
    static const auto properties = [] {
        std::array<PropertyDescriptor, 3> result{
            PropertyDescriptor{PropertyId::from_name("QuickChoice"), DescriptorOwner::control,
                PropertySurface::control_payload, ControlKind::input_field, 0, "QuickChoice", "QuickChoice",
                u8"БыстрыйВыбор", u8"Булево", ValueKind::boolean, ValueCodec::boolean,
                ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
                StorageCodec::control_info, {DefaultKind::boolean, "false"}},
            PropertyDescriptor{PropertyId::from_name("ChoiceFoldersAndItems"), DescriptorOwner::control,
                PropertySurface::control_payload, ControlKind::input_field, 1, "ChoiceFoldersAndItems", "ChoiceFoldersAndItems",
                u8"ВыборГруппИЭлементов", u8"ИспользованиеГруппИЭлементов", ValueKind::enumeration, ValueCodec::enumeration,
                ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
                StorageCodec::control_info, {DefaultKind::enumeration, "FoldersAndItemsUse.FoldersAndItems"}},
            PropertyDescriptor{PropertyId::from_name("ChoiceForm"), DescriptorOwner::control,
                PropertySurface::control_payload, ControlKind::input_field, 2, "ChoiceForm", "ChoiceForm",
                u8"ФормаВыбора", u8"УникальныйИдентификатор", ValueKind::identifier, ValueCodec::uuid,
                ApiAccess::read_write, VersionMask::platform_8_5, PersistenceClass::persisted_editable,
                StorageCodec::control_info, {DefaultKind::uuid, "00000000-0000-0000-0000-000000000000"}},
        };
        result[1].enumeration_type = "FoldersAndItemsUse";
        result[1].enumeration_members = folder_modes;
        return result;
    }();
    const auto descriptor = std::ranges::find(input_field_extensions, kind, &InputFieldExtensionDescriptor::kind);
    if (descriptor == std::end(input_field_extensions)) return {};
    if (descriptor->selection_generation) return properties;
    if (kind == InputFieldExtensionKind::enumeration) {
        static const auto enum_properties = [] {
            auto quick_choice = properties.front();
            quick_choice.default_value.canonical = "true";
            return std::array{quick_choice};
        }();
        return enum_properties;
    }
    if (descriptor->quick_choice_storage_slot) return std::span{properties}.first(1);
    if (descriptor->choice_form_only) {
        static const auto choice_form = [] {
            auto property = properties.back();
            property.order = 0;
            return std::array{property};
        }();
        return choice_form;
    }
    return {};
}

std::span<const EventDescriptor> table_source_event_descriptors(TableSourceExtensionKind kind) noexcept {
    static const std::array document_events{
        EventDescriptor{DescriptorOwner::control, ControlKind::table, 0, "BeforeSetDeletionMark", "BeforeSetDeletionMark",
            u8"ПередУстановкойПометкиУдаления", VersionMask::all_supported, PersistenceClass::persisted_editable,
            StorageCodec::event_record, "e1692cc2-605b-4535-84dd-28440238746c", 10000U},
        EventDescriptor{DescriptorOwner::control, ControlKind::table, 1, "BeforePosting", "BeforePosting",
            u8"ПередПроведением", VersionMask::all_supported, PersistenceClass::persisted_editable,
            StorageCodec::event_record, "e1692cc2-605b-4535-84dd-28440238746c", 10001U},
        EventDescriptor{DescriptorOwner::control, ControlKind::table, 2, "BeforeUndoPosting", "BeforeUndoPosting",
            u8"ПередОтменойПроведения", VersionMask::all_supported, PersistenceClass::persisted_editable,
            StorageCodec::event_record, "e1692cc2-605b-4535-84dd-28440238746c", 10002U},
        EventDescriptor{DescriptorOwner::control, ControlKind::table, 3, "BeforeDateChange", "BeforeDateChange",
            u8"ПередИзменениемДаты", VersionMask::all_supported, PersistenceClass::persisted_editable,
            StorageCodec::event_record, "e1692cc2-605b-4535-84dd-28440238746c", 10003U},
    };
    static const std::array catalog_events{
        EventDescriptor{DescriptorOwner::control, ControlKind::table, 0, "BeforeParentChange", "BeforeParentChange",
            u8"ПередИзменениемРодителя", VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::event_record, "e1692cc2-605b-4535-84dd-28440238746c", 10000U},
        EventDescriptor{DescriptorOwner::control, ControlKind::table, 1, "BeforeSetDeletionMark", "BeforeSetDeletionMark",
            u8"ПередУстановкойПометкиУдаления", VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::event_record, "e1692cc2-605b-4535-84dd-28440238746c", 10001U},
        EventDescriptor{DescriptorOwner::control, ControlKind::table, 2, "BeforeExpand", "BeforeExpand",
            u8"ПередРазворачиванием", VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::event_record, "e1692cc2-605b-4535-84dd-28440238746c", 10002U},
        EventDescriptor{DescriptorOwner::control, ControlKind::table, 3, "BeforeCollapse", "BeforeCollapse",
            u8"ПередСворачиванием", VersionMask::platform_8_5, PersistenceClass::persisted_editable,
            StorageCodec::event_record, "e1692cc2-605b-4535-84dd-28440238746c", 10003U},
    };
    if (kind == TableSourceExtensionKind::document_list) return document_events;
    if (kind == TableSourceExtensionKind::catalog_list || kind == TableSourceExtensionKind::chart_of_accounts_list)
        return catalog_events;
    if (kind == TableSourceExtensionKind::exchange_plan_list ||
        kind == TableSourceExtensionKind::calculation_type_list || kind == TableSourceExtensionKind::business_process_list ||
        kind == TableSourceExtensionKind::task_list) return std::span{document_events}.first(1);
    return {};
}

const PropertyDescriptor* find_property(const ControlNode& control, std::string_view name) noexcept {
    if (const auto* input = std::get_if<InputFieldPayload>(&control.payload);
        input && has_input_field_extension(input->extensions, InputFieldExtensionKind::catalog)) {
        const auto descriptors = input_field_extension_property_descriptors(InputFieldExtensionKind::catalog);
        const auto found = std::ranges::find(descriptors, name, &PropertyDescriptor::api_name);
        if (found != descriptors.end()) return &*found;
    }
    if (control.kind() == ControlKind::table) {
        if (const auto* table = std::get_if<TablePayload>(&control.payload); table && table->source_extension) {
            const auto descriptors = table_source_property_descriptors(*table->source_extension);
            const auto found = std::ranges::find(descriptors, name, &PropertyDescriptor::api_name);
            if (found != descriptors.end()) return &*found;
            if (name == detail::table_change_row_order) return nullptr;
        }
    }
    return find_property(control.kind(), name);
}

const PropertyDescriptor* find_property(const ControlNode& control, PropertyId id) noexcept {
    if (const auto* input = std::get_if<InputFieldPayload>(&control.payload);
        input && has_input_field_extension(input->extensions, InputFieldExtensionKind::catalog)) {
        const auto descriptors = input_field_extension_property_descriptors(InputFieldExtensionKind::catalog);
        const auto found = std::ranges::find(descriptors, id, &PropertyDescriptor::id);
        if (found != descriptors.end()) return &*found;
    }
    if (control.kind() == ControlKind::table) {
        if (const auto* table = std::get_if<TablePayload>(&control.payload); table && table->source_extension) {
            const auto descriptors = table_source_property_descriptors(*table->source_extension);
            const auto found = std::ranges::find(descriptors, id, &PropertyDescriptor::id);
            if (found != descriptors.end()) return &*found;
            if (id == change_row_order.id) return nullptr;
        }
    }
    return find_property(control.kind(), id);
}

std::span<const EventDescriptor> table_event_descriptors(TableEventRecord record) noexcept {
    const auto events = event_descriptors(ControlKind::table);
    const auto first_source = std::ranges::find(events, "BeforeExpand", &EventDescriptor::api_name);
    const auto grid_count = static_cast<std::size_t>(first_source - events.begin());
    return record == TableEventRecord::grid ? events.first(grid_count) : events.subspan(grid_count);
}

const EventDescriptor* find_event(const ControlNode& control, std::string_view name) noexcept {
    if (control.kind() == ControlKind::table) {
        if (const auto* table = std::get_if<TablePayload>(&control.payload); table && table->source_extension) {
            const auto descriptors = table_source_event_descriptors(*table->source_extension);
            const auto found = std::ranges::find(descriptors, name, &EventDescriptor::api_name);
            if (found != descriptors.end()) return &*found;
            const auto grid_events = table_event_descriptors(TableEventRecord::grid);
            const auto grid = std::ranges::find(grid_events, name, &EventDescriptor::api_name);
            return grid == grid_events.end() ? nullptr : &*grid;
        }
    }
    return find_event(control.kind(), name);
}

const PropertyDescriptor* find_form_property(PropertyId id) noexcept {
    return Metamodel::instance().form_property(id);
}

const PropertyDescriptor* find_form_extension_property(FormExtensionKind kind, std::string_view name) noexcept {
    return Metamodel::instance().form_extension_property(kind, name);
}

const PropertyDescriptor* find_form_extension_property(FormExtensionKind kind, PropertyId id) noexcept {
    return Metamodel::instance().form_extension_property(kind, id);
}

const EventDescriptor* find_event(ControlKind kind, std::string_view name) noexcept {
    return Metamodel::instance().event(kind, name);
}

const EventDescriptor* find_form_event(std::string_view name) noexcept {
    return Metamodel::instance().form_event(name);
}

const MetamodelCoverage& metamodel_coverage() noexcept {
    return Metamodel::instance().coverage();
}

std::string_view classification_name(ClassificationStatus status) noexcept {
    switch (status) {
        case ClassificationStatus::platform_resource_backed:
            return "platform-resource-backed";
        case ClassificationStatus::corpus_xsd_resource_correlated:
            return "corpus-xsd-resource-correlated";
        case ClassificationStatus::corpus_xsd_correlated:
            return "corpus-xsd-correlated";
        case ClassificationStatus::platform_ui_guid_table_backed:
            return "platform-ui-guid-table-backed";
        case ClassificationStatus::platform_resource_backed_windows_oracle_pending:
            return "platform-resource-backed-windows-oracle-pending";
        case ClassificationStatus::binary_guid_corpus_xsd_correlated:
            return "binary-guid-corpus-xsd-correlated";
        case ClassificationStatus::windows_harness_required:
            return "windows-harness-required";
    }
    return "unknown";
}

std::string_view persistence_name(PersistenceClass classification) noexcept {
    switch (classification) {
        case PersistenceClass::unclassified:
            return "unclassified";
        case PersistenceClass::persisted_editable:
            return "persisted-editable";
        case PersistenceClass::persisted_readonly:
            return "persisted-readonly";
        case PersistenceClass::runtime_only:
            return "runtime-only";
        case PersistenceClass::version_specific:
            return "version-specific";
        case PersistenceClass::unsupported_by_platform:
            return "unsupported-by-platform";
    }
    return "unclassified";
}

std::string_view storage_codec_name(StorageCodec codec) noexcept {
    switch (codec) {
        case StorageCodec::unclassified:
            return "unclassified";
        case StorageCodec::none:
            return "none";
        case StorageCodec::root_record:
            return "root-record";
        case StorageCodec::control_base:
            return "control-base";
        case StorageCodec::control_info:
            return "control-info";
        case StorageCodec::position_record:
            return "position-record";
        case StorageCodec::binding_record:
            return "binding-record";
        case StorageCodec::event_record:
            return "event-record";
        case StorageCodec::value_record:
            return "value-record";
        case StorageCodec::collection_record:
            return "collection-record";
        case StorageCodec::picture_record:
            return "picture-record";
        case StorageCodec::active_x_state:
            return "active-x-state";
    }
    return "unclassified";
}

std::string_view value_kind_name(ValueKind kind) noexcept {
    switch (kind) {
        case ValueKind::unknown:
            return "unknown";
        case ValueKind::boolean:
            return "boolean";
        case ValueKind::number:
            return "number";
        case ValueKind::string:
            return "string";
        case ValueKind::date_time:
            return "date-time";
        case ValueKind::picture:
            return "picture";
        case ValueKind::color:
            return "color";
        case ValueKind::font:
            return "font";
        case ValueKind::border:
            return "border";
        case ValueKind::shortcut:
            return "shortcut";
        case ValueKind::binary:
            return "binary";
        case ValueKind::identifier:
            return "identifier";
        case ValueKind::collection:
            return "collection";
        case ValueKind::enumeration:
            return "enumeration";
        case ValueKind::object:
            return "object";
        case ValueKind::variant:
            return "variant";
    }
    return "unknown";
}

std::string_view value_codec_name(ValueCodec codec) noexcept {
    switch (codec) {
        case ValueCodec::command_bar_buttons:
            return "command-bar-buttons";
        case ValueCodec::owned_panel:
            return "owned-panel";
        case ValueCodec::form_controls:
            return "form-controls";
        case ValueCodec::panel_pages:
            return "panel-pages";
        case ValueCodec::value_list_reference:
            return "value-list-reference";
        case ValueCodec::value_list_item_reference:
            return "value-list-item-reference";
        case ValueCodec::table_columns:
            return "table-columns";
        case ValueCodec::dendrogram_items:
            return "dendrogram-items";
        case ValueCodec::dendrogram_links:
            return "dendrogram-links";
        case ValueCodec::unclassified:
            return "unclassified";
        case ValueCodec::boolean:
            return "boolean";
        case ValueCodec::integer:
            return "integer";
        case ValueCodec::integer32:
            return "integer32";
        case ValueCodec::unsigned32:
            return "unsigned32";
        case ValueCodec::decimal:
            return "decimal";
        case ValueCodec::typed_value:
            return "typed-value";
        case ValueCodec::runtime_value:
            return "runtime-value";
        case ValueCodec::string:
            return "string";
        case ValueCodec::localized_text:
            return "localized-text";
        case ValueCodec::localized_string:
            return "localized-string";
        case ValueCodec::formatted_string:
            return "formatted-string";
        case ValueCodec::shortcut:
            return "shortcut";
        case ValueCodec::date:
            return "date";
        case ValueCodec::uuid:
            return "uuid";
        case ValueCodec::style:
            return "style";
        case ValueCodec::composite_id:
            return "composite-id";
        case ValueCodec::type_domain:
            return "type-domain";
        case ValueCodec::enumeration:
            return "enumeration";
        case ValueCodec::line:
            return "line";
        case ValueCodec::border:
            return "border";
        case ValueCodec::color:
            return "color";
        case ValueCodec::font:
            return "font";
        case ValueCodec::picture:
            return "picture";
        case ValueCodec::action_source_reference:
            return "action-source-reference";
        case ValueCodec::context_menu_reference:
            return "context-menu-reference";
        case ValueCodec::chart_series_reference:
            return "chart-series-reference";
        case ValueCodec::chart_point_reference:
            return "chart-point-reference";
        case ValueCodec::calendar_selected_dates: return "calendar-selected-dates";
        case ValueCodec::chart_series_collection:
            return "chart-series-collection";
        case ValueCodec::chart_points_collection:
            return "chart-points-collection";
        case ValueCodec::chart_gauge_quality_bands:
            return "chart-gauge-quality-bands";
        case ValueCodec::chart_plot_area: return "chart-plot-area";
        case ValueCodec::chart_title_area: return "chart-title-area";
        case ValueCodec::chart_legend_area: return "chart-legend-area";
        case ValueCodec::chart_trendlines: return "chart-trendlines";
        case ValueCodec::chart_equation_area: return "chart-equation-area";
        case ValueCodec::control_reference:
            return "control-reference";
        case ValueCodec::page_reference:
            return "page-reference";
        case ValueCodec::form_reference:
            return "form-reference";
        case ValueCodec::attribute_reference:
            return "attribute-reference";
        case ValueCodec::command_reference:
            return "command-reference";
    }
    return "unclassified";
}

std::span<const ShortcutKeyDescriptor> shortcut_key_descriptors() noexcept {
    return shortcut_keys;
}

const ShortcutKeyDescriptor* find_shortcut_key(std::string_view name) noexcept {
    const auto found = std::ranges::find(shortcut_keys, name, &ShortcutKeyDescriptor::name);
    return found == shortcut_keys.end() ? nullptr : &*found;
}

std::span<const NamedColorDescriptor> named_colors() noexcept {
    static constexpr std::array colors{
        NamedColorDescriptor{"WebColors.AliceBlue", u8"WebЦвета.АкварельноСиний", 2, 1},
        NamedColorDescriptor{"WebColors.AntiqueWhite", u8"WebЦвета.АнтикБелый", 2, 2},
        NamedColorDescriptor{"WebColors.Aqua", u8"WebЦвета.ЦианАкварельный", 2, 3},
        NamedColorDescriptor{"WebColors.Aquamarine", u8"WebЦвета.Аквамарин", 2, 4},
        NamedColorDescriptor{"WebColors.Azure", u8"WebЦвета.Лазурный", 2, 5},
        NamedColorDescriptor{"WebColors.Beige", u8"WebЦвета.Бежевый", 2, 6},
        NamedColorDescriptor{"WebColors.Bisque", u8"WebЦвета.СветлоКоричневый", 2, 7},
        NamedColorDescriptor{"WebColors.Black", u8"WebЦвета.Черный", 2, 8},
        NamedColorDescriptor{"WebColors.BlanchedAlmond", u8"WebЦвета.БледноМиндальный", 2, 9},
        NamedColorDescriptor{"WebColors.Blue", u8"WebЦвета.Синий", 2, 10},
        NamedColorDescriptor{"WebColors.BlueViolet", u8"WebЦвета.СинеФиолетовый", 2, 11},
        NamedColorDescriptor{"WebColors.Brown", u8"WebЦвета.Коричневый", 2, 12},
        NamedColorDescriptor{"WebColors.BurlyWood", u8"WebЦвета.Древесный", 2, 13},
        NamedColorDescriptor{"WebColors.CadetBlue", u8"WebЦвета.СероСиний", 2, 14},
        NamedColorDescriptor{"WebColors.Chartreuse", u8"WebЦвета.ЗеленоватоЖелтый", 2, 15},
        NamedColorDescriptor{"WebColors.Chocolate", u8"WebЦвета.Шоколадный", 2, 16},
        NamedColorDescriptor{"WebColors.Coral", u8"WebЦвета.Коралловый", 2, 17},
        NamedColorDescriptor{"WebColors.CornFlowerBlue", u8"WebЦвета.Васильковый", 2, 18},
        NamedColorDescriptor{"WebColors.CornSilk", u8"WebЦвета.ШелковыйОттенок", 2, 19},
        NamedColorDescriptor{"WebColors.Cream", u8"WebЦвета.Кремовый", 2, 20},
        NamedColorDescriptor{"WebColors.Crimson", u8"WebЦвета.Малиновый", 2, 21},
        NamedColorDescriptor{"WebColors.Cyan", u8"WebЦвета.Циан", 2, 22},
        NamedColorDescriptor{"WebColors.DarkBlue", u8"WebЦвета.ТемноСиний", 2, 23},
        NamedColorDescriptor{"WebColors.DarkCyan", u8"WebЦвета.ЦианТемный", 2, 24},
        NamedColorDescriptor{"WebColors.DarkGoldenRod", u8"WebЦвета.ТемноЗолотистый", 2, 25},
        NamedColorDescriptor{"WebColors.DarkGray", u8"WebЦвета.ТемноСерый", 2, 26},
        NamedColorDescriptor{"WebColors.DarkGreen", u8"WebЦвета.ТемноЗеленый", 2, 27},
        NamedColorDescriptor{"WebColors.DarkKhaki", u8"WebЦвета.ХакиТемный", 2, 28},
        NamedColorDescriptor{"WebColors.DarkMagenta", u8"WebЦвета.ФуксинТемный", 2, 29},
        NamedColorDescriptor{"WebColors.DarkOliveGreen", u8"WebЦвета.ТемноОливковоЗеленый", 2, 30},
        NamedColorDescriptor{"WebColors.DarkOrange", u8"WebЦвета.ТемноОранжевый", 2, 31},
        NamedColorDescriptor{"WebColors.DarkOrchid", u8"WebЦвета.ОрхидеяТемный", 2, 32},
        NamedColorDescriptor{"WebColors.DarkRed", u8"WebЦвета.ТемноКрасный", 2, 33},
        NamedColorDescriptor{"WebColors.DarkSalmon", u8"WebЦвета.ЛососьТемный", 2, 34},
        NamedColorDescriptor{"WebColors.DarkSeaGreen", u8"WebЦвета.ЦветМорскойВолныТемный", 2, 35},
        NamedColorDescriptor{"WebColors.DarkSlateBlue", u8"WebЦвета.ТемноГрифельноСиний", 2, 36},
        NamedColorDescriptor{"WebColors.DarkSlateGray", u8"WebЦвета.ТемноГрифельноСерый", 2, 37},
        NamedColorDescriptor{"WebColors.DarkTurquoise", u8"WebЦвета.ТемноБирюзовый", 2, 38},
        NamedColorDescriptor{"WebColors.DarkViolet", u8"WebЦвета.ТемноФиолетовый", 2, 39},
        NamedColorDescriptor{"WebColors.DeepPink", u8"WebЦвета.НасыщенноРозовый", 2, 40},
        NamedColorDescriptor{"WebColors.DeepSkyBlue", u8"WebЦвета.НасыщенноНебесноГолубой", 2, 41},
        NamedColorDescriptor{"WebColors.DimGray", u8"WebЦвета.ТусклоСерый", 2, 42},
        NamedColorDescriptor{"WebColors.DodgerBlue", u8"WebЦвета.СинеСерый", 2, 43},
        NamedColorDescriptor{"WebColors.FireBrick", u8"WebЦвета.Кирпичный", 2, 44},
        NamedColorDescriptor{"WebColors.FloralWhite", u8"WebЦвета.ЦветокБелый", 2, 45},
        NamedColorDescriptor{"WebColors.ForestGreen", u8"WebЦвета.ЗеленыйЛес", 2, 46},
        NamedColorDescriptor{"WebColors.Fuchsia", u8"WebЦвета.Фуксия", 2, 47},
        NamedColorDescriptor{"WebColors.Gainsboro", u8"WebЦвета.СеребристоСерый", 2, 48},
        NamedColorDescriptor{"WebColors.GhostWhite", u8"WebЦвета.ПризрачноБелый", 2, 49},
        NamedColorDescriptor{"WebColors.Gold", u8"WebЦвета.Золотой", 2, 50},
        NamedColorDescriptor{"WebColors.Goldenrod", u8"WebЦвета.Золотистый", 2, 51},
        NamedColorDescriptor{"WebColors.Gray", u8"WebЦвета.Серый", 2, 52},
        NamedColorDescriptor{"WebColors.Green", u8"WebЦвета.Зеленый", 2, 53},
        NamedColorDescriptor{"WebColors.GreenYellow", u8"WebЦвета.ЗеленоЖелтый", 2, 54},
        NamedColorDescriptor{"WebColors.HoneyDew", u8"WebЦвета.Роса", 2, 55},
        NamedColorDescriptor{"WebColors.HotPink", u8"WebЦвета.ТеплоРозовый", 2, 56},
        NamedColorDescriptor{"WebColors.IndianRed", u8"WebЦвета.Киноварь", 2, 57},
        NamedColorDescriptor{"WebColors.Indigo", u8"WebЦвета.Индиго", 2, 58},
        NamedColorDescriptor{"WebColors.Ivory", u8"WebЦвета.СлоноваяКость", 2, 59},
        NamedColorDescriptor{"WebColors.Khaki", u8"WebЦвета.Хаки", 2, 60},
        NamedColorDescriptor{"WebColors.Lavender", u8"WebЦвета.БледноЛиловый", 2, 61},
        NamedColorDescriptor{"WebColors.LavenderBlush", u8"WebЦвета.ГолубойСКраснымОттенком", 2, 62},
        NamedColorDescriptor{"WebColors.LawnGreen", u8"WebЦвета.ЗеленаяЛужайка", 2, 63},
        NamedColorDescriptor{"WebColors.LemonChiffon", u8"WebЦвета.Лимонный", 2, 64},
        NamedColorDescriptor{"WebColors.LightBlue", u8"WebЦвета.Голубой", 2, 65},
        NamedColorDescriptor{"WebColors.LightCoral", u8"WebЦвета.СветлоКоралловый", 2, 66},
        NamedColorDescriptor{"WebColors.LightCyan", u8"WebЦвета.ЦианСветлый", 2, 67},
        NamedColorDescriptor{"WebColors.LightGoldenRod", u8"WebЦвета.СветлоЗолотистый", 2, 68},
        NamedColorDescriptor{"WebColors.LightGoldenRodYellow", u8"WebЦвета.СветлоЖелтыйЗолотистый", 2, 69},
        NamedColorDescriptor{"WebColors.LightGray", u8"WebЦвета.СветлоСерый", 2, 71},
        NamedColorDescriptor{"WebColors.LightGreen", u8"WebЦвета.СветлоЗеленый", 2, 70},
        NamedColorDescriptor{"WebColors.LightPink", u8"WebЦвета.СветлоРозовый", 2, 72},
        NamedColorDescriptor{"WebColors.LightSalmon", u8"WebЦвета.ЛососьСветлый", 2, 73},
        NamedColorDescriptor{"WebColors.LightSeaGreen", u8"WebЦвета.ЦветМорскойВолныСветлый", 2, 74},
        NamedColorDescriptor{"WebColors.LightSkyBlue", u8"WebЦвета.СветлоНебесноГолубой", 2, 75},
        NamedColorDescriptor{"WebColors.LightSlateBlue", u8"WebЦвета.СветлоГрифельноСиний", 2, 76},
        NamedColorDescriptor{"WebColors.LightSlateGray", u8"WebЦвета.СветлоГрифельноСерый", 2, 77},
        NamedColorDescriptor{"WebColors.LightSteelBlue", u8"WebЦвета.ГолубойСоСтальнымОттенком", 2, 78},
        NamedColorDescriptor{"WebColors.LightYellow", u8"WebЦвета.СветлоЖелтый", 2, 79},
        NamedColorDescriptor{"WebColors.Lime", u8"WebЦвета.ЗеленоватоЛимонный", 2, 80},
        NamedColorDescriptor{"WebColors.LimeGreen", u8"WebЦвета.ЛимонноЗеленый", 2, 81},
        NamedColorDescriptor{"WebColors.Linen", u8"WebЦвета.Льняной", 2, 82},
        NamedColorDescriptor{"WebColors.Magenta", u8"WebЦвета.Фуксин", 2, 83},
        NamedColorDescriptor{"WebColors.Maroon", u8"WebЦвета.ТемноБордовый", 2, 84},
        NamedColorDescriptor{"WebColors.MediumAquaMarine", u8"WebЦвета.НейтральноАквамариновый", 2, 85},
        NamedColorDescriptor{"WebColors.MediumBlue", u8"WebЦвета.НейтральноСиний", 2, 86},
        NamedColorDescriptor{"WebColors.MediumGray", u8"WebЦвета.НейтральноСерый", 2, 87},
        NamedColorDescriptor{"WebColors.MediumGreen", u8"WebЦвета.НейтральноЗеленый", 2, 88},
        NamedColorDescriptor{"WebColors.MediumOrchid", u8"WebЦвета.ОрхидеяНейтральный", 2, 89},
        NamedColorDescriptor{"WebColors.MediumPurple", u8"WebЦвета.НейтральноПурпурный", 2, 90},
        NamedColorDescriptor{"WebColors.MediumSeaGreen", u8"WebЦвета.ЦветМорскойВолныНейтральный", 2, 91},
        NamedColorDescriptor{"WebColors.MediumSlateBlue", u8"WebЦвета.НейтральноГрифельноСиний", 2, 92},
        NamedColorDescriptor{"WebColors.MediumSpringGreen", u8"WebЦвета.НейтральноВесеннеЗеленый", 2, 93},
        NamedColorDescriptor{"WebColors.MediumTurquoise", u8"WebЦвета.НейтральноБирюзовый", 2, 94},
        NamedColorDescriptor{"WebColors.MediumVioletRed", u8"WebЦвета.НейтральноФиолетовоКрасный", 2, 95},
        NamedColorDescriptor{"WebColors.MidnightBlue", u8"WebЦвета.ПолночноСиний", 2, 96},
        NamedColorDescriptor{"WebColors.MintCream", u8"WebЦвета.МятныйКрем", 2, 97},
        NamedColorDescriptor{"WebColors.MistyRose", u8"WebЦвета.ТусклоРозовый", 2, 98},
        NamedColorDescriptor{"WebColors.Moccasin", u8"WebЦвета.ЗамшаСветлый", 2, 99},
        NamedColorDescriptor{"WebColors.NavajoWhite", u8"WebЦвета.НавахоБелый", 2, 100},
        NamedColorDescriptor{"WebColors.Navy", u8"WebЦвета.Ультрамарин", 2, 101},
        NamedColorDescriptor{"WebColors.OldLace", u8"WebЦвета.СтароеКружево", 2, 102},
        NamedColorDescriptor{"WebColors.Olive", u8"WebЦвета.Оливковый", 2, 103},
        NamedColorDescriptor{"WebColors.Olivedrab", u8"WebЦвета.ТусклоОливковый", 2, 104},
        NamedColorDescriptor{"WebColors.Orange", u8"WebЦвета.Оранжевый", 2, 105},
        NamedColorDescriptor{"WebColors.OrangeRed", u8"WebЦвета.ОранжевоКрасный", 2, 106},
        NamedColorDescriptor{"WebColors.Orchid", u8"WebЦвета.Орхидея", 2, 107},
        NamedColorDescriptor{"WebColors.PaleGoldenrod", u8"WebЦвета.БледноЗолотистый", 2, 108},
        NamedColorDescriptor{"WebColors.PaleGreen", u8"WebЦвета.БледноЗеленый", 2, 109},
        NamedColorDescriptor{"WebColors.PaleTurquoise", u8"WebЦвета.БледноБирюзовый", 2, 110},
        NamedColorDescriptor{"WebColors.PaleVioletRed", u8"WebЦвета.БледноКрасноФиолетовый", 2, 111},
        NamedColorDescriptor{"WebColors.PapayaWhip", u8"WebЦвета.ТопленоеМолоко", 2, 112},
        NamedColorDescriptor{"WebColors.PeachPuff", u8"WebЦвета.Персиковый", 2, 113},
        NamedColorDescriptor{"WebColors.Peru", u8"WebЦвета.НейтральноКоричневый", 2, 114},
        NamedColorDescriptor{"WebColors.Pink", u8"WebЦвета.Розовый", 2, 115},
        NamedColorDescriptor{"WebColors.Plum", u8"WebЦвета.Сливовый", 2, 116},
        NamedColorDescriptor{"WebColors.PowderBlue", u8"WebЦвета.СинийСПороховымОттенком", 2, 117},
        NamedColorDescriptor{"WebColors.Purple", u8"WebЦвета.Пурпурный", 2, 118},
        NamedColorDescriptor{"WebColors.Red", u8"WebЦвета.Красный", 2, 119},
        NamedColorDescriptor{"WebColors.RosyBrown", u8"WebЦвета.РозовоКоричневый", 2, 120},
        NamedColorDescriptor{"WebColors.RoyalBlue", u8"WebЦвета.КоролевскиГолубой", 2, 121},
        NamedColorDescriptor{"WebColors.SaddleBrown", u8"WebЦвета.КожаноКоричневый", 2, 122},
        NamedColorDescriptor{"WebColors.Salmon", u8"WebЦвета.Лосось", 2, 123},
        NamedColorDescriptor{"WebColors.SandyBrown", u8"WebЦвета.ПесочноКоричневый", 2, 124},
        NamedColorDescriptor{"WebColors.SeaShell", u8"WebЦвета.Перламутровый", 2, 126},
        NamedColorDescriptor{"WebColors.Seagreen", u8"WebЦвета.ЦветМорскойВолны", 2, 125},
        NamedColorDescriptor{"WebColors.Sienna", u8"WebЦвета.Охра", 2, 127},
        NamedColorDescriptor{"WebColors.Silver", u8"WebЦвета.Серебряный", 2, 128},
        NamedColorDescriptor{"WebColors.SkyBlue", u8"WebЦвета.НебесноГолубой", 2, 129},
        NamedColorDescriptor{"WebColors.SlateBlue", u8"WebЦвета.ГрифельноСиний", 2, 130},
        NamedColorDescriptor{"WebColors.SlateGray", u8"WebЦвета.ГрифельноСерый", 2, 131},
        NamedColorDescriptor{"WebColors.Snow", u8"WebЦвета.Белоснежный", 2, 132},
        NamedColorDescriptor{"WebColors.SpringGreen", u8"WebЦвета.ВесеннеЗеленый", 2, 133},
        NamedColorDescriptor{"WebColors.SteelBlue", u8"WebЦвета.СинийСоСтальнымОттенком", 2, 134},
        NamedColorDescriptor{"WebColors.Tan", u8"WebЦвета.РыжеватоКоричневый", 2, 135},
        NamedColorDescriptor{"WebColors.Teal", u8"WebЦвета.ЦианНейтральный", 2, 136},
        NamedColorDescriptor{"WebColors.Thistle", u8"WebЦвета.БледноСиреневый", 2, 137},
        NamedColorDescriptor{"WebColors.Tomato", u8"WebЦвета.Томатный", 2, 138},
        NamedColorDescriptor{"WebColors.Turquoise", u8"WebЦвета.Бирюзовый", 2, 139},
        NamedColorDescriptor{"WebColors.Violet", u8"WebЦвета.Фиолетовый", 2, 140},
        NamedColorDescriptor{"WebColors.VioletRed", u8"WebЦвета.КрасноФиолетовый", 2, 141},
        NamedColorDescriptor{"WebColors.Wheat", u8"WebЦвета.Пшеничный", 2, 142},
        NamedColorDescriptor{"WebColors.White", u8"WebЦвета.Белый", 2, 143},
        NamedColorDescriptor{"WebColors.WhiteSmoke", u8"WebЦвета.ДымчатоБелый", 2, 144},
        NamedColorDescriptor{"WebColors.Yellow", u8"WebЦвета.Желтый", 2, 145},
        NamedColorDescriptor{"WebColors.YellowGreen", u8"WebЦвета.ЖелтоЗеленый", 2, 146},
        NamedColorDescriptor{"WindowsColors.ActiveBorder", u8"WindowsЦвета.ГраницаАктивногоОкна", 1, 10},
        NamedColorDescriptor{"WindowsColors.ActiveTitleBar", u8"WindowsЦвета.ЗаголовокАктивногоОкна", 1, 2},
        NamedColorDescriptor{"WindowsColors.ActiveTitleBarText", u8"WindowsЦвета.ТекстЗаголовкаАктивногоОкна", 1, 9},
        NamedColorDescriptor{"WindowsColors.ApplicationWorkspace", u8"WindowsЦвета.РабочаяОбластьПриложения", 1, 12},
        NamedColorDescriptor{"WindowsColors.ButtonDarkShadow", u8"WindowsЦвета.ТеньКнопкиТемная", 1, 21},
        NamedColorDescriptor{"WindowsColors.ButtonFace", u8"WindowsЦвета.Кнопка", 1, 15},
        NamedColorDescriptor{"WindowsColors.ButtonHighlight", u8"WindowsЦвета.КнопкаПодсвеченная", 1, 20},
        NamedColorDescriptor{"WindowsColors.ButtonLightShadow", u8"WindowsЦвета.ТеньКнопкиСветлая", 1, 22},
        NamedColorDescriptor{"WindowsColors.ButtonShadow", u8"WindowsЦвета.ТеньКнопки", 1, 16},
        NamedColorDescriptor{"WindowsColors.ButtonText", u8"WindowsЦвета.ТекстКнопки", 1, 18},
        NamedColorDescriptor{"WindowsColors.Desktop", u8"WindowsЦвета.РабочийСтол", 1, 1},
        NamedColorDescriptor{"WindowsColors.DisabledText", u8"WindowsЦвета.ТекстНедоступный", 1, 17},
        NamedColorDescriptor{"WindowsColors.Highlight", u8"WindowsЦвета.Подсвеченный", 1, 13},
        NamedColorDescriptor{"WindowsColors.HighlightText", u8"WindowsЦвета.ТекстПодсвеченный", 1, 14},
        NamedColorDescriptor{"WindowsColors.InactiveBorder", u8"WindowsЦвета.ГраницаНеактивногоОкна", 1, 11},
        NamedColorDescriptor{"WindowsColors.InactiveTitleBar", u8"WindowsЦвета.ЗаголовокНеактивногоОкна", 1, 3},
        NamedColorDescriptor{"WindowsColors.InactiveTitleBarText", u8"WindowsЦвета.ТекстЗаголовкаНеактивногоОкна", 1, 19},
        NamedColorDescriptor{"WindowsColors.MenuBar", u8"WindowsЦвета.СтрокаМеню", 1, 4},
        NamedColorDescriptor{"WindowsColors.MenuItemText", u8"WindowsЦвета.ТекстПунктаМеню", 1, 7},
        NamedColorDescriptor{"WindowsColors.ScrollBar", u8"WindowsЦвета.ПолосаПрокрутки", 1, 0},
        NamedColorDescriptor{"WindowsColors.ToolTip", u8"WindowsЦвета.Подсказка", 1, 24},
        NamedColorDescriptor{"WindowsColors.ToolTipText", u8"WindowsЦвета.ТекстПодсказки", 1, 23},
        NamedColorDescriptor{"WindowsColors.WindowBackground", u8"WindowsЦвета.ФонОкна", 1, 5},
        NamedColorDescriptor{"WindowsColors.WindowFrame", u8"WindowsЦвета.РамкаОкна", 1, 6},
        NamedColorDescriptor{"WindowsColors.WindowText", u8"WindowsЦвета.ТекстОкна", 1, 8},
        NamedColorDescriptor{"StyleColors.FormBackColor", u8"ЦветаСтиля.ЦветФонаФормы", 3, -1},
        NamedColorDescriptor{"StyleColors.FieldBackColor", u8"ЦветаСтиля.ЦветФонаПоля", 3, -10},
        NamedColorDescriptor{"StyleColors.FormTextColor", u8"ЦветаСтиля.ЦветТекстаФормы", 3, -3},
        NamedColorDescriptor{"StyleColors.ButtonTextColor", u8"ЦветаСтиля.ЦветТекстаКнопки", 3, -21},
        NamedColorDescriptor{"StyleColors.ButtonBackColor", u8"ЦветаСтиля.ЦветФонаКнопки", 3, -7},
        NamedColorDescriptor{"StyleColors.ButtonBorderColor", u8"ЦветаСтиля.ЦветРамкиКнопки", 3, -34},
        NamedColorDescriptor{"StyleColors.BorderColor", u8"ЦветаСтиля.ЦветРамки", 3, -22},
        NamedColorDescriptor{"StyleColors.SpecialTextColor", u8"ЦветаСтиля.ЦветОсобогоТекста", 3, -16},
        NamedColorDescriptor{"StyleColors.FieldSelectionBackColor", u8"ЦветаСтиля.ЦветФонаВыделенияПоля", 3, -14},
        NamedColorDescriptor{"StyleColors.FieldSelectedTextColor", u8"ЦветаСтиля.ЦветТекстаВыделенияПоля", 3, -15},
        NamedColorDescriptor{"StyleColors.FieldAlternativeBackColor", u8"ЦветаСтиля.АльтернативныйЦветФонаПоля", 3, -13},
        NamedColorDescriptor{"StyleColors.AccentColor", u8"ЦветаСтиля.ЦветАкцента", 3, -46},
        NamedColorDescriptor{"StyleColors.ToolTipTextColor", u8"ЦветаСтиля.ЦветТекстаПодсказки", 3, -24},
        NamedColorDescriptor{"StyleColors.ToolTipBackColor", u8"ЦветаСтиля.ЦветФонаПодсказки", 3, -23},
        NamedColorDescriptor{"StyleColors.NegativeTextColor", u8"ЦветаСтиля.ЦветОтрицательногоЧисла", 3, -17},
        NamedColorDescriptor{"StyleColors.FieldTextColor", u8"ЦветаСтиля.ЦветТекстаПоля", 3, -11},
        NamedColorDescriptor{"StyleColors.NavigationColor", u8"ЦветаСтиля.ЦветНавигации", 3, -42},
        NamedColorDescriptor{"StyleColors.AuxiliaryNavigationColor", u8"ЦветаСтиля.ЦветДополнительнойНавигации", 3, -43},
        NamedColorDescriptor{"StyleColors.TableFooterBackColor", u8"ЦветаСтиля.ЦветФонаПодвалаТаблицы", 3, -37},
        NamedColorDescriptor{"StyleColors.TableFooterTextColor", u8"ЦветаСтиля.ЦветТекстаПодвалаТаблицы", 3, -38},
        NamedColorDescriptor{"StyleColors.TableHeaderBackColor", u8"ЦветаСтиля.ЦветФонаШапкиТаблицы", 3, -35},
        NamedColorDescriptor{"StyleColors.TableHeaderTextColor", u8"ЦветаСтиля.ЦветТекстаШапкиТаблицы", 3, -36},
        NamedColorDescriptor{"StyleColors.ActivityColor", u8"ЦветаСтиля.ЦветАктивности", 3, -44},
        NamedColorDescriptor{"StyleColors.ReportLineColor", u8"ЦветаСтиля.ЦветЛинииОтчета", 3, -28},
        NamedColorDescriptor{"StyleColors.ReportHeaderBackColor", u8"ЦветаСтиля.ЦветФонаШапкиОтчета", 3, -25},
        NamedColorDescriptor{"StyleColors.ImportantColor", u8"ЦветаСтиля.ЦветВажного", 3, -47},
        NamedColorDescriptor{"StyleColors.ReportGroup1BackColor", u8"ЦветаСтиля.ЦветФонаГруппировкиОтчета1", 3, -26},
        NamedColorDescriptor{"StyleColors.ReportGroup2BackColor", u8"ЦветаСтиля.ЦветФонаГруппировкиОтчета2", 3, -27},
    };
    return colors;
}

const NamedColorDescriptor* find_named_color(std::string_view name) noexcept {
    const auto colors = named_colors();
    const auto found = std::ranges::find(colors, name, &NamedColorDescriptor::name);
    return found == colors.end() ? nullptr : &*found;
}

const NamedColorDescriptor* find_named_color(std::int32_t native_kind, std::int32_t native_id) noexcept {
    const auto colors = named_colors();
    const auto found = std::ranges::find_if(colors, [&](const auto& color) {
        return color.native_kind == native_kind && color.native_id == native_id;
    });
    return found == colors.end() ? nullptr : &*found;
}

std::span<const NamedFontDescriptor> named_fonts() noexcept {
    static constexpr std::array fonts{
        NamedFontDescriptor{"StyleFonts.TextFont", u8"ШрифтыСтиля.ШрифтТекста", -20},
        NamedFontDescriptor{"StyleFonts.SmallTextFont", u8"ШрифтыСтиля.МелкийШрифтТекста", -30},
        NamedFontDescriptor{"StyleFonts.NormalTextFont", u8"ШрифтыСтиля.ОбычныйШрифтТекста", -31},
        NamedFontDescriptor{"StyleFonts.LargeTextFont", u8"ШрифтыСтиля.КрупныйШрифтТекста", -32},
        NamedFontDescriptor{"StyleFonts.ExtraLargeTextFont", u8"ШрифтыСтиля.ОченьКрупныйШрифтТекста", -33},
        NamedFontDescriptor{"StyleFonts.TitleLevel1", u8"ШрифтыСтиля.ЗаголовокПервогоУровня", -48},
        NamedFontDescriptor{"StyleFonts.TitleLevel2", u8"ШрифтыСтиля.ЗаголовокВторогоУровня", -59},
        NamedFontDescriptor{"StyleFonts.TitleLevel3", u8"ШрифтыСтиля.ЗаголовокТретьегоУровня", -50},
        NamedFontDescriptor{"StyleFonts.TitleLevel4", u8"ШрифтыСтиля.ЗаголовокЧетвертогоУровня", -51},
        NamedFontDescriptor{"StyleFonts.TitleLevel5", u8"ШрифтыСтиля.ЗаголовокПятогоУровня", -52},
        NamedFontDescriptor{"StyleFonts.TextLevel1", u8"ШрифтыСтиля.ТекстПервогоУровня", -53},
        NamedFontDescriptor{"StyleFonts.TextLevel2", u8"ШрифтыСтиля.ТекстВторогоУровня", -54},
        NamedFontDescriptor{"StyleFonts.TextLevel3", u8"ШрифтыСтиля.ТекстТретьегоУровня", -55},
        NamedFontDescriptor{"StyleFonts.SubtitleLevel1", u8"ШрифтыСтиля.ПодзаголовокПервогоУровня", -56},
        NamedFontDescriptor{"StyleFonts.SubtitleLevel2", u8"ШрифтыСтиля.ПодзаголовокВторогоУровня", -57},
    };
    return fonts;
}

const NamedFontDescriptor* find_named_font(std::string_view name) noexcept {
    const auto fonts = named_fonts();
    const auto found = std::ranges::find(fonts, name, &NamedFontDescriptor::name);
    return found == fonts.end() ? nullptr : &*found;
}

const NamedFontDescriptor* find_named_font(std::int64_t native_id) noexcept {
    const auto fonts = named_fonts();
    const auto found = std::ranges::find(fonts, native_id, &NamedFontDescriptor::native_id);
    return found == fonts.end() ? nullptr : &*found;
}

}  // namespace oof::model::metamodel

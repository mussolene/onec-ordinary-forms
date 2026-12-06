#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <initializer_list>
#include <optional>
#include <span>
#include <string_view>

#include "oof/model/ordinary_form.hpp"

namespace oof::model::metamodel {

// MS-OFORMS VariousPropertyBits for the Forms.TextBox.1 control.
inline constexpr std::uint32_t forms_text_box_factory_flags = 0x2c80481bu;
struct FormsTextBoxBoolean {
    std::string_view name;
    std::u8string_view russian_name;
    std::uint32_t mask;

    [[nodiscard]] constexpr bool factory_default() const noexcept {
        return (forms_text_box_factory_flags & mask) != 0;
    }
};
inline constexpr std::array forms_text_box_booleans{
    FormsTextBoxBoolean{"MultiLine", u8"Многострочный режим", 1u << 31},
    FormsTextBoxBoolean{"Locked", u8"Только чтение", 1u << 2},
    FormsTextBoxBoolean{"AutoTab", u8"Переход при достижении предельной длины", 1u << 30},
    FormsTextBoxBoolean{"IntegralHeight", u8"Отображать целые строки", 1u << 11},
    FormsTextBoxBoolean{"EnterKeyBehavior", u8"Перенос строки по Enter", 1u << 20},
    FormsTextBoxBoolean{"TabKeyBehavior", u8"Табуляция в тексте", 1u << 22},
    FormsTextBoxBoolean{"WordWrap", u8"Перенос слов", 1u << 23},
    FormsTextBoxBoolean{"BordersSuppress", u8"Подавление рамки", 1u << 25},
    FormsTextBoxBoolean{"SelectionMargin", u8"Поле для выделения", 1u << 26},
    FormsTextBoxBoolean{"AutoWordSelect", u8"Автовыделение слова", 1u << 27},
    FormsTextBoxBoolean{"AutoSize", u8"Автоматический размер", 1u << 28},
    FormsTextBoxBoolean{"HideSelection", u8"Скрывать выделение", 1u << 29},
};

enum class VersionMask : std::uint32_t {
    none = 0,
    platform_8_2 = 1U << 0,
    platform_8_5 = 1U << 1,
    all_supported = (1U << 0) | (1U << 1),
    platform_8_2_and_8_5 = all_supported,
};

[[nodiscard]] constexpr VersionMask operator|(VersionMask lhs, VersionMask rhs) noexcept {
    return static_cast<VersionMask>(
        static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
}

[[nodiscard]] constexpr bool includes(VersionMask mask, VersionMask version) noexcept {
    return (static_cast<std::uint32_t>(mask) & static_cast<std::uint32_t>(version)) ==
           static_cast<std::uint32_t>(version);
}

enum class ClassificationStatus : std::uint8_t {
    platform_resource_backed,
    corpus_xsd_resource_correlated,
    corpus_xsd_correlated,
    platform_ui_guid_table_backed,
    platform_resource_backed_windows_oracle_pending,
    binary_guid_corpus_xsd_correlated,
    windows_harness_required,
};

enum class ChildPolicy : std::uint8_t {
    forbidden,
    ordered_controls,
    ordered_controls_and_pages,
};

enum class ApiAccess : std::uint8_t {
    unknown,
    read_only,
    write_only,
    read_write,
};

enum class ValueKind : std::uint8_t {
    unknown,
    boolean,
    number,
    string,
    date_time,
    picture,
    color,
    font,
    border,
    shortcut,
    binary,
    identifier,
    collection,
    enumeration,
    object,
    variant,
};

enum class ValueCodec : std::uint8_t {
    unclassified,
    command_bar_buttons,
    owned_panel,
    form_controls,
    panel_pages,
    value_list_reference,
    value_list_item_reference,
    table_columns,
    calendar_selected_dates,
    dendrogram_items,
    dendrogram_links,
    boolean,
    integer,
    integer32,
    unsigned32,
    decimal,
    typed_value,
    runtime_value,
    string,
    localized_string,
    formatted_string,
    shortcut,
    date,
    uuid,
    style,
    composite_id,
    type_domain,
    enumeration,
    line,
    border,
    color,
    font,
    picture,
    action_source_reference,
    context_menu_reference,
    chart_series_reference,
    chart_point_reference,
    chart_series_collection,
    chart_points_collection,
    chart_gauge_quality_bands,
    chart_plot_area,
    chart_title_area,
    chart_legend_area,
    chart_trendlines,
    chart_equation_area,
    control_reference,
    page_reference,
    form_reference,
    attribute_reference,
    command_reference,
    localized_text,
};

struct ShortcutKeyDescriptor {
    std::string_view name;
    std::uint32_t storage_code = 0;
};

enum class PersistenceClass : std::uint8_t {
    unclassified,
    persisted_editable,
    persisted_readonly,
    runtime_only,
    version_specific,
    unsupported_by_platform,
};

enum class StorageCodec : std::uint8_t {
    unclassified,
    none,
    root_record,
    control_base,
    control_info,
    position_record,
    binding_record,
    event_record,
    value_record,
    collection_record,
    picture_record,
    active_x_state,
};

struct StorageRecordLayout {
    std::string_view version;
    // Zero denotes a record whose size depends on its contents.
    std::size_t arity;
};

enum class StorageRecordFamily : std::uint8_t {
    none,
    common_control_base,
    control_properties,
    geometry,
    picture_style,
};

inline constexpr std::array common_control_base_generations{
    StorageRecordLayout{"10", 13}, StorageRecordLayout{"13", 15}, StorageRecordLayout{"15", 17},
    StorageRecordLayout{"16", 18}, StorageRecordLayout{"19", 21},
};
inline constexpr std::array control_geometry_generations{StorageRecordLayout{"8", 0}};

enum class DefaultKind : std::uint8_t {
    unknown,
    none,
    undefined,
    boolean,
    integer,
    decimal,
    string,
    enumeration,
    border,
    color,
    font,
    shortcut,
    style,
    uuid,
    empty_value_list,
};

struct DefaultValue {
    DefaultKind kind = DefaultKind::unknown;
    std::string_view canonical;
};

inline constexpr std::array<std::string_view, 8> gantt_time_units{
    "Second", "Minute", "Hour", "Day", "Week", "Month", "Quarter", "Year"};
inline constexpr std::array gantt_time_unit_codes{5, 10, 20, 30, 40, 50, 60, 70};
inline constexpr std::array<std::string_view, 4> gantt_scale_keeping{"Fixed", "Period", "AllData", "Auto"};
inline constexpr std::array<std::string_view, 3> pivot_chart_scale_keeping{"AllValues", "ValueCount", "MinimumWidth"};
inline constexpr std::array<std::string_view, 4> gantt_interval_representation{
    "Flat", "ThreeDimensional", "Rhomb", "Gradient"};
inline constexpr std::array<std::string_view, 3> gantt_vertical_stretch{"None", "StretchRows", "StretchRowsAndData"};
inline constexpr std::array<std::string_view, 2> gantt_value_text{"None", "Right"};
inline constexpr std::array<std::string_view, 3> gantt_visibility{"Auto", "Show", "DontShow"};
inline constexpr std::array<std::string_view, 4> gantt_time_scale_placements{"Top", "Bottom", "Left", "Right"};
inline constexpr std::array<std::string_view, 4> gantt_time_scale_date_formats{
    "MonthDay", "WeekDay", "MonthDayWeekDay", "WeekDayMonthDay"};

struct GanttShellProperty {
    std::string_view name;
    std::u8string_view russian_name;
    std::u8string_view russian_type;
    std::size_t slot;
    ValueKind kind;
    ValueCodec codec;
    DefaultValue default_value;
    std::string_view enumeration_type{};
    std::span<const std::string_view> members{};
    bool designer_only = false;

    [[nodiscard]] constexpr std::string_view identity() const {
        return name == "Title" ? "GanttChart.Title" : name;
    }

    [[nodiscard]] PropertyId id() const { return PropertyId::from_name(identity()); }
};

inline constexpr std::array gantt_shell_properties{
    GanttShellProperty{"ShowEmptyValues", u8"ОтображатьПустыеЗначения", u8"Булево", 6,
        ValueKind::boolean, ValueCodec::boolean, {DefaultKind::boolean, "true"}},
    GanttShellProperty{"ScaleKeeping", u8"ПоддержкаМасштаба", u8"ПоддержкаМасштабаДиаграммыГанта", 8,
        ValueKind::enumeration, ValueCodec::enumeration, {DefaultKind::enumeration, "GanttChartScaleKeeping.AllData"},
        "GanttChartScaleKeeping", gantt_scale_keeping},
    GanttShellProperty{"IntervalRepresentation", u8"ОтображениеИнтервала", u8"ОтображениеИнтервалаДиаграммыГанта", 15,
        ValueKind::enumeration, ValueCodec::enumeration, {DefaultKind::enumeration, "GanttChartIntervalRepresentation.Flat"},
        "GanttChartIntervalRepresentation", gantt_interval_representation},
    GanttShellProperty{"NoneVariantChars", u8"Число знаков без поддержки масштаба", u8"Число", 16,
        ValueKind::number, ValueCodec::decimal, {DefaultKind::decimal, "3"}, {}, {}, true},
    GanttShellProperty{"NoneVariantMeasure", u8"Единица без поддержки масштаба", u8"ТипЕдиницыШкалыВремени", 17,
        ValueKind::enumeration, ValueCodec::enumeration, {DefaultKind::enumeration, "TimeScaleUnitType.Day"},
        "TimeScaleUnitType", gantt_time_units, true},
    GanttShellProperty{"VerticalStretch", u8"РастягиваниеПоВертикали", u8"РастягиваниеПоВертикалиДиаграммыГанта", 18,
        ValueKind::enumeration, ValueCodec::enumeration, {DefaultKind::enumeration, "GanttChartVerticalStretch.None"},
        "GanttChartVerticalStretch", gantt_vertical_stretch},
    GanttShellProperty{"VerticalScroll", u8"ВертикальнаяПрокрутка", u8"Булево", 19,
        ValueKind::boolean, ValueCodec::boolean, {DefaultKind::boolean, "true"}},
    GanttShellProperty{"ValueTextRepresentation", u8"ОтображениеТекстаЗначения", u8"ОтображениеТекстаЗначенияДиаграммыГанта", 20,
        ValueKind::enumeration, ValueCodec::enumeration, {DefaultKind::enumeration, "GanttChartValueTextRepresentation.None"},
        "GanttChartValueTextRepresentation", gantt_value_text},
    GanttShellProperty{"Title", u8"Заголовок", u8"Строка", 21,
        ValueKind::string, ValueCodec::localized_text, {DefaultKind::string, ""}},
    GanttShellProperty{"OutboundColor", u8"Цвет за пределами интервала", u8"Цвет", 22,
        ValueKind::color, ValueCodec::color, {DefaultKind::color, "RGB(255,255,255)"}, {}, {}, true},
    GanttShellProperty{"LinkLinesColor", u8"ЦветЛинийСвязей", u8"Цвет", 25,
        ValueKind::color, ValueCodec::color, {DefaultKind::color, "RGB(85,85,85)"}},
    GanttShellProperty{"LinkLines", u8"ЛинииСвязей", u8"Линия", 26,
        ValueKind::object, ValueCodec::line, {DefaultKind::none, {}}},
    GanttShellProperty{"ShowPointsText", u8"ОтображатьТекстТочек", u8"ОтображениеВДиаграммеГанта", 28,
        ValueKind::enumeration, ValueCodec::enumeration, {DefaultKind::enumeration, "ShowInGanttChart.Auto"},
        "ShowInGanttChart", gantt_visibility},
    GanttShellProperty{"ShowData", u8"ОтображатьДанные", u8"ОтображениеВДиаграммеГанта", 29,
        ValueKind::enumeration, ValueCodec::enumeration, {DefaultKind::enumeration, "ShowInGanttChart.Auto"},
        "ShowInGanttChart", gantt_visibility},
};

enum class DescriptorOwner : std::uint8_t {
    form,
    control,
};

enum class PropertySurface : std::uint8_t {
    form,
    form_extension,
    control_extension,
    panel_placement,
    control_payload,
};

struct ControlDescriptor {
    ControlKind kind = ControlKind::panel;
    std::string_view guid;
    std::string_view storage_tag;
    std::string_view public_name;
    std::string_view api_name;
    std::u8string_view russian_name;
    VersionMask version_mask = VersionMask::none;
    ClassificationStatus classification = ClassificationStatus::corpus_xsd_correlated;
    ChildPolicy child_policy = ChildPolicy::forbidden;
    std::size_t geometry_slot = 3;
    std::span<const StorageRecordLayout> geometry_generations{};
    std::span<const StorageRecordLayout> property_generations{};
    std::span<const StorageRecordLayout> picture_style_generations{};
    bool data_path_leaf_type_from_metadata = false;
};

enum class FormExtensionStorageKind : std::uint8_t {
    custom_settings, empty, events, events_and_autonumeration, hierarchical_item,
};

struct FormExtensionDescriptor {
    FormExtensionKind kind;
    std::string_view guid;
    std::string_view xml_name;
    std::u8string_view russian_name;
    FormExtensionStorageKind storage = FormExtensionStorageKind::custom_settings;
    std::uint32_t event_settings_version = 1;
};

inline constexpr FormExtensionDescriptor data_processor_form_extension{
    FormExtensionKind::data_processor,
    "59d6c227-97d3-46f6-84a0-584c5a2807e1",
    "DataProcessorFormExtension",
    u8"Расширение формы обработки",
};

inline constexpr FormExtensionDescriptor catalog_item_form_extension{
    FormExtensionKind::catalog_item,
    "c5251418-7f99-4a2f-ba62-7f3c9e7bf914",
    "CatalogItemFormExtension",
    u8"Расширение формы элемента справочника",
    FormExtensionStorageKind::hierarchical_item,
};

inline constexpr FormExtensionDescriptor catalog_list_form_extension{
    FormExtensionKind::catalog_list,
    "53fb5449-841a-459c-9a83-576f05941e1f",
    "CatalogListFormExtension",
    u8"Расширение формы списка справочника",
    FormExtensionStorageKind::empty,
};

inline constexpr FormExtensionDescriptor report_form_extension{
    FormExtensionKind::report,
    "343b4e00-29f0-11d6-a3c7-0050bae0a776",
    "ReportFormExtension",
    u8"Расширение формы отчета",
};

inline constexpr FormExtensionDescriptor document_list_form_extension{
    FormExtensionKind::document_list,
    "8d9c2110-ed81-11d5-b9b6-0050bae0a95d",
    "DocumentListFormExtension",
    u8"Расширение формы списка документов",
    FormExtensionStorageKind::empty,
};

inline constexpr FormExtensionDescriptor information_register_record_list_form_extension{
    FormExtensionKind::information_register_record_list,
    "cb575e8c-871e-4a9e-9767-e7c783bdf1e6",
    "InformationRegisterRecordListFormExtension",
    u8"Расширение формы списка записей регистра сведений",
    FormExtensionStorageKind::empty,
};

inline constexpr FormExtensionDescriptor document_form_extension{
    FormExtensionKind::document,
    "4b7f5926-3927-48c8-a955-c1b03658f9c4",
    "DocumentFormExtension",
    u8"Расширение формы документа",
};

inline constexpr FormExtensionDescriptor accumulation_register_record_list_form_extension{
    FormExtensionKind::accumulation_register_record_list,
    "8dbd9f80-21ff-11d6-a3c7-0050bae0a776",
    "AccumulationRegisterRecordListFormExtension",
    u8"Расширение формы списка записей регистра накопления",
    FormExtensionStorageKind::empty,
};

inline constexpr FormExtensionDescriptor characteristic_type_list_form_extension{
    FormExtensionKind::characteristic_type_list,
    "357bcdc7-67b5-40ce-ba8c-6c01177d42c9",
    "CharacteristicTypeListFormExtension",
    u8"Расширение формы списка видов характеристик",
    FormExtensionStorageKind::empty,
};

inline constexpr FormExtensionDescriptor enumeration_list_form_extension{
    FormExtensionKind::enumeration_list,
    "b8621d8f-7502-46a6-b358-063a307d0c2d",
    "EnumerationListFormExtension",
    u8"Расширение формы списка перечисления",
    FormExtensionStorageKind::empty,
};

inline constexpr FormExtensionDescriptor constants_form_extension{
    FormExtensionKind::constants,
    "f7676110-1b28-4842-8b33-91d80c5fd724",
    "ConstantsFormExtension",
    u8"Расширение формы констант",
};

inline constexpr std::array form_extensions{
    data_processor_form_extension, catalog_item_form_extension,
    catalog_list_form_extension, report_form_extension,
    document_list_form_extension, information_register_record_list_form_extension,
    document_form_extension, accumulation_register_record_list_form_extension,
    characteristic_type_list_form_extension, enumeration_list_form_extension,
    FormExtensionDescriptor{FormExtensionKind::exchange_plan_node,
        "6c60ed71-a196-4b2e-9344-7e346610f97d", "ExchangePlanNodeFormExtension",
        u8"Расширение формы узла", FormExtensionStorageKind::events},
    FormExtensionDescriptor{FormExtensionKind::exchange_plan_list,
        "3cf35b50-98f7-4d87-be9a-7dd3d78da3b4", "ExchangePlanListFormExtension",
        u8"Расширение формы списка узлов", FormExtensionStorageKind::empty},
    FormExtensionDescriptor{FormExtensionKind::business_process,
        "35d891ce-14b8-4780-be70-7d0b8da797b7", "BusinessProcessFormExtension",
        u8"Расширение формы объекта бизнес-процесс", FormExtensionStorageKind::events_and_autonumeration},
    FormExtensionDescriptor{FormExtensionKind::business_process_list,
        "137e64ae-a76f-44de-bcc7-c6386c694768", "BusinessProcessListFormExtension",
        u8"Расширение формы списка бизнес-процессов", FormExtensionStorageKind::empty},
    FormExtensionDescriptor{FormExtensionKind::task,
        "4e4d55fb-a9c5-4b82-9812-63e14bcb685c", "TaskFormExtension",
        u8"Расширение формы задачи", FormExtensionStorageKind::events_and_autonumeration},
    FormExtensionDescriptor{FormExtensionKind::task_list,
        "9ad84a0d-87fe-46e8-afb6-22c659c547be", "TaskListFormExtension",
        u8"Расширение формы списка задач", FormExtensionStorageKind::empty},
    FormExtensionDescriptor{FormExtensionKind::information_register_record,
        "8aac6b95-2cce-43d4-9c93-d8dcd2d0a6eb", "InformationRegisterRecordFormExtension",
        u8"Расширение формы записи регистра сведений", FormExtensionStorageKind::events},
    FormExtensionDescriptor{FormExtensionKind::information_register_record_set,
        "ab464421-f1ec-4145-8448-db5942239602", "InformationRegisterRecordSetFormExtension",
        u8"Расширение формы набора записей регистра сведений", FormExtensionStorageKind::events},
    FormExtensionDescriptor{FormExtensionKind::characteristic_item,
        "caf71ec7-8789-41ae-863c-7d24bd53a1a2", "CharacteristicTypeItemFormExtension",
        u8"Расширение формы элемента вида характеристик", FormExtensionStorageKind::hierarchical_item},
    FormExtensionDescriptor{FormExtensionKind::filter_criterion_list,
        "f3e3cfa0-1ae3-11d6-a3c7-0050bae0a776", "FilterCriterionListFormExtension",
        u8"Расширение формы списка критерия отбора", FormExtensionStorageKind::empty},
    FormExtensionDescriptor{FormExtensionKind::calculation_type_list,
        "ce7350f4-a2a2-4142-b162-3e7049ed634c", "CalculationTypeListFormExtension",
        u8"Расширение формы списка видов расчета", FormExtensionStorageKind::empty},
    FormExtensionDescriptor{FormExtensionKind::calculation_register_record_list,
        "00c367f8-b922-4c3c-83ff-32f998738962", "CalculationRegisterRecordListFormExtension",
        u8"Расширение формы списка записей регистра расчета", FormExtensionStorageKind::empty},
    FormExtensionDescriptor{FormExtensionKind::chart_of_accounts_list,
        "3f3216f1-2f0f-47f4-bb02-fe6c2340e6ac", "ChartOfAccountsListFormExtension",
        u8"Расширение формы списка счетов", FormExtensionStorageKind::empty},
    FormExtensionDescriptor{FormExtensionKind::accounting_register_record_list,
        "d856991b-91e0-4274-b9f0-c90695834b01", "AccountingRegisterRecordListFormExtension",
        u8"Расширение формы списка записей регистра бухгалтерии", FormExtensionStorageKind::empty},
    FormExtensionDescriptor{FormExtensionKind::calculation_type_item,
        "faa2fe27-9692-4f79-9718-a13331ad1b68", "CalculationTypeItemFormExtension",
        u8"Расширение формы вида расчета", FormExtensionStorageKind::events, 0},
    FormExtensionDescriptor{FormExtensionKind::chart_of_accounts_item,
        "0ee503e2-78fc-4820-a392-752cbb674d38", "ChartOfAccountsItemFormExtension",
        u8"Расширение формы счета", FormExtensionStorageKind::events, 0},
    constants_form_extension,
};

struct InputFieldExtensionDescriptor {
    InputFieldExtensionKind kind;
    std::string_view guid;
    std::string_view xml_name;
    std::u8string_view russian_name;
    bool column_only = false;
    std::optional<std::size_t> quick_choice_storage_slot = std::nullopt;
    std::string_view nominal_type_prefix{};
    std::optional<unsigned> selection_generation{};
    std::span<const std::string_view> nominal_type_guids{};
    std::optional<unsigned> empty_record_generation{};
    bool choice_form_only = false;
};
inline constexpr std::string_view scalar_input_field_controller_xml_name = "ScalarInputFieldController";
inline constexpr std::array<std::string_view, 4> text_document_editor_extensions{
    "None", "QueryLanguage", "Module", "DebuggableModule"};
inline constexpr std::array<std::string_view, 5> scalar_input_field_settings{
    "MinValue", "MaxValue", "MultiLine", "PasswordMode", "ExtendedEdit"};
inline constexpr std::string_view type_description_value_guid = "f5c65050-3bbb-11d5-b988-0050bae0a95d";
inline constexpr std::string_view data_composition_field_value_guid = "913e8016-6e90-47a0-b2a0-4513f4edad61";
inline constexpr std::string_view data_composition_appearance_fields_value_guid = "95a67d64-f655-4481-be98-d71154609507";
inline constexpr std::string_view composed_system_enum_value_guid = "5878e725-50de-4998-b589-3c56ea63e735";

inline bool uses_composed_system_enum_controller(const TypeDomainPatternValue& type) noexcept {
    return type.entries.size() == 1 && type.entries.front().term == TypeDomainTerm::object &&
        type.entries.front().type_uuid && type.entries.front().type_uuid->canonical == composed_system_enum_value_guid;
}

inline constexpr std::array<std::string_view, 1> standard_period_editor_types{"2fdc88ec-7c9b-43cd-8ba5-873f043bdd88"};
inline constexpr std::array<std::string_view, 1> standard_beginning_date_editor_types{"0387f3a2-7df5-4804-948b-4580a51e4a15"};
inline constexpr std::array<std::string_view, 1> color_editor_types{"9cd510c7-abfc-11d4-9434-004095e12fc7"};
inline constexpr std::array<std::string_view, 1> font_editor_types{"9cd510c8-abfc-11d4-9434-004095e12fc7"};
inline constexpr std::array<std::string_view, 1> report_builder_filter_editor_types{"4652c4ec-1d1d-4af4-b835-e33fcb43af8c"};
inline constexpr std::array<std::string_view, 1> report_builder_appearance_areas_editor_types{"287c6d39-f32c-4cc3-b973-8a57caadc645"};
inline constexpr std::array<std::string_view, 1> report_builder_appearance_editor_types{"2f82c87b-0ca7-456d-b853-51bed6f08f90"};
inline constexpr std::array<std::string_view, 1> data_composition_filter_editor_types{
    "f6841c6b-6c71-4c82-ae9e-d08b49db326c",
};
inline constexpr std::array<std::string_view, 10> data_composition_parameters_editor_types{
    "6217eee1-6289-49d2-9315-d87888cd2d62", "3300f132-2b00-4f2d-a0bc-a1495d02d706",
    "cf5b2a88-6d0a-4fc1-94b7-0f493f634515", "d5f47dde-c65d-47c0-89f8-15f430d42fad",
    "a7951210-9783-4101-9d37-30a2248fac7f", "defbac7f-a5d7-457d-8439-2a1375ea079a",
    "fccf7441-bb25-4fd1-93d6-88bee680ee36", "cace6510-b459-41cb-bdfd-b7c729442a9a",
    "4298cbf9-6c11-41f3-8166-aa28e96e1093", "ef79cec8-7708-4386-9554-8852ebd9eaed",
};
struct TableSourceFieldDescriptor {
    std::string_view name;
    std::int64_t storage_identity;
    std::u8string_view russian_name{};
    std::optional<std::uint32_t> check_data_index{};
    std::optional<TypeDomainTerm> leaf_term{};
};

[[nodiscard]] std::span<const TableSourceFieldDescriptor> standard_binding_members(
    std::optional<FormExtensionKind> extension) noexcept;
[[nodiscard]] std::span<const TableSourceFieldDescriptor> standard_object_fields(
    std::string_view type_name, std::optional<std::string_view> category = std::nullopt) noexcept;

enum class TableRowKind : std::uint8_t { standard, calculation_type, ext_dimension };
inline constexpr std::array<std::string_view, 3> table_column_data_role_names{"DataPath", "CheckData", "PictureData"};
inline constexpr std::array<std::string_view, 2> accounting_field_side_names{"Debit", "Credit"};

[[nodiscard]] constexpr bool is_accounting_table_source(std::optional<TableSourceExtensionKind> kind) noexcept {
    return kind == TableSourceExtensionKind::accounting_register_list ||
        kind == TableSourceExtensionKind::accounting_register_record_set;
}

struct PropertyDescriptor;
struct TableSourcePropertyLayout {
    std::array<std::string_view, 2> type_ids;
    unsigned version;
    std::span<const PropertyDescriptor> properties{};
    unsigned zero_suffix_size = 0;
    unsigned legacy_empty_version = 0;
    std::optional<unsigned> last_property_record_version{};
};
struct HierarchicalTableSourceLayout {
    std::span<const StorageRecordLayout> generations;
    std::span<const TableSourceBindingRole> binding_roles;
};
inline constexpr std::array<std::string_view, 5> table_source_binding_names{
    "Owner", "Parent", "ActiveRow", "Recorder", "FilterCriterion"};
inline constexpr std::array catalog_list_binding_roles{
    TableSourceBindingRole::owner, TableSourceBindingRole::parent, TableSourceBindingRole::active_row,
};
inline constexpr std::array characteristic_type_list_binding_roles{
    TableSourceBindingRole::parent, TableSourceBindingRole::active_row,
};
inline constexpr std::array catalog_list_generations{
    StorageRecordLayout{"10", 10}, StorageRecordLayout{"11", 11}, StorageRecordLayout{"12", 12},
};
inline constexpr std::array characteristic_type_list_generations{
    StorageRecordLayout{"1", 10}, StorageRecordLayout{"3", 12},
};
enum class TableSourceColumnLayout : std::uint8_t { list, row_fields, value_list };

enum class TableListFieldKind : std::uint8_t { property, events, bindings, row_check, period_settings, constant };

struct TableListField {
    TableListFieldKind kind;
    std::string_view value{};
};

struct TableListSourceLayout {
    std::span<const StorageRecordLayout> generations;
    std::span<const TableListField> fields;
    std::span<const TableSourceBindingRole> binding_roles{};
};

struct TableSourceExtensionDescriptor {
    TableSourceExtensionKind kind;
    std::string_view guid;
    std::string_view xml_name;
    std::u8string_view russian_name;
    std::span<const TableSourceFieldDescriptor> standard_fields;
    std::string_view generated_type_prefix{};
    std::optional<HierarchicalTableSourceLayout> hierarchical_layout{};
    std::optional<TableSourcePropertyLayout> property_layout{};
    TypeDomainTerm source_term = TypeDomainTerm::object;
    TableSourceColumnLayout column_layout = TableSourceColumnLayout::list;
    std::span<const std::string_view> column_owner_categories{};
    std::optional<TableListSourceLayout> list_layout{};
    std::uint32_t grid_initial_flags_to_set = 0;
    std::uint32_t grid_initial_flags_to_clear = 0;
    std::uint32_t grid_flags_outside_authoring_model = 0;

    [[nodiscard]] bool accepts_type(const TypeDomainPatternValue& type) const noexcept;
    [[nodiscard]] std::span<const TableSourceBindingRole> binding_roles() const noexcept {
        if (hierarchical_layout) return hierarchical_layout->binding_roles;
        if (list_layout) return list_layout->binding_roles;
        return {};
    }
};
inline constexpr std::array document_list_fields{
    TableSourceFieldDescriptor{"Number", -2, u8"Номер"}, TableSourceFieldDescriptor{"Date", -3, u8"Дата"},
    TableSourceFieldDescriptor{"DeletionMark", -4, u8"ПометкаУдаления"}, TableSourceFieldDescriptor{"Posted", -7, u8"Проведен"},
    TableSourceFieldDescriptor{"JournalDate", -100, u8"Дата журнала документов"},
    TableSourceFieldDescriptor{"DocumentKind", -60002, u8"ВидДокумента"},
};
inline constexpr std::array catalog_list_fields{
    TableSourceFieldDescriptor{"Code", -2, u8"Код"}, TableSourceFieldDescriptor{"Description", -3, u8"Наименование"},
    TableSourceFieldDescriptor{"Parent", -4, u8"Родитель"},
    TableSourceFieldDescriptor{"Owner", -5, u8"Владелец"},
};
inline constexpr std::array business_process_fields{
    document_list_fields[0], document_list_fields[1],
    TableSourceFieldDescriptor{"Completed", -7, u8"Завершен"},
    TableSourceFieldDescriptor{"HeadTask", -8, u8"ВедущаяЗадача"},
    TableSourceFieldDescriptor{"Started", -9, u8"Стартован"},
};
inline constexpr std::array task_list_fields{
    document_list_fields[0], document_list_fields[1],
    TableSourceFieldDescriptor{"BusinessProcess", -7, u8"БизнесПроцесс"},
    TableSourceFieldDescriptor{"Description", -9, u8"Наименование"},
    TableSourceFieldDescriptor{"Executed", -10, u8"Выполнена"},
};
inline constexpr std::array chart_of_accounts_fields{
    TableSourceFieldDescriptor{"Code", -7, u8"Код"},
    TableSourceFieldDescriptor{"Description", -8, u8"Наименование"},
    TableSourceFieldDescriptor{"Type", -10, u8"Вид"},
    TableSourceFieldDescriptor{"OffBalance", -11, u8"Забалансовый"},
    TableSourceFieldDescriptor{"Order", -17, u8"Порядок"},
};
inline constexpr std::array characteristic_type_list_fields{
    TableSourceFieldDescriptor{"Code", -8, u8"Код"}, TableSourceFieldDescriptor{"Description", -9, u8"Наименование"},
    TableSourceFieldDescriptor{"ValueType", -11, u8"ТипЗначения"},
};
inline constexpr std::array tabular_section_fields{TableSourceFieldDescriptor{"LineNumber", -2, u8"НомерСтроки"}};
inline constexpr std::array register_list_fields{
    TableSourceFieldDescriptor{"Period", -2, u8"Период"}, TableSourceFieldDescriptor{"Recorder", -3, u8"Регистратор"},
    TableSourceFieldDescriptor{"LineNumber", -4, u8"НомерСтроки"}, TableSourceFieldDescriptor{"Active", -5, u8"Активность"},
};
inline constexpr std::array accumulation_register_list_fields{
    register_list_fields[0], register_list_fields[1], register_list_fields[2], register_list_fields[3],
    TableSourceFieldDescriptor{"RecordType", -9, u8"ВидДвижения"},
};
inline constexpr std::array information_register_list_generations{
    StorageRecordLayout{"5", 5}, StorageRecordLayout{"6", 6},
};
inline constexpr std::array accumulation_register_list_generations{StorageRecordLayout{"3", 3}};
inline constexpr std::array register_list_fields_layout{
    TableListField{TableListFieldKind::bindings},
    TableListField{TableListFieldKind::period_settings},
};
inline constexpr std::array register_list_binding_roles{TableSourceBindingRole::recorder};
inline constexpr std::array information_register_list_fields_layout{
    TableListField{TableListFieldKind::property, "EditType"},
    TableListField{TableListFieldKind::property, "SelectSlice"},
    TableListField{TableListFieldKind::property, "ChangeEditingMode"},
    register_list_fields_layout[0], register_list_fields_layout[1],
};
inline constexpr std::array document_list_generations{StorageRecordLayout{"2", 3}};
inline constexpr std::array document_list_fields_layout{
    TableListField{TableListFieldKind::events}, register_list_fields_layout[1],
};
inline constexpr TableSourceExtensionDescriptor document_list_table_extension{
    .kind = TableSourceExtensionKind::document_list,
    .guid = "8d9c2111-ed81-11d5-b9b6-0050bae0a95d",
    .xml_name = "DocumentListTableExtension",
    .russian_name = u8"Расширение табличного поля списка документов",
    .standard_fields = document_list_fields,
    .list_layout = TableListSourceLayout{document_list_generations, document_list_fields_layout},
};
inline constexpr TableSourceExtensionDescriptor catalog_list_table_extension{
    .kind = TableSourceExtensionKind::catalog_list,
    .guid = "99f52caa-7b96-4bd4-a649-aedbd230a555",
    .xml_name = "CatalogListTableExtension",
    .russian_name = u8"Расширение табличного поля списка справочника",
    .standard_fields = catalog_list_fields,
    .generated_type_prefix = "CatalogList.",
    .hierarchical_layout = HierarchicalTableSourceLayout{catalog_list_generations, catalog_list_binding_roles},
    .grid_flags_outside_authoring_model = 0x80U,
};
inline constexpr TableSourceExtensionDescriptor characteristic_type_list_table_extension{
    TableSourceExtensionKind::characteristic_type_list,
    "1685b1cc-4969-4b26-a18f-606e51619e38",
    "CharacteristicTypeListTableExtension",
    u8"Расширение табличного поля списка видов характеристик",
    characteristic_type_list_fields, "ChartOfCharacteristicTypesList.",
    HierarchicalTableSourceLayout{characteristic_type_list_generations, characteristic_type_list_binding_roles},
};
inline constexpr std::array<std::string_view, 5> tabular_section_column_owners{
    "TabularSection", "ExtDimensionTypes", "BaseCalculationTypes", "LeadingCalculationTypes", "DisplacingCalculationTypes",
};
inline constexpr TableSourceExtensionDescriptor tabular_section_table_extension{
    .kind = TableSourceExtensionKind::tabular_section,
    .guid = "51d1e122-c0f3-496f-901e-806df8206ba9",
    .xml_name = "TabularSectionTableExtension",
    .russian_name = u8"Расширение табличного поля табличной части",
    .standard_fields = tabular_section_fields,
    .column_layout = TableSourceColumnLayout::row_fields,
    .column_owner_categories = tabular_section_column_owners,
    .grid_flags_outside_authoring_model = 0x80U,
};
inline constexpr TableSourceExtensionDescriptor information_register_list_table_extension{
    TableSourceExtensionKind::information_register_list,
    "4b4bf134-a7d5-4277-bb6b-8b3a07fc1527",
    "InformationRegisterListTableExtension",
    u8"Расширение табличного поля списка записей регистра сведений",
    register_list_fields, "InformationRegisterList.", {}, {}, TypeDomainTerm::object,
    TableSourceColumnLayout::list, {}, TableListSourceLayout{information_register_list_generations,
        information_register_list_fields_layout, register_list_binding_roles},
};
inline constexpr TableSourceExtensionDescriptor accumulation_register_list_table_extension{
    TableSourceExtensionKind::accumulation_register_list,
    "9b4b78c0-21ff-11d6-a3c7-0050bae0a776",
    "AccumulationRegisterListTableExtension",
    u8"Расширение табличного поля списка записей регистра накопления",
    accumulation_register_list_fields, "AccumulationRegisterList.", {}, {}, TypeDomainTerm::object,
    TableSourceColumnLayout::list, {}, TableListSourceLayout{accumulation_register_list_generations,
        register_list_fields_layout, register_list_binding_roles},
};
inline constexpr InputFieldExtensionDescriptor input_field_extensions[]{
    {InputFieldExtensionKind::catalog, "8585207b-9ca7-425b-9385-e8fd67c4e148",
        "CatalogInputFieldExtension", u8"Расширение поля ввода справочника", false, 1, "CatalogRef.", 5},
    {InputFieldExtensionKind::chart_of_accounts, "16ab4ef5-818b-4f8a-a958-51ed44e07bda",
        "ChartOfAccountsInputFieldExtension", u8"Расширение поля ввода плана счетов", false, 1, "ChartOfAccountsRef."},
    {InputFieldExtensionKind::chart_of_characteristic_types, "5f656c99-ee3b-4bb7-92a1-e6f5a93c2c9d",
        "ChartOfCharacteristicTypesInputFieldExtension", u8"Расширение поля ввода вида характеристик", false, 1, "ChartOfCharacteristicTypesRef.", 0},
    {InputFieldExtensionKind::enumeration, "30ee7b7c-8dac-4e20-b58e-e7f7742ae8d8",
        "EnumInputFieldExtension", u8"Расширение поля ввода перечисления", false, 1, "EnumRef."},
    {.kind = InputFieldExtensionKind::document, .guid = "11fe1b25-97c5-4d25-ab3f-8c9a5655122e",
        .xml_name = "DocumentInputFieldExtension", .russian_name = u8"Расширение поля ввода документа",
        .nominal_type_prefix = "DocumentRef.", .choice_form_only = true},
    {InputFieldExtensionKind::type_description, "8252d191-c351-4f4e-9ea1-1d43a7dc5f5c",
        "TypeDescriptionInputFieldExtension", u8"Расширение поля ввода описания типов", false, {}, {}, {},
        std::span{&type_description_value_guid, 1}},
    {InputFieldExtensionKind::data_composition_field, "2c3db0a5-5d79-4ed8-9a54-d15f19619e39",
        "DataCompositionFieldInputFieldExtension", u8"Расширение ввода поля компоновки данных", true, {}, {}, {},
        std::span{&data_composition_field_value_guid, 1}, 1},
    {InputFieldExtensionKind::data_composition_appearance_fields, "dc0fe323-5f5b-4fdb-aeca-e91ae136a5ea",
        "DataCompositionAppearanceFieldsInputFieldExtension", u8"Расширение ввода полей оформления компоновки данных",
        true, {}, {}, {}, std::span{&data_composition_appearance_fields_value_guid, 1}, 1},
    {InputFieldExtensionKind::data_exchange_endpoint, "3a6a7359-5297-419d-946c-baabae2292ab",
        "DataExchangeEndpointInputFieldExtension", u8"Расширение поля ввода узла плана обмена", false, {}, "ExchangePlanRef."},
    {InputFieldExtensionKind::calculation_kind, "967e026d-d0b9-4997-9f49-10fe10a2b093",
        "CalculationKindInputFieldExtension", u8"Расширение поля ввода вида расчета", false, 1, "ChartOfCalculationTypesRef."},
    {.kind = InputFieldExtensionKind::business_process, .guid = "d728f45e-e061-4687-9d8b-0abf60804226",
        .xml_name = "BusinessProcessInputFieldExtension", .russian_name = u8"Расширение поля ввода бизнес-процесса",
        .nominal_type_prefix = "BusinessProcessRef.", .choice_form_only = true},
    {InputFieldExtensionKind::business_process_task, "0630bf7e-4feb-4e98-88fa-284ff61a27d6",
        "TaskInputFieldExtension", u8"Расширение поля ввода задачи", false, {}, "TaskRef."},
    {InputFieldExtensionKind::business_process_route_point, "17492981-a5c4-4241-83f9-2a2c536d110f",
        "BusinessProcessRoutePointInputFieldExtension", u8"Расширение поля ввода точки маршрута", false, {},
        "BusinessProcessRoutePointRef.", {}, {}, 0},
    {InputFieldExtensionKind::data_composition_filter, "f5f9ae01-4361-4bbd-8205-6b9167e6c5e8",
        "DataCompositionFilterInputFieldExtension", u8"Расширение ввода отбора компоновки данных",
        false, {}, {}, {}, data_composition_filter_editor_types, 1},
    {InputFieldExtensionKind::data_composition_parameters, "dfd7b92f-c491-48ee-9728-c8db8d2b9dc3",
        "DataCompositionParametersInputFieldExtension", u8"Расширение ввода параметров компоновки данных",
        false, {}, {}, {}, data_composition_parameters_editor_types, 1},
    {.kind = InputFieldExtensionKind::value_list, .guid = "83a29520-06e8-4348-989c-abe69e8e33e2",
        .xml_name = "ValueListInputFieldController", .russian_name = u8"Контроллер ввода списка значений",
        .column_only = true},
    {.kind = InputFieldExtensionKind::system_enumeration, .guid = "11af0e19-bbd1-4216-989e-434c4556afc6",
        .xml_name = "SystemEnumerationInputFieldController", .russian_name = u8"Контроллер ввода системного перечисления"},
    {.kind = InputFieldExtensionKind::standard_period, .guid = "d14a6b29-bb22-4ac6-8296-22febdabad23",
        .xml_name = "StandardPeriodInputFieldExtension", .russian_name = u8"Расширение ввода стандартного периода",
        .nominal_type_guids = standard_period_editor_types, .empty_record_generation = 1},
    {.kind = InputFieldExtensionKind::standard_beginning_date, .guid = "a0cb8225-c5e6-438e-adca-8af9f38678d7",
        .xml_name = "StandardBeginningDateInputFieldExtension", .russian_name = u8"Расширение ввода стандартной даты начала",
        .nominal_type_guids = standard_beginning_date_editor_types, .empty_record_generation = 1},
    {.kind = InputFieldExtensionKind::color, .guid = "683c282a-5be7-4c92-b0ec-071a6179cf3c",
        .xml_name = "ColorInputFieldExtension", .russian_name = u8"Расширение ввода цвета",
        .nominal_type_guids = color_editor_types, .empty_record_generation = 0},
    {.kind = InputFieldExtensionKind::font, .guid = "1aa564a5-2885-43f3-a49e-4fabc5fc6851",
        .xml_name = "FontInputFieldExtension", .russian_name = u8"Расширение ввода шрифта",
        .nominal_type_guids = font_editor_types, .empty_record_generation = 0},
    {.kind = InputFieldExtensionKind::report_builder_filter, .guid = "8adf6515-829a-4909-ba07-6db7837f4a05",
        .xml_name = "ReportBuilderFilterInputFieldExtension", .russian_name = u8"Расширение ввода отбора построителя отчета",
        .nominal_type_guids = report_builder_filter_editor_types, .empty_record_generation = 0},
    {.kind = InputFieldExtensionKind::report_builder_appearance_areas, .guid = "3fb36a64-84df-4b71-80cf-c083a2054539",
        .xml_name = "ReportBuilderAppearanceAreasInputFieldExtension", .russian_name = u8"Расширение ввода областей условного оформления",
        .nominal_type_guids = report_builder_appearance_areas_editor_types, .empty_record_generation = 0},
    {.kind = InputFieldExtensionKind::report_builder_appearance, .guid = "6c2a6f33-bc87-42c7-99d3-b7e2b80aee34",
        .xml_name = "ReportBuilderAppearanceInputFieldExtension", .russian_name = u8"Расширение ввода настройки оформления",
        .nominal_type_guids = report_builder_appearance_editor_types, .empty_record_generation = 0},
};

[[nodiscard]] inline const InputFieldExtensionDescriptor* input_field_controller_for_type(
    std::string_view type_guid, std::string_view type_name) noexcept {
    const auto exact = std::ranges::find_if(input_field_extensions, [type_guid](const auto& descriptor) {
        return std::ranges::find(descriptor.nominal_type_guids, type_guid) != descriptor.nominal_type_guids.end();
    });
    if (exact != std::end(input_field_extensions)) return exact;
    const auto family = std::ranges::find_if(input_field_extensions, [type_name](const auto& descriptor) {
        return !descriptor.nominal_type_prefix.empty() && type_name.starts_with(descriptor.nominal_type_prefix);
    });
    return family != std::end(input_field_extensions) ? family : nullptr;
}

inline constexpr std::string_view frontend_standard_command_namespace = "6b7291bf-bcd2-41af-bac7-414d47cc6e6a";
inline constexpr std::string_view list_standard_command_namespace = "55c7732c-0c33-4394-adca-9d15082552b6";
inline constexpr std::string_view report_builder_standard_command_namespace = "214fd3fc-73e9-4a00-a5e3-96f01ee7607a";
inline constexpr std::string_view report_standard_command_namespace = "c29f8840-2b63-11d6-a3c7-0050bae0a776";
inline constexpr std::string_view composition_standard_command_namespace = "206a2abe-8e83-45dc-95d3-0d325b6339f5";
inline constexpr std::string_view business_process_standard_command_namespace = "b42b6639-26cd-4f96-81cd-dc4f3e115ad1";
inline constexpr std::string_view html_standard_command_namespace = "c7933344-73af-4704-b9ad-632b8858da3c";
inline constexpr std::string_view default_standard_command_namespace = "00000000-0000-0000-0000-000000000000";

struct StandardMenuCommandDescriptor {
    StandardMenuCommand kind;
    std::string_view public_name;
    std::u8string_view russian_name;
    std::uint32_t storage_id;
    std::string_view storage_namespace = default_standard_command_namespace;
};

struct PlatformCommandGroupDescriptor {
    PlatformCommandGroup kind;
    std::string_view public_name;
    std::u8string_view russian_name;
    std::string_view storage_namespace;
    std::uint32_t storage_id;
};

inline constexpr std::string_view form_command_namespace = "b78f2e80-ec68-11d4-9dcf-0050bae2bc79";
inline constexpr std::array platform_command_groups{
    PlatformCommandGroupDescriptor{PlatformCommandGroup::actions, "Actions", u8"Действия", form_command_namespace, 55},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::create_based_on, "CreateBasedOn", u8"На основании", "875faa24-ba4b-4731-9f11-7a7cea99ef16", 5},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::go_to, "GoTo", u8"Перейти", "875faa24-ba4b-4731-9f11-7a7cea99ef16", 6},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::sorting, "Sorting", u8"Сортировка", "875faa24-ba4b-4731-9f11-7a7cea99ef16", 15},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::filter_history, "FilterHistory", u8"История отборов", "875faa24-ba4b-4731-9f11-7a7cea99ef16", 16},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::filter_by_kind, "FilterByKind", u8"Отбор по виду", "cbcbb11d-a355-470e-990c-87f7bbfb2146", 3},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::document_time, "DocumentTime", u8"Установить время документа", "cbcbb11d-a355-470e-990c-87f7bbfb2146", 4},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::business_process_time, "BusinessProcessTime", u8"Установить время бизнес-процесса", "916a70f2-51b5-4b87-8687-6f3909caa51e", 2},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::task_time, "TaskTime", u8"Установить время задачи", "916a70f2-51b5-4b87-8687-6f3909caa51e", 5},
    PlatformCommandGroupDescriptor{PlatformCommandGroup::add, "Add", u8"Добавить", "206a2abe-8e83-45dc-95d3-0d325b6339f5", 1},
};

// These are the confirmed explicit group contexts in the standard action format.
[[nodiscard]] constexpr bool allows_explicit_standard_menu_group(StandardMenuCommand command,
    StandardMenuActionSource source, std::optional<PlatformCommandGroup> group) noexcept {
    return command == StandardMenuCommand::toggle_activity && source == StandardMenuActionSource::form &&
        group == PlatformCommandGroup::actions;
}


[[nodiscard]] constexpr const PlatformCommandGroupDescriptor* find_platform_command_group(
    PlatformCommandGroup group) noexcept {
    for (const auto& descriptor : platform_command_groups)
        if (descriptor.kind == group) return &descriptor;
    return nullptr;
}

[[nodiscard]] constexpr const PlatformCommandGroupDescriptor* find_platform_command_group(
    std::string_view public_name) noexcept {
    for (const auto& descriptor : platform_command_groups)
        if (descriptor.public_name == public_name) return &descriptor;
    return nullptr;
}

[[nodiscard]] constexpr const PlatformCommandGroupDescriptor* find_platform_command_group(
    std::string_view storage_namespace, std::uint64_t storage_id) noexcept {
    for (const auto& descriptor : platform_command_groups)
        if (descriptor.storage_namespace == storage_namespace && descriptor.storage_id == storage_id) return &descriptor;
    return nullptr;
}

inline constexpr std::array standard_menu_commands{
    StandardMenuCommandDescriptor{StandardMenuCommand::close, "Close", u8"Закрыть", 142},
    StandardMenuCommandDescriptor{StandardMenuCommand::save_values, "SaveValues", u8"СохранитьЗначения", 143},
    StandardMenuCommandDescriptor{StandardMenuCommand::restore_values, "RestoreValues", u8"ВосстановитьЗначения", 144},
    StandardMenuCommandDescriptor{StandardMenuCommand::finish_editing, "FinishEditing", u8"Закончить редактирование", 80},
    StandardMenuCommandDescriptor{StandardMenuCommand::sort_descending, "SortDescending", u8"Сортировать по убыванию", 83},
    StandardMenuCommandDescriptor{StandardMenuCommand::sort_ascending, "SortAscending", u8"Сортировать по возрастанию", 84},
    StandardMenuCommandDescriptor{StandardMenuCommand::move_down, "MoveDown", u8"Переместить вниз", 86},
    StandardMenuCommandDescriptor{StandardMenuCommand::move_up, "MoveUp", u8"Переместить вверх", 85},
    StandardMenuCommandDescriptor{StandardMenuCommand::change, "Change", u8"Изменить", 88},
    StandardMenuCommandDescriptor{StandardMenuCommand::delete_item, "Delete", u8"Удалить", 89},
    StandardMenuCommandDescriptor{StandardMenuCommand::add, "Add", u8"Добавить", 94},
    StandardMenuCommandDescriptor{StandardMenuCommand::help, "Help", u8"Справка", 300},
    StandardMenuCommandDescriptor{StandardMenuCommand::copy, "Copy", u8"Скопировать", 82},
    StandardMenuCommandDescriptor{StandardMenuCommand::select, "Select", u8"Выбрать", 95},
    StandardMenuCommandDescriptor{StandardMenuCommand::find_in_list, "FindInList", u8"Найти в списке", 147},
    StandardMenuCommandDescriptor{StandardMenuCommand::write_and_close, "WriteAndClose", u8"Записать и закрыть", 141},
    StandardMenuCommandDescriptor{StandardMenuCommand::back, "Back", u8"Назад", 320},
    StandardMenuCommandDescriptor{StandardMenuCommand::write, "Write", u8"Записать", 140},
    StandardMenuCommandDescriptor{StandardMenuCommand::mark_for_deletion, "MarkForDeletion", u8"Установить пометку удаления", 38, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::create_based_on, "CreateBasedOn", u8"Ввести на основании", 40, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::related_filter_criteria, "RelatedFilterCriteria", u8"Связанные критерии отбора", 42, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::register_records, "RegisterRecords", u8"Список движений", 44, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::set_list_filter_and_sort, "SetListFilterAndSort", u8"Установить отбор и сортировку списка", 53, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::sort_fields, "SortFields", u8"Поля сортировки", 65, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::filter_history, "FilterHistory", u8"История отборов", 71, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::filter_list, "FilterList", u8"Список отборов", 72, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::create_initial_image, "CreateInitialImage", u8"Создать начальный образ", 100, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::save_exchange_changes, "SaveExchangeChanges", u8"Записать изменения", 101, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::read_exchange_changes, "ReadExchangeChanges", u8"Прочитать изменения", 102, frontend_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::new_group, "NewGroup", u8"Новая группа", 6, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::locate_in_tree, "LocateInTree", u8"Найти в дереве", 7, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::move_to_group, "MoveToGroup", u8"Переместить в группу", 8, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::hierarchical_view, "HierarchicalView", u8"Иерархический просмотр", 9, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::view_by_owner, "ViewByOwner", u8"Просмотр по владельцу", 11, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::subordinate_catalogs, "SubordinateCatalogs", u8"Подчиненные справочники", 12, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::set_date_range, "SetDateRange", u8"Установить интервал дат", 20, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::search_by_number, "SearchByNumber", u8"Поиск по номеру", 21, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::linked_information_registers, "LinkedInformationRegisters", u8"Связанные регистры сведений", 23, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::post, "Post", u8"Провести", 24, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::toggle_activity, "ToggleActivity", u8"Переключить активность", 25, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::filter_by_document_kind, "FilterByDocumentKind", u8"Отбор по виду документа", 27, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::clear_posting, "ClearPosting", u8"Отмена проведения", 29, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::set_document_time, "SetDocumentTime", u8"Установить время документа", 31, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::all_documents, "AllDocuments", u8"Все документы", 47, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::edit_in_dialog, "EditInDialog", u8"Редактировать в диалоге", 58, list_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_report_field, "AddReportField", u8"Добавить в поля", 2, report_builder_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_report_order, "AddReportOrder", u8"Добавить в сортировку", 3, report_builder_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::generate_report, "GenerateReport", u8"Сформировать", 1, report_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::report_settings, "ReportSettings", u8"Настройки", 2, report_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::refresh, "Refresh", u8"Обновить", 90},
    StandardMenuCommandDescriptor{StandardMenuCommand::filter_by_current_value, "FilterByCurrentValue", u8"Отбор по значению в текущей колонке", 91},
    StandardMenuCommandDescriptor{StandardMenuCommand::disable_filter, "DisableFilter", u8"Отключить отбор", 93},
    StandardMenuCommandDescriptor{StandardMenuCommand::list_settings, "ListSettings", u8"Настройка списка", 97},
    StandardMenuCommandDescriptor{StandardMenuCommand::output_list, "OutputList", u8"Вывести список", 99},
    StandardMenuCommandDescriptor{StandardMenuCommand::level_down, "LevelDown", u8"Уровень вниз", 107},
    StandardMenuCommandDescriptor{StandardMenuCommand::level_up, "LevelUp", u8"Уровень вверх", 108},
    StandardMenuCommandDescriptor{StandardMenuCommand::check_all, "CheckAll", u8"Включить все", 120},
    StandardMenuCommandDescriptor{StandardMenuCommand::uncheck_all, "UncheckAll", u8"Выключить все", 121},
    StandardMenuCommandDescriptor{StandardMenuCommand::copy_object, "CopyObject", u8"Создать новый копированием", 145},
    StandardMenuCommandDescriptor{StandardMenuCommand::reread_object, "RereadObject", u8"Перечитать", 146},
    StandardMenuCommandDescriptor{StandardMenuCommand::forward, "Forward", u8"Вперед", 321},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_grouping, "AddGrouping", u8"Новая группировка...", 2, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_report_table, "AddReportTable", u8"Новая таблица", 3, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_report_chart, "AddReportChart", u8"Новая диаграмма", 4, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_nested_report, "AddNestedReport", u8"Новый вложенный отчет...", 5, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::group_settings_items, "GroupSettingsItems", u8"Сгруппировать...", 6, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::ungroup_settings_items, "UngroupSettingsItems", u8"Разгруппировать", 7, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_selected_field, "AddSelectedField", u8"Новое поле", 9, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_selected_fields_group, "AddSelectedFieldsGroup", u8"Новая группа", 10, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::set_selected_field_title, "SetSelectedFieldTitle", u8"Установить заголовок...", 11, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_filter_item, "AddFilterItem", u8"Новый элемент", 12, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_filter_group, "AddFilterGroup", u8"Новая группа", 13, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_user_field_case, "AddUserFieldCase", u8"Новое поле выбор...", 14, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_user_field_expression, "AddUserFieldExpression", u8"Новое поле выражение...", 15, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::select_available_field, "SelectAvailableField", u8"Выбрать", 16, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_automatic_selected_field, "AddAutomaticSelectedField", u8"Новое авто поле", 17, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_order_item, "AddOrderItem", u8"Новый элемент порядка", 18, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_automatic_order_item, "AddAutomaticOrderItem", u8"Новый авто элемент порядка", 19, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::open_composition_settings_wizard, "OpenCompositionSettingsWizard", u8"Конструктор настроек...", 88, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_grouping_field, "AddGroupingField", u8"Новое поле", 100, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::add_automatic_grouping_field, "AddAutomaticGroupingField", u8"Новое авто поле", 101, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::select_all_available_fields, "SelectAllAvailableFields", u8"Выбрать все", 105, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::set_item_presentation, "SetItemPresentation", u8"Установить представление...", 106, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::toggle_named_item_representation, "ToggleNamedItemRepresentation", u8"Подробно", 107, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::edit_current_settings_item, "EditCurrentSettingsItem", u8"Текущий элемент структуры настроек", 109, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::edit_current_report_settings, "EditCurrentReportSettings", u8"Текущий отчет", 110, composition_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::execute_task_interactive, "ExecuteTaskInteractive", u8"Выполнена", 110, business_process_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::start_business_process, "StartBusinessProcess", u8"Старт", 111, business_process_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::start_business_process_in_list, "StartBusinessProcessInList", u8"Старт", 112, business_process_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::activate_business_process_interactive, "ActivateBusinessProcessInteractive", u8"Активировать", 113, business_process_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::set_business_process_time, "SetBusinessProcessTime", u8"Установить время бизнес-процесса", 115, business_process_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::set_task_time, "SetTaskTime", u8"Установить время задачи", 116, business_process_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::open_concerned_tasks, "OpenConcernedTasks", u8"Задачи", 117, business_process_standard_command_namespace},
    StandardMenuCommandDescriptor{StandardMenuCommand::stop_download, "StopDownload", u8"Остановить загрузку", 12, html_standard_command_namespace},
};
inline constexpr StandardMenuCommandDescriptor standard_menu_close = standard_menu_commands[0];

[[nodiscard]] constexpr const StandardMenuCommandDescriptor* find_standard_menu_command(
    StandardMenuCommand command) noexcept {
    for (const auto& descriptor : standard_menu_commands)
        if (descriptor.kind == command) return &descriptor;
    return nullptr;
}

[[nodiscard]] constexpr const StandardMenuCommandDescriptor* find_standard_menu_command(
    std::string_view public_name) noexcept {
    for (const auto& descriptor : standard_menu_commands)
        if (descriptor.public_name == public_name) return &descriptor;
    return nullptr;
}

[[nodiscard]] constexpr const StandardMenuCommandDescriptor* find_standard_menu_command(
    std::uint32_t storage_id, std::string_view storage_namespace = default_standard_command_namespace) noexcept {
    for (const auto& descriptor : standard_menu_commands)
        if (descriptor.storage_id == storage_id && descriptor.storage_namespace == storage_namespace) return &descriptor;
    return nullptr;
}

struct PropertyDescriptor {
    PropertyId id{};
    DescriptorOwner owner = DescriptorOwner::control;
    PropertySurface surface = PropertySurface::control_payload;
    ControlKind control_kind = ControlKind::panel;
    std::size_t order = 0;
    std::string_view xml_name;
    std::string_view api_name;
    std::u8string_view russian_name;
    std::u8string_view platform_type;
    ValueKind value_kind = ValueKind::unknown;
    ValueCodec value_codec = ValueCodec::unclassified;
    ApiAccess api_access = ApiAccess::unknown;
    VersionMask version_mask = VersionMask::none;
    PersistenceClass persistence = PersistenceClass::unclassified;
    StorageCodec storage_codec = StorageCodec::unclassified;
    DefaultValue default_value{};
    std::string_view enumeration_type{};
    std::span<const std::string_view> enumeration_members{};
    std::optional<FormExtensionKind> extension_kind{};
    bool designer_only = false;
    bool allows_undefined = false;
    StorageRecordFamily storage_record = StorageRecordFamily::none;
    std::span<const StorageRecordLayout> storage_generations{};
    std::optional<std::uint32_t> authoring_id{};
};

struct TableColumnEnumerationMember {
    std::string_view name;
    std::uint32_t storage_value;
};

// Один именованный контракт для форматирования документа, строк, колонок и ячеек.
enum class SpreadsheetFormatRole { area, drawing };
struct SpreadsheetDrawingBorderDescriptor {
    std::string_view name;
    std::u8string_view russian_name;
    unsigned mask;
};
inline constexpr std::array spreadsheet_drawing_borders{
    SpreadsheetDrawingBorderDescriptor{"LeftBorder", u8"ГраницаСлева", 1},
    SpreadsheetDrawingBorderDescriptor{"TopBorder", u8"ГраницаСверху", 2},
    SpreadsheetDrawingBorderDescriptor{"RightBorder", u8"ГраницаСправа", 4},
    SpreadsheetDrawingBorderDescriptor{"BottomBorder", u8"ГраницаСнизу", 8},
};
[[nodiscard]] std::span<const PropertyDescriptor> spreadsheet_format_properties(
    SpreadsheetFormatRole role = SpreadsheetFormatRole::area);
template<class Value>
struct SpreadsheetViewProperty {
    std::string_view name;
    Value SpreadsheetViewSettings::* member;
    std::size_t slot;
    bool document_only = false;
};

inline constexpr std::string_view spreadsheet_step_direction_type = "SpreadsheetDocumentStepDirectionType";
inline constexpr std::array<std::string_view, 3> spreadsheet_step_directions{"ByRows", "ByColumns", "WithoutMove"};

inline constexpr std::array spreadsheet_area_kinds{
    std::pair{"Table", SpreadsheetAreaKind::table},
    std::pair{"Rows", SpreadsheetAreaKind::rows},
    std::pair{"Columns", SpreadsheetAreaKind::columns},
    std::pair{"Rectangle", SpreadsheetAreaKind::rectangle},
};

inline constexpr std::array spreadsheet_view_numbers{
    SpreadsheetViewProperty{"CurrentColumn", &SpreadsheetViewSettings::current_column, 1},
    SpreadsheetViewProperty{"CurrentRow", &SpreadsheetViewSettings::current_row, 2},
    SpreadsheetViewProperty{"Scale", &SpreadsheetViewSettings::scale, 3},
    SpreadsheetViewProperty{"FixedColumn", &SpreadsheetViewSettings::fixed_column, 11},
    // The version 3 field follows the variable-length selection collections.
    SpreadsheetViewProperty{"FixedColumnRow", &SpreadsheetViewSettings::fixed_column_row, 0},
    SpreadsheetViewProperty{"FixedRow", &SpreadsheetViewSettings::fixed_row, 12},
    SpreadsheetViewProperty{"FixationPointColumn", &SpreadsheetViewSettings::fixation_point_column, 13},
    SpreadsheetViewProperty{"FixationPointRow", &SpreadsheetViewSettings::fixation_point_row, 14},
    SpreadsheetViewProperty{"TopFixationPointColumn", &SpreadsheetViewSettings::top_fixation_point_column, 15},
    SpreadsheetViewProperty{"TopFixationPointRow", &SpreadsheetViewSettings::top_fixation_point_row, 16},
    SpreadsheetViewProperty{"ScreenBeginPointColumn", &SpreadsheetViewSettings::screen_begin_point_column, 17},
    SpreadsheetViewProperty{"ScreenBeginPointRow", &SpreadsheetViewSettings::screen_begin_point_row, 18},
};

inline constexpr std::array spreadsheet_view_flags{
    SpreadsheetViewProperty{"ShowGrid", &SpreadsheetViewSettings::show_grid, 4, true},
    SpreadsheetViewProperty{"ShowHeaders", &SpreadsheetViewSettings::show_headers, 5, true},
    SpreadsheetViewProperty{"ShowNames", &SpreadsheetViewSettings::show_names, 6},
    SpreadsheetViewProperty{"ShowGroups", &SpreadsheetViewSettings::show_groups, 7, true},
    SpreadsheetViewProperty{"ShowGroupsText", &SpreadsheetViewSettings::show_groups_text, 8, true},
    SpreadsheetViewProperty{"ShowPageBreaks", &SpreadsheetViewSettings::show_page_breaks, 9},
    SpreadsheetViewProperty{"BlackAndWhite", &SpreadsheetViewSettings::black_and_white, 10, true},
    SpreadsheetViewProperty{"ShowNamedRowsAndColumns", &SpreadsheetViewSettings::show_named_rows_and_columns, 19},
    SpreadsheetViewProperty{"ShowNamedRowsAndColumnsText", &SpreadsheetViewSettings::show_named_rows_and_columns_text, 20},
    SpreadsheetViewProperty{"ShowComments", &SpreadsheetViewSettings::show_comments, 22},
};

enum class SpreadsheetPrintValue { number, length, flag, text, enumeration };

struct SpreadsheetPrintProperty {
    unsigned key;
    std::string_view name;
    SpreadsheetPrintValue value;
    std::span<const std::pair<std::string_view, int>> members{};
};

inline constexpr std::pair<std::string_view, int> spreadsheet_page_orientations[]{
    {"Portrait", 1}, {"Landscape", 2},
};
inline constexpr std::pair<std::string_view, int> spreadsheet_print_accuracy[]{
    {"Auto", 0}, {"Accurate", 1},
};
inline constexpr std::pair<std::string_view, int> spreadsheet_duplex_types[]{
    {"None", 1}, {"FlipPagesLeft", 2}, {"FlipPagesUp", 3}, {"UsePrinterSettings", 4},
};
inline constexpr std::pair<std::string_view, int> spreadsheet_page_placement_alternation[]{
    {"Auto", 0}, {"DontUse", 1}, {"MirrorOnLeft", 2}, {"MirrorOnTop", 3},
};

inline constexpr SpreadsheetPrintProperty spreadsheet_print_properties[]{
    {0, "Paper", SpreadsheetPrintValue::number},
    {0, "PageSize", SpreadsheetPrintValue::text},
    {1, "PageOrientation", SpreadsheetPrintValue::enumeration, spreadsheet_page_orientations},
    {2, "Scale", SpreadsheetPrintValue::number},
    {3, "Collate", SpreadsheetPrintValue::flag},
    {4, "Copies", SpreadsheetPrintValue::number},
    {5, "PerPage", SpreadsheetPrintValue::number},
    {6, "TopMargin", SpreadsheetPrintValue::length},
    {7, "LeftMargin", SpreadsheetPrintValue::length},
    {8, "BottomMargin", SpreadsheetPrintValue::length},
    {9, "RightMargin", SpreadsheetPrintValue::length},
    {10, "HeaderSize", SpreadsheetPrintValue::length},
    {11, "FooterSize", SpreadsheetPrintValue::length},
    {12, "FitToPage", SpreadsheetPrintValue::flag},
    {13, "BlackAndWhite", SpreadsheetPrintValue::flag},
    {14, "PrinterName", SpreadsheetPrintValue::text},
    {15, "PaperSource", SpreadsheetPrintValue::number},
    {16, "PageWidth", SpreadsheetPrintValue::number},
    {17, "PageHeight", SpreadsheetPrintValue::number},
    {18, "PrintAccuracy", SpreadsheetPrintValue::enumeration, spreadsheet_print_accuracy},
    {19, "DuplexType", SpreadsheetPrintValue::enumeration, spreadsheet_duplex_types},
    {20, "PagePlacementAlternation", SpreadsheetPrintValue::enumeration, spreadsheet_page_placement_alternation},
    {21, "FirstPageNumber", SpreadsheetPrintValue::number},
};

inline constexpr std::string_view spreadsheet_pivot_table_class = "becedbec-8c60-4ebe-a946-2773c7749c9c";
inline constexpr std::array<std::string_view, 3> pivot_dimension_attribute_placements{
    "WithDimensions", "Separately", "Together"};
inline constexpr std::array<std::string_view, 3> pivot_dimension_placements{
    "Together", "Separately", "SeparatelyAndInTotalsOnly"};
inline constexpr std::array<std::string_view, 22> pivot_standard_appearances{
    "None", "Stone", "Classic", "Classic2", "Classic3", "Spring", "Summer", "Autumn", "Winter",
    "Asphalt", "Copper", "Bronze", "Platinum", "Silver", "Turquoise", "Sand", "Grass", "Ice",
    "Orange", "Textile", "Wood", "Interface"};
inline constexpr std::array<std::string_view, 2> pivot_lines_show_modes{"Auto", "Always"};

struct SpreadsheetPivotProperty {
    std::string_view name;
    std::size_t slot;
    std::int64_t default_value = 0;
    ValueCodec value_codec = ValueCodec::integer;
    std::string_view enumeration_type{};
    std::span<const std::string_view> members{};
    [[nodiscard]] std::optional<std::int64_t> storage_value(const PropertyValue& value) const;
    [[nodiscard]] PropertyValue model_value(std::int64_t value) const;
};

inline constexpr std::array spreadsheet_pivot_properties{
    SpreadsheetPivotProperty{"ShowFields", 1, 1, ValueCodec::boolean},
    SpreadsheetPivotProperty{"MeasuresAxis", 2, 1, ValueCodec::integer32},
    SpreadsheetPivotProperty{"HorizontalRows", 3},
    SpreadsheetPivotProperty{"VerticalRows", 4},
    SpreadsheetPivotProperty{"HorizontalColumns", 5},
    SpreadsheetPivotProperty{"VerticalColumns", 6},
    SpreadsheetPivotProperty{"HorizontalOveralls", 7},
    SpreadsheetPivotProperty{"VerticalOveralls", 8},
    SpreadsheetPivotProperty{"HorizontalFullSize", 9},
    SpreadsheetPivotProperty{"VerticalFullSize", 10},
    SpreadsheetPivotProperty{"HorizontalFieldsArea", 11},
    SpreadsheetPivotProperty{"VerticalFieldsArea", 12},
    SpreadsheetPivotProperty{"HorizontalEmptyArea", 13},
    SpreadsheetPivotProperty{"VerticalEmptyArea", 14},
    SpreadsheetPivotProperty{"AutoFixation", 15, 0, ValueCodec::boolean},
    SpreadsheetPivotProperty{"RowsGroupping", 16, 1, ValueCodec::boolean},
    SpreadsheetPivotProperty{"ColumnsGroupping", 17, 1, ValueCodec::boolean},
    SpreadsheetPivotProperty{"TotalRowsOnTop", 18, 1, ValueCodec::boolean},
    SpreadsheetPivotProperty{"TotalColumnsOnLeft", 19, 1, ValueCodec::boolean},
    SpreadsheetPivotProperty{"DimensionAttributePlacementInRows", 20, 1, ValueCodec::enumeration,
        "DimensionAttributePlacementType", pivot_dimension_attribute_placements},
    SpreadsheetPivotProperty{"DimensionAttributePlacementInColumns", 21, 1, ValueCodec::enumeration,
        "DimensionAttributePlacementType", pivot_dimension_attribute_placements},
    SpreadsheetPivotProperty{"DimensionsPlacementOnRows", 22, 1, ValueCodec::enumeration,
        "DimensionPlacementType", pivot_dimension_placements},
    SpreadsheetPivotProperty{"DimensionsPlacementOnColumns", 23, 1, ValueCodec::enumeration,
        "DimensionPlacementType", pivot_dimension_placements},
    SpreadsheetPivotProperty{"StandardAppearance", 25, 0, ValueCodec::enumeration,
        "StandardAppearance", pivot_standard_appearances},
    SpreadsheetPivotProperty{"HorizontalAdditionalSize", 26},
    SpreadsheetPivotProperty{"VerticalAdditionalSize", 27},
    SpreadsheetPivotProperty{"ShowLines", 28, 0, ValueCodec::enumeration,
        "PivotTableLinesShowType", pivot_lines_show_modes},
};

struct SpreadsheetHeaderFooterDescriptor {
    std::string_view name;
    std::size_t slot;
};
inline constexpr std::array spreadsheet_header_footer_parts{
    SpreadsheetHeaderFooterDescriptor{"LeftHeader", 7},
    SpreadsheetHeaderFooterDescriptor{"CenterHeader", 9},
    SpreadsheetHeaderFooterDescriptor{"RightHeader", 11},
    SpreadsheetHeaderFooterDescriptor{"LeftFooter", 8},
    SpreadsheetHeaderFooterDescriptor{"CenterFooter", 10},
    SpreadsheetHeaderFooterDescriptor{"RightFooter", 12},
};
inline constexpr std::array spreadsheet_cell_editor_kinds{
    ControlKind::input_field, ControlKind::check_box, ControlKind::choice_field};
[[nodiscard]] std::span<const PropertyDescriptor> spreadsheet_cell_editor_properties(
    std::optional<ControlKind> kind = std::nullopt);
struct SpreadsheetDrawingDescriptor {
    SpreadsheetDrawingKind kind;
    std::string_view name;
    std::uint32_t storage_value;
};
inline constexpr SpreadsheetDrawingDescriptor spreadsheet_drawing_kinds[]{
    {SpreadsheetDrawingKind::line, "Line", 1},
    {SpreadsheetDrawingKind::rectangle, "Rectangle", 2},
    {SpreadsheetDrawingKind::text, "Text", 3},
    {SpreadsheetDrawingKind::object, "Object", 4},
    {SpreadsheetDrawingKind::picture, "Picture", 5},
    {SpreadsheetDrawingKind::comment, "Comment", 6},
    {SpreadsheetDrawingKind::ellipse, "Ellipse", 7},
    {SpreadsheetDrawingKind::group, "Group", 8},
    {SpreadsheetDrawingKind::chart, "Chart", 10},
};
inline constexpr std::string_view spreadsheet_picture_sizes[]{
    "RealSize", "Stretch", "Proportionally", "Tile", "AutoSize", "RealSizeIgnoreScale",
    "AutoSizeIgnoreScale", "ByFontSize",
};
struct TableColumnLegacyEnumerationProjection {
    std::size_t storage_slot;
    std::uint32_t maximum_value;
};
struct TableColumnEnumerationDescriptor {
    std::string_view name;
    std::u8string_view russian_name;
    EnumerationValue TableColumn::*member;
    std::string_view enumeration_type;
    std::u8string_view platform_type;
    std::string_view default_member;
    std::span<const TableColumnEnumerationMember> members;
    std::size_t storage_slot;
    std::optional<TableColumnLegacyEnumerationProjection> legacy_projection = std::nullopt;
    std::string_view standard_picture_default{};

    [[nodiscard]] constexpr std::string_view default_member_for(bool standard_picture) const noexcept {
        return standard_picture && !standard_picture_default.empty() ? standard_picture_default : default_member;
    }
};

struct TableColumnBooleanDescriptor {
    std::string_view name;
    std::u8string_view russian_name;
    bool TableColumn::*member;
    bool default_value;
    std::optional<std::uint32_t> mask;
    bool inverted = false;
    std::optional<std::uint32_t> authoring_id{};
};

using TableColumnPictureMember = std::optional<PictureRef> TableColumn::*;
struct TableColumnUnsignedField {
    std::uint32_t TableColumn::*member;
    std::uint32_t default_value;
    std::uint32_t authoring_id;
};

struct TableColumnPresentationDescriptor {
    std::string_view name;
    std::u8string_view russian_name;
    std::variant<LocalizedStringValue TableColumn::*, FontValue TableColumn::*,
        ColorValue TableColumn::*, TableColumnPictureMember, TableColumnUnsignedField> member;
    ValueCodec value_codec;
    std::u8string_view platform_type;
    std::size_t storage_slot;
};

enum class ChartSeriesStorage : std::uint8_t { row, style, companion, computed };
enum class ChartSeriesFixed : std::uint8_t { none, text, value, color, marker };
struct ChartSeriesPropertyDescriptor {
    PropertyId id;
    std::string_view name;
    std::u8string_view russian_name;
    ValueCodec value_codec;
    std::u8string_view russian_type;
    ChartSeriesStorage storage;
    std::size_t slot;
    ChartSeriesFixed fixed = ChartSeriesFixed::none;
    std::string_view enumeration_type;
    std::span<const std::string_view> members;
    PropertyValue default_value{UndefinedValue{}};
    bool read_only = false;
    bool normal_runtime_only = false;
};
using ConstChartSeriesObject = std::variant<const ChartSeries*, const ChartSummarySeries*>;
using ChartSeriesObject = std::variant<ChartSeries*, ChartSummarySeries*>;
[[nodiscard]] std::span<const ChartSeriesPropertyDescriptor> chart_series_property_descriptors() noexcept;
[[nodiscard]] std::span<const ChartSeriesPropertyDescriptor> chart_trendline_property_descriptors() noexcept;
[[nodiscard]] std::optional<PropertyValue> chart_series_property_value(ConstChartSeriesObject object, const ChartSeriesPropertyDescriptor& field);
void set_chart_series_property_value(ChartSeriesObject object, const ChartSeriesPropertyDescriptor& field, PropertyValue value);
void reset_chart_series_property_value(ChartSeriesObject object, const ChartSeriesPropertyDescriptor& field);

struct ChartScaleOwnerDescriptor {
    PropertyId id;
    std::string_view name;
    std::u8string_view russian_name;
    ChartScaleKind kind;
    ChartScale ChartArea::*member;
    bool tail;
    std::size_t record_offset;
};
enum class ChartScaleNumericPolicy : std::uint8_t { none, nonnegative_decimal, signed_decimal, rounded_wrapped_int32, unit_decimal };
struct ChartScalePropertyDescriptor {
    PropertyId id;
    std::string_view name;
    std::u8string_view russian_name;
    ValueCodec value_codec;
    std::optional<PropertyValue> ChartScale::*member;
    std::size_t record_offset;
    std::string_view enumeration_type;
    std::span<const std::string_view> members;
    std::size_t default_ordinal = 0;
    std::u8string_view russian_type;
    ChartScaleNumericPolicy numeric_policy = ChartScaleNumericPolicy::none;
    std::optional<PropertyValue> native_default = std::nullopt;
};
[[nodiscard]] std::span<const ChartScaleOwnerDescriptor> chart_scale_owner_descriptors() noexcept;
[[nodiscard]] std::span<const ChartScalePropertyDescriptor> chart_scale_property_descriptors() noexcept;

[[nodiscard]] std::span<const ChartScalePropertyDescriptor> chart_label_area_property_descriptors() noexcept;
[[nodiscard]] PropertyValue chart_scale_property_default(const ChartScalePropertyDescriptor& field);
[[nodiscard]] const PropertyValue* chart_scale_property_value(const ChartScale& scale, const ChartScalePropertyDescriptor& field) noexcept;
void set_chart_scale_property_value(ChartScale& scale, const ChartScalePropertyDescriptor& field, PropertyValue value);
void reset_chart_scale_property_value(ChartScale& scale, const ChartScalePropertyDescriptor& field);

enum class ChartScaleCompanionBase : std::uint8_t { middle, cells_end };
enum class ChartScaleCompanionValue : std::uint8_t { ordinal, equals, differs };
struct ChartScaleCompanionDescriptor {
    ChartScaleKind owner;
    PropertyId property;
    ChartScaleCompanionBase base;
    std::size_t offset;
    ChartScaleCompanionValue value;
    std::size_t compared_ordinal;
};
[[nodiscard]] std::span<const ChartScaleCompanionDescriptor> chart_scale_companion_descriptors() noexcept;

struct GeographicalSchemaAreaPropertyDescriptor {
    std::string_view name;
    std::u8string_view russian_name;
    std::size_t storage_slot;
    std::variant<bool GeographicalSchema::*, std::int64_t GeographicalSchema::*> member;
};

struct GeographicalSchemaAreaDescriptor {
    std::string_view name;
    std::u8string_view russian_name;
    std::size_t storage_slot;
    std::span<const GeographicalSchemaAreaPropertyDescriptor> properties;
};

[[nodiscard]] std::span<const GeographicalSchemaAreaDescriptor> geographical_schema_areas() noexcept;

struct ChartAreaPropertyDescriptor {
    PropertyId id{};
    std::string_view name;
    std::u8string_view russian_name;
    ValueCodec value_codec = ValueCodec::unclassified;
    DecimalValue ChartArea::*coordinate = nullptr;
    std::size_t coordinate_offset = 0;
    std::string_view plot_default;
    std::string_view legend_default;
    std::string_view title_default;
};

struct ChartAreaBooleanDescriptor {
    PropertyId id{};
    std::string_view name;
    std::u8string_view russian_name;
    ChartAreaKind kind = ChartAreaKind::none;
    std::optional<bool> ChartArea::*member = nullptr;
    std::size_t storage_offset = 0;
    bool default_value = false;
    bool after_values = false;
};

struct ChartPlotFormatDescriptor {
    PropertyId id{};
    std::string_view name;
    std::u8string_view russian_name;
    ValueCodec value_codec = ValueCodec::unclassified;
    std::optional<PropertyValue> ChartArea::*text = nullptr;
    std::optional<EnumerationValue> ChartArea::*enumeration = nullptr;
    std::string_view enumeration_type;
    std::span<const std::string_view> members;
    std::size_t default_ordinal = 0;
    std::size_t storage_offset = 0;
};

[[nodiscard]] std::span<const ChartPlotFormatDescriptor> chart_plot_format_descriptors() noexcept;
[[nodiscard]] const ChartPlotFormatDescriptor* find_chart_plot_format(PropertyId id) noexcept;

struct LineFamilyDescriptor {
    std::string_view name;
    std::string_view guid;
    std::span<const std::string_view> members;
};
[[nodiscard]] std::span<const LineFamilyDescriptor> line_family_descriptors() noexcept;

struct ChartAreaStyleDescriptor {
    PropertyId id{};
    std::string_view name;
    std::u8string_view russian_name;
    ChartAreaKind kind = ChartAreaKind::none;
    std::optional<BorderValue> ChartArea::*border = nullptr;
    std::optional<FontValue> ChartArea::*font = nullptr;
    std::size_t storage_offset = 0;
    std::optional<LineValue> ChartArea::*line = nullptr;
};

[[nodiscard]] std::span<const ChartAreaStyleDescriptor> chart_area_style_descriptors() noexcept;
[[nodiscard]] const ChartAreaStyleDescriptor* find_chart_area_style(ChartAreaKind kind, PropertyId id) noexcept;

enum class ChartAreaColorDefault : std::uint8_t { automatic, form_back, form_text, border, white, surface };

struct ChartAreaColorDescriptor {
    PropertyId id{};
    std::string_view name;
    std::u8string_view russian_name;
    ChartAreaKind kind = ChartAreaKind::none;
    std::optional<ColorValue> ChartArea::*member = nullptr;
    std::size_t storage_offset = 0;
    std::size_t companion_from_end = 0;
    ChartAreaColorDefault default_kind = ChartAreaColorDefault::automatic;
};

[[nodiscard]] std::span<const ChartAreaColorDescriptor> chart_area_color_descriptors() noexcept;
[[nodiscard]] const ChartAreaColorDescriptor* find_chart_area_color(ChartAreaKind kind, PropertyId id) noexcept;
[[nodiscard]] ColorValue chart_area_color_default(ChartAreaColorDefault kind);
[[nodiscard]] std::span<const ChartAreaBooleanDescriptor> chart_area_boolean_descriptors() noexcept;
[[nodiscard]] const ChartAreaBooleanDescriptor* find_chart_area_boolean(ChartAreaKind kind, PropertyId id) noexcept;
[[nodiscard]] std::span<const ChartAreaPropertyDescriptor> chart_area_property_descriptors() noexcept;
[[nodiscard]] std::span<const std::string_view> chart_area_placements(ChartAreaKind kind) noexcept;
[[nodiscard]] const ChartAreaPropertyDescriptor* find_chart_area_property(PropertyId id) noexcept;

struct EventDescriptor {
    DescriptorOwner owner = DescriptorOwner::control;
    ControlKind control_kind = ControlKind::panel;
    std::size_t order = 0;
    std::string_view xml_name;
    std::string_view api_name;
    std::u8string_view russian_name;
    VersionMask version_mask = VersionMask::none;
    PersistenceClass persistence = PersistenceClass::unclassified;
    StorageCodec storage_codec = StorageCodec::unclassified;
    std::string_view storage_tag;
    std::optional<std::uint32_t> storage_event_id{};
    std::span<const FormExtensionKind> extension_kinds{};
};

[[nodiscard]] std::span<const EventDescriptor> spreadsheet_cell_editor_events();

// Empty scope denotes the common Form table, not an arbitrary extension table.
[[nodiscard]] bool form_event_uses_table(const EventDescriptor& event,
    std::optional<FormExtensionKind> extension) noexcept;

struct PlatformValueTypeDescriptor {
    std::string_view name;
    std::string_view guid;
};

[[nodiscard]] std::span<const PlatformValueTypeDescriptor> platform_value_type_descriptors() noexcept;

struct StandardPictureDescriptor {
    std::string_view runtime_name;
    std::u8string_view russian_name;
    std::string_view guid;
    std::int32_t storage_id = 0;
};

struct MetamodelCoverage {
    std::string_view target_platform_version = "8.5.1.1343";
    std::size_t target_control_count = 0;
    std::size_t excluded_control_count = 0;
    std::size_t excluded_control_property_occurrences = 0;
    std::size_t control_count = 0;
    std::size_t control_property_occurrences = 0;
    std::size_t unique_control_property_names = 0;
    std::size_t control_event_occurrences = 0;
    std::size_t unique_control_event_names = 0;
    std::size_t form_property_count = 0;
    std::size_t form_event_count = 0;
    std::size_t control_extension_property_count = 0;
    std::size_t panel_placement_property_count = 0;
    std::size_t unclassified_properties = 0;
    std::size_t unclassified_events = 0;
    std::size_t unknown_value_kinds = 0;
    std::size_t unclassified_value_codecs = 0;
    std::size_t unknown_defaults = 0;
    std::size_t missing_storage_codecs = 0;
    std::size_t property_id_collisions = 0;
    bool release_ready = false;
};

class Metamodel {
public:
    Metamodel(const Metamodel&) = delete;
    Metamodel& operator=(const Metamodel&) = delete;
    ~Metamodel();

    [[nodiscard]] static const Metamodel& instance();

    [[nodiscard]] std::span<const ControlDescriptor> controls() const noexcept;
    [[nodiscard]] std::span<const PropertyDescriptor> form_properties() const noexcept;
    [[nodiscard]] std::span<const PropertyDescriptor> root_panel_properties() const noexcept;
    [[nodiscard]] std::span<const PropertyDescriptor> form_extension_properties() const noexcept;
    [[nodiscard]] std::span<const PropertyDescriptor> form_extension_properties(
        FormExtensionKind kind) const noexcept;
    [[nodiscard]] std::span<const EventDescriptor> form_events() const noexcept;
    [[nodiscard]] std::span<const PropertyDescriptor> control_extension_properties() const noexcept;
    [[nodiscard]] std::span<const PropertyDescriptor> panel_placement_properties() const noexcept;
    [[nodiscard]] std::span<const PropertyDescriptor> properties_for(
        ControlKind kind) const noexcept;
    [[nodiscard]] std::span<const EventDescriptor> events_for(
        ControlKind kind) const noexcept;

    [[nodiscard]] const ControlDescriptor& control(ControlKind kind) const;
    [[nodiscard]] const ControlDescriptor* control_by_guid(std::string_view guid) const noexcept;
    [[nodiscard]] const ControlDescriptor* control_by_public_name(
        std::string_view name) const noexcept;
    [[nodiscard]] const ControlDescriptor* control_by_api_name(
        std::string_view name) const noexcept;
    [[nodiscard]] const ControlDescriptor* control_by_russian_name(
        std::u8string_view name) const noexcept;
    [[nodiscard]] const PropertyDescriptor* property(
        ControlKind kind,
        std::string_view name) const noexcept;
    [[nodiscard]] const PropertyDescriptor* property(
        ControlKind kind,
        PropertyId id) const noexcept;
    [[nodiscard]] const PropertyDescriptor* form_property(
        std::string_view name) const noexcept;
    [[nodiscard]] const PropertyDescriptor* form_property(PropertyId id) const noexcept;
    [[nodiscard]] const PropertyDescriptor* root_panel_property(
        std::string_view name) const noexcept;
    [[nodiscard]] const PropertyDescriptor* root_panel_property(PropertyId id) const noexcept;
    [[nodiscard]] const PropertyDescriptor* form_extension_property(
        FormExtensionKind kind, std::string_view name) const noexcept;
    [[nodiscard]] const PropertyDescriptor* form_extension_property(
        FormExtensionKind kind, PropertyId id) const noexcept;
    [[nodiscard]] const EventDescriptor* event(
        ControlKind kind,
        std::string_view name) const noexcept;
    [[nodiscard]] const EventDescriptor* form_event(std::string_view name) const noexcept;
    [[nodiscard]] const MetamodelCoverage& coverage() const noexcept;

private:
    struct Impl;

    Metamodel();

    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] std::span<const ControlDescriptor> control_descriptors() noexcept;
[[nodiscard]] std::span<const PropertyDescriptor> form_property_descriptors() noexcept;
[[nodiscard]] std::span<const PropertyDescriptor> form_extension_property_descriptors() noexcept;
[[nodiscard]] std::span<const EventDescriptor> form_event_descriptors() noexcept;
[[nodiscard]] std::span<const PropertyDescriptor> control_extension_property_descriptors() noexcept;
[[nodiscard]] std::span<const PropertyDescriptor> panel_placement_property_descriptors() noexcept;
[[nodiscard]] std::span<const PropertyDescriptor> property_descriptors(
    ControlKind kind) noexcept;
[[nodiscard]] std::span<const EventDescriptor> event_descriptors(ControlKind kind) noexcept;
// Свойства вложенных редакторов используют дескрипторы исходного контрола.
inline constexpr std::initializer_list<std::string_view> table_column_input_boolean_properties{
    "Enabled", "ReadOnly", "Wrap", "ChooseType", "ChoiceButton", "OpenButton", "ClearButton",
    "SpinButton", "ChoiceListButton", "MarkNegatives", "FixFractionalLength", "AutoMarkIncomplete",
    "AutoChoiceIncomplete", "Transparent", "ListChoiceMode", "MultiLine", "ExtendedEdit", "PasswordMode", "TextEdit"};

inline constexpr std::array<std::string_view, 3> table_column_input_scalar_properties{"Mask", "MinValue", "MaxValue"};

inline constexpr auto table_column_input_properties = [] {
    constexpr std::array<std::string_view, 24> other_properties{
        "BorderColor", "Border", "HorizontalAlign", "VerticalAlign", "ChoiceListHeight", "ChoiceListWidth",
        "IncompleteChoiceMode", "Format", "BackColor", "TextColor", "FieldBackColor", "FieldTextColor",
        "ButtonBackColor", "ButtonTextColor", "HorizontalScrollBar", "VerticalScrollBar", "ValueListItemType", "TypeLinkItem",
        "Picture", "ChoiceButtonPicture", "Shortcut", "ClientOSInfo", "ClientInterfaceTheme", "ClientInterfaceScale"};
    std::array<std::string_view, table_column_input_boolean_properties.size() + other_properties.size() +
        table_column_input_scalar_properties.size() + 2> names{};
    std::size_t index = 0;
    for (const auto name : table_column_input_boolean_properties) names[index++] = name;
    for (const auto name : other_properties) names[index++] = name;
    for (const auto name : table_column_input_scalar_properties) names[index++] = name;
    names[index++] = "ToolTip";
    names[index] = "Font";
    return names;
}();

inline constexpr std::array<std::string_view, 21> table_column_check_box_properties{
    "Enabled", "Transparent", "BorderColor", "Border", "HorizontalAlign", "VerticalAlign",
    "BackColor", "TextColor", "FieldBackColor", "FieldTextColor", "ButtonBackColor", "ButtonTextColor",
    "TitleLocation", "ThreeState", "UseNumericValue", "Caption", "ToolTip", "Font",
    "ClientOSInfo", "ClientInterfaceTheme", "ClientInterfaceScale"};
inline constexpr std::array<std::string_view, 25> table_column_choice_field_properties{
    "Enabled", "ReadOnly", "ChoiceButton", "OpenButton", "ClearButton", "SpinButton", "Transparent",
    "TextEdit", "BorderColor", "Border", "ChoiceListHeight", "ChoiceListWidth", "BackColor", "TextColor", "FieldBackColor", "FieldTextColor",
    "ButtonBackColor", "ButtonTextColor", "Picture", "ChoiceButtonPicture", "ToolTip", "Font",
    "ClientOSInfo", "ClientInterfaceTheme", "ClientInterfaceScale"};

[[nodiscard]] constexpr std::span<const std::string_view> table_column_editor_property_names(ControlKind kind) noexcept {
    switch (kind) {
        case ControlKind::input_field: return table_column_input_properties;
        case ControlKind::check_box: return table_column_check_box_properties;
        case ControlKind::choice_field: return table_column_choice_field_properties;
        default: return {};
    }
}

[[nodiscard]] std::span<const TableColumnBooleanDescriptor> table_column_boolean_descriptors() noexcept;
[[nodiscard]] std::span<const TableColumnPresentationDescriptor> table_column_presentation_descriptors() noexcept;
[[nodiscard]] std::span<const TableColumnEnumerationDescriptor> table_column_enumeration_descriptors() noexcept;
[[nodiscard]] std::span<const TableSourceExtensionDescriptor> table_source_extension_descriptors() noexcept;
[[nodiscard]] const TableSourceExtensionDescriptor* find_table_source_extension(TableSourceExtensionKind kind) noexcept;
[[nodiscard]] TableRowKind table_row_kind(std::optional<TableSourceExtensionKind> source,
    const TypeDomainPatternValue* type, const ::oof::MetadataContext* metadata,
    std::optional<FormExtensionKind> main_extension, std::string_view main_member);
[[nodiscard]] TableRowKind table_row_kind(const OrdinaryFormDocument& document, const ControlNode& table);
[[nodiscard]] std::span<const TableSourceFieldDescriptor> table_source_fields(
    std::optional<TableSourceExtensionKind> source, TableRowKind rows) noexcept;
[[nodiscard]] std::span<const PropertyDescriptor> table_source_property_descriptors(TableSourceExtensionKind kind) noexcept;
[[nodiscard]] std::span<const PropertyDescriptor> input_field_extension_property_descriptors(InputFieldExtensionKind kind) noexcept;
[[nodiscard]] std::span<const EventDescriptor> table_source_event_descriptors(TableSourceExtensionKind kind) noexcept;
enum class TableEventRecord { grid, value_tree };
[[nodiscard]] std::span<const EventDescriptor> table_event_descriptors(TableEventRecord record) noexcept;
[[nodiscard]] std::span<const StandardPictureDescriptor> standard_picture_descriptors() noexcept;
[[nodiscard]] const StandardPictureDescriptor* find_standard_picture(std::string_view runtime_name) noexcept;
[[nodiscard]] const StandardPictureDescriptor* find_standard_picture_by_guid(std::string_view guid) noexcept;
[[nodiscard]] const StandardPictureDescriptor* find_standard_picture_by_storage_id(std::int32_t storage_id) noexcept;
[[nodiscard]] const ControlDescriptor& descriptor_for(ControlKind kind);
[[nodiscard]] const ControlDescriptor* find_by_guid(std::string_view guid) noexcept;
[[nodiscard]] const ControlDescriptor* find_by_public_name(std::string_view name) noexcept;
[[nodiscard]] const ControlDescriptor* find_by_api_name(std::string_view name) noexcept;
[[nodiscard]] const ControlDescriptor* find_by_russian_name(std::u8string_view name) noexcept;
[[nodiscard]] const PropertyDescriptor* find_property(
    ControlKind kind,
    std::string_view name) noexcept;
[[nodiscard]] const PropertyDescriptor* find_property(
    ControlKind kind,
    PropertyId id) noexcept;
[[nodiscard]] const PropertyDescriptor* find_form_property(std::string_view name) noexcept;
[[nodiscard]] const PropertyDescriptor* find_form_property(PropertyId id) noexcept;
[[nodiscard]] const PropertyDescriptor* find_form_extension_property(
    FormExtensionKind kind, std::string_view name) noexcept;
[[nodiscard]] const PropertyDescriptor* find_form_extension_property(
    FormExtensionKind kind, PropertyId id) noexcept;
[[nodiscard]] const EventDescriptor* find_event(
    ControlKind kind,
    std::string_view name) noexcept;
[[nodiscard]] const PropertyDescriptor* find_property(const ControlNode& control, std::string_view name) noexcept;
[[nodiscard]] const PropertyDescriptor* find_property(const ControlNode& control, PropertyId id) noexcept;
[[nodiscard]] const EventDescriptor* find_event(const ControlNode& control, std::string_view name) noexcept;
[[nodiscard]] const EventDescriptor* find_form_event(std::string_view name) noexcept;
[[nodiscard]] const MetamodelCoverage& metamodel_coverage() noexcept;
[[nodiscard]] std::string_view classification_name(ClassificationStatus status) noexcept;
[[nodiscard]] std::string_view persistence_name(PersistenceClass classification) noexcept;
[[nodiscard]] std::string_view storage_codec_name(StorageCodec codec) noexcept;
[[nodiscard]] std::string_view value_kind_name(ValueKind kind) noexcept;
[[nodiscard]] std::string_view value_codec_name(ValueCodec codec) noexcept;
[[nodiscard]] std::span<const ShortcutKeyDescriptor> shortcut_key_descriptors() noexcept;
[[nodiscard]] const ShortcutKeyDescriptor* find_shortcut_key(std::string_view name) noexcept;

struct NamedColorDescriptor {
    std::string_view name;
    std::u8string_view russian_name;
    std::int32_t native_kind;
    std::int32_t native_id;
};

[[nodiscard]] std::span<const NamedColorDescriptor> named_colors() noexcept;
[[nodiscard]] const NamedColorDescriptor* find_named_color(std::string_view name) noexcept;
[[nodiscard]] const NamedColorDescriptor* find_named_color(std::int32_t native_kind, std::int32_t native_id) noexcept;

struct NamedFontDescriptor {
    std::string_view name;
    std::u8string_view russian_name;
    std::int32_t native_id;
};

[[nodiscard]] std::span<const NamedFontDescriptor> named_fonts() noexcept;
[[nodiscard]] const NamedFontDescriptor* find_named_font(std::string_view name) noexcept;
[[nodiscard]] const NamedFontDescriptor* find_named_font(std::int64_t native_id) noexcept;

}  // namespace oof::model::metamodel

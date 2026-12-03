#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>

#include "oof/model/metamodel.hpp"

namespace oof::model::detail {

inline constexpr std::string_view table_tree_cell_appearance = "TreeCellAppearance";
inline constexpr std::string_view table_tree_row_appearance = "TreeRowAppearance";
inline constexpr std::string_view table_drag_auto_scroll = "DragAutoScroll";
inline constexpr std::string_view table_activate_initial_row_in_auto_mode = "ActivateInitialRowInAutoMode";
inline constexpr std::uint32_t table_activate_initial_row_flag = 0x20000U;
inline constexpr std::uint32_t table_default_grid_flags = 117643809U;
inline constexpr std::string_view table_change_row_order = "ChangeRowOrder";
inline constexpr std::string_view list_box_search_by_value = "SearchByValue";
inline constexpr std::string_view inherit_client_os_info = "InheritClientOSInfo";
inline constexpr std::string_view inherit_client_window_context = "InheritClientWindowContext";
struct WindowControlBasePath {
    ControlKind kind;
    std::array<std::size_t, 4> indices;
    std::size_t depth;
};
inline constexpr std::array window_control_base_paths{
    WindowControlBasePath{ControlKind::command_bar, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::button, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::label_decoration, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::picture_decoration, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::check_box, {2, 1, 0, 0}, 4},
    WindowControlBasePath{ControlKind::choice_field, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::radio_button, {2, 2, 0, 0}, 4},
    WindowControlBasePath{ControlKind::usual_group, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::splitter, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::progress_bar, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::track_bar, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::calendar_field, {2, 1, 0}, 3},
    WindowControlBasePath{ControlKind::text_document_field, {2, 0}, 2},
    WindowControlBasePath{ControlKind::geographical_schema_field, {2}, 1},
    WindowControlBasePath{ControlKind::graphical_schema_field, {2, 0}, 2},
};
inline constexpr std::string_view client_os_info = "ClientOSInfo";
inline constexpr std::array<std::string_view, 7> client_os_info_members{
    "Windows", "Linux", "MacOS", "iOS", "Android", "WindowsRuntime", "Aurora"};
inline constexpr std::array<unsigned, client_os_info_members.size()> client_os_info_ordinals{1, 2, 3, 4, 5, 6, 9};

inline constexpr std::array client_os_info_controls{
    ControlKind::input_field, ControlKind::label_decoration, ControlKind::picture_decoration,
    ControlKind::check_box, ControlKind::choice_field, ControlKind::usual_group, ControlKind::table,
    ControlKind::radio_button, ControlKind::splitter, ControlKind::button, ControlKind::command_bar};

[[nodiscard]] constexpr bool has_named_client_os_info(ControlKind kind) {
    return std::ranges::find(client_os_info_controls, kind) != client_os_info_controls.end();
}


inline bool table_tree_appearance_property(PropertyId id) {
    return id == PropertyId::from_name(table_tree_cell_appearance) ||
        id == PropertyId::from_name(table_tree_row_appearance);
}

inline bool table_tree_appearance_default(const OrdinaryFormDocument& document, const ControlNode& control) {
    const auto* tree = control.properties().find(PropertyId::from_name("Tree"));
    if (tree == nullptr || tree->value != PropertyValue{false}) return true;
    const auto type = document.table_source_type(control);
    return !type || type->entries.size() != 1 || type->entries.front().term != TypeDomainTerm::value_tree;
}

inline std::uint32_t table_grid_flags_for_source(const metamodel::TableSourceExtensionDescriptor* source) noexcept {
    if (!source) return table_default_grid_flags;
    return (table_default_grid_flags & ~source->grid_initial_flags_to_clear) | source->grid_initial_flags_to_set;
}

inline bool table_auto_activation_default(const TablePayload& table) {
    const auto* source = table.source_extension ? metamodel::find_table_source_extension(*table.source_extension) : nullptr;
    return (table_grid_flags_for_source(source) & table_activate_initial_row_flag) != 0;
}

struct ControlEnumSpec {
    std::string_view property;
    std::string_view type_name;
    std::span<const std::string_view> members;
    std::size_t slot;
    int default_ordinal;
    std::string_view default_qualified;
    bool allows_undefined = false;
    std::span<const int> wire_ordinals{};
};

inline constexpr std::array<std::string_view, 3> scroll_bar_use{"DontUse", "UseAlways", "AutoUse"};
inline constexpr std::array<std::string_view, 4> table_row_input_mode{
    "EndOfList", "EndOfWindow", "AfterCurrentRow", "BeforeCurrentRow"};
inline constexpr std::array<std::string_view, 2> table_selection_mode{"SingleLine", "MultiLine"};
inline constexpr std::array<std::string_view, 2> table_row_selection_mode{"Cell", "Row"};
inline constexpr std::array<std::string_view, 3> table_initial_list_view{"Beginning", "End", "Auto"};
inline constexpr std::array<std::string_view, 3> table_initial_tree_view{"NoExpand", "ExpandTopLevel", "ExpandAllLevels"};
inline constexpr std::array<std::string_view, 3> table_output{"Auto", "Enable", "Disable"};
inline constexpr std::array<std::string_view, 3> client_interface_variants{
    "Version8_0", "Version8_2", "Version8_2_OrdinaryApp"};
inline constexpr std::array<std::string_view, 8> control_client_interface_variants{
    "Inherited", "Version8_0", "Version8_2_OrdinaryApp", "Version8_2",
    "TaxiCompact", "Taxi", "TaxiMobile", "Version8_5"};
// The platform XDTO descriptor stores these names as individual interface flags.
inline constexpr std::array control_client_interface_ordinals{0, 1, 2, 4, 8, 16, 32, 64};
inline constexpr std::array<std::string_view, 3> client_interface_themes{
    "Unspecified", "Light", "Dark"};
inline constexpr std::array<std::string_view, 3> client_interface_scales{
    "Unspecified", "Compact", "Normal"};

inline constexpr std::array<ControlEnumSpec, 2> input_field_scroll_bar_specs{{
    {"HorizontalScrollBar", "ScrollBarUse", scroll_bar_use, 2, 0, "ScrollBarUse.DontUse"},
    {"VerticalScrollBar", "ScrollBarUse", scroll_bar_use, 3, 0, "ScrollBarUse.DontUse"},
}};

struct GridAppearanceProperty {
    std::string_view name;
    std::size_t slot;
    bool font;
};

inline constexpr std::array<GridAppearanceProperty, 9> grid_appearance_properties{{
    {"HeaderBackColor", 2, false}, {"HeaderTextColor", 3, false},
    {"FooterBackColor", 4, false}, {"FooterTextColor", 5, false},
    {"SelectionBackColor", 6, false}, {"SelectionTextColor", 7, false},
    {"AlternationRowBackColor", 8, false}, {"HeaderFont", 18, true}, {"FooterFont", 19, true},
}};

inline constexpr ControlEnumSpec grid_initial_list_view{
    "InitialListView", "InitialListView", table_initial_list_view, 20, 0, "InitialListView.Beginning", true};

inline constexpr std::array<ControlEnumSpec, 8> table_enum_specs{{
    {"HorizontalScrollBar", "ScrollBarUse", scroll_bar_use, 9, 2, "ScrollBarUse.AutoUse"},
    {"VerticalScrollBar", "ScrollBarUse", scroll_bar_use, 10, 2, "ScrollBarUse.AutoUse"},
    {"RowInputMode", "TableBoxRowInputMode", table_row_input_mode, 13, 0, "TableBoxRowInputMode.EndOfList"},
    {"RowSelectionMode", "TableBoxRowSelectionMode", table_row_selection_mode, 14, 0, "TableBoxRowSelectionMode.Cell"},
    {"SelectionMode", "TableBoxSelectionMode", table_selection_mode, 15, 0, "TableBoxSelectionMode.SingleLine"},
    grid_initial_list_view,
    {"InitialTreeView", "InitialTreeView", table_initial_tree_view, 21, 0, "InitialTreeView.NoExpand"},
    {"Output", "Output", table_output, 24, 0, "Output.Auto"},
}};

inline constexpr std::array<ControlEnumSpec, 2> control_base_window_enum_specs{{
    {"ClientInterfaceTheme", "ClientInterfaceTheme", client_interface_themes, 18, 1,
        "ClientInterfaceTheme.Light"},
    {"ClientInterfaceScale", "ClientInterfaceScale", client_interface_scales, 19, 2,
        "ClientInterfaceScale.Normal"},
}};

inline constexpr std::array<ControlEnumSpec, 2> picture_control_base_window_enum_specs{{
    {"ClientWindowTheme", "ClientInterfaceTheme", client_interface_themes, 18, 1, "ClientInterfaceTheme.Light"},
    {"ClientWindowScale", "ClientInterfaceScale", client_interface_scales, 19, 2, "ClientInterfaceScale.Normal"},
}};

[[nodiscard]] constexpr std::span<const ControlEnumSpec> control_window_theme_and_scale(ControlKind kind) {
    return kind == ControlKind::picture_decoration ? picture_control_base_window_enum_specs : control_base_window_enum_specs;
}

inline constexpr ControlEnumSpec control_base_interface_variant{
    "ClientInterfaceVariant", "ControlClientInterfaceVariant", control_client_interface_variants, 16, 2,
    "ControlClientInterfaceVariant.Version8_2_OrdinaryApp", false, control_client_interface_ordinals};

}  // namespace oof::model::detail

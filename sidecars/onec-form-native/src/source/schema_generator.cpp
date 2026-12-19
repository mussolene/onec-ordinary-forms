#include "oof/source/schema_generator.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <set>
#include <span>
#include <stdexcept>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "oof/source/form_xml.hpp"

namespace oof::source {
namespace {

using model::control_kind_count;
using model::ControlKind;
using model::metamodel::ChildPolicy;
using model::metamodel::ControlDescriptor;
using model::metamodel::DescriptorOwner;
using model::metamodel::EventDescriptor;
using model::metamodel::Metamodel;
using model::metamodel::PropertyDescriptor;
using model::metamodel::PropertySurface;
using model::metamodel::ValueCodec;

void append_xml_escaped(std::string& output, std::string_view value) {
    for (const char character : value) {
        switch (character) {
            case '&':
                output += "&amp;";
                break;
            case '<':
                output += "&lt;";
                break;
            case '>':
                output += "&gt;";
                break;
            case '\"':
                output += "&quot;";
                break;
            case '\'':
                output += "&apos;";
                break;
            default:
                output.push_back(character);
                break;
        }
    }
}

void append_attribute(
    std::string& output,
    std::string_view name,
    std::string_view value
) {
    output.push_back(' ');
    output.append(name);
    output += "=\"";
    append_xml_escaped(output, value);
    output.push_back('\"');
}

std::string as_utf8(std::u8string_view value) {
    return {
        reinterpret_cast<const char*>(value.data()),
        value.size(),
    };
}

std::string_view xsd_type(ValueCodec codec) {
    switch (codec) {
        case ValueCodec::calendar_selected_dates:
        case ValueCodec::value_list_item_reference:
            throw std::logic_error("runtime object references have no public XML type");
        case ValueCodec::runtime_value:
            throw std::logic_error("runtime values have no public XML type");
        case ValueCodec::command_bar_buttons:
            return "CommandBarButtonsType";
        case ValueCodec::owned_panel:
            return "FormPanelType";
        case ValueCodec::form_controls:
            return "ControlChildItemsType";
        case ValueCodec::panel_pages:
            return "PanelChildItemsType";
        case ValueCodec::value_list_reference:
            return "ValueListValueType";
        case ValueCodec::table_columns:
            return "TableColumnsType";
        case ValueCodec::page_reference:
            return "ObjectIdType";
        case ValueCodec::dendrogram_items:
            return "DendrogramItemsType";
        case ValueCodec::dendrogram_links:
            return "DendrogramLinksType";
        case ValueCodec::unclassified:
            return "UnclassifiedValueType";
        case ValueCodec::boolean:
            return "xs:boolean";
        case ValueCodec::integer:
            return "xs:long";
        case ValueCodec::integer32:
            return "xs:int";
        case ValueCodec::unsigned32:
            return "xs:unsignedInt";
        case ValueCodec::decimal:
            return "xs:decimal";
        case ValueCodec::typed_value:
            return "TypedValueType";
        case ValueCodec::string:
            return "xs:string";
        case ValueCodec::localized_text:
            return "LocalizedTextValueType";
        case ValueCodec::localized_string:
            return "LocalizedStringValueType";
        case ValueCodec::formatted_string:
            return "FormattedStringValueType";
        case ValueCodec::shortcut:
            return "ShortcutValueType";
        case ValueCodec::date:
            return "DateValueType";
        case ValueCodec::uuid:
            return "UuidValueType";
        case ValueCodec::style:
            return "StyleValueType";
        case ValueCodec::composite_id:
            return "CompositeIdValueType";
        case ValueCodec::type_domain:
            return "TypeDomainValueType";
        case ValueCodec::enumeration:
            return "EnumerationValueType";
        case ValueCodec::color:
            return "ColorValueType";
        case ValueCodec::line:
            return "LineValueType";
        case ValueCodec::border:
            return "BorderValueType";
        case ValueCodec::font:
            return "FontValueType";
        case ValueCodec::picture:
            return "PictureReferenceValueType";
        case ValueCodec::context_menu_reference:
            return "ContextMenuReferenceValueType";
        case ValueCodec::chart_series_reference:
            return "ObjectIdType";
        case ValueCodec::chart_point_reference:
            return "NullableObjectIdValueType";
        case ValueCodec::chart_trendlines: return "ChartTrendlinesType";
        case ValueCodec::chart_equation_area: return "ChartLabelAreaType";
        case ValueCodec::chart_plot_area: return "ChartPlotAreaType";
        case ValueCodec::chart_title_area: return "ChartTitleAreaType";
        case ValueCodec::chart_legend_area: return "ChartLegendAreaType";
        case ValueCodec::chart_series_collection:
            return "ChartSeriesCollectionType";
        case ValueCodec::chart_points_collection:
            return "ChartPointCollectionType";
        case ValueCodec::chart_gauge_quality_bands:
            return "GaugeChartQualityBandsType";
        case ValueCodec::action_source_reference:
            return "ActionSourceReferenceValueType";
        case ValueCodec::control_reference:
            return "ControlReferenceValueType";
        case ValueCodec::form_reference:
            return "xs:unsignedLong";
        case ValueCodec::attribute_reference:
            return "AttributeReferenceValueType";
        case ValueCodec::command_reference:
            return "CommandReferenceValueType";
    }
    throw std::logic_error("unknown ordinary-form value codec");
}

std::string_view xsd_type(const PropertyDescriptor& property) {
    if (property.api_name == "ClientOSInfo" && property.enumeration_type == "ClientOSInfo")
        return "ClientOSInfoValueType";
    if (property.control_kind == model::ControlKind::pivot_chart && property.api_name == "HorizontalScaleKeeping")
        return "PivotChartScaleKeepingValueType";
    if (property.control_kind == model::ControlKind::active_x_control && property.api_name == "FolderView")
        return "WebBrowserFolderViewValueType";
    if (property.control_kind == model::ControlKind::input_field && property.api_name == "TypeLinkItem")
        return "TypeLinkItemValueType";
    if (property.control_kind == model::ControlKind::chart && property.api_name == "SummarySeries") return "ChartSummarySeriesType";
    if (property.owner == model::metamodel::DescriptorOwner::form && property.api_name == "EnterKeyBehavior")
        return "EnterKeyBehaviorValueType";
    if (property.owner == model::metamodel::DescriptorOwner::form && property.api_name == "SizeChange")
        return "WindowSizeChangeValueType";
    if (property.owner == model::metamodel::DescriptorOwner::form && property.api_name == "ChangeWindowAppearanceMode")
        return "WindowAppearanceModeChangeValueType";
    if (property.owner == model::metamodel::DescriptorOwner::form && property.api_name == "WindowLocation")
        return "WindowLocationVariantValueType";
    if (property.owner == model::metamodel::DescriptorOwner::form && property.api_name == "WindowState")
        return "WindowStateVariantValueType";
    if (property.owner == model::metamodel::DescriptorOwner::form && property.api_name == "WindowAppearanceMode")
        return "WindowAppearanceModeVariantValueType";
    if (property.owner == model::metamodel::DescriptorOwner::form && property.api_name == "WindowDockLocation")
        return "WindowDockVariantValueType";
    if (property.value_codec == ValueCodec::form_reference &&
        property.persistence == model::metamodel::PersistenceClass::runtime_only) {
        return "UnclassifiedValueType";
    }
    if (property.control_kind == model::ControlKind::calendar_field &&
        (property.api_name == "BeginOfDisplayPeriod" || property.api_name == "EndOfDisplayPeriod")) {
        return "CalendarBeginDateValueType";
    }
    if (property.control_kind == model::ControlKind::input_field && property.api_name == "IncompleteChoiceMode")
        return "InputIncompleteChoiceModeValueType";
    if (property.control_kind == model::ControlKind::calendar_field && property.api_name == "SelectionMode")
        return "CalendarDateSelectionModeValueType";
    if (property.control_kind == model::ControlKind::command_bar) {
        if (property.api_name == "ButtonsAlignment") return "CommandBarButtonsAlignmentValueType";
        if (property.api_name == "Orientation") return "CommandBarOrientationValueType";
    }
    if (property.control_kind == model::ControlKind::progress_bar && property.api_name == "ShowStyle")
        return "ProgressBarSmoothingModeValueType";
    if (property.control_kind == model::ControlKind::track_bar && property.api_name == "MarkingAppearance")
        return "TrackBarMarkingAppearanceValueType";
    if ((property.control_kind == model::ControlKind::progress_bar ||
         property.control_kind == model::ControlKind::track_bar) && property.api_name == "Orientation")
        return "CommandBarOrientationValueType";
    if (property.control_kind == model::ControlKind::check_box || property.control_kind == model::ControlKind::radio_button) {
        if (property.api_name == "HorizontalAlign") return "IndicatorHorizontalAlignValueType";
        if (property.api_name == "VerticalAlign") return "ControlVerticalAlignValueType";
        if (property.api_name == "TitleLocation") return "IndicatorTitleLocationValueType";
    }
    if (property.control_kind == model::ControlKind::picture_decoration && property.api_name == "PictureSize")
        return "PictureSizeValueType";
    if (property.allows_undefined && property.value_codec == ValueCodec::enumeration)
        return "NullableEnumerationValueType";
    return xsd_type(property.value_codec);
}

std::string_view child_policy_name(ChildPolicy policy) {
    switch (policy) {
        case ChildPolicy::forbidden:
            return "none";
        case ChildPolicy::ordered_controls:
            return "controls";
        case ChildPolicy::ordered_controls_and_pages:
            return "controlsAndPages";
    }
    throw std::logic_error("unknown ordinary-form child policy");
}

bool is_reserved_control_extension(const PropertyDescriptor& descriptor) noexcept {
    return descriptor.api_name == "Name" || descriptor.api_name == "Data";
}

template <typename Descriptor>
void validate_ordered_descriptors(
    std::span<const Descriptor> descriptors,
    std::string_view owner
) {
    std::set<std::string_view> xml_names;
    std::set<std::string_view> api_names;
    for (std::size_t index = 0; index < descriptors.size(); ++index) {
        const auto& descriptor = descriptors[index];
        if (descriptor.xml_name.empty() || descriptor.api_name.empty() ||
            descriptor.russian_name.empty()) {
            throw std::logic_error(
                "incomplete ordinary-form descriptor for " + std::string(owner));
        }
        if (index != 0 && descriptors[index - 1].order >= descriptor.order) {
            throw std::logic_error(
                "non-deterministic ordinary-form descriptor order for " +
                std::string(owner));
        }
        if (!xml_names.insert(descriptor.xml_name).second ||
            !api_names.insert(descriptor.api_name).second) {
            throw std::logic_error(
                "duplicate ordinary-form descriptor for " + std::string(owner));
        }
    }
}

void validate_property_group(
    std::span<const PropertyDescriptor> descriptors,
    std::string_view owner,
    DescriptorOwner descriptor_owner,
    PropertySurface surface,
    bool allow_panel_placement = false,
    bool allow_control_extension = false
) {
    validate_ordered_descriptors(descriptors, owner);
    for (const auto& descriptor : descriptors) {
        if (descriptor.owner != descriptor_owner ||
            (descriptor.surface != surface &&
             !(allow_panel_placement && descriptor.surface == PropertySurface::panel_placement) &&
             !(allow_control_extension && descriptor.surface == PropertySurface::control_extension))) {
            throw std::logic_error(
                "ordinary-form property surface mismatch for " + std::string(owner));
        }
        if (descriptor.persistence != model::metamodel::PersistenceClass::runtime_only)
            static_cast<void>(xsd_type(descriptor.value_codec));
    }
}

void validate_metamodel(const Metamodel& metamodel) {
    const auto controls = metamodel.controls();
    if (controls.size() != 26 || controls.size() != control_kind_count) {
        throw std::logic_error("ordinary-form schema requires exactly 26 controls");
    }

    std::array<bool, control_kind_count> kinds{};
    std::set<std::string_view> guids;
    std::set<std::string_view> public_names;
    std::set<std::string_view> api_names;
    std::set<std::u8string_view> russian_names;
    for (const auto& control : controls) {
        const auto index = static_cast<std::size_t>(control.kind);
        if (index >= kinds.size() || kinds[index]) {
            throw std::logic_error("duplicate ordinary-form control kind");
        }
        kinds[index] = true;
        if (control.guid.empty() || control.public_name.empty() || control.api_name.empty() ||
            control.russian_name.empty() || !guids.insert(control.guid).second ||
            !public_names.insert(control.public_name).second ||
            !api_names.insert(control.api_name).second ||
            !russian_names.insert(control.russian_name).second) {
            throw std::logic_error("duplicate or incomplete ordinary-form control");
        }
        static_cast<void>(child_policy_name(control.child_policy));

        const auto properties = metamodel.properties_for(control.kind);
        validate_property_group(
            properties,
            control.public_name,
            DescriptorOwner::control,
            PropertySurface::control_payload,
            true,
            control.kind == model::ControlKind::button);
        for (const auto& property : properties) {
            if (property.control_kind != control.kind) {
                throw std::logic_error("ordinary-form property owner mismatch");
            }
        }

        const auto events = metamodel.events_for(control.kind);
        validate_ordered_descriptors(events, control.public_name);
        for (const auto& event : events) {
            if (event.owner != DescriptorOwner::control ||
                event.control_kind != control.kind) {
                throw std::logic_error("ordinary-form event owner mismatch");
            }
        }
    }

    validate_property_group(
        metamodel.form_properties(),
        "Form",
        DescriptorOwner::form,
        PropertySurface::form);
    std::set<model::FormExtensionKind> form_extension_kinds;
    for (const auto& property : metamodel.form_extension_properties()) {
        if (!property.extension_kind || !form_extension_kinds.insert(*property.extension_kind).second) continue;
        validate_property_group(metamodel.form_extension_properties(*property.extension_kind), "FormExtension",
            DescriptorOwner::form, PropertySurface::form_extension);
    }
    validate_ordered_descriptors(metamodel.form_events(), "Form");
    for (const auto& event : metamodel.form_events()) {
        if (event.owner != DescriptorOwner::form) {
            throw std::logic_error("ordinary-form form-event owner mismatch");
        }
    }
    validate_property_group(
        metamodel.control_extension_properties(),
        "ControlExtension",
        DescriptorOwner::control,
        PropertySurface::control_extension);
    bool has_name = false;
    bool has_data = false;
    for (const auto& descriptor : metamodel.control_extension_properties()) {
        has_name = has_name || descriptor.api_name == "Name";
        has_data = has_data || descriptor.api_name == "Data";
    }
    if (!has_name || !has_data) {
        throw std::logic_error("ordinary-form reserved control extensions are incomplete");
    }
    validate_property_group(
        metamodel.panel_placement_properties(),
        "PanelPlacement",
        DescriptorOwner::control,
        PropertySurface::panel_placement);
}

void append_chart_enum_type(std::string& output, std::string_view type, std::span<const std::string_view> members, std::set<std::string_view>& emitted) {
    if (!emitted.insert(type).second) return;
    output += "  <xs:complexType";
    append_attribute(output, "name", std::string(type) + "ValueType");
    output += "><xs:attribute name=\"type\" type=\"NonEmptyTokenType\" use=\"required\"";
    append_attribute(output, "fixed", type);
    output += "/><xs:attribute name=\"member\" use=\"required\"><xs:simpleType><xs:restriction base=\"xs:string\">";
    for (const auto member : members) {
        output += "<xs:enumeration";
        append_attribute(output, "value", member);
        output += "/>";
    }
    output += "</xs:restriction></xs:simpleType></xs:attribute></xs:complexType>\n";
}

void append_value_types(std::string& output) {
    output += R"XSD(
  <xs:simpleType name="UnclassifiedValueType">
    <xs:restriction base="xs:string">
      <xs:whiteSpace value="collapse"/>
      <xs:length value="0"/>
      <xs:pattern value="\s"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="ObjectIdType">
    <xs:restriction base="xs:unsignedLong">
      <xs:minInclusive value="1"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="AttributeIdType">
    <xs:restriction base="xs:unsignedLong">
      <xs:minInclusive value="0"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="UuidValueType">
    <xs:restriction base="xs:string">
      <xs:pattern value="[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:complexType name="StyleValueType">
    <xs:attribute name="styleId" type="UuidValueType" use="optional"/>
    <xs:attribute name="mode" use="optional"><xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="Unassigned"/>
    </xs:restriction></xs:simpleType></xs:attribute>
  </xs:complexType>

  <xs:simpleType name="UndefinedValueType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="undefined"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="NullableObjectIdValueType">
    <xs:union memberTypes="ObjectIdType"><xs:simpleType>
      <xs:restriction base="xs:string"><xs:enumeration value=""/></xs:restriction>
    </xs:simpleType></xs:union>
  </xs:simpleType>

  <xs:simpleType name="LocalDateValueType">
    <xs:restriction base="xs:dateTime">
      <xs:pattern value="[0-9]{4}-[0-9]{2}-[0-9]{2}T([01][0-9]|2[0-3]):[0-5][0-9]:[0-5][0-9]"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="DateValueType">
    <xs:union memberTypes="LocalDateValueType UndefinedValueType"/>
  </xs:simpleType>

  <xs:simpleType name="CalendarBeginLocalDateValueType">
    <xs:restriction base="LocalDateValueType">
      <xs:minExclusive value="0001-01-01T00:00:00"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="CalendarBeginDateValueType">
    <xs:union memberTypes="CalendarBeginLocalDateValueType UndefinedValueType"/>
  </xs:simpleType>

  <xs:simpleType name="NonEmptyTokenType">
    <xs:restriction base="xs:token">
      <xs:minLength value="1"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="LocalizedStringLanguageType"><xs:union><xs:simpleType><xs:restriction base="xs:string"><xs:pattern value="[A-Za-z][A-Za-z0-9]{0,7}([-_][A-Za-z0-9]{1,8})*"/></xs:restriction></xs:simpleType><xs:simpleType><xs:restriction base="xs:string"><xs:enumeration value=""/></xs:restriction></xs:simpleType></xs:union></xs:simpleType>
  <xs:complexType name="LocalizedStringItemType">
    <xs:simpleContent>
      <xs:extension base="xs:string">
        <xs:attribute name="language" type="LocalizedStringLanguageType" use="required"/>
      </xs:extension>
    </xs:simpleContent>
  </xs:complexType>

  <xs:complexType name="LocalizedStringValueType">
    <xs:sequence>
      <xs:element name="DefaultText" type="xs:string" minOccurs="0" maxOccurs="1"/>
      <xs:element name="Item" type="LocalizedStringItemType" minOccurs="0" maxOccurs="unbounded"/>
    </xs:sequence>
  </xs:complexType>

  <xs:complexType name="LocalizedTextValueType" mixed="true">
    <xs:sequence>
      <xs:element name="DefaultText" type="xs:string" minOccurs="0" maxOccurs="1"/>
      <xs:element name="Item" type="LocalizedStringItemType" minOccurs="0" maxOccurs="65536"/>
    </xs:sequence>
  </xs:complexType>

  <xs:complexType name="FormattedStringValueType">
    <xs:sequence>
      <xs:element name="Value"><xs:complexType><xs:choice>
        <xs:element name="String" type="xs:string"/>
        <xs:sequence><xs:element name="Item" type="LocalizedStringItemType" minOccurs="0" maxOccurs="65536"/></xs:sequence>
      </xs:choice></xs:complexType></xs:element>
    </xs:sequence>
    <xs:attribute name="formatted" type="xs:boolean" use="required"/>
  </xs:complexType>

  <xs:complexType name="CompositeIdValueType">
    <xs:attribute name="objectId" type="xs:long" use="required"/>
    <xs:attribute name="uuid" type="UuidValueType" use="required"/>
    <xs:attribute name="isNull" type="xs:boolean" use="required"/>
  </xs:complexType>

  <xs:simpleType name="TypeDomainTermType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="unknown"/>
      <xs:enumeration value="object"/>
      <xs:enumeration value="list"/>
      <xs:enumeration value="boolean"/>
      <xs:enumeration value="binary"/>
      <xs:enumeration value="date"/>
      <xs:enumeration value="numeric"/>
      <xs:enumeration value="reference"/>
      <xs:enumeration value="string"/>
      <xs:enumeration value="type"/>
      <xs:enumeration value="valueList"/>
      <xs:enumeration value="valueTable"/>
      <xs:enumeration value="valueTree"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:complexType name="TypeDomainEntryType">
    <xs:attribute name="term" type="TypeDomainTermType" use="required"/>
    <xs:attribute name="typeUuid" type="UuidValueType" use="optional"/>
    <xs:attribute name="typeName" type="NonEmptyTokenType" use="optional"/>
    <xs:attribute name="length" type="xs:nonNegativeInteger" use="optional"/>
    <xs:attribute name="precision" type="xs:nonNegativeInteger" use="optional"/>
    <xs:attribute name="nonNegative" type="xs:boolean" use="optional"/>
    <xs:attribute name="variable" type="xs:boolean" use="optional"/>
    <xs:attribute name="date" type="xs:boolean" use="optional"/>
    <xs:attribute name="time" type="xs:boolean" use="optional"/>
  </xs:complexType>

  <xs:complexType name="TypeDomainValueType">
    <xs:sequence>
      <xs:element name="Entry" type="TypeDomainEntryType" minOccurs="0" maxOccurs="unbounded"/>
    </xs:sequence>
  </xs:complexType>

  <xs:complexType name="EnumerationValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required"/>
    <xs:attribute name="member" type="NonEmptyTokenType" use="required"/>
  </xs:complexType>

  <xs:complexType name="NullableEnumerationValueType">
    <xs:sequence><xs:element name="Undefined" type="UndefinedValueType" minOccurs="0"/></xs:sequence>
    <xs:attribute name="type" type="NonEmptyTokenType" use="optional"/>
    <xs:attribute name="member" type="NonEmptyTokenType" use="optional"/>
  </xs:complexType>

  <xs:complexType name="EnterKeyBehaviorValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="EnterKeyBehaviorType"/>
    <xs:attribute name="member" use="required"><xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="ControlNavigation"/><xs:enumeration value="DefaultButton"/>
    </xs:restriction></xs:simpleType></xs:attribute>
  </xs:complexType>
  <xs:complexType name="WindowSizeChangeValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="WindowSizeChange"/>
    <xs:attribute name="member" use="required"><xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="Change"/><xs:enumeration value="DontChange"/>
    </xs:restriction></xs:simpleType></xs:attribute>
  </xs:complexType>
  <xs:complexType name="WindowAppearanceModeChangeValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="WindowAppearanceModeChange"/>
    <xs:attribute name="member" use="required"><xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="Auto"/><xs:enumeration value="Enable"/><xs:enumeration value="Disable"/>
    </xs:restriction></xs:simpleType></xs:attribute>
  </xs:complexType>
  <xs:complexType name="WindowLocationVariantValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="WindowLocationVariant"/>
    <xs:attribute name="member" use="required"><xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="Auto"/><xs:enumeration value="Center"/><xs:enumeration value="DontOverlapOwner"/>
    </xs:restriction></xs:simpleType></xs:attribute>
  </xs:complexType>
  <xs:complexType name="WindowAppearanceModeVariantValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="WindowAppearanceModeVariant"/>
    <xs:attribute name="member" use="required"><xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="Normal"/><xs:enumeration value="Minimized"/><xs:enumeration value="Maximized"/>
    </xs:restriction></xs:simpleType></xs:attribute>
  </xs:complexType>
  <xs:complexType name="WindowStateVariantValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="WindowStateVariant"/>
    <xs:attribute name="member" use="required"><xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="Normal"/><xs:enumeration value="Docked"/><xs:enumeration value="Autohide"/><xs:enumeration value="Float"/>
    </xs:restriction></xs:simpleType></xs:attribute>
  </xs:complexType>
  <xs:complexType name="WindowDockVariantValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="WindowDockVariant"/>
    <xs:attribute name="member" use="required"><xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="Left"/><xs:enumeration value="Right"/><xs:enumeration value="Top"/><xs:enumeration value="Bottom"/>
    </xs:restriction></xs:simpleType></xs:attribute>
  </xs:complexType>
  <xs:complexType name="InputIncompleteChoiceModeValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="IncompleteChoiceMode"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="OnEnterPressed"/><xs:enumeration value="OnActivate"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:complexType name="CommandBarButtonsAlignmentValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="CommandBarButtonAlignment"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="Left"/><xs:enumeration value="Center"/><xs:enumeration value="Right"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:complexType name="CommandBarOrientationValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="Orientation"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="Auto"/><xs:enumeration value="Horizontal"/><xs:enumeration value="Vertical"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

)XSD";
    // Keep each schema literal below MSVC's 16 KiB limit.
    output += R"XSD(  <xs:complexType name="CalendarDateSelectionModeValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="DateSelectionMode"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="Single"/><xs:enumeration value="Multiple"/><xs:enumeration value="Interval"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:complexType name="ProgressBarSmoothingModeValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="ProgressBarSmoothingMode"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="Smooth"/><xs:enumeration value="Broken"/><xs:enumeration value="BrokenTilt"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:complexType name="TrackBarMarkingAppearanceValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="TrackBarMarkingAppearance"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="DontShow"/><xs:enumeration value="TopLeft"/><xs:enumeration value="BottomRight"/><xs:enumeration value="BothSides"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:complexType name="IndicatorHorizontalAlignValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="HorizontalAlign"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="Left"/><xs:enumeration value="Center"/><xs:enumeration value="Right"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:complexType name="ControlVerticalAlignValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="VerticalAlign"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="Top"/><xs:enumeration value="Center"/><xs:enumeration value="Bottom"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:complexType name="IndicatorTitleLocationValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="TitleLocation"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="TitleLeft"/><xs:enumeration value="TitleRight"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:complexType name="PictureSizeValueType">
    <xs:attribute name="type" type="NonEmptyTokenType" use="required" fixed="PictureSize"/>
    <xs:attribute name="member" use="required">
      <xs:simpleType><xs:restriction base="xs:string">
        <xs:enumeration value="RealSize"/><xs:enumeration value="Stretch"/><xs:enumeration value="Proportionally"/><xs:enumeration value="Tile"/><xs:enumeration value="AutoSize"/><xs:enumeration value="ByFontSize"/>
      </xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

  <xs:simpleType name="ColorKindType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="absolute"/>
      <xs:enumeration value="automatic"/>
      <xs:enumeration value="styleReference"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="BorderKindType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="absolute"/>
      <xs:enumeration value="styleReference"/>
    </xs:restriction>
  </xs:simpleType>
  <xs:simpleType name="ControlBorderTypeValueType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="WithoutBorder"/>
      <xs:enumeration value="Single"/>
      <xs:enumeration value="Double"/>
      <xs:enumeration value="Embossed"/>
      <xs:enumeration value="Indented"/>
      <xs:enumeration value="Underline"/>
      <xs:enumeration value="DoubleUnderline"/>
      <xs:enumeration value="Overline"/>
      <xs:enumeration value="Rounded"/>
    </xs:restriction>
  </xs:simpleType>
  <xs:simpleType name="BorderWidthType">
    <xs:restriction base="xs:unsignedInt">
      <xs:minInclusive value="0"/>
      <xs:maxInclusive value="5"/>
    </xs:restriction>
  </xs:simpleType>
  <xs:simpleType name="LineFamilyType"><xs:restriction base="xs:string">
    <xs:enumeration value="ChartLineType"/><xs:enumeration value="SpreadsheetDocumentDrawingLineType"/>
    <xs:enumeration value="SpreadsheetDocumentCellLineType"/><xs:enumeration value="GeographicalSchemaLineType"/>
    <xs:enumeration value="ConnectorLineType"/>
  </xs:restriction></xs:simpleType>
  <xs:simpleType name="LineMemberType"><xs:restriction base="xs:string">
    <xs:enumeration value="None"/><xs:enumeration value="Solid"/><xs:enumeration value="Dotted"/>
    <xs:enumeration value="Dashed"/><xs:enumeration value="DashDotted"/><xs:enumeration value="DashDottedDotted"/>
    <xs:enumeration value="Double"/><xs:enumeration value="ThinDashed"/><xs:enumeration value="ThickDashed"/><xs:enumeration value="LargeDashed"/>
  </xs:restriction></xs:simpleType>
  <xs:complexType name="LineValueType">
    <xs:attribute name="type" type="LineFamilyType" use="required"/>
    <xs:attribute name="member" type="LineMemberType" use="required"/>
    <xs:attribute name="width" type="xs:int" use="required"/>
    <xs:attribute name="gap" type="xs:boolean" use="required"/>
  </xs:complexType>
  <xs:simpleType name="BorderFamilyType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="Controls"/>
      <xs:enumeration value="GroupBox"/>
    </xs:restriction>
  </xs:simpleType>
  <xs:complexType name="BorderValueType">
    <xs:attribute name="kind" type="BorderKindType" use="required"/>
    <xs:attribute name="borderType" type="ControlBorderTypeValueType" use="optional"/>
    <xs:attribute name="width" type="BorderWidthType" use="optional"/>
    <xs:attribute name="family" type="BorderFamilyType" use="optional"/>
    <xs:attribute name="overrideType" type="xs:boolean" use="optional"/>
    <xs:attribute name="overrideWidth" type="xs:boolean" use="optional"/>
    <xs:attribute name="styleName" type="NonEmptyTokenType" use="optional"/>
    <xs:attribute name="styleObjectId" type="xs:long" use="optional"/>
    <xs:attribute name="styleUuid" type="UuidValueType" use="optional"/>
  </xs:complexType>

  <xs:complexType name="ColorValueType">
    <xs:attribute name="kind" type="ColorKindType" use="required"/>
    <xs:attribute name="red" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="green" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="blue" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="alpha" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="styleName" type="NonEmptyTokenType" use="optional"/>
    <xs:attribute name="styleObjectId" type="xs:long" use="optional"/>
    <xs:attribute name="styleUuid" type="UuidValueType" use="optional"/>
  </xs:complexType>

  <xs:simpleType name="FontKindType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="absolute"/>
      <xs:enumeration value="windowsFont"/>
      <xs:enumeration value="styleReference"/>
      <xs:enumeration value="automatic"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="WindowsFontType"><xs:restriction base="xs:string">
    <xs:enumeration value="DefaultGUIFont"/><xs:enumeration value="OEMFixedFont"/><xs:enumeration value="ANSIFixedFont"/><xs:enumeration value="ANSIVariableFont"/><xs:enumeration value="SystemFont"/>
  </xs:restriction></xs:simpleType>
  <xs:complexType name="FontValueType">
    <xs:attribute name="kind" type="FontKindType" use="required"/>
    <xs:attribute name="windowsFont" type="WindowsFontType" use="optional"/>
    <xs:attribute name="faceName" type="xs:string" use="optional"/>
    <xs:attribute name="faceNameExplicit" type="xs:boolean" use="optional" default="true"/>
    <xs:attribute name="heightExplicit" type="xs:boolean" use="optional" default="true"/>
    <xs:attribute name="boldExplicit" type="xs:boolean" use="optional" default="true"/>
    <xs:attribute name="italicExplicit" type="xs:boolean" use="optional" default="true"/>
    <xs:attribute name="underlineExplicit" type="xs:boolean" use="optional" default="true"/>
    <xs:attribute name="strikeoutExplicit" type="xs:boolean" use="optional" default="true"/>
    <xs:attribute name="height" type="xs:double" use="optional"/>
    <xs:attribute name="bold" type="xs:boolean" use="optional"/>
    <xs:attribute name="italic" type="xs:boolean" use="optional"/>
    <xs:attribute name="underline" type="xs:boolean" use="optional"/>
    <xs:attribute name="strikeout" type="xs:boolean" use="optional"/>
    <xs:attribute name="scale" type="xs:double" use="optional"/>
    <xs:attribute name="scaleOverride" type="xs:boolean" use="optional"/>
    <xs:attribute name="autoCharSet" type="xs:boolean" use="optional" default="true"/>
    <xs:attribute name="charSet" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="charSetOverride" type="xs:boolean" use="optional"/>
    <xs:attribute name="outPrecision" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="clipPrecision" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="quality" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="pitchAndFamily" type="xs:unsignedByte" use="optional"/>
    <xs:attribute name="styleName" type="NonEmptyTokenType" use="optional"/>
    <xs:attribute name="styleObjectId" type="xs:long" use="optional"/>
    <xs:attribute name="styleUuid" type="UuidValueType" use="optional"/>
  </xs:complexType>

  <xs:simpleType name="ControlReferenceValueType">
    <xs:restriction base="ObjectIdType"/>
  </xs:simpleType>

  <xs:complexType name="ContextMenuReferenceValueType">
    <xs:choice minOccurs="0"><xs:element name="CollectionIdentity" type="CompositeIdValueType"/><xs:element name="Button" maxOccurs="unbounded">
      <xs:complexType><xs:attribute name="name" use="required"><xs:simpleType><xs:restriction base="xs:string"><xs:minLength value="1"/></xs:restriction></xs:simpleType></xs:attribute></xs:complexType>
    </xs:element></xs:choice>
    <xs:attribute name="controlId" type="ObjectIdType" use="optional"/>
    <xs:attribute name="sourceId" type="ObjectIdType" use="optional"/>
  </xs:complexType>

  <xs:complexType name="ActionSourceReferenceValueType">
    <xs:attribute name="formId" type="ObjectIdType" use="optional"/>
    <xs:attribute name="controlId" type="ObjectIdType" use="optional"/>
    <xs:attribute name="missingControl" type="xs:boolean" use="optional" fixed="true"/>
  </xs:complexType>

  <xs:simpleType name="AttributeReferenceValueType">
    <xs:restriction base="AttributeIdType"/>
  </xs:simpleType>

  <xs:simpleType name="CommandReferenceValueType">
    <xs:restriction base="ObjectIdType"/>
  </xs:simpleType>

  <xs:complexType name="EventActionMetadataType">
    <xs:sequence>
      <xs:element name="Text" type="LocalizedStringValueType"/>
      <xs:element name="ToolTip" type="LocalizedStringValueType"/>
      <xs:element name="Description" type="LocalizedStringValueType"/>
    </xs:sequence>
    <xs:attribute name="name" type="xs:string" use="required"/>
  </xs:complexType>
  <xs:complexType name="EventHandlerType" mixed="true">
    <xs:choice minOccurs="0">
      <xs:element name="Action" type="EventActionMetadataType"/>
      <xs:element name="StandardAction" type="StandardMenuActionType"/>
    </xs:choice>
    <xs:attribute name="id" type="ObjectIdType" use="required"/>
  </xs:complexType>
)XSD";

    for (const auto& [type_name, kind] : {
            std::pair{"ChartPlotAreaPlacementType", model::ChartAreaKind::plot},
            std::pair{"ChartLegendAreaPlacementType", model::ChartAreaKind::legend},
            std::pair{"ChartTitleAreaPlacementType", model::ChartAreaKind::title}}) {
        output += "  <xs:simpleType";
        append_attribute(output, "name", type_name);
        output += "><xs:restriction base=\"xs:string\">";
        for (const auto placement : model::metamodel::chart_area_placements(kind)) {
            output += "<xs:enumeration";
            append_attribute(output, "value", placement);
            output += "/>";
        }
        output += "</xs:restriction></xs:simpleType>\n";
    }
    for (const auto& descriptor : model::metamodel::chart_plot_format_descriptors()) {
        if (descriptor.enumeration == nullptr || descriptor.enumeration_type == "HorizontalAlign") continue;
        output += "  <xs:complexType";
        append_attribute(output, "name", std::string(descriptor.enumeration_type) + "ValueType");
        output += "><xs:attribute name=\"type\" type=\"NonEmptyTokenType\" use=\"required\"";
        append_attribute(output, "fixed", descriptor.enumeration_type);
        output += "/><xs:attribute name=\"member\" use=\"required\"><xs:simpleType><xs:restriction base=\"xs:string\">";
        for (const auto member : descriptor.members) {
            output += "<xs:enumeration";
            append_attribute(output, "value", member);
            output += "/>";
        }
        output += "</xs:restriction></xs:simpleType></xs:attribute></xs:complexType>\n";
    }
    std::set<std::string_view> scale_enum_types;
    std::set<std::string_view> form_extension_enum_types;
    for (const auto& property : model::metamodel::form_extension_property_descriptors())
        if (property.value_codec == ValueCodec::enumeration)
            append_chart_enum_type(output, property.enumeration_type, property.enumeration_members,
                form_extension_enum_types);
    for (const auto& property : model::metamodel::spreadsheet_pivot_properties)
        if (property.value_codec == ValueCodec::enumeration)
            append_chart_enum_type(output, property.enumeration_type, property.members, scale_enum_types);
    append_chart_enum_type(output, model::metamodel::spreadsheet_step_direction_type,
        model::metamodel::spreadsheet_step_directions, scale_enum_types);
    append_chart_enum_type(output, "TextDocumentEditorExtension",
        model::metamodel::text_document_editor_extensions, scale_enum_types);
    for (const auto fields : {model::metamodel::chart_scale_property_descriptors(), model::metamodel::chart_label_area_property_descriptors()})
        for (const auto& field : fields) if (field.value_codec == ValueCodec::enumeration) append_chart_enum_type(output, field.enumeration_type, field.members, scale_enum_types);
    for (const auto fields : {model::metamodel::chart_series_property_descriptors(), model::metamodel::chart_trendline_property_descriptors()})
        for (const auto& field : fields) if (field.value_codec == ValueCodec::enumeration) append_chart_enum_type(output, field.enumeration_type, field.members, scale_enum_types);
    output += "  <xs:simpleType name=\"ChartAreaCoordinateType\"><xs:restriction base=\"xs:decimal\"><xs:minInclusive value=\"0\"/><xs:maxInclusive value=\"1\"/></xs:restriction></xs:simpleType>\n";
    output += "  <xs:simpleType name=\"ChartScaleStepType\"><xs:restriction base=\"xs:decimal\"><xs:minInclusive value=\"0\"/></xs:restriction></xs:simpleType>\n";
    output += "  <xs:complexType name=\"NullableLineValueType\"><xs:choice><xs:element name=\"Line\" type=\"LineValueType\"/><xs:element name=\"Undefined\" type=\"UndefinedValueType\"/></xs:choice></xs:complexType>\n";
    output += "  <xs:complexType name=\"ChartLabelAreaType\"><xs:sequence>";
    for (const auto& field : model::metamodel::chart_label_area_property_descriptors()) {
        output += "<xs:element";
        append_attribute(output, "name", field.name);
        append_attribute(output, "type", field.value_codec == model::metamodel::ValueCodec::enumeration
            ? std::string(field.enumeration_type) + "ValueType" : field.numeric_policy == model::metamodel::ChartScaleNumericPolicy::unit_decimal
            ? "ChartAreaCoordinateType" : std::string(xsd_type(field.value_codec)));
        append_attribute(output, "minOccurs", "0");
        append_attribute(output, "maxOccurs", "1");
        output += "/>";
    }
    output += "</xs:sequence></xs:complexType>\n";
    output += "  <xs:complexType name=\"ChartScaleType\"><xs:sequence>";
    for (const auto& field : model::metamodel::chart_scale_property_descriptors()) {
        output += "<xs:element";
        append_attribute(output, "name", field.name);
        append_attribute(output, "type", field.value_codec == model::metamodel::ValueCodec::enumeration
            ? std::string(field.enumeration_type) + "ValueType"
            : field.numeric_policy == model::metamodel::ChartScaleNumericPolicy::nonnegative_decimal ? "ChartScaleStepType" :
            field.value_codec == model::metamodel::ValueCodec::line ? "NullableLineValueType" : std::string(xsd_type(field.value_codec)));
        append_attribute(output, "minOccurs", "0");
        append_attribute(output, "maxOccurs", "1");
        output += "/>";
    }
    output += "<xs:element name=\"TitleArea\" type=\"ChartLabelAreaType\" minOccurs=\"0\" maxOccurs=\"1\"/>";
    output += "</xs:sequence></xs:complexType>\n";
    for (const auto& [type_name, placement_type, kind] : {
            std::tuple{"ChartPlotAreaType", "ChartPlotAreaPlacementType", model::ChartAreaKind::plot},
            std::tuple{"ChartLegendAreaType", "ChartLegendAreaPlacementType", model::ChartAreaKind::legend},
            std::tuple{"ChartTitleAreaType", "ChartTitleAreaPlacementType", model::ChartAreaKind::title}}) {
        output += "  <xs:complexType";
        append_attribute(output, "name", type_name);
        output += "><xs:sequence>";
        if (kind == model::ChartAreaKind::title)
            output += "<xs:element name=\"Text\" type=\"LocalizedTextValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>";
        for (const auto& descriptor : model::metamodel::chart_area_property_descriptors()) {
            output += "<xs:element";
            append_attribute(output, "name", descriptor.name);
            append_attribute(output, "type", descriptor.coordinate == nullptr ? placement_type : "ChartAreaCoordinateType");
            append_attribute(output, "minOccurs", "0");
            output += "/>";
        }
        for (const auto& descriptor : model::metamodel::chart_area_boolean_descriptors()) {
            if (descriptor.kind != kind) continue;
            output += "<xs:element";
            append_attribute(output, "name", descriptor.name);
            append_attribute(output, "type", "xs:boolean");
            append_attribute(output, "minOccurs", "0");
            append_attribute(output, "maxOccurs", "1");
            output += "/>";
        }
        for (const auto& descriptor : model::metamodel::chart_area_color_descriptors()) {
            if (descriptor.kind != kind) continue;
            output += "<xs:element";
            append_attribute(output, "name", descriptor.name);
            append_attribute(output, "type", "ColorValueType");
            append_attribute(output, "minOccurs", "0");
            append_attribute(output, "maxOccurs", "1");
            output += "/>";
        }
        for (const auto& descriptor : model::metamodel::chart_area_style_descriptors()) {
            if (descriptor.kind != kind) continue;
            output += "<xs:element";
            append_attribute(output, "name", descriptor.name);
            append_attribute(output, "type", descriptor.border ? "BorderValueType" : descriptor.font ? "FontValueType" : "LineValueType");
            append_attribute(output, "minOccurs", "0");
            append_attribute(output, "maxOccurs", "1");
            output += "/>";
        }
        if (kind == model::ChartAreaKind::plot) {
            for (const auto& descriptor : model::metamodel::chart_plot_format_descriptors()) {
                output += "<xs:element";
                append_attribute(output, "name", descriptor.name);
                const std::string type = descriptor.text ? "LocalizedTextValueType" :
                    descriptor.enumeration_type == "HorizontalAlign" ? "IndicatorHorizontalAlignValueType" :
                    std::string(descriptor.enumeration_type) + "ValueType";
                append_attribute(output, "type", type);
                append_attribute(output, "minOccurs", "0");
                append_attribute(output, "maxOccurs", "1");
                output += "/>";
            }
        }
        if (kind == model::ChartAreaKind::plot) for (const auto& owner : model::metamodel::chart_scale_owner_descriptors()) {
            output += "<xs:element";
            append_attribute(output, "name", owner.name);
            append_attribute(output, "type", "ChartScaleType");
            append_attribute(output, "minOccurs", "0");
            append_attribute(output, "maxOccurs", "1");
            output += "/>";
        }
        output += "</xs:sequence></xs:complexType>\n";
    }
    output += "\n";

    output += R"XSD(  <xs:simpleType name="ChartValueTypeName"><xs:restriction base="xs:string"><xs:enumeration value="String"/><xs:enumeration value="Number"/><xs:enumeration value="Boolean"/><xs:enumeration value="Date"/><xs:enumeration value="UUID"/><xs:enumeration value="Array"/><xs:enumeration value="Structure"/><xs:enumeration value="Map"/><xs:enumeration value="ValueTable"/><xs:enumeration value="Color"/><xs:enumeration value="Font"/><xs:enumeration value="Type"/></xs:restriction></xs:simpleType>
  <xs:complexType name="EnumerationReferenceValueType">
    <xs:attribute name="typeUuid" type="UuidValueType" use="required"/>
    <xs:attribute name="valueUuid" type="UuidValueType" use="optional"/>
    <xs:attribute name="typeName" type="xs:string" use="optional"/>
    <xs:attribute name="member" type="xs:NCName" use="optional"/>
  </xs:complexType>
  <xs:group name="TypedValueGroup"><xs:choice>
    <xs:element name="String" type="xs:string"/>
    <xs:element name="Number" type="xs:decimal"/>
    <xs:element name="Boolean" type="xs:boolean"/>
    <xs:element name="Date" type="LocalDateValueType"/>
    <xs:element name="Undefined" type="UndefinedValueType"/>
    <xs:element name="Null" type="xs:string"/>
    <xs:element name="UUID" type="UuidValueType"/>
    <xs:element name="EnumerationReference" type="EnumerationReferenceValueType"/>
    <xs:element name="Type" type="ChartValueTypeName"/>
    <xs:element name="Color" type="ColorValueType"/>
    <xs:element name="Font" type="FontValueType"/>
    <xs:element name="Border" type="BorderValueType"/>
    <xs:element name="TypeDescription" type="TypeDomainValueType"/>
    <xs:element name="FormattedString" type="FormattedStringValueType"/>
    <xs:element name="ValueList" type="ValueListValueType"/>
    <xs:element name="Array" type="TypedArrayValueType"/>
    <xs:element name="FixedArray" type="TypedArrayValueType"/>
    <xs:element name="Structure" type="TypedStructureValueType"/>
    <xs:element name="FixedStructure" type="TypedStructureValueType"/>
    <xs:element name="Map" type="TypedMapValueType"/>
    <xs:element name="FixedMap" type="TypedMapValueType"/>
  </xs:choice></xs:group>
  <xs:complexType name="TypedValueType"><xs:group ref="TypedValueGroup"/></xs:complexType>
  <xs:complexType name="TypedArrayValueType"><xs:sequence><xs:element name="Item" type="TypedValueType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
  <xs:complexType name="TypedStructureValueType"><xs:sequence><xs:element name="Field" minOccurs="0" maxOccurs="unbounded"><xs:complexType><xs:complexContent><xs:extension base="TypedValueType"><xs:attribute name="name" type="xs:string" use="required"/></xs:extension></xs:complexContent></xs:complexType></xs:element></xs:sequence></xs:complexType>
  <xs:complexType name="TypedMapValueType"><xs:sequence><xs:element name="Entry" minOccurs="0" maxOccurs="unbounded"><xs:complexType><xs:sequence><xs:element name="Key" type="TypedValueType"/><xs:element name="Value" type="TypedValueType"/></xs:sequence></xs:complexType></xs:element></xs:sequence></xs:complexType>
  <xs:simpleType name="ValueListIdType"><xs:restriction base="xs:unsignedLong"><xs:maxInclusive value="9223372036854775807"/></xs:restriction></xs:simpleType>
  <xs:complexType name="ValueListPresentationType"><xs:choice><xs:element name="String" type="xs:string"/><xs:element name="FormattedString" type="FormattedStringValueType"/></xs:choice></xs:complexType>
  <xs:complexType name="ValueListItemType"><xs:sequence>
    <xs:element name="Value" type="TypedValueType"/>
    <xs:element name="Presentation" type="ValueListPresentationType" minOccurs="0"/>
    <xs:element name="Check" type="xs:boolean" minOccurs="0"/>
    <xs:element name="Picture" type="PictureReferenceValueType" minOccurs="0"/>
  </xs:sequence><xs:attribute name="id" type="ValueListIdType" use="required"/></xs:complexType>
  <xs:complexType name="ValueListItemsType"><xs:sequence><xs:element name="Item" type="ValueListItemType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
  <xs:complexType name="ValueListValueType"><xs:sequence>
    <xs:element name="ValueType" type="TypeDomainValueType" minOccurs="0"/>
    <xs:element name="AvailableValues" minOccurs="0"><xs:complexType><xs:sequence><xs:element name="ValueList" type="ValueListValueType"/></xs:sequence></xs:complexType></xs:element>
    <xs:element name="Items" type="ValueListItemsType" minOccurs="0"/>
  </xs:sequence><xs:attribute name="lastAssignedId" type="ValueListIdType" use="optional"/></xs:complexType>
  <xs:complexType name="ChoiceFieldListType">
    <xs:sequence><xs:element name="Item" minOccurs="0" maxOccurs="unbounded"><xs:complexType><xs:sequence>
      <xs:element name="Value" type="TypedValueType"/>
      <xs:element name="Presentation" type="LocalizedStringValueType" minOccurs="0"/>
    </xs:sequence><xs:attribute name="id" type="xs:unsignedInt" use="required"/></xs:complexType></xs:element></xs:sequence>
    <xs:attribute name="valueColumnWidth" type="xs:nonNegativeInteger"/>
    <xs:attribute name="presentationColumnWidth" type="xs:nonNegativeInteger"/>
    <xs:attribute name="lastAssignedId" type="xs:unsignedInt"/>
  </xs:complexType>
  <xs:complexType name="ChartPointType">
    <xs:sequence>
      <xs:element name="Text" type="LocalizedTextValueType"/>
      <xs:element name="Color" type="ColorValueType"/>
      <xs:element name="Value" type="TypedValueType" minOccurs="0"/>
      <xs:element name="Line" type="NullableLineValueType" minOccurs="0"/>
      <xs:element name="Marker" type="ChartMarkerTypeValueType" minOccurs="0"/>
      <xs:element name="Separate" type="xs:boolean" minOccurs="0"/>
    </xs:sequence>
    <xs:attribute name="id" type="ObjectIdType" use="required"/>
    <xs:attribute name="automaticText" type="xs:boolean"/>
  </xs:complexType>
  <xs:complexType name="ChartValueType"><xs:sequence><xs:group ref="TypedValueGroup"/><xs:element name="Details" type="TypedValueType" minOccurs="0"/><xs:element name="ToolTip" type="xs:string" minOccurs="0" maxOccurs="1"/></xs:sequence><xs:attribute name="seriesRef" type="ObjectIdType" use="required"/><xs:attribute name="pointRef" type="ObjectIdType" use="required"/></xs:complexType>
  <xs:simpleType name="ChartLastAssignedIdType"><xs:restriction base="xs:unsignedLong"><xs:maxInclusive value="9223372036854775807"/></xs:restriction></xs:simpleType>
  <xs:complexType name="ChartSeriesCollectionType"><xs:sequence><xs:element name="ChartSeries" type="ChartSeriesType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="lastAssignedId" type="ChartLastAssignedIdType" use="optional"/><xs:attribute name="automaticCount" type="xs:nonNegativeInteger" use="optional"/></xs:complexType>
  <xs:complexType name="ChartPointCollectionType"><xs:sequence><xs:element name="ChartPoint" type="ChartPointType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="lastAssignedId" type="ChartLastAssignedIdType" use="optional"/><xs:attribute name="automaticCount" type="xs:nonNegativeInteger" use="optional"/></xs:complexType>
  <xs:complexType name="GaugeChartQualityBandType"><xs:sequence><xs:element name="Begin" type="xs:decimal"/><xs:element name="End" type="xs:decimal"/><xs:element name="BackColor" type="ColorValueType"/><xs:element name="Text" type="LocalizedTextValueType"/><xs:element name="ToolTip" type="LocalizedTextValueType"/></xs:sequence></xs:complexType>
  <xs:complexType name="GaugeChartQualityBandsType"><xs:sequence><xs:element name="GaugeChartQualityBand" type="GaugeChartQualityBandType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
  <xs:simpleType name="ChartDataModeType"><xs:restriction base="xs:string"><xs:enumeration value="Sample"/><xs:enumeration value="Explicit"/><xs:enumeration value="Source"/></xs:restriction></xs:simpleType>
  <xs:complexType name="ChartValueCollectionType"><xs:sequence><xs:element name="ChartValue" type="ChartValueType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="dataMode" type="ChartDataModeType" use="optional"/><xs:attribute name="sourceDescription" type="xs:string" use="optional"/></xs:complexType>

)XSD";
    output += "  <xs:simpleType name=\"ChartTrendlineApproximationDegreeType\"><xs:restriction base=\"xs:int\"><xs:minInclusive value=\"1\"/></xs:restriction></xs:simpleType>\n";
    output += "  <xs:complexType name=\"ChartTrendlineType\"><xs:sequence>";
    for (const auto& field : model::metamodel::chart_trendline_property_descriptors()) {
        output += "<xs:element";
        append_attribute(output, "name", field.name);
        append_attribute(output, "type", field.value_codec == ValueCodec::enumeration ? std::string(field.enumeration_type) + "ValueType" :
            field.value_codec == ValueCodec::integer32 ? "ChartTrendlineApproximationDegreeType" : std::string(xsd_type(field.value_codec)));
        append_attribute(output, "minOccurs", "0");
        output += "/>";
    }
    output += "</xs:sequence></xs:complexType>\n";
    output += "  <xs:complexType name=\"ChartTrendlinesType\"><xs:sequence><xs:element name=\"Trendline\" type=\"ChartTrendlineType\" minOccurs=\"0\" maxOccurs=\"unbounded\"/></xs:sequence></xs:complexType>\n";
    output += "  <xs:group name=\"ChartSeriesAdditionalProperties\"><xs:sequence>";
    for (const auto& field : model::metamodel::chart_series_property_descriptors()) {
        if (field.normal_runtime_only || field.fixed != model::metamodel::ChartSeriesFixed::none || (field.storage == model::metamodel::ChartSeriesStorage::computed && field.value_codec != ValueCodec::chart_trendlines)) continue;
        output += "<xs:element";
        append_attribute(output, "name", field.name);
        append_attribute(output, "type", field.value_codec == ValueCodec::enumeration ? std::string(field.enumeration_type) + "ValueType" : std::string(xsd_type(field.value_codec)));
        append_attribute(output, "minOccurs", "0");
        output += "/>";
    }
    output += "</xs:sequence></xs:group>\n";
    for (const bool summary : {false, true}) {
        output += "  <xs:complexType";
        append_attribute(output, "name", summary ? "ChartSummarySeriesType" : "ChartSeriesType");
        output += "><xs:sequence>";
        const auto fields = model::metamodel::chart_series_property_descriptors();
        for (const auto name : summary ? std::array<std::string_view, 4>{"Text", "Value", "Color", "Marker"} : std::array<std::string_view, 4>{"Text", "Color", "Marker", "Value"}) {
            const auto field = std::ranges::find(fields, name, &model::metamodel::ChartSeriesPropertyDescriptor::name);
            output += "<xs:element";
            append_attribute(output, "name", name);
            append_attribute(output, "type", name == "Marker" ? "EnumerationValueType" : xsd_type(field->value_codec));
            if (summary || name == "Value") append_attribute(output, "minOccurs", "0");
            if (summary) append_attribute(output, "maxOccurs", "1");
            output += "/>";
        }
        output += "<xs:group ref=\"ChartSeriesAdditionalProperties\"/>";
        if (summary) for (const auto& field : fields) if (field.normal_runtime_only) {
            output += "<xs:element";
            append_attribute(output, "name", field.name);
            append_attribute(output, "type", xsd_type(field.value_codec));
            append_attribute(output, "minOccurs", "0");
            append_attribute(output, "maxOccurs", "1");
            output += "/>";
        }
        output += "</xs:sequence>";
        if (!summary) output += "<xs:attribute name=\"id\" type=\"ObjectIdType\" use=\"required\"/><xs:attribute name=\"automaticText\" type=\"xs:boolean\"/>";
        output += "</xs:complexType>\n";
    }


    output += "\n  <xs:simpleType name=\"ShortcutKeyType\">\n    <xs:restriction base=\"xs:string\">\n";
    for (const auto& key : model::metamodel::shortcut_key_descriptors()) {
        output += "      <xs:enumeration value=\"";
        append_xml_escaped(output, key.name);
        output += "\"/>\n";
    }
    output +=
        "    </xs:restriction>\n  </xs:simpleType>\n"
        "  <xs:complexType name=\"ShortcutValueType\">\n"
        "    <xs:sequence><xs:element name=\"Key\" type=\"ShortcutKeyType\" minOccurs=\"1\" maxOccurs=\"1\"/></xs:sequence>\n"
        "    <xs:attribute name=\"Alt\" type=\"xs:boolean\" use=\"required\"/>\n"
        "    <xs:attribute name=\"Ctrl\" type=\"xs:boolean\" use=\"required\"/>\n"
        "    <xs:attribute name=\"Shift\" type=\"xs:boolean\" use=\"required\"/>\n"
        "  </xs:complexType>\n";

    const auto pictures = model::metamodel::standard_picture_descriptors();
    output += "\n  <xs:simpleType name=\"StandardPictureNameType\">\n    <xs:restriction base=\"xs:string\">\n";
    for (const auto& picture : pictures) {
        output += "      <xs:enumeration value=\"";
        append_xml_escaped(output, picture.runtime_name);
        output += "\">\n        <xs:annotation><xs:appinfo><StandardPicture";
        append_attribute(output, "russianName", as_utf8(picture.russian_name));
        if (!picture.guid.empty()) append_attribute(output, "guid", picture.guid);
        if (picture.storage_id < 0) append_attribute(output, "storageId", std::to_string(picture.storage_id));
        output += "/></xs:appinfo></xs:annotation>\n      </xs:enumeration>\n";
    }
    output +=
        "    </xs:restriction>\n  </xs:simpleType>\n"
        "  <xs:simpleType name=\"PictureReferenceContentType\"><xs:union memberTypes=\"ObjectIdType\"><xs:simpleType><xs:restriction base=\"xs:string\"><xs:enumeration value=\"\"/></xs:restriction></xs:simpleType></xs:union></xs:simpleType>\n"
        "  <xs:complexType name=\"PictureReferenceValueType\"><xs:simpleContent><xs:extension base=\"PictureReferenceContentType\"><xs:attribute name=\"standardName\" type=\"StandardPictureNameType\" use=\"optional\"/><xs:attribute name=\"commonPicture\" type=\"UuidValueType\" use=\"optional\"/><xs:attribute name=\"resourceUri\" type=\"xs:anyURI\"/><xs:attribute name=\"fragmentX\" type=\"xs:long\"/><xs:attribute name=\"fragmentY\" type=\"xs:long\"/><xs:attribute name=\"transparentX\" type=\"xs:long\"/><xs:attribute name=\"transparentY\" type=\"xs:long\"/><xs:attribute name=\"transparent\" type=\"xs:boolean\"/></xs:extension></xs:simpleContent></xs:complexType>\n";
}

void append_document_types(std::string& output) {
    output += R"XSD(
  <xs:simpleType name="AccountingFieldSideType"><xs:restriction base="xs:string">
    <xs:enumeration value="Debit"/><xs:enumeration value="Credit"/>
  </xs:restriction></xs:simpleType>
  <xs:complexType name="DataPathMemberType" mixed="true">
    <xs:sequence>
      <xs:element name="TypeDomain" type="TypeDomainValueType" minOccurs="0" maxOccurs="1"/>
    </xs:sequence>
    <xs:attribute name="uuid" type="UuidValueType" use="optional"/>
    <xs:attribute name="name" type="NonEmptyTokenType" use="optional"/>
    <xs:attribute name="side" type="AccountingFieldSideType" use="optional"/>
    <xs:attribute name="dimensionNumber" type="xs:unsignedInt" use="optional"/>
  </xs:complexType>

  <xs:simpleType name="TableColumnDataRoleType"><xs:restriction base="xs:string">
)XSD";
    for (const auto name : model::metamodel::table_column_data_role_names) {
        output += "    <xs:enumeration";
        append_attribute(output, "value", name);
        output += "/>\n";
    }
    output += R"XSD(  </xs:restriction></xs:simpleType>

  <xs:group name="DataPathTargetGroup">
    <xs:choice>
      <xs:element name="Member" type="DataPathMemberType" maxOccurs="128"/>
      <xs:element name="Column"><xs:complexType>
        <xs:sequence>
          <xs:element name="TypeDomain" type="TypeDomainValueType" minOccurs="0"/>
        </xs:sequence>
        <xs:attribute name="name" type="NonEmptyTokenType" use="required"/>
        <xs:attribute name="role" type="TableColumnDataRoleType" use="required"/>
        <xs:attribute name="id" type="xs:unsignedInt" use="optional"/>
      </xs:complexType></xs:element>
    </xs:choice>
  </xs:group>
  <xs:attributeGroup name="DataPathSourceAttributes">
    <xs:attribute name="attributeId" type="AttributeIdType" use="optional"/>
    <xs:attribute name="tableId" type="ObjectIdType" use="optional"/>
  </xs:attributeGroup>
  <xs:complexType name="DataPathType">
    <xs:group ref="DataPathTargetGroup" minOccurs="0"/>
    <xs:attributeGroup ref="DataPathSourceAttributes"/>
  </xs:complexType>
  <xs:complexType name="TypeLinkType">
    <xs:choice minOccurs="0">
      <xs:group ref="DataPathTargetGroup"/>
      <xs:element name="EventSource" type="TypeLinkEventSourceType"/>
    </xs:choice>
    <xs:attributeGroup ref="DataPathSourceAttributes"/>
  </xs:complexType>
  <xs:complexType name="TypeLinkEventSourceType">
    <xs:sequence>
      <xs:element name="FormRef"><xs:complexType><xs:attribute name="id" type="ObjectIdType" use="required"/></xs:complexType></xs:element>
    </xs:sequence>
    <xs:attribute name="event" type="xs:NCName" use="required" fixed=")XSD";
    output += model::type_link_form_event_name;
    output += R"XSD("/>
  </xs:complexType>

  <xs:simpleType name="BindingCoordinateType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="left"/>
      <xs:enumeration value="top"/>
      <xs:enumeration value="right"/>
      <xs:enumeration value="bottom"/>
      <xs:enumeration value="verticalCenter"/>
      <xs:enumeration value="horizontalCenter"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:simpleType name="BindingDimensionType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="width"/>
      <xs:enumeration value="height"/>
      <xs:enumeration value="minimumWidth"/>
      <xs:enumeration value="minimumHeight"/>
      <xs:enumeration value="stretch"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:complexType name="AnchorBindingType">
    <xs:sequence>
      <xs:element name="ProportionalBinding" type="ProportionalBindingType" minOccurs="0" maxOccurs="1"/>
    </xs:sequence>
    <xs:attribute name="coordinate" type="BindingCoordinateType" use="required"/>
    <xs:attribute name="targetCoordinate" type="BindingCoordinateType" use="required"/>
    <xs:attribute name="targetId" type="ObjectIdType" use="optional"/>
    <xs:attribute name="offset" type="xs:int" use="required"/>
  </xs:complexType>

  <xs:complexType name="ProportionalBindingType">
    <xs:attribute name="targetCoordinate" type="BindingCoordinateType" use="required"/>
    <xs:attribute name="targetId" type="ObjectIdType" use="optional"/>
    <xs:attribute name="offset" type="xs:int" use="required"/>
  </xs:complexType>

  <xs:complexType name="DimensionBindingType">
    <xs:attribute name="dimension" type="BindingDimensionType" use="required"/>
    <xs:attribute name="value" type="xs:int" use="required"/>
  </xs:complexType>

  <xs:complexType name="BindingsType">
    <xs:sequence>
      <xs:element name="AnchorBinding" type="AnchorBindingType" minOccurs="0" maxOccurs="unbounded"/>
      <xs:element name="DimensionBinding" type="DimensionBindingType" minOccurs="0" maxOccurs="unbounded"/>
    </xs:sequence>
    <xs:attribute name="manualHorizontal" type="xs:boolean" use="optional"/>
    <xs:attribute name="manualVertical" type="xs:boolean" use="optional"/>
  </xs:complexType>

  <xs:complexType name="AttributeType">
    <xs:sequence>
      <xs:element name="TypeDomain" type="TypeDomainValueType" minOccurs="1" maxOccurs="1"/>
      <xs:element name="Main" type="xs:boolean" minOccurs="0" maxOccurs="1"/>
      <xs:element name="StoredData" type="xs:boolean" minOccurs="0" maxOccurs="1"/>
      <xs:element name="KeepOnUnbind" type="xs:boolean" minOccurs="0" maxOccurs="1"/>
    </xs:sequence>
    <xs:attribute name="id" type="AttributeIdType" use="required"/>
    <xs:attribute name="name" type="xs:string" use="required"/>
  </xs:complexType>

  <xs:complexType name="AttributesType">
    <xs:sequence>
      <xs:element name="Attribute" type="AttributeType" minOccurs="0" maxOccurs="unbounded"/>
    </xs:sequence>
  </xs:complexType>

  <xs:complexType name="CommandType">
    <xs:sequence>
      <xs:element name="Title" type="LocalizedStringValueType" minOccurs="0" maxOccurs="1"/>
      <xs:element name="ChangesData" type="xs:boolean" minOccurs="0" maxOccurs="1"/>
      <xs:element name="Picture" type="PictureReferenceValueType" minOccurs="0" maxOccurs="1"/>
    </xs:sequence>
    <xs:attribute name="id" type="ObjectIdType" use="required"/>
    <xs:attribute name="name" type="xs:string" use="required"/>
    <xs:attribute name="handler" type="xs:string" use="required"/>
  </xs:complexType>

  <xs:complexType name="CommandsType">
    <xs:sequence>
      <xs:element name="Command" type="CommandType" minOccurs="0" maxOccurs="unbounded"/>
    </xs:sequence>
  </xs:complexType>

  <xs:simpleType name="PictureFormatType">
    <xs:restriction base="xs:string">
      <xs:enumeration value="gif"/>
      <xs:enumeration value="png"/>
      <xs:enumeration value="jpeg"/>
      <xs:enumeration value="bmp"/>
      <xs:enumeration value="ico"/>
      <xs:enumeration value="tiff"/>
    </xs:restriction>
  </xs:simpleType>

  <xs:complexType name="PictureAssetType">
    <xs:attribute name="id" type="ObjectIdType" use="required"/>
    <xs:attribute name="relativePath" type="xs:string" use="required"/>
    <xs:attribute name="format" type="PictureFormatType" use="required"/>
    <xs:attribute name="transparent" type="xs:boolean" use="optional" default="false"/>
    <xs:attribute name="transparentX" type="xs:long" use="optional" default="-1"/>
    <xs:attribute name="transparentY" type="xs:long" use="optional" default="-1"/>
    <xs:attribute name="uuid" type="UuidValueType" use="optional"/>
  </xs:complexType>

  <xs:complexType name="PictureAssetsType">
    <xs:sequence>
      <xs:element name="PictureAsset" type="PictureAssetType" minOccurs="0" maxOccurs="unbounded"/>
    </xs:sequence>
  </xs:complexType>
)XSD";
}

void append_property_element(
    std::string& output,
    const PropertyDescriptor& property,
    std::string_view indent,
    bool require_named_enumeration = false
) {
    if (property.value_codec == ValueCodec::form_controls ||
        property.value_codec == ValueCodec::panel_pages) return;
    output.append(indent);
    output += "<xs:element";
    append_attribute(output, "name", property.xml_name);
    append_attribute(output, "type", (require_named_enumeration || property.surface == PropertySurface::form_extension ||
        property.enumeration_type == "TextDocumentEditorExtension") &&
        !property.enumeration_type.empty()
            ? std::string(property.enumeration_type) + "ValueType" : std::string(xsd_type(property)));
    output += " minOccurs=\"0\" maxOccurs=\"1\"/>\n";
}

void append_property_elements(
    std::string& output,
    std::span<const PropertyDescriptor> properties,
    std::string_view indent = "      ",
    bool include_runtime_only = true
) {
    for (const auto& property : properties) {
        if ((property.control_kind == model::ControlKind::input_field ||
             property.control_kind == model::ControlKind::choice_field) &&
            property.api_name == "SelButtonPicture") {
            continue;
        }
        if (!include_runtime_only &&
            property.persistence == model::metamodel::PersistenceClass::runtime_only) {
            continue;
        }
        append_property_element(output, property, indent);
    }
}

void append_control_extension_elements(
    std::string& output,
    std::span<const PropertyDescriptor> properties,
    model::ControlKind control_kind
) {
    for (const auto& property : properties) {
        if (property.persistence == model::metamodel::PersistenceClass::runtime_only) {
            continue;
        }
        if (property.control_kind != model::ControlKind::panel &&
            property.control_kind != control_kind) {
            continue;
        }
        if (!is_reserved_control_extension(property)) {
            append_property_element(output, property, "      ");
        }
    }
}

void append_position_type(
    std::string& output,
    std::span<const PropertyDescriptor> properties
) {
    output += "  <xs:complexType name=\"PositionType\">\n    <xs:sequence>\n";
    append_property_elements(output, properties, "      ", false);
    output +=
        "      <xs:element name=\"Bindings\" type=\"BindingsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"SpreadsheetPosition\" type=\"SpreadsheetPositionType\" minOccurs=\"0\"/>\n"
        "    </xs:sequence>\n"
        "  </xs:complexType>\n\n";
}

void append_event_type(
    std::string& output,
    std::string_view type_name,
    std::span<const EventDescriptor> events,
    std::string_view compositor = "sequence"
) {
    output += "  <xs:complexType";
    append_attribute(output, "name", type_name);
    output += ">\n    <xs:";
    output += compositor;
    output += ">\n";
    for (const auto& event : events) {
        if (event.persistence == model::metamodel::PersistenceClass::unsupported_by_platform) continue;
        output += "      <xs:element";
        append_attribute(output, "name", event.xml_name);
        output +=
            " type=\"EventHandlerType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    }
    output += "    </xs:";
    output += compositor;
    output += ">\n  </xs:complexType>\n\n";
}

void append_child_item_type(
    std::string& output,
    std::string_view type_name,
    std::span<const ControlDescriptor> controls,
    bool include_page
) {
    output += "  <xs:complexType";
    append_attribute(output, "name", type_name);
    output += ">\n    <xs:choice minOccurs=\"0\" maxOccurs=\"unbounded\">\n";
    for (const auto& control : controls) {
        output += "      <xs:element";
        append_attribute(output, "ref", control.public_name);
        output += "/>\n";
    }
    if (include_page) {
        output += "      <xs:element ref=\"Page\"/>\n";
    }
    output += "    </xs:choice>\n  </xs:complexType>\n\n";
}

std::string generate_ordinary_form_xsd(const Metamodel& metamodel) {
    std::string output;
    output.reserve(64 * 1024);
    output +=
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\" "
        "elementFormDefault=\"unqualified\" attributeFormDefault=\"unqualified\">\n"
        "  <xs:annotation>\n"
        "    <xs:documentation>Generated from the executable ordinary-form metamodel.</xs:documentation>\n"
        "  </xs:annotation>\n";

    append_value_types(output);
    const auto* client_os = metamodel.property(model::ControlKind::input_field, "ClientOSInfo");
    if (!client_os) throw std::logic_error("missing ClientOSInfo descriptor");
    const auto* folder_view = metamodel.property(model::ControlKind::active_x_control, "FolderView");
    if (!folder_view) throw std::logic_error("missing ActiveX FolderView descriptor");
    std::set<std::string_view> emitted_enumerations;
    append_chart_enum_type(output, client_os->enumeration_type, client_os->enumeration_members, emitted_enumerations);
    append_chart_enum_type(output, "PivotChartScaleKeeping", model::metamodel::pivot_chart_scale_keeping, emitted_enumerations);
    append_chart_enum_type(output, folder_view->enumeration_type, folder_view->enumeration_members, emitted_enumerations);
    append_document_types(output);
    append_position_type(output, metamodel.panel_placement_properties());

    output += "  <xs:simpleType name=\"StandardMenuCommandType\"><xs:restriction base=\"xs:string\">";
    for (const auto& command : model::metamodel::standard_menu_commands)
        output += "<xs:enumeration value=\"" + std::string(command.public_name) + "\"/>";
    output += "</xs:restriction></xs:simpleType>\n";
    output += "  <xs:simpleType name=\"StandardCommandGroupType\"><xs:restriction base=\"xs:string\">";
    for (const auto& group : model::metamodel::platform_command_groups)
        output += "<xs:enumeration value=\"" + std::string(group.public_name) + "\"/>";
    output += "</xs:restriction></xs:simpleType>\n";
    output += R"XSD(  <xs:simpleType name="CommandBarButtonKindType"><xs:restriction base="xs:string"><xs:enumeration value="Action"/><xs:enumeration value="Submenu"/><xs:enumeration value="Separator"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="ButtonRepresentationType"><xs:restriction base="xs:string"><xs:enumeration value="Auto"/><xs:enumeration value="Picture"/><xs:enumeration value="Text"/><xs:enumeration value="PictureText"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="ClientInterfaceVariantType"><xs:restriction base="xs:string"><xs:enumeration value="Version8_0"/><xs:enumeration value="Version8_2"/><xs:enumeration value="Version8_2_OrdinaryApp"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="ClientInterfaceThemeType"><xs:restriction base="xs:string"><xs:enumeration value="Light"/><xs:enumeration value="Dark"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="CommandControlKindType"><xs:restriction base="xs:string"><xs:enumeration value="FromSource"/><xs:enumeration value="Button"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="CommandBarButtonOrderType"><xs:restriction base="xs:string"><xs:enumeration value="DontOrder"/><xs:enumeration value="Ascending"/><xs:enumeration value="Descending"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="CommandBarButtonReferenceNameType"><xs:restriction base="xs:string"><xs:minLength value="1"/></xs:restriction></xs:simpleType>
  <xs:complexType name="CommandBarButtonReferenceType"><xs:attribute name="name" type="CommandBarButtonReferenceNameType" use="required"/></xs:complexType>
  <xs:complexType name="AutomaticButtonsPlacementType"><xs:choice><xs:element name="BeforeButton" type="CommandBarButtonReferenceType"/><xs:element name="AfterLastButton"><xs:complexType><xs:attribute name="additionalButtons" type="xs:unsignedInt" default="0"/></xs:complexType></xs:element></xs:choice></xs:complexType>
  <xs:complexType name="AutomaticButtonsType"><xs:sequence><xs:element name="Placement" type="AutomaticButtonsPlacementType" minOccurs="0"/><xs:element name="ButtonRef" type="CommandBarButtonReferenceType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
  <xs:complexType name="CommandBarButtonsType"><xs:sequence><xs:element name="AutomaticButtons" type="AutomaticButtonsType" minOccurs="0"/><xs:element ref="CommandBarButton" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="autoFill" type="xs:boolean" default="false"/><xs:attribute name="commandGroup" type="StandardCommandGroupType"/></xs:complexType>
  <xs:complexType name="CommandSourceRefType"><xs:attribute name="sourceId" type="ObjectIdType" use="required"/></xs:complexType>
  <xs:complexType name="CommandSourceType"><xs:sequence><xs:element name="Buttons" type="CommandBarButtonsType" minOccurs="0"/></xs:sequence><xs:attribute name="id" type="ObjectIdType" use="required"/><xs:attribute name="standardContext" type="xs:boolean" default="false"/></xs:complexType>
  <xs:simpleType name="SubmenuGenerationContextType"><xs:restriction base="xs:string"><xs:enumeration value="Form"/><xs:enumeration value="CommandBar"/><xs:enumeration value="CommandSource"/><xs:enumeration value="CommandGroup"/></xs:restriction></xs:simpleType>
  <xs:complexType name="SubmenuGenerationType"><xs:attribute name="context" type="SubmenuGenerationContextType" use="required"/><xs:attribute name="sourceId" type="ObjectIdType"/><xs:attribute name="contextGroup" type="StandardCommandGroupType"/><xs:attribute name="targetGroup" type="StandardCommandGroupType"/><xs:attribute name="automaticContext" type="xs:boolean" default="true"/><xs:attribute name="standardContext" type="xs:boolean" default="false"/></xs:complexType>
  <xs:complexType name="CommandSourcesType"><xs:sequence><xs:element name="CommandSource" type="CommandSourceType" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
  <xs:complexType name="StoredDefaultActionType"><xs:sequence><xs:element name="Button" type="CommandBarButtonReferenceType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="sourceId" type="ObjectIdType"/><xs:attribute name="selected" type="xs:boolean" use="required"/></xs:complexType>
  <xs:simpleType name="CommandBarActionHandlerType"><xs:restriction base="xs:string"/></xs:simpleType>
  <xs:complexType name="CommandActionPresentationType"><xs:sequence>
    <xs:element name="Text" type="LocalizedStringValueType"/><xs:element name="ToolTip" type="LocalizedStringValueType"/><xs:element name="Description" type="LocalizedStringValueType"/>
  </xs:sequence><xs:attribute name="name" type="xs:string" use="required"/></xs:complexType>
  <xs:complexType name="CommandBarActionType"><xs:complexContent><xs:extension base="CommandActionPresentationType">
    <xs:attribute name="handler" type="CommandBarActionHandlerType" use="required"/>
  </xs:extension></xs:complexContent></xs:complexType>
  <xs:complexType name="RelatedInformationRegisterActionType"><xs:complexContent><xs:extension base="CommandActionPresentationType">
    <xs:attribute name="referenceTypeUuid" type="UuidValueType" use="required"/>
    <xs:attribute name="dimensionUuid" type="UuidValueType" use="required"/>
  </xs:extension></xs:complexContent></xs:complexType>
  <xs:simpleType name="StandardMenuActionSourceType"><xs:restriction base="xs:string"><xs:enumeration value="Form"/><xs:enumeration value="AllSources"/><xs:enumeration value="Control"/><xs:enumeration value="MissingControl"/><xs:enumeration value="UnavailableControl"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="StandardMenuActionContextType"><xs:restriction base="xs:string"><xs:enumeration value="Default"/><xs:enumeration value="CommandBar"/><xs:enumeration value="Form"/><xs:enumeration value="Submenu"/><xs:enumeration value="CommandSource"/><xs:enumeration value="Unassigned"/><xs:enumeration value="CommandGroup"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="StandardMenuSourceControlIdType"><xs:restriction base="xs:positiveInteger"><xs:maxInclusive value="2147483647"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="TypeLinkItemValueType"><xs:restriction base="xs:positiveInteger"><xs:maxInclusive value="2147483647"/></xs:restriction></xs:simpleType>
  <xs:complexType name="StandardMenuActionType"><xs:sequence><xs:element name="Button" type="CommandBarButtonReferenceType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="command" type="StandardMenuCommandType" use="required"/><xs:attribute name="context" type="StandardMenuActionContextType" use="required"/><xs:attribute name="commandBarId" type="ObjectIdType"/><xs:attribute name="contextSourceId" type="ObjectIdType"/><xs:attribute name="contextGroup" type="StandardCommandGroupType"/><xs:attribute name="source" type="StandardMenuActionSourceType" use="required"/><xs:attribute name="sourceControlId" type="StandardMenuSourceControlIdType"/><xs:attribute name="sourcePlacementPriority" type="xs:decimal"/><xs:attribute name="automaticContext" type="xs:boolean" default="true"/></xs:complexType>
  <xs:complexType name="CommandBarButtonType"><xs:sequence>
    <xs:element name="AutomaticInsertionLocks" type="xs:unsignedLong" minOccurs="0"><xs:annotation><xs:documentation xml:lang="ru">Счетчик удержаний IAutomaticDesignObject: положительное значение подавляет признак автоматического объекта, 0 снимает подавление. По умолчанию 1. Состояние механизма проектирования, не свойство встроенного языка.</xs:documentation></xs:annotation></xs:element>
    <xs:element name="Text" type="LocalizedTextValueType" minOccurs="0"/><xs:element name="AutomaticText" type="LocalizedStringValueType" minOccurs="0"/><xs:element name="Explanation" type="LocalizedTextValueType" minOccurs="0"/><xs:element name="ToolTip" type="LocalizedTextValueType" minOccurs="0"/>
    <xs:element name="Enabled" type="xs:boolean" minOccurs="0"/><xs:element name="Checked" type="xs:boolean" minOccurs="0"/><xs:element name="ChangesData" type="xs:boolean" minOccurs="0"/>
    <xs:element name="DefaultButton" type="xs:boolean" minOccurs="0"/>
    <xs:element name="Representation" type="ButtonRepresentationType" minOccurs="0"/><xs:element name="ClientInterfaceVariant" type="ClientInterfaceVariantType" minOccurs="0"/><xs:element name="ClientInterfaceTheme" type="ClientInterfaceThemeType" minOccurs="0"/><xs:element name="CommandControlKind" type="CommandControlKindType" minOccurs="0"/><xs:element name="PlacementPriority" type="xs:decimal" minOccurs="0" default="100"/><xs:element name="Shortcut" type="ShortcutValueType" minOccurs="0"/><xs:element name="Picture" type="PictureReferenceValueType" minOccurs="0"/><xs:element name="CommandIdentity" type="CompositeIdValueType" minOccurs="0"/><xs:choice minOccurs="0"><xs:element name="Action" type="CommandBarActionType"/><xs:element name="RelatedInformationRegisterAction" type="RelatedInformationRegisterActionType"/><xs:element name="MenuReference" type="CompositeIdValueType"/><xs:element name="StandardAction" type="StandardMenuActionType"/><xs:element name="MissingLocalCommand" type="NonEmptyTokenType"/></xs:choice><xs:element name="Order" type="CommandBarButtonOrderType" minOccurs="0"/><xs:element name="Generation" type="SubmenuGenerationType" minOccurs="0"/><xs:choice minOccurs="0"><xs:element name="Buttons" type="CommandBarButtonsType"/><xs:element name="CommandSourceRef" type="CommandSourceRefType"/></xs:choice>
  </xs:sequence><xs:attribute name="name" type="xs:string" use="required"/><xs:attribute name="type" type="CommandBarButtonKindType" use="required"/><xs:attribute name="actionId" type="CommandBarButtonReferenceNameType"/><xs:attribute name="actionRef" type="CommandBarButtonReferenceNameType"/></xs:complexType>
  <xs:element name="CommandBarButton" type="CommandBarButtonType"/>

  <xs:complexType name="DendrogramItemsType"><xs:sequence><xs:element name="Item" type="DendrogramItemType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
  <xs:complexType name="DendrogramItemType"><xs:sequence><xs:element name="Value" type="xs:string"/><xs:element name="Text" type="LocalizedStringValueType"/></xs:sequence></xs:complexType>
  <xs:complexType name="DendrogramLinksType"><xs:sequence><xs:element name="Link" type="DendrogramLinkType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
  <xs:complexType name="DendrogramLinkType"><xs:sequence><xs:element name="FirstItem" type="xs:string"/><xs:element name="SecondItem" type="xs:string"/><xs:element name="Title" type="LocalizedStringValueType"/><xs:element name="Distance" type="xs:decimal" minOccurs="0"/></xs:sequence></xs:complexType>

)XSD";

    output += R"XSD(  <xs:simpleType name="SpreadsheetCoordinateType"><xs:restriction base="xs:positiveInteger"><xs:maxInclusive value="4294967295"/></xs:restriction></xs:simpleType>
)XSD";
    output += "  <xs:simpleType name=\"SpreadsheetDocumentCellControlKindType\"><xs:restriction base=\"xs:string\">";
    for (const auto kind : model::metamodel::spreadsheet_cell_editor_kinds)
        output += "<xs:enumeration value=\"" + std::string(model::metamodel::descriptor_for(kind).public_name) + "\"/>";
    output += "</xs:restriction></xs:simpleType>\n";
    output += R"XSD(
  <xs:complexType name="SpreadsheetCellEditorEventType" mixed="true"><xs:sequence><xs:element name="Action" type="EventActionMetadataType" minOccurs="0"/></xs:sequence></xs:complexType>
  <xs:complexType name="SpreadsheetCellEditorEventsType"><xs:sequence>
)XSD";
    for (const auto& event : model::metamodel::spreadsheet_cell_editor_events()) {
        output += "    <xs:element name=\"" + std::string(event.xml_name) +
            "\" type=\"SpreadsheetCellEditorEventType\" minOccurs=\"0\"/>\n";
    }
    output += R"XSD(  </xs:sequence></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentCellControlType"><xs:sequence>
)XSD";
    for (const auto& property : model::metamodel::spreadsheet_cell_editor_properties())
        append_property_element(output, property, "    ");
    output += "    <xs:element name=\"ScalarInputFieldController\" type=\"ScalarInputFieldControllerType\" minOccurs=\"0\"/>\n";
    output += R"XSD(    <xs:element name="ChoiceList" minOccurs="0"><xs:complexType><xs:sequence><xs:element name="ValueList" type="ValueListValueType"/></xs:sequence></xs:complexType></xs:element>
    <xs:element name="Events" type="SpreadsheetCellEditorEventsType" minOccurs="0"/>
  </xs:sequence><xs:attribute name="type" type="SpreadsheetDocumentCellControlKindType" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentFormatPictureType"><xs:simpleContent><xs:extension base="PictureReferenceValueType"><xs:attribute name="empty" type="xs:boolean" fixed="true"/></xs:extension></xs:simpleContent></xs:complexType>
)XSD";
    const auto append_spreadsheet_format = [&](std::string_view name, model::metamodel::SpreadsheetFormatRole role) {
        output += "  <xs:complexType";
        append_attribute(output, "name", name);
        output += "><xs:sequence>\n";
        for (const auto& property : model::metamodel::spreadsheet_format_properties(role)) {
            if (property.value_codec == ValueCodec::picture) {
                output += "    <xs:element";
                append_attribute(output, "name", property.xml_name);
                output += " type=\"SpreadsheetDocumentFormatPictureType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
                continue;
            }
            if (property.value_codec != ValueCodec::enumeration) {
                append_property_element(output, property, "    ");
                continue;
            }
            output += "    <xs:element";
            append_attribute(output, "name", property.xml_name);
            output += " minOccurs=\"0\" maxOccurs=\"1\"><xs:complexType><xs:attribute name=\"type\" type=\"NonEmptyTokenType\" use=\"required\"";
            append_attribute(output, "fixed", property.enumeration_type);
            output += "/><xs:attribute name=\"member\" use=\"required\"><xs:simpleType><xs:restriction base=\"xs:string\">";
            for (const auto member : property.enumeration_members) {
                output += "<xs:enumeration";
                append_attribute(output, "value", member);
                output += "/>";
            }
            output += "</xs:restriction></xs:simpleType></xs:attribute></xs:complexType></xs:element>\n";
        }
        output += "  </xs:sequence></xs:complexType>\n";
    };
    append_spreadsheet_format("SpreadsheetDocumentFormatType", model::metamodel::SpreadsheetFormatRole::area);
    append_spreadsheet_format("SpreadsheetDrawingFormatType", model::metamodel::SpreadsheetFormatRole::drawing);
    output += R"XSD(  <xs:complexType name="SpreadsheetDocumentIndexedFormatType"><xs:sequence><xs:element name="Format" type="SpreadsheetDocumentFormatType"/></xs:sequence><xs:attribute name="index" type="SpreadsheetCoordinateType" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentStoredValueType" mixed="true"><xs:choice minOccurs="0"><xs:element name="String" type="xs:string"/><xs:element name="Number" type="xs:decimal"/><xs:element name="Boolean" type="xs:boolean"/><xs:element name="Date" type="xs:dateTime"/></xs:choice></xs:complexType>
  <xs:complexType name="SpreadsheetCellNoteType"><xs:sequence><xs:element name="Text" type="LocalizedTextValueType"/><xs:element name="Drawing" type="SpreadsheetDrawingType" minOccurs="0"/></xs:sequence></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentCellType"><xs:sequence><xs:choice minOccurs="0"><xs:sequence><xs:element name="Text" type="LocalizedTextValueType"/><xs:element name="DetailParameter" type="xs:string" minOccurs="0"/></xs:sequence><xs:sequence><xs:element name="ContainsValue" type="xs:boolean" fixed="true"/><xs:element name="ValueType" type="TypeDomainValueType"/><xs:element name="Value" type="SpreadsheetDocumentStoredValueType" minOccurs="0"/><xs:element name="Control" type="SpreadsheetDocumentCellControlType" minOccurs="0"/><xs:element name="DetailParameter" type="xs:string" minOccurs="0"/></xs:sequence><xs:element name="DetailParameter" type="xs:string"/></xs:choice><xs:element name="Note" type="SpreadsheetCellNoteType" minOccurs="0"/><xs:element name="Format" type="SpreadsheetDocumentFormatType" minOccurs="0"/></xs:sequence><xs:attribute name="row" type="SpreadsheetCoordinateType" use="required"/><xs:attribute name="column" type="SpreadsheetCoordinateType" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetLanguageInfoType"><xs:attribute name="id" type="xs:string" use="required"/><xs:attribute name="code" type="xs:string" use="required"/><xs:attribute name="description" type="xs:string"/></xs:complexType>
  <xs:complexType name="SpreadsheetLanguageSettingsType"><xs:sequence><xs:element name="Language" type="SpreadsheetLanguageInfoType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="currentLanguage" type="xs:string" use="required"/><xs:attribute name="defaultLanguage" type="xs:string" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentColumnSetFormatType"><xs:sequence><xs:element name="Format" type="SpreadsheetDocumentFormatType"/></xs:sequence><xs:attribute name="index" type="xs:unsignedInt" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentColumnSetType"><xs:sequence><xs:element name="DefaultColumnFormat" type="SpreadsheetDocumentFormatType"/><xs:element name="Column" type="SpreadsheetDocumentColumnSetFormatType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="uuid" type="UuidValueType" use="required"/><xs:attribute name="width" type="xs:unsignedInt" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentRowColumnSetRefType"><xs:attribute name="row" type="SpreadsheetCoordinateType" use="required"/><xs:attribute name="columnSetUuid" type="UuidValueType" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentVerticalPageBreakType"><xs:attribute name="position" type="xs:int" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentHorizontalPageBreakType"><xs:attribute name="position" type="xs:int" use="required"/><xs:attribute name="columnSetUuid" type="UuidValueType"/></xs:complexType>
  <xs:simpleType name="SpreadsheetDrawingKindType"><xs:restriction base="xs:string">
)XSD";
    for (const auto& kind : model::metamodel::spreadsheet_drawing_kinds)
        output += "    <xs:enumeration value=\"" + std::string(kind.name) + "\"/>\n";
    output += R"XSD(  </xs:restriction></xs:simpleType>
  <xs:simpleType name="SpreadsheetDrawingPictureSizeType"><xs:restriction base="xs:string">
)XSD";
    for (const auto size : model::metamodel::spreadsheet_picture_sizes)
        output += "    <xs:enumeration value=\"" + std::string(size) + "\"/>\n";
    output += R"XSD(  </xs:restriction></xs:simpleType>
  <xs:complexType name="SpreadsheetDrawingAnchorType"><xs:attribute name="row" type="SpreadsheetCoordinateType" use="required"/><xs:attribute name="column" type="SpreadsheetCoordinateType" use="required"/><xs:attribute name="rowOffset" type="xs:int" use="required"/><xs:attribute name="columnOffset" type="xs:int" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetPositionType">
    <xs:sequence><xs:element name="Begin" type="SpreadsheetDrawingAnchorType"/><xs:element name="End" type="SpreadsheetDrawingAnchorType"/></xs:sequence>
    <xs:attribute name="drawingId" type="xs:unsignedLong" default="0"/>
    <xs:attribute name="embeddedIntoCell" type="xs:boolean" default="false"/>
  </xs:complexType>
  <xs:complexType name="SpreadsheetDrawingType"><xs:sequence>
    <xs:element name="Begin" type="SpreadsheetDrawingAnchorType"/><xs:element name="End" type="SpreadsheetDrawingAnchorType"/>
    <xs:element name="Format" type="SpreadsheetDrawingFormatType" minOccurs="0"/>
    <xs:choice minOccurs="0"><xs:element name="Text" type="LocalizedTextValueType"/><xs:element name="Value" type="TypedValueType"/></xs:choice>
    <xs:element name="DetailParameter" type="xs:string" minOccurs="0"/><xs:element name="Picture" type="PictureReferenceValueType" minOccurs="0"/>
    <xs:element name="Chart" type="DrawingChartType" minOccurs="0"/>
    <xs:element name="Drawing" type="SpreadsheetDrawingType" minOccurs="0" maxOccurs="unbounded"/>
  </xs:sequence><xs:attribute name="id" type="xs:unsignedInt" use="required"/><xs:attribute name="kind" type="SpreadsheetDrawingKindType" use="required"/><xs:attribute name="autoSize" type="xs:boolean"/><xs:attribute name="pictureSize" type="SpreadsheetDrawingPictureSizeType"/></xs:complexType>
  <xs:complexType name="SpreadsheetDrawingsType"><xs:sequence><xs:element name="Drawing" type="SpreadsheetDrawingType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="lastAssignedId" type="xs:unsignedInt"/></xs:complexType>
  <xs:complexType name="SpreadsheetRangeType">
    <xs:attribute name="firstRow" type="SpreadsheetCoordinateType"/><xs:attribute name="firstColumn" type="SpreadsheetCoordinateType"/>
    <xs:attribute name="lastRow" type="SpreadsheetCoordinateType"/><xs:attribute name="lastColumn" type="SpreadsheetCoordinateType"/>
    <xs:attribute name="columnSetUuid" type="UuidValueType"/>
  </xs:complexType>
  <xs:complexType name="SpreadsheetNamedAreaType"><xs:complexContent><xs:extension base="SpreadsheetRangeType"><xs:attribute name="name" type="xs:string" use="required"/><xs:attribute name="designOnly" type="xs:boolean"/></xs:extension></xs:complexContent></xs:complexType>
  <xs:complexType name="SpreadsheetNamedDrawingType"><xs:attribute name="name" type="xs:string" use="required"/><xs:attribute name="drawingId" type="SpreadsheetCoordinateType" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetHeaderFooterPartType"><xs:choice>
    <xs:sequence>
      <xs:element name="Text" type="LocalizedTextValueType"/>
      <xs:element name="Format" type="SpreadsheetDocumentFormatType" minOccurs="0"/>
    </xs:sequence>
    <xs:element name="Format" type="SpreadsheetDocumentFormatType"/>
  </xs:choice></xs:complexType>
)XSD";
    output += R"XSD(  <xs:simpleType name="SpreadsheetAreaKindType"><xs:restriction base="xs:string">
)XSD";
    for (const auto& [name, kind] : model::metamodel::spreadsheet_area_kinds) {
        (void)kind;
        output += "    <xs:enumeration value=\"" + std::string(name) + "\"/>\n";
    }
    output += R"XSD(  </xs:restriction></xs:simpleType>
  <xs:complexType name="SpreadsheetSelectionType"><xs:complexContent><xs:extension base="SpreadsheetRangeType"><xs:attribute name="type" type="SpreadsheetAreaKindType" use="required"/></xs:extension></xs:complexContent></xs:complexType>
  <xs:complexType name="SpreadsheetPrintRepeatRowsType">
    <xs:attribute name="firstRow" type="SpreadsheetCoordinateType" use="required"/><xs:attribute name="rowCount" type="xs:unsignedInt" use="required"/>
  </xs:complexType>
  <xs:complexType name="SpreadsheetPrintRepeatColumnsType">
    <xs:attribute name="firstColumn" type="SpreadsheetCoordinateType"/><xs:attribute name="columnCount" type="xs:unsignedInt"/>
    <xs:attribute name="defaultColumnSet" type="xs:boolean" fixed="true"/><xs:attribute name="columnSetUuid" type="UuidValueType"/>
  </xs:complexType>
)XSD";
    for (const bool document_owner : {false, true}) {
        output += std::string("  <xs:complexType name=\"") +
            (document_owner ? "SpreadsheetDocumentViewType" : "SpreadsheetFieldViewType") + "\">\n    <xs:sequence>\n";
        const auto append_option = [&](std::string_view name, std::string_view type) {
            output += "      <xs:element name=\"" + std::string(name) + "\" type=\"" + std::string(type) + "\" minOccurs=\"0\"/>\n";
        };
        for (const auto& property : model::metamodel::spreadsheet_view_numbers)
            append_option(property.name, "xs:long");
        for (const auto& property : model::metamodel::spreadsheet_view_flags)
            if (document_owner || !property.document_only) append_option(property.name, "xs:boolean");
        append_option("CurrentLanguage", "xs:string");
        output += R"XSD(      <xs:element name="Selection" type="SpreadsheetSelectionType" minOccurs="0" maxOccurs="unbounded"/>
      <xs:element name="SelectedDrawing" type="xs:unsignedLong" minOccurs="0" maxOccurs="unbounded"/>
    </xs:sequence>
  </xs:complexType>
)XSD";
    }
    using model::metamodel::SpreadsheetPrintValue;
    const auto print_enum_name = [](std::string_view name) {
        return "Spreadsheet" + std::string(name) + (name.ends_with("Type") ? "" : "Type");
    };
    for (const auto& option : model::metamodel::spreadsheet_print_properties) {
        if (option.value != SpreadsheetPrintValue::enumeration) continue;
        output += "  <xs:simpleType name=\"" + print_enum_name(option.name) + "\"><xs:restriction base=\"xs:string\">";
        for (const auto& member : option.members)
            output += "<xs:enumeration value=\"" + std::string(member.first) + "\"/>";
        output += "</xs:restriction></xs:simpleType>\n";
    }
    output += "  <xs:simpleType name=\"SpreadsheetPrintLengthType\"><xs:restriction base=\"xs:decimal\"><xs:fractionDigits value=\"2\"/></xs:restriction></xs:simpleType>\n"
        "  <xs:complexType name=\"SpreadsheetPrintSettingsType\"><xs:sequence>\n"
        "    <xs:choice minOccurs=\"0\"><xs:element name=\"Paper\" type=\"xs:decimal\"/><xs:element name=\"PageSize\" type=\"xs:string\"/></xs:choice>\n";
    for (const auto& option : model::metamodel::spreadsheet_print_properties) {
        if (option.key == 0) continue;
        std::string type;
        switch (option.value) {
            case SpreadsheetPrintValue::text: type = "xs:string"; break;
            case SpreadsheetPrintValue::flag: type = "xs:boolean"; break;
            case SpreadsheetPrintValue::number: type = "xs:decimal"; break;
            case SpreadsheetPrintValue::length: type = "SpreadsheetPrintLengthType"; break;
            case SpreadsheetPrintValue::enumeration: type = print_enum_name(option.name); break;
        }
        output += "    <xs:element name=\"" + std::string(option.name) + "\" type=\"" + type + "\" minOccurs=\"0\"/>\n";
    }
    output += "  </xs:sequence></xs:complexType>\n";
    output += "  <xs:complexType name=\"SpreadsheetPivotTableType\"><xs:sequence>\n";
    for (const auto& property : model::metamodel::spreadsheet_pivot_properties) {
        output += "    <xs:element";
        append_attribute(output, "name", property.name);
        append_attribute(output, "type", property.value_codec == ValueCodec::enumeration
            ? std::string(property.enumeration_type) + "ValueType" : std::string(xsd_type(property.value_codec)));
        output += " minOccurs=\"0\"/>\n";
    }
    output += "  </xs:sequence></xs:complexType>\n";
    output += R"XSD(  <xs:complexType name="SpreadsheetEmbeddedTableType"><xs:sequence><xs:element name="PivotTable" type="SpreadsheetPivotTableType"/></xs:sequence><xs:attribute name="name" type="xs:string" use="required"/><xs:attribute name="areaName" type="xs:string" use="required"/></xs:complexType>
  <xs:complexType name="SpreadsheetDocumentType"><xs:sequence><xs:element name="LanguageSettings" type="SpreadsheetLanguageSettingsType" minOccurs="0"/><xs:element name="DefaultFormat" type="SpreadsheetDocumentFormatType" minOccurs="0"/><xs:element name="DefaultColumnFormat" type="SpreadsheetDocumentFormatType" minOccurs="0"/><xs:element name="Row" type="SpreadsheetDocumentIndexedFormatType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="Column" type="SpreadsheetDocumentIndexedFormatType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="ColumnSet" type="SpreadsheetDocumentColumnSetType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="RowColumnSetRef" type="SpreadsheetDocumentRowColumnSetRefType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="VerticalPageBreak" type="SpreadsheetDocumentVerticalPageBreakType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="HorizontalPageBreak" type="SpreadsheetDocumentHorizontalPageBreakType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="Cell" type="SpreadsheetDocumentCellType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="Drawings" type="SpreadsheetDrawingsType" minOccurs="0"/><xs:element name="Merge" type="SpreadsheetRangeType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="VerticalUnmerge" type="SpreadsheetRangeType" minOccurs="0" maxOccurs="unbounded"/><xs:element name="HorizontalUnmerge" type="SpreadsheetRangeType" minOccurs="0" maxOccurs="unbounded"/><xs:choice minOccurs="0" maxOccurs="unbounded"><xs:element name="NamedArea" type="SpreadsheetNamedAreaType"/><xs:element name="NamedDrawing" type="SpreadsheetNamedDrawingType"/></xs:choice>)XSD";
    for (const auto& part : model::metamodel::spreadsheet_header_footer_parts)
        output += "<xs:element name=\"" + std::string(part.name) +
            "\" type=\"SpreadsheetHeaderFooterPartType\" minOccurs=\"0\"/>";
    output += R"XSD(<xs:element name="TemplateMode" type="xs:boolean" minOccurs="0"/>
    <xs:element name="StepDirection" type="SpreadsheetDocumentStepDirectionTypeValueType" minOccurs="0"/>
    <xs:element name="PrintSettings" type="SpreadsheetPrintSettingsType" minOccurs="0"/>
    <xs:element name="PrintArea" type="SpreadsheetSelectionType" minOccurs="0"/>
    <xs:element name="RepeatOnRowPrint" type="SpreadsheetPrintRepeatRowsType" minOccurs="0"/>
    <xs:element name="RepeatOnColumnPrint" type="SpreadsheetPrintRepeatColumnsType" minOccurs="0"/>
    <xs:element name="DefaultView" type="SpreadsheetDocumentViewType" minOccurs="0"/>
    <xs:element name="EmbeddedTable" type="SpreadsheetEmbeddedTableType" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="height" type="xs:unsignedInt"/><xs:attribute name="width" type="xs:unsignedInt"/></xs:complexType>

)XSD";

    const auto gantt_enum = [&](std::string_view type, auto members) {
        output += "  <xs:simpleType";
        append_attribute(output, "name", type);
        output += "><xs:restriction base=\"xs:string\">";
        for (const auto member : members) {
            output += "<xs:enumeration";
            append_attribute(output, "value", member);
            output += "/>";
        }
        output += "</xs:restriction></xs:simpleType>\n";
    };
    gantt_enum("GanttTimeScalePlacementType", model::metamodel::gantt_time_scale_placements);
    gantt_enum("GanttTimeScaleUnitNameType", model::metamodel::gantt_time_units);
    gantt_enum("GanttTimeScaleDateFormatType", model::metamodel::gantt_time_scale_date_formats);
    output += R"XSD(  <xs:complexType name="GanttTimeScaleLevelType"><xs:sequence>
    <xs:element name="Line" type="LineValueType"/><xs:element name="ScaleColor" type="ColorValueType"/>
    <xs:element name="Format" type="LocalizedTextValueType" minOccurs="0"/>
    <xs:element name="BackColor" type="ColorValueType"/><xs:element name="TextColor" type="ColorValueType"/>
  </xs:sequence><xs:attribute name="unit" type="GanttTimeScaleUnitNameType" use="required"/>
    <xs:attribute name="interval" type="xs:unsignedInt" use="required"/><xs:attribute name="show" type="xs:boolean" use="required"/>
    <xs:attribute name="dayFormatRule" type="GanttTimeScaleDateFormatType" use="required"/>
    <xs:attribute name="showPeriodicalLabels" type="xs:boolean" use="required"/>
  </xs:complexType>
  <xs:complexType name="GanttTimeScaleType"><xs:sequence>
    <xs:element name="Level" type="GanttTimeScaleLevelType" minOccurs="0" maxOccurs="unbounded"/>
    <xs:element name="BackColor" type="ColorValueType"/><xs:element name="TextColor" type="ColorValueType"/>
  </xs:sequence><xs:attribute name="placement" type="GanttTimeScalePlacementType" use="required"/>
    <xs:attribute name="transparent" type="xs:boolean" use="required"/><xs:attribute name="currentLevel" type="xs:int" use="required"/>
  </xs:complexType>
  <xs:complexType name="GanttSeriesType"><xs:sequence>
    <xs:element name="Value" type="xs:string"/><xs:element name="Text" type="xs:string"/><xs:element name="Color" type="ColorValueType" minOccurs="0"/>
  </xs:sequence><xs:attribute name="id" type="ObjectIdType" use="required"/></xs:complexType>
  <xs:element name="GanttSeries" type="GanttSeriesType"/>
  <xs:complexType name="GanttPointType"><xs:sequence>
    <xs:element name="Value" type="xs:string"/><xs:element name="Text" type="xs:string"/><xs:element name="Color" type="ColorValueType" minOccurs="0"/>
  </xs:sequence><xs:attribute name="id" type="ObjectIdType" use="required"/></xs:complexType>
  <xs:element name="GanttPoint" type="GanttPointType"/>
  <xs:complexType name="GanttIntervalType"><xs:sequence>
    <xs:element name="StartDate" type="LocalDateValueType"/><xs:element name="EndDate" type="LocalDateValueType"/><xs:element name="Text" type="xs:string"/>
  </xs:sequence><xs:attribute name="pointRef" type="ObjectIdType" use="required"/><xs:attribute name="seriesRef" type="ObjectIdType" use="required"/></xs:complexType>
  <xs:element name="GanttInterval" type="GanttIntervalType"/>
  <xs:attributeGroup name="GanttDimensionSettings"><xs:attribute name="autoText" type="xs:boolean"/><xs:attribute name="useValuesReverseBehavior" type="xs:boolean"/></xs:attributeGroup>
  <xs:complexType name="GanttSeriesCollectionType"><xs:sequence><xs:element ref="GanttSeries" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attributeGroup ref="GanttDimensionSettings"/></xs:complexType>
  <xs:complexType name="GanttPointCollectionType"><xs:sequence><xs:element ref="GanttPoint" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attributeGroup ref="GanttDimensionSettings"/></xs:complexType>
  <xs:complexType name="GanttIntervalCollectionType"><xs:sequence><xs:element ref="GanttInterval" minOccurs="0" maxOccurs="unbounded"/></xs:sequence></xs:complexType>

)XSD";

    const auto controls = metamodel.controls();
    append_child_item_type(output, "ControlChildItemsType", controls, false);
    append_child_item_type(output, "PanelChildItemsType", controls, true);

    output += R"XSD(  <xs:complexType name="LevelLinesType"><xs:sequence>
    <xs:element name="LevelLine" minOccurs="1" maxOccurs="unbounded"><xs:complexType>
      <xs:attribute name="orientation" use="required"><xs:simpleType><xs:restriction base="xs:string"><xs:enumeration value="Horizontal"/><xs:enumeration value="Vertical"/></xs:restriction></xs:simpleType></xs:attribute>
      <xs:attribute name="coordinate" type="xs:int" use="required"/>
    </xs:complexType></xs:element>
  </xs:sequence></xs:complexType>

)XSD";
    output += R"XSD(  <xs:complexType name="OwnerDefaultControlType">
    <xs:attribute name="targetId" use="required">
      <xs:simpleType><xs:restriction base="xs:unsignedInt"><xs:minInclusive value="1"/><xs:maxInclusive value="4294967294"/></xs:restriction></xs:simpleType>
    </xs:attribute>
  </xs:complexType>

)XSD";
    output +=
        "  <xs:complexType name=\"PageType\">\n"
        "    <xs:sequence>\n"
        "      <xs:element name=\"Title\" type=\"LocalizedStringValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"TitlePicture\" type=\"PictureReferenceValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"ClientInterfaceVariant\" type=\"ClientInterfaceVariantType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Visible\" type=\"xs:boolean\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"

        "      <xs:element name=\"Enabled\" type=\"xs:boolean\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"IsOpen\" type=\"xs:boolean\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Position\" type=\"PositionType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"DefaultControl\" type=\"OwnerDefaultControlType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"LevelLines\" type=\"LevelLinesType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"ChildItems\" type=\"ControlChildItemsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "    </xs:sequence>\n"
        "    <xs:attribute name=\"name\" type=\"xs:string\" use=\"required\"/>\n"
        "  </xs:complexType>\n"
        "  <xs:element name=\"Page\" type=\"PageType\"/>\n\n";

    append_event_type(output, "FormEventsType", metamodel.form_events());
    for (const auto& control : controls) {
        append_event_type(
            output,
            std::string(control.public_name) + "EventsType",
            metamodel.events_for(control.kind));
    }

    output += "  <xs:complexType name=\"FormPanelType\"><xs:sequence>\n";
    append_property_elements(output, metamodel.root_panel_properties());
    output += "      <xs:element name=\"DefaultControl\" type=\"OwnerDefaultControlType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    output += "      <xs:element name=\"LevelLines\" type=\"LevelLinesType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    output += "      <xs:element name=\"Events\" type=\"PanelEventsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    output += "  </xs:sequence></xs:complexType>\n";
    output += "  <xs:complexType name=\"FormType\">\n    <xs:sequence>\n";
    append_property_elements(output, metamodel.form_properties(), "      ", false);
    output += "      <xs:element name=\"MainAttribute\" minOccurs=\"0\" maxOccurs=\"1\"><xs:complexType><xs:attribute name=\"attributeId\" type=\"AttributeIdType\" use=\"required\"/></xs:complexType></xs:element>\n";
    output += "      <xs:choice minOccurs=\"0\" maxOccurs=\"1\">\n";
    for (const auto& extension : model::metamodel::form_extensions) {
        output += "        <xs:element";
        append_attribute(output, "name", extension.xml_name);
        const auto properties = metamodel.form_extension_properties(extension.kind);
        const bool supports_saved_values = extension.kind == model::FormExtensionKind::data_processor ||
            extension.kind == model::FormExtensionKind::report;
        const bool supports_constants_content = extension.kind == model::FormExtensionKind::constants;
        if (properties.empty() && !supports_saved_values && !supports_constants_content) {
            output += "><xs:complexType/></xs:element>\n";
            continue;
        }
        output += "><xs:complexType><xs:sequence>\n";
        append_property_elements(output, properties, "          ", false);
        if (supports_saved_values) {
            output += "          <xs:element name=\"SavedValues\" minOccurs=\"0\" maxOccurs=\"1\"><xs:complexType><xs:sequence>\n";
            output += "            <xs:element name=\"SavedValue\" minOccurs=\"0\" maxOccurs=\"";
            output += std::to_string(model::max_saved_value_bindings);
            output += "\"><xs:complexType>\n"
                "              <xs:attribute name=\"sourceId\" type=\"UuidValueType\" use=\"required\"/>\n"
                "              <xs:attribute name=\"name\" type=\"NonEmptyTokenType\" use=\"required\"/>\n"
                "              <xs:attribute name=\"attributeId\" type=\"AttributeIdType\" use=\"optional\"/>\n"
                "            </xs:complexType></xs:element>\n"
                "          </xs:sequence></xs:complexType></xs:element>\n";
        }
        if (supports_constants_content) {
            output += "          <xs:element name=\"Content\" minOccurs=\"0\" maxOccurs=\"1\"><xs:complexType><xs:sequence>\n";
            output += "            <xs:element name=\"Constant\" minOccurs=\"1\" maxOccurs=\"";
            output += std::to_string(model::max_constants_content);
            output += "\"><xs:complexType>\n"
                "              <xs:attribute name=\"uuid\" type=\"UuidValueType\" use=\"required\"/>\n"
                "              <xs:attribute name=\"name\" type=\"NonEmptyTokenType\" use=\"optional\"/>\n"
                "            </xs:complexType></xs:element>\n"
                "          </xs:sequence></xs:complexType></xs:element>\n";
        }
        output += "        </xs:sequence></xs:complexType></xs:element>\n";
    }
    output += "      </xs:choice>\n";
    output +=
        "      <xs:element name=\"Events\" type=\"FormEventsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Attributes\" type=\"AttributesType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Commands\" type=\"CommandsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"PictureAssets\" type=\"PictureAssetsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"ChildItems\" type=\"PanelChildItemsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "    </xs:sequence>\n"
        "    <xs:attribute name=\"id\" type=\"ObjectIdType\" use=\"required\"/>\n"
        "    <xs:attribute name=\"name\" type=\"xs:string\" use=\"required\"/>\n"
        "    <xs:attribute name=\"ordinaryFormVersion\" type=\"xs:string\" use=\"required\" fixed=\"";
    append_xml_escaped(output, ordinary_form_xml_version);
    output +=
        "\"/>\n"
        "    <xs:attribute name=\"reconstructionComplete\" type=\"xs:boolean\" use=\"optional\" default=\"true\"/>\n"
        "  </xs:complexType>\n"
        "  <xs:element name=\"Form\" type=\"FormType\"/>\n\n";

    output +=
        "  <xs:simpleType name=\"TableColumnEditorKindType\">\n"
        "    <xs:restriction base=\"xs:string\">\n"
        "      <xs:enumeration value=\"InputField\"/>\n"
        "      <xs:enumeration value=\"ChoiceField\"/>\n"
        "      <xs:enumeration value=\"CheckBox\"/>\n"
        "    </xs:restriction>\n"
        "  </xs:simpleType>\n"
        "  <xs:simpleType name=\"TableColumnWidthValueType\"><xs:restriction base=\"xs:decimal\"><xs:minInclusive value=\"0\"/></xs:restriction></xs:simpleType>\n"
        "  <xs:complexType name=\"TableColumnWidthType\">\n"
        "    <xs:simpleContent>\n"
        "      <xs:extension base=\"TableColumnWidthValueType\">\n"
        "        <xs:attribute name=\"unit\" type=\"xs:string\" use=\"required\" fixed=\"form\"/>\n"
        "      </xs:extension>\n"
        "    </xs:simpleContent>\n"
        "  </xs:complexType>\n"
        ;
    const auto input_extension_schema_type = [](const auto& extension) {
        return !extension.selection_generation && extension.quick_choice_storage_slot
            ? std::string("ReferenceQuickChoiceInputFieldExtensionType")
            : std::string(extension.xml_name) + "Type";
    };
    std::set<std::string> input_extension_schema_types;
    for (const auto& extension : model::metamodel::input_field_extensions) {
        const auto properties = model::metamodel::input_field_extension_property_descriptors(extension.kind);
        if (properties.empty()) continue;
        const auto schema_type = input_extension_schema_type(extension);
        if (!input_extension_schema_types.insert(schema_type).second) continue;
        output += "  <xs:complexType";
        append_attribute(output, "name", schema_type);
        output += "><xs:sequence>\n";
        for (const auto& property : properties)
            append_property_element(output, property, "    ", true);
        if (extension.kind == model::InputFieldExtensionKind::catalog)
            output += "    <xs:element name=\"ChoiceByOwner\" type=\"DataPathType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
        output += "  </xs:sequence></xs:complexType>\n";
    }
    output +=
        "  <xs:complexType name=\"ScalarInputFieldControllerType\"><xs:sequence>\n"
        "    <xs:element name=\"Mask\" type=\"xs:string\" minOccurs=\"0\"/>\n"
        "    <xs:element name=\"FieldSettings\" minOccurs=\"0\"><xs:complexType><xs:sequence>\n";
    for (const auto name : model::metamodel::scalar_input_field_settings) {
        const auto* descriptor = metamodel.property(model::ControlKind::input_field, name);
        if (!descriptor) throw std::logic_error("missing scalar controller field property descriptor");
        append_property_element(output, *descriptor, "      ");
    }
    output += "      <xs:element name=\"InputQualifiers\" minOccurs=\"0\"><xs:complexType>"
        "<xs:attribute name=\"length\" type=\"xs:unsignedInt\" use=\"required\"/>"
        "<xs:attribute name=\"precision\" type=\"xs:unsignedInt\" use=\"required\"/>"
        "<xs:attribute name=\"nonNegative\" type=\"xs:boolean\" use=\"required\"/>"
        "</xs:complexType></xs:element>\n"
        "    </xs:sequence></xs:complexType></xs:element>\n"
        "  </xs:sequence></xs:complexType>\n";
    std::vector<EventDescriptor> column_editor_events;
    for (const auto kind : {model::ControlKind::input_field, model::ControlKind::choice_field, model::ControlKind::check_box}) {
        for (const auto& event : metamodel.events_for(kind)) {
            if (std::ranges::find(column_editor_events, event.xml_name, &EventDescriptor::xml_name) == column_editor_events.end())
                column_editor_events.push_back(event);
        }
    }
    append_event_type(output, "TableColumnEditorEventsType", column_editor_events, "all");
    output +=
        "  <xs:complexType name=\"TableColumnControlType\">\n"
        "    <xs:sequence>\n"
        "      <xs:element name=\"ValueType\" type=\"TypeDomainValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"InheritClientWindowContext\" type=\"xs:boolean\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"DefaultStringLength\" type=\"xs:unsignedInt\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"TypeLink\" type=\"TypeLinkType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        ;
    const auto append_input_field_extension = [&](const auto& extension) {
        output += "        <xs:element";
        append_attribute(output, "name", extension.xml_name);
        if (model::metamodel::input_field_extension_property_descriptors(extension.kind).empty()) {
            output += "><xs:complexType/></xs:element>\n";
        } else {
            append_attribute(output, "type", input_extension_schema_type(extension));
            output += "/>\n";
        }
    };
    const auto append_input_field_controllers = [&](bool column) {
        output += "      <xs:choice minOccurs=\"0\" maxOccurs=\"unbounded\">\n";
        for (const auto& extension : model::metamodel::input_field_extensions)
            if (column || !extension.column_only) append_input_field_extension(extension);
        output += "        <xs:element";
        append_attribute(output, "name", model::metamodel::scalar_input_field_controller_xml_name);
        output += " type=\"ScalarInputFieldControllerType\"/>\n";
        output += "      </xs:choice>\n";
    };
    append_input_field_controllers(true);
    for (const auto name : model::metamodel::table_column_input_properties) {
        if (name == "Font" || name == "ToolTip") continue;
        const auto* descriptor = metamodel.property(model::ControlKind::input_field, name);
        if (!descriptor) throw std::logic_error("missing InputField column editor descriptor");
        append_property_element(output, *descriptor, "      ");
    }
    for (const auto name : {"TitleLocation", "ThreeState", "UseNumericValue"}) {
        const auto* descriptor = metamodel.property(model::ControlKind::check_box, name);
        if (!descriptor) throw std::logic_error("missing CheckBox column editor descriptor");
        append_property_element(output, *descriptor, "      ");
    }
    output +=
        "      <xs:element name=\"Caption\" type=\"LocalizedTextValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"ToolTip\" type=\"LocalizedTextValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Font\" type=\"FontValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"ChoiceList\" type=\"ChoiceFieldListType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Events\" type=\"TableColumnEditorEventsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "    </xs:sequence>\n"
        "    <xs:attribute name=\"type\" type=\"TableColumnEditorKindType\" use=\"required\"/>\n"
        "  </xs:complexType>\n"
        "  <xs:complexType name=\"TableColumnMetadataFieldType\">\n"
        "    <xs:attribute name=\"name\" type=\"xs:string\" use=\"optional\"/>\n"
        "    <xs:attribute name=\"uuid\" type=\"UuidValueType\" use=\"optional\"/>\n"
        "    <xs:attribute name=\"side\" type=\"AccountingFieldSideType\" use=\"optional\"/>\n"
        "    <xs:attribute name=\"dimensionNumber\" type=\"xs:unsignedInt\" use=\"optional\"/>\n"
        "  </xs:complexType>\n"
        "  <xs:complexType name=\"TableColumnType\">\n"
        "    <xs:sequence>\n"
        "      <xs:choice>\n"
        "        <xs:sequence>\n"
        "          <xs:element name=\"DataPath\" type=\"xs:string\"/>\n"
        "          <xs:element name=\"CheckData\" type=\"xs:string\" minOccurs=\"0\"/>\n"
        "          <xs:element name=\"PictureData\" type=\"xs:string\" minOccurs=\"0\"/>\n"
        "        </xs:sequence>\n"
        "        <xs:element name=\"Source\"><xs:complexType><xs:sequence>\n"
        "          <xs:element name=\"StandardPicture\" minOccurs=\"0\"><xs:complexType/></xs:element>\n"
        "          <xs:element name=\"MetadataField\" type=\"TableColumnMetadataFieldType\" minOccurs=\"0\"/>\n"
        "          <xs:element name=\"CheckData\" type=\"TableColumnMetadataFieldType\" minOccurs=\"0\"/>\n"
        "          <xs:element name=\"PictureData\" type=\"TableColumnMetadataFieldType\" minOccurs=\"0\"/>\n"
        "        </xs:sequence></xs:complexType></xs:element>\n"
        "      </xs:choice>\n"
        "      <xs:element name=\"Header\" type=\"LocalizedStringValueType\" minOccurs=\"1\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"HeaderToolTip\" type=\"LocalizedStringValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Format\" type=\"LocalizedStringValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Width\" type=\"TableColumnWidthType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        "      <xs:element name=\"Position\" type=\"xs:unsignedInt\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
        ;
    for (const auto& property : model::metamodel::table_column_presentation_descriptors()) {
        output += "      <xs:element";
        append_attribute(output, "name", property.name);
        append_attribute(output, "type", std::holds_alternative<model::metamodel::TableColumnUnsignedField>(property.member)
            ? "xs:unsignedInt" : xsd_type(property.value_codec));
        output += " minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    }
    for (const auto& property : model::metamodel::table_column_boolean_descriptors()) {
        output += "      <xs:element";
        append_attribute(output, "name", property.name);
        output += " type=\"xs:boolean\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    }
    for (const auto& property : model::metamodel::table_column_enumeration_descriptors()) {
        output += "      <xs:element";
        append_attribute(output, "name", property.name);
        output += " type=\"EnumerationValueType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    }
    output +=
        "      <xs:element name=\"ValueType\" type=\"TypeDomainValueType\" minOccurs=\"0\"/>\n"
        "      <xs:element name=\"Control\" type=\"TableColumnControlType\" minOccurs=\"0\"/>\n"
        "    </xs:sequence>\n"
        "    <xs:attribute name=\"name\" type=\"xs:string\" use=\"required\"/>\n"
        "    <xs:attribute name=\"id\" type=\"xs:unsignedInt\"/>\n"
        "  </xs:complexType>\n"
        "  <xs:complexType name=\"TableColumnsType\">\n"
        "    <xs:sequence>\n"
        "      <xs:element name=\"Column\" type=\"TableColumnType\" minOccurs=\"0\" maxOccurs=\"unbounded\"/>\n"
        "    </xs:sequence>\n"
        "  </xs:complexType>\n\n";

    output += R"XSD(  <xs:complexType name="TableEventSourceType">
    <xs:choice>
      <xs:element name="FormRef"><xs:complexType><xs:attribute name="id" type="ObjectIdType" use="required"/></xs:complexType></xs:element>
      <xs:element name="ControlRef"><xs:complexType><xs:attribute name="id" type="ObjectIdType" use="required"/></xs:complexType></xs:element>
    </xs:choice>
    <xs:attribute name="event" type="xs:NCName" use="required"/>
  </xs:complexType>
  <xs:complexType name="TableSourceBindingType"><xs:choice>
    <xs:element name="DataPath" type="DataPathType"/>
    <xs:element name="EventSource" type="TableEventSourceType"/>
  </xs:choice></xs:complexType>
)XSD";
    for (const auto& extension : model::metamodel::table_source_extension_descriptors()) {
        const std::string bindings_type = extension.kind == model::TableSourceExtensionKind::catalog_list
            ? "CatalogTableSourceBindingsType" : std::string(extension.xml_name) + "BindingsType";
        const auto roles = extension.binding_roles();
        if (!roles.empty()) {
            output += "  <xs:complexType";
            append_attribute(output, "name", bindings_type);
            output += "><xs:all>\n";
            for (const auto role : roles) {
                output += "    <xs:element";
                append_attribute(output, "name", model::metamodel::table_source_binding_names[static_cast<std::size_t>(role)]);
                output += " type=\"TableSourceBindingType\" minOccurs=\"0\"/>\n";
            }
            output += "  </xs:all></xs:complexType>\n";
        }
        const std::string event_type = std::string(extension.xml_name) + "EventsType";
        const auto events = model::metamodel::table_source_event_descriptors(extension.kind);
        if (!events.empty()) append_event_type(output, event_type, events);
        output += "  <xs:complexType";
        append_attribute(output, "name", std::string(extension.xml_name) + "Type");
        output += "><xs:sequence>\n";
        append_property_elements(output, model::metamodel::table_source_property_descriptors(extension.kind), "    ", false);
        if (!roles.empty()) {
            output += "    <xs:element name=\"Bindings\"";
            append_attribute(output, "type", bindings_type);
            output += " minOccurs=\"0\"/>\n";
        }
        if (!events.empty()) {
            output += "    <xs:element name=\"Events\"";
            append_attribute(output, "type", event_type);
            output += " minOccurs=\"0\"/>";
        }
        output += "</xs:sequence></xs:complexType>\n";
    }

    std::vector<model::metamodel::PropertyDescriptor> chart_before_color;
    std::vector<model::metamodel::PropertyDescriptor> chart_after_color;
    bool after_chart_color = false;
    for (const auto& property : metamodel.properties_for(model::ControlKind::chart)) {
        if (property.xml_name == "BackColor") { after_chart_color = true; continue; }
        if (property.api_name != "Series" && property.api_name != "Points" && property.api_name != "SummarySeries" &&
            property.api_name != "SeriesCount" && property.api_name != "PointCount" &&
            property.api_name != "PlotArea" && property.api_name != "LegendArea" && property.api_name != "TitleArea" && property.xml_name != "Title")
            (after_chart_color ? chart_after_color : chart_before_color).push_back(property);
    }
    output += "  <xs:group name=\"ChartPropertiesBeforeBackColor\"><xs:sequence>\n";
    append_property_elements(output, chart_before_color, "      ", false);
    output += "  </xs:sequence></xs:group>\n";
    output += "  <xs:group name=\"ChartPropertiesAfterBackColor\"><xs:sequence>\n";
    append_property_elements(output, chart_after_color, "      ", false);
    output += "  </xs:sequence></xs:group>\n";
    output += "  <xs:group name=\"ChartData\"><xs:sequence>\n";
    output += "      <xs:element name=\"PlotArea\" type=\"ChartPlotAreaType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    output += "      <xs:element name=\"LegendArea\" type=\"ChartLegendAreaType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    output += "      <xs:element name=\"TitleArea\" type=\"ChartTitleAreaType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    output += "      <xs:element name=\"SummarySeries\" type=\"ChartSummarySeriesType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
    output += "      <xs:element name=\"Series\" type=\"ChartSeriesCollectionType\" minOccurs=\"1\" maxOccurs=\"1\"/>\n";
    output += "      <xs:element name=\"Points\" type=\"ChartPointCollectionType\" minOccurs=\"1\" maxOccurs=\"1\"/>\n";
    output += "      <xs:element name=\"Values\" type=\"ChartValueCollectionType\" minOccurs=\"1\" maxOccurs=\"1\"/>\n";
    output += "  </xs:sequence></xs:group>\n";
    output += "  <xs:complexType name=\"OwnedChartType\">"
        "<xs:annotation><xs:documentation xml:lang=\"ru\">"
        "Сохраняемый агрегат Chart, созданный ChartExtensionBase для владельца. "
        "Не является отдельным контролом и не объявляет свойство BSL API."
        "</xs:documentation></xs:annotation><xs:sequence>"
        "<xs:group ref=\"ChartPropertiesBeforeBackColor\"/>"
        "<xs:group ref=\"ChartPropertiesAfterBackColor\"/>"
        "<xs:group ref=\"ChartData\"/>"
        "</xs:sequence></xs:complexType>\n";
    output += "  <xs:complexType name=\"DrawingChartType\"><xs:sequence>"
        "<xs:group ref=\"ChartPropertiesBeforeBackColor\"/>"
        "<xs:element name=\"BackColor\" type=\"ColorValueType\" minOccurs=\"0\"/>"
        "<xs:group ref=\"ChartPropertiesAfterBackColor\"/>"
        "<xs:group ref=\"ChartData\"/>"
        "</xs:sequence></xs:complexType>\n";

    for (const auto& area : model::metamodel::geographical_schema_areas()) {
        output += "  <xs:complexType";
        append_attribute(output, "name", "GeographicalSchema" + std::string(area.name) + "Type");
        output += "><xs:sequence>";
        for (const auto& property : area.properties) {
            output += "<xs:element";
            append_attribute(output, "name", property.name);
            append_attribute(output, "type", std::holds_alternative<bool model::GeographicalSchema::*>(property.member)
                ? "xs:boolean" : "xs:long");
            append_attribute(output, "minOccurs", "0");
            output += "/>";
        }
        output += "</xs:sequence></xs:complexType>\n";
    }
    output += "  <xs:complexType name=\"GeographicalSchemaType\"><xs:sequence>";
    for (const auto& area : model::metamodel::geographical_schema_areas()) {
        output += "<xs:element";
        append_attribute(output, "name", area.name);
        append_attribute(output, "type", "GeographicalSchema" + std::string(area.name) + "Type");
        append_attribute(output, "minOccurs", "0");
        output += "/>";
    }
    output += "</xs:sequence></xs:complexType>\n";

    const auto graphical_schema_enum = [&output](std::string_view type, const auto& names) {
        output += "  <xs:simpleType";
        append_attribute(output, "name", type);
        output += "><xs:restriction base=\"xs:string\">\n";
        for (const auto name : names) {
            output += "    <xs:enumeration";
            append_attribute(output, "value", name);
            output += "/>\n";
        }
        output += "  </xs:restriction></xs:simpleType>\n";
    };
    graphical_schema_enum("GraphicalSchemaGridDrawModeType", model::graphical_schema_grid_draw_mode_names);
    graphical_schema_enum("GraphicalSchemaSideType", model::graphical_schema_side_names);
    graphical_schema_enum("GraphicalSchemaPictureSizeType", model::graphical_schema_picture_size_names);
    graphical_schema_enum("GraphicalSchemaShapeType", model::graphical_schema_shape_names);
    graphical_schema_enum("GraphicalSchemaArrowType", model::graphical_schema_arrow_names);
    output += R"XSD(  <xs:complexType name="GraphicalSchemaItemType">
    <xs:sequence>
      <xs:element name="Title" type="LocalizedStringValueType" minOccurs="0"/>
      <xs:element name="Code" type="xs:string" minOccurs="0"/>
      <xs:element name="TabOrder" type="xs:int" minOccurs="0"/>
      <xs:element name="ZOrder" type="xs:int" minOccurs="0"/>
      <xs:element name="BackColor" type="ColorValueType" minOccurs="0"/>
      <xs:element name="TextColor" type="ColorValueType" minOccurs="0"/>
      <xs:element name="LineColor" type="ColorValueType" minOccurs="0"/>
      <xs:element name="Font" type="FontValueType" minOccurs="0"/>
      <xs:element name="ToolTip" type="LocalizedStringValueType" minOccurs="0"/>
      <xs:element name="PictureLocation" type="GraphicalSchemaSideType" minOccurs="0"/>
      <xs:element name="Transparent" type="xs:boolean" minOccurs="0"/>
      <xs:element name="GroupNum" type="xs:int" minOccurs="0"/>
    </xs:sequence>
    <xs:attribute name="id" type="xs:int" use="required"/>
  </xs:complexType>
  <xs:complexType name="GraphicalSchemaDecorationType"><xs:complexContent>
    <xs:extension base="GraphicalSchemaItemType"><xs:sequence>
      <xs:element name="Bounds"><xs:complexType>
        <xs:attribute name="left" type="xs:int" use="required"/>
        <xs:attribute name="top" type="xs:int" use="required"/>
        <xs:attribute name="right" type="xs:int" use="required"/>
        <xs:attribute name="bottom" type="xs:int" use="required"/>
      </xs:complexType></xs:element>
      <xs:element name="Shape" type="GraphicalSchemaShapeType" minOccurs="0"/>
      <xs:element name="PictureSize" type="GraphicalSchemaPictureSizeType" minOccurs="0"/>
      <xs:element name="Picture" type="PictureReferenceValueType" minOccurs="0"/>
    </xs:sequence></xs:extension>
  </xs:complexContent></xs:complexType>
  <xs:complexType name="GraphicalSchemaConnectorType"><xs:complexContent>
    <xs:extension base="GraphicalSchemaItemType"><xs:sequence>
      <xs:element name="BeginItem" type="xs:int"/>
      <xs:element name="EndItem" type="xs:int"/>
      <xs:element name="BeginSide" type="GraphicalSchemaSideType" minOccurs="0"/>
      <xs:element name="EndSide" type="GraphicalSchemaSideType" minOccurs="0"/>
      <xs:element name="BeginArrow" type="GraphicalSchemaArrowType" minOccurs="0"/>
      <xs:element name="EndArrow" type="GraphicalSchemaArrowType" minOccurs="0"/>
      <xs:element name="Points"><xs:complexType><xs:sequence>
        <xs:element name="Point" minOccurs="2" maxOccurs="unbounded"><xs:complexType>
          <xs:attribute name="x" type="xs:int" use="required"/>
          <xs:attribute name="y" type="xs:int" use="required"/>
        </xs:complexType></xs:element>
      </xs:sequence></xs:complexType></xs:element>
      <xs:element name="Line" type="LineValueType" minOccurs="0"/>
    </xs:sequence></xs:extension>
  </xs:complexContent></xs:complexType>
  <xs:complexType name="GraphicalSchemaType">
    <xs:sequence>
      <xs:element name="BackColor" type="ColorValueType" minOccurs="0"/>
      <xs:element name="GridEnabled" type="xs:boolean" minOccurs="0"/>
      <xs:element name="GridHorizontalStep" type="xs:int" minOccurs="0"/>
      <xs:element name="GridVerticalStep" type="xs:int" minOccurs="0"/>
      <xs:element name="DrawGridMode" type="GraphicalSchemaGridDrawModeType" minOccurs="0"/>
      <xs:element name="LastAssignedId" type="xs:long" minOccurs="0"/>
      <xs:element name="Items" minOccurs="0"><xs:complexType><xs:choice minOccurs="0" maxOccurs="unbounded">
        <xs:element name="Decoration" type="GraphicalSchemaDecorationType"/>
        <xs:element name="DecorativeLine" type="GraphicalSchemaConnectorType"/>
        <xs:element name="ConnectionLine" type="GraphicalSchemaConnectorType"/>
      </xs:choice></xs:complexType></xs:element>
    </xs:sequence>
  </xs:complexType>
)XSD";

    for (const auto& control : controls) {
        const std::string type_name = std::string(control.public_name) + "Type";
        output += "  <xs:complexType";
        append_attribute(output, "name", type_name);
        output += ">\n    <xs:sequence>\n";
        output +=
            "      <xs:element name=\"DataPath\" type=\"DataPathType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
        if (control.kind == model::ControlKind::input_field)
            output += "      <xs:element name=\"TypeLink\" type=\"TypeLinkType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
        if (control.kind == model::ControlKind::input_field) append_input_field_controllers(false);
        append_control_extension_elements(
            output,
            metamodel.control_extension_properties(),
            control.kind);
        if (control.kind == model::ControlKind::button) {
            const auto* action_source = metamodel.property(model::ControlKind::button, "ActionSource");
            if (action_source == nullptr) throw std::logic_error("Button ActionSource descriptor is missing");
            append_property_element(output, *action_source, "      ");
        }
        output +=
            "      <xs:element name=\"Position\" type=\"PositionType\" minOccurs=\"1\" maxOccurs=\"1\"/>\n";
        if (control.kind == model::ControlKind::choice_field)
            output += "      <xs:element name=\"ChoiceList\" type=\"ChoiceFieldListType\" minOccurs=\"0\"/>\n";
        if (control.kind == model::ControlKind::chart) {
            output += "      <xs:group ref=\"ChartPropertiesBeforeBackColor\"/>\n";
            const auto* back_color = metamodel.property(model::ControlKind::chart, "BackColor");
            if (!back_color) throw std::logic_error("Chart BackColor descriptor is missing");
            append_property_element(output, *back_color, "      ");
            output += "      <xs:group ref=\"ChartPropertiesAfterBackColor\"/>\n"
                "      <xs:group ref=\"ChartData\"/>\n";
        } else {
            if (control.kind == model::ControlKind::spreadsheet_document_field) {
                output +=
                    "      <xs:element name=\"Document\" type=\"SpreadsheetDocumentType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
                    "      <xs:element name=\"ViewSettings\" type=\"SpreadsheetFieldViewType\" minOccurs=\"0\"/>\n";
            }
            for (const auto& property : metamodel.properties_for(control.kind)) {
                if (control.kind == model::ControlKind::button && property.api_name == "ActionSource") {
                    continue;
                } else if (control.kind == model::ControlKind::table && property.api_name == "Columns") {
                    output +=
                        "      <xs:element name=\"Columns\" type=\"TableColumnsType\" minOccurs=\"1\" maxOccurs=\"1\"/>\n";
                } else if (property.persistence == model::metamodel::PersistenceClass::runtime_only ||
                           property.persistence == model::metamodel::PersistenceClass::unsupported_by_platform ||
                           property.surface == PropertySurface::panel_placement) {
                    continue;
                } else {
                    append_property_element(output, property, "      ");
                }
            }
        }
        if (control.kind == model::ControlKind::command_bar) {
            output += "      <xs:element name=\"CommandSources\" type=\"CommandSourcesType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
                "      <xs:element name=\"StoredDefaultAction\" type=\"StoredDefaultActionType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
        }
        if (control.kind == model::ControlKind::gantt_chart) {
            output +=
                "      <xs:element name=\"Series\" type=\"GanttSeriesCollectionType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
                "      <xs:element name=\"Points\" type=\"GanttPointCollectionType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
                "      <xs:element name=\"Intervals\" type=\"GanttIntervalCollectionType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n"
                "      <xs:element name=\"TimeScale\" type=\"GanttTimeScaleType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
        }

        if (control.kind == model::ControlKind::gantt_chart || control.kind == model::ControlKind::dendrogram ||
            control.kind == model::ControlKind::pivot_chart)
            output += "      <xs:element name=\"Chart\" type=\"OwnedChartType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";

        if (control.kind == model::ControlKind::geographical_schema_field)
            output += "      <xs:element name=\"GeographicalSchema\" type=\"GeographicalSchemaType\" minOccurs=\"0\"/>\n";

        if (control.kind == model::ControlKind::graphical_schema_field)
            output += "      <xs:element name=\"GraphicalSchema\" type=\"GraphicalSchemaType\" minOccurs=\"0\"/>\n";

        if (control.kind == model::ControlKind::table) {
            for (const auto& extension : model::metamodel::table_source_extension_descriptors()) {
                output += "      <xs:element";
                append_attribute(output, "name", extension.xml_name);
                append_attribute(output, "type", std::string(extension.xml_name) + "Type");
                output += " minOccurs=\"0\" maxOccurs=\"1\"/>\n";
            }
        }
        if (control.kind == model::ControlKind::panel) {
            output += "      <xs:element name=\"DefaultControl\" type=\"OwnerDefaultControlType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
            output += "      <xs:element name=\"LevelLines\" type=\"LevelLinesType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
        }
        output += "      <xs:element name=\"Events\" type=\"";
        append_xml_escaped(output, control.public_name);
        output += "EventsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
        switch (control.child_policy) {
            case ChildPolicy::forbidden:
                break;
            case ChildPolicy::ordered_controls:
                output +=
                    "      <xs:element name=\"ChildItems\" type=\"ControlChildItemsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
                break;
            case ChildPolicy::ordered_controls_and_pages:
                output +=
                    "      <xs:element name=\"ChildItems\" type=\"PanelChildItemsType\" minOccurs=\"0\" maxOccurs=\"1\"/>\n";
                break;
        }
        output +=
            "    </xs:sequence>\n"
            "    <xs:attribute name=\"name\" type=\"xs:string\" use=\"required\"/>\n"
            "    <xs:attribute name=\"id\" type=\"ObjectIdType\" use=\"required\"/>\n";
        if (control.kind == model::ControlKind::command_bar)
            output += "    <xs:attribute name=\"ownCommandCollection\" type=\"xs:boolean\" use=\"optional\"/>\n";
        if (control.kind == model::ControlKind::spreadsheet_document_field)
            output += "    <xs:attribute name=\"serializationVersion\" use=\"optional\" default=\"18\">"
                "<xs:simpleType><xs:restriction base=\"xs:string\">"
                "<xs:enumeration value=\"14\"/><xs:enumeration value=\"16\"/><xs:enumeration value=\"18\"/>"
                "</xs:restriction></xs:simpleType></xs:attribute>\n";
        output += "  </xs:complexType>\n";
        output += "  <xs:element";
        append_attribute(output, "name", control.public_name);
        append_attribute(output, "type", type_name);
        output += "/>\n\n";
    }

    output += "</xs:schema>\n";
    return output;
}

void append_palette_properties(
    std::string& output,
    std::span<const PropertyDescriptor> properties,
    std::string_view indent
) {
    for (const auto& property : properties) {
        output.append(indent);
        output += "<Property";
        append_attribute(output, "name", property.xml_name);
        append_attribute(output, "apiName", property.api_name);
        append_attribute(output, "russianName", as_utf8(property.russian_name));
        append_attribute(output, "russianType", as_utf8(property.platform_type));
        if ((property.control_kind == model::ControlKind::input_field ||
             property.control_kind == model::ControlKind::choice_field) &&
            property.api_name == "SelButtonPicture")
            append_attribute(output, "aliasOf", "ChoiceButtonPicture");
        if (property.surface == PropertySurface::panel_placement)
            append_attribute(output, "surface", "panelPlacement");
        if (property.designer_only)
            append_attribute(output, "designerOnly", "true");
        if (property.authoring_id) {
            append_attribute(output, "authoringId", std::to_string(*property.authoring_id));
            append_attribute(output, "authoringDefault", property.default_value.canonical);
        }
        if (property.extension_kind) {
            const auto extension = std::ranges::find(model::metamodel::form_extensions, *property.extension_kind,
                &model::metamodel::FormExtensionDescriptor::kind);
            if (extension == model::metamodel::form_extensions.end())
                throw std::logic_error("ordinary-form property extension is not registered");
            append_attribute(output, "formExtension", extension->xml_name);
        }
        if (property.persistence == model::metamodel::PersistenceClass::unsupported_by_platform)
            append_attribute(output, "available", "false");
        append_attribute(
            output,
            "valueCodec",
            model::metamodel::value_codec_name(property.value_codec));
        output += "/>\n";
    }
}

void append_palette_events(
    std::string& output,
    std::span<const EventDescriptor> events,
    std::string_view indent
) {
    for (const auto& event : events) {
        output.append(indent);
        output += "<Event";
        append_attribute(output, "name", event.xml_name);
        append_attribute(output, "apiName", event.api_name);
        append_attribute(output, "russianName", as_utf8(event.russian_name));
        if (!event.extension_kinds.empty()) {
            std::string names;
            for (const auto kind : event.extension_kinds) {
                const auto extension = std::ranges::find(model::metamodel::form_extensions, kind,
                    &model::metamodel::FormExtensionDescriptor::kind);
                if (extension == model::metamodel::form_extensions.end())
                    throw std::logic_error("ordinary-form event extension is not registered");
                if (!names.empty()) names += ' ';
                names += extension->xml_name;
            }
            append_attribute(output, "formExtensions", names);
        }
        if (event.persistence == model::metamodel::PersistenceClass::unsupported_by_platform)
            append_attribute(output, "available", "false");
        output += "/>\n";
    }
}

std::string generate_palette_xsd(const Metamodel& metamodel) {
    std::string output;
    output.reserve(96 * 1024);
    output +=
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\" "
        "elementFormDefault=\"unqualified\" attributeFormDefault=\"unqualified\">\n"
        "  <xs:annotation>\n"
        "    <xs:documentation>Generated bilingual annotations for the ordinary-form metamodel.</xs:documentation>\n"
        "    <xs:appinfo>\n"
        "      <Palette ordinaryFormVersion=\"";
    append_xml_escaped(output, ordinary_form_xml_version);
    output += "\"";
    append_attribute(output, "targetVersion", metamodel.coverage().target_platform_version);
    output +=
        ">\n"
        "        <Form>\n"
        "          <Properties>\n";
    append_palette_properties(output, metamodel.form_properties(), "            ");
    output += "          </Properties>\n          <Events>\n";
    append_palette_events(output, metamodel.form_events(), "            ");
    output +=
        "          </Events>\n"
        "        </Form>\n"
        "        <SharedProperties surface=\"formExtension\">\n";
    append_palette_properties(output, metamodel.form_extension_properties(), "          ");
    output +=
        "        </SharedProperties>\n"
        "        <SharedProperties surface=\"controlExtension\">\n";
    append_palette_properties(
        output,
        metamodel.control_extension_properties(),
        "          ");
    output +=
        "        </SharedProperties>\n"
        "        <SharedProperties surface=\"panelPlacement\">\n";
    append_palette_properties(
        output,
        metamodel.panel_placement_properties(),
        "          ");
    output += "        </SharedProperties>\n        <NamedConcept name=\"MainAttribute\" russianName=\"Основной реквизит\"/>\n        <NamedConcept name=\"TypeLink\" russianName=\"СвязьПоТипу\"/>\n"
        "        <NamedConcept name=\"ChoiceByOwner\" russianName=\"ВыборПоВладельцу\"/>\n"
        "        <NamedConcept name=\"TitlePicture\" russianName=\"КартинкаЗаголовка\"/>\n";
    for (const auto& extension : model::metamodel::form_extensions) {
        output += "        <NamedConcept";
        append_attribute(output, "name", extension.xml_name);
        append_attribute(output, "russianName", as_utf8(extension.russian_name));
        output += "/>\n";
        if (extension.kind == model::FormExtensionKind::data_processor || extension.kind == model::FormExtensionKind::report) {
            output += "        <NamedConcept name=\"SavedValues\" russianName=\"Сохраняемые значения\"";
            append_attribute(output, "formExtension", extension.xml_name);
            output += "/>\n        <NamedConcept name=\"SavedValue\" russianName=\"Сохраняемое значение\"";
            append_attribute(output, "formExtension", extension.xml_name);
            output += "/>\n";
        }
        if (extension.kind == model::FormExtensionKind::constants) {
            output += "        <NamedConcept name=\"Content\" russianName=\"Состав\" formExtension=\"ConstantsFormExtension\"/>\n"
                "        <NamedConcept name=\"Constant\" russianName=\"Константа\" formExtension=\"ConstantsFormExtension\"/>\n";
        }
    }
    for (const auto& extension : model::metamodel::input_field_extensions) {
        output += "        <NamedConcept";
        append_attribute(output, "name", extension.xml_name);
        append_attribute(output, "russianName", as_utf8(extension.russian_name));
        const auto properties = model::metamodel::input_field_extension_property_descriptors(extension.kind);
        if (!properties.empty()) {
            output += "><Properties>\n";
            append_palette_properties(output, properties, "          ");
            output += "        </Properties></NamedConcept>\n";
        } else {
            output += "/>\n";
        }
    }
    output += "        <NamedConcept";
    append_attribute(output, "name", model::metamodel::scalar_input_field_controller_xml_name);
    append_attribute(output, "russianName", "Скалярный контроллер поля ввода");
    output += "><Properties>\n"
        "          <Property name=\"FieldSettings\" russianName=\"Настройки поля ввода\"/>\n"
        "          <Property name=\"InputQualifiers\" russianName=\"Параметры ввода\"/>\n"
        "        </Properties></NamedConcept>\n";
    for (const auto& extension : model::metamodel::table_source_extension_descriptors()) {
        output += "        <NamedConcept";
        append_attribute(output, "name", extension.xml_name);
        append_attribute(output, "russianName", as_utf8(extension.russian_name));
        output += "><Properties>\n";
        append_palette_properties(output, model::metamodel::table_source_property_descriptors(extension.kind), "          ");
        output += "        </Properties>";
        if (!extension.standard_fields.empty()) {
            output += "<Fields>\n";
            const auto write_fields = [&](std::span<const model::metamodel::TableSourceFieldDescriptor> fields,
                std::string_view collections = {}) {
                for (const auto& field : fields) {
                    output += "          <Field";
                    append_attribute(output, "name", field.name);
                    append_attribute(output, "russianName", as_utf8(field.russian_name));
                    if (!collections.empty()) append_attribute(output, "collectionTypes", collections);
                    output += "/>\n";
                }
            };
            write_fields(extension.standard_fields);
            if (extension.kind == model::TableSourceExtensionKind::tabular_section) {
                using model::metamodel::TableRowKind;
                const auto inherited = extension.standard_fields.size();
                write_fields(model::metamodel::table_source_fields(extension.kind, TableRowKind::calculation_type)
                        .subspan(inherited), "BaseCalculationTypes DisplacingCalculationTypes LeadingCalculationTypes");
                write_fields(model::metamodel::table_source_fields(extension.kind, TableRowKind::ext_dimension)
                        .subspan(inherited), "ChartOfAccountsExtDimensionTypes");
            }
            output += "        </Fields>";
        }
        output += "<Events>\n";
        append_palette_events(output, model::metamodel::table_source_event_descriptors(extension.kind), "          ");
        output += "        </Events></NamedConcept>\n";
    }
    output += "        <NamedConcept name=\"GeographicalSchema\" apiName=\"GeographicalSchema\" russianName=\"ГеографическаяСхема\" russianType=\"ГеографическаяСхема\"><Properties>\n";
    for (const auto& area : model::metamodel::geographical_schema_areas()) {
        output += "          <NamedConcept";
        append_attribute(output, "name", area.name);
        append_attribute(output, "apiName", area.name);
        append_attribute(output, "russianName", as_utf8(area.russian_name));
        append_attribute(output, "russianType", as_utf8(area.russian_name));
        output += "><Properties>\n";
        for (const auto& property : area.properties) {
            const bool boolean = std::holds_alternative<bool model::GeographicalSchema::*>(property.member);
            output += "            <Property";
            append_attribute(output, "name", property.name);
            append_attribute(output, "apiName", property.name);
            append_attribute(output, "russianName", as_utf8(property.russian_name));
            append_attribute(output, "russianType", boolean ? "Булево" : "Число");
            append_attribute(output, "valueCodec", boolean ? "boolean" : "integer");
            output += "/>\n";
        }
        output += "          </Properties></NamedConcept>\n";
    }
    output += "        </Properties></NamedConcept>\n";
    output += R"XSD(        <NamedConcept name="GraphicalSchema" apiName="GraphicalSchema" russianName="ГрафическаяСхема" russianType="ГрафическаяСхема"><Properties>
          <Property name="BackColor" apiName="BackColor" russianName="ЦветФона" russianType="Цвет" valueCodec="color"/>
          <Property name="GridEnabled" apiName="GridEnabled" russianName="ИспользоватьСетку" russianType="Булево" valueCodec="boolean"/>
          <Property name="GridHorizontalStep" apiName="GridHorizontalStep" russianName="ГоризонтальныйШагСетки" russianType="Число" valueCodec="integer32"/>
          <Property name="GridVerticalStep" apiName="GridVerticalStep" russianName="ВертикальныйШагСетки" russianType="Число" valueCodec="integer32"/>
          <Property name="DrawGridMode" apiName="DrawGridMode" russianName="РежимОтрисовкиСетки" russianType="РежимОтрисовкиСеткиГрафическойСхемы" valueCodec="enumeration"/>
          <Property name="Items" apiName="Items" russianName="Элементы" russianType="" valueCodec="collection"/>
        </Properties></NamedConcept>
        <NamedConcept name="Decoration" apiName="GraphicalSchemaItemDecoration" russianName="ЭлементГрафическойСхемыДекорация" russianType="ЭлементГрафическойСхемыДекорация"><Properties>
          <Property name="PictureLocation" apiName="PictureLocation" russianName="ПоложениеКартинки" russianType="ПоложениеКартинкиЭлементаГрафическойСхемы" valueCodec="enumeration"/>
          <Property name="PictureSize" apiName="PictureSize" russianName="РазмерКартинки" russianType="РазмерКартинки" valueCodec="enumeration"/>
          <Property name="Transparent" apiName="Transparent" russianName="ПрозрачныйФон" russianType="Булево" valueCodec="boolean"/>
          <Property name="Shape" apiName="Shape" russianName="Фигура" russianType="ФигурыГрафическойСхемы" valueCodec="enumeration"/>
          <Property name="GroupNum" apiName="groupNum" russianName="" russianType="Число" valueCodec="integer32"/>
        </Properties></NamedConcept>
        <NamedConcept name="ConnectionLine" apiName="GraphicalSchemaItemConnectionLine" russianName="ЭлементГрафическойСхемыСоединительнаяЛиния" russianType="ЭлементГрафическойСхемыСоединительнаяЛиния"/>
        <NamedConcept name="DecorativeLine" apiName="GraphicalSchemaItemDecorativeLine" russianName="ЭлементГрафическойСхемыДекоративнаяЛиния" russianType="ЭлементГрафическойСхемыДекоративнаяЛиния"><Properties>
          <Property name="BeginItem" apiName="BeginItem" russianName="НачалоЭлемент" russianType="" valueCodec="integer32"/>
          <Property name="EndItem" apiName="EndItem" russianName="КонецЭлемент" russianType="" valueCodec="integer32"/>
          <Property name="BeginSide" apiName="BeginSide" russianName="НачалоСторона" russianType="ТипСтороныЭлементаГрафическойСхемы" valueCodec="enumeration"/>
          <Property name="EndSide" apiName="EndSide" russianName="КонецСторона" russianType="ТипСтороныЭлементаГрафическойСхемы" valueCodec="enumeration"/>
          <Property name="BeginArrow" apiName="BeginArrow" russianName="СтрелкаНачала" russianType="СтильСтрелки" valueCodec="enumeration"/>
          <Property name="EndArrow" apiName="EndArrow" russianName="СтрелкаКонца" russianType="СтильСтрелки" valueCodec="enumeration"/>
          <Property name="Line" apiName="Line" russianName="Линия" russianType="Линия" valueCodec="line"/>
        </Properties></NamedConcept>
)XSD";
    output += "        <Controls>\n";

    for (const auto& control : metamodel.controls()) {
        output += "          <Control";
        append_attribute(output, "name", control.public_name);
        append_attribute(output, "apiName", control.api_name);
        append_attribute(output, "russianName", as_utf8(control.russian_name));
        append_attribute(output, "children", child_policy_name(control.child_policy));
        output += ">\n            <Properties>\n";
        append_palette_properties(
            output,
            metamodel.properties_for(control.kind),
            "              ");
        output += "            </Properties>\n            <Events>\n";
        append_palette_events(
            output,
            metamodel.events_for(control.kind),
            "              ");
        output += "            </Events>\n          </Control>\n";
    }

    output += "        </Controls>\n        <StandardPictures>\n";
    for (const auto& picture : model::metamodel::standard_picture_descriptors()) {
        output += "          <Picture";
        append_attribute(output, "name", picture.runtime_name);
        append_attribute(output, "russianName", as_utf8(picture.russian_name));
        if (!picture.guid.empty()) append_attribute(output, "guid", picture.guid);
        if (picture.storage_id < 0) append_attribute(output, "storageId", std::to_string(picture.storage_id));
        output += "/>\n";
    }
    output += "        </StandardPictures>\n";
    output += "        <NamedColors>\n";
    for (const auto& color : model::metamodel::named_colors()) {
        output += "          <Color";
        append_attribute(output, "name", color.name);
        append_attribute(output, "russianName", as_utf8(color.russian_name));
        output += "/>\n";
    }
    output += "        </NamedColors>\n";
    output += "        <NamedFonts>\n";
    for (const auto& font : model::metamodel::named_fonts()) {
        output += "          <Font";
        append_attribute(output, "name", font.name);
        append_attribute(output, "russianName", as_utf8(font.russian_name));
        output += "/>\n";
    }
    output += "        </NamedFonts>\n";
    output += "        <NamedConcept name=\"Line\" russianName=\"Линия\" evidenceRefs=\"ev_d45a32e3b4cc4df1a1d06be5612b9233\"><Properties>\n";
    output += "          <Property name=\"LineType\" apiName=\"LineType\" russianName=\"ТипЛинии\" russianType=\"Перечисление\"/>\n";
    output += "          <Property name=\"Width\" apiName=\"Width\" russianName=\"Толщина\" russianType=\"Число\"/>\n";
    output += "          <Property name=\"Gap\" apiName=\"Gap\" russianName=\"Отступ\" russianType=\"Булево\"/>\n";
    static constexpr std::pair<std::string_view, std::string_view> line_members[] = {
        {"None", "НетЛинии"}, {"Solid", "Сплошная"}, {"Dotted", "Точечная"}, {"Dashed", "Пунктир"},
        {"DashDotted", "ПунктирТочка"}, {"DashDottedDotted", "ПунктирТочкаТочка"}, {"Double", "Двойная"},
        {"ThinDashed", "РедкийПунктир"}, {"ThickDashed", "ЧастыйПунктир"}, {"LargeDashed", "БольшойПунктир"},
    };
    for (const auto& family : model::metamodel::line_family_descriptors()) {
        const std::string_view russian_type = family.name == "ChartLineType" ? "ТипЛинииДиаграммы" :
            family.name == "SpreadsheetDocumentDrawingLineType" ? "ТипЛинииРисункаТабличногоДокумента" :
            family.name == "SpreadsheetDocumentCellLineType" ? "ТипЛинииЯчейкиТабличногоДокумента" : "ТипЛинииГеографическойСхемы";
        for (const auto member : family.members) {
            const auto label = std::ranges::find(line_members, member, &std::pair<std::string_view, std::string_view>::first);
            output += "          <Property";
            append_attribute(output, "name", std::string(family.name) + "." + std::string(member));
            append_attribute(output, "russianName", std::string(russian_type) + "." + std::string(label->second));
            append_attribute(output, "russianType", russian_type);
            output += "/>\n";
        }
    }
    output += "        </Properties></NamedConcept>\n";
    for (const auto& [concept_name, fields] : {
            std::pair{std::string_view{"ChartSeries"}, model::metamodel::chart_series_property_descriptors()},
            std::pair{std::string_view{"ChartSummarySeries"}, model::metamodel::chart_series_property_descriptors()},
            std::pair{std::string_view{"ChartTrendline"}, model::metamodel::chart_trendline_property_descriptors()}}) {
        output += "        <NamedConcept";
        append_attribute(output, "name", concept_name);
        append_attribute(output, "apiName", concept_name == "ChartSummarySeries" ? "SummarySeries" : concept_name);
        append_attribute(output, "russianName", concept_name == "ChartSummarySeries" ? "СводнаяСерия" : concept_name == "ChartSeries" ? "СерияДиаграммы" : "ЛинияТрендаДиаграммы");
        append_attribute(output, "russianType", concept_name == "ChartTrendline" ? "ЛинияТрендаДиаграммы" : "СерияДиаграммы");
        append_attribute(output, "source", concept_name == "ChartSummarySeries" ? "Chart.SummarySeries" : concept_name);
        append_attribute(output, "evidenceRefs", "ev_418fc1414bc745bbbb90a22694e5cae1 ev_0bf2de977ee74d0e8e69e117b819f78c ev_13ef0edd6d9249c8a3e28ec5cd81e80a ev_53548909d4e14fbbb2d03ed4a7cf4c30 ev_eb9b7fe1b8e143df99b272ab954a892d ev_612f08f59f24474e92f5bb692afc2409");
        output += "><Properties>";
        for (const auto& field : fields) {
            output += "<Property";
            append_attribute(output, "name", field.name);
            append_attribute(output, "apiName", field.name);
            append_attribute(output, "russianName", as_utf8(field.russian_name));
            append_attribute(output, "russianType", as_utf8(field.russian_type));
            append_attribute(output, "valueCodec", model::metamodel::value_codec_name(field.value_codec));
            if (field.normal_runtime_only) append_attribute(output, "persistence", concept_name == "ChartSeries" ? "runtime-only" : "persisted-editable");
            if (field.read_only) append_attribute(output, "apiAccess", "readOnly");
            if (field.name == "Indicator") append_attribute(output, "derivedFrom", "GraphicalRepresentationType");
            output += "/>";
        }
        if (concept_name == "ChartSeries")
            output += "<Property name=\"AutomaticText\" russianName=\"АвтоматическийТекст\" russianType=\"Булево\"/>";
        output += "</Properties></NamedConcept>\n";
    }
    output += "        <NamedConcept name=\"ChartScale\" russianName=\"ШкалаДиаграммы\" evidenceRefs=\"ev_43fb18e286fc41f592888037cb9471a7 ev_7965b712f58040819191d1e7ac14e38e ev_fdaf734b79924b48b1c6745d881c8b1a ev_8acb08b31fe04c098e2f7fc1cfb2359c ev_5a399212306c4804804215808cc216eb ev_afbdbf8284434954a3e84bf3bcd4a80c\"><Properties>";
    for (const auto& field : model::metamodel::chart_scale_property_descriptors()) {
        output += "<Property";
        append_attribute(output, "name", field.name);
        append_attribute(output, "russianName", as_utf8(field.russian_name));
        append_attribute(output, "russianType", as_utf8(field.russian_type));
        output += "/>";
    }
    output += "<Property name=\"TitleArea\" russianName=\"ОбластьЗаголовка\" russianType=\"ОбластьПодписиДиаграммы\"/>";
    output += "</Properties></NamedConcept>\n";
    output += "        <NamedConcept name=\"ChartLabelArea\" russianName=\"ОбластьПодписиДиаграммы\" evidenceRefs=\"ev_06107dec37cd4359b5847f1cdd35f46b ev_9ed24409c9af4f2e8adc67afacdbc1ff\"><Properties>";
    for (const auto& field : model::metamodel::chart_label_area_property_descriptors()) {
        output += "<Property";
        append_attribute(output, "name", field.name);
        append_attribute(output, "russianName", as_utf8(field.russian_name));
        append_attribute(output, "russianType", as_utf8(field.russian_type));
        output += "/>";
    }
    output += "</Properties></NamedConcept>\n";
    output += "        <NamedConcept name=\"ChartPlotAreaScales\" evidenceRefs=\"ev_43fb18e286fc41f592888037cb9471a7 ev_7965b712f58040819191d1e7ac14e38e\"><Properties>";
    for (const auto& owner : model::metamodel::chart_scale_owner_descriptors()) {
        output += "<Property";
        append_attribute(output, "name", owner.name);
        append_attribute(output, "russianName", as_utf8(owner.russian_name));
        append_attribute(output, "russianType", "ШкалаДиаграммы");
        output += "/>";
    }
    output += "</Properties></NamedConcept>\n";
    output +=
        "        <NamedConcept name=\"WindowsFonts\" russianName=\"WindowsШрифты\" evidenceRefs=\"ev_9d8015b7a8b246ffb91ce498507abd5f\"><Properties>\n"
        "          <Property name=\"DefaultGUIFont\" russianName=\"ШрифтДиалоговИМеню\" russianType=\"Шрифт\"/><Property name=\"OEMFixedFont\" russianName=\"OEMШрифтМоноширинный\" russianType=\"Шрифт\"/><Property name=\"ANSIFixedFont\" russianName=\"ANSIШрифтМоноширинный\" russianType=\"Шрифт\"/><Property name=\"ANSIVariableFont\" russianName=\"ANSIШрифтПропорциональный\" russianType=\"Шрифт\"/><Property name=\"SystemFont\" russianName=\"СистемныйШрифт\" russianType=\"Шрифт\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"ChartPlotArea\" russianName=\"ОбластьПостроенияДиаграммы\" evidenceRefs=\"ev_8716e61c09c841db91cbb280c8ef420e\"><Properties>\n"
        "          <Property name=\"Placement\" russianName=\"Расположение\" russianType=\"РасположениеОбластиПостроенияДиаграммы\"/><Property name=\"Left\" russianName=\"Лево\" russianType=\"Число\"/><Property name=\"Top\" russianName=\"Верх\" russianType=\"Число\"/><Property name=\"Right\" russianName=\"Право\" russianType=\"Число\"/><Property name=\"Bottom\" russianName=\"Низ\" russianType=\"Число\"/>\n"
        "          <Property name=\"Transparent\" russianName=\"ПрозрачныйФон\" russianType=\"Булево\"/><Property name=\"ShowDataTable\" russianName=\"ОтображатьТаблицуДанных\" russianType=\"Булево\"/><Property name=\"ShowScales\" russianName=\"ОтображатьШкалы\" russianType=\"Булево\"/>\n"
        "          <Property name=\"VerticalLinesDataTable\" russianName=\"ВертикальныеЛинииВТаблицеДанных\" russianType=\"Булево\"/><Property name=\"HorizontalLinesInDataTable\" russianName=\"ГоризонтальныеЛинииВТаблицеДанных\" russianType=\"Булево\"/><Property name=\"KeysInDataTable\" russianName=\"КлючиВТаблицеДанных\" russianType=\"Булево\"/>\n"
        "          <Property name=\"SurfaceColor\" russianName=\"ЦветПоверхности\" russianType=\"Цвет\"/><Property name=\"BorderColor\" russianName=\"ЦветРамки\" russianType=\"Цвет\"/><Property name=\"TextColor\" russianName=\"ЦветТекста\" russianType=\"Цвет\"/><Property name=\"BackColor\" russianName=\"ЦветФона\" russianType=\"Цвет\"/><Property name=\"ScaleColor\" russianName=\"ЦветШкал\" russianType=\"Цвет\"/>\n"
        "          <Property name=\"Border\" russianName=\"Рамка\" russianType=\"Рамка\"/><Property name=\"Font\" russianName=\"Шрифт\" russianType=\"Шрифт\"/>\n"
        "          <Property name=\"ScaleLines\" russianName=\"ЛинииШкал\" russianType=\"Линия\" valueCodec=\"line\"/>\n"
        "          <Property name=\"DataTableFormat\" russianName=\"ФорматВТаблицеДанных\" russianType=\"Строка\"/><Property name=\"AlignDataTable\" russianName=\"ВыравниваниеВТаблицеДанных\" russianType=\"ГоризонтальноеПоложение\"/><Property name=\"RadarChartScaleType\" russianName=\"ТипШкалыРадарнойДиаграммы\" russianType=\"ТипШкалыРадарнойДиаграммы\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"ChartLegendArea\" russianName=\"ОбластьЛегендыДиаграммы\" evidenceRefs=\"ev_8716e61c09c841db91cbb280c8ef420e\"><Properties>\n"
        "          <Property name=\"Placement\" russianName=\"Расположение\" russianType=\"РасположениеЛегендыДиаграммы\"/><Property name=\"Left\" russianName=\"Лево\" russianType=\"Число\"/><Property name=\"Top\" russianName=\"Верх\" russianType=\"Число\"/><Property name=\"Right\" russianName=\"Право\" russianType=\"Число\"/><Property name=\"Bottom\" russianName=\"Низ\" russianType=\"Число\"/>\n"
        "          <Property name=\"Transparent\" russianName=\"ПрозрачныйФон\" russianType=\"Булево\"/><Property name=\"Scrolling\" russianName=\"Прокрутка\" russianType=\"Булево\"/>\n"
        "          <Property name=\"BackColor\" russianName=\"ЦветФона\" russianType=\"Цвет\"/><Property name=\"BorderColor\" russianName=\"ЦветРамки\" russianType=\"Цвет\"/><Property name=\"TextColor\" russianName=\"ЦветТекста\" russianType=\"Цвет\"/>\n"
        "          <Property name=\"Border\" russianName=\"Рамка\" russianType=\"Рамка\"/><Property name=\"Font\" russianName=\"Шрифт\" russianType=\"Шрифт\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"ChartTitleArea\" russianName=\"ОбластьЗаголовкаДиаграммы\" evidenceRefs=\"ev_83977a2d0a9b4e51bb247f90a92dda94 ev_4808a25ecd9247c29b1be36957beade8\"><Properties>\n"
        "          <Property name=\"Text\" russianName=\"Текст\" russianType=\"Строка\"/><Property name=\"Placement\" russianName=\"Расположение\" russianType=\"РасположениеОбластиЗаголовкаДиаграммы\"/>\n"
        "          <Property name=\"Left\" russianName=\"Лево\" russianType=\"Число\"/><Property name=\"Top\" russianName=\"Верх\" russianType=\"Число\"/><Property name=\"Right\" russianName=\"Право\" russianType=\"Число\"/><Property name=\"Bottom\" russianName=\"Низ\" russianType=\"Число\"/>\n"
        "          <Property name=\"Transparent\" russianName=\"ПрозрачныйФон\" russianType=\"Булево\"/><Property name=\"BackColor\" russianName=\"ЦветФона\" russianType=\"Цвет\"/><Property name=\"BorderColor\" russianName=\"ЦветРамки\" russianType=\"Цвет\"/><Property name=\"TextColor\" russianName=\"ЦветТекста\" russianType=\"Цвет\"/>\n"
        "          <Property name=\"Border\" russianName=\"Рамка\" russianType=\"Рамка\"/><Property name=\"Font\" russianName=\"Шрифт\" russianType=\"Шрифт\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"ChartPoint\" russianName=\"ТочкаДиаграммы\"><Properties>\n"
        "          <Property name=\"Text\" apiName=\"Текст\" russianType=\"Строка\"/><Property name=\"Color\" apiName=\"Цвет\" russianType=\"Цвет\"/>\n"
        "          <Property name=\"AutomaticText\" russianName=\"АвтоматическийТекст\" russianType=\"Булево\"/><Property name=\"Line\" russianName=\"Линия\" russianType=\"Линия\"/><Property name=\"Marker\" russianName=\"Маркер\" russianType=\"ТипМаркераДиаграммы\"/><Property name=\"Separate\" russianName=\"Отделить\" russianType=\"Булево\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"GaugeChartQualityBand\" russianName=\"ПолосаИзмерительнойДиаграммы\"><Properties>\n"
        "          <Property name=\"Begin\" russianName=\"Начало\" russianType=\"Число\"/><Property name=\"End\" russianName=\"Конец\" russianType=\"Число\"/><Property name=\"BackColor\" russianName=\"ЦветФона\" russianType=\"Цвет\"/><Property name=\"Text\" russianName=\"Текст\" russianType=\"Строка\"/><Property name=\"ToolTip\" russianName=\"Подсказка\" russianType=\"Строка\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"Page\" russianName=\"СтраницаПанели\"><Properties>\n"
        "          <Property name=\"IsOpen\" russianName=\"Раскрыта\" russianType=\"Булево\" source=\"LayouterTab\" valueCodec=\"boolean\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"CommandBarButton\" russianName=\"КнопкаКоманднойПанели\"><Properties>\n"
        "          <Property name=\"Name\" russianName=\"Имя\"/><Property name=\"Type\" russianName=\"ТипКнопки\"/>\n"
        "          <Property name=\"Text\" russianName=\"Текст\"/><Property name=\"Explanation\" russianName=\"Пояснение\"/><Property name=\"ToolTip\" russianName=\"Подсказка\"/>\n"
        "          <Property name=\"Enabled\" russianName=\"Доступность\"/><Property name=\"Checked\" russianName=\"Пометка\"/><Property name=\"ChangesData\" russianName=\"ИзменяетДанные\"/>\n"
        "          <Property name=\"DefaultButton\" russianName=\"КнопкаПоУмолчанию\"/>\n"
        "          <Property name=\"AutomaticText\" russianName=\"Автоматический текст\"/><Property name=\"AutomaticInsertionLocks\" russianName=\"Счетчик удержаний автоматического объекта\" source=\"IAutomaticDesignObject\"/>\n"
        "          <Property name=\"Representation\" russianName=\"Отображение\"/><Property name=\"ClientInterfaceVariant\" russianName=\"ВариантИнтерфейсаКлиентскогоПриложения\" source=\"IClientInterfaceForCommand\"/><Property name=\"ClientInterfaceTheme\" russianName=\"ТемаИнтерфейсаКлиентскогоПриложения\" source=\"IClientInterfaceForCommand\"/><Property name=\"CommandControlKind\" russianName=\"ВидЭлементаКоманды\" source=\"IToolSource\"/><Property name=\"PlacementPriority\" russianName=\"Приоритет размещения\" source=\"DesignedButtonImpl\" valueCodec=\"decimal\"/><Property name=\"Shortcut\" russianName=\"СочетаниеКлавиш\"/><Property name=\"Picture\" russianName=\"Картинка\"/><Property name=\"Action\" russianName=\"Действие\"/><Property name=\"StandardAction\" russianName=\"СтандартноеДействие\"/><Property name=\"Order\" russianName=\"ПорядокКнопок\"/><Property name=\"Generation\" russianName=\"Формирование\"/><Property name=\"Buttons\" russianName=\"Кнопки\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"CommandSource\" russianName=\"Источник команд\" evidenceRefs=\"ev_96d3f83b0c704d5aab19384e030f7a90\"><Properties>\n"
        "          <Property name=\"Buttons\" russianName=\"Кнопки\" source=\"DesignedBandSource\"/><Property name=\"standardContext\" russianName=\"Контекст стандартных команд\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"CommandBarCommandCollection\" russianName=\"Коллекция команд панели\"><Properties>\n"
        "          <Property name=\"ownCommandCollection\" russianName=\"Собственная коллекция команд панели\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"StandardCommandGroup\" russianName=\"Стандартная группа команд\"><Properties>\n";
    for (const auto& group : model::metamodel::platform_command_groups) {
        output += "          <Property";
        append_attribute(output, "name", group.public_name);
        append_attribute(output, "russianName", as_utf8(group.russian_name));
        output += "/>\n";
    }
    output +=
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"Generation\" russianName=\"Формирование подменю\" evidenceRefs=\"ev_76083148d7de46d4ad24ca0985b583a4\"><Properties>\n"
        "          <Property name=\"context\" russianName=\"Контекст\"/><Property name=\"sourceId\" russianName=\"Источник команд\"/><Property name=\"automaticContext\" russianName=\"Автоматический контекст\"/><Property name=\"standardContext\" russianName=\"Контекст стандартных команд\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"StoredDefaultAction\" russianName=\"Сохраненное действие по умолчанию\" evidenceRefs=\"ev_96d3f83b0c704d5aab19384e030f7a90\"><Properties>\n"
        "          <Property name=\"Button\" russianName=\"Кнопка\"/><Property name=\"selected\" russianName=\"Выбрано формой\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"StandardAction\" russianName=\"СтандартноеДействие\"><Properties>\n"
        "          <Property name=\"command\" russianName=\"Команда\"/><Property name=\"context\" russianName=\"Контекст\"/><Property name=\"commandBarId\" russianName=\"КоманднаяПанель\"/><Property name=\"source\" russianName=\"Источник\"/><Property name=\"sourceControlId\" russianName=\"ЭлементИсточника\" source=\"IControlIdConvertor\"/><Property name=\"automaticContext\" russianName=\"Автоматический контекст\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"Action\" russianName=\"Действие\"><Properties>\n"
        "          <Property name=\"handler\" russianName=\"Обработчик\"/><Property name=\"Name\" russianName=\"Имя\"/><Property name=\"Text\" russianName=\"Текст\"/><Property name=\"ToolTip\" russianName=\"Подсказка\"/><Property name=\"Description\" russianName=\"Пояснение\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"GanttSeries\" russianName=\"СерияДиаграммыГанта\"><Properties>\n"
        "          <Property name=\"Value\" russianName=\"Значение\" russianType=\"Строка\"/><Property name=\"Text\" russianName=\"Текст\" russianType=\"Строка\"/><Property name=\"Color\" russianName=\"Цвет\" russianType=\"Цвет\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"GanttPoint\" russianName=\"ТочкаДиаграммыГанта\"><Properties>\n"
        "          <Property name=\"Value\" russianName=\"Значение\" russianType=\"Строка\"/><Property name=\"Text\" russianName=\"Текст\" russianType=\"Строка\"/><Property name=\"Color\" russianName=\"Цвет\" russianType=\"Цвет\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"GanttInterval\" russianName=\"ИнтервалДиаграммыГанта\"><Properties>\n"
        "          <Property name=\"pointRef\" russianName=\"Точка\"/><Property name=\"seriesRef\" russianName=\"Серия\"/><Property name=\"StartDate\" russianName=\"Начало\" russianType=\"Дата\"/><Property name=\"EndDate\" russianName=\"Окончание\" russianType=\"Дата\"/><Property name=\"Text\" russianName=\"Текст\" russianType=\"Строка\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"TableColumn\" russianName=\"КолонкаТабличногоПоля\"><Properties>\n"
        "          <Property name=\"Name\" russianName=\"Имя\"/><Property name=\"DataPath\" russianName=\"Данные\"/>\n"
        "          <Property name=\"CheckData\" apiName=\"CheckData\" russianName=\"ДанныеФлажка\" russianType=\"Строка\"/>\n"
        "          <Property name=\"PictureData\" apiName=\"PictureData\" russianName=\"ДанныеКартинки\" russianType=\"Строка\"/>\n"
        "          <Property name=\"Header\" russianName=\"ТекстШапки\"/>\n"
        "          <Property name=\"HeaderToolTip\" russianName=\"ПодсказкаВШапке\"/>\n"
        "          <Property name=\"Format\" russianName=\"Формат\"/>\n"
        "          <Property name=\"Width\" russianName=\"Ширина\" russianType=\"Число\" unit=\"form\"/>\n"
        "          <Property name=\"Position\" russianName=\"Положение\" russianType=\"Число\" valueCodec=\"integer\" designerOnly=\"true\" authoringId=\"15\"/>\n"
        ;
    for (const auto& property : model::metamodel::table_column_presentation_descriptors()) {
        output += "          <Property";
        append_attribute(output, "name", property.name);
        append_attribute(output, "apiName", property.name);
        append_attribute(output, "russianName", as_utf8(property.russian_name));
        append_attribute(output, "russianType", as_utf8(property.platform_type));
        append_attribute(output, "valueCodec", model::metamodel::value_codec_name(property.value_codec));
        if (const auto* integer = std::get_if<model::metamodel::TableColumnUnsignedField>(&property.member)) {
            append_attribute(output, "designerOnly", "true");
            append_attribute(output, "authoringId", std::to_string(integer->authoring_id));
            append_attribute(output, "default", std::to_string(integer->default_value));
        }
        output += "/>\n";
    }
    for (const auto& property : model::metamodel::table_column_boolean_descriptors()) {
        output += "          <Property";
        append_attribute(output, "name", property.name);
        if (property.authoring_id) {
            append_attribute(output, "designerOnly", "true");
            append_attribute(output, "authoringId", std::to_string(*property.authoring_id));
        } else {
            append_attribute(output, "apiName", property.name);
        }
        append_attribute(output, "russianName", as_utf8(property.russian_name));
        output += " russianType=\"Булево\" valueCodec=\"boolean\"/>\n";
    }
    for (const auto& property : model::metamodel::table_column_enumeration_descriptors()) {
        output += "          <Property";
        append_attribute(output, "name", property.name);
        append_attribute(output, "apiName", property.name);
        append_attribute(output, "russianName", as_utf8(property.russian_name));
        append_attribute(output, "russianType", as_utf8(property.platform_type));
        output += " valueCodec=\"enumeration\"/>\n";
    }
    output +=

        "          <Property name=\"Control\" russianName=\"ЭлементУправления\"/>\n"
        "          <Property name=\"ValueType\" russianName=\"ОписаниеТипа\" russianType=\"ОписаниеТипов\" source=\"storedTypeDescriptor\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"SpreadsheetDocumentFormat\" russianName=\"ФорматЯчейкиТабличногоДокумента\"><Properties>\n";
    append_palette_properties(output, model::metamodel::spreadsheet_format_properties(), "          ");
    output +=
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"SpreadsheetDrawingFormat\" russianName=\"ФорматРисункаТабличногоДокумента\"><Properties>\n";
    append_palette_properties(output, model::metamodel::spreadsheet_format_properties(
        model::metamodel::SpreadsheetFormatRole::drawing), "          ");
    output +=
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"SpreadsheetLanguageSettings\" russianName=\"ЯзыковыеНастройкиТабличногоДокумента\"><Properties>\n"
        "          <Property name=\"currentLanguage\" russianName=\"ТекущийЯзык\"/><Property name=\"defaultLanguage\" russianName=\"ЯзыкПоУмолчанию\"/><Property name=\"Language\" russianName=\"Язык\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"SpreadsheetLanguageInfo\" russianName=\"ОписаниеЯзыкаТабличногоДокумента\"><Properties>\n"
        "          <Property name=\"id\" russianName=\"Идентификатор\"/><Property name=\"code\" russianName=\"Код\"/><Property name=\"description\" russianName=\"Описание\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"SpreadsheetDocumentCell\" russianName=\"ОбластьЯчеекТабличногоДокумента\"><Properties>\n"
        "          <Property name=\"Text\" russianName=\"Текст\"/><Property name=\"DetailParameter\" russianName=\"ПараметрРасшифровки\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"SpreadsheetDocument\" russianName=\"ТабличныйДокумент\"><Properties>\n"
        "          <Property name=\"PrintArea\" russianName=\"ОбластьПечати\" russianType=\"ОбластьЯчеекТабличногоДокумента\"/>\n"
        "          <Property name=\"RepeatOnRowPrint\" russianName=\"ПовторятьПриПечатиСтроки\" russianType=\"ОбластьЯчеекТабличногоДокумента\"/>\n"
        "          <Property name=\"RepeatOnColumnPrint\" russianName=\"ПовторятьПриПечатиКолонки\" russianType=\"ОбластьЯчеекТабличногоДокумента\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"SpreadsheetDrawing\" russianName=\"РисунокТабличногоДокумента\"><Properties>\n"
        "          <Property name=\"Drawing\" russianName=\"ВложенныйРисунок\"/><Property name=\"kind\" russianName=\"ТипРисунка\"/>\n"
        "          <Property name=\"Text\" russianName=\"Текст\"/><Property name=\"Picture\" russianName=\"Картинка\"/>\n"
        "          <Property name=\"pictureSize\" russianName=\"РазмерКартинки\"/><Property name=\"autoSize\" russianName=\"АвтоРазмер\"/>\n"
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"SpreadsheetDocumentCellControl\" russianName=\"ЭлементУправленияЯчейкиТабличногоДокумента\"><Properties>\n";
    append_palette_properties(output, model::metamodel::spreadsheet_cell_editor_properties(), "          ");
    output +=
        "        </Properties></NamedConcept>\n"
        "        <NamedConcept name=\"TableColumnControl\" russianName=\"ЭлементУправленияКолонкиТабличногоПоля\"><Properties>\n"
        "          <Property name=\"Type\" russianName=\"ВидРедактора\"/><Property name=\"ValueType\" russianName=\"ТипЗначения\"/>\n";
    for (const auto name : model::metamodel::table_column_input_properties) {
        const auto* descriptor = metamodel.property(model::ControlKind::input_field, name);
        if (descriptor == nullptr) throw std::logic_error("missing InputField column editor descriptor");
        append_palette_properties(output, std::span{descriptor, 1}, "          ");
    }
    for (const auto name : {"TitleLocation", "ThreeState", "UseNumericValue"}) {
        const auto* descriptor = metamodel.property(model::ControlKind::check_box, name);
        if (!descriptor) throw std::logic_error("missing CheckBox column editor descriptor");
        append_palette_properties(output, std::span{descriptor, 1}, "          ");
    }
    output +=
        "          <Property name=\"Caption\" russianName=\"Заголовок\"/>\n"
        "        </Properties></NamedConcept>\n"
        "      </Palette>\n"
        "    </xs:appinfo>\n"
        "  </xs:annotation>\n"
        "</xs:schema>\n";
    return output;
}

}  // namespace

GeneratedSchemas generate_schemas(const Metamodel& metamodel) {
    validate_metamodel(metamodel);
    return {
        generate_ordinary_form_xsd(metamodel),
        generate_palette_xsd(metamodel),
    };
}

}  // namespace oof::source

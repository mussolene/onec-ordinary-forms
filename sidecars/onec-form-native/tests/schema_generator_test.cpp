#include <algorithm>
#include <array>
#include <cctype>
#include <cstdarg>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <libxml/parser.h>
#include <libxml/tree.h>
#include <libxml/xmlschemas.h>

#include "oof/model/metamodel.hpp"
#include "oof/source/schema_generator.hpp"

namespace {

using oof::model::metamodel::ChildPolicy;
using oof::model::metamodel::ControlDescriptor;
using oof::model::metamodel::EventDescriptor;
using oof::model::metamodel::Metamodel;
using oof::model::metamodel::PersistenceClass;
using oof::model::metamodel::PropertyDescriptor;
using oof::model::metamodel::ValueCodec;
using oof::source::GeneratedSchemas;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

struct XmlDocumentDeleter {
    void operator()(xmlDocPtr document) const noexcept {
        xmlFreeDoc(document);
    }
};

struct SchemaParserContextDeleter {
    void operator()(xmlSchemaParserCtxtPtr context) const noexcept {
        xmlSchemaFreeParserCtxt(context);
    }
};

struct SchemaDeleter {
    void operator()(xmlSchemaPtr schema) const noexcept {
        xmlSchemaFree(schema);
    }
};

struct SchemaValidationContextDeleter {
    void operator()(xmlSchemaValidCtxtPtr context) const noexcept {
        xmlSchemaFreeValidCtxt(context);
    }
};

using XmlDocument = std::unique_ptr<xmlDoc, XmlDocumentDeleter>;
using SchemaParserContext =
    std::unique_ptr<xmlSchemaParserCtxt, SchemaParserContextDeleter>;
using Schema = std::unique_ptr<xmlSchema, SchemaDeleter>;
using SchemaValidationContext =
    std::unique_ptr<xmlSchemaValidCtxt, SchemaValidationContextDeleter>;

void discard_xml_error(void*, const char*, ...) {}

XmlDocument parse_xml(std::string_view xml, std::string_view name) {
    xmlDocPtr document = xmlReadMemory(
        xml.data(),
        static_cast<int>(xml.size()),
        std::string(name).c_str(),
        nullptr,
        XML_PARSE_NONET | XML_PARSE_NOBLANKS);
    if (document == nullptr) {
        throw std::runtime_error("cannot parse " + std::string(name));
    }
    return XmlDocument(document);
}

Schema compile_schema(std::string_view xml, std::string_view name) {
    XmlDocument document = parse_xml(xml, name);
    SchemaParserContext context(xmlSchemaNewDocParserCtxt(document.get()));
    expect(context != nullptr, "cannot create XSD parser context");
    Schema schema(xmlSchemaParse(context.get()));
    expect(schema != nullptr, "generated XSD must compile");
    return schema;
}

int validate_document(xmlSchemaPtr schema, std::string_view xml) {
    XmlDocument document = parse_xml(xml, "instance.xml");
    SchemaValidationContext context(xmlSchemaNewValidCtxt(schema));
    expect(context != nullptr, "cannot create XSD validation context");
    xmlSchemaSetValidErrors(
        context.get(),
        discard_xml_error,
        discard_xml_error,
        nullptr);
    return xmlSchemaValidateDoc(context.get(), document.get());
}

bool is_element(xmlNodePtr node, std::string_view name) {
    return node != nullptr && node->type == XML_ELEMENT_NODE &&
           std::string_view(reinterpret_cast<const char*>(node->name)) == name;
}

std::string attribute(xmlNodePtr node, std::string_view name) {
    const std::string owned_name(name);
    xmlChar* value = xmlGetProp(node, BAD_CAST owned_name.c_str());
    if (value == nullptr) {
        return {};
    }
    std::string result(reinterpret_cast<const char*>(value));
    xmlFree(value);
    return result;
}

xmlNodePtr direct_child(xmlNodePtr parent, std::string_view name) {
    for (xmlNodePtr node = parent == nullptr ? nullptr : parent->children;
         node != nullptr;
         node = node->next) {
        if (is_element(node, name)) {
            return node;
        }
    }
    return nullptr;
}

std::vector<xmlNodePtr> direct_children(xmlNodePtr parent, std::string_view name) {
    std::vector<xmlNodePtr> result;
    for (xmlNodePtr node = parent == nullptr ? nullptr : parent->children;
         node != nullptr;
         node = node->next) {
        if (is_element(node, name)) {
            result.push_back(node);
        }
    }
    return result;
}

xmlNodePtr direct_child_with_attribute(
    xmlNodePtr parent,
    std::string_view element_name,
    std::string_view attribute_name,
    std::string_view expected_value
) {
    for (xmlNodePtr node : direct_children(parent, element_name)) {
        if (attribute(node, attribute_name) == expected_value) {
            return node;
        }
    }
    return nullptr;
}

xmlNodePtr schema_component(
    xmlNodePtr schema,
    std::string_view component,
    std::string_view name
) {
    return direct_child_with_attribute(schema, component, "name", name);
}

xmlNodePtr sequence_for_type(xmlNodePtr schema, std::string_view type_name) {
    xmlNodePtr type = schema_component(schema, "complexType", type_name);
    expect(type != nullptr, "expected named complex type");
    xmlNodePtr sequence = direct_child(type, "sequence");
    expect(sequence != nullptr, "expected complex type sequence");
    return sequence;
}

std::vector<xmlNodePtr> sequence_elements(
    xmlNodePtr schema,
    xmlNodePtr sequence,
    std::set<std::string> active_groups = {}
) {
    std::vector<xmlNodePtr> result;
    for (xmlNodePtr node = sequence == nullptr ? nullptr : sequence->children; node != nullptr; node = node->next) {
        if (is_element(node, "element")) {
            result.push_back(node);
        } else if (is_element(node, "group")) {
            const auto reference = attribute(node, "ref");
            expect(!reference.empty(), "sequence group must have a named reference");
            expect(active_groups.insert(reference).second, "sequence group references must be acyclic");
            expect((attribute(node, "minOccurs").empty() || attribute(node, "minOccurs") == "1") &&
                   (attribute(node, "maxOccurs").empty() || attribute(node, "maxOccurs") == "1"),
                "expanded sequence groups must occur exactly once");
            auto* group = schema_component(schema, "group", reference);
            expect(group != nullptr, "referenced sequence group must exist");
            auto* nested = direct_child(group, "sequence");
            expect(nested != nullptr, "referenced group must contain a sequence");
            const auto elements = sequence_elements(schema, nested, active_groups);
            result.insert(result.end(), elements.begin(), elements.end());
            active_groups.erase(reference);
        }
    }
    return result;
}

void expect_element_shape(
    xmlNodePtr element,
    std::string_view name,
    std::string_view type,
    std::string_view min_occurs,
    std::string_view max_occurs
) {
    expect(element != nullptr, "expected schema element");
    expect(attribute(element, "name") == name,
        "schema element name drift: expected " + std::string(name) + ", got " + attribute(element, "name"));
    expect(attribute(element, "type") == type, "schema element type drift");
    expect(attribute(element, "minOccurs") == min_occurs, "schema element minimum drift");
    expect(attribute(element, "maxOccurs") == max_occurs,
        "schema element maximum drift for " + std::string(name) + ": expected " +
            std::string(max_occurs) + ", got " + attribute(element, "maxOccurs"));
}

void expect_type_attribute(
    xmlNodePtr schema,
    std::string_view type_name,
    std::string_view attribute_name,
    std::string_view attribute_type,
    std::string_view use
) {
    xmlNodePtr type = schema_component(schema, "complexType", type_name);
    expect(type != nullptr, "expected attribute owner type");
    xmlNodePtr schema_attribute =
        direct_child_with_attribute(type, "attribute", "name", attribute_name);
    expect(schema_attribute != nullptr, "expected domain attribute");
    expect(attribute(schema_attribute, "type") == attribute_type, "domain attribute type drift");
    expect(attribute(schema_attribute, "use") == use, "domain attribute use drift");
}

std::vector<std::string> enumeration_values(
    xmlNodePtr schema,
    std::string_view type_name
) {
    xmlNodePtr type = schema_component(schema, "simpleType", type_name);
    expect(type != nullptr, "expected enumeration type");
    xmlNodePtr restriction = direct_child(type, "restriction");
    expect(restriction != nullptr, "expected enumeration restriction");
    std::vector<std::string> values;
    for (xmlNodePtr value : direct_children(restriction, "enumeration")) {
        values.push_back(attribute(value, "value"));
    }
    return values;
}

std::size_t count_named_descendants(
    xmlNodePtr parent,
    std::string_view element_name,
    std::string_view name
) {
    std::size_t count = 0;
    for (xmlNodePtr node = parent == nullptr ? nullptr : parent->children;
         node != nullptr;
         node = node->next) {
        if (is_element(node, element_name) && attribute(node, "name") == name) {
            ++count;
        }
        count += count_named_descendants(node, element_name, name);
    }
    return count;
}

std::string as_utf8(std::u8string_view value) {
    return {
        reinterpret_cast<const char*>(value.data()),
        value.size(),
    };
}

std::string lowercase(std::string_view value) {
    std::string result(value);
    std::ranges::transform(result, result.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return result;
}

std::filesystem::path find_repository_root() {
    const auto find_from = [](std::filesystem::path path) {
        if (!path.empty() && !std::filesystem::is_directory(path)) {
            path = path.parent_path();
        }
        while (!path.empty()) {
            if (std::filesystem::exists(path / "schemas" / "OrdinaryForm.xsd") &&
                std::filesystem::exists(
                    path / "sidecars" / "onec-form-native" / "tests" /
                    "schema_generator_test.cpp")) {
                return path;
            }
            const auto parent = path.parent_path();
            if (parent == path) {
                break;
            }
            path = parent;
        }
        return std::filesystem::path{};
    };

    if (auto root = find_from(std::filesystem::current_path()); !root.empty()) {
        return root;
    }
    const std::filesystem::path source_path = __FILE__;
    if (auto root = find_from(
            source_path.is_absolute()
                ? source_path
                : std::filesystem::current_path() / source_path);
        !root.empty()) {
        return root;
    }
    throw std::runtime_error("cannot locate repository root");
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot read tracked schema");
    }
    return {
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>(),
    };
}

template <typename Descriptor>
void expect_unique_descriptors(
    std::span<const Descriptor> descriptors,
    std::string_view message
) {
    std::set<std::string_view> xml_names;
    std::set<std::string_view> api_names;
    for (const auto& descriptor : descriptors) {
        expect(xml_names.insert(descriptor.xml_name).second, message);
        expect(api_names.insert(descriptor.api_name).second, message);
    }
}

void test_determinism(const Metamodel& metamodel, const GeneratedSchemas& schemas) {
    const GeneratedSchemas repeated = oof::source::generate_schemas(metamodel);
    expect(
        schemas.ordinary_form_xsd == repeated.ordinary_form_xsd,
        "ordinary-form schema generation must be deterministic");
    expect(
        schemas.ordinary_form_palette_xsd == repeated.ordinary_form_palette_xsd,
        "palette schema generation must be deterministic");
    expect(!schemas.ordinary_form_xsd.empty(), "ordinary-form schema must not be empty");
    expect(
        !schemas.ordinary_form_palette_xsd.empty(),
        "palette schema must not be empty");
}

void test_registry_is_duplicate_free(const Metamodel& metamodel) {
    const auto controls = metamodel.controls();
    expect(controls.size() == 26, "registry must contain exactly 26 controls");

    std::set<std::string_view> public_names;
    std::set<std::string_view> api_names;
    std::set<std::string_view> guids;
    std::set<std::u8string_view> russian_names;
    for (const auto& control : controls) {
        expect(
            public_names.insert(control.public_name).second,
            "control public names must be unique");
        expect(
            api_names.insert(control.api_name).second,
            "control API names must be unique");
        expect(guids.insert(control.guid).second, "control GUIDs must be unique");
        expect(
            russian_names.insert(control.russian_name).second,
            "control Russian names must be unique");
        expect_unique_descriptors(
            metamodel.properties_for(control.kind),
            "control properties must be duplicate-free");
        expect_unique_descriptors(
            metamodel.events_for(control.kind),
            "control events must be duplicate-free");
    }
    expect_unique_descriptors(
        metamodel.form_properties(),
        "form properties must be duplicate-free");
    expect_unique_descriptors(
        metamodel.form_events(),
        "form events must be duplicate-free");
    expect_unique_descriptors(
        metamodel.control_extension_properties(),
        "control extension properties must be duplicate-free");
    expect_unique_descriptors(
        metamodel.panel_placement_properties(),
        "panel placement properties must be duplicate-free");
}

void test_schema_version_and_controls(
    const Metamodel& metamodel,
    xmlNodePtr schema
) {
    expect(
        enumeration_values(schema, "TypeDomainTermType") ==
            std::vector<std::string>({
                "unknown", "object", "list", "boolean", "binary", "date", "numeric",
                "reference", "string", "type", "valueList", "valueTable", "valueTree"}),
        "type-domain term vocabulary drift");

    xmlNodePtr form_element = schema_component(schema, "element", "Form");
    expect(form_element != nullptr, "Form must be the schema root element");
    expect(attribute(form_element, "type") == "FormType", "Form must use FormType");

    xmlNodePtr form_type = schema_component(schema, "complexType", "FormType");
    expect(form_type != nullptr, "FormType must exist");
    xmlNodePtr version =
        direct_child_with_attribute(form_type, "attribute", "name", "ordinaryFormVersion");
    expect(version != nullptr, "ordinaryFormVersion must exist");
    expect(attribute(version, "use") == "required", "2.1 must be required");
    expect(attribute(version, "fixed") == "2.1", "2.1 must be fixed");
    expect_type_attribute(schema, "FormType", "id", "ObjectIdType", "required");
    expect_type_attribute(schema, "FormType", "name", "xs:string", "required");
    expect(
        count_named_descendants(schema, "element", "Module") == 0,
        "external module text must not be embedded in Form XML");
    expect(
        count_named_descendants(schema, "complexType", "ModuleType") == 0,
        "external module type must not be embedded in Form XML");

    std::size_t control_types = 0;
    std::size_t control_elements = 0;
    for (const auto& control : metamodel.controls()) {
        const std::string type_name = std::string(control.public_name) + "Type";
        if (schema_component(schema, "complexType", type_name) != nullptr) {
            ++control_types;
        }
        xmlNodePtr element = schema_component(schema, "element", control.public_name);
        if (element != nullptr) {
            ++control_elements;
            expect(attribute(element, "type") == type_name, "control element type mismatch");
        }
        expect_type_attribute(schema, type_name, "id", "ObjectIdType", "required");
        expect_type_attribute(schema, type_name, "name", "xs:string", "required");
    }
    expect(control_types == 26, "schema must define 26 named control complex types");
    expect(control_elements == 26, "schema must define 26 named control elements");
    expect(
        schema_component(schema, "complexType", "ControlType") == nullptr,
        "generic ControlType is forbidden");
}

void test_localized_text_schema(xmlNodePtr schema, xmlSchemaPtr compiled_schema) {
    xmlNodePtr localized = schema_component(schema, "complexType", "LocalizedTextValueType");
    expect(localized && attribute(localized, "mixed") == "true",
        "localized text schema must support the existing plain-text form");
    xmlNodePtr sequence = direct_child(localized, "sequence");
    xmlNodePtr item = direct_child_with_attribute(sequence, "element", "name", "Item");
    expect(item && attribute(item, "type") == "LocalizedStringItemType" &&
               attribute(item, "maxOccurs") == "65536",
        "localized text schema must reuse named language items");
    bool property_found = false;
    for (xmlNodePtr element : direct_children(sequence_for_type(schema, "PictureDecorationType"), "element"))
        if (attribute(element, "name") == "NonselectedPictureText")
            property_found = attribute(element, "type") == "LocalizedTextValueType";
    expect(property_found, "picture text must use the localized text schema");
    const auto document = [](std::string_view content) {
        return std::string(R"XML(<Form id="1" name="Text" ordinaryFormVersion="2.1"><ChildItems><PictureDecoration id="2" name="Picture"><Position/><NonselectedPictureText>)XML") +
            std::string(content) + R"XML(</NonselectedPictureText></PictureDecoration></ChildItems></Form>)XML";
    };
    expect(validate_document(compiled_schema, document("simple text")) == 0 &&
               validate_document(compiled_schema, document(R"XML(<Item language="ru">Текст</Item><Item language="en">Text</Item>)XML")) == 0,
        "plain and named multilingual values must both satisfy the public schema");
    expect(validate_document(compiled_schema, document(R"XML(<Item language="bad__tag">Text</Item>)XML")) != 0,
        "localized text schema must reject malformed language tags");
    expect(validate_document(compiled_schema, document("<DefaultText>Neutral</DefaultText><Item language=\"en\">English</Item>")) == 0 &&
        validate_document(compiled_schema, document("<DefaultText>A</DefaultText><DefaultText>B</DefaultText>")) != 0,
        "neutral default text must be a single named value alongside translations");
}

void test_fixed_control_enumeration_schemas(xmlNodePtr schema, xmlSchemaPtr compiled_schema) {
    const auto element_type = [&](std::string_view owner, std::string_view element_name) {
        for (xmlNodePtr element : sequence_elements(schema, sequence_for_type(schema, owner))) {
            if (attribute(element, "name") == element_name) return attribute(element, "type");
        }
        return std::string{};
    };
    expect(element_type("CommandBarType", "ButtonsAlignment") == "CommandBarButtonsAlignmentValueType" &&
               element_type("CommandBarType", "Orientation") == "CommandBarOrientationValueType",
        "CommandBar enum properties must use their property-scoped schema types");
    expect(element_type("CommandBarButtonType", "ClientInterfaceVariant") == "ClientInterfaceVariantType",
        "menu client interface variant must use its closed named enum schema type");
    xmlNodePtr client_variant = schema_component(schema, "simpleType", "ClientInterfaceVariantType");
    xmlNodePtr variant_restriction = direct_child(client_variant, "restriction");
    std::vector<std::string> variant_members;
    for (xmlNodePtr item : direct_children(variant_restriction, "enumeration"))
        variant_members.push_back(attribute(item, "value"));
    expect(variant_members == std::vector<std::string>{"Version8_0", "Version8_2", "Version8_2_OrdinaryApp"},
        "client interface variant schema must expose exactly the three supported names");
    expect(element_type("CommandBarButtonType", "CommandControlKind") == "CommandControlKindType",
        "вид элемента команды должен иметь отдельный именованный контракт");
    expect(element_type("CommandBarButtonType", "ClientInterfaceTheme") == "ClientInterfaceThemeType",
        "тема должна иметь собственный тип, независимый от варианта интерфейса");
    std::vector<std::string> theme_members;
    for (xmlNodePtr item : direct_children(direct_child(schema_component(schema, "simpleType", "ClientInterfaceThemeType"), "restriction"), "enumeration"))
        theme_members.push_back(attribute(item, "value"));
    expect(theme_members == std::vector<std::string>{"Light", "Dark"},
        "темы должны соответствовать платформенному XDTO");
    expect(element_type("SplitterType", "Orientation") == "EnumerationValueType",
        "other controls must keep the shared generic Orientation value type");

    const auto verify_type = [&](std::string_view type_name, std::string_view fixed_type,
                                 std::vector<std::string> expected_members) {
        xmlNodePtr complex_type = schema_component(schema, "complexType", type_name);
        expect(complex_type != nullptr, "fixed enumeration schema type must exist");
        xmlNodePtr type_attribute = direct_child_with_attribute(complex_type, "attribute", "name", "type");
        expect(type_attribute && attribute(type_attribute, "fixed") == fixed_type &&
                   attribute(type_attribute, "use") == "required",
            "enumeration type attribute must be fixed and required");
        xmlNodePtr member_attribute = direct_child_with_attribute(complex_type, "attribute", "name", "member");
        xmlNodePtr simple_type = direct_child(member_attribute, "simpleType");
        xmlNodePtr restriction = direct_child(simple_type, "restriction");
        expect(member_attribute && attribute(member_attribute, "use") == "required" && restriction &&
                   attribute(restriction, "base") == "xs:string",
            "CommandBar enumeration member must be a required restricted string");
        std::vector<std::string> members;
        for (xmlNodePtr item : direct_children(restriction, "enumeration"))
            members.push_back(attribute(item, "value"));
        expect(members == expected_members, "CommandBar enumeration member domain drift");
    };
    verify_type("CommandBarButtonsAlignmentValueType", "CommandBarButtonAlignment", {"Left", "Center", "Right"});
    verify_type("CommandBarOrientationValueType", "Orientation", {"Auto", "Horizontal", "Vertical"});
    verify_type("CalendarDateSelectionModeValueType", "DateSelectionMode", {"Single", "Multiple", "Interval"});
    verify_type("IndicatorHorizontalAlignValueType", "HorizontalAlign", {"Left", "Center", "Right"});
    verify_type("ControlVerticalAlignValueType", "VerticalAlign", {"Top", "Center", "Bottom"});
    verify_type("IndicatorTitleLocationValueType", "TitleLocation", {"TitleLeft", "TitleRight"});
    for (const auto owner : {"CheckBoxType", "RadioButtonType"})
        expect(element_type(owner, "HorizontalAlign") == "IndicatorHorizontalAlignValueType" &&
                   element_type(owner, "VerticalAlign") == "ControlVerticalAlignValueType" &&
                   element_type(owner, "TitleLocation") == "IndicatorTitleLocationValueType",
            "indicator alignments must use their observed finite domains");
    for (const auto owner : {"CheckBox", "RadioButton"}) {
        for (const auto member : {"Auto", "Justify"}) {
            const auto xml = std::string("<Form id=\"1\" name=\"InvalidAlignment\" ordinaryFormVersion=\"2.1\"><ChildItems><") +
                owner + " id=\"2\" name=\"Control\"><Position/><HorizontalAlign type=\"HorizontalAlign\" member=\"" + member +
                "\"/></" + owner + "></ChildItems></Form>";
            expect(validate_document(compiled_schema, xml) != 0,
                "indicator schema must reject Auto and Justify despite their shared enum membership");
        }
    }
    verify_type("PictureSizeValueType", "PictureSize", {"RealSize", "Stretch", "Proportionally", "Tile", "AutoSize", "ByFontSize"});
    expect(element_type("PictureDecorationType", "PictureSize") == "PictureSizeValueType",
        "picture sizing must use the observed finite enum domain");
    verify_type("ProgressBarSmoothingModeValueType", "ProgressBarSmoothingMode", {"Smooth", "Broken", "BrokenTilt"});
    verify_type("TrackBarMarkingAppearanceValueType", "TrackBarMarkingAppearance", {"DontShow", "TopLeft", "BottomRight", "BothSides"});
    expect(element_type("ProgressBarType", "ShowStyle") == "ProgressBarSmoothingModeValueType" &&
               element_type("TrackBarType", "MarkingAppearance") == "TrackBarMarkingAppearanceValueType" &&
               element_type("ProgressBarType", "Orientation") == "CommandBarOrientationValueType" &&
               element_type("TrackBarType", "Orientation") == "CommandBarOrientationValueType",
        "new scalar enumerations must use closed schema types and reuse the existing orientation domain");
    expect(element_type("CalendarFieldType", "SelectionMode") == "CalendarDateSelectionModeValueType",
        "Calendar selection mode must use its closed property-scoped enum type");
    const auto calendar_mode = [](std::string_view type, std::string_view member) {
        return std::string(R"XML(<Form id="1" name="Mode" ordinaryFormVersion="2.1"><ChildItems><CalendarField id="2" name="C"><Position/><SelectionMode type=")XML") +
            std::string(type) + R"XML(" member=")XML" + std::string(member) + R"XML("/></CalendarField></ChildItems></Form>)XML";
    };
    for (const auto member : {"Single", "Multiple", "Interval"})
        expect(validate_document(compiled_schema, calendar_mode("DateSelectionMode", member)) == 0,
            "each observed Calendar selection-mode member must validate");
    expect(validate_document(compiled_schema, calendar_mode("SelectionMode", "Single")) != 0 &&
               validate_document(compiled_schema, calendar_mode("DateSelectionMode", "Unknown")) != 0,
        "Calendar selection mode must reject incorrect type names and members in XSD");
    expect(validate_document(compiled_schema,
        R"XML(<Form id="1" name="Runtime" ordinaryFormVersion="2.1"><ChildItems><CalendarField id="2" name="C"><Position/><SelectedDates/></CalendarField></ChildItems></Form>)XML") != 0,
        "runtime-only selected dates must not enter persisted public XML");

    constexpr std::string_view chart_without_refresh = R"XML(<Form id="1" name="Runtime" ordinaryFormVersion="2.1"><ChildItems><Chart id="2" name="C"><Position/><Series/><Points/><Values/></Chart></ChildItems></Form>)XML";
    constexpr std::string_view chart_with_refresh = R"XML(<Form id="1" name="Runtime" ordinaryFormVersion="2.1"><ChildItems><Chart id="2" name="C"><Position/><RefreshEnabled>false</RefreshEnabled><Series/><Points/><Values/></Chart></ChildItems></Form>)XML";
    expect(validate_document(compiled_schema, chart_without_refresh) == 0 && validate_document(compiled_schema, chart_with_refresh) != 0,
        "Chart XSD must accept the ordinary fixture and reject runtime refresh state");
    const auto chart_active_point = [](std::string_view active) {
        return std::string(R"XML(<Form id="1" name="ActivePoint" ordinaryFormVersion="2.1"><ChildItems><Chart id="2" name="C"><Position/>)XML") +
            std::string(active) + R"XML(<Series/><Points><ChartPoint id="10"><Text>Point</Text><Color kind="automatic"/></ChartPoint></Points><Values/></Chart></ChildItems></Form>)XML";
    };
    expect(element_type("ChartType", "ActivePoint") == "NullableObjectIdValueType" &&
        validate_document(compiled_schema, chart_active_point("<ActivePoint/>")) == 0 &&
        validate_document(compiled_schema, chart_active_point("<ActivePoint>10</ActivePoint>")) == 0 &&
        validate_document(compiled_schema, chart_active_point("<ActivePoint>0</ActivePoint>")) != 0,
        "Chart ActivePoint schema must allow empty Undefined or positive IDs and reject the zero sentinel");

    const auto chart_area = [](std::string_view placement, std::string_view left) {
        return std::string(R"XML(<Form id="1" name="Area" ordinaryFormVersion="2.1"><ChildItems><Chart id="2" name="C"><Position/><LegendArea><Placement>)XML") +
            std::string(placement) + R"XML(</Placement><Left>)XML" + std::string(left) +
            R"XML(</Left><Top>0</Top><Right>1</Right><Bottom>1</Bottom></LegendArea><Series/><Points/><Values/></Chart></ChildItems></Form>)XML";
    };
    expect(validate_document(compiled_schema, chart_area("UseCoordinates", "0.11")) == 0 &&
        validate_document(compiled_schema, chart_area("UseCoordinates", "1.01")) != 0 &&
        validate_document(compiled_schema, chart_area("Unknown", "0.11")) != 0,
        "Chart area XSD must accept platform names and reject invalid bounds or placement");

    const auto plot_align = [](std::string_view member) {
        return std::string(R"XML(<Form id="1" name="Area" ordinaryFormVersion="2.1"><ChildItems><Chart id="2" name="C"><Position/><PlotArea><Placement>Auto</Placement><Left>0</Left><Top>0</Top><Right>1</Right><Bottom>1</Bottom><AlignDataTable type="HorizontalAlign" member=")XML") +
            std::string(member) + R"XML("/></PlotArea><Series/><Points/><Values/></Chart></ChildItems></Form>)XML";
    };
    expect(validate_document(compiled_schema, plot_align("Right")) == 0 &&
        validate_document(compiled_schema, plot_align("Auto")) != 0 &&
        validate_document(compiled_schema, plot_align("Justify")) != 0,
        "PlotArea XSD must reject unsupported alignment members");

    const auto instance = [](std::string_view alignment_type, std::string_view alignment_member,
                             std::string_view orientation_type, std::string_view orientation_member) {
        return "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\"><ChildItems>"
            "<CommandBar id=\"2\" name=\"Tools\"><Position/><ButtonsAlignment type=\"" +
            std::string(alignment_type) + "\" member=\"" + std::string(alignment_member) +
            "\"/><Orientation type=\"" + std::string(orientation_type) + "\" member=\"" +
            std::string(orientation_member) + "\"/></CommandBar></ChildItems></Form>";
    };
    expect(validate_document(compiled_schema, instance("CommandBarButtonAlignment", "Center", "Orientation", "Horizontal")) == 0,
        "valid CommandBar enum values must validate against generated XSD");
    expect(validate_document(compiled_schema, instance("Orientation", "Center", "Orientation", "Horizontal")) != 0,
        "CommandBar ButtonsAlignment must reject a different fixed type in XSD");
    expect(validate_document(compiled_schema, instance("CommandBarButtonAlignment", "Stretch", "Orientation", "Horizontal")) != 0,
        "CommandBar ButtonsAlignment must reject an unknown member in XSD");
    expect(validate_document(compiled_schema, instance("CommandBarButtonAlignment", "Center", "HorizontalAlign", "Horizontal")) != 0,
        "CommandBar Orientation must reject a different fixed type in XSD");
    expect(validate_document(compiled_schema, instance("CommandBarButtonAlignment", "Center", "Orientation", "Diagonal")) != 0,
        "CommandBar Orientation must reject an unknown member in XSD");
    const std::string variant_form = "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\"><ChildItems><Button id=\"3\" name=\"Menu\"><Position/><Buttons><CommandBarButton name=\"Run\" type=\"Action\"><Representation>Auto</Representation><ClientInterfaceVariant>";
    const std::string variant_suffix = "</ClientInterfaceVariant><Action handler=\"Run\" name=\"\"><Text/><ToolTip/><Description/></Action></CommandBarButton></Buttons></Button></ChildItems></Form>";
    expect(validate_document(compiled_schema, variant_form + "Version8_2_OrdinaryApp" + variant_suffix) == 0,
        "named client interface variant must validate in its generated sequence position");
    expect(validate_document(compiled_schema, variant_form + "Version8_2" + variant_suffix) == 0,
        "Version8_2 client interface variant must validate in its generated sequence position");
    expect(validate_document(compiled_schema, variant_form + "Unsupported" + variant_suffix) != 0,
        "generated XSD must reject unsupported client interface variant names");
    for (const auto& theme : {"Light", "Dark", "Auto", "1"}) {
        auto themed_suffix = variant_suffix;
        themed_suffix.insert(std::string("</ClientInterfaceVariant>").size(),
            std::string("<ClientInterfaceTheme>") + theme + "</ClientInterfaceTheme>");
        expect((validate_document(compiled_schema, variant_form + "Version8_2_OrdinaryApp" + themed_suffix) == 0) ==
                   (std::string_view(theme) == "Light" || std::string_view(theme) == "Dark"),
            "схема должна принимать только именованные темы");
    }
}

void expect_property_element(
    const PropertyDescriptor& descriptor,
    xmlNodePtr element
) {
    expect(attribute(element, "name") == descriptor.xml_name,
        "property order drift: expected " + std::string(descriptor.xml_name) + " got " + attribute(element, "name"));
    expect(attribute(element, "minOccurs") == "0", "property must be optional");
    expect(attribute(element, "maxOccurs") == "1", "property must occur at most once");

    const std::string type = attribute(element, "type");
    expect(!type.empty(), "property must have an explicit XSD type");
    expect(type != "xs:anyType", "property must not use xs:anyType");
    if (descriptor.value_codec == ValueCodec::unclassified ||
        (descriptor.value_codec == ValueCodec::form_reference &&
         descriptor.persistence == oof::model::metamodel::PersistenceClass::runtime_only)) {
        expect(
            type == "UnclassifiedValueType",
            "unclassified property must use the rejecting type");
    } else {
        if (descriptor.control_kind == oof::model::ControlKind::calendar_field &&
            (descriptor.api_name == "BeginOfDisplayPeriod" || descriptor.api_name == "EndOfDisplayPeriod")) {
            expect(
                type == "CalendarBeginDateValueType",
                "calendar begin date must use its bounded date type");
        }
        if (descriptor.value_codec == ValueCodec::command_bar_buttons)
            expect(type == "CommandBarButtonsType", "menu collection must use its descriptor-backed schema type");
        expect(
            type != "UnclassifiedValueType",
            "classified property must use its codec type");
        expect(
            descriptor.value_codec == ValueCodec::string || type != "xs:string",
            "only the exact string codec may use xs:string");
    }
}

std::string calendar_instance(
    std::string_view property_name = {},
    std::string_view value = {}
) {
    std::string xml =
        "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\"><ChildItems>"
        "<CalendarField id=\"2\" name=\"Calendar\"><Position/>";
    if (!property_name.empty()) {
        xml += "<";
        xml += property_name;
        xml += ">";
        xml += value;
        xml += "</";
        xml += property_name;
        xml += ">";
    }
    xml += "</CalendarField></ChildItems></Form>";
    return xml;
}

void test_date_values(xmlSchemaPtr schema) {
    const auto valid = [&](std::string_view property, std::string_view value) {
        return validate_document(schema, calendar_instance(property, value)) == 0;
    };
    const auto invalid = [&](std::string_view property, std::string_view value) {
        return validate_document(schema, calendar_instance(property, value)) != 0;
    };

    expect(
        validate_document(schema, calendar_instance()) == 0,
        "omitted calendar date properties must retain their schema defaults");
    expect(valid("EndOfDisplayPeriod", "2031-11-07T23:45:10"),
           "canonical local date-time must validate");
    expect(valid("EndOfDisplayPeriod", "2024-02-29T00:00:00"),
           "Gregorian leap-day midnight must validate");
    expect(invalid("EndOfDisplayPeriod", "0001-01-01T00:00:00"),
           "calendar end date must reject the Undefined sentinel as an explicit date");
    expect(invalid("CurrentDate", "2024-02-29T00:00:00"),
           "runtime-only CurrentDate must not appear in public XML");
    expect(valid("BeginOfDisplayPeriod", "undefined"),
           "undefined must remain valid for the calendar begin date");
    expect(valid("BeginOfDisplayPeriod", "2031-11-07T23:45:10"),
           "calendar begin date must preserve the canonical timed-date contract");
    expect(valid("BeginOfDisplayPeriod", "2024-02-29T00:00:00"),
           "calendar begin date must accept Gregorian leap-day midnight");
    expect(valid("BeginOfDisplayPeriod", "4000-01-01T00:00:00"),
           "query literal limits must not restrict the observed calendar date contract");
    expect(valid("BeginOfDisplayPeriod", "0001-01-01T00:00:01"),
           "calendar begin date must accept values after its lower bound");
    expect(invalid("EndOfDisplayPeriod", "2023-02-29T00:00:00"),
           "invalid Gregorian leap day must be rejected");

    constexpr std::array invalid_lexemes{
        "2031-11-07T23:45:10Z",
        "2031-11-07T23:45:10+01:00",
        "2031-11-07T23:45:10-01:00",
        "2031-11-07T23:45:10.1",
        "2031-11-07T23:45:10.0000",
        "0000-01-01T00:00:00",
        "10000-01-01T00:00:00",
        "-0001-01-01T00:00:00",
        "2024-01-01T24:00:00",
        "2024-01-01T00:60:00",
        "2024-01-01T00:00:60",
        "prefix2031-11-07T23:45:10",
        "2031-11-07T23:45:10suffix",
    };
    for (const std::string_view value : invalid_lexemes) {
        for (const std::string_view property : {"EndOfDisplayPeriod", "BeginOfDisplayPeriod"}) {
            expect(invalid(property, value),
                   "noncanonical local date-time lexeme must be rejected: " +
                       std::string(property) + ": " + std::string(value));
        }
    }
    expect(invalid("BeginOfDisplayPeriod", "0001-01-01T00:00:00"),
           "calendar begin date lower bound must be exclusive");
}

std::size_t expect_property_sequence(
    std::span<const PropertyDescriptor> properties,
    const std::vector<xmlNodePtr>& elements,
    std::size_t offset = 0,
    bool omit_runtime_only = false
) {
    std::size_t cursor = offset;
    for (const auto& property : properties) {
        if (property.value_codec == ValueCodec::form_controls || property.value_codec == ValueCodec::panel_pages) continue;
        if (omit_runtime_only && property.persistence == PersistenceClass::runtime_only) continue;
        expect(cursor < elements.size(), "property sequence is incomplete");
        expect_property_element(property, elements[cursor++]);
    }
    return cursor;
}

void test_document_package_types(
    const Metamodel& metamodel,
    xmlNodePtr schema
) {
    const auto form_sequence = sequence_for_type(schema, "FormType");
    std::vector<xmlNodePtr> form_elements;
    for (xmlNodePtr node = form_sequence->children; node != nullptr; node = node->next)
        if (is_element(node, "element") || is_element(node, "choice")) form_elements.push_back(node);
    std::size_t cursor = expect_property_sequence(
        metamodel.form_properties(),
        form_elements, 0, true);
    expect_element_shape(form_elements[cursor++], "MainAttribute", "", "0", "1");
    expect(is_element(form_elements[cursor], "choice") && attribute(form_elements[cursor], "minOccurs") == "0" &&
               attribute(form_elements[cursor], "maxOccurs") == "1",
        "Form extensions must be a mutually exclusive optional choice");
    const auto extension_elements = direct_children(form_elements[cursor++], "element");
    constexpr std::array expected_form_extensions{
        "DataProcessorFormExtension",
        "CatalogItemFormExtension",
        "CatalogListFormExtension",
        "ReportFormExtension",
        "DocumentListFormExtension",
        "InformationRegisterRecordListFormExtension",
        "DocumentFormExtension",
        "AccumulationRegisterRecordListFormExtension",
        "CharacteristicTypeListFormExtension",
        "EnumerationListFormExtension",
        "ExchangePlanNodeFormExtension",
        "ExchangePlanListFormExtension",
        "BusinessProcessFormExtension",
        "BusinessProcessListFormExtension",
        "TaskFormExtension",
        "TaskListFormExtension",
        "InformationRegisterRecordFormExtension",
        "InformationRegisterRecordSetFormExtension",
        "CharacteristicTypeItemFormExtension",
        "FilterCriterionListFormExtension",
        "CalculationTypeListFormExtension",
        "CalculationRegisterRecordListFormExtension",
        "ChartOfAccountsListFormExtension",
        "AccountingRegisterRecordListFormExtension",
        "CalculationTypeItemFormExtension",
        "ChartOfAccountsItemFormExtension",
        "ConstantsFormExtension",
    };
    expect(extension_elements.size() == expected_form_extensions.size(),
        "Form extension choice must expose every registered named extension concept");
    for (std::size_t index = 0; index < expected_form_extensions.size(); ++index)
        expect(attribute(extension_elements[index], "name") == expected_form_extensions[index],
            "Form extension choice must follow descriptor registration order");
    expect(direct_children(extension_elements[0], "complexType").size() == 1 &&
               direct_children(extension_elements[1], "complexType").size() == 1,
        "Form extension concepts must use named types without raw settings");
    const auto catalog_properties = direct_children(
        direct_child(direct_children(extension_elements[1], "complexType")[0], "sequence"), "element");
    expect(catalog_properties.size() == 2 && attribute(catalog_properties[0], "name") == "Autonumeration" &&
               attribute(catalog_properties[0], "type") == "AutonumerationInFormValueType" &&
               attribute(catalog_properties[1], "name") == "UseForFoldersAndItems" &&
               attribute(catalog_properties[1], "type") == "FoldersAndItemsUseValueType",
        "CatalogItemFormExtension XSD must expose its descriptor-backed enum properties");
    const auto document_properties = direct_children(
        direct_child(direct_children(extension_elements[6], "complexType")[0], "sequence"), "element");
    constexpr std::array expected_document_properties{
        std::pair{"RepostOnWrite", "xs:boolean"},
        std::pair{"UsePostingMode", "PostingModeUseValueType"},
        std::pair{"AutoTime", "AutoTimeModeValueType"},
        std::pair{"Autonumeration", "AutonumerationInFormValueType"},
    };
    expect(document_properties.size() == expected_document_properties.size(),
        "DocumentFormExtension XSD must expose exactly its four named properties");
    for (std::size_t index = 0; index < expected_document_properties.size(); ++index)
        expect(attribute(document_properties[index], "name") == expected_document_properties[index].first &&
                   attribute(document_properties[index], "type") == expected_document_properties[index].second,
            "DocumentFormExtension XSD must preserve descriptor property names, types, and order");
    const auto input_choices = direct_children(sequence_for_type(schema, "InputFieldType"), "choice");
    const auto standalone_count = std::ranges::count_if(oof::model::metamodel::input_field_extensions,
        [](const auto& extension) { return !extension.column_only; });
    expect(input_choices.size() == 1 && attribute(input_choices[0], "maxOccurs") == "unbounded" &&
               direct_children(input_choices[0], "element").size() ==
                   static_cast<std::size_t>(standalone_count + 1),
        "standalone InputField must expose its registered controllers and the scalar position");
    const auto catalog_input_properties = direct_children(
        sequence_for_type(schema, "CatalogInputFieldExtensionType"), "element");
    const auto characteristic_input_properties = direct_children(
        sequence_for_type(schema, "ChartOfCharacteristicTypesInputFieldExtensionType"), "element");
    expect(catalog_input_properties.size() == 4 && characteristic_input_properties.size() == 3,
        "both controllers must expose their settings and Catalog must also expose its owner link");
    expect_element_shape(catalog_input_properties[0], "QuickChoice", "xs:boolean", "0", "1");
    expect_element_shape(catalog_input_properties[1], "ChoiceFoldersAndItems", "FoldersAndItemsUseValueType", "0", "1");
    expect_element_shape(catalog_input_properties[2], "ChoiceForm", "UuidValueType", "0", "1");
    expect_element_shape(characteristic_input_properties[2], "ChoiceForm", "UuidValueType", "0", "1");
    expect_element_shape(catalog_input_properties[3], "ChoiceByOwner", "DataPathType", "0", "1");
    const auto document_input_properties = direct_children(
        sequence_for_type(schema, "DocumentInputFieldExtensionType"), "element");
    expect(document_input_properties.size() == 1, "the document controller exposes its choice form");
    expect_element_shape(document_input_properties.front(), "ChoiceForm", "UuidValueType", "0", "1");
    const auto input_extensions = direct_children(input_choices.front(), "element");
    expect(attribute(input_extensions.back(), "name") == "ScalarInputFieldController",
        "standalone InputField must expose a named scalar controller");
    expect(attribute(input_extensions.front(), "type") == "CatalogInputFieldExtensionType",
        "Standalone InputField must reuse the nested catalog extension type");
    constexpr std::array form_surface_names{
        "Events",
        "Attributes",
        "Commands",
        "PictureAssets",
        "ChildItems",
    };
    constexpr std::array form_surface_types{
        "FormEventsType",
        "AttributesType",
        "CommandsType",
        "PictureAssetsType",
        "PanelChildItemsType",
    };
    for (std::size_t index = 0; index < form_surface_names.size(); ++index) {
        expect_element_shape(
            form_elements[cursor++],
            form_surface_names[index],
            form_surface_types[index],
            "0",
            "1");
    }
    expect(cursor == form_elements.size(), "FormType package sequence drift");

    xmlNodePtr object_id = schema_component(schema, "simpleType", "ObjectIdType");
    xmlNodePtr id_restriction = direct_child(object_id, "restriction");
    expect(attribute(id_restriction, "base") == "xs:unsignedLong", "ObjectId base drift");
    xmlNodePtr minimum = direct_child(id_restriction, "minInclusive");
    expect(attribute(minimum, "value") == "1", "ObjectId must reject zero");

    const auto attribute_elements =
        direct_children(sequence_for_type(schema, "AttributeType"), "element");
    expect(attribute_elements.size() == 4, "AttributeType surface drift");
    expect_element_shape(
        attribute_elements[0], "TypeDomain", "TypeDomainValueType", "1", "1");
    expect_element_shape(attribute_elements[1], "Main", "xs:boolean", "0", "1");
    expect_element_shape(attribute_elements[2], "StoredData", "xs:boolean", "0", "1");
    expect_element_shape(attribute_elements[3], "KeepOnUnbind", "xs:boolean", "0", "1");
    expect_type_attribute(schema, "AttributeType", "id", "AttributeIdType", "required");
    expect_type_attribute(schema, "AttributeType", "name", "xs:string", "required");
    const auto attributes =
        direct_children(sequence_for_type(schema, "AttributesType"), "element");
    expect(attributes.size() == 1, "Attributes collection drift");
    expect_element_shape(attributes[0], "Attribute", "AttributeType", "0", "unbounded");

    const auto command_elements =
        direct_children(sequence_for_type(schema, "CommandType"), "element");
    expect(command_elements.size() == 3, "CommandType surface drift");
    expect_element_shape(
        command_elements[0], "Title", "LocalizedStringValueType", "0", "1");
    expect_element_shape(command_elements[1], "ChangesData", "xs:boolean", "0", "1");
    expect_element_shape(
        command_elements[2], "Picture", "PictureReferenceValueType", "0", "1");
    expect_type_attribute(schema, "CommandType", "id", "ObjectIdType", "required");
    expect_type_attribute(schema, "CommandType", "name", "xs:string", "required");
    expect_type_attribute(schema, "CommandType", "handler", "xs:string", "required");
    const auto commands =
        direct_children(sequence_for_type(schema, "CommandsType"), "element");
    expect(commands.size() == 1, "Commands collection drift");
    expect_element_shape(commands[0], "Command", "CommandType", "0", "unbounded");

    expect_type_attribute(schema, "PictureAssetType", "id", "ObjectIdType", "required");
    expect_type_attribute(
        schema,
        "PictureAssetType",
        "relativePath",
        "xs:string",
        "required");
    expect_type_attribute(
        schema,
        "PictureAssetType",
        "format",
        "PictureFormatType",
        "required");
    expect(
        enumeration_values(schema, "PictureFormatType") ==
            std::vector<std::string>({"gif", "png", "jpeg", "bmp", "ico", "tiff"}),
        "picture format domain drift");
    const auto assets =
        direct_children(sequence_for_type(schema, "PictureAssetsType"), "element");
    expect(assets.size() == 1, "PictureAssets collection drift");
    expect_element_shape(
        assets[0], "PictureAsset", "PictureAssetType", "0", "unbounded");

    const auto page_elements =
        direct_children(sequence_for_type(schema, "PageType"), "element");
    expect(page_elements.size() == 10, "PageType surface drift");
    expect_element_shape(
        page_elements[0], "Title", "LocalizedStringValueType", "0", "1");
    expect_element_shape(
        page_elements[1], "TitlePicture", "PictureReferenceValueType", "0", "1");
    expect_element_shape(
        page_elements[2], "ClientInterfaceVariant", "ClientInterfaceVariantType", "0", "1");
    expect_element_shape(
        page_elements[3], "Visible", "xs:boolean", "0", "1");
    expect_element_shape(
        page_elements[4], "Enabled", "xs:boolean", "0", "1");
    expect_element_shape(
        page_elements[5], "IsOpen", "xs:boolean", "0", "1");
    expect_element_shape(
        page_elements[6], "Position", "PositionType", "0", "1");
    expect_element_shape(
        page_elements[7], "DefaultControl", "OwnerDefaultControlType", "0", "1");
    expect_element_shape(
        page_elements[8], "LevelLines", "LevelLinesType", "0", "1");
    expect_element_shape(
        page_elements[9], "ChildItems", "ControlChildItemsType", "0", "1");
    expect_type_attribute(schema, "PageType", "name", "xs:string", "required");
}

void test_data_path_position_and_bindings(
    const Metamodel& metamodel,
    xmlNodePtr schema
) {
    const auto data_path = schema_component(schema, "complexType", "DataPathType");
    const auto target = direct_child(data_path, "group");
    expect(target && attribute(target, "ref") == "DataPathTargetGroup" && attribute(target, "minOccurs") == "0",
        "DataPath must allow a whole row or one named path alternative");
    const auto alternatives = direct_child(schema_component(schema, "group", "DataPathTargetGroup"), "choice");
    const auto members = direct_children(alternatives, "element");
    expect(members.size() == 2, "DataPath must allow members and column data references");
    expect_element_shape(members[0], "Member", "DataPathMemberType", "", "128");
    expect(attribute(members[1], "name") == "Column", "DataPath must expose a named collection column");
    expect(enumeration_values(schema, "TableColumnDataRoleType") ==
        std::vector<std::string>{"DataPath", "CheckData", "PictureData"}, "Column data roles must match the metamodel");
    const auto member_fields = direct_children(sequence_for_type(schema, "DataPathMemberType"), "element");
    expect(member_fields.size() == 1, "DataPath member must contain only its named type descriptor");
    expect_element_shape(member_fields[0], "TypeDomain", "TypeDomainValueType", "0", "1");
    expect_type_attribute(schema, "DataPathMemberType", "name", "NonEmptyTokenType", "optional");
    expect_type_attribute(schema, "DataPathMemberType", "uuid", "UuidValueType", "optional");
    expect_type_attribute(schema, "DataPathMemberType", "side", "AccountingFieldSideType", "optional");
    expect_type_attribute(schema, "DataPathMemberType", "dimensionNumber", "xs:unsignedInt", "optional");
    expect_type_attribute(schema, "TableColumnMetadataFieldType", "side", "AccountingFieldSideType", "optional");
    const auto source = direct_child(data_path, "attributeGroup");
    expect(source && attribute(source, "ref") == "DataPathSourceAttributes", "DataPath must preserve its root attributes");
    const auto sources = schema_component(schema, "attributeGroup", "DataPathSourceAttributes");
    for (const auto& [name, type] : {std::pair{"attributeId", "AttributeIdType"}, std::pair{"tableId", "ObjectIdType"}}) {
        const auto root = direct_child_with_attribute(sources, "attribute", "name", name);
        expect(root && attribute(root, "type") == type && attribute(root, "use") == "optional",
            "DataPath root attribute shape must be preserved");
    }

    expect(
        enumeration_values(schema, "BindingCoordinateType") ==
            std::vector<std::string>({
                "left",
                "top",
                "right",
                "bottom",
                "verticalCenter",
                "horizontalCenter",
            }),
        "anchor coordinate domain drift");
    expect(
        enumeration_values(schema, "BindingDimensionType") ==
            std::vector<std::string>({
                "width",
                "height",
                "minimumWidth",
                "minimumHeight",
                "stretch",
            }),
        "binding dimension domain drift");
    expect_type_attribute(
        schema,
        "AnchorBindingType",
        "coordinate",
        "BindingCoordinateType",
        "required");
    expect_type_attribute(
        schema,
        "AnchorBindingType",
        "targetCoordinate",
        "BindingCoordinateType",
        "required");
    expect_type_attribute(
        schema,
        "AnchorBindingType",
        "targetId",
        "ObjectIdType",
        "optional");
    expect_type_attribute(schema, "AnchorBindingType", "offset", "xs:int", "required");
    expect_type_attribute(schema, "ProportionalBindingType", "targetCoordinate", "BindingCoordinateType", "required");
    expect_type_attribute(schema, "ProportionalBindingType", "targetId", "ObjectIdType", "optional");
    expect_type_attribute(schema, "ProportionalBindingType", "offset", "xs:int", "required");
    const auto proportional_children = direct_children(sequence_for_type(schema, "AnchorBindingType"), "element");
    expect(proportional_children.size() == 1, "AnchorBindingType child sequence drift");
    expect_element_shape(
        proportional_children[0], "ProportionalBinding", "ProportionalBindingType", "0", "1");
    expect_type_attribute(
        schema,
        "DimensionBindingType",
        "dimension",
        "BindingDimensionType",
        "required");
    expect_type_attribute(
        schema,
        "DimensionBindingType",
        "value",
        "xs:int",
        "required");
    const auto bindings =
        direct_children(sequence_for_type(schema, "BindingsType"), "element");
    expect(bindings.size() == 2, "Bindings sequence drift");
    expect_element_shape(
        bindings[0], "AnchorBinding", "AnchorBindingType", "0", "unbounded");
    expect_element_shape(
        bindings[1], "DimensionBinding", "DimensionBindingType", "0", "unbounded");
    expect_type_attribute(schema, "BindingsType", "manualHorizontal", "xs:boolean", "optional");
    expect_type_attribute(schema, "BindingsType", "manualVertical", "xs:boolean", "optional");

    const auto position =
        direct_children(sequence_for_type(schema, "PositionType"), "element");
    std::size_t cursor = expect_property_sequence(
        metamodel.panel_placement_properties(),
        position, 0, true);
    expect_element_shape(position[cursor++], "Bindings", "BindingsType", "0", "1");
    expect_element_shape(position[cursor++], "SpreadsheetPosition", "SpreadsheetPositionType", "0", "");
    expect(cursor == position.size(), "PositionType descriptor sequence drift");
}

void test_control_surfaces_and_property_order(
    const Metamodel& metamodel,
    xmlNodePtr schema
) {
    const auto extension_properties = metamodel.control_extension_properties();

    for (const auto& control : metamodel.controls()) {
        const std::string type_name = std::string(control.public_name) + "Type";
        const auto elements = sequence_elements(schema, sequence_for_type(schema, type_name));
        std::size_t cursor = 0;
        expect_element_shape(elements[cursor++], "DataPath", "DataPathType", "0", "1");
        if (control.kind == oof::model::ControlKind::input_field)
            expect_element_shape(elements[cursor++], "TypeLink", "TypeLinkType", "0", "1");

        for (const auto& descriptor : extension_properties) {
            if (descriptor.persistence == PersistenceClass::runtime_only) {
                expect(std::ranges::none_of(elements, [&](xmlNodePtr element) {
                    return attribute(element, "name") == descriptor.xml_name;
                }), "runtime control extension must not be exposed in persisted XML");
                continue;
            }
            if (descriptor.control_kind != oof::model::ControlKind::panel &&
                descriptor.control_kind != control.kind) {
                continue;
            }
            if (descriptor.api_name != "Name" && descriptor.api_name != "Data") {
                expect_property_element(descriptor, elements[cursor++]);
            }
        }
        if (control.kind == oof::model::ControlKind::button) {
            const auto* action_source = metamodel.property(control.kind, "ActionSource");
            expect(action_source != nullptr, "Button ActionSource descriptor must exist");
            expect_property_element(*action_source, elements[cursor++]);
        }
        expect_element_shape(elements[cursor++], "Position", "PositionType", "1", "1");
        if (control.kind == oof::model::ControlKind::chart) {
            const auto chart_properties = metamodel.properties_for(control.kind);
            std::vector<PropertyDescriptor> properties(chart_properties.begin(), chart_properties.end());
            properties.erase(std::remove_if(properties.begin(), properties.end(), [](const auto& property) {
                return property.api_name == "Series" || property.api_name == "Points" || property.api_name == "SummarySeries" ||
                    property.api_name == "SeriesCount" || property.api_name == "PointCount" ||
                    property.api_name == "PlotArea" || property.api_name == "LegendArea" || property.api_name == "TitleArea" || property.xml_name == "Title";
            }), properties.end());
            cursor = expect_property_sequence(properties, elements, cursor, true);
            expect_element_shape(elements[cursor++], "PlotArea", "ChartPlotAreaType", "0", "1");
            expect_element_shape(elements[cursor++], "LegendArea", "ChartLegendAreaType", "0", "1");
            expect_element_shape(elements[cursor++], "TitleArea", "ChartTitleAreaType", "0", "1");
            for (const auto* area_type : {"ChartPlotAreaType", "ChartLegendAreaType", "ChartTitleAreaType"}) {
                const auto fields = direct_children(sequence_for_type(schema, area_type), "element");
                const auto kind = std::string_view(area_type) == "ChartPlotAreaType" ? oof::model::ChartAreaKind::plot : std::string_view(area_type) == "ChartTitleAreaType" ? oof::model::ChartAreaKind::title : oof::model::ChartAreaKind::legend;
                const auto bool_count = std::ranges::count_if(oof::model::metamodel::chart_area_boolean_descriptors(),
                    [&](const auto& descriptor) { return descriptor.kind == kind; });
                const auto color_count = std::ranges::count_if(oof::model::metamodel::chart_area_color_descriptors(),
                    [&](const auto& descriptor) { return descriptor.kind == kind; });
                const auto style_count = std::ranges::count_if(oof::model::metamodel::chart_area_style_descriptors(),
                    [&](const auto& descriptor) { return descriptor.kind == kind; });
                const auto format_count = kind == oof::model::ChartAreaKind::plot ? oof::model::metamodel::chart_plot_format_descriptors().size() : 0;
                const std::size_t base = kind == oof::model::ChartAreaKind::title ? 1 : 0;
                if (base) expect_element_shape(fields[0], "Text", "LocalizedTextValueType", "0", "1");
                expect(fields.size() == base + 5 + static_cast<std::size_t>(bool_count + color_count + style_count) + format_count + (kind == oof::model::ChartAreaKind::plot ? 4 : 0) && attribute(fields[base], "name") == "Placement" &&
                    attribute(fields[base + 1], "name") == "Left" && attribute(fields[base + 2], "name") == "Top" &&
                    attribute(fields[base + 3], "name") == "Right" && attribute(fields[base + 4], "name") == "Bottom" &&
                    attribute(fields[base + 1], "type") == "ChartAreaCoordinateType", "Chart area schema must expose placement and bounded coordinates");
                for (std::size_t i = base; i < base + 5; ++i)
                    expect(attribute(fields[i], "minOccurs") == "0", "Chart area default fields must be optional");
                std::size_t boolean_index = base + 5;
                for (const auto& descriptor : oof::model::metamodel::chart_area_boolean_descriptors()) {
                    if (descriptor.kind == kind)
                        expect_element_shape(fields[boolean_index++], descriptor.name, "xs:boolean", "0", "1");
                }
                for (const auto& descriptor : oof::model::metamodel::chart_area_color_descriptors()) {
                    if (descriptor.kind == kind)
                        expect_element_shape(fields[boolean_index++], descriptor.name, "ColorValueType", "0", "1");
                }
                for (const auto& descriptor : oof::model::metamodel::chart_area_style_descriptors()) {
                    if (descriptor.kind == kind)
                        expect_element_shape(fields[boolean_index++], descriptor.name, descriptor.border ? "BorderValueType" : descriptor.font ? "FontValueType" : "LineValueType", "0", "1");
                }
                if (kind == oof::model::ChartAreaKind::plot) {
                    for (const auto& descriptor : oof::model::metamodel::chart_plot_format_descriptors()) {
                        const std::string type = descriptor.text ? "LocalizedTextValueType" :
                            descriptor.enumeration_type == "HorizontalAlign" ? "IndicatorHorizontalAlignValueType" :
                            std::string(descriptor.enumeration_type) + "ValueType";
                        expect_element_shape(fields[boolean_index++], descriptor.name, type, "0", "1");
                    }
                    for (const auto& owner : oof::model::metamodel::chart_scale_owner_descriptors())
                        expect_element_shape(fields[boolean_index++], owner.name, "ChartScaleType", "0", "1");
                    const auto scale_fields = direct_children(sequence_for_type(schema, "ChartScaleType"), "element");
                    expect(scale_fields.size() == oof::model::metamodel::chart_scale_property_descriptors().size() + 1, "shared named scale field schema");
                    std::size_t scale_index = 0;
                    for (const auto& field : oof::model::metamodel::chart_scale_property_descriptors())
                        expect_element_shape(scale_fields[scale_index++], field.name, field.value_codec == ValueCodec::enumeration ? std::string(field.enumeration_type) + "ValueType" : field.numeric_policy == oof::model::metamodel::ChartScaleNumericPolicy::nonnegative_decimal ? "ChartScaleStepType" : field.value_codec == ValueCodec::decimal ? "xs:decimal" : field.value_codec == ValueCodec::integer32 ? "xs:int" : field.value_codec == ValueCodec::line ? "NullableLineValueType" : field.value_codec == ValueCodec::color ? "ColorValueType" : field.value_codec == ValueCodec::font ? "FontValueType" : "LocalizedTextValueType", "0", "1");
                    expect_element_shape(scale_fields[scale_index], "TitleArea", "ChartLabelAreaType", "0", "1");
                    const auto title_fields = direct_children(sequence_for_type(schema, "ChartLabelAreaType"), "element");
                    expect(title_fields.size() == 12, "ChartLabelArea exposes exactly its 12 native properties");
                    std::size_t title_index = 0;
                    for (const auto& field : oof::model::metamodel::chart_label_area_property_descriptors())
                        expect_element_shape(title_fields[title_index++], field.name,
                            field.value_codec == ValueCodec::enumeration ? std::string(field.enumeration_type) + "ValueType" :
                            field.numeric_policy == oof::model::metamodel::ChartScaleNumericPolicy::unit_decimal ? "ChartAreaCoordinateType" :
                            field.value_codec == ValueCodec::color ? "ColorValueType" : field.value_codec == ValueCodec::font ? "FontValueType" :
                            field.value_codec == ValueCodec::border ? "BorderValueType" : field.value_codec == ValueCodec::boolean ? "xs:boolean" : "xs:decimal", "0", "1");
                }
            }
            expect_element_shape(elements[cursor++], "SummarySeries", "ChartSummarySeriesType", "0", "1");
            const auto summary_fields = direct_children(sequence_for_type(schema, "ChartSummarySeriesType"), "element");
            expect(summary_fields.size() == 5 && attribute(summary_fields[0], "name") == "Text" && attribute(summary_fields[1], "name") == "Value" && attribute(summary_fields[2], "name") == "Color" &&
                attribute(summary_fields[2], "type") == "ColorValueType" && attribute(summary_fields[2], "minOccurs") == "0" &&
                attribute(summary_fields[0], "maxOccurs") == "1", "SummarySeries schema must expose optional default Color");
            expect_element_shape(elements[cursor++], "Series", "ChartSeriesCollectionType", "1", "1");
            expect_element_shape(elements[cursor++], "Points", "ChartPointCollectionType", "1", "1");
            expect_element_shape(elements[cursor++], "Values", "ChartValueCollectionType", "1", "1");
            expect_element_shape(summary_fields[3], "Marker", "EnumerationValueType", "0", "1");
            expect_element_shape(summary_fields[4], "ColorPriority", "xs:boolean", "0", "1");
            const auto series_fields = direct_children(sequence_for_type(schema, "ChartSeriesType"), "element");
            expect(series_fields.size() == 4 && attribute(series_fields[0], "name") == "Text" &&
                attribute(series_fields[1], "name") == "Color" && attribute(series_fields[1], "type") == "ColorValueType" &&
                attribute(series_fields[2], "name") == "Marker" && attribute(series_fields[2], "type") == "EnumerationValueType" &&
                attribute(series_fields[3], "name") == "Value" && attribute(series_fields[3], "type") == "TypedValueType",
                "ChartSeries schema must expose named Text, Color, Marker, and typed Value fields");
            expect(attribute(series_fields[0], "type") == "LocalizedTextValueType", "Series Text preserves all languages");
            const auto trendline_fields = direct_children(sequence_for_type(schema, "ChartTrendlineType"), "element");
            expect(trendline_fields.size() == oof::model::metamodel::chart_trendline_property_descriptors().size(), "Trendline schema covers its full descriptor contract");
            std::size_t trendline_index = 0;
            for (const auto& field : oof::model::metamodel::chart_trendline_property_descriptors()) {
                expect(attribute(trendline_fields[trendline_index], "name") == field.name && attribute(trendline_fields[trendline_index], "minOccurs") == "0", "Trendline properties follow descriptor order");
                ++trendline_index;
            }
            const auto trendline_items = direct_children(sequence_for_type(schema, "ChartTrendlinesType"), "element");
            expect(trendline_items.size() == 1 && attribute(trendline_items[0], "name") == "Trendline" && attribute(trendline_items[0], "maxOccurs") == "unbounded", "Trendlines are ordered named objects");
            const auto point_fields = direct_children(sequence_for_type(schema, "ChartPointType"), "element");
            expect(point_fields.size() == 6 && attribute(point_fields[0], "name") == "Text" &&
                attribute(point_fields[1], "name") == "Color" && attribute(point_fields[1], "type") == "ColorValueType" &&
                attribute(point_fields[2], "name") == "Value" && attribute(point_fields[2], "type") == "TypedValueType",
                "ChartPoint schema must expose named Text, Color, and typed Value fields");
            expect_element_shape(point_fields[3], "Line", "NullableLineValueType", "0", "");
            expect_element_shape(point_fields[4], "Marker", "ChartMarkerTypeValueType", "0", "");
            expect_element_shape(point_fields[5], "Separate", "xs:boolean", "0", "");
            const auto gauge_band_fields = direct_children(sequence_for_type(schema, "GaugeChartQualityBandType"), "element");
            expect(gauge_band_fields.size() == 5 && attribute(gauge_band_fields[0], "name") == "Begin" &&
                attribute(gauge_band_fields[1], "name") == "End" && attribute(gauge_band_fields[2], "name") == "BackColor" &&
                attribute(gauge_band_fields[3], "name") == "Text" && attribute(gauge_band_fields[4], "name") == "ToolTip" &&
                attribute(gauge_band_fields[0], "type") == "xs:decimal" && attribute(gauge_band_fields[2], "type") == "ColorValueType" &&
                attribute(gauge_band_fields[3], "type") == "LocalizedTextValueType" && attribute(gauge_band_fields[4], "type") == "LocalizedTextValueType",
                "GaugeChartQualityBand schema exposes ordered typed boundaries, color, text, and tooltip");
            expect(enumeration_values(schema, "ChartDataModeType") == std::vector<std::string>{"Sample", "Explicit", "Source"},
                "Chart Values schema includes Source mode");
            expect_type_attribute(schema, "ChartValueCollectionType", "dataMode", "ChartDataModeType", "optional");
            expect_type_attribute(schema, "ChartValueCollectionType", "sourceDescription", "xs:string", "optional");
        } else {
            if (control.kind == oof::model::ControlKind::spreadsheet_document_field) {
                expect_element_shape(elements[cursor++], "Document", "SpreadsheetDocumentType", "0", "1");
                expect_element_shape(elements[cursor++], "ViewSettings", "SpreadsheetFieldViewType", "0", "");
            }
            if (control.kind == oof::model::ControlKind::choice_field)
                expect_element_shape(elements[cursor++], "ChoiceList", "ChoiceFieldListType", "0", "");
            for (const auto& descriptor : metamodel.properties_for(control.kind)) {
                if (control.kind == oof::model::ControlKind::button && descriptor.api_name == "ActionSource") {
                    continue;
                } else if (control.kind == oof::model::ControlKind::table && descriptor.api_name == "Columns") {
                    expect_element_shape(elements[cursor++], "Columns", "TableColumnsType", "1", "1");
                } else if (descriptor.persistence == oof::model::metamodel::PersistenceClass::runtime_only ||
                           descriptor.persistence == oof::model::metamodel::PersistenceClass::unsupported_by_platform ||
                           descriptor.value_codec == ValueCodec::panel_pages ||
                           descriptor.surface == oof::model::metamodel::PropertySurface::panel_placement) {
                    continue;
                } else {
                    expect_property_element(descriptor, elements[cursor++]);
                }
            }
        }
        if (control.kind == oof::model::ControlKind::command_bar) {
            expect_element_shape(elements[cursor++], "CommandSources", "CommandSourcesType", "0", "1");
            expect_element_shape(elements[cursor++], "StoredDefaultAction", "StoredDefaultActionType", "0", "1");
        }
        if (control.kind == oof::model::ControlKind::gantt_chart) {
            expect_element_shape(elements[cursor++], "Series", "GanttSeriesCollectionType", "0", "1");
            expect_element_shape(elements[cursor++], "Points", "GanttPointCollectionType", "0", "1");
            expect_element_shape(elements[cursor++], "Intervals", "GanttIntervalCollectionType", "0", "1");
            expect_element_shape(elements[cursor++], "TimeScale", "GanttTimeScaleType", "0", "1");
        }
        if (control.kind == oof::model::ControlKind::gantt_chart || control.kind == oof::model::ControlKind::dendrogram ||
            control.kind == oof::model::ControlKind::pivot_chart)
            expect_element_shape(elements[cursor++], "Chart", "OwnedChartType", "0", "1");
        if (control.kind == oof::model::ControlKind::table) {
            for (const auto& extension : oof::model::metamodel::table_source_extension_descriptors())
                expect_element_shape(elements[cursor++], extension.xml_name, std::string(extension.xml_name) + "Type", "0", "1");
        }
        if (control.kind == oof::model::ControlKind::panel) {
            expect_element_shape(elements[cursor++], "DefaultControl", "OwnerDefaultControlType", "0", "1");
            expect_element_shape(elements[cursor++], "LevelLines", "LevelLinesType", "0", "1");
        }
        if (control.kind == oof::model::ControlKind::geographical_schema_field)
            expect_element_shape(elements[cursor++], "GeographicalSchema", "GeographicalSchemaType", "0", "");
        if (control.kind == oof::model::ControlKind::graphical_schema_field)
            expect_element_shape(elements[cursor++], "GraphicalSchema", "GraphicalSchemaType", "0", "");
        expect_element_shape(
            elements[cursor++],
            "Events",
            std::string(control.public_name) + "EventsType",
            "0",
            "1");
        if (control.child_policy != ChildPolicy::forbidden) {
            const std::string child_type =
                control.child_policy == ChildPolicy::ordered_controls_and_pages
                    ? "PanelChildItemsType"
                    : "ControlChildItemsType";
            expect_element_shape(
                elements[cursor++],
                "ChildItems",
                child_type,
                "0",
                "1");
        }
        expect(cursor == elements.size(), "control canonical surface sequence drift");
        expect(
            std::ranges::none_of(elements, [](xmlNodePtr element) {
                const std::string name = attribute(element, "name");
                return name == "Name" || name == "Data";
            }),
            "reserved Name/Data must not be control property elements");
    }
}

void test_choice_field_schema_contract(xmlSchemaPtr schema) {
    constexpr std::string_view unbound_choice = R"XML(<Form id="1" name="Choice" ordinaryFormVersion="2.1"><ChildItems><ChoiceField id="2" name="ChoiceField"><Position/></ChoiceField></ChildItems></Form>)XML";
    constexpr std::string_view persisted_list = R"XML(<Form id="1" name="Choice" ordinaryFormVersion="2.1"><ChildItems><ChoiceField id="2" name="ChoiceField"><Position/><ChoiceList><Item id="0"><Value><Number>2</Number></Value></Item></ChoiceList></ChoiceField></ChildItems></Form>)XML";
    constexpr std::string_view invalid_list = R"XML(<Form id="1" name="Choice" ordinaryFormVersion="2.1"><ChildItems><ChoiceField id="2" name="ChoiceField"><Position/><ChoiceList><Item id="0"/></ChoiceList></ChoiceField></ChildItems></Form>)XML";
    constexpr std::string_view valid_static = R"XML(<Form id="1" name="Choice" ordinaryFormVersion="2.1"><ChildItems><ChoiceField id="2" name="ChoiceField"><DataPath attributeId="3"/><Position/><Enabled>false</Enabled></ChoiceField></ChildItems></Form>)XML";
    expect(validate_document(schema, unbound_choice) == 0,
        "unbound ChoiceField must satisfy the public XSD");
    expect(validate_document(schema, persisted_list) == 0 && validate_document(schema, invalid_list) != 0,
        "ChoiceField ChoiceList schema must require one typed Value per authored item");
    expect(validate_document(schema, valid_static) == 0,
        "named ChoiceField DataPath and proven Boolean properties must satisfy the XSD");
}

void test_table_read_only_schema_contract(xmlSchemaPtr schema) {
    constexpr std::string_view table = R"XML(<Form id="1" name="TableReadOnly" ordinaryFormVersion="2.1"><ChildItems><Table id="2" name="Rows"><Position/><Columns><Column name="Code"><DataPath>Code</DataPath><Header/><Control type="InputField"/></Column></Columns><ReadOnly>false</ReadOnly></Table></ChildItems></Form>)XML";
    expect(validate_document(schema, table) == 0, "named Table ReadOnly=false must satisfy the compiled public schema");
    std::string invalid(table);
    invalid.replace(invalid.find("<ReadOnly>false</ReadOnly>"), 26, "<ReadOnly>notBoolean</ReadOnly>");
    expect(validate_document(schema, invalid) != 0, "Table ReadOnly must reject nonboolean XML values");
}

void test_table_column_editor_schema(xmlNodePtr schema, xmlSchemaPtr compiled) {
    expect(enumeration_values(schema, "TableColumnEditorKindType") ==
            std::vector<std::string>{"InputField", "ChoiceField", "CheckBox"},
        "Table Column Control must expose only the three named editor kinds");
    xmlNodePtr type = schema_component(schema, "complexType", "TableColumnControlType");
    expect(type != nullptr, "Table Column Control must have its named type");
    const auto elements = direct_children(direct_child(type, "sequence"), "element");
    const std::array<std::pair<std::string_view, std::string_view>, 58> expected{{
        {"ValueType", "TypeDomainValueType"}, {"InheritClientWindowContext", "xs:boolean"},
        {"DefaultStringLength", "xs:unsignedInt"},
        {"TypeLink", "TypeLinkType"}, {"Enabled", "xs:boolean"},
        {"ReadOnly", "xs:boolean"}, {"Wrap", "xs:boolean"}, {"ChooseType", "xs:boolean"},
        {"ChoiceButton", "xs:boolean"}, {"OpenButton", "xs:boolean"}, {"ClearButton", "xs:boolean"},
        {"SpinButton", "xs:boolean"}, {"ChoiceListButton", "xs:boolean"}, {"MarkNegatives", "xs:boolean"},
        {"FixFractionalLength", "xs:boolean"},
        {"AutoMarkIncomplete", "xs:boolean"}, {"AutoChoiceIncomplete", "xs:boolean"},
        {"Transparent", "xs:boolean"}, {"ListChoiceMode", "xs:boolean"}, {"MultiLine", "xs:boolean"},
        {"ExtendedEdit", "xs:boolean"}, {"PasswordMode", "xs:boolean"}, {"TextEdit", "xs:boolean"},
        {"BorderColor", "ColorValueType"}, {"Border", "BorderValueType"}, {"HorizontalAlign", "EnumerationValueType"},
        {"VerticalAlign", "EnumerationValueType"}, {"ChoiceListHeight", "xs:int"},
        {"ChoiceListWidth", "xs:int"}, {"IncompleteChoiceMode", "InputIncompleteChoiceModeValueType"},
        {"Format", "LocalizedTextValueType"}, {"BackColor", "ColorValueType"}, {"TextColor", "ColorValueType"},
        {"FieldBackColor", "ColorValueType"}, {"FieldTextColor", "ColorValueType"},
        {"ButtonBackColor", "ColorValueType"}, {"ButtonTextColor", "ColorValueType"},
        {"HorizontalScrollBar", "EnumerationValueType"}, {"VerticalScrollBar", "EnumerationValueType"},
        {"ValueListItemType", "TypeDomainValueType"}, {"TypeLinkItem", "TypeLinkItemValueType"},
        {"Picture", "PictureReferenceValueType"}, {"ChoiceButtonPicture", "PictureReferenceValueType"},
        {"Shortcut", "ShortcutValueType"}, {"ClientOSInfo", "ClientOSInfoValueType"},
        {"ClientInterfaceTheme", "EnumerationValueType"}, {"ClientInterfaceScale", "EnumerationValueType"},
        {"Mask", "xs:string"}, {"MinValue", "TypedValueType"}, {"MaxValue", "TypedValueType"},
        {"TitleLocation", "IndicatorTitleLocationValueType"}, {"ThreeState", "xs:boolean"},
        {"UseNumericValue", "xs:boolean"},
        {"Caption", "LocalizedTextValueType"},
        {"ToolTip", "LocalizedTextValueType"}, {"Font", "FontValueType"}, {"ChoiceList", "ChoiceFieldListType"},
        {"Events", "TableColumnEditorEventsType"},
    }};
    expect(elements.size() == expected.size(), "Table Column Control must expose only named properties");
    for (std::size_t index = 0; index < expected.size(); ++index) {
        expect_element_shape(elements[index], expected[index].first, expected[index].second, "0", "1");
    }
    const auto extension_choices = direct_children(direct_child(type, "sequence"), "choice");
    expect(extension_choices.size() == 1 && attribute(extension_choices.front(), "maxOccurs") == "unbounded",
        "column editor must expose its reference controller collection");
    const auto extensions = direct_children(extension_choices.front(), "element");
    expect(extensions.size() == std::size(oof::model::metamodel::input_field_extensions) + 1,
        "column editor extension schema must reuse the shared descriptor registry");
    for (std::size_t index = 0; index < std::size(oof::model::metamodel::input_field_extensions); ++index)
        expect(attribute(extensions[index], "name") == oof::model::metamodel::input_field_extensions[index].xml_name,
            "column editor extension names must match the shared registry");
    expect(attribute(extensions.back(), "name") == "ScalarInputFieldController" &&
        attribute(extensions.back(), "type") == "ScalarInputFieldControllerType",
        "column editor must expose the same named scalar controller");
    expect(attribute(extensions.front(), "type") == "CatalogInputFieldExtensionType",
        "Table Column InputField must reuse the same catalog extension settings schema");
    expect_type_attribute(schema, "TableColumnControlType", "type", "TableColumnEditorKindType", "required");

    xmlNodePtr column_sequence = sequence_for_type(schema, "TableColumnType");
    const auto column_fields = direct_children(column_sequence, "element");
    const auto presentation = oof::model::metamodel::table_column_presentation_descriptors();
    expect(column_fields.size() == 7 + presentation.size() + oof::model::metamodel::table_column_boolean_descriptors().size() +
        oof::model::metamodel::table_column_enumeration_descriptors().size(),
        "Table Column properties must follow their shared descriptor tables");
    expect_element_shape(column_fields[0], "Header", "LocalizedStringValueType", "1", "1");
    expect_element_shape(column_fields[1], "HeaderToolTip", "LocalizedStringValueType", "0", "1");
    expect_element_shape(column_fields[2], "Format", "LocalizedStringValueType", "0", "1");
    expect_element_shape(column_fields[3], "Width", "TableColumnWidthType", "0", "1");
    expect_element_shape(column_fields[4], "Position", "xs:unsignedInt", "0", "1");
    std::size_t property_cursor = 5;
    for (const auto& property : presentation) {
        std::string_view type;
        switch (property.value_codec) {
            case ValueCodec::font: type = "FontValueType"; break;
            case ValueCodec::color: type = "ColorValueType"; break;
            case ValueCodec::localized_string: type = "LocalizedStringValueType"; break;
            case ValueCodec::picture: type = "PictureReferenceValueType"; break;
            case ValueCodec::integer: type = "xs:unsignedInt"; break;
            default: throw std::runtime_error("unexpected Table Column presentation codec");
        }
        expect_element_shape(column_fields[property_cursor++], property.name, type, "0", "1");
    }
    for (const auto& property : oof::model::metamodel::table_column_boolean_descriptors())
        expect_element_shape(column_fields[property_cursor++], property.name, "xs:boolean", "0", "1");
    for (const auto& property : oof::model::metamodel::table_column_enumeration_descriptors())
        expect_element_shape(column_fields[property_cursor++], property.name, "EnumerationValueType", "0", "1");
    expect_element_shape(column_fields[property_cursor++], "ValueType", "TypeDomainValueType", "0", "");
    expect_element_shape(column_fields[property_cursor], "Control", "TableColumnControlType", "0", "");
    const auto choices = direct_children(column_sequence, "choice");
    expect(choices.size() == 1, "Column must have one choice between direct and metadata sources");
    const auto source_fields = direct_children(choices.front(), "element");
    const auto collection_sources = direct_children(choices.front(), "sequence");
    expect(source_fields.size() == 1 && attribute(source_fields.front(), "name") == "Source" &&
        collection_sources.size() == 1, "Column must have separate collection and metadata source branches");
    const auto collection_fields = direct_children(collection_sources.front(), "element");
    expect(collection_fields.size() == 3, "Collection sources must expose DataPath, CheckData, and PictureData");
    expect_element_shape(collection_fields[0], "DataPath", "xs:string", "", "");
    expect_element_shape(collection_fields[1], "CheckData", "xs:string", "0", "");
    expect_element_shape(collection_fields[2], "PictureData", "xs:string", "0", "");
    const auto xml = [](std::string_view owner) {
        return std::string(R"XML(<Form id="1" name="Column" ordinaryFormVersion="2.1"><ChildItems><Table id="2" name="Rows"><Position/><Columns><Column name="Code"><DataPath>Code</DataPath><Header><Item language="en">Code</Item></Header><Width unit="form">140</Width><TextFont kind="automatic"/><Visible>false</Visible>)XML") +
            std::string(owner) + "</Column></Columns></Table></ChildItems></Form>";
    };
    for (const auto owner : {std::string_view{},
             std::string_view{R"XML(<Control type="InputField"/>)XML"},
             std::string_view{R"XML(<Control type="InputField"><Wrap>false</Wrap><ChoiceButton>true</ChoiceButton></Control>)XML"},
             std::string_view{R"XML(<Control type="InputField"><ListChoiceMode>true</ListChoiceMode><MultiLine>true</MultiLine><ExtendedEdit>true</ExtendedEdit><PasswordMode>true</PasswordMode><TextEdit>false</TextEdit></Control>)XML"},
             std::string_view{R"XML(<Control type="ChoiceField"/>)XML"},
             std::string_view{R"XML(<Control type="CheckBox"/>)XML"},
             std::string_view{R"XML(<Control type="InputField"><ValueType><Entry term="boolean"/></ValueType></Control>)XML"},
             std::string_view{R"XML(<ValueType><Entry term="string" length="20" variable="true"/></ValueType>)XML"},
             std::string_view{R"XML(<ValueType><Entry term="boolean"/></ValueType>)XML"},
             std::string_view{R"XML(<ValueType><Entry term="string" length="10" variable="true"/></ValueType><Control type="CheckBox"/>)XML"}}) {
        expect(validate_document(compiled, xml(owner)) == 0,
            "XSD must accept an absent editor, either named type owner, and the three supported editors");
    }
    for (const auto owner : {std::string_view{"<Control/>"},
             std::string_view{R"XML(<Control type="Button"/>)XML"},
             std::string_view{R"XML(<Control type="InputField"><Wrap>invalid</Wrap></Control>)XML"},
             std::string_view{R"XML(<Control type="InputField"/><ValueType/>)XML"},
             std::string_view{R"XML(<ValueType/><ValueType/>)XML"},
             std::string_view{R"XML(<ValueType><TypeDomain><Entry term="boolean"/></TypeDomain></ValueType>)XML"}}) {
        expect(validate_document(compiled, xml(owner)) != 0,
            "XSD must reject a missing or unsupported editor kind, duplicate types, and a nested TypeDomain wrapper");
    }
}

void test_spreadsheet_document_schema(xmlNodePtr schema) {
    expect(schema_component(schema, "complexType", "SpreadsheetDocumentType") != nullptr,
        "named SpreadsheetDocument type must exist");
    expect(schema_component(schema, "complexType", "SpreadsheetDocumentCellType") != nullptr,
        "named SpreadsheetDocument Cell type must exist");
    const auto cells = direct_children(sequence_for_type(schema, "SpreadsheetDocumentType"), "element");
    constexpr std::array print_parts{"LeftHeader", "CenterHeader", "RightHeader", "LeftFooter", "CenterFooter", "RightFooter"};
    expect(cells.size() == 22 + print_parts.size(), "Spreadsheet Document must expose named sheet collections, options, print parts and view");
    for (std::size_t i = 0; i < print_parts.size(); ++i)
        expect_element_shape(cells.at(14 + i), print_parts[i], "SpreadsheetHeaderFooterPartType", "0", "");
    expect_element_shape(cells.at(14 + print_parts.size()), "TemplateMode", "xs:boolean", "0", "");
    expect_element_shape(cells.at(15 + print_parts.size()), "StepDirection", "SpreadsheetDocumentStepDirectionTypeValueType", "0", "");
    expect_element_shape(cells.at(16 + print_parts.size()), "PrintSettings", "SpreadsheetPrintSettingsType", "0", "");
    expect_element_shape(cells.at(17 + print_parts.size()), "PrintArea", "SpreadsheetSelectionType", "0", "");
    expect_element_shape(cells.at(18 + print_parts.size()), "RepeatOnRowPrint", "SpreadsheetPrintRepeatRowsType", "0", "");
    expect_element_shape(cells.at(19 + print_parts.size()), "RepeatOnColumnPrint", "SpreadsheetPrintRepeatColumnsType", "0", "");
    expect_element_shape(cells.at(cells.size() - 2), "DefaultView", "SpreadsheetDocumentViewType", "0", "");
    expect_element_shape(cells.back(), "EmbeddedTable", "SpreadsheetEmbeddedTableType", "0", "unbounded");
    expect_element_shape(cells.at(0), "LanguageSettings", "SpreadsheetLanguageSettingsType", "0", "");
    expect_element_shape(cells.at(1), "DefaultFormat", "SpreadsheetDocumentFormatType", "0", "");
    expect_element_shape(cells.at(2), "DefaultColumnFormat", "SpreadsheetDocumentFormatType", "0", "");
    expect_element_shape(cells.at(3), "Row", "SpreadsheetDocumentIndexedFormatType", "0", "unbounded");
    expect_element_shape(cells.at(4), "Column", "SpreadsheetDocumentIndexedFormatType", "0", "unbounded");
    expect_element_shape(cells.at(5), "ColumnSet", "SpreadsheetDocumentColumnSetType", "0", "unbounded");
    expect_element_shape(cells.at(6), "RowColumnSetRef", "SpreadsheetDocumentRowColumnSetRefType", "0", "unbounded");
    expect_element_shape(cells.at(7), "VerticalPageBreak", "SpreadsheetDocumentVerticalPageBreakType", "0", "unbounded");
    expect_element_shape(cells.at(8), "HorizontalPageBreak", "SpreadsheetDocumentHorizontalPageBreakType", "0", "unbounded");
    expect_element_shape(cells.at(9), "Cell", "SpreadsheetDocumentCellType", "0", "unbounded");
    expect_element_shape(cells.at(10), "Drawings", "SpreadsheetDrawingsType", "0", "");
    expect_element_shape(cells.at(11), "Merge", "SpreadsheetRangeType", "0", "unbounded");
    expect_element_shape(cells.at(12), "VerticalUnmerge", "SpreadsheetRangeType", "0", "unbounded");
    expect_element_shape(cells.at(13), "HorizontalUnmerge", "SpreadsheetRangeType", "0", "unbounded");
    const auto named = direct_children(direct_child(sequence_for_type(schema, "SpreadsheetDocumentType"), "choice"), "element");
    expect(named.size() == 2, "Spreadsheet Document must expose area and drawing naming");
    expect_element_shape(named.at(0), "NamedArea", "SpreadsheetNamedAreaType", "", "");
    expect_element_shape(named.at(1), "NamedDrawing", "SpreadsheetNamedDrawingType", "", "");
    const auto formats = direct_children(sequence_for_type(schema, "SpreadsheetDocumentFormatType"), "element");
    const auto properties = oof::model::metamodel::spreadsheet_format_properties();
    expect(formats.size() == properties.size(), "Spreadsheet format schema must enumerate exact descriptor properties");
    for (std::size_t index = 0; index < properties.size(); ++index)
        expect(attribute(formats[index], "name") == properties[index].xml_name &&
            attribute(formats[index], "minOccurs") == "0" && attribute(formats[index], "maxOccurs") == "1",
            "Spreadsheet format properties must use descriptor order with optional explicit values");
    expect_type_attribute(schema, "SpreadsheetDocumentIndexedFormatType", "index", "SpreadsheetCoordinateType", "required");
    expect_type_attribute(schema, "SpreadsheetDocumentType", "height", "xs:unsignedInt", "");
    expect_type_attribute(schema, "SpreadsheetDocumentType", "width", "xs:unsignedInt", "");
    const auto cell_type = schema_component(schema, "complexType", "SpreadsheetDocumentCellType");
    const auto cell_sequence = direct_child(cell_type, "sequence");
    const auto cell_elements = direct_children(cell_sequence, "element");
    expect(cell_elements.size() == 2, "Spreadsheet Cell must append optional named Note and Format");
    expect_element_shape(cell_elements.at(0), "Note", "SpreadsheetCellNoteType", "0", "");
    expect_element_shape(cell_elements.at(1), "Format", "SpreadsheetDocumentFormatType", "0", "");
    const auto choice = direct_child(cell_sequence, "choice");
    expect(attribute(choice, "minOccurs") == "0", "Spreadsheet Cell may contain just a Note");
    const auto alternatives = direct_children(choice, "element");
    expect(alternatives.size() == 1, "Spreadsheet Cell must allow DetailParameter as standalone content");
    expect_element_shape(alternatives.at(0), "DetailParameter", "xs:string", "", "");
    const auto content_sequences = direct_children(choice, "sequence");
    expect(content_sequences.size() == 2, "Spreadsheet Cell must distinguish text and typed value content");
    const auto text_elements = direct_children(content_sequences.at(0), "element");
    expect(text_elements.size() == 2, "text Spreadsheet Cell must allow DetailParameter");
    expect_element_shape(text_elements.at(0), "Text", "LocalizedTextValueType", "", "");
    expect_element_shape(text_elements.at(1), "DetailParameter", "xs:string", "0", "");
    const auto typed_elements = direct_children(content_sequences.at(1), "element");
    expect(typed_elements.size() == 5 && attribute(typed_elements[0], "name") == "ContainsValue" &&
        attribute(typed_elements[0], "fixed") == "true" && attribute(typed_elements[1], "name") == "ValueType" &&
        attribute(typed_elements[1], "type") == "TypeDomainValueType" && attribute(typed_elements[2], "name") == "Value",
        "typed Spreadsheet Cell must expose named ContainsValue, ValueType, and Value");
    expect_element_shape(typed_elements.at(3), "Control", "SpreadsheetDocumentCellControlType", "0", "");
    expect_element_shape(typed_elements.at(4), "DetailParameter", "xs:string", "0", "");
    expect_type_attribute(schema, "SpreadsheetDocumentCellControlType", "type", "SpreadsheetDocumentCellControlKindType", "required");
    expect_type_attribute(schema, "SpreadsheetDocumentCellType", "row", "SpreadsheetCoordinateType", "required");
    expect_type_attribute(schema, "SpreadsheetDocumentCellType", "column", "SpreadsheetCoordinateType", "required");
}

void test_spreadsheet_serialization_version_schema(xmlSchemaPtr schema) {
    const auto xml_for = [](std::string_view version, std::string_view kind = "SpreadsheetDocumentField") {
        return std::string("<Form id=\"1\" name=\"SheetVersion\" ordinaryFormVersion=\"2.1\"><ChildItems><") +
            std::string(kind) + " id=\"2\" name=\"Sheet\" serializationVersion=\"" + std::string(version) +
            "\"><Position/></" + std::string(kind) + "></ChildItems></Form>";
    };
    for (const auto version : {"14", "16", "18"})
        expect(validate_document(schema, xml_for(version)) == 0, "XSD должен принимать три поколения SSF");
    for (const auto version : {"0", "15", "17", "19", "14.0", "014", ""})
        expect(validate_document(schema, xml_for(version)) != 0, "XSD должен отклонять неподдержанные значения версии");
    expect(validate_document(schema, xml_for("14", "Button")) != 0,
        "Атрибут версии SSF нельзя применять к другому контролу");
}

void test_spreadsheet_document_instances(xmlSchemaPtr schema) {
    constexpr std::string_view pivot = R"XML(<Form id="1" name="Spreadsheet" ordinaryFormVersion="2.1"><ChildItems><SpreadsheetDocumentField id="2" name="Sheet"><Position/><Document><NamedArea name="Area" designOnly="true" firstRow="1" lastRow="2" firstColumn="1" lastColumn="2"/><EmbeddedTable name="Table" areaName="Area"><PivotTable><ShowFields>false</ShowFields><MeasuresAxis>1</MeasuresAxis><ShowLines type="PivotTableLinesShowType" member="Always"/></PivotTable></EmbeddedTable></Document></SpreadsheetDocumentField></ChildItems></Form>)XML";
    expect(validate_document(schema, pivot) == 0, "XSD must accept typed PivotTable properties and a named attachment");
    std::string bad_pivot(pivot);
    bad_pivot.replace(bad_pivot.find("Always"), 6, "Unknown");
    expect(validate_document(schema, bad_pivot) != 0, "XSD must reject an unknown PivotTable enumeration member");
    constexpr std::string_view cell_control = R"XML(<Form id="1" name="Spreadsheet" ordinaryFormVersion="2.1"><ChildItems><SpreadsheetDocumentField id="2" name="Sheet"><Position/><Document><Cell row="1" column="1"><ContainsValue>true</ContainsValue><ValueType><Entry term="boolean"/></ValueType><Control type="InputField"><ReadOnly>true</ReadOnly></Control></Cell></Document></SpreadsheetDocumentField></ChildItems></Form>)XML";
    expect(validate_document(schema, cell_control) == 0, "XSD must accept named Cell.Control on a typed default value");
    std::string bad_control(cell_control);
    bad_control.replace(bad_control.find("InputField"), 10, "Button");
    expect(validate_document(schema, bad_control) != 0, "XSD must reject unsupported Cell.Control kind");
    constexpr std::string_view typed_cell = R"XML(<Form id="1" name="Spreadsheet" ordinaryFormVersion="2.1"><ChildItems><SpreadsheetDocumentField id="2" name="Sheet"><Position/><Document><Cell row="1" column="1"><ContainsValue>true</ContainsValue><ValueType><Entry term="boolean"/></ValueType><Value>false</Value></Cell></Document></SpreadsheetDocumentField></ChildItems></Form>)XML";
    constexpr std::string_view false_contains_value = R"XML(<Form id="1" name="Spreadsheet" ordinaryFormVersion="2.1"><ChildItems><SpreadsheetDocumentField id="2" name="Sheet"><Position/><Document><Cell row="1" column="1"><ContainsValue>false</ContainsValue><ValueType><Entry term="boolean"/></ValueType><Value>false</Value></Cell></Document></SpreadsheetDocumentField></ChildItems></Form>)XML";
    expect(validate_document(schema, typed_cell) == 0,
        "named typed Spreadsheet Cell must satisfy the public XSD");
    expect(validate_document(schema, false_contains_value) != 0,
        "typed Spreadsheet Cell must require ContainsValue=true in the public XSD");
}

void test_spreadsheet_localized_text_instances(xmlSchemaPtr schema) {
    const auto wrap = [](std::string_view text) {
        return std::string("<Form id=\"1\" name=\"LocalizedSpreadsheet\" ordinaryFormVersion=\"2.1\"><ChildItems><SpreadsheetDocumentField id=\"2\" name=\"Sheet\"><Position/><Document><Cell row=\"1\" column=\"1\"><Text>") +
            std::string(text) + "</Text></Cell></Document></SpreadsheetDocumentField></ChildItems></Form>";
    };
    for (const std::string_view text : {"Plain &amp; text", "<DefaultText>Reference</DefaultText>",
        "<DefaultText>Hash neutral</DefaultText><Item language=\"\">Empty language</Item>",
        "<DefaultText>Reference</DefaultText><Item language=\"ru\">Ссылка</Item><Item language=\"en\">Link</Item>"})
        expect(validate_document(schema, wrap(text)) == 0, "XSD must accept the existing localized text value type on Spreadsheet Cell.Text");
    for (const std::string_view text : {"<Unknown/>", "<Item>Text</Item>",
        "<DefaultText>A</DefaultText><DefaultText>B</DefaultText>", "<Item language=\"en\" raw=\"1\">Text</Item>"})
        expect(validate_document(schema, wrap(text)) != 0, "XSD must reject malformed Spreadsheet Cell localized text structures");
}

void test_spreadsheet_document_format_instances(xmlSchemaPtr schema) {
    const auto properties = oof::model::metamodel::spreadsheet_format_properties();
    const auto boolean = std::ranges::find(properties, ValueCodec::boolean, &PropertyDescriptor::value_codec);
    expect(boolean != properties.end(), "spreadsheet format must expose a Boolean descriptor");
    const std::string name(boolean->xml_name);
    const std::string boolean_format = "<" + name + ">false</" + name + ">";
    std::string format;
    for (const auto& property : properties) {
        const std::string property_name(property.xml_name);
        if (property.value_codec == ValueCodec::boolean) format += "<" + property_name + ">false</" + property_name + ">";
        else if (property.value_codec == ValueCodec::font)
            format += "<" + property_name + " kind=\"absolute\" faceName=\"Arial\" height=\"11\" bold=\"true\"/>";
        else if (property.value_codec == ValueCodec::color)
            format += "<" + property_name + " kind=\"absolute\" red=\"31\" green=\"127\" blue=\"223\"/>";
    }
    const auto wrap = [](std::string_view items) {
        return std::string("<Form id=\"1\" name=\"SpreadsheetFormats\" ordinaryFormVersion=\"2.1\"><ChildItems><SpreadsheetDocumentField id=\"2\" name=\"Sheet\"><Position/><Document>") +
            std::string(items) + "</Document></SpreadsheetDocumentField></ChildItems></Form>";
    };
    const auto items = "<DefaultFormat>" + format + "</DefaultFormat><DefaultColumnFormat>" + format +
        "</DefaultColumnFormat><Row index=\"2\"><Format>" + format + "</Format></Row>" +
        "<Column index=\"3\"><Format/></Column><Cell row=\"2\" column=\"3\"><Text>x</Text><Format>" + format + "</Format></Cell>";
    expect(validate_document(schema, wrap(items)) == 0, "XSD must accept named default, row, column and cell format properties with explicit false");
    expect(validate_document(schema, wrap("<Row index=\"1\"><Format><Picture standardName=\"PictureLib.Write\"/></Format></Row><Cell row=\"1\" column=\"1\"><Text>x</Text><Format><Picture empty=\"true\"/></Format></Cell>")) == 0,
        "XSD must support a named empty cell picture over a row picture");
    expect(validate_document(schema, wrap("<DefaultFormat><Picture empty=\"false\"/></DefaultFormat>")) != 0,
        "XSD must reject false for the format-only empty picture attribute");
    std::string extent_xml = wrap("");
    extent_xml.replace(extent_xml.find("<Document>"), 10, "<Document height=\"0\" width=\"0\">");
    expect(validate_document(schema, extent_xml) == 0, "XSD must accept explicit zero Spreadsheet Document dimensions");
    for (const auto& invalid : std::vector<std::string>{
        "<DefaultFormat><Unknown>1</Unknown></DefaultFormat>",
        "<DefaultFormat>" + boolean_format + boolean_format + "</DefaultFormat>",
        "<DefaultFormat raw=\"1\"/>", "<DefaultFormat/><DefaultFormat/>",
        "<DefaultFormat><HorizontalAlignment type=\"HorizontalAlign\" member=\"Invalid\"/></DefaultFormat>",
        "<DefaultFormat><HorizontalAlignment type=\"WrongType\" member=\"Left\"/></DefaultFormat>",
        "<Row index=\"0\"><Format/></Row>", "<Column index=\"4294967296\"><Format/></Column>",
        "<Row index=\"1\"/>", "<Column index=\"1\"><Format/><Format/></Column>",
        "<Row index=\"1\" raw=\"1\"><Format/></Row>",
        "<Column index=\"1\"><Format/></Column><Row index=\"1\"><Format/></Row>",
        "<Cell row=\"1\" column=\"1\"><Format/><Text>x</Text></Cell>",
        "<Cell row=\"1\" column=\"1\"><Text>x</Text><Format/><Format/></Cell>"})
        expect(validate_document(schema, wrap(invalid)) != 0, "XSD must reject unsupported and duplicate format properties, attributes, coordinates and order");
}

void test_owned_chart_schema(xmlNodePtr schema) {
    auto* type = schema_component(schema, "complexType", "OwnedChartType");
    expect(type != nullptr && direct_children(type, "attribute").empty(),
        "owned Chart aggregate must have no control identity attributes");
    auto* documentation = direct_child(direct_child(type, "annotation"), "documentation");
    expect(documentation != nullptr, "owned Chart aggregate must document its persistence role");
    xmlChar* content = xmlNodeGetContent(documentation);
    const std::string description = content == nullptr ? std::string{} : reinterpret_cast<const char*>(content);
    xmlFree(content);
    expect(description.find("ChartExtensionBase") != std::string::npos,
        "owned Chart schema annotation must identify its platform construction mechanism");

    const auto owned = sequence_elements(schema, sequence_for_type(schema, "OwnedChartType"));
    const auto control = sequence_elements(schema, sequence_for_type(schema, "ChartType"));
    std::vector<xmlNodePtr> expected;
    bool in_content = false;
    for (auto* element : control) {
        const auto name = attribute(element, "name");
        if (name == "Events") break;
        if (in_content && name != "BackColor") expected.push_back(element);
        if (name == "Position") in_content = true;
    }
    expect(in_content && !expected.empty() && owned.size() == expected.size(),
        "owned Chart must retain the complete shared Chart content except the owner BackColor alias");
    for (std::size_t index = 0; index < expected.size(); ++index)
        for (const auto name : {"name", "type", "minOccurs", "maxOccurs"})
            expect(attribute(owned[index], name) == attribute(expected[index], name),
                "owned Chart must preserve shared property order, types, and occurrence constraints");
    for (const auto name : {"DataPath", "Position", "Events", "ChildItems", "BackColor"})
        expect(std::ranges::none_of(owned, [&](xmlNodePtr element) { return attribute(element, "name") == name; }),
            "owned Chart must not introduce control surfaces or duplicate owner properties");
}

void test_event_surfaces(const Metamodel& metamodel, xmlNodePtr schema) {
    xmlNodePtr handler = schema_component(schema, "complexType", "EventHandlerType");
    expect(attribute(handler, "mixed") == "true", "event handler must support mixed content");
    xmlNodePtr action = direct_child_with_attribute(direct_child(handler, "choice"), "element", "name", "Action");
    expect_element_shape(action, "Action", "EventActionMetadataType", "", "");
    expect(attribute(direct_child(handler, "choice"), "minOccurs") == "0", "event action choice must be optional");
    xmlNodePtr metadata = schema_component(schema, "complexType", "EventActionMetadataType");
    const auto fields = direct_children(direct_child(metadata, "sequence"), "element");
    expect(fields.size() == 3 && attribute(fields[0], "name") == "Text" &&
           attribute(fields[1], "name") == "ToolTip" && attribute(fields[2], "name") == "Description",
        "event action metadata fields drift");
    xmlNodePtr id = direct_child_with_attribute(handler, "attribute", "name", "id");
    expect(attribute(id, "type") == "ObjectIdType", "event ID type drift");
    expect(attribute(id, "use") == "required", "event ID must be required");

    const auto expect_events = [&](std::string_view type_name, auto events) {
        const auto elements =
            direct_children(sequence_for_type(schema, type_name), "element");
        std::vector<EventDescriptor> available;
        for (const auto& event : events)
            if (event.persistence != PersistenceClass::unsupported_by_platform) available.push_back(event);
        expect(elements.size() == available.size(), "available event descriptor count drift");
        for (std::size_t index = 0; index < available.size(); ++index) {
            expect_element_shape(
                elements[index],
                available[index].xml_name,
                "EventHandlerType",
                "0",
                "1");
        }
    };

    expect_events("FormEventsType", metamodel.form_events());
    for (const auto& control : metamodel.controls()) {
        expect_events(
            std::string(control.public_name) + "EventsType",
            metamodel.events_for(control.kind));
    }
}

std::vector<std::string> child_refs(xmlNodePtr schema, std::string_view type_name) {
    xmlNodePtr type = schema_component(schema, "complexType", type_name);
    expect(type != nullptr, "child-items type must exist");
    xmlNodePtr choice = direct_child(type, "choice");
    expect(choice != nullptr, "child-items type must use a choice");
    std::vector<std::string> result;
    for (xmlNodePtr element : direct_children(choice, "element")) {
        result.push_back(attribute(element, "ref"));
    }
    return result;
}

void test_child_policy(const Metamodel& metamodel, xmlNodePtr schema) {
    std::vector<std::string> expected_controls;
    for (const auto& control : metamodel.controls()) {
        expected_controls.emplace_back(control.public_name);
    }
    expect(
        child_refs(schema, "ControlChildItemsType") == expected_controls,
        "control child choices must follow registry order");

    auto expected_panel_children = expected_controls;
    expected_panel_children.emplace_back("Page");
    expect(
        child_refs(schema, "PanelChildItemsType") == expected_panel_children,
        "Panel must allow Page and registered controls");

    std::size_t containers = 0;
    for (const auto& control : metamodel.controls()) {
        const std::string type_name = std::string(control.public_name) + "Type";
        const auto elements = sequence_elements(schema, sequence_for_type(schema, type_name));
        xmlNodePtr child_items = nullptr;
        for (xmlNodePtr element : elements) {
            if (attribute(element, "name") == "ChildItems") {
                child_items = element;
            }
        }
        if (control.child_policy == ChildPolicy::forbidden) {
            expect(child_items == nullptr, "leaf control must not expose ChildItems");
            continue;
        }
        ++containers;
        expect(child_items != nullptr, "container control must expose ChildItems");
        const std::string expected_type =
            control.child_policy == ChildPolicy::ordered_controls_and_pages
                ? "PanelChildItemsType"
                : "ControlChildItemsType";
        expect(attribute(child_items, "type") == expected_type, "child policy type drift");
    }
    expect(containers == 3, "Panel, UsualGroup and SpreadsheetDocumentField may contain children");
}

void expect_palette_properties(
    xmlNodePtr properties,
    std::span<const PropertyDescriptor> descriptors
) {
    const auto nodes = direct_children(properties, "Property");
    expect(nodes.size() == descriptors.size(), "palette property count drift");
    for (std::size_t index = 0; index < descriptors.size(); ++index) {
        const auto& descriptor = descriptors[index];
        expect(attribute(nodes[index], "name") == descriptor.xml_name, "palette property drift");
        expect(
            attribute(nodes[index], "apiName") == descriptor.api_name,
            "palette property API annotation drift");
        expect(
            attribute(nodes[index], "russianName") == as_utf8(descriptor.russian_name),
            "palette property Russian annotation drift");
        expect(
            attribute(nodes[index], "russianType") == as_utf8(descriptor.platform_type),
            "palette property Russian type drift");
        expect(
            attribute(nodes[index], "valueCodec") ==
                oof::model::metamodel::value_codec_name(descriptor.value_codec),
            "palette property value-codec drift");
        expect(attribute(nodes[index], "surface") ==
                   (descriptor.surface == oof::model::metamodel::PropertySurface::panel_placement ? "panelPlacement" : ""),
               "palette must identify properties represented by Position");
        expect(attribute(nodes[index], "designerOnly") == (descriptor.designer_only ? "true" : ""),
               "palette must retain the descriptor designer-only facet");
        expect(attribute(nodes[index], "available") ==
                   (descriptor.persistence == oof::model::metamodel::PersistenceClass::unsupported_by_platform ? "false" : ""),
               "palette must identify properties unavailable on ordinary-form owners");
    }
}

void expect_palette_events(
    xmlNodePtr events,
    std::span<const EventDescriptor> descriptors
) {
    const auto nodes = direct_children(events, "Event");
    expect(nodes.size() == descriptors.size(), "palette event count drift");
    for (std::size_t index = 0; index < descriptors.size(); ++index) {
        const auto& descriptor = descriptors[index];
        expect(attribute(nodes[index], "name") == descriptor.xml_name, "palette event drift");
        expect(
            attribute(nodes[index], "apiName") == descriptor.api_name,
            "palette event API annotation drift");
        expect(
            attribute(nodes[index], "russianName") == as_utf8(descriptor.russian_name),
            "palette event Russian annotation drift");
        expect(attribute(nodes[index], "available") ==
                   (descriptor.persistence == PersistenceClass::unsupported_by_platform ? "false" : ""),
            "palette must identify events unavailable on target ordinary-form owners");
        std::string extension_names;
        for (const auto kind : descriptor.extension_kinds) {
            const auto extension = std::ranges::find(oof::model::metamodel::form_extensions, kind,
                &oof::model::metamodel::FormExtensionDescriptor::kind);
            expect(extension != oof::model::metamodel::form_extensions.end(), "event extension must be registered");
            if (!extension_names.empty()) extension_names += ' ';
            extension_names += extension->xml_name;
        }
        expect(attribute(nodes[index], "formExtensions") == extension_names &&
                attribute(nodes[index], "formExtension").empty(),
            "palette must list every registered extension scope for form events");
    }
}

void test_palette(const Metamodel& metamodel, xmlNodePtr schema) {
    xmlNodePtr annotation = direct_child(schema, "annotation");
    xmlNodePtr appinfo = direct_child(annotation, "appinfo");
    xmlNodePtr palette = direct_child(appinfo, "Palette");
    expect(palette != nullptr, "palette appinfo must exist");
    const auto fonts = direct_children(direct_child(palette, "NamedFonts"), "Font");
    const auto descriptors = oof::model::metamodel::named_fonts();
    expect(fonts.size() == descriptors.size() && fonts.size() == 15,
        "palette must expose all fifteen standard Font names");
    for (std::size_t index = 0; index < fonts.size(); ++index) {
        const auto& descriptor = descriptors[index];
        const std::string localized(reinterpret_cast<const char*>(descriptor.russian_name.data()), descriptor.russian_name.size());
        expect(attribute(fonts[index], "name") == descriptor.name && attribute(fonts[index], "russianName") == localized,
            "palette standard Font names must use the shared English and Russian descriptors");
        expect(attribute(fonts[index], "storageId").empty(), "public Font palette must not expose codec indices");
    }

    expect(
        attribute(palette, "ordinaryFormVersion") == "2.1",
        "palette version must be 2.1");
    expect(attribute(palette, "targetVersion") == metamodel.coverage().target_platform_version,
           "palette availability must be bound to the verified target version");

    xmlNodePtr form = direct_child(palette, "Form");
    expect_palette_properties(direct_child(form, "Properties"), metamodel.form_properties());
    expect_palette_events(direct_child(form, "Events"), metamodel.form_events());

    const auto spreadsheet_format = direct_child_with_attribute(palette, "NamedConcept", "name", "SpreadsheetDocumentFormat");
    expect(spreadsheet_format != nullptr && attribute(spreadsheet_format, "russianName") == "ФорматЯчейкиТабличногоДокумента",
        "Palette must expose the named spreadsheet format concept and Russian metadata");
    expect_palette_properties(direct_child(spreadsheet_format, "Properties"), oof::model::metamodel::spreadsheet_format_properties());
    xmlNodePtr summary = direct_child_with_attribute(palette, "NamedConcept", "name", "ChartSummarySeries");
    expect(summary != nullptr && attribute(summary, "apiName") == "SummarySeries" &&
        attribute(summary, "russianName") == "СводнаяСерия" &&
        attribute(summary, "evidenceRefs").find("ev_418fc1414bc745bbbb90a22694e5cae1") != std::string::npos,
        "SummarySeries palette must retain named API provenance");
    const auto summary_properties = direct_children(direct_child(summary, "Properties"), "Property");
    expect(summary_properties.size() == oof::model::metamodel::chart_series_property_descriptors().size(), "SummarySeries Palette covers the common full contract");
    std::size_t summary_index = 0;
    for (const auto& field : oof::model::metamodel::chart_series_property_descriptors()) {
        expect(attribute(summary_properties[summary_index], "name") == field.name && attribute(summary_properties[summary_index], "apiName") == field.name, "SummarySeries Palette retains named API properties");
        ++summary_index;
    }
    expect(attribute(summary, "russianType") == "СерияДиаграммы" && attribute(summary, "source") == "Chart.SummarySeries", "SummarySeries Palette retains type and owner provenance");
    const auto ordinary = direct_child_with_attribute(palette, "NamedConcept", "name", "ChartSeries");
    const auto ordinary_priority = direct_child_with_attribute(direct_child(ordinary, "Properties"), "Property", "name", "ColorPriority");
    const auto summary_priority = direct_child_with_attribute(direct_child(summary, "Properties"), "Property", "name", "ColorPriority");
    expect(attribute(ordinary_priority, "persistence") == "runtime-only" && attribute(summary_priority, "persistence") == "persisted-editable", "ColorPriority Palette metadata distinguishes actual owner persistence");
    xmlNodePtr table_column = direct_child_with_attribute(palette, "NamedConcept", "name", "TableColumn");
    xmlNodePtr column_properties = direct_child(table_column, "Properties");
    xmlNodePtr column_width = direct_child_with_attribute(column_properties, "Property", "name", "Width");
    xmlNodePtr column_font = direct_child_with_attribute(column_properties, "Property", "name", "TextFont");
    xmlNodePtr column_type = direct_child_with_attribute(column_properties, "Property", "name", "ValueType");
    expect(column_type != nullptr && attribute(column_type, "source") == "storedTypeDescriptor" &&
        attribute(column_type, "apiName").empty(),
        "Column ValueType palette must identify a stored type descriptor without inventing an API property");
    expect(column_width != nullptr && attribute(column_width, "russianName") == "Ширина" &&
        attribute(column_width, "russianType") == "Число" && attribute(column_width, "unit") == "form",
        "column width palette must declare layout units and its Russian platform name");
    expect(column_font != nullptr && attribute(column_font, "russianName") == "ШрифтТекста" &&
        attribute(column_font, "russianType") == "Шрифт", "column font palette must declare the platform name and type");
    const auto edit_mode = direct_child_with_attribute(column_properties, "Property", "name", "EditMode");
    expect(edit_mode && attribute(edit_mode, "apiName") == "EditMode" &&
        attribute(edit_mode, "russianName") == "РежимРедактирования" &&
        attribute(edit_mode, "russianType") == "РежимРедактированияКолонки",
        "column edit mode must retain its own platform enumeration type");
    const auto editor = direct_child_with_attribute(palette, "NamedConcept", "name", "TableColumnControl");
    const auto editor_properties = direct_child(editor, "Properties");
    const auto editor_fields = direct_children(editor_properties, "Property");
    constexpr std::array other_editor_fields{"Type", "ValueType", "Caption", "TitleLocation", "ThreeState", "UseNumericValue"};
    expect(editor_fields.size() == oof::model::metamodel::table_column_input_properties.size() + other_editor_fields.size(),
        "editor palette must describe the shared InputField editor contract and its other named fields");
    for (const auto name : other_editor_fields)
        expect(std::ranges::count_if(editor_fields, [&](xmlNodePtr property) { return attribute(property, "name") == name; }) == 1,
            "editor palette must expose each named editor field exactly once");
    const auto editor_border = direct_child_with_attribute(editor_properties, "Property", "name", "BorderColor");
    expect(editor_border && attribute(editor_border, "valueCodec") == "color",
        "editor palette must retain the shared BorderColor descriptor");
    const auto editor_font = direct_child_with_attribute(editor_properties, "Property", "name", "Font");
    expect(editor_font && attribute(editor_font, "valueCodec") == "font",
        "editor palette must expose the typed InputField Font descriptor");
    const auto editor_tool_tip = direct_child_with_attribute(editor_properties, "Property", "name", "ToolTip");
    expect(editor_tool_tip && attribute(editor_tool_tip, "valueCodec") == "localized-text" &&
               std::ranges::count_if(editor_fields, [&](xmlNodePtr property) {
                   return attribute(property, "name") == "ToolTip";
               }) == 1,
        "editor palette must expose one shared localized ToolTip descriptor");
    for (const auto name : oof::model::metamodel::table_column_input_boolean_properties) {
        const auto* descriptor = metamodel.property(oof::model::ControlKind::input_field, name);
        const auto property = direct_child_with_attribute(editor_properties, "Property", "name", name);
        expect(property && attribute(property, "apiName") == name &&
            attribute(property, "russianName") == as_utf8(descriptor->russian_name) &&
            attribute(property, "russianType") == "Булево" && attribute(property, "valueCodec") == "boolean",
            "editor palette must reuse InputField platform property descriptors");
    }
    xmlNodePtr command_button = direct_child_with_attribute(palette, "NamedConcept", "name", "CommandBarButton");
    xmlNodePtr command_button_properties = direct_child(command_button, "Properties");
    const auto command_properties = direct_children(command_button_properties, "Property");
    auto variant_property = std::find_if(command_properties.begin(), command_properties.end(), [](xmlNodePtr property) {
        return attribute(property, "name") == "ClientInterfaceVariant";
    });
    auto representation_property = std::find_if(command_properties.begin(), command_properties.end(), [](xmlNodePtr property) {
        return attribute(property, "name") == "Representation";
    });
    auto shortcut_property = std::find_if(command_properties.begin(), command_properties.end(), [](xmlNodePtr property) {
        return attribute(property, "name") == "Shortcut";
    });
    expect(variant_property != command_properties.end() && representation_property < variant_property && variant_property < shortcut_property &&
               attribute(*variant_property, "russianName") == "ВариантИнтерфейсаКлиентскогоПриложения" &&
               attribute(*variant_property, "source") == "IClientInterfaceForCommand",
        "palette must place the technical client interface variant between Representation and Shortcut with its source annotation");

    xmlNodePtr control_extension = direct_child_with_attribute(
        palette,
        "SharedProperties",
        "surface",
        "controlExtension");
    xmlNodePtr panel_placement = direct_child_with_attribute(
        palette,
        "SharedProperties",
        "surface",
        "panelPlacement");
    expect_palette_properties(
        control_extension,
        metamodel.control_extension_properties());
    expect_palette_properties(
        panel_placement,
        metamodel.panel_placement_properties());

    xmlNodePtr controls = direct_child(palette, "Controls");
    const auto control_nodes = direct_children(controls, "Control");
    expect(control_nodes.size() == 26, "palette must contain 26 controls");
    for (std::size_t index = 0; index < metamodel.controls().size(); ++index) {
        const auto& descriptor = metamodel.controls()[index];
        xmlNodePtr control = control_nodes[index];
        expect(attribute(control, "name") == descriptor.public_name, "palette control drift");
        expect(
            attribute(control, "apiName") == descriptor.api_name,
            "palette control API annotation drift");
        expect(
            attribute(control, "russianName") == as_utf8(descriptor.russian_name),
            "palette control Russian annotation drift");
        std::string_view expected_children;
        switch (descriptor.child_policy) {
            case ChildPolicy::forbidden:
                expected_children = "none";
                break;
            case ChildPolicy::ordered_controls:
                expected_children = "controls";
                break;
            case ChildPolicy::ordered_controls_and_pages:
                expected_children = "controlsAndPages";
                break;
        }
        expect(
            attribute(control, "children") == expected_children,
            "palette control child-policy drift");
        expect_palette_properties(
            direct_child(control, "Properties"),
            metamodel.properties_for(descriptor.kind));
        expect_palette_events(
            direct_child(control, "Events"),
            metamodel.events_for(descriptor.kind));
    }
    xmlNodePtr standard_pictures = direct_child(palette, "StandardPictures");
    const auto standard_picture_nodes = direct_children(standard_pictures, "Picture");
    const auto standard_picture_descriptors = oof::model::metamodel::standard_picture_descriptors();
    expect(standard_picture_nodes.size() == standard_picture_descriptors.size(),
        "palette must expose every canonical standard picture descriptor");
    for (std::size_t index = 0; index < standard_picture_nodes.size(); ++index) {
        expect(attribute(standard_picture_nodes[index], "name") == standard_picture_descriptors[index].runtime_name,
            "standard picture palette order and names must match the descriptor registry");
        expect(attribute(standard_picture_nodes[index], "russianName") ==
                   as_utf8(standard_picture_descriptors[index].russian_name),
            "standard picture Russian annotations must match the descriptor registry");
    }
}

void test_runtime_form_properties_are_not_xml(
    const Metamodel& metamodel,
    xmlNodePtr schema,
    xmlSchemaPtr compiled_schema
) {
    const auto elements = direct_children(sequence_for_type(schema, "FormType"), "element");
    for (const auto& property : metamodel.form_properties()) {
        if (property.persistence != PersistenceClass::runtime_only) continue;
        expect(std::ranges::none_of(elements, [&property](xmlNodePtr element) {
            return attribute(element, "name") == property.xml_name;
        }), "runtime-only Form property must not have a public XSD element");
        const std::string xml = "<Form id=\"1\" name=\"Runtime\" ordinaryFormVersion=\"2.1\"><" +
            std::string(property.xml_name) + "/></Form>";
        expect(validate_document(compiled_schema, xml) != 0,
            "runtime-only Form property must fail public XSD validation");
    }
    const auto* unique_key = metamodel.form_property("UniqueKey");
    const auto* choice_initial = metamodel.form_property("ChoiceInitialValue");
    expect(unique_key && choice_initial &&
        unique_key->value_codec == ValueCodec::runtime_value &&
        choice_initial->value_codec == ValueCodec::runtime_value,
        "runtime form codec descriptors remain available to Palette metadata");
}

void test_standard_menu_command_schema(xmlNodePtr schema) {
    std::vector<std::string> expected;
    for (const auto& command : oof::model::metamodel::standard_menu_commands)
        expected.emplace_back(command.public_name);
    expect(enumeration_values(schema, "StandardMenuCommandType") == expected,
        "StandardMenuCommandType must be generated from the shared command descriptor registry");
    for (const auto& command : oof::model::metamodel::standard_menu_commands) {
        expect(oof::model::metamodel::find_standard_menu_command(command.kind) == &command,
            "registered standard menu commands must resolve to their shared descriptors");
    }
}

void test_forbidden_vocabulary(const GeneratedSchemas& schemas) {
    std::string generated = lowercase(schemas.ordinary_form_xsd + schemas.ordinary_form_palette_xsd);
    // These platform-derived names contain the letters "raw".
    for (const std::string_view name : {"drawing", "drawgridmode", "graphicalschemagriddrawmodetype"})
        for (auto position = generated.find(name); position != std::string::npos; position = generated.find(name, position + 1))
            generated.replace(position, name.size(), "named");
    constexpr std::array forbidden{
        "objectmodel",
        "liststream",
        "bracketstream",
        "formbin",
        "logicalstream",
        "rawbracket",
        "platformrecords",
        "raw",
        "profile",
        "slot",
        "platform",
        "list-stream",
        "field kind=",
        "<xs:any ",
        "<xs:any>",
        "<xs:any/",
        "<xs:anyattribute",
        "xs:anytype",
        "2.0",
    };
    for (std::string_view word : forbidden) {
        expect(generated.find(word) == std::string::npos, "forbidden schema vocabulary");
    }
}

void test_document_instances(xmlSchemaPtr schema) {
    constexpr std::string_view complete_document = R"XML(
<Form id="1" name="Main" ordinaryFormVersion="2.1">
  <Events>
    <OnOpen id="7">OnOpen</OnOpen>
  </Events>
  <Attributes>
    <Attribute id="2" name="Value">
      <TypeDomain/>
      <Main>true</Main>
      <StoredData>false</StoredData>
    </Attribute>
  </Attributes>
  <Commands>
    <Command id="3" name="Run" handler="Run">
      <Title><Item language="en">Run</Item></Title>
      <ChangesData>true</ChangesData>
      <Picture>4</Picture>
    </Command>
  </Commands>
  <PictureAssets>
    <PictureAsset id="4" relativePath="Items/Icon/Picture.gif" format="gif"/>
  </PictureAssets>
  <ChildItems>
    <Button id="5" name="RunButton">
      <DataPath attributeId="2"><Member>Nested</Member></DataPath>
      <AutoContextMenu>true</AutoContextMenu>
      <Position>
        <Bindings>
          <AnchorBinding coordinate="left" targetCoordinate="left" offset="0"/>
          <DimensionBinding dimension="width" value="120"/>
        </Bindings>
      </Position>
      <Caption>Run</Caption>
      <Events><Click id="6">Run</Click></Events>
    </Button>
  </ChildItems>
</Form>
)XML";
    expect(
        validate_document(schema, complete_document) == 0,
        "full current public document package must validate");

    constexpr std::string_view mixed_table_editors = R"XML(
<Form id="1" name="RowsForm" ordinaryFormVersion="2.1">
  <Attributes><Attribute id="2" name="Rows"><TypeDomain><Entry term="valueTable"/></TypeDomain></Attribute></Attributes>
  <ChildItems><Table id="3" name="Rows"><DataPath attributeId="2"/><Position/><Columns>
    <Column name="Code"><DataPath>Code</DataPath><Header><Item language="en">Code</Item></Header><Control type="InputField"><ValueType><Entry term="date" date="true" time="false"/></ValueType></Control></Column>
    <Column name="Choice"><DataPath>Code</DataPath><Header><Item language="en">Choice</Item></Header><Control type="ChoiceField"><Enabled>true</Enabled><ToolTip/></Control></Column>
    <Column name="Checked"><DataPath>Active</DataPath><Header><Item language="en">Checked</Item></Header><Control type="CheckBox"><Enabled>true</Enabled><Caption/><ToolTip/><Font kind="automatic"/></Control></Column>
  </Columns></Table></ChildItems>
</Form>)XML";
    expect(validate_document(schema, mixed_table_editors) == 0,
        "generated schema must validate a named Table with all three typed default editors");
    std::string unknown_table_editor(mixed_table_editors);
    const auto editor_type_pos = unknown_table_editor.find("type=\"CheckBox\"");
    unknown_table_editor.replace(editor_type_pos, std::string("type=\"CheckBox\"").size(),
        "type=\"PictureDecoration\"");
    expect(validate_document(schema, unknown_table_editor) != 0,
        "generated schema must reject an editor kind outside its named enumeration");

    constexpr std::string_view panel_page = R"XML(
<Form id="1" name="Main" ordinaryFormVersion="2.1">
  <ChildItems>
    <Page name="RootPage">
      <Position><Top>2</Top><Height>80</Height><Left>1</Left><Width>120</Width><Bindings><DimensionBinding dimension="width" value="120"/></Bindings></Position>
    </Page>
    <Panel id="2" name="Pages">
      <Position/>
      <ChildItems>
        <Page name="MainPage">
          <Title><Item language="en">Main</Item></Title>
          <Position><Top>4</Top><Height>60</Height><Left>3</Left><Width>90</Width></Position>
        </Page>
      </ChildItems>
    </Panel>
  </ChildItems>
</Form>
)XML";
    expect(
        validate_document(schema, panel_page) == 0,
        "Panel must accept Page with localized Title");

    expect(
        validate_document(
            schema,
            "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\">"
            "<Events><OnOpen>OnOpen</OnOpen></Events></Form>") != 0,
        "event handler without ObjectId must be rejected");
    expect(
        validate_document(
            schema,
            "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\">"
            "<ChildItems><Page name=\"RootPage\"/></ChildItems></Form>") == 0,
        "Form root must accept Page");
    expect(
        validate_document(
            schema,
            "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\"><ChildItems>"
            "<Page id=\"2\" name=\"RootPage\"/></ChildItems></Form>") != 0,
        "Page id must be rejected by the public schema");
}

void test_value_list_schema(const GeneratedSchemas& schemas, xmlSchemaPtr schema) {
    const auto document = [](std::string_view value) {
        return std::string(R"XML(<Form id="1" name="List" ordinaryFormVersion="2.1"><Attributes><Attribute id="10" name="Number"><TypeDomain><Entry term="numeric" length="12" precision="3"/></TypeDomain></Attribute></Attributes><ChildItems><InputField id="2" name="Input"><DataPath attributeId="10"/><Position/><MaxValue>)XML") +
            std::string(value) + "</MaxValue><MinValue>" + std::string(value) +
            R"XML(</MinValue></InputField><Chart id="3" name="Chart"><Position/><Series><ChartSeries id="2"><Text/><Color kind="automatic"/><Marker type="ChartMarkerType" member="Auto"/><Value>)XML" +
            std::string(value) + "</Value><Details>" + std::string(value) + "</Details></ChartSeries></Series><Points/><Values/></Chart></ChildItems></Form>";
    };
    for (const auto value : {
        R"XML(<ValueList/>)XML",
        R"XML(<ValueList><Items><Item id="0"><Value><String>Первый</String></Value></Item><Item id="1"><Value><Number>42.5</Number></Value></Item><Item id="2"><Value><Boolean>true</Boolean></Value></Item></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="1"><Value><Number>42.5</Number></Value></Item><Item id="2"><Value><Boolean>true</Boolean></Value></Item></Items></ValueList>)XML",
        R"XML(<ValueList lastAssignedId="2"/>)XML",
        R"XML(<ValueList><Items><Item id="3"><Value><String>Inserted</String></Value></Item><Item id="1"><Value><Number>1</Number></Value></Item><Item id="2"><Value><Number>2</Number></Value></Item></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="2"><Value><Number>2</Number></Value></Item><Item id="0"><Value><Number>0</Number></Value></Item><Item id="1"><Value><Number>1</Number></Value></Item></Items></ValueList>)XML",
        R"XML(<ValueList><ValueType><Entry term="numeric" length="12" precision="3"/></ValueType><Items><Item id="0"><Value><Number>-1.25</Number></Value></Item></Items></ValueList>)XML",
        R"XML(<ValueList><ValueType><Entry term="numeric" length="12" precision="3"/></ValueType><AvailableValues><ValueList><Items><Item id="0"><Value><Number>10</Number></Value></Item></Items></ValueList></AvailableValues><Items><Item id="0"><Value><Number>10</Number></Value></Item></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="0"><Value><String>x</String></Value><Presentation><FormattedString formatted="true"><Value><String>До &lt;img 0:448d6f55-d885-496c-870d-d1bd78374745/&gt; после</String></Value></FormattedString></Presentation><Check>true</Check></Item></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="0"><Value><String>x</String></Value><Picture standardName="PictureLib.CloneListItem"/></Item></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="0"><Value><String>x</String></Value><Picture commonPicture="11111111-2222-4333-8444-555555555555"/></Item></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="0"><Value><Array><Item><Structure><Field name="Nested"><String>Значение</String></Field></Structure></Item></Array></Value><Presentation><String>Представление</String></Presentation><Check>true</Check></Item></Items></ValueList>)XML",
        R"XML(<ValueList><ValueType><Entry term="string" length="30"/></ValueType><AvailableValues><ValueList/></AvailableValues></ValueList>)XML"})
        expect(validate_document(schema, document(value)) == 0, "ValueList schema must cover twelve native-shaped variants on both property families");
    for (const auto value : {
        R"XML(<ValueList lastAssignedId="-1"/>)XML",
        R"XML(<ValueList lastAssignedId="9223372036854775808"/>)XML",
        R"XML(<ValueList><Items><Item><Value><String>x</String></Value></Item></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="9223372036854775808"><Value><String>x</String></Value></Item></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="0"/></Items></ValueList>)XML",
        R"XML(<ValueList><Items><Item id="0"><Value><Number>1</Number></Value><Presentation><Number>2</Number></Presentation></Item></Items></ValueList>)XML",
        R"XML(<ValueList><AvailableValues><ValueList/><ValueList/></AvailableValues></ValueList>)XML",
        R"XML(<ValueList><AvailableValues><Undefined>undefined</Undefined></AvailableValues></ValueList>)XML",
        R"XML(<ValueList><Items/><ValueType/></ValueList>)XML",
        R"XML(<ValueList unknownSlot2="0"/>)XML"})
        expect(validate_document(schema, document(value)) != 0, "ValueList XSD must reject malformed IDs, wrappers and unnamed implementation slots");
    std::string formatted_schema = schemas.ordinary_form_xsd;
    const auto end = formatted_schema.rfind("</xs:schema>");
    expect(end != std::string::npos, "generated schema must have its named closing element");
    formatted_schema.insert(end, R"XML(<xs:element name="FormattedFixture" type="FormattedStringValueType"/>)XML");
    Schema compiled = compile_schema(formatted_schema, "FormattedFixture.xsd");
    expect(compiled != nullptr, "existing formatted-string type must compile with both value alternatives");
    for (const auto value : {
        R"XML(<FormattedFixture formatted="true"><Value><String/></Value></FormattedFixture>)XML",
        R"XML(<FormattedFixture formatted="false"><Value/></FormattedFixture>)XML",
        R"XML(<FormattedFixture formatted="true"><Value><Item language="ru">Текст</Item><Item language="en">Text</Item></Value></FormattedFixture>)XML"})
        expect(validate_document(compiled.get(), value) == 0, "plain and legacy localized FormattedString XML must remain structurally distinct and valid");
    expect(validate_document(compiled.get(), R"XML(<FormattedFixture formatted="true"><Value><String>x</String><Item language="ru">y</Item></Value></FormattedFixture>)XML") != 0,
        "formatted Value cannot combine plain String and localized Item alternatives");
}

void test_recursive_typed_value_schema(xmlSchemaPtr schema) {
    const auto document = [](std::string_view value) {
        return std::string(R"XML(<Form id="1" name="Typed" ordinaryFormVersion="2.1"><Attributes><Attribute id="10" name="Number"><TypeDomain><Entry term="numeric" length="12" precision="3"/></TypeDomain></Attribute></Attributes><ChildItems><InputField id="2" name="Input"><DataPath attributeId="10"/><Position/><MaxValue>)XML") +
            std::string(value) + "</MaxValue><MinValue>" + std::string(value) +
            R"XML(</MinValue></InputField><Chart id="3" name="Chart"><Position/><Series><ChartSeries id="2"><Text/><Color kind="automatic"/><Marker type="ChartMarkerType" member="Auto"/></ChartSeries></Series><Points><ChartPoint id="1"><Text/><Color kind="automatic"/></ChartPoint></Points><Values><ChartValue seriesRef="2" pointRef="1">)XML" +
            std::string(value) + "<Details>" + std::string(value) + "</Details></ChartValue></Values></Chart></ChildItems></Form>";
    };
    for (const auto value : {
        R"XML(<Color kind="absolute" red="23" green="67" blue="101"/>)XML",
        R"XML(<Color kind="styleReference" styleName="WebColors.Red"/>)XML",
        R"XML(<Font kind="absolute" faceName="Arial" height="13" bold="true"/>)XML",
        R"XML(<Border kind="absolute" borderType="Double" width="2"/>)XML",
        R"XML(<TypeDescription><Entry term="numeric" length="12" precision="3"/><Entry term="string" length="40"/></TypeDescription>)XML",
        R"XML(<Array><Item><String>Первый</String></Item><Item><Number>1.25</Number></Item></Array>)XML",
        R"XML(<FixedArray><Item><Array/></Item></FixedArray>)XML",
        R"XML(<Structure><Field name="Заголовок"><Array><Item><Boolean>true</Boolean></Item></Array></Field></Structure>)XML",
        R"XML(<FixedStructure><Field name="Ключ"><Null/></Field></FixedStructure>)XML",
        R"XML(<Map><Entry><Key><Number>17</Number></Key><Value><Array/></Value></Entry></Map>)XML",
        R"XML(<FixedMap><Entry><Key><String>Ключ</String></Key><Value><FixedStructure/></Value></Entry></FixedMap>)XML",
        R"XML(<Array><Item><FixedMap><Entry><Key><UUID>00112233-4455-6677-8899-aabbccddeeff</UUID></Key><Value><Type>String</Type></Value></Entry></FixedMap></Item></Array>)XML"}) {
        expect(validate_document(schema, document(value)) == 0,
            "Input bounds, direct Chart values and Details must share the recursive TypedValueGroup");
    }
    for (const auto value : {
        R"XML(<Array><Item/></Array>)XML",
        R"XML(<Array><Item><String>x</String><Number>1</Number></Item></Array>)XML",
        R"XML(<Structure><Field><String>x</String></Field></Structure>)XML",
        R"XML(<Map><Entry><Key><String>x</String></Key></Entry></Map>)XML",
        R"XML(<Map><Entry><Value><String>x</String></Value><Key><String>y</String></Key></Entry></Map>)XML",
        R"XML(<Map><Entry><Key><Number>1</Number></Key><Value><String>x</String><String>y</String></Value></Entry></Map>)XML",
        R"XML(<Array><Item><ControlRef>2</ControlRef></Item></Array>)XML",
        R"XML(<ValueList><Items><Item id="0"/></Items></ValueList>)XML"}) {
        expect(validate_document(schema, document(value)) != 0,
            "typed schema must reject malformed pairs and wrappers, references and incomplete ValueList");
    }
}

void test_schema_structure_coverage_does_not_imply_codec_coverage(
    const Metamodel& metamodel,
    xmlSchemaPtr schema
) {
    expect(
        validate_document(
            schema,
            "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\"/>") == 0,
        "version 2.1 root must validate");
    expect(
        validate_document(
            schema,
            "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.0\"/>") != 0,
        "version 2.0 must be rejected");
    expect(
        validate_document(schema, "<Form id=\"1\" name=\"Main\"/>") != 0,
        "ordinaryFormVersion must be required");
    expect(
        validate_document(schema, "<Form name=\"Main\" ordinaryFormVersion=\"2.1\"/>") != 0,
        "Form ObjectId must be required");
    expect(
        validate_document(schema, "<Form id=\"1\" ordinaryFormVersion=\"2.1\"/>") != 0,
        "Form name must be required");
    expect(
        !metamodel.coverage().release_ready &&
            metamodel.coverage().unclassified_value_codecs != 0,
        "schema structure coverage must not imply codec release readiness");

    const auto unclassified = std::ranges::find_if(
        metamodel.form_properties(),
        [](const PropertyDescriptor& descriptor) {
            return descriptor.value_codec == ValueCodec::unclassified;
        });
    expect(
        unclassified != metamodel.form_properties().end(),
        "current form metamodel must exercise the rejecting value type");

    const std::string prefix =
        "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\"><" +
        std::string(unclassified->xml_name);
    const std::string value_instance =
        prefix + ">value</" + std::string(unclassified->xml_name) + "></Form>";
    const std::string empty_instance = prefix + "/></Form>";
    expect(
        validate_document(schema, value_instance) != 0,
        "unclassified text values must be rejected");
    expect(
        validate_document(schema, empty_instance) != 0,
        "unclassified empty values must be rejected");

    const auto boolean_property = std::ranges::find_if(
        metamodel.form_properties(),
        [](const PropertyDescriptor& descriptor) {
            return descriptor.value_codec == ValueCodec::boolean;
        });
    expect(
        boolean_property != metamodel.form_properties().end(),
        "current form metamodel must contain a Boolean property");
    const std::string valid_instance =
        "<Form id=\"1\" name=\"Main\" ordinaryFormVersion=\"2.1\"><" +
        std::string(boolean_property->xml_name) + ">true</" +
        std::string(boolean_property->xml_name) + "></Form>";
    expect(
        validate_document(schema, valid_instance) == 0,
        "classified Boolean value must validate");
}

void test_form_designer_grid_schema(xmlNodePtr form_schema, xmlSchemaPtr schema, xmlNodePtr palette_schema) {
    constexpr std::array names{"EnableGrid", "EnableLevelLines", "GridStepHor", "GridStepVer"};
    const auto elements = direct_children(sequence_for_type(form_schema, "FormType"), "element");
    const auto form_palette = direct_child(direct_child(direct_child(direct_child(palette_schema,
        "annotation"), "appinfo"), "Palette"), "Form");
    const auto palette = direct_children(direct_child(form_palette, "Properties"), "Property");
    for (std::size_t index = 0; index < names.size(); ++index) {
        const auto element = std::ranges::find_if(elements, [&](const auto node) {
            return attribute(node, "name") == names[index];
        });
        expect(element != elements.end(), "XSD должна содержать именованный параметр редактора");
        expect_element_shape(*element, names[index], index < 2 ? "xs:boolean" : "xs:long", "0", "1");
        const auto property = std::ranges::find_if(palette, [&](const auto node) {
            return attribute(node, "name") == names[index];
        });
        expect(property != palette.end() && attribute(*property, "designerOnly") == "true",
            "Палитра должна отмечать параметры редактора как designerOnly");
    }
    const std::string prefix = "<Form id=\"1\" name=\"Grid\" ordinaryFormVersion=\"2.1\">";
    expect(validate_document(schema, prefix +
               "<EnableGrid>true</EnableGrid><EnableLevelLines>false</EnableLevelLines>"
               "<GridStepHor>-9223372036854775808</GridStepHor><GridStepVer>9223372036854775807</GridStepVer></Form>") == 0,
        "XSD должна принимать два Булево и полный диапазон int64");
    for (const auto contents : {"<EnableGrid>2</EnableGrid>", "<EnableLevelLines>value</EnableLevelLines>",
             "<GridStepHor>1.5</GridStepHor>", "<GridStepVer>9223372036854775808</GridStepVer>",
             "<UnknownGridSetting>true</UnknownGridSetting>", "<EnableGrid>true</EnableGrid><EnableGrid>false</EnableGrid>"})
        expect(validate_document(schema, prefix + contents + "</Form>") != 0,
            "XSD должна отклонять неверные типы, переполнение, неизвестные и повторные параметры");
}

void test_automatic_buttons_schema(xmlSchemaPtr schema) {
    const auto wrap = [](std::string_view buttons) {
        return std::string(R"XML(<Form id="1" name="AutomaticButtons" ordinaryFormVersion="2.1"><ChildItems><CommandBar id="2" name="Tools"><Position/>)XML") +
            std::string(buttons) + "</CommandBar></ChildItems></Form>";
    };
    for (const auto buttons : {
        R"XML(<Buttons autoFill="true"/>)XML",
        R"XML(<Buttons><AutomaticButtons><Placement><AfterLastButton/></Placement></AutomaticButtons></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><ButtonRef name="First"/></AutomaticButtons><CommandBarButton name="First" type="Separator"/></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><Placement><BeforeButton name="First"/></Placement><ButtonRef name="First"/></AutomaticButtons><CommandBarButton name="First" type="Separator"><AutomaticInsertionLocks>0</AutomaticInsertionLocks></CommandBarButton></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Separator"><AutomaticInsertionLocks>2</AutomaticInsertionLocks></CommandBarButton></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Separator"><AutomaticInsertionLocks>18446744073709551615</AutomaticInsertionLocks></CommandBarButton></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="More" type="Submenu"><Buttons autoFill="true"><AutomaticButtons><Placement><AfterLastButton/></Placement></AutomaticButtons></Buttons></CommandBarButton></Buttons>)XML"})
        expect(validate_document(schema, wrap(buttons)) == 0, "XSD must expose named automatic placement, membership and uint64 insertion lock state");
    for (const auto buttons : {
        R"XML(<Buttons><AutomaticButtons/><AutomaticButtons/></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Separator"/><AutomaticButtons/></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><Placement><BeforeButton name="First"/><AfterLastButton/></Placement></AutomaticButtons></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><Placement/></AutomaticButtons></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><ButtonRef name="First"/><Placement><AfterLastButton/></Placement></AutomaticButtons></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><ButtonRef name=""/></AutomaticButtons></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><Placement><BeforeButton/></Placement></AutomaticButtons></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><Placement><AfterLastButton name="First"/></Placement></AutomaticButtons></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons unknown="true"/></Buttons>)XML",
        R"XML(<Buttons><AutomaticButtons><Unknown/></AutomaticButtons></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Separator" automatic="true"/></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Separator"><AutomaticInsertionLocks>-1</AutomaticInsertionLocks></CommandBarButton></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Separator"><AutomaticInsertionLocks>18446744073709551616</AutomaticInsertionLocks></CommandBarButton></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Separator"><AutomaticInsertionLocks>true</AutomaticInsertionLocks></CommandBarButton></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Separator"><AutomaticInsertionLocks/></CommandBarButton></Buttons>)XML",
        R"XML(<Buttons><CommandBarButton name="First" type="Submenu"><Text>Title</Text><AutomaticInsertionLocks>0</AutomaticInsertionLocks></CommandBarButton></Buttons>)XML"})
        expect(validate_document(schema, wrap(buttons)) != 0, "XSD must reject malformed automatic collection shapes and unknown fields");
}

void test_standard_menu_action_schema(xmlSchemaPtr schema) {
    const auto make_xml = [](std::string_view attributes) {
        return std::string("<Form id=\"1\" name=\"StandardSchema\" ordinaryFormVersion=\"2.1\"><ChildItems>") +
            "<CommandBar id=\"4\" name=\"Tools\"><Position/><Buttons><CommandBarButton name=\"Close\" type=\"Action\">" +
            "<StandardAction command=\"Close\" " + std::string(attributes) + "/></CommandBarButton></Buttons></CommandBar></ChildItems></Form>";
    };
    for (const auto attributes : {"context=\"Default\" source=\"Form\"", "context=\"Default\" source=\"AllSources\"",
        "context=\"Default\" source=\"Control\" sourceControlId=\"2147483647\"",
        "context=\"CommandBar\" commandBarId=\"4\" source=\"Control\" sourceControlId=\"4\""})
        expect(validate_document(schema, make_xml(attributes)) == 0, "named StandardAction variants must be schema-valid");
    for (const auto attributes : {"context=\"Unknown\" source=\"Form\"", "source=\"Form\"",
        "context=\"Default\" source=\"Other\"", "context=\"Default\" source=\"Control\" sourceControlId=\"0\"",
        "context=\"Default\" source=\"Control\" sourceControlId=\"-1\"",
        "context=\"Default\" source=\"Control\" sourceControlId=\"2147483648\""})
        expect(validate_document(schema, make_xml(attributes)) != 0, "unsupported StandardAction enums and source ranges must fail XSD");
}

void test_input_field_type_link_schema(const GeneratedSchemas& schemas, xmlSchemaPtr schema) {
    const auto type = schemas.ordinary_form_xsd.find("<xs:element name=\"TypeLink\" type=\"TypeLinkType\" minOccurs=\"0\" maxOccurs=\"1\"/>");
    expect(type != std::string::npos, "InputField and its column editor share the named link type");
    expect(validate_document(schema,
        R"XML(<Form id="1" name="Link" ordinaryFormVersion="2.1"><Attributes><Attribute id="2" name="Object"><TypeDomain><Entry term="object" typeUuid="12345678-1234-1234-1234-123456789abc"/></TypeDomain></Attribute></Attributes><ChildItems><InputField id="3" name="Input"><TypeLink attributeId="2"/><Position/></InputField></ChildItems></Form>)XML") == 0,
        "InputField TypeLink must validate through the preserved DataPath branch");
    expect(validate_document(schema,
        R"XML(<Form id="1" name="Link" ordinaryFormVersion="2.1"><ChildItems><CheckBox id="3" name="Check"><TypeLink attributeId="2"/><Position/></CheckBox></ChildItems></Form>)XML") != 0,
        "other control schemas must reject TypeLink");
    expect(validate_document(schema,
        R"XML(<Form id="1" name="Link" ordinaryFormVersion="2.1"><ChildItems><InputField id="3" name="Input"><TypeLink><EventSource event="ObjectActivationProcessing"><FormRef id="1"/></EventSource></TypeLink><Position/></InputField></ChildItems></Form>)XML") == 0,
        "TypeLink accepts the confirmed Form event source");
    expect(validate_document(schema,
        R"XML(<Form id="1" name="Link" ordinaryFormVersion="2.1"><ChildItems><InputField id="3" name="Input"><TypeLink><EventSource event="ObjectActivationProcessing"><ControlRef id="3"/></EventSource></TypeLink><Position/></InputField></ChildItems></Form>)XML") != 0,
        "TypeLink does not accept a Control event source");
}

void test_attribute_id_zero_schema(xmlSchemaPtr schema, xmlNodePtr schema_root) {
    xmlNodePtr attribute_id = schema_component(schema_root, "simpleType", "AttributeIdType");
    xmlNodePtr restriction = direct_child(attribute_id, "restriction");
    expect(attribute(restriction, "base") == "xs:unsignedLong",
        "AttributeIdType must remain a bounded nonnegative integer type");
    expect(attribute(direct_child(restriction, "minInclusive"), "value") == "0",
        "AttributeIdType must permit explicit ID 0");
    expect(validate_document(schema,
        R"XML(<Form id="1" name="AttributeZero" ordinaryFormVersion="2.1"><MainAttribute attributeId="0"/><Attributes><Attribute id="0" name="ObjectZero"><TypeDomain><Entry term="object" typeUuid="11111111-1111-1111-1111-111111111111"/></TypeDomain></Attribute></Attributes><ChildItems><InputField id="2" name="Input"><DataPath attributeId="0"/><TypeLink attributeId="0"/><Position/></InputField></ChildItems></Form>)XML") == 0,
        "named Attribute ID 0 and its references must validate in the generated schema");
    expect(validate_document(schema,
        R"XML(<Form id="1" name="ControlZero" ordinaryFormVersion="2.1"><ChildItems><Button id="0" name="Invalid"><Position/></Button></ChildItems></Form>)XML") != 0,
        "ObjectIdType must continue to reject zero for controls");
    expect(attribute(direct_child(schema_component(schema_root, "simpleType", "AttributeReferenceValueType"),
               "restriction"), "base") == "AttributeIdType",
        "AttributeRef XML values must use the zero-capable AttributeIdType");
}

void test_self_contained_field_schema(xmlSchemaPtr schema, xmlNodePtr schema_root) {
    expect_type_attribute(schema_root, "TypeDomainEntryType", "typeName", "NonEmptyTokenType", "optional");
    const std::string xml = R"XML(<Form id="1" name="Fields" ordinaryFormVersion="2.1"><Attributes><Attribute id="0" name="Object"><TypeDomain><Entry term="object" typeUuid="11111111-1111-1111-1111-111111111111" typeName="CatalogObject.Root"/></TypeDomain></Attribute></Attributes><ChildItems><InputField id="2" name="Field"><DataPath attributeId="0"><Member name="Text" uuid="22222222-2222-2222-2222-222222222222"><TypeDomain><Entry term="string" length="64"/></TypeDomain></Member></DataPath><Position/></InputField><LabelDecoration id="3" name="Label"><DataPath attributeId="0"><Member uuid="33333333-3333-3333-3333-333333333333"/></DataPath><Position/></LabelDecoration></ChildItems></Form>)XML";
    expect(validate_document(schema, xml) == 0, "XSD must accept typed named fields and UUID-only field references");
    auto malformed = xml;
    const std::string field_uuid = "22222222-2222-2222-2222-222222222222";
    malformed.replace(malformed.find(field_uuid), field_uuid.size(), "invalid");
    expect(validate_document(schema, malformed) != 0, "XSD must reject malformed field UUIDs");
    auto unknown = xml;
    const auto offset = unknown.find("<Member name=");
    unknown.insert(offset + std::string("<Member").size(), " storageIndex=\"1\"");
    expect(validate_document(schema, unknown) != 0, "field schema must not accept indexed storage placeholders");
}

void test_saved_values_schema(xmlSchemaPtr schema, xmlNodePtr palette_schema) {
    const auto palette = direct_child(direct_child(direct_child(palette_schema, "annotation"), "appinfo"), "Palette");
    for (const auto extension : {"DataProcessorFormExtension", "ReportFormExtension"}) {
        const std::string prefix = "<Form id=\"1\" name=\"Saved\" ordinaryFormVersion=\"2.1\"><" + std::string(extension) + ">";
        const std::string suffix = "</" + std::string(extension) + "></Form>";
        expect(validate_document(schema, prefix + "<SaveValues>true</SaveValues><RestoreValuesOnOpen>false</RestoreValuesOnOpen>"
            "<SavedValues><SavedValue sourceId=\"11111111-2222-3333-4444-555555555555\" name=\"Настройка\" attributeId=\"0\"/>"
            "<SavedValue sourceId=\"AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE\" name=\"Параметр\"/></SavedValues>" + suffix) == 0,
            "both extensions must accept named saved source identities and optional attribute zero");
        for (const auto body : {
            "<SavedValues/><SavedValues/>", "<SaveValues>true</SaveValues><SaveValues>false</SaveValues>",
            "<SavedValues raw=\"x\"/>", "<SavedValues><Field/></SavedValues>",
            "<SavedValues><SavedValue name=\"Setting\"/></SavedValues>",
            "<SavedValues><SavedValue sourceId=\"bad\" name=\"Setting\"/></SavedValues>",
            "<SavedValues><SavedValue sourceId=\"11111111-2222-3333-4444-555555555555\" name=\"\"/></SavedValues>",
            "<SavedValues><SavedValue sourceId=\"11111111-2222-3333-4444-555555555555\" name=\"Setting\" attributeId=\"-1\"/></SavedValues>",
            "<SavedValues><SavedValue sourceId=\"11111111-2222-3333-4444-555555555555\" name=\"Setting\" raw=\"x\"/></SavedValues>",
            "<SavedValues><SavedValue sourceId=\"11111111-2222-3333-4444-555555555555\" name=\"Setting\"><Raw/></SavedValue></SavedValues>",
            "<SavedValues/><SaveValues>true</SaveValues>"})
            expect(validate_document(schema, prefix + body + suffix) != 0,
                "SavedValues schema must reject duplicate, malformed, unknown and out-of-order source");
        for (const auto concept_name : {"SavedValues", "SavedValue"}) {
            bool found = false;
            for (const auto node : direct_children(palette, "NamedConcept"))
                if (attribute(node, "name") == concept_name && attribute(node, "formExtension") == extension &&
                    !attribute(node, "russianName").empty()) found = true;
            expect(found, "palette must annotate saved concepts in each registered owning extension");
        }
    }
    expect(validate_document(schema, R"XML(<Form id="1" name="Report" ordinaryFormVersion="2.1"><ReportFormExtension><ReportResult>2</ReportResult></ReportFormExtension><ChildItems><SpreadsheetDocumentField id="2" name="Result"><Position/></SpreadsheetDocumentField></ChildItems></Form>)XML") == 0,
        "ReportResult must be a typed named control reference");
    for (const auto value : {"", "0", "Undefined"})
        expect(validate_document(schema, "<Form id=\"1\" name=\"Report\" ordinaryFormVersion=\"2.1\"><ReportFormExtension><ReportResult>" +
            std::string(value) + "</ReportResult></ReportFormExtension></Form>") != 0,
            "ReportResult schema must reject empty, zero and untyped Undefined references");
    for (const auto extension : {"CatalogItemFormExtension", "CatalogListFormExtension"})
        expect(validate_document(schema, "<Form id=\"1\" name=\"Catalog\" ordinaryFormVersion=\"2.1\"><" + std::string(extension) +
            "><SavedValues/></" + extension + "></Form>") != 0,
            "SavedValues must reject unrelated owning extensions");
    const auto shared = direct_child_with_attribute(palette, "SharedProperties", "surface", "formExtension");
    std::size_t designer_only_count = 0;
    for (const auto property : direct_children(shared, "Property"))
        if (attribute(property, "name") == "SaveValues" && attribute(property, "designerOnly") == "true" &&
            (attribute(property, "formExtension") == "DataProcessorFormExtension" ||
             attribute(property, "formExtension") == "ReportFormExtension")) ++designer_only_count;
    expect(designer_only_count == 2, "both registered SaveValues descriptors must retain designerOnly=true");
}

void test_tracked_schema_drift(const GeneratedSchemas& schemas) {
    const std::filesystem::path root = find_repository_root();
    expect(
        read_file(root / "schemas" / "OrdinaryForm.xsd") ==
            schemas.ordinary_form_xsd,
        "schemas/OrdinaryForm.xsd has generator drift");
    expect(
        read_file(root / "schemas" / "OrdinaryFormPalette.xsd") ==
            schemas.ordinary_form_palette_xsd,
        "schemas/OrdinaryFormPalette.xsd has generator drift");
}

}  // namespace

int main() {
    xmlInitParser();
    try {
        const Metamodel& metamodel = Metamodel::instance();
        const GeneratedSchemas schemas = oof::source::generate_schemas(metamodel);

        test_determinism(metamodel, schemas);
        test_registry_is_duplicate_free(metamodel);
        test_forbidden_vocabulary(schemas);

        XmlDocument form_document =
            parse_xml(schemas.ordinary_form_xsd, "OrdinaryForm.xsd");
        XmlDocument palette_document =
            parse_xml(schemas.ordinary_form_palette_xsd, "OrdinaryFormPalette.xsd");
        xmlNodePtr form_schema = xmlDocGetRootElement(form_document.get());
        xmlNodePtr palette_schema = xmlDocGetRootElement(palette_document.get());
        expect(is_element(form_schema, "schema"), "ordinary-form XSD root must be schema");
        expect(is_element(palette_schema, "schema"), "palette XSD root must be schema");

        Schema compiled_form =
            compile_schema(schemas.ordinary_form_xsd, "OrdinaryForm.xsd");
        Schema compiled_palette =
            compile_schema(schemas.ordinary_form_palette_xsd, "OrdinaryFormPalette.xsd");
        expect(compiled_palette != nullptr, "palette XSD must compile");
        expect(validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Main" ordinaryFormVersion="2.1"><ChildItems><GeographicalSchemaField id="2" name="Geo"><Position/><GeographicalSchema><Title><Show>false</Show></Title><Legend><Left>86</Left><Top>0</Top></Legend><DrawingArea><Right>0</Right><Top>0</Top></DrawingArea></GeographicalSchema></GeographicalSchemaField></ChildItems></Form>)XML") == 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Main" ordinaryFormVersion="2.1"><ChildItems><GeographicalSchemaField id="2" name="Geo"><Position/><GeographicalSchema><Legend><Left>1.5</Left></Legend></GeographicalSchema></GeographicalSchemaField></ChildItems></Form>)XML") != 0,
            "GeographicalSchema must validate named area settings with integral stored coordinates");
        expect(validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Shared" ordinaryFormVersion="2.1"><Panel><SeparateByPage>false</SeparateByPage><AutoLink>false</AutoLink><UseOnlyVisibleArea>false</UseOnlyVisibleArea></Panel></Form>)XML") == 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Invalid" ordinaryFormVersion="2.1"><Panel><ScrollPageMode>true</ScrollPageMode></Panel></Form>)XML") != 0,
            "Корневая Panel должна принимать общие свойства и отклонять свойства только вложенной Panel");
        expect(validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Catalog" ordinaryFormVersion="2.1"><CatalogItemFormExtension><Autonumeration type="AutonumerationInForm" member="DontUse"/><UseForFoldersAndItems type="FoldersAndItemsUse" member="FoldersAndItems"/></CatalogItemFormExtension></Form>)XML") == 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Both" ordinaryFormVersion="2.1"><CatalogItemFormExtension/><DataProcessorFormExtension/></Form>)XML") != 0,
            "generated XSD must accept named catalog enum values and reject simultaneous extensions");
        expect(validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="CatalogInput" ordinaryFormVersion="2.1"><ChildItems><InputField id="2" name="Ref"><CatalogInputFieldExtension><QuickChoice>true</QuickChoice><ChoiceFoldersAndItems type="FoldersAndItemsUse" member="Folders"/></CatalogInputFieldExtension><Position/></InputField></ChildItems></Form>)XML") == 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="CatalogInput" ordinaryFormVersion="2.1"><ChildItems><InputField id="2" name="Ref"><CatalogInputFieldExtension><ChoiceFoldersAndItems type="FoldersAndItemsUse" member="Unknown"/></CatalogInputFieldExtension><Position/></InputField></ChildItems></Form>)XML") != 0,
            "CatalogInputFieldExtension XSD validates its scalar settings independently of the link");
        for (const auto& [type, property, members] : {
                 std::tuple<std::string_view, std::string_view, std::vector<std::string_view>>{
                     "PostingModeUse", "UsePostingMode", {"Regular", "RealTime", "Ask", "Auto"}},
                 {"AutoTimeMode", "AutoTime", {"DontUse", "First", "Last", "CurrentOrFirst", "CurrentOrLast"}},
                 {"AutonumerationInForm", "Autonumeration", {"Auto", "DontUse"}},
             }) {
            for (const auto member : members) {
                const auto xml = "<Form id=\"1\" name=\"Document\" ordinaryFormVersion=\"2.1\"><DocumentFormExtension><" +
                    std::string(property) + " type=\"" + std::string(type) + "\" member=\"" + std::string(member) +
                    "\"/></DocumentFormExtension></Form>";
                expect(validate_document(compiled_form.get(), xml) == 0,
                    "DocumentFormExtension XSD must accept every named enum member");
            }
        }
        expect(validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Document" ordinaryFormVersion="2.1"><DocumentFormExtension><RepostOnWrite>true</RepostOnWrite><UsePostingMode type="PostingModeUse" member="RealTime"/><AutoTime type="AutoTimeMode" member="First"/><Autonumeration type="AutonumerationInForm" member="Auto"/></DocumentFormExtension></Form>)XML") == 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Both" ordinaryFormVersion="2.1"><DocumentFormExtension/><CatalogItemFormExtension/></Form>)XML") != 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Invalid" ordinaryFormVersion="2.1"><DocumentFormExtension><RepostOnWrite>yes</RepostOnWrite></DocumentFormExtension></Form>)XML") != 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Invalid" ordinaryFormVersion="2.1"><DocumentFormExtension><UsePostingMode type="Wrong" member="Auto"/></DocumentFormExtension></Form>)XML") != 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Invalid" ordinaryFormVersion="2.1"><DocumentFormExtension><AutoTime type="AutoTimeMode" member="Unknown"/></DocumentFormExtension></Form>)XML") != 0,
            "DocumentFormExtension XSD must enforce named values, types, and exclusive extension selection");
        expect(validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Invalid" ordinaryFormVersion="2.1"><DocumentFormExtension settings="0"/></Form>)XML") != 0 &&
                   validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Invalid" ordinaryFormVersion="2.1"><DocumentFormExtension><RepostOnWrite>true</RepostOnWrite><RepostOnWrite>false</RepostOnWrite></DocumentFormExtension></Form>)XML") != 0,
            "DocumentFormExtension XSD must reject raw settings and duplicate properties");
        for (const auto& extension : {
                 oof::model::metamodel::catalog_list_form_extension,
                 oof::model::metamodel::document_list_form_extension,
                 oof::model::metamodel::information_register_record_list_form_extension,
                 oof::model::metamodel::accumulation_register_record_list_form_extension,
                 oof::model::metamodel::characteristic_type_list_form_extension,
                 oof::model::metamodel::enumeration_list_form_extension,
             }) {
            const auto name = std::string(extension.xml_name);
            const auto empty_form = "<Form id=\"1\" name=\"List\" ordinaryFormVersion=\"2.1\"><" + name +
                "/></Form>";
            const auto invalid_attribute = "<Form id=\"1\" name=\"List\" ordinaryFormVersion=\"2.1\"><" + name +
                " settings=\"0\"/></Form>";
            const auto invalid_field = "<Form id=\"1\" name=\"List\" ordinaryFormVersion=\"2.1\"><" + name +
                "><Unexpected/></" + name + "></Form>";
            const auto multiple_extensions = "<Form id=\"1\" name=\"List\" ordinaryFormVersion=\"2.1\"><" + name +
                "/><CatalogItemFormExtension/></Form>";
            expect(validate_document(compiled_form.get(), empty_form) == 0 &&
                       validate_document(compiled_form.get(), invalid_attribute) != 0 &&
                       validate_document(compiled_form.get(), invalid_field) != 0 &&
                       validate_document(compiled_form.get(), multiple_extensions) != 0 &&
                       schemas.ordinary_form_palette_xsd.find(name) != std::string::npos &&
                       schemas.ordinary_form_palette_xsd.find(as_utf8(extension.russian_name)) != std::string::npos,
                "Empty list extension schema and palette must expose only its named exclusive concept");
        }
        expect(schemas.ordinary_form_xsd.find("<xs:complexType name=\"StyleValueType\">") != std::string::npos &&
               schemas.ordinary_form_xsd.find("<xs:attribute name=\"styleId\" type=\"UuidValueType\" use=\"optional\"/>") != std::string::npos,
            "Form.Style schema is a named optional UUID reference");
        expect(validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Styled" ordinaryFormVersion="2.1"><Style/><Style/></Form>)XML") != 0 &&
               validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Styled" ordinaryFormVersion="2.1"><Style styleId="21436500-0000-4000-8000-000000000001"/></Form>)XML") == 0 &&
               validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Styled" ordinaryFormVersion="2.1"><Style mode="Unassigned"/></Form>)XML") == 0 &&
               validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Styled" ordinaryFormVersion="2.1"><Style mode="Unknown"/></Form>)XML") != 0 &&
               validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Styled" ordinaryFormVersion="2.1"><Style unexpected="x"/></Form>)XML") != 0 &&
               validate_document(compiled_form.get(),
                   R"XML(<Form id="1" name="Styled" ordinaryFormVersion="2.1"><Style><Unknown/></Style></Form>)XML") != 0,
            "StyleValueType accepts Auto, Unassigned, and UUID references and rejects unknown content");
        expect(validate_document(compiled_form.get(), R"XML(<Form id="1" name="Collections" ordinaryFormVersion="2.1"><Controls/></Form>)XML") != 0 &&
               validate_document(compiled_form.get(), R"XML(<Form id="1" name="Collections" ordinaryFormVersion="2.1"><ChildItems><Panel id="2" name="Tabs"><Position/><Pages/></Panel></ChildItems></Form>)XML") != 0 &&
               validate_document(compiled_form.get(), R"XML(<Form id="1" name="Collections" ordinaryFormVersion="2.1"><ChildItems><Panel id="2" name="Tabs"><Position/><CurrentPage>3</CurrentPage></Panel></ChildItems></Form>)XML") != 0,
            "owned form collections use ChildItems and runtime CurrentPage has no XML element");
        expect(validate_document(compiled_form.get(), R"XML(<Form id="1" name="RootBorder" ordinaryFormVersion="2.1"><Panel><Border kind="absolute" borderType="Single" width="2"/></Panel></Form>)XML") == 0 &&
               validate_document(compiled_form.get(), R"XML(<Form id="1" name="RootBorder" ordinaryFormVersion="2.1"><Panel><Border kind="absolute" borderType="Unknown" width="2"/></Panel></Form>)XML") != 0,
            "root form panel must use the shared typed Border schema");

        test_schema_version_and_controls(metamodel, form_schema);
        test_localized_text_schema(form_schema, compiled_form.get());
        test_fixed_control_enumeration_schemas(form_schema, compiled_form.get());
        test_document_package_types(metamodel, form_schema);
        test_data_path_position_and_bindings(metamodel, form_schema);
        test_control_surfaces_and_property_order(metamodel, form_schema);
        test_owned_chart_schema(form_schema);
        test_spreadsheet_document_schema(form_schema);
        test_choice_field_schema_contract(compiled_form.get());
        test_table_column_editor_schema(form_schema, compiled_form.get());
        test_table_read_only_schema_contract(compiled_form.get());
        test_event_surfaces(metamodel, form_schema);
        test_child_policy(metamodel, form_schema);
        test_palette(metamodel, palette_schema);
        test_runtime_form_properties_are_not_xml(metamodel, form_schema, compiled_form.get());
        test_standard_menu_command_schema(form_schema);
        test_saved_values_schema(compiled_form.get(), palette_schema);
        test_value_list_schema(schemas, compiled_form.get());
        test_recursive_typed_value_schema(compiled_form.get());
        test_document_instances(compiled_form.get());
        test_spreadsheet_serialization_version_schema(compiled_form.get());
        test_spreadsheet_document_instances(compiled_form.get());
        test_spreadsheet_document_format_instances(compiled_form.get());
        test_spreadsheet_localized_text_instances(compiled_form.get());
        test_date_values(compiled_form.get());
        test_schema_structure_coverage_does_not_imply_codec_coverage(
            metamodel,
            compiled_form.get());
        test_standard_menu_action_schema(compiled_form.get());
        test_automatic_buttons_schema(compiled_form.get());
        test_form_designer_grid_schema(form_schema, compiled_form.get(), palette_schema);
        test_input_field_type_link_schema(schemas, compiled_form.get());
        test_attribute_id_zero_schema(compiled_form.get(), form_schema);
        test_self_contained_field_schema(compiled_form.get(), form_schema);
        test_tracked_schema_drift(schemas);
    } catch (const std::exception& error) {
        std::cerr << "schema generator tests: FAIL: " << error.what() << '\n';
        xmlCleanupParser();
        return 1;
    }

    xmlCleanupParser();
    std::cout << "schema generator tests: PASS\n";
    return 0;
}

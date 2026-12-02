#include <algorithm>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "oof/form_bin.hpp"
#include "oof/source/form_xml.hpp"
#include "oof/storage/form_bin_container.hpp"
#include "oof/storage/list_stream.hpp"

namespace {

namespace model = oof::model;
namespace source = oof::source;
namespace formbin = oof::storage::formbin;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

model::OrdinaryFormDocument button_document(
    bool enabled = false,
    std::string_view caption = "Run") {
    std::string xml = R"XML(
<Form id="1" name="Main" ordinaryFormVersion="2.1">
  <Caption>Sample</Caption>
  <ChildItems>
    <Button name="Run" id="2">
      <Position>
        <Top>20</Top>
        <Visible>false</Visible>
        <Height>30</Height>
        <Left>10</Left>
        <Width>100</Width>
      </Position>
      <Enabled>false</Enabled>
      <Caption>__BUTTON_CAPTION__</Caption>
      <Events>
        <Click id="3">RunClick</Click>
      </Events>
    </Button>
  </ChildItems>
</Form>
)XML";
    const std::string enabled_xml = enabled
        ? "<Enabled>true</Enabled>"
        : "<Enabled>false</Enabled>";
    xml.replace(xml.find("<Enabled>false</Enabled>"),
                std::string("<Enabled>false</Enabled>").size(),
                enabled_xml);
    xml.replace(xml.find("__BUTTON_CAPTION__"),
                std::string("__BUTTON_CAPTION__").size(),
                caption);
    auto parsed = source::parse_form_xml(xml);
    if (!parsed) {
        throw std::runtime_error(parsed.diagnostics().front().message);
    }
    auto document = parsed.take_value();
    document.set_module(model::FormModule{"procedure RunClick()\nendprocedure\n"});
    return document;
}

void test_label_pictures_roundtrip() {
    model::Form form;
    form.id = model::ObjectId{1};
    form.name = "LabelPictures";
    for (std::uint64_t id = 2; id < 14; ++id) form.children.push_back(model::ControlRef{model::ObjectId{id}});
    model::OrdinaryFormDocument document(std::move(form));
    const std::vector<std::uint8_t> gif{'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0, 0x80, 0, 0, 0, 0, 0, 255, 255, 255,
        0x21, 0xf9, 4, 1, 0, 0, 0, 0, 0x2c, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 1, 0x44, 0, 0x3b};
    document.add_asset(model::PictureAsset{model::ObjectId{40}, "Items/Label0/Picture.gif", model::PictureFormat::gif, gif, false});
    const auto property = model::PropertyId::from_name("Picture");
    constexpr std::array sizes{"RealSize", "Stretch", "Proportionally", "Tile", "AutoSize", "ByFontSize"};
    constexpr std::array locations{"Left", "Top", "Right", "Bottom", "Center"};
    for (std::uint64_t id = 2; id < 14; ++id) {
        model::ControlNode control{model::ObjectId{id}, "Label" + std::to_string(id - 2), model::LabelDecorationPayload{}};
        if (id == 2) control.properties().set_explicit(property, model::PictureRef{model::PictureAssetRef{model::ObjectId{40}}});
        else if (id % 3 != 0) control.properties().set_explicit(property, model::PictureRef{model::PictureAssetRef{}, model::QualifiedName{"PictureLib.Write"}});
        control.properties().set_explicit(model::PropertyId::from_name("Format"), std::string("ЧДЦ=") + std::to_string(id));
        control.properties().set_explicit(model::PropertyId::from_name("PictureSize"), model::EnumerationValue{"PictureSize", sizes[(id - 2) % sizes.size()]});
        control.properties().set_explicit(model::PropertyId::from_name("LabelPictureLocation"), model::EnumerationValue{"LabelPictureLocation", locations[(id - 2) % locations.size()]});
        document.add_control(std::move(control));
    }
    const auto encoded = oof::save_form_bin(document);
    expect(encoded.ok(), "label pictures must encode in Form.bin");
    const auto decoded = oof::load_form_bin(encoded.value(), "LabelPictures");
    expect(decoded.ok(), "label pictures must decode from Form.bin");
    expect(decoded.value().assets().size() == 1 && decoded.value().assets().front().bytes == gif,
        "label external picture must retain its bytes");
    for (std::uint64_t id = 2; id < 14; ++id) {
        const auto* label = decoded.value().find_control(model::ObjectId{id});
        expect(label != nullptr, "every label must survive the roundtrip");
        const auto* picture_entry = label->properties().find(property);
        if (id != 2 && id % 3 == 0) expect(!picture_entry, "empty picture must remain empty");
        else {
            expect(picture_entry != nullptr, "label must retain its picture");
            const auto* picture = std::get_if<model::PictureRef>(&picture_entry->value);
            expect(picture && (id == 2 ? picture->asset.id() == decoded.value().assets().front().id :
                picture->standard_name && picture->standard_name->value == "PictureLib.Write"),
                "label pictures must retain the correct named reference");
        }
        const model::OrdinaryFormDocument::ObjectKey owner{model::ObjectCategory::control, model::ObjectId{id}};
        expect(decoded.value().get_prop_val(owner, model::PropertyId::from_name("Format")).value == model::PropertyValue{std::string("ЧДЦ=") + std::to_string(id)},
            "label format must survive the roundtrip");
        expect(decoded.value().get_prop_val(owner, model::PropertyId::from_name("PictureSize")).value ==
                model::PropertyValue{model::EnumerationValue{"PictureSize", sizes[(id - 2) % sizes.size()]}},
            "label picture size must survive the roundtrip");
        expect(decoded.value().get_prop_val(owner, model::PropertyId::from_name("LabelPictureLocation")).value ==
                model::PropertyValue{model::EnumerationValue{"LabelPictureLocation", locations[(id - 2) % locations.size()]}},
            "label picture location must survive the roundtrip");
    }
}

void test_button_base_state_normalization() {
    constexpr std::string_view utf8_caption = "Проверка";
    for (const bool enabled : {false, true}) {
        const auto canonical_bytes = oof::save_form_bin(button_document(enabled, utf8_caption));
        expect(canonical_bytes.ok(), "Button fixture must encode");

        const auto alter_button_record = [&](std::string_view state, bool alter_neighbor,
            std::string_view theme = "1", std::string_view scale = "2", bool legacy = false) {
            auto container = formbin::parse_container(canonical_bytes.value());
            auto form_file = std::find_if(
                container.files.begin(), container.files.end(),
                [](const auto& file) { return file.name == "form"; });
            expect(form_file != container.files.end(), "form logical file must exist");
            expect(
                form_file->payload.size() >= 3 && form_file->payload[0] == 0xef &&
                    form_file->payload[1] == 0xbb && form_file->payload[2] == 0xbf,
                "form stream must have the expected UTF-8 BOM");
            const std::string text(
                form_file->payload.begin() + 3,
                form_file->payload.end());
            auto payload = oof::storage::list_stream::parse(text);
            auto& base = payload.items[1].items[2].items[2].items[1]
                             .items[2].items[1].items[0];
            base.items[17] = oof::storage::list_stream::ListValue::raw_atom(std::string(state));
            base.items[18] = oof::storage::list_stream::ListValue::raw_atom(std::string(theme));
            base.items[19] = oof::storage::list_stream::ListValue::raw_atom(std::string(scale));
            if (legacy) {
                base.items[0] = oof::storage::list_stream::ListValue::raw_atom("16");
                base.items.resize(18);
            }
            if (alter_neighbor) {
                base.items[16] = oof::storage::list_stream::ListValue::raw_atom("3");
            }
            const std::string rewritten = oof::storage::list_stream::dump_listout(payload);
            form_file->payload.assign({0xef, 0xbb, 0xbf});
            form_file->payload.insert(form_file->payload.end(), rewritten.begin(), rewritten.end());
            return formbin::serialize_container(container);
        };

        const auto from_state_one = oof::load_form_bin(alter_button_record("1", false), "Main");
        const auto from_state_two = oof::load_form_bin(alter_button_record("2", false), "Main");
        expect(from_state_one.ok() && from_state_one.value().reconstruction_complete() &&
               from_state_two.ok() && from_state_two.value().reconstruction_complete(),
            "observed Button states 1 and 2 must decode completely");
        const auto xml_one = source::serialize_form_xml(from_state_one.value());
        const auto xml_two = source::serialize_form_xml(from_state_two.value());
        expect(xml_one.ok() && xml_two.ok(), "both decoded Button models must serialize as XML");
        expect(xml_one.value() == xml_two.value(), "internal Button state must not affect the named model");
        expect(xml_one.value().find(utf8_caption) != std::string::npos, "UTF-8 Button Caption must survive decode");
        const auto& decoded_control = from_state_one.value().collections().controls.front();
        const auto* explicit_enabled = decoded_control.properties().find(
            model::PropertyId::from_name("Enabled"));
        if (enabled) {
            expect(explicit_enabled == nullptr, "default Enabled=true must remain implicit");
        } else {
            expect(
                explicit_enabled != nullptr && !std::get<bool>(explicit_enabled->value),
                "explicit Enabled=false must survive decode");
        }

        const auto canonicalized = oof::save_form_bin(from_state_one.value());
        expect(canonicalized.ok(), "decoded Button must save through the primary writer");
        const auto repeated = oof::save_form_bin(from_state_two.value());
        expect(
            repeated.ok() && repeated.value() == canonicalized.value(),
            "both inputs must build the same stable canonical Form.bin");
        const auto canonical_container = formbin::parse_container(canonicalized.value());
        const auto canonical_form = std::find_if(
            canonical_container.files.begin(), canonical_container.files.end(),
            [](const auto& file) { return file.name == "form"; });
        const std::string canonical_text(canonical_form->payload.begin() + 3, canonical_form->payload.end());
        const auto canonical_payload = oof::storage::list_stream::parse(canonical_text);
        expect(
            canonical_payload.items[1].items[2].items[2].items[1]
                .items[2].items[1].items[0].items[17].atom == "2",
            "writer must emit the observed edited-control state 2");

        const auto inherited_current = alter_button_record("0", false, "0", "0");
        for (const bool legacy : {false, true}) {
            const auto inherited = oof::load_form_bin(alter_button_record("0", false, "0", "0", legacy), "Main");
            expect(inherited.ok() && inherited.value().reconstruction_complete(),
                "Button inherited client window must decode in generations 16 and 19");
            auto named = source::serialize_form_xml(inherited.value());
            expect(named.ok() &&
                    named.value().find("<InheritClientOSInfo>true</InheritClientOSInfo>") != std::string::npos &&
                    named.value().find(R"(<ClientInterfaceTheme type="ClientInterfaceTheme" member="Unspecified"/>)") != std::string::npos &&
                    named.value().find(R"(<ClientInterfaceScale type="ClientInterfaceScale" member="Unspecified"/>)") != std::string::npos,
                "Button inherited window state must appear as named properties");
            auto parsed = source::parse_form_xml(named.value());
            expect(parsed.ok(), "named Button window properties must parse");
            parsed.value().set_module(inherited.value().module());
            const auto rebuilt = oof::save_form_bin(parsed.value());
            expect(rebuilt.ok() && rebuilt.value() == inherited_current,
                "XML-only rebuild must write inherited window state using the current layout");

            named.value().replace(named.value().find(utf8_caption), utf8_caption.size(), "Edited");
            parsed = source::parse_form_xml(named.value());
            expect(parsed.ok(), "named Button must remain editable with inherited state");
            parsed.value().set_module(inherited.value().module());
            const auto edited = oof::save_form_bin(parsed.value());
            expect(edited.ok(), "Button with edited caption must build with inherited window state");
            const auto reread = oof::load_form_bin(edited.value(), "Main");
            expect(reread.ok() && reread.value().reconstruction_complete() &&
                    reread.value().module().text == inherited.value().module().text,
                "edited Button must reload with its module and inherited window state");
            const auto edited_xml = source::serialize_form_xml(reread.value());
            expect(edited_xml.ok() && edited_xml.value() == named.value(),
                "edited Button must reload with the new caption and the same window settings");
        }
        const auto unknown_window = oof::load_form_bin(alter_button_record("0", true, "0", "0"), "Main");
        expect(unknown_window.ok() && !unknown_window.value().reconstruction_complete() &&
                std::ranges::any_of(unknown_window.diagnostics(), [](const auto& issue) { return issue.code == "OOF1140"; }),
            "unknown interface variant must keep inherited Button state incomplete");

        for (const std::string_view unsupported_state : {"0", "3"}) {
            const auto partial = oof::load_form_bin(
                alter_button_record(unsupported_state, false), "Main");
            expect(partial.ok() && !partial.value().reconstruction_complete() &&
                       !partial.diagnostics().empty() && partial.diagnostics().front().code == "OOF1140" &&
                       partial.diagnostics().front().severity == oof::DiagnosticSeverity::warning,
                "an unobserved Button state must keep the source model incomplete");
            const auto* partial_control = partial.value().find_control(model::ObjectId{2});
            expect(partial_control != nullptr && partial_control->name == "Run",
                "known Button identity must survive an unobserved state");
            const auto* partial_enabled = partial_control->properties().find(
                model::PropertyId::from_name("Enabled"));
            if (enabled) {
                expect(partial_enabled == nullptr, "default Enabled=true must stay implicit after a partial decode");
            } else {
                expect(partial_enabled != nullptr && !std::get<bool>(partial_enabled->value),
                    "known Enabled=false must survive an unobserved state");
            }
            const auto partial_xml = source::serialize_form_xml(partial.value());
            expect(partial_xml.ok() && partial_xml.value().find("reconstructionComplete=\"false\"") != std::string::npos,
                "incomplete Button must remain available as diagnostic XML");
            const auto partial_parsed = source::parse_form_xml(partial_xml.value());
            expect(partial_parsed.ok() && !partial_parsed.value().reconstruction_complete(),
                "diagnostic XML must preserve the incomplete state");
            const auto partial_build = oof::save_form_bin(partial_parsed.value());
            expect(!partial_build.ok() && partial_build.diagnostics().front().code == "OOF1140",
                "round-tripping diagnostic XML must not enable binary reconstruction");
        }
        const auto changed_neighbor = oof::load_form_bin(alter_button_record("2", true), "Main");
        expect(changed_neighbor.ok() && !changed_neighbor.value().reconstruction_complete() &&
                   !changed_neighbor.diagnostics().empty() && changed_neighbor.diagnostics().front().code == "OOF1140",
            "an unknown neighboring field must retain its incompleteness diagnostic");
    }
}

void test_unmapped_source_fields_keep_form_incomplete() {
    model::Form form;
    form.id = model::ObjectId{1};
    form.name = "TwelveButtons";
    for (std::uint64_t id = 2; id < 14; ++id)
        form.children.push_back(model::ControlRef{model::ObjectId{id}});
    model::OrdinaryFormDocument document(std::move(form));
    for (std::uint64_t id = 2; id < 14; ++id) {
        model::ControlNode button{model::ObjectId{id}, "Button" + std::to_string(id), model::ButtonPayload{}};
        button.properties().set_explicit(model::PropertyId::from_name("Caption"),
            std::string("Caption") + std::to_string(id));
        button.position.left.set(static_cast<std::int32_t>(id * 10));
        button.position.top.set(static_cast<std::int32_t>(id * 5));
        button.position.width.set(90);
        button.position.height.set(24);
        document.add_control(std::move(button));
    }
    document.set_module(model::FormModule{"procedure FormOpen()\nendprocedure\n"});
    const auto original = oof::save_form_bin(document);
    expect(original.ok(), "twelve Button baseline must build");
    auto container = formbin::parse_container(original.value());
    auto form_file = std::find_if(container.files.begin(), container.files.end(),
        [](const auto& file) { return file.name == "form"; });
    expect(form_file != container.files.end() && form_file->payload.size() >= 3,
        "twelve Button form stream must exist");
    const std::string text(form_file->payload.begin() + 3, form_file->payload.end());
    auto payload = oof::storage::list_stream::parse(text);
    auto& records = payload.items[1].items[2].items[2].items;
    expect(records.size() == 13, "baseline must contain twelve Button records");
    for (std::size_t index = 1; index < records.size(); ++index)
        records[index].items[2].items[1].items[0].items[17] =
            oof::storage::list_stream::ListValue::raw_atom(index % 2 == 0 ? "0" : "1");
    const auto changed = oof::storage::list_stream::dump_listout(payload);
    form_file->payload.assign({0xef, 0xbb, 0xbf});
    form_file->payload.insert(form_file->payload.end(), changed.begin(), changed.end());

    const auto loaded = oof::load_form_bin(formbin::serialize_container(container), "TwelveButtons");
    expect(loaded.ok() && !loaded.value().reconstruction_complete() &&
           loaded.value().collections().controls.size() == 12,
        "unmapped fields must preserve all decoded controls without marking the graph complete");
    for (std::size_t index = 1; index < records.size(); ++index) {
        const auto id = std::to_string(index + 1);
        expect(std::any_of(loaded.diagnostics().begin(), loaded.diagnostics().end(), [&](const auto& diagnostic) {
            return diagnostic.code == "OOF1140" && diagnostic.object_id == id;
        }) == (index % 2 == 0), "each control with an unmapped field must be reported");
    }
    const auto xml = source::serialize_form_xml(loaded.value());
    expect(xml.ok() && xml.value().find("reconstructionComplete=\"false\"") != std::string::npos &&
           loaded.value().module().text == document.module().text,
        "diagnostic output must preserve available named controls and module");
    const auto rebuilt = oof::save_form_bin(loaded.value());
    expect(!rebuilt && rebuilt.diagnostics().front().code == "OOF1140",
        "an incomplete graph must not overwrite its original form stream");
}

void test_related_information_register_action_round_trip() {
    constexpr std::string_view xml = R"XML(<Form id="1" name="RelatedRegister" ordinaryFormVersion="2.1">
      <ChildItems><CommandBar id="2" name="Commands"><Position/><Buttons>
        <CommandBarButton name="Records" type="Action">
          <RelatedInformationRegisterAction name="Related records"
              referenceTypeUuid="2c83f03f-915f-4aa9-951e-8261e16ee332" dimensionUuid="00ee0be7-25ef-45a3-b737-2c2d42321410">
            <Text/><ToolTip/><Description/>
          </RelatedInformationRegisterAction>
        </CommandBarButton>
      </Buttons></CommandBar></ChildItems>
    </Form>)XML";
    auto parsed = source::parse_form_xml(xml);
    expect(parsed.ok(), parsed ? "" : parsed.diagnostics().front().message);
    parsed.value().set_module(model::FormModule{"// Related register action\n"});
    const auto binary = oof::save_form_bin(parsed.value());
    expect(binary.ok(), binary ? "" : binary.diagnostics().front().message);
    const auto reloaded = oof::load_form_bin(binary.value(), "RelatedRegister");
    expect(reloaded.ok() && reloaded.value().reconstruction_complete(), "Wrapped action must load completely");
    expect(reloaded.value().module().text == parsed.value().module().text, "Module must be preserved");
    const auto& original = std::get<model::CommandBarPayload>(parsed.value().find_control(model::ObjectId{2})->payload);
    const auto& decoded = std::get<model::CommandBarPayload>(reloaded.value().find_control(model::ObjectId{2})->payload);
    expect(decoded.buttons.front().action == original.buttons.front().action, "Named command target and metadata must survive BIN");
    const auto result = source::serialize_form_xml(reloaded.value());
    expect(result.ok() && result.value().find("<RelatedInformationRegisterAction ") != std::string::npos &&
        result.value().find("b5ee9460-dce9-11d5-a3c1-0050bae0a776") == std::string::npos,
        "XML must expose the named action, without the platform factory");
    const auto reparsed = source::parse_form_xml(result.value());
    expect(reparsed.ok(), reparsed ? "" : reparsed.diagnostics().front().message);
}

void test_generated_submenu_platform85_round_trip() {
    model::Form form;
    form.id = model::ObjectId{1};
    form.name = "GeneratedSubmenu";
    for (std::uint64_t id = 2; id < 14; ++id)
        form.children.push_back(model::ControlRef{model::ObjectId{id}});
    model::OrdinaryFormDocument document(std::move(form));
    model::ControlNode command_bar{model::ObjectId{2}, "Tools", model::CommandBarPayload{}};
    model::CommandBarButton submenu;
    submenu.name = "Actions";
    submenu.type = model::CommandBarButtonKind::submenu;
    model::CommandBarButton action;
    action.name = "Run";
    action.action = model::CommandBarAction{"RunClick", "", {}, {}, {}};
    submenu.buttons.push_back(std::move(action));
    std::get<model::CommandBarPayload>(command_bar.payload).buttons.push_back(std::move(submenu));
    document.add_control(std::move(command_bar));
    for (std::uint64_t id = 3; id < 14; ++id) {
        model::ControlNode button{model::ObjectId{id}, "Button" + std::to_string(id), model::ButtonPayload{}};
        button.position.left.set(static_cast<std::int32_t>(id * 10));
        document.add_control(std::move(button));
    }
    document.set_module(model::FormModule{"procedure RunClick()\nendprocedure\n"});
    const auto original = oof::save_form_bin(document);
    expect(original.ok(), "twelve-control menu baseline must build");
    auto container = formbin::parse_container(original.value());
    auto form_file = std::find_if(container.files.begin(), container.files.end(),
        [](const auto& file) { return file.name == "form"; });
    expect(form_file != container.files.end() && form_file->payload.size() >= 3,
        "twelve-control form stream must exist");
    const std::string text(form_file->payload.begin() + 3, form_file->payload.end());
    auto payload = oof::storage::list_stream::parse(text);
    auto& records = payload.items[1].items[2].items[2].items;
    expect(records.size() == 13, "baseline must contain twelve control records");
    auto& menu = records[1].items[2].items[1].items[7];
    const auto action_count = static_cast<std::size_t>(std::stoul(menu.items[4].atom));
    expect(action_count == 2 && menu.items[5 + action_count].atom == "2",
        "menu must contain a submenu action, nested action and two collections");
    auto& root_group = menu.items[6 + action_count];
    auto& nested_group = menu.items[7 + action_count];
    const auto action_guid = root_group.items[5].atom;
    auto record = std::find_if(menu.items.begin() + 5, menu.items.begin() + 5 + action_count,
        [&](const auto& value) { return value.items[1].atom == action_guid; });
    expect(record != menu.items.begin() + 5 + action_count, "submenu action must be present");
    record->items[3] = oof::storage::list_stream::ListValue::raw_atom(
        "c93a51ed-b2d1-47f1-948d-38373f8710af");
    record->items[4] = oof::storage::list_stream::parse(
        "{4,b78f2e80-ec68-11d4-9dcf-0050bae2bc79,55,"
        "{1,99,b78f2e80-ec68-11d4-9dcf-0050bae2bc79,4,1},0,0}");
    nested_group.items[1] = oof::storage::list_stream::ListValue::raw_atom(
        "b78f2e80-ec68-11d4-9dcf-0050bae2bc79");
    nested_group.items[2] = oof::storage::list_stream::ListValue::raw_atom("55");
    root_group.items[6].items[4] = oof::storage::list_stream::parse(
        "{1,1,{\"ru\",\"Действия\"}}");
    root_group.items[6].items[5] = oof::storage::list_stream::ListValue::raw_atom("0");
    root_group.items[6].items[8] = oof::storage::list_stream::ListValue::raw_atom("100");
    const auto changed = oof::storage::list_stream::dump_listout(payload);
    form_file->payload.assign({0xef, 0xbb, 0xbf});
    form_file->payload.insert(form_file->payload.end(), changed.begin(), changed.end());

    const auto loaded = oof::load_form_bin(formbin::serialize_container(container), "GeneratedSubmenu");
    expect(loaded.ok() && loaded.value().reconstruction_complete() &&
        loaded.value().collections().controls.size() == 12,
        "generated submenu source must normalize with all twelve controls");
    const auto xml = source::serialize_form_xml(loaded.value());
    expect(xml.ok() && xml.value().find("<AutomaticText>") != std::string::npos &&
        xml.value().find("<Item language=\"ru\">Действия</Item>") != std::string::npos &&
        xml.value().find("<Generation context=\"Form\"/>") != std::string::npos &&
        xml.value().find("<Buttons commandGroup=\"Actions\">") != std::string::npos &&
        xml.value().find("<CommandBarButton name=\"Run\" type=\"Action\"") != std::string::npos,
        "named XML must retain submenu text and nested action");
    auto parsed = source::parse_form_xml(xml.value());
    expect(parsed.ok(), "generated submenu XML must parse without source Form.bin");
    parsed.value().set_module(loaded.value().module());
    const auto rebuilt = oof::save_form_bin(parsed.value());
    expect(rebuilt.ok(), "generated submenu XML must build independently");
    const auto readback = oof::load_form_bin(rebuilt.value(), "GeneratedSubmenu");
    expect(readback.ok(), "rebuilt generated submenu Form.bin must reload");
    const auto readback_xml = source::serialize_form_xml(readback.value());
    expect(readback_xml.ok() && readback_xml.value() == xml.value() &&
        readback.value().module().text == document.module().text,
        "generated submenu must survive independent named rebuild with module");

    const auto check_generated_variant = [&](bool alternative_marker, bool zero_context_flag,
                                             bool existing_context_reference) {
        auto variant_payload = payload;
        auto& variant_menu = variant_payload.items[1].items[2].items[2].items[1].items[2].items[1].items[7];
        const auto variant_action_count = static_cast<std::size_t>(std::stoul(variant_menu.items[4].atom));
        auto& variant_root = variant_menu.items[6 + variant_action_count];
        auto& variant_nested = variant_menu.items[7 + variant_action_count];
        const auto variant_guid = variant_root.items[5].atom;
        auto variant_record = std::find_if(variant_menu.items.begin() + 5,
            variant_menu.items.begin() + 5 + variant_action_count,
            [&](const auto& value) { return value.items[1].atom == variant_guid; });
        expect(variant_record != variant_menu.items.begin() + 5 + variant_action_count,
            "generated submenu variant must retain its action");
        if (alternative_marker) {
            constexpr std::string_view synthetic_marker = "12345678-1234-1234-1234-123456789abc";
            variant_record->items[4].items[1] = oof::storage::list_stream::ListValue::raw_atom(
                std::string(synthetic_marker));
            variant_nested.items[1] = oof::storage::list_stream::ListValue::raw_atom(
                std::string(synthetic_marker));
        }
        variant_record->items[4].items[3].items[3] = oof::storage::list_stream::ListValue::raw_atom(
            existing_context_reference ? "55" : "4");
        variant_record->items[4].items[3].items[4] = oof::storage::list_stream::ListValue::raw_atom(
            zero_context_flag ? "0" : "1");
        const auto variant_text = oof::storage::list_stream::dump_listout(variant_payload);
        auto variant_container = container;
        auto variant_form = std::find_if(variant_container.files.begin(), variant_container.files.end(),
            [](const auto& file) { return file.name == "form"; });
        expect(variant_form != variant_container.files.end(), "generated submenu variant must retain the form stream");
        variant_form->payload.assign({0xef, 0xbb, 0xbf});
        variant_form->payload.insert(variant_form->payload.end(), variant_text.begin(), variant_text.end());
        const auto variant_loaded = oof::load_form_bin(formbin::serialize_container(variant_container), "GeneratedSubmenu");
        expect(variant_loaded.ok() && variant_loaded.value().reconstruction_complete(),
            "generated submenu variant must normalize to a complete named model");
        const auto variant_xml = source::serialize_form_xml(variant_loaded.value());
        expect(variant_xml.ok() && variant_xml.value() != xml.value(),
            "generation variants must be visible as distinct named submenu properties");
        if (alternative_marker)
            expect(variant_xml.value().find("<Generation context=\"Form\"/>") != std::string::npos,
                "the displayed submenu can use its own collection");
        if (zero_context_flag)
            expect(variant_xml.value().find("<Generation context=\"Form\" automaticContext=\"false\"/>") != std::string::npos,
                "the explicit context variant must remain distinct");
        if (existing_context_reference)
            expect(variant_xml.value().find("<Generation context=\"CommandSource\" sourceId=\"55\"/>") != std::string::npos &&
                variant_xml.value().find("<CommandSource id=\"55\">") != std::string::npos &&
                variant_xml.value().find("<Buttons commandGroup=\"Actions\">") != std::string::npos,
                "a collection can supply the context while remaining the displayed command source");
        auto variant_parsed = source::parse_form_xml(variant_xml.value());
        expect(variant_parsed.ok(), "generated submenu variant XML must parse independently");
        variant_parsed.value().set_module(variant_loaded.value().module());
        const auto variant_rebuilt = oof::save_form_bin(variant_parsed.value());
        expect(variant_rebuilt.ok(), "generated submenu variant XML must rebuild independently");
        const auto variant_readback = oof::load_form_bin(variant_rebuilt.value(), "GeneratedSubmenu");
        expect(variant_readback.ok(), "generated submenu variant Form.bin must reload");
        const auto variant_readback_xml = source::serialize_form_xml(variant_readback.value());
        expect(variant_readback_xml.ok() && variant_readback_xml.value() == variant_xml.value() &&
            variant_readback.value().module().text == document.module().text,
            "generated submenu variant must retain XML and module after rebuild");
    };
    check_generated_variant(true, false, false);
    check_generated_variant(false, true, false);
    check_generated_variant(false, false, true);
}

void test_product_composition_roundtrip() {
    const auto document = button_document();
    const auto encoded = oof::save_form_bin(document);
    expect(encoded.ok(), "typed Button document must encode to Form.bin");
    expect(oof::save_form_bin(document).value() == encoded.value(), "Form.bin build must be deterministic");

    const auto container = formbin::parse_container(encoded.value());
    expect(container.files.size() == 2, "product Form.bin must contain two logical files");
    expect(container.files[0].name == "form", "form stream must be first");
    expect(container.files[1].name == "module", "module stream must be second");
    expect(container.files[0].created == 0 && container.files[0].modified == 0, "container timestamps must be deterministic");

    const auto decoded = oof::load_form_bin(encoded.value(), "Main");
    expect(decoded.ok(), "product Form.bin must decode into the typed model");
    expect(decoded.value().module().text == document.module().text, "module text must round-trip");
    expect(decoded.value().collections().controls.size() == 1, "Button must round-trip");
    const auto& control = decoded.value().collections().controls.front();
    expect(control.kind() == model::ControlKind::button, "control kind must remain Button");
    expect(control.name == "Run", "control name must round-trip");
    expect(control.position.left.value() == 10, "left position must round-trip");
    expect(control.position.top.value() == 20, "top position must round-trip");
    expect(control.position.width.value() == 100, "width must round-trip");
    expect(control.position.height.value() == 30, "height must round-trip");
    expect(!control.position.visible.value(), "visibility must round-trip");
    const auto* enabled = control.properties().find(model::PropertyId::from_name("Enabled"));
    expect(enabled != nullptr && !std::get<bool>(enabled->value), "Enabled=false must round-trip");
    expect(decoded.value().collections().events.size() == 1, "Button.Click must round-trip");
    expect(decoded.value().collections().events.front().handler == "RunClick", "event handler must round-trip");
    expect(oof::save_form_bin(decoded.value()).value() == encoded.value(), "load-save Form.bin must be byte-stable for the canonical slice");
}

void test_unknown_logical_file_is_rejected() {
    const auto encoded = oof::save_form_bin(button_document());
    expect(encoded.ok(), "fixture must encode");
    auto container = formbin::parse_container(encoded.value());
    container.files.push_back({"unknown", 0, 0, {0x01}});
    const auto decoded = oof::load_form_bin(formbin::serialize_container(container));
    expect(!decoded, "unknown logical file must fail closed");
    expect(decoded.diagnostics().front().code == "OOF1202", "unknown logical file diagnostic mismatch");

    for (auto& file : container.files) {
        if (file.name == "module") file.payload = {0xff};
        if (file.name == "form") file.payload = {'{'};
    }
    const auto report = oof::load_form_bin(formbin::serialize_container(container));
    expect(!report && report.diagnostics().size() == 3 &&
        report.diagnostics()[0].code == "OOF1202" && report.diagnostics()[1].code == "OOF1204" &&
        report.diagnostics()[2].code == "OOF1203",
        "container, module and form diagnostics must appear in one report");
}

void test_form_and_module_streams_can_be_edited_independently() {
    const auto original = button_document();
    const auto packed = oof::save_form_bin(original);
    expect(packed.ok(), "fixture must encode");
    const auto original_streams = formbin::parse_container(packed.value());
    const auto& form_bytes = original_streams.files.at(0).payload;
    const auto& module_bytes = original_streams.files.at(1).payload;

    auto form = oof::load_form_stream(form_bytes, "Main");
    auto module = oof::load_form_module(module_bytes);
    expect(form.ok() && form.value().module().text.empty(), "form stream must load as an independent object");
    expect(module.ok() && module.value().text == original.module().text, "the module must load separately as BSL text");
    form.value().set_module(module.take_value());
    expect(oof::save_form_bin(form.value()).value() == packed.value(), "combining the streams must recover the same container");

    const model::OrdinaryFormDocument::ObjectKey button{model::ObjectCategory::control, model::ObjectId{2}};
    const auto caption = model::PropertyId::from_name("Caption");
    expect(form.value().set_prop_val(button, caption, std::string{"Launch"}) == model::PropertyMutationStatus::applied,
        "a named property of the loaded graph must be editable");
    const auto changed_form = oof::save_form_stream(form.value());
    expect(changed_form.ok() && changed_form.value() != form_bytes, "changing a control must change the form stream");
    expect(oof::save_form_module(form.value().module()).value() == module_bytes,
        "changing a control must preserve the module stream");

    form.value().set_module(model::FormModule{"// edited\n"});
    const auto changed_module = oof::save_form_module(form.value().module());
    expect(changed_module.ok() && changed_module.value() != module_bytes, "changing BSL must change the module stream");
    expect(oof::save_form_stream(form.value()).value() == changed_form.value(), "changing BSL must preserve the form stream");
    const auto rebuilt = formbin::parse_container(oof::save_form_bin(form.value()).value());
    expect(rebuilt.files.at(0).payload == changed_form.value() && rebuilt.files.at(1).payload == changed_module.value(),
        "Form.bin must use the same streams as the individual writers");

    form.value().set_module(model::FormModule{std::string{"\xff", 1}});
    expect(oof::save_form_stream(form.value()).ok() && !oof::save_form_module(form.value().module()) && !oof::save_form_bin(form.value()),
        "malformed BSL must prevent saving the module or container while allowing an independent form save");
}

void test_module_newlines_are_canonical_at_container_boundary() {
    const auto with_module = [](std::string text) {
        auto document = button_document();
        document.set_module(model::FormModule{std::move(text)});
        return document;
    };
    const std::string lf = "first\nsecond\nlast";
    const std::string crlf = "first\r\nsecond\r\nlast";
    const std::string mixed = "first\r\nsecond\nlast";
    const auto lf_bytes = oof::save_form_bin(with_module(lf));
    const auto crlf_bytes = oof::save_form_bin(with_module(crlf));
    const auto mixed_bytes = oof::save_form_bin(with_module(mixed));
    expect(lf_bytes.ok() && crlf_bytes.ok() && mixed_bytes.ok(), "module newline variants must encode");
    expect(lf_bytes.value() == crlf_bytes.value() && lf_bytes.value() == mixed_bytes.value(),
        "LF, CRLF, and mixed module input must produce identical Form.bin bytes");

    const auto container = formbin::parse_container(lf_bytes.value());
    const auto module = std::find_if(container.files.begin(), container.files.end(),
        [](const auto& file) { return file.name == "module"; });
    expect(module != container.files.end(), "module stream must exist");
    const std::string stored(module->payload.begin() + 3, module->payload.end());
    expect(stored == crlf, "Form.bin module stream must use canonical CRLF");

    const auto decoded = oof::load_form_bin(lf_bytes.value(), "Main");
    expect(decoded.ok() && decoded.value().module().text == lf,
        "module load must expose LF while preserving a final unterminated line");
    const auto repeated = oof::save_form_bin(decoded.value());
    expect(repeated.ok() && repeated.value() == lf_bytes.value(), "module save/load/save must be idempotent");

    auto empty_document = with_module("");
    const auto empty_bytes = oof::save_form_bin(empty_document);
    expect(empty_bytes.ok(), "empty module must encode");
    const auto empty_decoded = oof::load_form_bin(empty_bytes.value(), "Main");
    expect(empty_decoded.ok() && empty_decoded.value().module().text.empty(), "empty module must remain empty");
}

void test_common_appearance_and_editor_qualifiers_round_trip() {
    constexpr auto input = R"XML(<Form id="1" name="CommonProperties" ordinaryFormVersion="2.1">
      <Attributes>
        <Attribute id="20" name="Quantity"><TypeDomain><Entry term="numeric" length="8" precision="2" nonNegative="true"/></TypeDomain></Attribute>
        <Attribute id="21" name="Rows"><TypeDomain><Entry term="valueTable"/></TypeDomain></Attribute>
      </Attributes>
      <ChildItems>
        <Button id="2" name="Run"><Position/><Transparent>true</Transparent></Button>
        <LabelDecoration id="3" name="Label"><Position/>
          <HorizontalAlign type="HorizontalAlign" member="Left"/>
          <FieldBackColor kind="styleReference" styleName="StyleColors.FieldBackColor"/>
          <FieldTextColor kind="absolute" red="19" green="10" blue="66"/>
        </LabelDecoration>
        <InputField id="4" name="Quantity"><DataPath attributeId="20"/><Position/></InputField>
        <Table id="5" name="Rows"><DataPath attributeId="21"/><Position/><Columns>
          <Column name="Amount"><DataPath>Amount</DataPath><Header/>
            <Control type="InputField">
              <ValueType><Entry term="numeric" length="8" precision="2" nonNegative="true"/></ValueType>
              <HorizontalAlign type="HorizontalAlign" member="Right"/>
              <VerticalAlign type="VerticalAlign" member="Bottom"/>
              <ChoiceListHeight>7</ChoiceListHeight><ChoiceListWidth>40</ChoiceListWidth>
              <IncompleteChoiceMode type="IncompleteChoiceMode" member="OnActivate"/>
            </Control>
          </Column>
        </Columns></Table>
      </ChildItems>
    </Form>)XML";
    const auto document = source::parse_form_xml(input);
    expect(document.ok(), document ? "named properties must parse" : document.diagnostics().front().message);
    const auto bin = oof::save_form_bin(document.value());
    expect(bin.ok(), bin ? "named properties must build" : bin.diagnostics().front().message);
    const auto read = oof::load_form_bin(bin.value(), "CommonProperties");
    expect(read.ok() && read.value().reconstruction_complete(), "fresh form must read completely");
    const auto expected = source::serialize_form_xml(document.value());
    const auto actual = source::serialize_form_xml(read.value());
    expect(expected.ok() && actual.ok() && expected.value() == actual.value(),
        "button transparency, label field colors and both editor types must round-trip from XML alone");
}

void test_module_utf8_validation() {
    auto document = button_document();
    const std::string valid = "Процедура Проверка()\n// Ω " "\xf0\x9f\x92\xa1" "\nКонецПроцедуры\n";
    document.set_module(model::FormModule{valid});
    const auto valid_bytes = oof::save_form_bin(document);
    expect(valid_bytes.ok(), "valid Unicode module must encode");
    const auto valid_decoded = oof::load_form_bin(valid_bytes.value(), "Main");
    expect(valid_decoded.ok() && valid_decoded.value().module().text == valid,
        "valid Unicode module and canonical line endings must survive loading");

    const std::vector<std::string> invalid_values{
        std::string("\xff", 1),                 // Invalid leading byte.
        std::string("\xe2\x82", 2),           // Truncated multibyte character.
        std::string("\xc0\xaf", 2),           // Overlong encoding.
        std::string("\xed\xa0\x80", 3),       // UTF-16 surrogate.
        std::string("\xe2\x28\xa1", 3),       // Invalid continuation.
        std::string("\xf4\x90\x80\x80", 4), // Code point outside Unicode.
        std::string("valid\n") + std::string("\x80", 1), // Invalid byte after valid text.
    };
    for (const auto& invalid : invalid_values) {
        document.set_module(model::FormModule{invalid});
        const auto rejected_save = oof::save_form_bin(document);
        expect(!rejected_save && !rejected_save.diagnostics().empty() &&
                   rejected_save.diagnostics().front().code == "OOF1204" &&
                   rejected_save.diagnostics().front().path == "Form.bin/module",
            "saving a malformed UTF-8 module must fail with a module diagnostic");

        for (const bool has_bom : {false, true}) {
            auto container = formbin::parse_container(valid_bytes.value());
            auto module = std::find_if(container.files.begin(), container.files.end(),
                [](const auto& file) { return file.name == "module"; });
            expect(module != container.files.end(), "module fixture must exist");
            module->payload.clear();
            if (has_bom) module->payload.insert(module->payload.end(), {0xef, 0xbb, 0xbf});
            module->payload.insert(module->payload.end(), invalid.begin(), invalid.end());
            const auto rejected_load = oof::load_form_bin(formbin::serialize_container(container), "Main");
            expect(!rejected_load && !rejected_load.diagnostics().empty() &&
                       rejected_load.diagnostics().front().code == "OOF1204" &&
                       rejected_load.diagnostics().front().path == "Form.bin/module",
                "loading malformed UTF-8 module with or without BOM must fail closed");
        }
    }

    auto bom_container = formbin::parse_container(valid_bytes.value());
    auto module = std::find_if(bom_container.files.begin(), bom_container.files.end(),
        [](const auto& file) { return file.name == "module"; });
    expect(module != bom_container.files.end(), "Unicode module fixture must exist");
    const std::string with_crlf = "Строка Ω\r\n";
    module->payload.assign({0xef, 0xbb, 0xbf});
    module->payload.insert(module->payload.end(), with_crlf.begin(), with_crlf.end());
    const auto bom_decoded = oof::load_form_bin(formbin::serialize_container(bom_container), "Main");
    expect(bom_decoded.ok() && bom_decoded.value().module().text == "Строка Ω\n",
        "UTF-8 BOM and CRLF module must load as Unicode with canonical line endings");
    module->payload.assign(with_crlf.begin(), with_crlf.end());
    const auto no_bom_decoded = oof::load_form_bin(formbin::serialize_container(bom_container), "Main");
    expect(no_bom_decoded.ok() && no_bom_decoded.value().module().text == "Строка Ω\n",
        "UTF-8 module without BOM must load with canonical line endings");

    const std::string embedded_marker = "Строка " "\xef\xbb\xbf" "Ω\n";
    module->payload.assign({0xef, 0xbb, 0xbf, 0xef, 0xbb, 0xbf});
    module->payload.insert(module->payload.end(), embedded_marker.begin(), embedded_marker.end());
    const auto duplicate_bom = oof::load_form_bin(formbin::serialize_container(bom_container), "Main");
    expect(duplicate_bom.ok() && duplicate_bom.value().module().text == embedded_marker,
        "duplicate leading UTF-8 signatures must be removed without touching the BSL text");
    const auto rebuilt = oof::save_form_bin(duplicate_bom.value());
    expect(rebuilt.ok(), "normalized module must be writable");
    const auto reloaded = oof::load_form_bin(rebuilt.value(), "Main");
    expect(reloaded.ok() && reloaded.value().module().text == embedded_marker,
        "normalized module must survive a second load");
}

}  // namespace

int main() {
    try {
        test_unmapped_source_fields_keep_form_incomplete();
        test_generated_submenu_platform85_round_trip();
        test_related_information_register_action_round_trip();
        test_product_composition_roundtrip();
        test_label_pictures_roundtrip();
        test_button_base_state_normalization();
        test_common_appearance_and_editor_qualifiers_round_trip();
        test_unknown_logical_file_is_rejected();
        test_form_and_module_streams_can_be_edited_independently();
        test_module_newlines_are_canonical_at_container_boundary();
        test_module_utf8_validation();
    } catch (const std::exception& error) {
        std::cerr << "form bin tests: FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "form bin tests: PASS\n";
    return 0;
}

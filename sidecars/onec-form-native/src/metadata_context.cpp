#include "oof/metadata_context.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>

#include "oof/model/metamodel.hpp"

namespace oof {
namespace {

constexpr std::int64_t list_filter_key = -60001;
constexpr std::string_view filter_item_type_id = "3bffcd36-90c6-4cac-958f-ee9b65288c98";
const model::TypeDomainPatternValue list_filter_item_type{{model::TypeDomainEntry{
    .term = model::TypeDomainTerm::object,
    .type_uuid = model::UuidValue{std::string(filter_item_type_id)},
    .type_name = model::QualifiedName{"FilterItem"}}}};

bool information_register_list(const MetadataTypeDescriptor& owner) {
    return owner.category == "List" &&
        owner.name.starts_with(model::metamodel::information_register_list_table_extension.generated_type_prefix);
}
constexpr std::int64_t register_records_key = -8;
constexpr std::string_view register_records_name = "RegisterRecords";

constexpr model::metamodel::TableSourceFieldDescriptor criterion_select_value_field{
    "SelectValue", -60002, u8"ЗначениеОтбора"};

constexpr std::array list_filter_properties{
    model::metamodel::TableSourceFieldDescriptor{"Value", -2},
    model::metamodel::TableSourceFieldDescriptor{"Use", -3},
    model::metamodel::TableSourceFieldDescriptor{"ValueFrom", -4},
    model::metamodel::TableSourceFieldDescriptor{"ValueTo", -5},
    model::metamodel::TableSourceFieldDescriptor{"ComparisonType", -6},
};

Diagnostic error(std::string path, std::string expected, std::string actual, std::string message) {
    return {"OOF3001", DiagnosticSeverity::error, {}, std::move(path), {},
        std::move(expected), std::move(actual), std::move(message)};
}

bool valid_uuid(std::string_view text) noexcept {
    if (text.size() != 36) return false;
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (index == 8 || index == 13 || index == 18 || index == 23) {
            if (text[index] != '-') return false;
        } else if (!((text[index] >= '0' && text[index] <= '9') ||
                     (text[index] >= 'a' && text[index] <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool nonzero_uuid(std::string_view text) noexcept {
    return std::ranges::any_of(text, [](char value) { return value != '0' && value != '-'; });
}

std::string member_key(const model::UuidValue& owner, std::string_view name, MetadataMemberScope scope) {
    std::string key = owner.canonical;
    key.push_back('\0');
    key.push_back(static_cast<char>(scope));
    key.append(name);
    return key;
}

std::string member_key(const model::UuidValue& owner, const MetadataMemberKey& member, MetadataMemberScope scope) {
    std::string key = owner.canonical;
    key.push_back('\0');
    key.push_back(static_cast<char>(scope));
    if (const auto* uuid = std::get_if<model::UuidValue>(&member)) key += "u:" + uuid->canonical;
    else key += "n:" + std::to_string(std::get<std::int64_t>(member));
    return key;
}

std::string key_description(const MetadataMemberKey& key) {
    if (const auto* id = std::get_if<model::UuidValue>(&key)) return id->canonical;
    return std::to_string(std::get<std::int64_t>(key));
}

std::optional<model::UuidValue> singular_object_uuid(const model::TypeDomainPatternValue& type) {
    if (type.entries.size() != 1) return std::nullopt;
    const auto& entry = type.entries.front();
    if ((entry.term != model::TypeDomainTerm::object && entry.term != model::TypeDomainTerm::reference) ||
        !entry.type_uuid) return std::nullopt;
    return entry.type_uuid;
}

const MetadataMemberDescriptor* platform_object_member(const MetadataTypeDescriptor& owner,
    std::string_view name, const MetadataMemberKey* key) {
    // ReportObjInfo exposes this member on the object, independently of the
    // configuration's ChildObjects and of the ordinary form extension.
    static const MetadataMemberDescriptor composer{
        {}, "SettingsComposer", model::UuidValue{"b9754f01-29e9-11d6-a3c7-0050bae0a776"},
        model::TypeDomainPatternValue{{model::TypeDomainEntry{.term = model::TypeDomainTerm::object,
            .type_uuid = model::UuidValue{std::string(settings_composer_type_id)}}}}, {}};
    if (owner.category == "Object" && owner.name.starts_with("ReportObject.") &&
        (key ? *key == composer.key : name == composer.name)) return &composer;
    return nullptr;
}

Result<MetadataPath> path_failure(std::string path, std::string expected, std::string actual, std::string message) {
    return Result<MetadataPath>::failure({error(std::move(path), std::move(expected), std::move(actual), std::move(message))});
}

struct MemberSelector {
    std::string_view name;
    const MetadataMemberKey* key = nullptr;

    [[nodiscard]] bool matches(const model::metamodel::TableSourceFieldDescriptor& field) const {
        return key ? *key == MetadataMemberKey{field.storage_identity} : name == field.name;
    }

    [[nodiscard]] std::string describe() const {
        return key ? key_description(*key) : std::string(name);
    }
};

MetadataMemberDescriptor standard_object_descriptor(const model::UuidValue& owner_id,
    const model::metamodel::TableSourceFieldDescriptor& field) {
    MetadataMemberDescriptor descriptor{owner_id, std::string(field.name), field.storage_identity, {}, {}};
    if (field.leaf_term)
        descriptor.type = model::TypeDomainPatternValue{{model::TypeDomainEntry{.term = *field.leaf_term}}};
    return descriptor;
}

std::span<const model::metamodel::TableSourceFieldDescriptor> standard_list_filter_fields(
    const MetadataTypeDescriptor* owner, std::optional<model::FormExtensionKind> main_extension = std::nullopt,
    const std::optional<model::QualifiedName>& declared_type = std::nullopt) {
    using model::metamodel::TableSourceFieldDescriptor;
    static constexpr std::array catalog_fields{
        model::metamodel::catalog_list_fields[0], model::metamodel::catalog_list_fields[1],
        TableSourceFieldDescriptor{"Owner", -5},
        TableSourceFieldDescriptor{"Ref", -8, u8"Ссылка"},
    };
    static constexpr std::array accounting_fields{
        TableSourceFieldDescriptor{"Account", -10, u8"Счет"}, model::metamodel::register_list_fields[1],
    };
    struct Profile {
        std::string_view family;
        model::FormExtensionKind extension;
        std::span<const TableSourceFieldDescriptor> fields;
    };
    static constexpr std::array profiles{
        Profile{"CatalogList", model::FormExtensionKind::catalog_list, catalog_fields},
        Profile{"AccountingRegisterList", model::FormExtensionKind::accounting_register_record_list, accounting_fields},
        Profile{"FilterCriterionList", model::FormExtensionKind::filter_criterion_list,
            std::span{&criterion_select_value_field, 1}},
    };
    const std::string_view type_name = owner ? std::string_view{owner->name}
        : declared_type ? std::string_view{declared_type->value} : std::string_view{};
    const auto separator = type_name.find('.');
    const auto family = type_name.substr(0, separator);
    const auto profile = std::ranges::find_if(profiles, [&](const auto& candidate) {
        if (owner)
            return owner->category == "List" && separator != std::string_view::npos && family == candidate.family;
        return main_extension == candidate.extension && (!declared_type || family == candidate.family);
    });
    return profile != profiles.end() ? profile->fields : std::span<const TableSourceFieldDescriptor>{};
}

Result<MetadataPath> list_filter_path(const MetadataContext* context, const MetadataTypeDescriptor* owner,
    std::span<const model::metamodel::TableSourceFieldDescriptor> standard_fields,
    MemberSelector field, std::optional<MemberSelector> property, std::size_t offset = 0,
    std::string_view root_name = "Filter", std::int64_t root_key = list_filter_key) {
    const auto field_path = "$/Path/" + std::to_string(offset + 1);
    const auto lookup = [&](MetadataMemberScope scope) -> const MetadataMemberDescriptor* {
        if (!owner || !context) return nullptr;
        return field.key ? context->lookup_member(owner->owner_id, *field.key, scope)
                         : context->lookup_member(owner->owner_id, field.name, scope);
    };
    const auto* member = lookup(property ? MetadataMemberScope::object : MetadataMemberScope::list_filter_item);
    const auto* criterion = property && root_key == list_filter_key ? lookup(MetadataMemberScope::list_filter) : nullptr;
    if (member && criterion)
        return path_failure(field_path, "one list filter field or criterion", field.describe(),
            "List filter field is ambiguous in its owner");
    const auto* indexed = member ? member : criterion;
    const auto standard = std::ranges::find_if(standard_fields, [&](const auto& descriptor) { return field.matches(descriptor); });
    const auto* portable_uuid = !owner && field.key ? std::get_if<model::UuidValue>(field.key) : nullptr;
    MetadataPath resolved;
    resolved.keys.emplace_back(root_key);
    resolved.members.emplace_back(root_name);
    resolved.member_types.resize(property ? 3 : 2);
    if (indexed) {
        if (!field.name.empty() && field.name != indexed->name)
            return path_failure(field_path, "filter field name matching the UUID in its owner",
                std::string(field.name), "Named list filter field conflicts with its UUID");
        resolved.keys.push_back(indexed->key);
        resolved.members.push_back(indexed->name);
        resolved.member_types[1] = indexed->type;
    } else if (standard != standard_fields.end()) {
        resolved.keys.emplace_back(standard->storage_identity);
        resolved.members.emplace_back(standard->name);
    } else if (portable_uuid && valid_uuid(portable_uuid->canonical) && nonzero_uuid(portable_uuid->canonical)) {
        resolved.keys.push_back(*portable_uuid);
        resolved.members.emplace_back(field.name);
    } else {
        return path_failure(field_path, "filter field of the current list", field.describe(),
            "List filter field does not resolve in the current owner context");
    }
    if (!property) {
        resolved.leaf_type = list_filter_item_type;
        resolved.member_types.back() = list_filter_item_type;
        return Result<MetadataPath>::success(std::move(resolved));
    }
    const auto found = std::ranges::find_if(list_filter_properties,
        [&](const auto& descriptor) { return property->matches(descriptor); });
    const bool criterion_select_value = standard != standard_fields.end() && &*standard == &criterion_select_value_field;
    if (found == list_filter_properties.end() || (criterion_select_value && found->name != "Value"))
        return path_failure("$/Path/" + std::to_string(offset + 2), "named list filter property",
            property->describe(), "List filter property is unknown");
    resolved.keys.emplace_back(found->storage_identity);
    resolved.members.emplace_back(found->name);
    if (found->name == "Use") {
        resolved.leaf_type = model::TypeDomainPatternValue{{model::TypeDomainEntry{.term = model::TypeDomainTerm::boolean}}};
        resolved.member_types.back() = resolved.leaf_type;
    }
    return Result<MetadataPath>::success(std::move(resolved));
}

bool document_object(const MetadataTypeDescriptor& owner) {
    return owner.category == "Object" && owner.name.starts_with("DocumentObject.");
}

Result<MetadataPath> register_records_path(const MetadataContext* context, const MetadataTypeDescriptor* owner,
    MemberSelector record_set, std::size_t offset = 0) {
    const auto path = "$/Path/" + std::to_string(offset + 1);
    MetadataPath resolved;
    resolved.keys.emplace_back(register_records_key);
    resolved.members.emplace_back(register_records_name);
    resolved.member_types.resize(2);
    if (owner && context) {
        const auto* member = record_set.key
            ? context->lookup_member(owner->owner_id, *record_set.key, MetadataMemberScope::register_records)
            : context->lookup_member(owner->owner_id, record_set.name, MetadataMemberScope::register_records);
        if (!member || (!record_set.name.empty() && record_set.name != member->name))
            return path_failure(path, "register name and UUID declared in Document.RegisterRecords", record_set.describe(),
                "Register record set does not resolve in the current document");
        resolved.keys.push_back(member->key);
        resolved.members.push_back(member->name);
        resolved.member_types.back() = member->type;
        resolved.leaf_type = member->type;
    } else {
        const auto* uuid = record_set.key ? std::get_if<model::UuidValue>(record_set.key) : nullptr;
        if (!uuid || !valid_uuid(uuid->canonical) || !nonzero_uuid(uuid->canonical))
            return path_failure(path, "nonzero register metadata UUID", record_set.describe(),
                "Portable register record set binding requires its register UUID");
        resolved.keys.push_back(*uuid);
        resolved.members.emplace_back(record_set.name);
    }
    return Result<MetadataPath>::success(std::move(resolved));
}

constexpr std::string_view composition_settings_type_id = "3c72ff56-7e04-4385-bc03-92d4bd6c351c";

std::optional<model::TypeDomainPatternValue> table_current_data_root(
    std::optional<model::TableSourceExtensionKind> source) {
    if (source == model::TableSourceExtensionKind::report_filter) return list_filter_item_type;
    if (source != model::TableSourceExtensionKind::composition_settings) return std::nullopt;
    return model::TypeDomainPatternValue{{model::TypeDomainEntry{.term = model::TypeDomainTerm::object,
        .type_uuid = model::UuidValue{std::string(composition_settings_type_id)}}}};
}

Result<MetadataPath> table_row_filter_path(std::optional<model::TableSourceExtensionKind> source,
    MemberSelector field, MemberSelector property, const model::TypeDomainPatternValue* row_type,
    const MetadataContext* context) {
    if (source != model::TableSourceExtensionKind::tabular_section)
        return path_failure("$/Path", "table with a tabular section source", {}, "RowFilter requires a tabular section");
    const auto id = row_type ? singular_object_uuid(*row_type) : std::nullopt;
    const auto* owner = id && context ? context->lookup_type(*id) : nullptr;
    return list_filter_path(context, owner, {}, field, property, 0, "RowFilter", table_row_filter_key);
}

}  // namespace

const MetadataContext& MetadataContext::platform_bindings() {
    static const auto context = [] {
        constexpr auto composer = settings_composer_type_id;
        constexpr auto settings = composition_settings_type_id;
        constexpr std::string_view composition_filter = "f6841c6b-6c71-4c82-ae9e-d08b49db326c";
        constexpr std::string_view group_fields = "e2e2f2e9-e309-4212-9c70-3ab32dd93b4d";
        constexpr std::string_view selection = "a549d202-3b0a-420b-ab2b-6b396fd38da2";
        constexpr std::string_view order = "11743ff3-2db3-4cfc-9404-90ed8209437f";
        constexpr std::string_view report_builder = "0dda99d9-ae9f-43d2-b7ac-44f3fb0d4059";
        constexpr std::string_view available_fields = "9d9f5b23-a154-4b09-8a43-d8f7cbcff42e";
        constexpr auto standard_period = model::metamodel::standard_period_editor_types.front();
        constexpr auto beginning_date = model::metamodel::standard_beginning_date_editor_types.front();
        constexpr std::string_view standard_period_variant = "64918fa8-6f26-4dc3-90e6-b6d3f5b0087f";
        const std::array owners{
            std::pair{composer, "DataCompositionSettingsComposer"},
            std::pair{settings, "DataCompositionSettings"},
            std::pair{composition_filter, "DataCompositionFilter"},
            std::pair{group_fields, "DataCompositionGroupFields"},
            std::pair{selection, "DataCompositionSelection"},
            std::pair{order, "DataCompositionOrder"},
            std::pair{report_builder, "ReportBuilder"},
            std::pair{filter_item_type_id, "FilterItem"},
            std::pair{standard_period, "StandardPeriod"},
            std::pair{beginning_date, "StandardBeginningDate"},
        };
        struct Property {
            std::string_view owner;
            std::int64_t key;
            std::string_view name;
            std::string_view type;
            MetadataMemberScope scope = MetadataMemberScope::object;
            model::TypeDomainTerm term = model::TypeDomainTerm::object;
            model::DateQualifiers date{};
        };
        constexpr auto current_data = MetadataMemberScope::current_data;
        constexpr model::DateQualifiers date_only{true, false};
        // Identities in the Designer data path are independent of IContext ordinals.
        constexpr Property properties[]{
            {composer, 0, "Settings", settings},
            {settings, 0, "DataParameters", "6217eee1-6289-49d2-9315-d87888cd2d62"},
            {settings, 1, "Filter", composition_filter},
            {settings, 2, "Selection", selection},
            {settings, 3, "Order", order},
            {settings, 4, "ConditionalAppearance", "93de27ad-a2d8-4b10-a82b-483c9b0648fe"},
            {settings, 5, "OutputParameters", "3300f132-2b00-4f2d-a0bc-a1495d02d706"},
            {settings, 6, "UserFields", "58f85874-8948-4976-b0a6-b1b5fee095ba"},
            {composition_filter, 0, "FilterAvailableFields", available_fields},
            {group_fields, 0, "GroupFieldsAvailableFields", available_fields},
            {selection, 0, "SelectionAvailableFields", available_fields},
            {order, 0, "OrderAvailableFields", available_fields},
            {settings, 0, "ReportStructure", "9b6abf8b-0173-48e5-b0a0-83b21fcf63c5", current_data},
            {settings, 1, "Use", {}, current_data, model::TypeDomainTerm::boolean},
            {settings, 2, "DataParameters", "6217eee1-6289-49d2-9315-d87888cd2d62", current_data},
            {settings, 3, "Filter", composition_filter, current_data},
            {settings, 4, "GroupFields", group_fields, current_data},
            {settings, 5, "Selection", selection, current_data},
            {settings, 6, "Order", order, current_data},
            {settings, 7, "ConditionalAppearance", "93de27ad-a2d8-4b10-a82b-483c9b0648fe", current_data},
            {settings, 8, "OutputParameters", "3300f132-2b00-4f2d-a0bc-a1495d02d706", current_data},
            {settings, 9, "UserFields", "58f85874-8948-4976-b0a6-b1b5fee095ba", current_data},
            {report_builder, 0, "Filter", "4652c4ec-1d1d-4af4-b835-e33fcb43af8c"},
            {report_builder, 1, "AvailableFields", "4d599114-9432-447f-ab67-2d9aafbce68e"},
            {report_builder, 2, "Order", "0bbd3a56-3629-40a6-bf30-f3ea76d721a5"},
            {report_builder, 3, "SelectedFields", "12cf13c1-b5a6-4d5b-b089-f8faad42f56d"},
            {report_builder, 4, "RowDimensions", "c7a7b7cd-91cd-41cc-9790-e0e9fa39e766"},
            {report_builder, 5, "ColumnDimensions", "c7a7b7cd-91cd-41cc-9790-e0e9fa39e766"},
            {report_builder, 6, "ConditionalAppearance", "7dd764b6-b22f-4712-8edc-c0d634340e60"},
            {standard_period, 0, "Variant", standard_period_variant},
            {standard_period, 1, "StartDate", {}, MetadataMemberScope::object, model::TypeDomainTerm::date, date_only},
            {standard_period, 2, "EndDate", {}, MetadataMemberScope::object, model::TypeDomainTerm::date, date_only},
            {beginning_date, 1, "Date", {}, MetadataMemberScope::object, model::TypeDomainTerm::date, date_only},
        };
        std::vector<MetadataTypeDescriptor> types;
        std::vector<MetadataMemberDescriptor> members;
        for (const auto& [id, name] : owners)
            types.push_back({{std::string(id)}, {std::string(id)}, name, "Platform"});
        for (const auto& property : properties) {
            model::TypeDomainEntry entry;
            entry.term = property.term;
            entry.date = property.date;
            if (!property.type.empty()) entry.type_uuid = model::UuidValue{std::string(property.type)};
            members.push_back({{std::string(property.owner)}, std::string(property.name), property.key,
                model::TypeDomainPatternValue{{std::move(entry)}}, {}, property.scope});
        }
        for (const auto& property : list_filter_properties) {
            std::optional<model::TypeDomainPatternValue> type;
            if (property.name == "Use")
                type = model::TypeDomainPatternValue{{model::TypeDomainEntry{.term = model::TypeDomainTerm::boolean}}};
            members.push_back({{std::string(filter_item_type_id)}, std::string(property.name),
                property.storage_identity, std::move(type), {}, current_data});
        }
        auto bindings = create(std::move(types), std::move(members));
        if (!bindings) throw std::logic_error(bindings.diagnostics().front().message);
        return bindings.take_value();
    }();
    return context;
}

std::optional<Result<MetadataMemberDescriptor>> MetadataContext::resolve_standard_object_member(
    const model::TypeDomainPatternValue& owner, const model::DataPathMember& member) {
    const auto type_id = singular_object_uuid(owner);
    if (!type_id || !valid_uuid(type_id->canonical) || !nonzero_uuid(type_id->canonical) ||
        platform_bindings().lookup_type(*type_id)) return std::nullopt;
    const auto& type_name = owner.entries.front().type_name;
    if (!type_name) return std::nullopt;
    const auto fields = model::metamodel::standard_object_fields(type_name->value);
    const auto field = std::ranges::find(fields, member.name, &model::metamodel::TableSourceFieldDescriptor::name);
    if (field == fields.end()) return std::nullopt;
    if (member.uuid || member.has_accounting_qualifiers())
        return Result<MetadataMemberDescriptor>::failure({error("$/Path", "named standard object field", member.name,
            "Standard object member cannot carry a configuration UUID or accounting qualifiers")});
    auto descriptor = standard_object_descriptor({}, *field);
    if (member.type && descriptor.type && *member.type != *descriptor.type)
        return Result<MetadataMemberDescriptor>::failure({error("$/Path", "standard object member type", member.name,
            "Named standard object member TypeDomain conflicts with its descriptor")});
    return Result<MetadataMemberDescriptor>::success(std::move(descriptor));
}

Result<MetadataContext> MetadataContext::create(
    std::vector<MetadataTypeDescriptor> types,
    std::vector<MetadataMemberDescriptor> members) {
    if (types.size() > max_types || members.size() > max_members) {
        return Result<MetadataContext>::failure({error("$", "metadata within configured limits",
            std::to_string(types.size()) + " types, " + std::to_string(members.size()) + " members",
            "Metadata context exceeds its bounded descriptor limits")});
    }

    std::unordered_map<std::string, std::size_t> type_indices;
    std::unordered_set<std::string> type_names;
    std::unordered_set<std::string> type_owners;
    type_indices.reserve(types.size());
    type_names.reserve(types.size());
    for (std::size_t index = 0; index < types.size(); ++index) {
        const auto& type = types[index];
        if (!valid_uuid(type.type_id.canonical) || !nonzero_uuid(type.type_id.canonical) ||
            !valid_uuid(type.owner_id.canonical) || !nonzero_uuid(type.owner_id.canonical) || type.name.empty()) {
            return Result<MetadataContext>::failure({error("$/Types/" + std::to_string(index),
                "canonical nonzero UUIDs and nonempty name", type.name,
                "Metadata type descriptor is invalid")});
        }
        if (!type_indices.emplace(type.type_id.canonical, index).second) {
            return Result<MetadataContext>::failure({error("$/Types/" + std::to_string(index),
                "unique type UUID", type.type_id.canonical, "Metadata type UUID is duplicated")});
        }
        if (!type_names.insert(type.name).second)
            return Result<MetadataContext>::failure({error("$/Types/" + std::to_string(index),
                "unique generated type name", type.name, "Metadata type name is duplicated")});
        type_owners.insert(type.owner_id.canonical);
    }

    std::unordered_set<std::string> member_names;
    std::unordered_set<std::string> member_keys;
    for (std::size_t index = 0; index < members.size(); ++index) {
        const auto& member = members[index];
        if (!valid_uuid(member.owner_id.canonical) || !type_owners.contains(member.owner_id.canonical)) {
            return Result<MetadataContext>::failure({error("$/Members/" + std::to_string(index),
                "metadata object UUID declared as a type owner", member.owner_id.canonical,
                "Metadata member owner is unknown")});
        }
        if (member.name.empty()) {
            return Result<MetadataContext>::failure({error("$/Members/" + std::to_string(index),
                "nonempty member name", "empty", "Metadata member name is empty")});
        }
        // A common attribute and an ordinary attribute share the same name and UUID namespace.
        const auto scope = member.scope == MetadataMemberScope::common_attribute ? MetadataMemberScope::object : member.scope;
        const std::string scoped_name = member_key(member.owner_id, member.name, scope);
        if (!member_names.insert(scoped_name).second) {
            return Result<MetadataContext>::failure({error("$/Members/" + std::to_string(index),
                "unique member name per owner", member.name, "Metadata member name is duplicated")});
        }
        if (const auto* uuid = std::get_if<model::UuidValue>(&member.key)) {
            if (!valid_uuid(uuid->canonical) || !nonzero_uuid(uuid->canonical)) {
                return Result<MetadataContext>::failure({error("$/Members/" + std::to_string(index),
                    "canonical nonzero UUID member key", uuid->canonical, "Metadata member UUID key is invalid")});
            }
        }
        const std::string scoped_key = member_key(member.owner_id, member.key, scope);
        if (!member_keys.insert(scoped_key).second) {
            return Result<MetadataContext>::failure({error("$/Members/" + std::to_string(index),
                "unique member key per owner", key_description(member.key), "Metadata member key is duplicated")});
        }
        if (member.type && member.unresolved_type) {
            return Result<MetadataContext>::failure({error("$/Members/" + std::to_string(index),
                "either resolved or unresolved type", "both supplied", "Metadata member type is ambiguous")});
        }
        if ((member.type && member.type->entries.empty()) ||
            (member.unresolved_type && member.unresolved_type->value.empty()))
            return Result<MetadataContext>::failure({error("$/Members/" + std::to_string(index),
                "nonempty resolved type or unresolved qualified name", "empty", "Metadata member type is empty")});
        if (member.type) {
            for (const auto& entry : member.type->entries) {
                if (entry.type_uuid && (!valid_uuid(entry.type_uuid->canonical) || !nonzero_uuid(entry.type_uuid->canonical)))
                    return Result<MetadataContext>::failure({error("$/Members/" + std::to_string(index),
                        "canonical nonzero type UUID", entry.type_uuid->canonical, "Metadata member type UUID is invalid")});
            }
        }
    }

    std::unordered_map<std::string, std::size_t> member_name_indices;
    std::unordered_map<std::string, std::size_t> member_key_indices;
    member_name_indices.reserve(members.size());
    member_key_indices.reserve(members.size());
    for (std::size_t index = 0; index < members.size(); ++index) {
        const auto& member = members[index];
        member_name_indices.emplace(member_key(member.owner_id, member.name, member.scope), index);
        member_key_indices.emplace(member_key(member.owner_id, member.key, member.scope), index);
    }
    return Result<MetadataContext>::success(MetadataContext{
        std::move(types), std::move(members), std::move(type_indices), std::move(member_name_indices),
        std::move(member_key_indices)});
}

const MetadataTypeDescriptor* MetadataContext::lookup_type(const model::UuidValue& type_id) const {
    const auto found = type_indices_.find(type_id.canonical);
    return found == type_indices_.end() ? nullptr : &types_[found->second];
}

const MetadataMemberDescriptor* MetadataContext::lookup_member(
    const model::UuidValue& owner_id,
    std::string_view name, MetadataMemberScope scope) const {
    const auto found = member_name_indices_.find(member_key(owner_id, name, scope));
    return found == member_name_indices_.end() ? nullptr : &members_[found->second];
}

const MetadataMemberDescriptor* MetadataContext::lookup_member(
    const model::UuidValue& owner_id,
    const MetadataMemberKey& key, MetadataMemberScope scope) const {
    const auto found = member_key_indices_.find(member_key(owner_id, key, scope));
    return found == member_key_indices_.end() ? nullptr : &members_[found->second];
}

bool MetadataContext::is_unavailable_tabular_section_field(
    const MetadataTypeDescriptor& owner, const model::UuidValue& field_id) const {
    return owner.category == "TabularSection" &&
        std::ranges::none_of(members_, [&](const auto& member) {
            const auto* id = std::get_if<model::UuidValue>(&member.key);
            return id && *id == field_id;
        });
}

Result<MetadataPath> MetadataContext::resolve_names(
    const model::TypeDomainPatternValue& root,
    std::span<const std::string> names) const {
    return resolve(root, names, {}, true);
}

Result<MetadataPath> MetadataContext::resolve_keys(
    const model::TypeDomainPatternValue& root,
    std::span<const MetadataMemberKey> keys) const {
    return resolve(root, {}, keys, false);
}

std::optional<Result<MetadataPath>> MetadataContext::resolve_table_current_data(
    std::optional<model::TableSourceExtensionKind> source, std::span<const MetadataMemberKey> keys) {
    const auto root = table_current_data_root(source);
    if (!root || keys.empty()) return std::nullopt;
    return platform_bindings().resolve(*root, {}, keys, false, MetadataMemberScope::current_data);
}

std::optional<Result<MetadataPath>> MetadataContext::resolve_table_current_data(
    std::optional<model::TableSourceExtensionKind> source, std::span<const model::DataPathMember> members) {
    const auto root = table_current_data_root(source);
    if (!root || members.empty()) return std::nullopt;
    std::vector<std::string> names;
    names.reserve(members.size());
    for (const auto& member : members) names.push_back(member.name);
    auto resolved = platform_bindings().resolve(*root, names, {}, true, MetadataMemberScope::current_data);
    if (!resolved) return resolved;
    for (std::size_t index = 0; index < members.size(); ++index) {
        const auto& member = members[index];
        if ((member.uuid && MetadataMemberKey{*member.uuid} != resolved.value().keys[index]) ||
            (member.type && member.type != resolved.value().member_types[index])) {
            return path_failure("$/Path/" + std::to_string(index), "member matching its CurrentData descriptor",
                member.name, "Named CurrentData member conflicts with its owner");
        }
    }
    return resolved;
}

std::optional<Result<MetadataPath>> MetadataContext::resolve_table_row_filter(
    std::optional<model::TableSourceExtensionKind> source, std::span<const model::DataPathMember> members,
    const model::TypeDomainPatternValue* row_type, const MetadataContext* context) {
    if (members.empty() || members.front().name != "RowFilter" || members.front().uuid) return std::nullopt;
    if (members.size() != 3 || members[2].uuid)
        return path_failure("$/Path", "RowFilter, field and filter property", {}, "Invalid RowFilter member path");
    const auto key = members[1].uuid ? std::optional<MetadataMemberKey>{*members[1].uuid} : std::nullopt;
    return table_row_filter_path(source, {members[1].name, key ? &*key : nullptr}, {members[2].name}, row_type, context);
}

Result<MetadataPath> MetadataContext::resolve_table_row_filter(
    std::optional<model::TableSourceExtensionKind> source, std::span<const MetadataMemberKey> keys,
    const model::TypeDomainPatternValue* row_type, const MetadataContext* context) {
    if (keys.size() != 3 || keys.front() != MetadataMemberKey{table_row_filter_key})
        return path_failure("$/Path", "RowFilter, field key and filter property key", {}, "Invalid RowFilter member path");
    return table_row_filter_path(source, {{}, &keys[1]}, {{}, &keys[2]}, row_type, context);
}

std::optional<Result<MetadataPath>> MetadataContext::resolve_composite_path(
    const model::TypeDomainPatternValue& root, std::span<const model::DataPathMember> members,
    std::optional<model::FormExtensionKind> main_extension, const MetadataContext* context) {
    const bool filter = (members.size() == 2 || members.size() == 3) &&
        members.front().name == "Filter" && !members.front().uuid;
    const bool filter_item = filter && members.size() == 2;
    const bool register_records = members.size() == 2 && members.front().name == register_records_name && !members.front().uuid;
    if (!filter && !register_records) return std::nullopt;
    const auto type_id = singular_object_uuid(root);
    if (!type_id || !valid_uuid(type_id->canonical) || !nonzero_uuid(type_id->canonical) ||
        platform_bindings().lookup_type(*type_id)) return std::nullopt;
    const auto* owner = context ? context->lookup_type(*type_id) : nullptr;
    if (context && !owner)
        return path_failure("$/Path", "registered owner TypeId", type_id->canonical,
            "Composite binding owner type is not present in the metadata context");
    const auto member_key = members[1].uuid ? std::optional<MetadataMemberKey>{*members[1].uuid} : std::nullopt;
    const MemberSelector selector{members[1].name, member_key ? &*member_key : nullptr};
    if (register_records) {
        const auto& entry = root.entries.front();
        const bool offline_document = main_extension == model::FormExtensionKind::document &&
            (!entry.type_name || entry.type_name->value.starts_with("DocumentObject."));
        if (entry.term != model::TypeDomainTerm::object || !(owner ? document_object(*owner) : offline_document))
            return path_failure("$/Path", "document object with register movements", type_id->canonical,
                "RegisterRecords requires a document object owner");
    } else if (filter_item) {
        const auto& entry = root.entries.front();
        if (entry.term != model::TypeDomainTerm::object || !members[1].uuid ||
            (owner ? !information_register_list(*owner) :
                main_extension != model::FormExtensionKind::information_register_record_list ||
                members[1].type != list_filter_item_type ||
                (entry.type_name && !entry.type_name->value.starts_with(
                    model::metamodel::information_register_list_table_extension.generated_type_prefix))))
            return path_failure("$/Path", "typed FilterItem UUID on an InformationRegisterList owner", {},
                "Terminal Filter item requires an InformationRegisterList binding owner");
    } else if (owner) {
        if (owner->category != "List") return std::nullopt;
    } else if (const auto& name = root.entries.front().type_name) {
        const auto family = std::string_view{name->value}.substr(0, name->value.find('.'));
        if (!family.ends_with("List")) return std::nullopt;
    }

    if (filter && !filter_item && members[2].uuid)
        return path_failure("$/Path/2", "named list filter property", members[2].uuid->canonical,
            "List filter property cannot carry a configuration UUID");
    auto resolved = filter ? list_filter_path(context, owner,
        standard_list_filter_fields(owner, main_extension, root.entries.front().type_name), selector,
        filter_item ? std::nullopt : std::optional{MemberSelector{members[2].name}})
                           : register_records_path(context, owner, selector);
    if (!resolved) return resolved;
    for (std::size_t index = 0; index < members.size(); ++index) {
        const auto& declared_type = members[index].type;
        const auto& known_type = resolved.value().member_types[index];
        if (declared_type && known_type && *declared_type != *known_type)
            return path_failure("$/Path/" + std::to_string(index), "member type matching owner descriptor",
                members[index].name, "Named composite binding TypeDomain conflicts with its owner");
    }
    return resolved;
}

std::optional<Result<MetadataPath>> MetadataContext::resolve_composite_path(
    const model::TypeDomainPatternValue& root, std::span<const MetadataMemberKey> keys,
    std::optional<model::FormExtensionKind> main_extension) {
    const bool filter_item = keys.size() == 2 && keys.front() == MetadataMemberKey{list_filter_key} &&
        std::holds_alternative<model::UuidValue>(keys[1]) &&
        main_extension == model::FormExtensionKind::information_register_record_list;
    const bool filter = filter_item || (keys.size() == 3 && keys.front() == MetadataMemberKey{list_filter_key});
    const bool register_records = keys.size() == 2 && keys.front() == MetadataMemberKey{register_records_key} &&
        main_extension == model::FormExtensionKind::document;
    if (!filter && !register_records) return std::nullopt;
    const auto type_id = singular_object_uuid(root);
    if (!type_id || !valid_uuid(type_id->canonical) || !nonzero_uuid(type_id->canonical) ||
        platform_bindings().lookup_type(*type_id)) return std::nullopt;
    if (register_records) {
        if (root.entries.front().term != model::TypeDomainTerm::object) return std::nullopt;
        return register_records_path(nullptr, nullptr, {{}, &keys[1]});
    }
    if (filter_item && root.entries.front().term != model::TypeDomainTerm::object) return std::nullopt;
    return list_filter_path(nullptr, nullptr, standard_list_filter_fields(nullptr, main_extension, root.entries.front().type_name),
        {{}, &keys[1]}, filter_item ? std::nullopt : std::optional{MemberSelector{{}, &keys[2]}});
}

Result<MetadataPath> MetadataContext::resolve(
    const model::TypeDomainPatternValue& root,
    std::span<const std::string> names,
    std::span<const MetadataMemberKey> keys,
    bool by_name, MetadataMemberScope initial_scope) const {
    const std::size_t count = by_name ? names.size() : keys.size();
    if (count > max_path_depth)
        return path_failure("$/Path", "path depth within configured limit", std::to_string(count),
            "Metadata path exceeds its bounded depth");
    MetadataPath result;
    result.member_types.resize(count);
    if (by_name) result.members.assign(names.begin(), names.end());
    if (!by_name) result.keys.assign(keys.begin(), keys.end());
    if (count == 0) {
        result.leaf_type = root;
        return Result<MetadataPath>::success(std::move(result));
    }
    auto root_type = singular_object_uuid(root);
    if (!root_type)
        return path_failure("$/Path", "one unambiguous object or reference root type", std::to_string(root.entries.size()),
            "Metadata path root is not a singular resolvable object type");
    const auto& platform = platform_bindings();
    auto current_type = std::move(*root_type);
    for (std::size_t index = 0; index < count; ++index) {
        const auto* owner = platform.lookup_type(current_type);
        const auto& context = owner ? platform : *this;
        if (!owner) owner = lookup_type(current_type);
        if (!owner)
            return path_failure("$/Path/" + std::to_string(index), "registered TypeId for current owner",
                current_type.canonical, "Metadata path owner type is not present in this context");
        const auto scope = index == 0 ? initial_scope : MetadataMemberScope::object;
        const bool filter_item = index == 0 && count == 2 && root.entries.front().term == model::TypeDomainTerm::object &&
            information_register_list(*owner) &&
            (by_name || std::holds_alternative<model::UuidValue>(keys[index + 1]));
        const bool filter = scope == MetadataMemberScope::object && owner->category == "List" &&
            (filter_item || count - index == 3) &&
            (by_name ? names[index] == "Filter" : keys[index] == MetadataMemberKey{list_filter_key});
        const bool register_records = scope == MetadataMemberScope::object && document_object(*owner) && count - index == 2 &&
            (by_name ? names[index] == register_records_name : keys[index] == MetadataMemberKey{register_records_key});
        if (filter || register_records) {
            const auto selector = [&](std::size_t member_index) {
                return by_name ? MemberSelector{names[member_index]} : MemberSelector{{}, &keys[member_index]};
            };
            auto composite = filter
                ? list_filter_path(&context, owner, standard_list_filter_fields(owner),
                    selector(index + 1), filter_item ? std::nullopt : std::optional{selector(index + 2)}, index)
                : register_records_path(&context, owner, selector(index + 1), index);
            if (!composite) return composite;
            auto tail = composite.take_value();
            if (by_name)
                result.keys.insert(result.keys.end(), tail.keys.begin(), tail.keys.end());
            else
                result.members.insert(result.members.end(), tail.members.begin(), tail.members.end());
            std::ranges::move(tail.member_types, result.member_types.begin() + static_cast<std::ptrdiff_t>(index));
            result.leaf_type = std::move(tail.leaf_type);
            return Result<MetadataPath>::success(std::move(result));
        }
        const MemberSelector selector = by_name ? MemberSelector{names[index]} : MemberSelector{{}, &keys[index]};
        const auto* member = scope == MetadataMemberScope::object
            ? platform_object_member(*owner, selector.name, selector.key) : nullptr;
        const bool common_attributes_visible = scope == MetadataMemberScope::object &&
            (owner->category == "Object" || owner->category == "Ref" || owner->category == "Selection" ||
             owner->category == "Record" || owner->category == "RecordManager");
        const auto lookup_property = [&](const MemberSelector& property) {
            const auto lookup = [&](MetadataMemberScope member_scope) {
                return property.key ? context.lookup_member(owner->owner_id, *property.key, member_scope)
                    : context.lookup_member(owner->owner_id, property.name, member_scope);
            };
            const auto* indexed = lookup(scope);
            return !indexed && common_attributes_visible ? lookup(MetadataMemberScope::common_attribute) : indexed;
        };
        if (!member) member = lookup_property(selector);
        const std::string path = "$/Path/" + std::to_string(index);
        std::optional<MetadataMemberDescriptor> standard;
        if (scope == MetadataMemberScope::object && index + 1 == count) {
            const auto fields = model::metamodel::standard_object_fields(owner->name, owner->category);
            const auto field = std::ranges::find_if(fields, [&](const auto& candidate) {
                return selector.matches(candidate) || (member &&
                    (member->name == candidate.name || member->key == MetadataMemberKey{candidate.storage_identity}));
            });
            if (field != fields.end()) {
                const MetadataMemberKey key{field->storage_identity};
                const auto conflicts = [&](const MetadataMemberDescriptor* indexed) {
                    return indexed && (indexed->name != field->name || indexed->key != key);
                };
                if (conflicts(lookup_property({field->name})) || conflicts(lookup_property({{}, &key})))
                    return path_failure(path, "unambiguous standard object member identity", selector.describe(),
                        "Standard object member conflicts with a configured member of the same owner");
                const auto& owner_type = index == 0 ? root : *result.member_types[index - 1];
                const auto& declared_name = owner_type.entries.front().type_name;
                if (declared_name && declared_name->value != owner->name)
                    return path_failure(path, "standard object owner name matching its registered TypeId", declared_name->value,
                        "Declared standard object owner name conflicts with the metadata context");
                result.standard_terminal_owner = model::QualifiedName{owner->name};
                if (index != 0)
                    result.member_types[index - 1]->entries.front().type_name = result.standard_terminal_owner;
                if (!member) {
                    standard = standard_object_descriptor(owner->owner_id, *field);
                    if (field->name == "Ref" && document_object(*owner)) {
                        constexpr std::string_view reference_prefix = "DocumentRef.";
                        const auto suffix = std::string_view(owner->name).substr(std::string_view("DocumentObject.").size());
                        const auto reference = std::ranges::find_if(context.types(), [&](const auto& candidate) {
                            const std::string_view name = candidate.name;
                            return candidate.owner_id == owner->owner_id && candidate.category == "Ref" &&
                                name.starts_with(reference_prefix) && name.substr(reference_prefix.size()) == suffix;
                        });
                        if (reference != context.types().end())
                            standard->type = model::TypeDomainPatternValue{{model::TypeDomainEntry{
                                .term = model::TypeDomainTerm::object, .type_uuid = reference->type_id}}};
                    }
                    member = &*standard;
                }
            }
        }
        if (member == nullptr)
            return path_failure(path, "member declared by current owner", selector.describe(),
                "Metadata member does not resolve in the current owner context");
        if (by_name) result.keys.push_back(member->key);
        else result.members.push_back(member->name);
        result.member_types[index] = member->type;
        if (index + 1 == count) {
            result.leaf_type = member->type;
            result.unresolved_type = member->unresolved_type;
            return Result<MetadataPath>::success(std::move(result));
        }
        if (!member->type)
            return path_failure(path, "resolved object or reference type for intermediate member",
                member->unresolved_type ? member->unresolved_type->value : "untyped",
                "Metadata path cannot continue through an unresolved or untyped member");
        auto next_type = singular_object_uuid(*member->type);
        if (!next_type)
            return path_failure(path, "one object or reference UUID for intermediate member type",
                std::to_string(member->type->entries.size()),
                "Metadata path intermediate type is unknown or ambiguous");
        current_type = std::move(*next_type);
    }
    return path_failure("$/Path", "resolvable metadata path", "unreachable", "Metadata path resolution failed");
}

}  // namespace oof

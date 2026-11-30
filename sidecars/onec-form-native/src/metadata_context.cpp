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

constexpr std::array list_filter_properties{
    model::metamodel::TableSourceFieldDescriptor{"Value", -2},
    model::metamodel::TableSourceFieldDescriptor{"Use", -3},
    model::metamodel::TableSourceFieldDescriptor{"ValueFrom", -4},
    model::metamodel::TableSourceFieldDescriptor{"ValueTo", -5},
    model::metamodel::TableSourceFieldDescriptor{"ComparisonType", -6},
};

const model::metamodel::TableSourceFieldDescriptor* find_catalog_filter_field(
    std::string_view name, const MetadataMemberKey* key) {
    using model::metamodel::TableSourceFieldDescriptor;
    static constexpr TableSourceFieldDescriptor owner{"Owner", -5};
    const auto matches = [&](const TableSourceFieldDescriptor& field) {
        return key ? *key == MetadataMemberKey{field.storage_identity} : name == field.name;
    };
    const auto& fields = model::metamodel::catalog_list_fields;
    const auto field = std::ranges::find_if(fields, matches);
    if (field != fields.end()) return &*field;
    return matches(owner) ? &owner : nullptr;
}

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

std::string member_key(const model::UuidValue& owner, std::string_view name) {
    std::string key = owner.canonical;
    key.push_back('\0');
    key.append(name);
    return key;
}

std::string member_key(const model::UuidValue& owner, const MetadataMemberKey& member) {
    std::string key = owner.canonical;
    key.push_back('\0');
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

Result<MetadataPath> path_failure(std::string path, std::string expected, std::string actual, std::string message) {
    return Result<MetadataPath>::failure({error(std::move(path), std::move(expected), std::move(actual), std::move(message))});
}

}  // namespace

const MetadataContext& MetadataContext::platform_bindings() {
    static const auto context = [] {
        constexpr std::string_view composer = "cab0d12b-3c88-4993-8edc-8c3827cadc7d";
        constexpr std::string_view settings = "3c72ff56-7e04-4385-bc03-92d4bd6c351c";
        constexpr std::string_view composition_filter = "f6841c6b-6c71-4c82-ae9e-d08b49db326c";
        constexpr std::string_view selection = "a549d202-3b0a-420b-ab2b-6b396fd38da2";
        constexpr std::string_view order = "11743ff3-2db3-4cfc-9404-90ed8209437f";
        constexpr std::string_view report_builder = "0dda99d9-ae9f-43d2-b7ac-44f3fb0d4059";
        constexpr std::string_view available_fields = "9d9f5b23-a154-4b09-8a43-d8f7cbcff42e";
        const std::array owners{
            std::pair{composer, "DataCompositionSettingsComposer"},
            std::pair{settings, "DataCompositionSettings"},
            std::pair{composition_filter, "DataCompositionFilter"},
            std::pair{selection, "DataCompositionSelection"},
            std::pair{order, "DataCompositionOrder"},
            std::pair{report_builder, "ReportBuilder"},
        };
        struct Property {
            std::string_view owner;
            std::int64_t key;
            std::string_view name;
            std::string_view type;
        };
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
            {selection, 0, "SelectionAvailableFields", available_fields},
            {order, 0, "OrderAvailableFields", available_fields},
            {report_builder, 0, "Filter", "4652c4ec-1d1d-4af4-b835-e33fcb43af8c"},
            {report_builder, 1, "AvailableFields", "4d599114-9432-447f-ab67-2d9aafbce68e"},
            {report_builder, 2, "Order", "0bbd3a56-3629-40a6-bf30-f3ea76d721a5"},
            {report_builder, 3, "SelectedFields", "12cf13c1-b5a6-4d5b-b089-f8faad42f56d"},
            {report_builder, 4, "RowDimensions", "c7a7b7cd-91cd-41cc-9790-e0e9fa39e766"},
            {report_builder, 5, "ColumnDimensions", "c7a7b7cd-91cd-41cc-9790-e0e9fa39e766"},
        };
        std::vector<MetadataTypeDescriptor> types;
        std::vector<MetadataMemberDescriptor> members;
        for (const auto& [id, name] : owners)
            types.push_back({{std::string(id)}, {std::string(id)}, name, "Platform"});
        for (const auto& property : properties) {
            model::TypeDomainEntry entry;
            entry.term = model::TypeDomainTerm::object;
            entry.type_uuid = model::UuidValue{std::string(property.type)};
            members.push_back({{std::string(property.owner)}, std::string(property.name), property.key,
                model::TypeDomainPatternValue{{std::move(entry)}}, {}});
        }
        auto bindings = create(std::move(types), std::move(members));
        if (!bindings) throw std::logic_error(bindings.diagnostics().front().message);
        return bindings.take_value();
    }();
    return context;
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
        const std::string scoped_name = member_key(member.owner_id, member.name);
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
        const std::string scoped_key = member_key(member.owner_id, member.key);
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
        member_name_indices.emplace(member_key(members[index].owner_id, members[index].name), index);
        member_key_indices.emplace(member_key(members[index].owner_id, members[index].key), index);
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
    std::string_view name) const {
    const auto found = member_name_indices_.find(member_key(owner_id, name));
    return found == member_name_indices_.end() ? nullptr : &members_[found->second];
}

const MetadataMemberDescriptor* MetadataContext::lookup_member(
    const model::UuidValue& owner_id,
    const MetadataMemberKey& key) const {
    const auto found = member_key_indices_.find(member_key(owner_id, key));
    return found == member_key_indices_.end() ? nullptr : &members_[found->second];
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

Result<MetadataPath> MetadataContext::resolve(
    const model::TypeDomainPatternValue& root,
    std::span<const std::string> names,
    std::span<const MetadataMemberKey> keys,
    bool by_name) const {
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
        // Designer's data selector exposes Filter.<field>.<property> for generated lists.
        if (owner->category == "List" && count - index == 3 &&
            (by_name ? names[index] == "Filter" : keys[index] == MetadataMemberKey{list_filter_key})) {
            const auto field_index = index + 1;
            const auto property_index = index + 2;
            const auto* field = by_name ? context.lookup_member(owner->owner_id, names[field_index])
                                        : context.lookup_member(owner->owner_id, keys[field_index]);
            const auto* standard_field = !field && owner->name.starts_with("CatalogList.")
                ? find_catalog_filter_field(by_name ? names[field_index] : std::string_view{},
                    by_name ? nullptr : &keys[field_index])
                : nullptr;
            if (!field && !standard_field)
                return path_failure("$/Path/" + std::to_string(field_index), "filter field of the current list",
                    by_name ? names[field_index] : key_description(keys[field_index]),
                    "List filter field does not resolve in the current owner context");
            const auto property = std::ranges::find_if(list_filter_properties, [&](const auto& descriptor) {
                return by_name ? names[property_index] == descriptor.name
                               : keys[property_index] == MetadataMemberKey{descriptor.storage_identity};
            });
            if (property == list_filter_properties.end())
                return path_failure("$/Path/" + std::to_string(property_index), "named list filter property",
                    by_name ? names[property_index] : key_description(keys[property_index]),
                    "List filter property is unknown");
            if (by_name) {
                result.keys.push_back(list_filter_key);
                result.keys.push_back(field ? field->key : MetadataMemberKey{standard_field->storage_identity});
                result.keys.push_back(property->storage_identity);
            } else {
                result.members.emplace_back("Filter");
                result.members.emplace_back(field ? std::string_view{field->name} : standard_field->name);
                result.members.emplace_back(property->name);
            }
            if (property->name == "Use")
                result.leaf_type = model::TypeDomainPatternValue{{model::TypeDomainEntry{.term = model::TypeDomainTerm::boolean}}};
            if (field) result.member_types[field_index] = field->type;
            result.member_types[property_index] = result.leaf_type;
            return Result<MetadataPath>::success(std::move(result));
        }
        const MetadataMemberDescriptor* member = by_name
            ? context.lookup_member(owner->owner_id, names[index]) : context.lookup_member(owner->owner_id, keys[index]);
        const std::string path = "$/Path/" + std::to_string(index);
        if (member == nullptr)
            return path_failure(path, "member declared by current owner", by_name ? names[index] : key_description(keys[index]),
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

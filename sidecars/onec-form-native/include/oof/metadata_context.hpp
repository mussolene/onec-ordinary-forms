#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "oof/model/ordinary_form.hpp"
#include "oof/result.hpp"

namespace oof {

inline constexpr std::string_view constants_owner_type_id = "dcfc3784-a14f-4786-ac7b-c82db5ba275f";
inline constexpr std::string_view settings_composer_type_id = "cab0d12b-3c88-4993-8edc-8c3827cadc7d";
inline constexpr std::int64_t table_row_filter_key = -65000;

struct MetadataTypeDescriptor {
    model::UuidValue type_id;
    model::UuidValue owner_id;
    std::string name;
    std::string category{};
    std::optional<model::TypeDomainPatternValue> type_set{};
    std::vector<std::string> catalog_owners{};

    friend bool operator==(const MetadataTypeDescriptor&, const MetadataTypeDescriptor&) = default;
};

using MetadataMemberKey = std::variant<model::UuidValue, std::int64_t>;

enum class MetadataMemberScope : char {
    object = 'o', common_attribute = 'a', list_filter = 'f', list_filter_item = 'i', register_records = 'r', current_data = 'c'
};

struct MetadataMemberDescriptor {
    model::UuidValue owner_id;
    std::string name;
    MetadataMemberKey key;
    std::optional<model::TypeDomainPatternValue> type;
    std::optional<model::QualifiedName> unresolved_type;
    MetadataMemberScope scope = MetadataMemberScope::object;

    friend bool operator==(const MetadataMemberDescriptor&, const MetadataMemberDescriptor&) = default;
};

struct MetadataPath {
    std::vector<std::string> members;
    std::vector<MetadataMemberKey> keys;
    std::optional<model::TypeDomainPatternValue> leaf_type;
    std::optional<model::QualifiedName> unresolved_type;
    std::vector<std::optional<model::TypeDomainPatternValue>> member_types;
    std::optional<model::QualifiedName> standard_terminal_owner{};

    friend bool operator==(const MetadataPath&, const MetadataPath&) = default;
};

class MetadataContext {
public:
    static constexpr std::size_t max_types = 100000;
    static constexpr std::size_t max_members = 1000000;
    static constexpr std::size_t max_path_depth = 128;
    static constexpr std::size_t max_type_set_depth = 32;
    static constexpr std::size_t max_type_domain_entries = 4096;

    [[nodiscard]] static Result<MetadataContext> create(
        std::vector<MetadataTypeDescriptor> types,
        std::vector<MetadataMemberDescriptor> members);

    [[nodiscard]] static const MetadataContext& platform_bindings();

    // The returned descriptor describes a platform field, without a configuration owner ID.
    [[nodiscard]] static std::optional<Result<MetadataMemberDescriptor>> resolve_standard_object_member(
        const model::TypeDomainPatternValue& owner, const model::DataPathMember& member);

    [[nodiscard]] static std::optional<Result<MetadataPath>> resolve_table_current_data(
        std::optional<model::TableSourceExtensionKind> source, std::span<const model::DataPathMember> members);
    [[nodiscard]] static std::optional<Result<MetadataPath>> resolve_table_current_data(
        std::optional<model::TableSourceExtensionKind> source, std::span<const MetadataMemberKey> keys);

    [[nodiscard]] static std::optional<Result<MetadataPath>> resolve_table_row_filter(
        std::optional<model::TableSourceExtensionKind> source, std::span<const model::DataPathMember> members,
        const model::TypeDomainPatternValue* row_type = nullptr, const MetadataContext* context = nullptr);
    [[nodiscard]] static Result<MetadataPath> resolve_table_row_filter(
        std::optional<model::TableSourceExtensionKind> source, std::span<const MetadataMemberKey> keys,
        const model::TypeDomainPatternValue* row_type, const MetadataContext* context);

    [[nodiscard]] static std::optional<Result<MetadataPath>> resolve_composite_path(
        const model::TypeDomainPatternValue& root,
        std::span<const model::DataPathMember> members,
        std::optional<model::FormExtensionKind> main_extension,
        const MetadataContext* context = nullptr);
    [[nodiscard]] static std::optional<Result<MetadataPath>> resolve_composite_path(
        const model::TypeDomainPatternValue& root,
        std::span<const MetadataMemberKey> keys,
        std::optional<model::FormExtensionKind> main_extension);

    [[nodiscard]] const MetadataTypeDescriptor* lookup_type(const model::UuidValue& type_id) const;
    [[nodiscard]] const MetadataMemberDescriptor* lookup_member(
        const model::UuidValue& owner_id,
        std::string_view name, MetadataMemberScope scope = MetadataMemberScope::object) const;
    [[nodiscard]] const MetadataMemberDescriptor* lookup_member(
        const model::UuidValue& owner_id,
        const MetadataMemberKey& key, MetadataMemberScope scope = MetadataMemberScope::object) const;
    [[nodiscard]] bool is_unavailable_tabular_section_field(
        const MetadataTypeDescriptor& owner, const model::UuidValue& field_id) const;

    [[nodiscard]] Result<MetadataPath> resolve_names(
        const model::TypeDomainPatternValue& root,
        std::span<const std::string> members) const;
    [[nodiscard]] Result<MetadataPath> resolve_keys(
        const model::TypeDomainPatternValue& root,
        std::span<const MetadataMemberKey> keys) const;

    [[nodiscard]] std::span<const MetadataTypeDescriptor> types() const noexcept { return types_; }
    [[nodiscard]] std::span<const MetadataMemberDescriptor> members() const noexcept { return members_; }

private:
    MetadataContext(
        std::vector<MetadataTypeDescriptor> types,
        std::vector<MetadataMemberDescriptor> members,
        std::unordered_map<std::string, std::size_t> type_indices,
        std::unordered_map<std::string, std::size_t> member_name_indices,
        std::unordered_map<std::string, std::size_t> member_key_indices)
        : types_(std::move(types)), members_(std::move(members)),
          type_indices_(std::move(type_indices)), member_name_indices_(std::move(member_name_indices)),
          member_key_indices_(std::move(member_key_indices)) {}

    [[nodiscard]] Result<MetadataPath> resolve(
        const model::TypeDomainPatternValue& root,
        std::span<const std::string> names,
        std::span<const MetadataMemberKey> keys,
        bool by_name, MetadataMemberScope initial_scope = MetadataMemberScope::object) const;

    std::vector<MetadataTypeDescriptor> types_;
    std::vector<MetadataMemberDescriptor> members_;
    std::unordered_map<std::string, std::size_t> type_indices_;
    std::unordered_map<std::string, std::size_t> member_name_indices_;
    std::unordered_map<std::string, std::size_t> member_key_indices_;
};

}  // namespace oof

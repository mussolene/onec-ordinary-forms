#include "oof/source/metadata_xml.hpp"
#include "oof/model/metamodel.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <climits>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include <libxml/parser.h>
#include <libxml/tree.h>

namespace oof::source {
namespace {

constexpr std::string_view md_uri = "http://v8.1c.ru/8.3/MDClasses";
constexpr std::string_view xr_uri = "http://v8.1c.ru/8.3/xcf/readable";
constexpr std::string_view core_uri = "http://v8.1c.ru/8.1/data/core";
constexpr std::string_view cfg_uri = "http://v8.1c.ru/8.1/data/enterprise/current-config";
constexpr std::string_view dcs_settings_uri = "http://v8.1c.ru/8.1/data-composition-system/settings";
constexpr std::string_view xs_uri = "http://www.w3.org/2001/XMLSchema";
constexpr std::size_t max_xml_nodes = 1000000;
constexpr std::size_t max_xml_depth = 128;
constexpr std::size_t max_expanded_type_entries = 100000;

struct XmlDocDeleter { void operator()(xmlDoc* value) const noexcept { if (value) xmlFreeDoc(value); } };
using XmlDoc = std::unique_ptr<xmlDoc, XmlDocDeleter>;

struct ParseFailure final : std::runtime_error {
    Diagnostic diagnostic;
    explicit ParseFailure(Diagnostic value) : std::runtime_error(value.message), diagnostic(std::move(value)) {}
};

[[noreturn]] void fail(std::string path, std::string expected, std::string actual, std::string message) {
    throw ParseFailure({"OOF3002", DiagnosticSeverity::error, {}, std::move(path), {},
        std::move(expected), std::move(actual), std::move(message)});
}

std::string local_name(const xmlNode* node) {
    return node && node->name ? reinterpret_cast<const char*>(node->name) : std::string{};
}

std::string_view namespace_uri(const xmlNode* node) noexcept {
    if (!node || !node->ns || !node->ns->href) return {};
    return reinterpret_cast<const char*>(node->ns->href);
}

bool element(const xmlNode* node, std::string_view name, std::string_view uri) noexcept {
    return node && node->type == XML_ELEMENT_NODE && local_name(node) == name && namespace_uri(node) == uri;
}

std::vector<xmlNodePtr> children(xmlNodePtr parent) {
    std::vector<xmlNodePtr> result;
    if (!parent) return result;
    for (xmlNodePtr child = parent->children; child; child = child->next)
        if (child->type == XML_ELEMENT_NODE) result.push_back(child);
    return result;
}

xmlNodePtr direct_child(xmlNodePtr parent, std::string_view name, std::string_view uri) {
    for (xmlNodePtr child = parent ? parent->children : nullptr; child; child = child->next)
        if (element(child, name, uri)) return child;
    return nullptr;
}

xmlNodePtr direct_child_named(xmlNodePtr parent, std::string_view name) {
    for (xmlNodePtr child = parent ? parent->children : nullptr; child; child = child->next)
        if (child->type == XML_ELEMENT_NODE && local_name(child) == name) return child;
    return nullptr;
}

std::string content(xmlNodePtr node) {
    if (!node) return {};
    xmlChar* raw = xmlNodeGetContent(node);
    if (!raw) return {};
    std::string value(reinterpret_cast<const char*>(raw));
    xmlFree(raw);
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::optional<std::string> attribute(xmlNodePtr node, const char* name) {
    xmlChar* raw = xmlGetProp(node, BAD_CAST name);
    if (!raw) return std::nullopt;
    std::string value(reinterpret_cast<const char*>(raw));
    xmlFree(raw);
    return value;
}

std::string required_attribute(xmlNodePtr node, const char* name, std::string_view path) {
    auto value = attribute(node, name);
    if (!value || value->empty()) fail(std::string(path), std::string("nonempty ") + name, "missing",
        "Required metadata XML attribute is absent");
    return std::move(*value);
}

std::string canonical_uuid(std::string value, std::string_view path) {
    if (value.size() != 36) fail(std::string(path), "UUID", value, "Metadata UUID has invalid length");
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (index == 8 || index == 13 || index == 18 || index == 23) {
            if (value[index] != '-') fail(std::string(path), "hyphenated UUID", value, "Metadata UUID is malformed");
        } else if (!std::isxdigit(static_cast<unsigned char>(value[index]))) {
            fail(std::string(path), "hexadecimal UUID", value, "Metadata UUID is malformed");
        }
        value[index] = static_cast<char>(std::tolower(static_cast<unsigned char>(value[index])));
    }
    if (std::ranges::all_of(value, [](char c) { return c == '0' || c == '-'; }))
        fail(std::string(path), "nonzero UUID", value, "Metadata UUID must be nonzero");
    return value;
}

void check_tree_limits(xmlNodePtr node, std::size_t depth, std::size_t& count) {
    if (!node) return;
    if (depth > max_xml_depth || ++count > max_xml_nodes)
        fail("$", "metadata XML within node/depth limits", std::to_string(count), "Metadata XML exceeds parser limits");
    for (xmlNodePtr child = node->children; child; child = child->next) check_tree_limits(child, depth + 1, count);
}

struct PendingMember {
    model::UuidValue owner_id;
    std::string name;
    MetadataMemberKey key;
    xmlNodePtr type_node = nullptr;
    std::string path;
    std::optional<model::TypeDomainPatternValue> known_type{};
    MetadataMemberScope scope = MetadataMemberScope::object;
};

struct PendingCommonAttribute {
    PendingMember member;
    bool automatic_use;
    std::unordered_map<std::string, bool> overrides;
};

// These metadata classes support common attributes on their ordinary data objects.
constexpr std::array<std::string_view, 12> common_attribute_owner_kinds{
    "Catalog", "Document", "ChartOfCharacteristicTypes", "ChartOfAccounts",
    "ChartOfCalculationTypes", "BusinessProcess", "Task", "ExchangePlan",
    "InformationRegister", "AccumulationRegister", "AccountingRegister", "CalculationRegister",
};

struct TypeSet {
    xmlNodePtr type_node = nullptr;
    std::string path;
};

std::vector<xmlNodePtr> descendants(xmlNodePtr root, std::string_view name, std::string_view uri) {
    std::vector<xmlNodePtr> result;
    std::vector<xmlNodePtr> pending{root};
    std::size_t count = 0;
    while (!pending.empty()) {
        xmlNodePtr node = pending.back(); pending.pop_back();
        if (++count > max_xml_nodes) fail("$", "bounded XML traversal", "node limit", "Metadata XML traversal exceeded limits");
        if (element(node, name, uri)) result.push_back(node);
        for (xmlNodePtr child = node ? node->children : nullptr; child; child = child->next)
            if (child->type == XML_ELEMENT_NODE) pending.push_back(child);
    }
    return result;
}

std::string qname_local(xmlNodePtr node, std::string_view value, std::string_view path, std::string_view* uri_out = nullptr) {
    const auto colon = value.find(':');
    if (colon == std::string_view::npos || colon == 0 || colon + 1 == value.size())
        fail(std::string(path), "qualified type name", std::string(value), "Metadata type name is not namespace-qualified");
    const std::string prefix(value.substr(0, colon));
    xmlNsPtr ns = xmlSearchNs(node->doc, node, BAD_CAST prefix.c_str());
    if (!ns || !ns->href) fail(std::string(path), "declared namespace prefix", prefix, "Metadata QName prefix is undeclared");
    if (uri_out) *uri_out = reinterpret_cast<const char*>(ns->href);
    return std::string(value.substr(colon + 1));
}

std::optional<std::uint32_t> numeric_child(xmlNodePtr parent, std::string_view name, std::string_view uri) {
    xmlNodePtr node = direct_child(parent, name, uri);
    if (!node) return std::nullopt;
    const std::string value = content(node);
    std::uint32_t parsed{};
    const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (ec != std::errc{} || end != value.data() + value.size())
        fail("$/Type/Qualifiers", "unsigned 32-bit integer", value, "Metadata type qualifier is invalid");
    return parsed;
}

bool text_is(xmlNodePtr parent, std::string_view name, std::string_view uri, std::string_view expected) {
    xmlNodePtr node = direct_child(parent, name, uri);
    return node && content(node) == expected;
}

std::vector<std::pair<xmlNodePtr, bool>> type_items(xmlNodePtr root) {
    std::vector<std::pair<xmlNodePtr, bool>> result;
    std::vector<xmlNodePtr> pending{root};
    std::size_t visited = 0;
    while (!pending.empty()) {
        xmlNodePtr node = pending.back();
        pending.pop_back();
        if (++visited > max_xml_nodes) fail("$/Type", "bounded TypeDescription traversal", "node limit",
            "Metadata TypeDescription traversal exceeded limits");
        if (node != root && (local_name(node) == "Type" || local_name(node) == "TypeSet")) {
            if (namespace_uri(node) != core_uri)
                fail("$/Type", "v8 core Type or TypeSet element namespace", local_name(node),
                    "Metadata type element uses an unexpected namespace");
            result.emplace_back(node, local_name(node) == "TypeSet");
            continue;
        }
        std::vector<xmlNodePtr> element_children;
        for (xmlNodePtr child = node ? node->children : nullptr; child; child = child->next)
            if (child->type == XML_ELEMENT_NODE) element_children.push_back(child);
        for (auto child = element_children.rbegin(); child != element_children.rend(); ++child) pending.push_back(*child);
    }
    return result;
}

struct TypeParser {
    const std::unordered_map<std::string, MetadataTypeDescriptor>& generated;
    const std::unordered_map<std::string, TypeSet>& type_sets;
    std::vector<std::string> stack;
    std::unordered_map<std::string, std::optional<model::TypeDomainPatternValue>> memo;
    std::size_t expanded_entries = 0;

    void charge(std::size_t count, std::string_view path) {
        if (count > max_expanded_type_entries - std::min(expanded_entries, max_expanded_type_entries))
            fail(std::string(path), "expanded type entries within configured budget", std::to_string(expanded_entries + count),
                "Metadata type-set expansion exceeds the shared entry budget");
        expanded_entries += count;
    }

    void append_entries(model::TypeDomainPatternValue& domain,
        const model::TypeDomainPatternValue& addition, std::string_view path) {
        const std::size_t count = addition.entries.size();
        constexpr auto limit = MetadataContext::max_type_domain_entries;
        if (count > limit - std::min(domain.entries.size(), limit))
            fail(std::string(path), "type domain within configured entry limit", std::to_string(domain.entries.size() + count),
                "Metadata type domain exceeds its per-domain entry limit");
        charge(count, path);
        domain.entries.insert(domain.entries.end(), addition.entries.begin(), addition.entries.end());
    }

    void append_entry(model::TypeDomainPatternValue& domain, model::TypeDomainEntry entry, std::string_view path) {
        if (domain.entries.size() >= MetadataContext::max_type_domain_entries)
            fail(std::string(path), "type domain within configured entry limit", std::to_string(domain.entries.size() + 1),
                "Metadata type domain exceeds its per-domain entry limit");
        charge(1, path);
        domain.entries.push_back(std::move(entry));
    }

    const model::TypeDomainPatternValue* parse_type_set(const std::string& name, std::size_t depth) {
        const auto found = type_sets.find(name);
        if (found == type_sets.end()) return nullptr;
        if (const auto cached = memo.find(name); cached != memo.end())
            return cached->second ? &*cached->second : nullptr;
        if (depth > MetadataContext::max_type_set_depth || std::ranges::find(stack, name) != stack.end())
            fail(found->second.path, "acyclic bounded type-set references", name, "Metadata type-set reference cycle detected");
        stack.push_back(name);
        auto result = parse_type_node(found->second.type_node, found->second.path, depth + 1);
        stack.pop_back();
        // The cached domain is moved into place. Each use is charged when it appends entries.
        const auto& cached = memo.emplace(name, std::move(result.first)).first->second;
        return cached ? &*cached : nullptr;
    }

    std::pair<std::optional<model::TypeDomainPatternValue>, std::optional<model::QualifiedName>> parse_type_node(
        xmlNodePtr type_node, std::string_view path, std::size_t depth = 0) {
        if (!type_node) return {std::nullopt, std::nullopt};
        model::TypeDomainPatternValue domain;
        std::optional<model::QualifiedName> unresolved;
        for (const auto& [type_value, is_type_set] : type_items(type_node)) {
            const std::string name = content(type_value);
            std::string_view qname_uri;
            const std::string local = qname_local(type_value, name, std::string(path) + "/Type", &qname_uri);
            if (is_type_set) {
                if (qname_uri != cfg_uri) {
                    unresolved = model::QualifiedName{name};
                    continue;
                }
                if (const auto* resolved_set = parse_type_set(local, depth + 1))
                    append_entries(domain, *resolved_set, path);
                else unresolved = model::QualifiedName{name};
                continue;
            }
            model::TypeDomainEntry entry;
            if (qname_uri == xs_uri) {
                if (local == "boolean") entry.term = model::TypeDomainTerm::boolean;
                else if (local == "string") entry.term = model::TypeDomainTerm::string;
                else if (local == "decimal") entry.term = model::TypeDomainTerm::numeric;
                else if (local == "dateTime") entry.term = model::TypeDomainTerm::date;
                else if (local == "base64Binary") entry.term = model::TypeDomainTerm::binary;
                else { unresolved = model::QualifiedName{name}; continue; }
                if (entry.term == model::TypeDomainTerm::numeric) {
                    if (auto* q = direct_child(type_node, "NumberQualifiers", core_uri)) {
                        entry.numeric.length = numeric_child(q, "Digits", core_uri).value_or(0);
                        entry.numeric.precision = numeric_child(q, "FractionDigits", core_uri).value_or(0);
                        entry.numeric.non_negative = text_is(q, "AllowedSign", core_uri, "Nonnegative");
                    }
                } else if (entry.term == model::TypeDomainTerm::string || entry.term == model::TypeDomainTerm::binary) {
                    const auto qname = entry.term == model::TypeDomainTerm::string ? "StringQualifiers" : "BinaryDataQualifiers";
                    if (auto* q = direct_child(type_node, qname, core_uri)) {
                        const auto length = numeric_child(q, "Length", core_uri);
                        if (entry.term == model::TypeDomainTerm::string) entry.string = {length.value_or(0), !text_is(q, "AllowedLength", core_uri, "Fixed")};
                        else entry.binary = {length.value_or(0), !text_is(q, "AllowedLength", core_uri, "Fixed")};
                    }
                } else if (entry.term == model::TypeDomainTerm::date) {
                    if (auto* q = direct_child(type_node, "DateQualifiers", core_uri)) {
                        const std::string fractions = content(direct_child(q, "DateFractions", core_uri));
                        entry.date.date = fractions == "Date" || fractions == "DateTime";
                        entry.date.time = fractions == "Time" || fractions == "DateTime";
                    }
                }
                append_entry(domain, std::move(entry), path);
                continue;
            }
            if (qname_uri == core_uri) {
                if (local == "StandardBeginningDate") {
                    entry.term = model::TypeDomainTerm::object;
                    entry.type_uuid = model::UuidValue{std::string(model::metamodel::standard_beginning_date_editor_types.front())};
                    append_entry(domain, std::move(entry), path);
                    continue;
                }
                if (local == "ValueList") entry.term = model::TypeDomainTerm::value_list;
                else if (local == "ValueTable") entry.term = model::TypeDomainTerm::value_table;
                else if (local == "ValueTree") entry.term = model::TypeDomainTerm::value_tree;
                else { unresolved = model::QualifiedName{name}; continue; }
                append_entry(domain, std::move(entry), path);
                continue;
            }
            if (qname_uri == dcs_settings_uri && local == "SettingsComposer") {
                entry.term = model::TypeDomainTerm::object;
                entry.type_uuid = model::UuidValue{std::string(settings_composer_type_id)};
                append_entry(domain, std::move(entry), path);
                continue;
            }
            if (qname_uri != cfg_uri) {
                unresolved = model::QualifiedName{name};
                continue;
            }
            if (local == "ConstantsSet") {
                entry.term = model::TypeDomainTerm::object;
                entry.type_uuid = model::UuidValue{std::string(constants_owner_type_id)};
                append_entry(domain, std::move(entry), path);
                continue;
            }
            const auto generated_type = generated.find(local);
            const auto platform_types = MetadataContext::platform_bindings().types();
            const auto platform_type = std::ranges::find(platform_types, local, &MetadataTypeDescriptor::name);
            if (generated_type != generated.end() || platform_type != platform_types.end()) {
                // GeneratedType category describes its metadata interface. The
                // serialized type domain identifies every nominal type by UUID.
                entry.term = model::TypeDomainTerm::object;
                entry.type_uuid = generated_type != generated.end() ? generated_type->second.type_id : platform_type->type_id;
                append_entry(domain, std::move(entry), path);
                continue;
            }
            unresolved = model::QualifiedName{name};
        }
        if (unresolved) return {std::nullopt, std::move(unresolved)};
        if (domain.entries.empty()) return {std::nullopt, std::nullopt};
        return {std::move(domain), std::nullopt};
    }
};

}  // namespace

std::optional<std::string_view> ConfigurationTypeSchema::name_for(const model::UuidValue& type_id) const {
    try {
        const auto found = identities_.find(canonical_uuid(type_id.canonical, "$/TypeIdentity/@uuid"));
        if (found != identities_.end()) return found->second;
    } catch (const ParseFailure&) {
        // Invalid and unknown identities have no declaration name.
    }
    return std::nullopt;
}

bool ConfigurationTypeSchema::declares(std::string_view name) const {
    return declarations_.contains(name);
}

Result<ConfigurationTypeSchema> parse_configuration_type_schema(std::string_view xsd) {
    constexpr std::string_view identity_uri = "urn:oof:configuration-types:1";
    try {
        if (xsd.empty() || xsd.size() > metadata_xml_max_document_bytes)
            fail("$", "nonempty XSD within byte limit", std::to_string(xsd.size()),
                "Configuration type schema input exceeds configured limits");
        xmlInitParser();
        // No schema compilation, external loading, DTD loading, or entity substitution.
        XmlDoc doc(xmlReadMemory(xsd.data(), static_cast<int>(xsd.size()), "configuration-types.xsd", nullptr,
            XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_NOCDATA | XML_PARSE_COMPACT | XML_PARSE_NOERROR | XML_PARSE_NOWARNING));
        if (!doc) fail("$", "well-formed XSD", "malformed", "Configuration type schema cannot be parsed");
        if (doc->intSubset || doc->extSubset)
            fail("$", "XML without DTD declarations", "DTD", "Configuration type schema DTDs are forbidden");
        xmlNodePtr root = xmlDocGetRootElement(doc.get());
        if (!element(root, "schema", xs_uri) || !xmlHasNsProp(root, BAD_CAST "targetNamespace", nullptr) ||
            attribute(root, "targetNamespace") != cfg_uri)
            fail("$", "XSD schema in the current-config target namespace", local_name(root),
                "Configuration type schema root or target namespace is unsupported");
        std::size_t nodes = 0;
        check_tree_limits(root, 0, nodes);
        std::set<std::string, std::less<>> declarations;
        std::map<std::string, std::string, std::less<>> identities;
        std::set<xmlNodePtr> annotated_declarations;
        std::vector<xmlNodePtr> pending{root};
        while (!pending.empty()) {
            xmlNodePtr node = pending.back();
            pending.pop_back();
            const std::string local = local_name(node);
            const bool type = local == "simpleType" || local == "complexType";
            if (type) {
                if (namespace_uri(node) != xs_uri)
                    fail("$/schema", "XSD type declaration namespace", local,
                        "Configuration type declaration uses an unexpected namespace");
                const auto name = attribute(node, "name");
                if (node->parent == root) {
                    if (!name || name->empty() || xmlValidateNCName(BAD_CAST name->c_str(), 0) != 0)
                        fail("$/schema/type/@name", "nonempty NCName", name.value_or("missing"),
                            "Configuration type declaration name is invalid");
                    if (declarations.size() >= ConfigurationTypeSchema::max_declarations)
                        fail("$/schema", "bounded type declaration count", std::to_string(declarations.size() + 1),
                            "Configuration type schema exceeds declaration limit");
                    if (!declarations.insert(*name).second)
                        fail("$/schema/type/@name", "unique type name", *name,
                            "Configuration type declaration name is duplicated");
                } else if (name || namespace_uri(node->parent) != xs_uri ||
                    (local_name(node->parent) != "element" &&
                     (local != "simpleType" || (local_name(node->parent) != "restriction" &&
                      local_name(node->parent) != "list" && local_name(node->parent) != "union")))) {
                    fail("$/schema/type", "anonymous nested type in XSD content", name.value_or("invalid location"),
                        "Configuration nested type declaration is malformed");
                }
                for (xmlAttrPtr property = node->properties; property; property = property->next) {
                    if (std::string_view(reinterpret_cast<const char*>(property->name)) == "name" && property->ns)
                        fail("$/schema/type/@name", "unqualified name attribute", "qualified name",
                            "Configuration type declaration name attribute is malformed");
                }
                for (xmlNodePtr child = node->children; child; child = child->next) {
                    if (child->type == XML_TEXT_NODE && !content(child).empty())
                        fail("$/schema/type", "XSD element content without free text", "text",
                            "Configuration type declaration contains unexpected text");
                }
                std::size_t annotations = 0;
                std::size_t bodies = 0;
                bool saw_body = false;
                std::size_t complex_bodies = 0;
                bool content_body = false;
                for (xmlNodePtr child : children(node)) {
                    const std::string child_name = local_name(child);
                    if (element(child, "annotation", xs_uri)) {
                        if (++annotations > 1 || saw_body)
                            fail("$/schema/type", "one leading annotation", child_name,
                                "Configuration type declaration annotation is malformed");
                        continue;
                    }
                    saw_body = true;
                    if (namespace_uri(child) != xs_uri ||
                        (local == "simpleType" && child_name != "restriction" && child_name != "list" && child_name != "union") ||
                        (local == "complexType" && child_name != "simpleContent" && child_name != "complexContent" &&
                         child_name != "group" && child_name != "all" && child_name != "choice" && child_name != "sequence" &&
                         child_name != "attribute" && child_name != "attributeGroup" && child_name != "anyAttribute"))
                        fail("$/schema/type", "XSD type content", child_name,
                            "Configuration type declaration content is malformed");
                    if (local == "complexType") {
                        const bool is_content = child_name == "simpleContent" || child_name == "complexContent";
                        const bool is_particle = is_content || child_name == "group" || child_name == "all" ||
                            child_name == "choice" || child_name == "sequence";
                        if ((is_particle && ++complex_bodies > 1) || content_body)
                            fail("$/schema/type", "one complex type body", child_name,
                                "Configuration complex type has conflicting bodies");
                        content_body = is_content;
                    }
                    if (local == "simpleType" && ++bodies > 1)
                        fail("$/schema/type", "one simple type body", child_name,
                            "Configuration simple type has multiple bodies");
                }
                if (local == "simpleType" && bodies != 1)
                    fail("$/schema/type", "one simple type body", "missing",
                        "Configuration simple type body is absent");
            }
            if (local == "TypeIdentity" || namespace_uri(node) == identity_uri) {
                xmlNodePtr appinfo = node->parent;
                xmlNodePtr annotation = appinfo ? appinfo->parent : nullptr;
                xmlNodePtr declaration = annotation ? annotation->parent : nullptr;
                if (!element(node, "TypeIdentity", identity_uri) || !element(appinfo, "appinfo", xs_uri) ||
                    !element(annotation, "annotation", xs_uri) || !declaration || declaration->parent != root ||
                    (!element(declaration, "simpleType", xs_uri) && !element(declaration, "complexType", xs_uri)))
                    fail("$/schema/TypeIdentity", "TypeIdentity inside a declared type annotation/appinfo", local,
                        "Configuration type identity namespace or location is invalid");
                if (!annotated_declarations.insert(declaration).second)
                    fail("$/schema/TypeIdentity", "one identity per declaration", "duplicate",
                        "Configuration type declaration has multiple identities");
                if (!node->properties || node->properties->next || node->properties->ns ||
                    std::string_view(reinterpret_cast<const char*>(node->properties->name)) != "uuid" ||
                    !children(node).empty() || !content(node).empty())
                    fail("$/schema/TypeIdentity", "only an unqualified uuid attribute and no content", "invalid identity",
                        "Configuration type identity attributes or content are invalid");
                const std::string uuid = canonical_uuid(required_attribute(node, "uuid", "$/schema/TypeIdentity"),
                    "$/schema/TypeIdentity/@uuid");
                const std::string name = required_attribute(declaration, "name", "$/schema/type");
                if (!identities.emplace(uuid, name).second)
                    fail("$/schema/TypeIdentity/@uuid", "unique type UUID", uuid,
                        "Configuration type identity is duplicated or conflicting");
            }
            for (xmlNodePtr child : children(node)) pending.push_back(child);
        }
        return Result<ConfigurationTypeSchema>::success(ConfigurationTypeSchema{std::move(declarations), std::move(identities)});
    } catch (const ParseFailure& failure) {
        return Result<ConfigurationTypeSchema>::failure({failure.diagnostic});
    } catch (const std::exception& exception) {
        return Result<ConfigurationTypeSchema>::failure({{"OOF3002", DiagnosticSeverity::error, {}, "$", {},
            "valid bounded configuration type XSD", "parser error", exception.what()}});
    }
}

Result<MetadataContext> parse_metadata_context(std::span<const std::string> xml_documents) {
    if (xml_documents.empty() || xml_documents.size() > metadata_xml_max_documents)
        return Result<MetadataContext>::failure({{"OOF3002", DiagnosticSeverity::error, {}, "$", {},
            "one or more bounded metadata XML documents", std::to_string(xml_documents.size()),
            "Metadata XML document count is outside configured limits"}});
    try {
        std::size_t total_bytes = 0;
        std::vector<XmlDoc> documents;
        documents.reserve(xml_documents.size());
        xmlInitParser();
        for (std::size_t index = 0; index < xml_documents.size(); ++index) {
            const auto& xml = xml_documents[index];
            if (xml.size() > metadata_xml_max_document_bytes || total_bytes > metadata_xml_max_total_bytes - std::min(xml.size(), metadata_xml_max_total_bytes))
                fail("$/Documents/" + std::to_string(index), "document and total input within byte limits",
                    std::to_string(xml.size()), "Metadata XML input exceeds configured limits");
            total_bytes += xml.size();
            if (total_bytes > metadata_xml_max_total_bytes)
                fail("$/Documents", "total input within byte limit", std::to_string(total_bytes), "Metadata XML input exceeds configured limits");
            XmlDoc doc(xmlReadMemory(xml.data(), static_cast<int>(xml.size()), "metadata.xml", nullptr,
                XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_NOCDATA | XML_PARSE_COMPACT | XML_PARSE_NOERROR | XML_PARSE_NOWARNING));
            if (!doc) fail("$/Documents/" + std::to_string(index), "well-formed metadata XML", "malformed", "Metadata XML cannot be parsed");
            if (doc->intSubset || doc->extSubset)
                fail("$/Documents/" + std::to_string(index), "XML without DTD declarations", "DTD", "Metadata XML DTDs are forbidden");
            xmlNodePtr root = xmlDocGetRootElement(doc.get());
            if (!element(root, "MetaDataObject", md_uri))
                fail("$/Documents/" + std::to_string(index), "MDClasses MetaDataObject root", local_name(root), "Metadata XML root namespace or name is unsupported");
            std::size_t nodes = 0;
            check_tree_limits(root, 0, nodes);
            documents.push_back(std::move(doc));
        }

        std::vector<MetadataTypeDescriptor> types;
        std::vector<PendingMember> pending_members;
        std::vector<PendingCommonAttribute> common_attributes;
        std::map<std::string, model::UuidValue, std::less<>> common_attribute_owners;
        std::unordered_set<std::string> common_attribute_keys;
        std::unordered_set<std::string> common_attribute_names;
        std::vector<PendingMember> filter_criteria;
        std::unordered_map<std::string, std::vector<std::size_t>> criteria_by_document;
        std::vector<std::pair<model::UuidValue, std::vector<std::string>>> journal_documents;
        std::vector<std::pair<model::UuidValue, std::vector<std::string>>> document_registers;
        std::unordered_map<std::string, MetadataMemberDescriptor> register_record_sets;
        std::unordered_map<std::string, MetadataTypeDescriptor> generated;
        std::unordered_map<std::string, TypeSet> type_sets;
        // ConstsFormController exposes the configuration's constants on one shared owner.
        const model::UuidValue constants_owner{std::string(constants_owner_type_id)};
        bool has_constants = false;
        const auto register_types = [&](xmlNodePtr owner, const model::UuidValue& owner_id) {
            std::vector<MetadataTypeDescriptor> registered;
            const auto info = direct_child(owner, "InternalInfo", md_uri);
            const auto nodes = descendants(info, "GeneratedType", xr_uri);
            std::optional<model::UuidValue> ext_dimension_owner;
            if (element(owner, "ChartOfAccounts", md_uri)) {
                for (const auto node : nodes) {
                    if (attribute(node, "category") != "ExtDimensionTypes") continue;
                    const auto ids = descendants(node, "TypeId", xr_uri);
                    if (!ids.empty())
                        ext_dimension_owner = model::UuidValue{canonical_uuid(content(ids.front()), "$/GeneratedType/TypeId")};
                    break;
                }
            }
            for (const auto node : nodes) {
                const auto name = required_attribute(node, "name", "$/GeneratedType");
                const auto category = attribute(node, "category").value_or("");
                const auto ids = descendants(node, "TypeId", xr_uri);
                if (ids.empty())
                    fail("$/GeneratedType/TypeId", "GeneratedType.TypeId", "missing", "Generated type UUID is absent");
                const model::UuidValue type_id{canonical_uuid(content(ids.front()), "$/GeneratedType/TypeId")};
                const bool ext_dimension = ext_dimension_owner &&
                    (category == "ExtDimensionTypes" || category == "ExtDimensionTypesRow");
                MetadataTypeDescriptor entry{type_id, ext_dimension ? *ext_dimension_owner : owner_id, name, category};
                if (category == "Ref" && element(owner, "Catalog", md_uri)) {
                    for (const auto item : children(direct_child(direct_child(owner, "Properties", md_uri), "Owners", md_uri))) {
                        if (element(item, "Item", xr_uri)) entry.catalog_owners.push_back(content(item));
                    }
                }
                const auto [known, inserted] = generated.emplace(name, entry);
                if (!inserted && known->second != entry)
                    fail("$/GeneratedType", "consistent shared generated type identity", name,
                        "Generated type name has conflicting TypeId, owner or category");
                if (inserted) types.push_back(entry);
                registered.push_back(std::move(entry));
            }
            return registered;
        };
        const auto describe_member = [&](xmlNodePtr member, const model::UuidValue& owner_id,
                                         std::optional<model::TypeDomainPatternValue> known_type = std::nullopt) {
            const auto path = "$/ChildObjects/" + local_name(member);
            const auto uuid = required_attribute(member, "uuid", path);
            const auto properties = direct_child(member, "Properties", md_uri);
            const auto name = content(direct_child(properties, "Name", md_uri));
            if (name.empty()) fail(path + "/Properties/Name", "nonempty member name", "missing", "Metadata member has no name");
            const auto type_node = direct_child(properties, "Type", md_uri);
            if (!type_node && direct_child_named(properties, "Type"))
                fail(path + "/" + name + "/Properties/Type", "MDClasses Type element namespace", "wrong namespace",
                    "Metadata Type element uses an unexpected namespace");
            return PendingMember{owner_id, name, model::UuidValue{canonical_uuid(uuid, path + "/@uuid")},
                type_node, path + "/" + name + "/Properties/Type", std::move(known_type)};
        };
        const auto reference_names = [](xmlNodePtr references, bool document_roots) {
            std::vector<std::string> result;
            for (const auto item : children(references)) {
                if (!element(item, "Item", xr_uri)) continue;
                auto name = content(item);
                if (document_roots) {
                    if (!name.starts_with("Document.")) continue;
                    if (const auto member = name.find('.', std::string_view{"Document."}.size()); member != std::string::npos)
                        name.resize(member);
                }
                result.push_back(std::move(name));
            }
            std::ranges::sort(result);
            result.erase(std::ranges::unique(result).begin(), result.end());
            return result;
        };
        for (std::size_t doc_index = 0; doc_index < documents.size(); ++doc_index) {
            xmlDocPtr doc = documents[doc_index].get();
            xmlNodePtr root = xmlDocGetRootElement(doc);
            auto md_objects = children(root);
            xmlNodePtr metadata_object = nullptr;
            for (xmlNodePtr child : md_objects) if (namespace_uri(child) == md_uri && local_name(child) != "InternalInfo") {
                metadata_object = child; break;
            }
            if (!metadata_object) fail("$/Documents/" + std::to_string(doc_index), "one MDClasses object", "missing", "Metadata XML has no metadata object");
            const std::string object_name = required_attribute(metadata_object, "uuid", "$/Documents/" + std::to_string(doc_index));
            model::UuidValue object_uuid{canonical_uuid(object_name, "$/MetadataObject/@uuid")};
            xmlNodePtr object_properties = direct_child(metadata_object, "Properties", md_uri);
            const std::string metadata_name = content(direct_child(object_properties, "Name", md_uri));
            const auto object_types = register_types(metadata_object, object_uuid);
            if (element(metadata_object, "Constant", md_uri)) {
                pending_members.push_back(describe_member(metadata_object, constants_owner));
                has_constants = true;
            }
            if (local_name(metadata_object) == "DefinedType" || local_name(metadata_object) == "Characteristic") {
                xmlNodePtr type_node = direct_child(object_properties, "Type", md_uri);
                if (!type_node && direct_child_named(object_properties, "Type"))
                    fail("$/" + object_name + "/Properties/Type", "MDClasses Type element namespace", "wrong namespace",
                        "Metadata Type element uses an unexpected namespace");
                if (type_node) {
                    const std::string qname = local_name(metadata_object) + "." + metadata_name;
                    if (!type_sets.emplace(qname, TypeSet{type_node, "$/" + qname + "/Properties/Type"}).second)
                        fail("$/" + qname, "unique type-set name", qname, "Metadata type-set name is duplicated");
                }
            }
            if (local_name(metadata_object) == "ChartOfCharacteristicTypes") {
                xmlNodePtr type_node = direct_child(object_properties, "Type", md_uri);
                if (!type_node && direct_child_named(object_properties, "Type"))
                    fail("$/" + metadata_name + "/Properties/Type", "MDClasses Type element namespace", "wrong namespace",
                        "Metadata Type element uses an unexpected namespace");
                if (type_node) {
                    const std::string qname = "Characteristic." + metadata_name;
                    if (!type_sets.emplace(qname, TypeSet{type_node, "$/" + qname + "/Properties/Type"}).second)
                        fail("$/" + qname, "unique characteristic type-set name", qname,
                            "Characteristic type-set name is duplicated");
                }
            }
            const auto object_kind = local_name(metadata_object);
            if (object_kind == "CommonAttribute") {
                constexpr std::string_view property_path = "$/CommonAttribute/Properties";
                auto member = describe_member(metadata_object, object_uuid);
                if (!common_attribute_keys.insert(object_uuid.canonical).second ||
                    !common_attribute_names.insert(member.name).second)
                    fail("$/CommonAttribute", "unique common attribute UUID and name", {},
                        "Common attribute declaration is duplicated");
                const auto auto_use = content(direct_child(object_properties, "AutoUse", md_uri));
                if (auto_use != "Use" && auto_use != "DontUse")
                    fail(std::string(property_path) + "/AutoUse", "Use or DontUse", auto_use,
                        "Common attribute automatic use is unsupported");

                PendingCommonAttribute common{std::move(member), auto_use == "Use", {}};
                std::unordered_set<std::string> targets;
                for (const auto item : children(direct_child(object_properties, "Content", md_uri))) {
                    if (!element(item, "Item", xr_uri))
                        fail(std::string(property_path) + "/Content", "readable Item", local_name(item),
                            "Common attribute content item is invalid");
                    const auto owner = content(direct_child(item, "Metadata", xr_uri));
                    const auto use = content(direct_child(item, "Use", xr_uri));
                    if (owner.empty() || !targets.insert(owner).second)
                        fail(std::string(property_path) + "/Content", "unique named metadata owner", {},
                            "Common attribute content owner is missing or duplicated");
                    if (use == "Use" || use == "DontUse")
                        common.overrides.emplace(owner, use == "Use");
                    else if (use != "Auto")
                        fail(std::string(property_path) + "/Content/Use", "Use, DontUse, or Auto", use,
                            "Common attribute content use is unsupported");
                }
                const auto separation = content(direct_child(object_properties, "DataSeparation", md_uri));
                const auto separated_use = content(direct_child(object_properties, "SeparatedDataUse", md_uri));
                if (separation == "DontUse" || (separation == "Separate" && separated_use == "IndependentlyAndSimultaneously"))
                    common_attributes.push_back(std::move(common));
                continue;
            }
            if (!object_types.empty() && std::ranges::find(common_attribute_owner_kinds, object_kind) !=
                common_attribute_owner_kinds.end()) {
                const auto [known, inserted] = common_attribute_owners.emplace(object_kind + "." + metadata_name, object_uuid);
                if (!inserted && known->second != object_uuid)
                    fail("$/MetadataObject/Properties/Name", "unique qualified common attribute owner", {},
                        "Common attribute owner name has conflicting object UUIDs");
            }

            if (object_kind == "FilterCriterion") {
                const auto documents = reference_names(direct_child(object_properties, "Content", md_uri), true);
                if (!documents.empty()) {
                    const auto index = filter_criteria.size();
                    filter_criteria.push_back(describe_member(metadata_object, object_uuid));
                    for (const auto& document : documents) criteria_by_document[document].push_back(index);
                }
            } else if (object_kind == "DocumentJournal" &&
                std::ranges::find(object_types, "List", &MetadataTypeDescriptor::category) != object_types.end()) {
                journal_documents.emplace_back(object_uuid,
                    reference_names(direct_child(object_properties, "RegisteredDocuments", md_uri), true));
            }
            const auto ext_dimension_type = std::ranges::find(object_types, "ExtDimensionTypes",
                &MetadataTypeDescriptor::category);
            const bool register_owner = object_kind == "InformationRegister" || object_kind == "AccumulationRegister" ||
                object_kind == "AccountingRegister" || object_kind == "CalculationRegister";
            if (register_owner) {
                const auto record_set = std::ranges::find(object_types, "RecordSet", &MetadataTypeDescriptor::category);
                if (record_set != object_types.end()) {
                    model::TypeDomainEntry type;
                    type.term = model::TypeDomainTerm::object;
                    type.type_uuid = record_set->type_id;
                    type.type_name = model::QualifiedName{record_set->name};
                    register_record_sets.emplace(object_kind + "." + metadata_name,
                        MetadataMemberDescriptor{object_uuid, metadata_name, object_uuid,
                            model::TypeDomainPatternValue{{std::move(type)}}, {}, MetadataMemberScope::register_records});
                }
            } else if (object_kind == "Document" &&
                std::ranges::find(object_types, "Object", &MetadataTypeDescriptor::category) != object_types.end()) {
                auto registers = reference_names(direct_child(object_properties, "RegisterRecords", md_uri), false);
                if (!registers.empty()) document_registers.emplace_back(object_uuid, std::move(registers));
            }
            for (const auto member : children(direct_child(metadata_object, "ChildObjects", md_uri))) {
                if (namespace_uri(member) != md_uri) continue;
                const auto kind = local_name(member);
                const bool register_field = register_owner && (kind == "Dimension" || kind == "Resource");
                const bool enum_value = object_kind == "Enum" && kind == "EnumValue";
                const bool journal_column = object_kind == "DocumentJournal" && kind == "Column";
                const bool addressing_field = object_kind == "Task" && kind == "AddressingAttribute";
                const bool accounting_flag = object_kind == "ChartOfAccounts" && kind == "AccountingFlag";
                const bool ext_dimension_flag = object_kind == "ChartOfAccounts" && kind == "ExtDimensionAccountingFlag" &&
                    ext_dimension_type != object_types.end();
                if (kind != "Attribute" && kind != "TabularSection" &&
                    !register_field && !enum_value && !journal_column && !addressing_field &&
                    !accounting_flag && !ext_dimension_flag) continue;
                if (object_types.empty())
                    fail("$/ChildObjects", "GeneratedType for object owner", local_name(metadata_object),
                        "Metadata members have no generated object owner");
                if (kind != "TabularSection") {
                    if (accounting_flag || ext_dimension_flag)
                        pending_members.push_back(describe_member(member, ext_dimension_flag ? ext_dimension_type->owner_id : object_uuid,
                            model::TypeDomainPatternValue{{model::TypeDomainEntry{.term = model::TypeDomainTerm::boolean}}}));
                    else {
                        auto descriptor = describe_member(member, object_uuid);
                        if (object_kind == "InformationRegister" && kind == "Dimension" &&
                            content(direct_child(direct_child(member, "Properties", md_uri), "MainFilter", md_uri)) == "true") {
                            auto filter_item = descriptor;
                            filter_item.scope = MetadataMemberScope::list_filter_item;
                            pending_members.push_back(std::move(filter_item));
                        }
                        pending_members.push_back(std::move(descriptor));
                    }
                    continue;
                }
                constexpr std::string_view section_path = "$/ChildObjects/TabularSection";
                const model::UuidValue section_id{canonical_uuid(required_attribute(member, "uuid", section_path), section_path)};
                const auto section_types = register_types(member, section_id);
                const auto collection = std::ranges::find(section_types, "TabularSection", &MetadataTypeDescriptor::category);
                if (collection == section_types.end()) {
                    pending_members.push_back(describe_member(member, object_uuid));
                    continue;
                }
                model::TypeDomainEntry section_type;
                section_type.term = model::TypeDomainTerm::object;
                section_type.type_uuid = collection->type_id;
                section_type.type_name = model::QualifiedName{collection->name};
                pending_members.push_back(describe_member(member, object_uuid, model::TypeDomainPatternValue{{std::move(section_type)}}));
                for (const auto row_field : children(direct_child(member, "ChildObjects", md_uri))) {
                    if (element(row_field, "Attribute", md_uri)) pending_members.push_back(describe_member(row_field, section_id));
                }
            }
        }

        if (has_constants)
            types.push_back({constants_owner, constants_owner, "Constants", "Constants"});

        TypeParser type_parser{generated, type_sets, {}, {}, 0};
        std::vector<MetadataMemberDescriptor> members;
        members.reserve(pending_members.size());
        for (const auto& pending : pending_members) {
            auto parsed = pending.known_type
                ? std::pair{pending.known_type, std::optional<model::QualifiedName>{}}
                : type_parser.parse_type_node(pending.type_node, pending.path);
            members.push_back({pending.owner_id, pending.name, pending.key,
                std::move(parsed.first), std::move(parsed.second), pending.scope});
        }
        for (const auto& common : common_attributes) {
            const auto& pending = common.member;
            auto [type, unresolved] = type_parser.parse_type_node(pending.type_node, pending.path);
            const auto add = [&](const model::UuidValue& owner) {
                if (members.size() >= MetadataContext::max_members)
                    fail("$/Members", "bounded metadata member count", {}, "Too many common attribute members");
                if (type) type_parser.charge(type->entries.size(), pending.path);
                members.push_back({owner, pending.name, pending.key, type, unresolved, MetadataMemberScope::common_attribute});
            };
            if (common.automatic_use) {
                for (const auto& [name, owner] : common_attribute_owners) {
                    const auto override = common.overrides.find(name);
                    if (override == common.overrides.end() || override->second) add(owner);
                }
            } else {
                for (const auto& [name, use] : common.overrides) {
                    if (!use) continue;
                    const auto owner = common_attribute_owners.find(name);
                    if (owner != common_attribute_owners.end()) add(owner->second);
                }
            }
        }
        for (const auto& [document, registers] : document_registers) {
            for (const auto& name : registers) {
                const auto record_set = register_record_sets.find(name);
                if (record_set == register_record_sets.end()) continue;
                if (members.size() >= MetadataContext::max_members)
                    fail("$/Members", "bounded metadata member count", {}, "Too many document register record sets");
                auto member = record_set->second;
                member.owner_id = document;
                members.push_back(std::move(member));
            }
        }
        std::vector<std::optional<MetadataMemberDescriptor>> criterion_descriptors(filter_criteria.size());
        for (const auto& [journal, documents] : journal_documents) {
            std::unordered_set<std::size_t> seen;
            for (const auto& document : documents) {
                const auto found = criteria_by_document.find(document);
                if (found == criteria_by_document.end()) continue;
                for (const auto index : found->second) {
                    if (!seen.insert(index).second) continue;
                    if (members.size() >= MetadataContext::max_members)
                        fail("$/Members", "bounded metadata member count", {}, "Too many journal filter members");
                    auto& descriptor = criterion_descriptors[index];
                    if (!descriptor) {
                        const auto& criterion = filter_criteria[index];
                        auto [type, unresolved] = type_parser.parse_type_node(criterion.type_node, criterion.path);
                        descriptor.emplace(MetadataMemberDescriptor{criterion.owner_id, criterion.name, criterion.key,
                            std::move(type), std::move(unresolved), MetadataMemberScope::list_filter});
                    }
                    auto field = *descriptor;
                    field.owner_id = journal;
                    members.push_back(std::move(field));
                }
            }
        }
        for (auto& type : types) {
            if (const auto* expansion = type_parser.parse_type_set(type.name, 0)) {
                type_parser.charge(expansion->entries.size(), "$/GeneratedType");
                type.type_set = *expansion;
            }
        }
        auto context = MetadataContext::create(std::move(types), std::move(members));
        return context;
    } catch (const ParseFailure& failure) {
        return Result<MetadataContext>::failure({failure.diagnostic});
    } catch (const std::exception& exception) {
        return Result<MetadataContext>::failure({{"OOF3002", DiagnosticSeverity::error, {}, "$", {},
            "valid bounded metadata XML", "parser error", exception.what()}});
    }
}

}  // namespace oof::source

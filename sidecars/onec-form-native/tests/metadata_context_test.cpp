#include "oof/model/metamodel.hpp"
#include "oof/source/metadata_xml.hpp"
#include "oof/storage/value_codec.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <string>
#include <vector>

namespace {

using oof::MetadataContext;
using oof::MetadataMemberDescriptor;
using oof::MetadataMemberKey;
using oof::MetadataTypeDescriptor;
using oof::model::TypeDomainEntry;
using oof::model::TypeDomainPatternValue;
using oof::model::TypeDomainTerm;
using oof::model::UuidValue;

constexpr std::string_view md = "http://v8.1c.ru/8.3/MDClasses";
constexpr std::string_view xr = "http://v8.1c.ru/8.3/xcf/readable";
constexpr std::string_view core = "http://v8.1c.ru/8.1/data/core";

bool expect(bool condition, std::string_view message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

std::string metadata_document(
    std::string_view object_kind,
    std::string_view object_name,
    std::string_view object_uuid,
    std::string_view generated_name,
    std::string_view type_id,
    std::string_view attributes,
    std::string_view category = "Object") {
    return "<MetaDataObject xmlns=\"" + std::string(md) + "\" xmlns:xr=\"" + std::string(xr) +
        "\" xmlns:v8=\"" + std::string(core) + "\" xmlns:cfg=\"http://v8.1c.ru/8.1/data/enterprise/current-config\" "
        "xmlns:xs=\"http://www.w3.org/2001/XMLSchema\"><" + std::string(object_kind) + " uuid=\"" +
        std::string(object_uuid) + "\"><InternalInfo><xr:GeneratedType name=\"" + std::string(generated_name) +
        "\" category=\"" + std::string(category) + "\"><xr:TypeId>" + std::string(type_id) +
        "</xr:TypeId><xr:ValueId>aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa</xr:ValueId></xr:GeneratedType></InternalInfo>" +
        "<Properties><Name>" + std::string(object_name) + "</Name></Properties>" +
        std::string(attributes) + "</" + std::string(object_kind) + "></MetaDataObject>";
}

std::string attribute_xml(std::string_view name, std::string_view id, std::string_view type) {
    return "<Attribute uuid=\"" + std::string(id) + "\"><Properties><Name>" + std::string(name) +
        "</Name><Type>" + std::string(type) +
        "</Type></Properties></Attribute>";
}

TypeDomainPatternValue object_type(std::string uuid) {
    TypeDomainEntry entry;
    entry.term = TypeDomainTerm::object;
    entry.type_uuid = UuidValue{std::move(uuid)};
    return TypeDomainPatternValue{{entry}};
}

bool test_context_lookup_and_path() {
    const UuidValue root_id{"11111111-1111-4111-8111-111111111111"};
    const UuidValue child_id{"22222222-2222-4222-8222-222222222222"};
    const UuidValue owner_id{"99999999-9999-4999-8999-999999999999"};
    const UuidValue unrelated_owner{"77777777-7777-4777-8777-777777777777"};
    const UuidValue unrelated_type{"66666666-6666-4666-8666-666666666666"};
    std::vector<MetadataTypeDescriptor> types{
        {root_id, owner_id, "CatalogObject.Root"}, {child_id, UuidValue{"88888888-8888-4888-8888-888888888888"}, "CatalogObject.Child"},
        {unrelated_type, unrelated_owner, "CatalogObject.Unrelated"}};
    std::vector<MetadataMemberDescriptor> members{
        {owner_id, "Child", MetadataMemberKey{UuidValue{"33333333-3333-4333-8333-333333333333"}}, object_type(child_id.canonical), std::nullopt},
        {UuidValue{"88888888-8888-4888-8888-888888888888"}, "Value", MetadataMemberKey{UuidValue{"44444444-4444-4444-8444-444444444444"}},
            TypeDomainPatternValue{{TypeDomainEntry{.term = TypeDomainTerm::boolean}}}, std::nullopt},
        {owner_id, "Alias", MetadataMemberKey{std::int64_t{7}}, object_type(child_id.canonical), std::nullopt}};
    auto context_result = MetadataContext::create(std::move(types), std::move(members));
    if (!expect(context_result.ok(), "MetadataContext::create rejected a valid synthetic descriptor set")) return false;
    const auto context = context_result.value();
    const std::array names{std::string{"Child"}, std::string{"Value"}};
    auto path = context.resolve_names(object_type(root_id.canonical), names);
    if (!expect(path.ok(), "cross-type name path did not resolve")) return false;
    if (!expect(path.value().keys.size() == 2 && path.value().members == std::vector<std::string>(names.begin(), names.end()) &&
            path.value().leaf_type && path.value().leaf_type->entries.front().term == TypeDomainTerm::boolean,
            "cross-type path returned the wrong keys or leaf type")) return false;
    const std::array keys{MetadataMemberKey{std::int64_t{7}}};
    const auto by_key = context.resolve_keys(object_type(root_id.canonical), keys);
    if (!expect(by_key.ok() && by_key.value().members == std::vector<std::string>{"Alias"}, "numeric registered key lookup failed")) return false;
    const std::array wrong_root_names{std::string{"Child"}};
    if (!expect(!context.resolve_names(object_type(unrelated_type.canonical), wrong_root_names), "wrong-owner member lookup was accepted")) return false;
    const std::array missing_names{std::string{"Missing"}};
    if (!expect(!context.resolve_names(object_type(root_id.canonical), missing_names), "unknown member lookup was accepted")) return false;
    const auto empty = context.resolve_names(object_type(root_id.canonical), {});
    return expect(empty.ok() && empty.value().leaf_type == object_type(root_id.canonical), "empty path did not preserve its root type");
}

bool test_list_filter_paths() {
    constexpr std::string_view list_id = "11111111-1111-4111-8111-111111111111";
    constexpr std::string_view journal_id = "22222222-2222-4222-8222-222222222222";
    const UuidValue custom_field{"33333333-3333-4333-8333-333333333333"};
    const UuidValue journal_field{"44444444-4444-4444-8444-444444444444"};
    const std::array xml{
        metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999",
            "CatalogList.Root", list_id, "<ChildObjects>" +
                attribute_xml("Custom", custom_field.canonical, "<v8:Type>xs:string</v8:Type>") +
                "</ChildObjects>", "List"),
        metadata_document("DocumentJournal", "Journal", "88888888-8888-4888-8888-888888888888",
            "DocumentJournalList.Journal", journal_id, "<ChildObjects><Column uuid=\"" + journal_field.canonical +
                "\"><Properties><Name>Product</Name></Properties></Column></ChildObjects>", "List"),
    };
    const auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "list metadata and journal columns must load")) return false;
    const auto root = object_type(std::string(list_id));
    constexpr std::array properties{"Value", "Use", "ValueFrom", "ValueTo", "ComparisonType"};
    for (std::size_t index = 0; index < properties.size(); ++index) {
        const std::array<std::string, 3> names{"Filter", "Custom", properties[index]};
        const std::array<MetadataMemberKey, 3> keys{std::int64_t{-60001}, custom_field,
            -2 - static_cast<std::int64_t>(index)};
        const auto by_name = context.value().resolve_names(root, names);
        const auto by_key = context.value().resolve_keys(root, keys);
        if (!expect(by_name.ok() && by_key.ok() && by_name.value() == by_key.value() &&
                by_name.value().keys == std::vector<MetadataMemberKey>(keys.begin(), keys.end()),
                "filter item property must have a reversible name and storage identity")) return false;
        const auto& type = by_key.value().leaf_type;
        if (!expect(index == 1 ? type && type->entries.front().term == TypeDomainTerm::boolean : !type,
                "filter property must use the boolean or the control's stored domain")) return false;
    }
    const std::array<MetadataMemberKey, 3> standard{std::int64_t{-60001}, std::int64_t{-3}, std::int64_t{-2}};
    const auto description = context.value().resolve_keys(root, standard);
    if (!expect(description.ok() && description.value().members == std::vector<std::string>{"Filter", "Description", "Value"},
            "native catalog Description filter key must resolve")) return false;
    const std::array<oof::model::DataPathMember, 3> saved_members{
        oof::model::DataPathMember{"Filter"}, {"", custom_field}, {"Use"}};
    const auto portable = MetadataContext::resolve_composite_path(root, saved_members, std::nullopt);
    if (!expect(portable && *portable && portable->value().leaf_type &&
            portable->value().leaf_type->entries.front().term == TypeDomainTerm::boolean,
            "configured filter UUID and Use type must be available without metadata")) return false;
    const auto reopened = MetadataContext::resolve_composite_path(root, portable->value().keys, std::nullopt);
    if (!expect(reopened && *reopened && reopened->value() == portable->value(),
            "portable list filter names and keys must roundtrip")) return false;
    const auto indexed = MetadataContext::resolve_composite_path(root, saved_members, std::nullopt, &context.value());
    if (!expect(indexed && *indexed && indexed->value().members[1] == "Custom" &&
            indexed->value().keys == portable->value().keys,
            "indexed list filter must resolve an explicit field UUID in its owner")) return false;
    auto other_owner = saved_members;
    other_owner[1].uuid = journal_field;
    const auto foreign = MetadataContext::resolve_composite_path(root, other_owner, std::nullopt, &context.value());
    if (!expect(foreign && !*foreign, "indexed list filter must reject another owner's explicit field UUID")) return false;
    const auto unscoped_standard = MetadataContext::resolve_composite_path(root, standard, std::nullopt);
    const auto scoped_standard = MetadataContext::resolve_composite_path(root, standard, oof::model::FormExtensionKind::catalog_list);
    if (!expect(unscoped_standard && !*unscoped_standard && scoped_standard && *scoped_standard &&
            scoped_standard->value() == description.value(),
            "numeric filter fields require their confirmed catalog-list owner")) return false;
    auto display_name_root = root;
    display_name_root.entries.front().type_name = oof::model::QualifiedName{"CatalogList.Root"};
    const std::array<oof::model::DataPathMember, 3> standard_members{
        oof::model::DataPathMember{"Filter"}, {"Description"}, {"Use"}};
    const auto unscoped_name = MetadataContext::resolve_composite_path(display_name_root, standard_members, std::nullopt);
    if (!expect(unscoped_name && !*unscoped_name,
            "a display name alone cannot identify a standard field after binary readback")) return false;
    auto incompatible_use = saved_members;
    incompatible_use.back().type = TypeDomainPatternValue{{TypeDomainEntry{.term = TypeDomainTerm::string}}};
    const auto wrong_use = MetadataContext::resolve_composite_path(root, incompatible_use, std::nullopt);
    if (!expect(wrong_use && !*wrong_use, "Use requires the platform Boolean type")) return false;
    const std::array<MetadataMemberKey, 3> journal{std::int64_t{-60001}, journal_field, std::int64_t{-3}};
    const auto column = context.value().resolve_keys(object_type(std::string(journal_id)), journal);
    return expect(column.ok() && column.value().members == std::vector<std::string>{"Filter", "Product", "Use"},
            "journal column must resolve through its own list") &&
        expect(!context.value().resolve_keys(root, journal), "filter column from another owner must be rejected");
}

bool test_filter_criterion_select_value() {
    constexpr std::string_view criterion_list_id = "11111111-1111-4111-8111-111111111111";
    constexpr std::string_view catalog_list_id = "22222222-2222-4222-8222-222222222222";
    const std::array xml{
        metadata_document("FilterCriterion", "Customer", "99999999-9999-4999-8999-999999999999",
            "FilterCriterionList.Customer", criterion_list_id, {}, "List"),
        metadata_document("Catalog", "Customer", "88888888-8888-4888-8888-888888888888",
            "CatalogList.Customer", catalog_list_id, {}, "List"),
    };
    const auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "criterion list metadata must load")) return false;
    const auto root = object_type(std::string(criterion_list_id));
    const std::array<std::string, 3> names{"Filter", "SelectValue", "Value"};
    const std::array<MetadataMemberKey, 3> keys{std::int64_t{-60001}, std::int64_t{-60002}, std::int64_t{-2}};
    const std::array<oof::model::DataPathMember, 3> members{oof::model::DataPathMember{"Filter"}, {"SelectValue"}, {"Value"}};
    const auto by_name = context.value().resolve_names(root, names);
    const auto by_key = context.value().resolve_keys(root, keys);
    if (!expect(by_name && by_key && by_name.value() == by_key.value() &&
            by_name.value().keys == std::vector<MetadataMemberKey>(keys.begin(), keys.end()) &&
            !by_key.value().leaf_type,
            "SelectValue.Value must resolve under a criterion list and use the control's stored domain")) return false;

    constexpr auto extension = oof::model::FormExtensionKind::filter_criterion_list;
    const auto detached_names = MetadataContext::resolve_composite_path(root, members, extension);
    const auto detached_keys = MetadataContext::resolve_composite_path(root, keys, extension);
    const auto detached_unscoped = MetadataContext::resolve_composite_path(root, keys, std::nullopt);
    const auto unrelated_root = object_type(std::string(catalog_list_id));
    auto invalid_leaf_keys = keys;
    invalid_leaf_keys.back() = std::int64_t{-3};
    const auto detached_invalid_leaf = MetadataContext::resolve_composite_path(root, invalid_leaf_keys, extension);
    return expect(detached_names && *detached_names && detached_keys && *detached_keys &&
            detached_names->value() == by_name.value() && detached_keys->value() == by_key.value(),
            "a criterion-list form extension must identify the detached MainAttribute filter") &&
        expect(detached_unscoped && !*detached_unscoped && !context.value().resolve_keys(unrelated_root, keys),
            "SelectValue must require criterion-list ownership") &&
        expect(detached_invalid_leaf && !*detached_invalid_leaf && !context.value().resolve_keys(root, invalid_leaf_keys),
            "SelectValue exposes Value only");
}

bool test_journal_filter_criteria() {
    const UuidValue criterion_id{"99999999-9999-4999-8999-999999999999"};
    const UuidValue journal_id{"88888888-8888-4888-8888-888888888888"};
    const UuidValue independent_journal_id{"77777777-7777-4777-8777-777777777777"};
    const auto source = [](std::string xml, std::string_view properties) {
        xml.insert(xml.find("</Properties>"), properties);
        return xml;
    };
    const std::array xml{
        source(metadata_document("FilterCriterion", "Customer", criterion_id.canonical,
            "FilterCriterionList.Customer", "11111111-1111-4111-8111-111111111111", {}, "List"),
            "<Type><v8:Type>xs:string</v8:Type></Type><Content>"
            "<xr:Item>Document.Order.Attribute.Customer</xr:Item>"
            "<xr:Item>Document.Order.Attribute.Payer</xr:Item></Content>"),
        source(metadata_document("DocumentJournal", "Orders", journal_id.canonical,
            "DocumentJournalList.Orders", "22222222-2222-4222-8222-222222222222", {}, "List"),
            "<RegisteredDocuments><xr:Item>Document.Order</xr:Item>"
            "<xr:Item>Document.Invoice</xr:Item></RegisteredDocuments>"),
        source(metadata_document("DocumentJournal", "Invoices", independent_journal_id.canonical,
            "DocumentJournalList.Invoices", "33333333-3333-4333-8333-333333333333", {}, "List"),
            "<RegisteredDocuments><xr:Item>Document.Invoice</xr:Item></RegisteredDocuments>"),
    };
    const auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "journal and criterion metadata must load")) return false;
    const auto orders = object_type("22222222-2222-4222-8222-222222222222");
    const auto invoices = object_type("33333333-3333-4333-8333-333333333333");
    const std::array<std::string, 3> names{"Filter", "Customer", "Use"};
    const std::array<MetadataMemberKey, 3> keys{std::int64_t{-60001}, criterion_id, std::int64_t{-3}};
    const auto by_key = context.value().resolve_keys(orders, keys);
    const auto by_name = context.value().resolve_names(orders, names);
    if (!expect(by_key && by_name && by_key.value() == by_name.value(),
            "a criterion shared by one registered document must resolve by name and UUID")) return false;
    const std::array<oof::model::DataPathMember, 3> saved_members{
        oof::model::DataPathMember{"Filter"}, {"Customer", criterion_id}, {"Use"}};
    const auto portable = MetadataContext::resolve_composite_path(orders, saved_members, std::nullopt);
    const std::array<std::string, 1> direct_member{"Customer"};
    return expect(portable && *portable && portable->value().keys == by_key.value().keys,
               "the named journal criterion must assemble without metadata") &&
        expect(!context.value().resolve_keys(invoices, keys) && !context.value().resolve_names(invoices, names),
               "another journal cannot use a criterion outside its registered documents") &&
        expect(!context.value().resolve_names(orders, direct_member),
               "the criterion must be visible only under the journal filter");
}

bool test_document_register_records() {
    using oof::model::DataPathMember;
    using oof::model::FormExtensionKind;
    const UuidValue ledger{"11111111-1111-4111-8111-111111111111"};
    const auto record_set = object_type("22222222-2222-4222-8222-222222222222");
    const auto document = object_type("33333333-3333-4333-8333-333333333333");
    const auto other_document = object_type("44444444-4444-4444-8444-444444444444");
    auto order = metadata_document("Document", "Order", "55555555-5555-4555-8555-555555555555",
        "DocumentObject.Order", document.entries.front().type_uuid->canonical, {});
    order.insert(order.find("</Properties>"), "<RegisterRecords>"
        "<xr:Item>AccountingRegister.Ledger</xr:Item><xr:Item>AccountingRegister.Ledger</xr:Item></RegisterRecords>");
    const std::array xml{
        order,
        metadata_document("Document", "Invoice", "66666666-6666-4666-8666-666666666666",
            "DocumentObject.Invoice", other_document.entries.front().type_uuid->canonical, {}),
        metadata_document("AccountingRegister", "Ledger", ledger.canonical,
            "AccountingRegisterRecordSet.Ledger", record_set.entries.front().type_uuid->canonical, {}, "RecordSet"),
    };
    const auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "document and register metadata must load")) return false;
    const std::array<std::string, 2> names{"RegisterRecords", "Ledger"};
    const std::array<MetadataMemberKey, 2> keys{std::int64_t{-8}, ledger};
    const auto by_name = context.value().resolve_names(document, names);
    const auto by_key = context.value().resolve_keys(document, keys);
    if (!expect(by_name && by_key && by_name.value() == by_key.value() && by_key.value().leaf_type == record_set,
            "document movements must resolve their owner, key and record set type")) return false;
    const std::array path{DataPathMember{"RegisterRecords"}, DataPathMember{"Ledger", ledger, record_set}};
    const auto portable = MetadataContext::resolve_composite_path(document, path, FormExtensionKind::document);
    const auto reopened = MetadataContext::resolve_composite_path(document, keys, FormExtensionKind::document);
    const auto foreign = MetadataContext::resolve_composite_path(other_document, path, FormExtensionKind::document,
        &context.value());
    auto wrong_type = path;
    wrong_type.back().type = document;
    const auto mismatched = MetadataContext::resolve_composite_path(document, wrong_type, FormExtensionKind::document,
        &context.value());
    return expect(portable && *portable && reopened && *reopened &&
            portable->value().keys == reopened->value().keys && reopened->value().keys == by_key.value().keys,
            "the register UUID must assemble and reopen without a metadata context") &&
        expect(foreign && !*foreign && !context.value().resolve_keys(other_document, keys),
            "a register outside the declared document must be rejected") &&
        expect(mismatched && !*mismatched, "an edited record set type must agree with the selected register") &&
        expect(!MetadataContext::resolve_composite_path(document, keys, FormExtensionKind::catalog_item),
            "the numeric movement selector belongs to a document object");
}

bool test_document_object_reference_binding() {
    const UuidValue order_owner{"11111111-1111-4111-8111-111111111111"};
    const UuidValue invoice_owner{"22222222-2222-4222-8222-222222222222"};
    const auto order = object_type("33333333-3333-4333-8333-333333333333");
    const auto order_reference = object_type("44444444-4444-4444-8444-444444444444");
    const auto invoice_reference = object_type("55555555-5555-4555-8555-555555555555");
    const auto order_list = object_type("66666666-6666-4666-8666-666666666666");
    const auto order_type = *order.entries.front().type_uuid;
    const auto reference_type = *order_reference.entries.front().type_uuid;
    const auto other_type = *invoice_reference.entries.front().type_uuid;
    const auto list_type = *order_list.entries.front().type_uuid;
    const auto context = MetadataContext::create({
        {order_type, order_owner, "DocumentObject.Order", "Object"},
        {reference_type, order_owner, "DocumentRef.Order", "Ref"},
        {other_type, invoice_owner, "DocumentRef.Invoice", "Ref"},
        {list_type, order_owner, "DocumentList.Order", "List"},
    }, {});
    if (!expect(context.ok(), "document object metadata must load")) return false;
    const std::array<std::string, 1> names{"Ref"};
    const std::array<MetadataMemberKey, 1> keys{std::int64_t{-5}};
    const auto by_name = context.value().resolve_names(order, names);
    const auto by_key = context.value().resolve_keys(order, keys);
    const auto partial = MetadataContext::create({
        {order_type, order_owner, "DocumentObject.Order", "Object"},
        {reference_type, invoice_owner, "DocumentRef.Order", "Ref"},
        {other_type, order_owner, "DocumentRef.Invoice", "Ref"},
    }, {});
    if (!expect(partial.ok(), "an incomplete owner mapping must remain readable")) return false;
    const auto without_reference = partial.value().resolve_keys(order, keys);
    return expect(by_name && by_key && by_name.value() == by_key.value() &&
        by_name.value().leaf_type == order_reference && by_name.value().keys.front() == keys.front(),
        "DocumentObject.Ref must use the generated reference of exactly the same document") &&
        expect(without_reference && !without_reference.value().leaf_type,
            "a foreign generated reference must not supply the leaf type") &&
        expect(!context.value().resolve_keys(order_list, keys), "the object reference key is not a list member");
}

bool test_register_list_filter_fields() {
    const UuidValue account_field{"33333333-3333-4333-8333-333333333333"};
    const UuidValue calculation_field{"44444444-4444-4444-8444-444444444444"};
    const auto account_type = object_type("11111111-1111-4111-8111-111111111111");
    const auto calculation_type = object_type("22222222-2222-4222-8222-222222222222");
    const auto xml = std::array{
        metadata_document("AccountingRegister", "Ledger", "99999999-9999-4999-8999-999999999999",
            "AccountingRegisterList.Ledger", account_type.entries.front().type_uuid->canonical,
            "<ChildObjects><Dimension uuid=\"" + account_field.canonical + "\">"
            "<Properties><Name>Department</Name><Type><v8:Type>xs:string</v8:Type></Type></Properties>"
            "</Dimension></ChildObjects>", "List"),
        metadata_document("CalculationRegister", "Payroll", "88888888-8888-4888-8888-888888888888",
            "CalculationRegisterList.Payroll", calculation_type.entries.front().type_uuid->canonical,
            "<ChildObjects><Dimension uuid=\"" + calculation_field.canonical + "\">"
            "<Properties><Name>Department</Name><Type><v8:Type>xs:string</v8:Type></Type></Properties>"
            "</Dimension></ChildObjects>", "List"),
    };
    const auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "accounting and calculation register dimensions must be indexed")) return false;
    const std::array<std::string, 3> names{"Filter", "Department", "Use"};
    const std::array<MetadataMemberKey, 3> account_keys{std::int64_t{-60001}, account_field, std::int64_t{-3}};
    const std::array<MetadataMemberKey, 3> calculation_keys{std::int64_t{-60001}, calculation_field, std::int64_t{-3}};
    const auto account = context.value().resolve_names(account_type, names);
    const auto calculation = context.value().resolve_names(calculation_type, names);
    if (!expect(account && calculation &&
        account.value().keys == std::vector<MetadataMemberKey>(account_keys.begin(), account_keys.end()) &&
        calculation.value().keys == std::vector<MetadataMemberKey>(calculation_keys.begin(), calculation_keys.end()) &&
        context.value().resolve_keys(account_type, account_keys) &&
        context.value().resolve_keys(calculation_type, calculation_keys) &&
        !context.value().resolve_keys(account_type, calculation_keys),
        "register-list dimensions must resolve by UUID and name within their own owner")) return false;

    constexpr auto main_extension = oof::model::FormExtensionKind::accounting_register_record_list;
    auto other_owner = calculation_type;
    other_owner.entries.front().type_name = oof::model::QualifiedName{"CalculationRegisterList.Payroll"};
    const TypeDomainPatternValue boolean_type{{TypeDomainEntry{.term = TypeDomainTerm::boolean}}};
    struct Field {
        const char* name;
        std::int64_t key;
    };
    constexpr std::array fields{Field{"Account", -10}, Field{"Recorder", -3}};
    constexpr std::array roles{Field{"Value", -2}, Field{"Use", -3}};
    for (const auto& field : fields) {
        for (const auto& role : roles) {
            const std::array<std::string, 3> filter_names{"Filter", field.name, role.name};
            const std::array<MetadataMemberKey, 3> filter_keys{std::int64_t{-60001}, field.key, role.key};
            const std::array<oof::model::DataPathMember, 3> members{
                oof::model::DataPathMember{"Filter"}, {field.name}, {role.name}};
            const auto by_name = context.value().resolve_names(account_type, filter_names);
            const auto by_key = context.value().resolve_keys(account_type, filter_keys);
            const auto indexed = MetadataContext::resolve_composite_path(account_type, members, std::nullopt, &context.value());
            const auto detached = MetadataContext::resolve_composite_path(account_type, members, main_extension);
            const auto reopened = MetadataContext::resolve_composite_path(account_type, filter_keys, main_extension);
            if (!expect(by_name && by_key && indexed && *indexed && detached && *detached && reopened && *reopened &&
                    by_name.value() == by_key.value() && indexed->value() == by_key.value() &&
                    detached->value() == by_key.value() && reopened->value() == by_key.value(),
                    "accounting filter name and key must roundtrip with its indexed or detached owner")) return false;
            const auto& leaf = by_key.value().leaf_type;
            if (!expect(role.key == -3 ? leaf == boolean_type : !leaf,
                    "accounting filter Use is Boolean and Value keeps the control's stored type")) return false;
            const auto foreign = MetadataContext::resolve_composite_path(other_owner, members, main_extension);
            const auto unscoped = MetadataContext::resolve_composite_path(account_type, filter_keys, std::nullopt);
            const auto row = MetadataContext::resolve_table_row_filter(oof::model::TableSourceExtensionKind::tabular_section,
                std::array<MetadataMemberKey, 3>{oof::table_row_filter_key, field.key, role.key}, &account_type, &context.value());
            if (!expect(!context.value().resolve_names(other_owner, filter_names) &&
                    !context.value().resolve_keys(other_owner, filter_keys) && foreign && !*foreign &&
                    unscoped && !*unscoped && !row,
                    "accounting fields require a confirmed AccountingRegisterList Filter owner")) return false;
        }
    }
    const std::array<MetadataMemberKey, 3> account_dt{std::int64_t{-60001}, std::int64_t{-6}, std::int64_t{-2}};
    const auto detached_account_dt = MetadataContext::resolve_composite_path(account_type, account_dt, main_extension);
    return expect(!context.value().resolve_keys(account_type, account_dt) && detached_account_dt && !*detached_account_dt,
        "AccountDt requires separately established correspondence before it can be resolved");
}

bool test_standard_period_binding_members() {
    const auto period = object_type("2fdc88ec-7c9b-43cd-8ba5-873f043bdd88");
    const auto variant = object_type("64918fa8-6f26-4dc3-90e6-b6d3f5b0087f");
    TypeDomainEntry date;
    date.term = TypeDomainTerm::date;
    date.date = {true, false};
    const TypeDomainPatternValue date_only{{date}};
    const std::array names{std::string{"Variant"}, std::string{"StartDate"}, std::string{"EndDate"}};
    const std::array types{variant, date_only, date_only};

    const auto detached = MetadataContext::create({}, {});
    if (!expect(detached.ok(), "empty configuration index must be valid")) return false;
    const auto& platform = MetadataContext::platform_bindings();
    for (const auto* context : {&platform, &detached.value()}) {
        for (std::size_t index = 0; index < names.size(); ++index) {
            const std::array name{names[index]};
            const std::array key{MetadataMemberKey{static_cast<std::int64_t>(index)}};
            const auto by_name = context->resolve_names(period, name);
            const auto by_key = context->resolve_keys(period, key);
            if (!expect(by_name && by_key && by_name.value() == by_key.value() &&
                by_key.value().members == std::vector<std::string>{name[0]} &&
                by_name.value().keys == std::vector<MetadataMemberKey>{key[0]} &&
                by_key.value().leaf_type == types[index],
                "standard period members must preserve their named keys and exact types")) return false;
        }
    }
    const UuidValue member{"22222222-2222-4222-8222-222222222222"};
    const auto report = object_type("11111111-1111-4111-8111-111111111111");
    const std::array xml{metadata_document("Report", "Probe", "99999999-9999-4999-8999-999999999999",
        "ReportObject.Probe", report.entries.front().type_uuid->canonical, "<ChildObjects>" +
        attribute_xml("Since", member.canonical, "<v8:Type>v8:StandardBeginningDate</v8:Type>") +
        "</ChildObjects>")};
    const auto index = oof::source::parse_metadata_context(xml);
    if (!expect(index.ok(), "StandardBeginningDate must be accepted as a core metadata QName")) return false;
    const std::array beginning_keys{MetadataMemberKey{member}, MetadataMemberKey{std::int64_t{1}}};
    const std::array beginning_names{std::string{"Since"}, std::string{"Date"}};
    const auto beginning = index.value().resolve_keys(report, beginning_keys);
    const auto named = index.value().resolve_names(report, beginning_names);
    return expect(beginning && named && beginning.value() == named.value() && beginning.value().leaf_type == date_only,
        "StandardBeginningDate.Date must resolve to native key 1 with date-only qualifiers");
}

bool test_platform_binding_owners() {
    const auto composer = object_type("cab0d12b-3c88-4993-8edc-8c3827cadc7d");
    const auto report_builder = object_type("0dda99d9-ae9f-43d2-b7ac-44f3fb0d4059");
    const auto& platform = MetadataContext::platform_bindings();
    const std::array filter_keys{MetadataMemberKey{std::int64_t{0}}, MetadataMemberKey{std::int64_t{1}}};
    const std::array filter_names{std::string("Settings"), std::string("Filter")};
    const auto composer_filter = platform.resolve_keys(composer, filter_keys);
    const auto rebuilt = platform.resolve_names(composer, filter_names);
    if (!expect(composer_filter && rebuilt && composer_filter.value() == rebuilt.value() &&
            rebuilt.value().leaf_type == object_type("f6841c6b-6c71-4c82-ae9e-d08b49db326c"),
            "DataCompositionSettingsComposer.Settings.Filter did not roundtrip without configuration metadata"))
        return false;
    const auto builder_filter = platform.resolve_keys(report_builder, std::span(filter_keys).first(1));
    if (!expect(builder_filter && builder_filter.value().members == std::vector<std::string>{"Filter"} &&
            builder_filter.value().leaf_type == object_type("4652c4ec-1d1d-4af4-b835-e33fcb43af8c"),
            "ReportBuilder key zero should pick its own Filter type"))
        return false;
    if (!expect(!platform.resolve_keys(report_builder, filter_keys) && !platform.resolve_names(report_builder, filter_names),
            "ReportBuilder accepted a path from the data composition owner"))
        return false;
    const std::array appearance_keys{MetadataMemberKey{std::int64_t{6}}};
    const std::array appearance_names{std::string{"ConditionalAppearance"}};
    const auto appearance = platform.resolve_keys(report_builder, appearance_keys);
    const auto named_appearance = platform.resolve_names(report_builder, appearance_names);
    if (!expect(appearance && named_appearance && appearance.value() == named_appearance.value() &&
            appearance.value().leaf_type == object_type("7dd764b6-b22f-4712-8edc-c0d634340e60"),
            "ReportBuilder.ConditionalAppearance must resolve to its own type")) return false;

    const UuidValue catalog_type{"11111111-1111-4111-8111-111111111111"};
    const UuidValue catalog_owner{"22222222-2222-4222-8222-222222222222"};
    const MetadataMemberKey catalog_member{UuidValue{"33333333-3333-4333-8333-333333333333"}};
    const auto configuration = MetadataContext::create(
        {{catalog_type, catalog_owner, "CatalogObject.Reports"}},
        {{catalog_owner, "Composer", catalog_member, composer, {}}});
    if (!expect(configuration.ok(), "Test configuration context could not be created")) return false;
    const auto root = object_type(catalog_type.canonical);
    const std::array mixed_keys{catalog_member, filter_keys[0], filter_keys[1]};
    const std::array mixed_names{std::string("Composer"), filter_names[0], filter_names[1]};
    const auto mixed = configuration.value().resolve_names(root, mixed_names);
    const auto mixed_readback = configuration.value().resolve_keys(root, mixed_keys);
    return expect(mixed && mixed_readback && mixed.value() == mixed_readback.value() &&
        mixed.value().leaf_type == composer_filter.value().leaf_type,
        "Mixed configuration UUID and platform numeric members lost their current owner");
}

bool test_xml_cross_document_and_shared_owner() {
    const std::string root_attrs = "<ChildObjects>" + attribute_xml("Child", "33333333-3333-4333-8333-333333333333",
        "<v8:Type>cfg:CatalogObject.Child</v8:Type>") + "</ChildObjects>";
    const std::string child_attrs = "<ChildObjects>" +
        attribute_xml("Value", "44444444-4444-4444-8444-444444444444", "<v8:Type>xs:boolean</v8:Type>") +
        attribute_xml("Other", "55555555-5555-4555-8555-555555555555", "<v8:Type>xs:string</v8:Type>") +
        attribute_xml("Builder", "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb", "<v8:Type>cfg:ReportBuilder</v8:Type>") +
        "</ChildObjects>";
    const std::array xml{
        metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999", "CatalogObject.Root",
            "11111111-1111-4111-8111-111111111111", root_attrs),
        metadata_document("Catalog", "Child", "88888888-8888-4888-8888-888888888888", "CatalogObject.Child",
            "22222222-2222-4222-8222-222222222222", child_attrs),
        metadata_document("Register", "Ledger", "77777777-7777-4777-8777-777777777777", "RegisterRecordSet.Ledger",
            "66666666-6666-4666-8666-666666666666",
            "<ChildObjects>" + attribute_xml("Measure", "55555555-5555-4555-8555-555555555555",
                "<v8:Type xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">xs:decimal</v8:Type>") + "</ChildObjects>",
            "RecordSet")};
    auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "metadata XML documents failed to load")) return false;
    const std::array names{std::string{"Child"}, std::string{"Value"}};
    auto path = context.value().resolve_names(object_type("11111111-1111-4111-8111-111111111111"), names);
    if (!expect(path.ok(), "XML cross-document member path did not resolve")) return false;
    const std::array mixed_names{std::string{"Child"}, std::string{"Builder"}, std::string{"Order"}};
    const auto mixed_path = context.value().resolve_names(object_type("11111111-1111-4111-8111-111111111111"), mixed_names);
    if (!expect(mixed_path && mixed_path.value().member_types[1] == object_type("0dda99d9-ae9f-43d2-b7ac-44f3fb0d4059") &&
            mixed_path.value().leaf_type == object_type("0bbd3a56-3629-40a6-bf30-f3ea76d721a5"),
            "XML metadata must resolve from configuration attributes into the registered platform member family"))
        return false;
    const auto* owner_type = context.value().lookup_type(UuidValue{"22222222-2222-4222-8222-222222222222"});
    if (!expect(owner_type && context.value().lookup_member(owner_type->owner_id, "Other") != nullptr,
        "shared generated owner did not expose all of its direct members")) return false;
    return expect(context.value().lookup_member(UuidValue{"77777777-7777-4777-8777-777777777777"}, "Measure") != nullptr,
        "RecordSet direct Attribute was not indexed by its metadata object UUID");
}

bool test_report_settings_composer_path() {
    constexpr std::string_view report_type = "11111111-1111-4111-8111-111111111111";
    constexpr std::string_view catalog_type = "22222222-2222-4222-8222-222222222222";
    const UuidValue composer_member{"b9754f01-29e9-11d6-a3c7-0050bae0a776"};
    const UuidValue declared_member{"33333333-3333-4333-8333-333333333333"};
    const std::array xml{
        metadata_document("Report", "Probe", "99999999-9999-4999-8999-999999999999",
            "ReportObject.Probe", report_type, ""),
        metadata_document("Catalog", "Probe", "88888888-8888-4888-8888-888888888888",
            "CatalogObject.Probe", catalog_type, "<ChildObjects>" +
                attribute_xml("Composer", declared_member.canonical,
                    "<v8:Type xmlns:settings=\"http://v8.1c.ru/8.1/data-composition-system/settings\">"
                    "settings:SettingsComposer</v8:Type>") + "</ChildObjects>"),
    };
    auto parsed = oof::source::parse_metadata_context(xml);
    if (!expect(parsed.ok(), "configuration containing a report and a DCS composer type must load")) return false;
    const auto& context = parsed.value();
    const std::array report_keys{MetadataMemberKey{composer_member}, MetadataMemberKey{std::int64_t{0}},
        MetadataMemberKey{std::int64_t{1}}};
    const std::array report_names{std::string{"SettingsComposer"}, std::string{"Settings"}, std::string{"Filter"}};
    const auto report = context.resolve_keys(object_type(std::string(report_type)), report_keys);
    if (!expect(report && report.value().members == std::vector<std::string>(report_names.begin(), report_names.end()) &&
        report.value().member_types.front() == object_type(std::string(oof::settings_composer_type_id)) &&
        report.value().leaf_type == object_type("f6841c6b-6c71-4c82-ae9e-d08b49db326c"),
        "ReportObjInfo member must resolve through the platform settings graph")) return false;
    const auto by_name = context.resolve_names(object_type(std::string(report_type)), report_names);
    if (!expect(by_name && by_name.value() == report.value(), "report names must map back to the same native keys"))
        return false;
    const auto catalog = object_type(std::string(catalog_type));
    const std::array declared_keys{MetadataMemberKey{declared_member}, report_keys[1], report_keys[2]};
    const auto declared = context.resolve_keys(catalog, declared_keys);
    return expect(declared && declared.value().member_types == report.value().member_types &&
        !context.resolve_keys(catalog, report_keys),
        "the DCS type QName must share the same domain without adding ReportObject members to CatalogObject");
}

bool test_tabular_section_path_and_field_owner() {
    const std::string section = R"XML(
      <ChildObjects><TabularSection uuid="33333333-3333-4333-8333-333333333333">
        <InternalInfo>
          <xr:GeneratedType name="DocumentTabularSection.Order.Items" category="TabularSection">
            <xr:TypeId>22222222-2222-4222-8222-222222222222</xr:TypeId>
          </xr:GeneratedType>
          <xr:GeneratedType name="DocumentTabularSectionRow.Order.Items" category="TabularSectionRow">
            <xr:TypeId>66666666-6666-4666-8666-666666666666</xr:TypeId>
          </xr:GeneratedType>
        </InternalInfo>
        <Properties><Name>Items</Name></Properties>
        <ChildObjects><Attribute uuid="44444444-4444-4444-8444-444444444444">
          <Properties><Name>Code</Name><Type><v8:Type>xs:string</v8:Type></Type></Properties>
        </Attribute></ChildObjects>
      </TabularSection></ChildObjects>)XML";
    const std::array xml{
        metadata_document("Document", "Order", "99999999-9999-4999-8999-999999999999",
            "DocumentObject.Order", "11111111-1111-4111-8111-111111111111", section),
        metadata_document("InformationRegister", "Ledger", "77777777-7777-4777-8777-777777777777",
            "InformationRegisterRecordSet.Ledger", "88888888-8888-4888-8888-888888888888",
            R"XML(<ChildObjects><Resource uuid="55555555-5555-4555-8555-555555555555">
              <Properties><Name>Measure</Name><Type><v8:Type>xs:decimal</v8:Type>
                <v8:NumberQualifiers><v8:Digits>15</v8:Digits><v8:FractionDigits>2</v8:FractionDigits>
                  <v8:AllowedSign>Nonnegative</v8:AllowedSign>
                </v8:NumberQualifiers></Type></Properties>
            </Resource></ChildObjects>)XML", "RecordSet")};
    const auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "metadata with a tabular section and register resource must load")) return false;
    const auto root_type = object_type("11111111-1111-4111-8111-111111111111");
    const std::array names{std::string{"Items"}, std::string{"Code"}};
    const std::array keys{MetadataMemberKey{UuidValue{"33333333-3333-4333-8333-333333333333"}},
        MetadataMemberKey{UuidValue{"44444444-4444-4444-8444-444444444444"}}};
    const auto by_name = context.value().resolve_names(root_type, names);
    const auto by_key = context.value().resolve_keys(root_type, keys);
    if (!expect(by_name && by_key && by_name.value() == by_key.value() && by_name.value().leaf_type &&
        by_name.value().leaf_type->entries.front().term == TypeDomainTerm::string,
        "tabular section field must resolve identically by name and GUID")) return false;
    const auto section_type = context.value().resolve_names(root_type, std::span{names}.first(1));
    if (!expect(section_type && section_type.value().leaf_type ==
        object_type("22222222-2222-4222-8222-222222222222"),
        "tabular section must resolve to its own generated collection type")) return false;
    const auto filter_source = oof::model::TableSourceExtensionKind::tabular_section;
    const std::array<MetadataMemberKey, 3> filter_keys{std::int64_t{-65000}, keys[1], std::int64_t{-3}};
    const auto& collection = *section_type.value().leaf_type;
    const auto filter = MetadataContext::resolve_table_row_filter(filter_source, filter_keys, &collection, &context.value());
    const std::array filter_members{oof::model::DataPathMember{"RowFilter"},
        oof::model::DataPathMember{"Code", std::get<UuidValue>(keys[1])}, oof::model::DataPathMember{"Use"}};
    const auto named_filter = MetadataContext::resolve_table_row_filter(filter_source, filter_members);
    auto invalid_members = filter_members;
    invalid_members[1].name = "Unknown";
    const auto mismatched_filter = MetadataContext::resolve_table_row_filter(filter_source, invalid_members,
        &collection, &context.value());
    if (!expect(filter && filter.value().members == std::vector<std::string>{"RowFilter", "Code", "Use"} &&
            filter.value().leaf_type && filter.value().leaf_type->entries.front().term == TypeDomainTerm::boolean &&
            named_filter && *named_filter && named_filter->value().keys == filter.value().keys &&
            mismatched_filter && !*mismatched_filter &&
            !MetadataContext::resolve_table_row_filter(std::nullopt, filter_keys, nullptr, nullptr),
            "row filter must use the tabular source field and the named filter property")) return false;
    const auto* row_type = context.value().lookup_type(UuidValue{"66666666-6666-4666-8666-666666666666"});
    if (!expect(row_type && row_type->category == "TabularSectionRow" &&
        context.value().lookup_member(row_type->owner_id, keys[1]) &&
        !context.value().lookup_member(UuidValue{"99999999-9999-4999-8999-999999999999"}, keys[1]),
        "tabular section row fields must stay scoped to the section")) return false;
    const std::array measure{std::string{"Measure"}};
    const auto resource = context.value().resolve_names(object_type("88888888-8888-4888-8888-888888888888"), measure);
    TypeDomainEntry expected;
    expected.term = TypeDomainTerm::numeric;
    expected.numeric = oof::model::NumericQualifiers{15, 2, true};
    return expect(resource && resource.value().leaf_type == TypeDomainPatternValue{{expected}},
        "information register resource must retain the platform Nonnegative qualifier");
}

bool test_role_specific_exported_metadata_fields() {
    const std::string flag_id = "33333333-3333-4333-8333-333333333333";
    const std::string address_id = "44444444-4444-4444-8444-444444444444";
    const std::string row_flag_id = "77777777-7777-4777-8777-777777777777";
    std::array xml{
        metadata_document("ChartOfAccounts", "Accounts", "99999999-9999-4999-8999-999999999999",
            "ChartOfAccountsObject.Accounts", "11111111-1111-4111-8111-111111111111",
            "<ChildObjects><AccountingFlag uuid=\"" + flag_id +
                "\"><Properties><Name>Currency</Name></Properties></AccountingFlag>"
                "<ExtDimensionAccountingFlag uuid=\"" + row_flag_id + "\"><Properties>"
                "<Name>Currency</Name></Properties></ExtDimensionAccountingFlag></ChildObjects>"),
        metadata_document("Task", "Jobs", "88888888-8888-4888-8888-888888888888",
            "TaskObject.Jobs", "22222222-2222-4222-8222-222222222222",
            "<ChildObjects><AddressingAttribute uuid=\"" + address_id +
                "\"><Properties><Name>Participant</Name><Type><v8:Type>xs:string</v8:Type></Type>"
                "</Properties></AddressingAttribute></ChildObjects>")};
    xml.front().insert(xml.front().find("</InternalInfo>"), R"XML(
      <xr:GeneratedType name="ChartOfAccountsExtDimensionTypes.Accounts" category="ExtDimensionTypes">
        <xr:TypeId>55555555-5555-4555-8555-555555555555</xr:TypeId>
      </xr:GeneratedType>
      <xr:GeneratedType name="ChartOfAccountsExtDimensionTypesRow.Accounts" category="ExtDimensionTypesRow">
        <xr:TypeId>66666666-6666-4666-8666-666666666666</xr:TypeId>
      </xr:GeneratedType>)XML");
    const auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "account flags and addressing attributes must index without owner-name collisions"))
        return false;
    const auto flag = context.value().resolve_keys(object_type("11111111-1111-4111-8111-111111111111"),
        std::array{MetadataMemberKey{UuidValue{flag_id}}});
    const auto address = context.value().resolve_names(object_type("22222222-2222-4222-8222-222222222222"),
        std::array{std::string{"Participant"}});
    for (const auto* row_type : {"55555555-5555-4555-8555-555555555555", "66666666-6666-4666-8666-666666666666"}) {
        const auto row = context.value().resolve_names(object_type(row_type), std::array{std::string{"Currency"}});
        if (!expect(row && row.value().keys == std::vector<MetadataMemberKey>{UuidValue{row_flag_id}} &&
            row.value().leaf_type && row.value().leaf_type->entries.front().term == TypeDomainTerm::boolean &&
            !context.value().resolve_keys(object_type(row_type), std::array{MetadataMemberKey{UuidValue{flag_id}}}),
            "collection and row must resolve their own Currency flag")) return false;
    }
    return expect(flag && flag.value().members == std::vector<std::string>{"Currency"} &&
        flag.value().leaf_type && flag.value().leaf_type->entries.front().term == TypeDomainTerm::boolean &&
        address && address.value().keys == std::vector<MetadataMemberKey>{UuidValue{address_id}} &&
        address.value().leaf_type && address.value().leaf_type->entries.front().term == TypeDomainTerm::string,
        "account flag and task addressing attribute must resolve with the declared types");
}

bool test_characteristic_object_ref() {
    const auto type = object_type("11111111-1111-4111-8111-111111111111");
    const auto context = MetadataContext::create(
        {{*type.entries.front().type_uuid, UuidValue{"22222222-2222-4222-8222-222222222222"},
            "ChartOfCharacteristicTypesObject.Probe", "Object"}}, {});
    if (!expect(context.ok(), "characteristic object type must be registered")) return false;

    const std::array names{std::string{"Ref"}};
    const std::array keys{MetadataMemberKey{std::int64_t{-2}}};
    const auto by_name = context.value().resolve_names(type, names);
    const auto by_key = context.value().resolve_keys(type, keys);
    if (!expect(by_name && by_key && by_name.value() == by_key.value() &&
        by_key.value().members == std::vector<std::string>{"Ref"} &&
        by_name.value().keys == std::vector<MetadataMemberKey>{std::int64_t{-2}},
        "characteristic object Ref must round-trip by name and native key")) return false;

    const auto members = oof::model::metamodel::standard_binding_members(
        oof::model::FormExtensionKind::characteristic_item);
    return expect(std::ranges::any_of(members, [](const auto& member) {
        return member.name == "Ref" && member.storage_identity == -2;
    }), "the characteristic form must resolve Ref without a metadata index");
}

bool test_constants_share_configuration_owner() {
    const auto constant = [](std::string_view uuid, std::string_view name, std::string_view type) {
        return "<MetaDataObject xmlns=\"http://v8.1c.ru/8.3/MDClasses\" "
            "xmlns:v8=\"http://v8.1c.ru/8.1/data/core\" xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
            "<Constant uuid=\"" + std::string(uuid) + "\"><Properties><Name>" + std::string(name) +
            "</Name><Type><v8:Type>" + std::string(type) +
            "</v8:Type></Type></Properties></Constant></MetaDataObject>";
    };
    const UuidValue enabled_id{"11111111-1111-4111-8111-111111111111"};
    const UuidValue title_id{"22222222-2222-4222-8222-222222222222"};
    const std::array xml{constant(enabled_id.canonical, "Enabled", "xs:boolean"),
        constant(title_id.canonical, "Title", "xs:string"),
        metadata_document("DataProcessor", "Settings", "33333333-3333-4333-8333-333333333333",
            "DataProcessorObject.Settings", "44444444-4444-4444-8444-444444444444",
            "<ChildObjects>" + attribute_xml("Values", "55555555-5555-4555-8555-555555555555",
                "<v8:Type>cfg:ConstantsSet</v8:Type>") + "</ChildObjects>")};
    const auto loaded = oof::source::parse_metadata_context(xml);
    if (!expect(loaded.ok(), "Constant metadata documents must load without generated type declarations")) return false;
    const auto root = object_type("dcfc3784-a14f-4786-ac7b-c82db5ba275f");
    const std::array first_key{MetadataMemberKey{enabled_id}};
    const std::array second_name{std::string{"Title"}};
    const auto first = loaded.value().resolve_keys(root, first_key);
    const auto second = loaded.value().resolve_names(root, second_name);
    const std::array nested_names{std::string{"Values"}, std::string{"Enabled"}};
    const auto nested = loaded.value().resolve_names(object_type("44444444-4444-4444-8444-444444444444"), nested_names);
    return expect(first && first.value().members == std::vector<std::string>{"Enabled"} &&
        first.value().leaf_type && first.value().leaf_type->entries.front().term == TypeDomainTerm::boolean &&
        second && second.value().keys == std::vector<MetadataMemberKey>{title_id} &&
        second.value().leaf_type && second.value().leaf_type->entries.front().term == TypeDomainTerm::string &&
        nested && nested.value().member_types.front() == root && nested.value().leaf_type == first.value().leaf_type &&
        !loaded.value().resolve_keys(object_type(title_id.canonical), first_key),
        "Constant names, UUIDs and types must resolve under the shared platform owner only");
}

bool test_common_attribute_content() {
    const auto common = [](std::string_view uuid, std::string_view name, std::string_view type,
                           std::string_view auto_use, std::string_view content,
                           std::string_view separation = "DontUse", std::string_view separated_use = "Independently") {
        return "<MetaDataObject xmlns=\"" + std::string(md) + "\" xmlns:xr=\"" + std::string(xr) +
            "\" xmlns:v8=\"" + std::string(core) + "\" xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
            "<CommonAttribute uuid=\"" + std::string(uuid) + "\"><Properties><Name>" + std::string(name) +
            "</Name><Type><v8:Type>" + std::string(type) + "</v8:Type></Type><Content>" +
            std::string(content) + "</Content><AutoUse>" + std::string(auto_use) +
            "</AutoUse><DataSeparation>" + std::string(separation) + "</DataSeparation><SeparatedDataUse>" +
            std::string(separated_use) + "</SeparatedDataUse></Properties></CommonAttribute></MetaDataObject>";
    };
    const auto use = [](std::string_view owner, std::string_view mode) {
        return "<xr:Item><xr:Metadata>" + std::string(owner) + "</xr:Metadata><xr:Use>" +
            std::string(mode) + "</xr:Use></xr:Item>";
    };
    const UuidValue enabled{"44444444-4444-4444-8444-444444444441"};
    const UuidValue automatic{"44444444-4444-4444-8444-444444444442"};
    const UuidValue isolated{"44444444-4444-4444-8444-444444444443"};
    const UuidValue combined{"44444444-4444-4444-8444-444444444444"};
    const std::string_view catalog_owner = "11111111-1111-4111-8111-111111111111";
    const std::string catalog_type = "22222222-2222-4222-8222-222222222221";
    const std::string ref_type = "22222222-2222-4222-8222-222222222222";
    const std::string manager_type = "22222222-2222-4222-8222-222222222223";
    const std::string unrelated_type = "22222222-2222-4222-8222-222222222224";
    const std::string document_type = "22222222-2222-4222-8222-222222222225";
    const std::string second_catalog_type = "22222222-2222-4222-8222-222222222226";
    const std::string_view document_owner = "11111111-1111-4111-8111-111111111114";
    const std::array xml{
        common(enabled.canonical, "Enabled", "xs:boolean", "DontUse",
            use("Catalog.Items", "Use") + use("Document.Second", "Auto") + use("DataProcessor.Probe", "Use")),
        metadata_document("Catalog", "Items", catalog_owner, "CatalogObject.Items", catalog_type, ""),
        metadata_document("Catalog", "Items", catalog_owner, "CatalogRef.Items", ref_type, "", "Ref"),
        metadata_document("Catalog", "Items", catalog_owner, "CatalogManager.Items", manager_type, "", "Manager"),
        metadata_document("DataProcessor", "Probe", "11111111-1111-4111-8111-111111111113",
            "DataProcessorObject.Probe", unrelated_type, ""),
        metadata_document("Document", "Second", document_owner, "DocumentObject.Second", document_type, ""),
        metadata_document("Catalog", "Other", "11111111-1111-4111-8111-111111111115",
            "CatalogObject.Other", second_catalog_type, ""),
        common(automatic.canonical, "Shared", "xs:string", "Use",
            use("Catalog.Items", "Auto") + use("Document.Second", "DontUse") + use("Catalog.Missing", "Use")),
        common(isolated.canonical, "Isolated", "xs:string", "Use", "", "Separate"),
        common(combined.canonical, "Combined", "xs:string", "Use", "", "Separate", "IndependentlyAndSimultaneously"),
    };
    const auto parsed = oof::source::parse_metadata_context(xml);
    if (!expect(parsed.ok(), "common attribute metadata must load in any document order")) return false;
    const auto& context = parsed.value();
    const auto by_key = [&](const std::string& type, const UuidValue& key) {
        const std::array keys{MetadataMemberKey{key}};
        return context.resolve_keys(object_type(type), keys);
    };
    const std::array names{std::string{"Enabled"}};
    const auto by_name = context.resolve_names(object_type(catalog_type), names);
    if (!expect(by_name && by_name.value().keys == std::vector<MetadataMemberKey>{enabled} &&
           by_name.value().leaf_type && by_name.value().leaf_type->entries.front().term == TypeDomainTerm::boolean &&
           by_key(catalog_type, enabled) && by_key(ref_type, enabled) && !by_key(manager_type, enabled) &&
           !by_key(unrelated_type, enabled) && !by_key(document_type, enabled),
           "explicit use must add the typed UUID only to eligible data owners")) return false;
    if (!expect(by_key(catalog_type, automatic) && by_key(second_catalog_type, automatic) &&
            !by_key(document_type, automatic) && !by_key(unrelated_type, automatic) &&
            !by_key(catalog_type, isolated) && by_key(catalog_type, combined),
            "AutoUse, explicit exclusion, and separator visibility must follow platform rules")) return false;

    const auto rejects = [&](std::string extra) {
        std::vector<std::string> input(xml.begin(), xml.end());
        input.push_back(std::move(extra));
        return !oof::source::parse_metadata_context(input);
    };
    if (!expect(rejects(xml.front()), "duplicate common attribute declaration must be rejected")) return false;
    if (!expect(rejects(common("55555555-5555-4555-8555-555555555555", "Invalid", "xs:boolean", "Use",
            use("Catalog.Items", "Use") + use("Catalog.Items", "DontUse"))),
            "conflicting owner directives must be rejected")) return false;
    return expect(rejects(metadata_document("Catalog", "Items", catalog_owner, "CatalogObject.Items", catalog_type,
            "<ChildObjects>" + attribute_xml("Enabled", "66666666-6666-4666-8666-666666666666",
                "<v8:Type>xs:boolean</v8:Type>") + "</ChildObjects>")),
        "ordinary and common attributes must not collide in an enabled owner");
}

bool test_characteristic_type_set_alias() {
    const std::string chart = "<MetaDataObject xmlns=\"" + std::string(md) + "\" xmlns:xr=\"" + std::string(xr) +
        "\" xmlns:v8=\"" + std::string(core) + "\"><ChartOfCharacteristicTypes uuid=\""
        "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa1\"><InternalInfo><xr:GeneratedType name=\"ChartOfCharacteristicTypesRef.Kinds\" category=\"Ref\">"
        "<xr:TypeId>22222222-2222-4222-8222-222222222222</xr:TypeId></xr:GeneratedType>"
        "<xr:GeneratedType name=\"Characteristic.TypeLinkKinds\" category=\"Characteristic\">"
        "<xr:TypeId>44444444-4444-4444-8444-444444444444</xr:TypeId></xr:GeneratedType></InternalInfo>"
        "<Properties><Name>TypeLinkKinds</Name><Type><v8:Type xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">xs:string</v8:Type>"
        "<v8:StringQualifiers><v8:Length>10</v8:Length><v8:AllowedLength>Variable</v8:AllowedLength></v8:StringQualifiers></Type></Properties>"
        "<ChildObjects/></ChartOfCharacteristicTypes></MetaDataObject>";
    const auto root = metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999",
        "CatalogObject.Root", "11111111-1111-4111-8111-111111111111",
        "<ChildObjects>" + attribute_xml("Kind", "33333333-3333-4333-8333-333333333333",
            "<v8:TypeSet>cfg:Characteristic.TypeLinkKinds</v8:TypeSet>") + "</ChildObjects>");
    const std::array xml{chart, root};
    auto context = oof::source::parse_metadata_context(xml);
    if (!expect(context.ok(), "Characteristic.TypeLinkKinds metadata alias did not load")) return false;
    const std::array name{std::string{"Kind"}};
    auto path = context.value().resolve_names(object_type("11111111-1111-4111-8111-111111111111"), name);
    const auto* alias = context.value().lookup_type(UuidValue{"44444444-4444-4444-8444-444444444444"});
    return expect(path.ok() && path.value().leaf_type && path.value().leaf_type->entries.size() == 1 &&
        path.value().leaf_type->entries.front().term == TypeDomainTerm::string &&
        path.value().leaf_type->entries.front().string == oof::model::LengthQualifiers{10, true} &&
        alias && alias->type_set == path.value().leaf_type,
        "Characteristic.TypeLinkKinds did not resolve through ChartOfCharacteristicTypes.Properties/Type");
}

bool test_generated_type_categories_use_nominal_identity() {
    constexpr std::array categories{"Object", "Ref", "List", "RecordSet"};
    for (const std::string category : categories) {
        const std::string generated_name = "Catalog" + category + ".Target";
        const std::string target_id = "22222222-2222-4222-8222-222222222222";
        const std::array xml{
            metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999",
                "CatalogObject.Root", "11111111-1111-4111-8111-111111111111",
                "<ChildObjects>" + attribute_xml("Target", "33333333-3333-4333-8333-333333333333",
                    "<v8:Type>cfg:" + generated_name + "</v8:Type>") + "</ChildObjects>"),
            metadata_document("Catalog", "Target", "88888888-8888-4888-8888-888888888888",
                generated_name, target_id, "", category)};
        const auto context = oof::source::parse_metadata_context(xml);
        if (!expect(context.ok(), "generated nominal type metadata must parse")) return false;
        const auto path = context.value().resolve_names(object_type("11111111-1111-4111-8111-111111111111"),
            std::array{std::string{"Target"}});
        const auto stored = oof::storage::value_codec::decode_type_domain(
            "{\"Pattern\",{\"#\"," + target_id + "}}");
        if (!expect(path.ok() && path.value().leaf_type == stored,
            "metadata interface category must not change the nominal type token")) return false;
    }
    return true;
}

bool test_rejections() {
    const std::string root_attrs = "<ChildObjects>" + attribute_xml("A", "33333333-3333-4333-8333-333333333333",
        "<v8:Type>xs:boolean</v8:Type>") + attribute_xml("A", "44444444-4444-4444-8444-444444444444",
        "<v8:Type>xs:string</v8:Type>") + "</ChildObjects>";
    const std::array duplicate_xml{metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999",
        "CatalogObject.Root", "11111111-1111-4111-8111-111111111111", root_attrs)};
    if (!expect(!oof::source::parse_metadata_context(duplicate_xml), "duplicate metadata member names were accepted")) return false;

    const std::string type_a = "<MetaDataObject xmlns=\"" + std::string(md) + "\" xmlns:xr=\"" + std::string(xr) +
        "\" xmlns:v8=\"" + std::string(core) + "\" xmlns:cfg=\"http://v8.1c.ru/8.1/data/enterprise/current-config\">"
        "<DefinedType uuid=\"aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaa1\"><Properties><Name>A</Name><Type><v8:TypeSet>cfg:DefinedType.B</v8:TypeSet></Type></Properties></DefinedType></MetaDataObject>";
    const std::string type_b = "<MetaDataObject xmlns=\"" + std::string(md) + "\" xmlns:xr=\"" + std::string(xr) +
        "\" xmlns:v8=\"" + std::string(core) + "\" xmlns:cfg=\"http://v8.1c.ru/8.1/data/enterprise/current-config\">"
        "<DefinedType uuid=\"bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbb2\"><Properties><Name>B</Name><Type><v8:TypeSet>cfg:DefinedType.A</v8:TypeSet></Type></Properties></DefinedType></MetaDataObject>";
    const std::string trigger = metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999",
        "CatalogObject.Root", "11111111-1111-4111-8111-111111111111",
        "<ChildObjects>" + attribute_xml("Cycle", "33333333-3333-4333-8333-333333333333", "<v8:TypeSet>cfg:DefinedType.A</v8:TypeSet>") + "</ChildObjects>");
    const std::array cycle_xml{type_a, type_b, trigger};
    if (!expect(!oof::source::parse_metadata_context(cycle_xml), "type-set cycle was accepted")) return false;

    const std::string dtd = "<!DOCTYPE MetaDataObject [<!ENTITY x 'bad'>]>" + metadata_document("Catalog", "Root",
        "99999999-9999-4999-8999-999999999999", "CatalogObject.Root", "11111111-1111-4111-8111-111111111111", "");
    const std::array dtd_xml{dtd};
    if (!expect(!oof::source::parse_metadata_context(dtd_xml), "DTD-bearing metadata XML was accepted")) return false;

    std::vector<std::string> too_many_documents(oof::source::metadata_xml_max_documents + 1);
    if (!expect(!oof::source::parse_metadata_context(too_many_documents), "document-count limit was not enforced")) return false;

    const auto type_set_doc = [](std::string_view name, std::size_t index, std::string body) {
        std::string serial = std::to_string(index);
        serial.insert(serial.begin(), 12 - serial.size(), '0');
        const std::string id = "a0000000-0000-4000-8000-" + serial;
        return "<MetaDataObject xmlns=\"" + std::string(md) + "\" xmlns:v8=\"" + std::string(core) +
            "\" xmlns:xs=\"http://www.w3.org/2001/XMLSchema\" xmlns:cfg=\"http://v8.1c.ru/8.1/data/enterprise/current-config\">"
            "<DefinedType uuid=\"" + id + "\"><Properties><Name>" + std::string(name) + "</Name><Type>" +
            std::move(body) + "</Type></Properties></DefinedType></MetaDataObject>";
    };
    std::vector<std::string> branching;
    branching.push_back(type_set_doc("S0", 1, "<v8:Type xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">xs:boolean</v8:Type>"));
    for (std::size_t index = 1; index <= 13; ++index) {
        const std::string previous = "S" + std::to_string(index - 1);
        const std::string ref = "<v8:TypeSet>cfg:DefinedType." + previous + "</v8:TypeSet>";
        branching.push_back(type_set_doc("S" + std::to_string(index), index + 1, ref + ref));
    }
    branching.push_back(metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999",
        "CatalogObject.Root", "11111111-1111-4111-8111-111111111111",
        "<ChildObjects>" + attribute_xml("Branch", "33333333-3333-4333-8333-333333333333",
            "<v8:TypeSet>cfg:DefinedType.S13</v8:TypeSet>") + "</ChildObjects>"));
    if (!expect(!oof::source::parse_metadata_context(branching), "acyclic type-set expansion budget was not enforced")) return false;

    const auto shared_owner = [](std::size_t member_count) {
        std::string children = "<ChildObjects>";
        for (std::size_t i = 0; i < member_count; ++i) {
            const auto serial = std::to_string(i + 1000);
            const auto id = "b0000000-0000-4000-8000-" + std::string(12 - serial.size(), '0') + serial;
            children += attribute_xml("Member" + serial, id, "<v8:TypeSet>cfg:DefinedType.S9</v8:TypeSet>");
        }
        children += "</ChildObjects>";
        return metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999",
            "CatalogObject.Root", "11111111-1111-4111-8111-111111111111", children);
    };
    branching.back() = shared_owner(130);
    const auto shared = oof::source::parse_metadata_context(branching);
    if (!expect(shared.ok() && shared.value().members().size() == 130 && shared.value().members().back().type &&
        shared.value().members().back().type->entries.size() == 512,
        "cached type sets must count only the entries actually materialized by each member")) return false;
    branching.back() = shared_owner(200);
    if (!expect(!oof::source::parse_metadata_context(branching),
        "shared references must still fail when their actual expansion exceeds the aggregate budget")) return false;

    std::vector<std::string> deep_chain;
    for (std::size_t index = 0; index <= 34; ++index) {
        const std::string body = index == 0
            ? "<v8:Type xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">xs:boolean</v8:Type>"
            : "<v8:TypeSet>cfg:DefinedType.D" + std::to_string(index - 1) + "</v8:TypeSet>";
        deep_chain.push_back(type_set_doc("D" + std::to_string(index), index + 50, body));
    }
    deep_chain.push_back(metadata_document("Catalog", "Root", "99999999-9999-4999-8999-999999999999",
        "CatalogObject.Root", "11111111-1111-4111-8111-111111111111",
        "<ChildObjects>" + attribute_xml("Deep", "33333333-3333-4333-8333-333333333333",
            "<v8:TypeSet>cfg:DefinedType.D34</v8:TypeSet>") + "</ChildObjects>"));
    return expect(!oof::source::parse_metadata_context(deep_chain), "type-set depth limit was not enforced");
}

bool test_factory_validation_and_unresolved_type() {
    const UuidValue type_id{"11111111-1111-4111-8111-111111111111"};
    const UuidValue owner_id{"99999999-9999-4999-8999-999999999999"};
    auto duplicate = MetadataContext::create(
        {{type_id, owner_id, "A"}, {type_id, owner_id, "B"}}, {});
    if (!expect(!duplicate, "duplicate type UUID was accepted")) return false;
    auto bad_owner = MetadataContext::create({{type_id, owner_id, "A"}},
        {{UuidValue{"22222222-2222-4222-8222-222222222222"}, "B",
            MetadataMemberKey{UuidValue{"33333333-3333-4333-8333-333333333333"}}, std::nullopt, std::nullopt}});
    if (!expect(!bad_owner, "unknown member owner was accepted")) return false;
    auto unresolved = MetadataContext::create({{type_id, owner_id, "A"}},
        {{owner_id, "Unknown", MetadataMemberKey{UuidValue{"33333333-3333-4333-8333-333333333333"}},
            std::nullopt, oof::model::QualifiedName{"cfg:DefinedType.Missing"}}});
    if (!expect(unresolved.ok(), "explicit unresolved named type was rejected")) return false;
    const std::array names{std::string{"Unknown"}, std::string{"Next"}};
    return expect(!unresolved.value().resolve_names(object_type(type_id.canonical), names),
        "path continued through unresolved named type");
}

std::string configuration_schema(std::string_view declarations) {
    return "<s:schema xmlns:s=\"http://www.w3.org/2001/XMLSchema\" "
        "xmlns:i=\"urn:oof:configuration-types:1\" "
        "targetNamespace=\"http://v8.1c.ru/8.1/data/enterprise/current-config\">" +
        std::string(declarations) + "</s:schema>";
}

std::string configuration_type(std::string_view name, std::string_view uuid) {
    return "<s:complexType name=\"" + std::string(name) + "\"><s:annotation><s:appinfo>"
        "<i:TypeIdentity uuid=\"" + std::string(uuid) +
        "\"/></s:appinfo></s:annotation></s:complexType>";
}

bool test_configuration_type_schema() {
    const UuidValue first{"11111111-1111-4111-8111-111111111111"};
    const UuidValue second{"22222222-2222-4222-8222-222222222222"};
    const auto xml = configuration_schema(configuration_type("CatalogRef.Test", first.canonical) +
        configuration_type("DocumentObject.Test", second.canonical) +
        "<s:import namespace=\"urn:unavailable\" schemaLocation=\"https://invalid.example/never-read.xsd\"/>"
        "<s:simpleType name=\"DefinedType.Name\"><s:restriction base=\"s:string\"/></s:simpleType>");
    auto parsed = oof::source::parse_configuration_type_schema(xml);
    if (!expect(parsed.ok(), "configuration type XSD with namespace aliases failed")) return false;
    auto copy = parsed.value();
    auto moved = std::move(copy);
    if (!expect(moved.declaration_count() == 3 && moved.identity_count() == 2 &&
        moved.declares("CatalogRef.Test") && moved.declares("DefinedType.Name") &&
        !moved.declares("Missing") && moved.name_for(first) == "CatalogRef.Test" &&
        moved.name_for(second) == "DocumentObject.Test" &&
        !moved.name_for(UuidValue{"11111111-1111-4111-8111-111111111112"}),
        "configuration type declaration lookup or copy/move lost ownership")) return false;
    const auto plain = oof::source::parse_configuration_type_schema(configuration_schema(
        "<s:complexType name=\"CatalogRef.Test\"/>"));
    if (!expect(plain && plain.value().declaration_count() == 1 && plain.value().identity_count() == 0 &&
        !plain.value().name_for(first), "declarations-only XSD inferred a UUID")) return false;
    const auto uppercase = oof::source::parse_configuration_type_schema(configuration_schema(
        configuration_type("CatalogRef.Upper", "11111111-1111-4111-8111-1111111111AA")));
    return expect(uppercase && uppercase.value().name_for(UuidValue{"11111111-1111-4111-8111-1111111111aa"}) ==
        "CatalogRef.Upper", "configuration type UUID was not canonicalized");
}

bool test_configuration_type_schema_rejections() {
    const std::string first = configuration_type("CatalogRef.Test", "11111111-1111-4111-8111-111111111111");
    const std::vector<std::string> invalid{
        configuration_schema(first + first),
        configuration_schema(first + configuration_type("CatalogRef.Other", "11111111-1111-4111-8111-111111111111")),
        configuration_schema(configuration_type("CatalogRef.Zero", "00000000-0000-0000-0000-000000000000")),
        configuration_schema(configuration_type("CatalogRef.Bad", "not-a-uuid")),
        "<!DOCTYPE schema [<!ENTITY x 'value'>]>" + configuration_schema(first),
        "<!DOCTYPE schema SYSTEM 'https://invalid.example/never-read.dtd'>" + configuration_schema(first),
        "<s:schema xmlns:s=\"http://www.w3.org/2001/XMLSchema\" targetNamespace=\"urn:foreign\"/>",
        "<s:schema xmlns:s=\"urn:foreign\" targetNamespace=\"http://v8.1c.ru/8.1/data/enterprise/current-config\"/>",
        configuration_schema("<s:complexType/>"),
        configuration_schema("<s:complexType name=\"C\">&undefined;</s:complexType>"),
        configuration_schema("<s:complexType name=\"bad name\"/>"),
        configuration_schema("<s:simpleType name=\"MissingBody\"/>"),
        configuration_schema("<s:simpleType name=\"TwoBodies\"><s:list itemType=\"s:string\"/><s:union/></s:simpleType>"),
        configuration_schema("<s:complexType name=\"C\"><s:sequence/><s:choice/></s:complexType>"),
        configuration_schema("<s:complexType xmlns:s=\"urn:foreign\" name=\"WrongNamespace\"/>"),
        configuration_schema("<i:TypeIdentity uuid=\"11111111-1111-4111-8111-111111111111\"/>"),
        configuration_schema("<s:complexType name=\"C\"><s:annotation><s:appinfo>"
            "<TypeIdentity xmlns=\"urn:foreign\" uuid=\"11111111-1111-4111-8111-111111111111\"/>"
            "</s:appinfo></s:annotation></s:complexType>"),
        configuration_schema("<s:complexType name=\"C\"><s:annotation><s:appinfo>"
            "<i:TypeIdentity uuid=\"11111111-1111-4111-8111-111111111111\" extra=\"bad\"/>"
            "</s:appinfo></s:annotation></s:complexType>"),
        configuration_schema("<s:complexType name=\"C\"><s:annotation><s:appinfo>"
            "<i:TypeIdentity i:uuid=\"11111111-1111-4111-8111-111111111111\"/>"
            "</s:appinfo></s:annotation></s:complexType>"),
        configuration_schema("<s:complexType name=\"C\"><s:annotation><s:appinfo>"
            "<i:TypeIdentity uuid=\"11111111-1111-4111-8111-111111111111\"/>"
            "<i:TypeIdentity uuid=\"22222222-2222-4222-8222-222222222222\"/>"
            "</s:appinfo></s:annotation></s:complexType>")};
    for (std::size_t index = 0; index < invalid.size(); ++index)
        if (!expect(!oof::source::parse_configuration_type_schema(invalid[index]),
            "configuration type XSD rejection case " + std::to_string(index) + " was accepted")) return false;
    if (!expect(!oof::source::parse_configuration_type_schema(std::string(
        oof::source::metadata_xml_max_document_bytes + 1, ' ')), "configuration XSD byte limit was not enforced")) return false;
    std::string declarations;
    for (std::size_t index = 0; index <= oof::source::ConfigurationTypeSchema::max_declarations; ++index)
        declarations += "<s:complexType name=\"C" + std::to_string(index) + "\"/>";
    if (!expect(!oof::source::parse_configuration_type_schema(configuration_schema(declarations)),
        "configuration XSD declaration limit was not enforced")) return false;
    std::string deep;
    for (std::size_t index = 0; index < 130; ++index) deep += "<s:annotation>";
    for (std::size_t index = 0; index < 130; ++index) deep += "</s:annotation>";
    if (!expect(!oof::source::parse_configuration_type_schema(configuration_schema(deep)),
        "configuration XSD depth limit was not enforced")) return false;
    // Compact comments keep this below the byte cap while exercising the shared node cap.
    std::string many_nodes;
    many_nodes.reserve(8000010);
    for (std::size_t index = 0; index < 1000001; ++index) many_nodes += "<!--x-->";
    return expect(!oof::source::parse_configuration_type_schema(configuration_schema(many_nodes)),
        "configuration XSD node limit was not enforced");
}

}  // namespace

int main() {
    return test_configuration_type_schema() && test_configuration_type_schema_rejections() &&
        test_context_lookup_and_path() && test_list_filter_paths() && test_filter_criterion_select_value() &&
        test_journal_filter_criteria() &&
        test_document_register_records() && test_document_object_reference_binding() && test_register_list_filter_fields() &&
        test_platform_binding_owners() && test_standard_period_binding_members() &&
        test_xml_cross_document_and_shared_owner() && test_report_settings_composer_path() &&
        test_tabular_section_path_and_field_owner() && test_role_specific_exported_metadata_fields() &&
        test_characteristic_object_ref() && test_constants_share_configuration_owner() &&
        test_generated_type_categories_use_nominal_identity() &&
        test_common_attribute_content() && test_characteristic_type_set_alias() &&
        test_rejections() && test_factory_validation_and_unresolved_type() ? 0 : 1;
}

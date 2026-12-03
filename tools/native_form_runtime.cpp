// Граница исключений нативного задания. Содержимое формы в ошибки не выводится.
#include <cstdio>
#include <stdexcept>
#include <typeinfo>
#include <cxxabi.h>

extern "C" void native_failure() {
    throw std::runtime_error("Нативная сборка отклонила входные данные");
}

extern "C" int native_try(void (*action)(void*), void* context) {
    try {
        action(context);
        return 0;
    } catch (...) {
        const auto* type = __cxxabiv1::__cxa_current_exception_type();
        std::fprintf(stderr, "OOF_NATIVE_CASE exception_type=%s\n", type ? type->name() : "unknown");
        return 1;
    }
}

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

extern "C" void native_trace_function(const char* operation, const void* address) {
    static const bool enabled = [] {
        const char* setting = std::getenv("OOF_NATIVE_TRACE");
        return setting && std::strcmp(setting, "1") == 0;
    }();
    Dl_info info{};
    if (!enabled || !address || !dladdr(address, &info) || !info.dli_fbase || !info.dli_fname) return;
    const auto* slash = std::strrchr(info.dli_fname, '/');
    const auto offset = reinterpret_cast<std::uintptr_t>(address) -
        reinterpret_cast<std::uintptr_t>(info.dli_fbase);
    std::fprintf(stderr, "OOF_NATIVE_TRACE %s %s 0x%zx\n",
        operation, slash ? slash + 1 : info.dli_fname, static_cast<std::size_t>(offset));
}

#ifdef OOF_TRACE_NATIVE_STREAMS
// Трассировка вызывающей стороны для штатных методов потоков Linux 8.5.1.1343.
#define OOF_TRACE_STREAM(function, symbol, operation)                               \
    extern "C" void function(void*, void*) __asm__(symbol);                         \
    extern "C" void function(void* value, void* stream) {                            \
        static const auto original = reinterpret_cast<void(*)(void*, void*)>(      \
            dlsym(RTLD_NEXT, symbol));                                               \
        if (!original) native_failure();                                           \
        native_trace_function(operation, __builtin_return_address(0));             \
        original(value, stream);                                                    \
    }

OOF_TRACE_STREAM(trace_type_save, "_ZNK4core17TypeDomainPattern9serializeERNS_13ListOutStreamE", "TypeDomainPattern.Save.caller")
OOF_TRACE_STREAM(trace_type_load, "_ZN4core17TypeDomainPattern11deserializeERNS_12ListInStreamE", "TypeDomainPattern.Load.caller")
OOF_TRACE_STREAM(trace_identity_save, "_ZNK4core11CompositeID9serializeERNS_13ListOutStreamE", "CompositeID.Save.caller")
OOF_TRACE_STREAM(trace_identity_load, "_ZN4core11CompositeID11deserializeERNS_12ListInStreamE", "CompositeID.Load.caller")
OOF_TRACE_STREAM(trace_text_save, "_ZNK4core12LocalWString9serializeERNS_13ListOutStreamE", "LocalWString.Save.caller")
OOF_TRACE_STREAM(trace_text_load, "_ZN4core12LocalWString11deserializeERNS_12ListInStreamE", "LocalWString.Load.caller")
OOF_TRACE_STREAM(trace_picture_load, "_ZN4core12from_storageEPNS_21IInPersistenceStorageERNS_9V8PictureE", "Picture.Load.caller")
OOF_TRACE_STREAM(trace_picture_save, "_ZN4core10to_storageEPNS_22IOutPersistenceStorageERKNS_9V8PictureE", "Picture.Save.caller")
OOF_TRACE_STREAM(trace_color_load, "_ZN4core5Color11deserializeERNS_12ListInStreamE", "Color.Load.caller")
OOF_TRACE_STREAM(trace_color_save, "_ZNK4core5Color9serializeERNS_13ListOutStreamE", "Color.Save.caller")
OOF_TRACE_STREAM(trace_font_load, "_ZN4core4Font11deserializeERNS_12ListInStreamE", "Font.Load.caller")
OOF_TRACE_STREAM(trace_font_save, "_ZNK4core4Font9serializeERNS_13ListOutStreamE", "Font.Save.caller")
OOF_TRACE_STREAM(trace_border_load, "_ZN4core8V8Border11deserializeERNS_12ListInStreamE", "Border.Load.caller")
OOF_TRACE_STREAM(trace_border_save, "_ZNK4core8V8Border9serializeERNS_13ListOutStreamE", "Border.Save.caller")

#undef OOF_TRACE_STREAM
#endif

namespace {
struct NativeGuid {
    std::uint32_t a;
    std::uint16_t b, c;
    std::uint8_t d[8];
};
struct NativeAttributeId {
    std::uint64_t number = 0;
    NativeGuid scope{};
    std::uint8_t numeric = 1;
    std::uint8_t padding[7]{};
};
static_assert(sizeof(NativeAttributeId) == 32);

template<class T> T native_symbol(const char* name) {
    auto pointer = dlsym(RTLD_DEFAULT, name);
    if (!pointer) native_failure();
    return reinterpret_cast<T>(pointer);
}
std::uint32_t attribute_u32(std::FILE* input) {
    std::uint32_t value;
    if (std::fread(&value, sizeof value, 1, input) != 1) native_failure();
    return value;
}
std::u16string attribute_text(std::FILE* input) {
    const auto bytes = attribute_u32(input);
    if (bytes > 100000 || bytes % 2) native_failure();
    std::u16string text(bytes / 2, u'\0');
    if (bytes && std::fread(&text[0], 1, bytes, input) != bytes) native_failure();
    if (text.find(u'\0') != std::u16string::npos) native_failure();
    return text;
}

// Объекты значений конструирует и уничтожает сама платформа.
struct NativeAttributeString {
    alignas(8) std::array<unsigned char, 24> storage{};
    NativeAttributeString() {
        native_symbol<void(*)(void*)>("_ZN3ale11BasicStringIDsLm0ELm0ESaEC1Ev")(this);
    }
    ~NativeAttributeString() {
        native_symbol<void(*)(void*)>("_ZN3ale11BasicStringIDsLm0ELm0ESaED1Ev")(this);
    }
    NativeAttributeString(const NativeAttributeString&) = delete;
    NativeAttributeString& operator=(const NativeAttributeString&) = delete;
    void assign(const std::u16string& text) {
        native_symbol<void(*)(void*,const char16_t*)>("_ZN3ale11BasicStringIDsLm0ELm0ESaEaSEPKDs")(this, text.c_str());
    }
    std::u16string_view view() const {
        static const auto size = native_symbol<std::size_t(*)(const void*)>("_ZNK3ale11BasicStringIDsLm0ELm0ESaE4sizeEv");
        static const auto data = native_symbol<const char16_t*(*)(const void*)>("_ZNK3ale11BasicStringIDsLm0ELm0ESaE4dataEv");
        return {data(this), size(this)};
    }
    bool equals(const NativeAttributeString& other) const {
        auto size = native_symbol<std::size_t(*)(const void*)>("_ZNK3ale11BasicStringIDsLm0ELm0ESaE4sizeEv");
        auto data = native_symbol<const char16_t*(*)(const void*)>("_ZNK3ale11BasicStringIDsLm0ELm0ESaE4dataEv");
        const auto count = size(this);
        return count == size(&other) && std::memcmp(data(this), data(&other), count * 2) == 0;
    }
};
struct NativeAttributePattern {
    void* storage = nullptr;
    NativeAttributePattern() {
        const std::vector<NativeGuid> empty;
        native_symbol<void(*)(void*,const std::vector<NativeGuid>&)>("_ZN4core17TypeDomainPatternC1ERKSt6vectorI5_GUIDSaIS2_EE")(this, empty);
    }
    ~NativeAttributePattern() {
        native_symbol<void(*)(void*)>("_ZN4core17TypeDomainPatternD1Ev")(this);
    }
    NativeAttributePattern(const NativeAttributePattern&) = delete;
    NativeAttributePattern& operator=(const NativeAttributePattern&) = delete;
    bool equals(const NativeAttributePattern& other) const {
        return native_symbol<unsigned char(*)(const void*,const void*)>("_ZNK4core17TypeDomainPatterneqERKS0_")(this, &other);
    }
};
struct NativeAttributeDescription {
    NativeAttributeString name, lookup_name, presentation;
    NativeAttributePattern type;
    std::uint16_t options = 0;
};
static_assert(offsetof(NativeAttributeDescription, type) == 0x48);
static_assert(sizeof(NativeAttributeDescription) == 0x58);

struct NativeAuthoringValue {
    alignas(16) std::array<unsigned char, 16> storage{};
    NativeAuthoringValue() { native_symbol<void(*)(void*)>("_ZN4core5ValueC1Ev")(storage.data()); }
    explicit NativeAuthoringValue(int value) { native_symbol<void(*)(void*,int)>("_ZN4core5ValueC1Ei")(storage.data(), value); }
    ~NativeAuthoringValue() { native_symbol<void(*)(void*)>("_ZN4core5ValueD1Ev")(storage.data()); }
    NativeAuthoringValue(const NativeAuthoringValue&) = delete;
    NativeAuthoringValue& operator=(const NativeAuthoringValue&) = delete;
};

// Компоновка дескриптора соответствует циклу Designer в dsgnfrm.so+0x178532.
struct NativeAuthoringProperty {
    static constexpr std::array string_offsets{0x00, 0x18, 0x38, 0xb0, 0xf0};
    alignas(16) std::array<unsigned char, 0x110> storage{};
    NativeAuthoringProperty() {
        const auto text_init = native_symbol<void(*)(void*)>("_ZN3ale11BasicStringIDsLm0ELm0ESaEC1Ev");
        for (const auto offset : string_offsets) text_init(storage.data() + offset);
        native_symbol<void(*)(void*)>("_ZN4core12LocalWStringC1Ev")(storage.data() + 0x50);
        native_symbol<void(*)(void*)>("_ZN4core5ValueC1Ev")(storage.data() + 0x98);
        const std::uint32_t initialized = 1;
        for (const auto offset : {0x90, 0xa8, 0x108})
            std::memcpy(storage.data() + offset, &initialized, sizeof initialized);
    }
    ~NativeAuthoringProperty() {
        const auto text_destroy = native_symbol<void(*)(void*)>("_ZN3ale11BasicStringIDsLm0ELm0ESaED1Ev");
        text_destroy(storage.data() + 0xf0);
        text_destroy(storage.data() + 0xb0);
        native_symbol<void(*)(void*)>("_ZN4core5ValueD1Ev")(storage.data() + 0x98);
        native_symbol<void(*)(void*)>("_ZN4core12LocalWStringD1Ev")(storage.data() + 0x50);
        text_destroy(storage.data() + 0x38);
        text_destroy(storage.data() + 0x18);
        text_destroy(storage.data());
    }
    NativeAuthoringProperty(const NativeAuthoringProperty&) = delete;
    NativeAuthoringProperty& operator=(const NativeAuthoringProperty&) = delete;
};

NativeGuid attribute_type_guid(const std::u16string& name) {
    alignas(16) unsigned char type[32]{};
    native_symbol<void(*)(void*,const char16_t*)>("_ZN4core4TypeC1EPKDs")(type, name.c_str());
    void* object = nullptr;
    std::memcpy(&object, type, sizeof object);
    if (!object) native_failure();
    auto table = *reinterpret_cast<void***>(object);
    const auto result = *reinterpret_cast<const NativeGuid*(*)(void*)>(table[4])(object);
    native_symbol<void(*)(void*)>("_ZN4core4TypeD1Ev")(type);
    return result;
}
void attribute_type(std::FILE* input, NativeAttributePattern& pattern) {
    const auto type_name = attribute_text(input);
    const auto has_guid = attribute_u32(input);
    NativeGuid guid{};
    if (has_guid > 1) native_failure();
    if (has_guid) {
        if (std::fread(&guid, sizeof guid, 1, input) != 1) native_failure();
        if (!type_name.empty()) {
            const auto resolved = attribute_type_guid(type_name);
            if (std::memcmp(&guid, &resolved, sizeof guid)) native_failure();
        }
    } else {
        if (type_name.empty()) native_failure();
        guid = attribute_type_guid(type_name);
    }
    native_symbol<void(*)(void*,const NativeGuid&)>("_ZN4core17TypeDomainPattern7addTypeERK5_GUID")(&pattern, guid);
    const auto qualifiers = attribute_u32(input);
    const auto length = attribute_u32(input), precision = attribute_u32(input);
    const auto flags = attribute_u32(input);
    if (qualifiers == 1 || qualifiers == 4) {
        struct {std::uint32_t length; std::uint8_t variable; std::uint8_t padding[3];} value{length, static_cast<std::uint8_t>(flags), {}};
        if (flags > 1 || precision) native_failure();
        const char* setter = qualifiers == 1 ? "_ZN4core17TypeDomainPattern19setStringQualifiersERKNS_16StringQualifiersE" : "_ZN4core17TypeDomainPattern19setBinaryQualifiersERKNS_16BinaryQualifiersE";
        native_symbol<void(*)(void*,const void*)>(setter)(&pattern, &value);
    } else if (qualifiers == 2) {
        if (length > 64 || precision > length || flags > 1) native_failure();
        alignas(8) unsigned char value[16]{};
        native_symbol<void(*)(void*,unsigned,unsigned,unsigned char)>("_ZN4core17NumericQualifiersC1Ejjb")(value, length, precision, flags);
        native_symbol<void(*)(void*,const void*)>("_ZN4core17TypeDomainPattern20setNumericQualifiersERKNS_17NumericQualifiersE")(&pattern, value);
    } else if (qualifiers == 3) {
        if (length || precision || flags > 3) native_failure();
        std::uint32_t value = 0;
        native_symbol<void(*)(void*,int)>("_ZN4core14DateQualifiersC1Ei")(&value, flags);
        native_symbol<void(*)(void*,const void*)>("_ZN4core17TypeDomainPattern17setDateQualifiersERKNS_14DateQualifiersE")(&pattern, &value);
    } else if (qualifiers || length || precision || flags) native_failure();
}
bool same_attribute_id(const NativeAttributeId& left, const NativeAttributeId& right) {
    return left.number == right.number && left.numeric == right.numeric &&
        (left.numeric || std::memcmp(&left.scope, &right.scope, sizeof left.scope) == 0);
}
}

namespace {
struct NativeAuthoringObject {
    struct Properties {
        void* object = nullptr;
        ~Properties() {
            if (object) reinterpret_cast<std::uintptr_t(*)(void*)>((*static_cast<void***>(object))[2])(object);
        }
    } provider, properties;
    void** table = nullptr;
    int before = 0, total = 0;

    NativeAuthoringObject(void* persisted, void* context) {
        static constexpr NativeGuid properties_iid{0x888744e7, 0xb616, 0x11d4, {0x94, 0x36, 0, 0x40, 0x95, 0xe1, 0x2f, 0xc7}};
        void* owner = nullptr;
        if (context) {
            auto context_table = *static_cast<void***>(context);
            Dl_info frame{};
            if (!dladdr(context_table[18], &frame) || !frame.dli_fbase ||
                reinterpret_cast<std::uintptr_t>(context_table[18]) - reinterpret_cast<std::uintptr_t>(frame.dli_fbase) != 0x284b130)
                native_failure();
            auto wrapper = static_cast<char*>(context) + reinterpret_cast<std::intptr_t>(context_table[-2]);
            auto wrapper_table = *reinterpret_cast<void***>(wrapper);
            native_trace_function("Control.GetAuthoringProvider", wrapper_table[4]);
            reinterpret_cast<void(*)(void**, void*, const NativeGuid*)>(wrapper_table[4])(&provider.object, wrapper, &properties_iid);
            owner = provider.object;
        } else {
            auto persist_table = *static_cast<void***>(persisted);
            owner = static_cast<char*>(persisted) + reinterpret_cast<std::intptr_t>(persist_table[-2]);
        }
        if (!owner) native_failure();
        auto owner_table = *static_cast<void***>(owner);
        const auto query = reinterpret_cast<std::uintptr_t(*)(void*, const NativeGuid*, void**)>(owner_table[0]);
        if (query(owner, &properties_iid, &properties.object) || !properties.object) native_failure();
        table = *static_cast<void***>(properties.object);

        const auto count = reinterpret_cast<int(*)(void*)>(table[4]);
        if (!context) {
            Dl_info frame{};
            if (!dladdr(table[4], &frame) || !frame.dli_fbase ||
                reinterpret_cast<std::uintptr_t>(table[4]) - reinterpret_cast<std::uintptr_t>(frame.dli_fbase) != 0x286be60 ||
                reinterpret_cast<std::uintptr_t>(properties.object) - reinterpret_cast<std::uintptr_t>(owner) != 0x78) native_failure();
            before = count(properties.object);
            if (before == 0) {
                // Открытие редактора вызывает этот метод для заполнения списка авторских свойств CustomForm.
                auto initialize = static_cast<char*>(frame.dli_fbase) + 0x2864f30;
                native_trace_function("CustomForm.InitializeAuthoringProperties", initialize);
                reinterpret_cast<void(*)(void*)>(initialize)(owner);
            }
        } else {
            before = count(properties.object);
        }
        total = count(properties.object);
        if (total <= 0 || total > 2000) native_failure();
    }

    NativeAuthoringObject(const NativeAuthoringObject&) = delete;
    NativeAuthoringObject& operator=(const NativeAuthoringObject&) = delete;

    std::int64_t id_at(int ordinal) const {
        return reinterpret_cast<std::int64_t(*)(void*, int)>(table[5])(properties.object, ordinal);
    }

    void get(std::int64_t id, NativeAuthoringValue& value) const {
        const auto getter = reinterpret_cast<void(*)(void*, std::int64_t, void*)>(table[10]);
        native_trace_function("IProperties.GetPropVal", table[10]);
        getter(properties.object, id, value.storage.data());
    }
};
}

extern "C" void native_read_authoring_root(void* persisted) {
    const NativeAuthoringObject root(persisted, nullptr);
    const auto get_descriptor = reinterpret_cast<void(*)(void*, std::int64_t, void*)>(root.table[6]);
    const auto text_size = native_symbol<std::size_t(*)(const void*)>("_ZNK3ale11BasicStringIDsLm0ELm0ESaE4sizeEv");
    int named = 0;
    for (int ordinal = 0; ordinal < root.total; ++ordinal) {
        const auto id = root.id_at(ordinal);
        NativeAuthoringProperty descriptor;
        get_descriptor(root.properties.object, id, descriptor.storage.data());
        NativeAuthoringValue value;
        root.get(id, value);
        if (text_size(descriptor.storage.data()) || text_size(descriptor.storage.data() + 0x18)) ++named;
    }
    std::fprintf(stderr, "OOF_NATIVE_AUTHORING_ROOT before=%d read=%d named=%d\n", root.before, root.total, named);
}

namespace {
void serialize_snapshot_value(const void* value, NativeAttributeString& output) {
    static const auto serialize = native_symbol<void(*)(const void*,void*)>(
        "_ZNK4core12GenericValue8toStringERN3ale11BasicStringIDsLm0ELm0ESaEE");
    serialize(value, output.storage.data());
}

void print_snapshot_text(std::u16string_view text) {
    for (const auto unit : text) std::fprintf(stderr, "%04x", static_cast<unsigned>(unit));
}

struct SnapshotContext {
    NativeAuthoringObject::Properties reference;

    explicit SnapshotContext(const NativeAuthoringValue& value) {
        static constexpr NativeGuid context_iid{0xfd7b6cc2, 0xdc8e, 0x11d2, {0xb8, 0xd0, 0, 0x80, 0x48, 0xda, 0x03, 0x35}};
        void* object = nullptr;
        std::memcpy(&object, value.storage.data() + 8, sizeof object);
        if (object) {
            const auto query = reinterpret_cast<std::uintptr_t(*)(void*, const NativeGuid*, void**)>((*static_cast<void***>(object))[0]);
            if (query(object, &context_iid, &reference.object)) native_failure();
        }
        if (!reference.object) native_failure();
    }

    void call(const char16_t* name, NativeAuthoringValue& value, std::initializer_list<void*> args) const;
};
}

extern "C" unsigned native_snapshot_count(const void* value) {
    NativeAttributeString encoded;
    serialize_snapshot_value(value, encoded);
    auto text = encoded.view();
    if (text.size() < 7 || text.substr(0, 5) != u"{\"N\"," || text.back() != u'}') native_failure();
    text.remove_prefix(5);
    text.remove_suffix(1);
    if (text.empty() || text.size() > 5) native_failure();
    unsigned count = 0;
    for (const auto digit : text) {
        if (digit < u'0' || digit > u'9') native_failure();
        count = count * 10 + (digit - u'0');
    }
    return count;
}

extern "C" int native_context_find(void*, const char16_t*, int);

namespace {
bool snapshot_is_undefined(const NativeAuthoringValue& value) {
    const NativeAuthoringValue undefined;
    const auto equals = native_symbol<bool(*)(const void*, const void*)>("_ZNK4core5Value8equalsToERKNS_12GenericValueE");
    return equals(value.storage.data(), undefined.storage.data());
}

bool snapshot_get(void* context, const char16_t* name, NativeAuthoringValue& value) {
    const auto table = *static_cast<void***>(context);
    const auto id = native_context_find(context, name, 0);
    if (id < 0 || !reinterpret_cast<unsigned char(*)(void*, int)>(table[5])(context, id)) return false;
    reinterpret_cast<void(*)(void*, int, void*)>(table[17])(context, id, value.storage.data());
    return true;
}

void SnapshotContext::call(const char16_t* name, NativeAuthoringValue& value, std::initializer_list<void*> args) const {
    const auto context = reference.object;
    const auto table = *static_cast<void***>(context);
    const auto id = native_context_find(context, name, 1);
    if (id < 0 || reinterpret_cast<int(*)(void*, int)>(table[10])(context, id) != static_cast<int>(args.size())) native_failure();
    struct {void* const* begin; void* const* end; void* const* capacity;} arguments{args.begin(), args.end(), args.end()};
    reinterpret_cast<void(*)(void*, int, void*, void*)>(table[19])(context, id, value.storage.data(), &arguments);
}

constexpr struct SnapshotField {
    const char* label;
    const char16_t* member;
} snapshot_collections[]{{"Pages", u"Pages"}, {"Columns", u"Columns"}, {"Buttons", u"Buttons"}};

void snapshot_context_field(void* context, const char* path, const SnapshotField& field) {
    try {
        NativeAuthoringValue value;
        if (!snapshot_get(context, field.member, value)) return;
        NativeAttributeString encoded;
        serialize_snapshot_value(value.storage.data(), encoded);
        if (encoded.view().size() > 32000) {
            std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_FIELD %s %s oversize\n", path, field.label);
            return;
        }
        std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_FIELD %s %s value ", path, field.label);
        print_snapshot_text(encoded.view());
        std::fputc('\n', stderr);
    } catch (...) {
        std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_FIELD %s %s unavailable\n", path, field.label);
    }
}

void snapshot_context_graph(void* context, const char* path, unsigned depth) {
    if (depth > 32) native_failure();
    constexpr SnapshotField fields[]{
        {"Name", u"Name"}, {"Data", u"Data"}, {"ValueType", u"ValueType"},
        {"Caption", u"Caption"}, {"Text", u"Text"}, {"Visible", u"Visible"}, {"Enabled", u"Enabled"},
        {"TitlePicture", u"TitlePicture"}, {"Picture", u"Picture"}, {"Action", u"Action"},
        {"ActionSource", u"ActionSource"}
    };
    for (const auto& field : fields) snapshot_context_field(context, path, field);
    for (const auto& field : snapshot_collections) {
        const auto collection_path = std::string(path) + "/" + field.label;
        try {
            NativeAuthoringValue value;
            if (!snapshot_get(context, field.member, value)) continue;
            if (snapshot_is_undefined(value)) {
                std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_COLLECTION %s undefined\n", collection_path.c_str());
                continue;
            }
            const SnapshotContext collection(value);
            NativeAuthoringValue count_value;
            collection.call(u"Count", count_value, {});
            const auto count = native_snapshot_count(count_value.storage.data());
            std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_COLLECTION %s %u\n", collection_path.c_str(), count);
            for (unsigned index = 0; index < count; ++index) {
                NativeAuthoringValue ordinal(static_cast<int>(index));
                NativeAuthoringValue item;
                collection.call(u"Get", item, {ordinal.storage.data()});
                const SnapshotContext child(item);
                const auto child_path = collection_path + "/" + std::to_string(index);
                std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_MEMBER %s\n", child_path.c_str());
                snapshot_context_graph(child.reference.object, child_path.c_str(), depth + 1);
            }
        } catch (...) {
            std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_COLLECTION %s unavailable\n", collection_path.c_str());
        }
    }
}
}

extern "C" void native_snapshot_context(void* context, unsigned record) {
    const auto path = std::to_string(record);
    snapshot_context_graph(context, path.c_str(), 0);
}

extern "C" void native_snapshot_properties(void* persisted, void* context, unsigned record) {
    const NativeAuthoringObject object(persisted, context);
    std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_OBJECT %u %d\n", record, object.total);
    for (int ordinal = 0; ordinal < object.total; ++ordinal) {
        const auto id = object.id_at(ordinal);
        NativeAuthoringValue value;
        NativeAttributeString encoded;
        try {
            object.get(id, value);
            serialize_snapshot_value(value.storage.data(), encoded);
        } catch (...) {
            std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_PROPERTY %u %lld unavailable\n", record, static_cast<long long>(id));
            continue;
        }
        const auto text = encoded.view();
        if (text.size() > 32000) {
            std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_PROPERTY %u %lld oversize\n", record, static_cast<long long>(id));
            continue;
        }
        std::fprintf(stderr, "OOF_NATIVE_SNAPSHOT_PROPERTY %u %lld value ", record, static_cast<long long>(id));
        print_snapshot_text(text);
        std::fputc('\n', stderr);
    }
}

extern "C" void native_form_authoring_property(void* persisted, void* context, const std::uint16_t* key, const void* expected, int edit) {
    if (!*key) native_failure();
    std::int64_t id = 0;
    for (; *key; ++key) {
        if (*key < '0' || *key > '9' || id > INT32_MAX / 10) native_failure();
        id = id * 10 + (*key - '0');
    }
    if (id > INT32_MAX) native_failure();
    const NativeAuthoringObject object(persisted, context);
    int ordinal = 0;
    while (ordinal < object.total && object.id_at(ordinal) != id) ++ordinal;
    if (ordinal == object.total) native_failure();
    if (edit) {
        native_trace_function("IProperties.SetPropVal", object.table[11]);
        reinterpret_cast<void(*)(void*, std::int64_t, const void*)>(object.table[11])(object.properties.object, id, expected);
    }
    NativeAuthoringValue actual;
    object.get(id, actual);
    const auto equal = native_symbol<bool(*)(const void*, const void*)>("_ZNK4core5Value8equalsToERKNS_12GenericValueE");
    if (!equal(actual.storage.data(), expected)) {
        std::fprintf(stderr, "OOF_NATIVE_AUTHORING_PROPERTY mismatch id=%lld mode=%s\n",
            static_cast<long long>(id), edit ? "build" : "cold");
        native_failure();
    }
    std::fprintf(stderr, "OOF_NATIVE_AUTHORING_PROPERTY verified id=%lld mode=%s\n",
        static_cast<long long>(id), edit ? "build" : "cold");
}

// Авторские методы IForm из закреплённого frame.so 8.5.1.1343.
// FormDocument присоединяет этот же объект перед штатным Save.
extern "C" void native_form_attributes(std::FILE* input, void* form, void* module_base, int edit) {
    const auto count = attribute_u32(input);
    const auto has_main = attribute_u32(input), main_number = attribute_u32(input);
    if (count > 100000 || has_main > 1 || main_number > INT32_MAX) native_failure();
    auto base = static_cast<char*>(module_base);
    using Add = void(*)(void*,void*,const void*,unsigned char,int,const void*);
    using Get = unsigned char(*)(void*,const void*,void*);
    for (std::uint32_t index = 0; index < count; ++index) {
        NativeAttributeId id;
        id.number = attribute_u32(input);
        if (id.number > INT32_MAX) native_failure();
        NativeAttributeDescription expected, actual;
        const auto name = attribute_text(input);
        if (name.empty()) native_failure();
        expected.name.assign(name);
        expected.lookup_name.assign(name);
        const auto main_flag = attribute_u32(input), stored = attribute_u32(input);
        const auto types = attribute_u32(input);
        if (main_flag > 1 || stored > 1 || types > 100000) native_failure();
        for (std::uint32_t t = 0; t < types; ++t) attribute_type(input, expected.type);
        if (edit) {
            NativeAttributeId result;
            native_trace_function("IForm.AddAttribute", base + 0x285cf50);
            reinterpret_cast<Add>(base + 0x285cf50)(&result, form, &expected, main_flag, stored, &id);
            if (!same_attribute_id(result, id)) native_failure();
        } else {
            native_trace_function("IForm.GetAttribute", base + 0x2869240);
            if (!reinterpret_cast<Get>(base + 0x2869240)(form, &id, &actual) ||
                !expected.name.equals(actual.name) || !expected.type.equals(actual.type) ||
                reinterpret_cast<unsigned char(*)(void*,const void*)>(base + 0x285e4e0)(form, &id) != main_flag ||
                reinterpret_cast<int(*)(void*,const void*)>(base + 0x285e920)(form, &id) != static_cast<int>(stored)) {
                std::fprintf(stderr, "OOF_NATIVE_ATTRIBUTES mismatch index=%u\n", index);
                native_failure();
            }
        }
    }
    NativeAttributeId expected_main, actual_main;
    expected_main.number = has_main ? main_number : std::numeric_limits<std::uint64_t>::max();
    if (edit && has_main) reinterpret_cast<void(*)(void*,const void*)>(base + 0x285dda0)(form, &expected_main);
    if (!edit) {
        reinterpret_cast<void(*)(void*,void*)>(base + 0x2869200)(&actual_main, form);
        const auto actual_count = reinterpret_cast<int(*)(void*)>(base + 0x2869120)(form);
        if (!same_attribute_id(expected_main, actual_main) || actual_count != static_cast<int>(count + 1)) {
            std::fprintf(stderr, "OOF_NATIVE_ATTRIBUTES collection_mismatch\n");
            native_failure();
        }
    }
    std::fprintf(stderr, "OOF_NATIVE_ATTRIBUTES mode=%s count=%u main=%u %s=yes\n", edit ? "build" : "cold", count, has_main, edit ? "applied" : "verified");
}

// Описание типа значения для любого контрола использует тот же TypeDomainPattern.
extern "C" void native_form_type_value(std::FILE* input, void* value) {
    const auto count = attribute_u32(input);
    if (count > 100000) native_failure();
    NativeAttributePattern pattern;
    for (std::uint32_t index = 0; index < count; ++index) attribute_type(input, pattern);
    void* object = nullptr;
    native_symbol<void(*)(void**,const void*)>("_ZN4core22create_type_domain_valERKNS_17TypeDomainPatternE")(&object, &pattern);
    if (!object) native_failure();
    native_symbol<void(*)(void*,void*)>("_ZN4core5ValueC1EP8IUnknown")(value, object);
    auto methods = *static_cast<void***>(object);
    reinterpret_cast<std::uintptr_t(*)(void*)>(methods[2])(object);
}

// Поиск выполняет платформа с её правилами имён и приоритетом расширений.
extern "C" int native_context_find(void* context, const char16_t* name, int method) {
    NativeAttributeString text;
    text.assign(name);
    auto table = *static_cast<void***>(context);
    return reinterpret_cast<int(*)(void*,const void*)>(table[method ? 15 : 7])(context, &text);
}

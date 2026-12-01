#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <math.h>
#include <locale.h>
extern void native_failure(void);
extern int native_try(void (*)(void *),void *);
extern void native_form_attributes(FILE *,void *,void *,int);
extern void native_form_type_value(FILE *,void *);
extern void native_read_authoring_root(void *);
extern unsigned native_snapshot_count(const void *);
extern void native_snapshot_properties(void *, void *, unsigned);
extern void native_snapshot_context(void *, unsigned);
extern void native_form_authoring_property(void *,void *,const uint16_t *,const void *,int);
extern void native_trace_function(const char *,const void *);
extern int native_context_find(void *,const uint16_t *,int);

typedef struct Range {
    uintptr_t start;
    uintptr_t end;
} Range;

static Range readable_ranges[2048];
static int readable_range_count = 0;

typedef uintptr_t (*method6_fn)(void *, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
typedef void (*register_all_fn)(void *, void *, void *);

static method6_fn orig_060 = 0;
static method6_fn orig_070 = 0;
static method6_fn orig_080 = 0;
static int inside_dsgnfrm = 0;
static int create_formdocument = 0;
static int proxy_formdocument_factory = 0;
static int read_authoring_root = 0;
static int snapshot_authoring_graph = 0;
static void *native_customform_factory = 0;
static void *native_authoring_factory = 0;
static void *native_authoring_create = 0;
static void *formdocument_factory_vtable_proxy[7];
static void **formdocument_factory_original_vtable = 0;
static void *formdocument_factory_original_create_ptr = 0;

typedef struct Guid {
    uint32_t a;
    uint16_t b;
    uint16_t c;
    uint8_t d[8];
} Guid;

static const Guid IID_IUnknown = {0x00000000u, 0x0000u, 0x0000u, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
static const Guid IID_IFormDocument = {0xda8583a2u, 0xa3ddu, 0x42feu, {0x89, 0x95, 0x1f, 0xf6, 0x4e, 0xaa, 0x59, 0x05}};

typedef uintptr_t (*create_instance_fn)(void *, void *, const Guid *, void **);
typedef uintptr_t (*release_fn)(void *);

static register_all_fn real_register_all(void) {
    static register_all_fn fn = 0;
    if (!fn) {
        fn = (register_all_fn)dlsym(RTLD_NEXT, "_ZN4core11SCOM_Module11registerAllEPNS_12SCOM_ProcessEPNS_19SCOM_ClassRegistrarE");
    }
    return fn;
}

static void refresh_readable_ranges(void) {
    readable_range_count = 0;
    FILE *fp = fopen("/proc/self/maps", "r");
    if (!fp) {
        return;
    }
    char line[512];
    while (readable_range_count < 2048 && fgets(line, sizeof(line), fp)) {
        unsigned long start = 0;
        unsigned long end = 0;
        char perms[8] = {0};
        if (sscanf(line, "%lx-%lx %7s", &start, &end, perms) == 3 && perms[0] == 'r') {
            readable_ranges[readable_range_count].start = (uintptr_t)start;
            readable_ranges[readable_range_count].end = (uintptr_t)end;
            ++readable_range_count;
        }
    }
    fclose(fp);
}

__attribute__((constructor))
static void load_readable_ranges(void) {
    refresh_readable_ranges();
    const char *create_env = getenv("OOF_CREATE_FORMDOCUMENT");
    create_formdocument = create_env && create_env[0] && create_env[0] != '0';
    const char *proxy_env = getenv("OOF_PROXY_FORMDOCUMENT_FACTORY");
    proxy_formdocument_factory = proxy_env && proxy_env[0] && proxy_env[0] != '0';
    const char *authoring = getenv("OOF_NATIVE_AUTHORING");
    const char *snapshot = getenv("OOF_NATIVE_SNAPSHOT");
    snapshot_authoring_graph = snapshot && strcmp(snapshot, "1") == 0;
    read_authoring_root = snapshot_authoring_graph || (authoring && strcmp(authoring, "1") == 0);
}

static uintptr_t readable_span_end(uintptr_t value) {
    for (int i = 0; i < readable_range_count; ++i) {
        if (value >= readable_ranges[i].start && value < readable_ranges[i].end) {
            return readable_ranges[i].end;
        }
    }
    return 0;
}

static int readable_bytes(uintptr_t value, size_t size) {
    if (value < 0x10000 || size == 0 || value > UINTPTR_MAX - size) {
        return 0;
    }
    for (int i = 0; i < readable_range_count; ++i) {
        if (value >= readable_ranges[i].start && value + size <= readable_ranges[i].end) {
            return 1;
        }
    }
    return 0;
}

static void guid_text(uintptr_t value, char *out, size_t out_size);

static void object_rtti(void *obj, char *name, size_t name_size,
                        uintptr_t *typeinfo_out, const char **owner_out) {
    if (!name || name_size < 2) {
        return;
    }
    name[0] = 0;
    if (typeinfo_out) {
        *typeinfo_out = 0;
    }
    if (owner_out) {
        *owner_out = "<unknown>";
    }
    uintptr_t vtable_value = 0;
    if (!obj || !readable_bytes((uintptr_t)obj, sizeof(vtable_value))) {
        return;
    }
    memcpy(&vtable_value, obj, sizeof(vtable_value));
    if (!vtable_value || vtable_value < sizeof(void *)) {
        return;
    }
    uintptr_t typeinfo = 0;
    if (!readable_bytes(vtable_value - sizeof(void *), sizeof(typeinfo))) {
        return;
    }
    memcpy(&typeinfo, (const void *)(vtable_value - sizeof(void *)), sizeof(typeinfo));
    if (typeinfo > UINTPTR_MAX - sizeof(void *) * 2 ||
        !readable_bytes(typeinfo, sizeof(void *) * 2)) {
        return;
    }
    uintptr_t name_value = 0;
    memcpy(&name_value, (const void *)(typeinfo + sizeof(void *)), sizeof(name_value));
    uintptr_t span_end = readable_span_end(name_value);
    if (!span_end || name_value >= span_end) {
        return;
    }
    size_t copy_size = span_end - name_value;
    if (copy_size >= name_size) {
        copy_size = name_size - 1;
    }
    if (!copy_size) {
        return;
    }
    memcpy(name, (const void *)name_value, copy_size);
    if (!memchr(name, 0, copy_size)) {
        name[0] = 0;
        return;
    }
    if (typeinfo_out) {
        *typeinfo_out = typeinfo;
    }
    if (owner_out) {
        uintptr_t first_method = 0;
        if (!readable_bytes(vtable_value, sizeof(first_method))) {
            return;
        }
        memcpy(&first_method, (const void *)vtable_value, sizeof(first_method));
        Dl_info info;
        if (first_method && dladdr((void *)first_method, &info) != 0 && info.dli_fname) {
            *owner_out = info.dli_fname;
        }
    }
}

static void log_factory_rtti(uintptr_t class_guid, uintptr_t factory_value) {
    char guid[64];
    char rtti[256];
    const char *owner = "<unknown>";
    uintptr_t typeinfo = 0;
    uintptr_t factory_vtable = 0;
    uintptr_t create_instance = 0;
    uintptr_t create_offset = 0;
    uintptr_t creator_callback = 0;
    uintptr_t creator_offset = 0;
    const char *create_owner = "<unknown>";
    const char *creator_owner = "<unknown>";
    guid_text(class_guid, guid, sizeof(guid));
    object_rtti((void *)factory_value, rtti, sizeof(rtti), &typeinfo, &owner);
    if (readable_bytes(factory_value, sizeof(factory_vtable))) {
        memcpy(&factory_vtable, (const void *)factory_value, sizeof(factory_vtable));
    }
    if (readable_bytes(factory_vtable, sizeof(void *) * 4)) {
        memcpy(&create_instance,
               (const void *)(factory_vtable + sizeof(void *) * 3),
               sizeof(create_instance));
        Dl_info info;
        if (create_instance && dladdr((void *)create_instance, &info) != 0 && info.dli_fname) {
            const char *slash = strrchr(info.dli_fname, '/');
            create_owner = slash ? slash + 1 : info.dli_fname;
            if (info.dli_fbase) {
                create_offset = create_instance - (uintptr_t)info.dli_fbase;
            }
        }
    }
    if (factory_value <= UINTPTR_MAX - 0x38 &&
        readable_bytes(factory_value + 0x38, sizeof(creator_callback))) {
        memcpy(&creator_callback, (const void *)(factory_value + 0x38),
               sizeof(creator_callback));
        Dl_info info;
        if (creator_callback && dladdr((void *)creator_callback, &info) != 0 && info.dli_fname) {
            const char *slash = strrchr(info.dli_fname, '/');
            creator_owner = slash ? slash + 1 : info.dli_fname;
            if (info.dli_fbase) {
                creator_offset = creator_callback - (uintptr_t)info.dli_fbase;
            }
        }
    }
    char buf[700];
    int n = snprintf(buf, sizeof(buf),
                     "OOF_REGISTRATION_RTTI class_guid=%s factory=%p factory_vtable=%p create_instance=%p create_offset=0x%lx create_owner=%s creator_callback=%p creator_offset=0x%lx creator_owner=%s typeinfo=%p rtti=%s owner=%s\n",
                     guid, (void *)factory_value, (void *)factory_vtable,
                     (void *)create_instance, (unsigned long)create_offset, create_owner,
                     (void *)creator_callback, (unsigned long)creator_offset, creator_owner,
                     (void *)typeinfo, rtti[0] ? rtti : "<unavailable>", owner);
    if (n > 0) {
        write(2, buf, (size_t)n);
    }
}

static const char *obj_name_for(void *ptr) {
    Dl_info info;
    if (ptr && dladdr(ptr, &info) != 0 && info.dli_fname && *info.dli_fname) {
        return info.dli_fname;
    }
    return "<unknown>";
}

static int is_probably_readable_string(const char *p) {
    if (!p) {
        return 0;
    }
    for (int i = 0; i < 80; ++i) {
        unsigned char c = (unsigned char)p[i];
        if (c == 0) {
            return i >= 3;
        }
        if (c < 0x20 || c > 0x7e) {
            return 0;
        }
    }
    return 1;
}

static void read_ascii(uintptr_t value, char *out, size_t out_size) {
    out[0] = 0;
    if (!readable_bytes(value, 80)) {
        return;
    }
    const char *p = (const char *)value;
    if (!is_probably_readable_string(p)) {
        return;
    }
    snprintf(out, out_size, "%.*s", 79, p);
}

static void guid_text(uintptr_t value, char *out, size_t out_size) {
    out[0] = 0;
    if (!readable_bytes(value, 16)) {
        return;
    }
    const uint8_t *p = (const uint8_t *)value;
    uint32_t a = *(const uint32_t *)(p + 0);
    uint16_t b = *(const uint16_t *)(p + 4);
    uint16_t c = *(const uint16_t *)(p + 6);
    snprintf(out, out_size,
             "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             a, b, c, p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]);
}

static int is_formdocument_guid(uintptr_t value) {
    if (!readable_bytes(value, 16)) {
        return 0;
    }
    const Guid *g = (const Guid *)value;
    if (getenv("OOF_NATIVE_COMMANDS") || read_authoring_root) {
        return g->a == 0xd5ca80b3u && g->b == 0x5363u && g->c == 0x41a9u &&
               memcmp(g->d, (unsigned char[]){0xb7,0x1b,0x99,0xbd,0x9b,0x17,0xf3,0x5a}, 8) == 0;
    }
    return g->a == 0xa3f2959bu && g->b == 0x9763u && g->c == 0x43d6u &&
           g->d[0] == 0x90 && g->d[1] == 0x9d && g->d[2] == 0x1a &&
           g->d[3] == 0x37 && g->d[4] == 0xc1 && g->d[5] == 0x7d &&
           g->d[6] == 0x3d && g->d[7] == 0x48;
}

static void try_create_formdocument(uintptr_t class_guid, uintptr_t factory_value) {
    if (!create_formdocument || !is_formdocument_guid(class_guid)) {
        return;
    }
    void *factory = (void *)factory_value;
    uintptr_t vtable_value = 0;
    if (!readable_bytes(factory_value, sizeof(vtable_value))) {
        return;
    }
    memcpy(&vtable_value, factory, sizeof(vtable_value));
    if (!readable_bytes(vtable_value, sizeof(void *) * 4)) {
        return;
    }
    uintptr_t create_value = 0;
    memcpy(&create_value, (const void *)(vtable_value + sizeof(void *) * 3), sizeof(create_value));
    create_instance_fn create = (create_instance_fn)create_value;
    void *obj_unknown = 0;
    void *obj_document = 0;
    uintptr_t hr_unknown = create ? create(factory, 0, &IID_IUnknown, &obj_unknown) : 0xffffffffu;
    uintptr_t hr_document = create ? create(factory, 0, &IID_IFormDocument, &obj_document) : 0xffffffffu;

    char guid[64];
    char rtti[256];
    const char *owner = "<unknown>";
    uintptr_t typeinfo = 0;
    guid_text(class_guid, guid, sizeof(guid));
    object_rtti(obj_unknown, rtti, sizeof(rtti), &typeinfo, &owner);
    char document_rtti[256];
    const char *document_owner = "<unknown>";
    uintptr_t document_typeinfo = 0;
    object_rtti(obj_document, document_rtti, sizeof(document_rtti),
                &document_typeinfo, &document_owner);
    int type_ok = hr_unknown == 0 && hr_document == 0 &&
                  strcmp(rtti, "N4core11SCOM_ObjectI12FormDocumentEE") == 0 &&
                  strcmp(document_rtti, "N4core11SCOM_ObjectI12FormDocumentEE") == 0;
    char buf[1300];
    int n = snprintf(buf, sizeof(buf),
                     "OOF_CREATE_FORMDOCUMENT class_guid=%s factory=%p create=%p hr_unknown=0x%lx obj_unknown=%p hr_iformdocument=0x%lx obj_iformdocument=%p typeinfo=%p rtti=%s owner=%s iformdocument_typeinfo=%p iformdocument_rtti=%s iformdocument_owner=%s type_match=%s\n",
                     guid, factory, (void *)create, (unsigned long)hr_unknown, obj_unknown,
                     (unsigned long)hr_document, obj_document, (void *)typeinfo,
                     rtti[0] ? rtti : "<unavailable>", owner, (void *)document_typeinfo,
                     document_rtti[0] ? document_rtti : "<unavailable>", document_owner,
                     type_ok ? "yes" : "no");
    if (n > 0) {
        write(2, buf, (size_t)n);
    }
    if (obj_unknown) {
        uintptr_t unknown_vtable = 0;
        uintptr_t release_value = 0;
        if (readable_bytes((uintptr_t)obj_unknown, sizeof(unknown_vtable))) {
            memcpy(&unknown_vtable, obj_unknown, sizeof(unknown_vtable));
        }
        if (readable_bytes(unknown_vtable, sizeof(void *) * 3)) {
            memcpy(&release_value,
                   (const void *)(unknown_vtable + sizeof(void *) * 2),
                   sizeof(release_value));
        }
        release_fn release_unknown = (release_fn)release_value;
        if (release_unknown) {
            release_unknown(obj_unknown);
        }
    }
    if (obj_document) {
        uintptr_t document_vtable = 0;
        uintptr_t release_value = 0;
        if (readable_bytes((uintptr_t)obj_document, sizeof(document_vtable))) {
            memcpy(&document_vtable, obj_document, sizeof(document_vtable));
        }
        if (readable_bytes(document_vtable, sizeof(void *) * 3)) {
            memcpy(&release_value,
                   (const void *)(document_vtable + sizeof(void *) * 2),
                   sizeof(release_value));
        }
        release_fn release_document = (release_fn)release_value;
        if (release_document) {
            release_document(obj_document);
        }
    }
}

/* ABI и адрес инициализации проверяются только для закрепленной сборки 8.5.
 * Реальные core::Value, IContext и IPersist используются внутри Designer.
 * Новый сохраняемый CustomForm не вызывает Load. Native StreamOutPersistenceStorage
 * создаётся отдельно и работает с native memory file, без EPF-носителя.
 */
static const Guid IID_Persist = {
    0x45b81b41u,0x9540u,0x11d4u,{
        0x94,0x27,0x00,0x80,0x48,0xda,0x11,0xf9
    }
};
typedef uintptr_t (*query_fn)(void *,const Guid *,void **);
typedef struct PersistProxy {
    void *object;
    void *slots[8];
    method6_fn save,load;
} PersistProxy;
static PersistProxy persist_proxies[4096];
static unsigned persist_count=0;
static const Guid native_context_iid={
    0xfd7b6cc2u,0xdc8eu,0x11d2u,{
        0xb8,0xd0,0x00,0x80,0x48,0xda,0x03,0x35
    }
};
static void *value_context(void *value){
    void *object=*(void **)((char *)value+8),*ctx=0;
    if(!object||((query_fn)(*(void ***)object)[0])(object,&native_context_iid,&ctx)||!ctx)native_failure();
    return ctx;
}
static uint32_t command_count(FILE *f){
    uint32_t n;
    if(fread(&n,4,1,f)!=1||n>100000)native_failure();
    return n;
}
static uint16_t *command_text(FILE *f){
    uint32_t n=command_count(f);
    if(n%2)native_failure();
    uint16_t *s=calloc(1,n+2);
    if(!s||fread(s,1,n,f)!=n)native_failure();
    return s;
}
static void native_event_action(void *target,const uint16_t *event,void *action,void *result,int edit){
    void **v=*(void ***)target;
    static const uint16_t set_action[]={'S','e','t','A','c','t','i','o','n',0};
    static const uint16_t get_action[]={'G','e','t','A','c','t','i','o','n',0};
    int id=native_context_find(target,edit?set_action:get_action,1);
    if(id<0||((int(*)(void*,int))v[10])(target,id)!=(edit?2:1))native_failure();
    void(*text_init)(void*,const uint16_t*)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1EPKDs");
    void(*destroy)(void*)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueD1Ev");
    if(!text_init||!destroy)native_failure();
    _Alignas(16) unsigned char name[32];
    text_init(name,event);
    void *args[]={name,action};
    struct{void **begin,**end,**capacity;} params={args,args+(edit?2:1),args+(edit?2:1)};
    native_trace_function(edit?"SetAction":"GetAction",v[19]);
    ((void(*)(void*,int,void*,void*))v[19])(target,id,result,&params);
    destroy(name);
}
static void read_native_value(FILE *input,void *output,unsigned depth,int *position_value){
    if(depth>32)native_failure();
    uint16_t *kind=command_text(input),*text=command_text(input);
    void(*init)(void *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ev");
    void(*string)(void *,const uint16_t *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1EPKDs");
    void(*boolean)(void *,unsigned char)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Eb");
    void(*integer)(void *,int)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ei");
    void(*number)(void *,double)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ed");
    void(*destroy)(void *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueD1Ev");
    if(!init||!string||!boolean||!integer||!number||!destroy)native_failure();
    if(position_value && (kind[0]!='i'||kind[1]))native_failure();
    if(kind[0]=='u'&&!kind[1]&&!text[0])init(output);
    else if(kind[0]=='t'&&!kind[1]&&!text[0])native_form_type_value(input,output);
    else if(kind[0]=='s'&&!kind[1])string(output,text);
    else if(kind[0]=='b'&&!kind[1]){
        if(!((text[0]=='t'&&text[1]=='r'&&text[2]=='u'&&text[3]=='e'&&!text[4])||(text[0]=='f'&&text[1]=='a'&&text[2]=='l'&&text[3]=='s'&&text[4]=='e'&&!text[5])))native_failure();
        boolean(output,text[0]=='t');
    } else if((kind[0]=='i'||kind[0]=='n')&&!kind[1]){
        char buffer[100]={
            0
        };
        int z=0;
        while(text[z]&&z<99){
            if(text[z]>127)native_failure();
            buffer[z]=text[z];
            z++;
        }
        if(text[z])native_failure();
        char *end=0;
        if(kind[0]=='i'){
            long v=strtol(buffer,&end,10);
            if(!end||end==buffer||*end||v<INT32_MIN||v>INT32_MAX)native_failure();
            integer(output,(int)v);
            if(position_value)*position_value=(int)v;
        } else{
            static locale_t numeric_locale=0;
            if(!numeric_locale)numeric_locale=newlocale(LC_NUMERIC_MASK,"C",0);
            if(!numeric_locale)native_failure();
            double v=strtod_l(buffer,&end,numeric_locale);
            if(!end||end==buffer||*end||!isfinite(v))native_failure();
            number(output,v);
        }
    } else if(kind[0]=='u'&&!kind[1]){
        if(text[0])native_failure();
        init(output);
    } else if((kind[0]=='o'||kind[0]=='d'||kind[0]=='e')&&!kind[1]){
        void(*type_init)(void *,const uint16_t *)=dlsym(RTLD_DEFAULT,"_ZN4core4TypeC1EPKDs");
        void(*type_destroy)(void *)=dlsym(RTLD_DEFAULT,"_ZN4core4TypeD1Ev");
        void(*wrap)(void *,void *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1EPNS_6IValueE");
        if(!type_init||!type_destroy||!wrap)native_failure();
        _Alignas(16) unsigned char type[32];
        type_init(type,text);
        void *typ=*(void **)type;
        void **v=*(void ***)typ;
        void *value=0;
        if(kind[0]=='e'){
            uint16_t *member=command_text(input);
            void *factory=0,*context=0;
            ((void(*)(void **,void *))v[13])(&factory,typ);
            if(!factory||((query_fn)(*(void ***)factory)[0])(factory,&native_context_iid,&context)||!context)native_failure();
            void **cv=*(void ***)context;
            int id=native_context_find(context,member,0);
            if(id<0)native_failure();
            init(output);
            ((void(*)(void *,int,void *))cv[17])(context,id,output);
            ((release_fn)cv[2])(context);
            ((release_fn)(*(void ***)factory)[2])(factory);
            type_destroy(type);
            free(member);
            free(kind);
            free(text);
            return;
        }
        if(kind[0]=='d')((void(*)(void **,void *))v[9])(&value,typ);
        else {
            uint32_t count=command_count(input);
            if(count>64||!((unsigned char(*)(void *,unsigned))v[10])(typ,count))native_failure();
            _Alignas(16) unsigned char args[64][32];
            void *pointers[64];
            for(uint32_t i=0;i<count;i++){
                read_native_value(input,args[i],depth+1,0);
                pointers[i]=args[i];
            }
            struct{
                void **begin,**end,**capacity;
            }
            vec={
                pointers,pointers+count,pointers+count
            };
            ((void(*)(void **,void *,void *))v[11])(&value,typ,&vec);
            for(uint32_t i=0;i<count;i++)destroy(args[i]);
        }
        if(!value)native_failure();
        wrap(output,value);
        ((release_fn)(*(void ***)value)[2])(value);
        type_destroy(type);
    } else{
        fprintf(stderr,"OOF_NATIVE_VALUE unsupported_kind\n");
        native_failure();
    }
    free(kind);
    free(text);
}
/* Геометрия автора задаётся целиком после остальных свойств. Обычные
 * сеттеры времени выполнения ограничивают её панелью и минимумом контрола.
 * Проверенная функция платформы временно включает режим установки позиции,
 * вызывает виртуальный SetRect и сама восстанавливает режим. Память объекта
 * здесь не изменяется напрямую. ABI допускается только для закреплённой 8.5.
 */
static int native_position_axis(const uint16_t *key){
    static const char *names[]={"Left","Top","Width","Height"};
    for(int axis=0;axis<4;axis++){
        unsigned n=0;
        while(key[n]&&names[axis][n]&&key[n]==(unsigned char)names[axis][n])n++;
        if(!key[n]&&!names[axis][n])return axis;
    }
    return -1;
}
static void *native_control_interface(void *context,void **module_base){
    void **v=*(void ***)context;
    Dl_info frame={0};
    if(!dladdr(v[18],&frame)||!frame.dli_fbase||
       (char*)v[18]-(char*)frame.dli_fbase!=0x284b130)native_failure();
    void *wrapper=(char*)context+(intptr_t)v[-2];
    void *common=*(void**)((char*)wrapper+0x80);
    if(!common)native_failure();
    *module_base=frame.dli_fbase;
    return common;
}
static void native_initialize_input_editor(void *context){
    void *frame_base=NULL;
    void *common=native_control_interface(context,&frame_base);
    void **control_table=*(void ***)common;
    if ((char *)control_table[0]-(char *)frame_base!=0x35eddd0 ||
        (intptr_t)control_table[-2]!=-0x118) native_failure();
    char *control=(char *)common+(intptr_t)control_table[-2];
    void *editor=*(void **)(control+0x1c0);
    if (!editor) native_failure();
    void *query=(*(void ***)editor)[0];
    Dl_info richui={0};
    if (!dladdr(query,&richui) || !richui.dli_fbase || !richui.dli_fname ||
        !strstr(richui.dli_fname,"/richui.so") ||
        (char *)query-(char *)richui.dli_fbase!=0x53a710) native_failure();
    void *activate=(char *)richui.dli_fbase+0x51d190;
    native_trace_function("InputField.ActivateEditors",activate);
    ((void(*)(void *))activate)(editor);
}
static void *native_position_control(void *context,long rect[4],void **module_base){
    void *common=native_control_interface(context,module_base);
    char *frame=*module_base;
    void **cv=*(void ***)common;
    void *control=(char*)common+(intptr_t)cv[-2];
    void **control_v=*(void ***)control;
    if((char*)control_v[10]-frame!=0x2dd54a0||
       (char*)control_v[95]-frame!=0x2dd7410)native_failure();
    ((void(*)(long*,void*))control_v[10])(rect,control);
    return control;
}
static int native_text_equal(const uint16_t *left, const uint16_t *right) {
    while (*left && *left == *right) { ++left; ++right; }
    return *left == *right;
}

static void native_page_property(void *target, const uint16_t *name, void *value, int edit) {
    void **table = *(void ***)target;
    const int id = native_context_find(target, name, 0);
    if (id < 0 || !((unsigned char(*)(void *,int))table[edit ? 6 : 5])(target, id)) native_failure();
    ((void(*)(void *,int,void *))table[edit ? 18 : 17])(target, id, value);
}

static void native_collection_call(void *object, const uint16_t *name, void *result, void **args, unsigned count) {
    void **table = *(void ***)object;
    const int id = native_context_find(object, name, 1);
    if (id < 0 || ((int(*)(void *,int))table[10])(object, id) != (int)count) native_failure();
    struct {void **begin, **end, **capacity;} arguments = {args, args+count, args+count};
    ((void(*)(void *,int,void *,void *))table[19])(object, id, result, &arguments);
}

typedef struct { const void *owner, *layout; } NativeSnapshotPlacement;
static const void *snapshot_root_layout(void *persisted);
static NativeSnapshotPlacement snapshot_control_placement(void *context);

static void snapshot_native_form(void *persisted) {
    void(*init)(void *) = dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ev");
    void(*destroy)(void *) = dlsym(RTLD_DEFAULT,"_ZN4core5ValueD1Ev");
    void(*int_init)(void *,int) = dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ei");
    if (!init || !destroy || !int_init) native_failure();
    void *root = NULL;
    if (((query_fn)(*(void ***)persisted)[0])(persisted,&native_context_iid,&root) || !root) native_failure();

    _Alignas(16) unsigned char collection[32], panel_value[32], count_value[32];
    init(collection);
    init(panel_value);
    init(count_value);
    native_page_property(root,u"Controls",collection,0);
    native_page_property(root,u"Panel",panel_value,0);
    void *controls = value_context(collection);
    void *panel = value_context(panel_value);
    void *args[1] = {NULL};
    native_collection_call(controls,u"Count",count_value,args,0);
    const unsigned count = native_snapshot_count(count_value);
    NativeSnapshotPlacement *placements = calloc((size_t)count + 2, sizeof *placements);
    if (!placements) native_failure();
    placements[1].layout = snapshot_root_layout(persisted);
    fprintf(stderr,"OOF_NATIVE_SNAPSHOT_BEGIN controls=%u\n",count);
    native_snapshot_properties(persisted,NULL,0);
    native_snapshot_properties(persisted,panel,1);
    native_snapshot_context(root,0);
    native_snapshot_context(panel,1);
    for (unsigned index = 0; index < count; ++index) {
        _Alignas(16) unsigned char ordinal[32], control_value[32];
        int_init(ordinal,(int)index);
        init(control_value);
        args[0] = ordinal;
        native_collection_call(controls,u"Get",control_value,args,1);
        void *control = value_context(control_value);
        native_snapshot_properties(persisted,control,index+2);
        native_snapshot_context(control,index+2);
        placements[index+2] = snapshot_control_placement(control);
        ((release_fn)(*(void ***)control)[2])(control);
        destroy(control_value);
        destroy(ordinal);
    }
    for (unsigned record = 2; record < count + 2; ++record) {
        unsigned layout = 1;
        while (layout < count + 2 && (!placements[layout].layout || placements[layout].layout != placements[record].owner))
            ++layout;
        if (layout < count + 2) fprintf(stderr,"OOF_NATIVE_SNAPSHOT_OWNER %u %u\n",record,layout);
        else fprintf(stderr,"OOF_NATIVE_SNAPSHOT_OWNER %u unavailable\n",record);
    }
    free(placements);
    fprintf(stderr,"OOF_NATIVE_SNAPSHOT_END controls=%u\n",count);
    ((release_fn)(*(void ***)panel)[2])(panel);
    ((release_fn)(*(void ***)controls)[2])(controls);
    ((release_fn)(*(void ***)root)[2])(root);
    destroy(count_value);
    destroy(panel_value);
    destroy(collection);
}

static void native_panel_page(void *panel, unsigned index, int create, void *value) {
    void(*init)(void *) = dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ev");
    void(*destroy)(void *) = dlsym(RTLD_DEFAULT,"_ZN4core5ValueD1Ev");
    void(*int_init)(void *,int) = dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ei");
    unsigned char(*eq_int)(void *,int) = dlsym(RTLD_DEFAULT,"_ZNK4core12GenericValue6equalsEi");
    if (!init || !destroy || !int_init || !eq_int) native_failure();
    _Alignas(16) unsigned char list[32], count[32], ordinal[32];
    init(list);
    init(count);
    int_init(ordinal, (int)index);
    native_page_property(panel, u"Pages", list, 0);
    void *pages = value_context(list);
    void *args[] = {ordinal};
    native_collection_call(pages, u"Count", count, args, 0);
    if (create && index) {
        if (!eq_int(count, (int)index)) native_failure();
        _Alignas(16) unsigned char unused[4][32];
        void *add[] = {unused[0], unused[1], unused[2], unused[3]};
        for (unsigned i=0; i<4; ++i) init(add[i]);
        native_collection_call(pages, u"Add", value, add, 4);
        for (unsigned i=0; i<4; ++i) destroy(add[i]);
    } else {
        if (create && !eq_int(count, 1)) native_failure();
        native_collection_call(pages, u"Get", value, args, 1);
    }
    ((release_fn)(*(void ***)pages)[2])(pages);
    destroy(ordinal);
    destroy(count);
    destroy(list);
}

typedef struct { long x, y; } NativePoint;
typedef struct { void *window, *layouter; } NativePanelWindow;
static NativePanelWindow read_native_panel_window(void *panel, char *frame) {
    const Guid *iid = (const Guid *)(frame + 0x91e720);
    void *window = NULL;
    if (!panel || ((query_fn)(*(void ***)panel)[0])(panel, iid, &window) || !window) return (NativePanelWindow){0};
    void **v = *(void ***)window;
    native_trace_function("Panel.Window",v[7]);
    void *layouter = window;
    // IWindow вложенной панели делегирует геометрию своему Layouter.
    if (v[7] == frame + 0x2ddb570 && (intptr_t)v[-2] == -0x68) {
        layouter = *(void **)((char *)window+0x160);
        if (layouter) v = *(void ***)layouter;
    }
    if (!layouter || v[7] != frame + 0x3597740 || (intptr_t)v[-2] != -0x428) {
        ((release_fn)(*(void ***)window)[2])(window);
        return (NativePanelWindow){0};
    }
    return (NativePanelWindow){window, (char *)layouter + (intptr_t)v[-2]};
}

static NativePanelWindow native_panel_window(void *panel, char *frame) {
    const NativePanelWindow window = read_native_panel_window(panel, frame);
    if (!window.layouter) native_failure();
    return window;
}

static const void *snapshot_panel_layout(void *panel, char *frame) {
    const NativePanelWindow window = read_native_panel_window(panel, frame);
    if (window.window) ((release_fn)(*(void ***)window.window)[2])(window.window);
    return window.layouter;
}

static const void *snapshot_root_layout(void *persisted) {
    void **table = *(void ***)persisted;
    Dl_info frame = {0};
    if (!dladdr(table[0], &frame) || !frame.dli_fbase) return NULL;
    void *form = (char *)persisted + (intptr_t)table[-2];
    void *panel = ((void *(*)(void *))(*(void ***)form)[12])(form);
    return snapshot_panel_layout(panel, frame.dli_fbase);
}

static NativeSnapshotPlacement snapshot_control_placement(void *context) {
    void *frame = NULL;
    void *common = native_control_interface(context, &frame);
    void *control = (char *)common + (intptr_t)(*(void ***)common)[-2];
    void **table = *(void ***)control;
    NativeSnapshotPlacement result = {0};
    // Виртуальный метод LayouterItem возвращает компоновщик владельца.
    if (table[16] == (char *)frame + 0x2dd56e0)
        result.owner = ((const void *(*)(void *))table[16])(control);
    if (native_context_find(context, u"Pages", 0) >= 0)
        result.layout = snapshot_panel_layout(common, frame);
    return result;
}

static void native_page_rectangle(void *panel, char *frame, unsigned index, const int coordinates[6], int edit) {
    const NativePanelWindow panel_window = native_panel_window(panel, frame);
    void *content = panel_window.layouter;
    const NativePoint start = {coordinates[0], coordinates[1]};
    const NativePoint end = {start.x + coordinates[2], start.y + coordinates[3]};
    const NativePoint margin = {-(long)coordinates[4], -(long)coordinates[5]};
    if (coordinates[2]<0 || coordinates[3]<0 || end.x>INT32_MAX || end.y>INT32_MAX ||
        margin.x>INT32_MAX || margin.y>INT32_MAX) native_failure();
    typedef NativePoint (*read_point)(void *, unsigned);
    typedef void (*write_point)(void *, unsigned, const NativePoint *);
    if (edit) {
        ((write_point)(frame+0x359def0))(content,index,&start);
        ((write_point)(frame+0x359dd30))(content,index,&margin);
        ((write_point)(frame+0x359dfe0))(content,index,&end);
    }
    const NativePoint a = ((read_point)(frame+0x359de90))(content,index);
    const NativePoint b = ((read_point)(frame+0x359df70))(content,index);
    const NativePoint m = ((read_point)(frame+0x359de20))(content,index);
    ((release_fn)(*(void ***)panel_window.window)[2])(panel_window.window);
    if (a.x!=start.x || a.y!=start.y || b.x!=end.x || b.y!=end.y || m.x!=margin.x || m.y!=margin.y) {
        fprintf(stderr,"OOF_NATIVE_PAGE geometry_mismatch index=%u mode=%s\n",index,edit?"build":"cold");
        native_failure();
    }
}

typedef struct {
    void *owner, *panel, *page;
    char *frame;
    unsigned index;
    int coordinates[6];
    unsigned char visible, enabled;
} NativePagePlacement;
typedef struct {
    NativePagePlacement *pages;
    unsigned count;
    int explicit_root_pages;
} NativePagePlacements;

static void build_native_xml(void *self,int edit,NativePagePlacements *layout){
    const char *path=getenv("OOF_NATIVE_COMMANDS");
    if(!path)return;
    FILE *f=fopen(path,"rb");
    if(!f)native_failure();
    void(*init)(void *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ev");
    void(*text_init)(void *,const uint16_t *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1EPKDs");
    void(*bool_init)(void *,unsigned char)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Eb");
    void(*int_init)(void *,int)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Ei");
    void(*destroy)(void *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueD1Ev");
    void(*type_init)(void *,const uint16_t *)=dlsym(RTLD_DEFAULT,"_ZN4core4TypeC1EPKDs");
    void *(*type_value)(void *)=dlsym(RTLD_DEFAULT,"_ZNK4core4Type13getITypeValueEv");
    void(*object_init)(void *,void *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1EPNS_6IValueE");
    void(*type_destroy)(void *)=dlsym(RTLD_DEFAULT,"_ZN4core4TypeD1Ev");
    unsigned char(*eq_int)(void *,int)=dlsym(RTLD_DEFAULT,"_ZNK4core12GenericValue6equalsEi");
    if(!init||!text_init||!bool_init||!int_init||!destroy||!type_init||!type_value||!object_init||!type_destroy||!eq_int)native_failure();
    void *root=0;
    if(((query_fn)(*(void ***)self)[0])(self,&native_context_iid,&root)||!root)native_failure();
    void **rv=*(void ***)root;
    Dl_info native_module={0};
    if(!dladdr(rv[17],&native_module)||!native_module.dli_fbase)native_failure();
    void **persist_v=*(void ***)self;
    void *complete_form=(char*)self+(intptr_t)persist_v[-2];
    native_form_attributes(f,complete_form,native_module.dli_fbase,edit);
    _Alignas(16) unsigned char collection[32];
    init(collection);
    ((void(*)(void *,int,void *))rv[17])(root,0,collection);
    void *controls=value_context(collection);
    void **cv=*(void ***)controls;
    uint32_t count=command_count(f),properties=0,control_count=0,pages=0;
    if(count<2)native_failure();
    for(uint32_t r=0;r<count;r++){
        uint16_t *typ=command_text(f),*name=command_text(f),*owner=command_text(f);
        uint32_t page_number=command_count(f);
        uint32_t np=command_count(f);
        void *target=root;
        void *panel=NULL;
        _Alignas(16) unsigned char result[32],panel_value[32];
        init(result);
        init(panel_value);
        const int page_record=native_text_equal(typ,u"@Page");
        if (page_record || (typ[0] && typ[0]!='@' && edit)) {
            if (owner[0]) {
                _Alignas(16) unsigned char owner_name[32];
                text_init(owner_name,owner);
                void *args[]={owner_name};
                native_collection_call(controls,u"Find",panel_value,args,1);
                destroy(owner_name);
            } else {
                ((void(*)(void *,int,void *))rv[17])(root,1,panel_value);
            }
            panel=value_context(panel_value);
        }
        if(page_record){
            if (!page_number) native_failure();
            native_panel_page(panel,page_number-1,edit,result);
            target=value_context(result);
            if (edit && !owner[0]) layout->explicit_root_pages=1;
            ++pages;
            _Alignas(16) unsigned char page_name[32];
            if (edit) text_init(page_name,name); else init(page_name);
            native_page_property(target,u"Name",page_name,edit);
            unsigned char(*equals_text)(void *,const uint16_t *)=dlsym(RTLD_DEFAULT,"_ZNK4core12GenericValue6equalsEPKDs");
            if (!edit && (!equals_text || !equals_text(page_name,name))) native_failure();
            destroy(page_name);
        } else if(typ[0]=='@'){
            ((void(*)(void *,int,void *))rv[17])(root,1,result);
            target=value_context(result);
        } else if(typ[0]){
            ++control_count;
            _Alignas(16) unsigned char type[32],args[4][32];
            for(int a=0;a<4;a++)init(args[a]);
            if(edit){
                destroy(args[0]);
                type_init(type,typ);
                object_init(args[0],type_value(type));
                destroy(args[1]);
                text_init(args[1],name);
                destroy(args[2]);
                bool_init(args[2],1);
                if (page_number) {
                    _Alignas(16) unsigned char page_value[32];
                    init(page_value);
                    native_panel_page(panel,page_number-1,0,page_value);
                    native_page_property(panel,u"CurrentPage",page_value,1);
                    destroy(page_value);
                }
                destroy(args[3]);
                object_init(args[3],*(void **)(panel_value+8));
            } else {
                destroy(args[0]);
                text_init(args[0],name);
            }
            void *argp[]={
                args[0],args[1],args[2],args[3]
            };
            int n=edit?4:1;
            struct{
                void **begin,**end,**capacity;
            }
            vec={
                argp,argp+n,argp+n
            };
            native_trace_function(edit?"Controls.Add":"Controls.Find",cv[19]);
            ((void(*)(void *,int,void *,void *))cv[19])(controls,edit?1:5,result,&vec);
            target=value_context(result);
            for(int a=0;a<4;a++)destroy(args[a]);
            if(edit)type_destroy(type);
        }
        void **tv=*(void ***)target;
        void *position_control=0,*position_module=0;
        long rect[4];
        int page_coordinates[6]={0};
        unsigned page_dimensions=0;
        unsigned char page_visible=1,page_enabled=1;
        for(uint32_t q=0;q<np;q++){
            uint16_t *key=command_text(f);
            if (page_record && key[0]=='@') {
                int index=native_position_axis(key+1);
                if (index<0) index=native_text_equal(key,u"@RightOffset")?4:native_text_equal(key,u"@BottomOffset")?5:-1;
                if (index<0 || (page_dimensions & (1U<<index))) native_failure();
                _Alignas(16) unsigned char value[32];
                read_native_value(f,value,0,&page_coordinates[index]);
                destroy(value);
                page_dimensions|=1U<<index;
                free(key);
                ++properties;
                continue;
            }
            static const uint16_t authoring_prefix[]={'@','A','u','t','h','o','r',':'};
            unsigned authoring=0;
            while(authoring<sizeof authoring_prefix/sizeof *authoring_prefix && key[authoring]==authoring_prefix[authoring])authoring++;
            if(authoring==sizeof authoring_prefix/sizeof *authoring_prefix){
                _Alignas(16) unsigned char value[32];
                read_native_value(f,value,0,0);
                native_form_authoring_property(self,r==0?NULL:target,key+authoring,value,edit);
                destroy(value);
                free(key);
                properties++;
                continue;
            }
            static const uint16_t event_prefix[]={'@','E','v','e','n','t',':',0};
            unsigned prefix=0;
            while(key[prefix]&&event_prefix[prefix]&&key[prefix]==event_prefix[prefix])prefix++;
            int event=prefix==7;
            int id=event?-1:native_context_find(target,key,0);
            if(!event&&(id<0||!((unsigned char(*)(void *,int))tv[5])(target,id))){
                fprintf(stderr,"OOF_NATIVE_XML unsupported record=%u property=%u\n",r,q);
                native_failure();
            }
            _Alignas(16) unsigned char value[32],actual[32];
            int axis=edit&&r>1&&!event?native_position_axis(key):-1;
            int coordinate=0;
            read_native_value(f,value,0,axis>=0?&coordinate:0);
            if (edit && page_record && (native_text_equal(key,u"Visible") || native_text_equal(key,u"Enabled"))) {
                unsigned char(*eq_bool)(void *,unsigned char)=dlsym(RTLD_DEFAULT,"_ZNK4core12GenericValue6equalsEb");
                if (!eq_bool || (!eq_bool(value,1) && !eq_bool(value,0))) native_failure();
                if (native_text_equal(key,u"Visible")) page_visible=eq_bool(value,1);
                else page_enabled=eq_bool(value,1);
                destroy(value);
                free(key);
                ++properties;
                continue;
            }
            if(axis>=0){
                if(!position_control)position_control=native_position_control(target,rect,&position_module);
                if(axis<2){
                    rect[axis+2]+=coordinate-rect[axis];
                    rect[axis]=coordinate;
                }else rect[axis]=rect[axis-2]+coordinate;
            }else if(edit&&!event&&((unsigned char(*)(void *,int))tv[6])(target,id)){
                native_trace_function("IContext.SetPropVal",tv[18]);
                ((void(*)(void *,int,const void *))tv[18])(target,id,value);
            }
            init(actual);
            // Неизменяемое производное свойство является проверяемым ограничением XML.
            int verify_value=!edit||(!event&&axis<0&&!((unsigned char(*)(void *,int))tv[6])(target,id));
            if(event)native_event_action(target,key+7,value,actual,edit);
            else if(verify_value){
                native_trace_function("IContext.GetPropVal",tv[17]);
                ((void(*)(void *,int,void *))tv[17])(target,id,actual);
            }
            unsigned char(*equals)(void *,void *)=dlsym(RTLD_DEFAULT,"_ZNK4core5Value8equalsToERKNS_12GenericValueE");
            if(!equals||(verify_value&&!equals(actual,value))){
                fprintf(stderr,"OOF_NATIVE_XML mismatch record=%u property=%u\n",r,q);
                native_failure();
            }
            destroy(actual);
            destroy(value);
            free(key);
            properties++;
        }
        if(position_control){
            ((void(*)(void*,const long*))((char*)position_module+0x2dd7530))(position_control,rect);
        }
        if(edit&&native_text_equal(typ,u"TextBox"))native_initialize_input_editor(target);
        if (page_record) {
            if (page_dimensions!=63) native_failure();
            void *page_panel;
            void *page_module=native_module.dli_fbase;
            if (owner[0]) {
                page_panel=native_control_interface(panel,&page_module);
            } else {
                page_panel=((void *(*)(void *))(*(void ***)complete_form)[12])(complete_form);
            }
            if (edit) {
                if (!layout->pages) {
                    layout->pages=calloc(count,sizeof *layout->pages);
                    if (!layout->pages) native_failure();
                }
                NativePagePlacement *placement=&layout->pages[layout->count++];
                *placement=(NativePagePlacement){.owner=panel,.panel=page_panel,.page=target,.frame=page_module,
                    .index=page_number-1,.visible=page_visible,.enabled=page_enabled};
                memcpy(placement->coordinates,page_coordinates,sizeof placement->coordinates);
                panel=NULL;
                target=root;
            } else {
                native_page_rectangle(page_panel,page_module,page_number-1,page_coordinates,0);
            }
        }
        if(target!=root)((release_fn)tv[2])(target);
        if(panel)((release_fn)(*(void ***)panel)[2])(panel);
        destroy(result);
        destroy(panel_value);
        free(typ);
        free(name);
        free(owner);
    }
    if(fgetc(f)!=EOF)native_failure();
    fclose(f);
    _Alignas(16) unsigned char total[32];
    init(total);
    void *unused=0;
    struct{
        void **b,**e,**c;
    }
    empty={
        &unused,&unused,&unused
    };
    ((void(*)(void *,int,void *,void *))cv[19])(controls,0,total,&empty);
    if(!eq_int(total,control_count))native_failure();
    destroy(total);
    ((release_fn)cv[2])(controls);
    destroy(collection);
    ((release_fn)rv[2])(root);
    fprintf(stderr,"OOF_NATIVE_XML mode=%s objects=%u properties=%u controls=%u pages=%u %s=yes\n",edit?"build":"cold",count,properties,control_count,pages,edit?"applied":"verified");
}
static void verify_native_xml(void *self) {
    build_native_xml(self,0,NULL);
}
static uintptr_t persist_call(int is_load,void *self,uintptr_t a,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e) {
    PersistProxy *p=0;
    for(unsigned i=0;i<persist_count;i++) if(persist_proxies[i].object==self && *(void ***)self==persist_proxies[i].slots+2){
        p=&persist_proxies[i];
        break;
    }
    if(!p){
        fprintf(stderr,"OOF_PERSIST_PROXY_MISSING\n");
        native_failure();
    }
    uintptr_t result;
    native_trace_function(is_load?"IPersist.Load":"IPersist.Save",(const void *)(is_load?p->load:p->save));
    result=(is_load?p->load:p->save)(self,a,b,c,d,e);
    if(is_load && read_authoring_root &&
       native_try(snapshot_authoring_graph ? snapshot_native_form : native_read_authoring_root,self))_exit(1);
    if(is_load && getenv("OOF_NATIVE_COLD") && native_try(verify_native_xml,self))_exit(1);
    return result;
}
static uintptr_t persist_save(void *s,uintptr_t a,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e){
    return persist_call(0,s,a,b,c,d,e);
}
static uintptr_t persist_load(void *s,uintptr_t a,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e){
    return persist_call(1,s,a,b,c,d,e);
}
static void install_persist(void *object) {
    if(!object)return;
    if(persist_count>=sizeof(persist_proxies)/sizeof(persist_proxies[0])){
        fprintf(stderr,"OOF_PERSIST_PROXY_LIMIT\n");
        native_failure();
    }
    refresh_readable_ranges();
    void **vt=*(void ***)object;
    void *p=0;
    uintptr_t hr=((query_fn)vt[0])(object,&IID_Persist,&p);
    if(hr || !p){
        fprintf(stderr,"OOF_PERSIST_QI_FAILED hr=%lu\n",(unsigned long)hr);
        return;
    }
    vt=*(void ***)p;
    PersistProxy *proxy=&persist_proxies[persist_count++];
    proxy->object=p;
    memcpy(proxy->slots,vt-2,sizeof proxy->slots);
    proxy->save=(method6_fn)vt[4];
    proxy->load=(method6_fn)vt[5];
    proxy->slots[6]=(void *)persist_save;
    proxy->slots[7]=(void *)persist_load;
    *(void ***)p=proxy->slots+2;
    fprintf(stderr,"OOF_PERSIST_INSTALLED ordinal=%u\n",persist_count);
    Dl_info di={
        0
    };
    if(dladdr((void *)proxy->load,&di)&&di.dli_fbase)
    fprintf(stderr,"OOF_NATIVE_PERSIST_BODY load=0x%lx save=0x%lx\n",(unsigned long)((uintptr_t)proxy->load-(uintptr_t)di.dli_fbase),(unsigned long)((uintptr_t)proxy->save-(uintptr_t)di.dli_fbase));
    ((release_fn)vt[2])(p);
}
static void position_native_default_page(void *form, char *frame) {
    typedef struct { long x, y; } Point;
    typedef Point (*read_point_fn)(void *, int);
    typedef void (*set_point_fn)(void *, int, const Point *);
    void **form_v = *(void ***)form;
    void *panel = ((void *(*)(void *))form_v[12])(form);
    const NativePanelWindow panel_window = native_panel_window(panel, frame);
    void **window_v = *(void ***)panel_window.window;

    // У новой формы Designer границы страницы еще не рассчитаны.
    // Используем размер формы и поля по умолчанию из самого объекта.
    void *content = panel_window.layouter;
    const Point size = ((read_point_fn)form_v[44])(form, 0);
    const Point start = ((read_point_fn)(frame + 0x359de90))(content, 0);
    const Point margin = ((read_point_fn)(frame + 0x359de20))(content, 0);
    const Point end = {size.x - margin.x, size.y - margin.y};
    int positioned = end.x >= start.x && end.x <= INT32_MAX &&
                     end.y >= start.y && end.y <= INT32_MAX;
    if (positioned) {
        ((set_point_fn)(frame + 0x359dfe0))(content, 0, &end);
        const Point saved = ((read_point_fn)(frame + 0x359df70))(content, 0);
        positioned = saved.x == end.x && saved.y == end.y;
    }
    ((release_fn)window_v[2])(panel_window.window);
    if (!positioned) {
        fprintf(stderr, "OOF_NATIVE_ROOT_PAGE invalid_extent\n");
        native_failure();
    }
    fprintf(stderr, "OOF_NATIVE_ROOT_PAGE positioned=yes\n");
}

static int standalone_completed=0;
static void native_supply_core_types(void *form,char *frame){
    static const Guid type_provider_iid={
        0x936effde,0x1f59,0x4498,{0x81,0x6f,0x8d,0x49,0x5e,0x20,0x58,0x38}
    };
    void *richui=dlopen("richui.so",RTLD_NOW|RTLD_NOLOAD);
    if(!richui)native_failure();
    struct link_map *map=NULL;
    const int lookup=dlinfo(richui,RTLD_DI_LINKMAP,&map);
    uintptr_t base=lookup==0&&map?map->l_addr:0;
    dlclose(richui);
    if(!base)native_failure();
    void *provider=NULL;
    void *create=(void *)(base+0x4b9a20);
    native_trace_function("CoreTypesInfoProviderUI.Create",create);
    if(((uintptr_t(*)(void *,const Guid *,void **))create)(NULL,&type_provider_iid,&provider)||!provider)
        native_failure();
    // Форма передает этот контекст контролам при их добавлении.
    void *set_context=frame+0x286a530;
    native_trace_function("CustomForm.SetContext",set_context);
    ((void(*)(void *,void *,const Guid *))set_context)(form,provider,&type_provider_iid);
    ((release_fn)(*(void ***)provider)[2])(provider);
}
static void standalone_action(void *unused){
    (void)unused;
    if(!getenv("OOF_NATIVE_OUTPUT"))return;
    void *fresh=0;
    uintptr_t hr=((create_instance_fn)formdocument_factory_original_create_ptr)(native_customform_factory,0,&IID_Persist,&fresh);
    if(hr)fprintf(stderr,"OOF_STANDALONE create_failed hr=%lu\n",(unsigned long)hr);
    if(hr||!fresh)native_failure();
    void **fv=*(void ***)fresh;
    void *root=(char *)fresh+(intptr_t)fv[-2];
    Dl_info module={
        0
    };
    if(!dladdr(fv[5],&module)||!module.dli_fbase||(uintptr_t)fv[5]-(uintptr_t)module.dli_fbase!=0x28b7480)native_failure();
    static const Guid panel_type={
        0x09ccdc77,0xea1a,0x4a6d,{
            0xab,0x1c,0x34,0x35,0xea,0xda,0x24,0x33
        }
    };
    unsigned char ok=((unsigned char(*)(void *,const Guid *))((char *)module.dli_fbase+0x34833c0))(root,&panel_type);
    if(!ok){
        fprintf(stderr,"OOF_STANDALONE not_ready\n");
        ((release_fn)fv[2])(fresh);
        native_failure();
    }
    fprintf(stderr,"OOF_STANDALONE initialized=%u\n",ok);
    native_supply_core_types(root,(char *)module.dli_fbase);
    NativePagePlacements layout={0};
    build_native_xml(fresh,1,&layout);
    if (!layout.explicit_root_pages) position_native_default_page(root, (char *)module.dli_fbase);
    // Подключение редактора меняет контекст модуля. Значения задаются до него.
    if(!native_authoring_factory||!native_authoring_create)native_failure();
    void *authoring=0,*iform=0,*document_form=0,*writer=0;
    static const Guid iid_form={0xd7f21e7f,0xc920,0x417b,{0x94,0x8b,0xd8,0x84,0xec,0xca,0x5f,0x40}};
    if(((create_instance_fn)native_authoring_create)(native_authoring_factory,0,&IID_IFormDocument,&authoring)||!authoring||
       ((query_fn)fv[0])(fresh,&iid_form,&iform)||!iform)native_failure();
    void **av=*(void ***)authoring;
    native_trace_function("FormDocument.Attach",av[3]);
    ((void(*)(void*,void*))av[3])(authoring,iform);
    ((void(*)(void**,void*))av[4])(&document_form,authoring);
    if(document_form!=iform||((query_fn)(*(void ***)document_form)[0])(document_form,&IID_Persist,&writer)||!writer)native_failure();
    ((release_fn)(*(void ***)document_form)[2])(document_form);
    ((release_fn)(*(void ***)iform)[2])(iform);
    if (layout.count) {
        void(*bool_init)(void *,unsigned char)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueC1Eb");
        void(*destroy)(void *)=dlsym(RTLD_DEFAULT,"_ZN4core5ValueD1Ev");
        if (!bool_init || !destroy) native_failure();
        // До завершения размещения дочерних элементов все страницы доступны для выбора.
        for (unsigned i=0;i<layout.count;++i) {
            const NativePagePlacement *page=&layout.pages[i];
            _Alignas(16) unsigned char visible[32], enabled[32];
            bool_init(visible,page->visible);
            bool_init(enabled,page->enabled);
            native_page_property(page->page,u"Visible",visible,1);
            native_page_property(page->page,u"Enabled",enabled,1);
            destroy(enabled);
            destroy(visible);
            ((release_fn)(*(void ***)page->page)[2])(page->page);
        }
    }
    // Добавление элемента и привязка редактора могут пересчитать границы страницы.
    for (unsigned i=0;i<layout.count;++i) {
        const NativePagePlacement *page=&layout.pages[i];
        native_page_rectangle(page->panel,page->frame,page->index,page->coordinates,1);
        ((release_fn)(*(void ***)page->owner)[2])(page->owner);
    }
    free(layout.pages);
    void **writer_v=*(void ***)writer;
    fprintf(stderr,"OOF_NATIVE_AUTHORING attached=yes same_form=yes source_bin=no\n");
    void *create_mem_symbol=dlsym(RTLD_DEFAULT,"_ZN4core18create_memory_fileEm");
    Dl_info core={
        0
    };
    if(!create_mem_symbol||!dladdr(create_mem_symbol,&core)||!core.dli_fbase)native_failure();
    void *file=0;
    ((void(*)(void **,size_t))create_mem_symbol)(&file,0);
    if(!file)native_failure();
    static const Guid iid_out={
        0x24865123,0xab36,0x11d4,{
            0xb9,0xa4,0x00,0x80,0x48,0xda,0x03,0x34
        }
    };
    static const Guid iid_init={
        0x86eb9cd0,0xffa0,0x4e4c,{
            0x81,0x34,0x05,0xdc,0xf5,0x7c,0x25,0x3c
        }
    };
    void *storage=0,*initializer=0;
    uintptr_t storage_hr=((uintptr_t(*)(void *,const Guid *,void **))((char *)core.dli_fbase+0x858da0))(0,&iid_out,&storage);
    if(storage_hr||!storage||((query_fn)(*(void ***)storage)[0])(storage,&iid_init,&initializer)||!initializer)native_failure();
    ((void(*)(void *,void *))(*(void ***)initializer)[3])(initializer,file);
    fprintf(stderr,"OOF_STANDALONE before_native_storage_save\n");
    native_trace_function("IPersist.Save",writer_v[4]);
    ((method6_fn)writer_v[4])(writer,(uintptr_t)storage,0,0,0,0);
    fprintf(stderr,"OOF_STANDALONE after_native_storage_save\n");
    ((release_fn)(*(void ***)initializer)[2])(initializer);
    ((release_fn)(*(void ***)storage)[2])(storage);
    void **file_vt=*(void ***)file;
    ((uint64_t(*)(void *,int64_t,int))file_vt[7])(file,0,1);
    FILE *output=fopen(getenv("OOF_NATIVE_OUTPUT"),"wb");
    if(!output)native_failure();
    unsigned char buffer[16384];
    size_t total=0;
    for(;;){
        size_t count=((size_t(*)(void *,void *,size_t))file_vt[4])(file,buffer,sizeof buffer);
        if(!count)break;
        total+=count;
        if(total>64*1024*1024||count>sizeof buffer||fwrite(buffer,1,count,output)!=count)native_failure();
    }
    if(!total)native_failure();
    fclose(output);
    ((release_fn)file_vt[2])(file);
    ((release_fn)writer_v[2])(writer);
    ((release_fn)av[2])(authoring);
    ((release_fn)fv[2])(fresh);
    fprintf(stderr,"OOF_STANDALONE native_storage_bytes=%zu\n",total);
    standalone_completed=1;
    fprintf(stderr,"OOF_STANDALONE saved=yes source_bin=no\n");
}
static void standalone_save(void) {
    if (standalone_completed) return;
    const int failed = native_try(standalone_action, 0);
    standalone_completed = 1;
    if (failed) _exit(1);
}

static uintptr_t hook_formdocument_create(void *factory, void *outer, const Guid *iid, void **out) {
    create_instance_fn original_create = (create_instance_fn)formdocument_factory_original_create_ptr;
    uintptr_t hr = original_create
                       ? original_create(factory, outer, iid, out)
                       : 0xffffffffu;
    if(hr==0 && (getenv("OOF_NATIVE_COMMANDS") || read_authoring_root))install_persist(out?*out:0);
    char iid_buf[64];
    char buf[1400];
    guid_text((uintptr_t)iid, iid_buf, sizeof(iid_buf));
    void *obj = out ? *out : 0;
    char rtti[256];
    const char *owner = "<unknown>";
    uintptr_t typeinfo = 0;
    object_rtti(obj, rtti, sizeof(rtti), &typeinfo, &owner);
    int n = snprintf(buf, sizeof(buf),
                     "OOF_FORMDOCUMENT_FACTORY_CREATE factory=%p outer=%p iid=%s hr=0x%lx out=%p obj=%p typeinfo=%p rtti=%s owner=%s\n",
                     factory, outer, iid_buf, (unsigned long)hr, out, obj,
                     (void *)typeinfo, rtti[0] ? rtti : "<unavailable>", owner);
    if (n > 0) {
        write(2, buf, (size_t)n);
    }
    return hr;
}

static void install_formdocument_factory_proxy(uintptr_t class_guid, uintptr_t factory_value) {
    static const Guid authoring_class={0xa3f2959b,0x9763,0x43d6,{0x90,0x9d,0x1a,0x37,0xc1,0x7d,0x3d,0x48}};
    if(getenv("OOF_NATIVE_COMMANDS")&&readable_bytes(class_guid,sizeof(Guid))&&
       !memcmp((void*)class_guid,&authoring_class,sizeof(Guid))&&factory_value){
        native_authoring_factory=(void*)factory_value;
        native_authoring_create=(*(void ***)factory_value)[3];
    }
    if (!proxy_formdocument_factory || !is_formdocument_guid(class_guid) || !factory_value) {
        return;
    }
    if(getenv("OOF_NATIVE_COMMANDS"))native_customform_factory=(void *)factory_value;
    uintptr_t vtable_value = 0;
    if (!readable_bytes(factory_value, sizeof(vtable_value))) {
        return;
    }
    memcpy(&vtable_value, (const void *)factory_value, sizeof(vtable_value));
    if (vtable_value < sizeof(void *) * 2 ||
        !readable_bytes(vtable_value - sizeof(void *) * 2, sizeof(void *) * 7)) {
        return;
    }
    void **vptr = (void **)vtable_value;
    if (!formdocument_factory_original_vtable) {
        formdocument_factory_original_vtable = vptr;
        memcpy(formdocument_factory_vtable_proxy, vptr - 2, sizeof(formdocument_factory_vtable_proxy));
        memcpy(&formdocument_factory_original_create_ptr,
               (const void *)(vtable_value + sizeof(void *) * 3), sizeof(void *));
        formdocument_factory_vtable_proxy[5] = (void *)&hook_formdocument_create;
    }
    void **proxy_vtable = &formdocument_factory_vtable_proxy[2];
    memcpy((void *)factory_value, &proxy_vtable, sizeof(proxy_vtable));
    char buf[700];
    int n = snprintf(buf, sizeof(buf),
                     "OOF_FORMDOCUMENT_FACTORY_PROXY_INSTALLED factory=%p original_vtable=%p create=%p\n",
                     (void *)factory_value, vptr, formdocument_factory_original_create_ptr);
    if (n > 0) {
        write(2, buf, (size_t)n);
    }
}

static void log_method(const char *slot, void *self, uintptr_t a, uintptr_t b,
                       uintptr_t c, uintptr_t d, uintptr_t e) {
    char a_ascii[128];
    char b_ascii[128];
    char c_ascii[128];
    char a_guid[64];
    char b_guid[64];
    char c_guid[64];
    void *b_vptr = readable_bytes(b, sizeof(void *)) ? *(void **)b : 0;
    void *d_vptr = readable_bytes(d, sizeof(void *)) ? *(void **)d : 0;
    void *b_m0 = readable_bytes((uintptr_t)b_vptr, sizeof(void *) * 5) ? ((void **)b_vptr)[0] : 0;
    void *b_m1 = readable_bytes((uintptr_t)b_vptr, sizeof(void *) * 5) ? ((void **)b_vptr)[1] : 0;
    void *b_m2 = readable_bytes((uintptr_t)b_vptr, sizeof(void *) * 5) ? ((void **)b_vptr)[2] : 0;
    void *b_m3 = readable_bytes((uintptr_t)b_vptr, sizeof(void *) * 5) ? ((void **)b_vptr)[3] : 0;
    void *b_m4 = readable_bytes((uintptr_t)b_vptr, sizeof(void *) * 5) ? ((void **)b_vptr)[4] : 0;
    read_ascii(a, a_ascii, sizeof(a_ascii));
    read_ascii(b, b_ascii, sizeof(b_ascii));
    read_ascii(c, c_ascii, sizeof(c_ascii));
    guid_text(a, a_guid, sizeof(a_guid));
    guid_text(b, b_guid, sizeof(b_guid));
    guid_text(c, c_guid, sizeof(c_guid));

    char buf[1800];
    int n = snprintf(buf, sizeof(buf),
                     "OOF_REGISTRAR_%s self=%p a=0x%lx b=0x%lx c=0x%lx d=0x%lx e=0x%lx a_obj=%s b_obj=%s c_obj=%s d_obj=%s a_ascii=%s b_ascii=%s c_ascii=%s a_guid=%s b_guid=%s c_guid=%s b_vptr=%p b_vobj=%s b_m0=%p b_m0obj=%s b_m1=%p b_m2=%p b_m3=%p b_m3obj=%s b_m4=%p d_vptr=%p d_vobj=%s\n",
                     slot, self, (unsigned long)a, (unsigned long)b,
                     (unsigned long)c, (unsigned long)d, (unsigned long)e,
                     obj_name_for((void *)a), obj_name_for((void *)b),
                     obj_name_for((void *)c), obj_name_for((void *)d),
                     a_ascii, b_ascii, c_ascii, a_guid, b_guid, c_guid,
                     b_vptr, obj_name_for(b_vptr), b_m0, obj_name_for(b_m0),
                     b_m1, b_m2, b_m3, obj_name_for(b_m3), b_m4,
                     d_vptr, obj_name_for(d_vptr));
    if (n > 0) {
        write(2, buf, (size_t)n);
    }
}

static uintptr_t hook_060(void *self, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e) {
    if (inside_dsgnfrm) {
        if(!getenv("OOF_NATIVE_COMMANDS"))log_method("060", self, a, b, c, d, e);
    }
    uintptr_t result = orig_060 ? orig_060(self, a, b, c, d, e) : 0;
    if (inside_dsgnfrm) {
        if(!getenv("OOF_NATIVE_COMMANDS"))log_factory_rtti(a, b);
        install_formdocument_factory_proxy(a, b);
        try_create_formdocument(a, b);
    }
    return result;
}

static uintptr_t hook_070(void *self, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e) {
    if (inside_dsgnfrm) {
        if(!getenv("OOF_NATIVE_COMMANDS"))log_method("070", self, a, b, c, d, e);
    }
    return orig_070 ? orig_070(self, a, b, c, d, e) : 0;
}

static uintptr_t hook_080(void *self, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e) {
    if (inside_dsgnfrm) {
        if(!getenv("OOF_NATIVE_COMMANDS"))log_method("080", self, a, b, c, d, e);
    }
    return orig_080 ? orig_080(self, a, b, c, d, e) : 0;
}

static int module_is_dsgnfrm(void *module) {
    if (!module) {
        return 0;
    }
    void *vptr = *(void **)module;
    const char *obj = obj_name_for(vptr);
    return strstr(obj,"dsgnfrm.so") || ((getenv("OOF_NATIVE_COMMANDS") || read_authoring_root) && strstr(obj,"frame.so"));
}

void oof_register_all(void *self, void *process, void *registrar)
    __asm__("_ZN4core11SCOM_Module11registerAllEPNS_12SCOM_ProcessEPNS_19SCOM_ClassRegistrarE");

void oof_register_all(void *self, void *process, void *registrar) {
    register_all_fn fn = real_register_all();
    if (!fn) {
        return;
    }
    if (!module_is_dsgnfrm(self) || !registrar) {
        fn(self, process, registrar);
        if(self){const char *owner=obj_name_for(*(void **)self);const char *n=strrchr(owner,'/');(void)n;if(strstr(owner,"devtool.so")){if(getenv("OOF_NATIVE_OUTPUT"))standalone_save();}}
        return;
    }

    refresh_readable_ranges();

    void **saved = *(void ***)registrar;
    void *proxy[64];
    memcpy(proxy, saved, sizeof(proxy));

    orig_060 = (method6_fn)saved[0x60 / 8];
    orig_070 = (method6_fn)saved[0x70 / 8];
    orig_080 = (method6_fn)saved[0x80 / 8];
    proxy[0x60 / 8] = (void *)&hook_060;
    proxy[0x70 / 8] = (void *)&hook_070;
    proxy[0x80 / 8] = (void *)&hook_080;

    char buf[512];
    int n = snprintf(buf, sizeof(buf),
                     "OOF_REGISTRAR_PROXY_START module=%p process=%p registrar=%p registrar_vtable=%p\n",
                     self, process, registrar, saved);
    if (n > 0) {
        write(2, buf, (size_t)n);
    }

    *(void ***)registrar = proxy;
    inside_dsgnfrm = 1;
    fn(self, process, registrar);
    inside_dsgnfrm = 0;
    *(void ***)registrar = saved;


    n = snprintf(buf, sizeof(buf), "OOF_REGISTRAR_PROXY_DONE module=%p registrar=%p\n", self, registrar);
    if (n > 0) {
        write(2, buf, (size_t)n);
    }
}

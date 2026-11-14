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

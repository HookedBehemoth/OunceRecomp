// What a compiler's output needs of a C library, for the guest program of tests/abi.rs (which has none)
extern "C" {
void* memcpy(void* pTo, const void* pFrom, unsigned long size) {
    auto* p = static_cast<volatile unsigned char*>(pTo);
    for (unsigned long i = 0; i < size; i++) p[i] = static_cast<const unsigned char*>(pFrom)[i];
    return pTo;
}
void* memset(void* pTo, int value, unsigned long size) {
    auto* p = static_cast<volatile unsigned char*>(pTo);
    for (unsigned long i = 0; i < size; i++) p[i] = static_cast<unsigned char>(value);
    return pTo;
}
void __cxa_pure_virtual() { __builtin_trap(); }
}
void operator delete(void*, unsigned long) noexcept {}
void operator delete(void*) noexcept {}

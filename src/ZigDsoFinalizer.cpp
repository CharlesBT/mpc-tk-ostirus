// Zig's ELF linker does not add crtbeginS for this shared module. Register
// the glibc finalizer so callbacks registered by its C++ static objects are
// executed at dlclose while the module's code is still mapped.
extern "C" {
extern void* __dso_handle;
void __cxa_finalize(void*);
}

__attribute__((destructor)) static void finalizeModule()
{
    __cxa_finalize(&__dso_handle);
}

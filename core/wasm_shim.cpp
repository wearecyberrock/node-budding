// WebAssembly builds have no C++ exception unwinding. A throw records its message for
// nb_last_error() and stops the call; the browser catches the stop and reads the message.
#include <cstdlib>
#include <exception>

extern "C" void nb_set_error(const char* message);

extern "C" void* __cxa_allocate_exception(size_t size) { return std::malloc(size); }

extern "C" [[noreturn]] void __cxa_throw(void* thrown, void*, void (*)(void*)) {
    // every throw in the engine is a std::exception subclass
    nb_set_error(static_cast<std::exception*>(thrown)->what());
    __builtin_trap();
}

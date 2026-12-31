#include <cstddef>
#include <cstdlib>
#include <new>

/*
===============================================================================
 СИСТЕМНІ ЗАГЛУШКИ ТА ЗАХИСТ ПАМ'ЯТІ (syscalls.cpp)
 Адаптація стандартної бібліотеки Arm Compiler 6 (без MicroLIB) під STM32F303.
===============================================================================

1. ЗАБОРОНА SEMIHOSTING (відв'язка від відладчика):
   - __use_no_semihosting : Забороняє програмні переривання BKPT 0xAB.
   - _sys_exit()          : Аварійна зупинка при виході з main().
   - _ttywrch()           : Порожня заглушка системного виводу символу.
   - __aeabi_atexit()     : Заглушка реєстрації деструкторів статичних об'єктів.

2. БЛОКУВАННЯ ДИНАМІЧНОЇ ПАМ'ЯТІ (Heap Protection для C++17):
   - heap_trap()          : Зупиняє виконання через брейкпоінт (bkpt #0) або цикл.
   - operator new / new[] : Пастка для звичайних та вирівняних (align_val_t) алокацій.
   - operator delete / [] : Порожні заглушки під усі сигнатури C++17.
   - malloc/calloc/realloc: Пастка для прихованих викликів із C-бібліотек.
===============================================================================
*/

__asm(".global __use_no_semihosting\n\t");

// Аварійна пастка: миттєва зупинка відладчика при спробі виділити пам'ять у кучі
[[noreturn]] static void heap_trap() noexcept {
    __asm volatile("bkpt #0"); // Зупинить ядро при підключеному ST-Link / J-Link
    while (true) {
        // Безкінечний цикл на випадок роботи без відладчика
    }
}

extern "C" {

void _sys_exit(int return_code) {
    (void)return_code;
    heap_trap();
}

void _ttywrch(int ch) {
    (void)ch;
}

int __aeabi_atexit(void* object, void (*destructor)(void*), void* dso_handle) {
    (void)object;
    (void)destructor;
    (void)dso_handle;
    return 0;
}

// Захист від прихованих викликів C-купи (наприклад, всередині printf або старих бібліотек)
void* malloc(std::size_t size) {
    (void)size;
    heap_trap();
}

void* calloc(std::size_t num, std::size_t size) {
    (void)num;
    (void)size;
    heap_trap();
}

void* realloc(void* ptr, std::size_t new_size) {
    (void)ptr;
    (void)new_size;
    heap_trap();
}

void free(void* ptr) {
    (void)ptr;
}

} // extern "C"

// ============================================================================
// Оператори new / new[] (стандарт C++17, включаючи alignas)
// ============================================================================

void* operator new(std::size_t size) {
    (void)size;
    heap_trap();
}

void* operator new[](std::size_t size) {
    (void)size;
    heap_trap();
}

void* operator new(std::size_t size, std::align_val_t al) {
    (void)size;
    (void)al;
    heap_trap();
}

void* operator new[](std::size_t size, std::align_val_t al) {
    (void)size;
    (void)al;
    heap_trap();
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    (void)size;
    heap_trap();
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    (void)size;
    heap_trap();
}

void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
    (void)size;
    (void)al;
    heap_trap();
}

void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
    (void)size;
    (void)al;
    heap_trap();
}

// ============================================================================
// Оператори delete / delete[] (стандарт C++17, усі сигнатури)
// ============================================================================

void operator delete(void* ptr) noexcept {
    (void)ptr;
}

void operator delete[](void* ptr) noexcept {
    (void)ptr;
}

void operator delete(void* ptr, std::size_t size) noexcept {
    (void)ptr;
    (void)size;
}

void operator delete[](void* ptr, std::size_t size) noexcept {
    (void)ptr;
    (void)size;
}

void operator delete(void* ptr, std::align_val_t al) noexcept {
    (void)ptr;
    (void)al;
}

void operator delete[](void* ptr, std::align_val_t al) noexcept {
    (void)ptr;
    (void)al;
}

void operator delete(void* ptr, std::size_t size, std::align_val_t al) noexcept {
    (void)ptr;
    (void)size;
    (void)al;
}

void operator delete[](void* ptr, std::size_t size, std::align_val_t al) noexcept {
    (void)ptr;
    (void)size;
    (void)al;
}

void operator delete(void* ptr, const std::nothrow_t&) noexcept {
    (void)ptr;
}

void operator delete[](void* ptr, const std::nothrow_t&) noexcept {
    (void)ptr;
}

void operator delete(void* ptr, std::align_val_t al, const std::nothrow_t&) noexcept {
    (void)ptr;
    (void)al;
}

void operator delete[](void* ptr, std::align_val_t al, const std::nothrow_t&) noexcept {
    (void)ptr;
    (void)al;
}

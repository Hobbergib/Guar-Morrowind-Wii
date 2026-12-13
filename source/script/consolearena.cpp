// The console arena (script/consolearena.h): the global operator new and
// delete, for Guar's only C++, OpenMW's script compiler.
#include <cstdint>
#include <cstdlib>
#include <new>

#include "script/consolearena.h"

namespace
{
    unsigned char* s_base;
    std::size_t s_size;
    std::size_t s_used;
    std::size_t s_last_peak;
    std::size_t s_peak;
    bool s_active;

    bool inArena(const void* p)
    {
        const unsigned char* c = static_cast<const unsigned char*>(p);
        return s_base && c >= s_base && c < s_base + s_size;
    }

    void* allocate(std::size_t size, std::size_t align)
    {
        if (size == 0)
            size = 1;
        if (!s_active)
        {
            void* p = align > 8 ? std::aligned_alloc(align, (size + align - 1) / align * align)
                                : std::malloc(size);
            if (!p)
                throw std::bad_alloc();
            return p;
        }
        std::size_t at = (s_used + align - 1) & ~(align - 1);
        if (at > s_size || size > s_size - at)
            throw std::bad_alloc();
        s_used = at + size;
        if (s_used > s_last_peak)
            s_last_peak = s_used;
        return s_base + at;
    }

    void release(void* p) noexcept
    {
        if (p && !inArena(p))
            std::free(p); // the arena's go all at once, at the line's end
    }
}

extern "C" void consolearena_init(void* memory, std::size_t size)
{
    s_base = static_cast<unsigned char*>(memory);
    s_size = memory ? size : 0;
}

extern "C" bool consolearena_begin(void)
{
    s_used = 0;
    s_last_peak = 0;
    s_active = s_base != nullptr;
    return s_active;
}

extern "C" void consolearena_end(void)
{
    s_active = false;
    s_used = 0;
    if (s_last_peak > s_peak)
        s_peak = s_last_peak;
}

extern "C" std::size_t consolearena_last_peak(void)
{
    return s_last_peak;
}

extern "C" std::size_t consolearena_peak(void)
{
    return s_peak;
}

void* operator new(std::size_t size)
{
    return allocate(size, 8);
}

void* operator new[](std::size_t size)
{
    return allocate(size, 8);
}

void* operator new(std::size_t size, std::align_val_t align)
{
    return allocate(size, static_cast<std::size_t>(align));
}

void* operator new[](std::size_t size, std::align_val_t align)
{
    return allocate(size, static_cast<std::size_t>(align));
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return allocate(size, 8);
    }
    catch (...)
    {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return allocate(size, 8);
    }
    catch (...)
    {
        return nullptr;
    }
}

void operator delete(void* p) noexcept
{
    release(p);
}

void operator delete[](void* p) noexcept
{
    release(p);
}

void operator delete(void* p, std::size_t) noexcept
{
    release(p);
}

void operator delete[](void* p, std::size_t) noexcept
{
    release(p);
}

void operator delete(void* p, std::align_val_t) noexcept
{
    release(p);
}

void operator delete[](void* p, std::align_val_t) noexcept
{
    release(p);
}

void operator delete(void* p, std::size_t, std::align_val_t) noexcept
{
    release(p);
}

void operator delete[](void* p, std::size_t, std::align_val_t) noexcept
{
    release(p);
}

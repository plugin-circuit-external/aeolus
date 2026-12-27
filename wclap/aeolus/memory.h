// Replaces Source/aeolus/memory.h, whose origin has no licence.

#pragma once

#include "aeolus/globals.h"
#include "aeolus/list.h"
#include "aeolus/ringbuffer.h"

#include <memory>
#include <new>

AEOLUS_NAMESPACE_BEGIN

/** Memory whose address is a multiple of Align. */
template <size_t Align>
struct AlignedMemory
{
    static void* alloc(size_t size) { return size == 0 ? nullptr : ::operator new(size, std::align_val_t{Align}); }

    static void free(void* ptr)
    {
        if (ptr != nullptr)
            ::operator delete(ptr, std::align_val_t{Align});
    }
};

AEOLUS_NAMESPACE_END

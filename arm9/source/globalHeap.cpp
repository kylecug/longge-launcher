#include "common.h"
#include <string.h>
#include <nds/system.h>
#include <libtwl/rtos/rtosMutex.h>
#include "core/heap/tlsf.h"
#include "globalHeap.h"

static tlsf_t sHeap;
static rtos_mutex_t sHeapMutex;
// False until the rtos runs: the mutex needs a current thread
static bool sHeapLocking = false;

// Static constructors can allocate before main() (libstdc++ sets up its
// exception pool as soon as anything can throw), so the heap is made before
// every other constructor. Without this the first malloc went through a null
// tlsf handle, which the emulator lets pass and the MPU on hardware does not.
__attribute__((constructor(101))) static void heapEarlyInit()
{
    heap_init();
}

static inline void lockHeap()
{
    if (sHeapLocking)
        rtos_lockMutex(&sHeapMutex);
}

static inline void unlockHeap()
{
    if (sHeapLocking)
        rtos_unlockMutex(&sHeapMutex);
}

extern "C" void* malloc(size_t size)
{
    void* result;
    lockHeap();
    {
        result = tlsf_malloc(sHeap, size);
    }
    unlockHeap();
    return result;
}

extern "C" void* _malloc_r(struct _reent *, size_t size)
{
    return malloc(size);
}

extern "C" void free(void* ptr)
{
    lockHeap();
    {
        tlsf_free(sHeap, ptr);
    }
    unlockHeap();
}

extern "C" void _free_r(struct _reent *, void* ptr)
{
    free(ptr);
}

extern "C" void* realloc(void* ptr, size_t size)
{
    void* result;
    lockHeap();
    {
        result = tlsf_realloc(sHeap, ptr, size);
    }
    unlockHeap();
    return result;
}

extern "C" void* memalign(size_t alignment, size_t size)
{
    void* result;
    lockHeap();
    {
        result = tlsf_memalign(sHeap, alignment, size);
    }
    unlockHeap();
    return result;
}

extern "C" void* calloc(size_t num, size_t size)
{
    void* result = malloc(num * size);
    if (result)
    {
        memset(result, 0, num * size);
    }
    return result;
}

void* operator new(std::size_t blocksize)
{
    return malloc(blocksize);
}

void* operator new(std::size_t size, std::align_val_t al)
{
    return memalign(static_cast<std::size_t>(al), size);
}

void* operator new[](std::size_t blocksize)
{
    return malloc(blocksize);
}

void* operator new[](std::size_t size, std::align_val_t al)
{
    return memalign(static_cast<std::size_t>(al), size);
}

void operator delete(void* ptr)
{
    free(ptr);
}

void operator delete(void* ptr, std::align_val_t align)
{
    free(ptr);
}

void operator delete(void* ptr, std::size_t size, std::align_val_t align)
{
    free(ptr);
}

void operator delete[](void* ptr)
{
    free(ptr);
}

void operator delete[](void* ptr, std::align_val_t align)
{
    free(ptr);
}

void operator delete[](void* ptr, std::size_t size, std::align_val_t align)
{
    free(ptr);
}

void heap_init()
{
    if (sHeap)
        return;
    rtos_createMutex(&sHeapMutex);
    u32 heapStart = (u32)getHeapStart();
    heapStart = (heapStart + 31) & ~31;
    u32 heapEnd = (u32)getHeapLimit() - 0x4000; // for some reason getHeapLimit overlaps with dtcm at the very end
    heapEnd = heapEnd & ~31;
    u32 tlsfSize = tlsf_size();
    memset((void*)heapStart, 0, tlsfSize);
    memset((u8*)heapStart + tlsfSize, 0xA5, heapEnd - heapStart - tlsfSize);
    sHeap = tlsf_create_with_pool((void*)heapStart, heapEnd - heapStart);
}

void heap_startLocking()
{
    sHeapLocking = true;
}

static void dumpWalker(void* ptr, size_t size, int used, void* user)
{
    bool printUsed = (bool)user;
    if (printUsed == used)
        LOG_DEBUG("0x%p - 0x%x\n", ptr, size);
}

void heap_dump()
{
    auto pool = tlsf_get_pool(sHeap);
    LOG_DEBUG("== Heap dump ==\n");
    LOG_DEBUG("=== used ===\n");
    LOG_DEBUG("addr - size\n");
    tlsf_walk_pool(pool, dumpWalker, (void*)true);
    LOG_DEBUG("=== free ===\n");
    LOG_DEBUG("addr - size\n");
    tlsf_walk_pool(tlsf_get_pool(sHeap), dumpWalker, (void*)false);
}
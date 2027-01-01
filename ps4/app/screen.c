// The television (sceVideoOut): three buffers in video memory, sized for 1080p.
#include <orbis/VideoOut.h>
#include <orbis/libkernel.h>
#include <string.h>

#include "app.h"

#define BUFFERS 3
#define A8B8G8R8_SRGB 0x80000000u // bytes in memory: B, G, R, A
#define WRITE_COMBINING_GARLIC 3
#define CPU_AND_GPU_ACCESS 0x33
#define SYSTEM_USER 255
#define LARGEST ((size_t)1920 * 1080 * 4)

static int screen = -1, width, height, next;
static uint8_t *memory;
static void *frames[BUFFERS];

static size_t one_buffer(void) { return (LARGEST + 0xffff) & ~(size_t)0xffff; }

static int allocate(void) {
    screen = sceVideoOutOpen(SYSTEM_USER, 0, 0, 0);
    if (screen < 0)
        return screen;
    const size_t align = 2 * 1024 * 1024;
    const size_t total = (one_buffer() * BUFFERS + align - 1) & ~(align - 1);
    off_t physical;
    void *mapped = 0;
    int code = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), total, align,
                                             WRITE_COMBINING_GARLIC, &physical);
    if (code < 0)
        return code;
    code = sceKernelMapDirectMemory(&mapped, total, CPU_AND_GPU_ACCESS, 0, physical, align);
    if (code < 0)
        return code;
    memory = mapped;
    return 0;
}

static void wait_for_flips(void) {
    for (int i = 0; i < 100 && sceVideoOutIsFlipPending(screen) > 0; i++)
        sceKernelUsleep(2000);
}

int screen_set(int new_width, int new_height) {
    if (!memory && allocate() != 0)
        return -1;
    if (new_width == width && new_height == height)
        return 0;
    if (width) {
        wait_for_flips();
        sceVideoOutUnregisterBuffers(screen, 0);
        width = height = 0;
    }
    for (int i = 0; i < BUFFERS; i++) {
        frames[i] = memory + one_buffer() * i;
        memset(frames[i], 0, (size_t)new_width * new_height * 4);
    }
    OrbisVideoOutBufferAttribute attribute;
    sceVideoOutSetBufferAttribute(&attribute, A8B8G8R8_SRGB, 1 /* linear */, 0 /* 16:9 */, new_width,
                                  new_height, new_width);
    int code = sceVideoOutRegisterBuffers(screen, 0, frames, BUFFERS, &attribute);
    if (code < 0)
        return code;
    width = new_width;
    height = new_height;
    next = 0;
    return 0;
}

uint32_t *screen_back(void) { return frames[next]; }
int screen_width(void) { return width; }
int screen_height(void) { return height; }

void screen_flip(void) {
    sceVideoOutSubmitFlip(screen, next, 1 /* at vsync */, 0);
    next = (next + 1) % BUFFERS;
}

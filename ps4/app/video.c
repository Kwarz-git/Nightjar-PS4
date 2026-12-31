// H.264 decoding (FFmpeg, on the CPU) and the screen (sceVideoOut).
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <orbis/VideoOut.h>
#include <orbis/libkernel.h>
#include <string.h>

#include "app.h"

#define BUFFERS 3
#define A8B8G8R8_SRGB 0x80000000u // bytes in memory: B, G, R, A
#define WRITE_COMBINING_GARLIC 3
#define CPU_AND_GPU_ACCESS 0x33
#define SYSTEM_USER 255

static AVCodecContext *codec;
static AVFrame *picture;
static AVPacket *packet;
static struct SwsContext *scaler;
static uint8_t *scratch; // input with the padding the decoder reads past the end
static size_t scratch_size;
static int screen = -1, screen_width, screen_height, next;
static void *frames[BUFFERS];

static int screen_open(int width, int height) {
    screen = sceVideoOutOpen(SYSTEM_USER, 0, 0, 0);
    if (screen < 0)
        return screen;

    const size_t align = 2 * 1024 * 1024;
    const size_t one = ((size_t)width * height * 4 + 0xffff) & ~(size_t)0xffff;
    const size_t total = (one * BUFFERS + align - 1) & ~(align - 1);
    off_t physical;
    void *memory = 0;
    int code = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), total, align,
                                             WRITE_COMBINING_GARLIC, &physical);
    if (code < 0)
        return code;
    code = sceKernelMapDirectMemory(&memory, total, CPU_AND_GPU_ACCESS, 0, physical, align);
    if (code < 0)
        return code;
    for (int i = 0; i < BUFFERS; i++) {
        frames[i] = (uint8_t *)memory + one * i;
        memset(frames[i], 0, one);
    }

    OrbisVideoOutBufferAttribute attribute;
    sceVideoOutSetBufferAttribute(&attribute, A8B8G8R8_SRGB, 1 /* linear */, 0 /* 16:9 */, width,
                                  height, width);
    code = sceVideoOutRegisterBuffers(screen, 0, frames, BUFFERS, &attribute);
    if (code < 0)
        return code;
    screen_width = width;
    screen_height = height;
    return 0;
}

int video_open(int width, int height) {
    if (screen < 0 && screen_open(width, height) != 0)
        return -1;
    const AVCodec *h264 = avcodec_find_decoder(AV_CODEC_ID_H264);
    codec = h264 ? avcodec_alloc_context3(h264) : 0;
    if (!codec)
        return -1;
    // Slice threads add no delay; frame threads would hold pictures back.
    codec->thread_count = 6;
    codec->thread_type = FF_THREAD_SLICE;
    codec->flags |= AV_CODEC_FLAG_LOW_DELAY;
    codec->flags2 |= AV_CODEC_FLAG2_FAST;
    picture = av_frame_alloc();
    packet = av_packet_alloc();
    if (!picture || !packet)
        return -1;
    return avcodec_open2(codec, h264, 0);
}

static void show(void) {
    scaler = sws_getCachedContext(scaler, picture->width, picture->height, picture->format,
                                  screen_width, screen_height, AV_PIX_FMT_BGRA, SWS_POINT, 0, 0, 0);
    if (!scaler)
        return;
    uint8_t *planes[4] = {frames[next]};
    int strides[4] = {screen_width * 4};
    sws_scale(scaler, (const uint8_t *const *)picture->data, picture->linesize, 0, picture->height,
              planes, strides);
    sceVideoOutSubmitFlip(screen, next, 1 /* at vsync */, 0);
    next = (next + 1) % BUFFERS;
}

int video_decode(const uint8_t *data, size_t length) {
    if (length + AV_INPUT_BUFFER_PADDING_SIZE > scratch_size) {
        av_free(scratch);
        scratch_size = length * 2 + AV_INPUT_BUFFER_PADDING_SIZE;
        scratch = av_malloc(scratch_size);
        if (!scratch) {
            scratch_size = 0;
            return -1;
        }
    }
    memcpy(scratch, data, length);
    memset(scratch + length, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    packet->data = scratch;
    packet->size = (int)length;
    if (avcodec_send_packet(codec, packet) < 0)
        return -1;
    while (avcodec_receive_frame(codec, picture) == 0)
        show();
    return 0;
}

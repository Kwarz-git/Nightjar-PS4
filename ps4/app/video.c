// H.264 decoding (FFmpeg, on the CPU), scaled to the screen.
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <orbis/libkernel.h>
#include <stdio.h>
#include <string.h>

#include "app.h"

static AVCodecContext *codec;
static AVFrame *picture;
static AVPacket *packet;
static struct SwsContext *scaler;
static uint8_t *scratch; // input with the padding the decoder reads past the end
static size_t scratch_size;

// The statistics over the picture, renewed every second.
#define PANEL_WIDTH 560
#define PANEL_HEIGHT 40
static uint32_t panel_pixels[PANEL_WIDTH * PANEL_HEIGHT];
static uint64_t since, work_time, bytes;
static int shown;

int video_open(int width, int height) {
    int large = height > 720;
    if (screen_set(large ? 1920 : 1280, large ? 1080 : 720) != 0)
        return -1;
    video_close();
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
    since = work_time = bytes = 0;
    shown = 0;
    gfx_fill(&(Canvas){panel_pixels, PANEL_WIDTH, PANEL_HEIGHT}, 0, 0, PANEL_WIDTH, PANEL_HEIGHT,
             RGB(11, 10, 14));
    return avcodec_open2(codec, h264, 0);
}

void video_close(void) {
    avcodec_free_context(&codec);
    av_frame_free(&picture);
    av_packet_free(&packet);
    sws_freeContext(scaler);
    scaler = 0;
}

static void update_panel(uint64_t now) {
    if (!since)
        since = now;
    uint64_t elapsed = now - since;
    if (elapsed < 1000000 || !shown)
        return;
    char line[128];
    snprintf(line, sizeof line, "%dx%d  %llu fps  %llu ms/frame  %.1f Mbit/s", picture->width,
             picture->height, (unsigned long long)(shown * 1000000ull / elapsed),
             (unsigned long long)(work_time / shown / 1000), bytes * 8.0 / elapsed);
    Canvas canvas = {panel_pixels, PANEL_WIDTH, PANEL_HEIGHT};
    gfx_fill(&canvas, 0, 0, PANEL_WIDTH, PANEL_HEIGHT, RGB(11, 10, 14));
    gfx_text(&canvas, 12, 8, TEXT_SMALL, RGB(246, 245, 248), line, PANEL_WIDTH - 24);
    since = now;
    work_time = bytes = 0;
    shown = 0;
}

static void show(void) {
    scaler = sws_getCachedContext(scaler, picture->width, picture->height, picture->format,
                                  screen_width(), screen_height(), AV_PIX_FMT_BGRA, SWS_POINT, 0, 0, 0);
    if (!scaler)
        return;
    uint32_t *frame = screen_back();
    uint8_t *planes[4] = {(uint8_t *)frame};
    int strides[4] = {screen_width() * 4};
    sws_scale(scaler, (const uint8_t *const *)picture->data, picture->linesize, 0, picture->height,
              planes, strides);
    if (settings.stats)
        for (int row = 0; row < PANEL_HEIGHT; row++)
            memcpy(frame + (size_t)(row + 16) * screen_width() + 16, panel_pixels + row * PANEL_WIDTH,
                   PANEL_WIDTH * 4);
    screen_flip();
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
    uint64_t begun = sceKernelGetProcessTime();
    bytes += length;
    if (avcodec_send_packet(codec, packet) < 0)
        return -1;
    while (avcodec_receive_frame(codec, picture) == 0) {
        show();
        shown++;
        uint64_t now = sceKernelGetProcessTime();
        work_time += now - begun;
        begun = now;
        update_panel(now);
    }
    return 0;
}

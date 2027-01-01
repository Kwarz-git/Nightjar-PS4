// H.264 decoding (FFmpeg: the PS4's video decoder, or the CPU), scaled to the screen.
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
#include <orbis/Sysmodule.h>
#include <orbis/libkernel.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "app.h"

static AVCodecContext *codec;
static AVFrame *picture;
static AVPacket *packet;
// The colour conversion is split into horizontal bands, one a core.
#define BANDS 4
static struct Band {
    struct SwsContext *scaler;
    int top, rows; // in the picture
    int out_rows;  // and on the screen
} bands[BANDS];
static pthread_mutex_t band_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t band_start = PTHREAD_COND_INITIALIZER, band_done = PTHREAD_COND_INITIALIZER;
static unsigned band_round; // counts the pictures handed to the workers
static int band_count, bands_left, workers = -1;
static uint32_t *band_target;
static uint64_t convert_time;
static int converted;
static uint8_t *scratch; // input with the padding the decoder reads past the end
static size_t scratch_size;
static int hardware; // the PS4's video decoder is the one open
static int stream_width, stream_height;
static int missed; // packets in a row the hardware gave no picture for
static int unproven; // VIDEO_MARKER is there: the hardware has not given a picture yet

// Pictures may go missing this often before the decoder is judged not to work.
#define MISSED_KEY_FRAME 3
#define MISSED_GIVE_UP 60

// The statistics over the picture, renewed every second.
#define PANEL_WIDTH 560
#define PANEL_HEIGHT 40
static uint32_t panel_pixels[PANEL_WIDTH * PANEL_HEIGHT];
static uint64_t since, work_time, bytes;
static int shown;

// FFmpeg's warnings, which say why the hardware decoder refused, go to the log file.
static void on_ffmpeg_log(void *context, int level, const char *format, va_list arguments) {
    if (level > AV_LOG_WARNING)
        return;
    char line[256];
    vsnprintf(line, sizeof line, format, arguments);
    line[strcspn(line, "\n")] = 0;
    log_line(line);
}

// The hardware decoder is on trial until it shows a picture: a crash meanwhile leaves VIDEO_MARKER,
// and the next start uses the processor.
static void trial_over(void) {
    if (unproven)
        unlink(VIDEO_MARKER);
    unproven = 0;
}

static int open_decoder(int use_hardware) {
    const AVCodec *h264 = use_hardware ? avcodec_find_decoder_by_name("h264_videodec2")
                                       : avcodec_find_decoder(AV_CODEC_ID_H264);
    avcodec_free_context(&codec);
    codec = h264 ? avcodec_alloc_context3(h264) : 0;
    if (!codec)
        return -1;
    if (use_hardware) {
        FILE *marker = fopen(VIDEO_MARKER, "w");
        if (marker)
            fclose(marker);
        unproven = 1;
        sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_VDECCORE);
        // The decoder is sized when it opens. A depth of 1 holds no picture back.
        codec->width = codec->coded_width = stream_width;
        codec->height = codec->coded_height = stream_height;
        av_opt_set_int(codec->priv_data, "pipeline_depth", 1, 0);
    } else {
        // Slice threads add no delay; frame threads would hold pictures back.
        codec->thread_count = 6;
        codec->thread_type = FF_THREAD_SLICE;
        codec->flags |= AV_CODEC_FLAG_LOW_DELAY;
        codec->flags2 |= AV_CODEC_FLAG2_FAST;
    }
    if (avcodec_open2(codec, h264, 0) != 0) {
        avcodec_free_context(&codec);
        trial_over();
        return -1;
    }
    hardware = use_hardware;
    missed = 0;
    log_line(hardware ? "Video decoder: the PS4's hardware" : "Video decoder: the processor");
    return 0;
}

int video_open(int width, int height) {
    int large = height > 720;
    // The screen only ever grows (1080p chosen since Nightjar started). A PS4 that refuses the change
    // still shows the stream, scaled down.
    if (large && screen_width() < 1920 && screen_set(1920, 1080) != 0 && screen_set(1280, 720) != 0)
        return -1;
    video_close();
    av_log_set_callback(on_ffmpeg_log);
    stream_width = width;
    stream_height = height;
    picture = av_frame_alloc();
    packet = av_packet_alloc();
    if (!picture || !packet)
        return -1;
    since = work_time = bytes = 0;
    shown = 0;
    gfx_fill(&(Canvas){panel_pixels, PANEL_WIDTH, PANEL_HEIGHT}, 0, 0, PANEL_WIDTH, PANEL_HEIGHT,
             RGB(11, 10, 14));
    if (settings.hw_decode && open_decoder(1) == 0)
        return 0;
    return open_decoder(0);
}

void video_close(void) {
    trial_over(); // the stream ended without a crash
    avcodec_free_context(&codec);
    av_frame_free(&picture);
    av_packet_free(&packet);
    for (int i = 0; i < BANDS; i++) {
        sws_freeContext(bands[i].scaler);
        bands[i].scaler = 0;
    }
}

static void update_panel(uint64_t now) {
    if (!since)
        since = now;
    uint64_t elapsed = now - since;
    if (elapsed < 1000000 || !shown)
        return;
    char line[128];
    snprintf(line, sizeof line, "%dx%d %s  %llu fps  %llu ms/frame  %.1f Mbit/s", picture->width,
             picture->height, hardware ? "HW" : "CPU", (unsigned long long)(shown * 1000000ull / elapsed),
             (unsigned long long)(work_time / shown / 1000), bytes * 8.0 / elapsed);
    Canvas canvas = {panel_pixels, PANEL_WIDTH, PANEL_HEIGHT};
    gfx_fill(&canvas, 0, 0, PANEL_WIDTH, PANEL_HEIGHT, RGB(11, 10, 14));
    gfx_text(&canvas, 12, 8, TEXT_SMALL, RGB(246, 245, 248), line, PANEL_WIDTH - 24);
    since = now;
    work_time = bytes = 0;
    shown = 0;
}

static void convert_band(const struct Band *band) {
    int width = screen_width();
    const uint8_t *from[4] = {picture->data[0] + (size_t)band->top * picture->linesize[0],
                              picture->data[1] + (size_t)(band->top / 2) * picture->linesize[1],
                              picture->data[2] + (size_t)(band->top / 2) * picture->linesize[2]};
    uint8_t *to[4] = {(uint8_t *)(band_target + (size_t)band->top * width)};
    int strides[4] = {width * 4};
    sws_scale(band->scaler, from, picture->linesize, 0, band->rows, to, strides);
}

static void *band_worker(void *argument) {
    int index = (int)(intptr_t)argument;
    unsigned seen = 0;
    pthread_mutex_lock(&band_lock);
    for (;;) {
        while (band_round == seen)
            pthread_cond_wait(&band_start, &band_lock);
        seen = band_round;
        if (index >= band_count)
            continue;
        pthread_mutex_unlock(&band_lock);
        convert_band(&bands[index]);
        pthread_mutex_lock(&band_lock);
        if (--bands_left == 0)
            pthread_cond_signal(&band_done);
    }
    return 0;
}

static void start_workers(void) {
    workers = 0;
    while (workers < BANDS - 1) {
        pthread_t thread;
        if (pthread_create(&thread, 0, band_worker, (void *)(intptr_t)(workers + 1)) != 0)
            break;
        pthread_detach(thread);
        workers++;
    }
}

// Converts the picture into the screen's next buffer; 0 if it cannot.
static int convert(uint32_t *frame) {
    if (workers < 0)
        start_workers();
    // A picture that has to be resized too is converted in one piece: bands would show their edges.
    int resized = picture->width != screen_width() || picture->height != screen_height();
    int count = resized || picture->format != AV_PIX_FMT_YUV420P ? 1 : workers + 1;
    int step = (picture->height / count) & ~1;
    for (int i = 0; i < count; i++) {
        struct Band *band = &bands[i];
        band->top = i * step;
        band->rows = i == count - 1 ? picture->height - band->top : step;
        band->out_rows = count == 1 ? screen_height() : band->rows;
        band->scaler = sws_getCachedContext(band->scaler, picture->width, band->rows, picture->format,
                                            screen_width(), band->out_rows, AV_PIX_FMT_BGRA,
                                            SWS_POINT, 0, 0, 0);
        if (!band->scaler)
            return 0;
    }
    band_target = frame;
    pthread_mutex_lock(&band_lock);
    band_count = count;
    bands_left = count - 1;
    band_round++;
    pthread_cond_broadcast(&band_start);
    pthread_mutex_unlock(&band_lock);
    convert_band(&bands[0]);
    pthread_mutex_lock(&band_lock);
    while (bands_left)
        pthread_cond_wait(&band_done, &band_lock);
    pthread_mutex_unlock(&band_lock);
    return count;
}

static void show(void) {
    uint32_t *frame = screen_back();
    uint64_t begun = sceKernelGetProcessTime();
    int used = convert(frame);
    if (!used)
        return;
    convert_time += sceKernelGetProcessTime() - begun;
    if (++converted == 600) {
        char line[96];
        snprintf(line, sizeof line, "Colour conversion on %d core(s): %llu us a picture", used,
                 (unsigned long long)(convert_time / converted));
        log_line(line);
        convert_time = 0;
        converted = 0;
    }
    if (settings.stats)
        for (int row = 0; row < PANEL_HEIGHT; row++)
            memcpy(frame + (size_t)(row + 16) * screen_width() + 16, panel_pixels + row * PANEL_WIDTH,
                   PANEL_WIDTH * 4);
    screen_flip();
}

int video_decode(const uint8_t *data, size_t length) {
    if (!codec)
        return -1;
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
    int sent = avcodec_send_packet(codec, packet);
    int pictures = 0;
    while (sent >= 0 && avcodec_receive_frame(codec, picture) == 0) {
        pictures++;
        show();
        shown++;
        uint64_t now = sceKernelGetProcessTime();
        work_time += now - begun;
        begun = now;
        update_panel(now);
    }
    if (!hardware)
        return sent < 0 ? -1 : 0;
    if (pictures) {
        missed = 0;
        trial_over();
        return 0;
    }
    if (++missed >= MISSED_GIVE_UP) {
        log_line("The hardware decoder gives no picture: using the processor");
        open_decoder(0);
        return -1; // a key frame starts the new decoder
    }
    return missed == MISSED_KEY_FRAME ? -1 : 0;
}

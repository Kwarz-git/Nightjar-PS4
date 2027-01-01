// H.264 decoding (FFmpeg: the PS4's video decoder, or the CPU), scaled to the screen.
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
#include <orbis/Sysmodule.h>
#include <orbis/libkernel.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "app.h"

static AVCodecContext *codec;
static AVFrame *picture;
static AVPacket *packet;
static struct SwsContext *scaler;
static uint8_t *scratch; // input with the padding the decoder reads past the end
static size_t scratch_size;
static int hardware; // the PS4's video decoder is the one open
static int stream_width, stream_height;
static int missed; // packets in a row the hardware gave no picture for
static int unproven; // VIDEO_MARKER is there: the hardware has not given a picture yet

// "Hardware test" runs each of these in turn for a few seconds, then ends on the processor.
static const struct {
    int onion, depth;
} trials[] = {{0, 1}, {1, 1}, {1, 4}};
#define TRIALS (int)(sizeof trials / sizeof trials[0])
#define TRIAL_TIME 8000000 // microseconds
static int trial;          // the one running, from 1; 0 outside the test
static uint64_t trial_begun, trial_work;
static int trial_pictures;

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
        av_opt_set_int(codec->priv_data, "pipeline_depth", trial ? trials[trial - 1].depth : 1, 0);
        av_opt_set_int(codec->priv_data, "fb_onion", trial ? trials[trial - 1].onion : 0, 0);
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

// Opens the next trial's decoder, or the processor's after the last one.
static void next_trial(void) {
    while (trial < TRIALS) {
        trial++;
        trial_begun = sceKernelGetProcessTime();
        trial_work = 0;
        trial_pictures = 0;
        char line[96];
        snprintf(line, sizeof line, "Hardware test %d of %d: %s memory, depth %d", trial, TRIALS,
                 trials[trial - 1].onion ? "ONION" : "GARLIC", trials[trial - 1].depth);
        log_line(line);
        if (open_decoder(1) == 0)
            return;
        log_line("This one does not open");
    }
    trial = 0;
    log_line("Hardware test done");
    open_decoder(0);
}

static void end_trial(void) {
    char line[96];
    uint64_t elapsed = sceKernelGetProcessTime() - trial_begun;
    snprintf(line, sizeof line, "Hardware test %d: %d pictures a second, %d ms a picture", trial,
             (int)(trial_pictures * 1000000ull / (elapsed ? elapsed : 1)),
             (int)(trial_pictures ? trial_work / trial_pictures / 1000 : 0));
    log_line(line);
    next_trial();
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
    trial = 0;
    if (settings.hw_decode == 2) {
        next_trial();
        return codec ? 0 : -1;
    }
    if (settings.hw_decode && open_decoder(1) == 0)
        return 0;
    return open_decoder(0);
}

void video_close(void) {
    trial_over(); // the stream ended without a crash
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
    snprintf(line, sizeof line, "%dx%d %s  %llu fps  %llu ms/frame  %.1f Mbit/s", picture->width,
             picture->height, hardware ? (trial == 1 ? "HW test 1" : trial == 2 ? "HW test 2" : trial ? "HW test 3" : "HW") : "CPU", (unsigned long long)(shown * 1000000ull / elapsed),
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
    if (!codec)
        return -1;
    if (trial && sceKernelGetProcessTime() - trial_begun >= TRIAL_TIME) {
        end_trial();
        return -1; // the next decoder starts from a key frame
    }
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
        trial_work += now - begun;
        trial_pictures++;
        begun = now;
        update_panel(now);
    }
    if (!hardware) {
        if (!trial)
            trial_over();
    }
    if (!hardware)
        return sent < 0 ? -1 : 0;
    if (pictures) {
        missed = 0;
        if (!trial) // the test stays on guard to its end
            trial_over();
        return 0;
    }
    if (trial && missed >= MISSED_GIVE_UP) {
        end_trial();
        return -1;
    }
    if (++missed >= MISSED_GIVE_UP) {
        log_line("The hardware decoder gives no picture: using the processor");
        open_decoder(0);
        return -1; // a key frame starts the new decoder
    }
    return missed == MISSED_KEY_FRAME ? -1 : 0;
}

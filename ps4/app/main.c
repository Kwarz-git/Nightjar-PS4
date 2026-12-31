// Nightjar for PS4: connects to the PC named in /data/nightjar/host.txt and streams it.
#include <orbis/libkernel.h>
#include <orbis/SystemService.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "nightjar_ps4.h"

#define DATA "/data/nightjar"
#define WIDTH 1280
#define HEIGHT 720
#define FPS 60
#define BITRATE_KBPS 10000

static volatile int ended;

void log_line(const char *line) {
    FILE *file = fopen(DATA "/log.txt", "a");
    if (file) {
        fprintf(file, "%s\n", line);
        fclose(file);
    }
}

void notify(const char *format, ...) {
    OrbisNotificationRequest request;
    memset(&request, 0, sizeof request);
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(request.message, sizeof request.message, format, arguments);
    va_end(arguments);
    request.type = NotificationRequest;
    request.targetId = -1;
    log_line(request.message);
    sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
}

static void on_log(void *user, const char *line) { log_line(line); }

static void on_pin(void *user, const char *pin) {
    notify("Nightjar PIN: %s\nType it on the PC: https://<PC>:47990/pin", pin);
}

static int on_video_setup(void *user, uint32_t format, int width, int height, int fps) {
    if (format != NJ_VIDEO_H264 || video_open(width, height) != 0) {
        notify("Nightjar: the screen or the video decoder did not start");
        return -1;
    }
    return 0;
}

static int on_video_frame(void *user, const uint8_t *data, size_t length, int key_frame) {
    return video_decode(data, length);
}

static int on_audio_setup(void *user, int sample_rate, int channels, int streams, int coupled,
                          const uint8_t *mapping, int samples_per_frame) {
    return audio_open(sample_rate, channels, streams, coupled, mapping, samples_per_frame);
}

static void on_audio_packet(void *user, const uint8_t *data, size_t length) {
    audio_play(data, length);
}

static void on_terminated(void *user, int error) {
    notify("Nightjar: the stream ended (%d)", error);
    ended = 1;
}

// The first line of host.txt: the PC's IPv4 address.
static int read_host(char *host, int capacity) {
    FILE *file = fopen(DATA "/host.txt", "r");
    if (!file)
        return -1;
    int found = fgets(host, capacity, file) != 0;
    fclose(file);
    if (!found)
        return -1;
    host[strcspn(host, " \t\r\n")] = 0;
    return host[0] ? 0 : -1;
}

static void on_found(void *user) { tracing = 0; }

static void stream(void) {
    char host[128], error[256] = "";
    if (read_host(host, sizeof host) != 0) {
        notify("Nightjar: write your PC's IP address in " DATA "/host.txt (FTP)");
        return;
    }
    if (pad_open() != 0) {
        notify("Nightjar: no controller");
        return;
    }

    static const NjCallbacks callbacks = {
        .log = on_log,
        .pin = on_pin,
        .video_setup = on_video_setup,
        .video_frame = on_video_frame,
        .audio_setup = on_audio_setup,
        .audio_packet = on_audio_packet,
        .terminated = on_terminated,
        .found = on_found,
    };
    const NjConfig config = {host, DATA, "Desktop", WIDTH, HEIGHT, FPS, BITRATE_KBPS};
    notify("Nightjar " VERSION ": connecting to %s", host);
    diagnose_network(host);
    tracing = 1;
    NjStream *connection = nj_connect(&config, &callbacks, error, sizeof error);
    tracing = 0;
    if (!connection) {
        notify("Nightjar: %s", error);
        return;
    }

    sceSystemServiceHideSplashScreen();
    while (!ended) {
        PadState state;
        if (pad_read(&state) == 0) {
            if (state.leave)
                break;
            nj_controller(connection, state.buttons, state.left_trigger, state.right_trigger,
                          state.left_x, state.left_y, state.right_x, state.right_y);
        }
        sceKernelUsleep(4000);
    }
    nj_disconnect(connection);
}

int main(void) {
    mkdir(DATA, 0777);
    remove(DATA "/log.txt");
    stream();
    sleep(5); // leave the last message readable
    sceSystemServiceLoadExec("exit", 0);
    for (;;)
        sleep(1);
}

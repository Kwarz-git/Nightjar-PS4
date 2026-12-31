// C interface of the Nightjar engine for the PS4 application (engine/src/lib.rs).
#pragma once
#include <stddef.h>
#include <stdint.h>

// Video formats, as moonlight-common-c numbers them.
#define NJ_VIDEO_H264 0x0001

typedef struct NjStream NjStream;

typedef struct NjConfig {
    const char *address;  // the PC: IP address or host name
    const char *data_dir; // writable directory that keeps the pairing
    const char *app;      // app to start, "Desktop" for the whole PC
    int width, height, fps, bitrate_kbps;
} NjConfig;

// Every callback may come from an engine thread and must be set.
typedef struct NjCallbacks {
    void *user;
    void (*log)(void *user, const char *line);
    // Show this PIN; the user types it on the PC (Sunshine: https://<pc>:47990/pin).
    void (*pin)(void *user, const char *pin);
    int (*video_setup)(void *user, uint32_t format, int width, int height, int fps);
    // One H.264 access unit (Annex B). Return nonzero to ask the PC for a key frame.
    int (*video_frame)(void *user, const uint8_t *data, size_t length, int key_frame);
    // Opus multistream layout of the audio packets.
    int (*audio_setup)(void *user, int sample_rate, int channels, int streams, int coupled,
                       const uint8_t *mapping, int samples_per_frame);
    // One Opus packet; data is NULL for a lost one.
    void (*audio_packet)(void *user, const uint8_t *data, size_t length);
    void (*terminated)(void *user, int error);
    // The PC has answered.
    void (*found)(void *user);
} NjCallbacks;

// Pairs if needed, starts the app and the stream. Blocks. NULL on failure, with the reason in error.
NjStream *nj_connect(const NjConfig *config, const NjCallbacks *callbacks, char *error, size_t error_capacity);
// The pad's full state; button bits are moonlight-common-c's.
void nj_controller(NjStream *stream, uint32_t buttons, uint8_t left_trigger, uint8_t right_trigger,
                   int16_t left_x, int16_t left_y, int16_t right_x, int16_t right_y);
// Ends the stream; the app keeps running on the PC.
void nj_disconnect(NjStream *stream);

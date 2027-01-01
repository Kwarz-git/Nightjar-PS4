// C interface of the Nightjar engine for the PS4 application (engine/src/lib.rs).
#pragma once
#include <stddef.h>
#include <stdint.h>

// Video formats, as moonlight-common-c numbers them.
#define NJ_VIDEO_H264 0x0001

// Which of the PC's screens to stream.
#define NJ_DISPLAY_HOST_DEFAULT 0
#define NJ_DISPLAY_PC 1      // the PC's own screen
#define NJ_DISPLAY_VIRTUAL 2 // a virtual one in the stream's size

// Controller kinds, as moonlight-common-c numbers them.
#define NJ_CONTROLLER_XBOX 1
#define NJ_CONTROLLER_PLAYSTATION 2

typedef struct NjHost NjHost;
typedef struct NjStream NjStream;

typedef struct NjStreamConfig {
    int width, height, fps, bitrate_kbps;
    int host_audio; // keep playing the sound on the PC as well
    int optimize;   // let the PC change the game's settings for the stream
    int display;    // NJ_DISPLAY_*
    int controller; // NJ_CONTROLLER_*
} NjStreamConfig;

// Every callback may come from an engine thread and must be set.
typedef struct NjCallbacks {
    void *user;
    void (*log)(void *user, const char *line);
    // Show this PIN; the user types it on the PC (https://<pc>:47990). Called by nj_open.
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
} NjCallbacks;

// Reaches the PC, pairs if needed and reads its apps. Blocks. NULL on failure, with the reason in
// error. data_dir keeps the pairing.
NjHost *nj_open(const char *address, const char *data_dir, const NjCallbacks *callbacks, char *error,
                size_t error_capacity);
const char *nj_host_name(const NjHost *host);
int nj_app_count(const NjHost *host);
const char *nj_app_name(const NjHost *host, int index);
// The app running on the PC, or -1.
int nj_app_running(const NjHost *host);
// Closes the running app. 0 on success.
int nj_quit(NjHost *host, char *error, size_t error_capacity);
// Removes the pairing, here and on the PC.
void nj_forget(NjHost *host);
void nj_close(NjHost *host);

// Starts or resumes an app and its stream. Blocks. NULL on failure.
NjStream *nj_start(NjHost *host, int app, const NjStreamConfig *config, const NjCallbacks *callbacks,
                   char *error, size_t error_capacity);
// The pad's full state; button bits are moonlight-common-c's.
void nj_controller(NjStream *stream, uint32_t buttons, uint8_t left_trigger, uint8_t right_trigger,
                   int16_t left_x, int16_t left_y, int16_t right_x, int16_t right_y);
// Ends the stream; the app keeps running on the PC.
void nj_disconnect(NjStream *stream);

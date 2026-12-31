// The PS4 side of Nightjar: screen, sound, pad and notifications.
#pragma once
#include <stddef.h>
#include <stdint.h>

// A system pop-up, also written to the log.
void notify(const char *format, ...);
void log_line(const char *line);

// Each returns 0 on success.
int video_open(int width, int height);
int video_decode(const uint8_t *data, size_t length); // decodes and shows one H.264 frame
int audio_open(int sample_rate, int channels, int streams, int coupled, const uint8_t *mapping,
               int samples_per_frame);
void audio_play(const uint8_t *data, size_t length);
int pad_open(void);
void diagnose_network(const char *host);
extern int tracing; // log every network and file call
// Logs a system call and its errno, keeping errno.
void report(const char *what, long first, long second, int code);

typedef struct PadState {
    uint32_t buttons; // moonlight-common-c's bits
    uint8_t left_trigger, right_trigger;
    int16_t left_x, left_y, right_x, right_y;
    int leave; // OPTIONS and the touchpad are both down
} PadState;

int pad_read(PadState *state);

// Descriptor copies (platform.c).
int real_fd(int file); // the descriptor a copy stands for
int copy_fd(int file);
int close_fd(int file);

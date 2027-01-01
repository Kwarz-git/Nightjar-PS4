// The PS4 side of Nightjar: menu, screen, sound, pad and notifications.
#pragma once
#include <stddef.h>
#include <stdint.h>

// A system pop-up, also written to the log.
void notify(const char *format, ...);
void log_line(const char *line);
// Logs a failed system call and its errno, keeping errno.
void report(const char *what, long first, long second, int code);

// Descriptor copies (platform.c).
int real_fd(int file); // the descriptor a copy stands for
int copy_fd(int file);
int close_fd(int file);

// Settings, kept in /data/nightjar (config.c).
enum { RES_540, RES_720, RES_1080 };
typedef struct Settings {
    char host[64]; // the PC's address, empty until typed
    int resolution, fps, bitrate_mbps;
    int host_audio, display, optimize;
    int controller, swap_ab, deadzone;
    int stats, quit_on_leave, autoconnect;
    int hw_decode; // use the PS4's video decoder
} Settings;
extern Settings settings;
void settings_load(void);
void settings_save(void);

// Drawing into a BGRA picture (gfx.c).
typedef struct Canvas {
    uint32_t *pixels;
    int width, height;
} Canvas;
enum { TEXT_SMALL, TEXT_BODY, TEXT_TITLE, TEXT_HERO };
#define RGB(r, g, b) (0xff000000u | (r) << 16 | (g) << 8 | (b))
void gfx_fill(Canvas *canvas, int x, int y, int width, int height, uint32_t color);
void gfx_round(Canvas *canvas, int x, int y, int width, int height, int radius, uint32_t color);
int gfx_text_width(int size, const char *text);
// The text's line starts at y. Text wider than max (when not 0) ends with an ellipsis.
void gfx_text(Canvas *canvas, int x, int y, int size, uint32_t color, const char *text, int max);
void gfx_image(Canvas *canvas, int x, int y, int side, const uint8_t *bgra);
extern const uint8_t logo_small[], logo_big[];

// The television (screen.c): 1280x720 or 1920x1080.
int screen_set(int width, int height);
uint32_t *screen_back(void); // the buffer to draw next
void screen_flip(void);
int screen_width(void);
int screen_height(void);

#define VIDEO_MARKER "/data/nightjar/hw-decoder-starting"

// Each returns 0 on success.
int video_open(int width, int height);
int video_decode(const uint8_t *data, size_t length); // decodes and shows one H.264 frame
void video_close(void);
int audio_open(int sample_rate, int channels, int streams, int coupled, const uint8_t *mapping,
               int samples_per_frame);
void audio_play(const uint8_t *data, size_t length);
void audio_close(void);

typedef struct PadState {
    uint32_t raw;     // the console's button bits
    uint32_t buttons; // moonlight-common-c's bits
    uint8_t left_trigger, right_trigger;
    int16_t left_x, left_y, right_x, right_y;
    int leave; // OPTIONS and the touchpad are both down
} PadState;

int pad_open(void);
int pad_read(PadState *state);

// Opus decoding and the sound output (sceAudioOut).
#include <opus/opus_multistream.h>
#include <orbis/AudioOut.h>
#include <string.h>

#include "app.h"

#define SYSTEM_USER 255
#define MAIN_PORT 0
#define GRAIN 256 // sample frames per output call
#define STEREO_S16 1
#define MAX_PACKET_FRAMES 5760

static OpusMSDecoder *decoder;
static int port = -1, packet_frames, held;
static int16_t decoded[MAX_PACKET_FRAMES * 2];
static int16_t chunk[GRAIN * 2];

int audio_open(int sample_rate, int channels, int streams, int coupled, const uint8_t *mapping,
               int samples_per_frame) {
    int code = 0;
    if (channels != 2 || samples_per_frame > MAX_PACKET_FRAMES)
        return -1;
    audio_close();
    decoder = opus_multistream_decoder_create(sample_rate, channels, streams, coupled, mapping, &code);
    if (!decoder)
        return -1;
    packet_frames = samples_per_frame;
    held = 0;
    sceAudioOutInit();
    port = sceAudioOutOpen(SYSTEM_USER, MAIN_PORT, 0, GRAIN, sample_rate, STEREO_S16);
    return port < 0 ? port : 0;
}

void audio_play(const uint8_t *data, size_t length) {
    if (!decoder || port < 0)
        return;
    int count = opus_multistream_decode(decoder, data, (opus_int32)length, decoded, packet_frames, 0);
    for (int i = 0; i < count; i++) {
        memcpy(chunk + held * 2, decoded + i * 2, 2 * sizeof(int16_t));
        if (++held == GRAIN) {
            sceAudioOutOutput(port, chunk); // waits until the previous grain has played
            held = 0;
        }
    }
}

void audio_close(void) {
    if (port >= 0)
        sceAudioOutClose(port);
    port = -1;
    if (decoder)
        opus_multistream_decoder_destroy(decoder);
    decoder = 0;
}

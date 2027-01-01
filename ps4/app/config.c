// The settings file, one "name=value" a line, and host.txt with the PC's address.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"

#define DATA "/data/nightjar"

Settings settings = {.resolution = RES_720, .fps = 60, .bitrate_mbps = 10, .optimize = 1,
                     .controller = 2, .deadzone = 5, .autoconnect = 1,
                     .hw_decode = 0};

static const struct {
    const char *name;
    int *value, low, high;
} numbers[] = {
    {"resolution", &settings.resolution, RES_540, RES_1080},
    {"fps", &settings.fps, 30, 60},
    {"bitrate", &settings.bitrate_mbps, 2, 50},
    {"host_audio", &settings.host_audio, 0, 1},
    {"display", &settings.display, 0, 2},
    {"optimize", &settings.optimize, 0, 1},
    {"controller", &settings.controller, 1, 2},
    {"swap_ab", &settings.swap_ab, 0, 1},
    {"deadzone", &settings.deadzone, 0, 30},
    {"stats", &settings.stats, 0, 1},
    {"quit_on_leave", &settings.quit_on_leave, 0, 1},
    {"autoconnect", &settings.autoconnect, 0, 1},
    {"video_decoder", &settings.hw_decode, 0, 2},
};
#define COUNT (sizeof numbers / sizeof numbers[0])

void settings_load(void) {
    char line[128];
    FILE *file = fopen(DATA "/settings.txt", "r");
    while (file && fgets(line, sizeof line, file)) {
        char *equals = strchr(line, '=');
        if (!equals)
            continue;
        *equals = 0;
        int value = atoi(equals + 1);
        for (size_t i = 0; i < COUNT; i++)
            if (!strcmp(line, numbers[i].name) && value >= numbers[i].low && value <= numbers[i].high)
                *numbers[i].value = value;
    }
    if (file)
        fclose(file);

    file = fopen(DATA "/host.txt", "r");
    if (file) {
        if (fgets(settings.host, sizeof settings.host, file))
            settings.host[strcspn(settings.host, " \t\r\n")] = 0;
        fclose(file);
    }
}

void settings_save(void) {
    FILE *file = fopen(DATA "/settings.txt", "w");
    if (file) {
        for (size_t i = 0; i < COUNT; i++)
            fprintf(file, "%s=%d\n", numbers[i].name, *numbers[i].value);
        fclose(file);
    }
    file = fopen(DATA "/host.txt", "w");
    if (file) {
        fprintf(file, "%s\n", settings.host);
        fclose(file);
    }
}

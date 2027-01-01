// Nightjar for PS4: the menu, and the stream it starts.
#include <orbis/libkernel.h>
#include <orbis/Pad.h>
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

// The upstream design's colours (design/tokens.json).
#define NIGHT RGB(11, 10, 14)
#define SURFACE RGB(19, 18, 23)
#define RAISED RGB(37, 35, 42)
#define MOON RGB(206, 30, 73)
#define LABEL RGB(246, 245, 248)
#define SECONDARY RGB(202, 199, 207)
#define OK RGB(82, 219, 156)

enum { TAB_GAMES, TAB_PC, TAB_SETTINGS, TABS };

static uint32_t picture[WIDTH * HEIGHT];
static Canvas canvas = {picture, WIDTH, HEIGHT};
static NjHost *host;
static int tab, selected[TABS], editing, octets[4] = {192, 168, 1, 10}, octet, leaving;
static char message[256]; // what happened last, shown above the button hints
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

// ---- The settings page's rows ----

typedef struct Option {
    const char *section, *name, *help;
    int *value;
    int count;
    const int *values; // NULL: 0, 1, 2…
    const char *const *labels;
} Option;

static const char *const yes_no[] = {"Non", "Oui"};
static const char *const resolutions[] = {"540p", "720p", "1080p"};
static const char *const rates[] = {"30 i/s", "60 i/s"};
static const int rate_values[] = {30, 60};
static const char *const bitrates[] = {"2 Mbit/s",  "4 Mbit/s",  "6 Mbit/s",  "8 Mbit/s",
                                       "10 Mbit/s", "15 Mbit/s", "20 Mbit/s", "30 Mbit/s",
                                       "40 Mbit/s", "50 Mbit/s"};
static const int bitrate_values[] = {2, 4, 6, 8, 10, 15, 20, 30, 40, 50};
static const char *const displays[] = {"Selon le PC", "Écran du PC", "Écran virtuel"};
static const char *const controllers[] = {"Xbox", "PlayStation"};
static const int controller_values[] = {NJ_CONTROLLER_XBOX, NJ_CONTROLLER_PLAYSTATION};
static const char *const deadzones[] = {"0 %", "5 %", "10 %", "15 %", "20 %", "25 %", "30 %"};
static const int deadzone_values[] = {0, 5, 10, 15, 20, 25, 30};

static const Option options[] = {
    {"Image", "Résolution", "Baisse-la si l'image saccade : c'est le processeur de la PS4 qui décode.",
     &settings.resolution, 3, 0, resolutions},
    {"Image", "Images par seconde", "30 demande deux fois moins de travail à la PS4.", &settings.fps, 2,
     rate_values, rates},
    {"Image", "Débit vidéo", "Plus haut : plus net, mais il faut un meilleur réseau.",
     &settings.bitrate_mbps, 10, bitrate_values, bitrates},
    {"Image", "Écran streamé", "Écran du PC ou virtuel : demande un PC sous Rubylight.",
     &settings.display, 3, 0, displays},
    {"Image", "Statistiques à l'écran", "Images par seconde, temps de décodage et débit reçu.",
     &settings.stats, 2, 0, yes_no},
    {"Son", "Garder le son sur le PC", "Le PC continue de jouer le son pendant le stream.",
     &settings.host_audio, 2, 0, yes_no},
    {"Manette", "Vue par le PC comme", "Le type de manette virtuelle demandé au PC.",
     &settings.controller, 2, controller_values, controllers},
    {"Manette", "Inverser Croix et Rond", "Échange les boutons A et B du PC.", &settings.swap_ab, 2, 0,
     yes_no},
    {"Manette", "Zone morte des sticks", "À augmenter si un personnage bouge tout seul.",
     &settings.deadzone, 7, deadzone_values, deadzones},
    {"Session", "Adapter les réglages du jeu", "Le PC peut changer la définition du jeu pour le stream.",
     &settings.optimize, 2, 0, yes_no},
    {"Session", "Fermer le jeu en quittant", "En sortant avec OPTIONS + pavé tactile.",
     &settings.quit_on_leave, 2, 0, yes_no},
    {"Appli", "Se connecter au démarrage", "Rejoint ton PC dès l'ouverture de Nightjar.",
     &settings.autoconnect, 2, 0, yes_no},
};
#define OPTIONS_COUNT ((int)(sizeof options / sizeof options[0]))
#define SETTINGS_ROWS (OPTIONS_COUNT + 1) // and "quit Nightjar"

static int option_index(const Option *option) {
    for (int i = 0; i < option->count; i++)
        if ((option->values ? option->values[i] : i) == *option->value)
            return i;
    return 0;
}

static void option_step(const Option *option, int step) {
    int i = (option_index(option) + step + option->count) % option->count;
    *option->value = option->values ? option->values[i] : i;
    settings_save();
}

// ---- Drawing ----

static void present(void) {
    if (screen_set(WIDTH, HEIGHT) != 0)
        return;
    memcpy(screen_back(), picture, sizeof picture);
    screen_flip();
}

static void text(int x, int y, int size, uint32_t color, const char *line) {
    gfx_text(&canvas, x, y, size, color, line, 0);
}

static void centred(int y, int size, uint32_t color, const char *line) {
    text((WIDTH - gfx_text_width(size, line)) / 2, y, size, color, line);
}

static void header(void) {
    static const char *const names[TABS] = {"Jeux", "PC", "Réglages"};
    gfx_fill(&canvas, 0, 0, WIDTH, HEIGHT, NIGHT);
    gfx_image(&canvas, 48, 24, 48, logo_small);
    text(108, 30, TEXT_TITLE, LABEL, "Nightjar");
    int x = 108 + gfx_text_width(TEXT_TITLE, "Nightjar") + 12;
    gfx_round(&canvas, x, 36, 50, 26, 7, LABEL);
    text(x + 9, 37, TEXT_SMALL, NIGHT, "PS4");

    x = 380;
    for (int i = 0; i < TABS; i++) {
        int width = gfx_text_width(TEXT_BODY, names[i]) + 44;
        if (i == tab)
            gfx_round(&canvas, x, 24, width, 48, 12, RAISED);
        text(x + 22, 33, TEXT_BODY, i == tab ? LABEL : SECONDARY, names[i]);
        x += width + 8;
    }
    const char *name = host ? nj_host_name(host) : "Pas connecté";
    int width = gfx_text_width(TEXT_SMALL, name);
    if (width > 280)
        width = 280;
    gfx_round(&canvas, WIDTH - 48 - width - 48, 24, width + 48, 48, 12, SURFACE);
    gfx_round(&canvas, WIDTH - 48 - width - 30, 43, 10, 10, 5, host ? OK : SECONDARY);
    gfx_text(&canvas, WIDTH - 48 - width - 12, 37, TEXT_SMALL, LABEL, name, width + 1);
}

static void footer(const char *hints) {
    if (message[0])
        gfx_text(&canvas, 48, 638, TEXT_SMALL, LABEL, message, WIDTH - 96);
    gfx_fill(&canvas, 48, 668, WIDTH - 96, 1, RAISED);
    text(48, 682, TEXT_SMALL, SECONDARY, hints);
}

#define COLUMNS 4
#define TILE_WIDTH 284
#define TILE_HEIGHT 150

static void draw_games(void) {
    int count = host ? nj_app_count(host) : 0;
    if (!count) {
        gfx_image(&canvas, (WIDTH - 192) / 2, 170, 192, logo_big);
        centred(400, TEXT_TITLE, LABEL, host ? "Ce PC ne propose aucun jeu" : "Connecte-toi à ton PC");
        centred(450, TEXT_BODY, SECONDARY,
                settings.host[0] ? "Appuie sur Croix pour te connecter."
                                 : "Appuie sur Croix pour saisir l'adresse de ton PC.");
        footer("Croix : se connecter     L1 / R1 : changer d'onglet");
        return;
    }
    int running = nj_app_running(host), cursor = selected[TAB_GAMES];
    int first = (cursor / COLUMNS / 3) * 3 * COLUMNS; // three rows a page
    for (int i = first; i < count && i < first + 3 * COLUMNS; i++) {
        int x = 48 + (i - first) % COLUMNS * (TILE_WIDTH + 16);
        int y = 104 + (i - first) / COLUMNS * (TILE_HEIGHT + 16);
        if (i == cursor)
            gfx_round(&canvas, x - 4, y - 4, TILE_WIDTH + 8, TILE_HEIGHT + 8, 16, MOON);
        gfx_round(&canvas, x, y, TILE_WIDTH, TILE_HEIGHT, 12, i == cursor ? RAISED : SURFACE);
        if (i == running) {
            gfx_round(&canvas, x + 16, y + 20, 10, 10, 5, OK);
            text(x + 34, y + 14, TEXT_SMALL, OK, "En cours");
        }
        gfx_text(&canvas, x + 16, y + TILE_HEIGHT - 48, TEXT_BODY, LABEL, nj_app_name(host, i),
                 TILE_WIDTH - 32);
    }
    footer(running >= 0 ? "Croix : lancer ou reprendre     Carré : fermer le jeu     Triangle : actualiser"
                          "     L1 / R1 : onglets"
                        : "Croix : lancer     Triangle : actualiser     L1 / R1 : onglets");
}

static void row(int y, int active, const char *name, const char *value) {
    if (active) {
        gfx_round(&canvas, 248, y, 784, 44, 12, RAISED);
        gfx_round(&canvas, 248, y + 10, 5, 24, 2, MOON);
    }
    text(272, y + 7, TEXT_BODY, active ? LABEL : SECONDARY, name);
    if (value)
        text(1008 - gfx_text_width(TEXT_BODY, value), y + 7, TEXT_BODY, LABEL, value);
}

static void draw_pc(void) {
    int cursor = selected[TAB_PC];
    text(248, 104, TEXT_HERO, LABEL, "Ton PC");
    row(190, cursor == 0, "Adresse IP", settings.host[0] ? settings.host : "à saisir");
    row(240, cursor == 1, host ? "Se reconnecter" : "Se connecter", 0);
    row(290, cursor == 2, "Oublier ce PC (supprime l'appairage)", 0);
    if (editing) {
        gfx_round(&canvas, 248, 356, 784, 180, 18, SURFACE);
        text(272, 372, TEXT_BODY, SECONDARY, "Adresse de ton PC");
        for (int i = 0; i < 4; i++) {
            char digits[4];
            snprintf(digits, sizeof digits, "%d", octets[i]);
            int x = 340 + i * 160;
            if (i == octet)
                gfx_round(&canvas, x, 420, 120, 70, 12, MOON);
            text(x + (120 - gfx_text_width(TEXT_HERO, digits)) / 2, 424, TEXT_HERO, LABEL, digits);
            if (i < 3)
                text(x + 135, 424, TEXT_HERO, SECONDARY, ".");
        }
        footer("Gauche / Droite : case     Haut / Bas : ±1     L1 / R1 : ±10     Croix : valider     "
               "Rond : annuler");
        return;
    }
    text(248, 372, TEXT_SMALL, SECONDARY,
         "L'adresse s'affiche sur le PC, dans la console web de Rubylight (en bas à gauche).");
    text(248, 400, TEXT_SMALL, SECONDARY,
         "Au premier lancement, un code PIN s'affiche ici : tape-le sur le PC.");
    footer("Croix : choisir     L1 / R1 : onglets");
}

static void draw_settings(void) {
    int cursor = selected[TAB_SETTINGS];
    const int visible = 9;
    int first = cursor < visible - 2 ? 0 : cursor - (visible - 3);
    if (first > SETTINGS_ROWS - visible)
        first = SETTINGS_ROWS - visible;
    for (int i = first; i < first + visible; i++) {
        int y = 96 + (i - first) * 54;
        if (i == OPTIONS_COUNT) {
            row(y, cursor == i, "Quitter Nightjar", 0);
            continue;
        }
        if (i == first || strcmp(options[i].section, options[i - 1].section))
            text(72, y + 7, TEXT_BODY, MOON, options[i].section);
        char value[48];
        snprintf(value, sizeof value, "‹  %s  ›", options[i].labels[option_index(&options[i])]);
        row(y, cursor == i, options[i].name, i == cursor ? value : options[i].labels[option_index(&options[i])]);
    }
    if (cursor < OPTIONS_COUNT)
        gfx_text(&canvas, 248, 594, TEXT_SMALL, SECONDARY, options[cursor].help, 784);
    footer("Gauche / Droite : changer     L1 / R1 : onglets     En jeu, OPTIONS + pavé tactile : revenir ici");
}

static void draw(void) {
    header();
    if (tab == TAB_GAMES)
        draw_games();
    else if (tab == TAB_PC)
        draw_pc();
    else
        draw_settings();
    present();
}

// A screen that stays while something blocks.
static void busy(const char *title, const char *detail) {
    gfx_fill(&canvas, 0, 0, WIDTH, HEIGHT, NIGHT);
    gfx_image(&canvas, (WIDTH - 192) / 2, 140, 192, logo_big);
    centred(380, TEXT_TITLE, LABEL, title);
    centred(430, TEXT_BODY, SECONDARY, detail);
    present();
}

// ---- The engine's calls ----

static void on_log(void *user, const char *line) { log_line(line); }

static void on_pin(void *user, const char *pin) {
    char address[128];
    snprintf(address, sizeof address, "Sur le PC, ouvre https://localhost:47990 puis « Pair a device ».");
    gfx_fill(&canvas, 0, 0, WIDTH, HEIGHT, NIGHT);
    gfx_image(&canvas, (WIDTH - 192) / 2, 90, 192, logo_big);
    centred(310, TEXT_BODY, SECONDARY, "Code PIN à taper sur ton PC");
    centred(360, TEXT_HERO, LABEL, pin);
    centred(460, TEXT_BODY, SECONDARY, address);
    present();
    notify("Nightjar PIN: %s", pin);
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
    char line[64];
    snprintf(line, sizeof line, "The stream ended (%d)", error);
    log_line(line);
    snprintf(message, sizeof message,
             error ? "Le stream s'est coupé (erreur %d)." : "Le PC a terminé le stream.", error);
    ended = 1;
}

static const NjCallbacks callbacks = {
    .log = on_log,
    .pin = on_pin,
    .video_setup = on_video_setup,
    .video_frame = on_video_frame,
    .audio_setup = on_audio_setup,
    .audio_packet = on_audio_packet,
    .terminated = on_terminated,
};

// ---- Actions ----

static void disconnect(void) {
    nj_close(host);
    host = 0;
    selected[TAB_GAMES] = 0;
}

static void connect_to_pc(void) {
    char error[256] = "";
    disconnect();
    message[0] = 0;
    busy("Connexion au PC…", settings.host);
    host = nj_open(settings.host, DATA, &callbacks, error, sizeof error);
    if (!host) {
        log_line(error);
        snprintf(message, sizeof message, "Connexion impossible : %s", error);
        return;
    }
    int running = nj_app_running(host);
    selected[TAB_GAMES] = running >= 0 ? running : 0;
}

static void edit_address(void) {
    int parsed[4];
    if (sscanf(settings.host, "%d.%d.%d.%d", &parsed[0], &parsed[1], &parsed[2], &parsed[3]) == 4)
        memcpy(octets, parsed, sizeof octets);
    tab = TAB_PC;
    editing = 1;
    octet = 3;
}

static void play(int app) {
    static const int sizes[][2] = {{960, 540}, {1280, 720}, {1920, 1080}};
    const NjStreamConfig config = {
        .width = sizes[settings.resolution][0],
        .height = sizes[settings.resolution][1],
        .fps = settings.fps,
        .bitrate_kbps = settings.bitrate_mbps * 1000,
        .host_audio = settings.host_audio,
        .optimize = settings.optimize,
        .display = settings.display,
        .controller = settings.controller,
    };
    char error[256] = "";
    message[0] = 0;
    ended = 0;
    busy("Lancement…", nj_app_name(host, app));
    NjStream *stream = nj_start(host, app, &config, &callbacks, error, sizeof error);
    int left = 0;
    if (!stream) {
        log_line(error);
        snprintf(message, sizeof message, "Le stream n'a pas démarré : %s", error);
    }
    while (stream && !ended) {
        PadState state;
        if (pad_read(&state) == 0) {
            if (state.leave) {
                left = 1;
                break;
            }
            nj_controller(stream, state.buttons, state.left_trigger, state.right_trigger,
                          state.left_x, state.left_y, state.right_x, state.right_y);
        }
        sceKernelUsleep(4000);
    }
    if (stream) {
        // Let go of everything before leaving.
        nj_controller(stream, 0, 0, 0, 0, 0, 0, 0);
        nj_disconnect(stream);
    }
    video_close();
    audio_close();
    if (left && settings.quit_on_leave && nj_quit(host, error, sizeof error) != 0)
        snprintf(message, sizeof message, "Le jeu n'a pas pu être fermé : %s", error);
    // What runs on the PC has changed.
    char kept[sizeof message];
    memcpy(kept, message, sizeof kept);
    connect_to_pc();
    if (kept[0])
        memcpy(message, kept, sizeof message);
}

// ---- The pad in the menu ----

static void move(int *value, int step, int count) {
    if (count > 0)
        *value = (*value + step + count) % count;
}

static void press(uint32_t button) {
    if (editing) {
        int step = button == ORBIS_PAD_BUTTON_UP     ? 1
                   : button == ORBIS_PAD_BUTTON_DOWN ? -1
                   : button == ORBIS_PAD_BUTTON_R1   ? 10
                   : button == ORBIS_PAD_BUTTON_L1   ? -10
                                                     : 0;
        if (step)
            octets[octet] = (octets[octet] + step + 256) % 256;
        else if (button == ORBIS_PAD_BUTTON_LEFT)
            move(&octet, -1, 4);
        else if (button == ORBIS_PAD_BUTTON_RIGHT)
            move(&octet, 1, 4);
        else if (button == ORBIS_PAD_BUTTON_CIRCLE)
            editing = 0;
        else if (button == ORBIS_PAD_BUTTON_CROSS) {
            snprintf(settings.host, sizeof settings.host, "%d.%d.%d.%d", octets[0], octets[1],
                     octets[2], octets[3]);
            settings_save();
            editing = 0;
            connect_to_pc();
            if (host)
                tab = TAB_GAMES;
        }
        return;
    }
    if (button == ORBIS_PAD_BUTTON_L1 || button == ORBIS_PAD_BUTTON_R1) {
        move(&tab, button == ORBIS_PAD_BUTTON_R1 ? 1 : -1, TABS);
        return;
    }
    int vertical = button == ORBIS_PAD_BUTTON_UP ? -1 : button == ORBIS_PAD_BUTTON_DOWN ? 1 : 0;
    int sideways = button == ORBIS_PAD_BUTTON_LEFT ? -1 : button == ORBIS_PAD_BUTTON_RIGHT ? 1 : 0;

    if (tab == TAB_GAMES) {
        int count = host ? nj_app_count(host) : 0, *cursor = &selected[TAB_GAMES];
        if (sideways)
            move(cursor, sideways, count);
        if (vertical && *cursor + vertical * COLUMNS >= 0 && *cursor + vertical * COLUMNS < count)
            *cursor += vertical * COLUMNS;
        if (button == ORBIS_PAD_BUTTON_CROSS) {
            if (count)
                play(*cursor);
            else if (!settings.host[0])
                edit_address();
            else
                connect_to_pc();
        } else if (button == ORBIS_PAD_BUTTON_TRIANGLE && settings.host[0]) {
            connect_to_pc();
        } else if (button == ORBIS_PAD_BUTTON_SQUARE && host && nj_app_running(host) >= 0) {
            char error[256] = "";
            busy("Fermeture du jeu…", nj_app_name(host, nj_app_running(host)));
            if (nj_quit(host, error, sizeof error) != 0)
                snprintf(message, sizeof message, "Le jeu n'a pas pu être fermé : %s", error);
            else
                snprintf(message, sizeof message, "Jeu fermé sur le PC.");
        }
    } else if (tab == TAB_PC) {
        move(&selected[TAB_PC], vertical, 3);
        if (button != ORBIS_PAD_BUTTON_CROSS)
            return;
        if (selected[TAB_PC] == 0 || !settings.host[0]) {
            edit_address();
        } else if (selected[TAB_PC] == 1) {
            connect_to_pc();
            if (host)
                tab = TAB_GAMES;
        } else {
            if (host)
                nj_forget(host);
            char path[128];
            snprintf(path, sizeof path, DATA "/server-%s.pem", settings.host);
            remove(path);
            disconnect();
            snprintf(message, sizeof message, "PC oublié. Un nouveau PIN sera demandé.");
        }
    } else {
        int *cursor = &selected[TAB_SETTINGS];
        move(cursor, vertical, SETTINGS_ROWS);
        if (*cursor == OPTIONS_COUNT)
            leaving = button == ORBIS_PAD_BUTTON_CROSS;
        else if (sideways || button == ORBIS_PAD_BUTTON_CROSS)
            option_step(&options[*cursor], sideways ? sideways : 1);
    }
}

// The buttons the menu reads; a direction held repeats.
static void menu(void) {
    uint32_t before = 0;
    int held = 0;
    PadState state;
    // What is down now was pressed before the menu listened.
    if (pad_read(&state) == 0)
        before = state.raw;
    draw();
    while (!leaving) {
        uint32_t now = before;
        if (pad_read(&state) == 0)
            now = state.raw;
        uint32_t pressed = now & ~before;
        const uint32_t arrows = ORBIS_PAD_BUTTON_UP | ORBIS_PAD_BUTTON_DOWN | ORBIS_PAD_BUTTON_LEFT |
                                ORBIS_PAD_BUTTON_RIGHT;
        held = now & arrows && now == before ? held + 1 : 0;
        if (held > 25 && held % 5 == 0)
            pressed |= now & arrows;
        before = now;
        if (pressed) {
            press(pressed & -pressed); // one button at a time
            draw();
            // An action may have taken a while: forget what was pressed during it.
            if (pad_read(&state) == 0)
                before = state.raw;
        }
        sceKernelUsleep(16000);
    }
}

int main(void) {
    mkdir(DATA, 0777);
    remove(DATA "/log.txt");
    log_line("Nightjar " VERSION);
    settings_load();
    if (pad_open() != 0 || screen_set(WIDTH, HEIGHT) != 0) {
        notify("Nightjar: the screen or the controller did not start");
    } else {
        sceSystemServiceHideSplashScreen();
        if (settings.autoconnect && settings.host[0])
            connect_to_pc();
        menu();
        disconnect();
    }
    sceSystemServiceLoadExec("exit", 0);
    for (;;)
        sleep(1);
}

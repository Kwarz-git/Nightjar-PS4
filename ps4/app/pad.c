// The DualShock 4 (scePad), in moonlight-common-c's terms.
#include <orbis/Pad.h>
#include <orbis/UserService.h>

#include "app.h"

static int pad = -1;

int pad_open(void) {
    int user = 0;
    sceUserServiceInitialize(0);
    if (sceUserServiceGetInitialUser(&user) != 0 || scePadInit() != 0)
        return -1;
    pad = scePadOpen(user, 0, 0, 0);
    return pad < 0 ? pad : 0;
}

// 0..255 around 128 to the whole 16-bit range; up is positive on the PC. Small movements
// around the middle count as none.
static int16_t axis(uint8_t value, int flipped) {
    int scaled = ((int)value - 128) * 257;
    if (scaled > -settings.deadzone * 327 && scaled < settings.deadzone * 327)
        scaled = 0;
    if (flipped)
        scaled = -scaled;
    return scaled > 32767 ? 32767 : scaled < -32768 ? -32768 : scaled;
}

int pad_read(PadState *state) {
    static const struct {
        uint32_t ps4, pc;
    } buttons[] = {
        {ORBIS_PAD_BUTTON_UP, 0x0001},      {ORBIS_PAD_BUTTON_DOWN, 0x0002},
        {ORBIS_PAD_BUTTON_LEFT, 0x0004},    {ORBIS_PAD_BUTTON_RIGHT, 0x0008},
        {ORBIS_PAD_BUTTON_OPTIONS, 0x0010}, {ORBIS_PAD_BUTTON_L3, 0x0040},
        {ORBIS_PAD_BUTTON_R3, 0x0080},      {ORBIS_PAD_BUTTON_L1, 0x0100},
        {ORBIS_PAD_BUTTON_R1, 0x0200},      {ORBIS_PAD_BUTTON_CROSS, 0x1000},
        {ORBIS_PAD_BUTTON_CIRCLE, 0x2000},  {ORBIS_PAD_BUTTON_SQUARE, 0x4000},
        {ORBIS_PAD_BUTTON_TRIANGLE, 0x8000}, {ORBIS_PAD_BUTTON_TOUCH_PAD, 0x100000},
    };
    OrbisPadData data;
    if (scePadReadState(pad, &data) != 0 || !data.connected)
        return -1;
    state->raw = data.buttons;
    state->buttons = 0;
    for (size_t i = 0; i < sizeof buttons / sizeof buttons[0]; i++)
        if (data.buttons & buttons[i].ps4)
            state->buttons |= buttons[i].pc;
    // Cross and circle (A and B on the PC) the other way round.
    if (settings.swap_ab && !(state->buttons & 0x1000) != !(state->buttons & 0x2000))
        state->buttons ^= 0x3000;
    state->left_trigger = data.analogButtons.l2;
    state->right_trigger = data.analogButtons.r2;
    state->left_x = axis(data.leftStick.x, 0);
    state->left_y = axis(data.leftStick.y, 1);
    state->right_x = axis(data.rightStick.x, 0);
    state->right_y = axis(data.rightStick.y, 1);
    state->leave = (data.buttons & ORBIS_PAD_BUTTON_OPTIONS) &&
                   (data.buttons & ORBIS_PAD_BUTTON_TOUCH_PAD);
    return 0;
}

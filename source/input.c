/*
 * input.c — Escaneo de botones y pantalla tactil con libctru (hid).
 */
#include "input.h"

static int g_touch_x = 0;
static int g_touch_y = 0;

void input_scan(Input *in) {
    memset(in, 0, sizeof(*in));
    hidScanInput();
    in->kDown = hidKeysDown();
    in->kHeld = hidKeysHeld();
    in->kUp = hidKeysUp();
    in->touch_down = (in->kDown & KEY_TOUCH) != 0;
    in->touch_held = (in->kHeld & KEY_TOUCH) != 0;
    in->touch_up = (in->kUp & KEY_TOUCH) != 0;

    /* hidTouchRead no garantiza coordenadas validas al soltar. Conservamos
       la ultima posicion leida mientras el panel seguia pulsado. */
    if (in->touch_down || in->touch_held) {
        touchPosition tp;
        hidTouchRead(&tp);
        g_touch_x = tp.px;
        g_touch_y = tp.py;
    }
    in->tx = g_touch_x;
    in->ty = g_touch_y;
}

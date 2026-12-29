/*
 * input.h — Estado de entrada por frame (botones + pantalla tactil).
 */
#pragma once
#include "tnmn.h"

typedef struct {
    u32 kDown;          /* botones pulsados este frame */
    u32 kHeld;          /* botones mantenidos */
    u32 kUp;            /* botones soltados este frame */
    bool touch_down;    /* dedo toca la pantalla este frame */
    bool touch_held;
    bool touch_up;
    int tx, ty;         /* ultima posicion del dedo (pantalla inferior, 320x240) */
} Input;

void input_scan(Input *in);

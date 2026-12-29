/*
 * ui.h — Botones tactiles sencillos con estado pulsado.
 */
#pragma once
#include "tnmn.h"
#include "input.h"

typedef struct {
    float x, y, w, h;
} Rect;

static inline bool rect_has(Rect r, float px, float py) {
    return px >= r.x && px < r.x + r.w && py >= r.y && py < r.y + r.h;
}

static inline Rect rect_make(float x, float y, float w, float h) {
    Rect r = { x, y, w, h };
    return r;
}

void ui_reset(void);                         /* olvida el boton pulsado (al cambiar de pantalla) */
bool ui_tap(const Input *in, int id, Rect r); /* true al soltar dentro tras pulsar ahi */
bool ui_down(int id);                         /* true mientras se mantiene pulsado ese boton */
int  ui_pressed_id(void);

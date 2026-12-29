/*
 * ui.c — Estado de botones tactiles.
 *
 * Uso por frame:
 *   1) En la logica:  if (ui_tap(in, ID, rect)) { accion; }
 *   2) Al dibujar:    draw_btn(..., ui_down(ID));
 * Un boton se activa al soltar el dedo dentro de el, habiendolo pulsado ahi.
 *
 * Detalle importante: ui_tap se llama una vez por boton en el mismo frame.
 * El estado "pulsado" no se borra en la primera llamada con touch_up, sino
 * que se marca como "soltado ya procesado" para que el boton correcto pueda
 * recibir el toque aunque no sea el primero de la lista.
 */
#include "ui.h"

static int g_pressed = -1;     /* id del boton donde empezo el toque */
static bool g_holding = false; /* el dedo sigue sobre la pantalla */
static bool g_released = false;/* el touch_up ya se evaluo en este frame */
static bool g_down_seen = false;/* el touch_down ya se registro en este frame */

void ui_reset(void) {
    g_pressed = -1;
    g_holding = false;
    g_released = false;
    g_down_seen = false;
}

int ui_pressed_id(void) {
    return g_pressed;
}

bool ui_tap(const Input *in, int id, Rect r) {
    if (in->touch_down) {
        /* La lista de botones recorre varios Rects: captura el primero que contiene el toque. */
        if (!g_down_seen) {
            g_pressed = -1;
            g_holding = false;
            g_released = false;
            if (rect_has(r, (float)in->tx, (float)in->ty)) {
                g_pressed = id;
                g_holding = true;
                g_down_seen = true;
            }
        }
    } else {
        g_down_seen = false;
    }
    if (in->touch_up) {
        g_holding = false;
        if (!g_released && g_pressed == id) {
            g_released = true;
            if (rect_has(r, (float)in->tx, (float)in->ty)) {
                return true;
            }
        }
    }
    return false;
}

bool ui_down(int id) {
    return g_holding && g_pressed == id;
}

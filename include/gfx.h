/*
 * gfx.h — Texturas (.t3x), fuentes bitmap (.fnt) y dibujo basico con citro2d.
 */
#pragma once
#include "tnmn.h"

/* Textura cargada (una hoja .t3x de un solo recurso) */
typedef struct {
    C2D_SpriteSheet sheet;
} Tex;

/* ---------- Texturas ---------- */
void  gfx_init(void);
void  gfx_exit(void);
Tex  *tex_get(const char *name);           /* carga romfs:/gfx/<name>.t3x (cache) */
void  tex_release(const char *name);        /* descarga un recurso puntual de la cache */
void  tex_clear(void);                     /* libera las texturas cacheadas */
/* Estadisticas de la cache de texturas (medidor temporal de memoria). */
void  gfx_mem_stats(u32 *count, u32 *bytes, u32 *peak_bytes);

void  draw_tex(Tex *t, float x, float y, float w, float h);
void  draw_tex_rot(Tex *t, float x, float y, float w, float h, float radians);
void  draw_tex_rot_a(Tex *t, float x, float y, float w, float h, float radians, float alpha);
void  draw_tex_a(Tex *t, float x, float y, float w, float h, float alpha);
void  draw_tex_tint(Tex *t, float x, float y, float w, float h, u32 color, float blend);
void  draw_tex_tint_rot(Tex *t, float x, float y, float w, float h, float radians,
                        u32 color, float blend);
void  draw_tex_additive(Tex *t, float x, float y, float w, float h);
void  draw_rect(float x, float y, float w, float h, u32 color);

/* ---------- Fuentes ---------- */
typedef struct {
    u32 cp;
    u16 x, y, w, h;
    s16 xoff, yoff, xadv;
} Glyph;

typedef struct {
    Tex *tex;
    int line_h;
    int ascent;
    int count;
    Glyph *glyphs;
} Font;

/* Medidas de una linea de texto: avance total y caja de tinta real
 * (relativa al origen x,y que se pasaria a text_draw). */
typedef struct {
    float advance;
    float x0, x1;
    float y0, y1;
    bool  has_ink;
} TextMetrics;

Font *font_get(const char *name);          /* carga romfs:/fonts/<name> (cache) */
void  text_measure(Font *f, const char *s, float scale, TextMetrics *out);
float text_width(Font *f, const char *s, float scale);
float text_draw(Font *f, const char *s, float x, float y, u32 color, float scale);
float text_draw_center(Font *f, const char *s, float cx, float y, u32 color, float scale);
float text_draw_right(Font *f, const char *s, float rx, float y, u32 color, float scale);

/*
 * Dibuja texto con salto de linea automatico.
 *   x,y       esquina superior izquierda del bloque
 *   max_w     ancho maximo en pixeles
 *   line_gap  pixeles extra entre lineas
 *   align     0 = izquierda, 1 = centro, 2 = derecha
 * Devuelve la altura total dibujada.
 */
float text_draw_wrap(Font *f, const char *s, float x, float y, float max_w,
                     float line_gap, u32 color, int align, float scale);

/* Altura que ocuparia text_draw_wrap (para centrar bloques de texto) */
float text_wrap_height(Font *f, const char *s, float max_w, float line_gap, float scale);

/*
 * gfx.c — Carga de texturas .t3x, fuentes bitmap y funciones de dibujo.
 * Usa citro2d: las funciones dibujan sobre la pantalla activa (C2D_SceneBegin).
 */
#include "gfx.h"

/* ------------------------------------------------------------------ */
/* Cache de texturas                                                   */
/* ------------------------------------------------------------------ */
#define MAX_TEX 128

typedef struct {
    char name[64];
    Tex tex;
    u32 bytes;     /* tamano de la textura en memoria (C3D_Tex.size) */
    bool used;
} TexSlot;

static TexSlot g_tex[MAX_TEX];

/* Contadores para el medidor temporal de memoria (Select+Start). */
static u32 g_tex_count = 0;
static u32 g_tex_count_peak = 0;
static u32 g_tex_bytes = 0;
static u32 g_tex_bytes_peak = 0;

void gfx_init(void) {
    memset(g_tex, 0, sizeof(g_tex));
    g_tex_count = g_tex_count_peak = 0;
    g_tex_bytes = g_tex_bytes_peak = 0;
}

void gfx_mem_stats(u32 *count, u32 *bytes, u32 *peak_bytes) {
    if (count) *count = g_tex_count;
    if (bytes) *bytes = g_tex_bytes;
    if (peak_bytes) *peak_bytes = g_tex_bytes_peak;
}

void tex_clear(void) {
    for (int i = 0; i < MAX_TEX; i++) {
        if (g_tex[i].used && g_tex[i].tex.sheet) {
            C2D_SpriteSheetFree(g_tex[i].tex.sheet);
        }
    }
    memset(g_tex, 0, sizeof(g_tex));
    g_tex_count = g_tex_count_peak = 0;
    g_tex_bytes = g_tex_bytes_peak = 0;
}

Tex *tex_get(const char *name) {
    /* Buscar en cache (tambien los fallos, para no reintentar) */
    int free_slot = -1;
    for (int i = 0; i < MAX_TEX; i++) {
        if (g_tex[i].used) {
            if (strncmp(g_tex[i].name, name, sizeof(g_tex[i].name) - 1) == 0) {
                return g_tex[i].tex.sheet ? &g_tex[i].tex : NULL;
            }
        } else if (free_slot < 0) {
            free_slot = i;
        }
    }
    if (free_slot < 0) return NULL; /* cache llena */

    TexSlot *s = &g_tex[free_slot];
    snprintf(s->name, sizeof(s->name), "%s", name);
    char path[128];
    snprintf(path, sizeof(path), "romfs:/gfx/%s.t3x", name);
    s->tex.sheet = C2D_SpriteSheetLoad(path);
    s->used = true;
    s->bytes = 0;
    if (s->tex.sheet) {
        C2D_Image loaded = C2D_SpriteSheetGetImage(s->tex.sheet, 0);
        if (loaded.tex) s->bytes = (u32)loaded.tex->size;
        g_tex_count++;
        g_tex_bytes += s->bytes;
        if (g_tex_count > g_tex_count_peak) g_tex_count_peak = g_tex_count;
        if (g_tex_bytes > g_tex_bytes_peak) g_tex_bytes_peak = g_tex_bytes;
    }
    /* Las capas de personajes se escalan ~1.00-1.02 al respirar/hablar. En
     * Godot el filtro es bilineal; tex3ds no guarda filtro, asi que se aplica
     * GPU_LINEAR en tiempo de ejecucion para evitar saltos de pixel (nearest). */
    if (s->tex.sheet && strncmp(name, "nb_actor_", 9) == 0) {
        C2D_Image image = C2D_SpriteSheetGetImage(s->tex.sheet, 0);
        if (image.tex) C3D_TexSetFilter(image.tex, GPU_LINEAR, GPU_LINEAR);
    }
    /* La nube de polvo original se remuestrea a 24x22 y se dibuja a
     * 2.5-5.7 px. Con GPU_NEAREST tex3ds muestrea texels sueltos y las motas
     * salen como puntos duros de 1-2 px; GPU_LINEAR conserva el alfa suave. */
    if (s->tex.sheet && strcmp(name, "c_other_particle") == 0) {
        C2D_Image image = C2D_SpriteSheetGetImage(s->tex.sheet, 0);
        if (image.tex) C3D_TexSetFilter(image.tex, GPU_LINEAR, GPU_LINEAR);
    }
    return s->tex.sheet ? &s->tex : NULL;
}

void tex_release(const char *name) {
    if (!name || !name[0]) return;
    for (int i = 0; i < MAX_TEX; i++) {
        if (!g_tex[i].used || strcmp(g_tex[i].name, name) != 0) continue;
        if (g_tex[i].tex.sheet) {
            C2D_SpriteSheetFree(g_tex[i].tex.sheet);
            if (g_tex_count > 0) g_tex_count--;
            if (g_tex_bytes >= g_tex[i].bytes) g_tex_bytes -= g_tex[i].bytes;
            else g_tex_bytes = 0;
        }
        memset(&g_tex[i], 0, sizeof(g_tex[i]));
        return;
    }
}

/* ------------------------------------------------------------------ */
/* Dibujo de texturas                                                  */
/* ------------------------------------------------------------------ */
static C2D_Image tex_image(Tex *t) {
    return C2D_SpriteSheetGetImage(t->sheet, 0);
}

void draw_tex(Tex *t, float x, float y, float w, float h) {
    if (!t || !t->sheet) return;
    C2D_Image im = tex_image(t);
    if (im.subtex->width == 0 || im.subtex->height == 0) return;
    C2D_DrawImageAt(im, x, y, 0.0f, NULL, w / im.subtex->width, h / im.subtex->height);
}

void draw_tex_rot(Tex *t, float x, float y, float w, float h, float radians) {
    if (!t || !t->sheet) return;
    C2D_Image im = tex_image(t);
    if (im.subtex->width == 0 || im.subtex->height == 0) return;
    C2D_DrawImageAtRotated(im, x + w * 0.5f, y + h * 0.5f, 0.0f,
                           radians, NULL, w / im.subtex->width,
                           h / im.subtex->height);
}

void draw_tex_rot_a(Tex *t, float x, float y, float w, float h, float radians,
                    float alpha) {
    if (!t || !t->sheet) return;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    C2D_Image im = tex_image(t);
    if (im.subtex->width == 0 || im.subtex->height == 0) return;
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, alpha);
    C2D_DrawImageAtRotated(im, x + w * 0.5f, y + h * 0.5f, 0.0f,
                           radians, &tint, w / im.subtex->width,
                           h / im.subtex->height);
}

void draw_tex_a(Tex *t, float x, float y, float w, float h, float alpha) {
    if (!t || !t->sheet) return;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    C2D_Image im = tex_image(t);
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, alpha);
    C2D_DrawImageAt(im, x, y, 0.0f, &tint, w / im.subtex->width, h / im.subtex->height);
}

void draw_tex_tint(Tex *t, float x, float y, float w, float h, u32 color, float blend) {
    if (!t || !t->sheet) return;
    C2D_Image im = tex_image(t);
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, color, blend);
    C2D_DrawImageAt(im, x, y, 0.0f, &tint, w / im.subtex->width, h / im.subtex->height);
}

/* Igual que draw_tex_tint, rotando alrededor del centro (particulas). */
void draw_tex_tint_rot(Tex *t, float x, float y, float w, float h, float radians,
                       u32 color, float blend) {
    if (!t || !t->sheet) return;
    C2D_Image im = tex_image(t);
    if (im.subtex->width == 0 || im.subtex->height == 0) return;
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, color, blend);
    C2D_DrawImageAtRotated(im, x + w * 0.5f, y + h * 0.5f, 0.0f,
                           radians, &tint, w / im.subtex->width,
                           h / im.subtex->height);
}

void draw_tex_additive(Tex *t, float x, float y, float w, float h) {
    if (!t || !t->sheet) return;
    /* Flush around the blend-state change so other queued sprites retain the
     * standard alpha blend. Used for Godot PointLight2D's additive light. */
    C2D_Flush();
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE,
                   GPU_SRC_ALPHA, GPU_ONE);
    draw_tex(t, x, y, w, h);
    C2D_Flush();
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA);
}

void draw_rect(float x, float y, float w, float h, u32 color) {
    C2D_DrawRectSolid(x, y, 0.0f, w, h, color);
}

/* ------------------------------------------------------------------ */
/* Fuentes bitmap                                                      */
/* ------------------------------------------------------------------ */
#define MAX_FONTS 32

typedef struct {
    char name[16];
    Font font;
    bool used;
} FontSlot;

static FontSlot g_fonts[MAX_FONTS];

Font *font_get(const char *name) {
    int free_slot = -1;
    for (int i = 0; i < MAX_FONTS; i++) {
        if (g_fonts[i].used) {
            if (strcmp(g_fonts[i].name, name) == 0) return &g_fonts[i].font;
        } else if (free_slot < 0) {
            free_slot = i;
        }
    }
    if (free_slot < 0) return NULL;

    FontSlot *s = &g_fonts[free_slot];
    char path[96];
    snprintf(path, sizeof(path), "romfs:/fonts/%s.t3x", name);
    C2D_SpriteSheet sheet = C2D_SpriteSheetLoad(path);
    if (!sheet) return NULL;
    snprintf(path, sizeof(path), "romfs:/fonts/%s.fnt", name);
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        C2D_SpriteSheetFree(sheet);
        return NULL;
    }
    char magic[4];
    u32 line_h = 0, ascent = 0, count = 0;
    if (fread(magic, 1, 4, fp) != 4 || memcmp(magic, "FNT1", 4) != 0 ||
        fread(&line_h, 4, 1, fp) != 1 || fread(&ascent, 4, 1, fp) != 1 ||
        fread(&count, 4, 1, fp) != 1 || count > 512) {
        fclose(fp);
        C2D_SpriteSheetFree(sheet);
        return NULL;
    }
    Glyph *glyphs = (Glyph *)calloc(count, sizeof(Glyph));
    if (!glyphs) {
        fclose(fp);
        C2D_SpriteSheetFree(sheet);
        return NULL;
    }
    /* Formato de cada glifo: u32 cp, u16 x,y,w,h, s16 xoff,yoff,xadv (18 bytes) */
    for (u32 i = 0; i < count; i++) {
        u8 raw[18];
        if (fread(raw, 1, 18, fp) != 18) { count = i; break; }
        Glyph *g = &glyphs[i];
        memcpy(&g->cp, raw + 0, 4);
        memcpy(&g->x, raw + 4, 2);
        memcpy(&g->y, raw + 6, 2);
        memcpy(&g->w, raw + 8, 2);
        memcpy(&g->h, raw + 10, 2);
        memcpy(&g->xoff, raw + 12, 2);
        memcpy(&g->yoff, raw + 14, 2);
        memcpy(&g->xadv, raw + 16, 2);
    }
    fclose(fp);

    /* Guardar la hoja dentro de un Tex reservado en la cache de texturas */
    Tex *tex = NULL;
    for (int i = 0; i < MAX_TEX; i++) {
        if (!g_tex[i].used) {
            snprintf(g_tex[i].name, sizeof(g_tex[i].name), "font_%s", name);
            g_tex[i].tex.sheet = sheet;
            g_tex[i].used = true;
            tex = &g_tex[i].tex;
            break;
        }
    }
    if (!tex) {
        free(glyphs);
        C2D_SpriteSheetFree(sheet);
        return NULL;
    }

    snprintf(s->name, sizeof(s->name), "%s", name);
    s->font.tex = tex;
    C2D_Image atlas = C2D_SpriteSheetGetImage(sheet, 0);
    if (atlas.tex) C3D_TexSetFilter(atlas.tex, GPU_LINEAR, GPU_LINEAR);
    s->font.line_h = (int)line_h;
    s->font.ascent = (int)ascent;
    s->font.count = (int)count;
    s->font.glyphs = glyphs;
    s->used = true;
    return &s->font;
}

static const Glyph *find_glyph(const Font *f, u32 cp) {
    for (int i = 0; i < f->count; i++) {
        if (f->glyphs[i].cp == cp) return &f->glyphs[i];
    }
    return NULL;
}

/* Decodifica un caracter UTF-8 y avanza el puntero */
static u32 utf8_next(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    u32 c = *s++;
    if (c < 0x80) {
        /* nada */
    } else if ((c & 0xE0) == 0xC0 && (s[0] & 0xC0) == 0x80) {
        c = ((c & 0x1F) << 6) | (s[0] & 0x3F);
        s += 1;
    } else if ((c & 0xF0) == 0xE0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) {
        c = ((c & 0x0F) << 12) | ((s[0] & 0x3F) << 6) | (s[1] & 0x3F);
        s += 2;
    } else if ((c & 0xF8) == 0xF0) {
        c = '?';
        if ((s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) s += 3;
    } else {
        c = '?';
    }
    *ps = (const char *)s;
    return c;
}

static void draw_glyph(Font *f, const Glyph *g, float px, float py, u32 color, float scale) {
    if (g->w == 0 || g->h == 0) return;
    C2D_Image full = tex_image(f->tex);
    const Tex3DS_SubTexture *fs = full.subtex;
    /* Subtextura del glifo dentro del atlas */
    Tex3DS_SubTexture sub = *fs;
    float upp = (fs->right - fs->left) / (float)fs->width;
    float vpp = (fs->bottom - fs->top) / (float)fs->height;
    sub.width = g->w;
    sub.height = g->h;
    sub.left = fs->left + g->x * upp;
    sub.right = sub.left + g->w * upp;
    sub.top = fs->top + g->y * vpp;
    sub.bottom = sub.top + g->h * vpp;

    C2D_Image img;
    img.subtex = &sub;
    img.tex = full.tex;

    C2D_ImageTint tint;
    /*
     * En citro2d, con blend = 1.0 el RGB del vertice SUSTITUYE al RGB de la
     * textura y el alfa se multiplica. El atlas es LA8 (L=255, A=glifo), asi
     * que el resultado es el glifo con el color pedido.
     */
    C2D_PlainImageTint(&tint, color, 1.0f);
    float dx = px + g->xoff * scale, dy = py + g->yoff * scale;
    if (scale == 1.0f) { /* 1:1: alinear al pixel para que quede nitido */
        dx = floorf(dx + 0.5f);
        dy = floorf(dy + 0.5f);
    }
    C2D_DrawImageAt(img, dx, dy, 0.0f, &tint, scale, scale);
}

/* Atlas disponibles por familia (FONT_VARIANTS en assets_manifest.py). */
static const struct { const char *name; int px; int sizes[6]; } k_font_sizes[] = {
    { "body",   16, { 8, 11, 13 } },
    { "small",  12, { 8, 9, 10 } },
    { "large",  22, { 17 } },
    { "title",  26, { 9, 17, 23 } },
    { "funny",  16, { 8, 10, 12, 14, 22, 28 } },
    { "dialog", 26, { 12 } },
};

/* Cambia la fuente base por el atlas mas cercano al tamano pedido, para
 * dibujar los glifos casi 1:1. Solo afecta al dibujo: medidas y saltos de
 * linea siguen la fuente base. */
static void font_pick(Font **f, float *scale) {
    for (int i = 0; i < MAX_FONTS; i++) {
        if (&g_fonts[i].font != *f) continue;
        for (size_t k = 0; k < sizeof(k_font_sizes) / sizeof(k_font_sizes[0]); k++) {
            if (strcmp(g_fonts[i].name, k_font_sizes[k].name) != 0) continue;
            const float want = k_font_sizes[k].px * *scale;
            int best = k_font_sizes[k].px;
            for (int j = 0; j < 6 && k_font_sizes[k].sizes[j]; j++) {
                const int px = k_font_sizes[k].sizes[j];
                if (fabsf(px - want) < fabsf(best - want)) best = px;
            }
            if (best != k_font_sizes[k].px) {
                char name[16];
                snprintf(name, sizeof(name), "%s_%d", k_font_sizes[k].name, best);
                Font *v = font_get(name);
                if (v) { *f = v; *scale = want / best; }
            }
            if (fabsf(*scale - 1.0f) <= 0.06f) *scale = 1.0f;
            return;
        }
        return;
    }
}

void text_measure(Font *f, const char *s, float scale, TextMetrics *out) {
    if (!out) return;
    out->advance = 0.0f;
    out->x0 = out->x1 = 0.0f;
    out->y0 = out->y1 = 0.0f;
    out->has_ink = false;
    if (!f || !s) return;
    float pen = 0.0f;
    const char *p = s;
    while (*p) {
        u32 cp = utf8_next(&p);
        if (cp == '\r' || cp == '\n') continue;
        const Glyph *g = find_glyph(f, cp);
        if (!g) {
            pen += f->ascent * 0.5f * scale;
            continue;
        }
        if (g->w > 0 && g->h > 0) {
            const float gx0 = pen + g->xoff * scale;
            const float gx1 = gx0 + g->w * scale;
            const float gy0 = g->yoff * scale;
            const float gy1 = gy0 + g->h * scale;
            if (!out->has_ink) {
                out->x0 = gx0; out->x1 = gx1;
                out->y0 = gy0; out->y1 = gy1;
                out->has_ink = true;
            } else {
                if (gx0 < out->x0) out->x0 = gx0;
                if (gx1 > out->x1) out->x1 = gx1;
                if (gy0 < out->y0) out->y0 = gy0;
                if (gy1 > out->y1) out->y1 = gy1;
            }
        }
        pen += g->xadv * scale;
    }
    out->advance = pen;
    if (!out->has_ink) {
        out->x0 = out->x1 = 0.0f;
        out->y0 = out->y1 = f->line_h * scale;
    }
}

float text_width(Font *f, const char *s, float scale) {
    if (!f || !s) return 0.0f;
    float w = 0.0f;
    const char *p = s;
    while (*p) {
        u32 cp = utf8_next(&p);
        if (cp == '\n') { w = 0.0f; continue; }
        const Glyph *g = find_glyph(f, cp);
        if (g) w += g->xadv * scale;
        else w += f->ascent * 0.5f * scale;
    }
    return w;
}

float text_draw(Font *f, const char *s, float x, float y, u32 color, float scale) {
    if (!f || !s) return 0.0f;
    Font *sharp = f;
    float sharp_scale = scale;
    font_pick(&sharp, &sharp_scale);
    float pen = x;
    const char *p = s;
    while (*p) {
        u32 cp = utf8_next(&p);
        if (cp == '\r') continue;
        const Glyph *g = find_glyph(f, cp);
        if (!g) continue;
        const Glyph *sg = sharp == f ? g : find_glyph(sharp, cp);
        if (sg) draw_glyph(sharp, sg, pen, y, color, sharp_scale);
        pen += g->xadv * scale;
    }
    return pen - x;
}

float text_draw_center(Font *f, const char *s, float cx, float y, u32 color, float scale) {
    float w = text_width(f, s, scale);
    text_draw(f, s, cx - w * 0.5f, y, color, scale);
    return w;
}

float text_draw_right(Font *f, const char *s, float rx, float y, u32 color, float scale) {
    float w = text_width(f, s, scale);
    text_draw(f, s, rx - w, y, color, scale);
    return w;
}

static float wrap_layout(Font *f, const char *s, float x, float y, float max_w,
                         float line_gap, u32 color, int align, float scale, bool draw) {
    if (!f || !s) return 0.0f;
    float line_h = f->line_h * scale + line_gap;
    float cy = y;
    const char *p = s;
    char line[512];

    while (*p) {
        /* Extraer la siguiente linea explicita */
        const char *nl = strchr(p, '\n');
        int len = nl ? (int)(nl - p) : (int)strlen(p);
        if (len > (int)sizeof(line) - 1) len = (int)sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        if (nl) p = nl + 1; else p += strlen(p);

        /* Quitar \r final */
        while (len > 0 && line[len - 1] == '\r') line[--len] = '\0';

        /* Linea en blanco explicita: avanza una linea */
        if (len == 0) {
            cy += line_h;
            continue;
        }

        /* Partir en palabras para ajustar a max_w */
        int start = 0;
        while (start <= len) {
            /* Saltar espacios iniciales */
            while (start < len && line[start] == ' ') start++;
            if (start >= len) break;

            int best = len;     /* final de la linea a dibujar */
            int next = len;     /* inicio de la siguiente */
            /* Buscar el ultimo espacio que quepa dentro de max_w */
            float cur_w = 0.0f;
            int i = start;
            int last_space = -1;
            while (i < len) {
                if (line[i] == ' ') {
                    if (cur_w <= max_w) {
                        last_space = i;
                    }
                }
                /* medir caracter */
                const char *cp_ptr = line + i;
                u32 cp = utf8_next(&cp_ptr);
                int clen = (int)(cp_ptr - (line + i));
                const Glyph *g = find_glyph(f, cp);
                float adv = g ? g->xadv * scale : 0.0f;
                if (cur_w + adv > max_w && i > start) {
                    if (last_space > start) {
                        best = last_space;
                        next = last_space + 1;
                    } else {
                        best = i;       /* palabra mas larga que max_w: cortar */
                        next = i;
                    }
                    break;
                }
                cur_w += adv;
                i += clen;
            }
            if (best == len) {
                /* La linea entera cabe */
                next = len;
            }

            /* Recortar espacios al final de lo que se dibuja */
            int b = best;
            while (b > start && line[b - 1] == ' ') b--;
            char saved = line[b];
            line[b] = '\0';
            float lw = text_width(f, line + start, scale);
            float px = x;
            if (align == 1) px = x + (max_w - lw) * 0.5f;
            else if (align == 2) px = x + max_w - lw;
            if (draw) text_draw(f, line + start, px, cy, color, scale);
            line[b] = saved;

            cy += line_h;
            start = next;
            if (next >= len) break;
        }
    }
    return cy - y;
}

float text_draw_wrap(Font *f, const char *s, float x, float y, float max_w,
                     float line_gap, u32 color, int align, float scale) {
    return wrap_layout(f, s, x, y, max_w, line_gap, color, align, scale, true);
}

float text_wrap_height(Font *f, const char *s, float max_w, float line_gap, float scale) {
    return wrap_layout(f, s, 0.0f, 0.0f, max_w, line_gap, 0, 0, scale, false);
}

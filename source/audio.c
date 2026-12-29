/*
 * audio.c — Musica en streaming y efectos puntuales con ndsp (libctru).
 *
 * Los ficheros de romfs:/audio son WAV PCM16 mono (los genera build_romfs.py).
 * Canal 0: musica (4 buffers en anillo, bucle continuo).
 * Canales 1..5: efectos; canal 6: voz activa; canales 7..11: voces
 * independientes de los cinco personajes del final de Henry; canal 12:
 * voz propia de las llamadas telefonicas (Rough 03 a pitch 2.5).
 */
#include "audio.h"

#define MUSIC_CH        0
#define SFX_CH_FIRST    1
#define SFX_CH_COUNT    5
#define SIREN_CH        (SFX_CH_FIRST + SFX_CH_COUNT - 1)
#define VOICE_CH        (SFX_CH_FIRST + SFX_CH_COUNT)
#define HENRY_VOICE_CH_FIRST (VOICE_CH + 1)
#define HENRY_VOICE_COUNT 5
#define PHONE_VOICE_CH (HENRY_VOICE_CH_FIRST + HENRY_VOICE_COUNT)
#define AUDIO_LAST_CH PHONE_VOICE_CH
#define SFX_CACHE_COUNT 64
#define MUSIC_BUFS      4
#define MUSIC_BUF_SAMPLES 4096

/* ------------------------------------------------------------------ */
/* Estructuras                                                         */
/* ------------------------------------------------------------------ */
typedef struct {
    u32 data_off;      /* offset del bloque "data" dentro del WAV */
    u32 data_size;     /* bytes de datos PCM */
    u32 rate;
} WavInfo;

typedef struct {
    FILE *fp;
    WavInfo info;
    u32 pos;           /* bytes leidos del bloque data */
    bool active;
    bool loop;
    bool failed;
    char name[24];     /* pista actual, para no reiniciarla si ya suena */
} MusicState;

typedef struct {
    char name[24];
    s16 *pcm;          /* linearAlloc */
    u32 nsamples;
    u32 rate;
    bool used;
} SfxEntry;

typedef struct {
    ndspWaveBuf wb;
    bool configured;
    bool looping;
    bool playing;
    bool female;
    bool current_default_rough;
    int voice_index;
    float pitch;
} HenryVoice;

static MusicState g_music;
static ndspWaveBuf g_music_wb[MUSIC_BUFS];
static s16 *g_music_mem = NULL;
static bool g_audio_ok = false;

static SfxEntry g_sfx[SFX_CACHE_COUNT];
static ndspWaveBuf g_sfx_wb[SFX_CH_COUNT];
static char g_sfx_channel_names[SFX_CH_COUNT][24];
static ndspWaveBuf g_voice_wb;
static int g_sfx_next = 0;
static bool g_voice_configured = false;
static bool g_voice_loop = false;
static bool g_voice_playing = false;
static bool g_voice_female = false;
static bool g_voice_doppel = false;
static bool g_voice_agent = false;
static bool g_voice_first_rough = false;
static float g_voice_pitch = 1.0f;
static int g_voice_index = 0;
static HenryVoice g_henry_voice[HENRY_VOICE_COUNT];
static ndspWaveBuf g_phone_voice_wb;

static float g_music_vol = 0.65f;
static float g_music_pitch = 1.0f;
static float g_sfx_vol = 0.90f;
static bool g_ndsp_started = false;
static char g_audio_error[80];
static char g_audio_status[80];
static s16 *g_test_tone = NULL;
static ndspWaveBuf g_test_tone_wb;

static void voice_queue_next(void);
static void henry_voice_queue_next(int actor);
static SfxEntry *sfx_load(const char *name);

static int random_voice_index(void) {
    const unsigned int range = (unsigned int)RAND_MAX + 1u;
    const unsigned int limit = range - (range % 4u);
    unsigned int value;
    do {
        value = (unsigned int)rand();
    } while (value >= limit);
    return (int)(value % 4u);
}

const char *audio_error(void) {
    return g_audio_error;
}

const char *audio_status(void) {
    return g_audio_status;
}

static u16 rd16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }
static u32 rd32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

/* ------------------------------------------------------------------ */
/* Lectura de cabecera WAV (PCM16 mono)                                */
/* ------------------------------------------------------------------ */
static bool wav_parse(FILE *fp, WavInfo *out) {
    u8 hdr[12];
    if (fread(hdr, 1, 12, fp) != 12) return false;
    if (memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) return false;
    bool have_fmt = false;
    u16 channels = 0, bits = 0;
    for (int guard = 0; guard < 16; guard++) {
        u8 ch[8];
        if (fread(ch, 1, 8, fp) != 8) return false;
        u32 size = rd32(ch + 4);
        if (memcmp(ch, "fmt ", 4) == 0) {
            u8 fmt[24];
            u32 n = size < sizeof(fmt) ? size : (u32)sizeof(fmt);
            if (fread(fmt, 1, n, fp) != n) return false;
            u16 format = rd16(fmt + 0);
            channels = rd16(fmt + 2);
            out->rate = rd32(fmt + 4);
            bits = rd16(fmt + 14);
            if (format != 1 || channels != 1 || bits != 16) return false;
            have_fmt = true;
            if (size > n) fseek(fp, (long)(size - n), SEEK_CUR);
        } else if (memcmp(ch, "data", 4) == 0) {
            out->data_off = (u32)ftell(fp);
            out->data_size = size;
            return have_fmt;
        } else {
            fseek(fp, (long)size + (long)(size & 1), SEEK_CUR);
        }
    }
    return false;
}

/* ------------------------------------------------------------------ */
/* Volumen                                                             */
/* ------------------------------------------------------------------ */
static void apply_mix(int ch, float vol) {
    float mix[13];
    memset(mix, 0, sizeof(mix));
    mix[0] = vol;
    mix[1] = vol;
    ndspChnSetMix(ch, mix);
}

void audio_set_music_vol(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    g_music_vol = v;
    if (g_audio_ok) apply_mix(MUSIC_CH, g_music_vol);
}

void audio_set_sfx_vol(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    g_sfx_vol = v;
    if (g_audio_ok) {
        for (int i = 0; i < SFX_CH_COUNT; i++) apply_mix(SFX_CH_FIRST + i, g_sfx_vol);
        apply_mix(VOICE_CH, g_sfx_vol);
        for (int i = 0; i < HENRY_VOICE_COUNT; i++)
            apply_mix(HENRY_VOICE_CH_FIRST + i, g_sfx_vol);
        apply_mix(PHONE_VOICE_CH, g_sfx_vol);
    }
}

/* ------------------------------------------------------------------ */
/* Inicio / fin                                                        */
/* ------------------------------------------------------------------ */
void audio_init(void) {
    memset(&g_music, 0, sizeof(g_music));
    memset(g_sfx, 0, sizeof(g_sfx));
    memset(g_music_wb, 0, sizeof(g_music_wb));
    memset(g_sfx_wb, 0, sizeof(g_sfx_wb));
    memset(g_sfx_channel_names, 0, sizeof(g_sfx_channel_names));
    memset(&g_voice_wb, 0, sizeof(g_voice_wb));
    memset(&g_phone_voice_wb, 0, sizeof(g_phone_voice_wb));
    memset(&g_test_tone_wb, 0, sizeof(g_test_tone_wb));
    g_voice_configured = false;
    g_voice_loop = false;
    g_voice_playing = false;
    g_voice_first_rough = false;
    memset(g_henry_voice, 0, sizeof(g_henry_voice));
    g_audio_error[0] = '\0';
    snprintf(g_audio_status, sizeof(g_audio_status), "NDSP iniciando");

    Result result = ndspInit();
    if (R_FAILED(result)) {
        g_audio_ok = false;
        snprintf(g_audio_error, sizeof(g_audio_error), "NDSP init fallo: 0x%08lX",
                 (unsigned long)result);
        snprintf(g_audio_status, sizeof(g_audio_status), "%s", g_audio_error);
        return;
    }
    g_ndsp_started = true;
    g_audio_ok = true;
    ndspSetMasterVol(1.0f);
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    for (int i = 0; i <= AUDIO_LAST_CH; i++) {
        ndspChnSetInterp(i, NDSP_INTERP_LINEAR);
        ndspChnSetFormat(i, NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(i, 22050.0f);
    }
    apply_mix(MUSIC_CH, g_music_vol);
    for (int i = 0; i < SFX_CH_COUNT; i++) apply_mix(SFX_CH_FIRST + i, g_sfx_vol);
    apply_mix(VOICE_CH, g_sfx_vol);
    for (int i = 0; i < HENRY_VOICE_COUNT; i++)
        apply_mix(HENRY_VOICE_CH_FIRST + i, g_sfx_vol);
    apply_mix(PHONE_VOICE_CH, g_sfx_vol);

    g_music_mem = (s16 *)linearAlloc(MUSIC_BUFS * MUSIC_BUF_SAMPLES * sizeof(s16));
    if (!g_music_mem) {
        g_audio_ok = false;
        snprintf(g_audio_error, sizeof(g_audio_error), "Sin memoria para audio");
        snprintf(g_audio_status, sizeof(g_audio_status), "%s", g_audio_error);
        ndspExit();
        g_ndsp_started = false;
    }
}

void audio_exit(void) {
    if (g_audio_ok) {
        ndspChnWaveBufClear(MUSIC_CH);
        for (int i = 0; i < SFX_CH_COUNT; i++) ndspChnWaveBufClear(SFX_CH_FIRST + i);
        ndspChnWaveBufClear(VOICE_CH);
        for (int i = 0; i < HENRY_VOICE_COUNT; i++)
            ndspChnWaveBufClear(HENRY_VOICE_CH_FIRST + i);
        ndspChnWaveBufClear(PHONE_VOICE_CH);
    }
    if (g_music.fp) {
        fclose(g_music.fp);
        g_music.fp = NULL;
    }
    for (int i = 0; i < SFX_CACHE_COUNT; i++) {
        if (g_sfx[i].used && g_sfx[i].pcm) linearFree(g_sfx[i].pcm);
        g_sfx[i].used = false;
    }
    if (g_test_tone) {
        linearFree(g_test_tone);
        g_test_tone = NULL;
    }
    if (g_music_mem) {
        linearFree(g_music_mem);
        g_music_mem = NULL;
    }
    if (g_ndsp_started) {
        ndspExit();
        g_ndsp_started = false;
    }
    g_audio_ok = false;
}

/* ------------------------------------------------------------------ */
/* Musica en streaming                                                 */
/* ------------------------------------------------------------------ */
static void music_fill_and_queue(int idx) {
    MusicState *m = &g_music;
    ndspWaveBuf *wb = &g_music_wb[idx];
    s16 *dst = (s16 *)wb->data_pcm16; /* ya asignado en audio_music */
    if (!dst) dst = g_music_mem + idx * MUSIC_BUF_SAMPLES;
    wb->data_pcm16 = dst;

    u32 bytes = MUSIC_BUF_SAMPLES * (u32)sizeof(s16);
    if (m->info.data_size == 0 || !m->fp) {
        wb->nsamples = 0;
        return;
    }
    if (m->pos >= m->info.data_size) {
        if (!m->loop) return;
        m->pos = 0;
        fseek(m->fp, (long)m->info.data_off, SEEK_SET);
    }
    u32 remain = m->info.data_size - m->pos;
    if (bytes > remain) {
        bytes = remain;
        if (m->loop) {
            /* Al final del bucle: rellenar el resto con el principio */
            u32 got = (u32)fread(dst, 1, bytes, m->fp);
            u32 need = MUSIC_BUF_SAMPLES * (u32)sizeof(s16) - got;
            fseek(m->fp, (long)m->info.data_off, SEEK_SET);
            u32 got2 = (u32)fread((u8 *)dst + got, 1, need, m->fp);
            m->pos = got2;
            wb->nsamples = (got + got2) / (u32)sizeof(s16);
            DSP_FlushDataCache(dst, got + got2);
            ndspChnWaveBufAdd(MUSIC_CH, wb);
            return;
        }
    }
    u32 got = (u32)fread(dst, 1, bytes, m->fp);
    if (got == 0) return;
    m->pos += got;
    wb->nsamples = got / (u32)sizeof(s16);
    DSP_FlushDataCache(dst, got);
    ndspChnWaveBufAdd(MUSIC_CH, wb);
}

void audio_music(const char *name) {
    if (!g_audio_ok) return;

    /* Si ya suena esa misma musica, no reiniciar */
    if (g_music.active && g_music.fp && name && strcmp(g_music.name, name) == 0) {
        return;
    }

    /* Parar la actual */
    ndspChnWaveBufClear(MUSIC_CH);
    if (g_music.fp) {
        fclose(g_music.fp);
        g_music.fp = NULL;
    }
    memset(&g_music, 0, sizeof(g_music));
    memset(g_music_wb, 0, sizeof(g_music_wb));
    g_music_pitch = 1.0f;
    if (!name || !name[0]) return;

    char path[96];
    snprintf(path, sizeof(path), "romfs:/audio/%s.wav", name);
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        snprintf(g_audio_error, sizeof(g_audio_error), "Falta %s.wav", name);
        snprintf(g_audio_status, sizeof(g_audio_status), "%s", g_audio_error);
        return;
    }
    WavInfo info;
    memset(&info, 0, sizeof(info));
    if (!wav_parse(fp, &info) || info.data_size == 0) {
        fclose(fp);
        snprintf(g_audio_error, sizeof(g_audio_error), "WAV invalido: %s", name);
        snprintf(g_audio_status, sizeof(g_audio_status), "%s", g_audio_error);
        return;
    }
    g_music.fp = fp;
    g_music.info = info;
    g_music.pos = 0;
    g_music.active = true;
    g_music.loop = true;
    snprintf(g_music.name, sizeof(g_music.name), "%s", name);

    ndspChnSetFormat(MUSIC_CH, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(MUSIC_CH, (float)info.rate * g_music_pitch);
    apply_mix(MUSIC_CH, g_music_vol);

    for (int i = 0; i < MUSIC_BUFS; i++) {
        s16 *mem = g_music_mem + i * MUSIC_BUF_SAMPLES;
        g_music_wb[i].data_pcm16 = mem;
        g_music_wb[i].nsamples = 0;
        g_music_wb[i].looping = false;
        /* Rellenar y encolar */
        u32 bytes = MUSIC_BUF_SAMPLES * (u32)sizeof(s16);
        if (g_music.pos >= info.data_size) g_music.pos = 0;
        u32 remain = info.data_size - g_music.pos;
        if (bytes > remain) bytes = remain;
        u32 got = (u32)fread(mem, 1, bytes, fp);
        if (got == 0) break;
        g_music.pos += got;
        g_music_wb[i].nsamples = got / (u32)sizeof(s16);
        DSP_FlushDataCache(mem, got);
        ndspChnWaveBufAdd(MUSIC_CH, &g_music_wb[i]);
    }
    ndspChnSetPaused(MUSIC_CH, false);
    g_audio_error[0] = '\0';
    snprintf(g_audio_status, sizeof(g_audio_status), "Musica %s encolada", name);
}

void audio_music_pitch(float pitch) {
    if (pitch < 0.25f) pitch = 0.25f;
    if (pitch > 2.0f) pitch = 2.0f;
    g_music_pitch = pitch;
    if (g_audio_ok && g_music.active)
        ndspChnSetRate(MUSIC_CH, (float)g_music.info.rate * g_music_pitch);
}

void audio_test_music(void) {
    char name[sizeof(g_music.name)];
    snprintf(name, sizeof(name), "%s", g_music.name[0] ? g_music.name : "music_menu");
    audio_music(NULL);
    audio_music(name);
}

void audio_test_tone(void) {
    if (!g_audio_ok) {
        snprintf(g_audio_status, sizeof(g_audio_status), "NDSP no disponible");
        return;
    }
    const int ch = SFX_CH_FIRST + SFX_CH_COUNT - 1;
    const u32 rate = 22050;
    const u32 samples = rate / 2;
    if (!g_test_tone) {
        g_test_tone = (s16 *)linearAlloc(samples * sizeof(s16));
        if (!g_test_tone) {
            snprintf(g_audio_status, sizeof(g_audio_status), "Sin memoria para tono");
            return;
        }
        for (u32 i = 0; i < samples; i++) {
            float fade = 1.0f;
            if (i < 500) fade = (float)i / 500.0f;
            if (i > samples - 500) fade = (float)(samples - i) / 500.0f;
            float phase = 6.28318530718f * 880.0f * (float)i / (float)rate;
            g_test_tone[i] = (s16)(sinf(phase) * 20000.0f * fade);
        }
        DSP_FlushDataCache(g_test_tone, samples * sizeof(s16));
    }
    ndspChnWaveBufClear(ch);
    memset(&g_test_tone_wb, 0, sizeof(g_test_tone_wb));
    g_test_tone_wb.data_pcm16 = g_test_tone;
    g_test_tone_wb.nsamples = samples;
    g_test_tone_wb.looping = false;
    ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(ch, (float)rate);
    apply_mix(ch, 1.0f);
    ndspChnWaveBufAdd(ch, &g_test_tone_wb);
    ndspChnSetPaused(ch, false);
    snprintf(g_audio_status, sizeof(g_audio_status), "Tono NDSP 880 Hz enviado (0.5 s)");
}

void audio_update(void) {
    if (!g_audio_ok) return;
    if (g_voice_playing && g_voice_wb.status == NDSP_WBUF_DONE) {
        g_voice_playing = false;
        g_voice_index = random_voice_index();
        if (g_voice_loop) voice_queue_next();
    }
    for (int i = 0; i < HENRY_VOICE_COUNT; i++) {
        HenryVoice *voice = &g_henry_voice[i];
        if (!voice->playing || voice->wb.status != NDSP_WBUF_DONE) continue;
        voice->playing = false;
        voice->current_default_rough = false;
        voice->voice_index = random_voice_index();
        voice->pitch = voice->female ? 1.0f : 1.2f;
        if (voice->looping) henry_voice_queue_next(i);
    }
    if (g_music.active && g_music.fp) {
        for (int i = 0; i < MUSIC_BUFS; i++) {
            if (g_music_wb[i].status == NDSP_WBUF_DONE) {
                music_fill_and_queue(i);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Efectos                                                             */
/* ------------------------------------------------------------------ */
static SfxEntry *sfx_load(const char *name) {
    for (int i = 0; i < SFX_CACHE_COUNT; i++) {
        if (g_sfx[i].used && strcmp(g_sfx[i].name, name) == 0) {
            return g_sfx[i].pcm ? &g_sfx[i] : NULL;
        }
    }
    int slot = -1;
    for (int i = 0; i < SFX_CACHE_COUNT; i++) {
        if (!g_sfx[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return NULL;
    SfxEntry *e = &g_sfx[slot];
    snprintf(e->name, sizeof(e->name), "%s", name);
    e->used = true;
    e->pcm = NULL;

    char path[96];
    snprintf(path, sizeof(path), "romfs:/audio/%s.wav", name);
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        snprintf(g_audio_error, sizeof(g_audio_error), "Falta %s.wav", name);
        snprintf(g_audio_status, sizeof(g_audio_status), "%s", g_audio_error);
        return NULL;
    }
    WavInfo info;
    memset(&info, 0, sizeof(info));
    if (!wav_parse(fp, &info) || info.data_size == 0) {
        fclose(fp);
        snprintf(g_audio_error, sizeof(g_audio_error), "WAV invalido: %s", name);
        snprintf(g_audio_status, sizeof(g_audio_status), "%s", g_audio_error);
        return NULL;
    }
    u32 bytes = (info.data_size + 127u) & ~127u;
    s16 *mem = (s16 *)linearAlloc(bytes);
    if (!mem) {
        fclose(fp);
        snprintf(g_audio_error, sizeof(g_audio_error), "Sin memoria para %s", name);
        snprintf(g_audio_status, sizeof(g_audio_status), "%s", g_audio_error);
        return NULL;
    }
    u32 got = (u32)fread(mem, 1, info.data_size, fp);
    fclose(fp);
    DSP_FlushDataCache(mem, got);
    e->pcm = mem;
    e->nsamples = got / (u32)sizeof(s16);
    e->rate = info.rate;
    g_audio_error[0] = '\0';
    return e;
}

static void audio_sfx_play(const char *name, float pitch) {
    if (!g_audio_ok || !name) return;
    SfxEntry *e = sfx_load(name);
    if (!e) return;
    const int general_sfx_count = SFX_CH_COUNT - 1;
    int ch = SFX_CH_FIRST + g_sfx_next;
    snprintf(g_sfx_channel_names[g_sfx_next],
             sizeof(g_sfx_channel_names[g_sfx_next]), "%s", name);
    g_sfx_next = (g_sfx_next + 1) % general_sfx_count;

    ndspChnWaveBufClear(ch);
    ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(ch, (float)e->rate * pitch);
    apply_mix(ch, g_sfx_vol);

    ndspWaveBuf *wb = &g_sfx_wb[ch - SFX_CH_FIRST];
    memset(wb, 0, sizeof(*wb));
    wb->data_pcm16 = e->pcm;
    wb->nsamples = e->nsamples;
    wb->looping = false;
    ndspChnWaveBufAdd(ch, wb);
    g_audio_error[0] = '\0';
    snprintf(g_audio_status, sizeof(g_audio_status), "Efecto %s encolado", name);
}

void audio_sfx(const char *name) {
    audio_sfx_play(name, 1.0f);
}

/* Godot AudioStreamPlayer.pitch_scale: misma muestra a otra velocidad/tono. */
void audio_sfx_pitch(const char *name, float pitch) {
    if (pitch < 0.25f) pitch = 0.25f;
    if (pitch > 4.0f) pitch = 4.0f;
    audio_sfx_play(name, pitch);
}

/* Campaing.tscn/Voice: SFX_Rough_Voice_03.wav con pitch_scale=2.5. */
void audio_phone_voice_play(void) {
    if (!g_audio_ok) return;
    SfxEntry *e = sfx_load("sfx_rough_voice_03");
    if (!e) return;
    ndspChnWaveBufClear(PHONE_VOICE_CH);
    ndspChnSetFormat(PHONE_VOICE_CH, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(PHONE_VOICE_CH, (float)e->rate * 2.5f);
    apply_mix(PHONE_VOICE_CH, g_sfx_vol);
    memset(&g_phone_voice_wb, 0, sizeof(g_phone_voice_wb));
    g_phone_voice_wb.data_pcm16 = e->pcm;
    g_phone_voice_wb.nsamples = e->nsamples;
    g_phone_voice_wb.looping = false;
    ndspChnWaveBufAdd(PHONE_VOICE_CH, &g_phone_voice_wb);
    ndspChnSetPaused(PHONE_VOICE_CH, false);
    g_audio_error[0] = '\0';
    snprintf(g_audio_status, sizeof(g_audio_status), "Voz telefono encolada");
}

void audio_phone_voice_stop(void) {
    if (g_audio_ok) {
        ndspChnWaveBufClear(PHONE_VOICE_CH);
        ndspChnSetPaused(PHONE_VOICE_CH, false);
    }
    memset(&g_phone_voice_wb, 0, sizeof(g_phone_voice_wb));
}

void audio_phone_voice_pause(bool paused) {
    if (!g_audio_ok) return;
    ndspChnSetPaused(PHONE_VOICE_CH, paused);
}

void audio_siren_start(void) {
    if (!g_audio_ok) return;
    SfxEntry *e = sfx_load("sfx_siren");
    if (!e) return;
    ndspChnWaveBufClear(SIREN_CH);
    ndspChnSetFormat(SIREN_CH, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(SIREN_CH, (float)e->rate);
    apply_mix(SIREN_CH, g_sfx_vol);
    ndspWaveBuf *wb = &g_sfx_wb[SIREN_CH - SFX_CH_FIRST];
    memset(wb, 0, sizeof(*wb));
    wb->data_pcm16 = e->pcm;
    wb->nsamples = e->nsamples;
    wb->looping = false;
    ndspChnWaveBufAdd(SIREN_CH, wb);
    snprintf(g_sfx_channel_names[SIREN_CH - SFX_CH_FIRST],
             sizeof(g_sfx_channel_names[0]), "sfx_siren");
}

void audio_siren_stop(void) {
    if (!g_audio_ok) return;
    ndspChnWaveBufClear(SIREN_CH);
    g_sfx_channel_names[SIREN_CH - SFX_CH_FIRST][0] = '\0';
}

void audio_sfx_stop(const char *name) {
    if (!g_audio_ok || !name) return;
    for (int i = 0; i < SFX_CH_COUNT; i++) {
        if (strcmp(g_sfx_channel_names[i], name) != 0) continue;
        ndspChnWaveBufClear(SFX_CH_FIRST + i);
        g_sfx_channel_names[i][0] = '\0';
    }
}

float audio_sfx_duration(const char *name) {
    if (!g_audio_ok || !name) return 0.0f;
    SfxEntry *e = sfx_load(name);
    if (!e || !e->rate) return 0.0f;
    return (float)e->nsamples / (float)e->rate;
}

static void voice_queue_next(void) {
    static const char *const fine[4] = {
        "sfx_fine_voice_01", "sfx_fine_voice_02",
        "sfx_fine_voice_03", "sfx_fine_voice_04"
    };
    static const char *const evil[4] = {
        "sfx_evil_voice_01", "sfx_evil_voice_02",
        "sfx_evil_voice_03", "sfx_evil_voice_04"
    };
    static const char *const rough[4] = {
        "sfx_rough_voice_01", "sfx_rough_voice_02",
        "sfx_rough_voice_03", "sfx_rough_voice_04"
    };
    const char *name = g_voice_first_rough ? rough[0]
        : (g_voice_agent ? rough[g_voice_index]
        : (g_voice_doppel ? evil[g_voice_index]
        : (g_voice_female ? fine[g_voice_index] : rough[g_voice_index])));
    SfxEntry *e = sfx_load(name);
    if (!e) {
        g_voice_playing = false;
        return;
    }

    ndspChnWaveBufClear(VOICE_CH);
    ndspChnSetFormat(VOICE_CH, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(VOICE_CH, (float)e->rate * g_voice_pitch);
    apply_mix(VOICE_CH, g_sfx_vol);
    memset(&g_voice_wb, 0, sizeof(g_voice_wb));
    g_voice_wb.data_pcm16 = e->pcm;
    g_voice_wb.nsamples = e->nsamples;
    g_voice_wb.looping = false;
    ndspChnWaveBufAdd(VOICE_CH, &g_voice_wb);
    g_voice_playing = true;
    g_voice_first_rough = false;
}

void audio_voice_configure(bool female, bool doppel) {
    if (!g_audio_ok) return;
    ndspChnWaveBufClear(VOICE_CH);
    g_voice_female = female;
    g_voice_doppel = doppel;
    g_voice_agent = false;
    g_voice_pitch = doppel ? 1.5f : (female ? 1.0f : 1.2f);
    g_voice_index = doppel ? random_voice_index() : 0;
    g_voice_configured = true;
    g_voice_loop = false;
    g_voice_playing = false;
    /* Neighbor.tscn serializes Rough Voice 01 as its first clip. */
    g_voice_first_rough = !doppel;
    memset(&g_voice_wb, 0, sizeof(g_voice_wb));
}

void audio_voice_configure_agent(void) {
    if (!g_audio_ok) return;
    ndspChnWaveBufClear(VOICE_CH);
    g_voice_female = false;
    g_voice_doppel = false;
    g_voice_agent = true;
    g_voice_pitch = 1.0f;
    /* ddd_agent.tscn starts with Rough Voice 01, then its script randomizes. */
    g_voice_index = 0;
    g_voice_configured = true;
    g_voice_loop = false;
    g_voice_playing = false;
    g_voice_first_rough = false;
    memset(&g_voice_wb, 0, sizeof(g_voice_wb));
}

void audio_voice_configure_doppelganger(void) {
    if (!g_audio_ok) return;
    ndspChnWaveBufClear(VOICE_CH);
    g_voice_female = false;
    g_voice_doppel = true;
    g_voice_agent = false;
    g_voice_pitch = 1.5f;
    /* Doppelganger.tscn preloads Evil Voice 01; later clips are randomized. */
    g_voice_index = 0;
    g_voice_configured = true;
    g_voice_loop = false;
    g_voice_playing = false;
    g_voice_first_rough = false;
    memset(&g_voice_wb, 0, sizeof(g_voice_wb));
}

void audio_voice_talk(bool talking) {
    if (!g_audio_ok || !g_voice_configured) return;
    g_voice_loop = talking;
    if (talking) voice_queue_next();
}

void audio_voice_stop(void) {
    if (g_audio_ok) ndspChnWaveBufClear(VOICE_CH);
    g_voice_configured = false;
    g_voice_agent = false;
    g_voice_loop = false;
    g_voice_playing = false;
    memset(&g_voice_wb, 0, sizeof(g_voice_wb));
}

static void henry_voice_queue_next(int actor) {
    if (actor < 0 || actor >= HENRY_VOICE_COUNT) return;
    HenryVoice *voice = &g_henry_voice[actor];
    if (!voice->configured) return;
    static const char *const fine[4] = {
        "sfx_fine_voice_01", "sfx_fine_voice_02",
        "sfx_fine_voice_03", "sfx_fine_voice_04"
    };
    static const char *const rough[4] = {
        "sfx_rough_voice_01", "sfx_rough_voice_02",
        "sfx_rough_voice_03", "sfx_rough_voice_04"
    };
    const char *name = voice->current_default_rough
        ? rough[0] : (voice->female ? fine[voice->voice_index]
                                   : rough[voice->voice_index]);
    SfxEntry *entry = sfx_load(name);
    if (!entry) {
        voice->playing = false;
        return;
    }
    const int channel = HENRY_VOICE_CH_FIRST + actor;
    ndspChnWaveBufClear(channel);
    ndspChnSetFormat(channel, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(channel, (float)entry->rate * voice->pitch);
    apply_mix(channel, g_sfx_vol);
    memset(&voice->wb, 0, sizeof(voice->wb));
    voice->wb.data_pcm16 = entry->pcm;
    voice->wb.nsamples = entry->nsamples;
    voice->wb.looping = false;
    ndspChnWaveBufAdd(channel, &voice->wb);
    voice->playing = true;
}

void audio_henry_voice_configure(int actor, bool female) {
    if (!g_audio_ok || actor < 0 || actor >= HENRY_VOICE_COUNT) return;
    const int channel = HENRY_VOICE_CH_FIRST + actor;
    ndspChnWaveBufClear(channel);
    HenryVoice *voice = &g_henry_voice[actor];
    memset(voice, 0, sizeof(*voice));
    voice->configured = true;
    voice->female = female;
    voice->current_default_rough = true;
    voice->pitch = 1.0f; /* Neighbor.tscn starts on Rough Voice 01 at 1x. */
}

void audio_henry_voice_talk(int actor, bool talking) {
    if (!g_audio_ok || actor < 0 || actor >= HENRY_VOICE_COUNT) return;
    HenryVoice *voice = &g_henry_voice[actor];
    if (!voice->configured) return;
    voice->looping = talking;
    if (talking) henry_voice_queue_next(actor);
}

void audio_henry_voice_stop_all(void) {
    for (int i = 0; i < HENRY_VOICE_COUNT; i++) {
        if (g_audio_ok) ndspChnWaveBufClear(HENRY_VOICE_CH_FIRST + i);
        memset(&g_henry_voice[i], 0, sizeof(g_henry_voice[i]));
    }
}

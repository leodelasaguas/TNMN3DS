/*
 * audio.h — Musica (streaming) y efectos (PCM16 mono) con ndsp.
 * Los WAV de romfs:/audio los genera tools/build_romfs.py a partir del juego.
 */
#pragma once
#include "tnmn.h"

void audio_init(void);
void audio_exit(void);
void audio_update(void);                    /* rellenar buffers de streaming (cada frame) */

void audio_music(const char *name);         /* romfs:/audio/<name>.wav en bucle; NULL para */
void audio_music_pitch(float pitch);        /* cambia velocidad/tono de la pista actual */
void audio_test_music(void);                /* reinicia la pista actual para probar salida */
void audio_test_tone(void);                 /* tono generado, sin depender de WAV/romfs */
void audio_sfx(const char *name);           /* efecto puntual */
void audio_sfx_pitch(const char *name, float pitch); /* efecto puntual con tono/velocidad */
void audio_sfx_stop(const char *name);      /* detiene un efecto en curso */
void audio_phone_voice_play(void);          /* voz Rough 03 a pitch 2.5 de llamadas */
void audio_phone_voice_stop(void);
void audio_phone_voice_pause(bool paused);
void audio_siren_start(void);               /* sirena de emergencia, canal reservado */
void audio_siren_stop(void);
float audio_sfx_duration(const char *name); /* duracion del WAV cargado */
void audio_voice_configure(bool female, bool doppel); /* primera voz Neighbor o grupo doppel */
void audio_voice_configure_agent(void);         /* D.D.D.: voz Rough a tono original */
void audio_voice_configure_doppelganger(void);   /* Evil Voice 01 inicial, tono x1.5 */
void audio_voice_talk(bool talking);              /* reinicia al hablar; cambia al acabar */
void audio_voice_stop(void);                       /* elimina la voz del visitante actual */
void audio_henry_voice_configure(int actor, bool female);
void audio_henry_voice_talk(int actor, bool talking);
void audio_henry_voice_stop_all(void);
void audio_set_music_vol(float v);          /* 0.0 .. 1.0 */
void audio_set_sfx_vol(float v);            /* 0.0 .. 1.0 */
const char *audio_error(void);              /* error actual de inicializacion/carga, o "" */
const char *audio_status(void);              /* ultimo recurso enviado a NDSP */

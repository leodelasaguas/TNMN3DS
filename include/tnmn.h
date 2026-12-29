/*
 * tnmn.h — Cabecera comun del port de That's Not My Neighbor a Nintendo 3DS.
 *
 * Resoluciones:
 *   Pantalla superior: 400x240 (3D off). Muestra la escena 16:9 (1920x1080)
 *   escalada en modo "cover": 240/1080 = 0.2222 -> 426.7x240 y se recorta
 *   solo 13.33 px por lado. CERO bandas negras.
 *   Pantalla inferior: 320x240. UI tactil nativa a tamano real.
 */
#pragma once

#include <3ds.h>
#include <citro2d.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Dimensiones de las pantallas de la 3DS */
#define TOP_W 400
#define TOP_H 240
#define BOT_W 320
#define BOT_H 240

/* Escena original del juego (Godot) */
#define SCENE_W 1920.0f
#define SCENE_H 1080.0f

/* Escalado "cover" de la escena 16:9 en la pantalla superior (sin bordes) */
#define COVER_SCALE (TOP_H / SCENE_H)
#define COVER_OFFX  ((TOP_W - SCENE_W * COVER_SCALE) * 0.5f)

/* Convierte coordenadas de la escena 1920x1080 a pixeles de la pantalla superior */
static inline float top_sx(float x) { return COVER_OFFX + x * COVER_SCALE; }
static inline float top_sy(float y) { return y * COVER_SCALE; }
static inline float top_sw(float w) { return w * COVER_SCALE; }
static inline float top_sh(float h) { return h * COVER_SCALE; }

/* Colores auxiliares (RGBA8) */
#define COL_WHITE   C2D_Color32(255, 255, 255, 255)
#define COL_BLACK   C2D_Color32(0, 0, 0, 255)
#define COL_TEXT    C2D_Color32(38, 24, 18, 255)      /* tinta oscura sobre papel */
#define COL_TEXT_LT C2D_Color32(240, 230, 215, 255)   /* texto claro */
#define COL_WALL    C2D_Color32(84, 40, 54, 255)      /* pared vinosa de la oficina */
#define COL_WALL_D  C2D_Color32(54, 26, 36, 255)
#define COL_PAPER   C2D_Color32(226, 205, 166, 255)   /* papel envejecido */
#define COL_OK      C2D_Color32(190, 220, 60, 255)
#define COL_BAD     C2D_Color32(210, 50, 70, 255)
#define COL_SHADOW  C2D_Color32(0, 0, 0, 110)

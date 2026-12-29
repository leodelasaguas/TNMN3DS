/*
 * data.h — Datos del juego cargados de romfs:/data (textos y vecinos).
 * Los ficheros .bin se generan con tools/extract_data.py a partir de la copia
 * legal del usuario; no estan en el repositorio.
 */
#pragma once
#include "tnmn.h"

/* Registro de vecino de la Campana (276 bytes, ver docs/FORMATS.md) */
typedef struct __attribute__((packed)) {
    char name[32];
    char last_name[32];
    char job[48];        /* id del texto del trabajo (p.ej. Lawyer_Text) */
    char id[16];         /* numero de documento */
    char exp_date[12];   /* MM/AAAA */
    char photo[64];      /* id de la foto (p.ej. Alf_id_photo) */
    char details[48];    /* id del texto de detalles */
    char apartment[12];
    u32 personality;     /* 0..6 */
    u32 is_female;
    u32 index;           /* 0..19, orden del enum NEIGHBORS */
} NeighborRec;

#define NEIGHBOR_COUNT 20

extern NeighborRec g_neighbors[NEIGHBOR_COUNT];

/* Idiomas soportados por el port */
#define LANG_ES 0
#define LANG_EN 1

int data_load(void);                  /* carga textos, vecinos, CMP1 y DLG1 */
void lang_set(int lang);
int  lang_get(void);
const char *tr(const char *id);       /* texto en el idioma actual */
const char *text_get(const char *id, int lang);
const char *campaign_fake_job_text(int neighbor); /* trabajo falso exacto de CMP1 */
const char *campaign_named_text(const char *key); /* textos de campaña indexados en CMP1 */
int campaign_phone_count(void);
bool campaign_phone_get(int index, int *number, int *neighbor, bool *lives_alone);
int campaign_partner_type(int neighbor);
const char *dialog_table_text(int table, int personality_slot);
const char *dialog_single_text(int index);
int campaign_appearance_variant_count(int neighbor, bool hard);
bool campaign_appearance_variant_get(int neighbor, bool hard, int variant,
                                     float *weight, u8 *flags,
                                     const char **answer);
int campaign_wanted_variant_count(int poster);
bool campaign_wanted_variant_get(int poster, int variant, int *neighbor,
                                 float *weight, u8 *flags,
                                 const char **answer);

/* Nombres de personalidad (0..6) para depurar / UI */
const char *personality_name(int p);

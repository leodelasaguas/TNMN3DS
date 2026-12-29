/*
 * data.c — Carga de romfs:/data/texts.bin y neighbors.bin.
 *
 * Formato texts.bin (ver docs/FORMATS.md):
 *   "TXT1" | u32 count | count * {u32 name_off, u32 es_off, u32 en_off}
 *   pool de cadenas UTF-8 terminadas en NUL (offsets desde el inicio del fichero)
 * Las entradas estan ordenadas por nombre para permitir busqueda binaria.
 */
#include "data.h"

NeighborRec g_neighbors[NEIGHBOR_COUNT];
_Static_assert(sizeof(NeighborRec) == 276, "NeighborRec debe medir 276 bytes");

static u8 *g_texts = NULL;
static u32 g_text_count = 0;
static size_t g_text_size = 0;
static int g_lang = LANG_ES;
static u32 g_fake_job_text[NEIGHBOR_COUNT];
static u32 g_dialog_tables[11][7];
static u32 g_dialog_singles[17];
static u8 *g_campaign_data = NULL;
static size_t g_campaign_size = 0;
static size_t g_campaign_named_entries = 0;
static size_t g_campaign_named_pool = 0;
static u32 g_campaign_named_count = 0;
static size_t g_campaign_phone_entries = 0;
static u32 g_campaign_phone_count = 0;

#define APPEARANCE_VARIANT_MAX 64
#define WANTED_POSTER_COUNT 32
#define WANTED_VARIANT_MAX 16
typedef struct {
    float weight;
    u8 flags;
    char answer_key[64];
} AppearanceVariant;
static AppearanceVariant g_appearance_variants[NEIGHBOR_COUNT][2]
                                               [APPEARANCE_VARIANT_MAX];
static u8 g_appearance_variant_counts[NEIGHBOR_COUNT][2];
static AppearanceVariant g_wanted_variants[WANTED_POSTER_COUNT][WANTED_VARIANT_MAX];
static u8 g_wanted_variant_counts[WANTED_POSTER_COUNT];
static u8 g_wanted_variant_neighbors[WANTED_POSTER_COUNT];

/* Lee un fichero entero de romfs a memoria (malloc) */
static u8 *read_file(const char *path, size_t *out_size) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0) {
        fclose(fp);
        return NULL;
    }
    u8 *buf = (u8 *)malloc((size_t)sz);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    if (out_size) *out_size = (size_t)sz;
    return buf;
}

static u32 rd_u32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u16 rd_u16(const u8 *p) {
    return (u16)p[0] | ((u16)p[1] << 8);
}

int data_load(void) {
    free(g_campaign_data);
    g_campaign_data = NULL;
    g_campaign_size = 0;
    g_campaign_named_entries = 0;
    g_campaign_named_pool = 0;
    g_campaign_named_count = 0;
    g_campaign_phone_entries = 0;
    g_campaign_phone_count = 0;
    memset(g_appearance_variants, 0, sizeof(g_appearance_variants));
    memset(g_appearance_variant_counts, 0, sizeof(g_appearance_variant_counts));
    memset(g_wanted_variants, 0, sizeof(g_wanted_variants));
    memset(g_wanted_variant_counts, 0, sizeof(g_wanted_variant_counts));
    memset(g_wanted_variant_neighbors, 0xff, sizeof(g_wanted_variant_neighbors));

    /* --- Textos --- */
    size_t sz = 0;
    g_texts = read_file("romfs:/data/texts.bin", &sz);
    g_text_count = 0;
    g_text_size = 0;
    if (!g_texts || sz < 8 || memcmp(g_texts, "TXT1", 4) != 0) {
        g_texts = NULL;
        return -1;
    }
    g_text_count = rd_u32(g_texts + 4);
    if (8 + (size_t)g_text_count * 12 > sz) {
        free(g_texts);
        g_texts = NULL;
        g_text_count = 0;
        return -1;
    }
    g_text_size = sz;

    /* --- Vecinos --- */
    size_t nsz = 0;
    u8 *nb = read_file("romfs:/data/neighbors.bin", &nsz);
    if (!nb || nsz < 8 || memcmp(nb, "NBR1", 4) != 0 || rd_u32(nb + 4) < NEIGHBOR_COUNT ||
        nsz < 8 + (size_t)NEIGHBOR_COUNT * sizeof(NeighborRec)) {
        free(nb);
        return -2;
    }
    memcpy(g_neighbors, nb + 8, sizeof(g_neighbors));
    free(nb);

    /* CMP1: mapa de póster, trabajos, teléfono y tabla de textos nombrados. */
    size_t csz = 0;
    u8 *campaign = read_file("romfs:/data/campaign.bin", &csz);
    if (!campaign || csz < 140 || memcmp(campaign, "CMP1", 4) != 0) {
        free(campaign);
        return -3;
    }
    const u8 *jobs = campaign + 36;
    for (u32 i = 0; i < NEIGHBOR_COUNT; i++) {
        u32 text_index = rd_u32(jobs + i * 4);
        if (text_index >= g_text_count) {
            free(campaign);
            return -3;
        }
        g_fake_job_text[i] = text_index;
    }

    size_t campaign_cursor = 136;
    u32 phone_count = rd_u32(campaign + campaign_cursor);
    campaign_cursor += 4;
    if ((size_t)phone_count > (csz - campaign_cursor) / 4) {
        free(campaign);
        return -3;
    }
    const size_t phone_entries = campaign_cursor;
    for (u32 i = 0; i < phone_count; i++) {
        const u8 *phone = campaign + phone_entries + (size_t)i * 4;
        if (rd_u16(phone) > 9999 ||
            (phone[2] != 0xff && phone[2] >= NEIGHBOR_COUNT) ||
            phone[3] > 1) {
            free(campaign);
            return -3;
        }
    }
    campaign_cursor += (size_t)phone_count * 4;
    if (campaign_cursor + 4 > csz) {
        free(campaign);
        return -3;
    }
    u32 named_count = rd_u32(campaign + campaign_cursor);
    campaign_cursor += 4;
    if ((size_t)named_count > (csz - campaign_cursor) / 8) {
        free(campaign);
        return -3;
    }
    const size_t named_entries = campaign_cursor;
    const size_t named_pool = campaign_cursor + (size_t)named_count * 8;
    const size_t named_pool_size = csz - named_pool;
    for (u32 i = 0; i < named_count; i++) {
        const u8 *entry = campaign + named_entries + (size_t)i * 8;
        u32 key_off = rd_u32(entry);
        u32 text_index = rd_u32(entry + 4);
        if (key_off >= named_pool_size ||
            !memchr(campaign + named_pool + key_off, 0, named_pool_size - key_off) ||
            text_index >= g_text_count) {
            free(campaign);
            return -3;
        }
    }
    g_campaign_data = campaign;
    g_campaign_size = csz;
    g_campaign_named_entries = named_entries;
    g_campaign_named_pool = named_pool;
    g_campaign_named_count = named_count;
    g_campaign_phone_entries = phone_entries;
    g_campaign_phone_count = phone_count;

    /* DLG1: once tablas de siete personalidades y 17 textos especiales. */
    size_t dsz = 0;
    u8 *dialogs = read_file("romfs:/data/dialogs.bin", &dsz);
    if (!dialogs || dsz < 388 || memcmp(dialogs, "DLG1", 4) != 0 ||
        rd_u32(dialogs + 4) != 11) {
        free(dialogs);
        return -4;
    }
    size_t cursor = 8;
    for (u32 table = 0; table < 11; table++) {
        for (u32 slot = 0; slot < 7; slot++) {
            u32 text_index = rd_u32(dialogs + cursor);
            cursor += 4;
            if (text_index >= g_text_count) {
                free(dialogs);
                return -4;
            }
            g_dialog_tables[table][slot] = text_index;
        }
    }
    if (cursor + 4 > dsz || rd_u32(dialogs + cursor) != 17) {
        free(dialogs);
        return -4;
    }
    cursor += 4;
    for (u32 i = 0; i < 17; i++) {
        if (cursor + 4 > dsz) {
            free(dialogs);
            return -4;
        }
        u32 text_index = rd_u32(dialogs + cursor);
        cursor += 4;
        if (text_index >= g_text_count) {
            free(dialogs);
            return -4;
        }
        g_dialog_singles[i] = text_index;
    }
    free(dialogs);

    /* DVP1: variantes originales de apariencia, respuestas y probabilidades. */
    size_t vsz = 0;
    u8 *variants = read_file("romfs:/data/doppel_variants.bin", &vsz);
    const size_t variant_header = 12 + NEIGHBOR_COUNT * 4;
    if (!variants || vsz < variant_header ||
        memcmp(variants, "DVP1", 4) != 0 ||
        rd_u32(variants + 4) != NEIGHBOR_COUNT) {
        free(variants);
        return -5;
    }
    const u32 pool_off = rd_u32(variants + 8);
    if (pool_off < variant_header || pool_off > vsz) {
        free(variants);
        return -5;
    }
    const size_t pool_size = vsz - pool_off;
    for (int neighbor = 0; neighbor < NEIGHBOR_COUNT; neighbor++) {
        const u32 block_off = rd_u32(variants + 12 + (size_t)neighbor * 4);
        if (block_off < variant_header || (size_t)block_off + 4 > pool_off) {
            free(variants);
            return -5;
        }
        const u8 *block = variants + block_off;
        const u16 counts[2] = { rd_u16(block), rd_u16(block + 2) };
        size_t cursor = (size_t)block_off + 4;
        for (int hard = 0; hard < 2; hard++) {
            if (counts[hard] == 0 || counts[hard] > APPEARANCE_VARIANT_MAX ||
                cursor + (size_t)counts[hard] * 8 > pool_off) {
                free(variants);
                return -5;
            }
            float total_weight = 0.0f;
            for (u16 index = 0; index < counts[hard]; index++) {
                const u8 *record = variants + cursor + (size_t)index * 8;
                const u8 flags = record[0];
                const u8 stored_index = record[1];
                const u16 answer_off = rd_u16(record + 2);
                float weight;
                memcpy(&weight, record + 4, sizeof(weight));
                if (stored_index != index || !isfinite(weight) || weight <= 0.0f) {
                    free(variants);
                    return -5;
                }
                AppearanceVariant *dst = &g_appearance_variants[neighbor][hard][index];
                dst->weight = weight;
                dst->flags = flags;
                if (answer_off != 0xffff) {
                    if (answer_off >= pool_size ||
                        !memchr(variants + pool_off + answer_off, 0,
                                pool_size - answer_off)) {
                        free(variants);
                        return -5;
                    }
                    const char *key = (const char *)(variants + pool_off + answer_off);
                    size_t key_len = strlen(key);
                    if (key_len >= sizeof(dst->answer_key)) {
                        free(variants);
                        return -5;
                    }
                    memcpy(dst->answer_key, key, key_len + 1);
                }
                total_weight += weight;
            }
            if (fabsf(total_weight - 1.0f) > 0.0001f) {
                free(variants);
                return -5;
            }
            g_appearance_variant_counts[neighbor][hard] = (u8)counts[hard];
            cursor += (size_t)counts[hard] * 8;
        }
    }
    free(variants);

    /* WVP1: variantes visuales y verbales asociadas a cada póster buscado. */
    size_t wsz = 0;
    u8 *wanted = read_file("romfs:/data/wanted_variants.bin", &wsz);
    const size_t wanted_header = 12 + WANTED_POSTER_COUNT * 4;
    if (!wanted || wsz < wanted_header ||
        memcmp(wanted, "WVP1", 4) != 0 ||
        rd_u32(wanted + 4) != WANTED_POSTER_COUNT) {
        free(wanted);
        return -6;
    }
    const u32 wanted_pool_off = rd_u32(wanted + 8);
    if (wanted_pool_off < wanted_header || wanted_pool_off > wsz) {
        free(wanted);
        return -6;
    }
    const size_t wanted_pool_size = wsz - wanted_pool_off;
    for (int poster = 0; poster < WANTED_POSTER_COUNT; poster++) {
        const u32 block_off = rd_u32(wanted + 12 + (size_t)poster * 4);
        if (block_off < wanted_header || (size_t)block_off + 4 > wanted_pool_off) {
            free(wanted);
            return -6;
        }
        const u8 *block = wanted + block_off;
        const u8 neighbor = block[0];
        const u16 count = rd_u16(block + 2);
        size_t cursor = (size_t)block_off + 4;
        if (neighbor >= NEIGHBOR_COUNT || count == 0 ||
            count > WANTED_VARIANT_MAX ||
            cursor + (size_t)count * 8 > wanted_pool_off) {
            free(wanted);
            return -6;
        }
        float total_weight = 0.0f;
        for (u16 index = 0; index < count; index++) {
            const u8 *record = wanted + cursor + (size_t)index * 8;
            const u8 flags = record[0];
            const u8 stored_index = record[1];
            const u16 answer_off = rd_u16(record + 2);
            float weight;
            memcpy(&weight, record + 4, sizeof(weight));
            if (stored_index != index || !isfinite(weight) || weight <= 0.0f) {
                free(wanted);
                return -6;
            }
            AppearanceVariant *dst = &g_wanted_variants[poster][index];
            dst->weight = weight;
            dst->flags = flags;
            if (answer_off != 0xffff) {
                if (answer_off >= wanted_pool_size ||
                    !memchr(wanted + wanted_pool_off + answer_off, 0,
                            wanted_pool_size - answer_off)) {
                    free(wanted);
                    return -6;
                }
                const char *key = (const char *)(wanted + wanted_pool_off + answer_off);
                size_t key_len = strlen(key);
                if (key_len >= sizeof(dst->answer_key)) {
                    free(wanted);
                    return -6;
                }
                memcpy(dst->answer_key, key, key_len + 1);
            }
            total_weight += weight;
        }
        if (fabsf(total_weight - 1.0f) > 0.0001f) {
            free(wanted);
            return -6;
        }
        g_wanted_variant_neighbors[poster] = neighbor;
        g_wanted_variant_counts[poster] = (u8)count;
    }
    free(wanted);
    return 0;
}

void lang_set(int lang) {
    g_lang = (lang == LANG_EN) ? LANG_EN : LANG_ES;
}

int lang_get(void) {
    return g_lang;
}

/* Busca una entrada de texto por nombre; devuelve puntero a sus 3 offsets */
static const u8 *find_entry(const char *id) {
    if (!g_texts || !id) return NULL;
    int lo = 0, hi = (int)g_text_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const u8 *e = g_texts + 8 + (size_t)mid * 12;
        const char *name = (const char *)(g_texts + rd_u32(e));
        int c = strcmp(id, name);
        if (c == 0) return e;
        if (c < 0) hi = mid - 1;
        else lo = mid + 1;
    }
    return NULL;
}

const char *text_get(const char *id, int lang) {
    const u8 *e = find_entry(id);
    if (!e) return id; /* si falta el texto, se muestra el id (util para depurar) */
    u32 off = rd_u32(e + (lang == LANG_EN ? 8 : 4));
    return (const char *)(g_texts + off);
}

const char *tr(const char *id) {
    return text_get(id, g_lang);
}

static const char *text_get_index(u32 index, int lang) {
    if (!g_texts || index >= g_text_count) return "";
    const u8 *entry = g_texts + 8 + (size_t)index * 12;
    u32 offset = rd_u32(entry + (lang == LANG_EN ? 8 : 4));
    if (offset >= g_text_size) return "";
    return (const char *)(g_texts + offset);
}

const char *campaign_fake_job_text(int neighbor) {
    if (neighbor < 0 || neighbor >= NEIGHBOR_COUNT) return "";
    return text_get_index(g_fake_job_text[neighbor], g_lang);
}

const char *campaign_named_text(const char *key) {
    if (!g_campaign_data || !key) return "";
    const size_t pool_size = g_campaign_size - g_campaign_named_pool;
    for (u32 i = 0; i < g_campaign_named_count; i++) {
        const u8 *entry = g_campaign_data + g_campaign_named_entries + (size_t)i * 8;
        u32 key_off = rd_u32(entry);
        u32 text_index = rd_u32(entry + 4);
        if (key_off >= pool_size) return "";
        const char *stored_key = (const char *)(g_campaign_data + g_campaign_named_pool + key_off);
        if (strcmp(key, stored_key) == 0)
            return text_get_index(text_index, g_lang);
    }
    return "";
}

int campaign_phone_count(void) {
    return (int)g_campaign_phone_count;
}

bool campaign_phone_get(int index, int *number, int *neighbor, bool *lives_alone) {
    if (!g_campaign_data || index < 0 || (u32)index >= g_campaign_phone_count)
        return false;
    const u8 *phone = g_campaign_data + g_campaign_phone_entries + (size_t)index * 4;
    if (number) *number = rd_u16(phone);
    if (neighbor) *neighbor = phone[2] == 0xff ? -1 : (int)phone[2];
    if (lives_alone) *lives_alone = phone[3] != 0;
    return true;
}

int campaign_partner_type(int neighbor) {
    if (!g_campaign_data || neighbor < 0 || neighbor >= NEIGHBOR_COUNT) return -1;
    return g_campaign_data[116 + (size_t)neighbor];
}

const char *dialog_table_text(int table, int personality_slot) {
    if (table < 0 || table >= 11 || personality_slot < 0 || personality_slot >= 7)
        return "";
    return text_get_index(g_dialog_tables[table][personality_slot], g_lang);
}

const char *dialog_single_text(int index) {
    if (index < 0 || index >= 17) return "";
    return text_get_index(g_dialog_singles[index], g_lang);
}

int campaign_appearance_variant_count(int neighbor, bool hard) {
    if (neighbor < 0 || neighbor >= NEIGHBOR_COUNT) return 0;
    return g_appearance_variant_counts[neighbor][hard ? 1 : 0];
}

bool campaign_appearance_variant_get(int neighbor, bool hard, int variant,
                                     float *weight, u8 *flags,
                                     const char **answer) {
    if (neighbor < 0 || neighbor >= NEIGHBOR_COUNT) return false;
    const int kind = hard ? 1 : 0;
    if (variant < 0 || variant >= g_appearance_variant_counts[neighbor][kind])
        return false;
    const AppearanceVariant *v = &g_appearance_variants[neighbor][kind][variant];
    if (weight) *weight = v->weight;
    if (flags) *flags = v->flags;
    if (answer) *answer = v->answer_key[0]
        ? text_get(v->answer_key, g_lang) : "";
    return true;
}

int campaign_wanted_variant_count(int poster) {
    if (poster < 1 || poster > WANTED_POSTER_COUNT) return 0;
    return g_wanted_variant_counts[poster - 1];
}

bool campaign_wanted_variant_get(int poster, int variant, int *neighbor,
                                 float *weight, u8 *flags,
                                 const char **answer) {
    if (poster < 1 || poster > WANTED_POSTER_COUNT) return false;
    const int index = poster - 1;
    if (variant < 0 || variant >= g_wanted_variant_counts[index]) return false;
    const AppearanceVariant *v = &g_wanted_variants[index][variant];
    if (neighbor) *neighbor = g_wanted_variant_neighbors[index];
    if (weight) *weight = v->weight;
    if (flags) *flags = v->flags;
    if (answer) *answer = v->answer_key[0]
        ? text_get(v->answer_key, g_lang) : "";
    return true;
}

const char *personality_name(int p) {
    static const char *names[7] = {
        "Cultured", "Egocentric", "Friendly", "Loving", "Prepotent", "Serious", "Very_Kind"
    };
    if (p < 0 || p > 6) return "?";
    return names[p];
}

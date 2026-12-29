/*
 * main.c — Punto de entrada y flujo de pantallas del port de
 * "That's Not My Neighbor" a Nintendo 3DS (old 3DS / 2DS).
 *
 * Pantalla superior (400x240): escena del juego 16:9 escalada en modo "cover"
 *   (sin bandas negras; se recortan ~13 px por lado).
 * Pantalla inferior (320x240): interfaz tactil nativa (botones de papel,
 *   paneles, ajustes...). Nunca se deja fondo negro sin cubrir.
 *
 * Flujo implementado en la Fase 1:
 *   Titulo -> Menu principal -> Modos de juego (descripciones reales)
 *           -> Ajustes (idioma ES/EN, musica, sonido; se guarda en SD)
 *           -> Creditos
 *           -> Campana (ciclo base jugable y documentos tactiles; en desarrollo)
 *
 * Los textos visibles salen de romfs:/data/texts.bin (recursos reales del
 * juego traducidos a ES/EN). Solo hay cadenas propias del port para avisos
 * de "proximamente" y creditos del port.
 */
#include <sys/stat.h>
#include <unistd.h>
#include <ctype.h>

#include "motion_layers.h"
#include "tnmn.h"
#include "gfx.h"
#include "data.h"
#include "audio.h"
#include "input.h"
#include "ui.h"
#include "campaign_mouth_tracks.h"

/* ------------------------------------------------------------------ */
/* Guardado de ajustes en la SD                                        */
/* ------------------------------------------------------------------ */
#define SAVE_DIR   "sdmc:/3ds/tnmn3ds"
#define SAVE_FILE  SAVE_DIR "/settings.cfg"
#define CAMPAIGN_SAVE_FILE SAVE_DIR "/campaign.cfg"
#define CAMPAIGN_POSTERS_FILE SAVE_DIR "/campaign_posters.cfg"
#define CAMPAIGN_PROFILE_FILE SAVE_DIR "/campaign_profile.cfg"
#define CHESTER_ACHIEVEMENT_FILE SAVE_DIR "/achievement_chester.cfg"

#define COL_TITLE_INK C2D_Color32(109, 28, 32, 255)   /* tinta granate del logo */
#define COL_DIM       C2D_Color32(0, 0, 0, 150)
#define COL_TRACK     C2D_Color32(60, 40, 44, 255)
#define COL_FILL      C2D_Color32(176, 196, 60, 255)

/* ------------------------------------------------------------------ */
/* Pantallas y estados                                                 */
/* ------------------------------------------------------------------ */
typedef enum {
    SCR_TITLE = 0,
    SCR_MENU,
    SCR_MODES,
    SCR_SETTINGS,
    SCR_CREDITS,
    SCR_CAMPAIGN,
    SCR_FILM
} ScreenId;

typedef enum {
    INTRO_IDLE = 0,
    INTRO_FADE_TITLE,
    INTRO_OPEN_SHIELD,
    INTRO_ZOOM_OFFICE
} IntroPhase;

/* Ventanas emergentes sobre la pantalla inferior */
typedef enum {
    POP_NONE = 0,
    POP_RECORD,
    POP_TUTORIAL,
    POP_ARCADE,
    POP_NIGHTMARE,
    POP_WIPE_DATA,          /* Ajustes: borrar lo que crea el juego */
    POP_NIGHTMARE_CALL,     /* llamada 6666 desde la campaña */
    POP_CUSTOM,
    POP_CARD,
    POP_CAMPAIGN,
    POP_CAMPAIGN_RESET,
    POP_LOCKED
} PopupId;

/* Identificadores de botones tactiles (para ui_tap / ui_down) */
enum {
    UI_PLAY = 1,
    UI_RECORD,
    UI_SETTINGS,
    UI_CREDITS,
    UI_QUIT,
    UI_BACK,
    UI_MODE_TUTORIAL,
    UI_MODE_CAMPAIGN,
    UI_MODE_ARCADE,
    UI_MODE_NIGHTMARE,
    UI_MODE_CUSTOM,
    UI_MODE_CARD,
    UI_POPUP_OK,
    UI_LANG,
    UI_SLIDER_MUSIC,
    UI_SLIDER_SFX,
    UI_CAMPAIGN_NEXT,
    UI_AUDIO_MUSIC,
    UI_AUDIO_SFX,
    UI_AUDIO_TONE,
    UI_CAMPAIGN_REPORT_ALLOW,
    UI_CAMPAIGN_REPORT_DENY,
    UI_CAMPAIGN_REPORT_ELIMINATED,
    UI_CAMPAIGN_REPORT_CONTINUE,
    UI_CAMPAIGN_REPORT_REPEAT,
    UI_CAMPAIGN_REPORT_MENU,
    UI_CAMPAIGN_CONFIRM_YES,
    UI_CAMPAIGN_CONFIRM_NO,
    UI_CAMPAIGN_REPORT_CLOSE,
    UI_CAMPAIGN_NEWS_PAGE,
    UI_RECORD_BACK,
    UI_WIPE_DATA,
    UI_CAMPAIGN_SAVE_CONTINUE,
    UI_CAMPAIGN_SAVE_NEW,
    UI_CAMPAIGN_SAVE_CANCEL,
    UI_CAMPAIGN_PAUSE_CONTINUE,
    UI_CAMPAIGN_PAUSE_SETTINGS,
    UI_CAMPAIGN_PAUSE_MENU,
    UI_CAMPAIGN_PAUSE_CONFIRM_CANCEL,
    UI_CAMPAIGN_PAUSE_CONFIRM_MENU,
    UI_FILM_SKIP,
    UI_TUTORIAL_START,
    UI_TUTORIAL_CANCEL,
    UI_TUTORIAL_NAME,
    UI_TUTORIAL_OK,
    UI_TUTORIAL_YES,
    UI_TUTORIAL_NO,
    UI_TUTORIAL_SAVE,
    UI_TUTORIAL_CONTINUE,
    UI_TUTORIAL_OPTION_0
};

typedef struct {
    ScreenId screen;
    ScreenId next_screen;
    int      trans_dir;      /* 0 sin transicion, +1 fundido a negro, -1 desde negro */
    float    trans_alpha;    /* opacidad del velo negro (0..1) */
    IntroPhase intro_phase;  /* logo -> persiana -> acercamiento a la oficina */
    float    intro_time;
    float    menu_intro;     /* zoom de entrada del menu (0..1) */
    PopupId  popup;
    bool     quit;
    u32      frame;
} App;

static App app;

/* Ajustes del jugador */
static int   g_lang  = LANG_ES;
static float g_music = 0.70f;
static float g_sfx   = 0.80f;
static bool  g_settings_dirty = false;

#define CAMPAIGN_MAX_VISITORS 32
typedef enum {
    CAMP_VALID = 0, CAMP_TODAY_LIST, CAMP_APPEARANCE, CAMP_WANTED,
    CAMP_NO_ID, CAMP_FAKE_ID, CAMP_NO_ENTRY, CAMP_FAKE_ENTRY, CAMP_PERSONALITY
} CampaignIssue;
typedef struct {
    int neighbor;
    CampaignIssue issue;
    bool is_doppel;
    bool may_enter;
    bool has_id;
    bool has_entry;
    bool id_visible;
    bool entry_visible;
    bool id_not_shown_dialog;
    bool entry_not_shown_dialog;
    bool is_revealed;
    bool red_handed_stay;
    bool is_special;
    int special_id;
    int wanted_poster;
    int fake_logo;
    int fake_entry_logo;
    int fake_entry_stamp; /* -1 = sello original; 0 = Stamp_empty; 1..5 = falsos */
    bool fake_entry_job;
    float entry_stamp_rotation;
    bool appearance_hard;
    u8 appearance_variant;
    u8 appearance_flags; /* original variant: monster=2, mute=4, peach=8, hoon=16 */
    const char *appearance_answer;
    NeighborRec evidence;
} CampaignVisitor;
typedef struct {
    int neighbor;
    bool on_today_list;
    bool is_doppel;
    bool has_id;
    bool has_entry;
} CampaignDeniedRecord;
typedef struct {
    int neighbor;
    CampaignIssue issue;
    bool is_doppel;
} CampaignReportEntry;
typedef struct {
    int day;
    int days_completed;
    int doppels_entered;
    int doppels_captured;
    int entries_denied;
    int neighbors_killed;
    int chester_question;
    bool chester_badge_unlocked;
    bool alive[NEIGHBOR_COUNT];
    bool conspiracy_available;
} CampaignCheckpoint;

static int g_campaign_day = 1;
/* game_manager.gd exposes the clown dream call on campaign days after day 3. */
static bool g_campaign_clown_call_unlocked = false;
static bool g_campaign_clown_button_visible = false;
/* Original end-of-day-5 newspaper unlocks the concealed 1111 call. */
static bool g_campaign_conspiracy_available = false;
static int g_campaign_chester_question = 1;
static bool g_campaign_chester_badge_unlocked = false;
typedef enum {
    CAMP_CHESTER_IDLE = 0,
    CAMP_CHESTER_QUESTION,
    CAMP_CHESTER_INPUT,
    CAMP_CHESTER_FEEDBACK,
    CAMP_CHESTER_WIN_TEXT,
    CAMP_CHESTER_BADGE_ANIMATION,
    CAMP_CHESTER_BADGE_TEXT,
    CAMP_CHESTER_CHOICE,
    CAMP_CHESTER_NO_TEXT,
    CAMP_CHESTER_DEPARTING,
    CAMP_CHESTER_UFO_WAIT,
    CAMP_CHESTER_UFO_DIALOG,
    CAMP_CHESTER_UFO_MOVING,
    CAMP_CHESTER_UFO_BLACK
} CampaignChesterState;
static CampaignChesterState g_campaign_chester_state = CAMP_CHESTER_IDLE;
static char g_campaign_chester_answer[11];
static int g_campaign_chester_cursor = 0;
static u32 g_campaign_chester_badge_frame = 0;
static u32 g_campaign_chester_ufo_frame = 0;
static u8 g_campaign_chester_ufo_footsteps = 0;
static bool g_campaign_dialog_no_next = false;
static bool g_campaign_spy_call_used_today = false;
static bool g_campaign_afton_ending = false;
static bool g_campaign_was_killed = false;
static int g_campaign_conspiracy_phase = 0;
static u32 g_campaign_conspiracy_phase_frame = 0;
static u32 g_campaign_conspiracy_start_frame = 0;
static int g_campaign_jail_phase = 0;
static u32 g_campaign_jail_phase_frame = 0;
static int g_campaign_death_phase = 0;
static u32 g_campaign_death_phase_frame = 0;
static bool g_campaign_poster_seen[32];
static int g_campaign_record_doppels_captured = 0;
static int g_campaign_record_doppels_got_in = 0;
static int g_campaign_record_entries_denied = 0;
static int g_campaign_record_neighbors_killed = 0;
static int g_campaign_record_days_completed = 0;
static bool g_campaign_achievement_unlocked[21];
static bool g_campaign_achievement_trophy_active = false;
static u32 g_campaign_achievement_trophy_frame = 0;
static int g_campaign_achievement_trophy_id = -1;
static bool g_wanted_notice_active = false;
static u32 g_wanted_notice_start_frame = 0;
static int g_today[7];
static int g_today_count = 0;
/* Tachado de la lista diaria (list_photo.tscn). En 3DS se alterna con doble
 * toque sobre la foto; el estado se reinicia cada dia. */
static bool g_today_crossed[9];
static int g_today_cross_tap_index = -1;
static u32 g_today_cross_tap_frame = 0;
static int g_today_cross_down_index = -1;
static int g_today_cross_down_x = 0;
static int g_today_cross_down_y = 0;
static u32 g_today_cross_down_frame = 0;
/* Burbuja "¡Siguiente!" de Office/Text_Ballon (Pop_Up + Pop_Out). */
static bool g_campaign_balloon_active = false;
static u32 g_campaign_balloon_start_frame = 0;
static bool g_neighbor_alive[NEIGHBOR_COUNT];
static bool g_neighbor_home[NEIGHBOR_COUNT];
static CampaignVisitor g_visitors[CAMPAIGN_MAX_VISITORS];
static int g_visitor_count = 0;
static int g_visitor_index = 0;
static CampaignDeniedRecord g_campaign_denied[CAMPAIGN_MAX_VISITORS];
static int g_campaign_denied_count = 0;
static int g_campaign_missing[CAMPAIGN_MAX_VISITORS];
static int g_campaign_missing_count = 0;
static CampaignReportEntry g_campaign_report_allow[CAMPAIGN_MAX_VISITORS];
static int g_campaign_report_allow_count = 0;
static CampaignReportEntry g_campaign_report_deny[CAMPAIGN_MAX_VISITORS];
static int g_campaign_report_deny_count = 0;
static CampaignReportEntry g_campaign_report_eliminated[CAMPAIGN_MAX_VISITORS];
static int g_campaign_report_eliminated_count = 0;
static int g_campaign_report_killed_3312[NEIGHBOR_COUNT];
static int g_campaign_report_killed_3312_count = 0;
static int g_campaign_report_page = -1;
static int g_campaign_news_page = 0;     /* periodico en dos paginas */
static float g_campaign_report_scroll = 0.0f;
static bool g_campaign_report_scrolling = false;
static int g_campaign_report_last_y = 0;
typedef enum {
    CAMP_CONFIRM_NONE = 0,
    CAMP_CONFIRM_CONTINUE,
    CAMP_CONFIRM_REPEAT,
    CAMP_CONFIRM_MENU
} CampaignConfirmAction;
static CampaignConfirmAction g_campaign_confirm_action = CAMP_CONFIRM_NONE;
static bool g_campaign_save_available = false;
typedef struct {
    const char *date;
    const char *photo;
    const char *title;
    const char *body;
    const char *event;
} CampaignNews;
static int g_campaign_score = 0;
static int g_campaign_mistakes = 0;
static int g_campaign_doppels_entered = 0;
static int g_campaign_doppels_captured = 0;
static int g_campaign_entries_denied = 0;
static int g_campaign_neighbors_killed = 0;
static int g_campaign_days_completed = 0;
static bool g_campaign_infected = false;
static bool g_campaign_apartment_infected[12];
static bool g_campaign_answered = false;
static bool g_campaign_question_menu_open = false;
static bool g_campaign_correct = false;
static bool g_campaign_decision_allow = false;
static int g_campaign_question = -1;
static int g_campaign_question_cursor = 0;
static bool g_campaign_greeting_active = false;
/* game_manager.gd was_allow: la puerta se cierra cuando sale quien paso. */
static bool g_campaign_close_door_pending = false;
static bool g_campaign_response_active = false;
/* Red-handed deny replies keep the visitor at the window for another choice. */
static bool g_campaign_response_exit = true;
static bool g_campaign_voice_configured = false;
static bool g_campaign_voice_talking = false;
static bool g_campaign_voice_doppel = false;
static int g_campaign_voice_day = -1;
static int g_campaign_voice_visitor = -1;
static int g_campaign_voice_line = -1;
#define CAMPAIGN_DIALOG_MAX 12
static const char *g_campaign_dialog_lines[CAMPAIGN_DIALOG_MAX];
/* Modo Tutorial (source/tutorial.inc). */
#define TUTORIAL_SAVE_FILE SAVE_DIR "/tutorial.cfg"
static bool g_tutorial = false;            /* la oficina es la del tutorial */
static bool g_tutorial_completed = false;  /* desbloquea la Campaña */
static bool g_tutorial_cool_agent = false; /* disfraz del Agente Pura Vida */
static char g_player_name[64] = "";
static int g_campaign_dialog_count = 0;
static int g_campaign_dialog_index = 0;
static u32 g_campaign_dialog_start_frame = 0;
static bool g_campaign_agent_intro = false;
static bool g_campaign_agent_intro_started = false;
static bool g_campaign_agent_departing = false;
static u32 g_campaign_agent_intro_frame = 0;
static bool g_campaign_actor_clock_valid = false;
static int g_campaign_actor_clock_day = -1;
static int g_campaign_actor_clock_visitor = -1;
static u32 g_campaign_actor_start_frame = 0;
static u32 g_campaign_actor_talk_start_frame = 0;
static bool g_campaign_actor_talking_last = false;
static char g_campaign_actor_body_tex[96];
static char g_campaign_actor_body_front_tex[96];
static char g_campaign_actor_head_tex[96];
static char g_campaign_actor_head_behind_tex[96];
/* Office.tscn: Shield parte en (965,450), abierto en (965,-350) y
 * office.gd:move_shield() interpola la posicion en TWEEN_TIME=0.8 s (48
 * fotogramas a 60 Hz) con TRANS_LINEAR, reproduciendo el sonido Window. */
#define CAMPAIGN_SHIELD_CLOSE_Y 450.0f
#define CAMPAIGN_SHIELD_OPEN_Y -350.0f
#define CAMPAIGN_SHIELD_TWEEN_FRAMES 48.0f

static char g_campaign_actor_head_front_tex[96];
static char g_campaign_actor_head_mid_tex[96];
static char g_campaign_actor_mouth_tex[96];
static char g_campaign_actor_mustache_tex[96];
static char g_campaign_actor_mouth_track_tex[2][96];
/* Cache de fotogramas de boca por vecino del final de Henry (5 personajes). */
static char g_henry_mouth_tex[5][2][96];
static u32 g_campaign_alarm_start_frame = 0;
/* Office.tscn Shield: posicion inicial (965,450), abierto en (965,-350).
 * move_shield() usa create_tween() lineal de TWEEN_TIME=0.8 s (48 frames). */
static float g_campaign_shield_from_y = -350.0f;
static float g_campaign_shield_to_y = -350.0f;
static u32 g_campaign_shield_start_frame = 0;
typedef enum {
    CAMP_ACTOR_WAITING = 0,
    CAMP_ACTOR_ARRIVING,
    CAMP_ACTOR_PRESENT,
    CAMP_ACTOR_DEPARTING
} CampaignActorMotion;
static CampaignActorMotion g_campaign_actor_motion = CAMP_ACTOR_WAITING;
static u32 g_campaign_motion_start_frame = 0;
static float g_campaign_motion_from_x = 0.0f;
static float g_campaign_motion_to_x = 0.0f;
static int g_campaign_result = 0; /* 0 jugando, 1 cierre, 2 informe, 10/11 finales normales */
enum { CAMP_END_EMPLOYEE = 10, CAMP_END_HENRY = 11 };
/* Pausa de campaña (Pause.tscn): congela la simulacion y, si se abre Ajustes,
 * mantiene la campaña pausada hasta que el jugador elige Continuar. */
static bool g_campaign_pause_open = false;
static bool g_campaign_pause_confirm = false;
/* Reloj de campana: mientras la pausa esta abierta se congela en el
 * fotograma efectivo guardado; al reanudar se reajusta el desfase para que
 * todos los temporizadores de campana continuen sin saltos. */
static u32 g_campaign_clock_offset = 0;
static u32 g_campaign_pause_effective_frame = 0;

static u32 campaign_frame(void) {
    if (g_campaign_pause_open) return g_campaign_pause_effective_frame;
    return app.frame - g_campaign_clock_offset;
}

static void campaign_clock_reset(void) {
    g_campaign_pause_open = false;
    g_campaign_pause_confirm = false;
    g_campaign_clock_offset = app.frame;
    g_campaign_pause_effective_frame = 0;
}

/* ------------------------------------------------------------------ */
/* Office/Particles (office.tscn:568-590)                              */
/* ------------------------------------------------------------------ */
/*
 * CPUParticles2D original (office.tscn:568-590), hijo del Sprite2D "Office"
 * (parent="Office", el sprite con scale=0.334 de office.tscn:426-430):
 *   modulate (0.271146, 0.115155, 0.0281965), position (2865.27,1586.83),
 *   amount 45, lifetime 8.0, preprocess 3.0, speed_scale 0.2,
 *   randomness 1.0, caja de emision 6000x3200 (extents 3000x1600),
 *   velocidad inicial 10.75..32.26, giro -5..+5 grados/s,
 *   orbita -0.1..+0.1 vueltas/s, escala 0.1..0.3,
 *   color_ramp Gradient_ut0k4 (0 -> 0.50340134 -> 1).
 * La simulacion trabaja en pixeles locales de ese sprite (los mismos del nodo
 * Particles de la escena, con su escala 0.334 aplicada al proyectar) y en
 * segundos de particula: el reloj avanza a 0.2x, igual que speed_scale, y se
 * detiene con la pausa de campana. El preproceso de 3 s (90 pasos de 1/30 s)
 * usa speed_scale 1.0, como hace CPUParticles2D::_process al arrancar.
 */
#define CAMP_PARTICLE_COUNT 45
#define CAMP_PARTICLE_LIFETIME 8.0f
#define CAMP_PARTICLE_PREPROCESS 3.0f
#define CAMP_PARTICLE_SPEED_SCALE 0.2f
#define CAMP_PARTICLE_EMITTER_X 2865.27f
#define CAMP_PARTICLE_EMITTER_Y 1586.83f
#define CAMP_PARTICLE_EXTENT_X 3000.0f
#define CAMP_PARTICLE_EXTENT_Y 1600.0f
#define CAMP_PARTICLE_PARENT_SCALE 0.334f
#define CAMP_PARTICLE_TEX_W 74.0f
#define CAMP_PARTICLE_TEX_H 69.0f
#define CAMP_PARTICLE_TAU 6.28318530718f
/* Adaptacion de visibilidad 3DS (la simulacion y la posicion son las del
 * original): con la escala 0.334 heredada del sprite, la textura 74x69 con
 * scale_amount 0.1..0.3 mide 2.47..7.41 px en 1920x1080, que en 400x240
 * serian 0.55..1.65 px: motas subpixel que tex3ds+GPU_NEAREST convertia en
 * puntos duros de 1 px, casi invisibles en movimiento. Para que el polvo se
 * lea como en Steam se dibuja a 2.5..5.7 px (ganancia 1.15x sobre 74*escala
 * sin el 0.334, conservando la variedad 1:3 de scale_amount) con el alfa
 * x1.25 (el pico de la rampa pasa de 0.388 a 0.485) y la textura original
 * remuestreada a 24x22 con GPU_LINEAR para conservar el borde suave. */
#define CAMP_PARTICLE_MIN_SCREEN_PX 2.5f
#define CAMP_PARTICLE_SIZE_GAIN 1.15f
#define CAMP_PARTICLE_ALPHA_GAIN 1.25f

typedef struct {
    float x, y;         /* px locales del sprite Office respecto al emisor */
    float vx, vy;       /* px locales por segundo de particula */
    float orbit;        /* vueltas por segundo de particula */
    float angular;      /* grados por segundo de particula */
    float scale;        /* 0.1..0.3 */
    float age;          /* segundos de particula desde el reinicio */
    float next_restart; /* tiempo del sistema en que se reinicia */
    bool active;
} CampaignParticle;

static CampaignParticle g_campaign_particles[CAMP_PARTICLE_COUNT];
static float g_campaign_particle_time = 0.0f;
static u32 g_campaign_particle_seed = 0x6D2B79F5u;
static bool g_campaign_particles_ready = false;

/* LCG propio para no consumir rand(), que controla la partida. */
static float campaign_particle_rand(void) {
    g_campaign_particle_seed =
        g_campaign_particle_seed * 1664525u + 1013904223u;
    return (float)(g_campaign_particle_seed >> 8) *
           (1.0f / 16777216.0f);
}

/* Avanza la simulacion particle_delta segundos de particula. */
static void campaign_particles_step(float particle_delta) {
    const float prev_time = g_campaign_particle_time;
    const float time = prev_time + particle_delta;
    g_campaign_particle_time = time;

    for (int i = 0; i < CAMP_PARTICLE_COUNT; i++) {
        CampaignParticle *p = &g_campaign_particles[i];
        if (p->next_restart >= prev_time && p->next_restart < time) {
            /* Igual que CPUParticles2D con fractional_delta: en el
             * fotograma de reinicio solo se aplica el resto del movimiento
             * lineal; edad, color y giro parten de cero. */
            const float local_delta = time - p->next_restart;
            p->next_restart += CAMP_PARTICLE_LIFETIME;
            p->active = true;
            p->age = 0.0f;
            p->x = (campaign_particle_rand() * 2.0f - 1.0f) *
                   CAMP_PARTICLE_EXTENT_X;
            p->y = (campaign_particle_rand() * 2.0f - 1.0f) *
                   CAMP_PARTICLE_EXTENT_Y;
            /* direction (1,1) + spread 180 => angulo uniforme 0..2pi. */
            const float angle = campaign_particle_rand() * CAMP_PARTICLE_TAU;
            const float speed = 10.75f + (32.26f - 10.75f) *
                                campaign_particle_rand();
            p->vx = cosf(angle) * speed;
            p->vy = sinf(angle) * speed;
            p->orbit = -0.1f + 0.2f * campaign_particle_rand();
            p->angular = -5.0f + 10.0f * campaign_particle_rand();
            p->scale = 0.1f + 0.2f * campaign_particle_rand();
            p->x += p->vx * local_delta;
            p->y += p->vy * local_delta;
            continue;
        }
        if (!p->active) continue;
        if (p->age >= CAMP_PARTICLE_LIFETIME) {
            p->active = false;
            continue;
        }
        p->age += particle_delta;
        /* Orbita alrededor del origen del emisor con matriz -ang (Godot). */
        const float theta = -p->orbit * particle_delta * CAMP_PARTICLE_TAU;
        const float c = cosf(theta);
        const float s = sinf(theta);
        const float ox = p->x;
        const float oy = p->y;
        p->x = ox * c - oy * s + p->vx * particle_delta;
        p->y = ox * s + oy * c + p->vy * particle_delta;
    }
}

/* Recrea el nodo al inicio de cada dia: fase aleatoria por particula y
 * preproceso de 3 s (90 pasos de 1/30 s, como _update_internal de Godot). */
static void campaign_particles_reset(void) {
    g_campaign_particle_seed = 0x9E3779B9u ^ (u32)osGetTime() ^
                               (u32)(app.frame * 2654435761u);
    g_campaign_particle_time = 0.0f;
    for (int i = 0; i < CAMP_PARTICLE_COUNT; i++) {
        CampaignParticle *p = &g_campaign_particles[i];
        p->active = false;
        p->age = 0.0f;
        p->next_restart =
            ((float)i + campaign_particle_rand()) * CAMP_PARTICLE_LIFETIME /
            (float)CAMP_PARTICLE_COUNT;
    }
    g_campaign_particles_ready = true;
    for (int step = 0; step < 90; step++)
        campaign_particles_step(1.0f / 30.0f);
}

/* Un paso de juego = 1/60 s reales * speed_scale 0.2. */
static void campaign_particles_update(void) {
    if (!g_campaign_particles_ready) return;
    campaign_particles_step((1.0f / 60.0f) * CAMP_PARTICLE_SPEED_SCALE);
}

/* Rampa Gradient_ut0k4: alfa 0 -> 0.3882353 -> 0; gris 1 -> 0.9529412 -> 1. */
static void campaign_particle_ramp(float tv, float *shade, float *alpha) {
    const float peak = 0.50340134f;
    if (tv <= 0.0f || tv >= 1.0f) {
        *shade = 1.0f;
        *alpha = 0.0f;
        return;
    }
    if (tv < peak) {
        const float k = tv / peak;
        *shade = 1.0f + (0.9529412f - 1.0f) * k;
        *alpha = 0.3882353f * k;
    } else {
        const float k = (tv - peak) / (1.0f - peak);
        *shade = 0.9529412f + (1.0f - 0.9529412f) * k;
        *alpha = 0.3882353f * (1.0f - k);
    }
}

/* Se dibuja despues de Office/Alarm (z=2) y antes de Buttons (z=5). */
static void campaign_draw_office_particles(void) {
    if (!g_campaign_particles_ready) return;
    Tex *tex = tex_get("c_other_particle");
    if (!tex || !tex->sheet) return;

    for (int i = 0; i < CAMP_PARTICLE_COUNT; i++) {
        const CampaignParticle *p = &g_campaign_particles[i];
        if (!p->active) continue;
        float shade;
        float alpha;
        campaign_particle_ramp(p->age / CAMP_PARTICLE_LIFETIME,
                               &shade, &alpha);
        alpha *= CAMP_PARTICLE_ALPHA_GAIN;
        if (alpha > 1.0f) alpha = 1.0f;
        if (alpha <= 0.002f) continue;

        const u32 color = C2D_Color32(
            (u8)(0.271146f * shade * 255.0f + 0.5f),
            (u8)(0.115155f * shade * 255.0f + 0.5f),
            (u8)(0.0281965f * shade * 255.0f + 0.5f),
            (u8)(alpha * 255.0f + 0.5f));
        const float cx = top_sx((CAMP_PARTICLE_EMITTER_X + p->x) *
                                CAMP_PARTICLE_PARENT_SCALE);
        const float cy = top_sy((CAMP_PARTICLE_EMITTER_Y + p->y) *
                                CAMP_PARTICLE_PARENT_SCALE);
        /* Tamano 3DS: 74*escala sin el 0.334, ganancia 1.15 y minimo 2.5 px. */
        float w = top_sw(CAMP_PARTICLE_TEX_W * p->scale) *
                  CAMP_PARTICLE_SIZE_GAIN;
        float h = top_sh(CAMP_PARTICLE_TEX_H * p->scale) *
                  CAMP_PARTICLE_SIZE_GAIN;
        if (w < CAMP_PARTICLE_MIN_SCREEN_PX) w = CAMP_PARTICLE_MIN_SCREEN_PX;
        if (h < CAMP_PARTICLE_MIN_SCREEN_PX) h = CAMP_PARTICLE_MIN_SCREEN_PX;
        const float angle = p->age * p->angular * (3.14159265359f / 180.0f);
        draw_tex_tint_rot(tex, cx - w * 0.5f, cy - h * 0.5f, w, h,
                          angle, color, 1.0f);
    }
}
/* Ajustes vuelve a la pantalla desde la que se abrio (menu o pausa). */
static ScreenId g_settings_return = SCR_MENU;
static int g_campaign_ending_phase = 0;
static u32 g_campaign_ending_phase_frame = 0;
static u32 g_campaign_ending_scene_frame = 0;
static u32 g_campaign_henry_parade_frame = 0;
static int g_campaign_ending_chatter_actor = -1;
static u32 g_campaign_ending_chatter_start = 0;
static u32 g_campaign_ending_chatter_stop = 0;
static u32 g_campaign_ending_next_chatter = 0;
typedef enum {
    CAMP_PHONE_CLOSED = 0,
    CAMP_PHONE_DIAL,
    CAMP_PHONE_VERIFY,
    CAMP_PHONE_CALLING,
    CAMP_PHONE_DIALOG,
    CAMP_PHONE_QUESTIONS,
    CAMP_PHONE_NO_RESPONSE,
    CAMP_PHONE_NIGHTMARE_CHOICE
} CampaignPhoneState;
static CampaignPhoneState g_campaign_phone_state = CAMP_PHONE_CLOSED;
static int g_campaign_phone_digits[4];
static int g_campaign_phone_digit_count = 0;
static int g_campaign_phone_selected_digit = -1;
static int g_campaign_phone_touch_x = 0;
static int g_campaign_phone_touch_y = 0;
static int g_campaign_phone_angle = 0;
static u32 g_campaign_phone_ready_frame = 0;
static u32 g_campaign_phone_dialog_frame = 0;
static int g_campaign_phone_number = -1;
static int g_campaign_phone_index = -1;
static const char *g_campaign_phone_lines[4];
static char g_campaign_phone_owned_lines[4][256];
static int g_campaign_phone_line_count = 0;
static int g_campaign_phone_line_index = 0;
static bool g_campaign_phone_return_questions = false;
static bool g_campaign_phone_queue_ddd = false;
static bool g_campaign_phone_queue_spy = false;
static bool g_campaign_phone_nightmare_call = false;
static bool g_campaign_3312_in_progress = false;
static bool g_campaign_3312_protocol_open = false;
static bool g_campaign_3312_active = false;
static bool g_campaign_emergency_pending = false;
static bool g_campaign_emergency_agent_delay = false;
/* Botonera original de Office.tscn: Case (vaso de cristal) se pulsa una vez
 * para dejar el pulsador al descubierto; Emergency_Button se pulsa despues.
 * via_office distingue esta alarma manual del protocolo 3312 para restaurar
 * ambos controles al agotarse Emergency_Time. */
static bool g_campaign_emergency_case_open = false;
static bool g_campaign_emergency_button_pressed = false;
static bool g_campaign_emergency_via_office = false;
static int g_campaign_3312_stage = 0;
static bool g_campaign_3312_dialog_active = false;
static bool g_campaign_3312_apartments[12];
static bool g_campaign_3312_apartment_available[12];
static u32 g_campaign_3312_timer_frame = 0;
static u32 g_campaign_emergency_agent_frame = 0;
typedef struct { float x, y, w, h; } CampaignPaper;
static CampaignPaper g_campaign_papers[6];
static int g_folder_floor = 1;
static int g_folder_apartment = 1;
static int g_paper_drag = -1;
static int g_paper_zoom = -1;
static float g_paper_grab_x, g_paper_grab_y;
static bool g_paper_moved = false;
static float g_paper_scroll_y = 0.0f;
static bool g_paper_scroll_active = false;
static int g_paper_scroll_last_y = 0;

/* The original folder is a 1724x1156 Control at scale 0.9. The bottom-screen
 * adapter cancels that scene scale and maps the full folder width to 320 px. */
static float folder_scale(void) { return (float)BOT_W / 1724.0f; }
static float folder_y(float y) {
    const float scale = folder_scale();
    return ((float)BOT_H - 1156.0f * scale) * 0.5f + y * scale;
}
static Rect folder_rect(float x, float y, float w, float h) {
    const float scale = folder_scale();
    return rect_make(x * scale, folder_y(y), w * scale, h * scale);
}
static Rect folder_floor_button(int index) {
    static const float x[3] = { 71.99997f, 488.66666f, 903.1112f };
    return folder_rect(14.222209f + x[index], 0.2222358f + 6.8889017f,
                       350.0f, 100.0f);
}
static Rect folder_apartment_button(int index) {
    static const float x[4] = { 75.33333f, 279.77777f, 484.2222f, 688.6667f };
    return folder_rect(14.222209f + x[index], 0.2222358f + 125.777794f,
                       175.0f, 60.0f);
}
static float checklist_scale(void) { return (float)BOT_W / 907.0f; }
static float today_list_scale(void) { return (float)BOT_W / 849.0f; }
static float id_scale(void) { return 304.0f / 715.0f; }
static Rect today_list_close_rect(void) {
    const float scale = today_list_scale();
    return rect_make(755.61115f * scale,
                     8.888889f * scale - g_paper_scroll_y,
                     114.0f * 0.75f * scale, 88.0f * 0.75f * scale);
}
/* list_photo.tscn: Button táctil (0,0)-(171,218) dentro de cada ListPhoto. */
static int today_list_card_at(int x, int y) {
    const float scale = today_list_scale();
    for (int i = 0; i < g_today_count && i < 9; i++) {
        const int row = i / 3;
        const int column = i % 3;
        Rect r = rect_make((150.0f + column * 233.0f) * scale,
                           (72.5f + row * 349.0f) * scale - g_paper_scroll_y,
                           171.0f * scale, 218.0f * scale);
        if (rect_has(r, (float)x, (float)y)) return i;
    }
    return -1;
}
static Rect id_close_rect(void) {
    const float scale = id_scale();
    return rect_make(8.0f + 614.5f * scale,
                     19.0f + 13.5f * scale,
                     114.0f * 0.8f * scale, 88.0f * 0.8f * scale);
}
static Rect checklist_close_rect(void) {
    const float scale = checklist_scale();
    return rect_make(740.1667f * scale,
                     68.55557f * scale - g_paper_scroll_y,
                     114.0f * 0.8f * scale, 88.0f * 0.8f * scale);
}
static Rect entry_close_rect(void) {
    const float scale = checklist_scale();
    return rect_make(742.389f * scale,
                     67.44446f * scale - g_paper_scroll_y,
                     114.0f * 0.8f * scale, 88.0f * 0.8f * scale);
}
static Rect clown_paper_close_rect(void) {
    const float scale = checklist_scale();
    return rect_make(772.389f * scale,
                     47.444466f * scale - g_paper_scroll_y,
                     114.0f * 0.8f * scale, 88.0f * 0.8f * scale);
}
static Rect clown_paper_button_rect(void) {
    /* Touch copy of the original 327x359 clue button. This puts the
     * top-screen-only control within reach on the 3DS touch screen. */
    return rect_make(108.0f, 44.0f, 36.0f, 40.0f);
}
static const char *g_campaign_character_names[NEIGHBOR_COUNT] = {
    "roman", "lois", "robertsky", "albertsky", "angus", "elenois", "selenne",
    "arnold", "gloria", "izaack", "margarette", "nacha", "anastacha", "mia",
    "afton", "francis", "steven", "mclooy", "alf", "rafttellyn"
};

static void campaign_start(void);
static void tutorial_start(void);
static bool campaign_papers_update(const Input *in, bool docs_enabled);
static bool tutorial_paper_enabled(int paper);
static void tutorial_draw_actor(void);
static void tutorial_draw_hints(void);
static void tutorial_draw_certificate(void);
static bool tutorial_dialog_visible(void);
static bool tutorial_phone_enabled(void);
static bool tutorial_certificate_visible(void);
static void tutorial_phone_dispatch(void);
static void tutorial_phone_answer(void);
static void tutorial_phone_finished(void);
static void campaign_pause_open_menu(void);
static void campaign_pause_update(const Input *in);
static bool campaign_resume_saved(void);
static void campaign_new_day(void);
static void campaign_motion_release(void);
static void record_album_open(void);
static void game_data_wipe(void);
static void record_album_draw_bottom(void);
static void campaign_balloon_show(void);
static void campaign_shield_move(float target_y);
static void campaign_shield_reset(void);
static int campaign_alive_count(void);
static unsigned int campaign_rand_below(unsigned int bound);
static void campaign_answer_add(const char *line);
static void campaign_answer_prepare(const CampaignVisitor *visitor);
static void campaign_decision_response_prepare(const CampaignVisitor *visitor,
                                               bool allow);
static void campaign_greeting_prepare(const CampaignVisitor *visitor);
static void campaign_actor_begin_motion(CampaignActorMotion motion,
                                        float from_x, float to_x);
static int campaign_rand_0_3(void);
static void campaign_doppel_variant_select(CampaignVisitor *visitor);
static void campaign_voice_update(void);

/* Restaura Case cerrado y Emergency_Button normal (office.gd:
 * reset_emergency_button()). No reproduce sonido. */
static void campaign_emergency_reset_controls(void) {
    g_campaign_emergency_case_open = false;
    g_campaign_emergency_button_pressed = false;
    g_campaign_emergency_via_office = false;
}

/* Visibilidad de los documentos en la pared de Office.tscn (Buttons):
 * Today_List, Checklist y Folder siguen visibles aunque disable_office()
 * deshabilite la oficina; Id y Entry_Request solo existen mientras el
 * visitante actual los ha mostrado y la oficina no se ha deshabilitado
 * (allow/deny/emergencia). Al abrirse (taken), el documento desaparece de la
 * pared hasta cerrarse en la zona de documentos (en el port, g_paper_zoom). */
static bool campaign_office_doc_visible(int paper) {
    if (paper == 0 || paper == 4 || paper == 5)
        return g_paper_zoom != paper;
    if (paper != 1 && paper != 2) return false;
    if (g_paper_zoom == paper) return false;
    if (g_campaign_result != 0 || g_campaign_agent_intro ||
        g_campaign_3312_active)
        return false;
    if (g_campaign_actor_motion != CAMP_ACTOR_PRESENT ||
        g_visitor_index >= g_visitor_count)
        return false;
    const CampaignVisitor *visitor = &g_visitors[g_visitor_index];
    return paper == 1 ? visitor->id_visible : visitor->entry_visible;
}

/* Y sustituye el clic sobre Case/Emergency_Button de la pantalla superior.
 * Se conserva la ventana de interaccion que ya tenia el boton de emergencia
 * del port: visitante normal (o especial 22) presente y sin dialogo activo. */
static bool campaign_emergency_y_eligible(void) {
    return g_campaign_result == 0 &&
        g_campaign_actor_motion == CAMP_ACTOR_PRESENT &&
        !g_campaign_answered && !g_campaign_greeting_active &&
        !g_campaign_response_active && g_campaign_question < 0 &&
        !g_campaign_3312_protocol_open && !g_campaign_3312_dialog_active &&
        g_campaign_3312_stage == 0 && !g_campaign_emergency_button_pressed &&
        g_visitor_index < g_visitor_count &&
        (!g_visitors[g_visitor_index].is_special ||
         g_visitors[g_visitor_index].special_id == 22) &&
        g_paper_zoom < 0;
}

/* ------------------------------------------------------------------ */
/* Utilidades                                                          */
/* ------------------------------------------------------------------ */
/* Cadena propia del port en el idioma activo (solo avisos del port) */
static const char *L(const char *es, const char *en) {
    return (g_lang == LANG_EN) ? en : es;
}

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static void settings_apply(void) {
    lang_set(g_lang);
    audio_set_music_vol(g_music);
    audio_set_sfx_vol(g_sfx);
}

static void settings_save(void) {
    mkdir("sdmc:/3ds", 0777);          /* puede existir ya */
    mkdir(SAVE_DIR, 0777);             /* puede existir ya */
    FILE *fp = fopen(SAVE_FILE, "w");
    if (!fp) return;
    fprintf(fp, "lang=%d\nmusic=%d\nsfx=%d\n",
            g_lang, (int)lroundf(g_music * 100.0f), (int)lroundf(g_sfx * 100.0f));
    fclose(fp);
    g_settings_dirty = false;
}

static bool campaign_chester_achievement_read(void) {
    FILE *fp = fopen(CHESTER_ACHIEVEMENT_FILE, "r");
    if (!fp) return false;
    int version = 0;
    int unlocked = 0;
    const int read = fscanf(fp, "TNMN-ACHIEVEMENT %d\n%d", &version,
                            &unlocked);
    fclose(fp);
    return read == 2 && version == 1 && unlocked != 0;
}

static void campaign_chester_achievement_write(void) {
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *fp = fopen(CHESTER_ACHIEVEMENT_FILE, "w");
    if (!fp) return;
    fprintf(fp, "TNMN-ACHIEVEMENT 1\n1\n");
    fclose(fp);
}

/* Campaign equivalents of the original Record singleton's global counters
 * and Achievements.unlock_achivement() flags. The checkpoint file is only the
 * active run; these values survive starting a new campaign. */
static void campaign_profile_write(void) {
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *fp = fopen(CAMPAIGN_PROFILE_FILE, "w");
    if (!fp) return;
    fprintf(fp, "TNMN-PROFILE 2\n%d %d %d %d %d\n",
            g_campaign_record_doppels_captured,
            g_campaign_record_doppels_got_in,
            g_campaign_record_entries_denied,
            g_campaign_record_neighbors_killed,
            g_campaign_record_days_completed);
    for (int i = 0; i < 21; i++)
        fputc(g_campaign_achievement_unlocked[i] ? '1' : '0', fp);
    fputc('\n', fp);
    fclose(fp);
}

static void campaign_profile_read(void) {
    memset(g_campaign_achievement_unlocked, 0,
           sizeof(g_campaign_achievement_unlocked));
    g_campaign_record_doppels_captured = 0;
    g_campaign_record_doppels_got_in = 0;
    g_campaign_record_entries_denied = 0;
    g_campaign_record_neighbors_killed = 0;
    g_campaign_record_days_completed = 0;

    FILE *fp = fopen(CAMPAIGN_PROFILE_FILE, "r");
    if (fp) {
        int version = 0;
        int captured = 0, got_in = 0, denied = 0, killed = 0, days = 0;
        char flags[22] = { 0 };
        (void)fscanf(fp, "TNMN-PROFILE %d\n", &version);
        int read = 0;
        if (version == 1) {
            read = fscanf(fp, "%d %d %d %d\n%21s", &captured, &denied,
                          &killed, &days, flags);
        } else if (version == 2) {
            read = fscanf(fp, "%d %d %d %d %d\n%21s", &captured, &got_in,
                          &denied, &killed, &days, flags);
        }
        fclose(fp);
        bool valid = ((version == 1 && read == 5) ||
                      (version == 2 && read == 6)) && captured >= 0 &&
                     got_in >= 0 && denied >= 0 && killed >= 0 && days >= 0 &&
                     strlen(flags) == 21;
        for (int i = 0; valid && i < 21; i++)
            valid = flags[i] == '0' || flags[i] == '1';
        if (valid) {
            g_campaign_record_doppels_captured = captured;
            g_campaign_record_doppels_got_in = got_in;
            g_campaign_record_entries_denied = denied;
            g_campaign_record_neighbors_killed = killed;
            g_campaign_record_days_completed = days;
            for (int i = 0; i < 21; i++)
                g_campaign_achievement_unlocked[i] = flags[i] == '1';
            if (version == 1) campaign_profile_write();
        }
    }

    /* Migrate the earlier Chester-only save into the campaign achievement
     * archive without taking away an already-earned badge. */
    if (!g_campaign_achievement_unlocked[7] &&
        campaign_chester_achievement_read()) {
        g_campaign_achievement_unlocked[7] = true;
        campaign_profile_write();
    }
}

static void campaign_achievement_unlock(int number) {
    if (number < 0 || number >= 21 ||
        g_campaign_achievement_unlocked[number]) return;
    g_campaign_achievement_unlocked[number] = true;
    campaign_profile_write();
    g_campaign_achievement_trophy_active = true;
    g_campaign_achievement_trophy_frame = campaign_frame();
    g_campaign_achievement_trophy_id = number;
    audio_sfx("sfx_magic_dust");
}

/* Record.posters is global progress in the original game, not per campaign. */
static void campaign_poster_archive_read(void) {
    memset(g_campaign_poster_seen, 0, sizeof(g_campaign_poster_seen));
    FILE *fp = fopen(CAMPAIGN_POSTERS_FILE, "r");
    if (!fp) return;
    int version = 0;
    char flags[33] = { 0 };
    const int read = fscanf(fp, "TNMN-POSTERS %d\n%32s", &version, flags);
    fclose(fp);
    if (read != 2 || version != 1 || strlen(flags) != 32) return;
    for (int i = 0; i < 32; i++) {
        if (flags[i] != '0' && flags[i] != '1') {
            memset(g_campaign_poster_seen, 0,
                   sizeof(g_campaign_poster_seen));
            return;
        }
        g_campaign_poster_seen[i] = flags[i] == '1';
    }
}

static void campaign_poster_archive_write(void) {
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *fp = fopen(CAMPAIGN_POSTERS_FILE, "w");
    if (!fp) return;
    fprintf(fp, "TNMN-POSTERS 1\n");
    for (int i = 0; i < 32; i++)
        fputc(g_campaign_poster_seen[i] ? '1' : '0', fp);
    fputc('\n', fp);
    fclose(fp);
}

static void campaign_check_all_posters(void) {
    for (int i = 0; i < 32; i++)
        if (!g_campaign_poster_seen[i]) return;
    campaign_achievement_unlock(6);
}

static bool campaign_checkpoint_read(CampaignCheckpoint *checkpoint) {
    if (!checkpoint) return false;
    FILE *fp = fopen(CAMPAIGN_SAVE_FILE, "r");
    if (!fp) return false;
    int version = 0;
    char alive[NEIGHBOR_COUNT + 1];
    memset(checkpoint, 0, sizeof(*checkpoint));
    const int read = fscanf(fp,
        "TNMN-CAMPAIGN %d\n%d %d %d %d %d %d\n%20s",
        &version, &checkpoint->day, &checkpoint->days_completed,
        &checkpoint->doppels_entered, &checkpoint->doppels_captured,
        &checkpoint->entries_denied, &checkpoint->neighbors_killed, alive);
    int conspiracy_available = 0;
    int chester_question = 1;
    int chester_badge_unlocked = 0;
    int extra_read = 0;
    if (version == 2)
        extra_read = fscanf(fp, "%d", &conspiracy_available);
    else if (version == 3)
        extra_read = fscanf(fp, "%d %d %d", &conspiracy_available,
                            &chester_question, &chester_badge_unlocked);
    fclose(fp);
    if (read != 8 || (version < 1 || version > 3) ||
        (version == 2 && extra_read != 1) ||
        (version == 3 && extra_read != 3) ||
        checkpoint->day < 1 ||
        checkpoint->day > 11 || checkpoint->days_completed < 0 ||
        checkpoint->doppels_entered < 0 || checkpoint->doppels_captured < 0 ||
        checkpoint->entries_denied < 0 || checkpoint->neighbors_killed < 0 ||
        chester_question < 1 || chester_question > 999 ||
        strlen(alive) != NEIGHBOR_COUNT) return false;
    checkpoint->conspiracy_available = conspiracy_available != 0;
    checkpoint->chester_question = chester_question;
    checkpoint->chester_badge_unlocked = chester_badge_unlocked != 0;
    for (int i = 0; i < NEIGHBOR_COUNT; i++) {
        if (alive[i] != '0' && alive[i] != '1') return false;
        checkpoint->alive[i] = alive[i] == '1';
    }
    return true;
}

static bool campaign_checkpoint_write(void) {
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *fp = fopen(CAMPAIGN_SAVE_FILE, "w");
    if (!fp) return false;
    char alive[NEIGHBOR_COUNT + 1];
    for (int i = 0; i < NEIGHBOR_COUNT; i++)
        alive[i] = g_neighbor_alive[i] ? '1' : '0';
    alive[NEIGHBOR_COUNT] = '\0';
    fprintf(fp, "TNMN-CAMPAIGN 3\n%d %d %d %d %d %d\n%s\n%d %d %d\n",
        g_campaign_day, g_campaign_days_completed, g_campaign_doppels_entered,
        g_campaign_doppels_captured, g_campaign_entries_denied,
        g_campaign_neighbors_killed, alive,
        g_campaign_conspiracy_available ? 1 : 0, g_campaign_chester_question,
        g_campaign_chester_badge_unlocked ? 1 : 0);
    const bool ok = ferror(fp) == 0;
    fclose(fp);
    return ok;
}

static bool campaign_checkpoint_available(void) {
    CampaignCheckpoint checkpoint;
    /* Game_Modes only exposes Continue after campaign_day has advanced. */
    return campaign_checkpoint_read(&checkpoint) && checkpoint.day > 1;
}

static void campaign_checkpoint_apply(const CampaignCheckpoint *checkpoint) {
    if (!checkpoint) return;
    g_campaign_day = checkpoint->day;
    g_campaign_days_completed = checkpoint->days_completed;
    g_campaign_doppels_entered = checkpoint->doppels_entered;
    g_campaign_doppels_captured = checkpoint->doppels_captured;
    g_campaign_entries_denied = checkpoint->entries_denied;
    g_campaign_neighbors_killed = checkpoint->neighbors_killed;
    g_campaign_conspiracy_available = checkpoint->conspiracy_available;
    g_campaign_chester_question = checkpoint->chester_question;
    g_campaign_chester_badge_unlocked =
        checkpoint->chester_badge_unlocked ||
        campaign_chester_achievement_read();
    if (g_campaign_chester_badge_unlocked &&
        !g_campaign_achievement_unlocked[7]) {
        g_campaign_achievement_unlocked[7] = true;
        campaign_profile_write();
    }
    for (int i = 0; i < NEIGHBOR_COUNT; i++) {
        g_neighbor_alive[i] = checkpoint->alive[i];
        g_neighbor_home[i] = checkpoint->alive[i];
    }
    memset(g_campaign_apartment_infected, 0,
           sizeof(g_campaign_apartment_infected));
    g_campaign_infected = false;
}

static void settings_load(void) {
    FILE *fp = fopen(SAVE_FILE, "r");
    if (!fp) return;
    char line[64];
    while (fgets(line, sizeof(line), fp)) {
        int v = 0;
        if (sscanf(line, "lang=%d", &v) == 1) {
            g_lang = (v == LANG_EN) ? LANG_EN : LANG_ES;
        } else if (sscanf(line, "music=%d", &v) == 1) {
            g_music = clampf((float)v / 100.0f, 0.0f, 1.0f);
        } else if (sscanf(line, "sfx=%d", &v) == 1) {
            g_sfx = clampf((float)v / 100.0f, 0.0f, 1.0f);
        }
    }
    fclose(fp);
}

/* ------------------------------------------------------------------ */
/* Transiciones entre pantallas                                       */
/* ------------------------------------------------------------------ */
static void change_screen(ScreenId id) {
    if (app.trans_dir != 0) return;
    /* La voz del telefono solo pertenece a campana. Ajustes se abre desde la
     * pausa y conserva la campana pausada, por lo que no debe cortarse. */
    if (app.screen == SCR_CAMPAIGN && id != SCR_CAMPAIGN &&
        id != SCR_SETTINGS)
        audio_phone_voice_stop();
    app.next_screen = id;
    app.trans_dir = 1;
    app.popup = POP_NONE;
}

static void update_transition(void) {
    if (app.screen == SCR_TITLE && app.intro_phase != INTRO_IDLE) {
        static const float step[] = { 0.0f, 1.0f / 45.0f,
                                      1.0f / 18.0f, 1.0f / 24.0f };
        app.intro_time += step[app.intro_phase];
        if (app.intro_time >= 1.0f) {
            app.intro_time = 0.0f;
            if (app.intro_phase == INTRO_FADE_TITLE) {
                app.intro_phase = INTRO_OPEN_SHIELD;
                audio_sfx("sfx_window");
            } else if (app.intro_phase == INTRO_OPEN_SHIELD) {
                app.intro_phase = INTRO_ZOOM_OFFICE;
            } else {
                app.screen = SCR_MENU;
                app.menu_intro = 0.0f; /* las opciones entran una a una */
                ui_reset();
            }
        }
        return;
    }
    if (app.screen == SCR_MENU && app.menu_intro < 1.0f) {
        app.menu_intro = clampf(app.menu_intro + 1.0f / 30.0f, 0.0f, 1.0f);
    }
    if (app.trans_dir == 0) return;
    const float step = 1.0f / 10.0f; /* ~10 frames a 60 fps */
    app.trans_alpha += app.trans_dir * step;
    if (app.trans_dir > 0 && app.trans_alpha >= 1.0f) {
        app.trans_alpha = 1.0f;
        app.screen = app.next_screen;
        app.popup = POP_NONE;
        ui_reset();
        app.trans_dir = -1;
    } else if (app.trans_dir < 0 && app.trans_alpha <= 0.0f) {
        app.trans_alpha = 0.0f;
        app.trans_dir = 0;
    }
}

/* ------------------------------------------------------------------ */
/* Dibujo de botones y paneles                                        */
/* ------------------------------------------------------------------ */
static void draw_panel(float x, float y, float w, float h) {
    draw_rect(x + 3.0f, y + 4.0f, w, h, COL_SHADOW);
    draw_tex(tex_get("paper_panel"), x, y, w, h);
}

/*
 * Boton de papel con etiqueta centrada (con ajuste de linea si hace falta).
 *   font_name: "small" (12px), "body" (16px), "large" (22px), "title" (26px)
 */
static void draw_button(Rect r, const char *paper, const char *label,
                        const char *font_name, float scale, float line_gap,
                        bool down, bool dark) {
    float dy = down ? 2.0f : 0.0f;
    u32 ink = dark ? COL_TEXT_LT : COL_TEXT;
    if (down) draw_rect(r.x + 2.0f, r.y + 3.0f, r.w, r.h, COL_SHADOW);
    draw_tex(tex_get(paper), r.x, r.y + dy, r.w, r.h);
    if (down) draw_rect(r.x + 2.0f, r.y + dy + 2.0f, r.w - 4.0f, r.h - 4.0f,
                        C2D_Color32(0, 0, 0, 40));
    Font *f = font_get(font_name);
    if (!f || !label) return;
    float max_w = r.w - 16.0f;
    float th = text_wrap_height(f, label, max_w, line_gap, scale);
    text_draw_wrap(f, label, r.x + 8.0f, r.y + dy + (r.h - th) * 0.5f, max_w,
                   line_gap, ink, 1, scale);
}

/*
 * El panel de papel (Paper_02) lleva el espiral dibujado en el borde
 * izquierdo (~44 px). El texto util empieza a la derecha del espiral.
 */
#define PANEL_CX 181.0f

/* Fondo de pared para la pantalla inferior (siempre cubre 320x240) */
static void draw_bot_wall(void) {
    draw_rect(0.0f, 0.0f, BOT_W, BOT_H, COL_WALL);
    draw_rect(0.0f, 0.0f, BOT_W, 6.0f, COL_WALL_D);
    draw_rect(0.0f, BOT_H - 6.0f, BOT_W, 6.0f, COL_WALL_D);
}

/* Escena de la oficina en la pantalla superior (cover, sin bandas) */
static void draw_office_top(const char *base_tex, bool frame) {
    const float w = SCENE_W * COVER_SCALE;
    const float h = SCENE_H * COVER_SCALE;
    draw_tex(tex_get(base_tex), COVER_OFFX, 0.0f, w, h);
    if (frame) draw_tex(tex_get("office_frame"), COVER_OFFX, 0.0f, w, h);
}

/* ------------------------------------------------------------------ */
/* PANTALLA: TITULO                                                    */
/* ------------------------------------------------------------------ */
static void title_enter(void) {
    audio_music("music_menu");
}

static void title_update(const Input *in) {
    if (app.intro_phase == INTRO_IDLE &&
        (in->touch_up || (in->kDown & KEY_A))) {
        audio_sfx("sfx_select");
        app.intro_phase = INTRO_FADE_TITLE;
        app.intro_time = 0.0f;
    }
}

static void title_draw_top(void) {
    float fade = 0.0f, opened = 0.0f, zoom = 0.0f;
    if (app.intro_phase == INTRO_FADE_TITLE) fade = app.intro_time;
    if (app.intro_phase == INTRO_OPEN_SHIELD) { fade = 1.0f; opened = app.intro_time; }
    if (app.intro_phase == INTRO_ZOOM_OFFICE) { fade = 1.0f; opened = 1.0f; zoom = app.intro_time; }

    draw_office_top("bg_office", false);
    float office_scale = 1.0f + 0.18f * zoom;
    float ow = SCENE_W * COVER_SCALE * office_scale;
    float oh = SCENE_H * COVER_SCALE * office_scale;
    draw_tex(tex_get("office_frame"), (TOP_W - ow) * 0.5f,
             (TOP_H - oh) * 0.5f, ow, oh);

    float shield_y = 14.0f - 108.0f * opened;
    float shield_alpha = app.intro_phase == INTRO_ZOOM_OFFICE ? 1.0f - zoom : 1.0f;
    draw_tex_a(tex_get("intro_shield"), 82.0f, shield_y, 236.0f, 176.0f,
               shield_alpha);

    Tex *logo = tex_get("title_logo");
    float lw = 282.0f, lh = 158.6f;
    draw_tex_a(logo, (TOP_W - lw) * 0.5f, 12.0f, lw, lh, 1.0f - fade);

}

static void title_draw_bottom(void) {
    /* El logo vive solo arriba; abajo, solo la invitacion a continuar. */
    draw_bot_wall();
    float fade = app.intro_phase == INTRO_FADE_TITLE ? app.intro_time
        : (app.intro_phase == INTRO_IDLE ? 0.0f : 1.0f);
    float pulse = 0.65f + 0.35f * sinf((float)(app.frame % 120) / 120.0f
                                       * 6.2831853f);
    u32 color = C2D_Color32(240, 225, 215,
                            (u8)(pulse * (1.0f - fade) * 255.0f));
    text_draw_center(font_get("title"), tr("Click_Menu_Text"), BOT_W * 0.5f,
                     104.0f, color, 0.9f);
    /* Condicion del autor: dejar claro que es un proyecto fan y gratuito. */
    text_draw_center(font_get("small"),
                     L("Proyecto fan no oficial - Gratis",
                       "Unofficial fan project - Free"),
                     BOT_W * 0.5f, 214.0f,
                     C2D_Color32(240, 225, 215, (u8)((1.0f - fade) * 255.0f)),
                     0.9f);
    if (audio_error()[0]) {
        Font *fs = font_get("small");
        text_draw(fs, audio_error(), 4.0f, 222.0f, COL_BAD, 0.7f);
    }
}

/* ------------------------------------------------------------------ */
/* PANTALLA: MENU PRINCIPAL                                            */
/* ------------------------------------------------------------------ */
static const char *k_menu_labels[5] = {
    "Play_Button_Text", "Record_Button_Text", "Settings_Button_Text",
    "Credits_Button_Text", "Quit_Button_Text"
};
static const int k_menu_ids[5] = {
    UI_PLAY, UI_RECORD, UI_SETTINGS, UI_CREDITS, UI_QUIT
};

static Rect menu_button_rect(int i) {
    return rect_make(55.0f, 9.0f + (float)i * 45.0f, 210.0f, 38.0f);
}

/* Replica el boton vino oscuro del menu original, adaptado a 320x240. */
static void draw_menu_button(Rect r, const char *label, bool down) {
    u32 border = C2D_Color32(33, 5, 25, 255);
    u32 fill = down ? C2D_Color32(158, 51, 94, 205)
                    : C2D_Color32(50, 1, 17, 185);
    draw_rect(r.x, r.y, r.w, r.h, border);
    draw_rect(r.x + 2.0f, r.y + 2.0f, r.w - 4.0f, r.h - 4.0f, fill);

    Font *f = font_get("large");
    if (!f || !label) return;
    float scale = 0.78f;
    float cx = r.x + r.w * 0.5f;
    float y = r.y + (r.h - f->line_h * scale) * 0.5f;
    u32 outline = C2D_Color32(0, 0, 0, 230);
    text_draw_center(f, label, cx - 1.0f, y, outline, scale);
    text_draw_center(f, label, cx + 1.0f, y, outline, scale);
    text_draw_center(f, label, cx, y - 1.0f, outline, scale);
    text_draw_center(f, label, cx, y + 1.0f, outline, scale);
    text_draw_center(f, label, cx, y, C2D_Color32(255, 255, 255, 255), scale);
}

static void menu_update(const Input *in) {
    if (app.menu_intro < 1.0f) return; /* aun estan entrando */
    for (int i = 0; i < 5; i++) {
        if (ui_tap(in, k_menu_ids[i], menu_button_rect(i))) {
            switch (k_menu_ids[i]) {
                case UI_PLAY:
                    audio_sfx("sfx_paper");
                    change_screen(SCR_MODES);
                    break;
                case UI_RECORD:
                    audio_sfx("sfx_click");
                    record_album_open();
            app.popup = POP_RECORD;
                    break;
                case UI_SETTINGS:
                    audio_sfx("sfx_click");
                    g_settings_return = SCR_MENU;
                    change_screen(SCR_SETTINGS);
                    break;
                case UI_CREDITS:
                    audio_sfx("sfx_click");
                    change_screen(SCR_CREDITS);
                    break;
                case UI_QUIT:
                    app.quit = true;
                    break;
            }
            return;
        }
    }
}

static void menu_draw_top(void) {
    float t = clampf(app.menu_intro, 0.0f, 1.0f);
    float ease = t * t * (3.0f - 2.0f * t);
    float scale = 1.12f - 0.12f * ease;
    float w = SCENE_W * COVER_SCALE * scale;
    float h = SCENE_H * COVER_SCALE * scale;
    draw_tex(tex_get("menu_bg"), (TOP_W - w) * 0.5f,
             (TOP_H - h) * 0.5f, w, h);
}

static void menu_draw_bottom(void) {
    draw_bot_wall();
    for (int i = 0; i < 5; i++) {
        /* Entrada escalonada desde la derecha. */
        const float t = clampf((app.menu_intro - i * 0.12f) / 0.52f,
                               0.0f, 1.0f);
        const float rest = (1.0f - t) * (1.0f - t);
        Rect r = menu_button_rect(i);
        r.x += rest * (BOT_W - r.x);
        draw_menu_button(r, tr(k_menu_labels[i]), ui_down(k_menu_ids[i]));
    }
}

/* ------------------------------------------------------------------ */
/* PANTALLA: MODOS DE JUEGO                                            */
/* ------------------------------------------------------------------ */
typedef struct {
    const char *label_id;
    const char *desc_id;   /* NULL -> descripcion propia del port */
    int         ui_id;
    PopupId     popup;
} ModeInfo;

static const ModeInfo k_modes[6] = {
    { "Tutorial_Button_Text",     "Tutorial_Text",      UI_MODE_TUTORIAL,  POP_TUTORIAL  },
    { "Campaign_Button_Text",     "Campaign_Text",      UI_MODE_CAMPAIGN,  POP_NONE      },
    { "Arcade_Mode_Button",       "Arcade_Text",        UI_MODE_ARCADE,    POP_ARCADE    },
    { "Nightmare_Mode_Button",    "Nightmare_Text",     UI_MODE_NIGHTMARE, POP_NIGHTMARE },
    { "Custom_Mode_Button_Text",  "Custom_Mode_Text",   UI_MODE_CUSTOM,    POP_CUSTOM    },
    { "Card_Mode_Button_Text",    "Card_Mode_Text",     UI_MODE_CARD,      POP_CARD      },
};

static Rect mode_button_rect(int i) {
    float x = (i % 2 == 0) ? 12.0f : 164.0f;
    float y = 40.0f + (float)(i / 2) * 55.0f;
    return rect_make(x, y, 144.0f, 50.0f);
}

static Rect modes_back_rect(void) {
    return rect_make(92.0f, 208.0f, 136.0f, 28.0f);
}

static Rect campaign_select_continue_rect(void) {
    return rect_make(22.0f, 143.0f, 132.0f, 34.0f);
}
static Rect campaign_select_new_rect(void) {
    return rect_make(g_campaign_save_available ? 166.0f : 94.0f,
                     143.0f, 132.0f, 34.0f);
}
static Rect campaign_select_cancel_rect(void) {
    return rect_make(92.0f, 188.0f, 136.0f, 30.0f);
}
static Rect campaign_reset_yes_rect(void) {
    return rect_make(26.0f, 160.0f, 126.0f, 34.0f);
}
static Rect campaign_reset_no_rect(void) {
    return rect_make(168.0f, 160.0f, 126.0f, 34.0f);
}

static void modes_update(const Input *in) {
    for (int i = 0; i < 6; i++) {
        if (ui_tap(in, k_modes[i].ui_id, mode_button_rect(i))) {
            audio_sfx("sfx_click");
            if (k_modes[i].ui_id == UI_MODE_CAMPAIGN &&
                !g_tutorial_completed) {
                app.popup = POP_LOCKED;
            } else if (k_modes[i].ui_id == UI_MODE_CAMPAIGN) {
                g_campaign_save_available = campaign_checkpoint_available();
                app.popup = POP_CAMPAIGN;
            } else {
                app.popup = k_modes[i].popup;
            }
            return;
        }
    }
    if (ui_tap(in, UI_BACK, modes_back_rect())) {
        audio_sfx("sfx_select");
        change_screen(SCR_MENU);
    }
}

static void modes_draw_top(void) {
    draw_office_top("menu_bg", false);
}

static void modes_draw_bottom(void) {
    draw_bot_wall();
    Rect head = rect_make(55.0f, 3.0f, 210.0f, 32.0f);
    draw_button(head, "paper_btn", tr("Game_Modes_Text"), "body", 0.85f, 0.0f,
                false, false);
    for (int i = 0; i < 6; i++) {
        draw_button(mode_button_rect(i), "paper_wide", tr(k_modes[i].label_id),
                    "small", 1.08f, 1.0f, ui_down(k_modes[i].ui_id), false);
        if (k_modes[i].ui_id == UI_MODE_CAMPAIGN && !g_tutorial_completed) {
            const Rect r = mode_button_rect(i);
            draw_rect(r.x, r.y, r.w, r.h, C2D_Color32(0, 0, 0, 140));
        }
    }
    draw_button(modes_back_rect(), "paper_small", tr("Menu_Button_Text"),
                "small", 0.95f, 0.0f, ui_down(UI_BACK), false);
}

/* ------------------------------------------------------------------ */
/* VENTANAS EMERGENTES (pantalla inferior)                             */
/* ------------------------------------------------------------------ */
static Rect popup_ok_rect(void) {
    return rect_make(126.0f, 180.0f, 110.0f, 32.0f);
}

static const char *popup_title(PopupId p) {
    switch (p) {
        case POP_RECORD:    return tr("Record_Button_Text");
        case POP_TUTORIAL:  return tr("Tutorial_Button_Text");
        case POP_ARCADE:    return tr("Arcade_Mode_Button");
        case POP_NIGHTMARE:
        case POP_NIGHTMARE_CALL: return tr("Nightmare_Mode_Button");
        case POP_CUSTOM:    return tr("Custom_Mode_Button_Text");
        case POP_CARD:      return tr("Card_Mode_Button_Text");
        case POP_CAMPAIGN:
        case POP_LOCKED:    return tr("Campaign_Button_Text");
        case POP_CAMPAIGN_RESET:
        case POP_WIPE_DATA: return tr("Warning_Title_Text");
        default:            return "";
    }
}

static const char *popup_body(PopupId p) {
    switch (p) {
        case POP_RECORD:
            return L("El registro de partidas estará disponible en la Fase 3 del port.",
                     "Game records will be available in Phase 3 of the port.");
        case POP_TUTORIAL: return tr("Tutorial_Text");
        case POP_LOCKED:   return tr("Unlock_Campaing_Text");
        case POP_WIPE_DATA:
            return L("¿Borrar partida, logros, carteles y ajustes? No se puede deshacer. El juego se cerrará.",
                     "Delete your save, achievements, posters and settings? This cannot be undone. The game will close.");
        case POP_NIGHTMARE_CALL:
            return L("Modo Pesadilla: próximamente. Tu campaña continúa.",
                     "Nightmare Mode: coming soon. Your campaign goes on.");
        case POP_ARCADE:
        case POP_NIGHTMARE:
        case POP_CUSTOM:
        case POP_CARD:
            return L("Este modo todavía no tiene una partida implementada en el port.",
                     "This mode does not have a playable implementation in the port yet.");
        case POP_CAMPAIGN: return tr("Campaign_Text");
        case POP_CAMPAIGN_RESET: return tr("Campaing_Reset_Text");
        default:            return "";
    }
}

static void popup_draw_bottom(void) {
    if (app.popup == POP_NONE) return;
    if (app.popup == POP_RECORD) {
        record_album_draw_bottom();
        return;
    }
    draw_rect(0.0f, 0.0f, BOT_W, BOT_H, COL_DIM);
    draw_panel(14.0f, 14.0f, 292.0f, 210.0f);

    Font *fl = font_get("large");
    Font *fs = font_get("small");
    text_draw_wrap(fl, popup_title(app.popup), 66.0f, 26.0f, 230.0f, 0.0f,
                   COL_TEXT, 1, 0.95f);
    text_draw_wrap(fs, popup_body(app.popup), 66.0f, 66.0f, 226.0f, 2.0f,
                   COL_TEXT, 0, 1.0f);
    if (app.popup == POP_TUTORIAL) {
        draw_button(rect_make(94.0f, 143.0f, 132.0f, 34.0f), "paper_btn",
                    tr("New_Game_Button_Text"), "small", 0.77f, 0.0f,
                    ui_down(UI_TUTORIAL_START), false);
        draw_button(campaign_select_cancel_rect(), "paper_small",
                    tr("Menu_Button_Text"), "small", 0.82f, 0.0f,
                    ui_down(UI_TUTORIAL_CANCEL), false);
    } else if (app.popup == POP_CAMPAIGN) {
        if (g_campaign_save_available)
            draw_button(campaign_select_continue_rect(), "paper_btn",
                        tr("Continue_Button_Text"), "small", 0.77f, 0.0f,
                        ui_down(UI_CAMPAIGN_SAVE_CONTINUE), false);
        draw_button(campaign_select_new_rect(), "paper_btn",
                    tr("New_Game_Button_Text"), "small", 0.77f, 0.0f,
                    ui_down(UI_CAMPAIGN_SAVE_NEW), false);
        draw_button(campaign_select_cancel_rect(), "paper_small",
                    tr("Menu_Button_Text"), "small", 0.82f, 0.0f,
                    ui_down(UI_CAMPAIGN_SAVE_CANCEL), false);
    } else if (app.popup == POP_CAMPAIGN_RESET ||
               app.popup == POP_WIPE_DATA) {
        draw_button(campaign_reset_yes_rect(), "paper_btn",
                    tr("Yes_Button_Text"), "body", 0.78f, 0.0f,
                    ui_down(UI_CAMPAIGN_CONFIRM_YES), false);
        draw_button(campaign_reset_no_rect(), "paper_btn",
                    tr("No_Button_Text"), "body", 0.78f, 0.0f,
                    ui_down(UI_CAMPAIGN_CONFIRM_NO), false);
    } else {
        draw_button(popup_ok_rect(), "paper_small", tr("Ok_Button_Text"),
                    "body", 0.85f, 0.0f, ui_down(UI_POPUP_OK), false);
    }
}

/* ------------------------------------------------------------------ */
/* PANTALLA: AJUSTES                                                   */
/* ------------------------------------------------------------------ */
static Rect settings_lang_rect(void) { return rect_make(176.0f, 46.0f, 120.0f, 32.0f); }
static Rect settings_slider_rect(int idx) {
    return rect_make(176.0f, idx == 0 ? 100.0f : 142.0f, 120.0f, 14.0f);
}
static Rect settings_back_rect(void) {
    return rect_make(g_settings_return == SCR_MENU ? 30.0f : 111.0f,
                     190.0f, 125.0f, 32.0f);
}
static Rect settings_wipe_rect(void) { return rect_make(168.0f, 190.0f, 125.0f, 32.0f); }

/* Borra solo los archivos que escribe el juego. La carpeta se quita si queda
 * vacia; cualquier otra cosa que haya puesto el usuario se respeta. */
static void game_data_wipe(void) {
    static const char *const files[] = {
        SAVE_FILE, CAMPAIGN_SAVE_FILE, CAMPAIGN_POSTERS_FILE,
        CAMPAIGN_PROFILE_FILE, CHESTER_ACHIEVEMENT_FILE,
        SAVE_DIR "/tutorial.cfg", SAVE_DIR "/player.cfg",
        SAVE_DIR "/certificado.bmp", SAVE_DIR "/boot.log"
    };
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++)
        remove(files[i]);
    rmdir(SAVE_DIR);
    g_settings_dirty = false;   /* no recrear los ajustes al salir */
    app.quit = true;
}
static Rect settings_test_music_rect(void) { return rect_make(13.0f, 160.0f, 94.0f, 26.0f); }
static Rect settings_test_sfx_rect(void) { return rect_make(113.0f, 160.0f, 94.0f, 26.0f); }
static Rect settings_test_tone_rect(void) { return rect_make(213.0f, 160.0f, 94.0f, 26.0f); }

/* Deslizador que se esta arrastrando (0 musica, 1 sonido, -1 ninguno) */
static int g_drag_slider = -1;

static void settings_update_slider(const Input *in, int idx, float *value) {
    Rect r = settings_slider_rect(idx);
    Rect hit = rect_make(r.x, r.y - 8.0f, r.w, r.h + 16.0f);
    if (in->touch_down && g_drag_slider < 0 &&
        rect_has(hit, (float)in->tx, (float)in->ty)) {
        g_drag_slider = idx;
    }
    if (g_drag_slider == idx && (in->touch_down || in->touch_held)) {
        float v = ((float)in->tx - r.x) / r.w;
        v = clampf(v, 0.0f, 1.0f);
        v = floorf(v * 20.0f + 0.5f) / 20.0f; /* pasos del 5% */
        if (fabsf(v - *value) > 0.001f) {
            *value = v;
            settings_apply();
            g_settings_dirty = true;
        }
    }
}

static void settings_update(const Input *in) {
    if (in->touch_down || in->touch_up) g_drag_slider = -1;
    if (ui_tap(in, UI_LANG, settings_lang_rect())) {
        g_lang = (g_lang == LANG_ES) ? LANG_EN : LANG_ES;
        settings_apply();
        g_settings_dirty = true;
        audio_sfx("sfx_select");
    }
    settings_update_slider(in, 0, &g_music);
    settings_update_slider(in, 1, &g_sfx);

    if (ui_tap(in, UI_AUDIO_MUSIC, settings_test_music_rect())) audio_test_music();
    if (ui_tap(in, UI_AUDIO_SFX, settings_test_sfx_rect())) audio_sfx("sfx_window");
    if (ui_tap(in, UI_AUDIO_TONE, settings_test_tone_rect())) audio_test_tone();

    if (g_settings_return == SCR_MENU &&
        ui_tap(in, UI_WIPE_DATA, settings_wipe_rect())) {
        audio_sfx("sfx_click");
        app.popup = POP_WIPE_DATA;
        return;
    }
    if (ui_tap(in, UI_BACK, settings_back_rect())) {
        audio_sfx("sfx_select");
        if (g_settings_dirty) settings_save();
        ScreenId dest = g_settings_return;
        g_settings_return = SCR_MENU;
        change_screen(dest);
    }
}

static void settings_draw_slider(int idx, float value) {
    Rect r = settings_slider_rect(idx);
    draw_rect(r.x - 1.0f, r.y - 1.0f, r.w + 2.0f, r.h + 2.0f, COL_TEXT);
    draw_rect(r.x, r.y, r.w, r.h, COL_TRACK);
    float fw = r.w * value;
    draw_rect(r.x, r.y, fw, r.h, COL_FILL);
    float kx = r.x + fw - 2.5f;
    if (kx < r.x - 2.0f) kx = r.x - 2.0f;
    if (kx > r.x + r.w - 2.5f) kx = r.x + r.w - 2.5f;
    draw_rect(kx, r.y - 4.0f, 5.0f, r.h + 8.0f, COL_WHITE);

    char pct[16];
    snprintf(pct, sizeof(pct), "%d%%", (int)lroundf(value * 100.0f));
    Font *fs = font_get("small");
    text_draw_right(fs, pct, 296.0f, r.y - 18.0f, COL_TEXT, 0.85f);
}

static void settings_draw_top(void) {
    draw_office_top("menu_bg", false);
}

static void settings_draw_bottom(void) {
    draw_bot_wall();
    draw_panel(6.0f, 5.0f, 308.0f, 230.0f);

    Font *fl = font_get("large");
    Font *fb = font_get("body");
    Font *fs = font_get("small");
    text_draw_center(fl, tr("Settings_Button_Text"), PANEL_CX, 13.0f, COL_TEXT, 0.95f);

    /* Idioma */
    text_draw(fb, tr("Settings_Language_Text"), 62.0f, 51.0f, COL_TEXT, 0.9f);
    draw_button(settings_lang_rect(), "paper_small",
                L("Español", "English"), "body", 0.85f, 0.0f,
                ui_down(UI_LANG), false);

    /* Musica */
    text_draw(fb, tr("Settings_Music_Text"), 62.0f, 96.0f, COL_TEXT, 0.9f);
    settings_draw_slider(0, g_music);

    /* Sonido */
    text_draw(fb, tr("Settings_Sound_Text"), 62.0f, 138.0f, COL_TEXT, 0.9f);
    settings_draw_slider(1, g_sfx);

    draw_button(settings_test_music_rect(), "paper_small", L("Música", "Music"),
                "small", 0.72f, 0.0f, ui_down(UI_AUDIO_MUSIC), false);
    draw_button(settings_test_sfx_rect(), "paper_small", L("Efecto", "Effect"),
                "small", 0.72f, 0.0f, ui_down(UI_AUDIO_SFX), false);
    draw_button(settings_test_tone_rect(), "paper_small", L("Tono", "Tone"),
                "small", 0.72f, 0.0f, ui_down(UI_AUDIO_TONE), false);

    draw_button(settings_back_rect(), "paper_small", tr("Menu_Button_Text"),
                "body", 0.85f, 0.0f, ui_down(UI_BACK), false);
    if (g_settings_return == SCR_MENU)
        draw_button(settings_wipe_rect(), "paper_small",
                    L("Borrar datos", "Delete data"), "body", 0.75f, 0.0f,
                    ui_down(UI_WIPE_DATA), false);
    if (audio_error()[0])
        text_draw(fs, audio_error(), 8.0f, 222.0f, COL_BAD, 0.75f);
}

/* ------------------------------------------------------------------ */
/* PANTALLA: CREDITOS                                                  */
/* ------------------------------------------------------------------ */
static Rect credits_back_rect(void) { return rect_make(111.0f, 198.0f, 140.0f, 28.0f); }

static void credits_update(const Input *in) {
    if (ui_tap(in, UI_BACK, credits_back_rect())) {
        audio_sfx("sfx_select");
        change_screen(SCR_MENU);
    }
}

static void credits_draw_top(void) {
    draw_office_top("menu_bg", false);
}

static void credits_draw_bottom(void) {
    draw_bot_wall();
    draw_panel(6.0f, 5.0f, 308.0f, 230.0f);

    Font *fl = font_get("large");
    Font *fs = font_get("small");
    text_draw_center(fl, tr("Credits_Button_Text"), PANEL_CX, 13.0f, COL_TEXT, 0.95f);

    char body[1600];
    snprintf(body, sizeof(body),
             "That's Not My Neighbor\n"
             "%s: Ignacio Alvarado Monge (Nachosama)\n"
             "%s: I. Alvarado, E. Vargas, J. Abarca, J. Vargas, G. y D. Quesada\n"
             "%s: Reyner Castillo / Uppbeat, szegvari, TheoJT\n"
             "%s: leodelasaguas\n%s: C + libctru + citro2d\n"
             "%s\n",
             L("Desarrollado por", "Developed by"),
             L("Diseño", "Character design"),
             L("Música", "Music"),
             L("Port a Nintendo 3DS", "Nintendo 3DS port"),
             L("Motor", "Engine"),
             L("Proyecto fan no oficial y gratuito, con permiso del autor. "
               "Compra el original en Steam.",
               "Unofficial free fan project, with the author's permission. "
               "Buy the original on Steam."));
    text_draw_wrap(fs, body, 62.0f, 38.0f, 240.0f, 0.0f, COL_TEXT, 0, 0.72f);

    draw_button(credits_back_rect(), "paper_small", tr("Menu_Button_Text"),
                "body", 0.8f, 0.0f, ui_down(UI_BACK), false);
}

/* ------------------------------------------------------------------ */
/* PANTALLA: CAMPANA (prototipo de flujo, documentos y decisiones)     */
/* ------------------------------------------------------------------ */
static Rect campaign_back_rect(void) { return rect_make(262.0f, 5.0f, 52.0f, 24.0f); }
/* Pause.tscn: Holder 938x706 escalado a 300x226 en la pantalla inferior.
 * Game_Buttons VBox centrado: 300x80, separacion 20 (coordenadas del holder). */
static float campaign_pause_scale(void) { return 300.0f / 938.0f; }
static Rect campaign_pause_button_rect(int index) {
    const float s = campaign_pause_scale();
    const float row_w = 300.0f * s;
    const float row_h = 80.0f * s;
    const float gap = 20.0f * s;
    const float x = 10.0f + (469.0f - 150.0f) * s;
    const float y = 7.0f + (353.0f - 18.0f) * s + (float)index * (row_h + gap);
    return rect_make(x, y, row_w, row_h);
}
static Rect campaign_pause_confirm_cancel_rect(void) {
    return rect_make(38.0f, 153.0f, 112.0f, 32.0f);
}
static Rect campaign_pause_confirm_menu_rect(void) {
    return rect_make(170.0f, 153.0f, 112.0f, 32.0f);
}
static Rect campaign_next_rect(void) { return rect_make(82.0f, 190.0f, 156.0f, 36.0f); }
static Rect campaign_award_continue_rect(void) {
    return rect_make(105.0f, 204.0f, 110.0f, 30.0f);
}
static Rect campaign_report_button_rect(int index) {
    const int column = index >= 3 ? 1 : 0;
    const int row = index % 3;
    return rect_make(column ? 164.0f : 12.0f, 134.0f + row * 34.0f,
                     144.0f, 31.0f);
}
static Rect campaign_news_page_rect(void) {
    return rect_make(222.0f, 6.0f, 88.0f, 24.0f);
}
static Rect campaign_report_close_rect(void) {
    return rect_make(260.0f, 6.0f, 34.0f, 20.0f);
}
static Rect campaign_report_view_rect(void) {
    return rect_make(42.0f, 38.0f, 278.0f, 202.0f);
}
static Rect campaign_confirm_yes_rect(void) {
    return rect_make(30.0f, 165.0f, 120.0f, 34.0f);
}
static Rect campaign_confirm_no_rect(void) {
    return rect_make(170.0f, 165.0f, 120.0f, 34.0f);
}
static bool campaign_next_tap(const Input *in) {
    return ui_tap(in, UI_CAMPAIGN_NEXT, campaign_next_rect()) ||
           (in->touch_up && rect_has(campaign_next_rect(), (float)in->tx, (float)in->ty)) ||
           (in->kDown & KEY_A);
}
static bool campaign_office_next_tap(const Input *in) {
    /* La oficina conserva Next en la pantalla superior; A es el control físico. */
    return (in->kDown & KEY_A) != 0;
}
static Rect campaign_dialog_continue_rect(void) { return rect_make(282.0f, 182.0f, 34.0f, 28.0f); }

static bool campaign_dialog_continue_tap(const Input *in) {
    return (in->kDown & KEY_A) ||
           (in->touch_up && rect_has(campaign_dialog_continue_rect(),
                                     (float)in->tx, (float)in->ty));
}

static void campaign_shuffle(int *values, int count) {
    for (int i = count - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        int tmp = values[i];
        values[i] = values[j];
        values[j] = tmp;
    }
}

static int campaign_pick_alive(const bool *excluded) {
    int candidates[NEIGHBOR_COUNT];
    int count = 0;
    for (int i = 0; i < NEIGHBOR_COUNT; i++)
        if (g_neighbor_alive[i] && (!excluded || !excluded[i])) candidates[count++] = i;
    return count ? candidates[rand() % count] : rand() % NEIGHBOR_COUNT;
}

static int campaign_pick_home(void) {
    int candidates[NEIGHBOR_COUNT], count = 0;
    for (int i = 0; i < NEIGHBOR_COUNT; i++)
        if (g_neighbor_alive[i] && g_neighbor_home[i]) candidates[count++] = i;
    return count ? candidates[rand() % count] : campaign_pick_alive(NULL);
}

static int campaign_pick_today(void) {
    return g_today_count ? g_today[rand() % g_today_count] : campaign_pick_alive(NULL);
}

static bool campaign_is_on_today_list(int neighbor) {
    for (int i = 0; i < g_today_count; i++)
        if (g_today[i] == neighbor) return true;
    return false;
}

static void campaign_record_denied_neighbor(const CampaignVisitor *visitor) {
    if (!visitor || visitor->is_doppel || visitor->is_special ||
        g_campaign_denied_count >= CAMPAIGN_MAX_VISITORS) return;
    CampaignDeniedRecord *record = &g_campaign_denied[g_campaign_denied_count++];
    record->neighbor = visitor->neighbor;
    record->on_today_list = campaign_is_on_today_list(visitor->neighbor);
    record->is_doppel = visitor->is_doppel;
    record->has_id = visitor->has_id;
    record->has_entry = visitor->has_entry;
}

/* end_screen.gd:set_level_data(): a denied real resident can go missing
 * after the report, based on the day's list and the documents that existed. */
static void campaign_end_day_prepare(void) {
    g_campaign_missing_count = 0;
    for (int i = 0; i < g_campaign_denied_count; i++) {
        const CampaignDeniedRecord *record = &g_campaign_denied[i];
        bool eligible = false;
        if (!record->is_doppel) {
            if (g_campaign_day < 3 && record->on_today_list) {
                eligible = true;
            } else if (g_campaign_day > 4) {
                eligible = record->on_today_list && record->has_id &&
                           record->has_entry;
            } else if (g_campaign_day > 2) {
                eligible = record->on_today_list && record->has_id;
            }
        }
        if (eligible && campaign_rand_below(4) == 0 &&
            record->neighbor >= 0 && record->neighbor < NEIGHBOR_COUNT &&
            g_neighbor_alive[record->neighbor]) {
            g_neighbor_alive[record->neighbor] = false;
            g_neighbor_home[record->neighbor] = false;
            g_campaign_missing[g_campaign_missing_count++] = record->neighbor;
        }
    }
    campaign_shuffle(g_campaign_missing, g_campaign_missing_count);
    /* end_screen.gd:set_newspaper(): the day-5 paper exposes 1111 only if
     * Afton is still in the campaign's living-neighbor list. */
    if (g_campaign_day == 5)
        g_campaign_conspiracy_available = g_neighbor_alive[14];
}

static void campaign_ending_set_dialog(const char *const *keys, int count) {
    g_campaign_dialog_count = count;
    g_campaign_dialog_index = 0;
    g_campaign_dialog_start_frame = campaign_frame();
    g_campaign_dialog_no_next = false;
    for (int i = 0; i < count && i < 7; i++)
        g_campaign_dialog_lines[i] = campaign_named_text(keys[i]);
}

static void campaign_start_normal_ending(bool employee_of_month) {
    g_campaign_result = employee_of_month
        ? CAMP_END_EMPLOYEE : CAMP_END_HENRY;
    g_campaign_ending_phase = 0;
    g_campaign_ending_phase_frame = campaign_frame();
    g_campaign_ending_scene_frame = campaign_frame();
    g_campaign_henry_parade_frame = campaign_frame();
    g_campaign_ending_chatter_actor = -1;
    g_campaign_ending_chatter_start = 0;
    g_campaign_ending_chatter_stop = 0;
    g_campaign_ending_next_chatter = 0;
    audio_henry_voice_stop_all();
    audio_voice_talk(false);
    audio_voice_stop();
    g_campaign_voice_configured = false;
    g_campaign_voice_talking = false;
    g_campaign_voice_visitor = -1;
    g_campaign_voice_line = -1;
    audio_music("music_background");
    audio_music_pitch(1.0f);
    if (employee_of_month) {
        /* Month.tscn waits two seconds before starting Award_01..07. */
        g_campaign_dialog_count = 0;
        g_campaign_dialog_index = 0;
    } else {
        static const char *const lines[] = {
            "henry.1", "henry.2", "henry.3", "henry.4"
        };
        campaign_ending_set_dialog(lines, 4);
    }
}

static unsigned int campaign_rand_below(unsigned int bound) {
    uint64_t range = (uint64_t)RAND_MAX + 1u;
    uint64_t limit = range - (range % bound);
    int roll;
    do {
        roll = rand();
    } while ((uint64_t)(unsigned int)roll >= limit);
    return (unsigned int)roll % bound;
}

static void campaign_doppel_variant_select(CampaignVisitor *visitor) {
    if (!visitor || (visitor->issue != CAMP_APPEARANCE &&
                     visitor->issue != CAMP_WANTED)) return;
    const bool hard = visitor->appearance_hard;
    const bool wanted = visitor->issue == CAMP_WANTED;
    const int count = wanted
        ? campaign_wanted_variant_count(visitor->wanted_poster)
        : campaign_appearance_variant_count(visitor->neighbor, hard);
    if (count <= 0) return;

    float total = 0.0f;
    for (int i = 0; i < count; i++) {
        float weight = 0.0f;
        bool ok;
        if (wanted) {
            int neighbor = -1;
            ok = campaign_wanted_variant_get(visitor->wanted_poster, i,
                                             &neighbor, &weight, NULL, NULL) &&
                 neighbor == visitor->neighbor;
        } else {
            ok = campaign_appearance_variant_get(visitor->neighbor, hard, i,
                                                 &weight, NULL, NULL);
        }
        if (ok)
            total += weight;
    }
    if (total <= 0.0f) return;

    float roll = ((float)rand() / ((float)RAND_MAX + 1.0f)) * total;
    int selected = count - 1;
    for (int i = 0; i < count; i++) {
        float weight = 0.0f;
        bool ok;
        if (wanted) {
            int neighbor = -1;
            ok = campaign_wanted_variant_get(visitor->wanted_poster, i,
                                             &neighbor, &weight, NULL, NULL) &&
                 neighbor == visitor->neighbor;
        } else {
            ok = campaign_appearance_variant_get(visitor->neighbor, hard, i,
                                                 &weight, NULL, NULL);
        }
        if (!ok)
            continue;
        if (roll < weight) {
            selected = i;
            break;
        }
        roll -= weight;
    }

    float ignored_weight = 0.0f;
    u8 flags = 0;
    const char *answer = "";
    bool ok;
    if (wanted) {
        int neighbor = -1;
        ok = campaign_wanted_variant_get(visitor->wanted_poster, selected,
                                         &neighbor, &ignored_weight,
                                         &flags, &answer) &&
             neighbor == visitor->neighbor;
    } else {
        ok = campaign_appearance_variant_get(visitor->neighbor, hard, selected,
                                             &ignored_weight, &flags, &answer);
    }
    if (ok) {
        visitor->appearance_variant = (u8)selected;
        visitor->appearance_flags = flags;
        visitor->appearance_answer = answer;
    }
}

static void campaign_mutate_name(char name[32]) {
    static const char *replacement[26] = {
        "o", "d", "g", "b", "a", "t", "c", "b", "y", "i", "x", "j", "n",
        "m", "a", "q", "p", "n", "z", "f", "o", "u", "v", "w", "i", "s"
    };
    size_t length = strlen(name);
    if (length == 0) return;
    for (size_t i = 0; i < length; i++)
        name[i] = (char)tolower((unsigned char)name[i]);
    size_t position = campaign_rand_below((unsigned int)length);
    unsigned char letter = (unsigned char)name[position];
    const char *new_letter = (letter >= 'a' && letter <= 'z')
        ? replacement[letter - 'a'] : "ñ";
    size_t replacement_length = strlen(new_letter);
    if (replacement_length > 1 && length + replacement_length >= 32) return;
    if (replacement_length > 1)
        memmove(name + position + replacement_length, name + position + 1,
                length - position);
    memcpy(name + position, new_letter, replacement_length);
    if ((unsigned char)name[0] == 0xc3 && (unsigned char)name[1] == 0xb1)
        name[1] = (char)0x91;
    else
        name[0] = (char)toupper((unsigned char)name[0]);
}

static void campaign_add_visitor(int neighbor, CampaignIssue issue, bool is_doppel,
                                 bool may_enter, bool has_id, bool has_entry, int poster) {
    if (g_visitor_count >= CAMPAIGN_MAX_VISITORS) return;
    CampaignVisitor *v = &g_visitors[g_visitor_count++];
    memset(v, 0, sizeof(*v));
    v->neighbor = neighbor;
    v->issue = issue;
    v->is_doppel = is_doppel;
    v->may_enter = may_enter;
    v->has_id = has_id;
    v->has_entry = has_entry;
    /* game_manager.gd rolls document visibility only at the window after arrival. */
    v->id_visible = false;
    v->entry_visible = false;
    v->wanted_poster = poster;
    v->fake_entry_stamp = -1;
    v->appearance_hard = issue == CAMP_APPEARANCE && g_campaign_day > 5;
    v->appearance_answer = "";
    v->evidence = g_neighbors[neighbor];

    if (issue == CAMP_NO_ID) { v->has_id = false; v->id_visible = false; }
    if (issue == CAMP_NO_ENTRY) { v->has_entry = false; v->entry_visible = false; }
    if (issue == CAMP_FAKE_ID) {
        switch (campaign_rand_below(5)) {
            case 0:
                campaign_mutate_name(v->evidence.name);
                break;
            case 1:
                campaign_mutate_name(v->evidence.last_name);
                break;
            case 2: {
                int pos = 1 + (int)campaign_rand_below(7);
                char old = v->evidence.id[pos];
                unsigned int digit = campaign_rand_below(9);
                if (old >= '0' && old <= '9' && digit >= (unsigned int)(old - '0'))
                    digit++;
                v->evidence.id[pos] = (char)('0' + digit);
                break;
            }
            case 3:
                switch (campaign_rand_0_3()) {
                    case 0:
                        v->evidence.exp_date[0] = '1';
                        v->evidence.exp_date[1] = '3';
                        break;
                    case 1: v->evidence.exp_date[4] = '8'; break;
                    case 2: v->evidence.exp_date[5] = '4'; break;
                    default: v->evidence.exp_date[5] = '3'; break;
                }
                break;
            default:
                v->fake_logo = 1 + (int)campaign_rand_below(6);
                break;
        }
    } else if (issue == CAMP_FAKE_ENTRY) {
        switch (campaign_rand_below(6)) {
            case 0:
                campaign_mutate_name(v->evidence.name);
                break;
            case 1:
                campaign_mutate_name(v->evidence.last_name);
                break;
            case 2: {
                static const int apartment_positions[2] = { 2, 5 };
                int pos = apartment_positions[campaign_rand_below(2)];
                char old = v->evidence.apartment[pos];
                unsigned int digit = 1u + campaign_rand_below(3);
                if (digit >= (unsigned int)(old - '0')) digit++;
                v->evidence.apartment[pos] = (char)('0' + digit);
                break;
            }
            case 3:
                v->fake_entry_job = true;
                break;
            case 4:
                v->fake_entry_stamp = (int)campaign_rand_below(6);
                break;
            default:
                v->fake_entry_logo = 1 + (int)campaign_rand_below(6);
                break;
        }
    } else if (issue == CAMP_PERSONALITY) {
        static const int personality_pool[7] = { 0, 1, 2, 3, 4, 5, 6 };
        int candidates[7];
        int count = 0;
        for (int i = 0; i < 7; i++) {
            if (v->evidence.personality <= 2) {
                if (i <= 2) continue;
            } else if ((u32)i == v->evidence.personality) {
                continue;
            }
            candidates[count++] = personality_pool[i];
        }
        v->evidence.personality = (u32)candidates[campaign_rand_below((unsigned int)count)];
    }
    /* set_entry_info() in drag_drop_zone.gd applies this random rotation after
     * the fake-entry mutation has selected its altered field. */
    v->entry_stamp_rotation =
        (((float)rand() / (float)RAND_MAX) * 120.0f - 60.0f) * 0.01745329252f;
}

static void campaign_add_special(int special_id, bool may_enter, bool is_doppel) {
    if (g_visitor_count >= CAMPAIGN_MAX_VISITORS) return;
    CampaignVisitor *v = &g_visitors[g_visitor_count++];
    memset(v, 0, sizeof(*v));
    v->neighbor = 0;
    v->issue = CAMP_VALID;
    v->is_doppel = is_doppel;
    v->may_enter = may_enter;
    v->is_special = true;
    v->special_id = special_id;
    v->evidence = g_neighbors[0];
}

static int campaign_wanted_neighbor(int poster) {
    static const int poster_neighbor[32] = {
        0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
        16,17,18,19,0,15,3,4,12,5,6,9,16,13,12,19
    };
    switch (poster) {
        case 21: return 0;
        case 22: return 15;
        case 23: return 3;
        case 24: return 4;
        case 25: return 12;
        case 26: return 5;
        case 27: return 6;
        case 28: return 9;
        case 29: return 16;
        case 30: return 13;
        case 31: return 12;
        case 32: return 19;
        default: return poster_neighbor[(poster - 1) % 32];
    }
}

static int campaign_choose_poster(void) {
    int unseen[32], count = 0;
    for (int i = 0; i < 32; i++) if (!g_campaign_poster_seen[i]) unseen[count++] = i + 1;
    if (count == 0) return rand() % 32 + 1;
    return unseen[rand() % count];
}

static int campaign_home_count(void) {
    int count = 0;
    for (int i = 0; i < NEIGHBOR_COUNT; i++)
        if (g_neighbor_alive[i] && g_neighbor_home[i]) count++;
    return count;
}

/* Equivale a randi_range(0, 3): cuatro resultados discretos equiprobables. */
static int campaign_rand_0_3(void) {
    return (int)campaign_rand_below(4);
}

/* randf_range(0, 3) == 0 in Godot is true only when randf() is exactly 0. */
static bool campaign_randf_0_3_is_zero(void) {
    return rand() == 0;
}

static void campaign_notice_current_visitor(void) {
    if (g_visitor_index >= g_visitor_count) return;
    const CampaignVisitor *visitor = &g_visitors[g_visitor_index];
    const int poster = visitor->wanted_poster;
    if (visitor->issue != CAMP_WANTED || poster < 1 || poster > 32 ||
        g_campaign_poster_seen[poster - 1]) return;
    g_campaign_poster_seen[poster - 1] = true;
    campaign_poster_archive_write();
    campaign_check_all_posters();
    g_wanted_notice_active = true;
    g_wanted_notice_start_frame = campaign_frame();
    audio_sfx("sfx_magic_dust");
}

static void campaign_setup_arrival_documents(CampaignVisitor *visitor) {
    if (!visitor || visitor->is_special) return;
    visitor->id_visible = g_campaign_day > 2 && visitor->has_id &&
                          campaign_rand_0_3() != 0;
    visitor->entry_visible = g_campaign_day > 4 && visitor->has_entry &&
                             campaign_rand_0_3() != 0;
    if (visitor->id_visible || visitor->entry_visible)
        audio_sfx("sfx_paper");
}

static void campaign_new_day(void) {
    /* Escena Office nueva: Office/Particles reinicia su ciclo y preproceso. */
    campaign_particles_reset();
    /* game_manager.gd:_on_timer_timeout() llama office.open_shield(). */
    campaign_emergency_reset_controls();
    campaign_shield_move(-350.0f);
    /* game_manager.gd:set_callable_numbers(): if campaing_day > 3, call
     * _on_office_clown_paper_taken(), which shows the original note and
     * appends 6666 to the office phone's callable numbers. */
    g_campaign_clown_call_unlocked = g_campaign_day > 3;
    memset(g_campaign_apartment_infected, 0,
           sizeof(g_campaign_apartment_infected));
    g_campaign_infected = false;
    g_campaign_denied_count = 0;
    g_campaign_missing_count = 0;
    g_campaign_report_allow_count = 0;
    g_campaign_report_deny_count = 0;
    g_campaign_report_eliminated_count = 0;
    g_campaign_report_killed_3312_count = 0;
    g_campaign_report_page = -1;
    g_campaign_news_page = 0;
    g_campaign_report_scroll = 0.0f;
    g_campaign_report_scrolling = false;
    g_campaign_confirm_action = CAMP_CONFIRM_NONE;
    g_campaign_spy_call_used_today = false;
    g_campaign_afton_ending = false;
    g_campaign_was_killed = false;
    g_campaign_conspiracy_phase = 0;
    g_campaign_jail_phase = 0;
    g_campaign_death_phase = 0;
    memset(g_today_crossed, 0, sizeof(g_today_crossed));
    g_today_cross_tap_index = -1;
    g_today_cross_down_index = -1;
    g_campaign_balloon_active = false;
    int alive[NEIGHBOR_COUNT], alive_count = 0;
    for (int i = 0; i < NEIGHBOR_COUNT; i++) {
        g_neighbor_home[i] = g_neighbor_alive[i];
        if (g_neighbor_alive[i]) alive[alive_count++] = i;
    }
    campaign_shuffle(alive, alive_count);
    int target_count = g_campaign_day == 1 ? 3 :
        (g_campaign_day <= 3 ? 4 : (g_campaign_day <= 5 ? 5 :
         ((g_campaign_day == 6 || g_campaign_day == 8) ? 6 : 7)));
    g_today_count = alive_count < target_count ? alive_count : target_count;
    for (int i = 0; i < g_today_count; i++) {
        g_today[i] = alive[i];
        g_neighbor_home[alive[i]] = false;
    }
    int poster = campaign_choose_poster();
    g_wanted_notice_active = false;
    int target = campaign_wanted_neighbor(poster);
    g_visitor_count = 0;
    for (int i = 0; i < g_today_count; i++) {
        bool available_id = false;
        bool available_entry = false;
        if (g_campaign_day == 3) {
            available_id = true;
        } else if (g_campaign_day == 4) {
            available_id = campaign_rand_0_3() != 0;
        } else if (g_campaign_day == 5) {
            available_id = campaign_rand_0_3() != 0;
            available_entry = true;
        } else if (g_campaign_day >= 6) {
            if (campaign_rand_0_3() == 0) {
                /* game_manager.gd: no ID, but the entry request is present. */
                available_entry = true;
            } else if (campaign_randf_0_3_is_zero()) {
                /* Preserve the original randf_range(0, 3) == 0 condition. */
                available_id = true;
            } else {
                available_id = true;
                available_entry = true;
            }
        }
        campaign_add_visitor(g_today[i], CAMP_VALID, false, true,
                             available_id, available_entry, poster);
    }

    if (g_today_count <= 0) {
        g_visitor_count = 0;
        g_campaign_result = 2;
        return;
    }
    int today_member = g_today[rand() % g_today_count];
    int off_list = campaign_pick_home();
    switch (g_campaign_day) {
        case 1:
            campaign_add_visitor(off_list, CAMP_TODAY_LIST, true, false, false, false, 0);
            campaign_add_visitor(target, CAMP_WANTED, true,
                                 campaign_is_on_today_list(target), false, false, poster);
            break;
        case 2:
            campaign_add_visitor(today_member, CAMP_APPEARANCE, true, false, false, false, 0);
            if (campaign_home_count() > 0)
                campaign_add_visitor(off_list, CAMP_TODAY_LIST, true, false, false, false, 0);
            campaign_add_visitor(target, CAMP_WANTED, true,
                                 campaign_is_on_today_list(target), false, false, poster);
            break;
        case 3:
            campaign_add_visitor(today_member, CAMP_APPEARANCE, true, false, true, false, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_NO_ID, true, false, false, false, 0);
            if (campaign_home_count() > 0)
                campaign_add_visitor(off_list, CAMP_TODAY_LIST, true, false, true, false, 0);
            campaign_add_visitor(target, CAMP_WANTED, true,
                                 campaign_is_on_today_list(target), false, false, poster);
            break;
        case 4:
            campaign_add_visitor(today_member, CAMP_APPEARANCE, true, false, true, false, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ID, true, false, true, false, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ID, true, false, true, false, 0);
            campaign_add_visitor(target, CAMP_WANTED, true,
                                 campaign_is_on_today_list(target), false, false, poster);
            break;
        case 5:
            campaign_add_visitor(today_member, CAMP_APPEARANCE, true, false, true, true, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ID, true, false, true, true, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_NO_ENTRY, true, false, true, false, 0);
            if (campaign_home_count() > 0)
                campaign_add_visitor(off_list, CAMP_TODAY_LIST, true, false, true, true, 0);
            campaign_add_visitor(target, CAMP_WANTED, true,
                                 campaign_is_on_today_list(target), false, false, poster);
            break;
        case 6:
            campaign_add_visitor(today_member, CAMP_APPEARANCE, true, false, true, true, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ID, true, false, true, true, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ENTRY, true, false, true, true, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ENTRY, true, false, true, true, 0);
            campaign_add_visitor(target, CAMP_WANTED, true,
                                 campaign_is_on_today_list(target), false, false, poster);
            break;
        case 7:
            campaign_add_visitor(campaign_pick_today(), CAMP_APPEARANCE, true, false, true, true, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ID, true, false, true, true, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ENTRY, true, false, true, true, 0);
            campaign_add_visitor(campaign_pick_today(), CAMP_PERSONALITY, true, false, true, true, 0);
            campaign_add_visitor(target, CAMP_WANTED, true,
                                 campaign_is_on_today_list(target), false, false, poster);
            break;
        default:
            for (int i = 0, count = 1 + rand() % 2; i < count; i++)
                campaign_add_visitor(campaign_pick_today(), CAMP_APPEARANCE, true, false, true, true, 0);
            for (int i = 0, count = 1 + rand() % 2; i < count; i++)
                campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ID, true, false, true, true, 0);
            for (int i = 0, count = 1 + rand() % 2; i < count; i++)
                campaign_add_visitor(campaign_pick_today(), CAMP_FAKE_ENTRY, true, false, true, true, 0);
            for (int i = 0, count = 1 + rand() % 2; i < count; i++)
                campaign_add_visitor(campaign_pick_today(), CAMP_PERSONALITY, true, false, true, true, 0);
            campaign_add_visitor(target, CAMP_WANTED, true,
                                 campaign_is_on_today_list(target), false, false, poster);
            if (campaign_home_count() > 0 && campaign_randf_0_3_is_zero())
                campaign_add_visitor(campaign_pick_home(), CAMP_TODAY_LIST, true, false, true, true, 0);
            break;
    }
    if (g_campaign_day >= 2) campaign_add_special(20, true, false);
    if (g_campaign_day == 4) campaign_add_special(21, true, false);
    for (int i = g_visitor_count - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        CampaignVisitor tmp = g_visitors[i]; g_visitors[i] = g_visitors[j]; g_visitors[j] = tmp;
    }

    g_visitor_index = 0;
    g_campaign_close_door_pending = false;
    g_campaign_score = 0;
    g_campaign_mistakes = 0;
    g_campaign_answered = false;
    g_campaign_question_menu_open = false;
    g_campaign_correct = false;
    g_campaign_decision_allow = false;
    g_campaign_question = -1;
    g_campaign_question_cursor = 0;
    g_campaign_greeting_active = false;
    g_campaign_response_active = false;
    g_campaign_response_exit = true;
    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    g_campaign_agent_intro = false;
    g_campaign_agent_intro_started = false;
    g_campaign_agent_departing = false;
    g_campaign_actor_motion = CAMP_ACTOR_WAITING;
    g_campaign_motion_start_frame = campaign_frame();
    g_campaign_motion_from_x = 0.0f;
    g_campaign_motion_to_x = 0.0f;
    g_campaign_actor_clock_valid = false;
    g_campaign_result = 0;
    /* Adaptacion 3DS: el escritorio tactil muestra las portadas exteriores
     * originales de Office.tscn/Buttons (Today_List, ID, Entry_Request,
     * Checklist, Mini_Folder) con su proporcion nativa. La pared superior
     * conserva ademas las posiciones originales de la escena 1920x1080. */
    g_campaign_papers[0] = (CampaignPaper){ 6.0f, 41.0f, 88.0f,
                                             88.0f / (795.0f / 1071.0f) };
    g_campaign_papers[1] = (CampaignPaper){ 164.0f, 41.0f, 150.0f,
                                             150.0f / (615.0f / 388.0f) };
    g_campaign_papers[2] = (CampaignPaper){ 148.0f, 148.0f, 86.0f,
                                             86.0f / (752.0f / 707.0f) };
    g_campaign_papers[3] = (CampaignPaper){ 112.0f, 168.0f, 52.0f, 66.97f };
    g_campaign_papers[4] = (CampaignPaper){ 258.0f, 158.0f, 56.0f,
                                             56.0f / (769.0f / 1027.0f) };
    g_campaign_papers[5] = (CampaignPaper){ 6.0f, 164.0f, 86.0f,
                                             86.0f / (863.0f / 705.0f) };
    g_paper_drag = -1;
    g_paper_zoom = -1;
    g_paper_scroll_y = 0.0f;
    g_paper_scroll_active = false;
    if (g_campaign_day == 3 || g_campaign_day == 5 || g_campaign_day == 7) {
        static const char *day3[] = {
            "day3.1", "day3.2", "day3.3", "day3.4", "day3.5", "day3.6", "day3.7"
        };
        static const char *day5[] = { "day3.1", "day5.2", "day5.3", "day3.7" };
        static const char *day7[] = { "day7.1", "day7.2", "day3.7" };
        const char **keys = g_campaign_day == 3 ? day3 :
                            (g_campaign_day == 5 ? day5 : day7);
        const int count = g_campaign_day == 3 ? 7 :
                          (g_campaign_day == 5 ? 4 : 3);
        bool complete_script = true;
        for (int i = 0; i < count; i++) {
            g_campaign_dialog_lines[i] = campaign_named_text(keys[i]);
            if (!g_campaign_dialog_lines[i] || !g_campaign_dialog_lines[i][0])
                complete_script = false;
        }
        if (complete_script) {
            g_campaign_dialog_count = count;
            g_campaign_agent_intro = true;
            g_campaign_agent_intro_frame = campaign_frame();
        } else {
            g_campaign_dialog_count = 0;
        }
    }
}

static void campaign_start(void) {
    g_tutorial = false;
    audio_voice_stop();
    audio_phone_voice_stop();
    audio_siren_stop();
    campaign_emergency_reset_controls();
    campaign_shield_reset();
    campaign_clock_reset();
    g_campaign_voice_configured = false;
    g_campaign_voice_talking = false;
    g_campaign_voice_doppel = false;
    g_campaign_voice_day = -1;
    g_campaign_voice_visitor = -1;
    g_campaign_voice_line = -1;
    g_campaign_day = 1;
    g_campaign_clown_call_unlocked = false;
    g_campaign_clown_button_visible = false;
    g_campaign_conspiracy_available = false;
    g_campaign_chester_question = 1;
    g_campaign_chester_badge_unlocked =
        campaign_chester_achievement_read();
    g_campaign_chester_state = CAMP_CHESTER_IDLE;
    g_campaign_chester_answer[0] = '\0';
    g_campaign_chester_cursor = 0;
    g_campaign_chester_ufo_footsteps = 0;
    g_campaign_dialog_no_next = false;
    g_campaign_spy_call_used_today = false;
    g_campaign_afton_ending = false;
    g_campaign_was_killed = false;
    g_campaign_conspiracy_phase = 0;
    g_campaign_jail_phase = 0;
    g_campaign_death_phase = 0;
    g_campaign_doppels_entered = 0;
    g_campaign_doppels_captured = 0;
    g_campaign_entries_denied = 0;
    g_campaign_neighbors_killed = 0;
    g_campaign_days_completed = 0;
    g_campaign_denied_count = 0;
    g_campaign_missing_count = 0;
    g_campaign_achievement_trophy_active = false;
    campaign_profile_read();
    g_campaign_chester_badge_unlocked =
        g_campaign_chester_badge_unlocked ||
        g_campaign_achievement_unlocked[7];
    campaign_poster_archive_read();
    campaign_check_all_posters();
    g_wanted_notice_active = false;
    g_campaign_infected = false;
    memset(g_campaign_apartment_infected, 0, sizeof(g_campaign_apartment_infected));
    memset(g_campaign_3312_apartments, 0, sizeof(g_campaign_3312_apartments));
    memset(g_campaign_3312_apartment_available, 0,
           sizeof(g_campaign_3312_apartment_available));
    g_campaign_phone_state = CAMP_PHONE_CLOSED;
    g_campaign_phone_digit_count = 0;
    g_campaign_phone_selected_digit = -1;
    g_campaign_phone_nightmare_call = false;
    g_campaign_phone_queue_ddd = false;
    g_campaign_phone_queue_spy = false;
    g_campaign_3312_in_progress = false;
    g_campaign_3312_protocol_open = false;
    g_campaign_3312_active = false;
    g_campaign_emergency_pending = false;
    g_campaign_emergency_agent_delay = false;
    g_campaign_3312_stage = 0;
    g_campaign_3312_dialog_active = false;
    for (int i = 0; i < NEIGHBOR_COUNT; i++) {
        g_neighbor_alive[i] = true;
        g_neighbor_home[i] = true;
    }
    campaign_new_day();
}

static bool campaign_resume_saved(void) {
    g_tutorial = false;
    CampaignCheckpoint checkpoint;
    if (!campaign_checkpoint_read(&checkpoint)) return false;
    audio_voice_stop();
    audio_phone_voice_stop();
    audio_siren_stop();
    campaign_emergency_reset_controls();
    campaign_shield_reset();
    campaign_clock_reset();
    g_campaign_voice_configured = false;
    g_campaign_voice_talking = false;
    g_campaign_voice_doppel = false;
    g_campaign_voice_day = -1;
    g_campaign_voice_visitor = -1;
    g_campaign_voice_line = -1;
    g_campaign_chester_state = CAMP_CHESTER_IDLE;
    g_campaign_chester_answer[0] = '\0';
    g_campaign_chester_cursor = 0;
    g_campaign_chester_ufo_footsteps = 0;
    g_campaign_dialog_no_next = false;
    g_campaign_achievement_trophy_active = false;
    campaign_profile_read();
    campaign_poster_archive_read();
    campaign_check_all_posters();
    g_wanted_notice_active = false;
    g_campaign_phone_state = CAMP_PHONE_CLOSED;
    g_campaign_phone_digit_count = 0;
    g_campaign_phone_selected_digit = -1;
    g_campaign_phone_nightmare_call = false;
    g_campaign_phone_queue_ddd = false;
    g_campaign_phone_queue_spy = false;
    g_campaign_spy_call_used_today = false;
    g_campaign_afton_ending = false;
    g_campaign_was_killed = false;
    g_campaign_conspiracy_phase = 0;
    g_campaign_jail_phase = 0;
    g_campaign_death_phase = 0;
    g_campaign_3312_in_progress = false;
    g_campaign_3312_protocol_open = false;
    g_campaign_3312_active = false;
    g_campaign_emergency_pending = false;
    g_campaign_emergency_agent_delay = false;
    g_campaign_3312_stage = 0;
    g_campaign_3312_dialog_active = false;
    g_campaign_report_allow_count = 0;
    g_campaign_report_deny_count = 0;
    g_campaign_report_eliminated_count = 0;
    g_campaign_report_killed_3312_count = 0;
    g_campaign_report_page = -1;
    g_campaign_news_page = 0;
    g_campaign_report_scroll = 0.0f;
    g_campaign_confirm_action = CAMP_CONFIRM_NONE;
    campaign_checkpoint_apply(&checkpoint);
    if (g_campaign_day > 10 || campaign_alive_count() == 0) {
        campaign_start_normal_ending(g_campaign_day > 10 &&
                                     campaign_alive_count() == NEIGHBOR_COUNT);
    } else {
        campaign_new_day();
    }
    return true;
}

static void campaign_kill_household(int neighbor) {
    static const int partner[NEIGHBOR_COUNT] = {
        1,0,3,2,4,6,5,8,7,9,10,12,11,14,13,15,17,16,19,18
    };
    int household[2] = { neighbor, partner[neighbor] };
    for (int i = 0; i < 2; i++) {
        int resident = household[i];
        if (g_neighbor_home[resident] && g_neighbor_alive[resident]) {
            g_neighbor_alive[resident] = false;
            g_neighbor_home[resident] = false;
            g_campaign_neighbors_killed++;
            if (g_campaign_report_killed_3312_count < NEIGHBOR_COUNT)
                g_campaign_report_killed_3312[
                    g_campaign_report_killed_3312_count++] = resident;
        }
    }
}

/* game_manager.gd:remove_neighbor() removes only residents still at home. */
static void campaign_remove_neighbor(int neighbor) {
    if (neighbor < 0 || neighbor >= NEIGHBOR_COUNT ||
        !g_neighbor_alive[neighbor] || !g_neighbor_home[neighbor]) return;
    g_neighbor_alive[neighbor] = false;
    g_neighbor_home[neighbor] = false;
    g_campaign_neighbors_killed++;
    if (g_campaign_report_killed_3312_count < NEIGHBOR_COUNT)
        g_campaign_report_killed_3312[
            g_campaign_report_killed_3312_count++] = neighbor;
}

static int campaign_apartment_index(int neighbor) {
    if (neighbor < 0 || neighbor >= NEIGHBOR_COUNT) return -1;
    int floor = 0, apartment = 0;
    if (sscanf(g_neighbors[neighbor].apartment, "F%d-%d", &floor, &apartment) != 2 ||
        floor < 1 || floor > 3 || apartment < 1 || apartment > 4) return -1;
    return (floor - 1) * 4 + apartment - 1;
}

static void campaign_mark_infected(int neighbor) {
    int apartment = campaign_apartment_index(neighbor);
    if (apartment >= 0) g_campaign_apartment_infected[apartment] = true;
    g_campaign_infected = true;
}

static void campaign_report_add(CampaignReportEntry *entries, int *count,
                                const CampaignVisitor *visitor) {
    if (!entries || !count || !visitor || *count >= CAMPAIGN_MAX_VISITORS)
        return;
    entries[*count].neighbor = visitor->neighbor;
    entries[*count].issue = visitor->issue;
    entries[*count].is_doppel = visitor->is_doppel;
    (*count)++;
}

static void campaign_report_record_decision(const CampaignVisitor *visitor,
                                            bool allow) {
    if (allow) {
        campaign_report_add(g_campaign_report_allow,
                            &g_campaign_report_allow_count, visitor);
    } else {
        campaign_report_add(g_campaign_report_deny,
                            &g_campaign_report_deny_count, visitor);
    }
}

static void campaign_refresh_infected(void) {
    g_campaign_infected = false;
    for (int i = 0; i < 12; i++)
        g_campaign_infected |= g_campaign_apartment_infected[i];
}

static int campaign_question_count(void) {
    return 2 + (g_campaign_day > 2 ? 1 : 0) + (g_campaign_day > 4 ? 1 : 0);
}

static int campaign_question_option_count(void) {
    return campaign_question_count() + 1; /* No_More_Questions */
}

static const char *campaign_question_label(int index) {
    if (index == campaign_question_count())
        return tr("No_Question_Button_Text");
    switch (index) {
        case 0: return tr("Today_List_Button_Text");
        case 1: return tr("Appearance_Button_Text");
        case 2: return tr("Id_Button_Text");
        case 3: return tr("Entry_Button_Text");
        default: return "";
    }
}

static Rect campaign_question_option_rect(int index) {
    const int count = campaign_question_option_count();
    const float scale = 300.0f / 938.0f;
    const float row_w = 800.0f * scale;
    const float row_h = 80.0f * scale;
    const float gap = 25.0f * scale;
    const float total_h = count * row_h + (count - 1) * gap;
    const float y = (BOT_H - total_h) * 0.5f + index * (row_h + gap);
    return rect_make((BOT_W - row_w) * 0.5f, y, row_w, row_h);
}

static bool campaign_question_open_tap(const Input *in) {
    return (in->kDown & KEY_A) != 0;
}

static void campaign_question_choose(int option) {
    const int question_count = campaign_question_count();
    g_campaign_question_menu_open = false;
    audio_sfx("sfx_click");
    if (option < 0 || option >= question_count) return;
    if (g_visitor_index >= g_visitor_count) return;

    CampaignVisitor *visitor = &g_visitors[g_visitor_index];
    g_campaign_question = option;
    g_campaign_question_cursor = option;
    g_campaign_dialog_index = 0;
    if (g_campaign_question == 2 && visitor->has_id && !visitor->id_visible) {
        visitor->id_not_shown_dialog = true;
        visitor->id_visible = true;
        audio_sfx("sfx_paper");
    } else if (g_campaign_question == 3 && visitor->has_entry &&
               !visitor->entry_visible) {
        visitor->entry_not_shown_dialog = true;
        visitor->entry_visible = true;
        audio_sfx("sfx_paper");
    }
    campaign_answer_prepare(visitor);
    if (g_campaign_question == 2)
        visitor->id_not_shown_dialog = false;
    else if (g_campaign_question == 3)
        visitor->entry_not_shown_dialog = false;
    g_campaign_dialog_start_frame = campaign_frame();
}

static void campaign_question_menu_update(const Input *in) {
    const int count = campaign_question_option_count();
    if (in->kDown & KEY_UP) {
        g_campaign_question_cursor =
            (g_campaign_question_cursor + count - 1) % count;
        audio_sfx("sfx_select");
    } else if (in->kDown & KEY_DOWN) {
        g_campaign_question_cursor =
            (g_campaign_question_cursor + 1) % count;
        audio_sfx("sfx_select");
    }

    if (in->touch_up) {
        for (int i = 0; i < count; i++) {
            if (rect_has(campaign_question_option_rect(i),
                         (float)in->tx, (float)in->ty)) {
                g_campaign_question_cursor = i;
                campaign_question_choose(i);
                return;
            }
        }
    }
    if (in->kDown & KEY_B) {
        campaign_question_choose(count - 1);
    } else if (in->kDown & KEY_A) {
        campaign_question_choose(g_campaign_question_cursor);
    }
}

static int campaign_dialog_character_count(const char *text) {
    int count = 0;
    if (!text) return 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        if ((*p & 0xc0) != 0x80) count++;
    return count;
}

/* Text_Box.gd reveals one Unicode character every READ_RATE = 0.03 s. */
static int campaign_dialog_visible_count(const char *text) {
    int total = campaign_dialog_character_count(text);
    u32 elapsed = campaign_frame() - g_campaign_dialog_start_frame;
    int visible = (int)((uint64_t)elapsed * 5u / 9u); /* 60 Hz * 0.03 s */
    return visible < total ? visible : total;
}

static void campaign_voice_update(void) {
    const bool employee_ending_dialog =
        g_campaign_result == CAMP_END_EMPLOYEE &&
        g_campaign_ending_phase == 1 &&
        g_campaign_dialog_count > 0 &&
        g_campaign_dialog_index < g_campaign_dialog_count;
    const bool campaign_agent_visitor = !g_campaign_agent_intro &&
        g_visitor_index < g_visitor_count &&
        g_visitors[g_visitor_index].is_special &&
        g_visitors[g_visitor_index].special_id == 23;
    const bool agent_event_dialog = campaign_agent_visitor &&
        (g_campaign_3312_dialog_active ||
         (g_campaign_result == 8 && g_campaign_jail_phase == 1));
    if (g_campaign_agent_intro || agent_event_dialog ||
        employee_ending_dialog) {
        const bool agent_line_active = agent_event_dialog ||
            employee_ending_dialog ||
            (g_campaign_agent_intro_started &&
            !g_campaign_agent_departing && g_campaign_dialog_count > 0 &&
            g_campaign_dialog_index < g_campaign_dialog_count);
        if (!agent_line_active) {
            if (g_campaign_voice_configured && g_campaign_voice_visitor == -2) {
                if (g_campaign_voice_talking) audio_voice_talk(false);
                audio_voice_stop();
                g_campaign_voice_configured = false;
                g_campaign_voice_talking = false;
                g_campaign_voice_day = -1;
                g_campaign_voice_visitor = -1;
                g_campaign_voice_line = -1;
            }
            return;
        }

        if (!g_campaign_voice_configured || g_campaign_voice_visitor != -2 ||
            g_campaign_voice_day != g_campaign_day) {
            audio_voice_stop();
            audio_voice_configure_agent();
            g_campaign_voice_configured = true;
            g_campaign_voice_talking = false;
            g_campaign_voice_doppel = false;
            g_campaign_voice_day = g_campaign_day;
            g_campaign_voice_visitor = -2; /* D.D.D. no entra en la cola diaria. */
            g_campaign_voice_line = -1;
        }

        const char *agent_line = g_campaign_dialog_lines[g_campaign_dialog_index];
        const bool agent_talking = campaign_dialog_visible_count(agent_line) <
            campaign_dialog_character_count(agent_line);
        if (!agent_talking) {
            if (g_campaign_voice_talking) audio_voice_talk(false);
            g_campaign_voice_talking = false;
            g_campaign_voice_line = -1;
        } else if (!g_campaign_voice_talking ||
                   g_campaign_voice_line != g_campaign_dialog_index) {
            audio_voice_talk(true);
            g_campaign_voice_talking = true;
            g_campaign_voice_line = g_campaign_dialog_index;
        }
        return;
    }

    if (g_campaign_voice_configured && g_campaign_voice_visitor == -2) {
        if (g_campaign_voice_talking) audio_voice_talk(false);
        audio_voice_stop();
        g_campaign_voice_configured = false;
        g_campaign_voice_talking = false;
        g_campaign_voice_day = -1;
        g_campaign_voice_visitor = -1;
        g_campaign_voice_line = -1;
    }
    if (g_campaign_result == 7 || g_campaign_result == 8 ||
        g_campaign_result == 9 || g_campaign_result == CAMP_END_HENRY)
        return; /* Cutscene dialogue owns its voice. */
    if (g_campaign_result != 0 || g_campaign_agent_intro ||
        g_visitor_index >= g_visitor_count ||
        g_campaign_actor_motion == CAMP_ACTOR_WAITING) {
        if (g_campaign_voice_talking) audio_voice_talk(false);
        if (g_campaign_voice_configured &&
            g_campaign_actor_motion == CAMP_ACTOR_WAITING) {
            audio_voice_stop();
            g_campaign_voice_configured = false;
            g_campaign_voice_doppel = false;
            g_campaign_voice_day = -1;
            g_campaign_voice_visitor = -1;
        }
        g_campaign_voice_talking = false;
        g_campaign_voice_line = -1;
        return;
    }

    CampaignVisitor *visitor = &g_visitors[g_visitor_index];
    const bool chester = visitor->is_special && visitor->special_id == 20;
    if (visitor->is_special && !chester) {
        audio_voice_stop();
        g_campaign_voice_configured = false;
        g_campaign_voice_doppel = false;
        g_campaign_voice_talking = false;
        g_campaign_voice_day = -1;
        g_campaign_voice_visitor = -1;
        g_campaign_voice_line = -1;
        return;
    }

    const bool visitor_changed =
        !g_campaign_voice_configured ||
        g_campaign_voice_day != g_campaign_day ||
        g_campaign_voice_visitor != g_visitor_index;
    const bool evil_voice = !chester && (visitor->is_revealed ||
        (visitor->appearance_flags & 2) != 0);
    const bool voice_changed = visitor_changed ||
        g_campaign_voice_doppel != evil_voice;
    if (voice_changed && g_campaign_actor_motion != CAMP_ACTOR_WAITING) {
        audio_voice_stop();
        if (chester)
            audio_voice_configure(false, false); /* Chester: rough, pitch 1.2. */
        else
            audio_voice_configure(g_neighbors[visitor->neighbor].is_female != 0,
                                  evil_voice);
        g_campaign_voice_configured = true;
        g_campaign_voice_doppel = evil_voice;
        g_campaign_voice_day = g_campaign_day;
        g_campaign_voice_visitor = g_visitor_index;
        g_campaign_voice_talking = false;
        g_campaign_voice_line = -1;
    }
    if (!g_campaign_voice_configured) return;

    const bool chester_talking = chester &&
        (g_campaign_chester_state == CAMP_CHESTER_QUESTION ||
         g_campaign_chester_state == CAMP_CHESTER_FEEDBACK ||
         g_campaign_chester_state == CAMP_CHESTER_WIN_TEXT ||
         g_campaign_chester_state == CAMP_CHESTER_BADGE_TEXT ||
         g_campaign_chester_state == CAMP_CHESTER_NO_TEXT ||
         g_campaign_chester_state == CAMP_CHESTER_UFO_DIALOG);
    const bool dialog_active = g_campaign_question >= 0 ||
        g_campaign_greeting_active || g_campaign_response_active ||
        chester_talking;
    const char *line = g_campaign_dialog_index < g_campaign_dialog_count
        ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
    const bool talking = dialog_active &&
        campaign_dialog_visible_count(line) < campaign_dialog_character_count(line);
    if (!talking) {
        if (g_campaign_voice_talking) audio_voice_talk(false);
        g_campaign_voice_talking = false;
        g_campaign_voice_line = -1;
    } else if (!g_campaign_voice_talking ||
               g_campaign_voice_line != g_campaign_dialog_index) {
        audio_voice_talk(true);
        g_campaign_voice_talking = true;
        g_campaign_voice_line = g_campaign_dialog_index;
    }
}

static void campaign_dialog_prefix(const char *text, int characters,
                                   char *out, size_t out_size) {
    size_t bytes = 0;
    int count = 0;
    const unsigned char *p = (const unsigned char *)text;
    while (*p && count < characters) {
        size_t char_bytes = (*p < 0x80) ? 1u : ((*p & 0xe0) == 0xc0 ? 2u :
                              ((*p & 0xf0) == 0xe0 ? 3u : 4u));
        if (bytes + char_bytes >= out_size) break;
        for (size_t i = 0; i < char_bytes && p[i]; i++)
            out[bytes++] = (char)p[i];
        p += char_bytes;
        count++;
    }
    out[bytes] = '\0';
}

/* Caja de dialogo comun a las 5 pantallas de campana (conspiracion, telefono,
 * finales, Chester UFO y visitante normal). Text_Box.tscn ocupa
 * (0,144.55)-(320,215.66); Text_Border.png tiene el centro transparente por
 * diseno, asi que se pinta un respaldo de papel dentro de ese rect exacto
 * antes del borde y del texto para asegurar contraste en la pantalla 3DS. */
static void campaign_draw_dialog_box(const char *line, int visible_chars,
                                     u32 start_frame, bool next_enabled) {
    if (!line) line = "";
    char visible_text[512];
    campaign_dialog_prefix(line, visible_chars, visible_text,
                           sizeof(visible_text));
    const float dialog_scale = 35.0f * 1.2f * 320.0f / 1080.0f / 26.0f;
    const float dialog_line_gap = -15.0f * 1.2f * 320.0f / 1080.0f;
    draw_rect(0.0f, 144.55f, 320.0f, 71.11f,
              C2D_Color32(226, 205, 166, 242));
    draw_tex(tex_get("c_dialog_border"), 0.0f, 144.55f, 320.0f, 71.11f);
    text_draw_wrap(font_get("dialog"), visible_text, 8.89f, 159.0f,
                   302.22f, dialog_line_gap, COL_TEXT, 1, dialog_scale);
    if (!next_enabled ||
        visible_chars < campaign_dialog_character_count(line)) return;
    const u32 typing_frames =
        ((u32)campaign_dialog_character_count(line) * 9u + 4u) / 5u;
    const u32 elapsed = campaign_frame() - start_frame;
    const u32 button_elapsed = elapsed > typing_frames
        ? elapsed - typing_frames : 0;
    const float phase = (float)(button_elapsed % 120u) / 120.0f;
    const float bob = 1.78f * fabsf(2.0f * phase - 1.0f);
    draw_tex(tex_get("c_dialog_next"), 287.65f, 187.3f + bob,
             18.49f, 16.21f);
}

static Rect campaign_chester_digit_rect(int digit) {
    const int row = digit / 5;
    const int col = digit % 5;
    return rect_make(20.0f + col * 57.0f, 96.0f + row * 40.0f,
                     50.0f, 32.0f);
}

static Rect campaign_chester_delete_rect(void) {
    return rect_make(23.0f, 180.0f, 112.0f, 36.0f);
}

static Rect campaign_chester_ok_rect(void) {
    return rect_make(180.0f, 180.0f, 116.0f, 36.0f);
}

static Rect campaign_chester_yes_rect(void) {
    return rect_make(27.0f, 166.0f, 124.0f, 38.0f);
}

static Rect campaign_chester_no_rect(void) {
    return rect_make(169.0f, 166.0f, 124.0f, 38.0f);
}

static void campaign_chester_dialog(const char *text,
                                    CampaignChesterState state,
                                    bool no_next) {
    g_campaign_dialog_lines[0] = text ? text : "";
    g_campaign_dialog_count = 1;
    g_campaign_dialog_index = 0;
    g_campaign_dialog_start_frame = campaign_frame();
    g_campaign_dialog_no_next = no_next;
    g_campaign_chester_state = state;
}

static void campaign_chester_dialog_key(const char *key,
                                        CampaignChesterState state,
                                        bool no_next) {
    campaign_chester_dialog(campaign_named_text(key), state, no_next);
}

static void campaign_chester_begin_question(void) {
    char key[32];
    const int question = g_campaign_chester_question >= 1 &&
                         g_campaign_chester_question <= 5
        ? g_campaign_chester_question : 6;
    snprintf(key, sizeof(key), "chester.q%d", question);
    g_campaign_chester_answer[0] = '\0';
    g_campaign_chester_cursor = 0;
    campaign_chester_dialog_key(key, CAMP_CHESTER_QUESTION, false);
}

static void campaign_chester_leave(void) {
    g_campaign_chester_state = CAMP_CHESTER_DEPARTING;
    g_campaign_answered = true;
    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    g_campaign_dialog_no_next = false;
    audio_sfx("sfx_footsteps");
    campaign_actor_begin_motion(CAMP_ACTOR_DEPARTING, 1300.0f, 0.0f);
}

static void campaign_chester_submit(void) {
    static const long answers[6] = { 42, 302400, 536870912, 38, 45360, 358 };
    const int q = g_campaign_chester_question >= 1 &&
                  g_campaign_chester_question <= 5
        ? g_campaign_chester_question - 1 : 5;
    const long answer = strtol(g_campaign_chester_answer, NULL, 10);
    if (answer != answers[q]) {
        audio_sfx("sfx_deny");
        campaign_chester_dialog_key("chester.wrong", CAMP_CHESTER_FEEDBACK,
                                    false);
        return;
    }

    g_campaign_chester_question++;
    audio_sfx("sfx_accept");
    if (g_campaign_chester_question == 7) {
        campaign_chester_dialog_key("chester.win", CAMP_CHESTER_WIN_TEXT,
                                    true);
    } else {
        campaign_chester_dialog_key("chester.correct", CAMP_CHESTER_FEEDBACK,
                                    false);
    }
}

static bool campaign_chester_keypad_append(int digit) {
    size_t length = strlen(g_campaign_chester_answer);
    if (digit < 0 || digit > 9 || length >= 10) return false;
    g_campaign_chester_answer[length] = (char)('0' + digit);
    g_campaign_chester_answer[length + 1] = '\0';
    audio_sfx("sfx_click");
    return true;
}

static bool campaign_chester_update(const Input *in) {
    if (g_campaign_chester_state == CAMP_CHESTER_IDLE) return false;
    if (g_campaign_chester_state == CAMP_CHESTER_DEPARTING) return true;

    if (g_campaign_chester_state == CAMP_CHESTER_UFO_WAIT) {
        if (campaign_frame() - g_campaign_chester_ufo_frame >= 120u) {
            static const char *const lines[6] = {
                "chester.ufo_1", "chester.ufo_2", "chester.ufo_3",
                "chester.ufo_4", "chester.ufo_5", "chester.ufo_6"
            };
            for (int i = 0; i < 6; i++)
                g_campaign_dialog_lines[i] = campaign_named_text(lines[i]);
            g_campaign_dialog_count = 6;
            g_campaign_dialog_index = 0;
            g_campaign_dialog_start_frame = campaign_frame();
            g_campaign_chester_state = CAMP_CHESTER_UFO_DIALOG;
            audio_voice_configure(false, false);
            audio_voice_talk(true);
        }
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_UFO_DIALOG) {
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        if (campaign_dialog_visible_count(line) <
            campaign_dialog_character_count(line)) return true;
        audio_voice_talk(false);
        if (!campaign_dialog_continue_tap(in)) return true;
        audio_sfx("sfx_accept");
        if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
            g_campaign_dialog_index++;
            g_campaign_dialog_start_frame = campaign_frame();
            audio_voice_talk(true);
        } else {
            g_campaign_dialog_count = 0;
            g_campaign_dialog_index = 0;
            g_campaign_chester_state = CAMP_CHESTER_UFO_MOVING;
            g_campaign_chester_ufo_frame = campaign_frame();
            g_campaign_chester_ufo_footsteps = 1;
            audio_sfx("sfx_footsteps");
        }
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_UFO_MOVING) {
        const u32 elapsed = campaign_frame() - g_campaign_chester_ufo_frame;
        static const u32 sound_frames[3] = { 6u, 11u, 14u };
        for (int i = 0; i < 3; i++) {
            if (elapsed >= sound_frames[i] &&
                !(g_campaign_chester_ufo_footsteps & (1u << (i + 1)))) {
                g_campaign_chester_ufo_footsteps |= (u8)(1u << (i + 1));
                audio_sfx("sfx_footsteps");
            }
        }
        if (elapsed >= 194u) {
            g_campaign_chester_state = CAMP_CHESTER_UFO_BLACK;
            g_campaign_chester_ufo_frame = campaign_frame();
            g_campaign_was_killed = true;
            audio_voice_stop();
        }
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_UFO_BLACK) {
        if (campaign_frame() - g_campaign_chester_ufo_frame >= 180u) {
            g_campaign_chester_state = CAMP_CHESTER_IDLE;
            g_campaign_result = 4;
            g_campaign_report_page = -1;
            audio_music("music_end_screen");
            audio_music_pitch(0.5f);
        }
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_QUESTION) {
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        if (campaign_dialog_visible_count(line) >=
            campaign_dialog_character_count(line)) {
            /* chester.gd shows the LineEdit automatically when the no-Next
             * question text finishes; it does not wait for another press. */
            g_campaign_chester_state = CAMP_CHESTER_INPUT;
            g_campaign_dialog_no_next = true;
        }
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_FEEDBACK ||
        g_campaign_chester_state == CAMP_CHESTER_NO_TEXT) {
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        if (campaign_dialog_visible_count(line) <
            campaign_dialog_character_count(line)) return true;
        if (!campaign_dialog_continue_tap(in)) return true;
        audio_sfx("sfx_accept");
        campaign_chester_leave();
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_WIN_TEXT) {
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        if (campaign_dialog_visible_count(line) >=
            campaign_dialog_character_count(line)) {
            /* game_manager.gd unlocks Chester when the final prompt finishes. */
            g_campaign_chester_badge_unlocked = true;
            campaign_chester_achievement_write();
            campaign_achievement_unlock(7);
            g_campaign_chester_state = CAMP_CHESTER_BADGE_ANIMATION;
            g_campaign_chester_badge_frame = campaign_frame();
            audio_sfx("sfx_badge");
            g_campaign_dialog_count = 0;
            g_campaign_dialog_index = 0;
            g_campaign_dialog_no_next = false;
        }
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_BADGE_ANIMATION) {
        if (campaign_frame() - g_campaign_chester_badge_frame >= 176u) {
            audio_sfx("sfx_pickup");
            campaign_chester_dialog_key("chester.badge",
                                        CAMP_CHESTER_BADGE_TEXT, true);
        }
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_BADGE_TEXT) {
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        if (campaign_dialog_visible_count(line) >=
            campaign_dialog_character_count(line)) {
            g_campaign_chester_state = CAMP_CHESTER_CHOICE;
            g_campaign_dialog_count = 0;
            g_campaign_dialog_index = 0;
            g_campaign_dialog_no_next = false;
        }
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_INPUT) {
        bool append = false;
        if (in->kDown & KEY_LEFT) g_campaign_chester_cursor =
            (g_campaign_chester_cursor + 4) % 5 +
            (g_campaign_chester_cursor / 5) * 5;
        if (in->kDown & KEY_RIGHT) g_campaign_chester_cursor =
            (g_campaign_chester_cursor + 1) % 5 +
            (g_campaign_chester_cursor / 5) * 5;
        if ((in->kDown & KEY_UP) && g_campaign_chester_cursor >= 5)
            g_campaign_chester_cursor -= 5;
        if ((in->kDown & KEY_DOWN) && g_campaign_chester_cursor < 5)
            g_campaign_chester_cursor += 5;
        if (in->kDown & KEY_A) append = true;
        if (append)
            campaign_chester_keypad_append(
                g_campaign_chester_cursor == 9 ? 0 :
                g_campaign_chester_cursor + 1);
        if (in->kDown & KEY_B) {
            size_t length = strlen(g_campaign_chester_answer);
            if (length > 0) g_campaign_chester_answer[length - 1] = '\0';
            audio_sfx("sfx_click");
        }
        bool submit = (in->kDown & KEY_R) != 0;
        if (in->touch_up) {
            for (int digit = 0; digit < 10; digit++) {
                if (rect_has(campaign_chester_digit_rect(digit),
                             (float)in->tx, (float)in->ty)) {
                    campaign_chester_keypad_append(digit == 9 ? 0 : digit + 1);
                    g_campaign_chester_cursor = digit;
                    return true;
                }
            }
            if (rect_has(campaign_chester_delete_rect(),
                         (float)in->tx, (float)in->ty)) {
                size_t length = strlen(g_campaign_chester_answer);
                if (length > 0) g_campaign_chester_answer[length - 1] = '\0';
                audio_sfx("sfx_click");
            } else if (rect_has(campaign_chester_ok_rect(),
                                (float)in->tx, (float)in->ty)) {
                submit = true;
            }
        }
        if (submit) campaign_chester_submit();
        return true;
    }

    if (g_campaign_chester_state == CAMP_CHESTER_CHOICE) {
        const bool yes = (in->kDown & (KEY_A | KEY_R)) ||
            (in->touch_up && rect_has(campaign_chester_yes_rect(),
                                      (float)in->tx, (float)in->ty));
        const bool no = (in->kDown & (KEY_B | KEY_L)) ||
            (in->touch_up && rect_has(campaign_chester_no_rect(),
                                      (float)in->tx, (float)in->ty));
        if (yes) {
            /* Endings/UFO/Ufo.tscn waits two seconds before its six lines. */
            g_campaign_chester_state = CAMP_CHESTER_UFO_WAIT;
            g_campaign_chester_ufo_frame = campaign_frame();
            g_campaign_chester_ufo_footsteps = 0;
            g_campaign_dialog_count = 0;
            g_campaign_dialog_index = 0;
            g_campaign_dialog_no_next = false;
            g_campaign_actor_clock_valid = false;
            audio_voice_stop();
            audio_sfx("sfx_accept");
        } else if (no) {
            audio_sfx("sfx_click");
            campaign_chester_dialog(" ... ", CAMP_CHESTER_NO_TEXT, false);
        }
        return true;
    }
    return false;
}

static void campaign_chester_draw_input(void) {
    draw_rect(12.0f, 6.0f, 296.0f, 228.0f, COL_SHADOW);
    draw_tex(tex_get("paper_panel"), 12.0f, 4.0f, 296.0f, 228.0f);
    const char *question = g_campaign_dialog_count > 0
        ? g_campaign_dialog_lines[0] : "";
    text_draw_wrap(font_get("body"), question, 20.0f, 11.0f, 280.0f,
                   1.0f, COL_TEXT, 1, 0.70f);
    draw_tex(tex_get("c_other_text_border"), 30.0f, 37.0f, 260.0f, 58.0f);
    const char *value = g_campaign_chester_answer[0]
        ? g_campaign_chester_answer : campaign_named_text("chester.only_numbers");
    text_draw_center(font_get("body"), value, 160.0f, 57.0f,
                     g_campaign_chester_answer[0] ? COL_TEXT : COL_WALL_D,
                     1.15f);
    for (int digit = 0; digit < 10; digit++) {
        char label[2];
        label[0] = digit == 9 ? '0' : (char)('1' + digit);
        label[1] = '\0';
        const Rect r = campaign_chester_digit_rect(digit);
        draw_button(r, "paper_btn", label, "body", 0.85f, 0.0f,
                    g_campaign_chester_cursor == digit, false);
    }
    draw_button(campaign_chester_delete_rect(), "paper_btn",
                L("Borrar", "Delete"), "small", 0.68f, 0.0f, false, false);
    draw_button(campaign_chester_ok_rect(), "paper_btn", tr("Ok_Button_Text"),
                "body", 0.76f, 0.0f, false, false);
}

static void campaign_chester_draw_choice(void) {
    draw_button(campaign_chester_yes_rect(), "paper_btn",
                tr("Yes_Button_Text"), "body", 0.82f, 0.0f, false, false);
    draw_button(campaign_chester_no_rect(), "paper_btn",
                tr("No_Button_Text"), "body", 0.82f, 0.0f, false, false);
}

static int campaign_alive_count(void) {
    int count = 0;
    for (int i = 0; i < NEIGHBOR_COUNT; i++) count += g_neighbor_alive[i] ? 1 : 0;
    return count;
}

static void campaign_end_screen_open_confirm(CampaignConfirmAction action) {
    g_campaign_confirm_action = action;
    g_campaign_report_scrolling = false;
    audio_sfx("sfx_paper");
}

static int campaign_report_row_count(int page) {
    if (page == 0) return g_campaign_report_allow_count;
    if (page == 1) return g_campaign_report_deny_count;
    if (page == 2) return g_campaign_report_eliminated_count +
                          (g_campaign_report_killed_3312_count ?
                           1 + g_campaign_report_killed_3312_count : 0);
    return 0;
}

static void campaign_draw_achievement_trophy(u32 start_frame) {
    const u32 elapsed = campaign_frame() - start_frame;
    if (elapsed >= 120u) return;

    float scale = elapsed < 30u
        ? 0.3f * (float)elapsed / 30.0f : 0.3f;
    float rotation;
    if (elapsed < 30u) {
        rotation = 0.0f;
    } else if (elapsed < 60u) {
        rotation = -0.34906585f * (float)(elapsed - 30u) / 30.0f;
    } else if (elapsed < 90u) {
        rotation = -0.34906585f + 0.69813170f *
                   (float)(elapsed - 60u) / 30.0f;
    } else {
        rotation = 0.34906585f - 0.69813170f *
                   (float)(elapsed - 90u) / 30.0f;
    }
    float alpha = 1.0f;
    if (elapsed > 98u)
        alpha = clampf(1.0f - (float)(elapsed - 98u) / 20.0f, 0.0f, 1.0f);

    const float w = top_sw(640.0f * scale);
    const float h = top_sh(583.0f * scale);
    const float cx = top_sx(1718.0f);
    const float cy = top_sy(887.5f);
    draw_tex_rot_a(tex_get("c_achievement_trophy"), cx - w * 0.5f,
                   cy - h * 0.5f, w, h, rotation, alpha);

    /* Trophie.tscn's one-shot particle burst: 80 particles, 2 s lifetime at
     * speed_scale 2, with 0.8 explosiveness and the original 0.3-0.5 scale. */
    for (int i = 0; i < 80; i++) {
        const u32 spawn_frame = i < 64 ? 0u : (u32)((i - 64) * 12 / 16);
        const u32 elapsed_frames = elapsed > spawn_frame
            ? elapsed - spawn_frame : 0u;
        if (elapsed < spawn_frame || elapsed_frames >= 60u) continue;

        u32 hash = start_frame ^ ((u32)g_campaign_achievement_trophy_id *
                                  0x9e3779b9u) ^ ((u32)i * 0x85ebca6bu);
        hash ^= hash >> 16;
        hash *= 0x7feb352du;
        hash ^= hash >> 15;
        const float angle_unit = (float)(hash & 0x00ffffffu) / 16777215.0f;
        hash = hash * 1664525u + 1013904223u;
        const float speed_unit = (float)(hash >> 8) / 16777215.0f;
        hash = hash * 1664525u + 1013904223u;
        const float scale_unit = (float)(hash >> 8) / 16777215.0f;
        const float angle = (angle_unit * 2.0f - 1.0f) * 3.14159265359f;
        const float speed = 291.49f + (300.03f - 291.49f) * speed_unit;
        const float particle_scale = 0.3f + 0.2f * scale_unit;
        const float age = (float)elapsed_frames / 30.0f;
        const float scene_x = 1721.0f + cosf(angle) * speed * age;
        const float scene_y = 888.0f + sinf(angle) * speed * age +
                              15.0f * age * age;
        const float life = (float)elapsed_frames / 60.0f;
        const float ramp = life <= 0.49261084f
            ? (life / 0.49261084f) * 0.654902f
            : ((1.0f - life) / (1.0f - 0.49261084f)) * 0.654902f;
        const u8 particle_alpha = (u8)(clampf(ramp, 0.0f, 0.654902f) * 255.0f);
        const float particle_w = top_sw(306.0f * particle_scale);
        const float particle_h = top_sh(288.0f * particle_scale);
        const float particle_x = top_sx(scene_x);
        const float particle_y = top_sy(scene_y);
        draw_tex_tint(tex_get("c_achievement_particles"),
                      particle_x - particle_w * 0.5f,
                      particle_y - particle_h * 0.5f,
                      particle_w, particle_h,
                      C2D_Color32(255, 255, 255, particle_alpha), 1.0f);
    }
}

static bool campaign_end_screen_update(const Input *in) {
    if (g_campaign_report_page >= 0) {
        Rect close = campaign_report_close_rect();
        Rect view = campaign_report_view_rect();
        if (in->touch_down && rect_has(view, (float)in->tx, (float)in->ty)) {
            g_campaign_report_scrolling = true;
            g_campaign_report_last_y = in->ty;
        }
        if (g_campaign_report_scrolling && (in->touch_held || in->touch_up)) {
            const float total = campaign_report_row_count(
                g_campaign_report_page) * (36.2f + 9.4f);
            const float max_scroll = fmaxf(0.0f, total - view.h);
            g_campaign_report_scroll = clampf(g_campaign_report_scroll +
                (float)(g_campaign_report_last_y - in->ty), 0.0f, max_scroll);
            g_campaign_report_last_y = in->ty;
        }
        if (in->touch_up) {
            g_campaign_report_scrolling = false;
            if (rect_has(close, (float)in->tx, (float)in->ty)) {
                g_campaign_report_page = -1;
                g_campaign_report_scroll = 0.0f;
                audio_sfx("sfx_paper");
            }
        }
        if (in->kDown & KEY_B) {
            g_campaign_report_page = -1;
            g_campaign_report_scroll = 0.0f;
            g_campaign_report_scrolling = false;
            audio_sfx("sfx_paper");
        }
        return true;
    }

    if (g_campaign_confirm_action != CAMP_CONFIRM_NONE) {
        const bool yes = ui_tap(in, UI_CAMPAIGN_CONFIRM_YES,
                                campaign_confirm_yes_rect());
        const bool no = ui_tap(in, UI_CAMPAIGN_CONFIRM_NO,
                               campaign_confirm_no_rect());
        if (yes || (in->kDown & KEY_A)) {
            CampaignConfirmAction action = g_campaign_confirm_action;
            g_campaign_confirm_action = CAMP_CONFIRM_NONE;
            audio_sfx("sfx_accept");
            if (action == CAMP_CONFIRM_CONTINUE) {
                g_campaign_day++;
                if (g_campaign_day > 10 || campaign_alive_count() == 0) {
                    campaign_checkpoint_write();
                    campaign_start_normal_ending(g_campaign_day > 10 &&
                        campaign_alive_count() == NEIGHBOR_COUNT);
                } else {
                    campaign_checkpoint_write();
                    audio_music("music_background");
                    campaign_new_day();
                }
            } else if (action == CAMP_CONFIRM_REPEAT) {
                if (campaign_resume_saved()) {
                    audio_music("music_background");
                }
            } else if (action == CAMP_CONFIRM_MENU) {
                g_campaign_day++;
                campaign_checkpoint_write();
                audio_music("music_menu");
                change_screen(SCR_MODES);
            }
        } else if (no || (in->kDown & KEY_B)) {
            CampaignConfirmAction action = g_campaign_confirm_action;
            g_campaign_confirm_action = CAMP_CONFIRM_NONE;
            audio_sfx("sfx_paper");
            if (action == CAMP_CONFIRM_MENU) {
                /* Original No exits without writing the current day. */
                audio_music("music_menu");
                change_screen(SCR_MODES);
            }
        }
        return true;
    }

    if (ui_tap(in, UI_CAMPAIGN_NEWS_PAGE, campaign_news_page_rect()) ||
        (in->kDown & (KEY_L | KEY_R))) {
        g_campaign_news_page ^= 1;
        audio_sfx("sfx_paper");
    } else if (ui_tap(in, UI_CAMPAIGN_REPORT_ALLOW,
               campaign_report_button_rect(0))) {
        g_campaign_report_page = 0;
    } else if (ui_tap(in, UI_CAMPAIGN_REPORT_DENY,
                      campaign_report_button_rect(1))) {
        g_campaign_report_page = 1;
    } else if (ui_tap(in, UI_CAMPAIGN_REPORT_ELIMINATED,
                      campaign_report_button_rect(2))) {
        g_campaign_report_page = 2;
    } else if (g_campaign_result == 2 && !g_campaign_was_killed &&
               ui_tap(in, UI_CAMPAIGN_REPORT_CONTINUE,
                      campaign_report_button_rect(3))) {
        campaign_end_screen_open_confirm(CAMP_CONFIRM_CONTINUE);
    } else if ((g_campaign_result == 2 || g_campaign_result == 4) &&
               ui_tap(in, UI_CAMPAIGN_REPORT_REPEAT,
                      campaign_report_button_rect(4))) {
        campaign_end_screen_open_confirm(CAMP_CONFIRM_REPEAT);
    } else if (ui_tap(in, UI_CAMPAIGN_REPORT_MENU,
                      campaign_report_button_rect(5))) {
        if (g_campaign_was_killed) {
            audio_sfx("sfx_accept");
            audio_music("music_menu");
            change_screen(SCR_MODES);
        } else {
            campaign_end_screen_open_confirm(CAMP_CONFIRM_MENU);
        }
    } else {
        return false;
    }
    if (g_campaign_report_page >= 0) {
        g_campaign_report_scroll = 0.0f;
        audio_sfx("sfx_paper");
    } else if (g_campaign_confirm_action == CAMP_CONFIRM_NONE) {
        audio_sfx("sfx_accept");
    }
    return true;
}

static bool campaign_prompt_yes(const Input *in) {
    Rect yes = rect_make(28.0f, 151.0f, 122.0f, 42.0f);
    return (in->touch_up && rect_has(yes, (float)in->tx, (float)in->ty)) ||
           (in->kDown & KEY_R) || (in->kDown & KEY_A);
}

static bool campaign_prompt_no(const Input *in) {
    Rect no = rect_make(170.0f, 151.0f, 122.0f, 42.0f);
    return (in->touch_up && rect_has(no, (float)in->tx, (float)in->ty)) ||
           (in->kDown & KEY_L) || (in->kDown & KEY_B);
}

static const int g_campaign_phone_dial_centers[9][2] = {
    {1279,354}, {1117,211}, {900,181}, {704,278}, {594,465},
    {613,676}, {752,842}, {961,906}, {1167,846}
};
static const int g_campaign_phone_dial_angles[9] = {
    40, 74, 108, 142, 176, 210, 244, 278, 313
};
static const float g_campaign_phone_release_seconds[9] = {
    0.56f, 0.56f, 0.66f, 0.76f, 0.93f, 0.99f, 1.11f, 1.14f, 1.25f
};

static Rect campaign_phone_hangup_rect(void) {
    /* Ui_Phone/Hang_Up is centered at (960,540), offsets (-148,-107)..(152,-27). */
    return rect_make(126.2f, 96.2f, 66.7f, 17.8f);
}
static Rect campaign_phone_nightmare_yes_rect(void) {
    /* Campaing.tscn Options/Yes: anchor center, offset (-371,-40)..(-71,40).
     * The canvas is adapted from 1920x1080 to the 320x240 touch display. */
    return rect_make(589.0f / 6.0f, 500.0f * (2.0f / 9.0f),
                     300.0f / 6.0f, 80.0f * (2.0f / 9.0f));
}
static Rect campaign_phone_nightmare_no_rect(void) {
    /* Campaing.tscn Options/No: anchor center, offset (85,-40)..(385,40). */
    return rect_make(1045.0f / 6.0f, 500.0f * (2.0f / 9.0f),
                     300.0f / 6.0f, 80.0f * (2.0f / 9.0f));
}
static Rect campaign_phone_apartment_question_rect(void) {
    return rect_make(71.1f, 101.3f, 177.8f, 17.8f);
}
static Rect campaign_phone_no_questions_rect(void) {
    return rect_make(71.1f, 124.7f, 177.8f, 17.8f);
}
static bool campaign_phone_can_hangup(void) {
    return g_campaign_phone_state == CAMP_PHONE_DIAL ||
           (g_campaign_phone_state == CAMP_PHONE_NO_RESPONSE &&
            campaign_frame() >= g_campaign_phone_ready_frame);
}

static void campaign_phone_add_line(const char *text) {
    if (g_campaign_phone_line_count >= 4) return;
    const int line = g_campaign_phone_line_count++;
    snprintf(g_campaign_phone_owned_lines[line],
             sizeof(g_campaign_phone_owned_lines[line]), "%s", text ? text : "");
    g_campaign_phone_lines[line] = g_campaign_phone_owned_lines[line];
}

static void campaign_phone_add_key(const char *key) {
    campaign_phone_add_line(campaign_named_text(key));
}

static void campaign_phone_add_replaced_key(const char *key, char marker,
                                             const char *replacement) {
    if (g_campaign_phone_line_count >= 4) return;
    const char *source = campaign_named_text(key);
    char *out = g_campaign_phone_owned_lines[g_campaign_phone_line_count];
    const size_t out_size = sizeof(g_campaign_phone_owned_lines[0]);
    size_t used = 0;
    if (!replacement) replacement = "";
    for (const char *p = source; *p && used + 1 < out_size; p++) {
        if (*p == marker) {
            size_t n = strlen(replacement);
            if (n > out_size - used - 1) n = out_size - used - 1;
            memcpy(out + used, replacement, n);
            used += n;
        } else {
            out[used++] = *p;
        }
    }
    out[used] = '\0';
    g_campaign_phone_lines[g_campaign_phone_line_count] = out;
    g_campaign_phone_line_count++;
}

/* Sustituye una clave traducida (p. ej. phone.brother_text) por el texto
 * localizado en ES/EN. Los nombres propios siguen yendo por
 * campaign_phone_add_replaced_key() sin traducir. */
static void campaign_phone_add_replaced_named_key(const char *key, char marker,
                                                  const char *replacement_key) {
    const char *replacement = campaign_named_text(replacement_key);
    if (!replacement || !replacement[0])
        replacement = tr(replacement_key);
    campaign_phone_add_replaced_key(key, marker, replacement);
}

static void campaign_phone_dialog_start(bool return_questions) {
    g_campaign_phone_line_index = 0;
    g_campaign_phone_dialog_frame = campaign_frame();
    g_campaign_phone_return_questions = return_questions;
    g_campaign_phone_state = CAMP_PHONE_DIALOG;
    /* Campaing.tscn/TextBox.show_text() emits is_talking una vez por linea;
     * Game_Manager reproduce Voice (SFX_Rough_Voice_03, pitch 2.5). */
    audio_phone_voice_play();
}

static int campaign_phone_visible_chars(const char *text) {
    const u32 elapsed = campaign_frame() - g_campaign_phone_dialog_frame;
    const int visible = (int)((uint64_t)elapsed * 5u / 9u);
    const int total = campaign_dialog_character_count(text);
    return visible < total ? visible : total;
}

static void campaign_phone_add_salutation(int resident) {
    if (resident == 15 || resident == 12) campaign_phone_add_line("Mmmm.");
    campaign_phone_add_replaced_key("phone.name_phone_text", '*',
                                    g_neighbors[resident].name);
    if (resident == 12) campaign_phone_add_key("dlg.whatever_text");
}

static void campaign_phone_add_home_answer(int base, bool lives_alone) {
    static const char *const relationship_keys[12] = {
        "phone.brother_text", "phone.dad_text", "phone.daughter_text",
        "phone.fiancee_text", "phone.fiance_text", "phone.husband_text",
        "phone.mom_text", "phone.sister_text", "phone.son_text",
        "phone.wife_text", "phone.roomate_male_text", "phone.roomate_female_text"
    };
    if (lives_alone) {
        campaign_phone_add_key("phone.home_alone_phone_line_1_text");
        return;
    }
    const int other = base + 1;
    const int resident = g_neighbor_home[base] ? base : other;
    const int partner = resident == base ? other : base;
    const bool is_alone = !g_neighbor_home[partner];
    const bool partner_alive = g_neighbor_alive[partner];
    const bool partner_female = g_neighbors[partner].is_female != 0;
    int relationship = campaign_partner_type(resident);
    if (relationship < 0 || relationship >= 12) relationship = 11;

    if (is_alone) {
        campaign_phone_add_key("phone.home_alone_phone_line_1_text");
        const char *key;
        if (partner_alive)
            key = partner_female ? "phone.home_alone_phone_female_line_2_text"
                                 : "phone.home_alone_phone_male_line_2_text";
        else
            key = partner_female ? "phone.home_alone_phone_line_2_partner_female_dead_text"
                                 : "phone.home_alone_phone_line_2_partner_male_dead_text";
        campaign_phone_add_replaced_named_key(key, '+',
                                              relationship_keys[relationship]);
    } else {
        const char *key = partner_female ? "phone.home_with_partner_female_phone_text"
                                         : "phone.home_with_partner_male_phone_text";
        campaign_phone_add_replaced_named_key(key, '+',
                                              relationship_keys[relationship]);
    }
}

static bool campaign_phone_neighbor_home(int base, bool lives_alone) {
    if (base < 0 || base >= NEIGHBOR_COUNT) return false;
    if (g_neighbor_alive[base] && g_neighbor_home[base]) return true;
    return !lives_alone && base + 1 < NEIGHBOR_COUNT &&
           g_neighbor_alive[base + 1] && g_neighbor_home[base + 1];
}

static void campaign_phone_start_no_response(void) {
    g_campaign_phone_line_count = 0;
    campaign_phone_add_key("phone.no_response");
    g_campaign_phone_state = CAMP_PHONE_NO_RESPONSE;
    audio_sfx("phone_no_response_tone");
    float seconds = audio_sfx_duration("phone_no_response_tone") + 0.5f;
    if (seconds < 0.5f) seconds = 0.5f;
    g_campaign_phone_ready_frame = campaign_frame() + (u32)ceilf(seconds * 60.0f);
}

static int campaign_phone_find_number(int number) {
    for (int i = 0; i < campaign_phone_count(); i++) {
        int candidate = 0;
        if (campaign_phone_get(i, &candidate, NULL, NULL) && candidate == number)
            return i;
    }
    return -1;
}

static void campaign_phone_insert_special(int special_id) {
    if (g_visitor_count >= CAMPAIGN_MAX_VISITORS) return;
    int insert = g_visitor_index;
    if (g_campaign_actor_motion != CAMP_ACTOR_WAITING || g_campaign_answered)
        insert++;
    if (insert < 0) insert = 0;
    if (insert > g_visitor_count) insert = g_visitor_count;
    memmove(&g_visitors[insert + 1], &g_visitors[insert],
            (size_t)(g_visitor_count - insert) * sizeof(g_visitors[0]));
    CampaignVisitor *v = &g_visitors[insert];
    memset(v, 0, sizeof(*v));
    v->neighbor = 0;
    v->issue = CAMP_VALID;
    v->is_special = true;
    v->special_id = special_id;
    v->may_enter = false;
    v->fake_entry_stamp = -1;
    g_visitor_count++;
    if (special_id == 23) g_campaign_3312_stage = 1;
    if (insert == g_visitor_index && g_campaign_result == 1) {
        g_campaign_result = 0;
        g_campaign_answered = false;
        g_campaign_actor_motion = CAMP_ACTOR_WAITING;
    }
}

static void campaign_phone_insert_ddd_agent(void) {
    campaign_phone_insert_special(23);
}

static void campaign_phone_close(void) {
    const bool queue_ddd = g_campaign_phone_queue_ddd;
    const bool queue_spy = g_campaign_phone_queue_spy;
    g_campaign_phone_state = CAMP_PHONE_CLOSED;
    g_campaign_phone_nightmare_call = false;
    g_campaign_phone_digit_count = 0;
    g_campaign_phone_selected_digit = -1;
    g_campaign_phone_line_count = 0;
    g_campaign_phone_queue_ddd = false;
    g_campaign_phone_queue_spy = false;
    audio_sfx("phone_hangup");
    if (queue_spy) campaign_phone_insert_special(22);
    else if (queue_ddd) campaign_phone_insert_ddd_agent();
}

static void campaign_phone_dispatch(void) {
    if (g_tutorial) {
        tutorial_phone_dispatch();
        return;
    }
    if (g_campaign_phone_number == 6666) {
        if (!g_campaign_clown_call_unlocked) {
            campaign_phone_start_no_response();
            return;
        }
        /* game_manager.gd: four original nightmare-phone Text resources. */
        g_campaign_phone_nightmare_call = true;
        g_campaign_phone_line_count = 0;
        campaign_phone_add_key("night.1");
        campaign_phone_add_key("night.2");
        campaign_phone_add_key("night.3");
        campaign_phone_add_key("night.4");
        campaign_phone_dialog_start(false);
        return;
    }
    if (g_campaign_phone_number == 1111) {
        if (!g_campaign_conspiracy_available || g_campaign_spy_call_used_today ||
            !g_neighbor_alive[14] || !g_neighbor_home[14]) {
            campaign_phone_start_no_response();
            return;
        }
        /* Campaign/game_manager.gd erases 1111 for the rest of this day,
         * schedules character 22 at the front, then plays the two phone lines. */
        g_campaign_phone_queue_spy = true;
        g_campaign_spy_call_used_today = true;
        g_campaign_phone_line_count = 0;
        campaign_phone_add_key("spy.1");
        campaign_phone_add_key("spy.2");
        campaign_phone_dialog_start(false);
        return;
    }
    g_campaign_phone_index = campaign_phone_find_number(g_campaign_phone_number);
    if (g_campaign_phone_index < 0) {
        campaign_phone_start_no_response();
        return;
    }
    int number = 0, neighbor = -1;
    bool lives_alone = false;
    campaign_phone_get(g_campaign_phone_index, &number, &neighbor, &lives_alone);
    if (number == 3312 && neighbor < 0) {
        g_campaign_phone_line_count = 0;
        if (g_campaign_3312_in_progress) {
            campaign_phone_add_key("3312.in_progress");
        } else {
            campaign_phone_add_key("3312.call");
            g_campaign_3312_in_progress = true;
            g_campaign_phone_queue_ddd = true;
        }
        campaign_phone_dialog_start(false);
        return;
    }
    if (neighbor < 0 || !campaign_phone_neighbor_home(neighbor, lives_alone)) {
        campaign_phone_start_no_response();
        return;
    }
    const int actual = g_neighbor_alive[neighbor] && g_neighbor_home[neighbor]
        ? neighbor : neighbor + 1;
    g_campaign_phone_line_count = 0;
    campaign_phone_add_salutation(actual);
    campaign_phone_dialog_start(true);
}

static int campaign_phone_dial_number(void) {
    if (g_campaign_phone_digit_count != 4) return -1;
    return g_campaign_phone_digits[0] * 1000 + g_campaign_phone_digits[1] * 100 +
           g_campaign_phone_digits[2] * 10 + g_campaign_phone_digits[3];
}

static void campaign_phone_open(void) {
    if (g_campaign_phone_state != CAMP_PHONE_CLOSED) return;
    g_campaign_phone_state = CAMP_PHONE_DIAL;
    g_campaign_phone_digit_count = 0;
    g_campaign_phone_selected_digit = -1;
    g_campaign_phone_angle = 0;
    g_campaign_phone_queue_ddd = false;
    g_campaign_phone_queue_spy = false;
    g_campaign_phone_nightmare_call = false;
    g_campaign_phone_ready_frame = campaign_frame();
    g_campaign_phone_line_count = 0;
    audio_sfx("phone_pickup");
}

static void campaign_phone_verify(void) {
    g_campaign_phone_number = campaign_phone_dial_number();
    g_campaign_phone_state = CAMP_PHONE_CALLING;
    g_campaign_phone_line_count = 0;
    campaign_phone_add_key("phone.waiting");
    audio_sfx("phone_calling_tone");
    float seconds = audio_sfx_duration("phone_calling_tone");
    if (seconds < 0.1f) seconds = 0.1f;
    g_campaign_phone_ready_frame = campaign_frame() + (u32)ceilf(seconds * 60.0f);
}

static int campaign_phone_apartment_available(int apartment) {
    static const int residents[12] = { 0,2,4,5,7,9,10,11,13,15,16,18 };
    static const bool lives_alone[12] = {
        false,false,true,false,false,true,true,false,false,true,false,false
    };
    if (apartment < 0 || apartment >= 12) return 0;
    if (g_campaign_apartment_infected[apartment]) return 1;
    const int first = residents[apartment];
    if (g_neighbor_alive[first] && g_neighbor_home[first]) return 1;
    if (!lives_alone[apartment] && first + 1 < NEIGHBOR_COUNT &&
        g_neighbor_alive[first + 1] && g_neighbor_home[first + 1]) return 1;
    return 0;
}

static void campaign_3312_protocol_open(void) {
    g_campaign_3312_protocol_open = true;
    memset(g_campaign_3312_apartments, 0, sizeof(g_campaign_3312_apartments));
    for (int i = 0; i < 12; i++)
        g_campaign_3312_apartment_available[i] =
            campaign_phone_apartment_available(i) != 0;
}

static void campaign_3312_clean_selected(void) {
    static const int residents[12] = { 0,2,4,5,7,9,10,11,13,15,16,18 };
    static const bool lives_alone[12] = {
        false,false,true,false,false,true,true,false,false,true,false,false
    };
    for (int i = 0; i < 12; i++) {
        if (!g_campaign_3312_apartments[i]) continue;
        const int first = residents[i];
        const int last = lives_alone[i] ? first : first + 1;
        g_campaign_apartment_infected[i] = false;
        for (int resident = first; resident <= last; resident++) {
            if (g_neighbor_home[resident] && g_neighbor_alive[resident]) {
                g_neighbor_home[resident] = false;
                g_neighbor_alive[resident] = false;
                g_campaign_neighbors_killed++;
                if (g_campaign_report_killed_3312_count < NEIGHBOR_COUNT)
                    g_campaign_report_killed_3312[
                        g_campaign_report_killed_3312_count++] = resident;
            }
        }
    }
    campaign_refresh_infected();
}

static void campaign_phone_update(const Input *in) {
    if (campaign_phone_can_hangup() && ((in->kDown & KEY_B) ||
        (in->touch_up && g_campaign_phone_selected_digit < 0 &&
                                  rect_has(campaign_phone_hangup_rect(),
                                  (float)in->tx, (float)in->ty)))) {
        campaign_phone_close();
        return;
    }

    if (g_campaign_phone_state == CAMP_PHONE_DIAL) {
        if (campaign_frame() >= g_campaign_phone_ready_frame && in->touch_down &&
            g_campaign_phone_digit_count < 4) {
            for (int i = 0; i < 9; i++) {
                const float cx = 160.0f +
                    (g_campaign_phone_dial_centers[i][0] - 960.0f) * (2.0f / 9.0f);
                const float cy = 120.0f +
                    (g_campaign_phone_dial_centers[i][1] - 540.0f) * (2.0f / 9.0f);
                const float dx = (float)in->tx - cx;
                const float dy = (float)in->ty - cy;
                if (dx * dx + dy * dy <= 400.0f) {
                    g_campaign_phone_selected_digit = i + 1;
                    g_campaign_phone_touch_x = in->tx;
                    g_campaign_phone_touch_y = in->ty;
                    g_campaign_phone_angle = 0;
                    char sfx[32];
                    snprintf(sfx, sizeof(sfx), "phone_dial_%d", i + 1);
                    audio_sfx(sfx);
                    break;
                }
            }
        }
        if (g_campaign_phone_selected_digit > 0 &&
            (in->touch_held || in->touch_up)) {
            const float dx = (float)(in->tx - g_campaign_phone_touch_x);
            const float dy = (float)(in->ty - g_campaign_phone_touch_y);
            const int digit = g_campaign_phone_selected_digit;
            const float source_distance = sqrtf(dx * dx + dy * dy) * 4.5f;
            g_campaign_phone_angle = (int)floorf(source_distance + 0.5f);
            if (g_campaign_phone_angle > g_campaign_phone_dial_angles[digit - 1])
                g_campaign_phone_angle = g_campaign_phone_dial_angles[digit - 1];
            if (in->touch_up) {
                const int target = g_campaign_phone_dial_angles[digit - 1];
                const bool accepted = abs(g_campaign_phone_angle - target) <= 3;
                char sfx[32];
                snprintf(sfx, sizeof(sfx), "phone_release_%d", digit);
                audio_sfx(sfx);
                const float seconds = g_campaign_phone_release_seconds[digit - 1];
                g_campaign_phone_ready_frame = campaign_frame() +
                    (u32)ceilf(seconds * 60.0f);
                if (accepted) {
                    g_campaign_phone_digits[g_campaign_phone_digit_count++] = digit;
                    if (g_campaign_phone_digit_count == 4) {
                        g_campaign_phone_state = CAMP_PHONE_VERIFY;
                        g_campaign_phone_ready_frame += 60;
                    }
                }
                g_campaign_phone_selected_digit = -1;
                g_campaign_phone_angle = 0;
            }
        }
    } else if (g_campaign_phone_state == CAMP_PHONE_VERIFY &&
               campaign_frame() >= g_campaign_phone_ready_frame) {
        campaign_phone_verify();
    } else if (g_campaign_phone_state == CAMP_PHONE_CALLING &&
               campaign_frame() >= g_campaign_phone_ready_frame) {
        campaign_phone_dispatch();
    } else if (g_campaign_phone_state == CAMP_PHONE_DIALOG) {
        const char *line = g_campaign_phone_line_index < g_campaign_phone_line_count
            ? g_campaign_phone_lines[g_campaign_phone_line_index] : "";
        if (campaign_phone_visible_chars(line) >= campaign_dialog_character_count(line) &&
            campaign_dialog_continue_tap(in)) {
            if (g_campaign_phone_line_index + 1 < g_campaign_phone_line_count) {
                g_campaign_phone_line_index++;
                g_campaign_phone_dialog_frame = campaign_frame();
                audio_phone_voice_play();
            } else if (g_campaign_phone_return_questions) {
                g_campaign_phone_state = CAMP_PHONE_QUESTIONS;
            } else if (g_campaign_phone_nightmare_call) {
                g_campaign_phone_state = CAMP_PHONE_NIGHTMARE_CHOICE;
            } else if (g_tutorial) {
                /* 3312 en el tutorial: despues del aviso nadie responde. */
                campaign_phone_start_no_response();
            } else {
                campaign_phone_close();
            }
        }
    } else if (g_campaign_phone_state == CAMP_PHONE_QUESTIONS) {
        if ((in->touch_up && rect_has(campaign_phone_apartment_question_rect(),
                                     (float)in->tx, (float)in->ty)) ||
            (in->kDown & KEY_A)) {
            if (g_tutorial) {
                tutorial_phone_answer();
                return;
            }
            int neighbor = -1;
            bool lives_alone = false;
            campaign_phone_get(g_campaign_phone_index, NULL, &neighbor, &lives_alone);
            g_campaign_phone_line_count = 0;
            campaign_phone_add_home_answer(neighbor, lives_alone);
            campaign_phone_dialog_start(true);
        } else if ((in->touch_up && rect_has(campaign_phone_no_questions_rect(),
                                            (float)in->tx, (float)in->ty)) ||
                   (in->kDown & KEY_L)) {
            if (g_tutorial) tutorial_phone_finished();
            else campaign_phone_close();
        }
    } else if (g_campaign_phone_state == CAMP_PHONE_NIGHTMARE_CHOICE) {
        if (in->touch_up && rect_has(campaign_phone_nightmare_yes_rect(),
                                     (float)in->tx, (float)in->ty)) {
            /* The original opens Nightmare_Campaing.tscn here. That mode is
             * not ported yet: say it is coming and keep the campaign going. */
            g_campaign_phone_state = CAMP_PHONE_CLOSED;
            g_campaign_phone_nightmare_call = false;
            g_campaign_phone_line_count = 0;
            audio_phone_voice_stop();
            app.popup = POP_NIGHTMARE_CALL;
        } else if (in->touch_up &&
                   rect_has(campaign_phone_nightmare_no_rect(),
                            (float)in->tx, (float)in->ty)) {
            /* game_manager.gd:_on_no_pressed() calls no_answer_phone(). */
            g_campaign_phone_nightmare_call = false;
            campaign_phone_start_no_response();
        }
    }
}

static void campaign_3312_begin_dialog(const char *key, int stage) {
    g_campaign_dialog_lines[0] = campaign_named_text(key);
    g_campaign_dialog_count = 1;
    g_campaign_dialog_index = 0;
    g_campaign_dialog_start_frame = campaign_frame();
    g_campaign_3312_dialog_active = true;
    g_campaign_3312_stage = stage;
}

static Rect campaign_3312_apartment_rect(int apartment) {
    const int column = apartment / 4;
    const int row = apartment % 4;
    return rect_make(63.1f + 66.4f * column,
                     76.2f + 20.0f * row, 61.3f, 16.4f);
}

static Rect campaign_3312_confirm_rect(void) {
    return rect_make(87.1f, 167.6f, 66.7f, 17.8f);
}

static Rect campaign_3312_cancel_rect(void) {
    return rect_make(167.3f, 167.6f, 66.7f, 17.8f);
}

static void campaign_3312_protocol_update(const Input *in) {
    if (!in->touch_up) return;
    for (int i = 0; i < 12; i++) {
        if (g_campaign_3312_apartment_available[i] &&
            rect_has(campaign_3312_apartment_rect(i),
                     (float)in->tx, (float)in->ty)) {
            g_campaign_3312_apartments[i] = !g_campaign_3312_apartments[i];
            audio_sfx("sfx_click");
            return;
        }
    }
    if (rect_has(campaign_3312_cancel_rect(), (float)in->tx, (float)in->ty)) {
        g_campaign_3312_protocol_open = false;
        g_campaign_3312_in_progress = false;
        campaign_3312_begin_dialog("3312.got_it", 4);
        audio_sfx("sfx_click");
        return;
    }
    if (rect_has(campaign_3312_confirm_rect(), (float)in->tx, (float)in->ty)) {
        bool any = false;
        for (int i = 0; i < 12; i++) any |= g_campaign_3312_apartments[i];
        if (!any) return;
        campaign_3312_clean_selected();
        g_campaign_3312_protocol_open = false;
        campaign_3312_begin_dialog("3312.cleaning", 5);
        audio_sfx("sfx_select");
    }
}

static void campaign_3312_dialog_update(const Input *in) {
    if (!g_campaign_3312_dialog_active) return;
    const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
    if (campaign_dialog_visible_count(line) < campaign_dialog_character_count(line) ||
        !campaign_dialog_continue_tap(in)) return;
    g_campaign_3312_dialog_active = false;
    if (g_campaign_3312_stage == 2) {
        campaign_3312_protocol_open();
        g_campaign_3312_stage = 3;
    } else if (g_campaign_3312_stage == 4) {
        g_campaign_3312_stage = 8;
        campaign_actor_begin_motion(CAMP_ACTOR_DEPARTING, 1300.0f, 0.0f);
    } else if (g_campaign_3312_stage == 5) {
        g_campaign_3312_stage = 6;
        g_campaign_3312_timer_frame = campaign_frame() + 5u * 60u;
        g_campaign_3312_active = true;
        g_campaign_alarm_start_frame = campaign_frame();
        campaign_shield_move(CAMPAIGN_SHIELD_CLOSE_Y);
        audio_siren_start();
    } else if (g_campaign_3312_stage == 7) {
        g_campaign_3312_stage = 8;
        campaign_actor_begin_motion(CAMP_ACTOR_DEPARTING, 1300.0f, 0.0f);
    }
}

static void campaign_3312_update(const Input *in) {
    if (g_campaign_3312_protocol_open) {
        campaign_3312_protocol_update(in);
        return;
    }
    if (g_campaign_3312_dialog_active) {
        campaign_3312_dialog_update(in);
        return;
    }
    if (g_campaign_emergency_agent_delay) {
        if (campaign_frame() >= g_campaign_emergency_agent_frame) {
            g_campaign_emergency_agent_delay = false;
            campaign_3312_begin_dialog("3312.done", 7);
        }
        return;
    }
    if (g_campaign_3312_stage == 6 && campaign_frame() >= g_campaign_3312_timer_frame) {
        if (g_campaign_emergency_pending) {
            audio_siren_stop();
            if (g_campaign_emergency_via_office)
                campaign_emergency_reset_controls();
            campaign_shield_move(CAMPAIGN_SHIELD_OPEN_Y);
            g_campaign_emergency_pending = false;
            g_campaign_3312_active = false;
            g_campaign_3312_in_progress = false;
            audio_voice_stop();

            CampaignVisitor *visitor = &g_visitors[g_visitor_index];
            if (visitor->is_special && visitor->special_id == 22) {
                /* Afton route: the original emergency timeout cancels the
                 * concealed call and sends the D.D.D. agent instead. */
                g_campaign_conspiracy_available = false;
            } else if (visitor->is_doppel) {
                g_campaign_doppels_captured++;
                g_campaign_record_doppels_captured++;
                campaign_profile_write();
                if (g_campaign_record_doppels_captured > 99)
                    campaign_achievement_unlock(4);
                campaign_report_add(g_campaign_report_eliminated,
                    &g_campaign_report_eliminated_count, visitor);
            } else if (visitor->neighbor >= 0 &&
                       visitor->neighbor < NEIGHBOR_COUNT) {
                /* The original emergency removes this resident alone. */
                g_neighbor_alive[visitor->neighbor] = false;
                g_neighbor_home[visitor->neighbor] = false;
                g_campaign_neighbors_killed++;
                g_campaign_record_neighbors_killed++;
                campaign_profile_write();
                campaign_achievement_unlock(1);
                campaign_report_add(g_campaign_report_eliminated,
                    &g_campaign_report_eliminated_count, visitor);
            }

            memset(visitor, 0, sizeof(*visitor));
            visitor->neighbor = 0;
            visitor->issue = CAMP_VALID;
            visitor->is_special = true;
            visitor->special_id = 23;
            visitor->may_enter = false;
            visitor->fake_entry_stamp = -1;
            g_campaign_answered = false;
            g_campaign_greeting_active = false;
            g_campaign_response_active = false;
            g_campaign_question = -1;
            g_campaign_actor_motion = CAMP_ACTOR_PRESENT;
            g_campaign_emergency_agent_delay = true;
            g_campaign_emergency_agent_frame = campaign_frame() + 60u;
            return;
        }
        audio_siren_stop();
        campaign_shield_move(CAMPAIGN_SHIELD_OPEN_Y);
        g_campaign_3312_active = false;
        campaign_3312_begin_dialog("3312.done", 7);
    }
}

static void campaign_conspiracy_begin(void) {
    g_campaign_result = 7;
    g_campaign_conspiracy_phase = 0;
    g_campaign_conspiracy_phase_frame = campaign_frame();
    g_campaign_conspiracy_start_frame = campaign_frame();
    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    g_campaign_dialog_start_frame = campaign_frame();
    audio_voice_stop();
}

/* Conspiracy_Ending.tscn timing and Text_Box.gd READ_RATE / button flow. */
static void campaign_conspiracy_update(const Input *in) {
    const u32 elapsed = campaign_frame() - g_campaign_conspiracy_phase_frame;
    if (g_campaign_conspiracy_phase == 0 && elapsed >= 120u) {
        g_campaign_conspiracy_phase = 1;
        g_campaign_conspiracy_phase_frame = campaign_frame();
        audio_sfx("sfx_light_switch");
    } else if (g_campaign_conspiracy_phase == 1 && elapsed >= 60u) {
        static const char *const lines[] = {
            "conspiracy.1", "conspiracy.2", "conspiracy.3",
            "conspiracy.4", "conspiracy.5", "conspiracy.6"
        };
        g_campaign_dialog_count = 6;
        g_campaign_dialog_index = 0;
        for (int i = 0; i < 6; i++)
            g_campaign_dialog_lines[i] = campaign_named_text(lines[i]);
        g_campaign_dialog_start_frame = campaign_frame();
        g_campaign_conspiracy_phase = 2;
        audio_voice_configure(g_neighbors[14].is_female != 0, false);
        audio_voice_talk(true);
    } else if (g_campaign_conspiracy_phase == 2 &&
               g_campaign_dialog_index < g_campaign_dialog_count) {
        const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
        const bool line_finished = campaign_dialog_visible_count(line) >=
                                   campaign_dialog_character_count(line);
        if (line_finished) audio_voice_talk(false);
        if (line_finished && campaign_dialog_continue_tap(in)) {
            audio_sfx("sfx_accept");
            audio_voice_talk(false);
            if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
                g_campaign_dialog_index++;
                g_campaign_dialog_start_frame = campaign_frame();
                audio_voice_configure(g_neighbors[14].is_female != 0, false);
                audio_voice_talk(true);
            } else {
                g_campaign_dialog_count = 0;
                g_campaign_conspiracy_phase = 3;
                g_campaign_conspiracy_phase_frame = campaign_frame();
                audio_sfx("sfx_footsteps");
                audio_sfx("sfx_footsteps");
            }
        }
    } else if (g_campaign_conspiracy_phase == 3 && elapsed >= 120u) {
        /* Agent 1 emits window_position_reached after its 2 s Tween. */
        g_campaign_conspiracy_phase = 4;
        g_campaign_conspiracy_phase_frame = campaign_frame();
    } else if (g_campaign_conspiracy_phase == 4 && elapsed >= 60u) {
        g_campaign_conspiracy_phase = 5;
        g_campaign_conspiracy_phase_frame = campaign_frame();
        g_campaign_was_killed = true;
        audio_voice_stop();
        audio_sfx("sfx_zipper");
    } else if (g_campaign_conspiracy_phase == 5 && elapsed >= 180u) {
        g_campaign_conspiracy_phase = 6;
        g_campaign_result = 2; /* End_Screen.tscn follows the cutscene. */
        g_campaign_report_page = -1;
        audio_music("music_end_screen");
        audio_music_pitch(0.5f);
    }
}

/* End_Screen.gd: the jail ending is checked after infection and before
 * ordinary/Afton results. Its D.D.D. agent, dialogue and DoppelHands timers
 * come from game_manager.gd and Doppel_Hands/doppel_hands.gd. */
static void campaign_jail_begin(void) {
    g_campaign_result = 8;
    g_campaign_was_killed = true;
    g_campaign_jail_phase = 0;
    g_campaign_jail_phase_frame = campaign_frame();
    g_paper_zoom = -1;
    g_paper_drag = -1;
    g_paper_scroll_y = 0.0f;
    g_paper_scroll_active = false;
    g_campaign_greeting_active = false;
    g_campaign_response_active = false;
    g_campaign_question = -1;
    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    g_campaign_actor_clock_valid = false;
    audio_voice_stop();
    const int agent_index = g_visitor_count;
    campaign_add_special(23, false, false);
    g_visitor_index = agent_index;
    campaign_actor_begin_motion(CAMP_ACTOR_ARRIVING, 0.0f, 1300.0f);
}

static void campaign_jail_show_dialog(void) {
    g_campaign_dialog_lines[0] = campaign_named_text("agent.jail_1");
    g_campaign_dialog_lines[1] = campaign_named_text("agent.jail_2");
    g_campaign_dialog_count = 2;
    g_campaign_dialog_index = 0;
    g_campaign_dialog_start_frame = campaign_frame();
    g_campaign_jail_phase = 1;
    g_campaign_jail_phase_frame = campaign_frame();
}

static void campaign_jail_update(const Input *in) {
    const u32 elapsed = campaign_frame() - g_campaign_jail_phase_frame;
    if (g_campaign_jail_phase == 0 && elapsed >= 120u) {
        g_campaign_actor_motion = CAMP_ACTOR_PRESENT;
        g_campaign_actor_clock_valid = false;
        campaign_jail_show_dialog();
    } else if (g_campaign_jail_phase == 1 &&
               g_campaign_dialog_index < g_campaign_dialog_count) {
        const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
        const bool line_finished = campaign_dialog_visible_count(line) >=
                                   campaign_dialog_character_count(line);
        if (line_finished) audio_voice_talk(false);
        if (line_finished && campaign_dialog_continue_tap(in)) {
            audio_sfx("sfx_accept");
            audio_voice_talk(false);
            if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
                g_campaign_dialog_index++;
                g_campaign_dialog_start_frame = campaign_frame();
            } else {
                g_campaign_dialog_count = 0;
                audio_voice_stop();
                g_campaign_jail_phase = 2;
                g_campaign_jail_phase_frame = campaign_frame();
                audio_sfx("sfx_chains");
            }
        }
    } else if (g_campaign_jail_phase == 2 && elapsed >= 54u) {
        /* Doppel_Hands.gd: hands tween TWEEN_TIME = 0.9 seconds. */
        g_campaign_jail_phase = 3;
        g_campaign_jail_phase_frame = campaign_frame();
    } else if (g_campaign_jail_phase == 3 && elapsed >= 150u) {
        /* Doppel_Hands.tscn: Jail_Time.wait_time = 2.5 seconds. */
        g_campaign_jail_phase = 4;
        g_campaign_jail_phase_frame = campaign_frame();
        audio_sfx("sfx_jail");
    } else if (g_campaign_jail_phase == 4 && elapsed >= 270u) {
        /* Black screen 1.5 seconds, then game_manager waits another 3 s. */
        g_campaign_jail_phase = 5;
        g_campaign_result = 2;
        g_campaign_report_page = -1;
        campaign_achievement_unlock(15);
        audio_music("music_end_screen");
        audio_music_pitch(0.5f);
    }
}

/* game_manager.gd:end_day() and Doppel_Hands.gd:play_dead_animation(). */
static void campaign_death_begin(void) {
    g_campaign_result = 9;
    g_campaign_was_killed = false;
    g_campaign_death_phase = 0;
    g_campaign_death_phase_frame = campaign_frame();
    g_paper_zoom = -1;
    g_paper_drag = -1;
    g_paper_scroll_y = 0.0f;
    g_paper_scroll_active = false;
    g_campaign_greeting_active = false;
    g_campaign_response_active = false;
    g_campaign_question = -1;
    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    g_campaign_actor_clock_valid = false;
    audio_voice_stop();
    const int doppel_index = g_visitor_count;
    campaign_add_special(24, false, false);
    g_visitor_index = doppel_index;
    campaign_actor_begin_motion(CAMP_ACTOR_ARRIVING, 0.0f, 1300.0f);
}

static void campaign_death_show_dialog(void) {
    static const char *const keys[] = {
        "doppel.end_1", "doppel.end_2", "doppel.end_3", "doppel.end_4"
    };
    g_campaign_dialog_count = 4;
    g_campaign_dialog_index = 0;
    for (int i = 0; i < 4; i++)
        g_campaign_dialog_lines[i] = campaign_named_text(keys[i]);
    g_campaign_dialog_start_frame = campaign_frame();
    g_campaign_death_phase = 1;
    g_campaign_death_phase_frame = campaign_frame();
    audio_voice_configure_doppelganger();
    audio_voice_talk(true);
}

static void campaign_death_update(const Input *in) {
    const u32 elapsed = campaign_frame() - g_campaign_death_phase_frame;
    if (g_campaign_death_phase == 0 && elapsed >= 120u) {
        g_campaign_actor_motion = CAMP_ACTOR_PRESENT;
        g_campaign_actor_clock_valid = false;
        campaign_death_show_dialog();
    } else if (g_campaign_death_phase == 1 &&
               g_campaign_dialog_index < g_campaign_dialog_count) {
        const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
        const bool line_finished = campaign_dialog_visible_count(line) >=
                                   campaign_dialog_character_count(line);
        if (line_finished) audio_voice_talk(false);
        if (line_finished && campaign_dialog_continue_tap(in)) {
            audio_sfx("sfx_accept");
            audio_voice_talk(false);
            if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
                g_campaign_dialog_index++;
                g_campaign_dialog_start_frame = campaign_frame();
                audio_voice_talk(true);
            } else {
                g_campaign_dialog_count = 0;
                audio_voice_stop();
                g_campaign_death_phase = 2;
                g_campaign_death_phase_frame = campaign_frame();
                audio_sfx("sfx_evil_voice_01");
            }
        }
    } else if (g_campaign_death_phase == 2 && elapsed >= 54u) {
        /* Doppel_Hands.gd: both closing hand tweens run in parallel for 0.9 s. */
        g_campaign_death_phase = 3;
        g_campaign_death_phase_frame = campaign_frame();
    } else if (g_campaign_death_phase == 3 && elapsed >= 30u) {
        /* Kill_time.wait_time = 0.5 s, then Bite and the 0.1 s scale tween. */
        g_campaign_death_phase = 4;
        g_campaign_death_phase_frame = campaign_frame();
        audio_sfx("sfx_bite");
    } else if (g_campaign_death_phase == 4 && elapsed >= 6u) {
        g_campaign_death_phase = 5;
        g_campaign_death_phase_frame = campaign_frame();
    } else if (g_campaign_death_phase == 5 && elapsed >= 90u) {
        /* _show_black() waits 1.5 s before emitting died; manager then waits 3 s. */
        g_campaign_was_killed = true;
        g_campaign_death_phase = 6;
        g_campaign_death_phase_frame = campaign_frame();
        campaign_achievement_unlock(14);
    } else if (g_campaign_death_phase == 6 && elapsed >= 180u) {
        g_campaign_result = 4;
        g_campaign_report_page = -1;
        audio_music("music_end_screen");
        audio_music_pitch(0.5f);
    }
}

static const int campaign_henry_neighbor[5] = { 6, 13, 0, 15, 2 };
static const int campaign_henry_wanted[5] = { 7, 14, 1, 16, 3 };
static const float campaign_henry_targets[5] = {
    1550.0f, 1050.0f, 1300.0f, 800.0f, 1800.0f
};

/* Nombre para el certificado. El original lo pide en el editor de personajes,
 * que aún no está portado: aquí se pide con el teclado de la consola justo antes
 * de entregar el premio y se recuerda en la SD. */
#define PLAYER_NAME_FILE SAVE_DIR "/player.cfg"
#define CERTIFICATE_FILE SAVE_DIR "/certificado.bmp"
static int g_campaign_certificate_saved = 0;   /* 0 no, 1 guardado, -1 error */

static void player_name_ask(void) {
    FILE *fp = fopen(PLAYER_NAME_FILE, "r");
    if (fp) {
        if (fgets(g_player_name, sizeof(g_player_name), fp))
            g_player_name[strcspn(g_player_name, "\r\n")] = '\0';
        fclose(fp);
    }
    SwkbdState kb;
    char name[sizeof(g_player_name)] = "";
    swkbdInit(&kb, SWKBD_TYPE_WESTERN, 2, 16);
    swkbdSetHintText(&kb, L("Tu nombre para el certificado",
                            "Your name for the certificate"));
    swkbdSetInitialText(&kb, g_player_name);
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    if (swkbdInputText(&kb, name, sizeof(name)) != SWKBD_BUTTON_CONFIRM) return;
    snprintf(g_player_name, sizeof(g_player_name), "%s", name);
    fp = fopen(PLAYER_NAME_FILE, "w");
    if (fp) {
        fprintf(fp, "%s\n", g_player_name);
        fclose(fp);
    }
}

/* Guarda la pantalla superior como BMP de 24 bits. El framebuffer de la 3DS
 * está girado (columnas de abajo arriba) y ya usa el orden BGR del BMP. */
static bool certificate_save(void) {
    const u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
    FILE *fp = fopen(CERTIFICATE_FILE, "wb");
    if (!fb || !fp) {
        if (fp) fclose(fp);
        return false;
    }
    const u32 data = TOP_W * TOP_H * 3;
    u8 header[54] = { 'B', 'M' };
    const u32 fields[][2] = { {2, 54 + data}, {10, 54}, {14, 40},
                              {18, TOP_W}, {22, TOP_H}, {34, data} };
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
        memcpy(header + fields[i][0], &fields[i][1], 4);
    header[26] = 1;
    header[28] = 24;
    bool ok = fwrite(header, 1, sizeof(header), fp) == sizeof(header);
    u8 row[TOP_W * 3];
    for (int j = 0; ok && j < TOP_H; j++) {
        for (int x = 0; x < TOP_W; x++)
            memcpy(row + x * 3, fb + (x * TOP_H + j) * 3, 3);
        ok = fwrite(row, 1, sizeof(row), fp) == sizeof(row);
    }
    fclose(fp);
    return ok;
}

static Rect campaign_certificate_save_rect(void) {
    const Rect r = campaign_award_continue_rect();
    return rect_make(r.x, r.y - r.h - 16.0f, r.w, r.h);
}

static void campaign_ending_update(const Input *in) {
    const u32 elapsed = campaign_frame() - g_campaign_ending_phase_frame;
    if (g_campaign_result == CAMP_END_EMPLOYEE) {
        if (g_campaign_ending_phase == 0 && elapsed >= 120u) {
            static const char *const lines[] = {
                "employee.1", "employee.2", "employee.3", "employee.4",
                "employee.5", "employee.6", "employee.7"
            };
            campaign_ending_set_dialog(lines, 7);
            g_campaign_ending_phase = 1;
            g_campaign_ending_phase_frame = campaign_frame();
        } else if (g_campaign_ending_phase == 1 &&
                   g_campaign_dialog_index < g_campaign_dialog_count) {
            const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
            const bool finished = campaign_dialog_visible_count(line) >=
                                  campaign_dialog_character_count(line);
            if (finished && campaign_dialog_continue_tap(in)) {
                audio_sfx("sfx_accept");
                if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
                    g_campaign_dialog_index++;
                    g_campaign_dialog_start_frame = campaign_frame();
                } else {
                    g_campaign_dialog_count = 0;
                    audio_voice_talk(false);
                    audio_voice_stop();
                    player_name_ask();
                    g_campaign_certificate_saved = 0;
                    g_campaign_ending_phase = 2;
                    g_campaign_ending_phase_frame = campaign_frame();
                    audio_sfx("sfx_magic_dust");
                }
            }
        } else if (g_campaign_ending_phase == 2 && elapsed >= 12u) {
            /* Award.gd: show_animation() reaches _show_buttons after 0.2 s. */
            campaign_achievement_unlock(17);
            g_campaign_ending_phase = 3;
            g_campaign_ending_phase_frame = campaign_frame();
        } else if (g_campaign_ending_phase == 3 &&
                   ((in->kDown & KEY_Y) ||
                    (in->touch_up && rect_has(campaign_certificate_save_rect(),
                        (float)in->tx, (float)in->ty)))) {
            g_campaign_certificate_saved = certificate_save() ? 1 : -1;
            audio_sfx("sfx_paper");
        } else if (g_campaign_ending_phase == 3 &&
                   ((in->kDown & KEY_A) ||
                    (in->touch_up && rect_has(campaign_award_continue_rect(),
                        (float)in->tx, (float)in->ty)))) {
            audio_sfx("sfx_accept");
            audio_music("music_menu");
            audio_music_pitch(1.0f);
            change_screen(SCR_MODES);
        }
        return;
    }

    if (g_campaign_ending_phase == 0 &&
        g_campaign_dialog_index < g_campaign_dialog_count) {
        const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
        const bool finished = campaign_dialog_visible_count(line) >=
                              campaign_dialog_character_count(line);
        if (finished && campaign_dialog_continue_tap(in)) {
            audio_sfx("sfx_accept");
            if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
                g_campaign_dialog_index++;
                g_campaign_dialog_start_frame = campaign_frame();
            } else {
                g_campaign_dialog_count = 0;
                g_campaign_ending_phase = 1;
                g_campaign_ending_phase_frame = campaign_frame();
            }
        }
    } else if (g_campaign_ending_phase == 1 && elapsed >= 30u) {
        /* Henry.gd opens the office 0.5 s after the text box disappears. */
        g_campaign_ending_phase = 2;
        g_campaign_ending_phase_frame = campaign_frame();
        audio_sfx("sfx_window");
    } else if (g_campaign_ending_phase == 2 && campaign_next_tap(in)) {
        g_campaign_ending_phase = 3;
        g_campaign_ending_phase_frame = campaign_frame();
        g_campaign_henry_parade_frame = campaign_frame();
        g_campaign_ending_chatter_actor = -1;
        g_campaign_ending_chatter_start = 0;
        g_campaign_ending_chatter_stop = 0;
        g_campaign_ending_next_chatter = campaign_frame() + 186u;
        for (int i = 0; i < 5; i++) {
            const int neighbor = campaign_henry_neighbor[i];
            audio_henry_voice_configure(i,
                g_neighbors[neighbor].is_female != 0);
        }
        audio_sfx("sfx_accept");
    } else if (g_campaign_ending_phase == 3 && elapsed >= 180u) {
        /* Five Neighbor.tscn instances are spawned 0.5 s apart; their
         * source movement tween is 2 s and the chatter starts 1 s later. */
        g_campaign_ending_phase = 4;
        g_campaign_ending_phase_frame = campaign_frame();
        g_campaign_ending_next_chatter = campaign_frame() + 6u;
    } else if (g_campaign_ending_phase == 4) {
        if (g_campaign_ending_chatter_actor >= 0 &&
            campaign_frame() >= g_campaign_ending_chatter_stop) {
            audio_henry_voice_talk(g_campaign_ending_chatter_actor, false);
            g_campaign_ending_chatter_actor = -1;
        }
        if (campaign_frame() >= g_campaign_ending_next_chatter && elapsed < 360u) {
            const int actor = (int)campaign_rand_below(5);
            /* Each source Neighbor owns an AudioStreamPlayer. Its instance
             * keeps its current voice while the other four can overlap. */
            audio_henry_voice_talk(actor, true);
            g_campaign_ending_chatter_actor = actor;
            g_campaign_ending_chatter_start = campaign_frame();
            g_campaign_ending_chatter_stop = campaign_frame() + 15u;
            /* henry.gd waits 0.25 s for talk(false), then restarts its
             * one-shot 0.1 s timer: starts are 0.35 s apart. */
            g_campaign_ending_next_chatter = campaign_frame() + 21u;
        }
        if (elapsed >= 360u) {
            /* The original blackout stops new talk triggers but lets already
             * playing samples finish before the scene changes. */
            for (int i = 0; i < 5; i++)
                audio_henry_voice_talk(i, false);
            g_campaign_ending_chatter_actor = -1;
            g_campaign_ending_phase = 5;
            g_campaign_ending_phase_frame = campaign_frame();
            campaign_achievement_unlock(16);
        }
    } else if (g_campaign_ending_phase == 5 && elapsed >= 210u) {
        audio_henry_voice_stop_all();
        audio_music("music_menu");
        audio_music_pitch(1.0f);
        change_screen(SCR_MODES);
    }
}

/* Pausa de campana (Pause.tscn). Abrir la pausa congela el reloj de campana
 * y detiene la voz; Ajustes se abre encima manteniendo la campana pausada. */
static void campaign_pause_open_menu(void) {
    g_campaign_pause_confirm = false;
    if (g_campaign_pause_open) return;
    g_campaign_pause_effective_frame = app.frame - g_campaign_clock_offset;
    g_campaign_pause_open = true;
    audio_voice_talk(false);
    audio_voice_stop();
    audio_phone_voice_pause(true);
    g_campaign_voice_configured = false;
    g_campaign_voice_talking = false;
    g_campaign_voice_doppel = false;
    g_campaign_voice_day = -1;
    g_campaign_voice_visitor = -1;
    g_campaign_voice_line = -1;
    audio_sfx("sfx_select");
}

static void campaign_pause_resume(void) {
    if (!g_campaign_pause_open) return;
    g_campaign_pause_confirm = false;
    g_campaign_clock_offset = app.frame - g_campaign_pause_effective_frame;
    g_campaign_pause_open = false;
    audio_phone_voice_pause(false);
}

static void campaign_pause_update(const Input *in) {
    if (g_campaign_pause_confirm) {
        if (ui_tap(in, UI_CAMPAIGN_PAUSE_CONFIRM_CANCEL,
                   campaign_pause_confirm_cancel_rect()) ||
            (in->kDown & KEY_B)) {
            audio_sfx("sfx_click");
            g_campaign_pause_confirm = false;
            return;
        }
        if (ui_tap(in, UI_CAMPAIGN_PAUSE_CONFIRM_MENU,
                   campaign_pause_confirm_menu_rect())) {
            g_campaign_pause_confirm = false;
            g_campaign_pause_open = false;
            audio_sfx("sfx_accept");
            audio_voice_stop();
            audio_phone_voice_stop();
            audio_siren_stop();
            audio_music("music_menu");
            audio_music_pitch(1.0f);
            g_settings_return = SCR_MENU;
            change_screen(SCR_MODES);
            return;
        }
        return;
    }
    if (ui_tap(in, UI_CAMPAIGN_PAUSE_CONTINUE,
               campaign_pause_button_rect(0))) {
        /* Text_Button.gd:_on_pressed() reproduce Accept. */
        audio_sfx("sfx_accept");
        campaign_pause_resume();
        return;
    }
    if (ui_tap(in, UI_CAMPAIGN_PAUSE_SETTINGS,
               campaign_pause_button_rect(1))) {
        /* Text_Button.gd reproduce Accept y pause_menu.gd Paper. */
        audio_sfx("sfx_accept");
        audio_sfx("sfx_paper");
        audio_voice_stop();
        g_campaign_voice_talking = false;
        g_settings_return = SCR_CAMPAIGN;
        change_screen(SCR_SETTINGS);
        return;
    }
    if (ui_tap(in, UI_CAMPAIGN_PAUSE_MENU,
               campaign_pause_button_rect(2))) {
        audio_sfx("sfx_accept");
        g_campaign_pause_confirm = true;
        return;
    }
}

/* Documentos de la pantalla inferior. Devuelve true si consumio el
 * toque. */
static bool campaign_papers_update(const Input *in, bool docs_enabled) {
    if (g_paper_zoom >= 0) {
        if (g_paper_zoom == 0 || g_paper_zoom == 2 || g_paper_zoom == 4 ||
            g_paper_zoom == 6) {
            if (in->touch_down) {
                g_paper_scroll_active = true;
                g_paper_scroll_last_y = in->ty;
            }
            if (g_paper_scroll_active && (in->touch_held || in->touch_up)) {
                const float page_h = g_paper_zoom == 0
                    ? 1140.0f * today_list_scale()
                    : 1206.0f * checklist_scale();
                const float max_scroll = fmaxf(0.0f, page_h - BOT_H);
                g_paper_scroll_y = fmaxf(0.0f,
                    fminf(max_scroll, g_paper_scroll_y +
                          (float)(g_paper_scroll_last_y - in->ty)));
                g_paper_scroll_last_y = in->ty;
            }
            if (in->touch_up) g_paper_scroll_active = false;
        }
        Rect close = g_paper_zoom == 6 ? clown_paper_close_rect()
            : (g_paper_zoom == 5
            ? folder_rect(1619.7778f, 18.000015f, 114.0f * 0.8f, 88.0f * 0.8f)
            : (g_paper_zoom == 4 ? checklist_close_rect()
               : (g_paper_zoom == 2 ? entry_close_rect()
                  : (g_paper_zoom == 0 ? today_list_close_rect()
                     : (g_paper_zoom == 1 ? id_close_rect()
                                          : rect_make(266.0f, 3.0f, 24.0f, 24.0f))))));
        if ((in->touch_up && rect_has(close, (float)in->tx, (float)in->ty)) ||
            (in->kDown & KEY_B)) {
            g_paper_zoom = -1;
            g_paper_scroll_y = 0.0f;
            g_paper_scroll_active = false;
            g_today_cross_tap_index = -1;
            g_today_cross_down_index = -1;
            audio_sfx("sfx_put_back");
            return true;
        }
        if (g_paper_zoom == 0) {
            /* Adaptacion 3DS: el original alterna el tachado con clic derecho
             * (list_photo.tscn, Button.button_mask=6); en la pantalla tactil
             * se usa doble toque sobre la foto. */
            if (in->touch_down) {
                g_today_cross_down_index = today_list_card_at(in->tx, in->ty);
                g_today_cross_down_x = in->tx;
                g_today_cross_down_y = in->ty;
                g_today_cross_down_frame = campaign_frame();
            }
            if (in->touch_up) {
                const int index = g_today_cross_down_index;
                g_today_cross_down_index = -1;
                const bool still = index >= 0 && index < g_today_count &&
                    today_list_card_at(in->tx, in->ty) == index &&
                    abs(in->tx - g_today_cross_down_x) <= 8 &&
                    abs(in->ty - g_today_cross_down_y) <= 8 &&
                    campaign_frame() - g_today_cross_down_frame <= 20u;
                if (still) {
                    if (g_today_cross_tap_index == index &&
                        campaign_frame() - g_today_cross_tap_frame <= 32u) {
                        g_today_crossed[index] = !g_today_crossed[index];
                        audio_sfx("sfx_write");
                        g_today_cross_tap_index = -1;
                    } else {
                        g_today_cross_tap_index = index;
                        g_today_cross_tap_frame = campaign_frame();
                    }
                } else {
                    g_today_cross_tap_index = -1;
                }
            }
        }
        if (g_paper_zoom == 5 && in->touch_up) {
            for (int i = 0; i < 3; i++)
                if (rect_has(folder_floor_button(i), (float)in->tx, (float)in->ty))
                    g_folder_floor = i + 1;
            for (int i = 0; i < 4; i++)
                if (rect_has(folder_apartment_button(i), (float)in->tx, (float)in->ty))
                    g_folder_apartment = i + 1;
        }
        return true;
    }
    if (g_campaign_clown_call_unlocked && in->touch_up &&
        rect_has(clown_paper_button_rect(), (float)in->tx, (float)in->ty)) {
        campaign_emergency_reset_controls();
        g_paper_zoom = 6;
        g_paper_scroll_y = 0.0f;
        g_paper_scroll_active = false;
        g_campaign_clown_button_visible = false;
        audio_sfx("sfx_paper");
        return true;
    }
    if (in->touch_down && docs_enabled) {
        g_paper_drag = -1;
        const CampaignVisitor *visitor = &g_visitors[g_visitor_index];
        for (int i = 5; i >= 0; i--) {
            if (i == 3) continue;
            if (g_tutorial && !tutorial_paper_enabled(i)) continue;
            if (g_campaign_actor_motion != CAMP_ACTOR_PRESENT &&
                (i == 1 || i == 2)) continue;
            if ((i == 1 && !visitor->id_visible) || (i == 2 && !visitor->entry_visible)) continue;
            CampaignPaper *p = &g_campaign_papers[i];
            if (rect_has(rect_make(p->x, p->y, p->w, p->h),
                         (float)in->tx, (float)in->ty)) {
                g_paper_drag = i;
                campaign_emergency_reset_controls();
                g_paper_grab_x = in->tx - p->x;
                g_paper_grab_y = in->ty - p->y;
                g_paper_moved = false;
                audio_sfx("sfx_paper");
                break;
            }
        }
        if (g_paper_drag >= 0) return true;
    }
    if (g_paper_drag >= 0 && (in->touch_held || in->touch_up)) {
        CampaignPaper *p = &g_campaign_papers[g_paper_drag];
        float nx = (float)in->tx - g_paper_grab_x;
        float ny = (float)in->ty - g_paper_grab_y;
        if (fabsf(nx - p->x) + fabsf(ny - p->y) > 5.0f) g_paper_moved = true;
        p->x = fmaxf(0.0f, fminf(320.0f - p->w, nx));
        p->y = fmaxf(0.0f, fminf((float)BOT_H - p->h, ny));
        if (in->touch_up) {
            if (!g_paper_moved) {
                g_paper_zoom = g_paper_drag;
                g_paper_scroll_y = 0.0f;
                g_paper_scroll_active = false;
                g_today_cross_tap_index = -1;
                g_today_cross_down_index = -1;
            } else {
                audio_sfx("sfx_put_back");
            }
            g_paper_drag = -1;
        }
        return true;
    }
    return false;
}

static void campaign_update(const Input *in) {
    if (g_campaign_pause_open) {
        campaign_pause_update(in);
        return;
    }
    /* Las particulas ambientales siguen su reloj durante dialogos,
     * preguntas, telefono y cierres; solo se congelan con la pausa. */
    campaign_particles_update();
    campaign_voice_update();
    if (g_campaign_phone_state != CAMP_PHONE_CLOSED) {
        campaign_phone_update(in);
        return;
    }
    if (g_campaign_result == 7) {
        campaign_conspiracy_update(in);
        return;
    }
    if (g_campaign_result == 8) {
        campaign_jail_update(in);
        return;
    }
    if (g_campaign_result == 9) {
        campaign_death_update(in);
        return;
    }
    if (g_campaign_result == CAMP_END_EMPLOYEE ||
        g_campaign_result == CAMP_END_HENRY) {
        campaign_ending_update(in);
        return;
    }
    if (g_campaign_result == 2 || g_campaign_result == 3 ||
        g_campaign_result == 4) {
        campaign_end_screen_update(in);
        return;
    }
    if ((in->kDown & KEY_X) && g_paper_zoom < 0 &&
        (g_campaign_result == 0 || g_campaign_result == 1) &&
        g_campaign_chester_state == CAMP_CHESTER_IDLE &&
        !g_campaign_agent_intro && !g_campaign_3312_protocol_open &&
        !g_campaign_3312_dialog_active && g_campaign_3312_stage == 0) {
        /* office.gd _on_phone_pressed(): reset_emergency_button(). */
        campaign_emergency_reset_controls();
        campaign_phone_open();
        return;
    }
    if ((in->kDown & KEY_Y) && campaign_emergency_y_eligible()) {
        /* Adaptacion 3DS: Y sustituye el clic sobre Case y Emergency_Button.
         * Primer Y abre el cristal (Case), segundo Y pulsa Danger_Button y
         * arranca el temporizador original de 5 segundos. */
        if (!g_campaign_emergency_case_open) {
            g_campaign_emergency_case_open = true;
            audio_sfx_pitch("sfx_put_back", 3.0f); /* Case: SFX_Put_Back_Folder x3 */
            return;
        }
        g_campaign_emergency_button_pressed = true;
        g_campaign_emergency_via_office = true;
        if (g_visitor_index < g_visitor_count) {
            /* disable_office() oculta Id y Entry_Request. */
            g_visitors[g_visitor_index].id_visible = false;
            g_visitors[g_visitor_index].entry_visible = false;
        }
        g_campaign_emergency_pending = true;
        g_campaign_emergency_agent_delay = false;
        g_campaign_3312_active = true;
        g_campaign_3312_stage = 6;
        g_campaign_3312_timer_frame = campaign_frame() + 5u * 60u;
        g_campaign_alarm_start_frame = campaign_frame();
        campaign_shield_move(CAMPAIGN_SHIELD_CLOSE_Y);
        audio_sfx("sfx_click"); /* Emergency_Button: SFX_Button.wav */
        audio_siren_start();
        return;
    }
    if (g_campaign_3312_protocol_open || g_campaign_3312_dialog_active ||
        g_campaign_3312_stage == 6) {
        campaign_3312_update(in);
        return;
    }
    if (g_campaign_agent_intro) {
        if (g_campaign_agent_departing) {
            if (campaign_frame() - g_campaign_agent_intro_frame >= 120) {
                g_campaign_agent_intro = false;
                g_campaign_agent_intro_started = false;
                g_campaign_agent_departing = false;
                g_campaign_dialog_count = 0;
                g_campaign_dialog_index = 0;
            }
            return;
        }
        if (!g_campaign_agent_intro_started) {
            if (campaign_frame() - g_campaign_agent_intro_frame >= 60) {
                g_campaign_agent_intro_started = true;
                g_campaign_dialog_start_frame = campaign_frame();
            }
            return;
        }
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        if (campaign_dialog_visible_count(line) <
            campaign_dialog_character_count(line)) return;
        if (campaign_dialog_continue_tap(in)) {
            audio_sfx("sfx_accept");
            if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
                g_campaign_dialog_index++;
                g_campaign_dialog_start_frame = campaign_frame();
            } else {
                g_campaign_agent_departing = true;
                g_campaign_agent_intro_frame = campaign_frame();
                audio_sfx("sfx_footsteps");
            }
        }
        return;
    }

    if (g_campaign_actor_motion == CAMP_ACTOR_ARRIVING &&
        campaign_frame() - g_campaign_motion_start_frame >= 120) {
        g_campaign_actor_motion = CAMP_ACTOR_PRESENT;
        g_campaign_actor_clock_valid = false;
        campaign_setup_arrival_documents(&g_visitors[g_visitor_index]);
        if (g_visitors[g_visitor_index].is_special &&
            g_visitors[g_visitor_index].special_id == 21)
            g_campaign_clown_button_visible = true;
        if (g_visitors[g_visitor_index].is_special &&
            g_visitors[g_visitor_index].special_id == 23 &&
            g_campaign_3312_stage == 1) {
            campaign_3312_begin_dialog("agent.3312_question", 2);
        } else if (g_visitors[g_visitor_index].is_special &&
                   g_visitors[g_visitor_index].special_id == 20) {
            campaign_chester_begin_question();
        } else if (!g_visitors[g_visitor_index].is_special) {
            campaign_greeting_prepare(&g_visitors[g_visitor_index]);
            g_campaign_greeting_active = g_campaign_dialog_count > 0;
            g_campaign_dialog_start_frame = campaign_frame();
        }
        campaign_notice_current_visitor();
    } else if (g_campaign_actor_motion == CAMP_ACTOR_DEPARTING &&
               campaign_frame() - g_campaign_motion_start_frame >= 120) {
        g_campaign_actor_motion = CAMP_ACTOR_WAITING;
        g_campaign_actor_clock_valid = false;
        /* character_deleted(): Close si paso, y luego enable_office(). */
        if (g_campaign_close_door_pending) {
            g_campaign_close_door_pending = false;
            audio_sfx("sfx_close_door");
        }
        campaign_emergency_reset_controls();
        if (g_campaign_3312_stage == 8 &&
            g_visitor_index < g_visitor_count &&
            g_visitors[g_visitor_index].is_special &&
            g_visitors[g_visitor_index].special_id == 23) {
            g_campaign_3312_stage = 0;
            g_campaign_3312_in_progress = false;
            g_campaign_3312_active = false;
            g_visitor_index++;
            g_campaign_answered = false;
            if (g_visitor_index >= g_visitor_count) {
                g_campaign_result = 1;
            } else {
                campaign_actor_begin_motion(CAMP_ACTOR_ARRIVING, 0.0f, 1300.0f);
            }
        }
        if (g_visitor_index < g_visitor_count &&
            g_visitors[g_visitor_index].is_special &&
            g_visitors[g_visitor_index].special_id == 20 &&
            g_campaign_chester_state == CAMP_CHESTER_DEPARTING)
            g_campaign_chester_state = CAMP_CHESTER_IDLE;
    }

    if (campaign_chester_update(in)) return;

    if (g_campaign_response_active || g_campaign_greeting_active) {
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        if (campaign_dialog_visible_count(line) <
            campaign_dialog_character_count(line)) return;
        if (campaign_dialog_continue_tap(in)) {
            audio_sfx("sfx_accept");
            if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
                g_campaign_dialog_index++;
                g_campaign_dialog_start_frame = campaign_frame();
            } else {
                if (g_campaign_greeting_active) {
                    g_campaign_greeting_active = false;
                } else {
                    g_campaign_response_active = false;
                    if (g_campaign_response_exit) {
                        campaign_actor_begin_motion(CAMP_ACTOR_DEPARTING, 1300.0f,
                            g_campaign_decision_allow ? 2400.0f : 0.0f);
                    } else {
                        g_campaign_dialog_count = 0;
                        g_campaign_dialog_index = 0;
                        g_campaign_response_exit = true;
                    }
                }
            }
        }
        return;
    }

    {
        const bool office_docs_enabled = g_campaign_result == 0 &&
            !g_campaign_agent_intro &&
            (g_campaign_actor_motion == CAMP_ACTOR_PRESENT ||
             g_campaign_actor_motion == CAMP_ACTOR_WAITING);
        if (campaign_papers_update(in, office_docs_enabled)) return;
    }
    if (g_campaign_result == 0 && ui_tap(in, UI_BACK, campaign_back_rect())) {
        /* La X superior derecha abre la pausa original; ya no sale directo
         * al menu. Volver al Menu exige confirmacion en la pausa. */
        campaign_pause_open_menu();
        return;
    }

    if (g_campaign_result == 1) {
        if (campaign_prompt_yes(in)) {
            audio_sfx("sfx_select");
            g_campaign_days_completed = g_campaign_day;
            g_campaign_record_days_completed++;
            campaign_profile_write();
            if (g_campaign_record_days_completed > 39)
                campaign_achievement_unlock(5);
            campaign_end_day_prepare();
            if (g_campaign_infected) {
                campaign_death_begin();
            } else if (g_campaign_neighbors_killed > 10) {
                campaign_jail_begin();
            } else if (g_campaign_afton_ending &&
                       g_campaign_neighbors_killed <= 10) {
                campaign_conspiracy_begin();
            } else {
                g_campaign_result = 2;
                audio_music("music_end_screen");
                audio_music_pitch(0.5f);
            }
        } else if (campaign_prompt_no(in)) {
            audio_sfx("sfx_click");
            g_campaign_result = 6;
        }
        return;
    }
    if (g_campaign_result == 6) {
        if (campaign_next_tap(in)) g_campaign_result = 1;
        return;
    }
    if (g_campaign_answered) {
        if (g_campaign_actor_motion == CAMP_ACTOR_WAITING &&
            campaign_office_next_tap(in)) {
            audio_sfx("sfx_next");
            g_visitor_index++;
            g_campaign_answered = false;
            g_campaign_dialog_count = 0;
            g_campaign_dialog_index = 0;
            if (g_visitor_index >= g_visitor_count) g_campaign_result = 1;
            else {
                /* game_manager.gd:916-921: con visitantes pendientes,
                 * next_was_called() muestra la burbuja y luego los invoca. */
                campaign_balloon_show();
                campaign_actor_begin_motion(CAMP_ACTOR_ARRIVING, 0.0f, 1300.0f);
            }
        }
        return;
    }

    if (g_campaign_actor_motion == CAMP_ACTOR_WAITING) {
        if (campaign_office_next_tap(in)) {
            audio_sfx("sfx_next");
            if (g_visitor_index < g_visitor_count) {
                campaign_balloon_show();
                campaign_actor_begin_motion(CAMP_ACTOR_ARRIVING, 0.0f, 1300.0f);
            } else {
                g_campaign_result = 1;
            }
        }
        return;
    }
    if (g_campaign_actor_motion != CAMP_ACTOR_PRESENT) return;

    if (g_campaign_question_menu_open) {
        campaign_question_menu_update(in);
        return;
    }

    bool allow = false;
    bool decided = false;
    if (g_campaign_question >= 0 && campaign_dialog_continue_tap(in) &&
        !g_visitors[g_visitor_index].is_special) {
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        if (campaign_dialog_visible_count(line) <
            campaign_dialog_character_count(line)) return;
        if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
            g_campaign_dialog_index++;
            g_campaign_dialog_start_frame = campaign_frame();
        } else {
            g_campaign_question = -1;
            g_campaign_dialog_index = 0;
            g_campaign_dialog_count = 0;
        }
        audio_sfx("sfx_click");
        return;
    }
    if (g_campaign_question < 0 && !g_campaign_answered &&
        !g_campaign_greeting_active && !g_campaign_response_active &&
        g_paper_zoom < 0 && !g_visitors[g_visitor_index].is_special &&
        campaign_question_open_tap(in)) {
        g_campaign_question_menu_open = true;
        audio_sfx("sfx_paper");
        return;
    }
    if (in->kDown & KEY_L) decided = true;
    if (in->kDown & KEY_R) { allow = true; decided = true; }
    if (decided) {
        CampaignVisitor *v = &g_visitors[g_visitor_index];
        /* office.gd _on_allow_pressed/_on_deny_pressed(): id/entry se
         * ocultan y reset_emergency_button() cierra el cristal. */
        v->id_visible = false;
        v->entry_visible = false;
        campaign_emergency_reset_controls();
        if (v->red_handed_stay) return;
        /* Suena el boton pulsado, nunca si se acerto: SFX_Button
         * (accept_sfx de Allow/Deny) mas Door al admitir (office.gd:353)
         * o Deny/Fail.wav al denegar (office.gd:366). */
        audio_sfx("sfx_click");
        audio_sfx(allow ? "sfx_door" : "sfx_deny");
        g_campaign_close_door_pending = allow;
        if (v->is_special && v->special_id == 22) {
            /* The spy has a dedicated route in game_manager.gd. It bypasses
             * normal applicant scoring and report rows. */
            if (allow) {
                campaign_remove_neighbor(13); /* Mia */
                campaign_remove_neighbor(14); /* Afton */
                g_campaign_afton_ending = true;
            }
            g_campaign_answered = true;
            g_campaign_question = -1;
            g_campaign_dialog_count = 0;
            g_campaign_dialog_index = 0;
            g_campaign_response_active = false;
            g_campaign_greeting_active = false;
            campaign_actor_begin_motion(CAMP_ACTOR_DEPARTING, 1300.0f,
                                        allow ? 2400.0f : 0.0f);
            return;
        }
        bool reveal_now = false;
        if (v->is_revealed) {
            g_campaign_dialog_count = 0;
            g_campaign_dialog_index = 0;
            if (allow) {
                campaign_mark_infected(v->neighbor);
                g_campaign_doppels_entered++;
                g_campaign_record_doppels_got_in++;
                campaign_profile_write();
                campaign_kill_household(v->neighbor);
                campaign_answer_add(dialog_single_text(2));
            } else {
                v->red_handed_stay = true;
                campaign_answer_add(dialog_single_text(7));
            }
        } else if (!allow && v->is_doppel &&
                   v->issue != CAMP_APPEARANCE && v->issue != CAMP_WANTED &&
                   campaign_rand_below(2) == 0) {
            v->is_revealed = true;
            reveal_now = true;
            campaign_achievement_unlock(2);
            audio_voice_configure(g_neighbors[v->neighbor].is_female != 0, true);
            g_campaign_voice_configured = true;
            g_campaign_voice_doppel = true;
            g_campaign_voice_day = g_campaign_day;
            g_campaign_voice_visitor = g_visitor_index;
            g_campaign_voice_talking = false;
            g_campaign_voice_line = -1;
        }
        if (v->is_revealed) {
            if (allow)
                campaign_report_record_decision(v, true);
            if (reveal_now) {
                g_campaign_dialog_count = 0;
                g_campaign_dialog_index = 0;
                campaign_answer_add(dialog_single_text(3));
                campaign_answer_add(dialog_single_text(4 +
                                    (int)campaign_rand_below(3)));
            }
            /* An allowed red-handed doppel leaves after its response. Keep the
             * answered state set so Next advances to the next visitor instead
             * of bringing this one back into the office. A denial keeps them
             * at the window for the second decision, as in game_manager.gd. */
            g_campaign_answered = allow;
            g_campaign_question = -1;
            g_campaign_dialog_index = 0;
            g_campaign_dialog_count = reveal_now ? 2 : 1;
            g_campaign_decision_allow = allow;
            g_campaign_response_exit = allow;
            g_campaign_response_active = true;
            g_campaign_greeting_active = false;
            g_campaign_dialog_start_frame = campaign_frame();
            return;
        }

        g_campaign_correct = (allow == v->may_enter);
        if (allow && v->is_doppel) {
            campaign_mark_infected(v->neighbor);
            g_campaign_doppels_entered++;
            g_campaign_record_doppels_got_in++;
            campaign_profile_write();
            campaign_kill_household(v->neighbor);
        } else if (allow && !v->is_doppel && !v->is_special) {
            g_neighbor_home[v->neighbor] = true;
        } else if (!allow) {
            campaign_record_denied_neighbor(v);
            g_campaign_entries_denied++;
            g_campaign_record_entries_denied++;
            campaign_profile_write();
            if (v->is_doppel) g_campaign_doppels_captured++;
        }
        if (g_campaign_correct) g_campaign_score++;
        else g_campaign_mistakes++;
        g_campaign_answered = true;
        campaign_report_record_decision(v, allow);
        g_campaign_question = -1;
        g_campaign_dialog_count = 0;
        g_campaign_dialog_index = 0;
        g_campaign_response_exit = true;
        if (v->is_special) {
            /* The special-character response routes have their own scripts. */
            campaign_actor_begin_motion(CAMP_ACTOR_DEPARTING, 1300.0f,
                                        allow ? 2400.0f : 0.0f);
        } else {
            g_campaign_decision_allow = allow;
            campaign_decision_response_prepare(v, allow);
            g_campaign_response_active = g_campaign_dialog_count > 0;
            g_campaign_dialog_start_frame = campaign_frame();
            if (!g_campaign_response_active)
                campaign_actor_begin_motion(CAMP_ACTOR_DEPARTING, 1300.0f,
                                            allow ? 2400.0f : 0.0f);
        }
    }
}

static void campaign_photo_name(int neighbor, char *out, size_t size) {
    const char *photo = g_neighbors[neighbor].photo;
    size_t len = strlen(photo);
    const char *suffix = "_id_photo";
    size_t suffix_len = strlen(suffix);
    if (len >= suffix_len && strcmp(photo + len - suffix_len, suffix) == 0) {
        len -= suffix_len;
    }
    snprintf(out, size, "c_photo_%.*s", (int)len, photo);
    for (char *p = out; *p; p++) *p = (char)tolower((unsigned char)*p);
}

static void campaign_answer_add(const char *line) {
    if (line && g_campaign_dialog_count < 3)
        g_campaign_dialog_lines[g_campaign_dialog_count++] = line;
}

static const char *campaign_appearance_trait_line(u8 flags) {
    if (flags & 4) return " . . .  . . . ";
    if (flags & 8) return "Peach peach peach.";
    if (flags & 16) return "Hoon hoon hoon.";
    return NULL;
}

static void campaign_answer_prepare(const CampaignVisitor *v) {
    int p = (int)v->evidence.personality;
    if (p < 0 || p > 6) p = 0;
    int table = -1;
    int special = -1;
    bool uses_personality_filler = true;

    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    if (v->is_revealed) {
        campaign_answer_add(dialog_single_text(4 +
                            (int)campaign_rand_below(3)));
        return;
    }
    if (v->issue == CAMP_APPEARANCE || v->issue == CAMP_WANTED) {
        const char *trait = campaign_appearance_trait_line(v->appearance_flags);
        if (g_campaign_question == 1) {
            if (v->appearance_answer && v->appearance_answer[0]) {
                const bool muletilla = (v->neighbor == 15 || v->neighbor == 12) &&
                    !(v->appearance_flags & 16);
                if (muletilla) campaign_answer_add("Mmmm.");
                else if (trait) campaign_answer_add(trait);
                campaign_answer_add(v->appearance_answer);
                if (v->neighbor == 12)
                    campaign_answer_add(dialog_single_text(0)); /* WHATEVER_TEXT */
                return;
            }
            if (trait) {
                campaign_answer_add(trait);
                return;
            }
        } else if (trait) {
            campaign_answer_add(trait);
            return;
        }
    }
    switch (g_campaign_question) {
        case 0:
            if (v->issue == CAMP_TODAY_LIST) {
                special = 8 + (int)campaign_rand_below(3);
                uses_personality_filler = false;
            } else table = 10; /* today_list_ok */
            break;
        case 1:
            table = 2; /* appearance_responses */
            break;
        case 2:
            if (v->issue == CAMP_NO_ID) {
                special = 14 + (int)campaign_rand_below(3);
                uses_personality_filler = false;
            } else if (v->id_not_shown_dialog) table = 8; /* id_not_showed */
            else if (!v->has_id) table = 9; /* id_missing */
            else table = 7; /* id_ok */
            break;
        case 3:
            if (v->issue == CAMP_NO_ENTRY) {
                special = 11 + (int)campaign_rand_below(3);
                uses_personality_filler = false;
            } else if (v->entry_not_shown_dialog) table = 5; /* entry_request_not_showed */
            else if (!v->has_entry) table = 6; /* entry_request_missing */
            else table = 4; /* entry_request_ok */
            break;
        default:
            table = 10;
            break;
    }

    if (special >= 0) {
        campaign_answer_add(dialog_single_text(special));
        return;
    }
    if (uses_personality_filler && (v->neighbor == 15 || v->neighbor == 12))
        campaign_answer_add("Mmmm.");
    campaign_answer_add(dialog_table_text(table, p));
    if (uses_personality_filler && v->neighbor == 12)
        campaign_answer_add(dialog_single_text(0)); /* WHATEVER_TEXT */
}

static void campaign_decision_response_prepare(const CampaignVisitor *v,
                                               bool allow) {
    const int p = v->evidence.personality <= 6
        ? (int)v->evidence.personality : 0;
    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    if (v->issue == CAMP_APPEARANCE || v->issue == CAMP_WANTED) {
        const char *trait = campaign_appearance_trait_line(v->appearance_flags);
        if (trait) {
            campaign_answer_add(trait);
            return;
        }
    }
    if (v->neighbor == 15 || v->neighbor == 12)
        campaign_answer_add("Mmmm.");
    campaign_answer_add(dialog_table_text(allow ? 1 : 3, p));
    if (v->neighbor == 12)
        campaign_answer_add(dialog_single_text(0)); /* WHATEVER_TEXT */
}

static void campaign_greeting_prepare(const CampaignVisitor *v) {
    const int p = v->evidence.personality <= 6
        ? (int)v->evidence.personality : 0;
    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    if (v->issue == CAMP_APPEARANCE || v->issue == CAMP_WANTED) {
        const char *trait = campaign_appearance_trait_line(v->appearance_flags);
        if (trait) {
            campaign_answer_add(trait);
            return;
        }
    }
    if (v->neighbor == 15 || v->neighbor == 12)
        campaign_answer_add("Mmmm.");
    campaign_answer_add(dialog_table_text(0, p)); /* greetings */
    if (v->neighbor == 12)
        campaign_answer_add(dialog_single_text(0)); /* WHATEVER_TEXT */
}

static float campaign_lerp(float a, float b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return a + (b - a) * t;
}

static float campaign_shield_y(void) {
    const float progress =
        (float)(campaign_frame() - g_campaign_shield_start_frame) /
        CAMPAIGN_SHIELD_TWEEN_FRAMES;
    return campaign_lerp(g_campaign_shield_from_y, g_campaign_shield_to_y,
                         progress);
}

static void campaign_shield_move(float target_y) {
    g_campaign_shield_from_y = campaign_shield_y();
    g_campaign_shield_to_y = target_y;
    g_campaign_shield_start_frame = campaign_frame();
    audio_sfx("sfx_window");
}

static void campaign_shield_reset(void) {
    g_campaign_shield_from_y = CAMPAIGN_SHIELD_CLOSE_Y;
    g_campaign_shield_to_y = CAMPAIGN_SHIELD_CLOSE_Y;
    g_campaign_shield_start_frame = campaign_frame();
}

/* Godot create_tween() defaults to TRANS_LINEAR + EASE_IN_OUT. */
static float campaign_motion_progress(u32 start_frame) {
    float t = (float)(campaign_frame() - start_frame) / 120.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return 0.5f - 0.5f * cosf(t * 3.14159265359f);
}

static void campaign_actor_begin_motion(CampaignActorMotion motion,
                                        float from_x, float to_x) {
    if (motion == CAMP_ACTOR_ARRIVING && g_visitor_index < g_visitor_count)
        campaign_doppel_variant_select(&g_visitors[g_visitor_index]);
    g_campaign_actor_motion = motion;
    g_campaign_question_menu_open = false;
    g_campaign_motion_start_frame = campaign_frame();
    g_campaign_motion_from_x = from_x;
    g_campaign_motion_to_x = to_x;
    g_campaign_actor_clock_valid = false;
    audio_sfx("sfx_footsteps");
}

static float campaign_actor_shift_x(void) {
    if (g_campaign_actor_motion == CAMP_ACTOR_WAITING) return 0.0f;
    if (g_campaign_actor_motion == CAMP_ACTOR_PRESENT) return 0.0f;
    const float progress = campaign_motion_progress(g_campaign_motion_start_frame);
    const float position = campaign_lerp(g_campaign_motion_from_x,
                                          g_campaign_motion_to_x, progress);
    /* Characters node: scale 0.75; top scene: 1920 -> 426.6667 pixels. */
    return (position - 1300.0f) * 0.75f * (2.0f / 9.0f);
}

static void campaign_actor_walking_offsets(float seconds,
                                           float *body_y, float *head_y) {
    static const float times[] = { 0.0f, 0.2f, 0.433333f, 0.733333f };
    static const float body_positions[] = { 525.0f, 500.0f, 525.0f, 550.0f };
    static const float head_positions[] = { 0.0f, -25.0f, 0.0f, 25.0f };
    /* neighbor.tscn's loop_wrap interpolates each last key back to the first
     * over the unkeyed tail of its 1 s loop. */
    float t = fmodf(seconds, 1.0f);
    if (t < 0.0f) t += 1.0f;
    if (t >= times[3]) {
        const float amount = (t - times[3]) / (1.0f - times[3]);
        const float body = campaign_lerp(body_positions[3], body_positions[0], amount);
        const float head = campaign_lerp(head_positions[3], head_positions[0], amount);
        *body_y = (body - 525.0f) / 6.0f;
        *head_y = head / 6.0f;
        return;
    }
    int segment = 0;
    while (segment < 2 && t > times[segment + 1]) segment++;
    const float amount = (t - times[segment]) /
                         (times[segment + 1] - times[segment]);
    const float body = campaign_lerp(body_positions[segment],
                                     body_positions[segment + 1], amount);
    const float head = campaign_lerp(head_positions[segment],
                                     head_positions[segment + 1], amount);
    /* The exported 427x240 canvas already maps local units by 1/6
     * (Characters scale 0.75 * cover 240/1080). */
    *body_y = (body - 525.0f) / 6.0f;
    *head_y = head / 6.0f;
}

static float campaign_actor_scale(float seconds, bool talking, bool head) {
    if (!talking) {
        const float duration = 2.5f;
        const float key_time = 1.3f;
        const float maximum = head ? 1.01f : 1.02f;
        float t = fmodf(seconds, duration);
        if (t < key_time) return campaign_lerp(1.0f, maximum, t / key_time);
        return campaign_lerp(maximum, 1.0f,
                             (t - key_time) / (duration - key_time));
    }

    static const float times[] = { 0.0f, 0.2f, 0.5f, 0.766667f };
    const float high = head ? 1.02f : 1.01f;
    const float values[] = { 1.0f, high, 1.0f, high };
    /* neighbor.tscn/chester.tscn/masked/spy: Talking mide 1.0 s con
     * loop_mode=0. Tras la ultima clave (0.766667) Godot MANTIENE el valor
     * alto hasta 1.0 s; animation_finished vuelve a reproducir Talking
     * (reinicio a 1.0 en el siguiente ciclo). */
    float t = fmodf(seconds, 1.0f);
    if (t < 0.0f) t += 1.0f;
    for (int i = 0; i < 3; i++) {
        if (t <= times[i + 1])
            return campaign_lerp(values[i], values[i + 1],
                                 (t - times[i]) / (times[i + 1] - times[i]));
    }
    return high;
}

static float campaign_actor_scale_loop(float seconds, bool talking, bool head) {
    if (!talking) return campaign_actor_scale(seconds, false, head);
    static const float times[] = { 0.0f, 0.2f, 0.5f, 0.766667f };
    const float high = head ? 1.02f : 1.01f;
    const float values[] = { 1.0f, high, 1.0f, high };
    /* doppelganger.tscn: Talking tiene loop_mode=1, asi que loop_wrap
     * interpola la ultima clave de vuelta a la primera en la cola. */
    float t = fmodf(seconds, 1.0f);
    if (t < 0.0f) t += 1.0f;
    for (int i = 0; i < 3; i++) {
        if (t <= times[i + 1])
            return campaign_lerp(values[i], values[i + 1],
                                 (t - times[i]) / (times[i + 1] - times[i]));
    }
    const float wrap_amount = (t - times[3]) / (1.0f - times[3]);
    return campaign_lerp(high, 1.0f, wrap_amount);
}

static void campaign_actor_release_textures(void) {
    tex_release(g_campaign_actor_body_tex);
    tex_release(g_campaign_actor_body_front_tex);
    tex_release(g_campaign_actor_head_tex);
    tex_release(g_campaign_actor_head_behind_tex);
    tex_release(g_campaign_actor_head_front_tex);
    tex_release(g_campaign_actor_head_mid_tex);
    tex_release(g_campaign_actor_mouth_tex);
    tex_release(g_campaign_actor_mustache_tex);
    campaign_motion_release();
    for (int i = 0; i < CAMPAIGN_MOUTH_MAX_TRACKS; i++) {
        tex_release(g_campaign_actor_mouth_track_tex[i]);
        g_campaign_actor_mouth_track_tex[i][0] = '\0';
    }
    g_campaign_actor_body_tex[0] = '\0';
    g_campaign_actor_body_front_tex[0] = '\0';
    g_campaign_actor_head_tex[0] = '\0';
    g_campaign_actor_head_behind_tex[0] = '\0';
    g_campaign_actor_head_front_tex[0] = '\0';
    g_campaign_actor_head_mid_tex[0] = '\0';
    g_campaign_actor_mouth_tex[0] = '\0';
    g_campaign_actor_mustache_tex[0] = '\0';
}

/* Retrato 427x240 exportado desde la escena 1920x1080 con cover 240/1080.
 * El origen raiz del actor (en Campaña, posicion local (1300,0) dentro de
 * Characters) cae en el ancla top_sx(975), top_sy(350) del lienzo. */
#define CAMPAIGN_CANVAS_W 427.0f
#define CAMPAIGN_CANVAS_H 240.0f
#define CAMPAIGN_ANCHOR_X top_sx(975.0f)
#define CAMPAIGN_ANCHOR_Y top_sy(350.0f)

static void campaign_actor_draw_part_scaled(Tex *texture, float pivot_x,
        float pivot_y, float anim_scale, float canvas_scale,
        float offset_x, float offset_y) {
    if (!texture || anim_scale <= 0.0f || canvas_scale <= 0.0f) return;
    const float scale = canvas_scale * anim_scale;
    draw_tex(texture,
             offset_x + canvas_scale * pivot_x * (1.0f - anim_scale),
             offset_y + canvas_scale * pivot_y * (1.0f - anim_scale),
             CAMPAIGN_CANVAS_W * scale, CAMPAIGN_CANVAS_H * scale);
}

static void campaign_actor_draw_part(Tex *texture, bool body, float scale,
                                     float offset_x, float offset_y) {
    const float pivot_y = body ? CAMPAIGN_ANCHOR_Y + 525.0f / 6.0f
                               : CAMPAIGN_ANCHOR_Y;
    campaign_actor_draw_part_scaled(texture, CAMPAIGN_ANCHOR_X, pivot_y,
                                    scale, 1.0f, offset_x, offset_y);
}

static void campaign_actor_draw_nested_part(Tex *texture, float parent_scale,
        float child_scale, float parent_pivot_x, float parent_pivot_y,
        float child_pivot_x, float child_pivot_y, float canvas_scale,
        float offset_x, float offset_y) {
    /* Applies a parent node scale about its origin and then a child node
     * scale about its own origin, both inside the 427x240 canvas. */
    if (!texture || parent_scale <= 0.0f || child_scale <= 0.0f ||
        canvas_scale <= 0.0f) return;
    const float x = offset_x + canvas_scale *
        (parent_pivot_x * (1.0f - parent_scale) +
         child_pivot_x * parent_scale * (1.0f - child_scale));
    const float y = offset_y + canvas_scale *
        (parent_pivot_y * (1.0f - parent_scale) +
         child_pivot_y * parent_scale * (1.0f - child_scale));
    const float scale = canvas_scale * parent_scale * child_scale;
    draw_tex(texture, x, y, CAMPAIGN_CANVAS_W * scale,
             CAMPAIGN_CANVAS_H * scale);
}

/* Ojos y pupilas que se mueven (pistas Move del original): capas pequeñas
 * sobre la cabeza, con interpolacion lineal entre claves. */
#define MOTION_COUNT (sizeof(g_motion_layers) / sizeof(g_motion_layers[0]))

static void campaign_motion_draw(const char *head, float scale,
                                 float offset_x, float offset_y) {
    const float seconds = (float)campaign_frame() / 60.0f;
    for (size_t i = 0; i < MOTION_COUNT; i++) {
        const MotionLayer *m = &g_motion_layers[i];
        if (strcmp(m->head, head) != 0) continue;
        const float time = fmodf(seconds, m->length);
        /* Antes de la primera clave y tras la ultima se enlaza el ciclo. */
        int b = 0;
        while (b < m->keys && m->t[b] <= time) b++;
        const int a = (b + m->keys - 1) % m->keys;
        b %= m->keys;
        float span = m->t[b] - m->t[a];
        float gone = time - m->t[a];
        if (span <= 0.0f) span += m->length;
        if (gone < 0.0f) gone += m->length;
        const float u = clampf(gone / span, 0.0f, 1.0f);
        const float x = (float)m->x + campaign_lerp(m->dx[a], m->dx[b], u);
        const float y = (float)m->y + campaign_lerp(m->dy[a], m->dy[b], u);
        draw_tex(tex_get(m->tex),
                 offset_x + CAMPAIGN_ANCHOR_X * (1.0f - scale) + x * scale,
                 offset_y + CAMPAIGN_ANCHOR_Y * (1.0f - scale) + y * scale,
                 (float)m->w * scale, (float)m->h * scale);
    }
}

static void campaign_motion_release(void) {
    for (size_t i = 0; i < MOTION_COUNT; i++)
        if (strcmp(g_motion_layers[i].head, g_campaign_actor_head_tex) == 0)
            tex_release(g_motion_layers[i].tex);
}

static float campaign_alf_mustache_scale(float seconds, bool talking) {
    if (!talking) return 1.0f;
    const float first_key = 0.166667f;
    const float duration = 0.3f;
    float t = fmodf(seconds, duration);
    if (t < 0.0f) t += duration;
    if (t <= first_key)
        return campaign_lerp(1.0f, 1.04f, t / first_key);
    return campaign_lerp(1.04f, 1.0f,
                         (t - first_key) / (duration - first_key));
}

static float campaign_agent_scale(float seconds, bool talking, bool head) {
    if (!talking) {
        const float duration = 2.5f;
        const float key_time = 1.26667f;
        const float maximum = head ? 1.01f : 1.02f;
        const float t = fmodf(seconds, duration);
        if (t < key_time) return campaign_lerp(1.0f, maximum, t / key_time);
        return campaign_lerp(maximum, 1.0f,
                             (t - key_time) / (duration - key_time));
    }
    static const float times[] = { 0.0f, 0.233333f, 0.5f, 0.766667f };
    const float high = head ? 1.02f : 1.01f;
    static const float body_values[] = { 1.0f, 1.01f, 1.0f, 1.01f };
    static const float head_values[] = { 1.0f, 1.02f, 1.0f, 1.02f };
    const float *values = head ? head_values : body_values;
    /* ddd_agent.tscn omits Talking.length, so this clip ends at 1.0 s;
     * the Mouth track's final key at 1.03333 s lies beyond the clip. */
    float t = fmodf(seconds, 1.0f);
    if (t < 0.0f) t += 1.0f;
    for (int i = 0; i < 3; i++) {
        if (t <= times[i + 1])
            return campaign_lerp(values[i], values[i + 1],
                (t - times[i]) / (times[i + 1] - times[i]));
    }
    return high;
}

static float campaign_agent_mouth_scale(float seconds, bool talking) {
    if (!talking) return 1.0f;
    static const float times[] = {
        0.0f, 0.166667f, 0.333333f, 0.533333f, 0.7f, 0.9f
    };
    static const float values[] = {
        1.0f, 1.02f, 1.0f, 1.02f, 1.0f, 1.02f
    };
    /* ddd_agent.tscn: Talking mide 1.0 s (loop_mode=0) y la clave final de
     * Mouth en 1.03333 s queda fuera del clip; desde 0.9 s se mantiene 1.02
     * hasta que animation_finished reinicia Talking. */
    float t = fmodf(seconds, 1.0f);
    if (t < 0.0f) t += 1.0f;
    for (int i = 0; i < 5; i++) {
        if (t <= times[i + 1])
            return campaign_lerp(values[i], values[i + 1],
                (t - times[i]) / (times[i + 1] - times[i]));
    }
    return 1.02f;
}

static void campaign_draw_agent_layers(float offset_x, bool talking,
                                       bool walking, u32 animation_start) {
    if (strcmp("nb_actor_agent_body", g_campaign_actor_body_tex) != 0 ||
        strcmp("nb_actor_agent_head", g_campaign_actor_head_tex) != 0) {
        campaign_actor_release_textures();
        snprintf(g_campaign_actor_body_tex, sizeof(g_campaign_actor_body_tex),
                 "nb_actor_agent_body");
        snprintf(g_campaign_actor_head_tex, sizeof(g_campaign_actor_head_tex),
                 "nb_actor_agent_head");
        snprintf(g_campaign_actor_mouth_tex, sizeof(g_campaign_actor_mouth_tex),
                 "nb_actor_agent_mouth");
    }

    const float seconds = (float)(campaign_frame() - animation_start) / 60.0f;
    float body_y = 0.0f;
    float head_y = 0.0f;
    if (walking) {
        static const float times[] = { 0.0f, 0.2f, 0.466667f, 0.733333f };
        static const float body_positions[] = { 525.0f, 500.0f, 525.0f, 550.0f };
        static const float head_positions[] = { 0.0f, -25.0f, 0.0f, 25.0f };
        /* ddd_agent.tscn: Walking mide 1.0 s con loop_mode=1 y loop_wrap
         * interpola la ultima clave de vuelta a la primera (0.733333 -> 1.0). */
        float t = fmodf(seconds, 1.0f);
        if (t < 0.0f) t += 1.0f;
        if (t >= times[3]) {
            const float amount = (t - times[3]) / (1.0f - times[3]);
            body_y = (campaign_lerp(body_positions[3], body_positions[0],
                                    amount) - 525.0f) / 6.0f;
            head_y = campaign_lerp(head_positions[3], head_positions[0],
                                   amount) / 6.0f;
        } else {
            int segment = 0;
            while (segment < 2 && t > times[segment + 1]) segment++;
            const float amount = (t - times[segment]) /
                                 (times[segment + 1] - times[segment]);
            body_y = (campaign_lerp(body_positions[segment],
                                    body_positions[segment + 1], amount) -
                      525.0f) / 6.0f;
            head_y = campaign_lerp(head_positions[segment],
                                   head_positions[segment + 1], amount) / 6.0f;
        }
    }
    const float body_scale = walking ? 1.0f
        : campaign_agent_scale(seconds, talking, false);
    const float head_scale = walking ? 1.0f
        : campaign_agent_scale(seconds, talking, true);
    const float mouth_scale = walking ? 1.0f
        : campaign_agent_mouth_scale(seconds, talking);
    /* DddAgent: Body position (10,525) (parent pivot x += 10/6) and
     * Head/Mouth child at (0,80) inheriting Head scale, then own scale. */
    campaign_actor_draw_part_scaled(tex_get(g_campaign_actor_body_tex),
        CAMPAIGN_ANCHOR_X + 10.0f / 6.0f, CAMPAIGN_ANCHOR_Y + 525.0f / 6.0f,
        body_scale, 1.0f, offset_x, body_y);
    const bool cool = g_tutorial && g_tutorial_cool_agent;
    if (cool)
        campaign_actor_draw_part_scaled(tex_get("nb_actor_agent_cool_back"),
            CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y,
            head_scale, 1.0f, offset_x, head_y);
    campaign_actor_draw_part_scaled(tex_get(g_campaign_actor_head_tex),
        CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y,
        head_scale, 1.0f, offset_x, head_y);
    if (cool)
        campaign_actor_draw_part_scaled(tex_get("nb_actor_agent_cool_front"),
            CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y,
            head_scale, 1.0f, offset_x, head_y);
    campaign_actor_draw_nested_part(
        tex_get(g_campaign_actor_mouth_tex), head_scale, mouth_scale,
        CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y,
        CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y + 80.0f / 6.0f,
        1.0f, offset_x, head_y);
}

static void campaign_draw_ending_agent(float scene_x, float scene_y,
        float parent_scale, bool talking, u32 animation_start) {
    const float seconds = (float)(campaign_frame() - animation_start) / 60.0f;
    const float k = parent_scale / 0.75f;
    const float offset_x = top_sx(scene_x) - CAMPAIGN_ANCHOR_X * k;
    const float offset_y = top_sy(scene_y) - CAMPAIGN_ANCHOR_Y * k;
    const float body_scale = campaign_agent_scale(seconds, talking, false);
    const float head_scale = campaign_agent_scale(seconds, talking, true);
    const float mouth_scale = campaign_agent_mouth_scale(seconds, talking);
    campaign_actor_draw_part_scaled(tex_get("nb_actor_agent_body"),
        CAMPAIGN_ANCHOR_X + 10.0f / 6.0f, CAMPAIGN_ANCHOR_Y + 525.0f / 6.0f,
        body_scale, k, offset_x, offset_y);
    campaign_actor_draw_part_scaled(tex_get("nb_actor_agent_head"),
        CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y,
        head_scale, k, offset_x, offset_y);
    campaign_actor_draw_nested_part(
        tex_get("nb_actor_agent_mouth"), head_scale, mouth_scale,
        CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y,
        CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y + 80.0f / 6.0f,
        k, offset_x, offset_y);
}

static void campaign_draw_henry_neighbor(int slot, float local_x,
        float age_seconds, bool talking, u32 talking_start) {
    const int neighbor = campaign_henry_neighbor[slot];
    const int wanted = campaign_henry_wanted[slot];
    const char *cname = g_campaign_character_names[neighbor];
    char suffix[40];
    snprintf(suffix, sizeof(suffix), "_wanted_%02d_00", wanted);
    char body_name[96], head_name[96], front_name[96], mid_name[96] = "";
    snprintf(body_name, sizeof(body_name), "nb_actor_%s%s_body",
             cname, suffix);
    snprintf(head_name, sizeof(head_name), "nb_actor_%s%s_head",
             cname, suffix);
    snprintf(front_name, sizeof(front_name), "nb_actor_%s%s_head_front",
             cname, suffix);
    const bool has_mid = g_campaign_head_mid[neighbor] != 0;
    if (has_mid)
        snprintf(mid_name, sizeof(mid_name), "nb_actor_%s%s_head_mid",
                 cname, suffix);
    const bool has_behind = g_campaign_head_behind[neighbor] != 0;
    const bool has_body_front = g_campaign_body_front[neighbor] != 0;
    char behind_name[96] = "", body_front_name[96] = "";
    if (has_behind)
        snprintf(behind_name, sizeof(behind_name),
                 "nb_actor_%s%s_head_behind", cname, suffix);
    if (has_body_front)
        snprintf(body_front_name, sizeof(body_front_name),
                 "nb_actor_%s%s_body_front", cname, suffix);

    const bool walking = age_seconds < 2.0f;
    const float animation_seconds = talking
        ? (float)(campaign_frame() - talking_start) / 60.0f
        : (walking ? age_seconds : age_seconds - 2.0f);
    float body_y = 0.0f, head_y = 0.0f;
    if (walking)
        campaign_actor_walking_offsets(age_seconds, &body_y, &head_y);
    /* Henry.tscn: Characters node at (0,350) scale 0.75; child neighbor local
     * position (local_x,0) -> scene (local_x*0.75, 350). */
    const float scene_x = local_x * 0.75f;
    const float offset_x = (scene_x - 975.0f) * COVER_SCALE;
    const float offset_y = 0.0f;
    const float body_scale = walking ? 1.0f
        : campaign_actor_scale(animation_seconds, talking, false);
    const float head_scale = walking ? 1.0f
        : campaign_actor_scale(animation_seconds, talking, true);
    if (has_behind)
        campaign_actor_draw_part(tex_get(behind_name), false, head_scale,
            offset_x, offset_y + head_y);
    campaign_actor_draw_part(tex_get(body_name), true, body_scale,
        offset_x, offset_y + body_y);
    campaign_actor_draw_part(tex_get(head_name), false, head_scale,
        offset_x, offset_y + head_y);

    /* Orden original de la cabeza: capas traseras -> boca (Stop/Talk) ->
     * capas intermedias -> bigote -> capas delanteras. */
    const int tracks = g_campaign_mouth_track_count[neighbor];
    const u32 talk_frames = campaign_frame() - talking_start;
    for (int i = 0; i < tracks; i++) {
        char mouth_name[96];
        if (talking) {
            const float fps = g_campaign_mouth_track_fps[neighbor][i];
            const int period = g_campaign_mouth_track_period[neighbor][i];
            if (fps <= 0.0f || period <= 0) continue;
            const int frame = (int)((float)talk_frames * fps / 60.0f) % period;
            snprintf(mouth_name, sizeof(mouth_name),
                     "nb_actor_%s%s_mouth_g%d_talk_%02d",
                     cname, suffix, i, frame);
        } else {
            snprintf(mouth_name, sizeof(mouth_name),
                     "nb_actor_%s%s_mouth_g%d_stop", cname, suffix, i);
        }
        char *cached = g_henry_mouth_tex[slot][i];
        if (strcmp(mouth_name, cached) != 0) {
            tex_release(cached);
            snprintf(cached, sizeof(g_henry_mouth_tex[slot][i]), "%s", mouth_name);
        }
        campaign_actor_draw_part(tex_get(cached), false, head_scale,
            offset_x, offset_y + head_y);
        if (has_mid && i == 0 && tracks > 1)
            campaign_actor_draw_part(tex_get(mid_name), false, head_scale,
                offset_x, offset_y + head_y);
    }
    for (int i = tracks; i < CAMPAIGN_MOUTH_MAX_TRACKS; i++) {
        tex_release(g_henry_mouth_tex[slot][i]);
        g_henry_mouth_tex[slot][i][0] = '\0';
    }
    if (neighbor == 18) {
        char mustache_name[96];
        snprintf(mustache_name, sizeof(mustache_name),
                 "nb_actor_%s%s_mustache", cname, suffix);
        campaign_actor_draw_nested_part(tex_get(mustache_name), head_scale,
            campaign_alf_mustache_scale(animation_seconds, talking),
            CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y,
            CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y + 357.0f / 6.0f,
            1.0f, offset_x, offset_y + head_y);
    }
    campaign_actor_draw_part(tex_get(front_name), false, head_scale,
        offset_x, offset_y + head_y);
    campaign_motion_draw(head_name, head_scale, offset_x,
                         offset_y + head_y);
    if (has_body_front)
        campaign_actor_draw_part(tex_get(body_front_name), true, body_scale,
            offset_x, offset_y + body_y);
}

static void campaign_draw_special_layers(int special_id, float offset_x,
                                         bool talking, bool walking,
                                         u32 animation_start) {
    static const char *const names[] = {
        "chester", "masked", "spy", "agent", "doppelganger"
    };
    const int index = special_id - 20;
    if (index < 0 || index >= 5) return;
    char body_name[64], head_name[64], mouth_name[64] = "";
    snprintf(body_name, sizeof(body_name), "nb_actor_%s_body", names[index]);
    snprintf(head_name, sizeof(head_name), "nb_actor_%s_head", names[index]);
    const bool has_mouth = special_id == 24;
    if (has_mouth) {
        if (talking) {
            const u32 talk_frames = campaign_frame() - animation_start;
            const int frame = (int)((talk_frames * 12u / 60u) % 5u);
            snprintf(mouth_name, sizeof(mouth_name),
                     "nb_actor_doppelganger_mouth_talk_%02d", frame);
        } else {
            snprintf(mouth_name, sizeof(mouth_name),
                     "nb_actor_doppelganger_mouth");
        }
    }

    if (strcmp(body_name, g_campaign_actor_body_tex) != 0 ||
        strcmp(head_name, g_campaign_actor_head_tex) != 0) {
        campaign_actor_release_textures();
        snprintf(g_campaign_actor_body_tex, sizeof(g_campaign_actor_body_tex),
                 "%s", body_name);
        snprintf(g_campaign_actor_head_tex, sizeof(g_campaign_actor_head_tex),
                 "%s", head_name);
    }
    if (has_mouth && strcmp(mouth_name, g_campaign_actor_mouth_tex) != 0) {
        tex_release(g_campaign_actor_mouth_tex);
        snprintf(g_campaign_actor_mouth_tex,
                 sizeof(g_campaign_actor_mouth_tex), "%s", mouth_name);
    }

    const float seconds = (float)(campaign_frame() - animation_start) / 60.0f;
    float body_y = 0.0f;
    float head_y = 0.0f;
    if (walking) {
        campaign_actor_walking_offsets(
            (float)(campaign_frame() - g_campaign_motion_start_frame) / 60.0f,
            &body_y, &head_y);
    }
    const bool loop_talk = special_id == 24;
    const float body_scale = walking ? 1.0f
        : (loop_talk ? campaign_actor_scale_loop(seconds, talking, false)
                     : campaign_actor_scale(seconds, talking, false));
    const float head_scale = walking ? 1.0f
        : (loop_talk ? campaign_actor_scale_loop(seconds, talking, true)
                     : campaign_actor_scale(seconds, talking, true));
    campaign_actor_draw_part(tex_get(g_campaign_actor_body_tex), true,
                             body_scale, offset_x, body_y);
    campaign_actor_draw_part(tex_get(g_campaign_actor_head_tex), false,
                             head_scale, offset_x, head_y);
    if (has_mouth)
        campaign_actor_draw_part(tex_get(g_campaign_actor_mouth_tex), false,
                                 head_scale, offset_x, head_y);
    if (special_id == 24)
        campaign_actor_draw_part(tex_get("nb_actor_doppelganger_hands"), false,
                                 head_scale, offset_x, head_y);
}

static void campaign_draw_conspiracy_actor(const char *texture,
                                           float scene_x, float scene_y,
                                           float scale) {
    const float k = scale / 0.75f;
    draw_tex(tex_get(texture),
             top_sx(scene_x) - CAMPAIGN_ANCHOR_X * k,
             top_sy(scene_y) - CAMPAIGN_ANCHOR_Y * k,
             CAMPAIGN_CANVAS_W * k, CAMPAIGN_CANVAS_H * k);
}

static void campaign_draw_conspiracy_top(void) {
    const int phase = g_campaign_conspiracy_phase;
    draw_tex(tex_get("c_conspiracy_background"), COVER_OFFX, 0.0f,
             SCENE_W * COVER_SCALE, TOP_H);

    float agent_progress = 1.0f;
    if (phase < 3) agent_progress = 0.0f;
    else if (phase == 3)
        agent_progress = campaign_motion_progress(g_campaign_conspiracy_phase_frame);
    const float agent1_x = campaign_lerp(-200.0f, 500.0f, agent_progress);
    const float agent2_x = campaign_lerp(2100.0f, 1400.0f, agent_progress);
    campaign_draw_conspiracy_actor("nb_char_agent", agent1_x, 350.0f, 0.75f);
    campaign_draw_conspiracy_actor("nb_char_agent", agent2_x, 350.0f, 0.75f);

    if (phase >= 1 && phase < 5) {
        const float offset_x = top_sx(930.0f) - CAMPAIGN_ANCHOR_X;
        const float offset_y = top_sy(400.0f) - CAMPAIGN_ANCHOR_Y;
        const float afton_seconds = (float)(campaign_frame() -
            g_campaign_conspiracy_start_frame) / 60.0f;
        const float afton_body_scale =
            campaign_actor_scale(afton_seconds, false, false);
        const float afton_head_scale =
            campaign_actor_scale(afton_seconds, false, true);
        campaign_actor_draw_part(tex_get("nb_actor_afton_body"), true,
            afton_body_scale, offset_x, offset_y);
        campaign_actor_draw_part(tex_get("nb_actor_afton_head"), false,
            afton_head_scale, offset_x, offset_y);
        /* Afton (indice 14) en Conspiracion: boca Stop entre las capas
         * traseras y delanteras de la cabeza, como el arbol original. */
        const int afton_tracks = g_campaign_mouth_track_count[14];
        for (int i = 0; i < afton_tracks; i++) {
            char afton_mouth[64];
            snprintf(afton_mouth, sizeof(afton_mouth),
                     "nb_actor_afton_mouth_g%d_stop", i);
            campaign_actor_draw_part(tex_get(afton_mouth), false,
                afton_head_scale, offset_x, offset_y);
        }
        campaign_actor_draw_part(tex_get("nb_actor_afton_head_front"), false,
            afton_head_scale, offset_x, offset_y);

        /* PointLight2D is composited as its original radial sprite on 3DS. */
        draw_tex_a(tex_get("c_conspiracy_light"),
            top_sx(953.0f) - top_sw(421.0f * 5.0f) * 0.5f,
            top_sy(785.0f) - top_sh(396.0f * 5.0f) * 0.5f,
            top_sw(421.0f * 5.0f), top_sh(396.0f * 5.0f), 1.0f);

        /* Bag is above the light and has light_mask=0 in the original scene. */
        draw_tex(tex_get("c_conspiracy_bag"),
            top_sx(951.0f) - top_sw(2049.6f) * 0.5f,
            top_sy(581.0f) - top_sh(1024.0f) * 0.5f,
            top_sw(2049.6f), top_sh(1024.0f));
    }

    if (phase == 0 || phase >= 5)
        draw_rect(0.0f, 0.0f, TOP_W, TOP_H, COL_BLACK);
}

static void campaign_draw_conspiracy_bottom(void) {
    draw_rect(0.0f, 0.0f, BOT_W, BOT_H, COL_BLACK);
    if (g_campaign_conspiracy_phase != 2 ||
        g_campaign_dialog_index >= g_campaign_dialog_count) return;

    const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
    campaign_draw_dialog_box(line, campaign_dialog_visible_count(line),
                             g_campaign_dialog_start_frame, true);
}

static void campaign_draw_animated_neighbor(const CampaignVisitor *visitor) {
    static const char *special_names[] = {
        "chester", "masked", "spy", "agent", "doppelganger"
    };
    if (visitor->is_special) {
        if (visitor->special_id == 20) {
            if (!g_campaign_actor_clock_valid ||
                g_campaign_actor_clock_day != g_campaign_day ||
                g_campaign_actor_clock_visitor != g_visitor_index) {
                g_campaign_actor_clock_valid = true;
                g_campaign_actor_clock_day = g_campaign_day;
                g_campaign_actor_clock_visitor = g_visitor_index;
                g_campaign_actor_start_frame = campaign_frame();
                campaign_actor_release_textures();
            }

            bool talking = false;
            if ((g_campaign_chester_state == CAMP_CHESTER_QUESTION ||
                 g_campaign_chester_state == CAMP_CHESTER_FEEDBACK ||
                 g_campaign_chester_state == CAMP_CHESTER_WIN_TEXT ||
                 g_campaign_chester_state == CAMP_CHESTER_BADGE_TEXT ||
                 g_campaign_chester_state == CAMP_CHESTER_NO_TEXT) &&
                g_campaign_dialog_count > 0 &&
                g_campaign_dialog_index < g_campaign_dialog_count) {
                const char *line =
                    g_campaign_dialog_lines[g_campaign_dialog_index];
                talking = campaign_dialog_visible_count(line) <
                          campaign_dialog_character_count(line);
            }
            const u32 talking_start = talking
                ? g_campaign_dialog_start_frame : g_campaign_actor_start_frame;
            const float seconds = (float)(campaign_frame() - talking_start) / 60.0f;
            const bool walking = g_campaign_actor_motion == CAMP_ACTOR_ARRIVING ||
                                 g_campaign_actor_motion == CAMP_ACTOR_DEPARTING;
            float body_y = 0.0f, head_y = 0.0f;
            if (walking)
                campaign_actor_walking_offsets(
                    (float)(campaign_frame() - g_campaign_motion_start_frame) / 60.0f,
                    &body_y, &head_y);
            const float offset_x = campaign_actor_shift_x();
            const float body_scale = walking ? 1.0f
                : campaign_actor_scale(seconds, talking, false);
            const float head_scale = walking ? 1.0f
                : campaign_actor_scale(seconds, talking, true);

            char mouth_name[64];
            if (talking) {
                const u32 talk_frames = campaign_frame() - g_campaign_dialog_start_frame;
                const int frame = (int)((talk_frames * 12u / 60u) % 5u);
                snprintf(mouth_name, sizeof(mouth_name),
                         "nb_actor_chester_mouth_talk_%02d", frame);
            } else {
                snprintf(mouth_name, sizeof(mouth_name),
                         "nb_actor_chester_mouth");
            }
            if (strcmp("nb_actor_chester_body", g_campaign_actor_body_tex) != 0 ||
                strcmp("nb_actor_chester_head", g_campaign_actor_head_tex) != 0) {
                campaign_actor_release_textures();
                snprintf(g_campaign_actor_body_tex,
                         sizeof(g_campaign_actor_body_tex),
                         "nb_actor_chester_body");
                snprintf(g_campaign_actor_head_tex,
                         sizeof(g_campaign_actor_head_tex),
                         "nb_actor_chester_head");
            }
            if (strcmp(mouth_name, g_campaign_actor_mouth_tex) != 0) {
                tex_release(g_campaign_actor_mouth_tex);
                snprintf(g_campaign_actor_mouth_tex,
                         sizeof(g_campaign_actor_mouth_tex), "%s", mouth_name);
            }
            campaign_actor_draw_part(tex_get(g_campaign_actor_body_tex), true,
                                     body_scale, offset_x, body_y);
            campaign_actor_draw_part(tex_get(g_campaign_actor_head_tex), false,
                                     head_scale, offset_x, head_y);
            campaign_actor_draw_part(tex_get(g_campaign_actor_mouth_tex), false,
                                     head_scale, offset_x, head_y);
            return;
        }
        if (visitor->special_id == 21 || visitor->special_id == 22 ||
            visitor->special_id == 23 || visitor->special_id == 24) {
            const bool walking = g_campaign_actor_motion == CAMP_ACTOR_ARRIVING ||
                                 g_campaign_actor_motion == CAMP_ACTOR_DEPARTING;
            const char *line = g_campaign_dialog_index < g_campaign_dialog_count
                ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
            const bool line_is_talking = g_campaign_dialog_count > 0 &&
                g_campaign_dialog_index < g_campaign_dialog_count &&
                campaign_dialog_visible_count(line) <
                campaign_dialog_character_count(line);
            const bool agent_talking = visitor->special_id == 23 &&
                ((g_campaign_result == 8 && g_campaign_jail_phase == 1) ||
                 g_campaign_3312_dialog_active) && line_is_talking;
            const bool doppel_talking = visitor->special_id == 24 &&
                g_campaign_result == 9 && g_campaign_death_phase == 1 &&
                line_is_talking;
            const u32 animation_start = (agent_talking || doppel_talking)
                ? g_campaign_dialog_start_frame
                : (walking ? g_campaign_motion_start_frame
                           : g_campaign_actor_start_frame);
            if (visitor->special_id == 23) {
                campaign_draw_agent_layers(campaign_actor_shift_x(),
                    agent_talking, walking, animation_start);
            } else {
                campaign_draw_special_layers(visitor->special_id,
                    campaign_actor_shift_x(), doppel_talking, walking,
                    animation_start);
            }
            return;
        }
        g_campaign_actor_clock_valid = false;
        campaign_actor_release_textures();
        int idx = visitor->special_id - 20;
        char texture[48];
        snprintf(texture, sizeof(texture), "nb_char_%s",
                 idx >= 0 && idx < 5 ? special_names[idx] : "chester");
        draw_tex(tex_get(texture), campaign_actor_shift_x(), 0.0f,
                 427.0f, 240.0f);
        return;
    }

    if (!g_campaign_actor_clock_valid ||
        g_campaign_actor_clock_day != g_campaign_day ||
        g_campaign_actor_clock_visitor != g_visitor_index) {
        g_campaign_actor_clock_valid = true;
        g_campaign_actor_clock_day = g_campaign_day;
        g_campaign_actor_clock_visitor = g_visitor_index;
        g_campaign_actor_start_frame = campaign_frame();
        g_campaign_actor_talk_start_frame = campaign_frame();
        g_campaign_actor_talking_last = false;
        campaign_actor_release_textures();
    }

    char suffix[40] = "";
    if (visitor->issue == CAMP_APPEARANCE) {
        snprintf(suffix, sizeof(suffix), visitor->appearance_hard
                 ? "_doppel_hard_%02u" : "_doppel_soft_%02u",
                 (unsigned)visitor->appearance_variant);
    } else if (visitor->issue == CAMP_WANTED) {
        snprintf(suffix, sizeof(suffix), "_wanted_%02d_%02u",
                 visitor->wanted_poster,
                 (unsigned)visitor->appearance_variant);
    }
    const char *cname = g_campaign_character_names[visitor->neighbor];
    const char *head_suffix = visitor->is_revealed ? "_reveal" : suffix;
    char body_name[80], head_name[80], head_front_name[80];
    char head_mid_name[80] = "";
    char head_behind_name[80] = "", body_front_name[80] = "";
    const bool has_behind = g_campaign_head_behind[visitor->neighbor] != 0;
    const bool has_body_front = g_campaign_body_front[visitor->neighbor] != 0;
    snprintf(body_name, sizeof(body_name), "nb_actor_%s%s_body",
             cname, suffix);
    snprintf(head_name, sizeof(head_name), "nb_actor_%s%s_head",
             cname, head_suffix);
    snprintf(head_front_name, sizeof(head_front_name),
             "nb_actor_%s%s_head_front", cname, head_suffix);
    const bool has_mid = g_campaign_head_mid[visitor->neighbor] != 0;
    if (has_mid)
        snprintf(head_mid_name, sizeof(head_mid_name),
                 "nb_actor_%s%s_head_mid", cname, head_suffix);
    if (has_behind)
        snprintf(head_behind_name, sizeof(head_behind_name),
                 "nb_actor_%s%s_head_behind", cname, head_suffix);
    if (has_body_front)
        snprintf(body_front_name, sizeof(body_front_name),
                 "nb_actor_%s%s_body_front", cname, suffix);
    if (strcmp(body_name, g_campaign_actor_body_tex) != 0 ||
        strcmp(head_name, g_campaign_actor_head_tex) != 0 ||
        strcmp(head_front_name, g_campaign_actor_head_front_tex) != 0 ||
        strcmp(head_mid_name, g_campaign_actor_head_mid_tex) != 0 ||
        strcmp(head_behind_name, g_campaign_actor_head_behind_tex) != 0 ||
        strcmp(body_front_name, g_campaign_actor_body_front_tex) != 0) {
        campaign_actor_release_textures();
        snprintf(g_campaign_actor_body_tex, sizeof(g_campaign_actor_body_tex),
                 "%s", body_name);
        snprintf(g_campaign_actor_head_tex, sizeof(g_campaign_actor_head_tex),
                 "%s", head_name);
        snprintf(g_campaign_actor_head_front_tex,
                 sizeof(g_campaign_actor_head_front_tex), "%s",
                 head_front_name);
        if (has_mid)
            snprintf(g_campaign_actor_head_mid_tex,
                     sizeof(g_campaign_actor_head_mid_tex), "%s",
                     head_mid_name);
        if (has_behind)
            snprintf(g_campaign_actor_head_behind_tex,
                     sizeof(g_campaign_actor_head_behind_tex), "%s",
                     head_behind_name);
        if (has_body_front)
            snprintf(g_campaign_actor_body_front_tex,
                     sizeof(g_campaign_actor_body_front_tex), "%s",
                     body_front_name);
    }

    bool talking = false;
    if ((g_campaign_question >= 0 || g_campaign_greeting_active ||
         g_campaign_response_active ||
         g_campaign_chester_state == CAMP_CHESTER_QUESTION ||
         g_campaign_chester_state == CAMP_CHESTER_FEEDBACK ||
         g_campaign_chester_state == CAMP_CHESTER_WIN_TEXT ||
         g_campaign_chester_state == CAMP_CHESTER_BADGE_TEXT ||
         g_campaign_chester_state == CAMP_CHESTER_NO_TEXT) &&
        g_campaign_dialog_count > 0 &&
        g_campaign_dialog_index < g_campaign_dialog_count) {
        const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
        talking = campaign_dialog_visible_count(line) <
                  campaign_dialog_character_count(line);
    }
    if (talking != g_campaign_actor_talking_last) {
        g_campaign_actor_talking_last = talking;
        if (talking) g_campaign_actor_talk_start_frame = campaign_frame();
        else g_campaign_actor_start_frame = campaign_frame();
    }
    const u32 motion_start = talking ? g_campaign_actor_talk_start_frame
                                     : g_campaign_actor_start_frame;
    const float seconds = (float)(campaign_frame() - motion_start) / 60.0f;
    const bool walking = g_campaign_actor_motion == CAMP_ACTOR_ARRIVING ||
                         g_campaign_actor_motion == CAMP_ACTOR_DEPARTING;
    float body_y = 0.0f, head_y = 0.0f;
    if (walking)
        campaign_actor_walking_offsets(
            (float)(campaign_frame() - g_campaign_motion_start_frame) / 60.0f,
            &body_y, &head_y);
    const float offset_x = campaign_actor_shift_x();
    const float body_scale = walking ? 1.0f
        : campaign_actor_scale(seconds, talking, false);
    const float head_scale = walking ? 1.0f
        : campaign_actor_scale(seconds, talking, true);
    if (has_behind)
        campaign_actor_draw_part(tex_get(g_campaign_actor_head_behind_tex),
                                 false, head_scale, offset_x, head_y);
    campaign_actor_draw_part(tex_get(g_campaign_actor_body_tex), true,
                             body_scale, offset_x, body_y);
    campaign_actor_draw_part(tex_get(g_campaign_actor_head_tex), false,
                             head_scale, offset_x, head_y);
    /* Arbol original de la cabeza: capas traseras (head) -> boca Stop/Talk
     * (AnimatedSprite2D hija de Head) -> capas intermedias (Francis) ->
     * bigote animado (Alf) -> capas delanteras (head_front). */
    const int tracks = g_campaign_mouth_track_count[visitor->neighbor];
    const u32 talk_frames = campaign_frame() - g_campaign_dialog_start_frame;
    for (int i = 0; i < tracks; i++) {
        char mouth_name[96];
        if (talking) {
            const float fps = g_campaign_mouth_track_fps[visitor->neighbor][i];
            const int period =
                g_campaign_mouth_track_period[visitor->neighbor][i];
            if (fps <= 0.0f || period <= 0) continue;
            const int frame =
                (int)((float)talk_frames * fps / 60.0f) % period;
            snprintf(mouth_name, sizeof(mouth_name),
                     "nb_actor_%s%s_mouth_g%d_talk_%02d",
                     cname, head_suffix, i, frame);
        } else {
            snprintf(mouth_name, sizeof(mouth_name),
                     "nb_actor_%s%s_mouth_g%d_stop",
                     cname, head_suffix, i);
        }
        if (strcmp(mouth_name, g_campaign_actor_mouth_track_tex[i]) != 0) {
            tex_release(g_campaign_actor_mouth_track_tex[i]);
            snprintf(g_campaign_actor_mouth_track_tex[i],
                     sizeof(g_campaign_actor_mouth_track_tex[i]),
                     "%s", mouth_name);
        }
        campaign_actor_draw_part(tex_get(g_campaign_actor_mouth_track_tex[i]),
                                 false, head_scale, offset_x, head_y);
        if (has_mid && i == 0 && tracks > 1)
            campaign_actor_draw_part(tex_get(g_campaign_actor_head_mid_tex),
                                     false, head_scale, offset_x, head_y);
    }
    for (int i = tracks; i < CAMPAIGN_MOUTH_MAX_TRACKS; i++) {
        tex_release(g_campaign_actor_mouth_track_tex[i]);
        g_campaign_actor_mouth_track_tex[i][0] = '\0';
    }
    if (visitor->neighbor == 18) {
        char mustache_name[96];
        snprintf(mustache_name, sizeof(mustache_name),
                 "nb_actor_alf%s_mustache", head_suffix);
        if (strcmp(mustache_name, g_campaign_actor_mustache_tex) != 0) {
            tex_release(g_campaign_actor_mustache_tex);
            snprintf(g_campaign_actor_mustache_tex,
                     sizeof(g_campaign_actor_mustache_tex),
                     "%s", mustache_name);
        }
        const float mustache_seconds =
            (float)(campaign_frame() - motion_start) / 60.0f;
        campaign_actor_draw_nested_part(
            tex_get(g_campaign_actor_mustache_tex), head_scale,
            campaign_alf_mustache_scale(mustache_seconds, talking),
            CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y,
            CAMPAIGN_ANCHOR_X, CAMPAIGN_ANCHOR_Y + 357.0f / 6.0f,
            1.0f, offset_x, head_y);
    }
    campaign_actor_draw_part(tex_get(g_campaign_actor_head_front_tex),
                             false, head_scale, offset_x, head_y);
    campaign_motion_draw(g_campaign_actor_head_tex, head_scale,
                         offset_x, head_y);
    /* Capas de cuerpo con z_index positivo (p.ej. Robertsky Body z=1):
     * Godot las dibuja delante de toda la cabeza, con la animacion del cuerpo. */
    if (has_body_front)
        campaign_actor_draw_part(tex_get(g_campaign_actor_body_front_tex),
                                 true, body_scale, offset_x, body_y);
}

static CampaignNews campaign_newspaper_for_day(void) {
    static const char *const cipher =
        "OWNOIO OOIONNOIO OTTONOONOOTIOIWOTWOIT OIIONOONN OOWONN "
        "OOIOIIOWOONOOTW OIWOII OINOIO OIWONW OIWOTW OINOIWONW "
        "OINONOOTNOIO OOIOTWOOW IOOONOOWI OOIONNOIO OWOOINOIO "
        "OOWONOONOONNOTNOOIOTW OONOOIOTTOTT OWIONW - 1111";
    static const CampaignNews daily[9] = {
        {"Monday_7_Text", "c_news_photo_01", "Title_Main_New_Monday_7",
         "Main_New_Monday_7", "Event_New_Monday_7"},
        {"Tuesday_8", "c_news_photo_02", "Title_Main_New_Tuesday_8",
         "Main_New_Tuesday_8", "Event_New_Tuesday_8"},
        {"Wednesday_9", "c_news_photo_03", "Title_Main_New_Wednesday_9",
         "Main_New_Wednesday_9", "Event_New_Wednesday_9"},
        {"Thursday_10", "c_news_photo_04", "Title_Main_New_Thursday_10",
         "Main_New_Thursday_10", "Event_New_Thursday_10"},
        {"Friday_11", "c_news_photo_05", "Title_Main_New_Friday_11",
         cipher, "Event_New_Friday_11"},
        {"Saturday_12", "c_news_photo_06", "Title_Main_New_Saturday_12",
         "Main_New_Saturday_12", "Event_New_Saturday_12"},
        {"Sunday_13", "c_news_photo_07", "Title_Main_New_Sunday_13",
         "Main_New_Sunday_13", "Event_New_Sunday_13"},
        {"Monday_14_Text", "c_news_photo_08", "Title_Main_New_Monday_14",
         "Main_New_Monday_14", "Event_New_Monday_14"},
        {"Tuesday_15", "c_news_photo_09", "Title_Main_New_Tuesday_15",
         "Main_New_Tuesday_15", "Event_New_Tuesday_15"}
    };
    if (g_campaign_day >= 10) {
        CampaignNews final_day = {
            "Wednesday_16", campaign_alive_count() == NEIGHBOR_COUNT
                ? "c_news_photo_10" : "c_news_photo_11",
            "Title_Main_New_Wednesday_16", "Main_New_Wednesday_16",
            campaign_alive_count() == NEIGHBOR_COUNT
                ? "Event_New_Wednesday_16_Good" : "Event_New_Wednesday_16_Bad"
        };
        return final_day;
    }
    int day = g_campaign_day;
    if (day < 1 || day > 9) day = 1;
    return daily[day - 1];
}

/* Escala maxima que hace caber la tinta real de una etiqueta dentro de un
 * relleno. El contorno solo limita en horizontal (en vertical puede invadir
 * el borde, como en el Text_Button original). */
static float campaign_fit_text_scale(Font *font, const char *text,
                                     float fill_w, float fill_h,
                                     float margin_x, float margin_y,
                                     float outline_ext, float max_scale) {
    if (!font || !text) return 0.0f;
    TextMetrics m;
    text_measure(font, text, 1.0f, &m);
    if (!m.has_ink) return max_scale;
    const float ink_w = m.x1 - m.x0;
    const float ink_h = m.y1 - m.y0;
    if (ink_w <= 0.0f || ink_h <= 0.0f) return max_scale;
    const float fit_w = (fill_w - 2.0f * (margin_x + outline_ext)) / ink_w;
    const float fit_h = (fill_h - 2.0f * margin_y) / ink_h;
    float fit = fit_w < fit_h ? fit_w : fit_h;
    if (fit > max_scale) fit = max_scale;
    return fit > 0.0f ? fit : 0.0f;
}

/* Dibuja una etiqueta de una linea centrando su tinta (no solo el avance)
 * en (cx, cy), con contorno opcional de 8 direcciones. */
static float campaign_draw_fitted_label(Font *font, const char *text,
        float cx, float cy, float fill_w, float fill_h,
        float margin_x, float margin_y, float outline, float max_scale,
        u32 fill_color, u32 outline_color) {
    if (!font || !text) return 0.0f;
    const float outline_ext = fminf(outline * 0.70710678f, 1.0f);
    const float scale = campaign_fit_text_scale(font, text, fill_w, fill_h,
        margin_x, margin_y, outline_ext, max_scale);
    if (scale <= 0.0f) return 0.0f;
    TextMetrics m;
    text_measure(font, text, scale, &m);
    const float ox = cx - (m.x0 + m.x1) * 0.5f;
    const float oy = cy - (m.y0 + m.y1) * 0.5f;
    if (outline > 0.0f) {
        for (int dx = -1; dx <= 1; dx++) {
            for (int dy = -1; dy <= 1; dy++) {
                if (dx == 0 && dy == 0) continue;
                text_draw(font, text,
                          ox + (float)dx * outline_ext,
                          oy + (float)dy * outline_ext,
                          outline_color, scale);
            }
        }
    }
    text_draw(font, text, ox, oy, fill_color, scale);
    return scale;
}

static void campaign_draw_rounded_rect(float x, float y, float w, float h,
                                       float radius, u32 color) {
    if (radius <= 0.0f) {
        draw_rect(x, y, w, h, color);
        return;
    }
    if (radius > w * 0.5f) radius = w * 0.5f;
    if (radius > h * 0.5f) radius = h * 0.5f;
    draw_rect(x + radius, y, w - radius * 2.0f, h, color);
    draw_rect(x, y + radius, w, h - radius * 2.0f, color);
    C2D_DrawCircleSolid(x + radius, y + radius, 0.0f, radius, color);
    C2D_DrawCircleSolid(x + w - radius, y + radius, 0.0f, radius, color);
    C2D_DrawCircleSolid(x + radius, y + h - radius, 0.0f, radius, color);
    C2D_DrawCircleSolid(x + w - radius, y + h - radius, 0.0f, radius, color);
}

/* Boton morado de la pausa (Text_Button.tscn: borde 5, radio 10 y sombra 3
 * escalados por 300/938) y de la confirmacion de salida. */
static void campaign_draw_pause_button(Rect r, const char *label,
        const char *font_name, float max_scale, float outline,
        float border_width, float corner_radius, float shadow_offset,
        bool hover) {
    const u32 background = hover ? C2D_Color32(158, 51, 94, 160)
                                 : C2D_Color32(102, 28, 58, 195);
    const u32 border = C2D_Color32(33, 5, 25, 255);
    const u32 shadow = C2D_Color32(0, 0, 0, 94);
    campaign_draw_rounded_rect(r.x + shadow_offset, r.y + shadow_offset,
        r.w, r.h, corner_radius, shadow);
    campaign_draw_rounded_rect(r.x, r.y, r.w, r.h, corner_radius, border);
    campaign_draw_rounded_rect(r.x + border_width, r.y + border_width,
        r.w - border_width * 2.0f, r.h - border_width * 2.0f,
        fmaxf(0.0f, corner_radius - border_width), background);
    campaign_draw_fitted_label(font_get(font_name), label,
        r.x + r.w * 0.5f, r.y + r.h * 0.5f,
        r.w - border_width * 2.0f, r.h - border_width * 2.0f,
        3.0f, 1.5f, outline, max_scale,
        C2D_Color32(255, 255, 255, 255), C2D_Color32(0, 0, 0, 255));
}

static void campaign_draw_flat_button(float x, float y, float w, float h,
                                      const char *text, float font_scale,
                                      float border_width, float corner_radius,
                                      float shadow_offset, float text_outline) {
    const u32 background = C2D_Color32(102, 28, 58, 195);
    const u32 border = C2D_Color32(33, 5, 25, 255);
    const u32 shadow = C2D_Color32(0, 0, 0, 94);
    campaign_draw_rounded_rect(x + shadow_offset, y + shadow_offset, w, h,
                               corner_radius, shadow);
    campaign_draw_rounded_rect(x, y, w, h, corner_radius, border);
    campaign_draw_rounded_rect(x + border_width, y + border_width,
        w - border_width * 2.0f, h - border_width * 2.0f,
        fmaxf(0.0f, corner_radius - border_width), background);
    Font *font = font_get("funny");
    if (!font || !text) return;
    const float max_width = fmaxf(1.0f, w - 12.0f);
    float text_height = text_wrap_height(font, text, max_width, 0.0f,
                                         font_scale);
    if (text_height > h - 4.0f) text_height = h - 4.0f;
    const float text_y = y + (h - text_height) * 0.5f;
    /* Mas de 1 px de contorno emborrona las letras a esta resolucion. */
    const float outline = fminf(fmaxf(0.0f, text_outline), 1.0f);
    text_draw_wrap(font, text, x + 6.0f - outline, text_y, max_width,
                   0.0f, C2D_Color32(0, 0, 0, 255), 1, font_scale);
    text_draw_wrap(font, text, x + 6.0f + outline, text_y, max_width,
                   0.0f, C2D_Color32(0, 0, 0, 255), 1, font_scale);
    text_draw_wrap(font, text, x + 6.0f, text_y - outline, max_width,
                   0.0f, C2D_Color32(0, 0, 0, 255), 1, font_scale);
    text_draw_wrap(font, text, x + 6.0f, text_y + outline, max_width,
                   0.0f, C2D_Color32(0, 0, 0, 255), 1, font_scale);
    text_draw_wrap(font, text, x + 6.0f - outline * 0.7071f,
                   text_y - outline * 0.7071f, max_width, 0.0f,
                   C2D_Color32(0, 0, 0, 255), 1, font_scale);
    text_draw_wrap(font, text, x + 6.0f + outline * 0.7071f,
                   text_y - outline * 0.7071f, max_width, 0.0f,
                   C2D_Color32(0, 0, 0, 255), 1, font_scale);
    text_draw_wrap(font, text, x + 6.0f - outline * 0.7071f,
                   text_y + outline * 0.7071f, max_width, 0.0f,
                   C2D_Color32(0, 0, 0, 255), 1, font_scale);
    text_draw_wrap(font, text, x + 6.0f + outline * 0.7071f,
                   text_y + outline * 0.7071f, max_width, 0.0f,
                   C2D_Color32(0, 0, 0, 255), 1, font_scale);
    text_draw_wrap(font, text, x + 6.0f, text_y, max_width,
                   0.0f, C2D_Color32(255, 255, 255, 255), 1, font_scale);
}

/* Texto del periodico: baja de tamano solo si no cabe, nunca de ~10 px. */
static void campaign_news_text(const char *font_name, const char *text,
        float x, float y, float w, float h, float scale, int align) {
    Font *font = font_get(font_name);
    if (!font || !text || !text[0]) return;
    const float min_scale = scale * 0.83f;
    while (scale > min_scale &&
           text_wrap_height(font, text, w, 0.0f, scale) > h)
        scale -= 0.03f;
    text_draw_wrap(font, text, x, y, w, 0.0f, COL_TEXT, align, scale);
}

/* End_Screen.tscn en 400x240: el periodico a pantalla completa y repartido
 * en dos paginas; la hoja de datos pasa a la pantalla inferior. */
static void campaign_draw_end_screen_top(void) {
    const CampaignNews news = campaign_newspaper_for_day();
    const u32 paper = C2D_Color32(226, 224, 216, 255);
    const u32 rule = C2D_Color32(40, 34, 34, 255);
    draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, paper);

    if (g_campaign_result == 4 ||
        (g_campaign_result == 2 && g_campaign_was_killed)) {
        draw_tex_a(tex_get("c_end_blood"), 250.0f, 140.0f, 200.0f, 150.0f, 0.45f);
        draw_tex_a(tex_get("c_end_blood"), -60.0f, -40.0f, 160.0f, 120.0f, 0.45f);
    }

    Font *title = font_get("title");
    if (title)
        text_draw_center(title, "THE CHISMOSO", TOP_W * 0.5f, 1.0f, rule, 1.0f);
    draw_rect(8.0f, 30.0f, 384.0f, 2.0f, rule);
    campaign_news_text("small", tr(news.date), 8.0f, 33.0f, 300.0f, 16.0f,
                       1.0f, 0);
    char page[16];
    snprintf(page, sizeof(page), "%d/2", g_campaign_news_page + 1);
    campaign_news_text("small", page, 362.0f, 33.0f, 30.0f, 16.0f, 1.0f, 0);
    draw_rect(8.0f, 49.0f, 384.0f, 1.0f, rule);

    if (g_campaign_news_page == 0) {
        draw_tex(tex_get(news.photo), 8.0f, 54.0f, 60.0f, 76.0f);
        campaign_news_text("body", tr(news.title), 78.0f, 60.0f, 314.0f,
                           72.0f, 1.0f, 1);
        campaign_news_text("small",
            g_campaign_day == 5 ? news.body : tr(news.body),
            8.0f, 136.0f, 384.0f, 102.0f, 1.0f, 1);
        return;
    }

    char photo[48] = "c_photo_no_frame";
    if (g_campaign_missing_count > 0)
        campaign_photo_name(g_campaign_missing[0], photo, sizeof(photo));
    campaign_news_text("small", tr("Missing_People_Text"), 6.0f, 54.0f,
                       120.0f, 30.0f, 1.0f, 1);
    draw_tex(tex_get(photo), 36.0f, 86.0f, 60.0f, 76.0f);
    char missing[320] = "";
    if (g_campaign_missing_count == 0) {
        snprintf(missing, sizeof(missing), "%s", tr("Nobody_Is_Missing"));
    } else {
        size_t used = 0;
        for (int i = 0; i < g_campaign_missing_count &&
             used + 1 < sizeof(missing); i++) {
            const NeighborRec *resident = &g_neighbors[g_campaign_missing[i]];
            const int wrote = snprintf(missing + used, sizeof(missing) - used,
                "%s %s\n", resident->name, resident->last_name);
            if (wrote < 0) break;
            used += (size_t)wrote;
        }
    }
    campaign_news_text("small", missing, 6.0f, 166.0f, 120.0f, 72.0f, 0.9f, 1);
    draw_rect(132.0f, 54.0f, 1.0f, 180.0f, rule);
    campaign_news_text("small", tr(news.event), 140.0f, 56.0f, 252.0f,
                       180.0f, 1.0f, 1);
}

/* Hoja "Datos de la Campaña" en la pantalla inferior. */
static void campaign_draw_end_stats(void) {
    Font *font = font_get("small");
    if (!font) return;
    draw_rect(0.0f, 0.0f, (float)BOT_W, 130.0f, C2D_Color32(206, 222, 224, 255));
    text_draw(font_get("body"), L("Datos de la Campaña", "Campaign Data"),
              12.0f, 7.0f, COL_TEXT, 1.0f);
    const Rect r = campaign_news_page_rect();
    char label[40];
    snprintf(label, sizeof(label), "%s %d/2", L("Diario L/R", "News L/R"),
             g_campaign_news_page + 1);
    campaign_draw_flat_button(r.x, r.y, r.w, r.h, label, 0.62f, 1.5f, 2.0f,
                              1.0f, 1.0f);
    static const char *const stat_keys[6] = {
        "Days_Completed_Text", "Neighbors_Alive_Text", "Doppels_Captured_Text",
        "Doppels_That_Got_In_Text", "Entries_Denied_Text", "Neighbors_Killed_Text"
    };
    const int values[6] = { g_campaign_days_completed, campaign_alive_count(),
        g_campaign_doppels_captured, g_campaign_doppels_entered,
        g_campaign_entries_denied, g_campaign_neighbors_killed };
    for (int i = 0; i < 6; i++) {
        const float y = 33.0f + (float)i * 16.0f;
        text_draw(font, tr(stat_keys[i]), 12.0f, y, COL_TEXT, 1.0f);
        char value[16];
        snprintf(value, sizeof(value), "%d", values[i]);
        text_draw_right(font, value, 306.0f, y, COL_TEXT, 1.0f);
    }
}

static void campaign_draw_office_phone(void) {
    /* office.tscn: Office.Sprite2D scale=0.334; its Phone child uses
     * scale=2.99401 and each centered layer scale=0.334. The net sprite
     * scale is 0.334 at source center (337,968). */
    const float phone_w = 2018.0f * 0.334f;
    const float phone_h = 1040.0f * 0.334f;
    const float phone_x = top_sx(337.0f) - top_sw(phone_w) * 0.5f;
    const float phone_y = top_sy(968.0f) - top_sh(phone_h) * 0.5f;
    draw_tex(tex_get("c_off_phone_holder"), phone_x, phone_y,
             top_sw(phone_w), top_sh(phone_h));
    /* office.gd hides only Phone/Top while the handset is picked up. */
    if (g_campaign_phone_state == CAMP_PHONE_CLOSED)
        draw_tex(tex_get("c_off_phone_top"), phone_x, phone_y,
                 top_sw(phone_w), top_sh(phone_h));
    draw_tex(tex_get("c_off_phone_base"), phone_x, phone_y,
             top_sw(phone_w), top_sh(phone_h));

    /* Buttons/Phone: top-level Control scale=0.334, rect
     * (1131.7366,2631.7366)-(1608.7366,3089.7366). */
    const float button_scale = 0.334f;
    draw_tex(tex_get("c_off_phone_button"),
             top_sx(1131.7366f * button_scale),
             top_sy(2631.7366f * button_scale),
             top_sw(477.0f * button_scale),
             top_sh(458.0f * button_scale));
}

static void campaign_draw_jail_top(void) {
    draw_office_top("bg_office", false);
    if (g_visitor_index < g_visitor_count)
        campaign_draw_animated_neighbor(&g_visitors[g_visitor_index]);
    draw_tex(tex_get("office_frame"), COVER_OFFX, 0.0f,
             SCENE_W * COVER_SCALE, SCENE_H * COVER_SCALE);
    campaign_draw_office_phone();

    if (g_campaign_jail_phase >= 2 && g_campaign_jail_phase <= 3) {
        float y = 176.0f;
        if (g_campaign_jail_phase == 2) {
            float t = (float)(campaign_frame() - g_campaign_jail_phase_frame) / 54.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            const float eased = 0.5f - 0.5f * cosf(t * 3.14159265359f);
            y = campaign_lerp(1100.0f, 176.0f, eased);
        }
        /* Doppel_Hands.tscn: source rect 3475x2253 at scale 0.4,
         * from y=1100 to y=176 over the script's 0.9-second tween. */
        draw_tex(tex_get("c_jail_hands"), top_sx(274.0f), top_sy(y),
                 top_sw(3475.0f * 0.4f), top_sh(2253.0f * 0.4f));
    } else if (g_campaign_jail_phase >= 4) {
        draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H,
                  C2D_Color32(0, 0, 0, 255));
    }
}

static void campaign_draw_death_top(void) {
    draw_office_top("bg_office", false);
    if (g_visitor_index < g_visitor_count)
        campaign_draw_animated_neighbor(&g_visitors[g_visitor_index]);
    draw_tex(tex_get("office_frame"), COVER_OFFX, 0.0f,
             SCENE_W * COVER_SCALE, SCENE_H * COVER_SCALE);
    campaign_draw_office_phone();

    if (g_campaign_death_phase >= 2 && g_campaign_death_phase <= 4) {
        float move = 1.0f;
        float hand_scale = 0.4f;
        if (g_campaign_death_phase == 2) {
            float t = (float)(campaign_frame() - g_campaign_death_phase_frame) / 54.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            move = 0.5f - 0.5f * cosf(t * 3.14159265359f);
        } else if (g_campaign_death_phase == 4) {
            float t = (float)(campaign_frame() - g_campaign_death_phase_frame) / 6.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            /* Godot tween scales from 0.4 to 1.0; ease the normalized time. */
            hand_scale = campaign_lerp(0.4f, 1.0f,
                0.5f - 0.5f * cosf(t * 3.14159265359f));
        }

        const float lx = campaign_lerp(-1621.0f, -761.0f, move);
        const float ly = campaign_lerp(322.0f, -589.0f, move);
        const float lpx = lx + (1.0f - hand_scale) * 1158.0f;
        const float lpy = ly + (1.0f - hand_scale) * 1258.0f;
        draw_tex(tex_get("c_death_left_hand"), top_sx(lpx), top_sy(lpy),
                 top_sw(2317.0f * hand_scale),
                 top_sh(2517.0f * hand_scale));

        const float rx = campaign_lerp(1212.0f, 356.0f, move);
        const float ry = campaign_lerp(322.0f, -610.0f, move);
        const float rpx = rx + (1.0f - hand_scale) * 1185.0f;
        const float rpy = ry + (1.0f - hand_scale) * 1264.0f;
        draw_tex(tex_get("c_death_right_hand"), top_sx(rpx), top_sy(rpy),
                 top_sw(2370.0f * hand_scale),
                 top_sh(2529.0f * hand_scale));
    } else if (g_campaign_death_phase >= 5) {
        draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H,
                  C2D_Color32(0, 0, 0, 255));
    }
}

static bool campaign_chester_ufo_active(void) {
    return g_campaign_chester_state >= CAMP_CHESTER_UFO_WAIT &&
           g_campaign_chester_state <= CAMP_CHESTER_UFO_BLACK;
}

static void campaign_draw_chester_ufo_top(void) {
    if (g_campaign_chester_state == CAMP_CHESTER_UFO_BLACK) {
        draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, COL_BLACK);
        return;
    }

    draw_tex(tex_get("c_ufo_background"), COVER_OFFX, 0.0f,
             SCENE_W * COVER_SCALE, (float)TOP_H);
    /* Ufo.tscn: PointLight2D at (997.5,1030), scale (7.7458434,6.055556). */
    const float light_w = top_sw(421.0f * 7.7458434f);
    const float light_h = top_sh(396.0f * 6.055556f);
    const float light_x = top_sx(997.5f);
    const float light_y = top_sy(1030.0f);
    draw_tex(tex_get("c_conspiracy_light"), light_x - light_w * 0.5f,
             light_y - light_h * 0.5f, light_w, light_h);

    /* Ufo.tscn: Chester root at (959,434), scale 0.75 (baked into canvas). */
    draw_tex(tex_get("nb_char_chester"),
             top_sx(959.0f) - CAMPAIGN_ANCHOR_X,
             top_sy(434.0f) - CAMPAIGN_ANCHOR_Y,
             CAMPAIGN_CANVAS_W, CAMPAIGN_CANVAS_H);

    static const float starts[4] = { -869.0f, -500.0f, 2689.0f, 2259.0f };
    static const float ends[4] = { 300.0f, 500.0f, 1700.0f, 1400.0f };
    static const u32 delays[4] = { 6u, 0u, 14u, 11u };
    u32 elapsed = g_campaign_chester_state == CAMP_CHESTER_UFO_MOVING
        ? campaign_frame() - g_campaign_chester_ufo_frame : 0u;
    for (int i = 0; i < 4; i++) {
        float progress = 0.0f;
        if (elapsed > delays[i])
            progress = clampf((float)(elapsed - delays[i]) / 120.0f,
                              0.0f, 1.0f);
        const float scene_x = campaign_lerp(starts[i], ends[i], progress);
        const float center_x = top_sx(scene_x);
        const float center_y = top_sy(725.0f);
        const float alien_w = top_sw(835.0f);
        const float alien_h = top_sh(921.0f);
        /* Alien.tscn: camina (sube y baja) mientras entra y respira quieto.
         * El sprite cuelga de Body, cuyo origen esta en y=525. */
        float breathe = 1.0f, bob = 0.0f;
        if (progress > 0.0f && progress < 1.0f) {
            float body_y = 0.0f, head_y = 0.0f;
            campaign_actor_walking_offsets((float)(elapsed - delays[i]) / 60.0f,
                                           &body_y, &head_y);
            bob = top_sh(body_y * 6.0f);
        } else {
            breathe = campaign_actor_scale(
                (float)campaign_frame() / 60.0f, false, false);
        }
        const float pivot_y = top_sy(525.0f);
        const float w = alien_w * breathe, h = alien_h * breathe;
        const float cy = pivot_y + (center_y - pivot_y) * breathe + bob;
        draw_tex(tex_get("c_ufo_alien"), center_x - w * 0.5f,
                 cy - h * 0.5f, w, h);
    }
}

static void campaign_draw_employee_background(void) {
    draw_tex(tex_get("c_month_background"), COVER_OFFX, 0.0f,
             SCENE_W * COVER_SCALE, (float)TOP_H);

    /* Month.tscn's two blood layers and the translucent 42 use the source
     * parent transform: Background.position=(964,470), scale=0.6. */
    const float blood_w = top_sw(1324.0f * 1.2f);
    const float blood_h = top_sh(996.0f * 1.2f);
    const float blood1_x = top_sx(22.0f), blood1_y = top_sy(331.0f);
    draw_tex_tint(tex_get("c_end_blood"), blood1_x - blood_w * 0.5f,
        blood1_y - blood_h * 0.5f, blood_w, blood_h,
        C2D_Color32(82, 0, 37, 54), 1.0f);
    const float blood2_x = top_sx(1597.0f), blood2_y = top_sy(823.0f);
    draw_tex_tint(tex_get("c_end_blood"), blood2_x - blood_w * 0.5f,
        blood2_y - blood_h * 0.5f, blood_w, blood_h,
        C2D_Color32(82, 0, 37, 54), 1.0f);
    const float forty_w = top_sw(937.0f * 0.3f);
    const float forty_h = top_sh(1280.0f * 0.3f);
    const float forty_x = top_sx(1316.0f), forty_y = top_sy(292.0f);
    draw_tex_tint(tex_get("c_month_forty_two"), forty_x - forty_w * 0.5f,
        forty_y - forty_h * 0.5f, forty_w, forty_h,
        C2D_Color32(82, 0, 37, 32), 1.0f);

    static const struct { float x, y, rotation; bool party2; } decorations[] = {
        {1521, 277, 0.11884935f, false}, {447, 271, -0.07892790f, false},
        {1472, 27, 0.01940858f, true}, {378, 126, 0.22371310f, true},
        {427, 213, -0.39961004f, false}, {403.5728f, 159.47682f,
         -0.15976936f, true}, {1573, 134, -0.15976936f, true},
        {1550, 190, 0.34937215f, true}, {1468, 107, 0.22291872f, false},
        {307, 46, -0.16684662f, true}
    };
    for (int i = 0; i < (int)(sizeof(decorations) / sizeof(decorations[0])); i++) {
        const float w = top_sw(771.0f * 0.9f);
        const float h = top_sh(165.0f * 0.9f);
        const char *tex = decorations[i].party2
            ? "c_month_party_02" : "c_month_party_01";
        draw_tex_rot_a(tex_get(tex), top_sx(decorations[i].x) - w * 0.5f,
            top_sy(decorations[i].y) - h * 0.5f, w, h,
            decorations[i].rotation, 1.0f);
    }

    const bool talking = g_campaign_ending_phase == 1 &&
        g_campaign_dialog_index < g_campaign_dialog_count &&
        campaign_dialog_visible_count(
            g_campaign_dialog_lines[g_campaign_dialog_index]) <
        campaign_dialog_character_count(
            g_campaign_dialog_lines[g_campaign_dialog_index]);
    const u32 animation_start = talking
        ? g_campaign_dialog_start_frame : g_campaign_ending_scene_frame;
    campaign_draw_ending_agent(274.0f, 542.0f, 0.65f, false,
                               g_campaign_ending_scene_frame);
    campaign_draw_ending_agent(1629.0f, 546.0f, 0.65f, false,
                               g_campaign_ending_scene_frame);
    campaign_draw_ending_agent(941.0f, 314.0f, 0.8f, talking, animation_start);

    /* Table.tscn: original black shadow layers, table layers, then DDD logo. */
    const float table1_w = top_sw(1976.0f * 0.485f);
    const float table1_h = top_sh(1392.0f * 0.16f);
    draw_tex_tint(tex_get("c_end_table"), top_sx(952.192f) - table1_w * 0.5f,
        top_sy(1046.36f) - table1_h * 0.5f, table1_w, table1_h,
        C2D_Color32(0, 0, 0, 255), 1.0f);
    const float table2_w = top_sw(1976.0f * 0.48f);
    const float table2_h = top_sh(1392.0f * 0.15f);
    draw_tex(tex_get("c_end_table"), top_sx(952.192f) - table2_w * 0.5f,
        top_sy(1045.36f) - table2_h * 0.5f, table2_w, table2_h);
    const float table3_w = top_sw(1976.0f * 0.504f);
    const float table3_h = top_sh(1392.0f * 0.055f);
    draw_tex_tint(tex_get("c_end_table"), top_sx(952.0f) - table3_w * 0.5f,
        top_sy(902.0f) - table3_h * 0.5f, table3_w, table3_h,
        C2D_Color32(0, 0, 0, 255), 1.0f);
    const float table4_w = top_sw(1976.0f * 0.5f);
    const float table4_h = top_sh(1392.0f * 0.05f);
    draw_tex(tex_get("c_end_table"), top_sx(952.0f) - table4_w * 0.5f,
        top_sy(902.0f) - table4_h * 0.5f, table4_w, table4_h);
    draw_tex(tex_get("c_doc_ddd_logo"), top_sx(939.0f) - top_sw(260.0f) * 0.5f,
        top_sy(1014.0f) - top_sh(120.5f) * 0.5f,
        top_sw(260.0f), top_sh(120.5f));
}

static void campaign_draw_employee_certificate(float scale) {
    /* 3DS: el certificado crece hasta llenar la pantalla superior; con el
     * tamaño proporcional del original el texto no se podía leer. */
    const float k = scale / 0.8f;
    const float w = 360.0f * k, h = 250.0f * k;
    const float x = 200.0f - w * 0.5f, y = 120.0f - h * 0.5f;
    draw_tex(tex_get("c_doc_frame_background"), x, y, w, h);
    draw_tex(tex_get("c_doc_frame_paper"), x, y, w, h);
    draw_tex(tex_get("c_doc_frame"), x, y, w, h);

    /* The original inserts Record.player_name into '+'. */
    const char *source = campaign_named_text("employee.document");
    char document[512] = "";
    if (source) {
        const char *mark = strchr(source, '+');
        if (mark)
            snprintf(document, sizeof(document), "%.*s%s%s",
                     (int)(mark - source), source, g_player_name, mark + 1);
        else
            snprintf(document, sizeof(document), "%s", source);
    }
    /* El papel está inclinado: texto y logo se cizallan con la misma
     * pendiente. Solo con el marco ya abierto, sin escalar la letra. */
    if (k >= 1.0f) {
        C3D_Mtx view;
        C2D_ViewSave(&view);
        C2D_ViewShear(-0.32f, 0.0f);
        text_draw_wrap(font_get("small"), document, 149.0f, 34.0f,
                       176.0f, 2.0f, COL_TEXT, 1, 1.0f);
        draw_tex(tex_get("c_doc_ddd_logo"), 192.0f, 165.0f, 90.0f, 42.0f);
        C2D_ViewRestore(&view);
    }
}

static void campaign_draw_employee_top(void) {
    campaign_draw_employee_background();
    if (g_campaign_ending_phase >= 2) {
        float scale = 0.8f;
        if (g_campaign_ending_phase == 2) {
            float progress = (float)(campaign_frame() - g_campaign_ending_phase_frame) / 12.0f;
            if (progress > 1.0f) progress = 1.0f;
            scale *= progress;
        }
        campaign_draw_employee_certificate(scale);
    }
}

static void campaign_draw_henry_top(void) {
    if (g_campaign_ending_phase <= 1 || g_campaign_ending_phase >= 5) {
        draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, COL_BLACK);
        return;
    }
    draw_office_top("bg_office", false);
    if (g_campaign_ending_phase == 3 || g_campaign_ending_phase == 4) {
        const u32 elapsed = campaign_frame() - g_campaign_henry_parade_frame;
        for (int i = 0; i < 5; i++) {
            const u32 spawn_delay = (u32)i * 30u;
            if (elapsed < spawn_delay) continue;
            const u32 move_frames = elapsed - spawn_delay;
            const float progress = fminf((float)move_frames / 120.0f, 1.0f);
            const float x = campaign_henry_targets[i] * progress;
            const float age = (float)move_frames / 60.0f;
            const bool talking = g_campaign_ending_phase == 4 &&
                g_campaign_ending_chatter_actor == i &&
                campaign_frame() < g_campaign_ending_chatter_stop;
            const u32 talk_start = talking
                ? g_campaign_ending_chatter_start
                : g_campaign_henry_parade_frame + spawn_delay + 120u;
            campaign_draw_henry_neighbor(i, x, age, talking, talk_start);
        }
    }
    draw_tex(tex_get("office_frame"), COVER_OFFX, 0.0f,
             SCENE_W * COVER_SCALE, SCENE_H * COVER_SCALE);
    campaign_draw_office_phone();
    if (g_campaign_ending_phase == 2) {
        float t = (float)(campaign_frame() - g_campaign_ending_phase_frame) / 48.0f;
        t = clampf(t, 0.0f, 1.0f);
        const float eased = 0.5f - 0.5f * cosf(t * 3.14159265359f);
        const float shield_y = campaign_lerp(450.0f, -350.0f, eased);
        /* Office.tscn Shield node scale 0.334. */
        const float shield_scale = 0.334f;
        const float w = top_sw(3167.0f * shield_scale);
        const float h = top_sh(2372.0f * shield_scale);
        draw_tex(tex_get("c_off_shield"), top_sx(965.0f) - w * 0.5f,
            top_sy(shield_y) - h * 0.5f, w, h);
    }
}

/* Office/Text_Ballon (office.tscn:669-687, 278-356; office.gd:301-302,
 * 395-397): sprite 519x495 hijo de Office (escala 0.334), posicion local
 * (1101.7965,1464.0719). show_ballon() reproduce Pop_Up (1.25 s) y al
 * terminar Pop_Out (0.5 s). Claves lineales; el tramo de retorno usa la
 * transicion 1.035265 de la pista de posicion. */
static void campaign_balloon_show(void) {
    g_campaign_balloon_active = true;
    g_campaign_balloon_start_frame = campaign_frame();
}

static void campaign_draw_balloon(void) {
    if (!g_campaign_balloon_active) return;
    const float elapsed =
        (float)(campaign_frame() - g_campaign_balloon_start_frame) / 60.0f;
    if (elapsed >= 1.75f) {
        g_campaign_balloon_active = false;
        return;
    }
    bool visible = false;
    float anim_scale = 1.0f;
    float local_y = 1464.0719f;
    if (elapsed < 1.25f) {
        /* Pop_Up: escala 1e-5->1 en 0.2 s; visible pasa a true a los 0.2 s. */
        if (elapsed < 0.19999999f) {
            anim_scale = 0.00001f + (1.0f - 0.00001f) *
                         (elapsed / 0.19999999f);
        } else {
            anim_scale = 1.0f;
            visible = true;
        }
        /* Posicion y: 1464.0719 -> 1404.072 (0.13333336 s) -> 1404.072
         * (0.26666668 s) -> 1464.0719 (0.36666667 s). */
        if (elapsed < 0.13333336f) {
            local_y = 1464.0719f + (1404.072f - 1464.0719f) *
                      (elapsed / 0.13333336f);
        } else if (elapsed < 0.26666668f) {
            local_y = 1404.072f;
        } else if (elapsed < 0.36666667f) {
            float u = (elapsed - 0.26666668f) /
                      (0.36666667f - 0.26666668f);
            u = powf(u, 1.035265f);
            local_y = 1404.072f + (1464.0719f - 1404.072f) * u;
        }
    } else {
        const float t = elapsed - 1.25f;
        /* Pop_Out: visible hasta 0.46666664 s; escala 1->1e-5 en 0.2 s. */
        visible = t < 0.46666664f;
        anim_scale = t < 0.2f
            ? 1.0f + (0.00001f - 1.0f) * (t / 0.2f)
            : 0.00001f;
        /* Posicion y: 1464.0719 -> 1404.072 (0.06666667 s) -> 1464.0719
         * (0.16666667 s). */
        if (t < 0.06666667f) {
            local_y = 1464.0719f + (1404.072f - 1464.0719f) *
                      (t / 0.06666667f);
        } else if (t < 0.16666667f) {
            float u = (t - 0.06666667f) /
                      (0.16666667f - 0.06666667f);
            u = powf(u, 1.035265f);
            local_y = 1404.072f + (1464.0719f - 1404.072f) * u;
        }
    }
    if (!visible) return;
    const float parent_scale = 0.334f;
    const float scale = anim_scale;
    const float center_x = top_sx(1101.7965f * parent_scale);
    const float center_y = top_sy(local_y * parent_scale);
    const float w = top_sw(519.0f * parent_scale * scale);
    const float h = top_sh(495.0f * parent_scale * scale);
    draw_tex(tex_get("c_other_text_balloon"), center_x - w * 0.5f,
             center_y - h * 0.5f, w, h);
    /* PaperText: caja 450x200 local con offsets (-224.551,-119.76048)-
     * (225.449,80.23952), Funny 64, alineacion centrada en ambos ejes. */
    Font *balloon_font = font_get("funny");
    if (!balloon_font) return;
    const float label_cx = center_x +
        0.449f * parent_scale * scale * COVER_SCALE;
    const float label_cy = center_y -
        19.76048f * parent_scale * scale * COVER_SCALE;
    /* Minimo 8 px: el tamano proporcional (2-3 px) no se puede leer. */
    const float font_scale =
        fmaxf(64.0f * parent_scale * scale * COVER_SCALE / 16.0f,
              fminf(scale * 2.0f, 1.0f) * 0.5f);
    const float line_h = balloon_font->line_h * font_scale;
    text_draw_center(balloon_font, tr("Text_Ballon_Text"), label_cx,
                     label_cy - line_h * 0.5f,
                     C2D_Color32(0, 0, 0, 255), font_scale);
}

/* Documentos de Office.tscn/Buttons en la pared de la pantalla superior.
 * El original los dibuja como TextureButton con scale 0.334 dentro de
 * Buttons; Entry_Request anade scale 0.9 y Case 1.3. En 3DS el toque se
 * resuelve en el escritorio inferior, pero la pared conserva las portadas
 * exteriores y sus posiciones originales. */
static void campaign_draw_office_documents(void) {
    static const char *const textures[6] = {
        "c_off_today", "c_off_id", "c_off_entry", NULL,
        "c_off_checklist", "c_off_folder"
    };
    static const float offset_x[6] = {
        224.55092f, 2907.1855f, 2155.6885f, 0.0f, 4850.2993f, 4814.371f
    };
    static const float offset_y[6] = {
        598.8024f, 2790.4192f, 2577.8445f, 0.0f, 1020.9581f, 2155.6887f
    };
    static const float tex_w[6] = {
        795.0f, 615.0f, 752.0f, 0.0f, 769.0f, 863.0f
    };
    static const float tex_h[6] = {
        1071.0f, 388.0f, 707.0f, 0.0f, 1027.0f, 705.0f
    };
    static const float node_scale[6] = {
        1.0f, 1.0f, 0.9f, 1.0f, 1.0f, 1.0f
    };
    const float parent_scale = 0.334f;
    for (int i = 0; i < 6; i++) {
        if (!campaign_office_doc_visible(i)) continue;
        const float scale = parent_scale * node_scale[i];
        draw_tex(tex_get(textures[i]),
                 top_sx(offset_x[i] * parent_scale),
                 top_sy(offset_y[i] * parent_scale),
                 top_sw(tex_w[i] * scale),
                 top_sh(tex_h[i] * scale));
    }
}

/* Emergency_Button y Case (cristal) de Office.tscn/Buttons. Se dibujan en
 * ese orden: el cristal cerrado tapa el pulsador; abierto deja ver el
 * Danger_Button (normal o pulsado) y proyecta el panel translucido debajo. */
static void campaign_draw_emergency_controls(void) {
    const float parent_scale = 0.334f;
    const float button_x = top_sx(646.7066f * parent_scale);
    const float button_y = top_sy(2167.6648f * parent_scale);
    const float button_w = g_campaign_emergency_button_pressed ? 228.0f : 231.0f;
    draw_tex(tex_get(g_campaign_emergency_button_pressed
                         ? "c_off_danger_pressed" : "c_off_danger"),
             button_x, button_y,
             top_sw(button_w * parent_scale),
             top_sh(232.0f * parent_scale));

    const float case_scale = parent_scale * 1.3f;
    const float case_x = top_sx(550.89825f * parent_scale);
    const float case_y = top_sy(2074.8503f * parent_scale);
    if (g_campaign_emergency_case_open) {
        draw_tex(tex_get("c_off_panic_open"), case_x, case_y,
                 top_sw(329.0f * case_scale), top_sh(584.0f * case_scale));
    } else {
        draw_tex(tex_get("c_off_panic_close"), case_x, case_y,
                 top_sw(328.0f * case_scale), top_sh(320.0f * case_scale));
    }
}

static void campaign_draw_top(void) {
    if (g_campaign_result == CAMP_END_EMPLOYEE) {
        campaign_draw_employee_top();
        return;
    }
    if (g_campaign_result == CAMP_END_HENRY) {
        campaign_draw_henry_top();
        return;
    }
    if (campaign_chester_ufo_active()) {
        campaign_draw_chester_ufo_top();
        return;
    }
    if (g_campaign_result == 7) {
        campaign_draw_conspiracy_top();
        return;
    }
    if (g_campaign_result == 8) {
        campaign_draw_jail_top();
        return;
    }
    if (g_campaign_result == 9) {
        campaign_draw_death_top();
        return;
    }
    if (g_campaign_result == 2 || g_campaign_result == 3 ||
        g_campaign_result == 4) {
        campaign_draw_end_screen_top();
        return;
    }
    if (g_tutorial && tutorial_certificate_visible()) {
        tutorial_draw_certificate();
        return;
    }
    draw_office_top("bg_office", false);
    /* PointLight2D is rasterized before the visitor and the office frame so
     * its red wash cannot cover the face, controls, or documents. */
    if (g_campaign_3312_active &&
        (((campaign_frame() - g_campaign_alarm_start_frame) / 60u) & 1u) == 0u) {
        const float glow_w = 421.0f * 35.0f * 0.334f;
        const float glow_h = 396.0f * 35.0f * 0.334f;
        const float glow_x = top_sx(505.988f * 0.334f);
        const float glow_y = top_sy(1841.32f * 0.334f);
        draw_tex_additive(tex_get("c_off_alarm_glow"),
                          glow_x - top_sw(glow_w) * 0.5f,
                          glow_y - top_sh(glow_h) * 0.5f,
                          top_sw(glow_w), top_sh(glow_h));
    }
    if (g_tutorial) {
        tutorial_draw_actor();
    } else if (g_campaign_result == 0 && g_visitor_index < g_visitor_count &&
        (g_campaign_agent_intro ||
         g_campaign_actor_motion != CAMP_ACTOR_WAITING)) {
        const CampaignVisitor *v = &g_visitors[g_visitor_index];
        if (g_campaign_agent_intro) {
            float shift_x = 0.0f;
            if (g_campaign_agent_departing) {
                const float progress =
                    campaign_motion_progress(g_campaign_agent_intro_frame);
                shift_x = -216.6667f * progress;
            }
            const char *line = g_campaign_dialog_index < g_campaign_dialog_count
                ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
            const bool talking = g_campaign_agent_intro_started &&
                !g_campaign_agent_departing && g_campaign_dialog_count > 0 &&
                campaign_dialog_visible_count(line) <
                campaign_dialog_character_count(line);
            const u32 animation_start = talking
                ? g_campaign_dialog_start_frame : g_campaign_agent_intro_frame;
            campaign_draw_agent_layers(shift_x, talking,
                                       g_campaign_agent_departing,
                                       animation_start);
        } else if (g_campaign_actor_motion != CAMP_ACTOR_WAITING) {
            campaign_draw_animated_neighbor(v);
        }
    }
    {
        /* Emergency_Shield: nodo persistente z_index=1 (detras de Office y
         * delante de Characters), centrado en x=965 y con y interpolada por
         * move_shield() entre 450 (cerrada) y -350 (abierta), escala 0.334. */
        const float shield_scale = 0.334f;
        const float shield_w = top_sw(3167.0f * shield_scale);
        const float shield_h = top_sh(2372.0f * shield_scale);
        draw_tex(tex_get("c_off_shield"),
                 top_sx(965.0f) - shield_w * 0.5f,
                 top_sy(campaign_shield_y()) - shield_h * 0.5f,
                 shield_w, shield_h);
    }
    draw_tex(tex_get("office_frame"), COVER_OFFX, 0.0f,
             SCENE_W * COVER_SCALE, SCENE_H * COVER_SCALE);
    if (g_campaign_chester_state == CAMP_CHESTER_BADGE_ANIMATION) {
        const u32 elapsed = campaign_frame() - g_campaign_chester_badge_frame;
        const float scale = fminf((float)elapsed / 48.0f, 1.0f);
        const float w = top_sw(866.0f * 0.75f * scale);
        const float h = top_sh(749.0f * 0.75f * scale);
        const float cx = top_sx(971.75f);
        const float cy = top_sy(537.875f);
        draw_tex(tex_get("c_chester_medal"), cx - w * 0.5f,
                 cy - h * 0.5f, w, h);
    }
    {
        /* Office.tscn: Alarm/Base (179,624) con escala efectiva 0.334.
         * Pertenece a Office/Alarm y office.gd:set_alarm() nunca lo oculta:
         * la base queda fija y solo Light/Particles/Flashinglight se encienden. */
        const float alarm_scale = 0.334f;
        const float base_w = top_sw(402.0f * alarm_scale);
        const float base_h = top_sh(420.0f * alarm_scale);
        draw_tex(tex_get("c_off_alarm"),
                 top_sx(179.0f) - base_w * 0.5f,
                 top_sy(624.0f) - base_h * 0.5f,
                 base_w, base_h);
    }
    if (g_campaign_3312_active) {
        /* Office.tscn: Alarm/Light (174,612), escala 0.334. La animacion
         * original alterna fotogramas vacio/encendido a 5 fps. */
        const float alarm_scale = 0.334f;
        const u32 alarm_elapsed = campaign_frame() - g_campaign_alarm_start_frame;
        if (((alarm_elapsed / 12u) & 1u) != 0u) {
            const float light_w = top_sw(582.0f * alarm_scale);
            const float light_h = top_sh(549.0f * alarm_scale);
            draw_tex(tex_get("c_off_alarm_emitting"),
                     top_sx(174.0f) - light_w * 0.5f,
                     top_sy(612.0f) - light_h * 0.5f,
                     light_w, light_h);
        }
        /* Office.tscn: Alarm/Particles has a five-frame SpriteFrames cycle at
         * 5 fps (null, Light, Light_02, Light_03, Light_04). Its node scale
         * resolves to 0.6 after the scene and Alarm transforms. */
        static const char *const particle_frames[] = {
            NULL, "c_off_alarm_light", "c_off_alarm_light_02",
            "c_off_alarm_light_03", "c_off_alarm_light_04"
        };
        const u32 particle_frame = (alarm_elapsed / 12u) % 5u;
        if (particle_frames[particle_frame]) {
            const bool portrait = particle_frame == 2u || particle_frame == 4u;
            const float particle_w = (portrait ? 226.0f : 289.0f) * 0.6f;
            const float particle_h = (portrait ? 289.0f : 226.0f) * 0.6f;
            draw_tex(tex_get(particle_frames[particle_frame]),
                     top_sx(173.0f) - top_sw(particle_w) * 0.5f,
                     top_sy(612.0f) - top_sh(particle_h) * 0.5f,
                     top_sw(particle_w), top_sh(particle_h));
        }
    }
    /* Office/Particles (CPUParticles2D) es hijo de Office con z=2: va
     * encima de Office/Alarm y debajo de Buttons (documentos, etc.). */
    campaign_draw_office_particles();
    campaign_draw_office_documents();
    campaign_draw_emergency_controls();
    campaign_draw_office_phone();
    if (g_campaign_clown_button_visible) {
        /* Office.tscn Buttons/Clown: rect (2637.7249,2676.6467)-
         * (2964.7249,3035.6467), scale 1.5, parent scale 0.334. */
        const float parent_scale = 0.334f;
        draw_tex(tex_get("c_off_clown_paper"),
                 top_sx(2637.7249f * parent_scale),
                 top_sy(2676.6467f * parent_scale),
                 top_sw(327.0f * 1.5f * parent_scale),
                 top_sh(359.0f * 1.5f * parent_scale));
    }
    if (g_campaign_phone_state == CAMP_PHONE_CLOSED &&
        (!g_tutorial || tutorial_phone_enabled()) &&
        (g_campaign_result == 0 || g_campaign_result == 1) &&
        !g_campaign_agent_intro && g_campaign_3312_stage == 0 &&
        g_paper_zoom < 0) {
        /* Phone_Button is the office button at (1131.7366,2631.7366),
         * inside the Buttons node scaled by 0.334. X substitutes for tapping
         * the upper screen, which is not touch-sensitive on a 3DS. */
        draw_rect(top_sx(457.0f) - 6.0f, top_sy(955.0f) - 7.0f,
                 12.0f, 13.0f, C2D_Color32(54, 26, 36, 220));
        text_draw_center(font_get("small"), "X", top_sx(457.0f),
                         top_sy(949.0f), COL_TEXT_LT, 0.67f);
    }
    /* Text_Ballon (z=4) va debajo de Buttons (z=5) y encima de Office. */
    campaign_draw_balloon();
    {
        /* Office.tscn Buttons/Next: source rect and parent scale 0.334.
         * office.gd solo cambia su estado disabled, nunca lo oculta, asi que
         * el boton y su ayuda "A" persisten en toda la oficina. */
        const float next_scale = 0.334f;
        /* TextureButton has no disabled_texture in office.tscn, so Godot
         * keeps the original normal texture visible when it is disabled. */
        draw_tex(tex_get("c_off_next"),
                 top_sx(736.527f * next_scale),
                 top_sy(1703.5929f * next_scale),
                 top_sw(313.0f * next_scale),
                 top_sh(312.0f * next_scale));
        /* Mismo estilo y altura que la ayuda "Y" de la alarma: caja oscura,
         * porque debajo queda la placa metalica clara. */
        const float x = top_sx((736.527f + 156.5f) * next_scale);
        const float y = top_sy(694.0f);
        draw_rect(x - 5.5f, y - 6.0f, 11.0f, 12.0f, COL_WALL_D);
        text_draw_center(font_get("small"), "A", x, y - 6.5f,
                         COL_TEXT_LT, 0.67f);
    }
    static const float calendar_days[13][2] = {
        {1660,185}, {1705,188}, {1745,187}, {1787,186}, {1829,186},
        {1872,186}, {1615,217}, {1659,218}, {1703,216}, {1744,220},
        {1784,219}, {1830,219}, {1870,220}
    };
    for (int i = 0; i < g_campaign_day - 1 && i < 13; i++) {
        draw_tex_tint(tex_get("c_calendar_cross"),
                      top_sx(calendar_days[i][0] - 18.0f),
                      top_sy(calendar_days[i][1] - 18.0f),
                      top_sw(36.0f), top_sh(36.0f),
                      C2D_Color32(225, 63, 60, 255), 1.0f);
    }
    if (g_tutorial) tutorial_draw_hints();
    if (!g_tutorial && g_campaign_result == 0 && !g_campaign_answered &&
        !g_campaign_question_menu_open &&
        !g_campaign_greeting_active &&
        g_campaign_actor_motion == CAMP_ACTOR_PRESENT && g_paper_zoom < 0 &&
        !g_campaign_3312_dialog_active && g_visitor_index < g_visitor_count &&
        !g_campaign_3312_active &&
        (!g_visitors[g_visitor_index].is_special ||
         g_visitors[g_visitor_index].special_id == 22)) {
        /* Guia R/L propia del port: sin fondo morado y en la franja del
         * escritorio bajo el cristal, a la izquierda de la carpeta amarilla
         * (x=344..408, y=160..212), en la misma posicion que la referencia
         * de Steam: iconos con centro visible en (270.6,204.8) y
         * (309.5,204.9), tinta de R/L en y=220..226 y de PASAR/DENEGAR en
         * y=229..234 (medido con la misma mascara en referencia y port). */
        Font *fs = font_get("small");
        draw_tex(tex_get("c_off_allow"), 261.0f, 194.0f, 22.0f, 22.0f);
        draw_tex(tex_get("c_off_denied"), 300.0f, 194.0f, 22.0f, 22.0f);
        text_draw_center(fs, "R", 271.0f, 217.0f, COL_TEXT_LT, 0.75f);
        text_draw_center(fs, "L", 311.0f, 217.0f, COL_TEXT_LT, 0.75f);
        text_draw_center(fs, L("PASAR", "LET IN"), 271.0f, 227.0f,
                         COL_TEXT_LT, 0.75f);
        text_draw_center(fs, L("DENEGAR", "DENY"), 313.0f, 227.0f,
                         COL_TEXT_LT, 0.75f);
    }
    if (g_tutorial) tutorial_draw_hints();
    if (!g_tutorial && g_campaign_result == 0 && !g_campaign_answered &&
        !g_campaign_question_menu_open &&
        !g_campaign_greeting_active &&
        g_campaign_actor_motion == CAMP_ACTOR_PRESENT && g_paper_zoom < 0 &&
        !g_campaign_3312_dialog_active && g_visitor_index < g_visitor_count &&
        !g_campaign_3312_active &&
        (!g_visitors[g_visitor_index].is_special ||
         g_visitors[g_visitor_index].special_id == 22)) {
        /* Y sustituye Case/Emergency_Button en la pantalla superior: primer
         * pulso abre el cristal (Y); con el cristal abierto, Y2 pulsa el
         * pulsador rojo original. */
        const float x = top_sx(179.0f);
        const float y = top_sy(694.0f);
        const bool case_open = g_campaign_emergency_case_open;
        const float half_w = case_open ? 8.0f : 5.5f;
        draw_rect(x - half_w, y - 6.0f, half_w * 2.0f, 12.0f, COL_WALL_D);
        text_draw_center(font_get("small"), case_open ? "Y2" : "Y", x,
                         y - 6.5f, COL_TEXT_LT, 0.67f);
    }
    if (g_wanted_notice_active) {
        const float elapsed = (float)(campaign_frame() - g_wanted_notice_start_frame) / 60.0f;
        if (elapsed >= 2.0f) {
            g_wanted_notice_active = false;
        } else {
            const float scale = elapsed < 0.5f
                ? 0.00001f + (0.5f - 0.00001f) * (elapsed / 0.5f)
                : 0.5f;
            float angle;
            if (elapsed < 0.5f) angle = 0.0f;
            else if (elapsed < 1.0f)
                angle = -0.3490658504f * ((elapsed - 0.5f) / 0.5f);
            else if (elapsed < 1.5f)
                angle = -0.3490658504f + 0.6981317008f * ((elapsed - 1.0f) / 0.5f);
            else
                angle = 0.3490658504f - 0.6981317008f * ((elapsed - 1.5f) / 0.5f);
            float alpha = 1.0f;
            if (elapsed > 1.6333333f)
                alpha = 1.0f - (elapsed - 1.6333333f) / (1.9666667f - 1.6333333f);
            const float w = top_sw(359.0f * scale);
            const float h = top_sh(490.0f * scale);
            const float center_x = top_sx(1721.5f);
            const float center_y = top_sy(888.0f);
            draw_tex_rot_a(tex_get("c_wanted_popup"), center_x - w * 0.5f,
                           center_y - h * 0.5f, w, h, angle, alpha);
        }
    }
}

static void campaign_phone_draw_button(Rect r, const char *label,
                                       bool disabled) {
    draw_rect(r.x, r.y, r.w, r.h, COL_WALL_D);
    draw_rect(r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, r.h - 2.0f,
              disabled ? C2D_Color32(70, 58, 62, 215)
                       : C2D_Color32(102, 28, 58, 235));
    /* Relleno interior 175.8x15.8 (rect menos borde de 1 px): la etiqueta
     * crece hasta el mayor tamano que quepa con 3 px de margen horizontal y
     * 0.75 px vertical, centrando la tinta real en el boton. */
    campaign_draw_fitted_label(font_get("body"), label,
        r.x + r.w * 0.5f, r.y + r.h * 0.5f,
        r.w - 2.0f, r.h - 2.0f, 3.0f, 0.75f, 0.0f, 1.0f,
        COL_TEXT_LT, C2D_Color32(0, 0, 0, 0));
}

static void campaign_phone_draw_textbox(void) {
    if (g_campaign_phone_state != CAMP_PHONE_DIALOG &&
        g_campaign_phone_state != CAMP_PHONE_CALLING &&
        g_campaign_phone_state != CAMP_PHONE_NO_RESPONSE) return;
    const char *line = g_campaign_phone_line_index < g_campaign_phone_line_count
        ? g_campaign_phone_lines[g_campaign_phone_line_index] : "";
    int visible = campaign_phone_visible_chars(line);
    if (g_campaign_phone_state != CAMP_PHONE_DIALOG) visible = campaign_dialog_character_count(line);
    campaign_draw_dialog_box(line, visible, g_campaign_phone_dialog_frame,
                             g_campaign_phone_state == CAMP_PHONE_DIALOG);
}

static void campaign_phone_draw(void) {
    /* Ui_Phone.tscn, scaled from 1920x1080 to the lower 320x240 display. */
    draw_tex(tex_get("c_off_phone_numbers"), 49.34f, 13.10f, 221.84f, 214.0f);
    if (g_campaign_phone_selected_digit > 0) {
        const float x = 51.86f, y = 15.94f, w = 215.7f, h = 210.2f;
        draw_tex_rot_a(tex_get("c_off_phone_roulette"), x, y, w, h,
                       (float)g_campaign_phone_angle * 0.01745329252f, 1.0f);
    } else {
        draw_tex(tex_get("c_off_phone_roulette"), 51.86f, 15.94f,
                 215.7f, 210.2f);
    }
    draw_tex(tex_get("c_off_phone_mark"), 64.69f, 15.94f, 215.7f, 207.8f);
    draw_tex(tex_get("c_off_phone_cable"), 183.56f, 224.0f, 48.8f, 47.9f);

    char digits[5] = "";
    for (int i = 0; i < g_campaign_phone_digit_count && i < 4; i++)
        digits[i] = (char)('0' + g_campaign_phone_digits[i]);
    digits[g_campaign_phone_digit_count < 4 ? g_campaign_phone_digit_count : 4] = '\0';
    text_draw_center(font_get("body"), digits, 160.0f, 124.0f,
                     COL_TEXT, 0.82f);
    if (campaign_phone_can_hangup())
        campaign_phone_draw_button(campaign_phone_hangup_rect(),
                                   L("Colgar", "Hang up"), false);

    if (g_campaign_phone_state == CAMP_PHONE_QUESTIONS) {
        draw_tex(tex_get("c_off_holder"), 55.8f, 41.6f, 208.4f, 156.9f);
        campaign_phone_draw_button(campaign_phone_apartment_question_rect(),
            L("¿Quién está en el apartamento?", "Who is in the apartment?"),
            false);
        campaign_phone_draw_button(campaign_phone_no_questions_rect(),
            L("No tengo más preguntas.", "I have no more questions."),
            false);
    } else if (g_campaign_phone_state == CAMP_PHONE_NIGHTMARE_CHOICE) {
        const Rect yes = campaign_phone_nightmare_yes_rect();
        const Rect no = campaign_phone_nightmare_no_rect();
        campaign_phone_draw_button(yes, tr("Yes_Button_Text"), false);
        campaign_phone_draw_button(no, tr("No_Button_Text"), false);
    } else {
        campaign_phone_draw_textbox();
    }
}

static void campaign_3312_draw(void) {
    static const char *const apartment_ids[12] = {
        "F01-01", "F01-02", "F01-03", "F01-04",
        "F02-01", "F02-02", "F02-03", "F02-04",
        "F03-01", "F03-02", "F03-03", "F03-04"
    };
    draw_rect(0.0f, 0.0f, BOT_W, BOT_H, C2D_Color32(0, 0, 0, 125));
    draw_tex(tex_get("c_off_holder"), 55.8f, 41.6f, 208.4f, 156.9f);
    text_draw_center(font_get("funny"), campaign_named_text("3312.choose_apartments"),
                     160.0f, 50.5f, COL_TEXT, 0.52f);
    for (int col = 0; col < 3; col++) {
        for (int row = 0; row < 4; row++) {
            const int index = col * 4 + row;
            const Rect r = campaign_3312_apartment_rect(index);
            const bool enabled = g_campaign_3312_apartment_available[index];
            const bool selected = g_campaign_3312_apartments[index];
            draw_rect(r.x, r.y, r.w, r.h, COL_WALL_D);
            const u32 fill = !enabled ? C2D_Color32(73, 68, 68, 220)
                : (selected ? C2D_Color32(197, 172, 67, 245)
                            : C2D_Color32(102, 28, 58, 235));
            draw_rect(r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, r.h - 2.0f, fill);
            text_draw_center(font_get("body"), apartment_ids[index],
                             r.x + r.w * 0.5f, r.y + 1.0f,
                             enabled ? COL_TEXT_LT : C2D_Color32(150, 145, 145, 255),
                             0.55f);
        }
    }
    bool any = false;
    for (int i = 0; i < 12; i++) any |= g_campaign_3312_apartments[i];
    campaign_phone_draw_button(campaign_3312_confirm_rect(),
                               L("OK", "OK"), !any);
    campaign_phone_draw_button(campaign_3312_cancel_rect(),
                               L("Cancelar", "Cancel"), false);
}

static const char *campaign_report_issue_text(CampaignIssue issue) {
    switch (issue) {
        case CAMP_TODAY_LIST: return tr("Today_List");
        case CAMP_APPEARANCE:
        case CAMP_WANTED: return tr("Appearance");
        case CAMP_NO_ID: return tr("No_Id");
        case CAMP_FAKE_ID: return tr("Fake_Id");
        case CAMP_NO_ENTRY: return tr("No_Entry");
        case CAMP_FAKE_ENTRY: return tr("Fake_Entry");
        case CAMP_PERSONALITY: return tr("Personality");
        default: return "";
    }
}

static void campaign_draw_report_row(Font *font, int row,
                                     const char *text, u32 color,
                                     float font_size) {
    if (!font || !text || !text[0]) return;
    const float scale = font_size * (320.0f / 849.0f) / 16.0f;
    const float y = 38.9f + row * 45.6f - g_campaign_report_scroll;
    if (y + 36.2f < 38.0f || y > BOT_H) return;
    text_draw_wrap(font, text, 47.0f, y, 258.0f, 0.0f,
                   color, 0, scale);
}

static void campaign_draw_report_page(void) {
    draw_tex(tex_get("c_doc_list_page"), 0.0f, 0.0f, 320.0f,
             1140.0f * (320.0f / 849.0f));
    Rect close = campaign_report_close_rect();
    draw_tex(tex_get("c_doc_tall_close"), close.x, close.y,
             close.w, close.h);
    Font *font = font_get("funny");
    CampaignReportEntry *entries = NULL;
    int entry_count = 0;
    u32 normal_color = COL_TEXT;
    if (g_campaign_report_page == 0) {
        entries = g_campaign_report_allow;
        entry_count = g_campaign_report_allow_count;
        normal_color = C2D_Color32(72, 61, 139, 255);
    } else if (g_campaign_report_page == 1) {
        entries = g_campaign_report_deny;
        entry_count = g_campaign_report_deny_count;
    } else {
        entries = g_campaign_report_eliminated;
        entry_count = g_campaign_report_eliminated_count;
        normal_color = C2D_Color32(139, 0, 0, 255);
    }
    for (int i = 0; i < entry_count; i++) {
        CampaignReportEntry *entry = &entries[i];
        int neighbor = entry->neighbor;
        if (neighbor < 0 || neighbor >= NEIGHBOR_COUNT)
            neighbor = NEIGHBOR_COUNT - 1;
        const NeighborRec *resident = &g_neighbors[neighbor];
        char line[192];
        snprintf(line, sizeof(line), "- %s %s%s%s", resident->name,
            resident->last_name, entry->is_doppel ? "\n  " : "",
            entry->is_doppel ? campaign_report_issue_text(entry->issue) : "");
        u32 color = normal_color;
        if (entry->is_doppel && g_campaign_report_page == 0)
            color = C2D_Color32(139, 0, 0, 255);
        else if (entry->is_doppel && g_campaign_report_page > 0)
            color = C2D_Color32(72, 61, 139, 255);
        campaign_draw_report_row(font, i, line, color, 32.0f);
    }
    if (g_campaign_report_page == 2 &&
        g_campaign_report_killed_3312_count > 0) {
        const int heading_row = entry_count;
        char heading[128];
        snprintf(heading, sizeof(heading), "\n  %s\n  ",
                 tr("Neighbors_Killed_Text"));
        campaign_draw_report_row(font, heading_row, heading, COL_TEXT, 40.0f);
        for (int i = 0; i < g_campaign_report_killed_3312_count; i++) {
            int neighbor = g_campaign_report_killed_3312[i];
            if (neighbor < 0 || neighbor >= NEIGHBOR_COUNT) continue;
            const NeighborRec *resident = &g_neighbors[neighbor];
            char line[96];
            snprintf(line, sizeof(line), "- %s %s", resident->name,
                     resident->last_name);
            campaign_draw_report_row(font, heading_row + 1 + i, line,
                                     COL_TEXT, 32.0f);
        }
    }
}

static void campaign_draw_end_screen_bottom(void) {
    if (g_campaign_report_page >= 0) {
        campaign_draw_report_page();
        return;
    }
    if (g_campaign_confirm_action != CAMP_CONFIRM_NONE) {
        draw_rect(0.0f, 0.0f, BOT_W, BOT_H, C2D_Color32(0, 0, 0, 140));
        draw_tex(tex_get("c_doc_list_page"), 10.0f, 0.0f, 300.0f,
                 1140.0f * (300.0f / 849.0f));
        const char *message = g_campaign_confirm_action == CAMP_CONFIRM_CONTINUE
            ? "Continue_Warning_Campaing_Day"
            : (g_campaign_confirm_action == CAMP_CONFIRM_REPEAT
                ? "Replay_Day_Text" : "Menu_Save_Data");
        Font *title = font_get("title");
        Font *font = font_get("title");
        if (title)
            text_draw_center(title, tr("Warning_Title_Text"), 160.0f, 12.0f,
                             C2D_Color32(139, 0, 0, 255), 0.82f);
        if (font)
            text_draw_wrap(font, tr(message), 34.0f, 53.0f, 252.0f, 2.0f,
                COL_TEXT, 1, 0.66f);
        campaign_draw_flat_button(30.0f, 164.0f, 120.0f, 34.0f,
            tr("Yes_Button_Text"), 0.80f, 1.8f, 2.0f, 1.1f, 3.3f);
        campaign_draw_flat_button(170.0f, 164.0f, 120.0f, 34.0f,
            tr("No_Button_Text"), 0.80f, 1.8f, 2.0f, 1.1f, 3.3f);
        return;
    }

    campaign_draw_end_stats();
    campaign_draw_flat_button(campaign_report_button_rect(0).x,
        campaign_report_button_rect(0).y, 144.0f, 31.0f,
        tr("Get_In_Button_Text"), 0.70f, 1.8f, 2.0f, 1.1f, 3.3f);
    campaign_draw_flat_button(campaign_report_button_rect(1).x,
        campaign_report_button_rect(1).y, 144.0f, 31.0f,
        tr("Deny_Button_Text"), 0.70f, 1.8f, 2.0f, 1.1f, 3.3f);
    campaign_draw_flat_button(campaign_report_button_rect(2).x,
        campaign_report_button_rect(2).y, 144.0f, 31.0f,
        tr("Elimated_Button_Text"), 0.70f, 1.8f, 2.0f, 1.1f, 3.3f);
    if (g_campaign_result == 2 && !g_campaign_was_killed)
        campaign_draw_flat_button(campaign_report_button_rect(3).x,
            campaign_report_button_rect(3).y, 144.0f, 31.0f,
            tr("Continue_Button_Text"), 0.70f, 1.8f, 2.0f, 1.1f, 3.3f);
    if (g_campaign_result == 2 || g_campaign_result == 4)
        campaign_draw_flat_button(campaign_report_button_rect(4).x,
            campaign_report_button_rect(4).y, 144.0f, 31.0f,
            tr("Repeat_Button_Text"), 0.70f, 1.8f, 2.0f, 1.1f, 3.3f);
    campaign_draw_flat_button(campaign_report_button_rect(5).x,
        campaign_report_button_rect(5).y, 144.0f, 31.0f,
        tr("Menu_Button_Text"), 0.70f, 1.8f, 2.0f, 1.1f, 3.3f);
}

static void campaign_draw_ending_dialog_bottom(void) {
    if (g_campaign_dialog_count <= 0 ||
        g_campaign_dialog_index >= g_campaign_dialog_count) return;
    const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
    campaign_draw_dialog_box(line, campaign_dialog_visible_count(line),
                             g_campaign_dialog_start_frame, true);
}

static void campaign_draw_employee_bottom(void) {
    if (g_campaign_ending_phase == 1) {
        campaign_draw_ending_dialog_bottom();
    } else if (g_campaign_ending_phase == 3) {
        const Rect button = campaign_award_continue_rect();
        campaign_draw_flat_button(button.x, button.y, button.w, button.h,
            tr("Continue_Button_Text"), 0.76f, 1.8f, 2.0f, 1.1f, 3.3f);
        const Rect save = campaign_certificate_save_rect();
        campaign_draw_flat_button(save.x, save.y, save.w, save.h,
            g_campaign_certificate_saved > 0 ? L("Guardado", "Saved")
            : g_campaign_certificate_saved < 0 ? L("No se pudo", "Failed")
            : L("Guardar (Y)", "Save (Y)"), 0.76f, 1.8f, 2.0f, 1.1f, 3.3f);
    }
}

static void campaign_draw_henry_bottom(void) {
    if (g_campaign_ending_phase <= 1) {
        draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H, COL_BLACK);
        campaign_draw_ending_dialog_bottom();
    } else {
        /* Entran los vecinos: nada que pulsar en la pantalla tactil. */
        draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H, COL_BLACK);
    }
}

static void campaign_draw_question_menu(void) {
    const int count = campaign_question_option_count();
    Font *font = font_get("funny");
    draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H, COL_DIM);
    draw_tex(tex_get("c_off_holder"), 10.0f, 7.0f, 300.0f, 226.0f);
    for (int i = 0; i < count; i++) {
        const Rect row = campaign_question_option_rect(i);
        const bool selected = i == g_campaign_question_cursor;
        /* Text_Button.tscn: 800x80, 25px spacing, 5px border and 10px
         * radius, scaled by the original holder's 300/938 fit. */
        const u32 edge = C2D_Color32(33, 5, 25, 255);
        const u32 fill = selected ? C2D_Color32(158, 185, 222, 201)
                                  : C2D_Color32(102, 28, 58, 195);
        draw_rect(row.x, row.y, row.w, row.h, edge);
        const float button_scale = 300.0f / 938.0f;
        const float border = 5.0f * button_scale;
        const float radius = 10.0f * button_scale;
        const float shadow_offset = 3.0f * button_scale;
        campaign_draw_rounded_rect(row.x + shadow_offset,
            row.y + shadow_offset, row.w, row.h, radius,
            C2D_Color32(0, 0, 0, 94));
        campaign_draw_rounded_rect(row.x, row.y, row.w, row.h, radius, edge);
        campaign_draw_rounded_rect(row.x + border, row.y + border,
            row.w - border * 2.0f, row.h - border * 2.0f,
            fmaxf(0.0f, radius - border), fill);
        if (font) {
            /* Tamano maximo por etiqueta dentro del relleno 252.66x22.39:
             * margen 3 px a los lados (incluye el contorno de 8 direcciones,
             * 20*escala*0.7071 = 4.52 px por lado) y 1.5 px arriba/abajo;
             * se centra la tinta real en la fila. */
            const float outline = 20.0f * button_scale;
            campaign_draw_fitted_label(font, campaign_question_label(i),
                row.x + row.w * 0.5f, row.y + row.h * 0.5f,
                row.w - border * 2.0f, row.h - border * 2.0f,
                3.0f, 1.5f, outline, 2.0f,
                C2D_Color32(255, 255, 255, 255),
                C2D_Color32(0, 0, 0, 220));
        }
    }
}

static void campaign_draw_bottom(void) {
    if (campaign_chester_ufo_active()) {
        if (g_campaign_chester_state == CAMP_CHESTER_UFO_BLACK) {
            draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H, COL_BLACK);
            return;
        }
        draw_bot_wall();
        draw_panel(6.0f, 4.0f, 308.0f, 232.0f);
        if (g_campaign_chester_state == CAMP_CHESTER_UFO_DIALOG &&
            g_campaign_dialog_index < g_campaign_dialog_count) {
            const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
            campaign_draw_dialog_box(line, campaign_dialog_visible_count(line),
                                     g_campaign_dialog_start_frame, true);
        }
        return;
    }
    if (g_campaign_result == 7) {
        campaign_draw_conspiracy_bottom();
        return;
    }
    if (g_campaign_result == 8 && g_campaign_jail_phase >= 2) {
        draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H,
                  C2D_Color32(0, 0, 0, 255));
        return;
    }
    if (g_campaign_result == 9 && g_campaign_death_phase >= 2) {
        draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H,
                  C2D_Color32(0, 0, 0, 255));
        return;
    }
    draw_bot_wall();
    draw_panel(6.0f, 4.0f, 308.0f, 232.0f);
    if (g_campaign_result == CAMP_END_EMPLOYEE) {
        campaign_draw_employee_bottom();
        return;
    }
    if (g_campaign_result == CAMP_END_HENRY) {
        campaign_draw_henry_bottom();
        return;
    }
    Font *fs = font_get("small");
    if (g_campaign_phone_state != CAMP_PHONE_CLOSED) {
        campaign_phone_draw();
        return;
    }
    if (g_campaign_3312_protocol_open) {
        campaign_3312_draw();
        return;
    }
    if (g_campaign_result == 2 || g_campaign_result == 3 ||
        g_campaign_result == 4) {
        campaign_draw_end_screen_bottom();
        return;
    }
    if (g_paper_zoom < 0 && g_campaign_result == 0)
        draw_button(campaign_back_rect(), "paper_small", "X", "small", 0.8f,
                    0.0f, ui_down(UI_BACK), false);

    if (g_campaign_result == 1 || g_campaign_result == 6) {
        if (g_campaign_result == 1) {
            text_draw_wrap(fs,
                L("Ya no hay más solicitantes, pero aún puedes realizar llamadas. ¿Quieres terminar el día ya?",
                  "There are no more applicants, but you can still make calls. Do you want to end the day now?"),
                27.0f, 67.0f, 268.0f, 5.0f, COL_TEXT, 1, 0.82f);
            draw_button(rect_make(28.0f, 151.0f, 122.0f, 42.0f), "paper_btn",
                        L("Sí", "Yes"), "body", 0.78f, 0.0f,
                        false, false);
            draw_button(rect_make(170.0f, 151.0f, 122.0f, 42.0f), "paper_btn",
                        L("No", "No"), "body", 0.78f, 0.0f,
                        false, false);
        } else {
            draw_button(campaign_next_rect(), "paper_btn", L("Siguiente", "Next"),
                        "body", 0.75f, 0.0f, ui_down(UI_CAMPAIGN_NEXT), false);
        }
        return;
    }
    if (g_campaign_chester_state == CAMP_CHESTER_INPUT) {
        campaign_chester_draw_input();
        return;
    }
    if (g_campaign_chester_state == CAMP_CHESTER_CHOICE) {
        campaign_chester_draw_choice();
        return;
    }
    if (g_campaign_question_menu_open) {
        campaign_draw_question_menu();
        return;
    }
    const CampaignVisitor *v = &g_visitors[g_visitor_index];
    const NeighborRec *n = &v->evidence;
    const char *paper_tex[6] = {
        "c_doc_list_page", "c_doc_id", "c_doc_paper_page", "c_doc_paper_page",
        "c_doc_paper_page", "c_doc_folder"
    };
    /* Portadas exteriores originales para los documentos sin abrir. Al
     * tocar uno se abre su vista interior (paper_tex), como antes. */
    static const char *const unopened_tex[6] = {
        "c_off_today", "c_off_id", "c_off_entry", NULL,
        "c_off_checklist", "c_off_folder"
    };
    char item[96];
    char photo[48];
    campaign_photo_name(v->neighbor, photo, sizeof(photo));
    if (g_paper_zoom < 0) {
    for (int i = 0; i < 6; i++) {
        if (i == 3) continue;
        if (g_campaign_actor_motion != CAMP_ACTOR_PRESENT &&
            (i == 1 || i == 2)) continue;
        if ((i == 1 && !v->id_visible) || (i == 2 && !v->entry_visible)) continue;
        CampaignPaper *p = &g_campaign_papers[i];
        if (g_paper_drag == i) draw_rect(p->x + 2, p->y + 3, p->w, p->h, COL_SHADOW);
        draw_tex(tex_get(unopened_tex[i]), p->x, p->y, p->w, p->h);
    }
    if (g_campaign_clown_call_unlocked) {
        const Rect clue = clown_paper_button_rect();
        draw_tex(tex_get("c_off_clown_paper"), clue.x, clue.y,
                 clue.w, clue.h);
    }
    if (g_campaign_question >= 0 || g_campaign_greeting_active ||
        g_campaign_response_active ||
        g_campaign_chester_state == CAMP_CHESTER_QUESTION ||
        g_campaign_chester_state == CAMP_CHESTER_FEEDBACK ||
        g_campaign_chester_state == CAMP_CHESTER_WIN_TEXT ||
        g_campaign_chester_state == CAMP_CHESTER_BADGE_TEXT ||
        g_campaign_chester_state == CAMP_CHESTER_NO_TEXT ||
        g_campaign_3312_dialog_active ||
        (g_tutorial && tutorial_dialog_visible()) ||
        (g_campaign_result == 8 && g_campaign_jail_phase == 1) ||
        (g_campaign_result == 9 && g_campaign_death_phase == 1) ||
        (g_campaign_agent_intro && g_campaign_agent_intro_started &&
         !g_campaign_agent_departing)) {
        const char *line = g_campaign_dialog_index < g_campaign_dialog_count
            ? g_campaign_dialog_lines[g_campaign_dialog_index] : "";
        /* Text_Box.tscn defaults: Nacho 35px, line_spacing=-15,
         * panel scale 1.2. Campaign does not call Text_Box.set_font(). */
        campaign_draw_dialog_box(line, campaign_dialog_visible_count(line),
                                 g_campaign_dialog_start_frame,
                                 !g_campaign_dialog_no_next);
    }
    /* El checklist pequeño es solo la portada; el texto completo va al hacer zoom. */
    }
    if (g_paper_zoom >= 0) {
        draw_rect(0, 0, BOT_W, BOT_H, COL_WALL_D);
        if (g_paper_zoom == 1) {
            draw_tex(tex_get(paper_tex[1]), 8.0f, 19.0f, 304.0f, 202.0f);
        } else if (g_paper_zoom == 0) {
            const float scale = today_list_scale();
            draw_tex(tex_get("c_doc_list_page"), 0.0f, -g_paper_scroll_y,
                     (float)BOT_W, 1140.0f * scale);
        } else if (g_paper_zoom == 2 || g_paper_zoom == 4) {
            const float scale = checklist_scale();
            draw_tex(tex_get("c_doc_tall_page"), 0.0f, -g_paper_scroll_y,
                     (float)BOT_W, 1206.0f * scale);
            draw_tex(tex_get("c_doc_tall_border"), 43.5f * scale,
                     45.0f * scale - g_paper_scroll_y,
                     820.0f * scale, 1107.0f * scale);
        } else if (g_paper_zoom == 6) {
            const float scale = checklist_scale();
            draw_tex(tex_get("c_doc_tall_page"), 0.0f, -g_paper_scroll_y,
                     (float)BOT_W, 1206.0f * scale);
        } else if (g_paper_zoom == 5) {
            const float scale = folder_scale();
            const float top = (BOT_H - 1156.0f * scale) * 0.5f;
            draw_tex(tex_get("c_folder_base"), 0.0f, top,
                     1724.0f * scale, 1156.0f * scale);
            snprintf(item, sizeof(item), "c_folder_floor_%02d", g_folder_floor);
            draw_tex(tex_get(item), 70.666636f * scale,
                     top - 6.222195f * scale,
                     1685.0f * 0.95f * scale, 1211.0f * 0.95f * scale);
            snprintf(item, sizeof(item), "c_folder_apt_%02d", g_folder_apartment);
            draw_tex(tex_get(item), (17.333303f + 76.444435f * 0.93f) * scale,
                     top + (13.777812f + 128.00002f * 0.835f) * scale,
                     1685.0f * 0.93f * scale, 1211.0f * 0.835f * scale);
        }
        if (g_paper_zoom == 0) {
            Font *ff = font_get("funny");
            const float scale = today_list_scale();
            const float scroll = g_paper_scroll_y;
            for (int i = 0; i < g_today_count; i++) {
                const NeighborRec *listed = &g_neighbors[g_today[i]];
                char listed_photo[48];
                campaign_photo_name(g_today[i], listed_photo, sizeof(listed_photo));
                const int row = i / 3;
                const int column = i % 3;
                const float card_x = (150.0f + column * (173.0f + 60.0f)) * scale;
                const float card_y = (72.5f + row * (219.0f + 130.0f)) * scale - scroll;
                const float card_w = 173.0f * scale;
                const float card_h = 219.0f * scale;
                draw_tex(tex_get(g_tutorial ? "c_photo_agent" : listed_photo),
                         card_x, card_y, card_w, card_h);

                const float label_scale = 30.0f * scale / 16.0f;
                const float line_h = ff->line_h * label_scale;
                const float label_x = card_x - 13.5f * scale;
                const float label_w = 200.0f * scale;
                const float label_y = card_y + 225.0f * scale +
                    (96.0f * scale - 2.0f * line_h) * 0.5f;
                text_draw_center(ff, g_tutorial ? tr("Agent_1314_Name_Text") : listed->name, label_x + label_w * 0.5f,
                                 label_y, COL_TEXT, label_scale);
                text_draw_center(ff, g_tutorial ? "1314" : listed->apartment,
                                 label_x + label_w * 0.5f,
                                 label_y + line_h, COL_TEXT, label_scale);
                if (g_today_crossed[i]) {
                    /* list_photo.tscn: Cross 114x88 con scale (2,3) y pivote
                     * (57.5,44) -> rect (-27.5,-21) de 228x264. Modulate
                     * Color(0.822462,0,0.333954,1) sobre textura gris 112:
                     * RGB final (92,0,37); el tinte solido de citro2d con
                     * blend=1 sustituye el RGB, por eso se pasan ya multiplicados. */
                    draw_tex_tint(tex_get("c_doc_cross"),
                                  card_x - 27.5f * scale,
                                  card_y - 21.0f * scale,
                                  228.0f * scale, 264.0f * scale,
                                  C2D_Color32(92, 0, 37, 255), 1.0f);
                }
            }
        } else if (g_paper_zoom == 1) {
            const float scale = id_scale();
            Font *id_font = font_get("funny");
            const float label_scale = 64.0f * scale / 16.0f;
            const float field_line_h = id_font->line_h * label_scale;
            const float x = 8.0f;
            const float y = 19.0f;
            draw_tex(tex_get(photo),
                     x + (43.5f + 86.5f - 1.31f * 86.5f) * scale,
                     y + (43.5f + 109.5f - 1.31f * 109.5f) * scale,
                     173.0f * 1.31f * scale, 219.0f * 1.31f * scale);
            text_draw(id_font, n->name, x + 291.5f * scale,
                      y + 45.5f * scale + (96.0f * scale - field_line_h) * 0.5f,
                      COL_TEXT, label_scale);
            text_draw(id_font, n->last_name, x + 291.5f * scale,
                      y + 130.5f * scale + (96.0f * scale - field_line_h) * 0.5f,
                      COL_TEXT, label_scale);
            text_draw(id_font, n->id, x + 283.5f * scale,
                      y + 230.5f * scale + (96.0f * scale - field_line_h) * 0.5f,
                      COL_TEXT, label_scale);
            text_draw(id_font, n->exp_date, x + 343.5f * scale,
                      y + 356.5f * scale + (96.0f * scale - field_line_h) * 0.5f,
                      COL_TEXT, label_scale);
            char logo_tex[40];
            if (v->fake_logo == 0) {
                snprintf(logo_tex, sizeof(logo_tex), "c_doc_ddd_logo");
            } else if (v->fake_logo == 1) {
                snprintf(logo_tex, sizeof(logo_tex), "c_doc_ddd_logo_fake");
            } else {
                snprintf(logo_tex, sizeof(logo_tex), "c_doc_ddd_logo_fake_%02d",
                         v->fake_logo);
            }
            /* ID/Logo: offset=(28.5,345.5), pivot=(260,120.5), scale=0.5. */
            draw_tex(tex_get(logo_tex), x + 158.5f * scale,
                     y + 405.75f * scale, 260.0f * scale, 120.5f * scale);
        } else if (g_paper_zoom == 2) {
            Font *doc = font_get("funny");
            Font *hand = font_get("title");
            const float scale = checklist_scale();
            const float scroll = g_paper_scroll_y;
            const float label_scale = 40.0f * scale / 16.0f;
            const float title_scale = 45.0f * scale / 16.0f;
            const float hand_scale = 64.0f * scale / 26.0f;
            const char *heading = tr("Entry_Request_Text");
            const float heading_h = doc->line_h * title_scale;
            text_draw(doc, heading, 85.0f * scale,
                      63.0f * scale - scroll +
                      (80.0f * scale - heading_h) * 0.5f,
                      COL_TEXT, title_scale);

            static const char *label_keys[4] = {
                "Entry_Request_Name_Text", "Entry_Request_Lastname_Text",
                "Entry_Request_Apartment_Text", "Entry_Request_Job_Text"
            };
            static const float label_x[4] = {
                85.0f, 84.61114f, 84.611145f, 84.611145f
            };
            static const float label_y[4] = {
                175.222f, 337.44446f, 497.4445f, 659.6667f
            };
            static const float label_w[4] = { 500.0f, 725.0f, 725.0f, 725.0f };
            static const float value_x[4] = {
                85.0f, 84.61115f, 84.61115f, 84.61115f
            };
            static const float value_y[4] = {
                253.5f, 415.22223f, 575.2223f, 743.00006f
            };
            const char *job = v->fake_entry_job
                ? campaign_fake_job_text(v->neighbor) : tr(n->job);
            const char *values[4] = {
                n->name, n->last_name, n->apartment, job
            };
            for (int field = 0; field < 4; field++) {
                const char *label = tr(label_keys[field]);
                const float label_line_h = doc->line_h * label_scale;
                const float label_top = label_y[field] * scale - scroll +
                    (80.0f * scale - label_line_h) * 0.5f;
                text_draw_center(doc, label,
                    (label_x[field] + label_w[field] * 0.5f) * scale,
                    label_top, COL_TEXT, label_scale);

                const float value_w = 725.0f * scale;
                const float value_h = text_wrap_height(hand, values[field],
                                                        value_w, 0.0f,
                                                        hand_scale);
                const float value_top = value_y[field] * scale - scroll +
                    (80.0f * scale - value_h) * 0.5f;
                text_draw_wrap(hand, values[field], value_x[field] * scale,
                               value_top, value_w, 0.0f, COL_TEXT, 1,
                               hand_scale);
            }
            char entry_logo[40];
            if (v->fake_entry_logo == 0) {
                snprintf(entry_logo, sizeof(entry_logo), "c_doc_ddd_logo");
            } else if (v->fake_entry_logo == 1) {
                snprintf(entry_logo, sizeof(entry_logo), "c_doc_ddd_logo_fake");
            } else {
                snprintf(entry_logo, sizeof(entry_logo), "c_doc_ddd_logo_fake_%02d",
                         v->fake_entry_logo);
            }
            draw_tex(tex_get(entry_logo), 468.1667f * scale,
                     958.039f * scale - scroll, 364.0f * scale,
                     168.7f * scale);
            char stamp_tex[40];
            if (v->fake_entry_stamp < 0) {
                snprintf(stamp_tex, sizeof(stamp_tex), "c_doc_stamp");
            } else if (v->fake_entry_stamp == 0) {
                snprintf(stamp_tex, sizeof(stamp_tex), "c_doc_stamp_empty");
            } else {
                snprintf(stamp_tex, sizeof(stamp_tex), "c_doc_stamp_fake_%02d",
                         v->fake_entry_stamp);
            }
            draw_tex_rot(tex_get(stamp_tex), 72.05836f * scale,
                         828.408f * scale - scroll, 316.55f * scale,
                         304.85f * scale, v->entry_stamp_rotation);
        } else if (g_paper_zoom == 3) {
            /* El póster original ya incluye su propio rótulo. */
        } else if (g_paper_zoom == 4) {
            Font *ff = font_get("funny");
            const float scale = checklist_scale();
            const float body_scale = 32.0f * scale / 16.0f;
            const float title_scale = 45.0f * scale / 16.0f;
            const float scroll = g_paper_scroll_y;
            const char *title = tr("Checklist_Title_Text");
            const float title_h = ff->line_h * title_scale;
            text_draw(ff, title, 81.27781f * scale,
                      69.66669f * scale - scroll +
                      (80.0f * scale - title_h) * 0.5f,
                      COL_TEXT, title_scale);
            const char *rule_list = g_campaign_day < 3 ? "Checklist_12_List_Text" :
                (g_campaign_day < 5 ? "Checklist_123_List_Text" : "Checklist_Complete_List_Text");
            const float body_x = 76.83337f * scale;
            const float body_w = 750.0f * scale;
            const char *intro = tr("Checklist_Text_01");
            const float intro_h = text_wrap_height(ff, intro, body_w, 0.0f,
                                                    body_scale);
            text_draw_wrap(ff, intro, body_x,
                           163.00002f * scale - scroll +
                           (300.0f * scale - intro_h) * 0.5f,
                           body_w, 0.0f, COL_TEXT, 1, body_scale);

            const char *closing = tr("Checklist_Text_02");
            const float closing_h = text_wrap_height(ff, closing, body_w,
                                                      0.0f, body_scale);
            text_draw_wrap(ff, closing, body_x,
                           294.11115f * scale - scroll +
                           (160.0f * scale - closing_h) * 0.5f,
                           body_w, 0.0f, C2D_Color32(134, 0, 0, 255), 1,
                           body_scale);

            const char *requirements = tr(rule_list);
            text_draw_wrap(ff, requirements, 91.27781f * scale,
                           418.55557f * scale - scroll, 725.0f * scale,
                           0.0f, COL_TEXT, 0, body_scale);

            const char *warning = tr("Checklist_Text_03");
            const float warning_h = text_wrap_height(ff, warning, body_w,
                                                      0.0f, body_scale);
            text_draw_wrap(ff, warning, body_x,
                           935.2223f * scale - scroll +
                           (180.0f * scale - warning_h) * 0.5f,
                           body_w, 0.0f, C2D_Color32(134, 0, 0, 255), 1,
                           body_scale);
        } else if (g_paper_zoom == 6) {
            Font *ff = font_get("funny");
            const float scale = checklist_scale();
            const float scroll = g_paper_scroll_y;
            const char *title = campaign_named_text("clown.title");
            const char *body = campaign_named_text("clown.body");
            const float title_scale = 64.0f * scale / 16.0f;
            const float body_scale = 40.0f * scale / 16.0f;
            const float title_x = 79.05559f * scale;
            const float title_y = 43.000015f * scale - scroll;
            const float title_w = 750.0f * scale;
            const float title_h = 300.0f * scale;
            const float title_text_h = text_wrap_height(ff, title, title_w,
                                                         0.0f, title_scale);
            draw_tex(tex_get("c_doc_clown_image"),
                     27.944458f * scale, 341.88892f * scale - scroll,
                     842.0f * scale, 458.0f * scale);
            text_draw_wrap(ff, title, title_x,
                title_y + (title_h - title_text_h) * 0.5f, title_w, 0.0f,
                C2D_Color32(75, 0, 64, 255), 1, title_scale);
            const float body_x = 66.8334f * scale;
            const float body_y = 784.11115f * scale - scroll;
            const float body_w = 775.0f * scale;
            const float body_h = 350.0f * scale;
            const float body_text_h = text_wrap_height(ff, body, body_w,
                                                        0.0f, body_scale);
            text_draw_wrap(ff, body, body_x,
                body_y + (body_h - body_text_h) * 0.5f, body_w, 0.0f,
                COL_TEXT, 1, body_scale);
        } else {
            static const int residents[12][2] = {
                {0,1}, {2,3}, {4,-1}, {5,6}, {7,8}, {9,-1},
                {10,-1}, {11,12}, {13,14}, {15,-1}, {16,17}, {18,19}
            };
            int apartment_index = (g_folder_floor - 1) * 4 + g_folder_apartment - 1;
            static const char *apartment_phone[12] = {
                "1152", "2668", "5513", "6996", "5123", "7332",
                "6431", "1346", "1425", "4122", "4242", "4258"
            };
            Font *ff = font_get("funny");
            for (int floor = 0; floor < 3; floor++) {
                static const char *floor_labels[3] = { "F01", "F02", "F03" };
                Rect r = folder_floor_button(floor);
                float label_scale = 64.0f * folder_scale() / 16.0f;
                float label_y = r.y + (r.h - ff->line_h * label_scale) * 0.5f;
                text_draw_center(ff, floor_labels[floor], r.x + r.w * 0.5f,
                                 label_y, COL_TEXT, label_scale);
            }
            for (int apt = 1; apt <= 4; apt++) {
                char apt_label[3] = {'0', (char)('0' + apt), '\0'};
                Rect r = folder_apartment_button(apt - 1);
                float label_scale = 45.0f * folder_scale() / 16.0f;
                float label_y = r.y + (r.h - ff->line_h * label_scale) * 0.5f;
                text_draw_center(ff, apt_label, r.x + r.w * 0.5f,
                                 label_y, COL_TEXT, label_scale);
            }
            /* Texto pequeno de la ficha: atlas de 10 px con sus propias medidas
             * (sin reescalar) para que no salga borroso ni mal espaciado. */
            Font *fine = font_get("funny_10");
            if (!fine) fine = ff;
            const float label_x0 = 149.55553f * folder_scale();
            const char *phone_label = L("Número de Teléfono:", "Phone Number:");
            text_draw(fine, phone_label, label_x0, folder_y(220.44447f) - 2.0f,
                      COL_TEXT, 1.0f);
            text_draw(fine, apartment_phone[apartment_index],
                      fmaxf((1724.0f * 0.5f - 173.55554f) * folder_scale(),
                            label_x0 + text_width(fine, phone_label, 1.0f) + 5.0f),
                      folder_y(220.44447f) - 2.0f, COL_TEXT, 1.0f);
            /* Adaptacion 3DS de legibilidad de la ficha en la pantalla tactil
             * 320x240: fotos, datos y reglas se amplian y reparten dentro del
             * papel. El sello y el logo de D.D.D. conservan su rectangulo
             * exacto; los textos no entran en el sello (ver docs/ADAPTACIONES.md). */
            const float scale = folder_scale();
            const float top = (BOT_H - 1156.0f * scale) * 0.5f;
            const float info_photo_scale = 1.8f;
            const float photo_w = 173.001f * info_photo_scale * scale;
            const float photo_h = 219.0f * info_photo_scale * scale;
            static const float photo_x[2] = { 20.0f, 174.0f };
            static const float details_x[2] = { 20.0f, 153.0f };
            const float photo_top = 64.5f;
            const float info_top = 71.5f;
            const float info_row_h = 17.5f;
            const float details_top = 141.0f;
            const float info_scale = 52.0f * scale / 16.0f;
            const float job_wrap_w = 480.0f * scale;
            const float details_wrap_w = 700.0f * scale;
            for (int slot = 0; slot < 2; slot++) {
                int resident = residents[apartment_index][slot];
                if (resident < 0) continue;
                const NeighborRec *profile = &g_neighbors[resident];
                const float px = photo_x[slot];
                const float text_x = px + photo_w + 3.0f;
                char profile_photo[48];
                campaign_photo_name(resident, profile_photo, sizeof(profile_photo));
                draw_tex(tex_get(profile_photo), px, photo_top, photo_w, photo_h);
                text_draw(ff, profile->name, text_x, info_top,
                          COL_TEXT, info_scale);
                text_draw(ff, profile->last_name, text_x,
                          info_top + info_row_h, COL_TEXT, info_scale);
                text_draw_wrap(ff, tr(profile->job), text_x,
                               info_top + 2.0f * info_row_h, job_wrap_w,
                               0.0f, COL_TEXT, 0, info_scale);
                if (g_campaign_day > 2)
                    text_draw(ff, profile->id, text_x,
                              info_top + 3.0f * info_row_h,
                              COL_TEXT, info_scale);
                text_draw_wrap(fine, tr(profile->details), details_x[slot],
                               details_top, slot ? 102.0f : details_wrap_w,
                               -1.0f, COL_TEXT, 0, 1.0f);
                if (!g_neighbor_alive[resident]) {
                    /* Cross_01/02: Folder_exit_button_hover.png dibujado con
                     * escala (3,3), pivote (57,44) y modulate (165,0,22);
                     * gris 112 x modulate = tinte premultiplicado (72,0,10).
                     * Se escala con la foto para seguir centrado sobre ella. */
                    static const float cross_rel_x[2] = {
                        -45.97223f, -40.9722f
                    };
                    static const float cross_rel_y[2] = {
                        20.30554f, 9.1944f
                    };
                    const float cross_scale =
                        scale * info_photo_scale / 1.5f;
                    draw_tex_tint(tex_get("c_calendar_cross"),
                                  px + cross_rel_x[slot] * cross_scale,
                                  photo_top + cross_rel_y[slot] * cross_scale,
                                  342.0f * cross_scale,
                                  264.0f * cross_scale,
                                  C2D_Color32(72, 0, 10, 255), 1.0f);
                }
            }
            draw_tex(tex_get("c_doc_ddd_logo"), 1377.3334f * scale,
                     top + 196.00003f * scale, 520.0f * 0.5f * scale,
                     241.0f * 0.5f * scale);
            draw_tex(tex_get("c_doc_stamp"), 1385.111f * scale,
                     top + 870.4445f * scale, 487.0f * 0.55f * scale,
                     469.0f * 0.55f * scale);
        }
        if (g_paper_zoom == 6) {
            Rect r = clown_paper_close_rect();
            draw_tex(tex_get("c_doc_tall_close"), r.x, r.y, r.w, r.h);
        } else if (g_paper_zoom == 5) {
            Rect r = folder_rect(1619.7778f, 18.000015f,
                                 114.0f * 0.8f, 88.0f * 0.8f);
            draw_tex(tex_get("c_doc_close"), r.x, r.y, r.w, r.h);
        } else if (g_paper_zoom == 4) {
            Rect r = checklist_close_rect();
            draw_tex(tex_get("c_doc_tall_close"), r.x, r.y, r.w, r.h);
        } else if (g_paper_zoom == 2) {
            Rect r = entry_close_rect();
            draw_tex(tex_get("c_doc_tall_close"), r.x, r.y, r.w, r.h);
        } else if (g_paper_zoom == 0) {
            Rect r = today_list_close_rect();
            draw_tex(tex_get("c_doc_tall_close"), r.x, r.y, r.w, r.h);
        } else if (g_paper_zoom == 1) {
            Rect r = id_close_rect();
            draw_tex(tex_get("c_doc_tall_close"), r.x, r.y, r.w, r.h);
        } else {
            draw_tex(tex_get("c_doc_close"), 270.0f, 7.0f, 14.0f, 14.0f);
        }
        return;
    }

}

/* ------------------------------------------------------------------ */
/* Medidor TEMPORAL de memoria/VRAM (Select+Start)                     */
/* ------------------------------------------------------------------ */
/* Instrumentacion de desarrollo, no existe en el juego original. Muestra
 * RAM de aplicacion usada/total y pico, heap lineal libre/usado/pico
 * (diferencia contra la linea base tras inicializar servicios), VRAM libre
 * y numero/bytes/pico de texturas de la cache. Los valores de Azahar son
 * provisionales: la medicion oficial sera en old 3DS. */
static bool g_debug_mem_visible = false;
static bool g_debug_mem_ready = false;
static u32 g_debug_mem_app_peak = 0;
static u32 g_debug_mem_linear_base = 0;
static u32 g_debug_mem_linear_peak = 0;
static u32 g_debug_mem_vram_min_free = 0;

static void debug_mem_sample(void);

static void debug_mem_init(void) {
    g_debug_mem_linear_base = linearSpaceFree();
    g_debug_mem_vram_min_free = vramSpaceFree();
    g_debug_mem_ready = true;
    debug_mem_sample();
}

static void debug_mem_sample(void) {
    if (!g_debug_mem_ready) return;
    const u32 app_used = osGetMemRegionUsed(MEMREGION_APPLICATION);
    if (app_used > g_debug_mem_app_peak) g_debug_mem_app_peak = app_used;
    const u32 lin_free = linearSpaceFree();
    const u32 lin_used = g_debug_mem_linear_base > lin_free
        ? g_debug_mem_linear_base - lin_free : 0u;
    if (lin_used > g_debug_mem_linear_peak) g_debug_mem_linear_peak = lin_used;
    const u32 vram_free = vramSpaceFree();
    if (vram_free < g_debug_mem_vram_min_free)
        g_debug_mem_vram_min_free = vram_free;
}

static void debug_mem_draw_top(void) {
    if (!g_debug_mem_visible || !g_debug_mem_ready) return;
    const float x = 8.0f, y = 8.0f, w = 384.0f, h = 76.0f;
    draw_rect(x, y, w, h, C2D_Color32(10, 8, 12, 225));
    draw_rect(x, y, w, 1.0f, C2D_Color32(235, 185, 70, 255));
    draw_rect(x, y + h - 1.0f, w, 1.0f, C2D_Color32(235, 185, 70, 255));
    Font *f = font_get("small");
    if (!f) return;

    const unsigned long app_used =
        (unsigned long)(osGetMemRegionUsed(MEMREGION_APPLICATION) / 1024u);
    const unsigned long app_total =
        (unsigned long)(osGetMemRegionSize(MEMREGION_APPLICATION) / 1024u);
    const unsigned long app_peak = (unsigned long)(g_debug_mem_app_peak / 1024u);
    const unsigned long lin_free = (unsigned long)(linearSpaceFree() / 1024u);
    const unsigned long lin_peak = (unsigned long)(g_debug_mem_linear_peak / 1024u);
    const unsigned long vram_free = (unsigned long)(vramSpaceFree() / 1024u);
    const unsigned long vram_min = (unsigned long)(g_debug_mem_vram_min_free / 1024u);
    u32 tex_count = 0, tex_bytes = 0, tex_peak = 0;
    gfx_mem_stats(&tex_count, &tex_bytes, &tex_peak);

    /* La fuente small se dibuja a escala 1.0 (glifos de 9 px, sin
     * interpolacion) para que las cifras sean nitidas en 400x240. */
    char l1[96], l2[96], l3[96], l4[96];
    snprintf(l1, sizeof(l1), "RAM app: %lu/%lu KB  pico %lu KB",
             app_used, app_total, app_peak);
    snprintf(l2, sizeof(l2),
             "Heap lin: libre %lu KB  pico usado %lu KB", lin_free, lin_peak);
    snprintf(l3, sizeof(l3), "VRAM libre %lu KB (min %lu)",
             vram_free, vram_min);
    snprintf(l4, sizeof(l4), "Texturas %lu: %lu KB  pico %lu KB",
             (unsigned long)tex_count, (unsigned long)(tex_bytes / 1024u),
             (unsigned long)(tex_peak / 1024u));

    text_draw(f, "MEMORIA TEMPORAL (Select+Start)", x + 8.0f, y + 3.0f,
              C2D_Color32(255, 214, 120, 255), 1.0f);
    const u32 col = C2D_Color32(240, 236, 228, 255);
    text_draw(f, l1, x + 8.0f, y + 19.0f, col, 1.0f);
    text_draw(f, l2, x + 8.0f, y + 32.0f, col, 1.0f);
    text_draw(f, l3, x + 8.0f, y + 45.0f, col, 1.0f);
    text_draw(f, l4, x + 8.0f, y + 58.0f, col, 1.0f);
}

/* ------------------------------------------------------------------ */
/* BUCLE PRINCIPAL                                                     */
/* ------------------------------------------------------------------ */
#include "tutorial.inc"

static bool tutorial_certificate_visible(void) {
    return tut.overlay == TUTO_CERTIFICATE;
}
static bool tutorial_dialog_visible(void) { return tut.dialog; }
static bool tutorial_phone_enabled(void) { return tut.en_phone; }

/* ------------------------------------------------------------------ */
/* REGISTRO: album de carteles de Se busca (Record.tscn)              */
/* Arriba el cartel elegido; abajo los 32. Los no descubiertos se     */
/* ocultan, igual que en el original.                                  */
/* ------------------------------------------------------------------ */
#define RECORD_POSTERS 32
static int g_record_selected = 0;

static void record_album_name(int i, char *out, size_t size) {
    snprintf(out, size, "c_wanted_%02d", i + 1);
}

static void record_album_open(void) {
    campaign_poster_archive_read();
    g_record_selected = 0;
    for (int i = RECORD_POSTERS - 1; i >= 0; i--)
        if (g_campaign_poster_seen[i]) g_record_selected = i;
}

static void record_album_close(void) {
    char name[24];
    for (int i = 0; i < RECORD_POSTERS; i++) {
        record_album_name(i, name, sizeof(name));
        tex_release(name);
    }
    app.popup = POP_NONE;
}

static Rect record_album_cell(int i) {
    return rect_make(9.0f + (float)(i % 8) * 38.0f,
                     24.0f + (float)(i / 8) * 46.0f, 34.0f, 44.0f);
}

static Rect record_album_back_rect(void) {
    return rect_make(110.0f, 211.0f, 100.0f, 25.0f);
}

static void record_album_update(const Input *in) {
    int next = g_record_selected;
    if (in->kDown & KEY_LEFT) next -= 1;
    if (in->kDown & KEY_RIGHT) next += 1;
    if (in->kDown & KEY_UP) next -= 8;
    if (in->kDown & KEY_DOWN) next += 8;
    for (int i = 0; in->touch_up && i < RECORD_POSTERS; i++)
        if (rect_has(record_album_cell(i), (float)in->tx, (float)in->ty))
            next = i;
    next = (next + RECORD_POSTERS) % RECORD_POSTERS;
    if (next != g_record_selected) {
        g_record_selected = next;
        audio_sfx("sfx_paper");
    }
    if (ui_tap(in, UI_RECORD_BACK, record_album_back_rect()) ||
        (in->kDown & KEY_B)) {
        audio_sfx("sfx_click");
        record_album_close();
    }
}

static void record_album_draw_top(void) {
    draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H,
              C2D_Color32(84, 40, 56, 255));
    if (g_campaign_poster_seen[g_record_selected]) {
        char name[24];
        record_album_name(g_record_selected, name, sizeof(name));
        draw_tex(tex_get(name), 113.0f, 8.0f, 174.0f, 224.0f);
        return;
    }
    draw_panel(113.0f, 8.0f, 174.0f, 224.0f);
    text_draw_wrap(font_get("large"), "?", 113.0f, 70.0f, 174.0f, 0.0f,
                   COL_TEXT, 1, 2.0f);
    text_draw_wrap(font_get("small"),
                   L("Cartel sin descubrir", "Poster not found yet"),
                   123.0f, 160.0f, 154.0f, 2.0f, COL_TEXT, 1, 1.0f);
}

static void record_album_draw_bottom(void) {
    draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H,
              C2D_Color32(84, 40, 56, 255));
    int found = 0;
    for (int i = 0; i < RECORD_POSTERS; i++) {
        const Rect r = record_album_cell(i);
        if (i == g_record_selected)
            draw_rect(r.x - 2.0f, r.y - 2.0f, r.w + 4.0f, r.h + 4.0f,
                      C2D_Color32(246, 214, 120, 255));
        if (g_campaign_poster_seen[i]) {
            char name[24];
            record_album_name(i, name, sizeof(name));
            draw_tex(tex_get(name), r.x, r.y, r.w, r.h);
            found++;
        } else {
            draw_rect(r.x, r.y, r.w, r.h, C2D_Color32(45, 22, 32, 255));
            text_draw_wrap(font_get("small"), "?", r.x, r.y + 14.0f, r.w,
                           0.0f, C2D_Color32(200, 180, 170, 255), 1, 1.0f);
        }
    }
    char count[48];
    snprintf(count, sizeof(count), "%s %02d/%d",
             L("Carteles", "Posters"), found, RECORD_POSTERS);
    text_draw_wrap(font_get("small"), count, 0.0f, 5.0f, (float)BOT_W, 0.0f,
                   C2D_Color32(240, 226, 210, 255), 1, 1.0f);
    const Rect back = record_album_back_rect();
    campaign_draw_flat_button(back.x, back.y, back.w, back.h,
        L("Volver (B)", "Back (B)"), 0.62f, 1.5f, 2.0f, 1.0f, 1.0f);
}

static void app_update(const Input *in) {
    update_transition();
    if (app.trans_dir != 0) return;

    if (app.popup == POP_TUTORIAL) {
        if (ui_tap(in, UI_TUTORIAL_START,
                   rect_make(94.0f, 143.0f, 132.0f, 34.0f))) {
            app.popup = POP_NONE;
            audio_sfx("sfx_click");
            film_start();
            change_screen(SCR_FILM);
        } else if (ui_tap(in, UI_TUTORIAL_CANCEL,
                          campaign_select_cancel_rect()) ||
                   (in->kDown & KEY_B)) {
            app.popup = POP_NONE;
            audio_sfx("sfx_click");
        }
        return;
    }

    if (app.popup == POP_CAMPAIGN) {
        if (g_campaign_save_available &&
            ui_tap(in, UI_CAMPAIGN_SAVE_CONTINUE,
                   campaign_select_continue_rect())) {
            app.popup = POP_NONE;
            if (campaign_resume_saved()) {
                audio_sfx("sfx_click");
                audio_music("music_background");
                change_screen(SCR_CAMPAIGN);
            }
        } else if (ui_tap(in, UI_CAMPAIGN_SAVE_NEW,
                          campaign_select_new_rect())) {
            audio_sfx("sfx_click");
            if (g_campaign_save_available) {
                app.popup = POP_CAMPAIGN_RESET;
            } else {
                app.popup = POP_NONE;
                campaign_start();
                campaign_checkpoint_write();
                audio_music("music_background");
                change_screen(SCR_CAMPAIGN);
            }
        } else if (ui_tap(in, UI_CAMPAIGN_SAVE_CANCEL,
                          campaign_select_cancel_rect()) ||
                   (in->kDown & KEY_B)) {
            app.popup = POP_NONE;
            audio_sfx("sfx_click");
        }
        return;
    }
    if (app.popup == POP_CAMPAIGN_RESET) {
        if (ui_tap(in, UI_CAMPAIGN_CONFIRM_YES, campaign_reset_yes_rect())) {
            app.popup = POP_NONE;
            audio_sfx("sfx_accept");
            campaign_start();
            campaign_checkpoint_write();
            audio_music("music_background");
            change_screen(SCR_CAMPAIGN);
        } else if (ui_tap(in, UI_CAMPAIGN_CONFIRM_NO,
                          campaign_reset_no_rect()) ||
                   (in->kDown & KEY_B)) {
            app.popup = POP_CAMPAIGN;
            audio_sfx("sfx_click");
        }
        return;
    }
    if (app.popup == POP_RECORD) {
        record_album_update(in);
        return;
    }
    if (app.popup == POP_WIPE_DATA) {
        if (ui_tap(in, UI_CAMPAIGN_CONFIRM_YES, campaign_reset_yes_rect())) {
            game_data_wipe();
        } else if (ui_tap(in, UI_CAMPAIGN_CONFIRM_NO,
                          campaign_reset_no_rect()) ||
                   (in->kDown & KEY_B)) {
            app.popup = POP_NONE;
            audio_sfx("sfx_click");
        }
        return;
    }
    if (app.popup != POP_NONE) {
        if (ui_tap(in, UI_POPUP_OK, popup_ok_rect()) || (in->kDown & KEY_B)) {
            app.popup = POP_NONE;
            audio_sfx("sfx_click");
        }
        return;
    }

    switch (app.screen) {
        case SCR_TITLE:    title_update(in); break;
        case SCR_MENU:     menu_update(in); break;
        case SCR_MODES:    modes_update(in); break;
        case SCR_SETTINGS: settings_update(in); break;
        case SCR_CREDITS:  credits_update(in); break;
        case SCR_CAMPAIGN:
            if (g_tutorial) tutorial_update(in);
            else campaign_update(in);
            break;
        case SCR_FILM:     film_update(in); break;
    }
}

/* Pause.tscn Panel: StyleBoxFlat por defecto (0.1,0.1,0.1,0.6) modulado
 * por Color(1,0,0.6667) = (26,0,17,153). */
static u32 campaign_pause_tint(void) {
    return C2D_Color32(26, 0, 17, 153);
}

static void campaign_draw_pause_top(void) {
    if (app.screen != SCR_CAMPAIGN || !g_campaign_pause_open) return;
    draw_rect(0.0f, 0.0f, TOP_W, TOP_H, campaign_pause_tint());
}

static void campaign_draw_pause_bottom(void) {
    if (app.screen != SCR_CAMPAIGN || !g_campaign_pause_open) return;
    const float s = campaign_pause_scale();
    draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H, campaign_pause_tint());
    draw_tex(tex_get("c_off_holder"), 10.0f, 7.0f, 300.0f, 225.8f);

    /* Holder/TextureRect DDD_logo: (209,45)-(729,286) dentro del holder.
     * El t3x 256x224 conserva el logo en la banda alpha y52..171; se mapea
     * esa banda visible al rect destino para no deformar el logo. */
    const float logo_x = 10.0f + 209.0f * s;
    const float logo_y = 7.0f + 45.0f * s;
    const float logo_w = 520.0f * s;
    const float logo_h = 241.0f * s;
    const float logo_draw_h = logo_h * 224.0f / (171.0f - 52.0f);
    const float logo_draw_y = logo_y - 52.0f * logo_draw_h / 224.0f;
    draw_tex(tex_get("c_doc_ddd_logo"), logo_x, logo_draw_y,
             logo_w, logo_draw_h);

    const float label_scale = 32.0f * s / 16.0f;
    const float outline = 20.0f * s;
    const float border_width = 5.0f * s;
    const float corner_radius = 10.0f * s;
    const float shadow_offset = 3.0f * s;
    static const char *const label_keys[3] = {
        "Continue_Button_Text", "Settings_Button_Text", "Menu_Button_Text"
    };
    static const int label_ids[3] = {
        UI_CAMPAIGN_PAUSE_CONTINUE, UI_CAMPAIGN_PAUSE_SETTINGS,
        UI_CAMPAIGN_PAUSE_MENU
    };
    for (int i = 0; i < 3; i++) {
        campaign_draw_pause_button(campaign_pause_button_rect(i),
            tr(label_keys[i]), "funny", label_scale, outline,
            border_width, corner_radius, shadow_offset,
            ui_down(label_ids[i]));
    }

    if (g_campaign_pause_confirm) {
        draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H,
                  C2D_Color32(0, 0, 0, 140));
        draw_panel(6.0f, 4.0f, 308.0f, 232.0f);
        /* Confirmacion de salida: adaptacion aprobada (Pause.tscn original
         * vuelve al menu sin preguntar). Texto ES/EN en cuerpo 0.75, 236 px
         * de ancho util: 2 lineas en ambos idiomas. */
        text_draw_wrap(font_get("body"),
            g_tutorial
                ? L("¿Seguro que quieres volver al menú? El tutorial empezará de nuevo.",
                    "Are you sure you want to go back to the menu? The tutorial will start over.")
                : L("¿Seguro que quieres volver al menú? Se perderá el día actual.",
                    "Are you sure you want to go back to the menu? The current day will be lost."),
            62.0f, 74.0f, 236.0f, 3.0f, COL_TEXT, 1, 0.75f);
        campaign_draw_pause_button(campaign_pause_confirm_cancel_rect(),
            tr("Cancel_Button_Text"), "body", 0.75f, 0.0f,
            1.8f, 2.0f, 1.1f,
            ui_down(UI_CAMPAIGN_PAUSE_CONFIRM_CANCEL));
        campaign_draw_pause_button(campaign_pause_confirm_menu_rect(),
            tr("Menu_Button_Text"), "body", 0.75f, 0.0f,
            1.8f, 2.0f, 1.1f,
            ui_down(UI_CAMPAIGN_PAUSE_CONFIRM_MENU));
    }
}

static void draw_top(void) {
    switch (app.screen) {
        case SCR_TITLE:    title_draw_top(); break;
        case SCR_MENU:     menu_draw_top(); break;
        case SCR_MODES:    modes_draw_top(); break;
        case SCR_SETTINGS: settings_draw_top(); break;
        case SCR_CREDITS:  credits_draw_top(); break;
        case SCR_CAMPAIGN: campaign_draw_top(); break;
        case SCR_FILM:     film_draw_top(); break;
    }
    if (app.screen == SCR_CAMPAIGN && g_campaign_achievement_trophy_active)
        campaign_draw_achievement_trophy(g_campaign_achievement_trophy_frame);
    if (app.popup == POP_RECORD) record_album_draw_top();
    campaign_draw_pause_top();
    if (app.trans_alpha > 0.0f) {
        draw_rect(0.0f, 0.0f, TOP_W, TOP_H,
                  C2D_Color32(0, 0, 0, (u8)(app.trans_alpha * 255.0f)));
    }
    /* Overlay global de desarrollo (Select+Start), por encima de todo. */
    debug_mem_draw_top();
}

static void draw_bottom(void) {
    switch (app.screen) {
        case SCR_TITLE:    title_draw_bottom(); break;
        case SCR_MENU:     menu_draw_bottom(); break;
        case SCR_MODES:    modes_draw_bottom(); break;
        case SCR_SETTINGS: settings_draw_bottom(); break;
        case SCR_CREDITS:  credits_draw_bottom(); break;
        case SCR_CAMPAIGN:
            campaign_draw_bottom();
            if (g_tutorial) tutorial_draw_bottom_overlay();
            break;
        case SCR_FILM:     film_draw_bottom(); break;
    }
    campaign_draw_pause_bottom();
    popup_draw_bottom();
    if (app.trans_alpha > 0.0f) {
        draw_rect(0.0f, 0.0f, BOT_W, BOT_H,
                  C2D_Color32(0, 0, 0, (u8)(app.trans_alpha * 255.0f)));
    }
}

/* Si el arranque se detiene en una consola real, la ultima linea dice donde. */
static void boot_log(const char *step) {
    static bool first = true;
    if (first) {
        mkdir("sdmc:/3ds", 0777);
        mkdir(SAVE_DIR, 0777);
    }
    FILE *f = fopen(SAVE_DIR "/boot.log", first ? "w" : "a");
    first = false;
    if (!f) return;
    fprintf(f, "%s\n", step);
    fclose(f);
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    srand((unsigned int)osGetTime());

    /* --- Datos del juego (romfs) antes de inicializar el motor grafico --- */
    boot_log("inicio");
    romfsInit();
    boot_log("romfs");
    if (data_load() != 0) {
        /* Sin datos reales no hay juego que mostrar: mensaje por consola */
        gfxInitDefault();
        consoleInit(GFX_TOP, NULL);
        printf("Error: faltan datos del juego en romfs:/data/\n"
               "Ejecuta en el PC:  python tools/build_romfs.py\n"
               "y vuelve a compilar/copiar la ROM.\n\n"
               "Pulsa START para salir.\n");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gspWaitForVBlank();
        }
        gfxExit();
        romfsExit();
        return 1;
    }

    /* --- Servicios graficos de la consola --- */
    boot_log("datos");
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();

    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    boot_log("video");
    gfx_init();
    boot_log("texturas");

    settings_load();
    tutorial_profile_read();
    lang_set(g_lang);
    boot_log("ajustes");
    audio_init();
    boot_log("audio");
    audio_set_music_vol(g_music);
    audio_set_sfx_vol(g_sfx);

    memset(&app, 0, sizeof(app));
    app.screen = SCR_TITLE;
    title_enter();
    boot_log("titulo");
    debug_mem_init();

    /* --- Bucle principal --- */
    while (aptMainLoop() && !app.quit) {
        Input in;
        input_scan(&in);

        /* Select+Start alterna el medidor temporal de memoria. Se comprueba
         * antes de la salida con Start para que la combinacion no cierre el
         * juego; pulsar Select primero (manteniendolo) y luego Start basta. */
        if ((in.kDown & KEY_START) && (in.kHeld & KEY_SELECT))
            g_debug_mem_visible = !g_debug_mem_visible;
        if ((in.kDown & KEY_START) && !(in.kHeld & KEY_SELECT)) {
            /* Salir del juego desde el menu principal o el titulo */
            if (app.screen == SCR_MENU || app.screen == SCR_TITLE) break;
        }

        audio_update();
        app_update(&in);

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

        C2D_TargetClear(top, COL_WALL);
        C2D_SceneBegin(top);
        draw_top();

        C2D_TargetClear(bot, COL_WALL);
        C2D_SceneBegin(bot);
        draw_bottom();

        C3D_FrameEnd(0);
        debug_mem_sample();
        app.frame++;
    }

    if (g_settings_dirty) settings_save();
    audio_exit();
    tex_clear();
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    romfsExit();
    return 0;
}

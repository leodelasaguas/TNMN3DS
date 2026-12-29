/*
 * tutorial.inc - Modo Tutorial completo (parte de main.c).
 *
 * Sigue Scenes/Film/film.gd, Scenes/Tutorial/game_manager.gd y
 * Objects/Certificate/certificate.gd. Reutiliza la oficina, los documentos, el
 * telefono y la caja de dialogo de la campana.
 */

/* ------------------------------------------------------------------ */
/* Progreso guardado (Record.tutorial_completed / player_name)         */
/* ------------------------------------------------------------------ */
static void tutorial_profile_read(void) {
    FILE *fp = fopen(TUTORIAL_SAVE_FILE, "r");
    if (!fp) return;
    int done = 0;
    char name[sizeof(g_player_name)] = "";
    if (fscanf(fp, "TNMN-TUTORIAL 1\n%d\n", &done) == 1) {
        g_tutorial_completed = done == 1;
        if (fgets(name, sizeof(name), fp)) {
            name[strcspn(name, "\r\n")] = '\0';
            snprintf(g_player_name, sizeof(g_player_name), "%s", name);
        }
    }
    fclose(fp);
}

static void tutorial_profile_write(void) {
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *fp = fopen(TUTORIAL_SAVE_FILE, "w");
    if (!fp) return;
    fprintf(fp, "TNMN-TUTORIAL 1\n%d\n%s\n", g_tutorial_completed ? 1 : 0,
            g_player_name);
    fclose(fp);
}

/* ------------------------------------------------------------------ */
/* Pelicula introductoria                                              */
/* ------------------------------------------------------------------ */
#define FILM_LOOP_FRAMES 87u     /* 16 fotogramas a 11 fps */

typedef enum {
    FILM_COUNTDOWN = 0, FILM_INTRO, FILM_FLASH, FILM_TALK, FILM_HENRY
} FilmPhase;

static struct {
    FilmPhase phase;
    u32 start;            /* inicio de la fase */
    u32 line_start;
    u32 noise_start;
    u32 sentence_frame;   /* ultimo "siguiente": arranca las animaciones */
    int sentence;         /* sentence_number de film.gd */
    int pips;
    bool talking;
} film;

static const char *const k_film_lines[10] = {
    "Tutorial_01_Text", "Tutorial_02_Text", "Tutorial_03_Text",
    "Tutorial_04_Text", "Tutorial_05_Text", "Tutorial_06_Text",
    "Tutorial_07_Text", "Tutorial_08_Text", "Tutorial_09_Text",
    "Tutorial_10_Text"
};

static Rect film_skip_rect(void) { return rect_make(208.0f, 8.0f, 104.0f, 34.0f); }

static void film_start(void) {
    memset(&film, 0, sizeof(film));
    film.start = app.frame + 20u;   /* tras el fundido de entrada */
    film.noise_start = app.frame;
    audio_music(NULL);
    audio_sfx("sfx_film_noise");
}

static void film_leave(void) {
    audio_voice_talk(false);
    audio_voice_stop();
    audio_sfx_stop("sfx_film_noise");
    tutorial_start();
    change_screen(SCR_CAMPAIGN);
}

static const char *film_line(void) {
    return tr(k_film_lines[film.sentence < 10 ? film.sentence : 9]);
}

static int film_visible_chars(void) {
    return (int)((uint64_t)(app.frame - film.line_start) * 5u / 9u);
}

static void film_set_talking(bool value) {
    if (value == film.talking) return;
    film.talking = value;
    audio_voice_talk(value);
}

static void film_update(const Input *in) {
    if (ui_tap(in, UI_FILM_SKIP, film_skip_rect())) {
        audio_sfx("sfx_accept");
        film_leave();
        return;
    }
    if (app.frame - film.noise_start >= 340u) {
        film.noise_start = app.frame;
        audio_sfx("sfx_film_noise");
    }
    const u32 elapsed = app.frame >= film.start ? app.frame - film.start : 0u;
    switch (film.phase) {
        case FILM_COUNTDOWN: {
            const int loop = (int)(elapsed / FILM_LOOP_FRAMES);
            if (loop > film.pips && loop <= 3) {
                film.pips = loop;
                audio_sfx("sfx_film_pip");
            } else if (loop == 4 && film.pips == 3) {
                film.pips = 4;
                audio_sfx("sfx_film_interference");
            } else if (loop >= 5) {
                film.phase = FILM_INTRO;
                film.line_start = app.frame;
                audio_voice_configure_agent();
            }
            break;
        }
        case FILM_FLASH:
            if (elapsed >= 42u) {             /* Time_Interference 0,7 s */
                film.phase = FILM_TALK;
                film.line_start = app.frame;
                film.sentence_frame = app.frame;
                audio_music("music_tutorial");
                audio_voice_configure(false, false);
                film.talking = false;
            }
            break;
        case FILM_INTRO:
        case FILM_TALK: {
            const int total = campaign_dialog_character_count(film_line());
            const bool typing = film_visible_chars() < total;
            film_set_talking(typing);
            if (typing || !campaign_dialog_continue_tap(in)) break;
            audio_sfx("sfx_accept");
            film.sentence_frame = app.frame;
            film.line_start = app.frame;
            if (film.phase == FILM_INTRO) {
                film.sentence = 1;
                film.phase = FILM_FLASH;
                film.start = app.frame;
                audio_sfx("sfx_film_weird");
                audio_sfx("sfx_film_interference");
            } else if (film.sentence >= 9) {
                film.sentence = 10;
                film.phase = FILM_HENRY;
                film.start = app.frame;
            } else {
                film.sentence++;
            }
            break;
        }
        case FILM_HENRY:
            /* Time_Henry 3 s + Time_End 2 s. */
            if (elapsed >= 300u) film_leave();
            break;
    }
}

static void film_draw_scene_tex(const char *name, float cx, float cy,
                                float w, float h, float scale) {
    w *= scale;
    h *= scale;
    draw_tex(tex_get(name), top_sx(cx) - w * 0.5f, top_sy(cy) - h * 0.5f, w, h);
}

static void film_draw_full(const char *name) {
    draw_tex(tex_get(name), COVER_OFFX, 0.0f, 427.0f, 240.0f);
}

static float film_tween(u32 since, float seconds) {
    return clampf((float)since / (seconds * 60.0f), 0.0f, 1.0f);
}

static void film_draw_top(void) {
    const u32 paper = C2D_Color32(214, 214, 214, 255);
    const u32 ink = C2D_Color32(0, 0, 0, 255);
    const u32 elapsed = app.frame >= film.start ? app.frame - film.start : 0u;
    draw_rect(0.0f, 0.0f, TOP_W, TOP_H, paper);

    if (film.phase == FILM_COUNTDOWN) {
        const int loop = (int)(elapsed / FILM_LOOP_FRAMES);
        if (loop >= 4) {
            draw_rect(0.0f, 0.0f, TOP_W, TOP_H, C2D_Color32(40, 40, 40, 255));
        } else {
            char digit[24];
            const float angle = (float)(elapsed % FILM_LOOP_FRAMES) /
                (float)FILM_LOOP_FRAMES * 6.2831853f - 1.5707963f;
            C2D_DrawLine(200.0f, 120.0f, ink,
                         200.0f + cosf(angle) * 250.0f,
                         120.0f + sinf(angle) * 250.0f, ink, 2.0f, 0.5f);
            film_draw_full("film_crux");
            snprintf(digit, sizeof(digit), "film_digit_%d", 5 - loop);
            draw_tex(tex_get(digit), 200.0f - 64.0f, 120.0f - 96.0f,
                     128.0f, 192.0f);
            if ((loop == 1 || loop == 3) && elapsed % FILM_LOOP_FRAMES < 6u)
                film_draw_full("film_letters");
        }
    } else if (film.phase == FILM_INTRO) {
        film_draw_full(g_lang == LANG_EN ? "film_ddd_en" : "film_ddd_es");
    } else if (film.phase == FILM_FLASH) {
        film_draw_full("film_table");
        if ((elapsed / 12u) & 1u) film_draw_full("film_static");
    } else if (film.phase == FILM_TALK) {
        const int n = film.sentence - 1;    /* frases ya terminadas - 1 */
        const u32 since = app.frame - film.sentence_frame;
        const float t = film_tween(since, 0.5f);
        float human_x = 960.0f, human_y = -250.0f;
        if (n == 1) human_y = campaign_lerp(-250.0f, 350.0f, t);
        else if (n >= 2) { human_y = 350.0f; human_x = 560.0f; }
        if (n == 2) human_x = campaign_lerp(960.0f, 560.0f, t);
        if (n == 4)
            human_x = since < 30u ? campaign_lerp(560.0f, 610.0f, t)
                                  : campaign_lerp(610.0f, -360.0f,
                                        film_tween(since - 30u, 0.1f));
        const float human_w = 400.0f * (2.0f / 9.0f);
        const float human_h = 455.0f * (2.0f / 9.0f);
        if (n >= 1 && n <= 4)
            film_draw_scene_tex("film_human", human_x, human_y,
                                human_w, human_h, 1.0f);
        if (n == 2 && since >= 30u)
            film_draw_scene_tex("film_human",
                campaign_lerp(560.0f, 1360.0f, film_tween(since - 30u, 0.3f)),
                350.0f, human_w, human_h, 1.0f);
        if (n == 3) {
            if (since < 30u)
                film_draw_scene_tex("film_human", 1360.0f, 350.0f, human_w,
                                    human_h, campaign_lerp(1.0f, 1.3f, t));
            else
                film_draw_scene_tex("film_doppel", 1360.0f, 350.0f,
                    406.0f * (2.0f / 9.0f), 477.0f * (2.0f / 9.0f), 1.0f);
        }
        if (n == 4 || n == 5)
            film_draw_scene_tex("film_doppel",
                n == 4 ? campaign_lerp(1360.0f, 560.0f, film_tween(since, 1.0f))
                       : 560.0f,
                350.0f, 406.0f * (2.0f / 9.0f), 477.0f * (2.0f / 9.0f), 1.0f);
        if (n == 5) {
            film_draw_scene_tex("film_building", 1442.0f,
                campaign_lerp(-400.0f, 350.0f, t),
                671.0f * 0.8f * (2.0f / 9.0f), 982.0f * 0.8f * (2.0f / 9.0f),
                1.0f);
            if (since >= 30u)
                film_draw_scene_tex("film_arrow",
                    campaign_lerp(500.0f, 1000.0f,
                                  film_tween(since - 30u, 0.4f)),
                    350.0f, 396.0f * (2.0f / 9.0f), 240.0f * (2.0f / 9.0f),
                    1.0f);
            if (since >= 30u + 24u + 120u) {
                film_draw_scene_tex("film_blood", 894.0f, 563.0f, 456.0f,
                                    343.0f, 1.0f);
            }
        }
        if (n >= 7)
            film_draw_scene_tex("film_henry", 438.0f, 451.0f,
                527.0f * (2.0f / 9.0f), 648.0f * (2.0f / 9.0f), 1.0f);
    } else {
        film_draw_scene_tex("film_henry", 438.0f, 451.0f,
            527.0f * (2.0f / 9.0f), 648.0f * (2.0f / 9.0f), 1.0f);
        Font *font = font_get("funny_22");
        text_draw_right(font, tr("Be_Like_Henry"), 390.0f, 56.0f, ink, 1.0f);
        if (elapsed >= 180u)
            text_draw_right(font, tr("But_Better"), 390.0f, 146.0f, ink, 1.0f);
    }
    film_draw_full("film_edges");
    film_draw_full(((app.frame / 9u) & 1u) ? "film_grain_1" : "film_grain_0");
}

static void film_draw_bottom(void) {
    draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H,
              C2D_Color32(14, 10, 12, 255));
    draw_button(film_skip_rect(), "paper_small", L("Omitir", "Skip"), "body",
                0.85f, 0.0f, ui_down(UI_FILM_SKIP), false);
    if (film.phase == FILM_INTRO || film.phase == FILM_TALK) {
        const char *line = film_line();
        const int total = campaign_dialog_character_count(line);
        int visible = film_visible_chars();
        if (visible > total) visible = total;
        campaign_draw_dialog_box(line, visible,
            campaign_frame() - (app.frame - film.line_start), true);
    }
}

/* ------------------------------------------------------------------ */
/* Oficina guiada                                                      */
/* ------------------------------------------------------------------ */
typedef enum {
    TUTO_NONE = 0, TUTO_NAME, TUTO_OPTIONS, TUTO_CLICK_HINT, TUTO_PHONE_HINT,
    TUTO_QUESTIONS, TUTO_CERTIFICATE
} TutorialOverlay;

static struct {
    int step;                 /* current_tutorial_step */
    int call;                 /* current_phone_call */
    TutorialOverlay overlay;
    bool dialog;              /* TextBox visible */
    bool en_today, en_check, en_folder, en_phone, en_next, en_allow, en_deny;
    bool shield_opened, talking, voice_ready, saved_image;
    u32 start, cert_frame;
    char name_line[sizeof(g_player_name)];
} tut;

static void tutorial_show(int count, const char *const *keys) {
    if (count > CAMPAIGN_DIALOG_MAX) count = CAMPAIGN_DIALOG_MAX;
    for (int i = 0; i < count; i++) g_campaign_dialog_lines[i] = tr(keys[i]);
    g_campaign_dialog_count = count;
    g_campaign_dialog_index = 0;
    g_campaign_dialog_start_frame = campaign_frame();
    tut.dialog = true;
}

#define TUTORIAL_SAY(...)                                                   \
    do {                                                                    \
        const char *const keys_[] = { __VA_ARGS__ };                        \
        tutorial_show((int)(sizeof(keys_) / sizeof(keys_[0])), keys_);      \
    } while (0)

static void tutorial_start(void) {
    campaign_start();               /* oficina, vecinos y reloj limpios */
    campaign_shield_reset();        /* la persiana abre tras 2 s */
    g_tutorial = true;
    memset(&tut, 0, sizeof(tut));
    tut.start = campaign_frame();
    g_campaign_agent_intro = false;
    g_campaign_agent_intro_started = false;
    g_campaign_agent_departing = false;
    g_campaign_dialog_count = 0;
    g_campaign_dialog_index = 0;
    g_campaign_greeting_active = false;
    g_campaign_response_active = false;
    g_campaign_actor_motion = CAMP_ACTOR_WAITING;
    g_campaign_balloon_active = false;
    g_wanted_notice_active = false;
    g_tutorial_cool_agent = false;
    /* Un unico "visitante" sin documentos: el agente del D.D.D. */
    memset(&g_visitors[0], 0, sizeof(g_visitors[0]));
    g_visitors[0].is_special = true;
    g_visitors[0].special_id = 23;
    g_visitor_count = 1;
    g_visitor_index = 0;
    g_today_count = 1;              /* solo el Agente 1314 */
    g_today[0] = 0;
    g_today_crossed[0] = false;
    audio_music("music_background");
    audio_music_pitch(1.0f);
}

static void tutorial_move(float from, float to) {
    campaign_actor_begin_motion(to == 1300.0f ? CAMP_ACTOR_ARRIVING
                                              : CAMP_ACTOR_DEPARTING,
                                from, to);
}

static void tutorial_leave_agent(void) { tutorial_move(1300.0f, 0.0f); }

static void tutorial_disable_office(void) {
    tut.en_today = tut.en_check = tut.en_folder = tut.en_phone = false;
    tut.en_next = tut.en_allow = tut.en_deny = false;
}

/* window_position_reached() */
static void tutorial_window_reached(void) {
    switch (tut.step) {
        case 0: TUTORIAL_SAY("Tutorial_Welcome"); tut.step = 1; break;
        case 6: TUTORIAL_SAY("Tutorial_Agent_1314_Simulation"); break;
        case 8: TUTORIAL_SAY("Cool_Agent_Tutorial_01"); break;
        case 12:
            TUTORIAL_SAY("Folder_Tutorial_01", "Folder_Tutorial_02",
                         "Folder_Tutorial_03", "Folder_Tutorial_04");
            break;
        default: break;
    }
}

/* agent_deleted() */
static void tutorial_agent_deleted(void) {
    if (tut.step == 5 || tut.step == 7) {
        tut.step++;
        g_tutorial_cool_agent = tut.step == 8;
        tut.en_next = true;
    } else if (tut.step == 11) {
        tut.step = 12;
        g_tutorial_cool_agent = false;
        tutorial_move(0.0f, 1300.0f);
    }
}

/* _on_text_box_is_hide() */
static void tutorial_text_hidden(void) {
    switch (tut.step) {
        case 1: tut.overlay = TUTO_NAME; break;
        case 2: tut.overlay = TUTO_OPTIONS; break;
        case 4: tut.en_today = true; break;
        case 5:
        case 7: tutorial_leave_agent(); break;
        case 6: tut.en_allow = tut.en_deny = true; break;
        case 8:
            tut.step = 9;
            tut.en_next = tut.en_allow = tut.en_deny = true;
            break;
        case 11: tutorial_leave_agent(); break;
        case 12: tut.en_folder = true; break;
        case 13: tut.en_phone = true; break;
        case 15:
            tut.step = 16;
            tut.overlay = TUTO_CERTIFICATE;
            tut.cert_frame = campaign_frame();
            g_paper_zoom = -1;
            audio_sfx("sfx_magic_dust");
            break;
        default: break;
    }
}

static void tutorial_document_closed(int paper) {
    if (paper == 4 && tut.step == 3) {
        tut.step = 4;
        TUTORIAL_SAY("Checklist_Tutorial", "Today_List_Tutorial_01",
                     "Today_List_Tutorial_02", "Today_List_Tutorial_03");
    } else if (paper == 0 && tut.step == 4) {
        tut.step = 5;
        TUTORIAL_SAY("Example_Tutorial_01", "Example_Tutorial_02",
                     "Example_Tutorial_03", "Example_Tutorial_04");
    } else if (paper == 5 && tut.step == 12) {
        tut.step = 13;
        TUTORIAL_SAY("Phone_Tutorial", "Phone_Tutorial_02",
                     "Phone_Tutorial_03", "Phone_Tutorial_04");
    }
}

static void tutorial_decide(bool allow) {
    audio_sfx("sfx_click");
    audio_sfx(allow ? "sfx_door" : "sfx_deny");
    tut.en_next = tut.en_allow = tut.en_deny = false;
    g_paper_zoom = -1;
    if (allow) {
        if (tut.step == 6) {
            tut.step = 7;
            TUTORIAL_SAY("Good_Job_Text", "Questioning_Tutorial_01",
                         "Questioning_Tutorial_02", "Questioning_Tutorial_03",
                         "Example_Tutorial_04");
        } else if (tut.step == 9) {
            tut.step = 7;
            TUTORIAL_SAY("Cool_Agent_Tutorial_02");
        } else if (tut.step == 10) {
            tut.step = 7;
            TUTORIAL_SAY("Cool_Agent_Allow");
        }
    } else if (tut.step == 6) {
        tut.step = 5;
        TUTORIAL_SAY("Again_Text");
    } else if (tut.step == 9) {
        tut.step = 7;
        TUTORIAL_SAY("Cool_Agent_Tutorial_02");
    } else if (tut.step == 10) {
        tut.step = 11;
        TUTORIAL_SAY("Good_Job_Text", "Cool_Agent_Tutorial_03");
    }
}

/* ---------- Comunicador (preguntas) ---------- */
static Rect tutorial_question_rect(int index) {
    return rect_make(33.0f, 60.0f + index * 42.0f, 254.0f, 28.0f);
}

static void tutorial_questions_update(const Input *in) {
    for (int i = 0; i < 3; i++) {
        if (!ui_tap(in, UI_TUTORIAL_OPTION_0 + i, tutorial_question_rect(i)))
            continue;
        audio_sfx("sfx_accept");
        tut.overlay = TUTO_NONE;
        if (i == 2) {
            tut.en_next = true;
        } else {
            tut.step = 10;
            if (i == 0) TUTORIAL_SAY("Cool_Agent_Today_List");
            else TUTORIAL_SAY("Cool_Agent_Appearance");
            tut.en_next = true;
        }
        return;
    }
}

/* ---------- Telefono ---------- */
static const int k_tutorial_numbers[13] = {
    3312, 1152, 2668, 5513, 6996, 5123, 7332, 6431, 1346, 1425, 4122, 4242,
    4258
};

static void tutorial_phone_dispatch(void) {
    int index = -1;
    for (int i = 0; i < 13; i++)
        if (k_tutorial_numbers[i] == g_campaign_phone_number) index = i;
    if (index < 0) {
        campaign_phone_start_no_response();
        return;
    }
    tut.call = index;
    g_campaign_phone_line_count = 0;
    if (index == 0) {
        campaign_phone_add_line(tr("DDD_3312"));
        campaign_phone_dialog_start(false);
        return;
    }
    static const char *const names[13] = {
        "", "Roman", "Albertsky", "Angus", "Selenne", "Arnold", "Izaack",
        "Margarette", "Nacha", "Afton", "Francis", "Steven", "Alf"
    };
    if (index == 10) campaign_phone_add_line("Mmmm.");
    campaign_phone_add_replaced_key("phone.name_phone_text", '*', names[index]);
    campaign_phone_dialog_start(true);
}

/* get_answer_home_alone(solo, pareja_viva, pareja_mujer, parentesco, vive_solo) */
static void tutorial_phone_answer(void) {
    static const u8 answers[13][5] = {
        {0,1,1,9,0},
        {0,1,1,9,0}, {0,1,0,0,0}, {1,1,0,0,1}, {0,1,1,7,0}, {0,1,1,9,0},
        {1,1,0,0,1}, {1,1,0,0,1}, {0,1,1,2,0}, {0,1,1,3,0}, {1,1,0,0,1},
        {0,1,0,1,0}, {0,1,1,9,0}
    };
    static const char *const relations[12] = {
        "phone.brother_text", "phone.dad_text", "phone.daughter_text",
        "phone.fiancee_text", "phone.fiance_text", "phone.husband_text",
        "phone.mom_text", "phone.sister_text", "phone.son_text",
        "phone.wife_text", "phone.roomate_male_text",
        "phone.roomate_female_text"
    };
    const u8 *a = answers[tut.call >= 0 && tut.call < 13 ? tut.call : 0];
    g_campaign_phone_line_count = 0;
    if (a[0]) {
        campaign_phone_add_key("phone.home_alone_phone_line_1_text");
    } else {
        campaign_phone_add_replaced_named_key(
            a[2] ? "phone.home_with_partner_female_phone_text"
                 : "phone.home_with_partner_male_phone_text",
            '+', relations[a[3]]);
    }
    campaign_phone_dialog_start(true);
}

/* no_more_questions() durante una llamada: protocolos de emergencia. */
static void tutorial_phone_finished(void) {
    campaign_phone_close();
    if (tut.step != 14) return;
    tut.step = 15;
    tutorial_disable_office();
    TUTORIAL_SAY("Danger_Tutorial_01", "Danger_Tutorial_02",
                 "Danger_Tutorial_03", "Danger_Tutorial_04",
                 "Danger_Tutorial_05", "Danger_Tutorial_06",
                 "Danger_Tutorial_07", "Danger_Tutorial_08",
                 "Danger_Tutorial_09", "Danger_Tutorial_10");
}

/* ---------- Certificado ---------- */
static Rect tutorial_cert_save_rect(void) {
    return rect_make(14.0f, 96.0f, 140.0f, 40.0f);
}
static Rect tutorial_cert_continue_rect(void) {
    return rect_make(166.0f, 96.0f, 140.0f, 40.0f);
}

/* Adaptacion de "Guardar PNG": la pantalla superior se guarda como BMP. */
static bool tutorial_save_certificate(void) {
    u16 fb_w = 0, fb_h = 0;
    const u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fb_w, &fb_h);
    if (!fb || fb_w != 240 || fb_h != 400 ||
        gfxGetScreenFormat(GFX_TOP) != GSP_BGR8_OES)
        return false;
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    FILE *fp = fopen(SAVE_DIR "/certificado.bmp", "wb");
    if (!fp) return false;
    u8 header[54] = { 'B', 'M' };
    const u32 size = 54u + 400u * 240u * 3u;
    const u32 fields[][2] = {
        { 2, size }, { 10, 54 }, { 14, 40 }, { 18, 400 }, { 22, 240 },
        { 26, 1u | (24u << 16) }, { 34, size - 54u }
    };
    for (int i = 0; i < 7; i++)
        for (int b = 0; b < 4; b++)
            header[fields[i][0] + b] = (u8)(fields[i][1] >> (8 * b));
    fwrite(header, 1, sizeof(header), fp);
    u8 row[400 * 3];
    for (int y = 0; y < 240; y++) {        /* BMP: de abajo arriba */
        for (int x = 0; x < 400; x++)
            memcpy(row + x * 3, fb + (x * 240 + y) * 3, 3);
        fwrite(row, 1, sizeof(row), fp);
    }
    const bool ok = ferror(fp) == 0;
    fclose(fp);
    return ok;
}

static void tutorial_certificate_update(const Input *in) {
    const u32 elapsed = campaign_frame() - tut.cert_frame;
    if (elapsed < 12u) return;            /* show_animation(): 0,2 s */
    if (!g_tutorial_completed) {          /* _show_buttons() */
        g_tutorial_completed = true;
        tutorial_profile_write();
        campaign_achievement_unlock(0);
    }
    if (ui_tap(in, UI_TUTORIAL_SAVE, tutorial_cert_save_rect())) {
        audio_sfx("sfx_accept");
        tut.saved_image = tutorial_save_certificate();
    } else if (ui_tap(in, UI_TUTORIAL_CONTINUE,
                      tutorial_cert_continue_rect()) ||
               (in->kDown & KEY_A)) {
        audio_sfx("sfx_accept");
        audio_voice_stop();
        audio_music("music_menu");
        g_settings_return = SCR_MENU;
        change_screen(SCR_MODES);
    }
}

/* ---------- Nombre del jugador ---------- */
static Rect tutorial_name_field_rect(void) {
    return rect_make(40.0f, 82.0f, 240.0f, 36.0f);
}
static Rect tutorial_name_ok_rect(void) {
    return rect_make(100.0f, 146.0f, 120.0f, 36.0f);
}

static void tutorial_name_keyboard(void) {
    SwkbdState keyboard;
    char text[64] = "";
    swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, 20);   /* max_length = 20 */
    swkbdSetHintText(&keyboard, tr("Entry_Request_Name_Text"));
    swkbdSetInitialText(&keyboard, g_player_name);
    swkbdSetValidation(&keyboard, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    if (swkbdInputText(&keyboard, text, sizeof(text)) == SWKBD_BUTTON_CONFIRM)
        snprintf(g_player_name, sizeof(g_player_name), "%s", text);
}

static void tutorial_name_update(const Input *in) {
    if (ui_tap(in, UI_TUTORIAL_NAME, tutorial_name_field_rect()) ||
        (!g_player_name[0] && (in->kDown & KEY_A))) {
        tutorial_name_keyboard();
        return;
    }
    if (g_player_name[0] &&
        (ui_tap(in, UI_TUTORIAL_OK, tutorial_name_ok_rect()) ||
         (in->kDown & KEY_A))) {
        audio_sfx("sfx_accept");
        tut.overlay = TUTO_NONE;
        tut.step = 2;
        snprintf(tut.name_line, sizeof(tut.name_line), "%s", g_player_name);
        g_campaign_dialog_lines[0] = tut.name_line;
        g_campaign_dialog_lines[1] = tr("Name_Verification");
        g_campaign_dialog_count = 2;
        g_campaign_dialog_index = 0;
        g_campaign_dialog_start_frame = campaign_frame();
        tut.dialog = true;
    }
}

static Rect tutorial_yes_rect(void) { return rect_make(28.0f, 110.0f, 122.0f, 42.0f); }
static Rect tutorial_no_rect(void) { return rect_make(170.0f, 110.0f, 122.0f, 42.0f); }
static Rect tutorial_ok_rect(void) { return rect_make(100.0f, 172.0f, 120.0f, 36.0f); }

static void tutorial_options_update(const Input *in) {
    if (ui_tap(in, UI_TUTORIAL_YES, tutorial_yes_rect()) ||
        (in->kDown & KEY_A)) {
        audio_sfx("sfx_accept");
        tut.overlay = TUTO_NONE;
        tut.step = 3;
        tutorial_profile_write();
        TUTORIAL_SAY("Tutorial_Intro_01", "Tutorial_Intro_02",
                     "Tutorial_Intro_03");
        tut.en_check = true;
    } else if (ui_tap(in, UI_TUTORIAL_NO, tutorial_no_rect()) ||
               (in->kDown & KEY_B)) {
        audio_sfx("sfx_click");
        tut.overlay = TUTO_NAME;
    }
}

/* ---------- Bucle ---------- */
static void tutorial_voice_update(void) {
    bool typing = false;
    if (tut.dialog && g_campaign_dialog_index < g_campaign_dialog_count) {
        const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
        typing = campaign_dialog_visible_count(line) <
                 campaign_dialog_character_count(line);
    }
    if (typing == tut.talking) return;
    tut.talking = typing;
    if (typing && !tut.voice_ready) {
        audio_voice_configure_agent();
        tut.voice_ready = true;
    }
    audio_voice_talk(typing);
}

static void tutorial_update(const Input *in) {
    if (g_campaign_pause_open) {
        tut.voice_ready = false;
        tut.talking = false;
        campaign_pause_update(in);
        return;
    }
    campaign_particles_update();
    tutorial_voice_update();
    if (tut.overlay == TUTO_CERTIFICATE) {
        tutorial_certificate_update(in);
        return;
    }
    if (!tut.shield_opened) {
        if (campaign_frame() - tut.start < 120u) return;   /* Timer 2 s */
        tut.shield_opened = true;
        campaign_shield_move(CAMPAIGN_SHIELD_OPEN_Y);
        tutorial_move(0.0f, 1300.0f);
    }
    if (campaign_frame() - g_campaign_motion_start_frame >= 120u) {
        if (g_campaign_actor_motion == CAMP_ACTOR_ARRIVING) {
            g_campaign_actor_motion = CAMP_ACTOR_PRESENT;
            tutorial_window_reached();
        } else if (g_campaign_actor_motion == CAMP_ACTOR_DEPARTING) {
            g_campaign_actor_motion = CAMP_ACTOR_WAITING;
            tutorial_agent_deleted();
        }
    }
    if (g_campaign_phone_state != CAMP_PHONE_CLOSED &&
        tut.overlay != TUTO_PHONE_HINT) {
        campaign_phone_update(in);
        return;
    }
    if (g_paper_zoom < 0 && ui_tap(in, UI_BACK, campaign_back_rect())) {
        campaign_pause_open_menu();
        return;
    }
    switch (tut.overlay) {
        case TUTO_NAME: tutorial_name_update(in); return;
        case TUTO_OPTIONS: tutorial_options_update(in); return;
        case TUTO_QUESTIONS: tutorial_questions_update(in); return;
        case TUTO_CLICK_HINT:
        case TUTO_PHONE_HINT:
            if (ui_tap(in, UI_TUTORIAL_OK, tutorial_ok_rect()) ||
                (in->kDown & KEY_A)) {
                audio_sfx("sfx_accept");
                tut.overlay = TUTO_NONE;
            }
            return;
        default: break;
    }
    if (tut.dialog) {
        const char *line = g_campaign_dialog_lines[g_campaign_dialog_index];
        if (campaign_dialog_visible_count(line) <
            campaign_dialog_character_count(line)) return;
        if (!campaign_dialog_continue_tap(in)) return;
        audio_sfx("sfx_accept");
        g_campaign_dialog_start_frame = campaign_frame();
        if (g_campaign_dialog_index + 1 < g_campaign_dialog_count) {
            g_campaign_dialog_index++;
        } else {
            tut.dialog = false;
            tut.talking = false;
            audio_voice_talk(false);
            g_campaign_dialog_count = 0;
            g_campaign_dialog_index = 0;
            tutorial_text_hidden();
        }
        return;
    }
    const int before = g_paper_zoom;
    const bool used = campaign_papers_update(in, true);
    if (before >= 0 && g_paper_zoom < 0) tutorial_document_closed(before);
    if (before < 0 && g_paper_zoom == 0 && tut.step == 4)
        tut.overlay = TUTO_CLICK_HINT;
    if (used) return;
    if ((in->kDown & KEY_X) && tut.en_phone) {
        campaign_phone_open();
        if (tut.step == 13) {
            tut.step = 14;
            tut.overlay = TUTO_PHONE_HINT;
        }
        return;
    }
    if ((in->kDown & KEY_A) && tut.en_next) {
        if (tut.step == 6 || tut.step == 8) {
            audio_sfx("sfx_next");
            tut.en_next = false;
            campaign_balloon_show();
            tutorial_move(0.0f, 1300.0f);
        } else if ((tut.step == 9 || tut.step == 10) &&
                   g_campaign_actor_motion == CAMP_ACTOR_PRESENT) {
            audio_sfx("sfx_paper");
            tut.en_next = false;
            tut.overlay = TUTO_QUESTIONS;
        }
        return;
    }
    if (g_campaign_actor_motion != CAMP_ACTOR_PRESENT) return;
    if ((in->kDown & KEY_R) && tut.en_allow) tutorial_decide(true);
    else if ((in->kDown & KEY_L) && tut.en_deny) tutorial_decide(false);
}

static bool tutorial_paper_enabled(int paper) {
    return (paper == 0 && tut.en_today) || (paper == 4 && tut.en_check) ||
           (paper == 5 && tut.en_folder);
}

/* ---------- Dibujo ---------- */
static void tutorial_draw_actor(void) {
    if (g_campaign_actor_motion == CAMP_ACTOR_WAITING) return;
    const bool walking = g_campaign_actor_motion != CAMP_ACTOR_PRESENT;
    const bool talking = !walking && tut.talking;
    campaign_draw_agent_layers(campaign_actor_shift_x(), talking, walking,
        talking ? g_campaign_dialog_start_frame : g_campaign_motion_start_frame);
}

static void tutorial_draw_certificate(void) {
    const float grow = clampf((float)(campaign_frame() - tut.cert_frame) / 12.0f,
                              0.02f, 1.0f);
    const float s = 240.0f / 853.0f;
    const float x0 = 200.0f - 571.0f * s;
    const u32 ink = C2D_Color32(20, 16, 14, 255);
    draw_rect(0.0f, 0.0f, TOP_W, TOP_H, C2D_Color32(30, 12, 20, 255));
    draw_tex(tex_get("t_certificate"), 200.0f - 160.5f * grow, 0.0f,
             321.0f * grow, 240.0f * grow);
    if (grow < 1.0f) return;
    draw_tex(tex_get("c_doc_stamp"), x0 + 677.25f * s, 600.875f * s,
             487.0f * 0.35f * s, 469.0f * 0.35f * s);
    const float cx = x0 + 566.0f * s;
    Font *title = font_get("funny_12");
    Font *body = font_get("funny_10");
    Font *hand = font_get("title_23");
    text_draw_wrap(title, tr("Certificate_Title_Text"), cx - 138.0f, 26.0f,
                   276.0f, 0.0f, ink, 1, 1.0f);
    text_draw_wrap(body, tr("Certificate_DDD_Text"), cx - 138.0f, 47.0f,
                   276.0f, -2.0f, ink, 1, 1.0f);
    text_draw_center(hand, g_player_name, cx, 70.0f, ink, 1.0f);
    text_draw_wrap(body, tr("Certificate_Main_Text"), cx - 134.0f, 101.0f,
                   268.0f, -1.0f, ink, 1, 1.0f);
    text_draw_center(body, "Oswald D. Keppler", x0 + 241.0f * s, 196.0f, ink,
                     1.0f);
    text_draw_center(body, tr("Agent_1314_Name_Text"), x0 + 598.0f * s, 196.0f,
                     ink, 1.0f);
}

/* Indicadores de la pantalla superior: solo lo que el paso actual permite. */
static void tutorial_draw_hints(void) {
    if (tut.dialog || tut.overlay != TUTO_NONE || g_paper_zoom >= 0 ||
        g_campaign_actor_motion != CAMP_ACTOR_PRESENT ||
        (!tut.en_allow && !tut.en_deny)) return;
    Font *fs = font_get("small");
    draw_tex(tex_get("c_off_allow"), 261.0f, 194.0f, 22.0f, 22.0f);
    draw_tex(tex_get("c_off_denied"), 300.0f, 194.0f, 22.0f, 22.0f);
    text_draw_center(fs, "R", 271.0f, 217.0f, COL_TEXT_LT, 0.75f);
    text_draw_center(fs, "L", 311.0f, 217.0f, COL_TEXT_LT, 0.75f);
    text_draw_center(fs, L("PASAR", "LET IN"), 271.0f, 227.0f, COL_TEXT_LT, 0.75f);
    text_draw_center(fs, L("DENEGAR", "DENY"), 313.0f, 227.0f, COL_TEXT_LT, 0.75f);
}

static void tutorial_draw_button(Rect r, const char *label, int id) {
    campaign_draw_pause_button(r, label, "body", 0.8f, 0.0f, 1.8f, 2.0f, 1.1f,
                               ui_down(id));
}

static void tutorial_draw_bottom_overlay(void) {
    if (tut.overlay == TUTO_NONE || g_campaign_pause_open) return;
    if (tut.overlay == TUTO_CERTIFICATE) {
        draw_bot_wall();
        if (!g_tutorial_completed) return;
        tutorial_draw_button(tutorial_cert_save_rect(),
                             L("Guardar imagen", "Save image"),
                             UI_TUTORIAL_SAVE);
        tutorial_draw_button(tutorial_cert_continue_rect(),
                             tr("Continue_Button_Text"), UI_TUTORIAL_CONTINUE);
        if (tut.saved_image)
            text_draw_center(font_get("body"),
                             L("Guardada en la SD: certificado.bmp",
                               "Saved to SD: certificado.bmp"),
                             160.0f, 152.0f, COL_TEXT_LT, 0.75f);
        return;
    }
    draw_rect(0.0f, 0.0f, (float)BOT_W, (float)BOT_H,
              C2D_Color32(0, 0, 0, 170));
    Font *body = font_get("body");
    if (tut.overlay == TUTO_NAME) {
        const Rect field = tutorial_name_field_rect();
        text_draw_center(body, tr("Entry_Request_Name_Text"), 160.0f, 56.0f,
                         COL_TEXT_LT, 0.82f);
        draw_rect(field.x, field.y, field.w, field.h, COL_TEXT_LT);
        draw_rect(field.x + 2.0f, field.y + 2.0f, field.w - 4.0f,
                  field.h - 4.0f, C2D_Color32(40, 24, 32, 255));
        text_draw_center(body,
                         g_player_name[0] ? g_player_name
                             : L("Toca para escribir", "Tap to type"),
                         160.0f, field.y + 8.0f, COL_TEXT_LT, 0.9f);
        if (g_player_name[0])
            tutorial_draw_button(tutorial_name_ok_rect(), "OK", UI_TUTORIAL_OK);
    } else if (tut.overlay == TUTO_OPTIONS) {
        text_draw_center(body, g_player_name, 160.0f, 62.0f, COL_TEXT_LT, 0.9f);
        tutorial_draw_button(tutorial_yes_rect(), tr("Yes_Button_Text"),
                             UI_TUTORIAL_YES);
        tutorial_draw_button(tutorial_no_rect(), tr("No_Button_Text"),
                             UI_TUTORIAL_NO);
    } else if (tut.overlay == TUTO_QUESTIONS) {
        static const char *const keys[3] = {
            "Today_List_Button_Text", "Appearance_Button_Text",
            "No_Question_Button_Text"
        };
        draw_tex(tex_get("c_off_holder"), 10.0f, 7.0f, 300.0f, 226.0f);
        for (int i = 0; i < 3; i++)
            tutorial_draw_button(tutorial_question_rect(i), tr(keys[i]),
                                 UI_TUTORIAL_OPTION_0 + i);
    } else {
        /* Adaptacion 3DS de las ayudas de raton y teclado. */
        const char *text = tut.overlay == TUTO_CLICK_HINT
            ? L("Toca dos veces una foto para marcarla en la lista de hoy.",
                "Tap a photo twice to mark it on today's list.")
            : L("Para marcar, toca un número, arrástralo hasta el tope y suelta.",
                "To dial, touch a number, drag it to the stop and let go.");
        text_draw_wrap(body, text, 30.0f, 72.0f, 260.0f, 2.0f, COL_TEXT_LT, 1,
                       0.9f);
        tutorial_draw_button(tutorial_ok_rect(), "OK", UI_TUTORIAL_OK);
    }
}

#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
assets_manifest.py — Lista de recursos que build_romfs.py convierte para 3DS.

Las rutas son las del proyecto recuperado (extract/gdre), p.ej.
"Assets/Graphics/Office/Background.png". El contenido de esos ficheros es del
juego y NO se sube al repositorio; aqui solo hay nombres y parametros.

Cada textura:  (nombre_salida, ruta_origen, ancho, alto, modo, formato)
    modo    cover   -> escala cubriendo el destino y recorta el sobrante (sin bandas)
            contain -> escala cabiendo entero y rellena con transparencia
            stretch -> estira al tamano exacto
    formato auto    -> rgb565 si no tiene transparencia, rgba5551 si la tiene
            rgba8888, rgb565, rgba5551, rgba4444, la8 ... (formatos de tex3ds)

Medidas pensadas para la 3DS:
    Pantalla superior 400x240 -> escena 16:9 "cover": 427x240 (recorta 13 px/lado)
    Pantalla inferior 320x240 -> UI nativa a tamano real
"""

# --------------------------------------------------------------------------
# Texturas
# --------------------------------------------------------------------------
# fmt: auto | rgb565 | rgba5551 | rgba8888 | rgba4444
TEXTURES = [
    # --- Titulo y menu (pantalla superior, mundo 16:9 en cover) ------------
    ("bg_office",    "Assets/Graphics/Office/Background.png", 427, 240, "cover",   "rgb565"),
    # Office.png contiene el cristal semitransparente de la cabina (alfa 6-101
    # en el panel). rgba5551 (1 bit de alfa) lo hacia desaparecer; rgba8888
    # conserva el cristal y los reflejos originales.
    ("office_frame", "Assets/Graphics/Office/Office.png",     427, 240, "stretch", "rgba8888"),
    ("intro_shield", "Assets/Graphics/Office/Emergency_Shield.png", 320, 240, "contain", "auto"),
    ("menu_bg",      "Assets/Graphics/Other/Menu.png",        427, 240, "cover",   "rgb565"),
    ("title_logo",   "Assets/Graphics/Other/logo.png",        256, 144, "contain", "auto"),

    # --- Botones / papeles (pantalla inferior) -----------------------------
    ("paper_btn",    "Assets/Graphics/Papers/Little_Paper_01.png", 150, 46, "stretch", "auto"),
    ("paper_small",  "Assets/Graphics/Papers/Little_Paper_03.png", 124, 34, "stretch", "auto"),
    ("paper_wide",   "Assets/Graphics/Papers/Little_Paper_02.png", 120, 62, "stretch", "auto"),
    ("paper_panel",  "Assets/Graphics/Papers/Paper_02.png",        290, 190, "stretch", "auto"),
]

# --------------------------------------------------------------------------

# Campaña: interfaz, documentos y recursos visuales de la oficina.
# Los PNG originales siguen en la copia local del jugador.
def _camp_tex(name, rel, w=256, h=224, mode="contain"):
    return (name, rel, w, h, mode, "auto")

CAMPAIGN_TEXTURES = []
CAMPAIGN_TEXTURES.append(_camp_tex("c_calendar_cross",
    "Assets/Graphics/Other/Folder_exit_button_hover.png", 32, 32))
# list_photo.tscn Cross: misma textura a proporcion original 114x88.
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_cross",
    "Assets/Graphics/Other/Folder_exit_button_hover.png", 114, 88, "stretch"))
for _name, _file, _w, _h in [
    ("allow", "Allow_Button", 48, 48), ("allow_hover", "Allow_Button_Hover", 48, 48),
    ("allow_pressed", "Allow_Button_Pressed", 48, 48), ("allow_disabled", "Allow_Button_Disabled", 48, 48),
    ("denied", "Denied_Button", 48, 48), ("denied_hover", "Denied_Button_Hover", 48, 48),
    ("denied_pressed", "Denied_Button_Pressed", 48, 48), ("denied_disabled", "Denied_Button_Disabled", 48, 48),
    ("next", "Next_Button", 112, 112), ("next_hover", "Next_Button_Hover", 112, 112),
    ("next_shadow", "Next_Button_Shadow", 112, 112), ("danger", "Danger_Button", 64, 64),
    ("danger_hover", "Danger_Button_Hover", 64, 64), ("danger_pressed", "Danger_Button_Pressed", 66, 67),
    # Exteriores de los documentos de la oficina: proporcion nativa del PNG
    # (no se deforman al dibujarlos en la pared ni como miniaturas en el escritorio).
    ("today", "Today_List", 152, 205), ("today_hover", "Today_List_Hover", 152, 205),
    ("checklist", "Checklist", 155, 207), ("checklist_hover", "Checklist_Hover", 155, 207),
    ("entry", "Entry_Request", 151, 142), ("entry_hover", "Entry_Request_Hover", 151, 142),
    ("id", "ID", 130, 82), ("id_hover", "ID_Hover", 130, 82),
    ("folder", "Mini_Folder", 147, 120), ("folder_hover", "Mini_Folder_Hover", 147, 120),
    ("guide", "Guide_Paper", 104, 48), ("guide_hover", "Guide_Paper_Hover", 104, 48),
    ("mask_paper", "Mask_Paper", 104, 48), ("mask_paper_hover", "Mask_Paper_hover", 104, 48),
    ("clown_paper", "Unlikely_Paper", 128, 140),
    ("panic_close", "Panic_glass_close", 128, 125), ("panic_close_hover", "Panic_glass_close_hover", 128, 125),
    ("panic_open", "Panic_glass_open", 128, 227), ("shield", "Emergency_Shield", 320, 240),
    ("alarm", "Alarm", 128, 128), ("alarm_light", "Alarm_light", 128, 100),
    ("alarm_light_02", "Alarm_light_02", 100, 128), ("alarm_light_03", "Alarm_light_03", 128, 100),
    ("alarm_light_04", "Alarm_light_04", 100, 128), ("alarm_emitting", "Alarm_emitting_light", 128, 121),
    # Preserve the original phone layers' 2018:1040 and 477:458 proportions.
    ("phone_base", "Phone_Base", 320, 165), ("phone_top", "Phone_Top", 320, 165),
    ("phone_holder", "Phone_Holder", 320, 165), ("phone_button", "Phone_Button", 160, 154),
    ("phone_button_hover", "Phone_Button_Hover", 160, 154), ("phone_numbers", "UI_Phone_Numbers", 128, 128),
    ("phone_roulette", "UI_Phone_Roulette", 128, 128), ("phone_cable", "UI_Phone_Cable", 128, 128),
    ("phone_mark", "UI_Phone_Mark", 96, 96),
]:
    # Documentos y botón/vaso de emergencia: el PNG llena el t3x sin bandas
    # transparentes porque sus dimensiones ya respetan la proporción original.
    _mode = "stretch" if _name in (
        "today", "today_hover", "checklist", "checklist_hover",
        "entry", "entry_hover", "id", "id_hover", "folder", "folder_hover",
        "danger", "danger_hover", "danger_pressed",
        "panic_close", "panic_close_hover", "panic_open") else "contain"
    CAMPAIGN_TEXTURES.append(_camp_tex(
        "c_off_" + _name, "Assets/Graphics/Office/" + _file + ".png", _w, _h, _mode))
CAMPAIGN_TEXTURES.append(("c_off_alarm_glow",
    "Assets/Graphics/Other/Light.png", 256, 240, "alarm_glow", "rgba8888"))
# Office/Particles (office.tscn:568-590): Particle.png 74x69, blanco con alfa
# suave. En la pantalla superior cada mota ocupa 2.5-5.7 px; se remuestrea con
# LANCZOS a 24x22 (igual que el resto de texturas reducidas) para conservar el
# degradado suave al dibujarla con GPU_LINEAR. No es arte nuevo: es el mismo
# Particle.png original a la resolucion efectiva de la pantalla.
CAMPAIGN_TEXTURES.append(("c_other_particle",
    "Assets/Graphics/Other/Particle.png", 24, 22, "stretch", "rgba8888"))

for _name, _file in [
    ("folder", "Folder"), ("papers", "Papers"), ("frame", "frame"),
    ("frame_paper", "frame_paper"), ("frame_background", "frame_background"),
    ("certificate", "Certificate"), ("ddd_empty_logo", "DDD_empty_logo"),
    ("ddd_logo", "DDD_logo"), ("ddd_logo_fake", "DDD_logo_fake"),
    ("stamp_empty", "Stamp_empty"), ("stamp", "Stamp"),
]:
    CAMPAIGN_TEXTURES.append(_camp_tex(
        "c_doc_" + _name, "Assets/Graphics/Papers/" + _file + ".png"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_list_page",
    "Assets/Graphics/Papers/Paper_02.png", 320, 430, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_id",
    "Assets/Graphics/Papers/ID.png", 304, 202, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_paper_page",
    "Assets/Graphics/Papers/Paper.png", 256, 236, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_border_page",
    "Assets/Graphics/Papers/Border.png", 232, 217, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_tall_page",
    "Assets/Graphics/Papers/Paper.png", 320, 426, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_tall_border",
    "Assets/Graphics/Papers/Border.png", 290, 391, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_tall_close",
    "Assets/Graphics/Other/Folder_exit_button.png", 114, 88, "contain"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_clown_image",
    "Assets/Graphics/Other/Unlikely_Clown.png", 842, 458, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_close",
    "Assets/Graphics/Other/Folder_exit_button.png", 16, 16, "contain"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_dialog_border",
    "Assets/Graphics/Other/Text_Border.png", 320, 71, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_dialog_next",
    "Assets/Graphics/Other/Next_Button.png", 19, 16, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_chester_medal",
    "Assets/Graphics/Office/Chester_Medal.png", 866, 749, "contain"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_achievement_trophy",
    "Assets/Graphics/Other/Trophie.png", 640, 583, "stretch"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_achievement_particles",
    "Assets/Graphics/Other/Shine_Particles.png", 306, 288, "contain"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_ufo_background",
    "Assets/Graphics/Office/Background_Nightmare.png", 427, 240,
    "crop_54_10_3297_528"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_ufo_alien",
    "Assets/Graphics/Characters/Special_Characters/Alien.png", 835, 921,
    "contain"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_off_holder",
    "Assets/Graphics/Office/Holder.png", 208, 157, "stretch"))
CAMPAIGN_TEXTURES.extend([
    # Month.tscn: original ending backdrop crop follows the scene's 0.6 scale
    # and position (964,470) inside the 1920x1080 viewport.
    _camp_tex("c_month_background",
        "Assets/Graphics/Office/Background.png", 427, 240,
        "crop_89_463_3200_1800"),
    _camp_tex("c_month_forty_two",
        "Assets/Graphics/Other/Forty_Two.png", 157, 214, "stretch"),
    _camp_tex("c_month_party_01",
        "Assets/Graphics/Other/Party_01.png", 256, 55, "stretch"),
    _camp_tex("c_month_party_02",
        "Assets/Graphics/Other/Party_02.png", 256, 55, "stretch"),
    _camp_tex("c_end_table", "Assets/Graphics/Other/Table.png", 247, 174, "contain"),
    _camp_tex("c_end_newspaper", "Assets/Graphics/Papers/Newspaper.png", 512, 384, "contain"),
    _camp_tex("c_end_paper_logo", "Assets/Graphics/Papers/Little_Paper_04.png", 256, 105, "contain"),
    _camp_tex("c_end_holder", "Assets/Graphics/Office/Holder.png", 256, 192, "contain"),
    _camp_tex("c_end_blood", "Assets/Graphics/Other/Blood.png", 256, 192, "contain"),
])
# Conspiracy_Ending.tscn: source viewport crop from Background_Nightmare is
# derived from its exact Sprite2D center (598,493), scale 0.8, and 1920x1080
# viewport. The remaining sprites keep their scene-node proportions.
CAMPAIGN_TEXTURES.extend([
    _camp_tex("c_conspiracy_background",
        "Assets/Graphics/Office/Background_Nightmare.png", 427, 240,
        "crop_948_630_2400_1350"),
    _camp_tex("c_conspiracy_bag",
        "Assets/Graphics/Other/Bag.png", 512, 256, "stretch"),
    _camp_tex("c_conspiracy_light",
        "Assets/Graphics/Other/Light.png", 256, 240, "contain"),
    # Doppel_Hands.tscn: source Hands_jail texture is 3475x2253;
    # a 320x208 conversion retains its original aspect for the 3DS display.
    _camp_tex("c_jail_hands",
        "Assets/Graphics/Office/Hands_jail.png", 320, 208, "contain"),
    # Doppel_Hands.tscn: original left/right hands, each preserving its ratio.
    _camp_tex("c_death_left_hand",
        "Assets/Graphics/Office/Doppel_Left_Hand.png", 320, 348, "contain"),
    _camp_tex("c_death_right_hand",
        "Assets/Graphics/Office/Doppel_Right_Hand.png", 320, 342, "contain"),
])
for _day, _photo in [
    (1, "Henry_photo"), (2, "Chester_id_photo"), (3, "Ufo_id_photo"),
    (4, "Lulu_id_photo"), (5, "Code_photo"), (6, "Chester_id_photo"),
    (7, "Oswald"), (8, "Chester_id_photo"),
    (9, "Chester_Crazy_id_photo"), (10, "Oswald"),
    (11, "Oswald_Doppel"),
]:
    CAMPAIGN_TEXTURES.append(_camp_tex(
        "c_news_photo_%02d" % _day,
        "Assets/Graphics/Photos/" + _photo + ".png", 96, 122))
CAMPAIGN_TEXTURES.append(_camp_tex("c_wanted_popup",
    "Assets/Graphics/Papers/Little_Paper_06.png", 180, 245, "contain"))
CAMPAIGN_TEXTURES.append(_camp_tex("c_folder_base",
    "Assets/Graphics/Papers/Folder.png", 320, 215, "stretch_flip_h"))
for _floor in range(1, 4):
    # Folder_Manager asigna Paper_F03 a F01, F02 a F02 y Paper_F01 a F03.
    _asset_floor = 4 - _floor
    CAMPAIGN_TEXTURES.append(_camp_tex("c_folder_floor_%02d" % _floor,
        "Assets/Graphics/Papers/Paper_F%02d.png" % _asset_floor,
        320, 230, "stretch_flip_h"))
for _i in range(1, 5):
    CAMPAIGN_TEXTURES.append(_camp_tex("c_folder_apt_%02d" % _i,
        "Assets/Graphics/Papers/Paper_A_%02d.png" % _i,
        320, 230, "stretch"))
for _i in range(2, 7):
    CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_ddd_logo_fake_%02d" % _i,
        "Assets/Graphics/Papers/DDD_logo_fake_%02d.png" % _i))
for _i in range(1, 6):
    CAMPAIGN_TEXTURES.append(_camp_tex("c_doc_stamp_fake_%02d" % _i,
        "Assets/Graphics/Papers/Stamp_fake_%02d.png" % _i))
for _name in ("Roman", "Lois", "Robertsky", "Albertsky", "Angus", "Elenois",
              "Selenne", "Arnold", "Gloria", "Izaack", "Margarette", "Nacha", "Dr. W.",
              "Anastacha", "Mia", "Francis", "Steven", "Mclooy", "Alf", "Rafttellyn"):
    CAMPAIGN_TEXTURES.append(_camp_tex("c_photo_" + _name.lower(),
        "Assets/Graphics/Photos/" + _name + "_id_photo.png", 96, 122))
CAMPAIGN_TEXTURES.append(_camp_tex("c_photo_no_frame",
    "Assets/Graphics/Photos/No_photo_frame.png", 96, 122))
for _i in range(1, 33):
    CAMPAIGN_TEXTURES.append(_camp_tex("c_wanted_%02d" % _i,
        "Assets/Graphics/Wanted_Posters/Poster_%02d.png" % _i, 174, 224))
for _name, _file in [
    ("text_border", "Text_Border"),
    ("rules", "Rules"), ("rules_hover", "Rules_hover"),
    ("ddd_english", "D_D_D_English"), ("ddd_spanish", "D_D_D_Spanish"),
]:
    CAMPAIGN_TEXTURES.append(_camp_tex(
        "c_other_" + _name, "Assets/Graphics/Other/" + _file + ".png"))
# Text_Ballon.png mide 519x495 (173:165); sin relleno transparente para que
# el sprite centrado conserve proporcion exacta al dibujarlo en la oficina.
CAMPAIGN_TEXTURES.append(_camp_tex("c_other_text_balloon",
    "Assets/Graphics/Other/Text_Ballon.png", 173, 165, "stretch"))

# Tutorial: foto del Agente 1314 y certificado a tamano de pantalla superior.
CAMPAIGN_TEXTURES.append(_camp_tex("c_photo_agent",
    "Assets/Graphics/Photos/DDD_id_photo.png", 96, 122))
CAMPAIGN_TEXTURES.append(_camp_tex("t_certificate",
    "Assets/Graphics/Papers/Certificate.png", 321, 240, "stretch"))

# Fuentes (TTF del juego -> atlas de glifos + metricas)
# --------------------------------------------------------------------------
# (nombre, ttf, tamano_px, idioma de referencia)
# El juego usa NotoSans para el cuerpo y Slasher/Funny/Nacho para titulos.
FONTS = [
    ("body",  "Assets/Fonts/NotoSans-VariableFont_wdth,wght.ttf", 16),
    ("small", "Assets/Fonts/NotoSans-VariableFont_wdth,wght.ttf", 12),
    ("large", "Assets/Fonts/NotoSans-VariableFont_wdth,wght.ttf", 22),
    ("title", "Assets/Fonts/Slasher.ttf", 26),
    ("funny", "Assets/Fonts/Funny.ttf", 16),
    ("dialog", "Assets/Fonts/Nacho.ttf", 26),
]

# Tamanos extra: el motor elige el atlas mas cercano al tamano en pantalla
# para no encoger glifos (mismas listas que k_font_sizes en source/gfx.c).
FONT_VARIANTS = {
    "body": (8, 11, 13), "small": (8, 9, 10), "large": (17,),
    "title": (9, 17, 23), "funny": (8, 10, 12, 14, 22, 28), "dialog": (12,),
}
FONTS += [(f"{name}_{px}", ttf, px)
          for name, ttf, _ in list(FONTS) for px in FONT_VARIANTS[name]]

# Caracteres extra que necesitan espanol e ingles ademas del ASCII imprimible
EXTRA_CHARS = "¡¿ÁÉÍÓÚÜÑáéíóúüñ’…—"

# --------------------------------------------------------------------------
# Audio (OGG/WAV del juego -> WAV PCM16 mono para ndsp)
# --------------------------------------------------------------------------
# (nombre_salida, ruta_origen, frecuencia_hz)
AUDIO = [
    ("music_menu",        "Assets/Music/Music_Menu.ogg",        22050),
    ("music_background",  "Assets/Music/Music_Background.ogg",  22050),
    ("music_dark",        "Assets/Music/Music_Dark.ogg",        22050),
    ("music_end_screen",  "Assets/Music/Music_End_Screen.ogg",  22050),
    ("music_tutorial",    "Assets/Music/Music_Tutorial.ogg",    22050),
    ("sfx_film_interference", "Assets/SFX/SFX_Interference.wav", 22050),
    ("sfx_film_noise",    "Assets/SFX/SFX_Film_Noise.ogg",    22050),
    ("sfx_film_pip",      "Assets/SFX/SFX_Countdown.wav",     22050),
    ("sfx_film_weird",    "Assets/SFX/SFX_Trypophobia.wav",   22050),
    ("sfx_accept",        "Assets/SFX/SFX_Accept.wav",          22050),
    ("sfx_window",        "Assets/SFX/SFX_Window.wav",          22050),
    ("sfx_paper",         "Assets/SFX/SFX_Pick_Up_Folder.wav",  22050),
    ("sfx_put_back",      "Assets/SFX/SFX_Put_Back_Folder.wav", 22050),
    ("sfx_click",         "Assets/SFX/SFX_Button.wav",          22050),
    ("sfx_select",        "Assets/SFX/SFX_Select.wav",          22050),
    ("sfx_deny",          "Assets/SFX/Fail.wav",                22050),
    ("sfx_badge",         "Assets/SFX/SFX_Badge.wav",           22050),
    ("sfx_pickup",        "Assets/SFX/SFX_Pickup.wav",          22050),
    ("sfx_magic_dust",    "Assets/SFX/SFX_Magic_Dust.wav",      22050),
    ("sfx_next",          "Assets/SFX/SFX_Pip_Next.wav",         22050),
    ("sfx_write",         "Assets/SFX/SFX_Write.wav",            22050),
    ("sfx_door",          "Assets/SFX/SFX_Open_Door.wav",       22050),
    ("sfx_close_door",    "Assets/SFX/SFX_Close_Door.wav",      22050),
    ("sfx_footsteps",     "Assets/SFX/SFX_Footsteps.wav",       22050),
    ("sfx_light_switch",  "Assets/SFX/SFX_Light_Switch.wav",    22050),
    ("sfx_zipper",        "Assets/SFX/SFX_Zipper.wav",          22050),
    ("sfx_chains",        "Assets/SFX/SFX_Chains.wav",          22050),
    ("sfx_jail",          "Assets/SFX/SFX_Jail.wav",            22050),
    ("sfx_bite",          "Assets/SFX/SFX_Bite.wav",            22050),
    ("sfx_fine_voice_01", "Assets/SFX/SFX_Fine_Voice_01.wav",   22050),
    ("sfx_fine_voice_02", "Assets/SFX/SFX_Fine_Voice_02.wav",   22050),
    ("sfx_fine_voice_03", "Assets/SFX/SFX_Fine_Voice_03.wav",   22050),
    ("sfx_fine_voice_04", "Assets/SFX/SFX_Fine_Voice_04.wav",   22050),
    ("sfx_evil_voice_01", "Assets/SFX/SFX_Evil_Voice_01.wav",   22050),
    ("sfx_evil_voice_02", "Assets/SFX/SFX_Evil_Voice_02.wav",   22050),
    ("sfx_evil_voice_03", "Assets/SFX/SFX_Evil_Voice_03.wav",   22050),
    ("sfx_evil_voice_04", "Assets/SFX/SFX_Evil_Voice_04.wav",   22050),
    ("sfx_rough_voice_01", "Assets/SFX/SFX_Rough_Voice_01.wav", 22050),
    ("sfx_rough_voice_02", "Assets/SFX/SFX_Rough_Voice_02.wav", 22050),
    ("sfx_rough_voice_03", "Assets/SFX/SFX_Rough_Voice_03.wav", 22050),
    ("sfx_rough_voice_04", "Assets/SFX/SFX_Rough_Voice_04.wav", 22050),
    ("phone_calling_tone", "Assets/SFX/SFX_Calling_Tone.wav", 22050),
    ("phone_no_response_tone", "Assets/SFX/SFX_Dial_Tone.ogg", 22050),
    ("phone_pickup", "Assets/SFX/SFX_Pick_Up_Phone.wav", 22050),
    ("phone_hangup", "Assets/SFX/SFX_Hang_Down_Phone.wav", 22050),
    ("sfx_siren", "Assets/SFX/SFX_Siren.ogg", 22050),
]
for _i in range(1, 10):
    AUDIO.append((f"phone_dial_{_i}", f"Assets/SFX/SFX_Dial_{_i}.wav", 22050))
    AUDIO.append((f"phone_release_{_i}", f"Assets/SFX/SFX_Release_{_i}.wav", 22050))

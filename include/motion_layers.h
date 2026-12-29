/* Generado por tools/export_campaign.py desde las pistas Move del original. */
#pragma once
typedef struct {
    const char *head;     /* textura de cabeza a la que pertenece */
    const char *tex;      /* capa que se mueve */
    short x, y, w, h;     /* posicion en el lienzo del retrato */
    float length;
    unsigned char keys;
    const float *t, *dx, *dy;
} MotionLayer;
static const float g_motion_t0[] = { 0.000f, 1.500f, 2.133f, 2.767f, 3.100f, 3.833f, 4.200f, 4.533f, 5.000f };
static const float g_motion_dx0[] = { 0.000f, 0.000f, 1.167f, 1.167f, 0.667f, 0.667f, -1.833f, -1.833f, 0.000f };
static const float g_motion_dy0[] = { 0.000f, 0.000f, -0.833f, -0.833f, 1.500f, 1.500f, -1.167f, -1.167f, 0.000f };
static const float g_motion_t1[] = { 0.000f, 1.033f, 2.000f, 2.467f, 2.967f, 3.533f, 4.133f, 4.600f, 4.967f };
static const float g_motion_dx1[] = { -0.000f, -0.000f, -1.826f, -1.826f, -1.159f, -1.159f, 1.674f, 1.674f, -0.000f };
static const float g_motion_dy1[] = { 0.000f, 0.000f, -2.165f, -2.165f, 2.001f, 2.001f, -0.665f, -0.665f, 0.000f };
static const float g_motion_t2[] = { 0.000f, 1.467f, 2.133f, 2.900f, 3.267f, 3.633f, 4.000f, 4.400f, 5.033f };
static const float g_motion_dx2[] = { -0.000f, -0.000f, 0.939f, 0.939f, -1.395f, -1.395f, -0.061f, -0.061f, -0.000f };
static const float g_motion_dy2[] = { 0.000f, 0.000f, 1.368f, 1.368f, 0.034f, 0.034f, -1.799f, -1.799f, 0.000f };
static const float g_motion_t3[] = { 0.000f, 1.700f, 2.333f, 2.967f, 3.400f, 3.767f, 4.233f, 4.667f, 5.067f };
static const float g_motion_dx3[] = { 0.000f, 0.000f, 1.386f, 1.386f, -0.280f, -0.280f, -1.114f, -1.114f, 0.000f };
static const float g_motion_dy3[] = { -0.000f, -0.000f, -0.179f, -0.179f, -1.512f, -1.512f, 0.654f, 0.654f, -0.000f };
static const float g_motion_t4[] = { 0.000f, 1.100f, 2.000f, 2.667f, 3.100f, 3.567f, 4.133f, 4.833f, 5.067f };
static const float g_motion_dx4[] = { -0.000f, -0.000f, -1.745f, -1.745f, 1.255f, 1.255f, -1.745f, -1.745f, -0.000f };
static const float g_motion_dy4[] = { 0.000f, 0.000f, 0.634f, 0.634f, 1.801f, 1.801f, -1.533f, -1.533f, 0.000f };
static const float g_motion_t5[] = { 0.000f, 1.733f, 2.233f, 2.800f, 3.400f, 3.867f, 4.267f, 4.667f, 5.067f };
static const float g_motion_dx5[] = { 0.000f, 0.000f, -2.062f, -2.062f, -1.062f, -1.062f, 1.771f, 1.771f, 0.000f };
static const float g_motion_dy5[] = { 0.000f, 0.000f, 1.631f, 1.631f, -2.202f, -2.202f, 0.298f, 0.298f, 0.000f };
static const float g_motion_t6[] = { 0.000f, 1.500f, 2.133f, 2.767f, 3.100f, 3.833f, 4.200f, 4.533f, 5.000f };
static const float g_motion_dx6[] = { 0.000f, 0.000f, 1.167f, 1.167f, 0.667f, 0.667f, -1.833f, -1.833f, 0.000f };
static const float g_motion_dy6[] = { 0.000f, 0.000f, -0.833f, -0.833f, 1.500f, 1.500f, -1.167f, -1.167f, 0.000f };
static const float g_motion_t7[] = { 0.000f, 1.033f, 2.000f, 2.467f, 2.967f, 3.533f, 4.133f, 4.600f, 4.967f };
static const float g_motion_dx7[] = { -0.000f, -0.000f, -1.826f, -1.826f, -1.159f, -1.159f, 1.674f, 1.674f, -0.000f };
static const float g_motion_dy7[] = { 0.000f, 0.000f, -2.165f, -2.165f, 2.001f, 2.001f, -0.665f, -0.665f, 0.000f };
static const float g_motion_t8[] = { 0.000f, 1.467f, 2.133f, 2.900f, 3.267f, 3.633f, 4.000f, 4.400f, 5.033f };
static const float g_motion_dx8[] = { -0.000f, -0.000f, 0.939f, 0.939f, -1.395f, -1.395f, -0.061f, -0.061f, -0.000f };
static const float g_motion_dy8[] = { 0.000f, 0.000f, 1.368f, 1.368f, 0.034f, 0.034f, -1.799f, -1.799f, 0.000f };
static const float g_motion_t9[] = { 0.000f, 1.700f, 2.333f, 2.967f, 3.400f, 3.767f, 4.233f, 4.667f, 5.067f };
static const float g_motion_dx9[] = { 0.000f, 0.000f, 1.386f, 1.386f, -0.280f, -0.280f, -1.114f, -1.114f, 0.000f };
static const float g_motion_dy9[] = { -0.000f, -0.000f, -0.179f, -0.179f, -1.512f, -1.512f, 0.654f, 0.654f, -0.000f };
static const float g_motion_t10[] = { 0.000f, 1.100f, 2.000f, 2.667f, 3.100f, 3.567f, 4.133f, 4.833f, 5.067f };
static const float g_motion_dx10[] = { -0.000f, -0.000f, -1.745f, -1.745f, 1.255f, 1.255f, -1.745f, -1.745f, -0.000f };
static const float g_motion_dy10[] = { 0.000f, 0.000f, 0.634f, 0.634f, 1.801f, 1.801f, -1.533f, -1.533f, 0.000f };
static const float g_motion_t11[] = { 0.000f, 1.733f, 2.233f, 2.800f, 3.400f, 3.867f, 4.267f, 4.667f, 5.067f };
static const float g_motion_dx11[] = { 0.000f, 0.000f, -2.062f, -2.062f, -1.062f, -1.062f, 1.771f, 1.771f, 0.000f };
static const float g_motion_dy11[] = { 0.000f, 0.000f, 1.631f, 1.631f, -2.202f, -2.202f, 0.298f, 0.298f, 0.000f };
static const float g_motion_t12[] = { 0.000f, 1.433f, 2.400f, 2.800f, 3.733f, 4.100f, 5.067f, 5.600f };
static const float g_motion_dx12[] = { -0.000f, -0.000f, -1.833f, -1.833f, 1.167f, 1.167f, 2.000f, 2.000f };
static const float g_motion_dy12[] = { 0.000f, 0.000f, -1.500f, -1.500f, 2.500f, 2.500f, -2.167f, -2.167f };
static const float g_motion_t13[] = { 0.000f, 1.000f, 1.767f, 2.200f, 2.867f, 3.233f, 3.900f, 4.300f };
static const float g_motion_dx13[] = { 0.000f, 0.000f, -2.333f, -2.333f, -1.667f, -1.667f, -2.833f, -2.833f };
static const float g_motion_dy13[] = { 0.000f, 0.000f, -1.333f, -1.333f, 2.500f, 2.500f, -0.333f, -0.333f };
static const float g_motion_t14[] = { 0.000f, 1.000f, 1.700f, 2.067f, 2.767f, 3.267f, 4.033f, 4.433f };
static const float g_motion_dx14[] = { -0.000f, -0.000f, 1.833f, 1.833f, 2.167f, 2.167f, 2.500f, 2.500f };
static const float g_motion_dy14[] = { 0.000f, 0.000f, 1.833f, 1.833f, -1.667f, -1.667f, -0.000f, -0.000f };
static const float g_motion_t15[] = { 0.000f, 1.000f, 1.767f, 2.200f, 2.867f, 3.233f, 3.900f, 4.300f };
static const float g_motion_dx15[] = { 0.000f, 0.000f, -2.333f, -2.333f, -1.667f, -1.667f, -2.833f, -2.833f };
static const float g_motion_dy15[] = { 0.000f, 0.000f, -1.333f, -1.333f, 2.500f, 2.500f, -0.333f, -0.333f };
static const float g_motion_t16[] = { 0.000f, 1.000f, 1.700f, 2.067f, 2.767f, 3.267f, 4.033f, 4.433f };
static const float g_motion_dx16[] = { -0.000f, -0.000f, 1.833f, 1.833f, 2.167f, 2.167f, 2.500f, 2.500f };
static const float g_motion_dy16[] = { 0.000f, 0.000f, 1.833f, 1.833f, -1.667f, -1.667f, -0.000f, -0.000f };
static const float g_motion_t17[] = { 0.000f, 1.000f, 1.767f, 2.200f, 2.867f, 3.233f, 3.900f, 4.300f };
static const float g_motion_dx17[] = { 0.000f, 0.000f, -2.333f, -2.333f, -1.667f, -1.667f, -2.833f, -2.833f };
static const float g_motion_dy17[] = { 0.000f, 0.000f, -1.333f, -1.333f, 2.500f, 2.500f, -0.333f, -0.333f };
static const float g_motion_t18[] = { 0.000f, 1.000f, 1.700f, 2.067f, 2.767f, 3.267f, 4.033f, 4.433f };
static const float g_motion_dx18[] = { -0.000f, -0.000f, 1.833f, 1.833f, 2.167f, 2.167f, 2.500f, 2.500f };
static const float g_motion_dy18[] = { 0.000f, 0.000f, 1.833f, 1.833f, -1.667f, -1.667f, -0.000f, -0.000f };
static const float g_motion_t19[] = { 0.000f, 1.200f, 2.000f, 2.567f, 3.533f, 4.100f, 4.833f, 5.233f };
static const float g_motion_dx19[] = { -0.000f, -0.000f, -1.139f, -1.139f, 2.861f, 2.861f, -1.639f, -1.639f };
static const float g_motion_dy19[] = { 0.000f, 0.000f, -1.833f, -1.833f, 1.167f, 1.167f, 2.001f, 2.001f };
static const float g_motion_t20[] = { 0.000f, 1.000f, 1.767f, 2.200f, 2.867f, 3.233f, 3.900f, 4.300f };
static const float g_motion_dx20[] = { 0.000f, 0.000f, -2.800f, -2.800f, -2.000f, -2.000f, -3.400f, -3.400f };
static const float g_motion_dy20[] = { 0.000f, 0.000f, -1.600f, -1.600f, 3.000f, 3.000f, -0.400f, -0.400f };
static const float g_motion_t21[] = { 0.000f, 1.000f, 1.700f, 2.067f, 2.767f, 3.267f, 4.033f, 4.433f };
static const float g_motion_dx21[] = { -0.000f, -0.000f, 2.200f, 2.200f, 2.600f, 2.600f, 3.000f, 3.000f };
static const float g_motion_dy21[] = { 0.000f, 0.000f, 2.200f, 2.200f, -2.000f, -2.000f, -0.000f, -0.000f };
static const float g_motion_t22[] = { 0.000f, 1.000f, 1.767f, 2.200f, 2.867f, 3.233f, 3.900f, 4.300f };
static const float g_motion_dx22[] = { 0.000f, 0.000f, -2.333f, -2.333f, -1.667f, -1.667f, -2.833f, -2.833f };
static const float g_motion_dy22[] = { 0.000f, 0.000f, -1.333f, -1.333f, 2.500f, 2.500f, -0.333f, -0.333f };
static const float g_motion_t23[] = { 0.000f, 1.000f, 1.700f, 2.067f, 2.767f, 3.267f, 4.033f, 4.433f };
static const float g_motion_dx23[] = { -0.000f, -0.000f, 1.833f, 1.833f, 2.167f, 2.167f, 2.500f, 2.500f };
static const float g_motion_dy23[] = { 0.000f, 0.000f, 1.833f, 1.833f, -1.667f, -1.667f, -0.000f, -0.000f };
static const float g_motion_t24[] = { 0.000f, 1.000f, 1.767f, 2.200f, 2.867f, 3.233f, 3.900f, 4.300f };
static const float g_motion_dx24[] = { -0.000f, -0.000f, 2.000f, 2.000f, 1.385f, 1.385f, 2.412f, 2.412f };
static const float g_motion_dy24[] = { 0.000f, 0.000f, 1.104f, 1.104f, -2.146f, -2.146f, 0.248f, 0.248f };
static const float g_motion_t25[] = { 0.000f, 1.000f, 1.700f, 2.067f, 2.767f, 3.267f, 4.033f, 4.433f };
static const float g_motion_dx25[] = { 0.000f, 0.000f, 0.487f, 0.487f, 2.313f, 2.313f, 1.797f, 1.797f };
static const float g_motion_dy25[] = { -0.000f, -0.000f, 2.149f, 2.149f, -0.216f, -0.216f, 1.134f, 1.134f };
static const float g_motion_t26[] = { 0.000f, 1.000f, 1.767f, 2.200f, 2.867f, 3.233f, 3.900f, 4.300f };
static const float g_motion_dx26[] = { 0.000f, 0.000f, -2.333f, -2.333f, -1.667f, -1.667f, -2.833f, -2.833f };
static const float g_motion_dy26[] = { 0.000f, 0.000f, -1.333f, -1.333f, 2.500f, 2.500f, -0.333f, -0.333f };
static const float g_motion_t27[] = { 0.000f, 1.000f, 1.700f, 2.067f, 2.767f, 3.267f, 4.033f, 4.433f };
static const float g_motion_dx27[] = { -0.000f, -0.000f, 1.833f, 1.833f, 2.167f, 2.167f, 2.500f, 2.500f };
static const float g_motion_dy27[] = { 0.000f, 0.000f, 1.833f, 1.833f, -1.667f, -1.667f, -0.000f, -0.000f };
static const float g_motion_t28[] = { 0.000f, 1.200f, 2.000f, 2.567f, 3.533f, 4.100f, 4.833f, 5.233f };
static const float g_motion_dx28[] = { 0.000f, 0.000f, 1.204f, 1.204f, -2.900f, -2.900f, 1.567f, 1.567f };
static const float g_motion_dy28[] = { 0.000f, 0.000f, 1.791f, 1.791f, -1.065f, -1.065f, -2.058f, -2.058f };
static const float g_motion_t29[] = { 0.000f, 1.500f, 2.133f, 2.767f, 3.100f, 3.833f, 4.200f, 4.533f, 5.000f };
static const float g_motion_dx29[] = { -0.000f, -0.000f, -0.241f, -0.241f, -1.711f, -1.711f, 2.350f, 2.350f, -0.000f };
static const float g_motion_dy29[] = { 0.000f, 0.000f, 1.575f, 1.575f, -0.632f, -0.632f, -0.555f, -0.555f, 0.000f };
static const float g_motion_t30[] = { 0.000f, 1.033f, 2.000f, 2.467f, 2.967f, 3.533f, 4.133f, 4.600f, 4.967f };
static const float g_motion_dx30[] = { -0.000f, -0.000f, -1.712f, -1.712f, -0.493f, -0.493f, 1.104f, 1.104f, -0.000f };
static const float g_motion_dy30[] = { 0.000f, 0.000f, -1.257f, -1.257f, 1.663f, 1.663f, -0.780f, -0.780f, 0.000f };
static const float g_motion_t31[] = { 0.000f, 1.467f, 2.133f, 2.900f, 3.267f, 3.633f, 4.000f, 4.400f, 5.033f };
static const float g_motion_dx31[] = { -0.000f, -0.000f, 0.939f, 0.939f, -1.395f, -1.395f, -0.061f, -0.061f, -0.000f };
static const float g_motion_dy31[] = { 0.000f, 0.000f, 1.368f, 1.368f, 0.034f, 0.034f, -1.799f, -1.799f, 0.000f };
static const float g_motion_t32[] = { 0.000f, 1.700f, 2.333f, 2.967f, 3.400f, 3.767f, 4.233f, 4.667f, 5.067f };
static const float g_motion_dx32[] = { 0.000f, 0.000f, 1.486f, 1.486f, -0.300f, -0.300f, -1.193f, -1.193f, 0.000f };
static const float g_motion_dy32[] = { -0.000f, -0.000f, -0.192f, -0.192f, -1.620f, -1.620f, 0.701f, 0.701f, -0.000f };
static const float g_motion_t33[] = { 0.000f, 1.100f, 2.000f, 2.667f, 3.100f, 3.567f, 4.133f, 4.833f, 5.067f };
static const float g_motion_dx33[] = { -0.000f, -0.000f, -1.761f, -1.761f, 1.205f, 1.205f, -1.701f, -1.701f, -0.000f };
static const float g_motion_dy33[] = { 0.000f, 0.000f, 0.585f, 0.585f, 1.835f, 1.835f, -1.581f, -1.581f, 0.000f };
static const float g_motion_t34[] = { 0.000f, 1.733f, 2.233f, 2.800f, 3.400f, 3.867f, 4.267f, 4.667f, 5.067f };
static const float g_motion_dx34[] = { 0.000f, 0.000f, -2.172f, -2.172f, -0.905f, -0.905f, 1.746f, 1.746f, 0.000f };
static const float g_motion_dy34[] = { 0.000f, 0.000f, 1.482f, 1.482f, -2.272f, -2.272f, 0.422f, 0.422f, 0.000f };
static const float g_motion_t35[] = { 0.000f, 1.267f, 2.167f, 3.100f, 3.733f, 4.533f };
static const float g_motion_dx35[] = { -0.000f, -0.000f, -1.542f, -1.542f, 1.291f, 1.291f };
static const float g_motion_dy35[] = { 0.000f, 0.000f, -0.243f, -0.243f, 1.757f, 1.757f };
static const float g_motion_t36[] = { 0.000f, 1.400f, 2.333f, 3.267f, 4.233f, 4.733f };
static const float g_motion_dx36[] = { -0.000f, -0.000f, -2.042f, -2.042f, 1.458f, 1.458f };
static const float g_motion_dy36[] = { 0.000f, 0.000f, -2.243f, -2.243f, 0.757f, 0.757f };
static const float g_motion_t37[] = { 0.000f, 0.967f, 1.633f, 2.167f, 2.833f, 3.633f, 4.233f, 4.733f };
static const float g_motion_dx37[] = { -0.000f, -0.000f, -1.876f, -1.876f, -0.376f, -0.376f, 0.624f, 0.624f };
static const float g_motion_dy37[] = { 0.000f, 0.000f, -1.076f, -1.076f, 1.091f, 1.091f, -1.076f, -1.076f };
static const float g_motion_t38[] = { 0.000f, 1.633f, 2.200f, 2.900f, 3.433f, 3.933f, 4.433f, 4.800f };
static const float g_motion_dx38[] = { -0.000f, -0.000f, 1.406f, 1.406f, 1.239f, 1.239f, -0.928f, -0.928f };
static const float g_motion_dy38[] = { 0.000f, 0.000f, 0.676f, 0.676f, -2.157f, -2.157f, 1.676f, 1.676f };
static const float g_motion_t39[] = { 0.000f, 1.200f, 2.000f, 2.567f, 3.533f, 4.100f, 4.833f, 5.233f };
static const float g_motion_dx39[] = { -0.000f, -0.000f, -1.365f, -1.365f, 2.986f, 2.986f, -1.370f, -1.370f };
static const float g_motion_dy39[] = { 0.000f, 0.000f, -1.672f, -1.672f, 0.791f, 0.791f, 2.194f, 2.194f };
static const MotionLayer g_motion_layers[] = {
    { "nb_actor_roman_wanted_01_00_head", "nb_actor_roman_wanted_01_00_eye00", 182, 84, 2, 3, 5.000f, 9, g_motion_t0, g_motion_dx0, g_motion_dy0 },
    { "nb_actor_roman_wanted_01_00_head", "nb_actor_roman_wanted_01_00_eye01", 194, 114, 3, 3, 5.000f, 9, g_motion_t1, g_motion_dx1, g_motion_dy1 },
    { "nb_actor_roman_wanted_01_00_head", "nb_actor_roman_wanted_01_00_eye02", 212, 123, 2, 2, 5.000f, 9, g_motion_t2, g_motion_dx2, g_motion_dy2 },
    { "nb_actor_roman_wanted_01_00_head", "nb_actor_roman_wanted_01_00_eye03", 207, 81, 2, 2, 5.000f, 9, g_motion_t3, g_motion_dx3, g_motion_dy3 },
    { "nb_actor_roman_wanted_01_00_head", "nb_actor_roman_wanted_01_00_eye04", 223, 79, 3, 3, 5.000f, 9, g_motion_t4, g_motion_dx4, g_motion_dy4 },
    { "nb_actor_roman_wanted_01_00_head", "nb_actor_roman_wanted_01_00_eye05", 200, 67, 3, 3, 5.000f, 9, g_motion_t5, g_motion_dx5, g_motion_dy5 },
    { "nb_actor_roman_wanted_01_01_head", "nb_actor_roman_wanted_01_01_eye00", 182, 84, 2, 3, 5.000f, 9, g_motion_t6, g_motion_dx6, g_motion_dy6 },
    { "nb_actor_roman_wanted_01_01_head", "nb_actor_roman_wanted_01_01_eye01", 194, 114, 3, 3, 5.000f, 9, g_motion_t7, g_motion_dx7, g_motion_dy7 },
    { "nb_actor_roman_wanted_01_01_head", "nb_actor_roman_wanted_01_01_eye02", 212, 123, 2, 2, 5.000f, 9, g_motion_t8, g_motion_dx8, g_motion_dy8 },
    { "nb_actor_roman_wanted_01_01_head", "nb_actor_roman_wanted_01_01_eye03", 207, 81, 2, 2, 5.000f, 9, g_motion_t9, g_motion_dx9, g_motion_dy9 },
    { "nb_actor_roman_wanted_01_01_head", "nb_actor_roman_wanted_01_01_eye04", 223, 79, 3, 3, 5.000f, 9, g_motion_t10, g_motion_dx10, g_motion_dy10 },
    { "nb_actor_roman_wanted_01_01_head", "nb_actor_roman_wanted_01_01_eye05", 200, 67, 3, 3, 5.000f, 9, g_motion_t11, g_motion_dx11, g_motion_dy11 },
    { "nb_actor_albertsky_wanted_04_00_head", "nb_actor_albertsky_wanted_04_00_eye00", 202, 69, 3, 4, 6.000f, 8, g_motion_t12, g_motion_dx12, g_motion_dy12 },
    { "nb_actor_angus_doppel_soft_02_head", "nb_actor_angus_doppel_soft_02_eye00", 185, 83, 3, 3, 5.000f, 8, g_motion_t13, g_motion_dx13, g_motion_dy13 },
    { "nb_actor_angus_doppel_soft_02_head", "nb_actor_angus_doppel_soft_02_eye01", 216, 83, 3, 3, 5.000f, 8, g_motion_t14, g_motion_dx14, g_motion_dy14 },
    { "nb_actor_angus_doppel_soft_08_head", "nb_actor_angus_doppel_soft_08_eye00", 185, 83, 3, 3, 5.000f, 8, g_motion_t15, g_motion_dx15, g_motion_dy15 },
    { "nb_actor_angus_doppel_soft_08_head", "nb_actor_angus_doppel_soft_08_eye01", 216, 83, 3, 3, 5.000f, 8, g_motion_t16, g_motion_dx16, g_motion_dy16 },
    { "nb_actor_selenne_doppel_soft_03_head", "nb_actor_selenne_doppel_soft_03_eye00", 187, 67, 3, 3, 5.000f, 8, g_motion_t17, g_motion_dx17, g_motion_dy17 },
    { "nb_actor_selenne_doppel_soft_03_head", "nb_actor_selenne_doppel_soft_03_eye01", 218, 67, 3, 3, 5.000f, 8, g_motion_t18, g_motion_dx18, g_motion_dy18 },
    { "nb_actor_margarette_doppel_soft_05_head", "nb_actor_margarette_doppel_soft_05_eye00", 201, 60, 3, 3, 6.000f, 8, g_motion_t19, g_motion_dx19, g_motion_dy19 },
    { "nb_actor_nacha_doppel_soft_03_head", "nb_actor_nacha_doppel_soft_03_eye00", 182, 86, 3, 3, 5.000f, 8, g_motion_t20, g_motion_dx20, g_motion_dy20 },
    { "nb_actor_nacha_doppel_soft_03_head", "nb_actor_nacha_doppel_soft_03_eye01", 223, 86, 3, 3, 5.000f, 8, g_motion_t21, g_motion_dx21, g_motion_dy21 },
    { "nb_actor_anastacha_doppel_soft_03_head", "nb_actor_anastacha_doppel_soft_03_eye00", 181, 114, 3, 3, 5.000f, 8, g_motion_t22, g_motion_dx22, g_motion_dy22 },
    { "nb_actor_anastacha_doppel_soft_03_head", "nb_actor_anastacha_doppel_soft_03_eye01", 220, 114, 3, 3, 5.000f, 8, g_motion_t23, g_motion_dx23, g_motion_dy23 },
    { "nb_actor_mia_wanted_14_00_head", "nb_actor_mia_wanted_14_00_eye00", 162, 45, 2, 2, 5.000f, 8, g_motion_t24, g_motion_dx24, g_motion_dy24 },
    { "nb_actor_mia_wanted_14_00_head", "nb_actor_mia_wanted_14_00_eye01", 249, 50, 2, 2, 5.000f, 8, g_motion_t25, g_motion_dx25, g_motion_dy25 },
    { "nb_actor_afton_doppel_soft_03_head", "nb_actor_afton_doppel_soft_03_eye00", 183, 78, 3, 3, 5.000f, 8, g_motion_t26, g_motion_dx26, g_motion_dy26 },
    { "nb_actor_afton_doppel_soft_03_head", "nb_actor_afton_doppel_soft_03_eye01", 219, 79, 3, 3, 5.000f, 8, g_motion_t27, g_motion_dx27, g_motion_dy27 },
    { "nb_actor_steven_doppel_soft_01_head", "nb_actor_steven_doppel_soft_01_eye10", 201, 63, 3, 3, 6.000f, 8, g_motion_t28, g_motion_dx28, g_motion_dy28 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye00", 165, 92, 5, 5, 5.000f, 9, g_motion_t29, g_motion_dx29, g_motion_dy29 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye01", 202, 104, 2, 2, 5.000f, 9, g_motion_t30, g_motion_dx30, g_motion_dy30 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye02", 226, 109, 2, 2, 5.000f, 9, g_motion_t31, g_motion_dx31, g_motion_dy31 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye03", 212, 66, 2, 2, 5.000f, 9, g_motion_t32, g_motion_dx32, g_motion_dy32 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye04", 215, 91, 3, 3, 5.000f, 9, g_motion_t33, g_motion_dx33, g_motion_dy33 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye05", 189, 52, 3, 3, 5.000f, 9, g_motion_t34, g_motion_dx34, g_motion_dy34 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye06", 189, 74, 2, 2, 5.000f, 6, g_motion_t35, g_motion_dx35, g_motion_dy35 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye07", 231, 78, 2, 2, 5.000f, 6, g_motion_t36, g_motion_dx36, g_motion_dy36 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye08", 229, 49, 2, 2, 5.000f, 8, g_motion_t37, g_motion_dx37, g_motion_dy37 },
    { "nb_actor_steven_wanted_17_00_head", "nb_actor_steven_wanted_17_00_eye09", 214, 40, 2, 2, 5.000f, 8, g_motion_t38, g_motion_dx38, g_motion_dy38 },
    { "nb_actor_mclooy_doppel_soft_02_head", "nb_actor_mclooy_doppel_soft_02_eye00", 199, 71, 3, 3, 6.000f, 8, g_motion_t39, g_motion_dx39, g_motion_dy39 },
};

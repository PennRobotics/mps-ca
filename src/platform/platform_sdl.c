#include "platform.h"
#include "../core/png.h"
#include <SDL.h>
#include <math.h>
#include <string.h>

#define W 320
#define H 200

static SDL_Window *g_win;
static SDL_Renderer *g_ren;
static SDL_Texture *g_tex;      /* 320x200, nearest */
static SDL_Texture *g_big;      /* integer-scaled copy, sampled linearly */
static int g_big_scale;
static CaPlatConfig g_cfg;
static bool g_quit;

static u8 g_last_page[W * H];
static u8 g_last_pal[256][3];

/* ------------------------------------------------------------ keyboard */

static u16 g_kbuf[16];
static int g_khead, g_ktail;
static u8 g_shift;

static void kb_push(u16 k) {
    int n = (g_ktail + 1) & 15;
    if (n == g_khead) return;               /* BIOS buffer full: drop */
    g_kbuf[g_ktail] = k;
    g_ktail = n;
}

typedef struct { SDL_Keycode key; u8 scan, plain, shifted; } KeyMap;
static const KeyMap keymap[] = {
    {SDLK_ESCAPE, 0x01, 0x1B, 0x1B}, {SDLK_1, 0x02, '1', '!'}, {SDLK_2, 0x03, '2', '@'},
    {SDLK_3, 0x04, '3', '#'}, {SDLK_4, 0x05, '4', '$'}, {SDLK_5, 0x06, '5', '%'},
    {SDLK_6, 0x07, '6', '^'}, {SDLK_7, 0x08, '7', '&'}, {SDLK_8, 0x09, '8', '*'},
    {SDLK_9, 0x0A, '9', '('}, {SDLK_0, 0x0B, '0', ')'}, {SDLK_MINUS, 0x0C, '-', '_'},
    {SDLK_EQUALS, 0x0D, '=', '+'}, {SDLK_BACKSPACE, 0x0E, 0x08, 0x08}, {SDLK_TAB, 0x0F, 0x09, 0},
    {SDLK_q, 0x10, 'q', 'Q'}, {SDLK_w, 0x11, 'w', 'W'}, {SDLK_e, 0x12, 'e', 'E'},
    {SDLK_r, 0x13, 'r', 'R'}, {SDLK_t, 0x14, 't', 'T'}, {SDLK_y, 0x15, 'y', 'Y'},
    {SDLK_u, 0x16, 'u', 'U'}, {SDLK_i, 0x17, 'i', 'I'}, {SDLK_o, 0x18, 'o', 'O'},
    {SDLK_p, 0x19, 'p', 'P'}, {SDLK_LEFTBRACKET, 0x1A, '[', '{'}, {SDLK_RIGHTBRACKET, 0x1B, ']', '}'},
    {SDLK_RETURN, 0x1C, 0x0D, 0x0D}, {SDLK_a, 0x1E, 'a', 'A'}, {SDLK_s, 0x1F, 's', 'S'},
    {SDLK_d, 0x20, 'd', 'D'}, {SDLK_f, 0x21, 'f', 'F'}, {SDLK_g, 0x22, 'g', 'G'},
    {SDLK_h, 0x23, 'h', 'H'}, {SDLK_j, 0x24, 'j', 'J'}, {SDLK_k, 0x25, 'k', 'K'},
    {SDLK_l, 0x26, 'l', 'L'}, {SDLK_SEMICOLON, 0x27, ';', ':'}, {SDLK_QUOTE, 0x28, '\'', '"'},
    {SDLK_BACKQUOTE, 0x29, '`', '~'}, {SDLK_BACKSLASH, 0x2B, '\\', '|'}, {SDLK_z, 0x2C, 'z', 'Z'},
    {SDLK_x, 0x2D, 'x', 'X'}, {SDLK_c, 0x2E, 'c', 'C'}, {SDLK_v, 0x2F, 'v', 'V'},
    {SDLK_b, 0x30, 'b', 'B'}, {SDLK_n, 0x31, 'n', 'N'}, {SDLK_m, 0x32, 'm', 'M'},
    {SDLK_COMMA, 0x33, ',', '<'}, {SDLK_PERIOD, 0x34, '.', '>'}, {SDLK_SLASH, 0x35, '/', '?'},
    {SDLK_KP_MULTIPLY, 0x37, '*', '*'}, {SDLK_SPACE, 0x39, ' ', ' '},
    {SDLK_KP_MINUS, 0x4A, '-', '-'}, {SDLK_KP_PLUS, 0x4E, '+', '+'},
    {SDLK_KP_ENTER, 0x1C, 0x0D, 0x0D}, {SDLK_KP_DIVIDE, 0x35, '/', '/'},
    /* extended keys: ASCII 0 */
    {SDLK_HOME, 0x47, 0, 0}, {SDLK_UP, 0x48, 0, 0}, {SDLK_PAGEUP, 0x49, 0, 0},
    {SDLK_LEFT, 0x4B, 0, 0}, {SDLK_RIGHT, 0x4D, 0, 0}, {SDLK_END, 0x4F, 0, 0},
    {SDLK_DOWN, 0x50, 0, 0}, {SDLK_PAGEDOWN, 0x51, 0, 0}, {SDLK_INSERT, 0x52, 0, 0},
    {SDLK_DELETE, 0x53, 0, 0},
    {SDLK_KP_7, 0x47, 0, '7'}, {SDLK_KP_8, 0x48, 0, '8'}, {SDLK_KP_9, 0x49, 0, '9'},
    {SDLK_KP_4, 0x4B, 0, '4'}, {SDLK_KP_5, 0x4C, 0, '5'}, {SDLK_KP_6, 0x4D, 0, '6'},
    {SDLK_KP_1, 0x4F, 0, '1'}, {SDLK_KP_2, 0x50, 0, '2'}, {SDLK_KP_3, 0x51, 0, '3'},
    {SDLK_KP_0, 0x52, 0, '0'}, {SDLK_KP_PERIOD, 0x53, 0, '.'},
};

static bool g_numlock;              /* the BIOS's NumLock (0040:0017 bit 5), not the host's */
static bool g_moves;                /* TAC is reading its movement keys (it set NumLock for them) */
static double g_arrow_next;         /* --combine-arrows: when the held arrows repeat next */
#define ARROW_REPEAT (1.0 / 20.0)   /* faster than TAC's turns (2-6 ticks) */

void ca_kb_set_numlock(bool on, bool moves) { g_numlock = on; g_moves = moves; }
bool ca_kb_numlock(void) { return g_numlock; }

/* the keypad's digit (walk) or cursor (jump) word for a direction */
u16 ca_kb_arrow_code(int dx, int dy, bool shift) {
    static const u16 walk[3][3] = {{0x4737, 0x4b34, 0x4f31}, {0x4838, 0, 0x5032}, {0x4939, 0x4d36, 0x5133}};
    static const u16 jump[3][3] = {{0x4700, 0x4b00, 0x4f00}, {0x4800, 0, 0x5000}, {0x4900, 0x4d00, 0x5100}};
    if (dx < -1 || dx > 1 || dy < -1 || dy > 1) return 0;
    return shift ? jump[dx + 1][dy + 1] : walk[dx + 1][dy + 1];
}

/* held keys, from the events (SDL resets them with key-ups on losing focus) */
static u8 g_arrows;                 /* 1 up, 2 down, 4 left, 8 right */
static u8 g_shifts;                 /* 1 left Shift, 2 right */
static u8 arrow_bit(SDL_Keycode k) {
    return k == SDLK_UP ? 1 : k == SDLK_DOWN ? 2 : k == SDLK_LEFT ? 4 : k == SDLK_RIGHT ? 8 : 0;
}
static void track_held(const SDL_KeyboardEvent *e) {
    bool down = e->type == SDL_KEYDOWN;
    u8 a = arrow_bit(e->keysym.sym), sh = e->keysym.sym == SDLK_LSHIFT ? 1 : e->keysym.sym == SDLK_RSHIFT ? 2 : 0;
    if (down) { g_arrows |= a; g_shifts |= sh; }
    else { g_arrows &= (u8)~a; g_shifts &= (u8)~sh; }
}
static bool arrows_combined(void) { return g_cfg.combine_arrows && g_moves; }

/* --letter-pad: during TAC's movement the keys in the places of I O P / K L ; /
 * , . / (US layout; physical places, so I O P / K L Ö / , . - on a German
 * keyboard) are the keypad's 7 8 9 / 4 5 6 / 1 2 3, NumLock and Shift
 * included: they walk, L sneaks, Shift jumps. The right hand walks; the left
 * keeps Shift, Space, S D F (the game's speed) and F1-F10 without crossing
 * over. None of these keys does anything in the movement of the original.
 * With Ctrl or Alt (Alt-P pauses), and outside the movement (dialogs, the
 * computer's prompt), they are what they are. */
static SDL_Keycode letter_pad(const SDL_Keysym *ks) {
    static const struct { SDL_Scancode sc; SDL_Keycode kp; } pad[] = {
        {SDL_SCANCODE_I, SDLK_KP_7}, {SDL_SCANCODE_O, SDLK_KP_8}, {SDL_SCANCODE_P, SDLK_KP_9},
        {SDL_SCANCODE_K, SDLK_KP_4}, {SDL_SCANCODE_L, SDLK_KP_5}, {SDL_SCANCODE_SEMICOLON, SDLK_KP_6},
        {SDL_SCANCODE_COMMA, SDLK_KP_1}, {SDL_SCANCODE_PERIOD, SDLK_KP_2}, {SDL_SCANCODE_SLASH, SDLK_KP_3},
    };
    if (!g_cfg.letter_pad || !g_moves || (ks->mod & (KMOD_CTRL | KMOD_ALT))) return 0;
    for (size_t i = 0; i < CA_ARRAY_LEN(pad); i++)
        if (ks->scancode == pad[i].sc) return pad[i].kp;
    return 0;
}
static u16 held_arrows(void) {
    int dx = (g_arrows & 8 ? 1 : 0) - (g_arrows & 4 ? 1 : 0), dy = (g_arrows & 2 ? 1 : 0) - (g_arrows & 1 ? 1 : 0);
    return ca_kb_arrow_code(dx, dy, g_shifts != 0);
}

static u16 translate(const SDL_Keysym *ks) {
    bool shift = ks->mod & KMOD_SHIFT, ctrl = ks->mod & KMOD_CTRL, alt = ks->mod & KMOD_ALT;
    SDL_Keycode k = ks->sym;
    if (k >= SDLK_F1 && k <= SDLK_F10) {
        int i = k - SDLK_F1;
        u8 sc = alt ? 0x68 + i : ctrl ? 0x5E + i : shift ? 0x54 + i : 0x3B + i;
        return (u16)(sc << 8);
    }
    if (k == SDLK_F11) return (u16)((shift ? 0x87 : 0x85) << 8);
    if (k == SDLK_F12) return (u16)((shift ? 0x88 : 0x86) << 8);
    for (size_t i = 0; i < CA_ARRAY_LEN(keymap); i++) {
        const KeyMap *m = &keymap[i];
        if (m->key != k) continue;
        if (alt) return (u16)(m->scan << 8);
        bool caps = (ks->mod & KMOD_CAPS) && m->plain >= 'a' && m->plain <= 'z';
        bool keypad = k >= SDLK_KP_1 && k <= SDLK_KP_PERIOD;   /* KP_1..9, KP_0, KP_PERIOD */
        u8 a = (shift != (keypad ? g_numlock : caps)) ? m->shifted : m->plain;
        if (ctrl && a >= 0x40 && a < 0x80) a &= 0x1F;
        if (k == SDLK_TAB && shift) return 0x0F00;
        return (u16)(m->scan << 8 | a);
    }
    return 0;
}

/* --------------------------------------------------------------- timer */

static bool g_virtual;
static double g_vsec;

double ca_time_s(void) {
    if (g_virtual) return g_vsec;
    return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency();
}

static double g_rate = CA_TICK_HZ_BIOS;
static double g_base_time;          /* ca_time_s() at the last rate change */
static double g_base_ticks;

static double ticks_now(void) { return g_base_ticks + (ca_time_s() - g_base_time) * g_rate; }
void ca_timer_set_rate(double hz) {
    g_base_ticks = ticks_now();
    g_base_time = ca_time_s();
    g_rate = hz;
}
void ca_time_set_virtual(bool on) {
    double t = ticks_now();
    g_virtual = on;
    g_vsec = 0;
    g_base_ticks = t;
    g_base_time = ca_time_s();
}
bool ca_time_is_virtual(void) { return g_virtual; }
void ca_time_advance(double s) { if (g_virtual && s > 0) g_vsec += s; }
double ca_timer_rate(void) { return g_rate; }
u32 ca_ticks(void) { return (u32)ticks_now(); }

bool ca_wait_until_tick(u32 target) {
    for (;;) {
        if (!ca_plat_pump()) return false;
        double t = ticks_now();
        if ((s32)(target - (u32)t) <= 0) return true;
        double ms = ((double)target - t) * 1000.0 / g_rate;
        if (g_virtual) { g_vsec += ms / 1000.0 + 1e-9; continue; }
        SDL_Delay(ms > 4 ? 2 : (ms > 1 ? 1 : 0));
    }
}

/* --------------------------------------------------------------- video */

static void make_big(void) {
    int ww, wh;
    SDL_GetRendererOutputSize(g_ren, &ww, &wh);
    int s = wh / H;
    if (s < 1) s = 1;
    if (s > 8) s = 8;
    if (g_big && s == g_big_scale) return;
    if (g_big) SDL_DestroyTexture(g_big);
    g_big = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, W * s, H * s);
    SDL_SetTextureScaleMode(g_big, SDL_ScaleModeLinear);
    g_big_scale = s;
}

static void dest_rect(SDL_Rect *r) {
    int ww, wh;
    SDL_GetRendererOutputSize(g_ren, &ww, &wh);
    double ar = g_cfg.aspect ? 4.0 / 3.0 : (double)W / H;
    int w = ww, h = (int)(ww / ar + 0.5);
    if (h > wh) { h = wh; w = (int)(wh * ar + 0.5); }
    if (!g_cfg.aspect) {               /* integer scale when not stretching */
        int s = w / W;
        if (s >= 1) { w = W * s; h = H * s; }
    }
    r->x = (ww - w) / 2; r->y = (wh - h) / 2; r->w = w; r->h = h;
}

static bool g_pads;                            /* the controller subsystem is up */

bool ca_plat_init(const char *title, const CaPlatConfig *cfg) {
    g_cfg = *cfg;
    if (g_cfg.scale < 1) g_cfg.scale = 3;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_EVENTS) != 0) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return false;
    }
    int ww = W * g_cfg.scale, wh = g_cfg.aspect ? ww * 3 / 4 : H * g_cfg.scale;
    g_win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                             SDL_WINDOW_RESIZABLE | (g_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (!g_win) { SDL_Log("SDL_CreateWindow: %s", SDL_GetError()); return false; }
    /* The game reads keys (SDL_KEYDOWN), never text. SDL 2 starts text input
     * on its own, and with it the desktop's input method sees the keys:
     * KDE Plasma's press-and-hold, for one, then holds a key back and shows
     * a menu of similar characters (3: superscript 3, 3/4, ...) instead of
     * repeating it. Without text input the keys come as they are. */
    SDL_StopTextInput();
    /* No vsync: the programs pace themselves on the VGA's 70 Hz retrace
     * (the machine's clock); a present that waited for a 60 Hz monitor
     * would stretch every retrace wait to a monitor frame or two - the
     * teletype, which waits a retrace per column, ran at less than half
     * its speed. */
    g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_TARGETTEXTURE);
    if (!g_ren) g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_TARGETTEXTURE);
    if (!g_ren) { SDL_Log("SDL_CreateRenderer: %s", SDL_GetError()); return false; }
    g_tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H);
    SDL_SetTextureScaleMode(g_tex, SDL_ScaleModeNearest);
    g_base_time = ca_time_s();
    g_base_ticks = 0;
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) == 0) g_pads = true;
    return true;
}

/* ------------------------------------------------------------ joystick */
static SDL_GameController *g_pad;
static SDL_Joystick *g_stick;                  /* a joystick SDL has no controller mapping for */
static SDL_JoystickID g_pad_id = -1;

static void joy_open(int index) {
    if (g_pad || g_stick) return;
    if (SDL_IsGameController(index)) {
        g_pad = SDL_GameControllerOpen(index);
        if (g_pad) g_pad_id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad));
    } else {
        g_stick = SDL_JoystickOpen(index);
        if (g_stick) g_pad_id = SDL_JoystickInstanceID(g_stick);
    }
}
static void joy_close(SDL_JoystickID id) {
    if (id != g_pad_id) return;
    if (g_pad) SDL_GameControllerClose(g_pad);
    if (g_stick) SDL_JoystickClose(g_stick);
    g_pad = NULL;
    g_stick = NULL;
    g_pad_id = -1;
    for (int i = 0; i < SDL_NumJoysticks(); i++) joy_open(i);   /* another one, if there is */
}

/* An analog stick in eight directions: nothing near the middle, else all
 * the way towards the nearest of the eight. The programs take a diagonal
 * only near the corners of the square (MISC#7 past 0x60 of 127 on both
 * axes), which a round stick's gate never reaches: at 45 degrees each axis
 * is at 71 %. */
static void snap8(int *x, int *y) {
    double fx = *x / 32767.0, fy = *y / 32767.0;
    if (fx * fx + fy * fy < 0.35 * 0.35) { *x = *y = 0; return; }
    static const int sx[8] = {1, 1, 0, -1, -1, -1, 0, 1}, sy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    int k = (int)lround(atan2(fy, fx) / (3.14159265358979323846 / 4)) & 7;
    *x = sx[k] * 32767;
    *y = sy[k] * 32767;
}

bool ca_joy_state(s16 *x, s16 *y, u8 *buttons) {
    if (!g_pads) return false;
    if (!g_pad && !g_stick)
        for (int i = 0; i < SDL_NumJoysticks() && !g_pad && !g_stick; i++) joy_open(i);
    int ax = 0, ay = 0, dx = 0, dy = 0, b = 0;
    if (g_pad) {
        ax = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX);
        ay = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY);
        snap8(&ax, &ay);
        dx = SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
           - SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
        dy = SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)
           - SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_UP);
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_A)) b |= 1;   /* the others: */
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_B)) b |= 2;   /* keys (below) */
    } else if (g_stick) {
        if (SDL_JoystickNumAxes(g_stick) >= 2) {
            ax = SDL_JoystickGetAxis(g_stick, 0);
            ay = SDL_JoystickGetAxis(g_stick, 1);
            snap8(&ax, &ay);
        }
        if (SDL_JoystickNumHats(g_stick) > 0) {
            u8 h = SDL_JoystickGetHat(g_stick, 0);
            dx = ((h & SDL_HAT_RIGHT) != 0) - ((h & SDL_HAT_LEFT) != 0);
            dy = ((h & SDL_HAT_DOWN) != 0) - ((h & SDL_HAT_UP) != 0);
        }
        for (int i = 0; i < SDL_JoystickNumButtons(g_stick) && i < 4; i++)
            if (SDL_JoystickGetButton(g_stick, i)) b |= 1 << (i & 1);
    } else {
        return false;
    }
    if (ax < -32767) ax = -32767;
    if (ay < -32767) ay = -32767;
    *x = (s16)(dx ? dx * 32767 : ax);
    *y = (s16)(dy ? dy * 32767 : ay);
    *buttons = (u8)b;
    return true;
}

/* The controller's other buttons type keys (ca_pad_set_keys): a button as
 * it goes down, a trigger past half way (back under a quarter before it
 * counts again), the stick as it comes into a direction (the D-pad's own
 * events for its buttons). */
static u16 g_pad_keys[CA_PAD_COUNT];
static bool g_trig[2];
static int g_stick_dx, g_stick_dy;

void ca_pad_set_keys(const u16 keys[CA_PAD_COUNT]) { memcpy(g_pad_keys, keys, sizeof g_pad_keys); }
bool ca_pad_is_controller(void) { return g_pad != NULL; }

static void pad_press(int b) {
    if (g_pad_keys[b]) kb_push(g_pad_keys[b]);
}

static void pad_button(u8 sdl) {
    static const struct { u8 sdl; u8 pad; } map[] = {
        {SDL_CONTROLLER_BUTTON_A, CA_PAD_SOUTH}, {SDL_CONTROLLER_BUTTON_B, CA_PAD_EAST},
        {SDL_CONTROLLER_BUTTON_X, CA_PAD_WEST}, {SDL_CONTROLLER_BUTTON_Y, CA_PAD_NORTH},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, CA_PAD_L1}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, CA_PAD_R1},
        {SDL_CONTROLLER_BUTTON_BACK, CA_PAD_BACK}, {SDL_CONTROLLER_BUTTON_START, CA_PAD_START},
        {SDL_CONTROLLER_BUTTON_GUIDE, CA_PAD_GUIDE}, {SDL_CONTROLLER_BUTTON_LEFTSTICK, CA_PAD_L3},
        {SDL_CONTROLLER_BUTTON_RIGHTSTICK, CA_PAD_R3}, {SDL_CONTROLLER_BUTTON_DPAD_UP, CA_PAD_UP},
        {SDL_CONTROLLER_BUTTON_DPAD_DOWN, CA_PAD_DOWN}, {SDL_CONTROLLER_BUTTON_DPAD_LEFT, CA_PAD_LEFT},
        {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, CA_PAD_RIGHT},
    };
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (map[i].sdl == sdl) pad_press(map[i].pad);
}

static void pad_axes(void) {
    for (int i = 0; i < 2; i++) {
        int v = SDL_GameControllerGetAxis(g_pad, i ? SDL_CONTROLLER_AXIS_TRIGGERRIGHT : SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        if (!g_trig[i] && v > 16384) { g_trig[i] = true; pad_press(i ? CA_PAD_R2 : CA_PAD_L2); }
        else if (g_trig[i] && v < 8192) g_trig[i] = false;
    }
    int x = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX);
    int y = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY);
    snap8(&x, &y);
    int dx = x > 0 ? 1 : x < 0 ? -1 : 0, dy = y > 0 ? 1 : y < 0 ? -1 : 0;
    if (dy != g_stick_dy && dy) pad_press(dy < 0 ? CA_PAD_UP : CA_PAD_DOWN);
    if (dx != g_stick_dx && dx) pad_press(dx < 0 ? CA_PAD_LEFT : CA_PAD_RIGHT);
    g_stick_dx = dx;
    g_stick_dy = dy;
}

/* --------------------------------------------------------------- audio */

static SDL_AudioDeviceID g_audio;

bool ca_audio_open(int rate) {
    if (g_audio) return true;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
    SDL_AudioSpec want = {0}, have;
    want.freq = rate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    g_audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_audio) { SDL_QuitSubSystem(SDL_INIT_AUDIO); return false; }
    SDL_PauseAudioDevice(g_audio, 0);
    return true;
}

void ca_audio_close(void) {
    if (!g_audio) return;
    SDL_CloseAudioDevice(g_audio);
    g_audio = 0;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void ca_audio_queue(const s16 *frames, int nframes) {
    if (g_audio && nframes > 0) SDL_QueueAudio(g_audio, frames, (Uint32)nframes * 4);
}

int ca_audio_queued(void) { return g_audio ? (int)(SDL_GetQueuedAudioSize(g_audio) / 4) : 0; }

void ca_plat_shutdown(void) {
    ca_audio_close();
    if (g_big) SDL_DestroyTexture(g_big);
    if (g_tex) SDL_DestroyTexture(g_tex);
    if (g_ren) SDL_DestroyRenderer(g_ren);
    if (g_win) SDL_DestroyWindow(g_win);
    g_big = g_tex = NULL; g_ren = NULL; g_win = NULL;
    SDL_Quit();
}

void ca_plat_set_title(const char *title) { if (g_win) SDL_SetWindowTitle(g_win, title); }

void ca_plat_present(const u8 *page, const u8 pal[256][3]) {
    memcpy(g_last_page, page, sizeof g_last_page);
    memcpy(g_last_pal, pal, sizeof g_last_pal);
    if (g_virtual) {                     /* the run is faster than real time: show ~60 frames a second */
        static u32 last_ms;
        u32 now = SDL_GetTicks();
        if (now - last_ms < 16) return;
        last_ms = now;
    }
    u32 lut[256];
    for (int i = 0; i < 256; i++) lut[i] = 0xFF000000u | pal[i][0] << 16 | pal[i][1] << 8 | pal[i][2];
    void *pix;
    int pitch;
    if (SDL_LockTexture(g_tex, NULL, &pix, &pitch) == 0) {
        for (int y = 0; y < H; y++) {
            u32 *row = (u32 *)((u8 *)pix + y * pitch);
            for (int x = 0; x < W; x++) row[x] = lut[page[y * W + x]];
        }
        SDL_UnlockTexture(g_tex);
    }
    SDL_Rect dst;
    dest_rect(&dst);
    SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 255);
    SDL_RenderClear(g_ren);
    bool integer = !g_cfg.aspect && dst.w % W == 0 && dst.h % H == 0;
    if (integer) {
        SDL_RenderCopy(g_ren, g_tex, NULL, &dst);
    } else {
        /* sharp bilinear: nearest to an integer multiple, then linear */
        make_big();
        SDL_SetRenderTarget(g_ren, g_big);
        SDL_RenderCopy(g_ren, g_tex, NULL, NULL);
        SDL_SetRenderTarget(g_ren, NULL);
        SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 255);
        SDL_RenderClear(g_ren);
        SDL_RenderCopy(g_ren, g_big, NULL, &dst);
    }
    SDL_RenderPresent(g_ren);
}

bool ca_plat_screenshot(const char *path) {
    return ca_png_write_indexed(path, g_last_page, W, H, (const u8 (*)[3])g_last_pal, 256);
}

/* -------------------------------------------------------------- events */

static int g_mx, g_my, g_mb;

bool ca_plat_pump(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT: g_quit = true; break;
        case SDL_CONTROLLERDEVICEADDED:
        case SDL_JOYDEVICEADDED: joy_open(e.cdevice.which); break;
        case SDL_CONTROLLERDEVICEREMOVED: joy_close(e.cdevice.which); break;
        case SDL_CONTROLLERBUTTONDOWN:
            if (g_pad && e.cbutton.which == g_pad_id) pad_button(e.cbutton.button);
            break;
        case SDL_CONTROLLERAXISMOTION:
            if (g_pad && e.caxis.which == g_pad_id) pad_axes();
            break;
        case SDL_JOYDEVICEREMOVED: joy_close(e.jdevice.which); break;
        case SDL_WINDOWEVENT:                                   /* (see ca_plat_init) */
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED && SDL_IsTextInputActive()) SDL_StopTextInput();
            break;
        case SDL_KEYDOWN: {
            track_held(&e.key);
            if (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) {
                g_cfg.fullscreen = !g_cfg.fullscreen;
                SDL_SetWindowFullscreen(g_win, g_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                break;
            }
            if (e.key.keysym.sym == SDLK_NUMLOCKCLEAR) {        /* the BIOS toggles its flag */
                if (!e.key.repeat) g_numlock = !g_numlock;
                break;
            }
            if (arrows_combined() && arrow_bit(e.key.keysym.sym) && !(e.key.keysym.mod & (KMOD_CTRL | KMOD_ALT))) {
                if (!e.key.repeat) {                            /* the held ones repeat below */
                    u16 c = held_arrows();
                    if (c) kb_push(c);
                    g_arrow_next = ca_time_s() + ARROW_REPEAT;
                }
                break;
            }
            SDL_Keysym ks = e.key.keysym;
            SDL_Keycode kp = letter_pad(&ks);
            if (kp) ks.sym = kp;
            u16 k = translate(&ks);
            if (k) kb_push(k);
            break;
        }
        case SDL_KEYUP:
            track_held(&e.key);
            if (arrows_combined() && arrow_bit(e.key.keysym.sym)) {  /* one of two let go: the other way */
                u16 c = held_arrows();
                if (c) kb_push(c);
                g_arrow_next = ca_time_s() + ARROW_REPEAT;
            }
            break;
        case SDL_MOUSEMOTION:
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
            SDL_Rect r;
            dest_rect(&r);
            int wx, wy;
            u32 b = SDL_GetMouseState(&wx, &wy);
            int ww, wh, lw, lh;
            SDL_GetWindowSize(g_win, &lw, &lh);
            SDL_GetRendererOutputSize(g_ren, &ww, &wh);
            wx = wx * ww / (lw ? lw : 1);
            wy = wy * wh / (lh ? lh : 1);
            int px = r.w ? (wx - r.x) * W / r.w : 0, py = r.h ? (wy - r.y) * H / r.h : 0;
            if (px < 0) px = 0;
            if (px > W - 1) px = W - 1;
            if (py < 0) py = 0;
            if (py > H - 1) py = H - 1;
            g_mx = px * 2;
            g_my = py;
            g_mb = (b & SDL_BUTTON_LMASK ? 1 : 0) | (b & SDL_BUTTON_RMASK ? 2 : 0);
            break;
        }
        }
    }
    if (arrows_combined() && g_arrows && ca_time_s() >= g_arrow_next) {   /* held arrows: a steady repeat */
        u16 c = held_arrows();
        if (c) kb_push(c);
        g_arrow_next = ca_time_s() + ARROW_REPEAT;
    }
    SDL_Keymod m = SDL_GetModState();
    g_shift = (u8)((m & KMOD_RSHIFT ? 1 : 0) | (m & KMOD_LSHIFT ? 2 : 0) | (m & KMOD_CTRL ? 4 : 0) |
                   (m & KMOD_ALT ? 8 : 0) | (g_numlock ? 0x20 : 0) | (m & KMOD_CAPS ? 0x40 : 0));
    return !g_quit;
}
bool ca_plat_quit_requested(void) { return g_quit; }
void ca_plat_request_quit(void) { g_quit = true; }
void ca_kb_push(u16 key) { kb_push(key); }

bool ca_kb_hit(void) { ca_plat_pump(); return g_khead != g_ktail; }
u16 ca_kb_get(void) {
    ca_plat_pump();
    if (g_khead == g_ktail) return 0;
    u16 k = g_kbuf[g_khead];
    g_khead = (g_khead + 1) & 15;
    return k;
}
u16 ca_kb_wait(void) {
    while (!g_quit) {
        u16 k = ca_kb_get();
        if (k) return k;
        ca_plat_sleep_ms(5);
    }
    return 0;
}
u8 ca_kb_shift_flags(void) { return g_shift; }
void ca_kb_flush(void) { ca_plat_pump(); g_khead = g_ktail = 0; }

void ca_mouse_state(int *x, int *y, int *buttons) {
    ca_plat_pump();
    if (x) *x = g_mx;
    if (y) *y = g_my;
    if (buttons) *buttons = g_mb;
}

void ca_plat_sleep_ms(int ms) {
    if (g_virtual) g_vsec += ms / 1000.0;
    else SDL_Delay((u32)ms);
}

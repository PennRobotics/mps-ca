/* The keyboard model: the BIOS NumLock flag and the keypad, and
 * --combine-arrows and --letter-pad in TAC's movement; the game controller
 * as the joystick. SDL events are pushed by hand on the
 * dummy video driver, on a virtual clock. Exit status 1 on a failure. */
#include "../../src/platform/platform.h"
#include <SDL.h>
#include <stdio.h>

static int g_fail;

static void key(SDL_Keycode k, bool down, u16 mod) {
    SDL_Event e;
    SDL_memset(&e, 0, sizeof e);
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.key.keysym.sym = k;
    e.key.keysym.scancode = SDL_GetScancodeFromKey(k);
    e.key.keysym.mod = mod;
    SDL_PushEvent(&e);
}

/* the key words now in the buffer, then empty */
static void expect(const char *what, const u16 *want, int n) {
    u16 got[16];
    int m = 0;
    for (u16 k; m < 16 && (k = ca_kb_get()) != 0;) got[m++] = k;
    bool ok = m == n;
    for (int i = 0; ok && i < n; i++) ok = got[i] == want[i];
    printf("%-4s %s:", ok ? "ok" : "FAIL", what);
    for (int i = 0; i < m; i++) printf(" %04x", got[i]);
    if (!ok) {
        printf("  (want");
        for (int i = 0; i < n; i++) printf(" %04x", want[i]);
        printf(")");
        g_fail++;
    }
    printf("\n");
}
#define EXPECT(what, ...) do { const u16 w_[] = {__VA_ARGS__}; expect(what, w_, (int)(sizeof w_ / sizeof w_[0])); } while (0)
#define EXPECT_NONE(what) expect(what, NULL, 0)

int main(void) {
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    CaPlatConfig cfg = {1, false, false, true, true};
    if (!ca_plat_init("keys", &cfg)) { fprintf(stderr, "no SDL\n"); return 2; }
    ca_time_set_virtual(true);                       /* repeats only when the test lets time pass */

    key(SDLK_UP, true, 0); key(SDLK_UP, false, 0);
    EXPECT("an arrow outside TAC: the cursor key", 0x4800);
    key(SDLK_KP_8, true, 0); key(SDLK_KP_8, false, 0);
    key(SDLK_KP_8, true, KMOD_LSHIFT); key(SDLK_KP_8, false, KMOD_LSHIFT);
    EXPECT("keypad 8, NumLock off: cursor; with Shift: '8'", 0x4800, 0x4838);

    ca_kb_set_numlock(true, true);                   /* what TAC does for its movement */
    key(SDLK_KP_8, true, 0); key(SDLK_KP_8, false, 0);
    key(SDLK_KP_9, true, KMOD_RSHIFT); key(SDLK_KP_9, false, KMOD_RSHIFT);
    EXPECT("keypad 8, NumLock on: '8' (walk); Shift+9: PgUp (jump)", 0x4838, 0x4900);

    key(SDLK_UP, true, 0);
    EXPECT("--combine-arrows: up walks north", 0x4838);
    key(SDLK_RIGHT, true, 0);
    EXPECT("up and right: north-east", 0x4939);
    ca_plat_sleep_ms(60);
    EXPECT("held: they repeat", 0x4939);
    key(SDLK_UP, false, 0);
    EXPECT("up let go: east", 0x4d36);
    key(SDLK_LSHIFT, true, KMOD_LSHIFT);
    ca_plat_sleep_ms(60);
    EXPECT("Shift held: jumps east", 0x4d00);
    key(SDLK_DOWN, true, KMOD_LSHIFT);
    EXPECT("Shift, right and down: jumps south-east", 0x5100);
    key(SDLK_DOWN, false, KMOD_LSHIFT); key(SDLK_RIGHT, false, KMOD_LSHIFT); key(SDLK_LSHIFT, false, 0);
    ca_plat_sleep_ms(60);
    EXPECT("down let go: east again; then all let go: nothing more", 0x4d00);
    key(SDLK_LEFT, true, 0); key(SDLK_RIGHT, true, 0);
    ca_plat_sleep_ms(60);
    EXPECT("left then right: west, then nothing (they cancel)", 0x4b34);
    key(SDLK_LEFT, false, 0); key(SDLK_RIGHT, false, 0);
    ca_plat_sleep_ms(60);
    EXPECT("left let go: east; right too: nothing", 0x4d36);

    key(SDLK_o, true, 0); key(SDLK_o, false, 0);
    key(SDLK_COMMA, true, 0); key(SDLK_COMMA, false, 0);
    key(SDLK_l, true, 0); key(SDLK_l, false, 0);
    EXPECT("--letter-pad: O walks north, ',' south-west, L is '5' (sneak)", 0x4838, 0x4f31, 0x4c35);
    key(SDLK_SEMICOLON, true, 0); key(SDLK_SEMICOLON, false, 0);
    key(SDLK_SLASH, true, 0); key(SDLK_SLASH, false, 0);
    EXPECT("';' walks east, '/' south-east", 0x4d36, 0x5133);
    key(SDLK_p, true, KMOD_LSHIFT); key(SDLK_p, false, KMOD_LSHIFT);
    EXPECT("Shift+P: jumps north-east (PgUp)", 0x4900);
    key(SDLK_p, true, KMOD_LALT); key(SDLK_p, false, KMOD_LALT);
    key(SDLK_s, true, 0); key(SDLK_s, false, 0);
    EXPECT("Alt+P stays Alt+P (pause), S stays s", 0x1900, 0x1f73);

    ca_kb_set_numlock(false, false);                 /* TAC's dialogs */
    key(SDLK_DOWN, true, 0); key(SDLK_DOWN, false, 0);
    EXPECT("in a dialog the arrows are arrows", 0x5000);
    key(SDLK_o, true, 0); key(SDLK_o, false, 0);
    EXPECT("and the letters letters", 0x186f);
    key(SDLK_NUMLOCKCLEAR, true, 0); key(SDLK_NUMLOCKCLEAR, false, 0);
    EXPECT_NONE("NumLock key: no key word");
    printf("%-4s NumLock key toggles the flag\n", ca_kb_numlock() ? "ok" : "FAIL");
    if (!ca_kb_numlock()) g_fail++;

    /* the joystick: a virtual one (2 axes, 2 buttons, a hat), plugged in and out */
    s16 jx, jy;
    u8 jb;
    ca_plat_pump();
    bool none = !ca_joy_state(&jx, &jy, &jb);
    printf("%-4s no controller: no joystick\n", none ? "ok" : "FAIL");
    if (!none) g_fail++;
    int vi = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_UNKNOWN, 2, 2, 1);
    SDL_Joystick *vj = vi >= 0 ? SDL_JoystickOpen(vi) : NULL;
    if (!vj) { printf("FAIL no virtual joystick: %s\n", SDL_GetError()); g_fail++; }
    else {
        SDL_JoystickSetVirtualAxis(vj, 0, -20000);
        SDL_JoystickSetVirtualAxis(vj, 1, 32767);
        SDL_JoystickSetVirtualButton(vj, 1, SDL_PRESSED);
        SDL_JoystickUpdate();
        ca_plat_pump();
        bool ok = ca_joy_state(&jx, &jy, &jb) && jx == -32767 && jy == 32767 && jb == 2;
        printf("%-4s stick down and a bit left: down-left all the way, second button: %d %d %d\n", ok ? "ok" : "FAIL", jx, jy, jb);
        if (!ok) g_fail++;
        SDL_JoystickSetVirtualHat(vj, 0, SDL_HAT_RIGHTUP);
        SDL_JoystickSetVirtualButton(vj, 1, SDL_RELEASED);
        SDL_JoystickSetVirtualButton(vj, 0, SDL_PRESSED);
        SDL_JoystickUpdate();
        ca_plat_pump();
        ok = ca_joy_state(&jx, &jy, &jb) && jx == 32767 && jy == -32767 && jb == 1;
        printf("%-4s the hat wins over the stick, first button: %d %d %d\n", ok ? "ok" : "FAIL", jx, jy, jb);
        if (!ok) g_fail++;
        SDL_JoystickClose(vj);
        SDL_JoystickDetachVirtual(vi);
        ca_plat_pump();
        ok = !ca_joy_state(&jx, &jy, &jb);
        printf("%-4s unplugged: no joystick\n", ok ? "ok" : "FAIL");
        if (!ok) g_fail++;
    }
    /* a game controller (as an 8BitDo pad shows up): the D-pad and the face buttons */
    SDL_VirtualJoystickDesc desc;
    SDL_zero(desc);
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = SDL_CONTROLLER_AXIS_MAX;
    desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
    vi = SDL_JoystickAttachVirtualEx(&desc);
    vj = vi >= 0 ? SDL_JoystickOpen(vi) : NULL;
    if (!vj || !SDL_IsGameController(vi)) { printf("FAIL no virtual game controller: %s\n", SDL_GetError()); g_fail++; }
    else {
        ca_plat_pump();
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_PRESSED);
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_A, SDL_PRESSED);
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_LEFTY, 12000);
        SDL_JoystickUpdate();
        ca_plat_pump();
        bool ok = ca_joy_state(&jx, &jy, &jb) && jx == -32767 && jy == 32767 && jb == 1;
        printf("%-4s controller: D-pad left, stick down past the middle, bottom button: %d %d %d\n", ok ? "ok" : "FAIL", jx, jy, jb);
        if (!ok) g_fail++;
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_RELEASED);
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_A, SDL_RELEASED);
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_B, SDL_PRESSED);
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_PRESSED);
        SDL_JoystickUpdate();
        ca_plat_pump();
        ok = ca_joy_state(&jx, &jy, &jb) && jx == 0 && jy == 32767 && jb == 2;
        printf("%-4s controller: D-pad down, right button: %d %d %d\n", ok ? "ok" : "FAIL", jx, jy, jb);
        if (!ok) g_fail++;
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_B, SDL_RELEASED);
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_RELEASED);
        /* the stick in eight directions: a round gate's diagonal goes all the way */
        static const struct { s16 x, y, ex, ey; const char *what; } st[] = {
            {23170, -23170, 32767, -32767, "stick up-right at 45 degrees: both all the way"},
            {28000, 16000, 32767, 32767, "30 degrees below right: the diagonal"},
            {30000, 8000, 32767, 0, "15 degrees below right: right"},
            {8000, 3000, 0, 0, "near the middle: centred"},
            {-12000, 0, -32767, 0, "a third left: left"},
        };
        for (size_t i = 0; i < sizeof st / sizeof st[0]; i++) {
            SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_LEFTX, st[i].x);
            SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_LEFTY, st[i].y);
            SDL_JoystickUpdate();
            ca_plat_pump();
            ok = ca_joy_state(&jx, &jy, &jb) && jx == st[i].ex && jy == st[i].ey && jb == 0;
            printf("%-4s %s: %d %d\n", ok ? "ok" : "FAIL", st[i].what, jx, jy);
            if (!ok) g_fail++;
        }
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_LEFTX, 0);
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_LEFTY, 0);
        SDL_JoystickUpdate();
        ca_plat_pump();
        /* the other buttons type the keys set for them, as they go down */
        u16 keys[CA_PAD_COUNT] = {0};
        keys[CA_PAD_WEST] = 0x3b00; keys[CA_PAD_L2] = 0x3f00; keys[CA_PAD_START] = 0x1900; keys[CA_PAD_UP] = 0x4800;
        ca_pad_set_keys(keys);
        ca_kb_flush();
        ok = ca_pad_is_controller();
        printf("%-4s a game controller is connected\n", ok ? "ok" : "FAIL");
        if (!ok) g_fail++;
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_X, SDL_PRESSED);
        SDL_JoystickUpdate();
        ca_plat_pump();
        ok = ca_joy_state(&jx, &jy, &jb) && jb == 0;
        printf("%-4s the left button is not the joystick's: %d\n", ok ? "ok" : "FAIL", jb);
        if (!ok) g_fail++;
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_X, SDL_RELEASED);
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_START, SDL_PRESSED);
        SDL_JoystickUpdate();
        ca_plat_pump();
        SDL_JoystickSetVirtualButton(vj, SDL_CONTROLLER_BUTTON_START, SDL_RELEASED);
        /* (a virtual axis is -32768..32767; SDL makes a trigger of it 0..32767) */
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000);
        SDL_JoystickUpdate();
        ca_plat_pump();
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_TRIGGERLEFT, -10000);    /* not back enough */
        SDL_JoystickUpdate();
        ca_plat_pump();
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000);
        SDL_JoystickUpdate();
        ca_plat_pump();
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
        SDL_JoystickUpdate();
        ca_plat_pump();
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000);
        SDL_JoystickUpdate();
        ca_plat_pump();
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_LEFTY, -30000);           /* up, held */
        SDL_JoystickUpdate();
        ca_plat_pump();
        SDL_JoystickSetVirtualAxis(vj, SDL_CONTROLLER_AXIS_LEFTY, -31000);
        SDL_JoystickUpdate();
        ca_plat_pump();
        EXPECT("left (Y on a Nintendo pad), Start, the left trigger twice (let go between), the stick up once",
               0x3b00, 0x1900, 0x3f00, 0x3f00, 0x4800);
        SDL_JoystickClose(vj);
        SDL_JoystickDetachVirtual(vi);
        ca_plat_pump();
        ok = !ca_pad_is_controller();
        printf("%-4s unplugged: no game controller\n", ok ? "ok" : "FAIL");
        if (!ok) g_fail++;
    }

    ca_plat_shutdown();
    printf("%s (%d failure%s)\n", g_fail ? "KEY TESTS FAILED" : "key tests passed", g_fail, g_fail == 1 ? "" : "s");
    return g_fail ? 1 : 0;
}

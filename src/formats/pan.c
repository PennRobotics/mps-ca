#include "pan.h"
#include "../core/fileio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

/* ---------------------------------------------------------------- parsing */

static bool parse_image(CaPan *pan, size_t *p, CaImage *out) {
    size_t used = 0;
    if (*p >= pan->len) return false;
    bool ok = pan->image_format
        ? ca_image_parse(pan->file + *p, pan->len - *p, out, &used)
        : ca_image_parse_raw(pan->file + *p, pan->len - *p, out, &used);
    if (!ok) return false;
    *p += used + (used & 1);          /* images are padded to 2 bytes */
    return true;
}

bool ca_pan_parse(u8 *f, size_t len, CaPan *pan) {
    memset(pan, 0, sizeof *pan);
    pan->file = f;
    pan->len = len;
    for (int i = 0; i < CA_PAN_MAX_IMAGES; i++) pan->id_to_index[i] = -1;
    if (len < 16 || memcmp(f, "PANI", 4) != 0) { ca_set_error("not a PAN file"); goto bad; }
    if (f[4] != 3) { ca_set_error("PAN version %d unsupported (game requires 3)", f[4]); goto bad; }
    size_t p = 5;
    pan->image_format = f[p++];
    pan->colour_kind = CA_PAN_COL_NONE;
    if (f[p++]) {
        int kind = f[p++];
        if (kind == 0) {
            pan->colour_kind = CA_PAN_COL_BLOCK;
            memcpy(pan->colour_block, f + p, 17);
            p += 17;
        } else if (kind == 2) {
            pan->colour_kind = CA_PAN_COL_PALETTE;
            if (p + 774 > len) goto trunc;
            memcpy(pan->palette_block, f + p, 774);
            p += 774;
        } else {
            pan->colour_kind = CA_PAN_COL_PREVIOUS;
        }
    }
    if (p + 11 > len) goto trunc;
    pan->pos_x = rd16(f + p);
    pan->pos_y = rd16(f + p + 2);
    pan->width = rd16(f + p + 4) + 1;
    pan->height = rd16(f + p + 6) + 1;
    pan->frame_delay = rd16(f + p + 8);
    pan->bg_type = f[p + 10];
    p += 11;
    if (pan->width > 320 || pan->height > 256) { ca_set_error("PAN bounds too large"); goto bad; }
    if (pan->bg_type == CA_PAN_BG_IMAGE) {
        if (!parse_image(pan, &p, &pan->bg_image)) goto trunc;
        pan->has_bg_image = true;
    } else if (pan->bg_type == CA_PAN_BG_COLOUR) {
        if (p + 2 > len) goto trunc;
        pan->clear_colour = f[p];
        pan->clear_extra = f[p + 1];
        p += 2;
    }
    if (p + 500 > len) goto trunc;
    pan->table_pos = p;
    for (int id = 0; id < CA_PAN_MAX_IMAGES; id++) {
        u16 v = rd16(f + p + 2 * id);
        if (!v) continue;
        pan->index_meta[pan->image_count] = v;
        pan->id_to_index[id] = (s16)pan->image_count++;
    }
    p += 500;
    for (int i = 0; i < pan->image_count; i++)
        if (!parse_image(pan, &p, &pan->images[i])) goto trunc;
    if (p + 2 > len) goto trunc;
    pan->data_paras = rd16(f + p);
    pan->data_len = (size_t)pan->data_paras * 16;
    p += 2;
    if (pan->data_len > len - p) pan->data_len = len - p;
    pan->data = f + p;
    return true;
trunc:
    ca_set_error("PAN file truncated or corrupt");
bad:
    ca_pan_free(pan);
    return false;
}

bool ca_pan_load(const char *dosname, CaPan *pan) {
    size_t len;
    u8 *f = ca_load(dosname, &len);
    if (!f) return false;
    return ca_pan_parse(f, len, pan);
}

void ca_pan_free(CaPan *pan) {
    if (pan->has_bg_image) ca_image_free(&pan->bg_image);
    for (int i = 0; i < pan->image_count; i++) ca_image_free(&pan->images[i]);
    free(pan->file);
    memset(pan, 0, sizeof *pan);
}

const CaImage *ca_pan_image(const CaPan *pan, int id) {
    if (id < 0 || id >= CA_PAN_MAX_IMAGES) return NULL;
    int i = pan->id_to_index[id];
    return i < 0 ? NULL : &pan->images[i];
}

/* ----------------------------------------------------------------- player */

static const CaImage *image(const CaPanPlayer *p, int id) {
    if (!p->images) return ca_pan_image(p->pan, id);
    return id >= 0 && id < CA_PAN_MAX_IMAGES ? p->images[id] : NULL;
}

static void warn(CaPanPlayer *p, const char *msg) {
    if (!p->warn[0]) snprintf(p->warn, sizeof p->warn, "frame %d: %s", p->frame_no, msg);
}

static void reset_dirty(CaPanPlayer *p) {
    p->dirty_min_y = 1 << 30;                 /* (none: min > max) */
    p->dirty_max_y = -(1 << 30);
    for (int r = 0; r < CA_PAN_DIRTY_ROWS; r++) { p->row_min[r] = 1 << 30; p->row_max[r] = -1; }
}

static void blit(CaPanPlayer *p, u8 *page, const CaImage *img, int x, int y, bool transparent) {
    for (int py = 0; py < img->h; py++) {
        int ty = y + py;
        if (ty < 0 || ty >= p->h) continue;
        const u8 *src = img->pixels + (size_t)py * img->w;
        for (int px = 0; px < img->w; px++) {
            int tx = x + px;
            if (tx < 0 || tx >= p->w) continue;
            if (transparent && src[px] == 0) continue;
            page[ty * p->pitch + tx] = src[px];
        }
    }
}

/* the part of an image drawn inside the view (as the original records the
 * clip GFX#6 returns, FUN_1000_0D8B) */
static void mark_dirty(CaPanPlayer *p, int x, int y, int w, int h) {
    int r0 = y < 0 ? 0 : y, r1 = y + h - 1 < p->h - 1 ? y + h - 1 : p->h - 1;
    int a = x < 0 ? 0 : x, b = x + w - 1 < p->w - 1 ? x + w - 1 : p->w - 1;
    if (r0 > r1 || a > b) return;
    if (r0 < p->dirty_min_y) p->dirty_min_y = r0;
    if (r1 > p->dirty_max_y) p->dirty_max_y = r1;
    for (int r = r0; r <= r1; r++) {
        if (a < p->row_min[r + CA_PAN_DIRTY_BASE]) p->row_min[r + CA_PAN_DIRTY_BASE] = a;
        if (b > p->row_max[r + CA_PAN_DIRTY_BASE]) p->row_max[r + CA_PAN_DIRTY_BASE] = b;
    }
}

void ca_pan_player_move(CaPanPlayer *p, u8 *frame, u8 *bg, int w, int h, int dx, int dy) {
    int mn[CA_PAN_DIRTY_ROWS], mx[CA_PAN_DIRTY_ROWS];
    for (int r = 0; r < CA_PAN_DIRTY_ROWS; r++) { mn[r] = 1 << 30; mx[r] = -1; }
    int lo = 1 << 30, hi = -(1 << 30);
    for (int r = p->dirty_min_y; r <= p->dirty_max_y; r++) {
        int i = r + CA_PAN_DIRTY_BASE, j = i + dy;
        if (i < 0 || i >= CA_PAN_DIRTY_ROWS || j < 0 || j >= CA_PAN_DIRTY_ROWS || p->row_min[i] > p->row_max[i]) continue;
        mn[j] = p->row_min[i] + dx;
        mx[j] = p->row_max[i] + dx;
        if (r + dy < lo) lo = r + dy;
        if (r + dy > hi) hi = r + dy;
    }
    memcpy(p->row_min, mn, sizeof mn);
    memcpy(p->row_max, mx, sizeof mx);
    p->dirty_min_y = lo;
    p->dirty_max_y = hi;
    p->frame = frame;
    p->bg = bg;
    p->w = w;
    p->h = h;
}

bool ca_pan_player_init(CaPanPlayer *p, const CaPan *pan, const CaPanPlayer *prev) {
    memset(p, 0, sizeof *p);
    p->pan = pan;
    p->w = pan->width;
    p->h = pan->height;
    p->pitch = p->w;
    p->bg = calloc((size_t)p->w * p->h, 1);
    p->frame = calloc((size_t)p->w * p->h, 1);
    if (!p->bg || !p->frame) return false;
    for (int i = 0; i < 16; i++) p->palette16[i] = (u8)i;
    if (pan->colour_kind == CA_PAN_COL_BLOCK)
        for (int i = 0; i < 16; i++) p->palette16[i] = pan->colour_block[i] & 0x0F;
    else if (pan->colour_kind == CA_PAN_COL_PALETTE)
        for (int i = 0; i < 16; i++) p->palette16[i] = pan->palette_block[i] & 0x0F;
    else if (pan->colour_kind == CA_PAN_COL_PREVIOUS && prev)
        memcpy(p->palette16, prev->palette16, 16);
    p->palette16[0] = 0;
    reset_dirty(p);
    if (pan->bg_type == CA_PAN_BG_IMAGE && pan->has_bg_image) {
        blit(p, p->bg, &pan->bg_image, 0, 0, false);
    } else if (pan->bg_type == CA_PAN_BG_COLOUR) {
        memset(p->bg, pan->clear_colour, (size_t)p->w * p->h);
    } else if (prev && prev->bg) {
        int w = prev->w < p->w ? prev->w : p->w, h = prev->h < p->h ? prev->h : p->h;
        for (int y = 0; y < h; y++) memcpy(p->bg + y * p->w, prev->bg + y * prev->w, (size_t)w);
    }
    memcpy(p->frame, p->bg, (size_t)p->w * p->h);
    return true;
}

bool ca_pan_player_init_ext(CaPanPlayer *p, const CaPan *pan, u8 *frame, u8 *bg, int pitch) {
    memset(p, 0, sizeof *p);
    p->pan = pan;
    p->w = pan->width;
    p->h = pan->height;
    p->pitch = pitch;
    p->ext = true;
    p->bg = bg;
    p->frame = frame;
    for (int i = 0; i < 16; i++) p->palette16[i] = (u8)i;
    if (pan->colour_kind == CA_PAN_COL_BLOCK)
        for (int i = 0; i < 16; i++) p->palette16[i] = pan->colour_block[i] & 0x0F;
    else if (pan->colour_kind == CA_PAN_COL_PALETTE)
        for (int i = 0; i < 16; i++) p->palette16[i] = pan->palette_block[i] & 0x0F;
    p->palette16[0] = 0;
    reset_dirty(p);
    if (pan->bg_type == CA_PAN_BG_IMAGE && pan->has_bg_image) blit(p, p->bg, &pan->bg_image, 0, 0, false);
    p->full_restore = true;
    return true;
}

bool ca_pan_player_init_game(CaPanPlayer *p, const CaPan *pan, u8 *frame, u8 *bg, u8 *origin, int pitch) {
    if (!ca_pan_player_init_ext(p, pan, frame, origin, pitch)) return false;   /* the image goes to origin */
    p->bg = bg;
    p->first_src = origin;
    return true;
}

void ca_pan_player_free(CaPanPlayer *p) {
    if (!p->ext) {
        free(p->bg);
        free(p->frame);
    }
    p->bg = p->frame = NULL;
}

static void push(CaPanPlayer *p, s16 v) {
    if (p->sp < (int)CA_ARRAY_LEN(p->stack)) p->stack[p->sp++] = v;
    else warn(p, "stack overflow");
}
static s16 pop(CaPanPlayer *p) {
    if (p->sp > 0) return p->stack[--p->sp];
    warn(p, "stack underflow");
    return 0;
}

static void setup_sprite(CaPanPlayer *p) {
    s16 flags = pop(p), rate = pop(p), y = pop(p), x = pop(p), follow = pop(p);
    s16 idx = pop(p);
    u16 step = (u16)pop(p);
    if (idx == -1) {
        idx = CA_PAN_SPRITES;
        for (int i = 1; i <= CA_PAN_SPRITES; i++)
            if (!p->spr[i].active) { idx = (s16)i; break; }
    }
    if (idx < 1 || idx > CA_PAN_SPRITES) return;
    CaPanSprite *s = &p->spr[idx];
    s->active = true;
    s->stamped = false;
    s->follow = follow;
    s->orig_x = x;
    s->orig_y = y;
    s->x = follow == -1 ? x : 0;
    s->y = follow == -1 ? y : 0;
    s->rate = s->speed = rate;
    s->credit = 255;
    s->ncounters = 0;
    s->step_start = s->step = step;
    s->flags = flags;
    /* image_id deliberately kept: a re-used slot keeps its last image */
}

static s16 compute(int op, s16 a, s16 b, CaPanPlayer *p) {
    switch (op) {
    case 0x08: return a == b;
    case 0x09: return a != b;
    case 0x0A: return a > b;
    case 0x0B: return a < b;
    case 0x0C: return a >= b;
    case 0x0D: return a <= b;
    case 0x0E: return (s16)(a + b);
    case 0x0F: return (s16)(a - b);
    case 0x10: return (s16)(a * b);
    case 0x11:
        if (b == 0 || (a == -32768 && b == -1)) { warn(p, "division fault (the original crashes)"); return 0; }
        return (s16)(a / b);
    }
    return 0;
}

static bool run_instructions(CaPanPlayer *p) {
    const u8 *d = p->pan->data;
    size_t n = p->pan->data_len;
    int executed = 0;
    for (;;) {
        if (p->waiting) {
            s16 remaining = p->wait_count--;
            if (remaining != 0) return true;
            p->waiting = false;
        }
        if (p->ip >= n) { warn(p, "instruction pointer out of range"); return true; }
        if (++executed > 100000) { warn(p, "instructions loop without waiting"); return true; }
        int op = d[p->ip];
        u16 next = (u16)(p->ip + 1);
        switch (op) {
        case 0x00: setup_sprite(p); break;
        case 0x01: { s16 i = pop(p); if (i >= 1 && i <= CA_PAN_SPRITES) p->spr[i].active = false; break; }
        case 0x02: p->wait_count = pop(p); p->waiting = true; break;
        case 0x03: { s16 a = pop(p); if (p->naudio < (int)CA_ARRAY_LEN(p->audio_queue)) p->audio_queue[p->naudio++] = a; break; }
        case 0x04: { s16 i = pop(p); if (i >= 1 && i <= CA_PAN_SPRITES) p->spr[i].stamped = true; break; }
        case 0x05: {
            if (p->ip + 4u > n) { warn(p, "truncated push"); return true; }
            s16 v = rds16(d + p->ip + 2);
            if (d[p->ip + 1] == 0) push(p, v);
            else if (p->regmem) push(p, rds16(p->regmem + (u16)(p->regbase + 2 * v)));
            else push(p, (v >= 0 && v < CA_PAN_REGS) ? p->regs[v] : 0);
            next = (u16)(p->ip + 4);
            break;
        }
        case 0x06: {
            s16 v = pop(p), r = rds16(d + p->ip + 1);
            if (r >= 0 && r < CA_PAN_REGS) {             /* (reading has no such check) */
                if (p->regmem) {
                    u8 *q = p->regmem + (u16)(p->regbase + 2 * r);
                    q[0] = (u8)v; q[1] = (u8)((u16)v >> 8);
                } else p->regs[r] = v;
            }
            next = (u16)(p->ip + 3);
            break;
        }
        case 0x07: { s16 v = pop(p); push(p, v); push(p, v); break; }
        case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C:
        case 0x0D: case 0x0E: case 0x0F: case 0x10: case 0x11: {
            s16 b = pop(p), a = pop(p);
            push(p, compute(op, a, b, p));
            break;
        }
        case 0x12: next = (u16)(p->ip + 3); if (pop(p) != 0) next = rd16(d + p->ip + 1); break;
        case 0x13: next = rd16(d + p->ip + 1); break;
        case 0x14: return true;                 /* End: stay here, keep animating */
        case 0x15: return false;                /* EndImmediate */
        case 0x16: next = (u16)pop(p); break;
        case 0x17: push(p, (s16)(p->ip + 3)); next = rd16(d + p->ip + 1); break;
        default: warn(p, "unknown opcode (the original hangs)"); return true;
        }
        p->ip = next;
    }
}

static void run_steps(CaPanPlayer *p, CaPanSprite *s) {
    const u8 *d = p->pan->data;
    size_t n = p->pan->data_len;
    for (int executed = 0;; executed++) {
        if (s->step >= n || executed > 100000) { warn(p, "sprite step out of range / runaway"); s->active = false; return; }
        const u8 *q = d + s->step;
        u16 next = (u16)(s->step + 1);
        switch (q[0]) {
        case 0x00: s->image_id = q[1] == 0xFF ? -1 : q[1]; s->step = (u16)(s->step + 2); return;
        case 0x01: s->x = rds16(q + 1); s->y = rds16(q + 3); next = (u16)(s->step + 5); break;
        case 0x02: s->x = (s16)(s->x + rds16(q + 1)); s->y = (s16)(s->y + rds16(q + 3)); next = (u16)(s->step + 5); break;
        case 0x03: s->speed = rds16(q + 1); next = (u16)(s->step + 3); break;
        case 0x04: s->speed = (s16)(s->speed + rds16(q + 1)); next = (u16)(s->step + 3); break;
        case 0x05:
            if (s->ncounters < 10) s->counters[s->ncounters++] = rds16(q + 1);
            else warn(p, "counter stack overflow");
            next = (u16)(s->step + 3);
            break;
        case 0x06:
            next = (u16)(s->step + 3);
            if (s->ncounters == 0) { warn(p, "JumpIfCounter without counter"); break; }
            if (--s->counters[s->ncounters - 1] != 0) next = rd16(q + 1);
            else s->ncounters--;
            break;
        case 0x07:
            s->x = s->follow == -1 ? s->orig_x : 0;
            s->y = s->follow == -1 ? s->orig_y : 0;
            s->speed = s->rate;
            s->credit = 255;
            s->ncounters = 0;
            next = s->step_start;
            break;
        case 0x08: s->ncounters = 0; next = s->step_start; break;
        case 0x09: return;                      /* Pause: stay on this step */
        case 0x0A: s->active = false; return;   /* Stop */
        default: warn(p, "unknown step type"); s->active = false; return;
        }
        s->step = next;
    }
}

static bool sprite_pos(const CaPanPlayer *p, int i, int *x, int *y) {
    const CaPanSprite *s = &p->spr[i];
    if (s->follow == -1) { *x = s->x; *y = s->y; return true; }
    if (s->follow < 1 || s->follow > CA_PAN_SPRITES) return false;
    const CaPanSprite *f = &p->spr[s->follow];
    if (!f->active) return false;
    *x = f->x + s->orig_x + s->x;
    *y = f->y + s->orig_y + s->y;
    return true;
}

bool ca_pan_player_frame(CaPanPlayer *p) {
    if (p->ended) return false;
    p->naudio_out = 0;
    for (int i = 1; i <= CA_PAN_SPRITES; i++) p->spr[i].stamped = false;
    if (!run_instructions(p)) { p->ended = true; return false; }
    /* 1. step sprites in slot order */
    for (int i = 1; i <= CA_PAN_SPRITES; i++) {
        CaPanSprite *s = &p->spr[i];
        if (!s->active) continue;
        s->credit = (s16)(s->credit + s->speed);
        if (s->credit <= 255) continue;
        s->credit = (s16)(s->credit - 255);
        run_steps(p, s);
    }
    /* 2. stamps go into the background page */
    for (int i = 1; i <= CA_PAN_SPRITES; i++) {
        CaPanSprite *s = &p->spr[i];
        int x, y;
        if (!s->active || !s->stamped) continue;
        const CaImage *img = image(p, s->image_id);
        if (!img) { warn(p, "stamp without image"); continue; }
        if (!sprite_pos(p, i, &x, &y)) continue;
        blit(p, p->bg, img, x, y, true);
        mark_dirty(p, x, y, img->w, img->h);
    }
    /* 3. restore background over last frame's dirty spans */
    if (p->full_restore) {
        const u8 *src = p->first_src ? p->first_src : p->bg;
        for (int r = 0; r < p->h; r++) memmove(p->frame + r * p->pitch, src + r * p->pitch, (size_t)p->w);
        if (src != p->bg)
            for (int r = 0; r < p->h; r++) memmove(p->bg + r * p->pitch, p->frame + r * p->pitch, (size_t)p->w);
        p->full_restore = false;
    } else {
        for (int r = p->dirty_min_y; r <= p->dirty_max_y; r++) {
            if (r + CA_PAN_DIRTY_BASE < 0 || r + CA_PAN_DIRTY_BASE >= CA_PAN_DIRTY_ROWS) continue;
            int a = p->row_min[r + CA_PAN_DIRTY_BASE], b = p->row_max[r + CA_PAN_DIRTY_BASE];
            if (a <= b) memcpy(p->frame + (ptrdiff_t)r * p->pitch + a, p->bg + (ptrdiff_t)r * p->pitch + a, (size_t)(b - a + 1));
        }
    }
    reset_dirty(p);
    /* 4. draw sprites in slot order */
    for (int i = 1; i <= CA_PAN_SPRITES; i++) {
        CaPanSprite *s = &p->spr[i];
        int x, y;
        if (!s->active || s->stamped || s->image_id == -1) continue;
        const CaImage *img = image(p, s->image_id);
        if (!img || !sprite_pos(p, i, &x, &y)) continue;
        blit(p, p->frame, img, x, y, true);
        if (s->flags == 0) mark_dirty(p, x, y, img->w, img->h);
    }
    /* 5. audio, newest first */
    for (int i = p->naudio - 1; i >= 0; i--) p->audio_out[p->naudio_out++] = p->audio_queue[i];
    p->naudio = 0;
    p->frame_no++;
    return true;
}

/* -------------------------------------------------------------- disasm */

void ca_pan_disasm(const CaPan *pan, void *fp) {
    FILE *f = fp;
    static const char *names[] = {"SetupSprite", "RemoveSprite", "WaitForFrames", "TriggerAudio",
        "StampSprite", "Push", "PopToReg", "Dup", "Eq", "Ne", "Gt", "Lt", "Ge", "Le", "Add", "Sub",
        "Mul", "Div", "JumpIf", "Jump", "End", "EndImmediate", "Return", "Call"};
    size_t ip = 0;
    while (ip < pan->data_len) {
        int op = pan->data[ip];
        if (op > 0x17) { fprintf(f, "%04zx: db %02x\n", ip, op); ip++; continue; }
        fprintf(f, "%04zx: %s", ip, names[op]);
        if (op == 0x05) { fprintf(f, " %s %d", pan->data[ip + 1] ? "reg" : "", rds16(pan->data + ip + 2)); ip += 4; }
        else if (op == 0x06 || op == 0x12 || op == 0x13 || op == 0x17) { fprintf(f, " %d", rds16(pan->data + ip + 1)); ip += 3; }
        else ip++;
        fprintf(f, "\n");
        if (op == 0x14) break;
    }
    fprintf(f, "-- steps from %04zx --\n", ip);
}

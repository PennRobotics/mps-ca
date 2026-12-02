/* PAN animations ("PANI" v3): images + a byte-code program.
 * Behaviour follows the documentation and reference player in
 * CovertActionTools (Mike Roibu, MIT), checked here frame-by-frame against
 * captures of the original FINAL.EXE. */
#ifndef CA_PAN_H
#define CA_PAN_H
#include "../core/types.h"
#include "pic.h"

#define CA_PAN_MAX_IMAGES 250
#define CA_PAN_SPRITES    50
#define CA_PAN_REGS       51
#define CA_PAN_DIRTY_ROWS 1024   /* dirty spans: rows -512..511 of the view (a moved view keeps */
#define CA_PAN_DIRTY_BASE 512    /* the spans where they were on the page) */

enum { CA_PAN_BG_PREVIOUS = 0, CA_PAN_BG_IMAGE = 1, CA_PAN_BG_COLOUR = 2 };
enum { CA_PAN_COL_NONE = -1, CA_PAN_COL_BLOCK = 0, CA_PAN_COL_PREVIOUS = 1, CA_PAN_COL_PALETTE = 2 };

typedef struct {
    u8 *file;
    size_t len;
    int image_format;            /* 0 raw, else compressed */
    int colour_kind;             /* CA_PAN_COL_* */
    u8 colour_block[17];
    u8 palette_block[774];
    int pos_x, pos_y;
    int width, height;           /* bounding size (header stores size-1) */
    int frame_delay;             /* BIOS ticks per frame */
    int bg_type;
    int clear_colour, clear_extra;
    bool has_bg_image;
    CaImage bg_image;
    s16 id_to_index[CA_PAN_MAX_IMAGES];   /* -1 = unused id */
    u16 index_meta[CA_PAN_MAX_IMAGES];
    int image_count;
    CaImage images[CA_PAN_MAX_IMAGES];
    const u8 *data;              /* instructions + steps */
    size_t data_len;
    u16 data_paras;              /* their size as the file gives it (paragraphs) */
    size_t table_pos;            /* file offset of the 250-word image table */
} CaPan;

bool ca_pan_load(const char *dosname, CaPan *pan);
bool ca_pan_parse(u8 *file, size_t len, CaPan *pan);   /* takes ownership of file */
void ca_pan_free(CaPan *pan);
const CaImage *ca_pan_image(const CaPan *pan, int id);

typedef struct {
    bool active, stamped;
    s16 follow;
    s16 orig_x, orig_y, x, y;
    s16 rate, speed, credit, flags;
    u16 step_start, step;
    s16 counters[10];
    int ncounters;
    int image_id;                /* -1 = none */
} CaPanSprite;

typedef struct {
    const CaPan *pan;
    const CaImage *const *images;   /* if set: the image for each id (NULL: none), else the pan's */
    int w, h;
    int pitch;                   /* bytes per row of bg and frame (w, or 320 on game pages) */
    bool ext;                    /* bg/frame belong to the caller */
    bool full_restore;           /* next frame copies the whole background (first frame) */
    u8 *first_src;               /* if set: the first frame copies from here, then to bg */
    u8 *bg;                      /* background page */
    u8 *frame;                   /* draw page */
    u8 palette16[16];            /* standard colour shown for each index */
    s16 regs[CA_PAN_REGS];
    u8 *regmem;                  /* if set: registers live in the caller's data segment */
    u16 regbase;                 /* (register r at regmem + (u16)(regbase + 2r), as FINAL's DS:B30E) */
    s16 stack[256];
    int sp;
    u16 ip;
    bool waiting;
    s16 wait_count;
    bool ended;
    int frame_no;
    CaPanSprite spr[CA_PAN_SPRITES + 1];   /* slots 1..50 */
    int row_min[CA_PAN_DIRTY_ROWS], row_max[CA_PAN_DIRTY_ROWS];   /* row r at r + CA_PAN_DIRTY_BASE */
    int dirty_min_y, dirty_max_y;
    int audio_queue[32], naudio;
    int audio_out[32], naudio_out;         /* triggered this frame, newest first */
    char warn[160];
} CaPanPlayer;

/* prev may be NULL; used for CA_PAN_BG_PREVIOUS and colour kind "previous". */
bool ca_pan_player_init(CaPanPlayer *p, const CaPan *pan, const CaPanPlayer *prev);
/* Play on the caller's pages, as the game does (draw page, background page,
 * row pitch). The background image, if any, is drawn into bg; the colour
 * background and "previous" are left to the caller. The first frame copies
 * the whole background to the draw page. */
bool ca_pan_player_init_ext(CaPanPlayer *p, const CaPan *pan, u8 *frame, u8 *bg, int pitch);
/* As the programs play on MCGA: the background image goes to origin (page 2
 * at 0,0, whatever the animation's position), and the first frame copies the
 * animation's rectangle from origin to the draw page and from there to bg
 * (the animation's place on page 2). Later frames restore from bg. */
bool ca_pan_player_init_game(CaPanPlayer *p, const CaPan *pan, u8 *frame, u8 *bg, u8 *origin, int pitch);
void ca_pan_player_free(CaPanPlayer *p);
/* Draw at another place on the same pages from now on (the view moved by dx, dy):
 * the dirty spans of the last frame stay where they are on the page, as the
 * original's, which it keeps in page coordinates. */
void ca_pan_player_move(CaPanPlayer *p, u8 *frame, u8 *bg, int w, int h, int dx, int dy);
/* Run one animation frame. Returns false once the animation has ended. */
bool ca_pan_player_frame(CaPanPlayer *p);

/* Disassemble the data section to a FILE* (debug aid). */
void ca_pan_disasm(const CaPan *pan, void *file);

#endif

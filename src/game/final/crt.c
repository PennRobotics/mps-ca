/* The parts of the Microsoft C 5.1 run-time library FINAL.EXE uses whose
 * exact behaviour shows: text-mode files read with fscanf, and binary files
 * read and written with open/read/write/close. Files are found
 * case-insensitively; writes go to the save folder (ca_save_dir). */
#include "final_int.h"
#include "../../core/fileio.h"
#include <stdio.h>
#include <stdlib.h>

/* ------------------------------------------------------------ text files */
struct MscFile { u8 *data; size_t len, pos; size_t *at; size_t rawlen; };   /* at: raw offset -> position */

/* fopen(name, "rt"): text mode turns CR LF into LF and stops at Ctrl-Z */
MscFile *msc_fopen_rt(const char *name) {
    size_t n;
    u8 *raw = ca_load(name, &n);
    if (!raw) return NULL;
    MscFile *f = calloc(1, sizeof *f);
    f->data = malloc(n + 1);
    f->at = malloc((n + 1) * sizeof *f->at);
    size_t o = 0, i;
    for (i = 0; i < n; i++) {
        f->at[i] = o;
        if (raw[i] == 0x1a) break;
        if (raw[i] == '\r' && i + 1 < n && raw[i + 1] == '\n') continue;
        f->data[o++] = raw[i];
    }
    for (; i <= n; i++) f->at[i] = o;
    f->rawlen = n;
    f->len = o;
    free(raw);
    return f;
}

void msc_fclose(MscFile *f) {
    if (!f) return;
    free(f->at);
    free(f->data);
    free(f);
}

static bool msc_isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }

/* fscanf(f, "%[^\n]\n", buf): returns 1, 0 (an empty line: buf unchanged,
 * the newline read - the original gets past PROSE.DTA's first line) or -1
 * (end of file) */
int msc_fscanf_line(MscFile *f, char *buf, size_t size) {
    if (f->pos >= f->len) return -1;
    size_t n = 0;
    while (f->pos < f->len && f->data[f->pos] != '\n') {
        if (n + 1 < size) buf[n] = (char)f->data[f->pos];
        n++;
        f->pos++;
    }
    if (n == 0) {                       /* an empty line (PROSE.DTA's first): no match, but */
        f->pos++;                       /* the original gets past it (it reads the next line next) */
        return 0;
    }
    buf[n < size ? n : size - 1] = 0;
    while (f->pos < f->len && msc_isspace(f->data[f->pos])) f->pos++;
    return 1;
}

/* fseek(f, off, SEEK_SET) on a text stream: a raw file offset (one on the
 * CR of a CR LF reads the LF next, as MSC's text mode does) */
int msc_fseek(MscFile *f, long off, int whence) {
    if (whence != 0 || off < 0) return -1;
    f->pos = f->at[(size_t)off < f->rawlen ? (size_t)off : f->rawlen];
    return 0;
}

/* fscanf(f, "%<width>s", buf): skips white space, reads up to width
 * characters of a word; -1 at the end (buf unchanged) */
int msc_fscanf_word(MscFile *f, char *buf, int width) {
    while (f->pos < f->len && msc_isspace(f->data[f->pos])) f->pos++;
    if (f->pos >= f->len) return -1;
    int n = 0;
    while (f->pos < f->len && !msc_isspace(f->data[f->pos]) && n < width) buf[n++] = (char)f->data[f->pos++];
    buf[n] = 0;
    return 1;
}

/* ---------------------------------------------------------- binary files */
#define MSC_MAX_FILES 8
static FILE *g_files[MSC_MAX_FILES];

/* "a:cv0.sve": every drive is the game (or save) folder */
static const char *no_drive(const char *name) {
    return (name[0] && name[1] == ':') ? name + 2 : name;
}

/* open(name, flags), O_BINARY always: O_RDONLY (0x0000);
 * O_WRONLY|O_CREAT|O_TRUNC (0x0301) and O_RDWR|O_CREAT|O_TRUNC (0x0302)
 * write a new file in the save folder; O_RDWR|O_CREAT (0x0102) opens the
 * file where it is found (falling back to read-only) or creates it.
 * Returns a handle (>= 5 like DOS) or -1. */
int msc_open(const char *name, u16 flags) {
    char path[1400];
    FILE *fp = NULL;
    name = no_drive(name);
    if ((flags & 3) == 0) {
        if (ca_resolve(name, path, sizeof path)) fp = fopen(path, "rb");
    } else if (!(flags & 0x0200) && ca_resolve(name, path, sizeof path)) {
        fp = fopen(path, "r+b");
        if (!fp && (flags & 3) == 2) fp = fopen(path, "rb");
    } else if ((flags & 0x0200) || (flags & 0x0100)) {
        ca_resolve_write(name, path, sizeof path);
        fp = fopen(path, "w+b");
    }
    if (!fp) return -1;
    for (int i = 0; i < MSC_MAX_FILES; i++)
        if (!g_files[i]) { g_files[i] = fp; return i + 5; }
    fclose(fp);
    return -1;
}

static FILE *fp_of(int h) { return (h >= 5 && h < 5 + MSC_MAX_FILES) ? g_files[h - 5] : NULL; }

int msc_read(int h, void *buf, u16 n) {
    FILE *fp = fp_of(h);
    return fp ? (int)fread(buf, 1, n, fp) : -1;
}

int msc_write(int h, const void *buf, u16 n) {
    FILE *fp = fp_of(h);
    return fp ? (int)fwrite(buf, 1, n, fp) : -1;
}

long msc_lseek(int h, long off, int whence) {
    FILE *fp = fp_of(h);
    if (!fp || fseek(fp, off, whence) != 0) return -1;
    return ftell(fp);
}

int msc_close(int h) {
    FILE *fp = fp_of(h);
    if (!fp) return -1;
    fclose(fp);
    g_files[h - 5] = NULL;
    return 0;
}

/* access(name, mode): 0 if the file exists, else -1 */
int msc_access(const char *name, int mode) {
    char path[1400];
    (void)mode;
    return ca_resolve(no_drive(name), path, sizeof path) ? 0 : -1;
}

/* _dos_getdrive (FUN_EA18): 1 = A:. The game runs from C: */
s16 msc_dos_getdrive(void) { return 3; }

/* itoa (FUN_E190) into a buffer in the data segment; returns the buffer */
u16 f_e190_itoa(s16 v, u16 buf, s16 radix) {
    char tmp[20];
    if (radix == 10) snprintf(tmp, sizeof tmp, "%d", v);
    else {
        static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
        u16 u = (u16)v;
        char rev[20];
        int n = 0;
        do { rev[n++] = digits[u % (u16)radix]; u = (u16)(u / (u16)radix); } while (u && n < 19);
        for (int i = 0; i < n; i++) tmp[i] = rev[n - 1 - i];
        tmp[n] = 0;
    }
    memcpy(F->ds + buf, tmp, strlen(tmp) + 1);
    return buf;
}

/* strstr, as FUN_E774 */
char *msc_strstr(char *s, const char *t) { return strstr(s, t); }

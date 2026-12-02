#define _DEFAULT_SOURCE
#include "fileio.h"
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static char g_dir[1024];
static char g_save[1024];          /* where files the game writes go (default: the game dir) */
static char g_err[512];

void ca_set_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_err, sizeof g_err, fmt, ap);
    va_end(ap);
}
const char *ca_last_error(void) { return g_err; }

bool ca_set_game_dir(const char *dir) {
    struct stat st;
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        ca_set_error("not a directory: %s", dir);
        return false;
    }
    snprintf(g_dir, sizeof g_dir, "%s", dir);
    size_t n = strlen(g_dir);
    while (n > 1 && g_dir[n - 1] == '/') g_dir[--n] = 0;
    return true;
}
const char *ca_game_dir(void) { return g_dir; }

bool ca_set_save_dir(const char *dir) {
    struct stat st;
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        ca_set_error("not a directory: %s", dir);
        return false;
    }
    snprintf(g_save, sizeof g_save, "%s", dir);
    size_t n = strlen(g_save);
    while (n > 1 && g_save[n - 1] == '/') g_save[--n] = 0;
    return true;
}
const char *ca_save_dir(void) { return g_save[0] ? g_save : g_dir; }
const char *ca_save_dir_setting(void) { return g_save; }
void ca_clear_save_dir(void) { g_save[0] = 0; }

/* what DOS makes of a name: no path, 8.3, trailing blanks dropped */
static const char *dos_base(const char *dosname) {
    static char out[16];
    const char *base = dosname;
    for (const char *p = dosname; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':') base = p + 1;
    while (*base == ' ') base++;
    char stem[9] = {0}, ext[4] = {0};
    size_t n = 0, e = 0;
    const char *p = base;
    for (; *p && *p != '.'; p++) if (n < 8) stem[n++] = *p;
    if (*p == '.') for (p++; *p; p++) if (e < 3) ext[e++] = *p;
    while (n > 0 && stem[n - 1] == ' ') stem[--n] = 0;
    while (e > 0 && ext[e - 1] == ' ') ext[--e] = 0;
    snprintf(out, sizeof out, e ? "%s.%s" : "%s", stem, ext);
    return out;
}

static bool find_in(const char *dir, const char *base, char *out, size_t outlen) {
    DIR *d = opendir(dir[0] ? dir : ".");
    if (!d) return false;
    struct dirent *e;
    bool found = false;
    while ((e = readdir(d)) != NULL) {
        if (strcasecmp(e->d_name, base) == 0) {
            snprintf(out, outlen, "%s/%s", dir[0] ? dir : ".", e->d_name);
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

bool ca_resolve(const char *dosname, char *out, size_t outlen) {
    const char *base = dos_base(dosname);
    /* files the game has written (saves, ENV.SVE, FAME.DTA) take precedence */
    if (g_save[0] && find_in(g_save, base, out, outlen)) return true;
    if (find_in(g_dir, base, out, outlen)) return true;
    ca_set_error("game file not found: %s (in %s)", base, g_dir);
    return false;
}

bool ca_resolve_write(const char *dosname, char *out, size_t outlen) {
    const char *base = dos_base(dosname);
    const char *dir = ca_save_dir();
    if (find_in(dir, base, out, outlen)) return true;     /* keep the existing name's case */
    char up[256];
    size_t i = 0;
    for (; base[i] && i < sizeof up - 1; i++) up[i] = (char)(base[i] >= 'a' && base[i] <= 'z' ? base[i] - 32 : base[i]);
    up[i] = 0;
    snprintf(out, outlen, "%s/%s", dir[0] ? dir : ".", up);   /* DOS names are upper case on disk */
    return true;
}

u8 *ca_load_path(const char *path, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    if (!f) { ca_set_error("cannot open %s", path); return NULL; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *buf = malloc(n > 0 ? (size_t)n : 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        ca_set_error("read error on %s", path);
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    if (len_out) *len_out = (size_t)n;
    return buf;
}

u8 *ca_load(const char *dosname, size_t *len_out) {
    char path[1400];
    if (!ca_resolve(dosname, path, sizeof path)) return NULL;
    return ca_load_path(path, len_out);
}

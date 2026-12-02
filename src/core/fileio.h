/* Game-data file access. All game content is read from the user's own
 * install at runtime; nothing from the original is compiled in.
 * Lookups are case-insensitive because the DOS game asks for "labs.pic"
 * while the files on disk are "LABS.PIC". */
#ifndef CA_FILEIO_H
#define CA_FILEIO_H
#include "types.h"

/* Set the directory containing the original game files (e.g. .../MPS/COVERT). */
bool ca_set_game_dir(const char *dir);
const char *ca_game_dir(void);

/* Folder for files the game writes (ENV.SVE, saves, FAME.DTA). Default:
 * the game folder, like the original. Reads look there first. */
bool ca_set_save_dir(const char *dir);
const char *ca_save_dir(void);
const char *ca_save_dir_setting(void);     /* "" when saves go to the game folder */
void ca_clear_save_dir(void);

/* Resolve a DOS file name to a full host path (case-insensitive). Returns
 * false if not found. */
bool ca_resolve(const char *dosname, char *out, size_t outlen);
/* Host path for writing a DOS file name (in the save folder). */
bool ca_resolve_write(const char *dosname, char *out, size_t outlen);

/* Load a whole game file. Returns malloc'd buffer (caller frees) or NULL. */
u8 *ca_load(const char *dosname, size_t *len_out);

/* Load any host file by path. */
u8 *ca_load_path(const char *path, size_t *len_out);

/* Last error message for failed loads. */
const char *ca_last_error(void);
void ca_set_error(const char *fmt, ...);

#endif

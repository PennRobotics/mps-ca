/* Microsoft EXEPACK decompression. GAME, FINAL, TAC, CHASE, CODE and BUG
 * are packed; game tables living in those executables are read from the
 * unpacked image at runtime (and `catool unexe` makes a plain MZ for
 * disassemblers). */
#ifndef CA_EXEPACK_H
#define CA_EXEPACK_H
#include "../core/types.h"

typedef struct {
    u8 *image;            /* load image (paragraph 0 = start) */
    size_t image_len;
    u16 cs, ip, ss, sp;   /* real entry point / stack */
    int nrelocs;
    u32 *relocs;          /* (segment << 16) | offset */
    bool was_packed;
    u32 mem_paras;        /* paragraphs the program needs in total (image + BSS + stack) */
} CaExe;

/* Load an MZ executable; transparently unpacks EXEPACK. */
bool ca_exe_load(const char *dosname, CaExe *exe);
bool ca_exe_parse(const u8 *file, size_t len, CaExe *exe);
/* Serialise as a plain (unpacked) MZ file. */
bool ca_exe_write_mz(const CaExe *exe, const char *path);
void ca_exe_free(CaExe *exe);

#endif

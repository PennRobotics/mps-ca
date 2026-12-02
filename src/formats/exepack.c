#include "exepack.h"
#include "../core/fileio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char k_corrupt[] = "Packed file is corrupt";

bool ca_exe_parse(const u8 *d, size_t len, CaExe *exe) {
    memset(exe, 0, sizeof *exe);
    if (len < 0x1C || d[0] != 'M' || d[1] != 'Z') { ca_set_error("not an MZ executable"); return false; }
    u16 cblp = rd16(d + 2), cp = rd16(d + 4), crlc = rd16(d + 6), hdr = rd16(d + 8), minalloc = rd16(d + 10);
    u16 ss = rd16(d + 14), sp = rd16(d + 16), ip = rd16(d + 20), cs = rd16(d + 22), lfarlc = rd16(d + 24);
    size_t fsize = (size_t)(cp - 1) * 512 + (cblp ? cblp : 512);
    if (fsize > len) fsize = len;
    size_t base = (size_t)hdr * 16;
    if (base > fsize) { ca_set_error("bad MZ header"); return false; }
    const u8 *img = d + base;
    size_t imglen = fsize - base;
    size_t seg = (size_t)cs * 16;
    exe->mem_paras = (u32)((imglen + 15) / 16) + minalloc;
    bool packed = crlc == 0 && seg + 18 <= imglen &&
                  (memcmp(img + seg + (ip == 16 ? 14 : 16), "RB", 2) == 0);
    if (!packed) {
        exe->image = malloc(imglen ? imglen : 1);
        memcpy(exe->image, img, imglen);
        exe->image_len = imglen;
        exe->cs = cs; exe->ip = ip; exe->ss = ss; exe->sp = sp;
        exe->nrelocs = crlc;
        exe->relocs = calloc(crlc ? crlc : 1, sizeof *exe->relocs);
        for (int i = 0; i < crlc && lfarlc + 4u * (i + 1) <= len; i++)
            exe->relocs[i] = (u32)rd16(d + lfarlc + 4 * i + 2) << 16 | rd16(d + lfarlc + 4 * i);
        return true;
    }
    const u8 *h = img + seg;
    u16 real_ip = rd16(h), real_cs = rd16(h + 2), real_sp = rd16(h + 8), real_ss = rd16(h + 10);
    u16 dest_len = rd16(h + 12);
    size_t out_len = (size_t)dest_len * 16;
    u8 *out = calloc(out_len ? out_len : 1, 1);
    const u8 *src = img;
    long pos = (long)seg - 1;
    while (pos >= 0 && src[pos] == 0xFF) pos--;
    long o = (long)out_len;
    for (;;) {
        if (pos < 2) goto corrupt;
        u8 cmd = src[pos];
        u16 n = (u16)(src[pos - 2] | src[pos - 1] << 8);
        pos -= 3;
        if ((cmd & 0xFE) == 0xB0) {
            if (pos < 0 || o < n) goto corrupt;
            u8 fill = src[pos--];
            o -= n;
            memset(out + o, fill, n);
        } else if ((cmd & 0xFE) == 0xB2) {
            if (o < n || pos + 1 < n) goto corrupt;
            o -= n;
            memcpy(out + o, src + pos - n + 1, n);
            pos -= n;
        } else {
            goto corrupt;
        }
        if (cmd & 1) break;
    }
    memcpy(out, src, (size_t)o);          /* untouched prefix */
    /* relocation table follows the stub's error message */
    const u8 *m = NULL;
    for (size_t i = seg; i + sizeof k_corrupt - 1 <= imglen; i++)
        if (!memcmp(img + i, k_corrupt, sizeof k_corrupt - 1)) { m = img + i + sizeof k_corrupt - 1; break; }
    if (!m) goto corrupt;
    int total = 0;
    const u8 *q = m;
    for (int s = 0; s < 16; s++) {
        if (q + 2 > img + imglen) goto corrupt;
        int cnt = rd16(q);
        q += 2 + 2 * cnt;
        total += cnt;
    }
    exe->relocs = calloc(total ? total : 1, sizeof *exe->relocs);
    q = m;
    for (int s = 0; s < 16; s++) {
        int cnt = rd16(q);
        q += 2;
        for (int i = 0; i < cnt; i++, q += 2) exe->relocs[exe->nrelocs++] = (u32)(s * 0x1000) << 16 | rd16(q);
    }
    exe->image = out;
    exe->image_len = out_len;
    exe->cs = real_cs; exe->ip = real_ip; exe->ss = real_ss; exe->sp = real_sp;
    exe->was_packed = true;
    {   /* the stack must fit as well */
        u32 stack_top = ((u32)real_ss * 16 + real_sp + 15) / 16;
        if (stack_top > exe->mem_paras) exe->mem_paras = stack_top;
    }
    return true;
corrupt:
    free(out);
    ca_set_error("EXEPACK data corrupt");
    return false;
}

bool ca_exe_load(const char *dosname, CaExe *exe) {
    size_t len;
    u8 *d = ca_load(dosname, &len);
    if (!d) return false;
    bool ok = ca_exe_parse(d, len, exe);
    free(d);
    return ok;
}

bool ca_exe_write_mz(const CaExe *exe, const char *path) {
    size_t hdr = (0x1C + 4 * (size_t)exe->nrelocs + 15) / 16 * 16;
    size_t total = hdr + exe->image_len;
    u8 *h = calloc(hdr, 1);
    h[0] = 'M'; h[1] = 'Z';
    u32 img_paras = (u32)((exe->image_len + 15) / 16);
    u16 minalloc = (u16)(exe->mem_paras > img_paras ? exe->mem_paras - img_paras : 0);
    u16 v[13] = {(u16)(total % 512), (u16)((total + 511) / 512), (u16)exe->nrelocs, (u16)(hdr / 16),
                 minalloc, 0xFFFF, exe->ss, exe->sp, 0, exe->ip, exe->cs, 0x1C, 0};
    for (int i = 0; i < 13; i++) { h[2 + 2 * i] = v[i] & 0xFF; h[3 + 2 * i] = v[i] >> 8; }
    for (int i = 0; i < exe->nrelocs; i++) {
        u16 off = exe->relocs[i] & 0xFFFF, seg = exe->relocs[i] >> 16;
        u8 *r = h + 0x1C + 4 * i;
        r[0] = off & 0xFF; r[1] = off >> 8; r[2] = seg & 0xFF; r[3] = seg >> 8;
    }
    FILE *f = fopen(path, "wb");
    if (!f) { free(h); return false; }
    bool ok = fwrite(h, 1, hdr, f) == hdr && fwrite(exe->image, 1, exe->image_len, f) == exe->image_len;
    free(h);
    return fclose(f) == 0 && ok;
}

void ca_exe_free(CaExe *exe) {
    free(exe->image);
    free(exe->relocs);
    memset(exe, 0, sizeof *exe);
}

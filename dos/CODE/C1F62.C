/* C1F62.C - f_c182_clamp, _TEXT:1F62 (30 bytes): the C version of F1F62.ASM.
 * Build and check: python3 tools/decomp/dc.py build CODE; compare: dc.py diff CODE f_c182_clamp
 *
 *         push    bp
 *         mov     bp, sp
 *         mov     ax, word ptr [bp+6]
 *         cmp     word ptr [bp+4], ax
 *         jge     L1F70
 *         mov     word ptr [bp+4], ax
 * L1F70:
 *         mov     ax, word ptr [bp+8]
 *         cmp     word ptr [bp+4], ax
 *         jle     L1F7B
 *         mov     word ptr [bp+4], ax
 * L1F7B:
 *         mov     ax, word ptr [bp+4]
 *         pop     bp
 *         ret
 */
#include "CODE.H"

int f_c182_clamp(v, lo, hi)
int v, lo, hi;
{
    if (v < lo)
        v = lo;
    if (v > hi)
        v = hi;
    return v;
}

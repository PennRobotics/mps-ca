/* C1F32.C - c_1f32_seed and f_c169_random, _TEXT:1F32 (48 bytes): the C version of F1F32.ASM
 * and F1F49.ASM (one ends at an odd address, the two together at an even one).
 * Build and check: python3 tools/decomp/dc.py build CODE; compare: dc.py diff CODE c_1f32_seed
 *
 *         sub     ax, ax
 *         push    ax
 *         call    _time
 *         add     sp, 2
 *         and     ah, 7Fh
 *         mov     word ptr _g_1D76, ax
 *         push    ax
 *         call    _srand
 *         add     sp, 2
 *         ret
 */
#include "CODE.H"

/* seed rand() from the clock */
void c_1f32_seed()
{
    srand(g_1D76 = (unsigned)time(NULL) & 0x7FFF);
}

/* 0 .. n-1 */
int f_c169_random(n)
int n;
{
    return (int)(((long)rand() * n) >> 15);
}

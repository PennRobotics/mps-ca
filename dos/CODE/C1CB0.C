/* C1CB0.C - f_bed0, _TEXT:1CB0 (22 bytes): the C version of F1CB0.ASM.
 * Build and check: python3 tools/decomp/dc.py build CODE; compare: dc.py diff CODE f_bed0
 *
 *         mov     word ptr _g_1D80, 0
 *         mov     ax, offset DGROUP:_g_1D80
 *         push    ax
 *         push    ax
 *         mov     ax, 33h
 *         push    ax
 *         call    _int86
 *         add     sp, 6
 *         ret
 */
#include "CODE.H"

/* the mouse driver: reset */
void f_bed0()
{
    g_1D80.x.ax = 0;
    int86(0x33, &g_1D80, &g_1D80);
}

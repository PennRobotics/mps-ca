/* C1E62.C - f_c082_delay, _TEXT:1E62 (56 bytes): the C version of F1E62.ASM.
 * Build and check: python3 tools/decomp/dc.py build CODE; compare: dc.py diff CODE f_c082_delay
 *
 *         push    bp
 *         mov     bp, sp
 *         sub     sp, 2
 *         cmp     word ptr [bp+4], 0
 *         je      L1E96
 *         jmp     short L1E8C
 * L1E70:
 *         mov     ax, 3DAh
 *         push    ax
 *         call    _inp
 *         add     sp, 2
 *         test    al, 8
 *         je      L1E70
 * L1E7E:
 *         mov     ax, 3DAh
 *         push    ax
 *         call    _inp
 *         add     sp, 2
 *         test    al, 8
 *         jne     L1E7E
 * L1E8C:
 *         mov     ax, word ptr [bp+4]
 *         dec     word ptr [bp+4]
 *         or      ax, ax
 *         jne     L1E70
 * L1E96:
 *         mov     sp, bp
 *         pop     bp
 *         ret
 */
#include "CODE.H"

/* wait for n vertical retraces */
void f_c082_delay(n)
int n;
{
    int unused;

    if (n)
        while (n--) {
            while (!(inp(0x3DA) & 8))
                ;
            while (inp(0x3DA) & 8)
                ;
        }
}

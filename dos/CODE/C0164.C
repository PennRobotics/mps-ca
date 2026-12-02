/* C0164.C - c_0164 and c_017d_sound, _TEXT:0164 (48 bytes): the C version of F0164.ASM and F017D.ASM.
 * Together they end at an even address, so this links into CODE.EXE (each alone would get a pad byte).
 * Build and check: python3 tools/decomp/dc.py build CODE; compare: dc.py diff CODE c_0164
 *
 *         push    bp
 *         mov     bp, sp
 *         cmp     word ptr [bp+4], 0
 *         je      L017B
 *         sub     bx, bx
 *         mov     es, bx
 *         mov     bx, 4F0h
 *         les     bx, dword ptr es:[bx]
 *         mov     byte ptr es:[bx], 0FFh
 * L017B:
 *         pop     bp
 *         ret
 */
#include "CODE.H"

/* n != 0: mark the shared block's state byte (COVERT.EXE's, through 0000:04F0) */
void c_0164(n)
int n;
{
    if (n)
        **(unsigned char far * far *)0x000004F0L = 0xFF;
}

/* a sound effect, when the player has sound on */
void c_017d_sound(n)
int n;
{
    if (g_options & 4)
        mps_slot101(n);
}

/* mouse.c - mouse aim's input for Linux: the pointer's movement from the window's events (window.c), in place of the
 * toolkit's Windows raw input (input/mkb_input.c). Only its mouse-only mode: the buttons are the key map's. */
#include <windows.h>
#include <stdatomic.h>
#include "xinput_xbox.h"
#include "mkb_input.h"

static atomic_int s_on, s_dx, s_dy;             /* movement in 1/256 */
int  port_mouse_wanted(void) { return s_on; }
void port_mouse_motion(float dx, float dy) { s_dx += (int)(dx * 256.0f); s_dy += (int)(dy * 256.0f); }
int  mkb_enabled(void) { return s_on; }
void mkb_set_enabled(int on) { s_on = on != 0; s_dx = 0; s_dy = 0; }
void mkb_set_mouse_only(int on) { (void)on; }
void mkb_set_aim(double sens, int invert_y) { (void)sens; (void)invert_y; }
void mkb_set_mouse_stick(int on) { (void)on; }
int  mkb_take_mouse(long *dx, long *dy)
{
    int x, y;
    *dx = *dy = 0;
    if (!s_on) return 0;
    x = s_dx / 256; y = s_dy / 256;             /* the rest waits for the next call */
    s_dx -= x * 256; s_dy -= y * 256;
    *dx = x; *dy = y;
    return x || y;
}
int  mkb_merge(DWORD port, XBOX_INPUT_STATE *st) { (void)port; (void)st; return 0; }

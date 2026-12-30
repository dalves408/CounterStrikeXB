/* share_none.c - MvC2's room window keeps its game in shared memory (share.h); there is no such window here. */
#include <windows.h>
#include "share.h"
Share *port_share_room(void) { return NULL; }
int  port_share_new(void) { return -1; }
void port_share_pid(pid_t pid) { (void)pid; }
void port_share_over(pid_t pid) { (void)pid; }
int  port_share_get(ShRing *r, ShEvent *e) { (void)r; (void)e; return 0; }
int  port_share_put(ShRing *r, const ShEvent *e) { (void)r; (void)e; return 0; }

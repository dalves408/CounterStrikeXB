#ifndef CS_TEXTURE_PACK_H
#define CS_TEXTURE_PACK_H

#include <stddef.h>
#include <stdint.h>

#define CS_PACK_DECODED_BGRA 0x100u
#define CS_PACK_MAX_MIPS 14

/* A replacement: BC7 blocks, every level down to 1x1, one after the other. */
typedef struct {
    unsigned width, height, levels;
    size_t bytes, offset[CS_PACK_MAX_MIPS];
    unsigned pitch[CS_PACK_MAX_MIPS];       /* bytes in a row of blocks */
    uint8_t *data;                          /* malloc'd; NULL once `made` */
    void *made;                             /* what the renderer's make() turned it into, if it gave one */
} CsPackImage;

int cs_pack_enabled(void);

/* A renderer whose textures may be made on any thread gives these before its first request: make() runs on the loading
 * thread (0 = failed), drop() frees one nobody took. Without them the renderer takes the data itself. */
void cs_pack_maker(void *(*make)(const CsPackImage *), void (*drop)(void *));

/* Background loading. cs_pack_request: 0 when the pack has no replacement,
 * else a request id; the replacement is loaded on a worker thread.
 * cs_pack_take: 1 = here it is (now the caller's: free data, or keep made), 0 = still loading,
 * -1 = none (failed, too big for byte_limit, or already taken).
 * cs_pack_drop: free loaded replacements nobody took (hi-res turned off). */
int  cs_pack_request(unsigned format, unsigned width, unsigned height, const void *pixels, size_t length);
int  cs_pack_take(int request, size_t byte_limit, CsPackImage *out);
void cs_pack_drop(void);
/* The formats the pack was made from (Nv2aTexture.color). */
int  cs_pack_source_format(unsigned color);

#endif

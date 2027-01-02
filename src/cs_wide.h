/* cs_wide.h -- true widescreen in the screen's own shape, kept off Xbox Live (cs_wide.c). */
#ifndef CS_WIDE_H
#define CS_WIDE_H

/* How much wider than 4:3 the picture is now: 1 (off, a 4:3 screen, and
 * always in an Xbox Live match), 4/3 on a 16:9 screen, 6/5 on 16:10. */
float cs_wide_factor(void);
/* The picture's aspect now (4/3 when off). */
float cs_wide_aspect(void);
void  cs_wide_init(void);         /* at start, after the settings are loaded */
void  cs_wide_apply(void);        /* after the setting changes */

/* Entry work of the engine's wrappers (recomp_manual.c). */
void  cs_wide_perspective(void);  /* gluPerspective: widen its aspect */
float cs_wide_frustum_begin(void);/* R_SetFrustum: cull with the wider view; returns what to restore */
void  cs_wide_frustum_end(float saved);

#ifdef CS_WIDE_ART   /* the back ends: a menu picture's sides on a wide screen (cs_wide_art.c) */
#include "nv2a_backend.h"
const Nv2aBatch *cs_wide_art(const Nv2aBatch *pic, const Nv2aTexture *t, const uint8_t *px, uint32_t diffuse, float wide, uint32_t w, uint32_t h);
#endif
/* A film's frame (640 x 480, top row first) for a picture wide times as wide as 4:3: what to show over all of it and its size, or NULL: leave
 * it in the middle. px NULL: no film now. */
const uint32_t *cs_wide_film(const uint32_t *px, float wide, int *w, int *h);

int   cs_wide_anchor(unsigned frame, float lo, float hi, float top, uint32_t tex);   /* 2D in a match: -1 left edge, 0 middle, 1 right */

/* A draw across the whole picture that starts a fraction of a pixel inside
 * its edge (Direct3D's 0.53 pixel offset). On the console's own grid it
 * covers the first pixel; on a finer one the first column and row would show
 * the picture below. Stretches it to the edge, the far side unmoved:
 * x' = x * *k + *o. per: real pixels per pixel of lo, hi and size. */
static __inline void cs_edge_fit(float lo, float hi, float size, float per, int msaa, float *k, float *o)
{
    float to = msaa > 1 ? 0.0f : 0.5f / per - 1.0f / 64.0f;
    *k = 1.0f; *o = 0.0f;
    if (!(lo > to && lo <= 1.0f && hi >= size - 1.0f)) return;
    *k = (hi - to) / (hi - lo);
    *o = hi - hi * *k;
}

#endif

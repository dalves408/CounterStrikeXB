/*
 * cs_vk.c -- Vulkan render back end for Counter-Strike (Linux, Android, Windows).
 *
 * The same job as cs_d3d11.c, call for call (its comments explain the title's side: surfaces, combiners, widescreen),
 * on vk/vk_core.c. What differs, mostly for phones:
 *  - vertex programs read real vertex attributes, not a buffer by hand;
 *  - DXT textures go to the card as they are when it can read them;
 *  - only specialised combiner shaders, no interpreter: one that does not compile is reported and its draws left out;
 *  - the picture, the movie overlay and the menus are drawn into the window's image in one pass;
 *  - nothing is ever read back.
 * Environment: RECOMP_CS_VK_LOG=1 a line of counters every two seconds; RECOMP_CS_TRACE=N the first N draws of every
 * 100th frame; RECOMP_CS_CULL=0, RECOMP_CS_ZBIAS=0 as in cs_d3d11.c; the VKR_ ones are in vk_core.c.
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <time.h>
#endif

#include "cs_vk.h"
#include "cs_d3d11.h"
#include "cs_diag.h"
#include "cs_settings.h"
#include "cs_voice.h"
#include "cs_overlay.h"
#include "cs_borders.h"
#include "cs_launch.h"
#define CS_WIDE_ART
#include "cs_wide.h"
#ifdef _WIN32
#include "vk/volk_win.h"
#include "cs_render.h"
int cs_vk_win_shows(void);
#endif
#include "video/video_player.h"
#include "nv2a_backend.h"
#include "nv2a_vsh_interp.h"
#include "cs_vsh_hlsl.h"
#include "cs_texture_pack.h"
#include "cs_rc_hlsl.h"
#include "d3d/d3d8_swizzle.h"
#include "vk/vk_core.h"
#include "vk/vk_host.h"
#include "vk/vk_output.h"
#include "cs_gpu.h"
#include "cs_prompt.h"

extern ptrdiff_t xbox_GetMemoryOffset(void);
#define LOG(...) fprintf(stderr, "[CS-VK] " __VA_ARGS__)
#define PHYS(va) ((va) & 0x03FFFFFFu)
#define MAX_RT 8
#define MAX_DS 4
#define MAX_TEX 1024

typedef struct {
    uint32_t va, w, h, used;
    int unresolved, wide;
    uint32_t scene;                              /* widescreen: as frame3d, and for a copy of such a picture */
    uint32_t art, plain;                             /* ... of the last menu picture with sides of its own (cs_wide_art.c), with black sides */
    uint32_t frame3d, framemenu;                /* widescreen: s_frame + 1 of the last 3D draw, of the last 4:3 menu picture */
    uint32_t tw, th;
    VkrImage *tex, *ms;                         /* what is sampled and shown; the samples, with MSAA */
    uint32_t raw, pitch, bpp; int give;         /* the title's own; drawn since it was last handed back (give_back) */
} Rt;
typedef struct { uint32_t va, w, h, used; VkrImage *im; } Ds;
typedef struct {
    uint32_t offset, w, h, color, pitch, used, verified, whole, still;      /* whole: when all of it was last compared; still: how many times in a row it was the same */
    uint64_t hash, sig;
    int pack_req;                               /* a hi-res replacement on its way (cs_pack_request) */
    size_t pack_bytes;                          /* im is a replacement, of this size */
    int prompt; unsigned prompt_gen;            /* a picture with buttons on it (cs_prompt_art.c); alt: with those of the device in use */
    VkrImage *im, *alt;
} TexEnt;
#define PACK_BUDGET ((size_t)384u << 20)
typedef struct { float sw, sh, tw, th; uint32_t textured, afunc; float aref; uint32_t opaque, dbg, pad[3]; } Cb;
typedef struct {
    uint32_t hdr[4], hdr2[4];
    float fogc[4], uvs[4][4];
    uint32_t stg[16][4];
    float bm[4][4], bso[4][4];
} RcCb;
typedef struct { uint32_t in_base, in_n; float aa[2]; uint32_t fog_en, fog_mode; float fog_p[2]; float wx[2], wpad[2]; } GvCb;
typedef struct { VkBuffer buf; VkDeviceSize off; uint64_t serial; } Ring;       /* constants already in this batch's memory */

static Rt s_rt[MAX_RT];
static Ds s_ds[MAX_DS];
static TexEnt s_tx[MAX_TEX];
static size_t s_pack_total;
static int s_hires = 1;
static int s_scale_x2 = 2, s_msaa = 1, s_aniso = 1, s_cull_on = 1, s_zbias = 1, s_log, s_trace;
static float s_wide_k = 1.0f;
static int s_inited, s_failed, s_play, s_play_n;
static uint32_t s_frame;
static VkrImage *s_white;
static VkrShader *s_vs, *s_ps, *s_vs_rc, *s_vs_quad, *s_ps_quad;
static VkFormat s_zfmt;
static double st_gpuwait, st_acquire, st_show;                  /* ms, since the last log line */
static unsigned st_draws, st_gv, st_tris, st_decodes, st_flips, st_nops, st_shaders;
static volatile LONG s_dirty;

/* The two vertex layouts read Nv2aVertex (112 bytes). Its colour is B, G, R, A in memory and read as R, G, B, A, which
 * every card has as a vertex format: the shader puts it right. */
static const char k_vs[] =
"cbuffer C : register(b0) { float2 surf; float2 tdim; uint textured; uint afunc; float aref; uint opaque; };\n"
"struct VI { float4 p : ATTR0; float4 c : ATTR1; float2 uv : ATTR2; };\n"
"struct VO { float4 pos : SV_Position; float4 c : COLOR0; float2 uv : TEXCOORD0; };\n"
"VO main(VI i) {\n"
"  VO o; float w = 1.0 / max(i.p.w, 1e-20);\n"
"  o.pos = float4((i.p.x / surf.x * 2.0 - 1.0) * w, (1.0 - i.p.y / surf.y * 2.0) * w, saturate(i.p.z / 16777215.0) * w, w);\n"
"  o.c = i.c.bgra; o.uv = i.uv; return o; }\n";
static const char k_ps[] =
"cbuffer C : register(b0) { float2 surf; float2 tdim; uint textured; uint afunc; float aref; uint opaque; };\n"
"Texture2D t0 : register(t0); SamplerState s0 : register(s0);\n"
"struct VO { float4 pos : SV_Position; float4 c : COLOR0; float2 uv : TEXCOORD0; };\n"
"float4 main(VO i) : SV_Target {\n"
"  float4 c = i.c; float4 t = t0.Sample(s0, i.uv / tdim);\n"
"  if (textured != 0u) { if (opaque != 0u) t.a = 1.0; c *= t; }\n"
"  float a = c.a * 255.0; float r = aref; bool ok = true;\n"
"  if (afunc == 0x200u) ok = false; else if (afunc == 0x201u) ok = a < r - 0.5;\n"
"  else if (afunc == 0x202u) ok = abs(a - r) < 0.5; else if (afunc == 0x203u) ok = a < r + 0.5;\n"
"  else if (afunc == 0x204u) ok = a > r + 0.5; else if (afunc == 0x205u) ok = abs(a - r) >= 0.5;\n"
"  else if (afunc == 0x206u) ok = a > r - 0.5;\n"
"  if (!ok) discard;\n"
"  return c; }\n";
static const char k_vs_rc[] =
"cbuffer C : register(b0) { float2 surf; float2 tdim; uint textured; uint afunc; float aref; uint opaque; };\n"
"struct VI { float4 p : ATTR0; float4 c : ATTR1; float4 d1 : ATTR2; float4 t0 : ATTR3; float4 t1 : ATTR4; float4 t2 : ATTR5; float4 t3 : ATTR6; float fog : ATTR7; };\n"
"struct VO { float4 pos : SV_Position; float4 c : COLOR0; float4 d1 : TEXCOORD1;\n"
"            float4 t0 : TEXCOORD2; float4 t1 : TEXCOORD3; float4 t2 : TEXCOORD4; float4 t3 : TEXCOORD5; float fog : TEXCOORD6; };\n"
"VO main(VI i) {\n"
"  VO o; float w = 1.0 / max(i.p.w, 1e-20);\n"
"  o.pos = float4((i.p.x / surf.x * 2.0 - 1.0) * w, (1.0 - i.p.y / surf.y * 2.0) * w, saturate(i.p.z / 16777215.0) * w, w);\n"
"  o.c = i.c.bgra; o.d1 = i.d1; o.t0 = i.t0; o.t1 = i.t1; o.t2 = i.t2; o.t3 = i.t3; o.fog = i.fog; return o; }\n";
/* a picture on the window: dst is its rectangle in clip space (y up); solid: 1 no transparency */
static const char k_vs_quad[] =
"cbuffer Q : register(b0) { float4 dst; float4 opt; };\n"
"struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
"VO main(uint v : SV_VertexID) { VO o; o.uv = float2((float)(v & 1u), (float)(v >> 1)); o.pos = float4(lerp(dst.xy, dst.zw, o.uv), 0.0, 1.0); return o; }\n";
static const char k_ps_quad[] =
"cbuffer Q : register(b0) { float4 dst; float4 opt; };\n"
"Texture2D t0 : register(t0); Texture2D t1 : register(t1); SamplerState s0 : register(s0);\n"
"struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
"float4 main(VO i) : SV_Target { float4 c = t0.Sample(s0, i.uv); if (opt.x != 0.0) c = float4(c.rgb * opt.y, 1.0);\n"
"  if (opt.z != 0.0) { float3 u = (saturate(c.rgb) * 255.0 + 0.5) / 256.0;\n"
"    c.rgb = float3(t1.SampleLevel(s0, float2(u.r, 0.5), 0).r, t1.SampleLevel(s0, float2(u.g, 0.5), 0).g, t1.SampleLevel(s0, float2(u.b, 0.5), 0).b); }\n"
"  return c; }\n";

/* ---- what the core asks (vk_host.h) ---- */
const char *vkr_data_dir(void)
{
    static char d[1024];
    static int done;
    if (!done) {
        const char *e = getenv("CS_VK_CACHE");
        done = 1;
        if (e && *e) snprintf(d, sizeof d, "%s", e);
        else {
#ifdef _WIN32
            if (cs_settings_path("cache", d, sizeof d, 1)) CreateDirectoryA(d, NULL); else d[0] = 0;
#else
            const char *r = getenv("CS_DATA_DIR");
            if (r && *r) { snprintf(d, sizeof d, "%s/cache", r); mkdir(d, 0755); }
#endif
        }
    }
    return d;
}
float vkr_host_scale(void) { return (float)s_scale_x2 * 0.5f; }
void  vkr_host_set_scale(float k) { (void)k; }
int   vkr_host_60fps(void) { return cs_vk_pace_hz() != 30; }
int   vkr_in_play(void) { return s_play; }

/* ---- targets ---- */
static uint32_t scaled(uint32_t v) { return (uint32_t)(((uint64_t)v * (uint32_t)s_scale_x2 + 1u) / 2u); }
static int surf_wide(const Nv2aSurface *s)
{
    return s_wide_k > 1.0f && (s->width == 640u * s->aa_sx || s->width == 640u) &&
           (s->height == 480u * s->aa_sy || s->height == 960u);
}
/* Lighter drawing (light_scene): the game draws each frame into 640x960 and squeezes it to 480 lines, its anti-aliasing.
 * With it on that target is made half as high: half the pixels, which is most of a weak graphics chip's work. */
static int s_light;
static int surf_light(const Nv2aSurface *s)
{
    return s_light && s->height == 960u && (s->width == 640u * s->aa_sx || s->width == 640u);
}
static uint32_t scaled_h(const Nv2aSurface *s) { return surf_light(s) ? scaled(s->height / 2u) : scaled(s->height); }
static uint32_t scaled_w(uint32_t v, int wide) { return wide ? (uint32_t)((float)scaled(v) * s_wide_k + 0.5f) : scaled(v); }

static void rt_release(Rt *r) { vkr_image_release(r->tex); vkr_image_release(r->ms); memset(r, 0, sizeof *r); }
static VkrImage *rt_draw(Rt *r) { return r->ms ? r->ms : r->tex; }
static void rt_resolve(Rt *r) { if (r->ms && r->unresolved) { vkr_image_resolve(r->tex, r->ms); r->unresolved = 0; } }

static Rt *get_rt(const Nv2aSurface *s)
{
    int i, free_i = -1, lru = -1;
    Rt *r;
    for (i = 0; i < MAX_RT; i++) {
        if (s_rt[i].tex && s_rt[i].va == PHYS(s->color_va) && s_rt[i].w == s->width && s_rt[i].h == s->height) {
            s_rt[i].used = s_frame; s_rt[i].pitch = s->pitch; s_rt[i].bpp = s->bytes_per_pixel;
            return &s_rt[i];
        }
        if (!s_rt[i].tex) { if (free_i < 0) free_i = i; }
        else if (lru < 0 || s_rt[i].used < s_rt[lru].used) lru = i;
    }
    if (free_i < 0) { free_i = lru; rt_release(&s_rt[free_i]); }
    r = &s_rt[free_i];
    r->wide = surf_wide(s);
    r->tw = scaled_w(s->width, r->wide); r->th = scaled_h(s);
    r->tex = vkr_image_create(r->tw, r->th, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, VKR_IMG_SAMPLED | VKR_IMG_COLOR, 1);
    if (r->tex && s_msaa > 1 && !(r->ms = vkr_image_create(r->tw, r->th, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, VKR_IMG_COLOR, (uint32_t)s_msaa))) { vkr_image_release(r->tex); r->tex = NULL; }
    if (!r->tex) { memset(r, 0, sizeof *r); return NULL; }
    r->va = PHYS(s->color_va); r->w = s->width; r->h = s->height; r->used = s_frame;
    r->raw = s->color_va; r->pitch = s->pitch; r->bpp = s->bytes_per_pixel;
    if (s_log) LOG("render target %08X %ux%u, made %ux%u\n", s->color_va, s->width, s->height, r->tw, r->th);
    {   /* a new target has no contents: black, as D3D11 gives it */
        static const float none[4];
        VkrImage *c = rt_draw(r);
        vkr_set_targets(&c, NULL, 1, NULL, VK_NULL_HANDLE);
        vkr_clear_targets(1, none, 0, 0, 0, NULL);
    }
    return r;
}

static Ds *get_ds(const Nv2aSurface *s, uint32_t zva)
{
    int i, slot = -1;
    if (!zva) return NULL;
    for (i = 0; i < MAX_DS; i++)
        if (s_ds[i].im && s_ds[i].va == PHYS(zva) && s_ds[i].w == s->width && s_ds[i].h == s->height) { s_ds[i].used = s_frame; return &s_ds[i]; }
    for (i = 0; i < MAX_DS; i++) {
        if (!s_ds[i].im) { slot = i; break; }
        if (slot < 0 || s_ds[i].used < s_ds[slot].used) slot = i;
    }
    vkr_image_release(s_ds[slot].im);
    memset(&s_ds[slot], 0, sizeof s_ds[slot]);
    s_ds[slot].im = vkr_image_create(scaled_w(s->width, surf_wide(s)), scaled_h(s), 1, 1, s_zfmt, VKR_IMG_DEPTH, (uint32_t)s_msaa);
    if (!s_ds[slot].im) return NULL;
    vkr_image_clear_depth(s_ds[slot].im, s_ds[slot].im->aspect, 0.0f, 0);
    s_ds[slot].va = PHYS(zva); s_ds[slot].w = s->width; s_ds[slot].h = s->height; s_ds[slot].used = s_frame;
    return &s_ds[slot];
}
static void targets(Rt *rt, Ds *ds)
{
    VkrImage *c = rt_draw(rt);
    vkr_set_targets(&c, NULL, 1, ds ? ds->im : NULL, VK_NULL_HANDLE);
}

/* ---- state ---- */
static VkBlendFactor blend_factor(uint32_t f, int alpha)
{
    switch (f) {
    case 0: return VK_BLEND_FACTOR_ZERO;
    case 1: return VK_BLEND_FACTOR_ONE;
    case 0x300: return alpha ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_SRC_COLOR;
    case 0x301: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 0x302: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 0x303: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 0x304: return VK_BLEND_FACTOR_DST_ALPHA;
    case 0x305: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 0x306: return alpha ? VK_BLEND_FACTOR_DST_ALPHA : VK_BLEND_FACTOR_DST_COLOR;
    case 0x307: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 0x308: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case 0x8001: case 0x8003: return VK_BLEND_FACTOR_CONSTANT_COLOR;            /* D3D11's one BLEND_FACTOR */
    case 0x8002: case 0x8004: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    }
    return VK_BLEND_FACTOR_ONE;
}
static VkBlendOp blend_op(uint32_t e)
{
    switch (e) {
    case 0x8007: return VK_BLEND_OP_MIN;
    case 0x8008: return VK_BLEND_OP_MAX;
    case 0x800A: return VK_BLEND_OP_SUBTRACT;
    case 0x800B: return VK_BLEND_OP_REVERSE_SUBTRACT;
    }
    return VK_BLEND_OP_ADD;
}
static VkCompareOp cmp_op(uint32_t f) { return f >= 0x200 && f <= 0x206 ? (VkCompareOp)(f - 0x200) : VK_COMPARE_OP_ALWAYS; }
static VkStencilOp sten_op(uint32_t o)
{
    switch (o) {
    case 0: return VK_STENCIL_OP_ZERO;
    case 0x1E01: return VK_STENCIL_OP_REPLACE;
    case 0x1E02: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case 0x1E03: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case 0x150A: return VK_STENCIL_OP_INVERT;
    case 0x8507: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 0x8508: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    }
    return VK_STENCIL_OP_KEEP;
}
static void state(VkrDraw *d, const Nv2aRenderState *r, int have_ds)
{
    VkrPipeKey *k = &d->key;
    k->topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    if (have_ds && r->depth_test_enable) { k->depth_test = 1; k->depth_write = r->depth_write != 0; k->depth_op = (uint8_t)cmp_op(r->depth_func); }
    if (have_ds && r->stencil_enable) {
        k->stencil_test = 1;
        k->front.failOp = sten_op(r->stencil_fail);
        k->front.depthFailOp = sten_op(r->stencil_zfail);
        k->front.passOp = sten_op(r->stencil_zpass);
        k->front.compareOp = cmp_op(r->stencil_func);
        k->front.compareMask = r->stencil_func_mask & 0xFF;
        k->front.writeMask = r->stencil_write_mask & 0xFF;
        k->back = k->front;
        d->stencil_ref = r->stencil_ref & 0xFF;
    }
    if (r->blend_enable) {
        k->blend[0].blendEnable = VK_TRUE;
        k->blend[0].srcColorBlendFactor = blend_factor(r->blend_src, 0);
        k->blend[0].dstColorBlendFactor = blend_factor(r->blend_dst, 0);
        k->blend[0].srcAlphaBlendFactor = blend_factor(r->blend_src, 1);
        k->blend[0].dstAlphaBlendFactor = blend_factor(r->blend_dst, 1);
        k->blend[0].colorBlendOp = k->blend[0].alphaBlendOp = blend_op(r->blend_eq);
        d->blend_const[0] = (float)(r->blend_color >> 16 & 255) / 255.0f; d->blend_const[1] = (float)(r->blend_color >> 8 & 255) / 255.0f;
        d->blend_const[2] = (float)(r->blend_color & 255) / 255.0f; d->blend_const[3] = (float)(r->blend_color >> 24) / 255.0f;
    }
    k->blend[0].colorWriteMask = (r->color_mask & 0x10000 ? 1u : 0) | (r->color_mask & 0x100 ? 2u : 0) | (r->color_mask & 1 ? 4u : 0) | (r->color_mask & 0x1000000 ? 8u : 0);
    if (s_zbias && r->poly_offset_fill && (r->poly_offset_factor != 0.0f || r->poly_offset_units != 0.0f)) {
        k->bias = 1;
        k->bias_const = floorf(r->poly_offset_units + 0.5f);
        k->bias_slope = r->poly_offset_factor;
    }
}
static VkSamplerAddressMode addr_mode(uint32_t m)
{
    switch (m) {
    case 2: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case 3: case 5: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case 4: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    }
    return VK_SAMPLER_ADDRESS_MODE_REPEAT;
}
static VkSampler s_smp[2][2][2][6][6];
/* mips: a hi-res replacement, which has every level (the game's own textures come with one) */
static VkSampler sampler(uint32_t filter, uint32_t au, uint32_t av, int mips)
{
    int mn = (filter >> 16 & 0xFF) == 1, mg = (filter >> 24 & 0xF) == 1;
    VkSampler *s = &s_smp[mips != 0][mn][mg][au < 6 ? au : 0][av < 6 ? av : 0];
    VkSamplerCreateInfo ci = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    if (*s) return *s;
    ci.minFilter = mn ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.magFilter = mg ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.mipmapMode = mips && !(mn && mg) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = addr_mode(au); ci.addressModeV = addr_mode(av); ci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    ci.maxLod = mips ? VK_LOD_CLAMP_NONE : 0.25f;                          /* level 0 only; with 0 the magnifying filter would be used for everything */
    ci.maxAnisotropy = 1.0f;
    if (s_aniso > 1 && !mn && vkr.has_aniso) {
        ci.anisotropyEnable = VK_TRUE;
        ci.maxAnisotropy = (float)s_aniso;
        if (ci.maxAnisotropy > vkr.props.limits.maxSamplerAnisotropy) ci.maxAnisotropy = vkr.props.limits.maxSamplerAnisotropy;
    }
    ci.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    return *s = vkr_sampler(&ci);
}

/* ---- textures ---- */
static uint32_t tex_bytes(const Nv2aTexture *t)
{
    uint32_t px = t->width * t->height;
    unsigned block = d3d8_format_dxt_block_bytes(t->color);
    if (block) return ((t->width + 3) / 4) * ((t->height + 3) / 4) * block;
    switch (t->color) {
    case 0x00: case 0x01: case 0x0B: case 0x19: return px;
    case 0x02: case 0x03: case 0x04: case 0x05: case 0x10: case 0x11: case 0x1A: case 0x1B: case 0x28: return px * 2;
    }
    return px * 4;
}
static uint64_t hash_bytes(const uint8_t *p, uint32_t n)
{
    const uint64_t K = 0x9E3779B97F4A7C15ull;
    uint64_t a = 0x243F6A8885A308D3ull, b = 0x13198A2E03707344ull, c = 0xA4093822299F31D0ull, d = 0x082EFA98EC4E6C89ull;
    const uint64_t *w = (const uint64_t *)p;
    uint32_t i, q = n / 32;
    for (i = 0; i < q; i++, w += 4) {
        a = (a ^ w[0]) * K; a ^= a >> 29;
        b = (b ^ w[1]) * K; b ^= b >> 29;
        c = (c ^ w[2]) * K; c ^= c >> 29;
        d = (d ^ w[3]) * K; d ^= d >> 29;
    }
    for (i = q * 32; i < n; i++) { a = (a ^ p[i]) * K; a ^= a >> 29; }
    a ^= (b << 17) | (b >> 47); a *= K;
    a ^= (c << 31) | (c >> 33); a *= K;
    a ^= (d << 7) | (d >> 57); a *= K;
    return a ^ (a >> 32);
}
static uint64_t sample_sig(const uint8_t *p, uint32_t n)        /* cheap: all of it up to 32 KB, one word a KB above */
{
    const uint64_t K = 0x9E3779B97F4A7C15ull;
    const uint64_t *w = (const uint64_t *)p;
    uint32_t nw = n / 8, ns, step, i;
    uint64_t a = 0x452821E638D01377ull;
    if (n <= 32768 || nw < 2) return hash_bytes(p, n);
    ns = n / 1024; if (ns < 64) ns = 64; if (ns > 512) ns = 512;
    step = nw / ns;
    for (i = 0; i < ns; i++) { a = (a ^ w[(size_t)i * step]) * K; a ^= a >> 29; }
    a = (a ^ w[nw - 1]) * K; a ^= a >> 29;
    return a;
}
static int tex_ok(const Nv2aTexture *t)
{
    static const uint32_t base[3] = { 0x00000000u, 0x80000000u, 0xF0000000u };
    static unsigned told;
    const uint32_t size = 0x04000000u;
    int i;
    if (t->width && t->width <= 4096 && t->height && t->height <= 4096) {
        uint32_t n = tex_bytes(t);
        for (i = 0; i < 3; i++) if (t->offset - base[i] < size && n <= size - (t->offset - base[i])) return 1;
    }
    if (told++ < 20) LOG("bad texture skipped: offset %08X %ux%u fmt %02X\n", t->offset, t->width, t->height, t->color);
    return 0;
}
static int opaque_fmt(uint32_t c) { return c == 0x1E || c == 0x1F || c == 0x07; }
static int tex_matches(const TexEnt *e, const Nv2aTexture *t)
{
    return e->im && e->offset == t->offset && e->w == t->width && e->h == t->height && e->color == t->color && e->pitch == t->pitch;
}

static int tex_fill(VkrImage *im, const Nv2aTexture *t, const uint8_t *src, int *req)      /* req: ask the pack by the decoded picture too */
{
    static uint32_t *argb;
    static size_t cap;
    unsigned block = d3d8_format_dxt_block_bytes(t->color);
    size_t np = (size_t)t->width * t->height, k;
    if (block) vkr_image_upload(im, 0, 0, 0, 0, t->width, t->height, src, (t->width + 3) / 4 * block);
    if (block && !(req && !*req)) return 1;
    if (np > cap) { uint32_t *n = (uint32_t *)realloc(argb, np * 4); if (!n) return 0; argb = n; cap = np; }
    if (t->color == 0x28) {                     /* SZ_G8B8, sampled as (lo, hi, lo, hi): cs_d3d11.c */
        uint32_t mx, my, x, y;
        xbox_swizzle_masks(t->width, t->height, &mx, &my);
        for (y = 0; y < t->height; y++)
            for (x = 0; x < t->width; x++) {
                const uint8_t *q = src + 2u * (swizzle_deposit(x, mx) | swizzle_deposit(y, my));
                argb[(size_t)y * t->width + x] = ((uint32_t)q[1] << 24) | ((uint32_t)q[0] << 16) | ((uint32_t)q[1] << 8) | q[0];
            }
    } else if (!nv2a_backend_decode_texture(t, argb)) {
        static unsigned told;
        if (told++ < 30) LOG("texture decode failed fmt=%02X %ux%u offset=%08X\n", t->color, t->width, t->height, t->offset);
        return block != 0;
    }
    if (opaque_fmt(t->color)) for (k = 0; k < np; k++) argb[k] |= 0xFF000000u;
    if (req && !*req) *req = cs_pack_request(CS_PACK_DECODED_BGRA, t->width, t->height, argb, np * 4);
    if (!block) vkr_image_upload(im, 0, 0, 0, 0, t->width, t->height, argb, t->width * 4);
    return 1;
}

static void tex_drop(TexEnt *e) { s_pack_total -= e->pack_bytes; vkr_image_release(e->im); if (e->alt) vkr_image_release(e->alt); memset(e, 0, sizeof *e); }

/* The hi-res replacement, once it has been read: two a frame at most, a big one is some 5 MB to hand over. */
static VkrImage *pack_poll(TexEnt *e, int *mips)
{
    static uint32_t frame; static int left;
    CsPackImage p;
    VkrImage *im;
    unsigned i;
    int r;
    if (e->pack_req && !s_hires) e->pack_req = 0;
    if (frame != s_frame) { frame = s_frame; left = 2; }
    if (e->pack_req && left > 0 && (r = cs_pack_take(e->pack_req, s_pack_total < PACK_BUDGET ? PACK_BUDGET - s_pack_total : 0, &p)) != 0) {
        e->pack_req = 0;
        if (r == 1) {
            left--;
            if ((im = vkr_image_create_bc(p.width, p.height, p.levels, 1, VK_FORMAT_BC7_UNORM_BLOCK, VKR_IMG_SAMPLED)) != NULL) {
                for (i = 0; i < p.levels; i++) {
                    uint32_t w = p.width >> i ? p.width >> i : 1, h = p.height >> i ? p.height >> i : 1;
                    vkr_image_upload(im, i, 0, 0, 0, w, h, p.data + p.offset[i], p.pitch[i]);
                }
                vkr_image_release(e->im);
                s_pack_total += p.bytes - e->pack_bytes;
                e->im = im; e->pack_bytes = p.bytes;
            }
            free(p.data);
        }
    }
    *mips = e->pack_bytes != 0;
    return e->im;
}

/* The texture to draw with: one with buttons on it as the device in use has them. */
static VkrImage *tex_show(TexEnt *e, const Nv2aTexture *t, int *mips)
{
    static uint32_t frame = ~0u; static unsigned gen;
    if (!e->prompt) return pack_poll(e, mips);
    if (frame != s_frame) { frame = s_frame; gen = cs_prompt_frame(); }
    if (e->prompt_gen != gen) {
        size_t k, np = (size_t)t->width * t->height;
        uint32_t *argb = malloc(np * 4);
        PromptImage p;
        e->prompt_gen = gen;
        if (e->alt) { vkr_image_release(e->alt); e->alt = NULL; }
        if (argb && nv2a_backend_decode_texture(t, argb)) {
            if (opaque_fmt(t->color)) for (k = 0; k < np; k++) argb[k] |= 0xFF000000u;
            if (cs_prompt_make(e->prompt, argb, &p)) {
                unsigned w = p.w, h = p.h, n = 1, i;
                while ((w | h) >> n) n++;
                if ((e->alt = vkr_image_create(w, h, n, 1, VK_FORMAT_B8G8R8A8_UNORM, VKR_IMG_SAMPLED, 1)) != NULL)
                    for (i = 0; i < n && p.px; i++) {
                        uint32_t *next;
                        vkr_image_upload(e->alt, i, 0, 0, 0, w, h, p.px, w * 4);
                        next = cs_prompt_half(p.px, &w, &h);
                        free(p.px); p.px = next;
                    }
                free(p.px);
            }
        }
        free(argb);
    }
    if (!e->alt) return pack_poll(e, mips);
    *mips = 1;
    return e->alt;
}

static VkrImage *get_tex(const Nv2aTexture *t, int *opaque, int *mips)
{
    static int16_t idx[4096];
    static int idx_init;
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    int i, free_i = -1, lru = -1;
    uint32_t n, h;
    uint64_t sig;
    TexEnt *e = NULL;
    VkrImage *im;
    int *want = NULL;

    *opaque = *mips = 0;
    if (!tex_ok(t)) return s_white;
    *opaque = opaque_fmt(t->color);
    for (i = 0; i < MAX_RT; i++)
        if (s_rt[i].tex && s_rt[i].va == PHYS(t->offset) && s_rt[i].w == t->width && s_rt[i].h == t->height) { rt_resolve(&s_rt[i]); return s_rt[i].tex; }
    n = tex_bytes(t);
    h = (t->offset * 2654435761u ^ t->width * 40503u ^ t->height * 9973u ^ t->color) >> 20;
    if (!idx_init) { memset(idx, 0xFF, sizeof idx); idx_init = 1; }
    for (i = 0; i < 4 && !e; i++)       /* four places a hash: two textures in one would search the table at every draw */
        if (idx[h ^ (uint32_t)i] >= 0 && tex_matches(&s_tx[idx[h ^ (uint32_t)i]], t)) e = &s_tx[idx[h ^ (uint32_t)i]];
    if (!e) {
        for (i = 0; i < 3; i++) {       /* a free place, or one whose texture is gone */
            int16_t k = idx[h ^ (uint32_t)i];
            if (k < 0 || !s_tx[k].im || s_tx[k].used + 2 < s_frame) break;
        }
        h ^= (uint32_t)i;
        for (i = 0; i < MAX_TEX; i++) {
            if (tex_matches(&s_tx[i], t)) { e = &s_tx[i]; break; }
            if (!s_tx[i].im) { if (free_i < 0) free_i = i; }
            else if (lru < 0 || s_tx[i].used < s_tx[lru].used) lru = i;
        }
        if (e) idx[h] = (int16_t)(e - s_tx);
    }
    if (e) { e->used = s_frame; if (e->verified == s_frame + 1) return tex_show(e, t, mips); }
    sig = sample_sig(mem + t->offset, n);
    if (e && e->sig == sig) {
        /* Up to 32 KB sig is all of it. A larger one that has been the same for a second is compared whole every eighth
         * frame, and by its samples in between: reading every picture in view in full every frame is what a phone feels. */
        if (n <= 32768 || (e->still >= 60 && s_frame - e->whole < 8)) { e->verified = s_frame + 1; return tex_show(e, t, mips); }
        if (hash_bytes(mem + t->offset, n) == e->hash) {
            if (e->still < 60) e->still++;
            if (e->still == 59) e->whole = s_frame - (uint32_t)((e - s_tx) & 7);     /* so that they do not all come due together */
            else e->whole = s_frame;
            e->verified = s_frame + 1;
            return tex_show(e, t, mips);
        }
    }
    if (e && e->pack_bytes) { free_i = (int)(e - s_tx); tex_drop(e); e = NULL; }       /* new contents: back to a picture of its own */
    if (!e) {
        unsigned block = d3d8_format_dxt_block_bytes(t->color);
        if (free_i < 0) { free_i = lru; tex_drop(&s_tx[free_i]); }
        e = &s_tx[free_i];
        memset(e, 0, sizeof *e);
        im = block ? vkr_image_create_bc(t->width, t->height, 1, 1, t->color == 0x0C ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK :
                                         t->color == 0x0E ? VK_FORMAT_BC2_UNORM_BLOCK : VK_FORMAT_BC3_UNORM_BLOCK, VKR_IMG_SAMPLED)
                   : vkr_image_create(t->width, t->height, 1, 1, VK_FORMAT_B8G8R8A8_UNORM, VKR_IMG_SAMPLED, 1);
        if (!im) return s_white;
        e->im = im;
        e->offset = t->offset; e->w = t->width; e->h = t->height; e->color = t->color; e->pitch = t->pitch;
        idx[h] = (int16_t)free_i;
    }
    e->pack_req = 0;
    if (s_hires && cs_pack_source_format(t->color) && cs_pack_enabled() && s_pack_total < PACK_BUDGET) {
        want = &e->pack_req;
        e->pack_req = cs_pack_request(t->color, t->width, t->height, mem + t->offset, n);
    }
    if (!tex_fill(e->im, t, mem + t->offset, want)) { tex_drop(e); return s_white; }
    e->hash = hash_bytes(mem + t->offset, n); e->sig = sig; e->verified = s_frame + 1; e->used = s_frame; e->whole = e->still = 0;
    st_decodes++;
    e->prompt = cs_prompt_art_find(t->color, t->width, t->height, mem + t->offset, n); e->prompt_gen = 0;
    return tex_show(e, t, mips);
}

/* ---- shaders ---- */
/* test: with the alpha test. Without it the shader has no discard, and a GPU may then leave out what is hidden before
 * shading it: the same picture, and on a Mali or an Adreno a good part of the frame. */
static VkrShader *rc_shader(const Nv2aCombiner *rc, int test)
{
    enum { N = 512 };
    static struct { uint64_t key; VkrShader *ps; } tab[N];
    static int16_t front[1024];
    static unsigned n;
    static int init;
    static char src[64 * 1024];
    uint64_t key = cs_rc_key(rc) ^ (test ? 0 : 0xA5C3000000000001ull);
    unsigned h = (unsigned)(key >> 54), i;
    size_t len;
    if (!init) { memset(front, 0xFF, sizeof front); init = 1; }
    if (front[h] >= 0 && tab[front[h]].key == key) return tab[front[h]].ps;
    for (i = 0; i < n; i++) if (tab[i].key == key) { front[h] = (int16_t)i; return tab[i].ps; }
    if (n == N) return NULL;
    front[h] = (int16_t)n;
    tab[n].key = key;
    len = cs_rc_to_hlsl(rc, src, sizeof src);
    if (len && !test) {
        static const char end[] = "  return out4; }\n";
        char *at = strstr(src, "  { int a = (int)(out4.a");
        if (at) { memcpy(at, end, sizeof end); len = (size_t)(at - src) + sizeof end - 1; }
    }
    st_shaders++;
    if (len) tab[n].ps = vkr_shader_cached(src, len, "combiner", "main", VKD_STAGE_PS);
    if (!tab[n].ps) LOG("combiner %016llX: no shader, its draws are left out\n", (unsigned long long)key);
    return tab[n++].ps;
}

static VkrShader *gv_shader(const Nv2aProgramDraw *p, uint64_t *key_out)
{
    enum { N = 128 };
    static struct { uint64_t key; VkrShader *vs; } tab[N];
    static unsigned n;
    static char src[256 * 1024];
    uint64_t h = 1469598103934665603ull ^ p->input_mask;
    uint32_t i, k;
    size_t len;
    for (i = 0; i < p->program_count; i++) for (k = 0; k < 4; k++) h = (h ^ p->program[i][k]) * 1099511628211ull;
    *key_out = h;
    for (i = 0; i < n; i++) if (tab[i].key == h) return tab[i].vs;
    if (n == N) { for (i = 0; i < n; i++) vkr_shader_release(tab[i].vs); n = 0; memset(tab, 0, sizeof tab); }
    tab[n].key = h;
    len = cs_vsh_to_hlsl_attr(p->program, p->program_count, p->input_mask, src, sizeof src);
    st_shaders++;
    if (len) tab[n].vs = vkr_shader_cached(src, len, "vertex program", "main", VKD_STAGE_VS);
    if (!tab[n].vs) LOG("vertex program %016llX (%u instructions): no shader (CPU path)\n", (unsigned long long)h, p->program_count);
    return tab[n++].vs;
}

/* ---- the draws ---- */
static void put_cb(VkrDraw *d, int stage, int slot, const Ring *r, VkDeviceSize n)
{
    d->cb[stage][slot].buf = r->buf; d->cb[stage][slot].off = r->off; d->cb[stage][slot].range = n;
}
/* constants: the last ones again when nothing changed, else a new copy in this batch's memory */
static int constants(Ring *r, void *last, const void *now, size_t n)
{
    void *p;
    if (r->serial == vkr_serial() && !memcmp(last, now, n)) return 1;
    if (!(p = vkr_ring_alloc(n, 16, &r->buf, &r->off))) return 0;
    memcpy(p, now, n); memcpy(last, now, n);
    r->serial = vkr_serial();
    return 1;
}
static void attr(VkrDraw *d, const char *sem, uint32_t format, uint32_t offset)
{
    const VkdShaderInfo *in = &d->vs->info;
    VkrVertexAttr *a;
    uint32_t i;
    for (i = 0; i < in->ninputs; i++)
        if (in->inputs[i].semantic[4] == sem[4] && !strcmp(in->inputs[i].semantic, sem)) {
            a = &d->key.attr[d->key.nattr++];
            a->location = in->inputs[i].location; a->format = format; a->offset = offset;
            return;
        }
}

/* Everything a draw needs but its vertices; 0: it cannot be drawn. */
static int bind_state(VkrDraw *d, const Nv2aSurface *s, const Nv2aBatch *b, Rt *rt, Ds *ds)
{
    static Cb last_cb; static Ring cbr;
    static RcCb last_rc; static Ring rcr;
    const Nv2aRenderState *r = b->state;
    Cb cb;
    int opaque = 0;

    memset(&cb, 0, sizeof cb);
    cb.sw = (float)s->width; cb.sh = (float)s->height;
    cb.afunc = r->alpha_test_enable ? r->alpha_func : 0x207;
    cb.aref = (float)(r->alpha_ref & 0xFF);
    cb.tw = cb.th = 1.0f;
    if (b->combiner && b->stages) {
        const Nv2aCombiner *rc = b->combiner;
        RcCb c;
        int st;
        uint32_t k;
        if (!(d->ps = rc_shader(rc, r->alpha_test_enable && r->alpha_func != 0x207))) return 0;
        memset(&c, 0, sizeof c);
        c.hdr[0] = rc->control; c.hdr[1] = rc->stage_program; c.hdr[2] = rc->final0; c.hdr[3] = rc->final1;
        c.hdr2[0] = rc->final_c0; c.hdr2[1] = rc->final_c1;
        memcpy(c.fogc, b->fog_color, sizeof c.fogc);
        for (k = 0; k < 8; k++) {
            c.stg[2 * k][0] = rc->color_icw[k]; c.stg[2 * k][1] = rc->alpha_icw[k]; c.stg[2 * k][2] = rc->color_ocw[k]; c.stg[2 * k][3] = rc->alpha_ocw[k];
            c.stg[2 * k + 1][0] = rc->factor0[k]; c.stg[2 * k + 1][1] = rc->factor1[k];
        }
        for (st = 0; st < 4; st++) {
            const Nv2aTexture *t = &b->stages[st];
            uint32_t mode = (rc->stage_program >> (st * 5)) & 0x1F;
            VkrImage *im = s_white;
            d->smp[VKD_STAGE_PS][st] = sampler(0, 3, 3, 0);
            c.uvs[st][0] = c.uvs[st][1] = 1.0f;
            c.uvs[st][3] = t->addr_u == 1 && t->addr_v == 1 ? 1.0f : 0.0f;
            if (mode == 6 || mode == 7) { memcpy(c.bm[st], t->bump_mat, sizeof c.bm[st]); c.bso[st][0] = t->bump_scale; c.bso[st][1] = t->bump_offset; }
            if ((mode == 1 || mode == 2 || ((mode == 15 || mode == 16 || mode == 6 || mode == 7) && st > 0)) && (b->stage_valid & (1u << st))) {
                int mips;
                im = get_tex(t, &opaque, &mips);
                d->smp[VKD_STAGE_PS][st] = sampler(t->filter, t->addr_u, t->addr_v, mips && (mode == 1 || mode == 2));
                c.uvs[st][2] = im != s_white ? 1.0f : 0.0f;
                if (!(d3d8_format_is_swizzled(t->color) || d3d8_format_dxt_block_bytes(t->color)) && t->width && t->height) {
                    c.uvs[st][0] = 1.0f / (float)t->width; c.uvs[st][1] = 1.0f / (float)t->height;
                }
            }
            d->srv[VKD_STAGE_PS][st] = im->view;
        }
        if (!constants(&rcr, &last_rc, &c, sizeof c)) return 0;
        put_cb(d, VKD_STAGE_PS, 1, &rcr, sizeof c);
    } else {
        VkrImage *im = s_white;
        d->ps = s_ps;
        d->smp[VKD_STAGE_PS][0] = sampler(0, 3, 3, 0);
        if (b->texture) {
            int mips;
            im = get_tex(b->texture, &opaque, &mips);
            d->smp[VKD_STAGE_PS][0] = sampler(b->texture->filter, b->texture->addr_u, b->texture->addr_v, mips);
            cb.textured = im != s_white;
            cb.opaque = opaque != 0;
            if (b->texture->width && b->texture->height) { cb.tw = (float)b->texture->width; cb.th = (float)b->texture->height; }
        }
        d->srv[VKD_STAGE_PS][0] = im->view;
    }
    if (!constants(&cbr, &last_cb, &cb, sizeof cb)) return 0;
    put_cb(d, VKD_STAGE_VS, 0, &cbr, sizeof cb);
    put_cb(d, VKD_STAGE_PS, 0, &cbr, sizeof cb);
    state(d, r, ds != NULL);
    d->viewport.width = (float)rt->tw; d->viewport.height = (float)rt->th; d->viewport.maxDepth = 1.0f;
    targets(rt, ds);
    return 1;
}

/* ---- widescreen: where 2D goes on a wider screen (the comments are in cs_d3d11.c) ---- */
static void wide_bars(Rt *rt, int over)        /* over: pixels of the picture's own edge as well */
{
    static const float black[4] = { 0, 0, 0, 1 };
    int32_t bar = (int32_t)((rt->tw - scaled(rt->w)) / 2) + over;
    VkRect2D r = { { 0, 0 }, { 0, 0 } };
    if (bar <= over) return;
    r.extent.width = (uint32_t)bar; r.extent.height = rt->th;
    vkr_clear_targets(1, black, 0, 0, 0, &r);
    r.offset.x = (int32_t)rt->tw - bar;
    vkr_clear_targets(1, black, 0, 0, 0, &r);
}
static const Nv2aTexture *batch_tex(const Nv2aBatch *b) { return b->stages && (b->stage_valid & 1u) ? &b->stages[0] : b->texture; }
static int s_sides;             /* drawing them: already in place */
static uint32_t s_2d_color;     /* the first corner's colour of the 2D program draw looked at last */
static uint32_t color8(float v) { return (uint32_t)((v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v) * 255.0f + 0.5f); }
static void vk_draw(const Nv2aSurface *s, const Nv2aBatch *b);
/* A menu picture's sides: carried on from the picture itself, or black (the border goes there). */
static void wide_sides(Rt *rt, const Nv2aSurface *s, const Nv2aBatch *pic, uint32_t diffuse)
{
    const Nv2aTexture *t = batch_tex(pic);
    const Nv2aBatch *b = cs_wide_art(pic, t, (const uint8_t *)xbox_GetMemoryOffset() + t->offset, diffuse, s_wide_k, rt->w, rt->h);
    if (!b && rt->art == s_frame + 1 && t->height * 4 < t->width) return;       /* the line of button help, over such a picture */
    wide_bars(rt, 0);
    if (!b) { rt->plain = s_frame + 1; return; }
    rt->art = s_frame + 1;
    s_sides = 1; vk_draw(s, b); s_sides = 0;
}
static void wide_place(Rt *rt, float lo, float hi, float top, const Nv2aTexture *t, float *xs, float *xo, int *bars)
{
    float W = 640.0f * s_wide_k, off;
    *xs = 1.0f; *xo = 0.0f; *bars = 0;
    if (lo <= 8.0f && hi >= 632.0f) {
        int k;
        if (!t || rt->frame3d == s_frame + 1) return;
        for (k = 0; k < MAX_RT; k++) if (s_rt[k].tex && s_rt[k].wide && s_rt[k].va == PHYS(t->offset)) { if (s_rt[k].scene > rt->scene) rt->scene = s_rt[k].scene; rt->plain = s_rt[k].plain; return; }
        *bars = 1;
        rt->framemenu = s_frame + 1;
        off = (W - 640.0f) * 0.5f;
    }
    else if ((rt->framemenu && rt->framemenu >= s_frame) || rt->frame3d < s_frame) off = (W - 640.0f) * 0.5f;
    else if (top >= 0.75f) off = (W - 640.0f) * 0.5f;
    else off = (W - 640.0f) * 0.5f * (float)(1 + cs_wide_anchor(s_frame, lo, hi, top, t ? t->offset : 0));
    if (s_trace && s_frame % 100 == 50) LOG("2D f%u x %.0f..%.0f top %.3f tex %08X %ux%u -> %.0f\n", s_frame, lo, hi, top, t ? t->offset : 0, t ? t->width : 0, t ? t->height : 0, off);
    *xs = 1.0f / s_wide_k;
    *xo = off / s_wide_k;
}
static void wide_2d(Rt *rt, const Nv2aBatch *b, float *xs, float *xo, float *ys, float *yo, int *bars)
{
    float lo = 1e30f, hi = -1e30f, top = 1e30f, low = -1e30f, px, k, o;
    uint32_t i;
    *xs = *ys = 1.0f; *xo = *yo = 0.0f; *bars = 0;
    if (!b->count || s_sides) return;
    for (i = 0; i < b->count; i++)
        if (!isinf(b->vertices[i].rhw) && fabsf(b->vertices[i].rhw - 1.0f) > 1e-5f) { rt->frame3d = rt->scene = s_frame + 1; return; }
    px = (float)rt->w / 640.0f;
    for (i = 0; i < b->count; i++) {
        float x = b->vertices[i].x / px;
        if (x < lo) lo = x;
        if (x > hi) hi = x;
        if (b->vertices[i].y < top) top = b->vertices[i].y;
        if (b->vertices[i].y > low) low = b->vertices[i].y;
    }
    if (rt->wide) wide_place(rt, lo, hi, top / (float)rt->h, batch_tex(b), xs, xo, bars);
    if (*xs == 1.0f) {
        cs_edge_fit(lo, hi, 640.0f, (float)rt->tw / 640.0f, s_msaa, &k, &o);
        *xs = k; *xo = o;
    }
    *xo *= px;
    cs_edge_fit(top, low, (float)rt->h, (float)rt->th / (float)rt->h, s_msaa, ys, yo);
}
static int program_2d(const Nv2aProgramDraw *p, float *lo, float *hi, float *top, float *low)
{
    float in[NV2A_VSH_INPUTS][4];
    Nv2aVshOutput o;
    uint32_t nin = 0, k, v;
    *lo = 1e30f; *hi = -1e30f; *top = 1e30f; *low = -1e30f;
    for (k = 0; k < 16; k++) nin += (p->input_mask >> k) & 1u;
    if (!nin || !p->vertex_count) return 0;
    for (v = 0; v < p->vertex_count; v++) {
        uint32_t i = 0;
        if (v >= 3 && p->vertex_count > 4096) return 0;
        memset(in, 0, sizeof in);
        for (k = 0; k < 16; k++) if ((p->input_mask >> k) & 1u) memcpy(in[k], p->inputs[v * nin + i++], 16);
        if (!nv2a_vsh_run((const float (*)[4])in, &o)) return 0;
        if (o.pos[3] != 0.0f && fabsf(o.pos[3] - 1.0f) > 1e-5f) return 0;
        if (!v) s_2d_color = color8(o.d0[3]) << 24 | color8(o.d0[0]) << 16 | color8(o.d0[1]) << 8 | color8(o.d0[2]);
        if (o.pos[0] < *lo) *lo = o.pos[0];
        if (o.pos[0] > *hi) *hi = o.pos[0];
        if (o.pos[1] < *top) *top = o.pos[1];
        if (o.pos[1] > *low) *low = o.pos[1];
    }
    return 1;
}

static int ready(void);

static void trace(const char *what, const Nv2aSurface *s, const Nv2aBatch *b, uint32_t n)
{
    static uint32_t last = ~0u; static int k;
    const Nv2aRenderState *r = b->state;
    const Nv2aTexture *t = batch_tex(b);
    if (!s_trace || s_frame % 100 != 50) return;
    if (last != s_frame) { last = s_frame; k = 0; }
    if (k++ >= s_trace) return;
    LOG("f%u %s rt %08X %ux%u n %u tex %08X %ux%u fmt %02X | blend %u %X/%X z %u/%X/%u alpha %u/%X/%u cull %u/%X/%X zeta %08X mask %08X stencil %u\n", s_frame, what,
        s->color_va, s->width, s->height, n, t ? t->offset : 0, t ? t->width : 0, t ? t->height : 0, t ? t->color : 0, r->blend_enable, r->blend_src, r->blend_dst,
        r->depth_test_enable, r->depth_func, r->depth_write, r->alpha_test_enable, r->alpha_func, r->alpha_ref, r->cull_enable, r->cull_face, r->front_face, r->zeta_va, r->color_mask, r->stencil_enable);
}

static void vk_clear(const Nv2aSurface *s, const Nv2aRenderState *rs, uint32_t flags, uint32_t argb, uint32_t zst)
{
    Rt *rt;
    Ds *ds;
    float c[4];
    VkImageAspectFlags a = 0;
    if (!ready() || !(rt = get_rt(s))) return;
    ds = get_ds(s, rs->zeta_va);
    c[0] = (float)(argb >> 16 & 255) / 255.0f; c[1] = (float)(argb >> 8 & 255) / 255.0f; c[2] = (float)(argb & 255) / 255.0f; c[3] = (float)(argb >> 24) / 255.0f;
    if (ds && (flags & 1)) a |= VK_IMAGE_ASPECT_DEPTH_BIT;
    if (ds && (flags & 2)) a |= VK_IMAGE_ASPECT_STENCIL_BIT;
    targets(rt, ds);
    vkr_clear_targets(flags & 0xF0 ? 1u : 0u, c, a, (float)(zst >> 8) / 16777215.0f, zst & 0xFF, NULL);
    if (flags & 0xF0) rt->unresolved = rt->give = 1;
}

static void vk_draw(const Nv2aSurface *s, const Nv2aBatch *b)
{
    static VkrDraw d;
    const Nv2aRenderState *r = b->state;
    const uint32_t stride = sizeof(Nv2aVertex);
    uint32_t i, kept = 0;
    float xs, xo, ys, yo;
    int bars, rc = b->combiner && b->stages;
    Nv2aVertex *v;
    Rt *rt;
    Ds *ds;
    if (!ready() || b->count < 3 || !(rt = get_rt(s))) return;
    ds = get_ds(s, r->zeta_va);
    trace("cpu", s, b, b->count);
    memset(&d, 0, sizeof d);
    d.vs = rc ? s_vs_rc : s_vs;
    if (!bind_state(&d, s, b, rt, ds)) { st_nops++; return; }
    wide_2d(rt, b, &xs, &xo, &ys, &yo, &bars);
    if (!(v = (Nv2aVertex *)vkr_ring_alloc((VkDeviceSize)b->count * stride, 16, &d.vb[0], &d.vb_off[0]))) return;
    for (i = 0; i + 2 < b->count; i += 3) {
        const Nv2aVertex *q = &b->vertices[i];
        float area;
        int k;
        if (!(q[0].rhw > 0 && q[1].rhw > 0 && q[2].rhw > 0)) continue;
        area = (q[1].x - q[0].x) * (q[2].y - q[0].y) - (q[1].y - q[0].y) * (q[2].x - q[0].x);
        if (!(fabsf(area) > 0.0f) || !isfinite(area)) continue;
        if (s_cull_on && r->cull_enable) {
            int front = r->front_face == 0x901 ? area < 0.0f : area > 0.0f;     /* y grows downwards: positive is clockwise */
            if ((r->cull_face == 0x405 && !front) || (r->cull_face == 0x404 && front) || r->cull_face == 0x408) continue;
        }
        for (k = 0; k < 3; k++) {
            Nv2aVertex t = q[k];                    /* here, not in the ring: reading that back is very slow */
            if (isinf(t.rhw)) t.rhw = 1.0f;
            if (xs != 1.0f) t.x = t.x * xs + xo;
            if (ys != 1.0f) t.y = t.y * ys + yo;
            v[kept++] = t;
        }
    }
    if (!kept) return;
    d.key.nbind = 1; d.key.stride[0] = stride;
    attr(&d, "ATTR0", VK_FORMAT_R32G32B32A32_SFLOAT, 0);
    attr(&d, "ATTR1", VK_FORMAT_R8G8B8A8_UNORM, 16);
    if (rc) {
        attr(&d, "ATTR2", VK_FORMAT_R32G32B32A32_SFLOAT, 28);
        attr(&d, "ATTR3", VK_FORMAT_R32G32B32A32_SFLOAT, 44);
        attr(&d, "ATTR4", VK_FORMAT_R32G32B32A32_SFLOAT, 60);
        attr(&d, "ATTR5", VK_FORMAT_R32G32B32A32_SFLOAT, 76);
        attr(&d, "ATTR6", VK_FORMAT_R32G32B32A32_SFLOAT, 92);
        attr(&d, "ATTR7", VK_FORMAT_R32_SFLOAT, 108);
    } else attr(&d, "ATTR2", VK_FORMAT_R32G32_SFLOAT, 20);
    vkr_draw(&d, kept, 0);
    rt->unresolved = rt->give = 1;
    st_draws++; st_tris += kept / 3;
    if (bars) wide_sides(rt, s, b, b->vertices[0].diffuse);
}

static int vk_draw_program(const Nv2aSurface *s, const Nv2aBatch *b, const Nv2aProgramDraw *p)
{
    static VkrDraw d;
    static float last_c[192][4]; static Ring cr;
    static GvCb last_g; static Ring gr;
    static const char *const sem[16] = { "ATTR0", "ATTR1", "ATTR2", "ATTR3", "ATTR4", "ATTR5", "ATTR6", "ATTR7", "ATTR8", "ATTR9", "ATTR10", "ATTR11", "ATTR12", "ATTR13", "ATTR14", "ATTR15" };
    const Nv2aRenderState *r = b->state;
    uint32_t nin = 0, k;
    uint64_t key;
    GvCb g;
    Rt *rt;
    Ds *ds;
    void *m;
    int bars = 0;
    float xs = 1.0f, xo = 0.0f, ys = 1.0f, yo = 0.0f;

    if (!ready() || !b->combiner || !b->stages) return 0;
    for (k = 0; k < 16; k++) nin += (p->input_mask >> k) & 1u;
    if (!nin || !p->index_count || !p->vertex_count) return 0;
    if (r->cull_enable && r->cull_face == 0x408) return 1;
    memset(&d, 0, sizeof d);
    if (!(d.vs = gv_shader(p, &key))) return 0;
    if (!(rt = get_rt(s))) return 1;
    trace("gpu", s, b, p->index_count);
    {                                                /* 2D: widescreen keeps its shape (wide_place), full pictures reach the edge */
        float lo, hi, top, low, ax = (float)(s->aa_sx ? s->aa_sx : 1), ay = (float)(s->aa_sy ? s->aa_sy : 1);
        if (program_2d(p, &lo, &hi, &top, &low)) {
            if (rt->wide) wide_place(rt, lo, hi, top * ay / (float)rt->h, batch_tex(b), &xs, &xo, &bars);
            if (xs == 1.0f) cs_edge_fit(lo, hi, (float)rt->w / ax, (float)rt->tw * ax / (float)rt->w, s_msaa, &xs, &xo);
            cs_edge_fit(top, low, (float)rt->h / ay, (float)rt->th * ay / (float)rt->h, s_msaa, &ys, &yo);
        }
        else rt->frame3d = rt->scene = s_frame + 1;
    }
    ds = get_ds(s, r->zeta_va);
    if (!bind_state(&d, s, b, rt, ds)) { st_nops++; return 1; }
    memset(&g, 0, sizeof g);
    g.in_n = nin;
    g.aa[0] = (float)(s->aa_sx ? s->aa_sx : 1); g.aa[1] = (float)(s->aa_sy ? s->aa_sy : 1);
    g.fog_en = p->fog_enable; g.fog_mode = p->fog_mode; g.fog_p[0] = p->fog_param[0]; g.fog_p[1] = p->fog_param[1];
    g.wx[0] = xs; g.wx[1] = xo; g.wpad[0] = ys; g.wpad[1] = yo;
    if (!constants(&cr, last_c, p->constants, sizeof last_c) || !constants(&gr, &last_g, &g, sizeof g)) return 0;
    put_cb(&d, VKD_STAGE_VS, 2, &cr, sizeof last_c);
    put_cb(&d, VKD_STAGE_VS, 3, &gr, sizeof g);
    if (!(m = vkr_ring_alloc((VkDeviceSize)p->vertex_count * nin * 16u, 16, &d.vb[0], &d.vb_off[0]))) return 0;
    memcpy(m, p->inputs, (size_t)p->vertex_count * nin * 16u);
    if (p->vertex_count <= 65535) {
        uint16_t *q = (uint16_t *)vkr_ring_alloc((VkDeviceSize)p->index_count * 2u, 16, &d.ib, &d.ib_off);
        if (!q) return 0;
        for (k = 0; k < p->index_count; k++) q[k] = (uint16_t)p->indices[k];
        d.ib_type = VK_INDEX_TYPE_UINT16;
    } else {
        if (!(m = vkr_ring_alloc((VkDeviceSize)p->index_count * 4u, 16, &d.ib, &d.ib_off))) return 0;
        memcpy(m, p->indices, (size_t)p->index_count * 4u);
        d.ib_type = VK_INDEX_TYPE_UINT32;
    }
    d.key.nbind = 1; d.key.stride[0] = nin * 16u;
    for (k = 0; k < nin; k++) attr(&d, sem[k], VK_FORMAT_R32G32B32A32_SFLOAT, k * 16u);
    if (s_cull_on && r->cull_enable) d.key.cull = r->cull_face == 0x404 ? VK_CULL_MODE_FRONT_BIT : r->cull_face == 0x405 ? VK_CULL_MODE_BACK_BIT : 0;
    d.key.front_ccw = r->front_face == 0x901;
    vkr_draw_indexed(&d, p->index_count, 0, 0);
    rt->unresolved = rt->give = 1;
    if (r->depth_test_enable) s_play_n++;
    st_draws++; st_gv++; st_tris += p->index_count / 3;
    if (bars) wide_sides(rt, s, b, s_2d_color);
    return 1;
}

static void vk_flip(void)
{
    static double last;
    double now = cs_now_ms();
    if (!s_inited || s_failed) return;
    s_frame++; st_flips++; cs_frames_shown++;
    if (s_frame == 30) cs_overlay_start();
    s_play = s_play_n > 40; s_play_n = 0;
    if (s_log && now - last >= 2000.0) {
        LOG("frame %u: %.0f a second, per frame %u draws (%u by vertex program), %u triangles; %u textures and %u shaders made, %u draws left out, GPU %.1f ms; waited %.1f ms for the card, %.1f for a window image, %.1f to show it\n", s_frame,
            st_flips * 1000.0 / (now - last), st_draws / st_flips, st_gv / st_flips, st_tris / st_flips, st_decodes, st_shaders, st_nops, vkr_gpu_ms(),
            st_gpuwait / st_flips, st_acquire / st_flips, st_show / st_flips);
        st_gpuwait = st_acquire = st_show = 0;
        st_flips = st_draws = st_gv = st_tris = st_decodes = st_shaders = st_nops = 0;
        last = now;
    }
}
unsigned cs_vk_frames(void) { return s_frame; }

/* ---- settings ---- */
void cs_vk_settings_changed(void) { InterlockedExchange(&s_dirty, 1); }

static void settings_apply(int first)
{
    int scale = CS_SET_SCALE_X2[cs_settings_index(CS_SET_SCALE_X2, CS_SET_SCALES, g_cs_settings.scale_x2)];
    int msaa, aniso = g_cs_settings.aniso < 1 ? 1 : g_cs_settings.aniso > 16 ? 16 : g_cs_settings.aniso, light = g_cs_settings.light != 0, i;
    float wide = cs_wide_factor();
    VkSampleCountFlags have = vkr.props.limits.framebufferColorSampleCounts & vkr.props.limits.framebufferDepthSampleCounts & vkr.props.limits.framebufferStencilSampleCounts;
    for (msaa = g_cs_settings.msaa > 8 ? 8 : g_cs_settings.msaa; msaa > 1 && !(have & (VkSampleCountFlags)msaa); msaa >>= 1) { }
    if (msaa < 1) msaa = 1;
    if (scale != s_scale_x2 || msaa != s_msaa || wide != s_wide_k || light != s_light) {
        for (i = 0; i < MAX_RT; i++) if (s_rt[i].tex) rt_release(&s_rt[i]);
        for (i = 0; i < MAX_DS; i++) { vkr_image_release(s_ds[i].im); memset(&s_ds[i], 0, sizeof s_ds[i]); }
        s_scale_x2 = scale; s_msaa = msaa; s_wide_k = wide; s_light = light;
    }
    if (aniso != s_aniso) { memset(s_smp, 0, sizeof s_smp); s_aniso = aniso; }      /* the core keeps the old ones, by what they are */
    if ((g_cs_settings.hires != 0) != s_hires) {            /* every texture again, with or without its replacement */
        for (i = 0; i < MAX_TEX; i++) if (s_tx[i].im) tex_drop(&s_tx[i]);
        s_hires = g_cs_settings.hires != 0;
        if (!s_hires) cs_pack_drop();
    }
    vkp_set_vsync(g_cs_settings.vsync);
    if (first || s_log)
        LOG("render scale %d%sx (%ux%u%s), msaa %d%s, anisotropy %d\n", s_scale_x2 / 2, s_scale_x2 & 1 ? ".5" : "", scaled(640), scaled(480), s_light ? ", lighter" : "", s_msaa,
            msaa != g_cs_settings.msaa ? " (the most this card has)" : "", s_aniso);
}

/* ---- the window: the picture, the movie overlay, the menus ---- */
static VkrImage *s_lut;                          /* the next quad goes through this curve (cs_gpu_gamma) */
static void quad(VkrImage *im, float x, float y, float w, float h, float W, float H, int blend)     /* blend: 0 solid, 1 by alpha, 2 alpha multiplied in, 3 black */
{
    static VkrDraw d;
    struct { float dst[4], opt[4]; } c;
    Ring r;
    void *p;
    memset(&d, 0, sizeof d); memset(&c, 0, sizeof c);
    d.vs = s_vs_quad; d.ps = s_ps_quad;
    c.dst[0] = x / W * 2 - 1; c.dst[1] = 1 - y / H * 2; c.dst[2] = (x + w) / W * 2 - 1; c.dst[3] = 1 - (y + h) / H * 2;
    c.opt[0] = blend == 0 || blend == 3 ? 1.0f : 0.0f; c.opt[1] = blend == 3 ? 0.0f : 1.0f;
    c.opt[2] = s_lut ? 1.0f : 0.0f;
    if (!(p = vkr_ring_alloc(sizeof c, 16, &r.buf, &r.off))) return;
    memcpy(p, &c, sizeof c);
    put_cb(&d, VKD_STAGE_VS, 0, &r, sizeof c); put_cb(&d, VKD_STAGE_PS, 0, &r, sizeof c);
    d.srv[VKD_STAGE_PS][0] = im->view; d.srv[VKD_STAGE_PS][1] = (s_lut ? s_lut : s_white)->view;
    d.smp[VKD_STAGE_PS][0] = sampler(0, 3, 3, 0);
    d.key.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    d.key.blend[0].colorWriteMask = 15;
    if (blend == 1 || blend == 2) {
        d.key.blend[0].blendEnable = VK_TRUE;
        d.key.blend[0].srcColorBlendFactor = blend == 2 ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_SRC_ALPHA;
        d.key.blend[0].dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        d.key.blend[0].srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; d.key.blend[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    }
    d.viewport.width = W; d.viewport.height = H; d.viewport.maxDepth = 1.0f;
    vkr_draw(&d, 4, 0);
}

#ifdef __ANDROID__
#define LAYERS 72          /* the touch controls, let go and pressed (port/src/touch.c) */
#else
#define LAYERS 16
#endif
/* the menus' pictures, kept on the card until they change */
static VkrImage *layer_image(const VkrLayer *l)
{
    static struct { uint32_t id, version, used; VkrImage *im; } tab[LAYERS];
    int i, k = 0;
    for (i = 0; i < LAYERS; i++) {
        if (tab[i].im && tab[i].id == l->id && tab[i].im->w == l->w && tab[i].im->h == l->h) { k = i; goto have; }
        if (!tab[i].im) k = i; else if (tab[k].im && tab[i].used < tab[k].used) k = i;
    }
    vkr_image_release(tab[k].im);
    if (!(tab[k].im = vkr_image_create(l->w, l->h, 1, 1, VK_FORMAT_B8G8R8A8_UNORM, VKR_IMG_SAMPLED, 1))) return NULL;
    tab[k].id = l->id; tab[k].version = l->version - 1;
have:
    if (tab[k].version != l->version) { vkr_image_upload(tab[k].im, 0, 0, 0, 0, l->w, l->h, l->px, l->w * 4); tab[k].version = l->version; }
    tab[k].used = s_frame;
    return tab[k].im;
}

/* The game's exposure picture (cs_gpu_give_back), a frame or two late rather than waited for. */
static void give_back(void)
{
    static struct { VkrReadback rb; uint32_t va, pitch, w, h; int out; } q[3];
    static unsigned next;
    unsigned k;
    int i;
    for (k = 0; k < 3; k++) {                   /* the oldest first */
        const uint8_t *p;
        i = (int)((next + k) % 3);
        if (!q[i].out || !(p = vkr_readback_map(&q[i].rb, 1))) continue;
        cs_gpu_give_back(q[i].va, q[i].pitch, q[i].w, q[i].h, p, q[i].rb.pitch, q[i].rb.w, q[i].rb.h, 2);
        q[i].out = 0;
    }
    for (i = 0; i < MAX_RT; i++) {
        Rt *r = &s_rt[i];
        k = next % 3;
        if (!r->tex || r->bpp != 1 || !r->give || q[k].out) continue;
        if (q[k].rb.size < (VkDeviceSize)r->tw * r->th * 4u) {
            vkr_readback_free(&q[k].rb);
            if (!vkr_readback_alloc(&q[k].rb, (VkDeviceSize)r->tw * r->th * 4u)) return;
        }
        rt_resolve(r);
        vkr_readback_image(&q[k].rb, r->tex, 0, 0, 0, 0, r->tw, r->th);
        q[k].va = r->raw; q[k].pitch = r->pitch; q[k].w = r->w; q[k].h = r->h; q[k].out = 1;
        r->give = 0; next++;
    }
}
/* The curve as a picture of 256 pixels, or NULL. */
static VkrImage *gamma_lut(void)
{
    static VkrImage *im;
    static uint8_t last[256][4];
    uint8_t t[256][4];
    if (!cs_gpu_gamma(t)) return NULL;
    if (!im) { if (!(im = vkr_image_create(256, 1, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, VKR_IMG_SAMPLED, 1))) return NULL; memset(last, 0, sizeof last); }
    if (memcmp(last, t, sizeof t)) { memcpy(last, t, sizeof t); vkr_image_upload(im, 0, 0, 0, 0, 256, 1, t, 256 * 4); }
    return im;
}

/* Where the picture goes in a window of W x H; with Stretch, all of it. Then the part that is the game: a menu picture
 * cs_wide_art.c does not know is 4:3 in the middle of a wide one, and the border (cs_borders.h) covers the rest; beside a film black goes on. */
static void picture_rect(const Rt *rt, float W, float H, float *x, float *y, float *w, float *h)
{
    float fw = rt ? (float)rt->tw : 480.0f * cs_wide_aspect(), fh = rt ? (float)rt->th : 480.0f;
    if (fw < fh * 1.3f) fh *= 0.5f; /* a match's first frame can show the scene at the Xbox's double height */
    if (g_cs_settings.stretch) { *x = *y = 0; *w = W; *h = H; }
    else if (W * fh > H * fw) { *h = H; *w = floorf(H * fw / fh + 0.5f); *x = floorf((W - *w) * 0.5f); *y = 0; }
    else { *w = W; *h = floorf(W * fh / fw + 0.5f); *x = 0; *y = floorf((H - *h) * 0.5f); }
}
static int border(const Rt *rt, int movie, float W, float H, CsBorderPiece *p, unsigned *version)
{
    float x, y, w, h;
    picture_rect(rt, W, H, &x, &y, &w, &h);
    if (!movie && rt && rt->wide && rt->plain && rt->plain + 2 >= s_frame && s_wide_k > 1.0f && !g_cs_settings.stretch) {
        w = floorf(w / s_wide_k + 0.5f);
        x = floorf((W - w) * 0.5f);
    }
    return cs_border_pieces((int)W, (int)H, (int)x, (int)y, (int)w, (int)h, p, version);
}

static void present_frame(uint32_t fb_va)
{
    static const float black[4] = { 0, 0, 0, 1 };
    static uint32_t *ov; static VkrImage *ov_im;
    static uint64_t sent[2];
    const uint32_t key = 0x00010203u;
    VkrImage *out, *lim[LAYERS], *lut = NULL;
    VkrLayer l[LAYERS];
    Rt *rt = NULL;
    float x, y, w, h, W, H;
    static int win_w, win_h;                    /* the window's picture, the last time */
    CsBorderPiece piece[CS_BORDER_PIECES];
    VkrImage *pim[CS_BORDER_PIECES] = { NULL };
    unsigned pver = 0;
    int i, n, movie = 0, pieces = 0;
    double t0;

    for (i = 0; i < MAX_RT; i++) if (s_rt[i].tex && s_rt[i].va == PHYS(fb_va) && (!rt || s_rt[i].w == 640)) rt = &s_rt[i];
    if (!ov) ov = (uint32_t *)malloc(640u * 480u * 4u);
    if (ov && fb_va != ~0u) {   /* the movies: drawn pixels opaque, the rest clear */
        uint32_t k;
        for (k = 0; k < 640u * 480u; k++) ov[k] = key;
        if ((movie = xbox_FramebufferComposeOverlay(ov)) != 0) {
            for (k = 0; k < 640u * 480u; k++) ov[k] = ov[k] == key ? 0u : ov[k] | 0xFF000000u;
            {
                int fw = 640, fh = 480;
                const uint32_t *film = (!rt || rt->wide) && !g_cs_settings.stretch ? cs_wide_film(ov, s_wide_k, &fw, &fh) : NULL;
                if (film) movie = 2; else { film = ov; fw = 640; fh = 480; movie = 1; }        /* 2: over all of a wide picture */
                if (ov_im && (ov_im->w != (uint32_t)fw || ov_im->h != (uint32_t)fh)) { vkr_image_release(ov_im); ov_im = NULL; }
                if (!ov_im) ov_im = vkr_image_create((uint32_t)fw, (uint32_t)fh, 1, 1, VK_FORMAT_B8G8R8A8_UNORM, VKR_IMG_SAMPLED, 1);
                if (ov_im) vkr_image_upload(ov_im, 0, 0, 0, 0, (uint32_t)fw, (uint32_t)fh, film, (uint32_t)fw * 4); else movie = 0;
            }
        } else cs_wide_film(NULL, 1.0f, NULL, NULL);
    }
    if (rt && rt->wide && movie) { targets(rt, NULL); wide_bars(rt, 2); rt->unresolved = 1; }     /* the credits play over a menu */
    if (rt) { rt_resolve(rt); give_back(); lut = gamma_lut(); }
    /* and the menus: before vkp_begin, which sends the frame to the card */
    n = vkr_host_layers(l, LAYERS);
    for (i = 0; i < n; i++) lim[i] = layer_image(&l[i]);
    vkr_host_layers_done();
    if (!win_w) vkr_window_size(&win_w, &win_h);
    if (fb_va != ~0u) pieces = border(rt, movie, (float)win_w, (float)win_h, piece, &pver);
    for (i = 0; i < pieces; i++) {
        VkrLayer b = { 0 };
        b.id = 0xB0DE0000u + (uint32_t)i; b.version = pver; b.w = (uint32_t)piece[i].w; b.h = (uint32_t)piece[i].h; b.px = piece[i].px;
        pim[i] = layer_image(&b);
    }
    t0 = cs_now_ms();
    out = vkp_begin();
    st_acquire += cs_now_ms() - t0;
    if (out) {
        W = (float)out->w; H = (float)out->h;
        vkr_set_targets(&out, NULL, 1, NULL, VK_NULL_HANDLE);
        vkr_clear_targets(1, black, 0, 0, 0, NULL);
        picture_rect(rt, W, H, &x, &y, &w, &h);
        if (rt) { s_lut = lut; quad(rt->tex, x, y, w, h, W, H, 0); s_lut = NULL; }
        else quad(s_white, 0, 0, W, H, W, H, 3);         /* the clear alone would need another way to write to a window */
        if (movie) {
            float mw = movie != 2 && (!rt || rt->wide) && !g_cs_settings.stretch ? w / s_wide_k : w;     /* 4:3 in the middle of a wide picture */
            quad(ov_im, x + (w - mw) * 0.5f, y, mw, h, W, H, 1);
        }
        if (win_w == (int)out->w && win_h == (int)out->h)           /* made for the window as it is */
            for (i = 0; i < pieces; i++) if (pim[i]) quad(pim[i], (float)piece[i].x, (float)piece[i].y, (float)piece[i].w, (float)piece[i].h, W, H, 0);
        win_w = (int)out->w; win_h = (int)out->h;
        for (i = 0; i < n; i++) if (lim[i]) quad(lim[i], (float)l[i].x, (float)l[i].y, (float)l[i].w, (float)l[i].h, W, H, l[i].opaque ? 0 : 2);
        t0 = cs_now_ms();
        vkp_end();
        st_show += cs_now_ms() - t0;
#ifdef _WIN32
        if (s_frame > 10) cs_render_shown();
#endif
    } else vkr_submit();
    vkr_stats_frame();
    /* at most two frames wait for the card */
    t0 = cs_now_ms();
    if (sent[s_frame & 1]) vkr_wait(sent[s_frame & 1]);
    st_gpuwait += cs_now_ms() - t0;
    sent[s_frame & 1] = vkr_serial() - 1;
    cs_diag_frame();
}

/* The menus' windows alone, before the game runs (the first start's page, port/src/firstrun_posix.c). */
void cs_vk_present_page(void) { present_frame(~0u); s_frame++; }

/* ---- the frame rate (as in cs_d3d11.c) ---- */
static volatile LONG s_rate_max = 60;
static void rate_max_update(void)
{
    static double last = -1e9;
    static int last_hz = -1;
    double t = cs_now_ms();
    int hz, vrr, top;
    HMONITOR mon;
    DEVMODEA dm; MONITORINFOEXA mi;
    if (t - last < 2000.0) return;
    last = t;
    mon = MonitorFromWindow((HWND)xbox_FramebufferWindowHwnd(), MONITOR_DEFAULTTONEAREST);
    memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
    memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    hz = mon && GetMonitorInfoA(mon, (MONITORINFO *)&mi) && EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) ? (int)dm.dmDisplayFrequency : 0;
    if (hz == last_hz) return;
    last_hz = hz;
    top = cs_settings_rate_max(mon, &hz, &vrr);
    InterlockedExchange(&s_rate_max, top);
    fprintf(stderr, "[CS-SET] frame rate top %d (monitor %d Hz, adaptive sync %s)\n", top, hz, vrr ? "yes" : "no");
}
int cs_vk_rate_max(void) { return (int)s_rate_max; }
int cs_vk_pace_hz(void)
{
    int hz = cs_settings_rate_effective(g_cs_settings.frame_rate, (int)s_rate_max);
    return cs_launch_xbox_live_match() ? 30 : hz;
}
static void frame_cap(void)
{
    static double next;
    double now = cs_now_ms(), period;
    static int uncapped = -1;
    int hz;
    if (uncapped < 0) uncapped = getenv("CS_UNCAPPED") != NULL;     /* tests: as fast as it goes */
    rate_max_update();
    hz = cs_vk_pace_hz();
    if (hz <= 0 || uncapped) { next = 0; return; }
    period = 1000.0 / hz;
    if (next == 0 || now - next > period * 2) next = now;
    next += period;
    for (;;) {
        double left = next - cs_now_ms();
        if (left <= 0) break;
#ifdef _WIN32
        if (left >= 2) Sleep((DWORD)(left - 1)); else YieldProcessor();
#else
        {   struct timespec ts;                                    /* sleeps are exact here: no core is kept busy */
            ts.tv_sec = 0; ts.tv_nsec = (long)(left * 1e6);
            nanosleep(&ts, NULL); }
#endif
    }
}

static void window_present(uint32_t fb_va, uint32_t pitch)
{
    (void)pitch;
    if (!s_inited || s_failed) return;
    present_frame(fb_va);
    cs_settings_watch();
    cs_voice_frame();
    if (InterlockedExchange(&s_dirty, 0)) settings_apply(0);
    frame_cap();
}

/* ---- start ---- */
static int setup(void)
{
    static const uint32_t white = 0xFFFFFFFFu;
    s_zfmt = vkr.has_d24s8 ? VK_FORMAT_D24_UNORM_S8_UINT : VK_FORMAT_D32_SFLOAT_S8_UINT;
    s_vs = vkr_shader_cached(k_vs, sizeof k_vs - 1, "vs", "main", VKD_STAGE_VS);
    s_ps = vkr_shader_cached(k_ps, sizeof k_ps - 1, "ps", "main", VKD_STAGE_PS);
    s_vs_rc = vkr_shader_cached(k_vs_rc, sizeof k_vs_rc - 1, "vs_rc", "main", VKD_STAGE_VS);
    s_vs_quad = vkr_shader_cached(k_vs_quad, sizeof k_vs_quad - 1, "vs_quad", "main", VKD_STAGE_VS);
    s_ps_quad = vkr_shader_cached(k_ps_quad, sizeof k_ps_quad - 1, "ps_quad", "main", VKD_STAGE_PS);
    s_white = vkr_image_create(1, 1, 1, 1, VK_FORMAT_B8G8R8A8_UNORM, VKR_IMG_SAMPLED, 1);
    if (!s_vs || !s_ps || !s_vs_rc || !s_vs_quad || !s_ps_quad || !s_white) return 0;
    vkr_image_upload(s_white, 0, 0, 0, 0, 1, 1, &white, 4);
    LOG("back end up on '%s'\n", vkr_device_name());
    return 1;
}
static int ready(void)                          /* on the thread that draws, which the core wants to be one */
{
    if (s_failed) return 0;
    if (!s_inited) {
        const char *e;
        s_inited = 1;
        s_log = getenv("RECOMP_CS_VK_LOG") != NULL;
        s_trace = (e = getenv("RECOMP_CS_TRACE")) ? atoi(e) : 0;
        s_cull_on = !((e = getenv("RECOMP_CS_CULL")) && e[0] == '0');
        s_zbias = !((e = getenv("RECOMP_CS_ZBIAS")) && e[0] == '0');
        settings_apply(1);
        vkr_pipes_prewarm(NULL);
    }
    return 1;
}

int cs_vk_init(void)
{
    static const Nv2aBackend be = { vk_clear, vk_draw, vk_flip };
    uint32_t n = 0;
    vkr_desktop_instance_exts(&n);
    if (n) vkr_want_window();
    if (!vkr_init() || !setup()) { LOG("not usable here\n"); return 0; }
#ifdef _WIN32
    if (vkr.has_window && !cs_vk_win_shows()) { LOG("this card cannot show pictures in a window\n"); return 0; }
#endif
    xbox_FramebufferSetPresenter(window_present);
    nv2a_backend_register(&be);
    nv2a_backend_register_program(vk_draw_program);
    return 1;
}

#ifdef CS_TEST_BOT
const Nv2aBackend *cs_vk_twin(Nv2aProgramDrawFn *prog, void (**present)(uint32_t, uint32_t))
{
    static const Nv2aBackend be = { vk_clear, vk_draw, vk_flip };
    *prog = vk_draw_program; *present = window_present;
    return &be;
}
uint32_t *cs_vk_grab(uint32_t fb_va, unsigned *w, unsigned *h)
{
    static VkrReadback rb;
    Rt *rt = NULL;
    const uint8_t *p;
    uint32_t *px;
    unsigned i, y;
    for (i = 0; i < MAX_RT; i++) if (s_rt[i].tex && s_rt[i].va == PHYS(fb_va) && (!rt || s_rt[i].w == 640)) rt = &s_rt[i];
    if (!rt) return NULL;
    rt_resolve(rt);
    if (rb.size < (VkDeviceSize)(rt->tw + 256) * rt->th * 4u && !vkr_readback_alloc(&rb, (VkDeviceSize)(rt->tw + 256) * rt->th * 4u)) return NULL;
    vkr_readback_image(&rb, rt->tex, 0, 0, 0, 0, rt->tw, rt->th);
    if (!(p = vkr_readback_map(&rb, 0)) || !(px = (uint32_t *)malloc((size_t)rt->tw * rt->th * 4u))) return NULL;
    for (y = 0; y < rt->th; y++) {              /* the target's bytes are R, G, B, A */
        const uint32_t *s = (const uint32_t *)(p + (size_t)y * rb.pitch);
        for (i = 0; i < rt->tw; i++) px[(size_t)y * rt->tw + i] = (s[i] & 0xFF00FF00u) | (s[i] >> 16 & 0xFFu) | (s[i] & 0xFFu) << 16;
    }
    *w = rt->tw; *h = rt->th;
    return px;
}
#endif

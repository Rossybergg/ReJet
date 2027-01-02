/* Texture data conversion, Xbox to host (see tex.c): format table, DXT decoding with colour
 * bleed, (un)swizzling and content hashes. Pure functions on memory, so tests/ can check them. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <stdint.h>

typedef struct FormatInfo {
    D3DFORMAT host;
    unsigned bpp;     /* bits per pixel (DXT: per pixel of a 4x4 block) */
    int linear, dxt;
    int expand_al8;   /* AL8: one byte is both luminance and alpha */
    D3DFORMAT widen;  /* the Xbox's 16-bit format, when the host's is 32-bit (expand_texel); else 0 */
    D3DFORMAT host_dxt; /* the DXT kind (DXT1/3/5), kept when decoding */
    int decode;       /* DXT with transparency: decoded to A8R8G8B8 with colour bled into transparent texels */
} FormatInfo;

/* Host format for an Xbox format; 0 if unsupported. */
int format_info(uint32_t f, FormatInfo *fi);
/* One texel of a 16- or 8-bit format as A8R8G8B8. */
DWORD expand_texel(D3DFORMAT f, unsigned v);
/* Bytes in one level (one slice) of w x h. */
unsigned level_bytes(const FormatInfo *fi, unsigned w, unsigned h);
/* Offset in texels of (x, y) in a swizzled w x h surface, and of (x, y, z) in a swizzled volume. */
unsigned swizzle(unsigned x, unsigned y, unsigned w, unsigned h);
unsigned swizzle3(unsigned x, unsigned y, unsigned z, unsigned w, unsigned h, unsigned d);
/* Decode DXT1/3/5 (fi->host_dxt) to A8R8G8B8. */
void dxt_decode(const FormatInfo *fi, const unsigned char *src, unsigned w, unsigned h, DWORD *dst);
/* Give transparent texels (alpha 0) the average colour of their opaque neighbours (4 passes,
 * wrapping); alpha is unchanged. */
void bleed_colour(DWORD *px, unsigned w, unsigned h);
/* Does a DXT texture have transparent texels (on level 0)? */
int dxt_has_transparency(const FormatInfo *fi, const unsigned char *src, unsigned w, unsigned h);
/* The texture's name for HD replacements (hdtex): never change it, or packs stop matching. */
unsigned long long sample_hash(const unsigned char *p, unsigned bytes);
/* The per-frame change check (32-bit arithmetic; REJET_TEXFULL=1 reads every word). */
unsigned long long quick_hash(const unsigned char *p, unsigned bytes);
/* Between whole checks: a glance at a few words, and when the whole check is due. */
#define LIGHT_WORDS 16
#define CHECK_EVERY 8 /* frames */
#define CHECKS_NEW 60 /* a new texture is checked whole this many times first */
unsigned light_hash(const unsigned char *p, unsigned bytes);
int whole_check_due(unsigned long frame, unsigned slot, unsigned same, int written, int seen_last_frame);
/* Write a render target's host pixels (32-bit, src_pitch_px per row) in Xbox format f (linear
 * R5G6B5, A8R8G8B8 or X8R8G8B8) with the game's pitch; 0 for any other format. 16-bit colour keeps
 * each channel's top bits, as the Xbox does. */
int pack_rt_pixels(uint32_t f, const DWORD *src, unsigned src_pitch_px, unsigned w, unsigned h, unsigned char *dst,
                   unsigned dst_pitch);

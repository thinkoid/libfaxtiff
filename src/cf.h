/* -*- mode: c; -*- */

#ifndef CF_H
#define CF_H

#include <stddef.h>
#include <stdint.h>

/*
 * Internal header for the standalone CCITT codec.
 *
 * cf_variant_t and fill-order values are defined in the public header
 * <ccittfax/ccittfax.h>.  Legacy short names are aliased here so that
 * the internal codec sources (cf.c, fax3.c) need no changes.
 */

#include <faxtiff/faxtiff.h>

/* ------------------------------------------------------------------ */
/* Internal aliases for faxtiff_variant_t enumerators                 */
/* ------------------------------------------------------------------ */

#define CF_G3_1D  FAXTIFF_VARIANT_G3_1D
#define CF_G3_2D  FAXTIFF_VARIANT_G3_2D
#define CF_G4     FAXTIFF_VARIANT_G4
#define CF_RLE    FAXTIFF_VARIANT_RLE
#define CF_RLEW   FAXTIFF_VARIANT_RLEW

/* Internal aliases so src/ code can keep using cf_variant_t / cf_fill_t */
typedef faxtiff_variant_t  cf_variant_t;
typedef faxtiff_fill_t     cf_fill_t;

#define CF_FILL_MSB2LSB  FAXTIFF_FILL_MSB2LSB
#define CF_FILL_LSB2MSB  FAXTIFF_FILL_LSB2MSB

/* ------------------------------------------------------------------ */
/* Mode flags (bitfield) — internal use only                           */
/* ------------------------------------------------------------------ */

#define CF_MODE_NORTC     0x0001 /* G3: omit RTC at end of data */
#define CF_MODE_NOEOL     0x0002 /* G3: no EOL code at end of row */
#define CF_MODE_BYTEALIGN 0x0004 /* G3: byte-align each row */
#define CF_MODE_WORDALIGN 0x0008 /* G3: word-align each row */
#define CF_MODE_NOEOFB    0x0010 /* G4: omit EOFB at end of data */

/* ------------------------------------------------------------------ */
/* Error / warning callback                                             */
/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* Context                                                              */
/* ------------------------------------------------------------------ */

typedef struct cf_ctx_s cf_ctx_t;

/*
 * Allocate and initialise a codec context.
 *
 *   variant    - encoding variant (see above)
 *   width      - image width in pixels
 *   mode_flags - bitfield of CF_MODE_* flags
 *   fill_order - CF_FILL_MSB2LSB or CF_FILL_LSB2MSB
 *   maxk       - K factor for G3_2D (2 for <=200 lpi, 4 for >200 lpi;
 *                ignored for other variants; pass 2 if unsure)
 *
 * Returns NULL on allocation failure.
 * Diagnostics are written to stderr.
 */
cf_ctx_t *cf_init(
    cf_variant_t variant, uint32_t width, int mode_flags, int fill_order,
    int maxk);

void cf_free(cf_ctx_t *ctx);

/* ------------------------------------------------------------------ */
/* Decode                                                               */
/* ------------------------------------------------------------------ */

/*
 * Prepare context for decoding a new strip/page.
 * Must be called once before the first cfd_row() of each strip.
 *
 * src / srclen: compressed input buffer for the entire strip.
 *
 * Returns 0 on error.
 */
int cfd_begin(cf_ctx_t *ctx, const uint8_t *src, size_t srclen);

/*
 * Decode one row into dst (which must be at least ceil(width/8) bytes).
 *
 * Returns  1 on success.
 * Returns  0 at end of input data (clean stop).
 * Returns -1 on decoding error.
 */
int cfd_row(cf_ctx_t *ctx, uint8_t *dst, size_t dstlen);

/* ------------------------------------------------------------------ */
/* Encode                                                               */
/* ------------------------------------------------------------------ */

/*
 * Prepare context for encoding a new strip/page.
 * Must be called once before the first cfc_row().
 *
 * dst / dstlen: output buffer.  Must be large enough for the entire
 * encoded strip; a safe upper bound is 2 * ceil(width/8) * nrows bytes.
 *
 * Returns 0 on error.
 */
int cfc_begin(cf_ctx_t *ctx, uint8_t *dst, size_t dstlen);

/*
 * Encode one row from src (ceil(width/8) bytes of 1bpp packed pixels).
 *
 * Returns 1 on success, 0 on output buffer overflow, -1 on error.
 */
int cfc_row(cf_ctx_t *ctx, const uint8_t *src, size_t srclen);

/*
 * Finalise encoding (flush RTC / trailing bits).
 * After this call, cfc_bytes_written() gives the total
 * number of bytes written into the buffer passed to cfc_begin().
 *
 * Returns 1 on success, 0 on output buffer overflow.
 */
int cfc_end(cf_ctx_t *ctx);

/* Bytes written into the encode output buffer after cfc_end(). */
size_t cfc_bytes_written(const cf_ctx_t *ctx);

#endif /* CF_H */

#ifndef CF_H
#define CF_H

#include <stddef.h>
#include <stdint.h>

/*
 * Standalone CCITT T.4 / T.6 (Group 3 / Group 4) encoder and decoder.
 * Extracted from libtiff; TIFF dependencies removed.
 *
 * Supports:
 *   CF_G3_1D  - T.4 1-dimensional (Group 3, 1D)
 *   CF_G3_2D  - T.4 2-dimensional (Group 3, 2D, K factor)
 *   CF_G4     - T.6 (Group 4, no EOL)
 *   CF_RLE    - Modified Huffman RLE (byte-aligned rows)
 *   CF_RLEW   - Modified Huffman RLE (word-aligned rows)
 */

/* ------------------------------------------------------------------ */
/* Variant and options                                                  */
/* ------------------------------------------------------------------ */

typedef enum {
    CF_G3_1D = 0,
    CF_G3_2D,
    CF_G4,
    CF_RLE,
    CF_RLEW,
} cf_variant_t;

/* Mode flags (bitfield).  Defaults are 0 for each. */
#define CF_MODE_NORTC       0x0001  /* G3: omit RTC at end of data */
#define CF_MODE_NOEOL       0x0002  /* G3: no EOL code at end of row */
#define CF_MODE_BYTEALIGN   0x0004  /* G3: byte-align each row */
#define CF_MODE_WORDALIGN   0x0008  /* G3: word-align each row */

/* Fill order of the input/output byte stream. */
#define CF_FILL_MSB2LSB     1       /* most significant bit first (default) */
#define CF_FILL_LSB2MSB     2       /* least significant bit first */

/* ------------------------------------------------------------------ */
/* Error / warning callback                                             */
/* ------------------------------------------------------------------ */

typedef enum {
    CF_LOG_WARNING,
    CF_LOG_ERROR,
} cf_log_level_t;

/*
 * Optional diagnostic callback.  If NULL, diagnostics are suppressed.
 * userdata is whatever was passed to cf_init().
 */
typedef void (*cf_log_fn_t)(void *userdata, cf_log_level_t level,
                           const char *module, const char *msg);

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
 *   logfn      - diagnostic callback, may be NULL
 *   userdata   - passed through to logfn
 *
 * Returns NULL on allocation failure.
 */
cf_ctx_t *cf_init(cf_variant_t variant,
                                uint32_t width,
                                int mode_flags,
                                int fill_order,
                                int maxk,
                                cf_log_fn_t logfn,
                                void *userdata);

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
int cfd_begin(cf_ctx_t *ctx,
                           const uint8_t *src, size_t srclen);

/*
 * Decode one row into dst (which must be at least ceil(width/8) bytes).
 *
 * Returns  1 on success.
 * Returns  0 at end of input data (clean stop).
 * Returns -1 on decoding error.
 */
int cfd_row(cf_ctx_t *ctx,
                         uint8_t *dst, size_t dstlen);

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
int cfc_begin(cf_ctx_t *ctx,
                           uint8_t *dst, size_t dstlen);

/*
 * Encode one row from src (ceil(width/8) bytes of 1bpp packed pixels).
 *
 * Returns 1 on success, 0 on output buffer overflow, -1 on error.
 */
int cfc_row(cf_ctx_t *ctx,
                         const uint8_t *src, size_t srclen);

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

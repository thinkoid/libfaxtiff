#ifndef CCITTFAX_H
#define CCITTFAX_H

#include <stddef.h>
#include <stdint.h>

/*
 * Standalone CCITT T.4 / T.6 (Group 3 / Group 4) encoder and decoder.
 * Extracted from libtiff; TIFF dependencies removed.
 *
 * Supports:
 *   CCITT_G3_1D  - T.4 1-dimensional (Group 3, 1D)
 *   CCITT_G3_2D  - T.4 2-dimensional (Group 3, 2D, K factor)
 *   CCITT_G4     - T.6 (Group 4, no EOL)
 *   CCITT_RLE    - Modified Huffman RLE (byte-aligned rows)
 *   CCITT_RLEW   - Modified Huffman RLE (word-aligned rows)
 */

/* ------------------------------------------------------------------ */
/* Variant and options                                                  */
/* ------------------------------------------------------------------ */

typedef enum {
    CCITT_G3_1D = 0,
    CCITT_G3_2D,
    CCITT_G4,
    CCITT_RLE,
    CCITT_RLEW,
} CCITTVariant;

/* Mode flags (bitfield).  Defaults are 0 for each. */
#define CCITT_MODE_NORTC       0x0001  /* G3: omit RTC at end of data */
#define CCITT_MODE_NOEOL       0x0002  /* G3: no EOL code at end of row */
#define CCITT_MODE_BYTEALIGN   0x0004  /* G3: byte-align each row */
#define CCITT_MODE_WORDALIGN   0x0008  /* G3: word-align each row */

/* Fill order of the input/output byte stream. */
#define CCITT_FILL_MSB2LSB     1       /* most significant bit first (default) */
#define CCITT_FILL_LSB2MSB     2       /* least significant bit first */

/* ------------------------------------------------------------------ */
/* Error / warning callback                                             */
/* ------------------------------------------------------------------ */

typedef enum {
    CCITT_LOG_WARNING,
    CCITT_LOG_ERROR,
} CCITTLogLevel;

/*
 * Optional diagnostic callback.  If NULL, diagnostics are suppressed.
 * userdata is whatever was passed to ccitt_fax_init().
 */
typedef void (*CCITTLogFn)(void *userdata, CCITTLogLevel level,
                           const char *module, const char *msg);

/* ------------------------------------------------------------------ */
/* Context                                                              */
/* ------------------------------------------------------------------ */

typedef struct CCITTFaxContext_s CCITTFaxContext;

/*
 * Allocate and initialise a codec context.
 *
 *   variant    - encoding variant (see above)
 *   width      - image width in pixels
 *   mode_flags - bitfield of CCITT_MODE_* flags
 *   fill_order - CCITT_FILL_MSB2LSB or CCITT_FILL_LSB2MSB
 *   maxk       - K factor for G3_2D (2 for <=200 lpi, 4 for >200 lpi;
 *                ignored for other variants; pass 2 if unsure)
 *   logfn      - diagnostic callback, may be NULL
 *   userdata   - passed through to logfn
 *
 * Returns NULL on allocation failure.
 */
CCITTFaxContext *ccitt_fax_init(CCITTVariant variant,
                                uint32_t width,
                                int mode_flags,
                                int fill_order,
                                int maxk,
                                CCITTLogFn logfn,
                                void *userdata);

void ccitt_fax_free(CCITTFaxContext *ctx);

/* ------------------------------------------------------------------ */
/* Decode                                                               */
/* ------------------------------------------------------------------ */

/*
 * Prepare context for decoding a new strip/page.
 * Must be called once before the first ccitt_fax_decode_row() of each strip.
 *
 * src / srclen: compressed input buffer for the entire strip.
 *
 * Returns 0 on error.
 */
int ccitt_fax_decode_begin(CCITTFaxContext *ctx,
                           const uint8_t *src, size_t srclen);

/*
 * Decode one row into dst (which must be at least ceil(width/8) bytes).
 *
 * Returns  1 on success.
 * Returns  0 at end of input data (clean stop).
 * Returns -1 on decoding error.
 */
int ccitt_fax_decode_row(CCITTFaxContext *ctx,
                         uint8_t *dst, size_t dstlen);

/* ------------------------------------------------------------------ */
/* Encode                                                               */
/* ------------------------------------------------------------------ */

/*
 * Prepare context for encoding a new strip/page.
 * Must be called once before the first ccitt_fax_encode_row().
 *
 * dst / dstlen: output buffer.  Must be large enough for the entire
 * encoded strip; a safe upper bound is 2 * ceil(width/8) * nrows bytes.
 *
 * Returns 0 on error.
 */
int ccitt_fax_encode_begin(CCITTFaxContext *ctx,
                           uint8_t *dst, size_t dstlen);

/*
 * Encode one row from src (ceil(width/8) bytes of 1bpp packed pixels).
 *
 * Returns 1 on success, 0 on output buffer overflow, -1 on error.
 */
int ccitt_fax_encode_row(CCITTFaxContext *ctx,
                         const uint8_t *src, size_t srclen);

/*
 * Finalise encoding (flush RTC / trailing bits).
 * After this call, ccitt_fax_encode_bytes_written() gives the total
 * number of bytes written into the buffer passed to ccitt_fax_encode_begin().
 *
 * Returns 1 on success, 0 on output buffer overflow.
 */
int ccitt_fax_encode_end(CCITTFaxContext *ctx);

/* Bytes written into the encode output buffer after ccitt_fax_encode_end(). */
size_t ccitt_fax_encode_bytes_written(const CCITTFaxContext *ctx);

#endif /* CCITTFAX_H */

/* -*- mode: c; -*- */

#ifndef CCITTFAX_CCITTFAX_H
#define CCITTFAX_CCITTFAX_H

#include <ccittfax/defs.h>

#include <stddef.h>
#include <stdint.h>

/*
 * Encoding variant.
 *
 *   CCITTFAX_VARIANT_G3_1D  T.4 1-dimensional (Group 3, 1D)
 *   CCITTFAX_VARIANT_G3_2D  T.4 2-dimensional (Group 3, 2D)
 *   CCITTFAX_VARIANT_G4     T.6 (Group 4, MMR)
 */
typedef enum {
        CCITTFAX_VARIANT_G3_1D = 0,
        CCITTFAX_VARIANT_G3_2D,
        CCITTFAX_VARIANT_G4,
} ccittfax_variant_t;

/*
 * Fill order of the compressed bit stream.
 */
typedef enum {
        CCITTFAX_FILL_MSB2LSB = 1,    /* most-significant bit first (default) */
        CCITTFAX_FILL_LSB2MSB = 2,    /* least-significant bit first */
} ccittfax_fill_t;

/*
 * Encoding / decoding parameters.
 *
 *   variant     Encoding variant (required).
 *   columns     Image width in pixels (required, > 0).
 *   rows        Image height in rows (required, > 0).
 *   fill        Bit fill order of the compressed stream.
 *   maxk        K factor for CCITTFAX_VARIANT_G3_2D: 2 (<=200 lpi) or 4 (>200 lpi).
 *               Ignored for all other variants; pass 2 if unsure.
 *   end_of_line Emit / expect an EOL code before each row (G3 variants).
 *   end_of_block Emit / expect RTC (G3) or EOFB (G4) at end of data.
 */
struct ccittfax_params_t {
        ccittfax_variant_t  variant;
        int                columns;
        int                rows;
        ccittfax_fill_t     fill;
        int                maxk;
        int                end_of_line;
        int                end_of_block;
};

/*
 * Output buffer returned by ccittfax_encode() and ccittfax_decode().
 *
 *   buf   Heap-allocated data.  Caller must free(buf) then free() the struct.
 *   cap   Allocated byte capacity of buf.
 *   len   Number of meaningful bytes written into buf.
 *
 * For compressed output (ccittfax_encode), len is the byte count of the
 * encoded stream.
 * For decompressed output (ccittfax_decode), len is rows * ceil(columns / 8).
 */
struct ccittfax_buffer_t {
        char    *buf;
        size_t   cap;
        size_t   len;
};

/* Library version string. */
const char *ccittfax_version(void);

/*
 * Encode raw 1bpp pixel data.
 *
 *   src     Input buffer: rows x ceil(columns/8) bytes, MSB-first packed,
 *           one row immediately following the next, no padding between rows.
 *   params  Encoding parameters (non-null, columns > 0, rows > 0).
 *
 * Returns a newly allocated ccittfax_buffer_t on success, 0 on failure.
 * The caller owns the returned buffer; free with:
 *     free(buf->buf);
 *     free(buf);
 */
struct ccittfax_buffer_t *
ccittfax_encode(const char *src, const struct ccittfax_params_t *params);

/*
 * Decode a compressed CCITT stream.
 *
 *   src     Compressed input buffer.
 *   srclen  Byte length of src.
 *   params  Decoding parameters (non-null, columns > 0, rows > 0).
 *
 * Returns a newly allocated ccittfax_buffer_t on success, 0 on failure.
 * Same ownership and free convention as ccittfax_encode().
 */
struct ccittfax_buffer_t *
ccittfax_decode(const char *src, size_t srclen,
               const struct ccittfax_params_t *params);

#endif /* CCITTFAX_CCITTFAX_H */

/* -*- mode: c; -*- */

#ifndef CCITTFAX_CCITTFAX_H
#define CCITTFAX_CCITTFAX_H

#include <ccittfax/defs.h>

#include <stddef.h>
#include <stdint.h>

/*
 * Encoding variant.
 *
 *   CF_VARIANT_G3_1D  T.4 1-dimensional (Group 3, 1D)
 *   CF_VARIANT_G3_2D  T.4 2-dimensional (Group 3, 2D)
 *   CF_VARIANT_G4     T.6 (Group 4, MMR)
 *   CF_VARIANT_RLE    Modified Huffman RLE, byte-aligned rows
 *   CF_VARIANT_RLEW   Modified Huffman RLE, word-aligned rows
 */
typedef enum {
        CF_VARIANT_G3_1D = 0,
        CF_VARIANT_G3_2D,
        CF_VARIANT_G4,
        CF_VARIANT_RLE,
        CF_VARIANT_RLEW,
} cf_variant_t;

/*
 * Fill order of the compressed bit stream.
 */
typedef enum {
        CF_FILL_MSB2LSB = 1,    /* most-significant bit first (default) */
        CF_FILL_LSB2MSB = 2,    /* least-significant bit first */
} cf_fill_t;

/*
 * Encoding / decoding parameters.
 *
 *   variant     Encoding variant (required).
 *   columns     Image width in pixels (required, > 0).
 *   rows        Image height in rows (required, > 0).
 *   fill        Bit fill order of the compressed stream.
 *   maxk        K factor for CF_VARIANT_G3_2D: 2 (≤200 lpi) or 4 (>200 lpi).
 *               Ignored for all other variants; pass 2 if unsure.
 *   end_of_line Emit / expect an EOL code before each row (G3 variants).
 *   end_of_block Emit / expect RTC (G3) or EOFB (G4) at end of data.
 */
struct cf_params_t {
        cf_variant_t    variant;
        int             columns;
        int             rows;
        cf_fill_t       fill;
        int             maxk;
        int             end_of_line;
        int             end_of_block;
};

/*
 * Output buffer returned by cfc() and cfd().
 *
 *   buf   Heap-allocated data.  Caller must free(buf) then free() the struct.
 *   cap   Allocated byte capacity of buf.
 *   len   Number of meaningful bytes written into buf.
 *
 * For compressed output (cfc), len is the byte count of the encoded stream.
 * For decompressed output (cfd), len is rows * ceil(columns / 8).
 */
struct cf_buffer_t {
        char    *buf;
        size_t   cap;
        size_t   len;
};

/* Library version string. */
const char *cf_version(void);

/*
 * Encode raw 1bpp pixel data.
 *
 *   src     Input buffer: rows × ceil(columns/8) bytes, MSB-first packed,
 *           one row immediately following the next, no padding between rows.
 *   params  Encoding parameters (non-null, columns > 0, rows > 0).
 *
 * Returns a newly allocated cf_buffer_t on success, 0 on failure.
 * The caller owns the returned buffer; free with:
 *     free(buf->buf);
 *     free(buf);
 */
struct cf_buffer_t *
cfc(const char *src, const struct cf_params_t *params);

/*
 * Decode a compressed CCITT stream.
 *
 *   src     Compressed input buffer.
 *   srclen  Byte length of src.
 *   params  Decoding parameters (non-null, columns > 0, rows > 0).
 *
 * Returns a newly allocated cf_buffer_t on success, 0 on failure.
 * Same ownership and free convention as cfc().
 */
struct cf_buffer_t *
cfd(const char *src, size_t srclen, const struct cf_params_t *params);

#endif /* CCITTFAX_CCITTFAX_H */

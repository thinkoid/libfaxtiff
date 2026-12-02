/* -*- mode: c; -*- */

/*
 * Round-trip tests for libfaxtiff.
 *
 * Each test encodes synthetic pixel data with faxtiff_encode(), decodes the result
 * with faxtiff_decode(), and verifies the output matches the input.  No external
 * files or side effects.
 *
 * Pixel buffer convention:
 *   1bpp MSB-first packed, rows × ceil(columns/8) bytes.
 *   Bit 1 = black, bit 0 = white (standard CCITT convention).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libfaxtiff/libfaxtiff.h>

#include "test.h"

/* ------------------------------------------------------------------ */
/* Helpers                                                              */
/* ------------------------------------------------------------------ */

static size_t rowbytes(int columns)
{
        return (size_t)((columns + 7) / 8);
}

/*
 * Allocate a synthetic image.
 *
 * pattern:
 *   0  all white (0x00)
 *   1  all black (0xFF)
 *   2  alternating bytes 0xAA / 0x55
 *   3  alternating all-white / all-black rows
 */
static char *make_image(int columns, int rows, int pattern)
{
        size_t rb  = rowbytes(columns);
        char  *img = calloc(1, rb * (size_t)rows);
        int r;
        size_t b;
        if (!img) { perror("calloc"); exit(1); }

        for (r = 0; r < rows; r++) {
                char *row = img + r * (ptrdiff_t)rb;
                switch (pattern) {
                case 0: memset(row, 0x00, rb); break;
                case 1: memset(row, 0xFF, rb); break;
                case 2:
                        for (b = 0; b < rb; b++)
                                row[b] = (char)((b & 1) ? 0x55 : 0xAA);
                        break;
                case 3: memset(row, (r & 1) ? 0xFF : 0x00, rb); break;
                }
        }
        return img;
}

static struct faxtiff_params_t
make_params(faxtiff_variant_t variant, int columns, int rows,
            int end_of_line, int end_of_block, faxtiff_fill_t fill, int maxk)
{
        struct faxtiff_params_t p;
        memset(&p, 0, sizeof p);
        p.variant      = variant;
        p.columns      = columns;
        p.rows         = rows;
        p.fill         = fill;
        p.maxk         = maxk;
        p.end_of_line  = end_of_line;
        p.end_of_block = end_of_block;
        return p;
}

/*
 * Encode src with faxtiff_encode(), decode the result with faxtiff_decode(), compare.
 * Returns 1 if decoded output matches src, 0 otherwise.
 */
static int
roundtrip(const char *src, const struct faxtiff_params_t *params)
{
        size_t rb  = rowbytes(params->columns);
        size_t len = rb * (size_t)params->rows;
        struct faxtiff_buffer_t *enc;
        struct faxtiff_buffer_t *dec;
        int ok;

        enc = faxtiff_encode(src, params);
        if (!enc)
                return 0;

        dec = faxtiff_decode(enc->buf, enc->len, params);
        free(enc->buf);
        free(enc);

        if (!dec)
                return 0;

        ok = (dec->len == len) && (0 == memcmp(src, dec->buf, len));
        free(dec->buf);
        free(dec);
        return ok;
}

/* ------------------------------------------------------------------ */
/* Tests — G4                                                          */
/* ------------------------------------------------------------------ */

static void
test_g4_all_white(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g4_all_white"));
        p = make_params(FAXTIFF_VARIANT_G4, 128, 16, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "G4 all-white 128x16");
        free(img);
}

static void
test_g4_all_black(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g4_all_black"));
        p = make_params(FAXTIFF_VARIANT_G4, 128, 16, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 1);
        TEST(t, roundtrip(img, &p), "G4 all-black 128x16");
        free(img);
}

static void
test_g4_checkerboard(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g4_checkerboard"));
        p = make_params(FAXTIFF_VARIANT_G4, 128, 16, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "G4 checkerboard 128x16");
        free(img);
}

static void
test_g4_alternating_rows(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g4_alternating_rows"));
        p = make_params(FAXTIFF_VARIANT_G4, 128, 16, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 3);
        TEST(t, roundtrip(img, &p), "G4 alternating rows 128x16");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — G3 1D                                                       */
/* ------------------------------------------------------------------ */

static void
test_g3_1d_all_white(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g3_1d_all_white"));
        p = make_params(FAXTIFF_VARIANT_G3_1D, 128, 8, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "G3_1D all-white 128x8");
        free(img);
}

static void
test_g3_1d_checkerboard(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g3_1d_checkerboard"));
        p = make_params(FAXTIFF_VARIANT_G3_1D, 128, 8, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "G3_1D checkerboard 128x8");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — G3 2D                                                       */
/* ------------------------------------------------------------------ */

static void
test_g3_2d_k2_all_white(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g3_2d_k2_all_white"));
        /* G3_2D requires EOL in the stream */
        p = make_params(FAXTIFF_VARIANT_G3_2D, 128, 8, 1, 0, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "G3_2D k=2 all-white 128x8");
        free(img);
}

static void
test_g3_2d_k2_alternating_rows(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g3_2d_k2_alternating_rows"));
        p = make_params(FAXTIFF_VARIANT_G3_2D, 128, 8, 1, 0, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 3);
        TEST(t, roundtrip(img, &p), "G3_2D k=2 alternating rows 128x8");
        free(img);
}

static void
test_g3_2d_k4_checkerboard(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_g3_2d_k4_checkerboard"));
        p = make_params(FAXTIFF_VARIANT_G3_2D, 128, 8, 1, 0, FAXTIFF_FILL_MSB2LSB, 4);
        img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "G3_2D k=4 checkerboard 128x8");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — edge-case dimensions                                        */
/* ------------------------------------------------------------------ */

static void
test_single_row(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        NOTE(("test_single_row"));
        p = make_params(FAXTIFF_VARIANT_G4, 64, 1, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "G4 single row 64x1");
        free(img);
}

static void
test_single_pixel_wide(struct test_t *t)
{
        struct faxtiff_params_t p;
        /* alternating black/white rows packed into the top bit of each byte */
        char img[4] = { (char)0x00, (char)0x80, (char)0x00, (char)0x80 };
        NOTE(("test_single_pixel_wide"));
        p = make_params(FAXTIFF_VARIANT_G4, 1, 4, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        TEST(t, roundtrip(img, &p), "G4 single-pixel-wide 1x4");
}

static void
test_nonbyte_width(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        size_t rb;
        int r;
        /*
         * 13-pixel wide image: rowbytes=2, 3 padding bits at the end of each
         * row.  The codec operates on full rowbytes; we zero the padding bits
         * in the source so the comparison with the decoded output (which also
         * zeroes padding) is exact.
         */
        NOTE(("test_nonbyte_width"));
        p = make_params(FAXTIFF_VARIANT_G4, 13, 8, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 2);

        rb = rowbytes(p.columns);
        for (r = 0; r < p.rows; r++) {
                char *row = img + r * (ptrdiff_t)rb;
                row[rb - 1] &= (char)0xF8; /* clear the 3 padding bits */
        }

        TEST(t, roundtrip(img, &p), "G4 non-byte-boundary width 13x8");
        free(img);
}

static void
test_large_image(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        /* A4 at 300 dpi: 2480 x 3508 -- exercises run-array allocation */
        NOTE(("test_large_image: A4 300dpi all-white"));
        p = make_params(FAXTIFF_VARIANT_G4, 2480, 3508, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "G4 A4@300dpi all-white");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — invalid params rejected                                     */
/* ------------------------------------------------------------------ */

static void
test_g4_end_of_block_0_rejected(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        struct faxtiff_buffer_t *enc;
        NOTE(("test_g4_end_of_block_0_rejected"));
        p = make_params(FAXTIFF_VARIANT_G4, 64, 4, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 0);
        /* cfc must return 0 for this unsupported combination */
        enc = faxtiff_encode(img, &p);
        TEST(t, enc == 0, "G4 end_of_block=0 rejected by cfc");
        if (enc) { free(enc->buf); free(enc); }
        free(img);
}

static void
test_g3_2d_end_of_line_0_rejected(struct test_t *t)
{
        struct faxtiff_params_t p;
        char *img;
        struct faxtiff_buffer_t *enc;
        struct faxtiff_buffer_t *dec;
        NOTE(("test_g3_2d_end_of_line_0_rejected"));
        /* Without EOLs there is no per-row tag bit: the stream decodes to
         * wrong pixels with no error.  Both directions must reject it. */
        p = make_params(FAXTIFF_VARIANT_G3_2D, 64, 4, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        img = make_image(p.columns, p.rows, 0);

        enc = faxtiff_encode(img, &p);
        TEST(t, enc == 0, "G3_2D end_of_line=0 rejected by encode");
        if (enc) { free(enc->buf); free(enc); }

        dec = faxtiff_decode(img, rowbytes(p.columns) * (size_t)p.rows, &p);
        TEST(t, dec == 0, "G3_2D end_of_line=0 rejected by decode");
        if (dec) { free(dec->buf); free(dec); }

        free(img);
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

int
main(void)
{
        static struct test_t t;
        make_test(&t, "roundtrip");

        STEP(("G4"));
        test_g4_all_white(&t);
        test_g4_all_black(&t);
        test_g4_checkerboard(&t);
        test_g4_alternating_rows(&t);

        STEP(("G3 1D"));
        test_g3_1d_all_white(&t);
        test_g3_1d_checkerboard(&t);

        STEP(("G3 2D"));
        test_g3_2d_k2_all_white(&t);
        test_g3_2d_k2_alternating_rows(&t);
        test_g3_2d_k4_checkerboard(&t);

        STEP(("edge-case dimensions"));
        test_single_row(&t);
        test_single_pixel_wide(&t);
        test_nonbyte_width(&t);
        test_large_image(&t);

        STEP(("invalid params"));
        test_g4_end_of_block_0_rejected(&t);
        test_g3_2d_end_of_line_0_rejected(&t);

        return t.failed ? 1 : 0;
}

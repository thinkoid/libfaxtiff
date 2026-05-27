/* -*- mode: c; -*- */

/*
 * Round-trip tests for libccittfax.
 *
 * Each test encodes synthetic pixel data with faxtiff_encode(), decodes the result
 * with faxtiff_decode(), and verifies the output matches the input.  No external
 * files or side effects.
 *
 * Pixel buffer convention:
 *   1bpp MSB-first packed, rows × ceil(columns/8) bytes.
 *   Bit 1 = black, bit 0 = white (standard CCITT convention).
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <faxtiff/faxtiff.h>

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
        if (!img) { perror("calloc"); exit(1); }

        for (int r = 0; r < rows; r++) {
                char *row = img + r * (ptrdiff_t)rb;
                switch (pattern) {
                case 0: memset(row, 0x00, rb); break;
                case 1: memset(row, 0xFF, rb); break;
                case 2:
                        for (size_t b = 0; b < rb; b++)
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

        struct faxtiff_buffer_t *enc = faxtiff_encode(src, params);
        if (!enc)
                return 0;

        struct faxtiff_buffer_t *dec = faxtiff_decode(enc->buf, enc->len, params);
        free(enc->buf);
        free(enc);

        if (!dec)
                return 0;

        int ok = (dec->len == len) && (0 == memcmp(src, dec->buf, len));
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
        NOTE(("test_g4_all_white"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 128, 16, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "G4 all-white 128x16");
        free(img);
}

static void
test_g4_all_black(struct test_t *t)
{
        NOTE(("test_g4_all_black"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 128, 16, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 1);
        TEST(t, roundtrip(img, &p), "G4 all-black 128x16");
        free(img);
}

static void
test_g4_checkerboard(struct test_t *t)
{
        NOTE(("test_g4_checkerboard"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 128, 16, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "G4 checkerboard 128x16");
        free(img);
}

static void
test_g4_alternating_rows(struct test_t *t)
{
        NOTE(("test_g4_alternating_rows"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 128, 16, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 3);
        TEST(t, roundtrip(img, &p), "G4 alternating rows 128x16");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — G3 1D                                                       */
/* ------------------------------------------------------------------ */

static void
test_g3_1d_all_white(struct test_t *t)
{
        NOTE(("test_g3_1d_all_white"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G3_1D, 128, 8, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "G3_1D all-white 128x8");
        free(img);
}

static void
test_g3_1d_checkerboard(struct test_t *t)
{
        NOTE(("test_g3_1d_checkerboard"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G3_1D, 128, 8, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "G3_1D checkerboard 128x8");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — G3 2D                                                       */
/* ------------------------------------------------------------------ */

static void
test_g3_2d_k2_all_white(struct test_t *t)
{
        NOTE(("test_g3_2d_k2_all_white"));
        /* G3_2D requires EOL in the stream */
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G3_2D, 128, 8, 1, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "G3_2D k=2 all-white 128x8");
        free(img);
}

static void
test_g3_2d_k2_alternating_rows(struct test_t *t)
{
        NOTE(("test_g3_2d_k2_alternating_rows"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G3_2D, 128, 8, 1, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 3);
        TEST(t, roundtrip(img, &p), "G3_2D k=2 alternating rows 128x8");
        free(img);
}

static void
test_g3_2d_k4_checkerboard(struct test_t *t)
{
        NOTE(("test_g3_2d_k4_checkerboard"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G3_2D, 128, 8, 1, 0, FAXTIFF_FILL_MSB2LSB, 4);
        char *img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "G3_2D k=4 checkerboard 128x8");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — RLE / RLEW                                                  */
/* ------------------------------------------------------------------ */

static void
test_rle_all_white(struct test_t *t)
{
        NOTE(("test_rle_all_white"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_RLE, 128, 8, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "RLE all-white 128x8");
        free(img);
}

static void
test_rle_checkerboard(struct test_t *t)
{
        NOTE(("test_rle_checkerboard"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_RLE, 128, 8, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "RLE checkerboard 128x8");
        free(img);
}

static void
test_rlew_all_white(struct test_t *t)
{
        NOTE(("test_rlew_all_white"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_RLEW, 128, 8, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "RLEW all-white 128x8");
        free(img);
}

static void
test_rlew_checkerboard(struct test_t *t)
{
        NOTE(("test_rlew_checkerboard"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_RLEW, 128, 8, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "RLEW checkerboard 128x8");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — edge-case dimensions                                        */
/* ------------------------------------------------------------------ */

static void
test_single_row(struct test_t *t)
{
        NOTE(("test_single_row"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 64, 1, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 2);
        TEST(t, roundtrip(img, &p), "G4 single row 64x1");
        free(img);
}

static void
test_single_pixel_wide(struct test_t *t)
{
        NOTE(("test_single_pixel_wide"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 1, 4, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        /* alternating black/white rows packed into the top bit of each byte */
        char img[4] = { (char)0x00, (char)0x80, (char)0x00, (char)0x80 };
        TEST(t, roundtrip(img, &p), "G4 single-pixel-wide 1x4");
}

static void
test_nonbyte_width(struct test_t *t)
{
        /*
         * 13-pixel wide image: rowbytes=2, 3 padding bits at the end of each
         * row.  The codec operates on full rowbytes; we zero the padding bits
         * in the source so the comparison with the decoded output (which also
         * zeroes padding) is exact.
         */
        NOTE(("test_nonbyte_width"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 13, 8, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 2);

        size_t rb = rowbytes(p.columns);
        for (int r = 0; r < p.rows; r++) {
                char *row = img + r * (ptrdiff_t)rb;
                row[rb - 1] &= (char)0xF8; /* clear the 3 padding bits */
        }

        TEST(t, roundtrip(img, &p), "G4 non-byte-boundary width 13x8");
        free(img);
}

static void
test_large_image(struct test_t *t)
{
        /* A4 at 300 dpi: 2480 × 3508 — exercises run-array allocation */
        NOTE(("test_large_image: A4 300dpi all-white"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 2480, 3508, 0, 1, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 0);
        TEST(t, roundtrip(img, &p), "G4 A4@300dpi all-white");
        free(img);
}

/* ------------------------------------------------------------------ */
/* Tests — invalid params rejected                                     */
/* ------------------------------------------------------------------ */

static void
test_g4_end_of_block_0_rejected(struct test_t *t)
{
        NOTE(("test_g4_end_of_block_0_rejected"));
        struct faxtiff_params_t p = make_params(FAXTIFF_VARIANT_G4, 64, 4, 0, 0, FAXTIFF_FILL_MSB2LSB, 2);
        char *img = make_image(p.columns, p.rows, 0);
        /* cfc must return 0 for this unsupported combination */
        struct faxtiff_buffer_t *enc = faxtiff_encode(img, &p);
        TEST(t, enc == 0, "G4 end_of_block=0 rejected by cfc");
        if (enc) { free(enc->buf); free(enc); }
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

        STEP(("RLE / RLEW"));
        test_rle_all_white(&t);
        test_rle_checkerboard(&t);
        test_rlew_all_white(&t);
        test_rlew_checkerboard(&t);

        STEP(("edge-case dimensions"));
        test_single_row(&t);
        test_single_pixel_wide(&t);
        test_nonbyte_width(&t);
        test_large_image(&t);

        STEP(("invalid params"));
        test_g4_end_of_block_0_rejected(&t);

        return t.failed ? 1 : 0;
}

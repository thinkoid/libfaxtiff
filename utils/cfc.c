/* -*- mode: c; -*- */

/*
 * cfc — CCITT FAX encoder.
 *
 * Reads a monochrome (1-bit palette) BMP, encodes it, and writes the
 * resulting .cfax stream to stdout.
 *
 * Usage:
 *   cfc [options] input.bmp
 *
 *   -v VARIANT   g3_1d | g3_2d | g4 | rle | rlew   (default: g4)
 *   -f FILL      msb | lsb                          (default: msb)
 *   -k MAXK      K factor for g3_2d: 2 or 4         (default: 2)
 *   -e           include EOL codes (G3)
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* stb_image — BMP loader                                              */
/* ------------------------------------------------------------------ */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_BMP
#define STBI_NO_STDIO

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "stb_image.h"
#pragma GCC diagnostic pop

#include <faxtiff/faxtiff.h>
#include "cf_file.h"

/* ------------------------------------------------------------------ */
/* Diagnostics                                                          */
/* ------------------------------------------------------------------ */

static void die(const char *msg)
{
        fprintf(stderr, "cfc: %s\n", msg);
        exit(1);
}

static void die2(const char *msg, const char *detail)
{
        fprintf(stderr, "cfc: %s: %s\n", msg, detail);
        exit(1);
}

/* ------------------------------------------------------------------ */
/* Usage                                                                */
/* ------------------------------------------------------------------ */

static void usage(void)
{
        fputs(
            "Usage: cfc [options] input.bmp\n"
            "\n"
            "  -v VARIANT   g3_1d|g3_2d|g4|rle|rlew  (default: g4)\n"
            "  -f FILL      msb|lsb                   (default: msb)\n"
            "  -k MAXK      K factor for g3_2d: 2|4   (default: 2)\n"
            "  -e           include EOL codes (G3)\n"
            "\n"
            "Output is written to stdout.\n",
            stderr);
        exit(1);
}

/* ------------------------------------------------------------------ */
/* Command-line parsing                                                 */
/* ------------------------------------------------------------------ */

typedef struct {
        struct faxtiff_params_t p;
        const char        *input;
} args_t;

static args_t parse_args(int argc, char **argv)
{
        args_t a = {
            .p = {
                .variant      = FAXTIFF_VARIANT_G4,
                .fill         = FAXTIFF_FILL_MSB2LSB,
                .maxk         = 2,
                .end_of_line  = 0,
                .end_of_block = 0,
            },
            .input = 0,
        };

        int opt;
        while ((opt = getopt(argc, argv, "v:f:k:e")) != -1) {
                switch (opt) {
                case 'v':
                        if      (0 == strcmp(optarg, "g3_1d")) a.p.variant = FAXTIFF_VARIANT_G3_1D;
                        else if (0 == strcmp(optarg, "g3_2d")) a.p.variant = FAXTIFF_VARIANT_G3_2D;
                        else if (0 == strcmp(optarg, "g4"))    a.p.variant = FAXTIFF_VARIANT_G4;
                        else if (0 == strcmp(optarg, "rle"))   a.p.variant = FAXTIFF_VARIANT_RLE;
                        else if (0 == strcmp(optarg, "rlew"))  a.p.variant = FAXTIFF_VARIANT_RLEW;
                        else {
                                fprintf(stderr, "cfc: unknown variant '%s'\n", optarg);
                                usage();
                        }
                        break;
                case 'f':
                        if      (0 == strcmp(optarg, "msb")) a.p.fill = FAXTIFF_FILL_MSB2LSB;
                        else if (0 == strcmp(optarg, "lsb")) a.p.fill = FAXTIFF_FILL_LSB2MSB;
                        else {
                                fprintf(stderr, "cfc: unknown fill order '%s'\n", optarg);
                                usage();
                        }
                        break;
                case 'k':
                        a.p.maxk = atoi(optarg);
                        if (a.p.maxk != 2 && a.p.maxk != 4) {
                                fprintf(stderr, "cfc: -k must be 2 or 4\n");
                                usage();
                        }
                        break;
                case 'e':
                        a.p.end_of_line  = 1;
                        a.p.end_of_block = 1;
                        break;
                default:
                        usage();
                }
        }

        if (optind >= argc)
                usage();
        a.input = argv[optind];
        return a;
}

/* ------------------------------------------------------------------ */
/* File loading                                                         */
/* ------------------------------------------------------------------ */

static unsigned char *read_file(const char *path, size_t *len)
{
        FILE *f = path ? fopen(path, "rb") : stdin;
        if (0 == f)
                die2("cannot open", path ? path : "stdin");

        unsigned char *buf = 0;
        size_t cap = 0, n = 0;

        for (;;) {
                if (n >= cap) {
                        cap = cap ? cap * 2 : 0x8000;
                        unsigned char *tmp = realloc(buf, cap);
                        if (0 == tmp) { free(buf); die("out of memory"); }
                        buf = tmp;
                }
                size_t r = fread(buf + n, 1, cap - n, f);
                if (r == 0) break;
                n += r;
        }

        if (ferror(f)) { free(buf); die2("read error", path ? path : "stdin"); }
        if (f != stdin) fclose(f);
        *len = n;
        return buf;
}

/* ------------------------------------------------------------------ */
/* BMP loading and 8bpp -> 1bpp conversion                            */
/* ------------------------------------------------------------------ */

static unsigned char *load_bmp(const unsigned char *buf, size_t len, int *w, int *h)
{
        int unused;
        unsigned char *img = stbi_load_from_memory(buf, (int)len, w, h, &unused, STBI_grey);
        if (0 == img)
                die2("failed to load BMP", stbi_failure_reason());

        for (int i = 0; i < *w * *h; i++) {
                if (img[i] != 0x00 && img[i] != 0xFF) {
                        stbi_image_free(img);
                        die("input is not a two-colour (monochrome) BMP");
                }
        }
        return img;
}

static unsigned char *to_1bpp(const unsigned char *grey, int w, int h)
{
        size_t rb = (size_t)((w + 7) / 8);
        unsigned char *dst = calloc(1, rb * (size_t)h);
        if (0 == dst) die("out of memory in to_1bpp");

        for (int row = 0; row < h; row++) {
                const unsigned char *src = grey + row * w;
                unsigned char *out = dst + row * rb;
                for (int col = 0; col < w; col++) {
                        if (src[col] == 0x00)
                                out[col >> 3] |= (unsigned char)(0x80 >> (col & 7));
                }
        }
        return dst;
}

/* ------------------------------------------------------------------ */
/* Header output                                                        */
/* ------------------------------------------------------------------ */

static void write_le32(unsigned char *dst, unsigned int v)
{
        dst[0] = (unsigned char)(v);
        dst[1] = (unsigned char)(v >> 8);
        dst[2] = (unsigned char)(v >> 16);
        dst[3] = (unsigned char)(v >> 24);
}

static void write_header(const struct faxtiff_params_t *p, size_t encoded)
{
        cf_file_hdr_t hdr = {0};
        write_le32((unsigned char *)&hdr.magic, CF_FILE_MAGIC);
        hdr.version    = CF_FILE_VERSION;
        hdr.variant    = (unsigned char)p->variant;
        hdr.fill_order = (unsigned char)p->fill;
        hdr.mode_flags = (unsigned char)(p->end_of_line ? 0 : (CF_FILE_MODE_NORTC | CF_FILE_MODE_NOEOL));
        write_le32((unsigned char *)&hdr.width,      (unsigned int)p->columns);
        write_le32((unsigned char *)&hdr.height,     (unsigned int)p->rows);
        hdr.maxk = (unsigned char)p->maxk;
        write_le32((unsigned char *)&hdr.data_bytes, (unsigned int)encoded);

        if (fwrite(&hdr, sizeof hdr, 1, stdout) != 1)
                die("header write failed");
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
        args_t a = parse_args(argc, argv);

        size_t filelen;
        unsigned char *filebuf = read_file(a.input, &filelen);

        int width, height;
        unsigned char *grey = load_bmp(filebuf, filelen, &width, &height);
        free(filebuf);

        unsigned char *img = to_1bpp(grey, width, height);
        stbi_image_free(grey);

        a.p.columns = width;
        a.p.rows    = height;

        struct faxtiff_buffer_t *out = faxtiff_encode((const char *)img, &a.p);
        free(img);

        if (0 == out)
                die("encoding failed");

        write_header(&a.p, out->len);

        if (fwrite(out->buf, 1, out->len, stdout) != out->len)
                die("data write failed");

        fprintf(stderr,
            "cfc: %dx%d px, variant=%d, %zu raw -> %zu encoded bytes (%.1f%%)\n",
            width, height, (int)a.p.variant,
            (size_t)((width + 7) / 8) * (size_t)height,
            out->len,
            100.0 * (double)out->len /
                (double)((size_t)((width + 7) / 8) * (size_t)height));

        free(out->buf);
        free(out);
        return 0;
}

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
 *   -v VARIANT   g3_1d | g3_2d | g4   (default: g4)
 *   -f FILL      msb | lsb                          (default: msb)
 *   -k MAXK      K factor for g3_2d: 2 or 4         (default: 2)
 *   -e           include EOL codes (G3)
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <libfaxtiff/libfaxtiff.h>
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
            "  -v VARIANT   g3_1d|g3_2d|g4          (default: g4)\n"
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
        args_t a;
        int opt;

        memset(&a, 0, sizeof a);
        a.p.variant      = FAXTIFF_VARIANT_G4;
        a.p.fill         = FAXTIFF_FILL_MSB2LSB;
        a.p.maxk         = 2;
        a.p.end_of_line  = 0;
        a.p.end_of_block = 1; /* RTC/EOFB; required for G4 */
        a.input          = 0;

        while ((opt = getopt(argc, argv, "v:f:k:e")) != -1) {
                switch (opt) {
                case 'v':
                        if      (0 == strcmp(optarg, "g3_1d")) a.p.variant = FAXTIFF_VARIANT_G3_1D;
                        else if (0 == strcmp(optarg, "g3_2d")) a.p.variant = FAXTIFF_VARIANT_G3_2D;
                        else if (0 == strcmp(optarg, "g4"))    a.p.variant = FAXTIFF_VARIANT_G4;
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
                        a.p.end_of_line = 1;
                        break;
                default:
                        usage();
                }
        }

        if (optind >= argc)
                usage();
        a.input = argv[optind];

        /* T.4 2D carries the per-row 1D/2D tag bit on the EOL code; without
         * EOLs the stream does not survive a decode round-trip. */
        if (a.p.variant == FAXTIFF_VARIANT_G3_2D && !a.p.end_of_line) {
                fprintf(stderr, "cfc: g3_2d requires EOL codes; enabling -e\n");
                a.p.end_of_line = 1;
        }
        return a;
}

/* ------------------------------------------------------------------ */
/* File loading                                                         */
/* ------------------------------------------------------------------ */

static char *read_file(const char *path, size_t *len)
{
        FILE *f = path ? fopen(path, "rb") : stdin;
        char *buf = 0;
        size_t cap = 0, n = 0;

        if (0 == f)
                die2("cannot open", path ? path : "stdin");

        for (;;) {
                size_t r;
                if (n >= cap) {
                        char *tmp;
                        cap = cap ? cap * 2 : 0x8000;
                        tmp = realloc(buf, cap);
                        if (0 == tmp) { free(buf); die("out of memory"); }
                        buf = tmp;
                }
                r = fread(buf + n, 1, cap - n, f);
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

static unsigned get_u16le(const unsigned char *p)
{
        return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned get_u32le(const unsigned char *p)
{
        return (unsigned)p[0] |
               ((unsigned)p[1] << 8) |
               ((unsigned)p[2] << 16) |
               ((unsigned)p[3] << 24);
}

static int get_s32le(const unsigned char *p)
{
        unsigned u = get_u32le(p);
        if (u >= 0x80000000U)
                return -(int)(0xffffffffU - u) - 1;
        return (int)u;
}

static unsigned char rgb_to_grey(unsigned r, unsigned g, unsigned b)
{
        return (unsigned char)((77U * r + 150U * g + 29U * b) >> 8);
}

static unsigned char *load_bmp(const char *buf, size_t len, int *w, int *h)
{
        const unsigned char *data = (const unsigned char *)buf;
        unsigned off_bits, dib_size, planes, bpp, comp, clr_used;
        int width, raw_h, height, top_down;
        unsigned ncolors = 0;
        const unsigned char *pal = 0;
        size_t row_stride;
        unsigned char *img;
        int y, x;
        size_t i, npixels;

        if (len < 54 || data[0] != 'B' || data[1] != 'M')
                die("failed to load BMP: not a BMP file");

        off_bits = get_u32le(data + 10);
        dib_size = get_u32le(data + 14);
        if (dib_size < 40 || 14U + dib_size > len)
                die("failed to load BMP: unsupported DIB header");

        width  = get_s32le(data + 18);
        raw_h  = get_s32le(data + 22);
        planes = get_u16le(data + 26);
        bpp    = get_u16le(data + 28);
        comp   = get_u32le(data + 30);
        clr_used = get_u32le(data + 46);

        if (width <= 0 || raw_h == 0 || planes != 1)
                die("failed to load BMP: invalid dimensions or planes");
        if (comp != 0)
                die("failed to load BMP: compressed BMP is not supported");
        if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)
                die("failed to load BMP: unsupported bit depth");

        top_down = (raw_h < 0);
        height = top_down ? -raw_h : raw_h;

        if (bpp <= 8) {
                ncolors = clr_used ? clr_used : (1U << bpp);
                if (14U + (size_t)dib_size + (size_t)ncolors * 4 > len)
                        die("failed to load BMP: truncated palette");
                pal = data + 14 + dib_size;
        }

        row_stride = (((size_t)width * bpp + 31) / 32) * 4;
        if (off_bits > len || row_stride > (len - off_bits) / (size_t)height)
                die("failed to load BMP: truncated pixel data");

        npixels = (size_t)width * (size_t)height;
        img = malloc(npixels);
        if (0 == img)
                die("out of memory in load_bmp");

        for (y = 0; y < height; y++) {
                int sy = top_down ? y : (height - 1 - y);
                const unsigned char *srow = data + off_bits + (size_t)sy * row_stride;
                unsigned char *drow = img + (size_t)y * (size_t)width;

                for (x = 0; x < width; x++) {
                        unsigned char g;
                        if (bpp == 1) {
                                unsigned idx = (srow[x >> 3] >> (7 - (x & 7))) & 1U;
                                if (idx >= ncolors) { free(img); die("failed to load BMP: palette index out of range"); }
                                g = rgb_to_grey(pal[idx * 4 + 2], pal[idx * 4 + 1], pal[idx * 4 + 0]);
                        } else if (bpp == 4) {
                                unsigned idx = (x & 1) ? (srow[x >> 1] & 0x0fU) : ((srow[x >> 1] >> 4) & 0x0fU);
                                if (idx >= ncolors) { free(img); die("failed to load BMP: palette index out of range"); }
                                g = rgb_to_grey(pal[idx * 4 + 2], pal[idx * 4 + 1], pal[idx * 4 + 0]);
                        } else if (bpp == 8) {
                                unsigned idx = srow[x];
                                if (idx >= ncolors) { free(img); die("failed to load BMP: palette index out of range"); }
                                g = rgb_to_grey(pal[idx * 4 + 2], pal[idx * 4 + 1], pal[idx * 4 + 0]);
                        } else {
                                const unsigned char *px = srow + (size_t)x * (bpp / 8);
                                g = rgb_to_grey(px[2], px[1], px[0]);
                        }
                        drow[x] = g;
                }
        }

        for (i = 0; i < npixels; i++) {
                if (img[i] != 0x00 && img[i] != 0xFF) {
                        free(img);
                        die("input is not a two-colour (monochrome) BMP");
                }
        }

        *w = width;
        *h = height;
        return img;
}

static char *to_1bpp(const unsigned char *grey, int w, int h)
{
        size_t rb = (size_t)((w + 7) / 8);
        char *dst = calloc(1, rb * (size_t)h);
        int row, col;
        if (0 == dst) die("out of memory in to_1bpp");

        for (row = 0; row < h; row++) {
                const unsigned char *src = grey + row * w;
                unsigned char *out = (unsigned char *)(dst + row * rb);
                for (col = 0; col < w; col++) {
                        if (src[col] == 0x00)
                                out[col >> 3] |= (unsigned char)(0x80 >> (col & 7));
                }
        }
        return dst;
}

/* ------------------------------------------------------------------ */
/* Header output                                                        */
/* ------------------------------------------------------------------ */

static void write_header(const struct faxtiff_params_t *p, size_t encoded)
{
        cf_file_hdr_t hdr;
        cf_file_hdr_buf_t buf;

        hdr.version    = CF_FILE_VERSION;
        hdr.variant    = (unsigned char)p->variant;
        hdr.fill_order = (unsigned char)p->fill;
        hdr.mode_flags = (unsigned char)(!p->end_of_line  ? (CF_FILE_MODE_NORTC | CF_FILE_MODE_NOEOL) : 0) |
                         (unsigned char)(!p->end_of_block  ? CF_FILE_MODE_NOEOFB : 0);
        hdr.width      = (unsigned)p->columns;
        hdr.height     = (unsigned)p->rows;
        hdr.maxk       = (unsigned char)p->maxk;
        hdr.data_bytes = (unsigned)encoded;

        cf_file_hdr_write(buf, &hdr);

        if (fwrite(buf, sizeof buf, 1, stdout) != 1)
                die("header write failed");
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
        args_t a;
        size_t filelen;
        char *filebuf;
        int width, height;
        unsigned char *grey;
        char *img;
        struct faxtiff_buffer_t *out;

        a = parse_args(argc, argv);

        filebuf = read_file(a.input, &filelen);

        grey = load_bmp(filebuf, filelen, &width, &height);
        free(filebuf);

        img = to_1bpp(grey, width, height);
        free(grey);

        a.p.columns = width;
        a.p.rows    = height;

        out = faxtiff_encode(img, &a.p);
        free(img);

        if (0 == out)
                die("encoding failed");

        write_header(&a.p, out->len);

        if (fwrite(out->buf, 1, out->len, stdout) != out->len)
                die("data write failed");

        fprintf(stderr,
            "cfc: %dx%d px, variant=%d, %lu raw -> %lu encoded bytes (%.1f%%)\n",
            width, height, (int)a.p.variant,
            (unsigned long)((size_t)((width + 7) / 8) * (size_t)height),
            (unsigned long)out->len,
            100.0 * (double)out->len /
                (double)((size_t)((width + 7) / 8) * (size_t)height));

        free(out->buf);
        free(out);
        return 0;
}

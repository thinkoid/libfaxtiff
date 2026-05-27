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
 *   -e           include EOL codes (G3; off by default → NORTC+NOEOL)
 *   -b           byte-align rows (RLE mode flag)
 *   -w           word-align rows (RLEW mode flag)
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
#define STBI_NO_STDIO /* we feed it memory; we do our own I/O */

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "stb_image.h"
#pragma GCC diagnostic pop

#include "cf.h"
#include "cf_file.h"

/* ------------------------------------------------------------------ */
/* Parameters                                                           */
/* ------------------------------------------------------------------ */

typedef struct {
        cf_variant_t variant;
        int fill;          /* CF_FILL_MSB2LSB or CF_FILL_LSB2MSB */
        int maxk;          /* K factor for G3_2D */
        int mode;          /* CF_MODE_* bitfield */
        const char *input; /* BMP filename; 0 = stdin */
} cf_params_t;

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
            "  -b           byte-align rows\n"
            "  -w           word-align rows\n"
            "\n"
            "Output is written to stdout.\n",
            stderr);
        exit(1);
}

/* ------------------------------------------------------------------ */
/* Command-line parsing → cf_params_t                                 */
/* ------------------------------------------------------------------ */

static cf_params_t parse_args(int argc, char **argv)
{
        cf_params_t p = {
            .variant = CF_G4,
            .fill = CF_FILL_MSB2LSB,
            .maxk = 2,
            .mode = CF_MODE_NORTC | CF_MODE_NOEOL,
            .input = 0,
        };

        int opt;
        while((opt = getopt(argc, argv, "v:f:k:ebw")) != -1) {
                switch(opt) {
                case 'v':
                        if(0 == strcmp(optarg, "g3_1d"))
                                p.variant = CF_G3_1D;
                        else if(0 == strcmp(optarg, "g3_2d"))
                                p.variant = CF_G3_2D;
                        else if(0 == strcmp(optarg, "g4"))
                                p.variant = CF_G4;
                        else if(0 == strcmp(optarg, "rle"))
                                p.variant = CF_RLE;
                        else if(0 == strcmp(optarg, "rlew"))
                                p.variant = CF_RLEW;
                        else {
                                fprintf(
                                    stderr, "cfc: unknown variant '%s'\n",
                                    optarg);
                                usage();
                        }
                        break;
                case 'f':
                        if(0 == strcmp(optarg, "msb"))
                                p.fill = CF_FILL_MSB2LSB;
                        else if(0 == strcmp(optarg, "lsb"))
                                p.fill = CF_FILL_LSB2MSB;
                        else {
                                fprintf(
                                    stderr, "cfc: unknown fill order '%s'\n",
                                    optarg);
                                usage();
                        }
                        break;
                case 'k':
                        p.maxk = atoi(optarg);
                        if(p.maxk != 2 && p.maxk != 4) {
                                fprintf(stderr, "cfc: -k must be 2 or 4\n");
                                usage();
                        }
                        break;
                case 'e':
                        p.mode &= ~(CF_MODE_NORTC | CF_MODE_NOEOL);
                        break;
                case 'b':
                        p.mode |= CF_MODE_BYTEALIGN;
                        break;
                case 'w':
                        p.mode |= CF_MODE_WORDALIGN;
                        break;
                default:
                        usage();
                }
        }

        if(optind >= argc)
                usage();
        p.input = argv[optind];
        return p;
}

/* ------------------------------------------------------------------ */
/* File loading                                                         */
/* ------------------------------------------------------------------ */

/*
 * Read an entire file into a heap buffer.
 * Returns the buffer (caller frees) and sets *len.
 */
static unsigned char *read_file(const char *path, size_t *len)
{
        FILE *f = path ? fopen(path, "rb") : stdin;
        if(0 == f)
                die2("cannot open", path ? path : "stdin");

        unsigned char *buf = 0;
        size_t cap = 0, n = 0;

        for(;;) {
                if(n >= cap) {
                        cap = cap ? cap * 2 : 0x8000;
                        unsigned char *tmp = realloc(buf, cap);
                        if(0 == tmp) {
                                free(buf);
                                die("out of memory");
                        }
                        buf = tmp;
                }
                size_t r = fread(buf + n, 1, cap - n, f);
                if(r == 0)
                        break;
                n += r;
        }

        if(ferror(f)) {
                free(buf);
                die2("read error", path ? path : "stdin");
        }

        if(f != stdin)
                fclose(f);
        *len = n;
        return buf;
}

/* ------------------------------------------------------------------ */
/* BMP loading and 8bpp → 1bpp conversion                             */
/* ------------------------------------------------------------------ */

/*
 * Load a monochrome BMP via stb_image.
 * stb expands the 1-bit palette to 8bpp grey (0x00 = black, 0xFF = white).
 * Returns a heap buffer (caller frees), sets *w and *h.
 * Dies on any error.
 */
static unsigned char *
load_bmp(const unsigned char *buf, size_t len, int *w, int *h)
{
        int unused;

        unsigned char *img = stbi_load_from_memory(
            buf, (int)len, w, h, &unused, STBI_grey);

        if(0 == img)
                die2("failed to load BMP", stbi_failure_reason());

        /* Verify two-colour: every pixel must be 0x00 or 0xFF */
        for(int i = 0; i < *w * *h; i++) {
                if(img[i] != 0x00 && img[i] != 0xFF) {
                        stbi_image_free(img);
                        die("input is not a two-colour (monochrome) BMP");
                }
        }

        return img;
}

/*
 * Convert an 8bpp grey buffer (one byte per pixel, 0x00=black 0xFF=white)
 * to packed 1bpp (MSB first, rows padded to byte boundary).
 * Black pixel (0x00) → bit 1; white pixel (0xFF) → bit 0.
 * Returns a heap buffer (caller frees).
 */
static unsigned char *to_1bpp(const unsigned char *grey, int w, int h)
{
        size_t rowbytes = (size_t)((w + 7) / 8);

        unsigned char *dst = calloc(1, rowbytes * (size_t)h);
        if(0 == dst)
                die("out of memory in to_1bpp");

        for(int row = 0; row < h; row++) {
                const unsigned char *src = grey + row * w;
                unsigned char *out = dst + row * rowbytes;
                for(int col = 0; col < w; col++) {
                        if(src[col] == 0x00) /* black → set bit */
                                out[col >> 3] |= (unsigned char)(0x80 >>
                                                                 (col & 7));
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

static void
write_header(const cf_params_t *p, int width, int height, size_t encoded)
{
        cf_file_hdr_t hdr = {0};

        write_le32((unsigned char *)&hdr.magic, CF_FILE_MAGIC);

        hdr.version = CF_FILE_VERSION;
        hdr.variant = (unsigned char)p->variant;
        hdr.fill_order = (unsigned char)p->fill;
        hdr.mode_flags = (unsigned char)p->mode;

        write_le32((unsigned char *)&hdr.width, (unsigned int)width);
        write_le32((unsigned char *)&hdr.height, (unsigned int)height);

        hdr.maxk = (unsigned char)p->maxk;

        write_le32((unsigned char *)&hdr.data_bytes, (unsigned int)encoded);

        if(fwrite(&hdr, sizeof hdr, 1, stdout) != 1)
                die("header write failed");
}

/* ------------------------------------------------------------------ */
/* Encode                                                              */
/* ------------------------------------------------------------------ */

static void
encode(const cf_params_t *p, const unsigned char *img, int width, int height)
{
        size_t rowbytes = (size_t)((width + 7) / 8);
        size_t bufsize = rowbytes * (size_t)height * 2 + 4096;

        unsigned char *outbuf = malloc(bufsize);
        if(0 == outbuf)
                die("out of memory for encode buffer");

        cf_ctx_t *ctx = cf_init(
            p->variant, (unsigned int)width, p->mode, p->fill, p->maxk);
        if(0 == ctx)
                die("cf_init failed");

        if(0 == cfc_begin(ctx, outbuf, bufsize))
                die("cfc_begin failed");

        for(int row = 0; row < height; row++) {
                if(cfc_row(ctx, img + (size_t)row * rowbytes, rowbytes) <= 0) {
                        fprintf(stderr, "cfc: encode failed at row %d\n", row);
                        exit(1);
                }
        }

        if(0 == cfc_end(ctx))
                die("cfc_end failed");

        size_t encoded = cfc_bytes_written(ctx);
        cf_free(ctx);

        write_header(p, width, height, encoded);

        if(fwrite(outbuf, 1, encoded, stdout) != encoded)
                die("data write failed");

        free(outbuf);

        fprintf(
            stderr,
            "cfc: %dx%d px, variant=%d, %zu raw → %zu encoded bytes (%.1f%%)\n",
            width, height, (int)p->variant, rowbytes * (size_t)height, encoded,
            100.0 * (double)encoded / (double)(rowbytes * (size_t)height));
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
        cf_params_t p = parse_args(argc, argv);

        size_t filelen;
        unsigned char *filebuf = read_file(p.input, &filelen);

        int width, height;
        unsigned char *grey = load_bmp(filebuf, filelen, &width, &height);
        free(filebuf);

        unsigned char *img = to_1bpp(grey, width, height);
        stbi_image_free(grey);

        encode(&p, img, width, height);
        free(img);

        return 0;
}

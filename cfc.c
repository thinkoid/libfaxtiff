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
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* stb_image — BMP loader                                              */
/* ------------------------------------------------------------------ */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_BMP
#define STBI_NO_STDIO           /* we feed it memory; we do our own I/O */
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
    int          fill;      /* CF_FILL_MSB2LSB or CF_FILL_LSB2MSB */
    int          maxk;      /* K factor for G3_2D */
    int          mode;      /* CF_MODE_* bitfield */
    const char  *input;     /* BMP filename; NULL → stdin */
} cfc_params_t;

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

static void log_cb(void *ud, cf_log_level_t level, const char *module,
                   const char *msg)
{
    (void)ud;
    fprintf(stderr, "[%s] %s\n", level == CF_LOG_ERROR ? "E" : "W", msg);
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
        stderr
    );
    exit(1);
}

/* ------------------------------------------------------------------ */
/* Command-line parsing → cfc_params_t                                 */
/* ------------------------------------------------------------------ */

static cfc_params_t parse_args(int argc, char **argv)
{
    cfc_params_t p = {
        .variant = CF_G4,
        .fill    = CF_FILL_MSB2LSB,
        .maxk    = 2,
        .mode    = CF_MODE_NORTC | CF_MODE_NOEOL,
        .input   = NULL,
    };

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-' || argv[i][1] == '\0') {
            /* positional — must be the input filename */
            if (p.input != NULL) usage();
            p.input = argv[i];
            continue;
        }

        if (argv[i][1] == '-' && argv[i][2] == '\0') { /* -- */
            if (++i < argc) p.input = argv[i];
            break;
        }

        /* flags that take no argument */
        if (argv[i][2] == '\0') {
            switch (argv[i][1]) {
            case 'e':
                p.mode &= ~(CF_MODE_NORTC | CF_MODE_NOEOL);
                continue;
            case 'b':
                p.mode |= CF_MODE_BYTEALIGN;
                continue;
            case 'w':
                p.mode |= CF_MODE_WORDALIGN;
                continue;
            default:
                break;
            }
        }

        /* flags that take an argument */
        if (argv[i][2] != '\0' || i + 1 >= argc) usage();
        const char *val = argv[++i];

        switch (argv[i - 1][1]) {
        case 'v':
            if      (!strcmp(val, "g3_1d")) p.variant = CF_G3_1D;
            else if (!strcmp(val, "g3_2d")) p.variant = CF_G3_2D;
            else if (!strcmp(val, "g4"))    p.variant = CF_G4;
            else if (!strcmp(val, "rle"))   p.variant = CF_RLE;
            else if (!strcmp(val, "rlew"))  p.variant = CF_RLEW;
            else { fprintf(stderr, "cfc: unknown variant '%s'\n", val); usage(); }
            break;
        case 'f':
            if      (!strcmp(val, "msb")) p.fill = CF_FILL_MSB2LSB;
            else if (!strcmp(val, "lsb")) p.fill = CF_FILL_LSB2MSB;
            else { fprintf(stderr, "cfc: unknown fill order '%s'\n", val); usage(); }
            break;
        case 'k':
            p.maxk = atoi(val);
            if (p.maxk != 2 && p.maxk != 4) {
                fprintf(stderr, "cfc: -k must be 2 or 4\n");
                usage();
            }
            break;
        default:
            usage();
        }
    }

    if (p.input == NULL) usage();
    return p;
}

/* ------------------------------------------------------------------ */
/* File loading                                                         */
/* ------------------------------------------------------------------ */

/*
 * Read an entire file into a heap buffer.
 * Returns the buffer (caller frees) and sets *len.
 */
static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = path ? fopen(path, "rb") : stdin;
    if (!f) die2("cannot open", path ? path : "stdin");

    uint8_t *buf = NULL;
    size_t   cap = 0, n = 0;

    for (;;) {
        if (n >= cap) {
            cap = cap ? cap * 2 : 0x8000;
            uint8_t *tmp = realloc(buf, cap);
            if (!tmp) { free(buf); die("out of memory"); }
            buf = tmp;
        }
        size_t r = fread(buf + n, 1, cap - n, f);
        if (r == 0) break;
        n += r;
    }

    if (ferror(f)) {
        free(buf);
        die2("read error", path ? path : "stdin");
    }

    if (f != stdin) fclose(f);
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
static uint8_t *load_bmp(const uint8_t *filebuf, size_t filelen,
                          int *w, int *h)
{
    int ncomp;
    uint8_t *grey = stbi_load_from_memory(filebuf, (int)filelen,
                                          w, h, &ncomp, STBI_grey);
    if (!grey)
        die2("failed to load BMP", stbi_failure_reason());

    /* Verify two-colour: every pixel must be 0x00 or 0xFF */
    int npx = *w * *h;
    for (int i = 0; i < npx; i++) {
        if (grey[i] != 0x00 && grey[i] != 0xFF) {
            stbi_image_free(grey);
            die("input is not a two-colour (monochrome) BMP");
        }
    }

    return grey;
}

/*
 * Convert an 8bpp grey buffer (one byte per pixel, 0x00=black 0xFF=white)
 * to packed 1bpp (MSB first, rows padded to byte boundary).
 * Black pixel (0x00) → bit 1; white pixel (0xFF) → bit 0.
 * Returns a heap buffer (caller frees).
 */
static uint8_t *to_1bpp(const uint8_t *grey, int w, int h)
{
    size_t rowbytes = (size_t)((w + 7) / 8);
    size_t len      = rowbytes * (size_t)h;

    uint8_t *dst = calloc(1, len);
    if (!dst) die("out of memory in to_1bpp");

    for (int row = 0; row < h; row++) {
        const uint8_t *src = grey + row * w;
        uint8_t       *out = dst  + row * rowbytes;
        for (int col = 0; col < w; col++) {
            if (src[col] == 0x00) /* black → set bit */
                out[col >> 3] |= (uint8_t)(0x80 >> (col & 7));
        }
    }

    return dst;
}

/* ------------------------------------------------------------------ */
/* Header output                                                        */
/* ------------------------------------------------------------------ */

static void write_le32(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v);
    dst[1] = (uint8_t)(v >> 8);
    dst[2] = (uint8_t)(v >> 16);
    dst[3] = (uint8_t)(v >> 24);
}

static void write_header(const cfc_params_t *p, int width, int height,
                         size_t encoded)
{
    cf_file_hdr_t hdr;
    memset(&hdr, 0, sizeof hdr);
    write_le32((uint8_t *)&hdr.magic,      CF_FILE_MAGIC);
    hdr.version    = CF_FILE_VERSION;
    hdr.variant    = (uint8_t)p->variant;
    hdr.fill_order = (uint8_t)p->fill;
    hdr.mode_flags = (uint8_t)p->mode;
    write_le32((uint8_t *)&hdr.width,      (uint32_t)width);
    write_le32((uint8_t *)&hdr.height,     (uint32_t)height);
    hdr.maxk       = (uint8_t)p->maxk;
    write_le32((uint8_t *)&hdr.data_bytes, (uint32_t)encoded);

    if (fwrite(&hdr, sizeof hdr, 1, stdout) != 1)
        die("header write failed");
}

/* ------------------------------------------------------------------ */
/* Encode                                                               */
/* ------------------------------------------------------------------ */

static void encode(const cfc_params_t *p,
                   const uint8_t *img, int width, int height)
{
    size_t rowbytes = (size_t)((width + 7) / 8);
    size_t bufsize  = rowbytes * (size_t)height * 2 + 4096;

    uint8_t *outbuf = malloc(bufsize);
    if (!outbuf) die("out of memory for encode buffer");

    cf_ctx_t *ctx = cf_init(p->variant, (uint32_t)width, p->mode,
                            p->fill, p->maxk, log_cb, NULL);
    if (!ctx) die("cf_init failed");

    if (!cfc_begin(ctx, outbuf, bufsize))
        die("cfc_begin failed");

    for (int row = 0; row < height; row++) {
        if (cfc_row(ctx, img + (size_t)row * rowbytes, rowbytes) <= 0) {
            fprintf(stderr, "cfc: encode failed at row %d\n", row);
            exit(1);
        }
    }

    if (!cfc_end(ctx))
        die("cfc_end failed");

    size_t encoded = cfc_bytes_written(ctx);
    cf_free(ctx);

    write_header(p, width, height, encoded);

    if (fwrite(outbuf, 1, encoded, stdout) != encoded)
        die("data write failed");

    free(outbuf);

    fprintf(stderr,
            "cfc: %dx%d px, variant=%d, %zu raw → %zu encoded bytes (%.1f%%)\n",
            width, height, (int)p->variant,
            rowbytes * (size_t)height, encoded,
            100.0 * (double)encoded / (double)(rowbytes * (size_t)height));
}

/* ------------------------------------------------------------------ */
/* main                                                                 */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    cfc_params_t p = parse_args(argc, argv);

    size_t   filelen;
    uint8_t *filebuf = read_file(p.input, &filelen);

    int      width, height;
    uint8_t *grey = load_bmp(filebuf, filelen, &width, &height);
    free(filebuf);

    uint8_t *img = to_1bpp(grey, width, height);
    stbi_image_free(grey);

    encode(&p, img, width, height);
    free(img);

    return 0;
}

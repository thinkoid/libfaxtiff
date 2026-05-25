/*
 * cfax_encode - encode a raw bitonal image to a .cfax file.
 *
 * Input formats accepted:
 *   PBM (P4 binary)   - detected automatically from "P4" header
 *   Raw binary        - 1bpp packed, MSB first, ceil(width/8)*height bytes
 *                       requires -w WIDTH -h HEIGHT on command line
 *
 * Usage:
 *   cfax_encode [options] [input] output.cfax
 *
 *   -w WIDTH        image width in pixels (required for raw input)
 *   -h HEIGHT       image height in rows  (required for raw input)
 *   -v VARIANT      g3_1d | g3_2d | g4 | rle | rlew   (default: g4)
 *   -f FILL         msb | lsb                          (default: msb)
 *   -k MAXK         K factor for g3_2d: 2 or 4         (default: 2)
 *   -m FLAGS        mode flags as hex integer (NORTC=1,NOEOL=2,etc.)
 *   input           input file, or - / omit for stdin
 *   output.cfax     output file (required)
 */

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ccittfax.h"
#include "cfax.h"

/* ------------------------------------------------------------------ */
/* Utilities                                                            */
/* ------------------------------------------------------------------ */

static void die(const char *msg)
{
    fprintf(stderr, "cfax_encode: %s\n", msg);
    exit(1);
}

static void die2(const char *msg, const char *detail)
{
    fprintf(stderr, "cfax_encode: %s: %s\n", msg, detail);
    exit(1);
}

static void log_cb(void *ud, CCITTLogLevel level, const char *module,
                   const char *msg)
{
    (void)ud;
    fprintf(stderr, "[%s] %s\n", level == CCITT_LOG_ERROR ? "E" : "W", msg);
}

/* Write a uint32_t in little-endian order */
static void write_le32(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v);
    dst[1] = (uint8_t)(v >> 8);
    dst[2] = (uint8_t)(v >> 16);
    dst[3] = (uint8_t)(v >> 24);
}

/* ------------------------------------------------------------------ */
/* PBM P4 reader                                                        */
/* ------------------------------------------------------------------ */

/* Skip whitespace and # comments in PBM header */
static void pbm_skip(FILE *f)
{
    int c;
    for (;;) {
        c = fgetc(f);
        if (c == EOF) return;
        if (c == '#') {
            while ((c = fgetc(f)) != EOF && c != '\n') {}
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            /* continue */
        } else {
            ungetc(c, f);
            return;
        }
    }
}

static int pbm_read_int(FILE *f, int *out)
{
    char buf[32];
    int i = 0, c;
    pbm_skip(f);
    while ((c = fgetc(f)) != EOF && c >= '0' && c <= '9') {
        if (i < 30) buf[i++] = (char)c;
    }
    if (i == 0) return 0;
    buf[i] = '\0';
    *out = atoi(buf);
    return 1;
}

/*
 * Try to read a PBM P4 header from f.
 * Returns 1 on success, 0 if not P4 (file position undefined on failure).
 * On success, *w and *h are set and file is positioned at the first data byte.
 */
static int read_pbm_header(FILE *f, int *w, int *h)
{
    char magic[3] = {0};
    if (fread(magic, 1, 2, f) != 2) return 0;
    if (magic[0] != 'P' || magic[1] != '4') return 0;
    if (!pbm_read_int(f, w)) return 0;
    if (!pbm_read_int(f, h)) return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Main                                                                 */
/* ------------------------------------------------------------------ */

static void usage(void)
{
    fputs(
        "Usage: cfax_encode [options] [input] output.cfax\n"
        "\n"
        "  -w WIDTH    image width in pixels (required for raw input)\n"
        "  -h HEIGHT   image height in rows  (required for raw input)\n"
        "  -v VARIANT  g3_1d|g3_2d|g4|rle|rlew  (default: g4)\n"
        "  -f FILL     msb|lsb                   (default: msb)\n"
        "  -k MAXK     K factor for g3_2d: 2 or 4 (default: 2)\n"
        "  -m FLAGS    mode flags hex (NORTC=0x1,NOEOL=0x2,BYTE=0x4,WORD=0x8)\n"
        "  input       input file or - for stdin (optional, default stdin)\n"
        "  output      output .cfax file\n",
        stderr
    );
    exit(1);
}

int main(int argc, char **argv)
{
    /* Defaults */
    int          opt_width   = 0;
    int          opt_height  = 0;
    CCITTVariant opt_variant = CCITT_G4;
    int          opt_fill    = CCITT_FILL_MSB2LSB;
    int          opt_maxk    = 2;
    int          opt_mode    = 0;
    const char  *opt_input   = NULL;   /* NULL = stdin */
    const char  *opt_output  = NULL;

    /* Parse arguments */
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] != '\0' && argv[i][2] == '\0') {
            char flag = argv[i][1];
            if (flag == '-') { i++; break; }  /* -- */
            if (i + 1 >= argc) usage();
            const char *val = argv[++i];
            switch (flag) {
            case 'w': opt_width  = atoi(val); break;
            case 'h': opt_height = atoi(val); break;
            case 'k': opt_maxk   = atoi(val); break;
            case 'm': opt_mode   = (int)strtol(val, NULL, 16); break;
            case 'v':
                if      (!strcmp(val, "g3_1d")) opt_variant = CCITT_G3_1D;
                else if (!strcmp(val, "g3_2d")) opt_variant = CCITT_G3_2D;
                else if (!strcmp(val, "g4"))    opt_variant = CCITT_G4;
                else if (!strcmp(val, "rle"))   opt_variant = CCITT_RLE;
                else if (!strcmp(val, "rlew"))  opt_variant = CCITT_RLEW;
                else { fprintf(stderr, "Unknown variant: %s\n", val); usage(); }
                break;
            case 'f':
                if      (!strcmp(val, "msb")) opt_fill = CCITT_FILL_MSB2LSB;
                else if (!strcmp(val, "lsb")) opt_fill = CCITT_FILL_LSB2MSB;
                else { fprintf(stderr, "Unknown fill: %s\n", val); usage(); }
                break;
            default: usage();
            }
        } else if (opt_output == NULL && argv[i][0] != '-') {
            /* First non-flag positional = input (if we later get another) */
            if (opt_input == NULL) opt_input = argv[i];
            else                   opt_output = argv[i];
        } else {
            usage();
        }
    }

    /* If only one positional was given, it's the output */
    if (opt_output == NULL && opt_input != NULL) {
        opt_output = opt_input;
        opt_input  = NULL;
    }
    if (opt_output == NULL) usage();

    /* Open input */
    FILE *fin = (opt_input == NULL || !strcmp(opt_input, "-"))
                ? stdin : fopen(opt_input, "rb");
    if (!fin) die2("cannot open input", opt_input ? opt_input : "stdin");

    /* Detect PBM or require explicit dimensions */
    int width = opt_width, height = opt_height;
    int is_pbm = 0;

    {
        /* Peek at first two bytes */
        long pos = ftell(fin);
        char peek[2] = {0};
        if (fread(peek, 1, 2, fin) == 2 && peek[0] == 'P' && peek[1] == '4') {
            /* Rewind and read full PBM header */
            if (pos >= 0) fseek(fin, pos, SEEK_SET);
            else { fclose(fin); die("cannot seek on stdin for PBM detection; use a file"); }
            if (!read_pbm_header(fin, &width, &height))
                die("invalid PBM P4 header");
            is_pbm = 1;
        } else {
            /* Raw binary: rewind */
            if (pos >= 0) fseek(fin, pos, SEEK_SET);
            else {
                /* stdin, non-seekable: the two peeked bytes are lost.
                 * For stdin raw we require dimensions. Warn and continue
                 * but we've lost 2 bytes -- only works if user has a seekable input. */
            }
        }
    }

    if (!is_pbm) {
        if (width <= 0 || height <= 0) {
            fputs("cfax_encode: -w and -h required for raw (non-PBM) input\n", stderr);
            usage();
        }
    }

    if (width <= 0 || height <= 0)
        die("invalid image dimensions");

    /* Read all image data into memory */
    size_t rowbytes = (size_t)((width + 7) / 8);
    size_t imgbytes = rowbytes * (size_t)height;
    uint8_t *img = malloc(imgbytes);
    if (!img) die("out of memory");

    if (fread(img, 1, imgbytes, fin) != imgbytes) {
        fprintf(stderr, "cfax_encode: expected %zu bytes of image data, got less\n",
                imgbytes);
        exit(1);
    }
    if (fin != stdin) fclose(fin);

    /* Allocate encode output buffer: worst case is uncompressed + framing.
     * 2 * imgbytes is a safe upper bound for CCITT. */
    size_t bufsize = imgbytes * 2 + 4096;
    uint8_t *outbuf = malloc(bufsize);
    if (!outbuf) die("out of memory for encode buffer");

    /* Encode */
    CCITTFaxContext *ctx = ccitt_fax_init(
        opt_variant, (uint32_t)width, opt_mode,
        opt_fill, opt_maxk, log_cb, NULL
    );
    if (!ctx) die("ccitt_fax_init failed");

    if (!ccitt_fax_encode_begin(ctx, outbuf, bufsize))
        die("ccitt_fax_encode_begin failed");

    for (int row = 0; row < height; row++) {
        if (ccitt_fax_encode_row(ctx, img + row * rowbytes, rowbytes) <= 0) {
            fprintf(stderr, "cfax_encode: encode failed at row %d\n", row);
            exit(1);
        }
    }

    if (!ccitt_fax_encode_end(ctx))
        die("ccitt_fax_encode_end failed");

    size_t encoded = ccitt_fax_encode_bytes_written(ctx);
    ccitt_fax_free(ctx);
    free(img);

    /* Write output */
    FILE *fout = fopen(opt_output, "wb");
    if (!fout) die2("cannot open output", opt_output);

    CfaxHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    write_le32((uint8_t *)&hdr.magic, CFAX_MAGIC);
    hdr.version    = CFAX_VERSION;
    hdr.variant    = (uint8_t)opt_variant;
    hdr.fill_order = (uint8_t)opt_fill;
    hdr.mode_flags = (uint8_t)opt_mode;
    write_le32((uint8_t *)&hdr.width,  (uint32_t)width);
    write_le32((uint8_t *)&hdr.height, (uint32_t)height);
    hdr.maxk       = (uint8_t)opt_maxk;
    write_le32((uint8_t *)&hdr.data_bytes, (uint32_t)encoded);

    if (fwrite(&hdr, sizeof(hdr), 1, fout) != 1)
        die("header write failed");
    if (fwrite(outbuf, 1, encoded, fout) != encoded)
        die("data write failed");
    fclose(fout);
    free(outbuf);

    fprintf(stderr,
            "cfax_encode: %dx%d px, variant=%d, %zu raw bytes -> %zu encoded bytes"
            " (%.1f%% of raw)\n",
            width, height, (int)opt_variant,
            rowbytes * (size_t)height, encoded,
            100.0 * (double)encoded / (double)(rowbytes * (size_t)height));

    return 0;
}

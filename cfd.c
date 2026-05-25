/*
 * cfd - decode a .cfax file to a raw bitonal image.
 *
 * Output formats:
 *   PBM (P4 binary)   written by default, or when -o has .pbm extension
 *   Raw binary        1bpp packed, ceil(width/8)*height bytes, with -r flag
 *
 * Usage:
 *   cfd [options] input.cfax [output]
 *
 *   -r         write raw binary (no PBM header); default is PBM P4
 *   input      input .cfax file, or - for stdin
 *   output     output file, or - / omit for stdout
 *
 * On success, prints image info to stderr.
 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf.h"
#include "cf_file.h"

/* ------------------------------------------------------------------ */
/* Utilities                                                            */
/* ------------------------------------------------------------------ */

static void die(const char *msg)
{
    fprintf(stderr, "cfd: %s\n", msg);
    exit(1);
}

static void die2(const char *msg, const char *detail)
{
    fprintf(stderr, "cfd: %s: %s\n", msg, detail);
    exit(1);
}

static void log_cb(void *ud, ccitt_log_level_t level, const char *module,
                   const char *msg)
{
    (void)ud;
    fprintf(stderr, "[%s] %s\n", level == CCITT_LOG_ERROR ? "E" : "W", msg);
}

/* Read a uint32_t in little-endian order */
static uint32_t read_le32(const uint8_t *src)
{
    return (uint32_t)src[0]
         | ((uint32_t)src[1] << 8)
         | ((uint32_t)src[2] << 16)
         | ((uint32_t)src[3] << 24);
}

static const char *variant_name(uint8_t v)
{
    switch (v) {
    case CCITT_FILE_G3_1D: return "G3_1D";
    case CCITT_FILE_G3_2D: return "G3_2D";
    case CCITT_FILE_G4:    return "G4";
    case CCITT_FILE_RLE:   return "RLE";
    case CCITT_FILE_RLEW:  return "RLEW";
    default:         return "unknown";
    }
}

/* ------------------------------------------------------------------ */
/* Main                                                                 */
/* ------------------------------------------------------------------ */

static void usage(void)
{
    fputs(
        "Usage: cfd [options] input.cfax [output]\n"
        "\n"
        "  -r        write raw binary instead of PBM P4\n"
        "  input     input .cfax file or - for stdin\n"
        "  output    output file or - for stdout (default stdout)\n",
        stderr
    );
    exit(1);
}

int main(int argc, char **argv)
{
    int         opt_raw    = 0;
    const char *opt_input  = NULL;
    const char *opt_output = NULL;   /* NULL = stdout */

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-r")) {
            opt_raw = 1;
        } else if (!strcmp(argv[i], "--")) {
            i++;
            if (i < argc && opt_input  == NULL) opt_input  = argv[i++];
            if (i < argc && opt_output == NULL) opt_output = argv[i++];
            break;
        } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
            usage();
        } else {
            if      (opt_input  == NULL) opt_input  = argv[i];
            else if (opt_output == NULL) opt_output = argv[i];
            else                         usage();
        }
    }

    if (opt_input == NULL) usage();

    /* Open input */
    FILE *fin = (!strcmp(opt_input, "-"))
                ? stdin : fopen(opt_input, "rb");
    if (!fin) die2("cannot open input", opt_input);

    /* Read and validate header */
    ccitt_file_hdr_t hdr;
    if (fread(&hdr, sizeof(hdr), 1, fin) != 1)
        die("failed to read header");

    uint32_t magic = read_le32((uint8_t *)&hdr.magic);
    if (magic != CCITT_FILE_MAGIC)
        die("not a .cfax file (bad magic)");
    if (hdr.version != CCITT_FILE_VERSION) {
        fprintf(stderr, "cfd: unsupported version %u\n", hdr.version);
        exit(1);
    }

    uint32_t width      = read_le32((uint8_t *)&hdr.width);
    uint32_t height     = read_le32((uint8_t *)&hdr.height);
    uint32_t data_bytes = read_le32((uint8_t *)&hdr.data_bytes);

    if (width == 0 || height == 0 || data_bytes == 0)
        die("header has zero dimensions or data length");

    fprintf(stderr,
            "cfd: %ux%u px, variant=%s, fill=%s, mode=0x%x, "
            "%u encoded bytes\n",
            (unsigned)width, (unsigned)height,
            variant_name(hdr.variant),
            hdr.fill_order == CCITT_FILE_FILL_LSB2MSB ? "lsb" : "msb",
            (unsigned)hdr.mode_flags,
            (unsigned)data_bytes);

    /* Read encoded data */
    uint8_t *enc = malloc(data_bytes);
    if (!enc) die("out of memory");
    if (fread(enc, 1, data_bytes, fin) != data_bytes)
        die("truncated encoded data");
    if (fin != stdin) fclose(fin);

    /* Allocate output image */
    size_t rowbytes = (size_t)((width + 7) / 8);
    size_t imgbytes = rowbytes * (size_t)height;
    uint8_t *img = calloc(1, imgbytes);
    if (!img) die("out of memory");

    /* Decode */
    ccitt_ctx_t *ctx = ccitt_init(
        (ccitt_variant_t)hdr.variant,
        width,
        (int)hdr.mode_flags,
        (int)hdr.fill_order,
        (int)hdr.maxk,
        log_cb, NULL
    );
    if (!ctx) die("ccitt_init failed");

    if (!cfd_begin(ctx, enc, data_bytes))
        die("cfd_begin failed");

    int errors = 0;
    for (uint32_t row = 0; row < height; row++) {
        int ret = cfd_row(ctx, img + row * rowbytes, rowbytes);
        if (ret < 0) {
            fprintf(stderr, "cfd: decode error at row %u\n", (unsigned)row);
            errors++;
            if (errors > 10) { fputs("cfd: too many errors, aborting\n", stderr); break; }
        } else if (ret == 0) {
            if (row < height - 1)
                fprintf(stderr, "cfd: premature end of data at row %u\n",
                        (unsigned)row);
            break;
        }
    }

    ccitt_free(ctx);
    free(enc);

    /* Write output */
    FILE *fout = (opt_output == NULL || !strcmp(opt_output, "-"))
                 ? stdout : fopen(opt_output, "wb");
    if (!fout) die2("cannot open output", opt_output);

    if (!opt_raw) {
        /* PBM P4 header */
        fprintf(fout, "P4\n%u %u\n", (unsigned)width, (unsigned)height);
    }

    if (fwrite(img, 1, imgbytes, fout) != imgbytes)
        die("write failed");

    if (fout != stdout) fclose(fout);
    free(img);

    return errors ? 1 : 0;
}

/* -*- mode: c; -*- */

/*
 * cfd — CCITT FAX decoder.
 *
 * Reads a .cfax file, decodes it, and writes a PBM P4 (or raw 1bpp) image.
 *
 * Usage:
 *   cfd [options] input.cfax [output]
 *
 *   -r        write raw binary instead of PBM P4
 *   input     .cfax file or - for stdin
 *   output    output file or - for stdout (default stdout)
 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <faxtiff/faxtiff.h>
#include "cf_file.h"

/* ------------------------------------------------------------------ */
/* Diagnostics                                                          */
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

/* ------------------------------------------------------------------ */
/* Utilities                                                            */
/* ------------------------------------------------------------------ */

static uint32_t read_le32(const uint8_t *src)
{
        return (uint32_t)src[0] | ((uint32_t)src[1] << 8) |
               ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24);
}

static const char *variant_name(uint8_t v)
{
        switch (v) {
        case CF_FILE_G3_1D:  return "G3_1D";
        case CF_FILE_G3_2D:  return "G3_2D";
        case CF_FILE_G4:     return "G4";
        case CF_FILE_RLE:    return "RLE";
        case CF_FILE_RLEW:   return "RLEW";
        default:             return "unknown";
        }
}

/* ------------------------------------------------------------------ */
/* Usage                                                                */
/* ------------------------------------------------------------------ */

static void usage(void)
{
        fputs(
            "Usage: cfd [options] input.cfax [output]\n"
            "\n"
            "  -r        write raw binary instead of PBM P4\n"
            "  input     .cfax file or - for stdin\n"
            "  output    output file or - for stdout (default stdout)\n",
            stderr);
        exit(1);
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
        int opt_raw = 0;

        int opt;
        while ((opt = getopt(argc, argv, "r")) != -1) {
                switch (opt) {
                case 'r': opt_raw = 1; break;
                default:  usage();
                }
        }

        if (optind >= argc) usage();
        const char *opt_input  = argv[optind++];
        const char *opt_output = (optind < argc) ? argv[optind] : 0;

        /* Open and read input */
        FILE *fin = (0 == strcmp(opt_input, "-")) ? stdin
                                                  : fopen(opt_input, "rb");
        if (0 == fin)
                die2("cannot open input", opt_input);

        cf_file_hdr_t hdr;
        if (fread(&hdr, sizeof hdr, 1, fin) != 1)
                die("failed to read header");

        if (read_le32((uint8_t *)&hdr.magic) != CF_FILE_MAGIC)
                die("not a .cfax file (bad magic)");
        if (hdr.version != CF_FILE_VERSION) {
                fprintf(stderr, "cfd: unsupported version %u\n", hdr.version);
                exit(1);
        }

        uint32_t width      = read_le32((uint8_t *)&hdr.width);
        uint32_t height     = read_le32((uint8_t *)&hdr.height);
        uint32_t data_bytes = read_le32((uint8_t *)&hdr.data_bytes);

        if (width == 0 || height == 0 || data_bytes == 0)
                die("header has zero dimensions or data length");

        fprintf(stderr,
            "cfd: %ux%u px, variant=%s, fill=%s, %u encoded bytes\n",
            (unsigned)width, (unsigned)height,
            variant_name(hdr.variant),
            hdr.fill_order == CF_FILE_FILL_LSB2MSB ? "lsb" : "msb",
            (unsigned)data_bytes);

        uint8_t *enc = malloc(data_bytes);
        if (0 == enc) die("out of memory");
        if (fread(enc, 1, data_bytes, fin) != data_bytes)
                die("truncated encoded data");
        if (fin != stdin) fclose(fin);

        /* Build params from header */
        struct faxtiff_params_t p = {
            .variant      = (faxtiff_variant_t)hdr.variant,
            .columns      = (int)width,
            .rows         = (int)height,
            .fill         = (faxtiff_fill_t)hdr.fill_order,
            .maxk         = hdr.maxk ? hdr.maxk : 2,
            .end_of_line  = !(hdr.mode_flags & CF_FILE_MODE_NOEOL),
            .end_of_block = !(hdr.mode_flags & CF_FILE_MODE_NOEOFB),
        };

        struct faxtiff_buffer_t *out = faxtiff_decode((const char *)enc, data_bytes, &p);
        free(enc);

        if (0 == out)
                die("decoding failed");

        /* Write output */
        FILE *fout = (0 == opt_output || 0 == strcmp(opt_output, "-"))
                         ? stdout
                         : fopen(opt_output, "wb");
        if (0 == fout)
                die2("cannot open output", opt_output);

        if (0 == opt_raw)
                fprintf(fout, "P4\n%u %u\n", (unsigned)width, (unsigned)height);

        if (fwrite(out->buf, 1, out->len, fout) != out->len)
                die("write failed");

        if (fout != stdout) fclose(fout);

        free(out->buf);
        free(out);
        return 0;
}

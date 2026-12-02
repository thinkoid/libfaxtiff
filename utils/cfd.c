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

static const char *variant_name(unsigned char v)
{
        switch (v) {
        case CF_FILE_G3_1D:  return "G3_1D";
        case CF_FILE_G3_2D:  return "G3_2D";
        case CF_FILE_G4:     return "G4";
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
        const char *opt_input;
        const char *opt_output;
        FILE *fin;
        FILE *fout;
        cf_file_hdr_buf_t buf;
        cf_file_hdr_t hdr;
        char *enc;
        struct faxtiff_params_t p;
        struct faxtiff_buffer_t *out;

        while ((opt = getopt(argc, argv, "r")) != -1) {
                switch (opt) {
                case 'r': opt_raw = 1; break;
                default:  usage();
                }
        }

        if (optind >= argc) usage();
        opt_input  = argv[optind++];
        opt_output = (optind < argc) ? argv[optind] : 0;

        /* Open and read input */
        fin = (0 == strcmp(opt_input, "-")) ? stdin
                                            : fopen(opt_input, "rb");
        if (0 == fin)
                die2("cannot open input", opt_input);

        if (fread(buf, sizeof buf, 1, fin) != 1)
                die("failed to read header");

        if (!cf_file_hdr_read(buf, &hdr)) {
                fprintf(stderr, "cfd: not a .cfax file or unsupported version\n");
                exit(1);
        }

        if (hdr.width == 0 || hdr.height == 0 || hdr.data_bytes == 0)
                die("header has zero dimensions or data length");

        fprintf(stderr,
            "cfd: %ux%u px, variant=%s, fill=%s, %u encoded bytes\n",
            (unsigned)hdr.width, (unsigned)hdr.height,
            variant_name(hdr.variant),
            hdr.fill_order == CF_FILE_FILL_LSB2MSB ? "lsb" : "msb",
            (unsigned)hdr.data_bytes);

        enc = malloc(hdr.data_bytes);
        if (0 == enc) die("out of memory");
        if (fread(enc, 1, hdr.data_bytes, fin) != hdr.data_bytes)
                die("truncated encoded data");
        if (fin != stdin) fclose(fin);

        /* Build params from header */
        p.variant      = (faxtiff_variant_t)hdr.variant;
        p.columns      = (int)hdr.width;
        p.rows         = (int)hdr.height;
        p.fill         = (faxtiff_fill_t)hdr.fill_order;
        p.maxk         = hdr.maxk ? hdr.maxk : 2;
        p.end_of_line  = !(hdr.mode_flags & CF_FILE_MODE_NOEOL);
        p.end_of_block = !(hdr.mode_flags & CF_FILE_MODE_NOEOFB);

        out = faxtiff_decode(enc, hdr.data_bytes, &p);
        free(enc);

        if (0 == out)
                die("decoding failed");

        /* Write output */
        fout = (0 == opt_output || 0 == strcmp(opt_output, "-"))
                   ? stdout
                   : fopen(opt_output, "wb");
        if (0 == fout)
                die2("cannot open output", opt_output);

        if (0 == opt_raw)
                fprintf(fout, "P4\n%u %u\n", (unsigned)hdr.width, (unsigned)hdr.height);

        if (fwrite(out->buf, 1, out->len, fout) != out->len)
                die("write failed");

        if (fout != stdout) fclose(fout);

        free(out->buf);
        free(out);
        return 0;
}

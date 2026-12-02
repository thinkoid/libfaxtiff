/* -*- mode: c; -*- */

#ifndef CF_H
#define CF_H

/*
 * cf.h — internal header for the standalone CCITT codec.
 *
 * Covers everything internal to the library in one place:
 *   - public-API aliases and mode flags
 *   - codec context definition (cf_ctx_t)
 *   - internal helpers and diagnostic interface
 *   - row-oriented encode/decode API (cfc_*, cfd_*)
 *   - cross-TU declarations for the fax3.c legacy core entry points
 *
 * Not part of the public API.  Nothing under include/ touches this file.
 */

#include <stddef.h>

#include <libfaxtiff/libfaxtiff.h>

#include "fax3.h" /* cf_fill_fn_t, cf_tab_ent_t */

/* ------------------------------------------------------------------ */
/* Public-API aliases                                                  */
/*                                                                     */
/* cf_variant_t and cf_fill_t mirror the public faxtiff_* types so   */
/* that internal code need not spell out the full public names.        */
/* ------------------------------------------------------------------ */

typedef faxtiff_variant_t cf_variant_t;
typedef faxtiff_fill_t    cf_fill_t;

#define CF_G3_1D FAXTIFF_VARIANT_G3_1D
#define CF_G3_2D FAXTIFF_VARIANT_G3_2D
#define CF_G4    FAXTIFF_VARIANT_G4

#define CF_FILL_MSB2LSB FAXTIFF_FILL_MSB2LSB
#define CF_FILL_LSB2MSB FAXTIFF_FILL_LSB2MSB

/* ------------------------------------------------------------------ */
/* Mode flags (internal bitfield)                                      */
/* ------------------------------------------------------------------ */

#define CF_MODE_NORTC  0x0001 /* G3: omit RTC at end of data      */
#define CF_MODE_NOEOL  0x0002 /* G3: no EOL code at end of row    */
#define CF_MODE_NOEOFB 0x0010 /* G4: omit EOFB at end of data     */

/* ------------------------------------------------------------------ */
/* Diagnostic interface                                                */
/* ------------------------------------------------------------------ */

typedef enum {
        CF_LOG_WARNING,
        CF_LOG_ERROR
} cf_log_level_t;

/* Emit a diagnostic to stderr. */
void cf_log(cf_log_level_t level, const char *module, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

/* ------------------------------------------------------------------ */
/* Encoding tag — tracks 1D/2D row alternation for G3-2D              */
/* ------------------------------------------------------------------ */

typedef enum { G3_1D, G3_2D } Ttag;

/* ------------------------------------------------------------------ */
/* Codec context                                                       */
/*                                                                     */
/* Derived from Fax3BaseState / Fax3CodecState in libtiff/tif_fax3.c, */
/* with all tif_dir.* and TIFFCodec vtable fields removed.            */
/* ------------------------------------------------------------------ */

typedef struct cf_ctx_s {
        /* --- geometry (set at init, immutable during encode/decode) --- */
        unsigned rowpixels; /* pixels per row                            */
        ptrdiff_t rowbytes; /* bytes per row = ceil(rowpixels/8)         */

        /* --- mode (set at init) --- */
        int rw_mode;           /* 0 = decode, 1 = encode                */
        int mode;              /* CF_MODE_* flags                        */
        cf_variant_t variant;
        unsigned groupoptions; /* GROUP3OPT_* bits                       */

        /* --- bit-reversal table pointer (set at init) --- */
        const unsigned char *bitmap;

        /* --- decoder state --- */
        unsigned data; /* current bit accumulator                        */
        int bit;       /* bits available in data                         */
        int EOLcnt;
        int eofReachedCount;
        int eolReachedCount;
        int unexpectedReachedCount;
        cf_fill_fn_t fill; /* run-to-bitmap fill function              */
        unsigned *runs;       /* run-length array (alloc'd at setup)      */
        unsigned nruns;       /* allocated entries per half               */
        unsigned *refruns;    /* reference line runs                      */
        unsigned *curruns;    /* current line runs                        */

        /* --- encoder state --- */
        Ttag tag;               /* current encoding state (1D/2D)        */
        char *refline;          /* reference line for 2D encoding         */
        int k;                  /* rows remaining for 2D encoding         */
        int maxk;               /* K factor                               */

        /* --- shared per-call I/O cursor (decode and encode) --- */
        char *rawcp; /* current position in raw buffer                    */
        ptrdiff_t rawcc; /* bytes remaining in raw buffer                 */

        /* --- encode-side output tracking --- */
        char *enc_buf_start; /* base of encode output buffer              */
        size_t enc_buf_len;     /* total encode buffer size               */

        /* --- row counter (for diagnostics) --- */
        int line;

} cf_ctx_s;

typedef struct cf_ctx_s cf_ctx_t;

/* ------------------------------------------------------------------ */
/* Context lifecycle                                                   */
/* ------------------------------------------------------------------ */

/*
 * Allocate and initialise a codec context.
 *
 *   variant    - encoding variant
 *   width      - image width in pixels
 *   mode_flags - bitfield of CF_MODE_* flags
 *   fill_order - CF_FILL_MSB2LSB or CF_FILL_LSB2MSB
 *   maxk       - K factor for G3_2D (2 for <=200 lpi, 4 for >200 lpi;
 *                ignored for other variants; pass 2 if unsure)
 *
 * Returns NULL on allocation failure.  Diagnostics go to stderr.
 */
cf_ctx_t *cf_init(cf_variant_t variant, unsigned width, int mode_flags,
                  int fill_order, int maxk);

void cf_free(cf_ctx_t *ctx);

/* ------------------------------------------------------------------ */
/* Internal helpers                                                    */
/* ------------------------------------------------------------------ */

/* Bit-reversal table accessor. */
const unsigned char *cf_bit_rev_table(int reversed);

/* ------------------------------------------------------------------ */
/* Row-oriented decode API                                             */
/* ------------------------------------------------------------------ */

/*
 * Prepare context for decoding a new strip/page.
 * Must be called once before the first cfd_line() of each strip.
 * src/srclen: compressed input buffer for the entire strip.
 * Returns 0 on error.
 */
int cfd_begin(cf_ctx_t *ctx, const char *src, size_t srclen);

/*
 * Decode one row into dst (at least ceil(width/8) bytes).
 * Returns  1 on success.
 * Returns  0 at end of input (clean stop).
 * Returns -1 on decoding error.
 */
int cfd_line(cf_ctx_t *ctx, char *dst, size_t dstlen);

/* ------------------------------------------------------------------ */
/* Row-oriented encode API                                             */
/* ------------------------------------------------------------------ */

/*
 * Prepare context for encoding a new strip/page.
 * Must be called once before the first cfc_line().
 * dst/dstlen: output buffer for the entire strip.
 * A safe upper bound for dstlen is 2 * ceil(width/8) * nrows bytes.
 * Returns 0 on error.
 */
int cfc_begin(cf_ctx_t *ctx, char *dst, size_t dstlen);

/*
 * Encode one row from src (ceil(width/8) bytes of 1bpp packed pixels).
 * Returns 1 on success, 0 on output buffer overflow, -1 on error.
 */
int cfc_line(cf_ctx_t *ctx, const char *src, size_t srclen);

/*
 * Finalise encoding (flush RTC / trailing bits).
 * After this call cfc_bytes_written() is valid.
 * Returns 1 on success, 0 on output buffer overflow.
 */
int cfc_end(cf_ctx_t *ctx);

/* Bytes written into the encode output buffer after cfc_end(). */
size_t cfc_bytes_written(const cf_ctx_t *ctx);

/* ------------------------------------------------------------------ */
/* Cross-TU declarations: legacy core entry points in fax3.c          */
/* ------------------------------------------------------------------ */

int cfd_setup(cf_ctx_t *sp);
int cfd_pre(cf_ctx_t *sp, unsigned short s);
int cfd_line_1d(cf_ctx_t *sp, char *buf, ptrdiff_t occ, unsigned short s);
int cfd_line_2d(cf_ctx_t *sp, char *buf, ptrdiff_t occ, unsigned short s);
int cfd_line_g4(cf_ctx_t *sp, char *buf, ptrdiff_t occ, unsigned short s);
int cfc_pre(cf_ctx_t *sp, unsigned short s);
int cfc_line_g3(cf_ctx_t *sp, const char *bp, ptrdiff_t cc, unsigned short s);
int cfc_post_g3(cf_ctx_t *sp);
int cfc_line_g4(cf_ctx_t *sp, const char *bp, ptrdiff_t cc, unsigned short s);
int cfc_post_g4(cf_ctx_t *sp);

#endif /* CF_H */

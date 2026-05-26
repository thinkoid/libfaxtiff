#ifndef CF_CTX_H
#define CF_CTX_H

/*
 * Internal codec state.  Not part of the public API.
 *
 * Derived from Fax3BaseState / Fax3CodecState in libtiff/tif_fax3.c, with
 * all tif_dir.* and TIFFCodec vtable fields removed.
 */

#include "cf.h"
#include "cf_types.h"
#include "fax3.h"          /* TIFFFaxFillFunc, TIFFFaxTabEnt */

/* ------------------------------------------------------------------ */
/* Encoding tag type (1D vs 2D row)                                    */
/* ------------------------------------------------------------------ */

typedef enum { G3_1D, G3_2D } Ttag;

/* ------------------------------------------------------------------ */
/* Log level (internal use only)                                       */
/* ------------------------------------------------------------------ */

typedef enum {
    CF_LOG_WARNING,
    CF_LOG_ERROR,
} cf_log_level_t;

/* ------------------------------------------------------------------ */
/* Combined base + codec state (mirrors Fax3CodecState)                */
/* ------------------------------------------------------------------ */

typedef struct cf_ctx_s {
    /* --- geometry (set at init, immutable during encode/decode) --- */
    uint32_t        rowpixels;      /* pixels per row */
    tmsize_t        rowbytes;       /* bytes per row = ceil(rowpixels/8) */

    /* --- mode (set at init) --- */
    int             rw_mode;        /* 0 = decode, 1 = encode */
    int             mode;           /* CF_MODE_* flags */
    cf_variant_t    variant;
    uint32_t        groupoptions;   /* GROUP3OPT_* bits */

    /* --- bit-reversal table pointer (set at init) --- */
    const unsigned char *bitmap;

    /* --- decoder state --- */
    uint32_t        data;           /* current bit accumulator */
    int             bit;            /* bits available in data */
    int             EOLcnt;
    int             eofReachedCount;
    int             eolReachedCount;
    int             unexpectedReachedCount;
    TIFFFaxFillFunc fill;           /* run-to-bitmap fill function */
    uint32_t       *runs;           /* run-length array (alloc'd at setup) */
    uint32_t        nruns;          /* allocated entries per half */
    uint32_t       *refruns;        /* reference line runs */
    uint32_t       *curruns;        /* current line runs */

    /* --- encoder state --- */
    Ttag            tag;            /* current encoding state (1D/2D) */
    unsigned char  *refline;        /* reference line for 2D encoding */
    int             k;              /* rows remaining for 2D encoding */
    int             maxk;           /* K factor */

    /* --- shared decode/encode per-call I/O cursor --- */
    /*
     * For decoding: set by cfd_begin(), advanced per row.
     * For encoding: set by cfc_begin(), advanced per row.
     */
    uint8_t        *rawcp;          /* current position in raw buffer */
    tmsize_t        rawcc;          /* bytes remaining in raw buffer */

    /* --- encode-side output tracking --- */
    uint8_t        *enc_buf_start;  /* base of encode output buffer */
    size_t          enc_buf_len;    /* total encode buffer size */

    /* --- row counter (for diagnostics) --- */
    int             line;

} cf_ctx_s;
/* cf_ctx_t is typedef'd in cf.h as struct cf_ctx_s */

/* ------------------------------------------------------------------ */
/* Internal helpers used across translation units                      */
/* ------------------------------------------------------------------ */

/* Emit a diagnostic to stderr. */
void cf_log(cf_log_level_t level,
               const char *module, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/* Allocate and initialise run arrays; returns 0 on failure. */
int cf_setup_runs(cf_ctx_t *ctx, int needs_refline);

/* Free run arrays and reference line. */
void cf_free_runs(cf_ctx_t *ctx);

/* Bit reversal table accessor (implemented in ccitt.c) */
const unsigned char *cf_bit_rev_table(int reversed);

/* Cross-TU declarations: codec entry points defined in fax3.c */
int Fax3SetupState(cf_ctx_t *sp);
int Fax3PreDecode(cf_ctx_t *sp, uint16_t s);
int Fax3Decode1D(cf_ctx_t *sp, uint8_t *buf, tmsize_t occ, uint16_t s);
int Fax3Decode2D(cf_ctx_t *sp, uint8_t *buf, tmsize_t occ, uint16_t s);
int Fax4Decode(cf_ctx_t *sp, uint8_t *buf, tmsize_t occ, uint16_t s);
int Fax3DecodeRLE(cf_ctx_t *sp, uint8_t *buf, tmsize_t occ, uint16_t s);
int Fax3PreEncode(cf_ctx_t *sp, uint16_t s);
int Fax3Encode(cf_ctx_t *sp, uint8_t *bp, tmsize_t cc, uint16_t s);
int Fax3PostEncode(cf_ctx_t *sp);
int Fax4Encode(cf_ctx_t *sp, uint8_t *bp, tmsize_t cc, uint16_t s);
int Fax4PostEncode(cf_ctx_t *sp);

#endif /* CF_CTX_H */

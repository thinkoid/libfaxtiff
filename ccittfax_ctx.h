#ifndef CCITTFAX_CTX_H
#define CCITTFAX_CTX_H

/*
 * Internal codec state.  Not part of the public API.
 *
 * Derived from Fax3BaseState / Fax3CodecState in libtiff/tif_fax3.c, with
 * all tif_dir.* and TIFFCodec vtable fields removed.
 */

#include "ccittfax.h"
#include "ccittfax_types.h"
#include "fax3.h"          /* TIFFFaxFillFunc, TIFFFaxTabEnt */

/* ------------------------------------------------------------------ */
/* Encoding tag type (1D vs 2D row)                                    */
/* ------------------------------------------------------------------ */

typedef enum { G3_1D, G3_2D } Ttag;

/* ------------------------------------------------------------------ */
/* Combined base + codec state (mirrors Fax3CodecState)                */
/* ------------------------------------------------------------------ */

typedef struct CCITTFaxContext_s {
    /* --- geometry (set at init, immutable during encode/decode) --- */
    uint32_t        rowpixels;      /* pixels per row */
    tmsize_t        rowbytes;       /* bytes per row = ceil(rowpixels/8) */

    /* --- mode (set at init) --- */
    int             rw_mode;        /* 0 = decode, 1 = encode */
    int             mode;           /* CCITT_MODE_* flags */
    CCITTVariant    variant;
    uint32_t        groupoptions;   /* GROUP3OPT_* bits */

    /* --- bit-reversal table pointer (set at init) --- */
    const unsigned char *bitmap;

    /* --- diagnostic callback (may be NULL) --- */
    CCITTLogFn      logfn;
    void           *userdata;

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
     * For decoding: set by ccitt_fax_decode_begin(), advanced per row.
     * For encoding: set by ccitt_fax_encode_begin(), advanced per row.
     */
    uint8_t        *rawcp;          /* current position in raw buffer */
    tmsize_t        rawcc;          /* bytes remaining in raw buffer */

    /* --- encode-side output tracking --- */
    uint8_t        *enc_buf_start;  /* base of encode output buffer */
    size_t          enc_buf_len;    /* total encode buffer size */

    /* --- row counter (for diagnostics) --- */
    int             line;

} CCITTFaxContext_s;
/* CCITTFaxContext is typedef'd in ccittfax.h as struct CCITTFaxContext_s */

/* ------------------------------------------------------------------ */
/* Internal helpers used across translation units                      */
/* ------------------------------------------------------------------ */

/* Emit a diagnostic through the context callback (no-op if logfn == NULL). */
void ccitt_log(const CCITTFaxContext *ctx, CCITTLogLevel level,
               const char *module, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

/* Allocate and initialise run arrays; returns 0 on failure. */
int ccitt_setup_runs(CCITTFaxContext *ctx, int needs_refline);

/* Free run arrays and reference line. */
void ccitt_free_runs(CCITTFaxContext *ctx);

/* Bit reversal table accessor (implemented in ccittfax.c) */
const unsigned char *ccitt_bit_rev_table(int reversed);

/* Cross-TU declarations: codec entry points defined in fax3.c */
int Fax3SetupState(CCITTFaxContext *sp);
int Fax3PreDecode(CCITTFaxContext *sp, uint16_t s);
int Fax3Decode1D(CCITTFaxContext *sp, uint8_t *buf, tmsize_t occ, uint16_t s);
int Fax3Decode2D(CCITTFaxContext *sp, uint8_t *buf, tmsize_t occ, uint16_t s);
int Fax4Decode(CCITTFaxContext *sp, uint8_t *buf, tmsize_t occ, uint16_t s);
int Fax3DecodeRLE(CCITTFaxContext *sp, uint8_t *buf, tmsize_t occ, uint16_t s);
int Fax3PreEncode(CCITTFaxContext *sp, uint16_t s);
int Fax3Encode(CCITTFaxContext *sp, uint8_t *bp, tmsize_t cc, uint16_t s);
int Fax3PostEncode(CCITTFaxContext *sp);
int Fax4Encode(CCITTFaxContext *sp, uint8_t *bp, tmsize_t cc, uint16_t s);
int Fax4PostEncode(CCITTFaxContext *sp);

#endif /* CCITTFAX_CTX_H */

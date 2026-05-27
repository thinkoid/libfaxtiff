/* -*- mode: c; -*- */

/*
 * cf.c — internal row-oriented codec API and public interface.
 *
 * Owns:
 *   - context lifecycle (cf_init, cf_free)
 *   - bit-reversal tables and accessor
 *   - diagnostic helper (cf_log)
 *   - row-oriented decode: cfd_begin, cfd_row
 *   - row-oriented encode: cfc_begin, cfc_row, cfc_end, cfc_bytes_written
 *   - public buffer-at-a-time interface: cfc(), cfd(), cf_version()
 *
 * The actual encode/decode logic lives in fax3.c.
 */

#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <faxtiff/faxtiff.h>

#include "cf.h"
#include "cf_ctx.h"
#include "cf_types.h"
#include "fax3.h"

/* ------------------------------------------------------------------ */
/* Forward declarations for internal functions in fax3.c               */
/* ------------------------------------------------------------------ */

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

/* ------------------------------------------------------------------ */
/* Bit-reversal tables (from libtiff/tif_swab.c)                       */
/* ------------------------------------------------------------------ */

static const unsigned char BitRevTable[256] = {
    0x00, 0x80, 0x40, 0xc0, 0x20, 0xa0, 0x60, 0xe0, 0x10, 0x90, 0x50, 0xd0,
    0x30, 0xb0, 0x70, 0xf0, 0x08, 0x88, 0x48, 0xc8, 0x28, 0xa8, 0x68, 0xe8,
    0x18, 0x98, 0x58, 0xd8, 0x38, 0xb8, 0x78, 0xf8, 0x04, 0x84, 0x44, 0xc4,
    0x24, 0xa4, 0x64, 0xe4, 0x14, 0x94, 0x54, 0xd4, 0x34, 0xb4, 0x74, 0xf4,
    0x0c, 0x8c, 0x4c, 0xcc, 0x2c, 0xac, 0x6c, 0xec, 0x1c, 0x9c, 0x5c, 0xdc,
    0x3c, 0xbc, 0x7c, 0xfc, 0x02, 0x82, 0x42, 0xc2, 0x22, 0xa2, 0x62, 0xe2,
    0x12, 0x92, 0x52, 0xd2, 0x32, 0xb2, 0x72, 0xf2, 0x0a, 0x8a, 0x4a, 0xca,
    0x2a, 0xaa, 0x6a, 0xea, 0x1a, 0x9a, 0x5a, 0xda, 0x3a, 0xba, 0x7a, 0xfa,
    0x06, 0x86, 0x46, 0xc6, 0x26, 0xa6, 0x66, 0xe6, 0x16, 0x96, 0x56, 0xd6,
    0x36, 0xb6, 0x76, 0xf6, 0x0e, 0x8e, 0x4e, 0xce, 0x2e, 0xae, 0x6e, 0xee,
    0x1e, 0x9e, 0x5e, 0xde, 0x3e, 0xbe, 0x7e, 0xfe, 0x01, 0x81, 0x41, 0xc1,
    0x21, 0xa1, 0x61, 0xe1, 0x11, 0x91, 0x51, 0xd1, 0x31, 0xb1, 0x71, 0xf1,
    0x09, 0x89, 0x49, 0xc9, 0x29, 0xa9, 0x69, 0xe9, 0x19, 0x99, 0x59, 0xd9,
    0x39, 0xb9, 0x79, 0xf9, 0x05, 0x85, 0x45, 0xc5, 0x25, 0xa5, 0x65, 0xe5,
    0x15, 0x95, 0x55, 0xd5, 0x35, 0xb5, 0x75, 0xf5, 0x0d, 0x8d, 0x4d, 0xcd,
    0x2d, 0xad, 0x6d, 0xed, 0x1d, 0x9d, 0x5d, 0xdd, 0x3d, 0xbd, 0x7d, 0xfd,
    0x03, 0x83, 0x43, 0xc3, 0x23, 0xa3, 0x63, 0xe3, 0x13, 0x93, 0x53, 0xd3,
    0x33, 0xb3, 0x73, 0xf3, 0x0b, 0x8b, 0x4b, 0xcb, 0x2b, 0xab, 0x6b, 0xeb,
    0x1b, 0x9b, 0x5b, 0xdb, 0x3b, 0xbb, 0x7b, 0xfb, 0x07, 0x87, 0x47, 0xc7,
    0x27, 0xa7, 0x67, 0xe7, 0x17, 0x97, 0x57, 0xd7, 0x37, 0xb7, 0x77, 0xf7,
    0x0f, 0x8f, 0x4f, 0xcf, 0x2f, 0xaf, 0x6f, 0xef, 0x1f, 0x9f, 0x5f, 0xdf,
    0x3f, 0xbf, 0x7f, 0xff};

static const unsigned char NoBitRevTable[256] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b,
    0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23,
    0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b,
    0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47,
    0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53,
    0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f,
    0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b,
    0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77,
    0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83,
    0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f,
    0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b,
    0x9c, 0x9d, 0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3,
    0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf,
    0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb,
    0xcc, 0xcd, 0xce, 0xcf, 0xd0, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7,
    0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf, 0xe0, 0xe1, 0xe2, 0xe3,
    0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef,
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb,
    0xfc, 0xfd, 0xfe, 0xff};

/* Called from fax3.c — returns the appropriate byte-reversal lookup table. */
const unsigned char *cf_bit_rev_table(int reversed)
{
        return reversed ? BitRevTable : NoBitRevTable;
}

/* ------------------------------------------------------------------ */
/* Diagnostic helper                                                    */
/* ------------------------------------------------------------------ */

void cf_log(cf_log_level_t level, const char *module, const char *fmt, ...)
{
        va_list ap;
        va_start(ap, fmt);
        fprintf(stderr, "[%s] %s: ", level == CF_LOG_ERROR ? "E" : "W", module);
        vfprintf(stderr, fmt, ap);
        fputc('\n', stderr);
        va_end(ap);
}

/* ------------------------------------------------------------------ */
/* Context lifecycle                                                    */
/* ------------------------------------------------------------------ */

cf_ctx_t *cf_init(
    cf_variant_t variant, uint32_t width, int mode_flags, int fill_order,
    int maxk)
{
        cf_ctx_t *sp = calloc(1, sizeof(cf_ctx_t));
        if(0 == sp)
                return 0;

        sp->variant = variant;
        sp->rowpixels = width;
        sp->rowbytes = (tmsize_t)((width + 7) / 8);
        sp->mode = mode_flags;
        sp->fill = _TIFFFax3fillruns;

        /* Bit reversal: decoder does its own reversal, so for decode we want
         * the reversed table (MSB2LSB storage → LSB2MSB bit order for the FSM).
         * Match libtiff behaviour: reversed = (fill_order !=
         * FILLORDER_LSB2MSB). */
        sp->bitmap = (fill_order == CF_FILL_LSB2MSB) ? NoBitRevTable
                                                     : BitRevTable;

        /* groupoptions: used by Fax3SetupState to decide whether a refline
         * is needed and by is2DEncoding() macro. */
        switch(variant) {
        case CF_G3_2D:
                sp->groupoptions = GROUP3OPT_2DENCODING;
                sp->maxk = (maxk > 0) ? maxk : 2;
                break;
        case CF_G4:
                sp->groupoptions = 0;
                sp->maxk = 0;
                break;
        case CF_RLE:
                sp->mode |= CF_MODE_NOEOL | CF_MODE_BYTEALIGN;
                sp->maxk = 0;
                break;
        case CF_RLEW:
                sp->mode |= CF_MODE_NOEOL | CF_MODE_WORDALIGN;
                sp->maxk = 0;
                break;
        default: /* CF_G3_1D */
                sp->groupoptions = 0;
                sp->maxk = 0;
                break;
        }

        if(0 == Fax3SetupState(sp)) {
                free(sp);
                return 0;
        }

        return sp;
}

void cf_free(cf_ctx_t *sp)
{
        if(0 == sp)
                return;
        free(sp->runs);
        free(sp->refline);
        free(sp);
}

/* ------------------------------------------------------------------ */
/* Decode                                                               */
/* ------------------------------------------------------------------ */

int cfd_begin(cf_ctx_t *sp, const uint8_t *src, size_t srclen)
{
        assert(sp);
        /* Cast away const: the cursor is written back via UNCACHE_STATE, but
         * the underlying bytes are never modified during decode. */
        sp->rawcp = (uint8_t *)(uintptr_t)src;
        sp->rawcc = (tmsize_t)srclen;

        /* Reset per-strip counters */
        sp->eofReachedCount = 0;
        sp->eolReachedCount = 0;
        sp->unexpectedReachedCount = 0;

        return Fax3PreDecode(sp, 0);
}

int cfd_row(cf_ctx_t *sp, uint8_t *dst, size_t dstlen)
{
        assert(sp);
        if(sp->rawcc <= 0)
                return 0; /* clean end of input */

        int ret;
        switch(sp->variant) {
        case CF_G3_2D:
                ret = Fax3Decode2D(sp, dst, (tmsize_t)dstlen, 0);
                break;
        case CF_G4:
                ret = Fax4Decode(sp, dst, (tmsize_t)dstlen, 0);
                break;
        case CF_RLE:
        case CF_RLEW:
                ret = Fax3DecodeRLE(sp, dst, (tmsize_t)dstlen, 0);
                break;
        default: /* CF_G3_1D */
                ret = Fax3Decode1D(sp, dst, (tmsize_t)dstlen, 0);
                break;
        }
        sp->line++;
        return ret;
}

/* ------------------------------------------------------------------ */
/* Encode                                                               */
/* ------------------------------------------------------------------ */

int cfc_begin(cf_ctx_t *sp, uint8_t *dst, size_t dstlen)
{
        assert(sp);
        sp->rawcp = dst;
        sp->rawcc = (tmsize_t)dstlen;
        sp->enc_buf_start = dst;
        sp->enc_buf_len = dstlen;

        return Fax3PreEncode(sp, 0);
}

int cfc_row(cf_ctx_t *sp, const uint8_t *src, size_t srclen)
{
        assert(sp);
        int ret;
        switch(sp->variant) {
        case CF_G4:
                ret = Fax4Encode(
                    sp, (uint8_t *)(uintptr_t)src, (tmsize_t)srclen, 0);
                break;
        default:
                ret = Fax3Encode(
                    sp, (uint8_t *)(uintptr_t)src, (tmsize_t)srclen, 0);
                break;
        }
        sp->line++;
        return ret;
}

int cfc_end(cf_ctx_t *sp)
{
        assert(sp);
        int ret;
        switch(sp->variant) {
        case CF_G4:
                ret = Fax4PostEncode(sp);
                break;
        default:
                ret = Fax3PostEncode(sp);
                break;
        }
        return ret;
}

size_t cfc_bytes_written(const cf_ctx_t *sp)
{
        assert(sp);
        if(0 == sp->enc_buf_start)
                return 0;
        /* rawcp has been advanced past the last byte written. */
        return (size_t)(sp->rawcp - sp->enc_buf_start);
}

/* ------------------------------------------------------------------ */
/* Version                                                              */
/* ------------------------------------------------------------------ */

#define STR_(x) #x
#define STR(x)  STR_(x)

const char *
faxtiff_version(void)
{
#ifdef VERSION
        return STR(VERSION);
#else
        return "unknown";
#endif
}

/* ------------------------------------------------------------------ */
/* Parameter validation                                                 */
/* ------------------------------------------------------------------ */

/*
 * Validate faxtiff_params_t.  Returns 0 and emits a diagnostic on any
 * invalid combination, 1 if the parameters are acceptable.
 *
 * G4 (T.6 MMR) requires end_of_block=1.  The decoder's EXPAND2D macro
 * consumes bits speculatively and relies on the EOFB (two trailing EOL
 * codewords) to detect clean end-of-stream.  Without it the decoder
 * exhausts the input buffer mid-row and returns an error.  A row-count
 * termination strategy would require rewriting the decoder's inner loop;
 * end_of_block=0 is therefore unsupported for G4.
 */
static int
validate_params(const struct faxtiff_params_t *p)
{
        if(0 == p) {
                fprintf(stderr, "faxtiff: null params\n");
                return 0;
        }
        if(p->columns <= 0 || p->rows <= 0) {
                fprintf(stderr, "faxtiff: columns and rows must be > 0\n");
                return 0;
        }
        if(p->variant == FAXTIFF_VARIANT_G4 && !p->end_of_block) {
                fprintf(stderr,
                    "faxtiff: end_of_block=0 is not supported for G4 "
                    "(the decoder requires EOFB to terminate cleanly)\n");
                return 0;
        }
        return 1;
}

/* ------------------------------------------------------------------ */
/* Internal helpers                                                     */
/* ------------------------------------------------------------------ */

/*
 * Translate public faxtiff_params_t into the CF_MODE_* bitfield expected
 * by cf_init().  The public API expresses intent (end_of_line, end_of_block);
 * the internal API expresses negations (NOEOL, NORTC, NOEOFB).
 */
static int
params_to_mode(const struct faxtiff_params_t *p)
{
        int mode = 0;

        if(!p->end_of_line) {
                mode |= CF_MODE_NORTC;
                mode |= CF_MODE_NOEOL;
        }
        if(!p->end_of_block)
                mode |= CF_MODE_NOEOFB;

        switch(p->variant) {
        case FAXTIFF_VARIANT_RLE:
                mode |= CF_MODE_BYTEALIGN;
                break;
        case FAXTIFF_VARIANT_RLEW:
                mode |= CF_MODE_WORDALIGN;
                break;
        default:
                break;
        }

        return mode;
}

static struct faxtiff_buffer_t *
make_buffer(size_t cap)
{
        struct faxtiff_buffer_t *b = calloc(1, sizeof *b);
        if(0 == b)
                return 0;
        b->buf = calloc(1, cap);
        if(0 == b->buf) {
                free(b);
                return 0;
        }
        b->cap = cap;
        b->len = 0;
        return b;
}

/* ------------------------------------------------------------------ */
/* faxtiff_encode                                                       */
/* ------------------------------------------------------------------ */

struct faxtiff_buffer_t *
faxtiff_encode(const char *src, const struct faxtiff_params_t *params)
{
        cf_ctx_t               *ctx = 0;
        struct faxtiff_buffer_t *out = 0;
        size_t                   rb, bufsz;
        int                      r;

        if(0 == src || 0 == validate_params(params))
                return 0;

        rb    = ((size_t)params->columns + 7) / 8;
        bufsz = rb * (size_t)params->rows * 2 + 1024;

        ctx = cf_init(
            params->variant,
            (uint32_t)params->columns,
            params_to_mode(params),
            (int)params->fill,
            params->maxk > 0 ? params->maxk : 2);
        if(0 == ctx) {
                fprintf(stderr, "faxtiff_encode: cf_init failed\n");
                return 0;
        }

        out = make_buffer(bufsz);
        if(0 == out) {
                fprintf(stderr, "faxtiff_encode: malloc: %s\n", strerror(errno));
                cf_free(ctx);
                return 0;
        }

        if(0 == cfc_begin(ctx, (uint8_t *)out->buf, bufsz)) {
                fprintf(stderr, "faxtiff_encode: cfc_begin failed\n");
                goto err;
        }

        for(r = 0; r < params->rows; r++) {
                const uint8_t *row = (const uint8_t *)src + (size_t)r * rb;
                if(cfc_row(ctx, row, rb) != 1) {
                        fprintf(stderr,
                            "faxtiff_encode: cfc_row failed at row %d\n", r);
                        goto err;
                }
        }

        if(0 == cfc_end(ctx)) {
                fprintf(stderr, "faxtiff_encode: cfc_end failed\n");
                goto err;
        }

        out->len = cfc_bytes_written(ctx);
        cf_free(ctx);
        return out;

err:
        cf_free(ctx);
        free(out->buf);
        free(out);
        return 0;
}

/* ------------------------------------------------------------------ */
/* faxtiff_decode                                                       */
/* ------------------------------------------------------------------ */

struct faxtiff_buffer_t *
faxtiff_decode(const char *src, size_t srclen,
               const struct faxtiff_params_t *params)
{
        cf_ctx_t               *ctx = 0;
        struct faxtiff_buffer_t *out = 0;
        size_t                   rb, outbytes;
        int                      r;

        if(0 == src || 0 == validate_params(params))
                return 0;

        rb       = ((size_t)params->columns + 7) / 8;
        outbytes = rb * (size_t)params->rows;

        ctx = cf_init(
            params->variant,
            (uint32_t)params->columns,
            params_to_mode(params),
            (int)params->fill,
            params->maxk > 0 ? params->maxk : 2);
        if(0 == ctx) {
                fprintf(stderr, "faxtiff_decode: cf_init failed\n");
                return 0;
        }

        out = make_buffer(outbytes);
        if(0 == out) {
                fprintf(stderr, "faxtiff_decode: malloc: %s\n", strerror(errno));
                cf_free(ctx);
                return 0;
        }

        if(0 == cfd_begin(ctx, (const uint8_t *)src, srclen)) {
                fprintf(stderr, "faxtiff_decode: cfd_begin failed\n");
                goto err;
        }

        for(r = 0; r < params->rows; r++) {
                uint8_t *row = (uint8_t *)out->buf + (size_t)r * rb;
                int rc = cfd_row(ctx, row, rb);
                if(rc < 0) {
                        fprintf(stderr,
                            "faxtiff_decode: decode error at row %d\n", r);
                        goto err;
                }
                if(rc == 0)
                        break; /* clean end of stream before params->rows */
        }

        out->len = outbytes;
        cf_free(ctx);
        return out;

err:
        cf_free(ctx);
        free(out->buf);
        free(out);
        return 0;
}

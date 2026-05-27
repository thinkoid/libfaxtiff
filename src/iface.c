/* -*- mode: c; -*- */

/*
 * Public interface implementation.
 *
 * Translates the cf_params_t / cf_buffer_t API into calls to the
 * internal row-oriented codec (cf_init, cfc_begin/row/end, cfd_begin/row).
 */

#include <ccittfax/ccittfax.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf.h"
#include "cf_ctx.h"

/* ------------------------------------------------------------------ */
/* Version                                                              */
/* ------------------------------------------------------------------ */

#define STR_(x) #x
#define STR(x)  STR_(x)

const char *
cf_version(void)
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
 * Validate cf_params_t.  Returns 0 and emits a diagnostic on any invalid
 * combination, 1 if the parameters are acceptable.
 *
 * G4 (T.6 MMR) requires end_of_block=1.  The decoder's EXPAND2D macro
 * consumes bits speculatively and relies on the EOFB (two trailing EOL
 * codewords) to detect clean end-of-stream.  Without it the decoder
 * exhausts the input buffer mid-row and returns an error.  A row-count
 * termination strategy would require rewriting the decoder's inner loop;
 * end_of_block=0 is therefore unsupported for G4.
 */
static int
validate_params(const struct cf_params_t *p)
{
        if (!p) {
                fprintf(stderr, "ccittfax: null params\n");
                return 0;
        }
        if (p->columns <= 0 || p->rows <= 0) {
                fprintf(stderr, "ccittfax: columns and rows must be > 0\n");
                return 0;
        }
        if (p->variant == CF_VARIANT_G4 && !p->end_of_block) {
                fprintf(stderr,
                    "ccittfax: end_of_block=0 is not supported for G4 "
                    "(the decoder requires EOFB to terminate cleanly)\n");
                return 0;
        }
        return 1;
}

/* ------------------------------------------------------------------ */
/* Internal helpers                                                     */
/* ------------------------------------------------------------------ */

/*
 * Translate public cf_params_t into the CF_MODE_* bitfield expected by
 * cf_init().  The public API expresses intent (end_of_line, end_of_block);
 * the internal API expresses negations (NOEOL, NORTC, NOEOFB).
 */
static int
params_to_mode(const struct cf_params_t *p)
{
        int mode = 0;

        if (!p->end_of_line) {
                mode |= CF_MODE_NORTC;
                mode |= CF_MODE_NOEOL;
        }
        if (!p->end_of_block)
                mode |= CF_MODE_NOEOFB;

        switch (p->variant) {
        case CF_VARIANT_RLE:
                mode |= CF_MODE_BYTEALIGN;
                break;
        case CF_VARIANT_RLEW:
                mode |= CF_MODE_WORDALIGN;
                break;
        default:
                break;
        }

        return mode;
}

static struct cf_buffer_t *
make_buffer(size_t cap)
{
        struct cf_buffer_t *b = calloc(1, sizeof *b);
        if (!b)
                return 0;
        b->buf = calloc(1, cap);
        if (!b->buf) {
                free(b);
                return 0;
        }
        b->cap = cap;
        b->len = 0;
        return b;
}

/* ------------------------------------------------------------------ */
/* cfc — encode                                                         */
/* ------------------------------------------------------------------ */

struct cf_buffer_t *
cfc(const char *src, const struct cf_params_t *params)
{
        cf_ctx_t          *ctx = 0;
        struct cf_buffer_t *out = 0;
        size_t              rb, bufsz;
        int                 r;

        if (!src || !validate_params(params))
                return 0;

        rb    = ((size_t)params->columns + 7) / 8;
        bufsz = rb * (size_t)params->rows * 2 + 1024;

        ctx = cf_init(
            params->variant,
            (uint32_t)params->columns,
            params_to_mode(params),
            (int)params->fill,
            params->maxk > 0 ? params->maxk : 2);
        if (!ctx) {
                fprintf(stderr, "cfc: cf_init failed\n");
                return 0;
        }

        out = make_buffer(bufsz);
        if (!out) {
                fprintf(stderr, "cfc: malloc: %s\n", strerror(errno));
                cf_free(ctx);
                return 0;
        }

        if (!cfc_begin(ctx, (uint8_t *)out->buf, bufsz)) {
                fprintf(stderr, "cfc: cfc_begin failed\n");
                goto err;
        }

        for (r = 0; r < params->rows; r++) {
                const uint8_t *row = (const uint8_t *)src + (size_t)r * rb;
                if (cfc_row(ctx, row, rb) != 1) {
                        fprintf(stderr, "cfc: cfc_row failed at row %d\n", r);
                        goto err;
                }
        }

        if (!cfc_end(ctx)) {
                fprintf(stderr, "cfc: cfc_end failed\n");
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
/* cfd — decode                                                         */
/* ------------------------------------------------------------------ */

struct cf_buffer_t *
cfd(const char *src, size_t srclen, const struct cf_params_t *params)
{
        cf_ctx_t          *ctx = 0;
        struct cf_buffer_t *out = 0;
        size_t              rb, outbytes;
        int                 r;

        if (!src || !validate_params(params))
                return 0;

        rb       = ((size_t)params->columns + 7) / 8;
        outbytes = rb * (size_t)params->rows;

        ctx = cf_init(
            params->variant,
            (uint32_t)params->columns,
            params_to_mode(params),
            (int)params->fill,
            params->maxk > 0 ? params->maxk : 2);
        if (!ctx) {
                fprintf(stderr, "cfd: cf_init failed\n");
                return 0;
        }

        out = make_buffer(outbytes);
        if (!out) {
                fprintf(stderr, "cfd: malloc: %s\n", strerror(errno));
                cf_free(ctx);
                return 0;
        }

        if (!cfd_begin(ctx, (const uint8_t *)src, srclen)) {
                fprintf(stderr, "cfd: cfd_begin failed\n");
                goto err;
        }

        for (r = 0; r < params->rows; r++) {
                uint8_t *row = (uint8_t *)out->buf + (size_t)r * rb;
                int rc = cfd_row(ctx, row, rb);
                if (rc < 0) {
                        fprintf(stderr, "cfd: decode error at row %d\n", r);
                        goto err;
                }
                if (rc == 0)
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

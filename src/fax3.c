/*
 * Copyright (c) 1990-1997 Sam Leffler
 * Copyright (c) 1991-1997 Silicon Graphics, Inc.
 *
 * Permission to use, copy, modify, distribute, and sell this software and
 * its documentation for any purpose is hereby granted without fee, provided
 * that (i) the above copyright notices and this permission notice appear in
 * all copies of the software and related documentation, and (ii) the names of
 * Sam Leffler and Silicon Graphics may not be used in any advertising or
 * publicity relating to the software without the specific, prior written
 * permission of Sam Leffler and Silicon Graphics.
 *
 * THE SOFTWARE IS PROVIDED "AS-IS" AND WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS, IMPLIED OR OTHERWISE, INCLUDING WITHOUT LIMITATION, ANY
 * WARRANTY OF MERCHANTABILITY OR FITNESS FOR A PARTICULAR PURPOSE.
 *
 * IN NO EVENT SHALL SAM LEFFLER OR SILICON GRAPHICS BE LIABLE FOR
 * ANY SPECIAL, INCIDENTAL, INDIRECT OR CONSEQUENTIAL DAMAGES OF ANY KIND,
 * OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
 * WHETHER OR NOT ADVISED OF THE POSSIBILITY OF DAMAGE, AND ON ANY THEORY OF
 * LIABILITY, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE
 * OF THIS SOFTWARE.
 */

/*
 * TIFF Library.
 *
 * CCITT Group 3 (T.4) and Group 4 (T.6) Compression Support.
 *
 * This file contains support for decoding and encoding TIFF
 * compression algorithms 2, 3, 4, and 32771.
 *
 * Decoder support is derived, with permission, from the code
 * in Frank Cringle's viewfax program;
 *      Copyright (C) 1990, 1995  Frank D. Cringle.
 */
#define G3CODES
#include "cf.h"
#include "t4.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define isAligned(p, t) ((((size_t)(p)) & (sizeof(t) - 1)) == 0)

#ifndef EOF_REACHED_COUNT_THRESHOLD
/* Arbitrary threshold to avoid corrupted single-strip files with extremely
 * large imageheight to cause apparently endless looping, such as in
 * https://gitlab.com/libtiff/libtiff/-/issues/583
 */
#define EOF_REACHED_COUNT_THRESHOLD 8192
#endif

/*
 * Group 3 and Group 4 Decoding.
 */

/*
 * These macros glue the TIFF library state to
 * the state expected by Frank's decoder.
 */
#define DECLARE_STATE(mod)                                                     \
        static const char module[] = mod;                                      \
        int a0;                    /* reference element */                     \
        int lastx = sp->rowpixels; /* last element in row */                   \
        unsigned BitAcc;           /* bit accumulator */                       \
        int BitsAvail;             /* # valid bits in BitAcc */                \
        int RunLength;             /* length of current run */                 \
        char *cp;                  /* next byte of input data */               \
        char *ep;                  /* end of input data */                     \
        unsigned *pa;              /* place to stuff next run */               \
        unsigned *thisrun;         /* current row's run array */               \
        int EOLcnt;                /* # EOL codes recognized */                \
        const unsigned char *bitmap =                                          \
            sp->bitmap; /* input data bit reverser */                          \
        const cf_tab_ent_t *TabEnt

#define DECLARE_STATE_2D(mod)                                                  \
        DECLARE_STATE(mod);                                                    \
        int b1; /* next change on prev line */                                 \
        unsigned                                                               \
            *pb /* next run in reference line */ /*                            \
                                                  * Load any state that may be \
                                                  * changed during decoding.   \
                                                  */
#define CACHE_STATE()                                                          \
        do {                                                                   \
                BitAcc = sp->data;                                             \
                BitsAvail = sp->bit;                                           \
                EOLcnt = sp->EOLcnt;                                           \
                cp = sp->rawcp;                                                \
                ep = cp + sp->rawcc;                                           \
        } while(0)
/*
 * Save state possibly changed during decoding.
 */
#define UNCACHE_STATE()                                                        \
        do {                                                                   \
                sp->bit = BitsAvail;                                           \
                sp->data = BitAcc;                                             \
                sp->EOLcnt = EOLcnt;                                           \
                sp->rawcc -= (ptrdiff_t)(cp - sp->rawcp);                      \
                sp->rawcp = cp;                                                \
        } while(0)

/*
 * Setup state for decoding a strip.
 */
int cfd_pre(cf_ctx_t *sp, unsigned short s)
{

        (void)s;
        assert(sp != NULL);
        sp->bit = 0; /* force initial read */
        sp->data = 0;
        sp->EOLcnt = 0; /* force initial scan for EOL */
        sp->eofReachedCount = 0;
        sp->eolReachedCount = 0;
        sp->unexpectedReachedCount = 0;
        sp->curruns = sp->runs;
        if(sp->refruns) { /* init reference line to white */
                sp->refruns = sp->runs + sp->nruns;
                sp->refruns[0] = (unsigned)sp->rowpixels;
                sp->refruns[1] = 0;
        }
        sp->line = 0;
        return (1);
}

/*
 * Routine for handling various errors/conditions.
 * Note how they are "glued into the decoder" by
 * overriding the definitions used by the decoder.
 */

static void cfd_unexpected(const char *module, unsigned line, unsigned a0)
{
        cf_log(
            CF_LOG_ERROR, module,
            "Bad code word at row %u (x %u)", line, a0);
}
#define unexpected(table, a0)                                                  \
        do {                                                                   \
                cfd_unexpected(module, sp->line, a0);                          \
                ++sp->unexpectedReachedCount;                                  \
        } while(0)

static void cfd_extension(const char *module, unsigned line, unsigned a0)
{
        cf_log(
            CF_LOG_ERROR, module,
            "Uncompressed data (not supported) at row %u (x %u)",
            line, a0);
}
#define extension(a0) cfd_extension(module, sp->line, a0)

static void
cfd_bad_length(const char *module, unsigned line, unsigned a0, unsigned lastx)
{
        cf_log(
            CF_LOG_WARNING, module,
            "%s at row %u (got %u, expected %u)",
            a0 < lastx ? "Premature EOL" : "Line length mismatch", line, a0,
            lastx);
}
#define badlength(a0, lastx)                                                   \
        do {                                                                   \
                cfd_bad_length(module, sp->line, a0, lastx);                    \
                ++sp->eolReachedCount;                                         \
        } while(0)

static void cfd_premature_eof(const char *module, unsigned line, unsigned a0)
{
        cf_log(
            CF_LOG_WARNING, module,
            "Premature EOF at row %u (x %u)", line, a0);
}
#define prematureEOF(a0)                                                       \
        do {                                                                   \
                cfd_premature_eof(module, sp->line, a0);                        \
                ++sp->eofReachedCount;                                         \
        } while(0)

static void cfd_try_g3_no_eol(const char *module, unsigned line, unsigned a0)
{
        cf_log(
            CF_LOG_WARNING, module,
            "G3 data without EOL at row %u (x %u); please check result",
            line, a0);
}
#define tryG3WithoutEOL(a0) cfd_try_g3_no_eol(module, sp->line, a0)

#define Nop

static int CheckReachedCounters(cf_ctx_t *sp, const char *module)
{
        if(sp->eofReachedCount >= EOF_REACHED_COUNT_THRESHOLD) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "End of file (EOF) reached %d times; data may be corrupt.",
                    sp->eofReachedCount);
                return (-1);
        }
        if(sp->eolReachedCount >= EOF_REACHED_COUNT_THRESHOLD) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Bad line length (EOL) reached %d times; data may be "
                    "corrupt.",
                    sp->eolReachedCount);
                return (-1);
        }
        if(sp->unexpectedReachedCount >= EOF_REACHED_COUNT_THRESHOLD) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Bad code word (unexpected) reached %d times; data may "
                    "be corrupt.",
                    sp->unexpectedReachedCount);
                return (-1);
        }
        return (0);
}

/**
 * Decode the requested amount of G3 1D-encoded data.
 * @param buf destination buffer
 * @param occ available bytes in destination buffer
 * @param s number of planes (ignored)
 * @returns 1 for success, -1 in case of error
 */
int cfd_line_1d(cf_ctx_t *sp, char *buf, ptrdiff_t occ, unsigned short s)
{
        DECLARE_STATE("cfd_line_1d");
        (void)s;
        if(occ % sp->rowbytes) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Fractional scanlines cannot be read");
                return (-1);
        }
        if(CheckReachedCounters(sp, module))
                return (-1);
RETRY_WITHOUT_EOL_1D:
        CACHE_STATE();
        thisrun = sp->curruns;
        while(occ > 0) {
                a0 = 0;
                RunLength = 0;
                pa = thisrun;
#ifdef FAX3_DEBUG
                printf(
                    "\nBitAcc=%08X, BitsAvail = %d\n", (unsigned)BitAcc,
                    BitsAvail);
                printf("-------------------- %u\n", (unsigned)sp->line);
                fflush(stdout);
#endif
                SYNC_EOL(EOF1D, RETRY_WITHOUT_EOL_1D);
                EXPAND1D(EOF1Da);
                (*sp->fill)(buf, thisrun, pa, lastx);
                buf += sp->rowbytes;
                occ -= sp->rowbytes;
                sp->line++;
                continue;
        EOF1D: /* premature EOF */
                CLEANUP_RUNS();
        EOF1Da: /* premature EOF */
                (*sp->fill)(buf, thisrun, pa, lastx);
                UNCACHE_STATE();
                return (-1);
        }
        UNCACHE_STATE();
        return (1);
}

#define SWAP(t, a, b)                                                          \
        {                                                                      \
                t x;                                                           \
                x = (a);                                                       \
                (a) = (b);                                                     \
                (b) = x;                                                       \
        }
/*
 * Decode the requested amount of G3 2D-encoded data.
 */
int cfd_line_2d(cf_ctx_t *sp, char *buf, ptrdiff_t occ, unsigned short s)
{
        DECLARE_STATE_2D("cfd_line_2d");
        int is1D; /* current line is 1d/2d-encoded */
        (void)s;
        if(occ % sp->rowbytes) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Fractional scanlines cannot be read");
                return (-1);
        }
        if(CheckReachedCounters(sp, module))
                return (-1);
RETRY_WITHOUT_EOL_2D:
        CACHE_STATE();
        while(occ > 0) {
                a0 = 0;
                RunLength = 0;
                pa = thisrun = sp->curruns;
#ifdef FAX3_DEBUG
                printf(
                    "\nBitAcc=%08X, BitsAvail = %d EOLcnt = %d",
                    (unsigned)BitAcc, BitsAvail, EOLcnt);
#endif
                SYNC_EOL(EOF2D, RETRY_WITHOUT_EOL_2D);
                NeedBits8(1, EOF2D);
                is1D = GetBits(1); /* 1D/2D-encoding tag bit */
                ClrBits(1);
#ifdef FAX3_DEBUG
                printf(
                    " %s\n-------------------- %u\n",
                    is1D ? "1D" : "2D", (unsigned)sp->line);
                fflush(stdout);
#endif
                pb = sp->refruns;
                b1 = *pb++;
                if(is1D)
                        EXPAND1D(EOF2Da);
                else
                        EXPAND2D(EOF2Da);
                (*sp->fill)(buf, thisrun, pa, lastx);
                if(pa < thisrun + sp->nruns) {
                        SETVALUE(0); /* imaginary change for reference */
                }
                SWAP(unsigned *, sp->curruns, sp->refruns);
                buf += sp->rowbytes;
                occ -= sp->rowbytes;
                sp->line++;
                continue;
        EOF2D: /* premature EOF */
                CLEANUP_RUNS();
        EOF2Da: /* premature EOF */
                (*sp->fill)(buf, thisrun, pa, lastx);
                UNCACHE_STATE();
                return (-1);
        }
        UNCACHE_STATE();
        return (1);
}
/* SWAP is also used by cfd_line_g4 below; #undef SWAP follows that function */

#define FILL(n, cp)                                                            \
        do {                                                                   \
                int ifill;                                                     \
                for(ifill = 0; ifill < (n); ++ifill) {                         \
                        (cp)[ifill] = (char)0xff;                              \
                }                                                              \
                (cp) += (n);                                                   \
        } while(0)

#define ZERO(n, cp)                                                            \
        do {                                                                   \
                int izero;                                                     \
                for(izero = 0; izero < (n); ++izero) {                         \
                        (cp)[izero] = 0;                                       \
                }                                                              \
                (cp) += (n);                                                   \
        } while(0)

/*
 * Bit-fill a row according to the white/black
 * runs generated during G3/G4 decoding.
 */
void cf_fill_runs(
    char *buf, unsigned *runs, unsigned *erun, unsigned lastx)
{
        static const unsigned char _fillmasks[] = {0x00, 0x80, 0xc0, 0xe0, 0xf0,
                                                   0xf8, 0xfc, 0xfe, 0xff};
        char *cp;
        unsigned x, bx, run;
        int n, nw;
        long *lp;

        if((erun - runs) & 1)
                *erun++ = 0;
        x = 0;
        for(; runs < erun; runs += 2) {
                run = runs[0];
                if(x + run > lastx || run > lastx)
                        run = runs[0] = (unsigned)(lastx - x);
                if(run) {
                        cp = buf + (x >> 3);
                        bx = x & 7;
                        if(run > 8 - bx) {
                                if(bx) { /* align to byte boundary */
                                        *cp++ &= 0xff << (8 - bx);
                                        run -= 8 - bx;
                                }
                                if((n = run >> 3) !=
                                   0) { /* multiple bytes to fill */
                                        if((n / sizeof(long)) > 1) {
                                                /*
                                                 * Align to int64_tword boundary
                                                 * and fill.
                                                 */
                                                for(; n &&
                                                      !isAligned(cp, long);
                                                    n--)
                                                        *cp++ = 0x00;
                                                lp = (long *)cp;
                                                nw = (int)(n /
                                                               sizeof(long));
                                                n -= nw * sizeof(long);
                                                do {
                                                        *lp++ = 0L;
                                                } while(--nw);
                                                cp = (char *)lp;
                                        }
                                        ZERO(n, cp);
                                        run &= 7;
                                }
                                if(run)
                                        cp[0] &= 0xff >> run;
                        } else
                                cp[0] &= ~(_fillmasks[run] >> bx);
                        x += runs[0];
                }
                run = runs[1];
                if(x + run > lastx || run > lastx)
                        run = runs[1] = lastx - x;
                if(run) {
                        cp = buf + (x >> 3);
                        bx = x & 7;
                        if(run > 8 - bx) {
                                if(bx) { /* align to byte boundary */
                                        *cp++ |= 0xff >> bx;
                                        run -= 8 - bx;
                                }
                                if((n = run >> 3) !=
                                   0) { /* multiple bytes to fill */
                                        if((n / sizeof(long)) > 1) {
                                                /*
                                                 * Align to long boundary and
                                                 * fill.
                                                 */
                                                for(; n &&
                                                      !isAligned(cp, long);
                                                    n--)
                                                        *cp++ = 0xff;
                                                lp = (long *)cp;
                                                nw = (int)(n /
                                                               sizeof(long));
                                                n -= nw * sizeof(long);
                                                do {
                                                        *lp++ = -1L;
                                                } while(--nw);
                                                cp = (char *)lp;
                                        }
                                        FILL(n, cp);
                                        run &= 7;
                                }
                                /* Explicit 0xff masking to make icc
                                 * -check=conversions happy */
                                if(run)
                                        cp[0] = (char)((cp[0] |
                                                        (0xff00 >> run)) &
                                                       0xff);
                        } else
                                cp[0] |= _fillmasks[run] >> bx;
                        x += runs[1];
                }
        }
        assert(x == lastx);
}
#undef ZERO
#undef FILL

/*
 * Setup G3/G4-related compression/decompression state
 * before data is processed.  This routine is called once
 * per image -- it sets up different state based on whether
 * or not decoding or encoding is being done and whether
 * 1D- or 2D-encoded data is involved.
 */
int cfd_setup(cf_ctx_t *sp)
{
        static const char module[] = "cfd_setup";
        int needsRefLine;
        ptrdiff_t rowbytes = sp->rowbytes;
        unsigned rowpixels = sp->rowpixels;

        needsRefLine =
            ((sp->groupoptions & GROUP3OPT_2DENCODING) || sp->variant == CF_G4);

        free(sp->runs);
        sp->runs = NULL;

        sp->nruns = cf_roundup_32(rowpixels + 1, 32);
        if(needsRefLine)
                sp->nruns = cf_safe_multiply(unsigned, sp->nruns, 2);

        if(sp->nruns == 0 || cf_safe_multiply(unsigned, sp->nruns, 2) == 0) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Row pixel count overflow (rowpixels %u)",
                    (unsigned)rowpixels);
                return 0;
        }
        sp->runs = (unsigned *)calloc(
            cf_safe_multiply(unsigned, sp->nruns, 2), sizeof(unsigned));
        if(sp->runs == NULL) {
                cf_log(CF_LOG_ERROR, module, "Out of memory for run arrays");
                return 0;
        }
        sp->curruns = sp->runs;
        sp->refruns = needsRefLine ? sp->runs + sp->nruns : NULL;

        if(needsRefLine) {
                free(sp->refline);
                sp->refline = (char *)malloc(rowbytes);
                if(sp->refline == NULL) {
                        cf_log(
                            CF_LOG_ERROR, module,
                            "Out of memory for reference line");
                        return 0;
                }
        } else {
                sp->refline = NULL;
        }
        return 1;
}

/*
 * CCITT Group 3 FAX Encoding.
 */

#define cfc_flush_bits(sp_arg, sp2)                                             \
        {                                                                      \
                if((sp_arg)->rawcc <= 0)                                       \
                        return 0; /* output buffer full */                     \
                *(sp_arg)->rawcp++ = (char)(sp2)->data;                        \
                (sp_arg)->rawcc--;                                             \
                (sp2)->data = 0, (sp2)->bit = 8;                               \
        }
#define _FlushBits(sp_arg)                                                     \
        {                                                                      \
                if((sp_arg)->rawcc <= 0)                                       \
                        return 0; /* output buffer full */                     \
                *(sp_arg)->rawcp++ = (char)data;                               \
                (sp_arg)->rawcc--;                                             \
                data = 0, bit = 8;                                             \
        }

static const int _msbmask[9] = {0x00, 0x01, 0x03, 0x07, 0x0f,
                                0x1f, 0x3f, 0x7f, 0xff};
#define _PutBits(sp_arg, bits, length)                                         \
        {                                                                      \
                while(length > bit) {                                          \
                        data |= bits >> (length - bit);                        \
                        length -= bit;                                         \
                        _FlushBits(sp_arg);                                    \
                }                                                              \
                assert(length < 9);                                            \
                data |= (bits & _msbmask[length]) << (bit - length);           \
                bit -= length;                                                 \
                if(bit == 0)                                                   \
                        _FlushBits(sp_arg);                                    \
        }

/*
 * Write a variable-length bit-value to
 * the output stream.  Values are
 * assumed to be at most 16 bits.
 */
static int cfc_put_bits(cf_ctx_t *sp, unsigned int bits, unsigned int length)
{
        unsigned int bit = sp->bit;
        int data = sp->data;

        _PutBits(sp, bits, length);

        sp->data = data;
        sp->bit = bit;
        return 1;
}

/*
 * Write a code to the output stream.
 */
#define putcode(sp_arg, te) cfc_put_bits(sp_arg, (te)->code, (te)->length)

#ifdef FAX3_DEBUG
#define DEBUG_COLOR(w) (tab == cf_white_codes ? w "W" : w "B")
#define DEBUG_PRINT(what, len)                                                 \
        {                                                                      \
                int t;                                                         \
                printf(                                                        \
                    "%08X/%-2d: %s%5d\t", (unsigned)data, bit,                 \
                    DEBUG_COLOR(what), len);                                   \
                for(t = length - 1; t >= 0; t--)                               \
                        putchar(code & (1 << t) ? '1' : '0');                  \
                putchar('\n');                                                 \
        }
#endif

/*
 * Write the sequence of codes that describes
 * the specified span of zero's or one's.  The
 * appropriate table that holds the make-up and
 * terminating codes is supplied.
 */
static int putspan(cf_ctx_t *sp, int span, const tableentry *tab)
{
        unsigned int bit = sp->bit;
        int data = sp->data;
        unsigned int code, length;

        while(span >= 2624) {
                const tableentry *te = &tab[63 + (2560 >> 6)];
                code = te->code;
                length = te->length;
#ifdef FAX3_DEBUG
                DEBUG_PRINT("MakeUp", te->runlen);
#endif
                _PutBits(sp, code, length);
                span -= te->runlen;
        }
        if(span >= 64) {
                const tableentry *te = &tab[63 + (span >> 6)];
                assert(te->runlen == 64 * (span >> 6));
                code = te->code;
                length = te->length;
#ifdef FAX3_DEBUG
                DEBUG_PRINT("MakeUp", te->runlen);
#endif
                _PutBits(sp, code, length);
                span -= te->runlen;
        }
        code = tab[span].code;
        length = tab[span].length;
#ifdef FAX3_DEBUG
        DEBUG_PRINT("  Term", tab[span].runlen);
#endif
        _PutBits(sp, code, length);

        sp->data = data;
        sp->bit = bit;

        return 1;
}

/*
 * Write an EOL code to the output stream.  The zero-fill
 * logic for byte-aligning encoded scanlines is handled
 * here.  We also handle writing the tag bit for the next
 * scanline when doing 2d encoding.
 */
static int cfc_put_eol(cf_ctx_t *sp)
{
        unsigned int bit = sp->bit;
        int data = sp->data;
        unsigned int code, length, tparm;

        if(sp->groupoptions & GROUP3OPT_FILLBITS) {
                /*
                 * Force bit alignment so EOL will terminate on
                 * a byte boundary.  That is, force the bit alignment
                 * to 16-12 = 4 before putting out the EOL code.
                 */
                int align = 8 - 4;
                if(align != sp->bit) {
                        if(align > sp->bit)
                                align = sp->bit + (8 - align);
                        else
                                align = sp->bit - align;
                        tparm = align;
                        _PutBits(sp, 0, tparm);
                }
        }
        code = EOL;
        length = 12;
        if((sp->groupoptions & GROUP3OPT_2DENCODING)) {
                code = (code << 1) | (sp->tag == G3_1D);
                length++;
        }
        _PutBits(sp, code, length);

        sp->data = data;
        sp->bit = bit;

        return 1;
}

/*
 * Reset encoding state at the start of a strip.
 */
int cfc_pre(cf_ctx_t *sp, unsigned short s)
{

        (void)s;
        assert(sp != NULL);
        sp->bit = 8;
        sp->data = 0;
        sp->tag = G3_1D;
        /*
         * This is necessary for Group 4; otherwise it isn't
         * needed because the first scanline of each strip ends
         * up being copied into the refline.
         */
        if(sp->refline)
                memset(sp->refline, 0x00, sp->rowbytes);
        if((sp->groupoptions & GROUP3OPT_2DENCODING)) {
                /* maxk set at init (2 for <=200 lpi, 4 for >200 lpi) */
                sp->k = sp->maxk - 1;
        } else
                sp->k = sp->maxk = 0;
        sp->line = 0;
        return (1);
}

static const unsigned char zeroruns[256] = {
    8, 7, 6, 6, 5, 5, 5, 5, 4, 4, 4, 4, 4, 4, 4, 4, /* 0x00 - 0x0f */
    3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, /* 0x10 - 0x1f */
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, /* 0x20 - 0x2f */
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, /* 0x30 - 0x3f */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0x40 - 0x4f */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0x50 - 0x5f */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0x60 - 0x6f */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0x70 - 0x7f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x80 - 0x8f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x90 - 0x9f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0xa0 - 0xaf */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0xb0 - 0xbf */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0xc0 - 0xcf */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0xd0 - 0xdf */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0xe0 - 0xef */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0xf0 - 0xff */
};
static const unsigned char oneruns[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x00 - 0x0f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x10 - 0x1f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x20 - 0x2f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x30 - 0x3f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x40 - 0x4f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x50 - 0x5f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x60 - 0x6f */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0x70 - 0x7f */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0x80 - 0x8f */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0x90 - 0x9f */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0xa0 - 0xaf */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0xb0 - 0xbf */
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, /* 0xc0 - 0xcf */
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, /* 0xd0 - 0xdf */
    3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, /* 0xe0 - 0xef */
    4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 7, 8, /* 0xf0 - 0xff */
};

/*
 * Find a span of ones or zeros using the supplied
 * table.  The ``base'' of the bit string is supplied
 * along with the start+end bit indices.
 */
static int find0span(const char *bp, int bs, int be)
{
        int bits = be - bs;
        int n, span;

        bp += bs >> 3;
        /*
         * Check partial byte on lhs.
         */
        if(bits > 0 && (n = (bs & 7)) != 0) {
                span = zeroruns[((unsigned char)*bp << n) & 0xff];
                if(span > 8 - n) /* table value too generous */
                        span = 8 - n;
                if(span > bits) /* constrain span to bit range */
                        span = bits;
                if(n + span < 8) /* doesn't extend to edge of byte */
                        return (span);
                bits -= span;
                bp++;
        } else
                span = 0;
        if(bits >= (int)(2 * 8 * sizeof(long))) {
                const long *lp;
                /*
                 * Align to long boundary and check long words.
                 */
                while(!isAligned(bp, long)) {
                        if(*bp != 0x00)
                                return (span + zeroruns[(unsigned char)*bp]);
                        span += 8;
                        bits -= 8;
                        bp++;
                }
                lp = (const long *)bp;
                while((bits >= (int)(8 * sizeof(long))) && (0 == *lp)) {
                        span += 8 * sizeof(long);
                        bits -= 8 * sizeof(long);
                        lp++;
                }
                bp = (const char *)lp;
        }
        /*
         * Scan full bytes for all 0's.
         */
        while(bits >= 8) {
                if(*bp != 0x00) /* end of run */
                        return (span + zeroruns[(unsigned char)*bp]);
                span += 8;
                bits -= 8;
                bp++;
        }
        /*
         * Check partial byte on rhs.
         */
        if(bits > 0) {
                n = zeroruns[(unsigned char)*bp];
                span += (n > bits ? bits : n);
        }
        return (span);
}

static int find1span(const char *bp, int bs, int be)
{
        int bits = be - bs;
        int n, span;

        bp += bs >> 3;
        /*
         * Check partial byte on lhs.
         */
        if(bits > 0 && (n = (bs & 7)) != 0) {
                span = oneruns[((unsigned char)*bp << n) & 0xff];
                if(span > 8 - n) /* table value too generous */
                        span = 8 - n;
                if(span > bits) /* constrain span to bit range */
                        span = bits;
                if(n + span < 8) /* doesn't extend to edge of byte */
                        return (span);
                bits -= span;
                bp++;
        } else
                span = 0;
        if(bits >= (int)(2 * 8 * sizeof(long))) {
                const long *lp;
                /*
                 * Align to long boundary and check long words.
                 */
                while(!isAligned(bp, long)) {
                        if((unsigned char)*bp != 0xff)
                                return (span + oneruns[(unsigned char)*bp]);
                        span += 8;
                        bits -= 8;
                        bp++;
                }
                lp = (const long *)bp;
                while((bits >= (int)(8 * sizeof(long))) &&
                      (~((unsigned long)0) == (unsigned long)*lp)) {
                        span += 8 * sizeof(long);
                        bits -= 8 * sizeof(long);
                        lp++;
                }
                bp = (const char *)lp;
        }
        /*
         * Scan full bytes for all 1's.
         */
        while(bits >= 8) {
                if((unsigned char)*bp != 0xff) /* end of run */
                        return (span + oneruns[(unsigned char)*bp]);
                span += 8;
                bits -= 8;
                bp++;
        }
        /*
         * Check partial byte on rhs.
         */
        if(bits > 0) {
                n = oneruns[(unsigned char)*bp];
                span += (n > bits ? bits : n);
        }
        return (span);
}

/*
 * Return the offset of the next bit in the range
 * [bs..be] that is different from the specified
 * color.  The end, be, is returned if no such bit
 * exists.
 */
#define finddiff(_cp, _bs, _be, _color)                                        \
        (_bs + (_color ? find1span(_cp, _bs, _be) : find0span(_cp, _bs, _be)))
/*
 * Like finddiff, but also check the starting bit
 * against the end in case start > end.
 */
#define finddiff2(_cp, _bs, _be, _color)                                       \
        (_bs < _be ? finddiff(_cp, _bs, _be, _color) : _be)

/*
 * 1d-encode a row of pixels.  The encoding is
 * a sequence of all-white or all-black spans
 * of pixels encoded with Huffman codes.
 */
static int cfc_line_1d(cf_ctx_t *sp, const char *bp, unsigned bits)
{
        int span;
        unsigned bs = 0;

        for(;;) {
                span = find0span(bp, bs, bits); /* white span */
                if(!putspan(sp, span, cf_white_codes))
                        return 0;
                bs += span;
                if(bs >= bits)
                        break;
                span = find1span(bp, bs, bits); /* black span */
                if(!putspan(sp, span, cf_black_codes))
                        return 0;
                bs += span;
                if(bs >= bits)
                        break;
        }
        return (1);
}

static const tableentry horizcode = {3, 0x1, 0}; /* 001 */
static const tableentry passcode = {4, 0x1, 0};  /* 0001 */
static const tableentry vcodes[7] = {
    {7, 0x03, 0}, /* 0000 011 */
    {6, 0x03, 0}, /* 0000 11 */
    {3, 0x03, 0}, /* 011 */
    {1, 0x1, 0},  /* 1 */
    {3, 0x2, 0},  /* 010 */
    {6, 0x02, 0}, /* 0000 10 */
    {7, 0x02, 0}  /* 0000 010 */
};

/*
 * 2d-encode a row of pixels.  Consult the CCITT
 * documentation for the algorithm.
 */
static int cfc_line_2d(
    cf_ctx_t *sp, const char *bp, const char *rp, unsigned bits)
{
#define PIXEL(buf, ix)                                                         \
        ((((unsigned char)(buf)[(ix) >> 3]) >> (7 - ((ix) & 7))) & 1)
        unsigned a0 = 0;
        unsigned a1 = (PIXEL(bp, 0) != 0 ? 0 : finddiff(bp, 0, bits, 0));
        unsigned b1 = (PIXEL(rp, 0) != 0 ? 0 : finddiff(rp, 0, bits, 0));
        unsigned a2, b2;

        for(;;) {
                b2 = finddiff2(rp, b1, bits, PIXEL(rp, b1));
                if(b2 >= a1) {
                        /* Naive computation triggers
                         * -fsanitize=undefined,unsigned-integer-overflow */
                        /* although it is correct unless the difference between
                         * both is < 31 bit */
                        /* int d = b1 - a1; */
                        int d = (b1 >= a1 && b1 - a1 <= 3U)
                                        ? (int)(b1 - a1)
                                    : (b1 < a1 && a1 - b1 <= 3U)
                                        ? -(int)(a1 - b1)
                                        : 0x7FFFFFFF;
                        if(!(-3 <= d && d <= 3)) { /* horizontal mode */
                                a2 = finddiff2(bp, a1, bits, PIXEL(bp, a1));
                                if(!putcode(sp, &horizcode))
                                        return 0;
                                if(a0 + a1 == 0 || PIXEL(bp, a0) == 0) {
                                        if(!putspan(
                                               sp, a1 - a0, cf_white_codes))
                                                return 0;
                                        if(!putspan(
                                               sp, a2 - a1, cf_black_codes))
                                                return 0;
                                } else {
                                        if(!putspan(
                                               sp, a1 - a0, cf_black_codes))
                                                return 0;
                                        if(!putspan(
                                               sp, a2 - a1, cf_white_codes))
                                                return 0;
                                }
                                a0 = a2;
                        } else { /* vertical mode */
                                if(!putcode(sp, &vcodes[d + 3]))
                                        return 0;
                                a0 = a1;
                        }
                } else { /* pass mode */
                        if(!putcode(sp, &passcode))
                                return 0;
                        a0 = b2;
                }
                if(a0 >= bits)
                        break;
                a1 = finddiff(bp, a0, bits, PIXEL(bp, a0));
                b1 = finddiff(rp, a0, bits, !PIXEL(bp, a0));
                b1 = finddiff(rp, b1, bits, PIXEL(bp, a0));
        }
        return (1);
#undef PIXEL
}

/*
 * Encode a buffer of pixels.
 */
int cfc_line_g3(cf_ctx_t *sp, const char *bp, ptrdiff_t cc, unsigned short s)
{
        static const char module[] = "cfc_line_g3";
        (void)s;
        if(cc % sp->rowbytes) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Fractional scanlines cannot be written");
                return (0);
        }
        while(cc > 0) {
                if((sp->mode & CF_MODE_NOEOL) == 0) {
                        if(!cfc_put_eol(sp))
                                return 0;
                }
                if((sp->groupoptions & GROUP3OPT_2DENCODING)) {
                        if(sp->tag == G3_1D) {
                                if(!cfc_line_1d(sp, bp, sp->rowpixels))
                                        return (0);
                                sp->tag = G3_2D;
                        } else {
                                if(!cfc_line_2d(
                                       sp, bp, sp->refline, sp->rowpixels))
                                        return (0);
                                sp->k--;
                        }
                        if(sp->k == 0) {
                                sp->tag = G3_1D;
                                sp->k = sp->maxk - 1;
                        } else
                                memcpy(sp->refline, bp, sp->rowbytes);
                } else {
                        if(!cfc_line_1d(sp, bp, sp->rowpixels))
                                return (0);
                }
                bp += sp->rowbytes;
                cc -= sp->rowbytes;
        }
        return (1);
}

int cfc_post_g3(cf_ctx_t *sp)
{

        if(sp->bit != 8)
                cfc_flush_bits(sp, sp);
        return (1);
}


/* ------------------------------------------------------------------ */
/* Group 4 (T.6) decoder                                               */
/* ------------------------------------------------------------------ */

int cfd_line_g4(cf_ctx_t *sp, char *buf, ptrdiff_t occ, unsigned short s)
{
        DECLARE_STATE_2D("cfd_line_g4");
        int start;
        (void)s;
        if(occ % sp->rowbytes) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Fractional scanlines cannot be read");
                return -1;
        }
        if(CheckReachedCounters(sp, module))
                return -1;
        CACHE_STATE();
        start = sp->line;
        while(occ > 0) {
                a0 = 0;
                RunLength = 0;
                pa = thisrun = sp->curruns;
                pb = sp->refruns;
                b1 = *pb++;
                EXPAND2D(EOFG4);
                if(EOLcnt)
                        goto EOFG4;
                (*sp->fill)(buf, thisrun, pa, lastx);
                SETVALUE(0); /* imaginary change for reference */
                SWAP(unsigned *, sp->curruns, sp->refruns);
                buf += sp->rowbytes;
                occ -= sp->rowbytes;
                sp->line++;
                continue;
        EOFG4:
                NeedBits16(13, BADG4);
        BADG4:
                ClrBits(13);
                (*sp->fill)(buf, thisrun, pa, lastx);
                UNCACHE_STATE();
                return sp->line != start ? 1 : -1;
        }
        UNCACHE_STATE();
        return 1;
}
#undef SWAP

/* ------------------------------------------------------------------ */
/* Group 4 (T.6) encoder                                               */
/* ------------------------------------------------------------------ */

int cfc_line_g4(cf_ctx_t *sp, const char *bp, ptrdiff_t cc, unsigned short s)
{
        static const char module[] = "cfc_line_g4";
        (void)s;
        if(cc % sp->rowbytes) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Fractional scanlines cannot be written");
                return 0;
        }
        while(cc > 0) {
                if(!cfc_line_2d(sp, bp, sp->refline, sp->rowpixels))
                        return 0;
                memcpy(sp->refline, bp, sp->rowbytes);
                bp += sp->rowbytes;
                cc -= sp->rowbytes;
        }
        return 1;
}

int cfc_post_g4(cf_ctx_t *sp)
{
        if(sp->mode & CF_MODE_NOEOFB)
                return 1;
        /* terminate strip with EOFB (two EOL codes) */
        cfc_put_bits(sp, EOL, 12);
        cfc_put_bits(sp, EOL, 12);
        if(sp->bit != 8)
                cfc_flush_bits(sp, sp);
        return 1;
}



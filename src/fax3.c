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
#include "fax3.h"
#include "cf.h"
#include "cf_ctx.h"
#include "t4.h"
#include <assert.h>
#include <inttypes.h>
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
        uint32_t BitAcc;           /* bit accumulator */                       \
        int BitsAvail;             /* # valid bits in BitAcc */                \
        int RunLength;             /* length of current run */                 \
        unsigned char *cp;         /* next byte of input data */               \
        unsigned char *ep;         /* end of input data */                     \
        uint32_t *pa;              /* place to stuff next run */               \
        uint32_t *thisrun;         /* current row's run array */               \
        int EOLcnt;                /* # EOL codes recognized */                \
        const unsigned char *bitmap =                                          \
            sp->bitmap; /* input data bit reverser */                          \
        const TIFFFaxTabEnt *TabEnt

#define DECLARE_STATE_2D(mod)                                                  \
        DECLARE_STATE(mod);                                                    \
        int b1; /* next change on prev line */                                 \
        uint32_t                                                               \
            *pb /* next run in reference line */ /*                            \
                                                  * Load any state that may be \
                                                  * changed during decoding.   \
                                                  */
#define CACHE_STATE()                                                          \
        do {                                                                   \
                BitAcc = sp->data;                                             \
                BitsAvail = sp->bit;                                           \
                EOLcnt = sp->EOLcnt;                                           \
                cp = (unsigned char *)sp->rawcp;                               \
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
                sp->rawcc -= (tmsize_t)((uint8_t *)cp - sp->rawcp);            \
                sp->rawcp = (uint8_t *)cp;                                     \
        } while(0)

/*
 * Setup state for decoding a strip.
 */
int Fax3PreDecode(cf_ctx_t *sp, uint16_t s)
{

        (void)s;
        assert(sp != NULL);
        sp->bit = 0; /* force initial read */
        sp->data = 0;
        sp->EOLcnt = 0; /* force initial scan for EOL */
        sp->eofReachedCount = 0;
        sp->eolReachedCount = 0;
        sp->unexpectedReachedCount = 0;
        /*
         * Decoder assumes lsb-to-msb bit order.  Note that we select
         * this here rather than in Fax3SetupState so that viewers can
         * hold the image open, fiddle with the FillOrder tag value,
         * and then re-decode the image.  Otherwise they'd need to close
         * and open the image to get the state reset.
         */
        sp->bitmap = sp->bitmap;
        sp->curruns = sp->runs;
        if(sp->refruns) { /* init reference line to white */
                sp->refruns = sp->runs + sp->nruns;
                sp->refruns[0] = (uint32_t)sp->rowpixels;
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

static void Fax3Unexpected(const char *module, uint32_t line, uint32_t a0)
{
        cf_log(
            CF_LOG_ERROR, module,
            "Bad code word at row %" PRIu32 " (x %" PRIu32 ")", line, a0);
}
#define unexpected(table, a0)                                                  \
        do {                                                                   \
                Fax3Unexpected(module, sp->line, a0);                          \
                ++sp->unexpectedReachedCount;                                  \
        } while(0)

static void Fax3Extension(const char *module, uint32_t line, uint32_t a0)
{
        cf_log(
            CF_LOG_ERROR, module,
            "Uncompressed data (not supported) at row %" PRIu32 " (x %" PRIu32
            ")",
            line, a0);
}
#define extension(a0) Fax3Extension(module, sp->line, a0)

static void
Fax3BadLength(const char *module, uint32_t line, uint32_t a0, uint32_t lastx)
{
        cf_log(
            CF_LOG_WARNING, module,
            "%s at row %" PRIu32 " (got %" PRIu32 ", expected %" PRIu32 ")",
            a0 < lastx ? "Premature EOL" : "Line length mismatch", line, a0,
            lastx);
}
#define badlength(a0, lastx)                                                   \
        do {                                                                   \
                Fax3BadLength(module, sp->line, a0, lastx);                    \
                ++sp->eolReachedCount;                                         \
        } while(0)

static void Fax3PrematureEOF(const char *module, uint32_t line, uint32_t a0)
{
        cf_log(
            CF_LOG_WARNING, module,
            "Premature EOF at row %" PRIu32 " (x %" PRIu32 ")", line, a0);
}
#define prematureEOF(a0)                                                       \
        do {                                                                   \
                Fax3PrematureEOF(module, sp->line, a0);                        \
                ++sp->eofReachedCount;                                         \
        } while(0)

static void Fax3TryG3WithoutEOL(const char *module, uint32_t line, uint32_t a0)
{
        cf_log(
            CF_LOG_WARNING, module,
            "G3 data without EOL at row %" PRIu32 " (x %" PRIu32
            "); please check result",
            line, a0);
}
#define tryG3WithoutEOL(a0) Fax3TryG3WithoutEOL(module, sp->line, a0)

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
int Fax3Decode1D(cf_ctx_t *sp, uint8_t *buf, tmsize_t occ, uint16_t s)
{
        DECLARE_STATE("Fax3Decode1D");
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
                    "\nBitAcc=%08" PRIX32 ", BitsAvail = %d\n", BitAcc,
                    BitsAvail);
                printf("-------------------- %" PRIu32 "\n", sp->line);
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
int Fax3Decode2D(cf_ctx_t *sp, uint8_t *buf, tmsize_t occ, uint16_t s)
{
        DECLARE_STATE_2D("Fax3Decode2D");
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
                    "\nBitAcc=%08" PRIX32 ", BitsAvail = %d EOLcnt = %d",
                    BitAcc, BitsAvail, EOLcnt);
#endif
                SYNC_EOL(EOF2D, RETRY_WITHOUT_EOL_2D);
                NeedBits8(1, EOF2D);
                is1D = GetBits(1); /* 1D/2D-encoding tag bit */
                ClrBits(1);
#ifdef FAX3_DEBUG
                printf(
                    " %s\n-------------------- %" PRIu32 "\n",
                    is1D ? "1D" : "2D", sp->line);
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
                SWAP(uint32_t *, sp->curruns, sp->refruns);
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
/* SWAP is also used by Fax4Decode below; #undef SWAP follows that function */

#define FILL(n, cp)                                                            \
        for(int32_t ifill = 0; ifill < (n); ++ifill) {                         \
                (cp)[ifill] = 0xff;                                            \
        }                                                                      \
        (cp) += (n);

#define ZERO(n, cp)                                                            \
        for(int32_t izero = 0; izero < (n); ++izero) {                         \
                (cp)[izero] = 0;                                               \
        }                                                                      \
        (cp) += (n);

/*
 * Bit-fill a row according to the white/black
 * runs generated during G3/G4 decoding.
 */
void _TIFFFax3fillruns(
    unsigned char *buf, uint32_t *runs, uint32_t *erun, uint32_t lastx)
{
        static const unsigned char _fillmasks[] = {0x00, 0x80, 0xc0, 0xe0, 0xf0,
                                                   0xf8, 0xfc, 0xfe, 0xff};
        unsigned char *cp;
        uint32_t x, bx, run;
        int32_t n, nw;
        int64_t *lp;

        if((erun - runs) & 1)
                *erun++ = 0;
        x = 0;
        for(; runs < erun; runs += 2) {
                run = runs[0];
                if(x + run > lastx || run > lastx)
                        run = runs[0] = (uint32_t)(lastx - x);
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
                                        if((n / sizeof(int64_t)) > 1) {
                                                /*
                                                 * Align to int64_tword boundary
                                                 * and fill.
                                                 */
                                                for(; n &&
                                                      !isAligned(cp, int64_t);
                                                    n--)
                                                        *cp++ = 0x00;
                                                lp = (int64_t *)cp;
                                                nw = (int32_t)(n /
                                                               sizeof(int64_t));
                                                n -= nw * sizeof(int64_t);
                                                do {
                                                        *lp++ = 0L;
                                                } while(--nw);
                                                cp = (unsigned char *)lp;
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
                                        if((n / sizeof(int64_t)) > 1) {
                                                /*
                                                 * Align to int64_t boundary and
                                                 * fill.
                                                 */
                                                for(; n &&
                                                      !isAligned(cp, int64_t);
                                                    n--)
                                                        *cp++ = 0xff;
                                                lp = (int64_t *)cp;
                                                nw = (int32_t)(n /
                                                               sizeof(int64_t));
                                                n -= nw * sizeof(int64_t);
                                                do {
                                                        *lp++ = -1L;
                                                } while(--nw);
                                                cp = (unsigned char *)lp;
                                        }
                                        FILL(n, cp);
                                        run &= 7;
                                }
                                /* Explicit 0xff masking to make icc
                                 * -check=conversions happy */
                                if(run)
                                        cp[0] = (unsigned char)((cp[0] |
                                                                 (0xff00 >>
                                                                  run)) &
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
int Fax3SetupState(cf_ctx_t *sp)
{
        static const char module[] = "Fax3SetupState";
        int needsRefLine;
        tmsize_t rowbytes = sp->rowbytes;
        uint32_t rowpixels = sp->rowpixels;

        needsRefLine =
            ((sp->groupoptions & GROUP3OPT_2DENCODING) || sp->variant == CF_G4);

        free(sp->runs);
        sp->runs = NULL;

        sp->nruns = TIFFroundup_32(rowpixels + 1, 32);
        if(needsRefLine)
                sp->nruns = TIFFSafeMultiply(uint32_t, sp->nruns, 2);

        if(sp->nruns == 0 || TIFFSafeMultiply(uint32_t, sp->nruns, 2) == 0) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Row pixel count overflow (rowpixels %u)",
                    (unsigned)rowpixels);
                return 0;
        }
        sp->runs = (uint32_t *)calloc(
            TIFFSafeMultiply(uint32_t, sp->nruns, 2), sizeof(uint32_t));
        if(sp->runs == NULL) {
                cf_log(CF_LOG_ERROR, module, "Out of memory for run arrays");
                return 0;
        }
        sp->curruns = sp->runs;
        sp->refruns = needsRefLine ? sp->runs + sp->nruns : NULL;

        if(needsRefLine) {
                free(sp->refline);
                sp->refline = (unsigned char *)malloc(rowbytes);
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

#define Fax3FlushBits(sp_arg, sp2)                                             \
        {                                                                      \
                if((sp_arg)->rawcc <= 0)                                       \
                        return 0; /* output buffer full */                     \
                *(sp_arg)->rawcp++ = (uint8_t)(sp2)->data;                     \
                (sp_arg)->rawcc--;                                             \
                (sp2)->data = 0, (sp2)->bit = 8;                               \
        }
#define _FlushBits(sp_arg)                                                     \
        {                                                                      \
                if((sp_arg)->rawcc <= 0)                                       \
                        return 0; /* output buffer full */                     \
                *(sp_arg)->rawcp++ = (uint8_t)data;                            \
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
static int Fax3PutBits(cf_ctx_t *sp, unsigned int bits, unsigned int length)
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
#define putcode(sp_arg, te) Fax3PutBits(sp_arg, (te)->code, (te)->length)

#ifdef FAX3_DEBUG
#define DEBUG_COLOR(w) (tab == TIFFFaxWhiteCodes ? w "W" : w "B")
#define DEBUG_PRINT(what, len)                                                 \
        {                                                                      \
                int t;                                                         \
                printf(                                                        \
                    "%08" PRIX32 "/%-2d: %s%5d\t", data, bit,                  \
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
static int putspan(cf_ctx_t *sp, int32_t span, const tableentry *tab)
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
static int Fax3PutEOL(cf_ctx_t *sp)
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
int Fax3PreEncode(cf_ctx_t *sp, uint16_t s)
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
static inline int32_t find0span(unsigned char *bp, int32_t bs, int32_t be)
{
        int32_t bits = be - bs;
        int32_t n, span;

        bp += bs >> 3;
        /*
         * Check partial byte on lhs.
         */
        if(bits > 0 && (n = (bs & 7)) != 0) {
                span = zeroruns[(*bp << n) & 0xff];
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
        if(bits >= (int32_t)(2 * 8 * sizeof(int64_t))) {
                int64_t *lp;
                /*
                 * Align to int64_t boundary and check int64_t words.
                 */
                while(!isAligned(bp, int64_t)) {
                        if(*bp != 0x00)
                                return (span + zeroruns[*bp]);
                        span += 8;
                        bits -= 8;
                        bp++;
                }
                lp = (int64_t *)bp;
                while((bits >= (int32_t)(8 * sizeof(int64_t))) && (0 == *lp)) {
                        span += 8 * sizeof(int64_t);
                        bits -= 8 * sizeof(int64_t);
                        lp++;
                }
                bp = (unsigned char *)lp;
        }
        /*
         * Scan full bytes for all 0's.
         */
        while(bits >= 8) {
                if(*bp != 0x00) /* end of run */
                        return (span + zeroruns[*bp]);
                span += 8;
                bits -= 8;
                bp++;
        }
        /*
         * Check partial byte on rhs.
         */
        if(bits > 0) {
                n = zeroruns[*bp];
                span += (n > bits ? bits : n);
        }
        return (span);
}

static inline int32_t find1span(unsigned char *bp, int32_t bs, int32_t be)
{
        int32_t bits = be - bs;
        int32_t n, span;

        bp += bs >> 3;
        /*
         * Check partial byte on lhs.
         */
        if(bits > 0 && (n = (bs & 7)) != 0) {
                span = oneruns[(*bp << n) & 0xff];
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
        if(bits >= (int32_t)(2 * 8 * sizeof(int64_t))) {
                int64_t *lp;
                /*
                 * Align to int64_t boundary and check int64_t words.
                 */
                while(!isAligned(bp, int64_t)) {
                        if(*bp != 0xff)
                                return (span + oneruns[*bp]);
                        span += 8;
                        bits -= 8;
                        bp++;
                }
                lp = (int64_t *)bp;
                while((bits >= (int32_t)(8 * sizeof(int64_t))) &&
                      (~((uint64_t)0) == (uint64_t)*lp)) {
                        span += 8 * sizeof(int64_t);
                        bits -= 8 * sizeof(int64_t);
                        lp++;
                }
                bp = (unsigned char *)lp;
        }
        /*
         * Scan full bytes for all 1's.
         */
        while(bits >= 8) {
                if(*bp != 0xff) /* end of run */
                        return (span + oneruns[*bp]);
                span += 8;
                bits -= 8;
                bp++;
        }
        /*
         * Check partial byte on rhs.
         */
        if(bits > 0) {
                n = oneruns[*bp];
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
static int Fax3Encode1DRow(cf_ctx_t *sp, unsigned char *bp, uint32_t bits)
{
        int32_t span;
        uint32_t bs = 0;

        for(;;) {
                span = find0span(bp, bs, bits); /* white span */
                if(!putspan(sp, span, TIFFFaxWhiteCodes))
                        return 0;
                bs += span;
                if(bs >= bits)
                        break;
                span = find1span(bp, bs, bits); /* black span */
                if(!putspan(sp, span, TIFFFaxBlackCodes))
                        return 0;
                bs += span;
                if(bs >= bits)
                        break;
        }
        if(sp->mode & (CF_MODE_BYTEALIGN | CF_MODE_WORDALIGN)) {
                if(sp->bit != 8) /* byte-align */
                        Fax3FlushBits(sp, sp);
                if((sp->mode & CF_MODE_WORDALIGN) &&
                   !isAligned(sp->rawcp, uint16_t))
                        Fax3FlushBits(sp, sp);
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
static int Fax3Encode2DRow(
    cf_ctx_t *sp, unsigned char *bp, unsigned char *rp, uint32_t bits)
{
#define PIXEL(buf, ix) ((((buf)[(ix) >> 3]) >> (7 - ((ix) & 7))) & 1)
        uint32_t a0 = 0;
        uint32_t a1 = (PIXEL(bp, 0) != 0 ? 0 : finddiff(bp, 0, bits, 0));
        uint32_t b1 = (PIXEL(rp, 0) != 0 ? 0 : finddiff(rp, 0, bits, 0));
        uint32_t a2, b2;

        for(;;) {
                b2 = finddiff2(rp, b1, bits, PIXEL(rp, b1));
                if(b2 >= a1) {
                        /* Naive computation triggers
                         * -fsanitize=undefined,unsigned-integer-overflow */
                        /* although it is correct unless the difference between
                         * both is < 31 bit */
                        /* int32_t d = b1 - a1; */
                        int32_t d = (b1 >= a1 && b1 - a1 <= 3U)
                                        ? (int32_t)(b1 - a1)
                                    : (b1 < a1 && a1 - b1 <= 3U)
                                        ? -(int32_t)(a1 - b1)
                                        : 0x7FFFFFFF;
                        if(!(-3 <= d && d <= 3)) { /* horizontal mode */
                                a2 = finddiff2(bp, a1, bits, PIXEL(bp, a1));
                                if(!putcode(sp, &horizcode))
                                        return 0;
                                if(a0 + a1 == 0 || PIXEL(bp, a0) == 0) {
                                        if(!putspan(
                                               sp, a1 - a0, TIFFFaxWhiteCodes))
                                                return 0;
                                        if(!putspan(
                                               sp, a2 - a1, TIFFFaxBlackCodes))
                                                return 0;
                                } else {
                                        if(!putspan(
                                               sp, a1 - a0, TIFFFaxBlackCodes))
                                                return 0;
                                        if(!putspan(
                                               sp, a2 - a1, TIFFFaxWhiteCodes))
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
int Fax3Encode(cf_ctx_t *sp, uint8_t *bp, tmsize_t cc, uint16_t s)
{
        static const char module[] = "Fax3Encode";
        (void)s;
        if(cc % sp->rowbytes) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Fractional scanlines cannot be written");
                return (0);
        }
        while(cc > 0) {
                if((sp->mode & CF_MODE_NOEOL) == 0) {
                        if(!Fax3PutEOL(sp))
                                return 0;
                }
                if((sp->groupoptions & GROUP3OPT_2DENCODING)) {
                        if(sp->tag == G3_1D) {
                                if(!Fax3Encode1DRow(sp, bp, sp->rowpixels))
                                        return (0);
                                sp->tag = G3_2D;
                        } else {
                                if(!Fax3Encode2DRow(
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
                        if(!Fax3Encode1DRow(sp, bp, sp->rowpixels))
                                return (0);
                }
                bp += sp->rowbytes;
                cc -= sp->rowbytes;
        }
        return (1);
}

int Fax3PostEncode(cf_ctx_t *sp)
{

        if(sp->bit != 8)
                Fax3FlushBits(sp, sp);
        return (1);
}

static int _Fax3Close(cf_ctx_t *sp)
{
        if((sp->mode & CF_MODE_NORTC) == 0 && sp->rawcp) {
                unsigned int code = EOL;
                unsigned int length = 12;
                int i;

                if((sp->groupoptions & GROUP3OPT_2DENCODING)) {
                        code = (code << 1) | (sp->tag == G3_1D);
                        length++;
                }
                for(i = 0; i < 6; i++)
                        Fax3PutBits(sp, code, length);
                Fax3FlushBits(sp, sp);
        }
        return 1;
}

static void Fax3Close(cf_ctx_t *sp) { _Fax3Close(sp); }

static void Fax3Cleanup(cf_ctx_t *sp)
{

        assert(sp != 0);

        if(sp->runs)
                free(sp->runs);
        if(sp->refline)
                free(sp->refline);

        /* context block freed by cf_free() */
}

/* ------------------------------------------------------------------ */
/* Group 4 (T.6) decoder                                               */
/* ------------------------------------------------------------------ */

int Fax4Decode(cf_ctx_t *sp, uint8_t *buf, tmsize_t occ, uint16_t s)
{
        DECLARE_STATE_2D("Fax4Decode");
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
        int start = sp->line;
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
                SWAP(uint32_t *, sp->curruns, sp->refruns);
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

int Fax4Encode(cf_ctx_t *sp, uint8_t *bp, tmsize_t cc, uint16_t s)
{
        static const char module[] = "Fax4Encode";
        (void)s;
        if(cc % sp->rowbytes) {
                cf_log(
                    CF_LOG_ERROR, module,
                    "Fractional scanlines cannot be written");
                return 0;
        }
        while(cc > 0) {
                if(!Fax3Encode2DRow(sp, bp, sp->refline, sp->rowpixels))
                        return 0;
                memcpy(sp->refline, bp, sp->rowbytes);
                bp += sp->rowbytes;
                cc -= sp->rowbytes;
        }
        return 1;
}

int Fax4PostEncode(cf_ctx_t *sp)
{
        if(sp->mode & CF_MODE_NOEOFB)
                return 1;
        /* terminate strip with EOFB (two EOL codes) */
        Fax3PutBits(sp, EOL, 12);
        Fax3PutBits(sp, EOL, 12);
        if(sp->bit != 8)
                Fax3FlushBits(sp, sp);
        return 1;
}

/* ------------------------------------------------------------------ */
/* Modified Huffman RLE decoder (used for CF_RLE and CF_RLEW)    */
/* ------------------------------------------------------------------ */

int Fax3DecodeRLE(cf_ctx_t *sp, uint8_t *buf, tmsize_t occ, uint16_t s)
{
        DECLARE_STATE("Fax3DecodeRLE");
        int mode = sp->mode;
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
        thisrun = sp->curruns;
        while(occ > 0) {
                a0 = 0;
                RunLength = 0;
                pa = thisrun;
                EXPAND1D(EOFRLE);
                (*sp->fill)(buf, thisrun, pa, lastx);
                /*
                 * Row-end alignment for RLE/RLEW.
                 *
                 * The bit accumulator may have pre-fetched 0, 1, or 2 bytes
                 * beyond the logical end of the row's codes.  We must flush it
                 * entirely and re-position the raw stream pointer at the next
                 * aligned boundary.
                 *
                 * BitsAvail is always a multiple of 8 here because EXPAND1D
                 * only loads bytes (NeedBits8/16), so pre-fetched data is
                 * always whole bytes.
                 */
                if(mode & (CF_MODE_BYTEALIGN | CF_MODE_WORDALIGN)) {
                        /* Un-consume any pre-fetched bytes still sitting in the
                         * accumulator */
                        int prefetched = BitsAvail / 8;
                        sp->rawcc -= (tmsize_t)((uint8_t *)cp - sp->rawcp);
                        sp->rawcp = (uint8_t *)cp;
                        sp->rawcp -= prefetched;
                        sp->rawcc += prefetched;
                        BitsAvail = 0;
                        BitAcc = 0;

                        if(mode & CF_MODE_WORDALIGN) {
                                /* Advance past the pad byte if the stream is at
                                 * an odd offset */
                                if(((uintptr_t)sp->rawcp & 1) &&
                                   sp->rawcc > 0) {
                                        sp->rawcp++;
                                        sp->rawcc--;
                                }
                        }
                        /* Re-load the cache */
                        cp = (unsigned char *)sp->rawcp;
                        ep = cp + sp->rawcc;
                }
                buf += sp->rowbytes;
                occ -= sp->rowbytes;
                sp->line++;
                continue;
        EOFRLE:
                (*sp->fill)(buf, thisrun, pa, lastx);
                UNCACHE_STATE();
                return -1;
        }
        UNCACHE_STATE();
        return 1;
}

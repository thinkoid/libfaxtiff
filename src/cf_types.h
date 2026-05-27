#ifndef CF_TYPES_H
#define CF_TYPES_H

/*
 * Minimal type definitions extracted from tiff.h / tiffiop.h.
 * Everything TIFF-specific is removed; only what the codec actually needs.
 */

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h> /* ssize_t */

/* tmsize_t: signed size type used throughout the original codec */
typedef ssize_t tmsize_t;

/* Group 3 option bits (GROUP3OPT_* in tiff.h) */
#define GROUP3OPT_2DENCODING 0x1
#define GROUP3OPT_UNCOMPRESSED 0x2
#define GROUP3OPT_FILLBITS 0x4

/* Group 4 option bits */
#define GROUP4OPT_UNCOMPRESSED 0x2

/* Fill order constants */
#define FILLORDER_MSB2LSB 1
#define FILLORDER_LSB2MSB 2

/*
 * TIFFroundup_32 / TIFFSafeMultiply: used in Fax3SetupState for run array
 * allocation.  Reproduced verbatim from tiffiop.h.
 */
#define TIFFhowmany_32(x, y)                                                   \
        (((uint32_t)(x) + (uint32_t)(y) - 1U) / (uint32_t)(y))
#define TIFFroundup_32(x, y) (TIFFhowmany_32(x, y) * (y))

#define TIFFSafeMultiply(t, v, m)                                              \
        ((((t)(m) != (t)0) && (((t)(((v) * (m)) / (m))) == (t)(v)))            \
             ? (t)((v) * (m))                                                  \
             : (t)0)

#endif /* CF_TYPES_H */

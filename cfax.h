#ifndef CFAX_H
#define CFAX_H

/*
 * .cfax file format
 * =================
 * A self-describing container for CCITT-encoded bitonal image data.
 *
 * Layout:
 *   [CfaxHeader]  fixed-size, little-endian
 *   [encoded data] exactly hdr.data_bytes bytes
 *
 * All multi-byte integer fields are little-endian.
 */

#include <stdint.h>

#define CFAX_MAGIC    0x58414643UL   /* "CFAX" as LE uint32 */
#define CFAX_VERSION  1

/* Maps to CCITTVariant in ccittfax.h */
#define CFAX_G3_1D    0
#define CFAX_G3_2D    1
#define CFAX_G4       2
#define CFAX_RLE      3
#define CFAX_RLEW     4

/* Maps to CCITT_FILL_* in ccittfax.h */
#define CFAX_FILL_MSB2LSB  1
#define CFAX_FILL_LSB2MSB  2

#pragma pack(push, 1)
typedef struct {
    uint32_t magic;        /* CFAX_MAGIC                              */
    uint8_t  version;      /* CFAX_VERSION                            */
    uint8_t  variant;      /* CFAX_G3_1D / G3_2D / G4 / RLE / RLEW   */
    uint8_t  fill_order;   /* CFAX_FILL_MSB2LSB or CFAX_FILL_LSB2MSB  */
    uint8_t  mode_flags;   /* CCITT_MODE_* bits (NORTC, NOEOL, etc.)  */
    uint32_t width;        /* image width in pixels                   */
    uint32_t height;       /* image height in rows                    */
    uint8_t  maxk;         /* K factor for G3_2D (2 or 4); 0 = N/A   */
    uint8_t  _pad[3];      /* reserved, write 0                       */
    uint32_t data_bytes;   /* byte count of encoded data that follows */
} CfaxHeader;
#pragma pack(pop)

#endif /* CFAX_H */

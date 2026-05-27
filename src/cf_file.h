#ifndef CF_FILE_H
#define CF_FILE_H

/*
 * .cfax file format
 * =================
 * A self-describing container for CCITT-encoded bitonal image data.
 *
 * Layout:
 *   [cf_file_hdr_t]  fixed-size, little-endian
 *   [encoded data] exactly hdr.data_bytes bytes
 *
 * All multi-byte integer fields are little-endian.
 */

#include <stdint.h>

#define CF_FILE_MAGIC 0x58414643UL /* "CFAX" as LE uint32 */
#define CF_FILE_VERSION 1

/* Maps to cf_variant_t in cf.h */
#define CF_FILE_G3_1D 0
#define CF_FILE_G3_2D 1
#define CF_FILE_G4 2
#define CF_FILE_RLE 3
#define CF_FILE_RLEW 4

/* Maps to CF_FILL_* in cf.h */
#define CF_FILE_FILL_MSB2LSB 1
#define CF_FILE_FILL_LSB2MSB 2

#pragma pack(push, 1)
typedef struct {
        uint32_t magic;      /* CF_FILE_MAGIC                              */
        uint8_t version;     /* CF_FILE_VERSION                            */
        uint8_t variant;     /* CF_FILE_G3_1D / G3_2D / G4 / RLE / RLEW   */
        uint8_t fill_order;  /* CF_FILE_FILL_MSB2LSB or CF_FILE_FILL_LSB2MSB  */
        uint8_t mode_flags;  /* CF_MODE_* bits (NORTC, NOEOL, etc.)  */
        uint32_t width;      /* image width in pixels                   */
        uint32_t height;     /* image height in rows                    */
        uint8_t maxk;        /* K factor for G3_2D (2 or 4); 0 = N/A   */
        uint8_t _pad[3];     /* reserved, write 0                       */
        uint32_t data_bytes; /* byte count of encoded data that follows */
} cf_file_hdr_t;
#pragma pack(pop)

#endif /* CF_FILE_H */

/* Mode flag bits stored in cf_file_hdr_t.mode_flags */
#define CF_FILE_MODE_NORTC     0x01 /* G3: no RTC at end of data */
#define CF_FILE_MODE_NOEOL     0x02 /* G3: no EOL code per row */
#define CF_FILE_MODE_NOEOFB    0x10 /* G4: no EOFB at end of data */

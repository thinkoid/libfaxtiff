#ifndef CF_FILE_H
#define CF_FILE_H

/*
 * .cfax file format
 * =================
 * A self-describing container for CCITT-encoded bitonal image data.
 *
 * Layout (all integers big-endian / network byte order):
 *
 *   Offset  Size  Field
 *   ------  ----  -----
 *        0     4  magic       CF_FILE_MAGIC ("CFAX")
 *        4     1  version     CF_FILE_VERSION
 *        5     1  variant     CF_FILE_G3_1D / G3_2D / G4
 *        6     1  fill_order  CF_FILE_FILL_MSB2LSB or CF_FILE_FILL_LSB2MSB
 *        7     1  mode_flags  CF_FILE_MODE_* bits
 *        8     4  width       image width in pixels
 *       12     4  height      image height in rows
 *       16     1  maxk        K factor for G3_2D (2 or 4); 0 = N/A
 *       17     3  (reserved, write zero)
 *       20     4  data_bytes  byte count of encoded data that follows
 *   ------
 *       24     total header size (CF_FILE_HDR_SIZE)
 *
 *   [encoded data]  exactly data_bytes bytes
 *
 * There is no in-memory struct for this header.  Callers use
 * cf_file_hdr_write() and cf_file_hdr_read() to serialize/deserialize
 * into a fixed-size byte buffer (cf_file_hdr_buf_t).
 */

#include <stdint.h>
#include <string.h>

/* Magic bytes: ASCII "CFAX" */
#define CF_FILE_MAGIC_0 'C'
#define CF_FILE_MAGIC_1 'F'
#define CF_FILE_MAGIC_2 'A'
#define CF_FILE_MAGIC_3 'X'

#define CF_FILE_VERSION 1

/* Field offsets within the serialized header */
#define CF_FILE_OFF_MAGIC      0
#define CF_FILE_OFF_VERSION    4
#define CF_FILE_OFF_VARIANT    5
#define CF_FILE_OFF_FILL_ORDER 6
#define CF_FILE_OFF_MODE_FLAGS 7
#define CF_FILE_OFF_WIDTH      8
#define CF_FILE_OFF_HEIGHT    12
#define CF_FILE_OFF_MAXK      16
#define CF_FILE_OFF_PAD       17  /* 3 bytes, write zero */
#define CF_FILE_OFF_DATA_BYTES 20
#define CF_FILE_HDR_SIZE      24

/* Maps to cf_variant_t / ccittfax_variant_t */
#define CF_FILE_G3_1D 0
#define CF_FILE_G3_2D 1
#define CF_FILE_G4    2

/* Maps to CF_FILL_* / ccittfax_fill_t */
#define CF_FILE_FILL_MSB2LSB 1
#define CF_FILE_FILL_LSB2MSB 2

/* Mode flag bits (CF_FILE_OFF_MODE_FLAGS) */
#define CF_FILE_MODE_NORTC  0x01 /* G3: no RTC at end of data */
#define CF_FILE_MODE_NOEOL  0x02 /* G3: no EOL code per row   */
#define CF_FILE_MODE_NOEOFB 0x10 /* G4: no EOFB at end of data */

/* Raw byte buffer for one serialized header */
typedef unsigned char cf_file_hdr_buf_t[CF_FILE_HDR_SIZE];

/*
 * Parsed header fields.  Populated by cf_file_hdr_read(); consumed by
 * cf_file_hdr_write().
 */
typedef struct {
        uint32_t width;
        uint32_t height;
        uint32_t data_bytes;
        unsigned char  version;
        unsigned char  variant;
        unsigned char  fill_order;
        unsigned char  mode_flags;
        unsigned char  maxk;
} cf_file_hdr_t;

/* ------------------------------------------------------------------ */
/* Serialization helpers (static inline; no separate .c required)     */
/* ------------------------------------------------------------------ */

static inline void cf__put_u32be(unsigned char *dst, uint32_t v)
{
        dst[0] = (unsigned char)(v >> 24);
        dst[1] = (unsigned char)(v >> 16);
        dst[2] = (unsigned char)(v >>  8);
        dst[3] = (unsigned char)(v      );
}

static inline uint32_t cf__get_u32be(const unsigned char *src)
{
        return ((uint32_t)src[0] << 24) | ((uint32_t)src[1] << 16) |
               ((uint32_t)src[2] <<  8) |  (uint32_t)src[3];
}

/*
 * Serialize hdr into buf.  Always writes exactly CF_FILE_HDR_SIZE bytes.
 */
static inline void cf_file_hdr_write(cf_file_hdr_buf_t buf,
                                     const cf_file_hdr_t *hdr)
{
        memset(buf, 0, CF_FILE_HDR_SIZE);
        buf[CF_FILE_OFF_MAGIC + 0] = CF_FILE_MAGIC_0;
        buf[CF_FILE_OFF_MAGIC + 1] = CF_FILE_MAGIC_1;
        buf[CF_FILE_OFF_MAGIC + 2] = CF_FILE_MAGIC_2;
        buf[CF_FILE_OFF_MAGIC + 3] = CF_FILE_MAGIC_3;
        buf[CF_FILE_OFF_VERSION]    = hdr->version;
        buf[CF_FILE_OFF_VARIANT]    = hdr->variant;
        buf[CF_FILE_OFF_FILL_ORDER] = hdr->fill_order;
        buf[CF_FILE_OFF_MODE_FLAGS] = hdr->mode_flags;
        cf__put_u32be(buf + CF_FILE_OFF_WIDTH,      hdr->width);
        cf__put_u32be(buf + CF_FILE_OFF_HEIGHT,     hdr->height);
        buf[CF_FILE_OFF_MAXK]       = hdr->maxk;
        /* CF_FILE_OFF_PAD: already zeroed by memset */
        cf__put_u32be(buf + CF_FILE_OFF_DATA_BYTES, hdr->data_bytes);
}

/*
 * Deserialize buf into hdr.  Returns 0 if the magic is wrong or the
 * version is unsupported, 1 on success.
 */
static inline int cf_file_hdr_read(const cf_file_hdr_buf_t buf,
                                   cf_file_hdr_t *hdr)
{
        if(buf[CF_FILE_OFF_MAGIC + 0] != CF_FILE_MAGIC_0 ||
           buf[CF_FILE_OFF_MAGIC + 1] != CF_FILE_MAGIC_1 ||
           buf[CF_FILE_OFF_MAGIC + 2] != CF_FILE_MAGIC_2 ||
           buf[CF_FILE_OFF_MAGIC + 3] != CF_FILE_MAGIC_3)
                return 0;

        hdr->version    = buf[CF_FILE_OFF_VERSION];
        if(hdr->version != CF_FILE_VERSION)
                return 0;

        hdr->variant    = buf[CF_FILE_OFF_VARIANT];
        hdr->fill_order = buf[CF_FILE_OFF_FILL_ORDER];
        hdr->mode_flags = buf[CF_FILE_OFF_MODE_FLAGS];
        hdr->width      = cf__get_u32be(buf + CF_FILE_OFF_WIDTH);
        hdr->height     = cf__get_u32be(buf + CF_FILE_OFF_HEIGHT);
        hdr->maxk       = buf[CF_FILE_OFF_MAXK];
        hdr->data_bytes = cf__get_u32be(buf + CF_FILE_OFF_DATA_BYTES);
        return 1;
}

#endif /* CF_FILE_H */

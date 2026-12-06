/*
 * jpegc: baseline JPEG entropy codec working on quantized DCT coefficients, streamed one MCU at a
 * time. Portable C99 + libc string only: no malloc, no float, no libjpeg, so it can move to the
 * camera's ARM (DIGIC 4 has no FPU) unchanged. Memory is the jc_info (~3 KB), a decoder (~13 KB),
 * an encoder (~5 KB) and one MCU of coefficients (<= 10 blocks of 64 int16), whatever the image size.
 *
 * Scope: sequential baseline/extended 8-bit Huffman, one scan, 1 or 3 components, restart
 * intervals. Anything else (progressive, arithmetic, 12-bit, multi-scan) is rejected, not guessed.
 * Everything before the entropy data (EXIF, APPn incl. Canon markers, DQT, DHT, ...) and everything
 * after it (EOI, trailing data) is copied byte for byte.
 *
 * Coefficients are in zigzag order exactly as coded; blk[0] is the ABSOLUTE DC (the codec does the
 * differential coding), so a callback may edit any coefficient independently.
 */
#ifndef JPEGC_H
#define JPEGC_H
#include <stddef.h>
#include <stdint.h>

enum {
    JC_OK = 0,
    JC_ERR_FORMAT = -1,     /* not a JPEG, or truncated headers */
    JC_ERR_UNSUPPORTED = -2,/* valid JPEG we deliberately don't handle */
    JC_ERR_DATA = -3,       /* corrupt entropy data (bad code, overrun, missing RSTn) */
    JC_ERR_SINK = -4        /* the output sink refused a write */
};

#define JC_MAX_BLK 10       /* JPEG limit: blocks per MCU */

typedef struct { uint8_t bits[17]; uint8_t val[256]; } jc_hdef;   /* bits[1..16] code counts */

typedef struct {
    uint16_t width, height;
    uint8_t ncomp;
    struct { uint8_t id, h, v, tq, td, ta; } comp[3];   /* td/ta: Huffman table ids from SOS */
    uint16_t dqt[4][64];    /* zigzag order, as stored in the file */
    uint8_t  dqt_set[4];
    jc_hdef  dc[4], ac[4];
    uint8_t  dc_set[4], ac_set[4];
    uint16_t restart_interval;  /* MCUs, 0 = none */
    size_t   scan_off;      /* offset of first entropy-coded byte == length of the header to copy */
    /* MCU layout, derived */
    uint16_t mcus_x, mcus_y;
    uint8_t  nblk;          /* blocks per MCU */
    uint8_t  blk_comp[JC_MAX_BLK], blk_dx[JC_MAX_BLK], blk_dy[JC_MAX_BLK];
    uint8_t  hmax, vmax;
} jc_info;

extern const uint8_t jc_zigzag[64];     /* zigzag index -> natural (row*8+col) index */

int jc_parse(jc_info *info, const uint8_t *buf, size_t len);

/* ---- decoder ---- */
typedef struct { uint16_t look[512]; int32_t maxcode[18]; int32_t valoff[17]; const uint8_t *val; uint8_t ok; } jc_dtab;

typedef struct {
    const jc_info *info;
    const uint8_t *base, *p, *end;
    uint32_t acc; int nb;       /* bit buffer, newest bit in bit 0 */
    int vz;                     /* virtual zero bits appended after a marker/end */
    int marker_hit;
    int pred[3];
    uint32_t mcu, rst_next;
    jc_dtab dc[4], ac[4];
    unsigned flags;
} jc_dec;

/* flags reported by jc_dec_finish; non-zero means a re-encode may not be byte-identical */
#define JC_F_PAD_NOT_ONES 1u    /* padding bits before a marker were not all 1 */
#define JC_F_EXTRA_BYTES  2u    /* whole bytes between the last MCU and the marker */

int jc_dec_init(jc_dec *d, const jc_info *info, const uint8_t *buf, size_t len);
int jc_dec_mcu(jc_dec *d, int16_t blk[][64]);        /* next MCU in scan order */
/* After the last MCU: *scan_end = offset of the marker that ends the scan (start of the trailer). */
int jc_dec_finish(jc_dec *d, size_t *scan_end);

/* ---- encoder ---- */
typedef int (*jc_sink)(void *ctx, const uint8_t *data, size_t n);   /* return 0 on success */

typedef struct {
    const jc_info *info;
    jc_sink sink; void *ctx;
    uint32_t acc; int nb;
    int pred[3];
    uint32_t mcu; uint8_t rst_n;
    uint16_t dccode[4][12]; uint8_t dclen[4][12];
    uint16_t accode[4][256]; uint8_t aclen[4][256];
    uint8_t buf[1024]; size_t n;
    int err;
} jc_enc;

int jc_enc_init(jc_enc *e, const jc_info *info, jc_sink sink, void *ctx);
int jc_enc_mcu(jc_enc *e, int16_t blk[][64]);
int jc_enc_finish(jc_enc *e);     /* pads and flushes; does NOT write EOI */

/* ---- whole-file pipeline ---- */
typedef void (*jc_mcu_cb)(void *ctx, const jc_info *info, int mx, int my, int16_t blk[][64]);
typedef struct { unsigned flags; size_t scan_in_len; } jc_stats;

/* in -> header copy, decoded MCUs through cb (may be NULL), re-encode, trailer copy -> sink. */
int jc_process(const uint8_t *in, size_t len, jc_mcu_cb cb, void *cb_ctx, jc_sink sink, void *sink_ctx, jc_stats *st);

#endif

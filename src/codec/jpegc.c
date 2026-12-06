#include <stddef.h>
#include <string.h>
#include "jpegc.h"

const uint8_t jc_zigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

/* ------------------------------------------------------------------ input window */

void jc_in_init(jc_in *in, jc_read rd, void *rctx)
{
    in->rd = rd; in->rctx = rctx;
    in->pos = in->len = in->teepos = in->dropped = 0;
    in->eof = in->err = 0;
    in->tee = NULL; in->tctx = NULL;
}

static void in_tee(jc_in *in)
{
    if (in->tee && in->pos > in->teepos && !in->err && in->tee(in->tctx, in->buf + in->teepos, in->pos - in->teepos))
        in->err = JC_ERR_SINK;
    in->teepos = in->pos;
}

/* Make at least k unread bytes available (fewer only at the end of the file or on error); returns how many are. */
static size_t in_need(jc_in *in, size_t k)
{
    if (in->len - in->pos >= k || in->eof || in->err) return in->len - in->pos;
    in_tee(in);
    memmove(in->buf, in->buf + in->pos, in->len - in->pos);
    in->dropped += in->pos; in->len -= in->pos; in->pos = in->teepos = 0;
    while (in->len < k && !in->eof) {
        int r = in->rd(in->rctx, in->buf + in->len, JC_IN_BUF - in->len);
        if (r < 0) { in->err = JC_ERR_IO; break; }
        if (r == 0) in->eof = 1;
        in->len += (size_t)r;
    }
    return in->len - in->pos;
}

static size_t in_off(const jc_in *in) { return in->dropped + in->pos; }

/* Copy n bytes out (dst may be NULL to skip them). 0 on success. */
static int in_take(jc_in *in, uint8_t *dst, size_t n)
{
    while (n) {
        size_t a = in_need(in, 1);
        if (!a) return in->err ? in->err : JC_ERR_FORMAT;
        if (a > n) a = n;
        if (dst) { memcpy(dst, in->buf + in->pos, a); dst += a; }
        in->pos += a; n -= a;
    }
    return JC_OK;
}

/* Everything unread goes to the sink, then the rest of the source until its end. */
static int in_copy_rest(jc_in *in, jc_sink sink, void *ctx)
{
    for (;;) {
        if (in->pos < in->len && sink(ctx, in->buf + in->pos, in->len - in->pos)) return JC_ERR_SINK;
        in->pos = in->len; in->teepos = in->pos;
        if (in->eof) return in->err;
        in_need(in, 1);
        if (in->err) return in->err;
        if (in->pos >= in->len) return JC_OK;
    }
}

/* ------------------------------------------------------------------ parser */

#define SEG_MAX 1100            /* largest DQT / SOF / DHT / SOS / DRI segment body we accept (4 full DHT tables = 1092) */

int jc_parse(jc_info *in, jc_in *s)
{
    uint8_t seg[SEG_MAX];
    int rc, have_sof = 0;
    memset(in, 0, sizeof *in);
    if ((rc = in_take(s, seg, 2))) return rc == JC_ERR_FORMAT ? JC_ERR_FORMAT : rc;
    if (seg[0] != 0xFF || seg[1] != 0xD8) return JC_ERR_FORMAT;
    for (;;) {
        unsigned m;
        if ((rc = in_take(s, seg, 2))) return rc;
        if (seg[0] != 0xFF) return JC_ERR_FORMAT;
        m = seg[1];
        while (m == 0xFF) { if ((rc = in_take(s, seg + 1, 1))) return rc; m = seg[1]; }    /* fill bytes */
        if (m == 0xD9 || m == 0xD8) return JC_ERR_FORMAT;
        if ((rc = in_take(s, seg, 2))) return rc;
        size_t L = be16(seg);
        if (L < 2) return JC_ERR_FORMAT;
        size_t sl = L - 2;
        int wanted = m == 0xDB || m == 0xC0 || m == 0xC1 || m == 0xC4 || m == 0xDD || m == 0xDA;
        if (m >= 0xC2 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) return JC_ERR_UNSUPPORTED;   /* progressive, lossless, arithmetic */
        if (!wanted) { if ((rc = in_take(s, NULL, sl))) return rc; continue; }
        if (sl > SEG_MAX) return JC_ERR_UNSUPPORTED;
        if ((rc = in_take(s, seg, sl))) return rc;
        const uint8_t *p = seg;
        if (m == 0xDB) {
            while (sl) {
                unsigned pq = p[0] >> 4, tq = p[0] & 15;
                if (pq != 0) return JC_ERR_UNSUPPORTED;           /* 16-bit tables */
                if (tq > 3 || sl < 65) return JC_ERR_FORMAT;
                for (int k = 0; k < 64; k++) in->dqt[tq][k] = p[1 + k];
                in->dqt_set[tq] = 1; p += 65; sl -= 65;
            }
        } else if (m == 0xC0 || m == 0xC1) {
            if (sl < 6 || p[0] != 8) return JC_ERR_UNSUPPORTED;
            in->height = (uint16_t)be16(p + 1); in->width = (uint16_t)be16(p + 3); in->ncomp = p[5];
            if (!in->width || !in->height) return JC_ERR_UNSUPPORTED;   /* height 0 = DNL */
            if ((in->ncomp != 1 && in->ncomp != 3) || sl < 6u + 3u * in->ncomp) return JC_ERR_UNSUPPORTED;
            for (int c = 0; c < in->ncomp; c++) {
                in->comp[c].id = p[6 + 3 * c]; in->comp[c].h = p[7 + 3 * c] >> 4;
                in->comp[c].v = p[7 + 3 * c] & 15; in->comp[c].tq = p[8 + 3 * c];
                if (in->comp[c].h < 1 || in->comp[c].h > 4 || in->comp[c].v < 1 || in->comp[c].v > 4 || in->comp[c].tq > 3)
                    return JC_ERR_UNSUPPORTED;
            }
            have_sof = 1;
        } else if (m == 0xC4) {
            while (sl) {
                if (sl < 17) return JC_ERR_FORMAT;
                unsigned tc = p[0] >> 4, th = p[0] & 15; unsigned tot = 0;
                if (tc > 1 || th > 3) return JC_ERR_FORMAT;
                jc_hdef *h = tc ? &in->ac[th] : &in->dc[th];
                h->bits[0] = 0;
                for (int k = 1; k <= 16; k++) { h->bits[k] = p[k]; tot += p[k]; }
                if (tot > 256 || sl < 17 + tot) return JC_ERR_FORMAT;
                memset(h->val, 0, sizeof h->val); memcpy(h->val, p + 17, tot);
                (tc ? in->ac_set : in->dc_set)[th] = 1; p += 17 + tot; sl -= 17 + tot;
            }
        } else if (m == 0xDD) {
            if (sl < 2) return JC_ERR_FORMAT;
            in->restart_interval = (uint16_t)be16(p);
        } else {                                                  /* 0xDA: SOS, the last header */
            if (!have_sof || sl < 1 || p[0] != in->ncomp || sl < 1u + 2u * p[0] + 3) return JC_ERR_UNSUPPORTED;
            for (int c = 0; c < in->ncomp; c++) {
                if (p[1 + 2 * c] != in->comp[c].id) return JC_ERR_UNSUPPORTED;   /* multi-scan / reordered */
                in->comp[c].td = p[2 + 2 * c] >> 4; in->comp[c].ta = p[2 + 2 * c] & 15;
                if (in->comp[c].td > 3 || in->comp[c].ta > 3 || !in->dc_set[in->comp[c].td] ||
                    !in->ac_set[in->comp[c].ta] || !in->dqt_set[in->comp[c].tq]) return JC_ERR_FORMAT;
            }
            const uint8_t *t = p + 1 + 2 * in->ncomp;
            if (t[0] != 0 || t[1] != 63 || t[2] != 0) return JC_ERR_UNSUPPORTED;
            in->scan_off = in_off(s);
            break;
        }
    }
    in_tee(s);
    if (s->err) return s->err;

    /* MCU layout */
    if (in->ncomp == 1) {
        in->hmax = in->vmax = 1; in->nblk = 1;       /* single component scan is non-interleaved: 1 block/MCU */
        in->mcus_x = (uint16_t)((in->width + 7) / 8); in->mcus_y = (uint16_t)((in->height + 7) / 8);
    } else {
        in->hmax = in->vmax = 1;
        for (int c = 0; c < 3; c++) {
            if (in->comp[c].h > in->hmax) in->hmax = in->comp[c].h;
            if (in->comp[c].v > in->vmax) in->vmax = in->comp[c].v;
        }
        unsigned mw = 8u * in->hmax, mh = 8u * in->vmax; int k = 0;
        in->mcus_x = (uint16_t)((in->width + mw - 1) / mw); in->mcus_y = (uint16_t)((in->height + mh - 1) / mh);
        for (int c = 0; c < 3; c++)
            for (int v = 0; v < in->comp[c].v; v++)
                for (int h = 0; h < in->comp[c].h; h++) {
                    if (k >= JC_MAX_BLK) return JC_ERR_UNSUPPORTED;
                    in->blk_comp[k] = (uint8_t)c; in->blk_dx[k] = (uint8_t)h; in->blk_dy[k] = (uint8_t)v; k++;
                }
        in->nblk = (uint8_t)k;
    }
    return JC_OK;
}

/* ------------------------------------------------------------------ decoder */

static int build_dtab(jc_dtab *t, const jc_hdef *h)
{
    memset(t, 0, sizeof *t);
    int32_t code = 0; int k = 0;
    t->val = h->val;
    for (int l = 1; l <= 16; l++) {
        t->valoff[l] = k - code;
        for (int j = 0; j < h->bits[l]; j++, code++, k++) {
            if (l <= JC_LOOK_BITS) {                          /* fast lookup: every prefix of this code */
                int lo = (int)(code << (JC_LOOK_BITS - l)), cnt = 1 << (JC_LOOK_BITS - l);
                if (lo + cnt > (1 << JC_LOOK_BITS)) return JC_ERR_FORMAT;
                for (int q = 0; q < cnt; q++) t->look[lo + q] = (uint16_t)(l << 8 | h->val[k]);
            }
        }
        t->maxcode[l] = h->bits[l] ? code - 1 : -1;
        if (code > (1 << l)) return JC_ERR_FORMAT;           /* over-subscribed */
        code <<= 1;
    }
    t->maxcode[17] = 0x7FFFFFFF;
    t->ok = 1;
    return JC_OK;
}

int jc_dec_init(jc_dec *d, const jc_info *info, jc_in *in)
{
    memset(d, 0, sizeof *d);
    d->info = info; d->in = in;
    for (int i = 0; i < 4; i++) {
        if (info->dc_set[i] && build_dtab(&d->dc[i], &info->dc[i])) return JC_ERR_FORMAT;
        if (info->ac_set[i] && build_dtab(&d->ac[i], &info->ac[i])) return JC_ERR_FORMAT;
    }
    for (int c = 0; c < info->ncomp; c++) { d->dct[c] = &d->dc[info->comp[c].td]; d->act[c] = &d->ac[info->comp[c].ta]; }
    return JC_OK;
}

/* Refill the bit buffer to 25..32 bits. The fast path takes bytes straight from the window; a 0xFF, the end of the
 * window or of the file go through the careful loop below it. */
static void fill(jc_dec *d)
{
    jc_in *in = d->in;
    if (!d->marker_hit && in->len - in->pos >= 8) {
        const uint8_t *p = in->buf + in->pos;
        uint32_t acc = d->acc; int nb = d->nb;
        while (nb <= 24) {
            unsigned b = *p;
            if (b == 0xFF) {
                if (p[1] != 0x00) break;                                         /* a marker: the slow loop decides */
                p++;                                                             /* stuffed 0xFF: skip the 0x00 */
            }
            p++; acc = acc << 8 | b; nb += 8;
        }
        d->acc = acc; d->nb = nb; in->pos = (size_t)(p - in->buf);
        if (nb > 24) return;
    }
    while (d->nb <= 24) {
        unsigned b = 0;
        if (d->marker_hit) d->vz += 8;
        else {
            if (in->len - in->pos < 2) in_need(in, 2);
            size_t av = in->len - in->pos;
            if (!av) { d->marker_hit = 1; d->vz += 8; }                          /* end of file or read error */
            else {
                b = in->buf[in->pos];
                if (b == 0xFF) {
                    if (av >= 2 && in->buf[in->pos + 1] == 0x00) in->pos += 2;   /* stuffed 0xFF */
                    else { b = 0; d->marker_hit = 1; d->vz += 8; }               /* a marker: leave it unread */
                } else in->pos++;
            }
        }
        d->acc = d->acc << 8 | b; d->nb += 8;
    }
}

/* Move the input to the next marker (FF followed by neither 00 nor FF). Returns 1 if bytes were skipped. */
static int seek_marker(jc_in *in)
{
    int skipped = 0;
    for (;;) {
        if (in->len - in->pos < 2) in_need(in, 2);
        if (in->len - in->pos < 2) return skipped;
        if (in->buf[in->pos] == 0xFF && in->buf[in->pos + 1] != 0 && in->buf[in->pos + 1] != 0xFF) return skipped;
        in->pos++; skipped = 1;
    }
}

/* Codes longer than the lookup: w is the next 16 bits. Returns length << 8 | symbol, or -1. */
static int huff_slow(const jc_dtab *t, unsigned w)
{
    for (int l = JC_LOOK_BITS + 1; l <= 16; l++) {
        int32_t c = (int32_t)(w >> (16 - l));
        if (c <= t->maxcode[l]) return l << 8 | t->val[t->valoff[l] + c];
    }
    return -1;
}

static inline __attribute__((always_inline)) int extend(unsigned v, int s) { return v < (1u << (s - 1)) ? (int)v - (int)(1u << s) + 1 : (int)v; }

/* One block, bit buffer and read pointer kept in locals. mode: 0 = store the coefficients in blk, 1 = scan (no store,
 * energy kept when q is set), 2 = skip (chroma: only the symbols are walked). Constant at every call site, so each
 * use compiles to its own tight loop.
 *
 * REFILL adds 16 bits straight from the window when it can (two plain bytes, both inside the window); a 0xFF, the end of
 * the window or of the file go through fill(), which knows about stuffing, markers and the end. */
#define REFILL() do { \
    if (p + 2 <= end && p[0] != 0xFF && p[1] != 0xFF) { acc = acc << 16 | (uint32_t)p[0] << 8 | p[1]; nb += 16; p += 2; } \
    else { in->pos = (size_t)(p - in->buf); d->acc = acc; d->nb = nb; fill(d); acc = d->acc; nb = d->nb; \
           p = in->buf + in->pos; end = in->buf + in->len; } \
} while (0)
#define NEED(n) do { if (nb < (n)) REFILL(); } while (0)

static inline __attribute__((always_inline))
int dec_block(jc_dec *d, int16_t *blk, const jc_dtab *dc, const jc_dtab *ac, int *pred, const uint16_t *q, uint64_t *e2out, int mode)
{
    jc_in *in = d->in;
    uint32_t acc = d->acc; int nb = d->nb;
    const uint8_t *p = in->buf + in->pos, *end = in->buf + in->len;
    uint64_t e2 = 0;
    unsigned e; int s;
    if (mode == 0) memset(blk, 0, 64 * sizeof *blk);
    NEED(16);
    e = dc->look[(acc >> (nb - JC_LOOK_BITS)) & ((1 << JC_LOOK_BITS) - 1)];
    if (!e && (int)(e = (unsigned)huff_slow(dc, (acc >> (nb - 16)) & 0xFFFF)) < 0) goto bad;
    nb -= (int)(e >> 8); s = (int)(e & 255);
    if (s > 11) goto bad;
    if (s) {
        NEED(s);
        nb -= s;
        *pred += extend((acc >> nb) & ((1u << s) - 1), s);
    }
    if (*pred < -32768 || *pred > 32767) goto bad;
    if (mode == 0) blk[0] = (int16_t)*pred;
    for (int k = 1; k < 64;) {
        NEED(16);
        e = ac->look[(acc >> (nb - JC_LOOK_BITS)) & ((1 << JC_LOOK_BITS) - 1)];
        if (!e && (int)(e = (unsigned)huff_slow(ac, (acc >> (nb - 16)) & 0xFFFF)) < 0) goto bad;
        nb -= (int)(e >> 8);
        int r = (int)(e >> 4) & 15; s = (int)e & 15;
        if (!s) { if (r == 15) { k += 16; if (k > 64) goto bad; continue; } break; }
        k += r;
        if (k > 63) goto bad;
        NEED(s);
        nb -= s;
        if (mode != 2) {
            int v = extend((acc >> nb) & ((1u << s) - 1), s);
            if (mode == 0) blk[k] = (int16_t)v;
            if (q) { uint32_t c = (uint32_t)(v < 0 ? -v : v) * q[k]; e2 += (uint64_t)c * c; }
        }
        k++;
    }
    in->pos = (size_t)(p - in->buf); d->acc = acc; d->nb = nb;
    *e2out = e2;
    return nb < d->vz ? JC_ERR_DATA : JC_OK;              /* consumed bits that were never in the file */
bad:
    in->pos = (size_t)(p - in->buf); d->acc = acc; d->nb = nb;
    return JC_ERR_DATA;
}

/* Drop the padding bits before a marker, noting anything unusual. */
static void align(jc_dec *d)
{
    int real = d->nb - d->vz;
    if (real > 0) {
        if (real >= 8) d->flags |= JC_F_EXTRA_BYTES;
        unsigned m = real >= 32 ? 0xFFFFFFFFu : (1u << real) - 1;
        if (((d->acc >> d->vz) & m) != m) d->flags |= JC_F_PAD_NOT_ONES;
    }
    d->acc = 0; d->nb = 0; d->vz = 0;
}

static int dec_restart(jc_dec *d)
{
    align(d);
    jc_in *in = d->in;
    if (!d->marker_hit && seek_marker(in)) d->flags |= JC_F_EXTRA_BYTES;   /* reader had not reached the marker yet */
    if (in_need(in, 2) < 2 || in->buf[in->pos] != 0xFF || in->buf[in->pos + 1] != (0xD0 | (d->rst_next & 7))) return JC_ERR_DATA;
    in->pos += 2; d->rst_next++; d->marker_hit = 0;
    d->pred[0] = d->pred[1] = d->pred[2] = 0;
    return JC_OK;
}

int jc_dec_mcu(jc_dec *d, int16_t blk[][64])
{
    const jc_info *in = d->info;
    uint64_t *e2 = ((jc_info *)(uintptr_t)in)->e2;          /* the decoder's side channel to the callbacks, see jpegc.h */
    if (in->restart_interval && d->mcu && d->mcu % in->restart_interval == 0) {
        int rc = dec_restart(d);
        if (rc) return rc;
    }
    for (int b = 0; b < in->nblk; b++) {
        int c = in->blk_comp[b];
        int rc = dec_block(d, blk[b], d->dct[c], d->act[c], &d->pred[c], c ? NULL : in->dqt[in->comp[0].tq], &e2[b], 0);
        if (rc) return rc;
    }
    d->mcu++;
    return JC_OK;
}

int jc_dec_mcu_scan(jc_dec *d)
{
    const jc_info *in = d->info;
    uint64_t *e2 = ((jc_info *)(uintptr_t)in)->e2;
    if (in->restart_interval && d->mcu && d->mcu % in->restart_interval == 0) {
        int rc = dec_restart(d);
        if (rc) return rc;
    }
    for (int b = 0; b < in->nblk; b++) {
        int c = in->blk_comp[b];
        int rc = c ? dec_block(d, NULL, d->dct[c], d->act[c], &d->pred[c], NULL, &e2[b], 2)
                   : dec_block(d, NULL, d->dct[c], d->act[c], &d->pred[c], in->dqt[in->comp[0].tq], &e2[b], 1);
        if (rc) return rc;
        d->dcv[b] = d->pred[c];
    }
    d->mcu++;
    return JC_OK;
}

int jc_dec_finish(jc_dec *d)
{
    align(d);
    if (!d->marker_hit && seek_marker(d->in)) d->flags |= JC_F_EXTRA_BYTES;
    return d->in->err;
}

/* ------------------------------------------------------------------ encoder */

static void build_etab(const jc_hdef *h, uint16_t *code, uint8_t *len)
{
    unsigned c = 0; int k = 0;
    for (int l = 1; l <= 16; l++) {
        for (int j = 0; j < h->bits[l]; j++, c++, k++) { code[h->val[k]] = (uint16_t)c; len[h->val[k]] = (uint8_t)l; }
        c <<= 1;
    }
}

int jc_enc_init(jc_enc *e, const jc_info *info, jc_sink sink, void *ctx)
{
    memset(e, 0, sizeof *e);
    e->info = info; e->sink = sink; e->ctx = ctx;
    for (int i = 0; i < 4; i++) {
        if (info->dc_set[i]) build_etab(&info->dc[i], e->dccode[i], e->dclen[i]);
        if (info->ac_set[i]) build_etab(&info->ac[i], e->accode[i], e->aclen[i]);
    }
    return JC_OK;
}

static void flushbuf(jc_enc *e)
{
    if (e->n && !e->err && e->sink(e->ctx, e->buf, e->n)) e->err = JC_ERR_SINK;
    e->n = 0;
}

static void putbyte(jc_enc *e, unsigned b)
{
    if (e->n + 2 > sizeof e->buf) flushbuf(e);
    e->buf[e->n++] = (uint8_t)b;
    if (b == 0xFF) e->buf[e->n++] = 0;                   /* byte stuffing */
}

static void putbits(jc_enc *e, unsigned v, int n)       /* n <= 16 */
{
    if (!n) return;
    e->acc = e->acc << n | (v & ((1u << n) - 1)); e->nb += n;
    while (e->nb >= 8) { e->nb -= 8; putbyte(e, (e->acc >> e->nb) & 0xFF); }
}

static void padbits(jc_enc *e) { if (e->nb) putbits(e, 0x7F, 8 - e->nb); }   /* pad with 1s */

/* A block never needs more than this many bytes (63 x (16 + 10 bits) plus DC, doubled by stuffing). */
#define BLOCK_MAX 1100

/* Emit n <= 24 bits into locals acc/nb/out: no bounds checks, the caller made room for a whole block. */
#define PUT(v, n) do { \
    acc = acc << (n) | ((v) & ((1u << (n)) - 1)); nb += (n); \
    while (nb >= 8) { nb -= 8; unsigned b_ = (acc >> nb) & 0xFF; *out++ = (uint8_t)b_; if (b_ == 0xFF) *out++ = 0; } \
} while (0)

typedef uint32_t __attribute__((may_alias)) u32a;

static int enc_block(jc_enc *e, const int16_t *blk, int td, int ta, int *pred)
{
    if (e->n + BLOCK_MAX > sizeof e->buf) flushbuf(e);
    uint32_t acc = e->acc; int nb = e->nb; uint8_t *out = e->buf + e->n;
    const uint16_t *dcc = e->dccode[td], *ac_code = e->accode[ta];
    const uint8_t *dcl = e->dclen[td], *acl = e->aclen[ta];
    int rc = JC_OK;
    int diff = blk[0] - *pred;
    if (diff > 2047) diff = 2047; else if (diff < -2047) diff = -2047;   /* callbacks may push DC far; keep it codable */
    *pred += diff;
    int s = diff ? 32 - __builtin_clz((unsigned)(diff < 0 ? -diff : diff)) : 0;
    if (s > 11 || !dcl[s]) { rc = JC_ERR_DATA; goto done; }
    if (s && dcl[s] + s <= 24) PUT(((unsigned)dcc[s] << s) | ((unsigned)(diff < 0 ? diff - 1 : diff) & ((1u << s) - 1)), dcl[s] + s);
    else { PUT(dcc[s], dcl[s]); if (s) PUT((unsigned)(diff < 0 ? diff - 1 : diff), s); }
    int run = 0, last = 63;                               /* last = index of the final non-zero coefficient (0 if none) */
    const u32a *w = (const u32a *)blk;
    if (!((uintptr_t)blk & 3)) {                          /* callers' arrays are word aligned in practice, not by contract */
        int g = 7;
        while (g > 0 && !(w[g * 4] | w[g * 4 + 1] | w[g * 4 + 2] | w[g * 4 + 3])) g--;   /* 8 coefficients per test */
        last = g * 8 + 7;
    }
    while (last > 0 && !blk[last]) last--;
    for (int k = 1; k <= last; k++) {
        int v = blk[k];
        if (!v) { run++; continue; }
        while (run > 15) { if (!acl[0xF0]) { rc = JC_ERR_DATA; goto done; } PUT(ac_code[0xF0], acl[0xF0]); run -= 16; }
        unsigned a = (unsigned)(v < 0 ? -v : v);
        s = 32 - __builtin_clz(a);
        if (s > 10) { rc = JC_ERR_DATA; goto done; }
        int rs = run << 4 | s, l = acl[rs];
        if (!l) { rc = JC_ERR_DATA; goto done; }
        if (l + s <= 24) PUT(((unsigned)ac_code[rs] << s) | ((unsigned)(v < 0 ? v - 1 : v) & ((1u << s) - 1)), l + s);
        else { PUT(ac_code[rs], l); PUT((unsigned)(v < 0 ? v - 1 : v), s); }
        run = 0;
    }
    if (last < 63) { if (!acl[0]) { rc = JC_ERR_DATA; goto done; } PUT(ac_code[0], acl[0]); }
done:
    e->acc = acc; e->nb = nb; e->n = (size_t)(out - e->buf);
    return rc;
}

int jc_enc_mcu(jc_enc *e, int16_t blk[][64])
{
    const jc_info *in = e->info;
    if (in->restart_interval && e->mcu && e->mcu % in->restart_interval == 0) {
        padbits(e); e->acc = 0; e->nb = 0;
        if (e->n + 2 > sizeof e->buf) flushbuf(e);
        e->buf[e->n++] = 0xFF; e->buf[e->n++] = (uint8_t)(0xD0 | (e->rst_n++ & 7));
        e->pred[0] = e->pred[1] = e->pred[2] = 0;
    }
    for (int b = 0; b < in->nblk; b++) {
        int c = in->blk_comp[b];
        int rc = enc_block(e, blk[b], in->comp[c].td, in->comp[c].ta, &e->pred[c]);
        if (rc) return rc;
    }
    e->mcu++;
    return e->err;
}

int jc_enc_finish(jc_enc *e)
{
    padbits(e); e->acc = 0; e->nb = 0;
    flushbuf(e);
    return e->err;
}

/* ------------------------------------------------------------------ pipeline */

int jc_parse_stream(jc_work *w, jc_read rd, void *rctx)
{
    jc_in_init(&w->in, rd, rctx);
    return jc_parse(&w->info, &w->in);
}

int jc_process(jc_work *w, jc_read rd, void *rctx, jc_mcu_cb cb, void *cb_ctx, jc_sink sink, void *sink_ctx, jc_stats *st)
{
    jc_info *info = &w->info;
    int rc;
    jc_in_init(&w->in, rd, rctx);
    w->in.tee = sink; w->in.tctx = sink_ctx;           /* the header goes straight through */
    if ((rc = jc_parse(info, &w->in))) return rc;
    w->in.tee = NULL;
    if ((rc = jc_dec_init(&w->dec, info, &w->in))) return rc;
    jc_enc_init(&w->enc, info, sink, sink_ctx);
    for (int my = 0; my < info->mcus_y; my++)
        for (int mx = 0; mx < info->mcus_x; mx++) {
            if ((rc = jc_dec_mcu(&w->dec, w->blk))) return rc;
            if (cb) cb(cb_ctx, info, mx, my, w->blk);
            if ((rc = jc_enc_mcu(&w->enc, w->blk))) return rc;
        }
    if ((rc = jc_dec_finish(&w->dec))) return rc;
    if (st) { st->flags = w->dec.flags; st->scan_in_len = in_off(&w->in) - info->scan_off; }
    if ((rc = jc_enc_finish(&w->enc))) return rc;
    return in_copy_rest(&w->in, sink, sink_ctx);
}

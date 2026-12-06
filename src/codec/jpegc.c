#include <string.h>
#include "jpegc.h"

const uint8_t jc_zigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

/* ------------------------------------------------------------------ parser */

int jc_parse(jc_info *in, const uint8_t *b, size_t n)
{
    memset(in, 0, sizeof *in);
    if (n < 4 || b[0] != 0xFF || b[1] != 0xD8) return JC_ERR_FORMAT;
    size_t i = 2; int have_sof = 0;
    while (i + 4 <= n) {
        if (b[i] != 0xFF) return JC_ERR_FORMAT;
        unsigned m = b[i + 1];
        if (m == 0xFF) { i++; continue; }                       /* fill byte */
        size_t L = be16(b + i + 2);
        if (L < 2 || i + 2 + L > n) return JC_ERR_FORMAT;
        const uint8_t *s = b + i + 4; size_t sl = L - 2;
        if (m == 0xDB) {
            while (sl) {
                unsigned pq = s[0] >> 4, tq = s[0] & 15;
                if (pq != 0) return JC_ERR_UNSUPPORTED;           /* 16-bit tables */
                if (tq > 3 || sl < 65) return JC_ERR_FORMAT;
                for (int k = 0; k < 64; k++) in->dqt[tq][k] = s[1 + k];
                in->dqt_set[tq] = 1; s += 65; sl -= 65;
            }
        } else if (m == 0xC0 || m == 0xC1) {
            if (sl < 6 || s[0] != 8) return JC_ERR_UNSUPPORTED;
            in->height = (uint16_t)be16(s + 1); in->width = (uint16_t)be16(s + 3); in->ncomp = s[5];
            if (!in->width || !in->height) return JC_ERR_UNSUPPORTED;   /* height 0 = DNL */
            if ((in->ncomp != 1 && in->ncomp != 3) || sl < 6u + 3u * in->ncomp) return JC_ERR_UNSUPPORTED;
            for (int c = 0; c < in->ncomp; c++) {
                in->comp[c].id = s[6 + 3 * c]; in->comp[c].h = s[7 + 3 * c] >> 4;
                in->comp[c].v = s[7 + 3 * c] & 15; in->comp[c].tq = s[8 + 3 * c];
                if (in->comp[c].h < 1 || in->comp[c].h > 4 || in->comp[c].v < 1 || in->comp[c].v > 4 || in->comp[c].tq > 3)
                    return JC_ERR_UNSUPPORTED;
            }
            have_sof = 1;
        } else if ((m >= 0xC2 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC)) {
            return JC_ERR_UNSUPPORTED;                           /* progressive, lossless, arithmetic */
        } else if (m == 0xC4) {
            while (sl) {
                if (sl < 17) return JC_ERR_FORMAT;
                unsigned tc = s[0] >> 4, th = s[0] & 15; unsigned tot = 0;
                if (tc > 1 || th > 3) return JC_ERR_FORMAT;
                jc_hdef *h = tc ? &in->ac[th] : &in->dc[th];
                h->bits[0] = 0;
                for (int k = 1; k <= 16; k++) { h->bits[k] = s[k]; tot += s[k]; }
                if (tot > 256 || sl < 17 + tot) return JC_ERR_FORMAT;
                memset(h->val, 0, sizeof h->val); memcpy(h->val, s + 17, tot);
                (tc ? in->ac_set : in->dc_set)[th] = 1; s += 17 + tot; sl -= 17 + tot;
            }
        } else if (m == 0xDD) {
            if (sl < 2) return JC_ERR_FORMAT;
            in->restart_interval = (uint16_t)be16(s);
        } else if (m == 0xDA) {
            if (!have_sof || sl < 1 || s[0] != in->ncomp || sl < 1u + 2u * s[0] + 3) return JC_ERR_UNSUPPORTED;
            for (int c = 0; c < in->ncomp; c++) {
                if (s[1 + 2 * c] != in->comp[c].id) return JC_ERR_UNSUPPORTED;   /* multi-scan / reordered */
                in->comp[c].td = s[2 + 2 * c] >> 4; in->comp[c].ta = s[2 + 2 * c] & 15;
                if (in->comp[c].td > 3 || in->comp[c].ta > 3 || !in->dc_set[in->comp[c].td] ||
                    !in->ac_set[in->comp[c].ta] || !in->dqt_set[in->comp[c].tq]) return JC_ERR_FORMAT;
            }
            const uint8_t *t = s + 1 + 2 * in->ncomp;
            if (t[0] != 0 || t[1] != 63 || t[2] != 0) return JC_ERR_UNSUPPORTED;
            in->scan_off = i + 2 + L;
            break;
        } else if (m == 0xD9 || m == 0xD8) {
            return JC_ERR_FORMAT;
        }
        i += 2 + L;
    }
    if (!in->scan_off) return JC_ERR_FORMAT;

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
            if (l <= 9) {                                     /* fast lookup: every 9-bit prefix of this code */
                int lo = (int)(code << (9 - l)), cnt = 1 << (9 - l);
                if (lo + cnt > 512) return JC_ERR_FORMAT;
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

int jc_dec_init(jc_dec *d, const jc_info *info, const uint8_t *buf, size_t len)
{
    memset(d, 0, sizeof *d);
    d->info = info; d->base = buf; d->p = buf + info->scan_off; d->end = buf + len;
    for (int i = 0; i < 4; i++) {
        if (info->dc_set[i] && build_dtab(&d->dc[i], &info->dc[i])) return JC_ERR_FORMAT;
        if (info->ac_set[i] && build_dtab(&d->ac[i], &info->ac[i])) return JC_ERR_FORMAT;
    }
    return JC_OK;
}

static void fill(jc_dec *d)
{
    while (d->nb <= 24) {
        unsigned b = 0;
        if (d->marker_hit || d->p >= d->end) { d->marker_hit = 1; d->vz += 8; }
        else {
            b = *d->p++;
            if (b == 0xFF) {
                if (d->p < d->end && *d->p == 0x00) d->p++;
                else { d->p--; d->marker_hit = 1; b = 0; d->vz += 8; }   /* leave the marker unread */
            }
        }
        d->acc = d->acc << 8 | b; d->nb += 8;
    }
}

static unsigned getbits(jc_dec *d, int n)       /* 0 <= n <= 16 */
{
    if (!n) return 0;
    if (d->nb < n) fill(d);
    d->nb -= n;
    return (d->acc >> d->nb) & ((1u << n) - 1);
}

static int huff(jc_dec *d, const jc_dtab *t)
{
    if (d->nb < 16) fill(d);
    unsigned w = (d->acc >> (d->nb - 16)) & 0xFFFF;
    unsigned e = t->look[w >> 7];
    if (e) { d->nb -= e >> 8; return e & 255; }
    for (int l = 10; l <= 16; l++) {
        int32_t c = (int32_t)(w >> (16 - l));
        if (c <= t->maxcode[l]) { d->nb -= l; return t->val[t->valoff[l] + c]; }
    }
    return -1;
}

static int extend(unsigned v, int s) { return v < (1u << (s - 1)) ? (int)v - (int)(1u << s) + 1 : (int)v; }

static int dec_block(jc_dec *d, int16_t *blk, const jc_dtab *dc, const jc_dtab *ac, int *pred)
{
    memset(blk, 0, 64 * sizeof *blk);
    int s = huff(d, dc);
    if (s < 0 || s > 11) return JC_ERR_DATA;
    int diff = s ? extend(getbits(d, s), s) : 0;
    *pred += diff;
    if (*pred < -32768 || *pred > 32767) return JC_ERR_DATA;
    blk[0] = (int16_t)*pred;
    for (int k = 1; k < 64;) {
        int rs = huff(d, ac);
        if (rs < 0) return JC_ERR_DATA;
        int r = rs >> 4; s = rs & 15;
        if (!s) { if (r == 15) { k += 16; if (k > 64) return JC_ERR_DATA; continue; } break; }
        k += r;
        if (k > 63) return JC_ERR_DATA;
        blk[k++] = (int16_t)extend(getbits(d, s), s);
    }
    return d->nb < d->vz ? JC_ERR_DATA : JC_OK;           /* consumed bits that were never in the file */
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

int jc_dec_mcu(jc_dec *d, int16_t blk[][64])
{
    const jc_info *in = d->info;
    if (in->restart_interval && d->mcu && d->mcu % in->restart_interval == 0) {
        align(d);
        if (!d->marker_hit) {                              /* reader had not reached the marker yet */
            const uint8_t *q = d->p;
            while (q + 1 < d->end && !(q[0] == 0xFF && q[1] != 0 && q[1] != 0xFF)) q++;
            if (q != d->p) d->flags |= JC_F_EXTRA_BYTES;
            d->p = q;
        }
        if (d->p + 2 > d->end || d->p[0] != 0xFF || d->p[1] != (0xD0 | (d->rst_next & 7))) return JC_ERR_DATA;
        d->p += 2; d->rst_next++; d->marker_hit = 0;
        d->pred[0] = d->pred[1] = d->pred[2] = 0;
    }
    for (int b = 0; b < in->nblk; b++) {
        int c = in->blk_comp[b];
        int rc = dec_block(d, blk[b], &d->dc[in->comp[c].td], &d->ac[in->comp[c].ta], &d->pred[c]);
        if (rc) return rc;
    }
    d->mcu++;
    return JC_OK;
}

int jc_dec_finish(jc_dec *d, size_t *scan_end)
{
    align(d);
    const uint8_t *p = d->p;
    if (!d->marker_hit)
        while (p + 1 < d->end && !(p[0] == 0xFF && p[1] != 0 && p[1] != 0xFF)) { p++; d->flags |= JC_F_EXTRA_BYTES; }
    *scan_end = (size_t)(p - d->base);
    return JC_OK;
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

static int cat(int v) { unsigned a = (unsigned)(v < 0 ? -v : v); int s = 0; while (a) { s++; a >>= 1; } return s; }

static int enc_block(jc_enc *e, const int16_t *blk, int td, int ta, int *pred)
{
    int diff = blk[0] - *pred;
    if (diff > 2047) diff = 2047; else if (diff < -2047) diff = -2047;   /* callbacks may push DC far; keep it codable */
    *pred += diff;
    int s = cat(diff);
    if (s > 11 || !e->dclen[td][s]) return JC_ERR_DATA;
    putbits(e, e->dccode[td][s], e->dclen[td][s]);
    if (s) putbits(e, (unsigned)(diff < 0 ? diff - 1 : diff), s);
    int run = 0;
    for (int k = 1; k < 64; k++) {
        int v = blk[k];
        if (!v) { run++; continue; }
        while (run > 15) { if (!e->aclen[ta][0xF0]) return JC_ERR_DATA; putbits(e, e->accode[ta][0xF0], e->aclen[ta][0xF0]); run -= 16; }
        s = cat(v);
        if (s > 10) return JC_ERR_DATA;
        int rs = run << 4 | s;
        if (!e->aclen[ta][rs]) return JC_ERR_DATA;
        putbits(e, e->accode[ta][rs], e->aclen[ta][rs]);
        putbits(e, (unsigned)(v < 0 ? v - 1 : v), s);
        run = 0;
    }
    if (run) { if (!e->aclen[ta][0]) return JC_ERR_DATA; putbits(e, e->accode[ta][0], e->aclen[ta][0]); }
    return JC_OK;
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

int jc_process(const uint8_t *in, size_t len, jc_mcu_cb cb, void *cb_ctx, jc_sink sink, void *sink_ctx, jc_stats *st)
{
    jc_info info; jc_dec d; jc_enc e; int16_t blk[JC_MAX_BLK][64];
    int rc = jc_parse(&info, in, len);
    if (rc) return rc;
    if ((rc = jc_dec_init(&d, &info, in, len))) return rc;
    if (sink(sink_ctx, in, info.scan_off)) return JC_ERR_SINK;
    jc_enc_init(&e, &info, sink, sink_ctx);
    for (int my = 0; my < info.mcus_y; my++)
        for (int mx = 0; mx < info.mcus_x; mx++) {
            if ((rc = jc_dec_mcu(&d, blk))) return rc;
            if (cb) cb(cb_ctx, &info, mx, my, blk);
            if ((rc = jc_enc_mcu(&e, blk))) return rc;
        }
    size_t end;
    jc_dec_finish(&d, &end);
    if ((rc = jc_enc_finish(&e))) return rc;
    if (st) { st->flags = d.flags; st->scan_in_len = end - info.scan_off; }
    if (end < len && sink(sink_ctx, in + end, len - end)) return JC_ERR_SINK;
    return JC_OK;
}

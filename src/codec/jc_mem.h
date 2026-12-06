/* Host-only conveniences: run the codec on a whole file already in memory (tools and tests).
 * Not used by the camera build. */
#ifndef JC_MEM_H
#define JC_MEM_H
#include <stdlib.h>
#include <string.h>
#include "jpegc.h"

typedef struct { const uint8_t *p; size_t n, pos; size_t chunk; } jc_mem;

static int jc_mem_read(void *c, uint8_t *buf, size_t n)
{
    jc_mem *m = c; size_t a = m->n - m->pos;
    if (m->chunk && n > m->chunk) n = m->chunk;                 /* tests use tiny chunks to hit every buffer edge */
    if (a > n) a = n;
    memcpy(buf, m->p + m->pos, a); m->pos += a; return (int)a;
}

static int jc_process_mem(const uint8_t *in, size_t len, jc_mcu_cb cb, void *cbctx, jc_sink sink, void *sctx, jc_stats *st)
{
    jc_work *w = malloc(sizeof *w); jc_mem m = { in, len, 0, 0 };
    if (!w) return JC_ERR_IO;
    int rc = jc_process(w, jc_mem_read, &m, cb, cbctx, sink, sctx, st);
    free(w); return rc;
}

static int jc_parse_mem(jc_info *info, const uint8_t *in, size_t len)
{
    jc_work *w = malloc(sizeof *w); jc_mem m = { in, len, 0, 0 };
    if (!w) return JC_ERR_IO;
    int rc = jc_parse_stream(w, jc_mem_read, &m);
    *info = w->info; free(w); return rc;
}
#endif

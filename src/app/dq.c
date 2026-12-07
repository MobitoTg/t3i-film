/*
 * dq.c - the darkroom queue model and its QUEUE.DAT text (see dq.h). Pure C: tests/host link it unchanged.
 */
#include <string.h>
#include "dq.h"
#include "frame.h"

#define DQ_MAGIC "T3IQ 1"
#define DQ_NUM_MAX 9999u
#define DQ_LOOK_MAX 9999u
#define DQ_TOKS 12

/* --- names --- */

unsigned dq_folder_num(const char *f)
{
    if (strlen(f) != 8 || f[0] < '1' || f[0] > '9' || f[1] < '0' || f[1] > '9' || f[2] < '0' || f[2] > '9')
        return 0;
    for (int i = 3; i < 8; i++) {
        char c = f[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
            return 0;
    }
    return (unsigned)(f[0] - '0') * 100 + (unsigned)(f[1] - '0') * 10 + (unsigned)(f[2] - '0');
}

int dq_name_parse(const char *n, char *pre, unsigned *num)
{
    if (strlen(n) != 12 || memcmp(n + 8, ".JPG", 4) != 0)
        return 0;
    char p;
    if (memcmp(n, "IMG_", 4) == 0)
        p = 'I';
    else if (memcmp(n, "_MG_", 4) == 0)
        p = 'M';
    else
        return 0;
    unsigned v = 0;
    for (int i = 4; i < 8; i++) {
        if (n[i] < '0' || n[i] > '9')
            return 0;
        v = v * 10 + (unsigned)(n[i] - '0');
    }
    if (v == 0)
        return 0;
    *pre = p;
    *num = v;
    return 1;
}

static void dq_name(const char *pre4, unsigned num, char out[13])
{
    memcpy(out, pre4, 4);
    for (int i = 7; i >= 4; i--) {
        out[i] = (char)('0' + num % 10);
        num /= 10;
    }
    memcpy(out + 8, ".JPG", 5);
}

void dq_src_name(const struct dq_job *j, char out[13])
{
    dq_name(j->pre == 'M' ? "_MG_" : "IMG_", j->num, out);
}

void dq_out_name(const struct dq_job *j, char out[13])
{
    dq_name("T3I_", j->num, out);
}

/* --- encode --- */

static void put_num4(struct tf_fr_out *o, unsigned v)
{
    char t[4];
    for (int i = 3; i >= 0; i--) {
        t[i] = (char)('0' + v % 10);
        v /= 10;
    }
    tf_fr_put(o, t, 4);
}

static void put_key(struct tf_fr_out *o, const char *folder, char pre, unsigned num)
{
    tf_fr_put_s(o, folder);
    tf_fr_put_s(o, pre == 'M' ? " M " : " I ");
    put_num4(o, num);
}

int dq_encode(const struct dq *q, char *out, unsigned max)
{
    struct tf_fr_out o = { out, 0, max, 0 };
    tf_fr_put_s(&o, DQ_MAGIC "\n");
    tf_fr_put_s(&o, q->mode == 'M' ? "MODE M\n" : "MODE A\n");
    tf_fr_put_s(&o, "MARK ");
    tf_fr_put_s(&o, q->mark_folder[0] ? q->mark_folder : "-");
    tf_fr_put_s(&o, " ");
    put_num4(&o, q->mark_num);
    tf_fr_put_s(&o, "\nDONE ");
    tf_fr_put_uint(&o, q->done);
    tf_fr_put_s(&o, "\n");
    for (unsigned i = 0; i < q->n; i++) {
        const struct dq_job *j = &q->p[i];
        tf_fr_put_s(&o, "P ");
        put_key(&o, j->folder, j->pre, j->num);
        const unsigned v[] = { j->attempts, j->size, j->look.hal_str, j->look.hal_thr, j->look.hal_rad,
                               j->look.grain_str, j->look.grain_size };
        for (unsigned k = 0; k < sizeof v / sizeof v[0]; k++) {
            tf_fr_put_s(&o, " ");
            tf_fr_put_uint(&o, v[k]);
        }
        tf_fr_put_s(&o, "\n");
    }
    for (unsigned i = 0; i < q->ns; i++) {
        const struct dq_skip *s = &q->s[i];
        tf_fr_put_s(&o, "S ");
        put_key(&o, s->folder, s->pre, s->num);
        tf_fr_put_s(&o, " ");
        tf_fr_put_uint(&o, s->attempts);
        tf_fr_put_s(&o, " ");
        tf_fr_put(&o, &s->reason, 1);
        tf_fr_put_s(&o, "\n");
    }
    return tf_fr_finish(&o);
}

/* --- decode --- */

int dq_valid(const void *buf, unsigned len)
{
    unsigned a, z;
    return tf_fr_parse(buf, len, DQ_MAGIC, &a, &z);
}

struct tok {
    const char *p;
    unsigned n;
};

/* Split one line [i, e) into single-space separated, non-empty tokens. Returns the count, or -1. */
static int dq_split(const char *b, unsigned i, unsigned e, struct tok *t)
{
    int n = 0;
    for (;;) {
        unsigned s = i;
        while (i < e && b[i] != ' ')
            i++;
        if (i == s || n >= DQ_TOKS)
            return -1;                  /* empty token: leading, doubled or trailing space, or an empty line */
        t[n].p = b + s;
        t[n].n = i - s;
        n++;
        if (i == e)
            return n;
        i++;                            /* the space; a line must not end right after it */
    }
}

static int tok_is(const struct tok *t, const char *s)
{
    return t->n == strlen(s) && memcmp(t->p, s, t->n) == 0;
}

/* Decimal digits only, between minlen and maxlen long, at most max. */
static int tok_num(const struct tok *t, unsigned minlen, unsigned maxlen, unsigned max, unsigned *v)
{
    if (t->n < minlen || t->n > maxlen)
        return 0;
    unsigned x = 0;
    for (unsigned i = 0; i < t->n; i++) {
        if (t->p[i] < '0' || t->p[i] > '9')
            return 0;
        x = x * 10 + (unsigned)(t->p[i] - '0');
        if (x > max)
            return 0;
    }
    *v = x;
    return 1;
}

static int tok_folder(const struct tok *t, char out[9])
{
    if (t->n != 8)
        return 0;
    memcpy(out, t->p, 8);
    out[8] = 0;
    return dq_folder_num(out) != 0;
}

static int tok_pre(const struct tok *t, char *pre)
{
    if (t->n != 1 || (t->p[0] != 'I' && t->p[0] != 'M'))
        return 0;
    *pre = t->p[0];
    return 1;
}

static int pending_has(const struct dq *q, const char *folder, unsigned num)
{
    for (unsigned i = 0; i < q->n; i++)
        if (q->p[i].num == num && strcmp(q->p[i].folder, folder) == 0)
            return 1;
    return 0;
}

enum { ST_MODE, ST_MARK, ST_DONE, ST_P, ST_S };

int dq_load(struct dq *q, const char *b, unsigned len)
{
    unsigned i, end;
    memset(q, 0, sizeof *q);
    if (!tf_fr_parse(b, len, DQ_MAGIC, &i, &end))
        return -1;
    int st = ST_MODE;
    while (i < end) {
        unsigned e = i;
        while (e < end && b[e] != '\n')
            e++;
        struct tok t[DQ_TOKS];
        int nt = dq_split(b, i, e, t);
        i = e + 1;
        if (nt < 1)
            return -1;
        if (tok_is(&t[0], "MODE")) {
            if (st != ST_MODE || nt != 2 || t[1].n != 1 || (t[1].p[0] != 'A' && t[1].p[0] != 'M'))
                return -1;
            q->mode = t[1].p[0];
            st = ST_MARK;
        } else if (tok_is(&t[0], "MARK")) {
            if (st != ST_MARK || nt != 3 || !tok_num(&t[2], 4, 4, DQ_NUM_MAX, &q->mark_num))
                return -1;
            if (tok_is(&t[1], "-")) {
                if (q->mark_num != 0)
                    return -1;
            } else if (!tok_folder(&t[1], q->mark_folder)) {
                return -1;
            }
            st = ST_DONE;
        } else if (tok_is(&t[0], "DONE")) {
            if (st != ST_DONE || nt != 2 || !tok_num(&t[1], 1, 8, DQ_DONE_MAX, &q->done))
                return -1;
            st = ST_P;
        } else if (tok_is(&t[0], "P")) {
            if (st != ST_P || nt != 11 || q->n >= DQ_CAP)
                return -1;
            struct dq_job *j = &q->p[q->n];
            unsigned a, sz, l[5];
            if (!tok_folder(&t[1], j->folder) || !tok_pre(&t[2], &j->pre) || !tok_num(&t[3], 4, 4, DQ_NUM_MAX, &j->num)
                || j->num == 0 || !tok_num(&t[4], 1, 1, DQ_TRIES, &a) || !tok_num(&t[5], 1, 10, 0x7FFFFFFFu, &sz) || sz == 0)
                return -1;
            for (int k = 0; k < 5; k++)
                if (!tok_num(&t[6 + k], 1, 4, DQ_LOOK_MAX, &l[k]))
                    return -1;
            if (pending_has(q, j->folder, j->num))
                return -1;
            j->attempts = a;
            j->size = sz;
            j->look = (struct dq_look){ (unsigned short)l[0], (unsigned short)l[1], (unsigned short)l[2],
                                        (unsigned short)l[3], (unsigned short)l[4] };
            q->n++;
        } else if (tok_is(&t[0], "S")) {
            if ((st != ST_P && st != ST_S) || nt != 6 || q->ns >= DQ_SKIP_KEEP)
                return -1;
            struct dq_skip *s = &q->s[q->ns];
            if (!tok_folder(&t[1], s->folder) || !tok_pre(&t[2], &s->pre) || !tok_num(&t[3], 4, 4, DQ_NUM_MAX, &s->num)
                || s->num == 0 || !tok_num(&t[4], 1, 1, DQ_TRIES, &s->attempts) || t[5].n != 1
                || !strchr("DGBNF", t[5].p[0]))
                return -1;
            s->reason = t[5].p[0];
            q->ns++;
            st = ST_S;
        } else {
            return -1;
        }
    }
    return st >= ST_P ? 0 : -1;
}

/* --- the model --- */

void dq_init(struct dq *q)
{
    memset(q, 0, sizeof *q);
    q->mode = 'A';
}

void dq_set_mode(struct dq *q, char mode)
{
    q->mode = mode == 'M' ? 'M' : 'A';
}

void dq_first_enable(struct dq *q, const char *folder, unsigned num)
{
    if (folder == NULL || folder[0] == 0 || dq_folder_num(folder) == 0) {
        q->mark_folder[0] = 0;
        q->mark_num = 0;
        return;
    }
    memcpy(q->mark_folder, folder, 9);
    q->mark_num = num;
}

int dq_enqueue(struct dq *q, const char *folder, char pre, unsigned num, unsigned size, const struct dq_look *look)
{
    if (dq_folder_num(folder) == 0 || (pre != 'I' && pre != 'M') || num == 0 || num > DQ_NUM_MAX || size == 0
        || size > 0x7FFFFFFFu || look == NULL || look->hal_str > DQ_LOOK_MAX || look->hal_thr > DQ_LOOK_MAX
        || look->hal_rad > DQ_LOOK_MAX || look->grain_str > DQ_LOOK_MAX || look->grain_size > DQ_LOOK_MAX)
        return -3;
    if (pending_has(q, folder, num))
        return -2;
    if (q->n >= DQ_CAP)
        return -1;
    struct dq_job *j = &q->p[q->n++];
    memset(j, 0, sizeof *j);
    memcpy(j->folder, folder, 9);
    j->pre = pre;
    j->num = num;
    j->size = size;
    j->look = *look;
    return 0;
}

static void drop_head(struct dq *q)
{
    q->n--;
    memmove(&q->p[0], &q->p[1], q->n * sizeof q->p[0]);
}

static void note_skip(struct dq *q, const struct dq_job *j, char reason)
{
    if (q->ns >= DQ_SKIP_KEEP) {
        q->ns--;
        memmove(&q->s[0], &q->s[1], q->ns * sizeof q->s[0]);
    }
    struct dq_skip *s = &q->s[q->ns++];
    memcpy(s->folder, j->folder, 9);
    s->pre = j->pre;
    s->num = j->num;
    s->attempts = j->attempts;
    s->reason = reason;
}

void dq_skip(struct dq *q, char reason)
{
    if (q->n == 0)
        return;
    note_skip(q, &q->p[0], reason);
    drop_head(q);
}

const struct dq_job *dq_next(struct dq *q)
{
    while (q->n > 0 && q->p[0].attempts >= DQ_TRIES)
        dq_skip(q, DQ_R_FAILED);
    return q->n ? &q->p[0] : NULL;
}

unsigned dq_start(struct dq *q)
{
    if (q->n == 0)
        return 0;
    if (q->p[0].attempts < DQ_TRIES)
        q->p[0].attempts++;
    return q->p[0].attempts;
}

void dq_unstart(struct dq *q)
{
    if (q->n && q->p[0].attempts > 0)
        q->p[0].attempts--;
}

void dq_done(struct dq *q)
{
    if (q->n == 0)
        return;
    if (q->done < DQ_DONE_MAX)
        q->done++;
    drop_head(q);
}

int dq_fail(struct dq *q, char reason)
{
    if (q->n == 0)
        return 0;
    if (reason == DQ_R_GONE || reason == DQ_R_NOTBASE || reason == DQ_R_NAME
        || (reason == DQ_R_DAMAGED && q->p[0].attempts >= 2)) {
        dq_skip(q, reason);
        return 1;
    }
    if (q->n > 1) {                     /* to the back: the others go first */
        struct dq_job h = q->p[0];
        memmove(&q->p[0], &q->p[1], (q->n - 1) * sizeof q->p[0]);
        q->p[q->n - 1] = h;
    }
    return 0;
}

/* --- finding new photos --- */

static unsigned mark_key(const struct dq *q)
{
    return q->mark_folder[0] ? dq_folder_num(q->mark_folder) * 10000u + q->mark_num : 0;
}

void dq_scan_begin(struct dq_scan *sc, const struct dq *q)
{
    memset(sc, 0, sizeof *sc);
    sc->mark_key = mark_key(q);
}

int dq_scan_folder_wanted(const struct dq_scan *sc, const char *folder)
{
    unsigned fn = dq_folder_num(folder);
    return fn != 0 && fn >= sc->mark_key / 10000u;
}

void dq_scan_offer(struct dq_scan *sc, const char *folder, const char *name, unsigned size)
{
    char pre;
    unsigned num, fn = dq_folder_num(folder);
    if (fn == 0 || !dq_name_parse(name, &pre, &num))
        return;
    unsigned key = fn * 10000u + num;
    if (key > sc->newest_key) {
        sc->newest_key = key;
        memcpy(sc->newest_folder, folder, 9);
        sc->newest_num = num;
    }
    if (key <= sc->mark_key)
        return;
    unsigned pos = 0;
    while (pos < sc->n && sc->c[pos].key < key)
        pos++;
    if (pos < sc->n && sc->c[pos].key == key)
        return;                         /* the same (folder, number) twice */
    if (pos >= DQ_CAP)
        return;                         /* the DQ_CAP lowest are kept; a higher one waits for a later scan */
    if (sc->n == DQ_CAP)
        sc->n--;                        /* drop the highest to make room */
    memmove(&sc->c[pos + 1], &sc->c[pos], (sc->n - pos) * sizeof sc->c[0]);
    sc->c[pos].key = key;
    memcpy(sc->c[pos].folder, folder, 9);
    sc->c[pos].pre = pre;
    sc->c[pos].size = size;
    sc->n++;
}

unsigned dq_scan_commit(struct dq *q, const struct dq_scan *sc, const struct dq_look *look)
{
    unsigned added = 0;
    for (unsigned i = 0; i < sc->n; i++) {
        const struct dq_cand *c = &sc->c[i];
        int r = dq_enqueue(q, c->folder, c->pre, c->key % 10000u, c->size, look);
        if (r == -1)
            break;                      /* full: the mark stays at the last one enqueued */
        if (r == 0)
            added++;
        memcpy(q->mark_folder, c->folder, 9);
        q->mark_num = c->key % 10000u;
    }
    return added;
}

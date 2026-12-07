/* The darkroom queue model (src/app/dq.c): QUEUE.DAT round trip and damage detection, the attempt rules, finding
 * new photos above the mark (cap, folder wrap, _MG_, RAW-only), and the atomic rewrite with a power cut at every
 * step (the file is always the whole old or the whole new queue). */
#include <stdlib.h>
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/dq.c"
#include "../../src/plat/fio_atomic.h"

static const struct dq_look LK = DQ_LOOK_M4;

static void add(struct dq *q, const char *f, char pre, unsigned num, unsigned size)
{
    CHECK_EQ(dq_enqueue(q, f, pre, num, size, &LK), 0);
}

/* A sealed file from body lines: magic + body + a correct END line, so only the content is under test. */
static int seal(char *out, const char *body)
{
    struct tf_fr_out o = { out, 0, 20000, 0 };
    tf_fr_put_s(&o, body);
    return tf_fr_finish(&o);
}

static void names(void)
{
    char pre = 0, n[13];
    unsigned num = 0;
    CHECK(dq_name_parse("IMG_9839.JPG", &pre, &num) && pre == 'I' && num == 9839);
    CHECK(dq_name_parse("_MG_0001.JPG", &pre, &num) && pre == 'M' && num == 1);
    CHECK(!dq_name_parse("IMG_0000.JPG", &pre, &num));
    CHECK(!dq_name_parse("IMG_9839.CR2", &pre, &num));
    CHECK(!dq_name_parse("MVI_9839.MOV", &pre, &num));
    CHECK(!dq_name_parse("T3I_9839.JPG", &pre, &num));
    CHECK(!dq_name_parse("img_9839.jpg", &pre, &num));
    CHECK(!dq_name_parse("IMG_983.JPG", &pre, &num));
    CHECK(!dq_name_parse("IMG_98x9.JPG", &pre, &num));
    CHECK(!dq_name_parse("IMG_98390.JPG", &pre, &num));
    CHECK_EQ(dq_folder_num("100CANON"), 100);
    CHECK_EQ(dq_folder_num("999_ABCD"), 999);
    CHECK_EQ(dq_folder_num("099CANON"), 0);
    CHECK_EQ(dq_folder_num("100canon"), 0);
    CHECK_EQ(dq_folder_num("100CANO"), 0);
    CHECK_EQ(dq_folder_num("100CANONX"), 0);
    CHECK_EQ(dq_folder_num("EOSMISC"), 0);
    struct dq_job j = { "101CANON", 'M', 42, 0, 5, DQ_LOOK_M4 };
    dq_src_name(&j, n);
    CHECK(!strcmp(n, "_MG_0042.JPG"));
    dq_out_name(&j, n);
    CHECK(!strcmp(n, "T3I_0042.JPG"));
    j.pre = 'I';
    j.num = 9999;
    dq_src_name(&j, n);
    CHECK(!strcmp(n, "IMG_9999.JPG"));
}

static struct dq Q, Q2;
static char B[DQ_FILE_MAX + 64];

static void fill_sample(struct dq *q)
{
    dq_init(q);
    dq_first_enable(q, "100CANON", 9838);
    add(q, "100CANON", 'I', 9839, 5049344);
    add(q, "100CANON", 'M', 9840, 4980112);
    add(q, "101CANON", 'I', 1, 2000000);
    q->p[1].attempts = 2;
    q->done = 1234;
    dq_set_mode(q, 'M');
    q->s[q->ns++] = (struct dq_skip){ "100CANON", 'I', 'D', 9700, 3 };
    q->s[q->ns++] = (struct dq_skip){ "100CANON", 'M', 'G', 9701, 0 };
}

static void round_trip(void)
{
    fill_sample(&Q);
    int n = dq_encode(&Q, B, sizeof B);
    CHECK(n > 0);
    CHECK(dq_valid(B, (unsigned)n));
    static const char head[] = "T3IQ 1\nMODE M\nMARK 100CANON 9838\nDONE 1234\nP 100CANON I 9839 0 5049344 60 200 24 20 15\n";
    CHECK(!strncmp(B, head, sizeof head - 1));
    CHECK(strstr(B, "S 100CANON I 9700 3 D\n") && strstr(B, "\nEND "));
    CHECK_EQ(dq_load(&Q2, B, (unsigned)n), 0);
    CHECK(Q2.mode == 'M' && Q2.n == 3 && Q2.ns == 2 && Q2.done == 1234 && Q2.mark_num == 9838);
    CHECK(!strcmp(Q2.mark_folder, "100CANON") && Q2.p[1].attempts == 2 && Q2.p[1].pre == 'M' && Q2.p[2].num == 1);
    CHECK(Q2.p[0].look.hal_str == 60 && Q2.p[0].look.grain_size == 15 && Q2.p[0].size == 5049344);
    CHECK(Q2.s[1].reason == 'G' && Q2.s[1].pre == 'M');
    char B2[DQ_FILE_MAX + 64];
    CHECK_EQ(dq_encode(&Q2, B2, sizeof B2), n);          /* and back again, byte for byte */
    CHECK(!memcmp(B, B2, (size_t)n));

    dq_init(&Q);                                         /* an empty queue with no mark */
    n = dq_encode(&Q, B, sizeof B);
    CHECK(n > 0 && strstr(B, "MARK - 0000\n"));
    CHECK_EQ(dq_load(&Q2, B, (unsigned)n), 0);
    CHECK(Q2.mark_folder[0] == 0 && Q2.n == 0 && Q2.mode == 'A');
    CHECK_EQ(dq_encode(&Q, B2, 20), -1);                 /* does not fit */
}

static void damage_is_always_detected(void)
{
    fill_sample(&Q);
    int n = dq_encode(&Q, B, sizeof B);
    char t[DQ_FILE_MAX + 64];
    for (int len = 0; len < n; len++) {                  /* every torn prefix */
        CHECK(!dq_valid(B, (unsigned)len));
        CHECK(dq_load(&Q2, B, (unsigned)len) != 0);
    }
    int bad = 0;
    for (int i = 0; i < n; i++) {                        /* every single changed byte */
        memcpy(t, B, (size_t)n);
        t[i] = (char)(t[i] + 1);
        if (dq_valid(t, (unsigned)n) || dq_load(&Q2, t, (unsigned)n) == 0)
            bad++;
    }
    CHECK_EQ(bad, 0);
    memcpy(t, B, (size_t)n);                             /* extra byte at either end */
    t[n] = '\n';
    CHECK(dq_load(&Q2, t, (unsigned)n + 1) != 0);
    CHECK(dq_load(&Q2, "", 0) != 0);
}

static void rejects_well_framed_nonsense(void)
{
    static const char *good_head = "MODE A\nMARK 100CANON 0000\nDONE 0\n";
    static const char *cases[] = {
        "MODE A\nMARK 100CANON 9838\n",                                   /* no DONE */
        "MARK 100CANON 9838\nMODE A\nDONE 0\n",                           /* header out of order */
        "MODE A\nMODE A\nMARK 100CANON 9838\nDONE 0\n",                   /* repeated */
        "MODE X\nMARK 100CANON 9838\nDONE 0\n",
        "MODE AM\nMARK 100CANON 9838\nDONE 0\n",
        "MODE A\nMARK 100CANON 983\nDONE 0\n",                            /* number not 4 digits */
        "MODE A\nMARK 100CANON 98380\nDONE 0\n",
        "MODE A\nMARK 100CANON 98a8\nDONE 0\n",
        "MODE A\nMARK 100canon 9838\nDONE 0\n",
        "MODE A\nMARK 050CANON 9838\nDONE 0\n",
        "MODE A\nMARK - 0001\nDONE 0\n",                                  /* none with a number */
        "MODE A\nMARK 100CANON\nDONE 0\n",
        "MODE A\nMARK 100CANON 9838 x\nDONE 0\n",
        "MODE A\nMARK 100CANON 9838\nDONE x\n",
        "MODE A\nMARK 100CANON 9838\nDONE 100000000\n",
        "MODE A\nMARK 100CANON 9838\nDONE \n",
        "MODE A\nMARK 100CANON 9838\nDONE 0\n\n",                          /* blank line */
        "MODE A\nMARK 100CANON 9838\nDONE 0\nX 1\n",                      /* unknown line (newer build) */
        "MODE A\nMARK 100CANON 9838\nDONE 0\nP\n",
        "MODE A\nMARK 100CANON 9838 \nDONE 0\n",                          /* trailing space */
        "MODE A\nMARK  100CANON 9838\nDONE 0\n",                          /* double space */
        "MODE A\r\nMARK 100CANON 9838\nDONE 0\n",                         /* CR */
        "\nMODE A\nMARK 100CANON 9838\nDONE 0\n",
    };
    char t[512];
    int n = seal(t, "T3IQ 1\nMODE A\nMARK 100CANON 9838\nDONE 0\n");
    CHECK_EQ(dq_load(&Q, t, (unsigned)n), 0);                              /* the control case loads */
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char body[400];
        strcpy(body, "T3IQ 1\n");
        strcat(body, cases[i]);
        n = seal(t, body);
        CHECK(dq_valid(t, (unsigned)n));
        if (dq_load(&Q, t, (unsigned)n) == 0)
            fprintf(stderr, "  accepted case %u: %s\n", i, cases[i]);
        CHECK(dq_load(&Q, t, (unsigned)n) != 0);
    }
    n = seal(t, "T3IQ 2\nMODE A\nMARK 100CANON 9838\nDONE 0\n");          /* a newer format */
    CHECK(dq_load(&Q, t, (unsigned)n) != 0);

    static const char *pcases[] = {
        "P 100CANON I 9839 0 5049344 60 200 24 20 15 9\n",                 /* extra field */
        "P 100CANON I 9839 0 5049344 60 200 24 20\n",                      /* missing field */
        "P 100CANON J 9839 0 5049344 60 200 24 20 15\n",                   /* prefix */
        "P 100CANON I 0000 0 5049344 60 200 24 20 15\n",                   /* number 0 */
        "P 100CANON I 983 0 5049344 60 200 24 20 15\n",
        "P 100CANON I 9839 4 5049344 60 200 24 20 15\n",                   /* attempts > 3 */
        "P 100CANON I 9839 -1 5049344 60 200 24 20 15\n",
        "P 100CANON I 9839 0 0 60 200 24 20 15\n",                         /* size 0 */
        "P 100CANON I 9839 0 2147483648 60 200 24 20 15\n",
        "P 100CANON I 9839 0 5049344 10000 200 24 20 15\n",                /* look out of range */
        "P 100CANON I 9839 0 5049344 6x 200 24 20 15\n",
        "P 100CANON I 9839 0 5049344 60 200 24 20 15\nP 100CANON M 9839 0 1 60 200 24 20 15\n", /* same folder + number */
        "P 100CANON I 9839 0 5049344 60 200 24 20 15\nS 100CANON I 9700 3 D\nP 100CANON I 9840 0 5049344 60 200 24 20 15\n", /* P after S */
        "S 100CANON I 9700 3 X\n",                                         /* unknown reason */
        "S 100CANON I 9700 4 D\n",
        "S 100CANON I 9700 3 DD\n",
        "S 100CANON I 9700 3\n",
        "S 100 I 9700 3 D\n",
    };
    for (unsigned i = 0; i < sizeof pcases / sizeof pcases[0]; i++) {
        char body[600];
        strcpy(body, "T3IQ 1\n");
        strcat(body, good_head);
        strcat(body, pcases[i]);
        n = seal(t, body);
        if (dq_load(&Q, t, (unsigned)n) == 0)
            fprintf(stderr, "  accepted p-case %u: %s\n", i, pcases[i]);
        CHECK(dq_load(&Q, t, (unsigned)n) != 0);
    }
    /* limits: 256 pending load, 257 do not; 16 skipped load, 17 do not */
    static char big[DQ_FILE_MAX + 4096];
    for (int extra = 0; extra < 2; extra++) {
        char *p = big + sprintf(big, "T3IQ 1\n%s", good_head);
        for (int i = 0; i < DQ_CAP + extra; i++)
            p += sprintf(p, "P 100CANON I %04d 0 5000000 60 200 24 20 15\n", i + 1);
        n = seal(B, big);
        CHECK_EQ(dq_load(&Q, B, (unsigned)n) == 0, extra == 0);
    }
    for (int extra = 0; extra < 2; extra++) {
        char *p = big + sprintf(big, "T3IQ 1\n%s", good_head);
        for (int i = 0; i < DQ_SKIP_KEEP + extra; i++)
            p += sprintf(p, "S 100CANON I %04d 3 F\n", i + 1);
        n = seal(B, big);
        CHECK_EQ(dq_load(&Q, B, (unsigned)n) == 0, extra == 0);
    }
}

static void full_queue_fits_the_file_bound(void)
{
    dq_init(&Q);
    dq_first_enable(&Q, "999CANON", 9999);
    for (unsigned i = 0; i < DQ_CAP; i++)
        add(&Q, "999CANON", 'M', 9000 + i, 2147483647u);       /* widest fields */
    for (unsigned i = 0; i < DQ_SKIP_KEEP; i++)
        Q.s[Q.ns++] = (struct dq_skip){ "999CANON", 'M', 'F', 1 + i, 3 };
    Q.done = DQ_DONE_MAX;
    int n = dq_encode(&Q, B, DQ_FILE_MAX);
    CHECK(n > 0 && n < DQ_FILE_MAX);
    CHECK_EQ(dq_load(&Q2, B, (unsigned)n), 0);
    CHECK_EQ(Q2.n, DQ_CAP);
    CHECK_EQ(dq_enqueue(&Q, "999CANON", 'I', 1, 1000, &LK), -1);
}

static void enqueue_rules(void)
{
    dq_init(&Q);
    CHECK_EQ(dq_enqueue(&Q, "100CANON", 'I', 5, 100, &LK), 0);
    CHECK_EQ(dq_enqueue(&Q, "100CANON", 'M', 5, 100, &LK), -2);   /* same folder and number, either prefix */
    CHECK_EQ(dq_enqueue(&Q, "101CANON", 'I', 5, 100, &LK), 0);    /* another folder: fine */
    CHECK_EQ(dq_enqueue(&Q, "100CANON", 'X', 6, 100, &LK), -3);
    CHECK_EQ(dq_enqueue(&Q, "EOSMISC", 'I', 6, 100, &LK), -3);
    CHECK_EQ(dq_enqueue(&Q, "100CANON", 'I', 0, 100, &LK), -3);
    CHECK_EQ(dq_enqueue(&Q, "100CANON", 'I', 10000, 100, &LK), -3);
    CHECK_EQ(dq_enqueue(&Q, "100CANON", 'I', 6, 0, &LK), -3);
    CHECK_EQ(Q.n, 2);
    CHECK(Q.mark_folder[0] == 0);                                   /* enqueue never moves the mark */
}

static void attempts_and_skips(void)
{
    dq_init(&Q);
    add(&Q, "100CANON", 'I', 1, 1000);
    add(&Q, "100CANON", 'I', 2, 1000);
    add(&Q, "100CANON", 'I', 3, 1000);
    /* three starts without a result (power cuts) -> skipped as F by dq_next */
    for (int boot = 1; boot <= 3; boot++) {
        const struct dq_job *j = dq_next(&Q);
        CHECK(j && j->num == 1);
        CHECK_EQ(dq_start(&Q), boot);
    }
    const struct dq_job *j = dq_next(&Q);
    CHECK(j && j->num == 2 && Q.n == 2);
    CHECK(Q.ns == 1 && Q.s[0].reason == 'F' && Q.s[0].num == 1 && Q.s[0].attempts == 3);
    /* an abort gives the start back */
    CHECK_EQ(dq_start(&Q), 1);
    dq_unstart(&Q);
    CHECK_EQ(dq_next(&Q)->attempts, 0);
    dq_unstart(&Q);
    CHECK_EQ(dq_next(&Q)->attempts, 0);                             /* never below 0 */
    /* done */
    dq_start(&Q);
    dq_done(&Q);
    CHECK(Q.done == 1 && Q.n == 1 && dq_next(&Q)->num == 3);
    /* terminal failures skip at once */
    dq_start(&Q);
    CHECK_EQ(dq_fail(&Q, DQ_R_GONE), 1);
    CHECK(Q.n == 0 && Q.s[Q.ns - 1].reason == 'G' && dq_next(&Q) == NULL);
    dq_done(&Q);                                                    /* empty: no effect */
    dq_skip(&Q, 'G');
    CHECK(Q.done == 1 && Q.ns == 2);

    /* damaged: one more try later, skipped the second time; it goes to the back so the rest are not held up */
    dq_init(&Q);
    add(&Q, "100CANON", 'I', 1, 1000);
    add(&Q, "100CANON", 'I', 2, 1000);
    dq_start(&Q);
    CHECK_EQ(dq_fail(&Q, DQ_R_DAMAGED), 0);
    CHECK(Q.p[0].num == 2 && Q.p[1].num == 1 && Q.p[1].attempts == 1);
    dq_start(&Q);
    dq_done(&Q);
    dq_start(&Q);                                                   /* photo 1, second start */
    CHECK_EQ(dq_fail(&Q, DQ_R_DAMAGED), 1);
    CHECK(Q.n == 0 && Q.s[0].reason == 'D' && Q.s[0].attempts == 2);

    /* any other failure goes to the back and ends as F after DQ_TRIES starts */
    dq_init(&Q);
    add(&Q, "100CANON", 'I', 1, 1000);
    for (int k = 0; k < DQ_TRIES; k++) {
        CHECK(dq_next(&Q) != NULL);
        dq_start(&Q);
        CHECK_EQ(dq_fail(&Q, 'F'), 0);
    }
    CHECK(dq_next(&Q) == NULL && Q.ns == 1 && Q.s[0].reason == 'F');

    /* the kept skipped list is the last DQ_SKIP_KEEP */
    dq_init(&Q);
    for (unsigned i = 1; i <= DQ_SKIP_KEEP + 4; i++) {
        add(&Q, "100CANON", 'I', i, 1000);
        dq_skip(&Q, 'G');
    }
    CHECK(Q.ns == DQ_SKIP_KEEP && Q.s[0].num == 5 && Q.s[DQ_SKIP_KEEP - 1].num == DQ_SKIP_KEEP + 4);
    int n = dq_encode(&Q, B, sizeof B);
    CHECK_EQ(dq_load(&Q2, B, (unsigned)n), 0);
}

/* --- scanning --- */

static struct dq_scan SC;
static void offer(const char *folder, const char *name, unsigned size) { dq_scan_offer(&SC, folder, name, size); }

static void scan_finds_new_jpegs_in_order(void)
{
    dq_init(&Q);
    dq_first_enable(&Q, "100CANON", 9838);
    dq_scan_begin(&SC, &Q);
    CHECK(dq_scan_folder_wanted(&SC, "100CANON"));
    CHECK(dq_scan_folder_wanted(&SC, "101CANON"));
    CHECK(!dq_scan_folder_wanted(&SC, "099CANON"));
    CHECK(!dq_scan_folder_wanted(&SC, "EOSMISC"));
    /* directory order is not numeric order; RAW, movie, the mark itself, older photos, other prefixes: ignored */
    offer("100CANON", "IMG_9841.JPG", 3000);
    offer("100CANON", "IMG_9839.JPG", 1000);
    offer("100CANON", "IMG_9839.CR2", 25000000);
    offer("100CANON", "_MG_9840.JPG", 2000);
    offer("100CANON", "IMG_9838.JPG", 5);
    offer("100CANON", "IMG_0001.JPG", 5);
    offer("100CANON", "MVI_9842.MOV", 5);
    offer("100CANON", "T3I_9843.JPG", 5);
    offer("100CANON", "IMG_9844.CR2", 25000000);                    /* RAW-only shot */
    offer("100CANON", "IMG_9841.JPG", 3000);                        /* offered twice */
    CHECK_EQ(SC.n, 3);
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), 3);
    CHECK(Q.n == 3 && Q.p[0].num == 9839 && Q.p[1].num == 9840 && Q.p[1].pre == 'M' && Q.p[2].num == 9841);
    CHECK(Q.p[0].size == 1000 && Q.p[1].size == 2000 && Q.p[2].size == 3000);
    CHECK(Q.mark_num == 9841 && !strcmp(Q.mark_folder, "100CANON"));
    /* the same scan again finds nothing new */
    dq_scan_begin(&SC, &Q);
    offer("100CANON", "IMG_9839.JPG", 1000);
    offer("100CANON", "IMG_9841.JPG", 3000);
    CHECK_EQ(SC.n, 0);
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), 0);
    CHECK(Q.n == 3 && Q.mark_num == 9841);
}

static void scan_raw_only_folder_adds_nothing_and_keeps_the_mark(void)
{
    dq_init(&Q);
    dq_first_enable(&Q, "100CANON", 100);
    dq_scan_begin(&SC, &Q);
    for (int i = 101; i <= 140; i++) {
        char n[32];
        snprintf(n, sizeof n, "IMG_%04d.CR2", i);
        offer("100CANON", n, 25000000);
    }
    CHECK_EQ(SC.n, 0);
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), 0);
    CHECK(Q.n == 0 && Q.mark_num == 100 && !strcmp(Q.mark_folder, "100CANON"));
    CHECK_EQ(SC.newest_key, 0);                                    /* no JPEG seen at all */
}

static void scan_crosses_the_folder_wrap(void)
{
    dq_init(&Q);
    dq_first_enable(&Q, "100CANON", 9998);
    dq_scan_begin(&SC, &Q);
    offer("101CANON", "IMG_0002.JPG", 20);                          /* listed first on purpose */
    offer("100CANON", "IMG_9999.JPG", 10);
    offer("101CANON", "IMG_0001.JPG", 15);
    offer("100CANON", "IMG_9997.JPG", 1);                           /* below the mark */
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), 3);
    CHECK(Q.n == 3 && !strcmp(Q.p[0].folder, "100CANON") && Q.p[0].num == 9999);
    CHECK(!strcmp(Q.p[1].folder, "101CANON") && Q.p[1].num == 1 && Q.p[2].num == 2);
    CHECK(!strcmp(Q.mark_folder, "101CANON") && Q.mark_num == 2);
    /* from now on 100CANON is no longer wanted, 101CANON is */
    dq_scan_begin(&SC, &Q);
    CHECK(!dq_scan_folder_wanted(&SC, "100CANON") && dq_scan_folder_wanted(&SC, "101CANON") && dq_scan_folder_wanted(&SC, "102CANON"));
    /* same number in two folders is two photos (and two output names in two DEV folders) */
    offer("102CANON", "IMG_0002.JPG", 7);
    offer("101CANON", "IMG_0003.JPG", 8);
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), 2);
    CHECK(Q.n == 5 && !strcmp(Q.p[3].folder, "101CANON") && !strcmp(Q.p[4].folder, "102CANON") && Q.p[4].num == 2);
    /* a manual reset back to 0001 in a higher folder is above the mark too */
    dq_scan_begin(&SC, &Q);
    offer("103CANON", "IMG_0001.JPG", 9);
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), 1);
}

static void scan_handles_first_enable(void)
{
    dq_init(&Q);                                                    /* no mark: everything is "new" to the scan ... */
    dq_scan_begin(&SC, &Q);
    CHECK(dq_scan_folder_wanted(&SC, "100CANON"));
    offer("100CANON", "IMG_0010.JPG", 5);
    offer("101CANON", "_MG_0003.JPG", 5);
    offer("100CANON", "IMG_0011.CR2", 5);
    CHECK_EQ(SC.newest_key, 101 * 10000 + 3);
    CHECK(!strcmp(SC.newest_folder, "101CANON") && SC.newest_num == 3);
    dq_first_enable(&Q, SC.newest_folder, SC.newest_num);           /* ... but first enable enqueues none of it */
    CHECK(Q.n == 0 && !strcmp(Q.mark_folder, "101CANON") && Q.mark_num == 3);
    dq_scan_begin(&SC, &Q);
    offer("101CANON", "_MG_0003.JPG", 5);
    CHECK_EQ(SC.n, 0);
    dq_first_enable(&Q, "", 0);                                     /* a card with no JPEG: no mark */
    CHECK(Q.mark_folder[0] == 0 && Q.mark_num == 0);
    dq_first_enable(&Q, "junk", 7);
    CHECK(Q.mark_folder[0] == 0);
}

static void scan_cap(void)
{
    dq_init(&Q);
    dq_first_enable(&Q, "100CANON", 0);
    dq_scan_begin(&SC, &Q);
    for (int i = 600; i >= 1; i--) {                                /* 600 JPEGs, offered newest first */
        char n[32];
        snprintf(n, sizeof n, "IMG_%04d.JPG", i);
        offer("100CANON", n, 1000 + (unsigned)i);
    }
    CHECK_EQ(SC.n, DQ_CAP);
    CHECK(SC.c[0].key == 1000001 && SC.c[DQ_CAP - 1].key == 1000000 + DQ_CAP);   /* the lowest 256 are kept */
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), DQ_CAP);
    CHECK(Q.n == DQ_CAP && Q.mark_num == DQ_CAP);
    CHECK_EQ(SC.newest_num, 600);
    /* queue full: the next scan adds nothing and the mark stays, so nothing is lost */
    dq_scan_begin(&SC, &Q);
    for (int i = 257; i <= 300; i++) {
        char n[32];
        snprintf(n, sizeof n, "IMG_%04d.JPG", i);
        offer("100CANON", n, 1);
    }
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), 0);
    CHECK(Q.mark_num == DQ_CAP);
    /* after some are developed, a scan picks up the rest */
    for (int i = 0; i < 10; i++) {
        dq_start(&Q);
        dq_done(&Q);
    }
    dq_scan_begin(&SC, &Q);
    for (int i = 257; i <= 300; i++) {
        char n[32];
        snprintf(n, sizeof n, "IMG_%04d.JPG", i);
        offer("100CANON", n, 1);
    }
    CHECK_EQ(dq_scan_commit(&Q, &SC, &LK), 10);
    CHECK(Q.mark_num == 266 && Q.n == DQ_CAP);
    int n = dq_encode(&Q, B, DQ_FILE_MAX);
    CHECK(n > 0);
}

/* --- fake card with a power cut (same shape as test_cfg.c) --- */
#define NF 6
static struct { char path[64]; char data[DQ_FILE_MAX + 64]; unsigned len; int used; } fs[NF];
static int cut_at, ops_done, dead;

static int idx(const char *p)
{
    for (int i = 0; i < NF; i++) if (fs[i].used && !strcmp(fs[i].path, p)) return i;
    return -1;
}
static int mutate(void) { if (dead) return 0; if (cut_at >= 0 && ops_done >= cut_at) { dead = 1; return 0; } ops_done++; return 1; }
struct h { int i; unsigned pos; };
static struct h hs[8];
static int nh;
static void *f_open_ro(const char *p)
{
    int i = idx(p);
    if (i < 0) return (void *)-1;
    struct h *h = &hs[nh++ % 8];
    h->i = i; h->pos = 0;
    return h;
}
static void *f_create(const char *p)
{
    if (!mutate()) return (void *)-1;
    int i = idx(p);
    if (i < 0) { for (i = 0; i < NF && fs[i].used; i++) ; if (i == NF) return (void *)-1; }
    fs[i].used = 1; strcpy(fs[i].path, p); fs[i].len = 0;
    struct h *h = &hs[nh++ % 8]; h->i = i; h->pos = 0; return h;
}
static int f_exists(const char *p) { return idx(p) >= 0; }
static int f_read(void *hh, void *b, unsigned n) { struct h *h = hh; unsigned left = fs[h->i].len - h->pos; if (n > left) n = left; memcpy(b, fs[h->i].data + h->pos, n); h->pos += n; return (int)n; }
static int f_write(void *hh, const void *b, unsigned n)
{
    struct h *h = hh;
    int was_dead = dead;
    if (!mutate()) {
        if (!was_dead) { memcpy(fs[h->i].data + fs[h->i].len, b, n / 2); fs[h->i].len += n / 2; }   /* the cut lands inside the write */
        return -1;
    }
    memcpy(fs[h->i].data + fs[h->i].len, b, n); fs[h->i].len += n; return (int)n;
}
static void f_close(void *h) { (void)h; }
static int f_remove(const char *p) { if (!mutate()) return -1; int i = idx(p); if (i < 0) return -1; fs[i].used = 0; return 0; }
static int f_rename(const char *a, const char *b)
{
    if (!mutate()) return -1;
    int i = idx(a);
    if (i < 0 || idx(b) >= 0) return -1;
    strcpy(fs[i].path, b);
    return 0;
}
static const struct fa_ops ops = { f_open_ro, f_create, f_exists, f_read, f_write, f_close, f_remove, f_rename };
static void wipe(void) { memset(fs, 0, sizeof fs); ops_done = dead = 0; cut_at = -1; }

/* Rewrite the queue through the atomic helper with the power cut at every step: after the boot repair
 * (fa_recover with dq_valid) QUEUE.DAT is the whole old queue or the whole new one, loads, and no .TMP is left. */
static void power_cut_at_every_step(void)
{
    static char oldb[DQ_FILE_MAX + 64], newb[DQ_FILE_MAX + 64], got[DQ_FILE_MAX + 64], scratch[DQ_FILE_MAX + 64];
    struct dq a, b;
    fill_sample(&a);
    b = a;
    dq_start(&b);                                                   /* the next write point: attempts+1 */
    dq_done(&b);                                                    /* ... and then done */
    int n = dq_encode(&a, oldb, sizeof oldb), m = dq_encode(&b, newb, sizeof newb);
    CHECK(n > 0 && m > 0 && n != m);
    int steps = 0, saw_old = 0, saw_new = 0;
    for (int c = 0; c < 30; c++) {
        wipe();
        cut_at = c;
        memcpy(fs[0].data, oldb, (size_t)n); fs[0].len = (unsigned)n; fs[0].used = 1; strcpy(fs[0].path, "B:/T/QUEUE.DAT");
        int rc = fa_write_atomic(&ops, "B:/T/QUEUE.DAT", newb, (unsigned)m);
        dead = 0; cut_at = -1;                                      /* power is back */
        CHECK(fa_recover(&ops, "B:/T/QUEUE.DAT", dq_valid, scratch, sizeof scratch));
        int g = fa_read_all(&ops, "B:/T/QUEUE.DAT", got, sizeof got);
        int is_old = g == n && !memcmp(got, oldb, (size_t)n), is_new = g == m && !memcmp(got, newb, (size_t)m);
        CHECK(is_old || is_new);
        CHECK_EQ(dq_load(&Q2, got, (unsigned)g), 0);                /* a queue the worker can use */
        CHECK(!f_exists("B:/T/QUEUE.TMP"));
        saw_old += is_old;
        saw_new += is_new;
        steps++;
        if (rc == 0) { CHECK(is_new); break; }
    }
    CHECK(steps >= 5 && saw_old >= 1 && saw_new >= 1);              /* the cut really lands before and after the switch */

    /* a first-ever write (no file yet) cut at every step leaves nothing or the whole queue, never a stray .TMP */
    for (int c = 0; c < 30; c++) {
        wipe();
        cut_at = c;
        int rc = fa_write_atomic(&ops, "B:/T/QUEUE.DAT", newb, (unsigned)m);
        dead = 0; cut_at = -1;
        int have = fa_recover(&ops, "B:/T/QUEUE.DAT", dq_valid, scratch, sizeof scratch);
        if (have) {
            int g = fa_read_all(&ops, "B:/T/QUEUE.DAT", got, sizeof got);
            CHECK(g == m && !memcmp(got, newb, (size_t)m));
        }
        CHECK(!f_exists("B:/T/QUEUE.TMP"));
        if (rc == 0) { CHECK(have); break; }
    }
}

int main(void)
{
    RUN(names);
    RUN(round_trip);
    RUN(damage_is_always_detected);
    RUN(rejects_well_framed_nonsense);
    RUN(full_queue_fits_the_file_bound);
    RUN(enqueue_rules);
    RUN(attempts_and_skips);
    RUN(scan_finds_new_jpegs_in_order);
    RUN(scan_raw_only_folder_adds_nothing_and_keeps_the_mark);
    RUN(scan_crosses_the_folder_wrap);
    RUN(scan_handles_first_enable);
    RUN(scan_cap);
    RUN(power_cut_at_every_step);
    return TEST_RESULT;
}

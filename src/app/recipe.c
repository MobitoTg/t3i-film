/*
 * recipe.c - the .RCP parser (architecture section 7). Pure C, no camera calls: tests/host link it unchanged.
 */
#include <string.h>
#include "recipe.h"

struct pstate {
    struct tf_recipe *r;
    int bad;
};

static void rcp_fail(struct pstate *ps, const char *why)
{
    if (ps->bad)
        return;
    ps->bad = 1;
    ps->r->valid = 0;
    unsigned i = 0;
    for (; why[i] && i < TF_RCP_ERR_LEN - 1; i++)
        ps->r->err[i] = why[i];
    ps->r->err[i] = 0;
}

static int rcp_lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* Case-insensitive compare of the n bytes at s with a lower-case literal. */
static int rcp_is(const char *s, unsigned n, const char *lit)
{
    unsigned i = 0;
    for (; i < n; i++)
        if (!lit[i] || rcp_lower((unsigned char)s[i]) != lit[i])
            return 0;
    return lit[i] == 0;
}

/* Optional sign, 1-5 digits. */
static int rcp_to_int(const char *s, unsigned n, int *out)
{
    unsigned i = 0;
    int neg = 0, v = 0;
    if (n && (s[0] == '-' || s[0] == '+')) {
        neg = s[0] == '-';
        i = 1;
    }
    if (i == n || n - i > 5)
        return 0;
    for (; i < n; i++) {
        if (s[i] < '0' || s[i] > '9')
            return 0;
        v = v * 10 + (s[i] - '0');
    }
    *out = neg ? -v : v;
    return 1;
}

/* An integer in lo..hi into *dst, once. */
static void rcp_put_int(struct pstate *ps, unsigned bit, const char *v, unsigned n, int lo, int hi, int *dst, const char *what)
{
    int x;
    if (ps->r->set & bit)
        return rcp_fail(ps, "key given twice");
    if (!rcp_to_int(v, n, &x) || x < lo || x > hi)
        return rcp_fail(ps, what);
    *dst = x;
    ps->r->set |= bit;
}

/* One of several names (short forms allowed) into *dst, once. names: "a|b=val,..." as parallel arrays. */
struct choice { const char *name; int val; };

static void rcp_put_choice(struct pstate *ps, unsigned bit, const char *v, unsigned n, const struct choice *c, int *dst, const char *what)
{
    if (ps->r->set & bit)
        return rcp_fail(ps, "key given twice");
    for (; c->name; c++) {
        if (rcp_is(v, n, c->name)) {
            *dst = c->val;
            ps->r->set |= bit;
            return;
        }
    }
    rcp_fail(ps, what);
}

static const struct choice rcp_bases[] = {
    { "standard", TF_BASE_STANDARD }, { "portrait", TF_BASE_PORTRAIT }, { "landscape", TF_BASE_LANDSCAPE },
    { "neutral", TF_BASE_NEUTRAL }, { "faithful", TF_BASE_FAITHFUL }, { "monochrome", TF_BASE_MONOCHROME },
    { 0, 0 } };
static const struct choice rcp_wbs[] = {
    { "auto", TF_WB_AUTO }, { "sunny", TF_WB_SUNNY }, { "daylight", TF_WB_SUNNY }, { "cloudy", TF_WB_CLOUDY },
    { "tungsten", TF_WB_TUNGSTEN }, { "fluorescent", TF_WB_FLUORESCENT }, { "flash", TF_WB_FLASH },
    { "shade", TF_WB_SHADE }, { "kelvin", TF_WB_KELVIN }, { 0, 0 } };
static const struct choice rcp_alos[] = { { "std", 0 }, { "low", 1 }, { "high", 2 }, { "off", 3 }, { 0, 0 } };
static const struct choice rcp_htps[] = { { "off", 0 }, { "on", 1 }, { 0, 0 } };
static const struct choice rcp_filters[] = {
    { "n", 0 }, { "none", 0 }, { "ye", 1 }, { "yellow", 1 }, { "or", 2 }, { "orange", 2 },
    { "r", 3 }, { "red", 3 }, { "g", 4 }, { "green", 4 }, { 0, 0 } };
static const struct choice rcp_tonings[] = {
    { "n", 0 }, { "none", 0 }, { "s", 1 }, { "sepia", 1 }, { "b", 2 }, { "blue", 2 },
    { "p", 3 }, { "purple", 3 }, { "g", 4 }, { "green", 4 }, { 0, 0 } };

static void rcp_mark(struct pstate *ps, unsigned bit)
{
    if (ps->r->set & bit)
        rcp_fail(ps, "key given twice");
    ps->r->set |= bit;
}

int tf_recipe_ec_eighths(int thirds)
{
    static const signed char eighths[] = { 0, 3, 5, 8, 11, 13, 16 };
    if (thirds < -6 || thirds > 6)
        return TF_EC_BAD;
    return thirds < 0 ? -eighths[-thirds] : eighths[thirds];
}

/* ec=: optional sign, then 0, 1 or 2, or n/3 with n one of 1, 2, 4, 5. Zero takes no sign. */
static void rcp_put_ec(struct pstate *ps, const char *v, unsigned n)
{
    int neg = 0, sign = 0, t;
    if (ps->r->set & TF_R_EC)
        return rcp_fail(ps, "key given twice");
    if (n && (v[0] == '-' || v[0] == '+')) {
        neg = v[0] == '-';
        sign = 1;
        v++;
        n--;
    }
    if (n == 1 && v[0] >= '0' && v[0] <= '2')
        t = 3 * (v[0] - '0');
    else if (n == 3 && v[1] == '/' && v[2] == '3' && (v[0] == '1' || v[0] == '2' || v[0] == '4' || v[0] == '5'))
        t = v[0] - '0';
    else
        return rcp_fail(ps, "ec not -2..+2 in thirds");
    if (t == 0 && sign)
        return rcp_fail(ps, "ec not -2..+2 in thirds");
    ps->r->ec = neg ? -t : t;
    ps->r->set |= TF_R_EC;
}

static void rcp_do_pair(struct pstate *ps, const char *k, unsigned kn, const char *v, unsigned vn)
{
    struct tf_recipe *r = ps->r;
    if (rcp_is(k, kn, "base"))            rcp_put_choice(ps, TF_R_BASE, v, vn, rcp_bases, &r->base, "bad base");
    else if (rcp_is(k, kn, "contrast"))   rcp_put_int(ps, TF_R_CONTRAST, v, vn, -4, 4, &r->contrast, "contrast not -4..4");
    else if (rcp_is(k, kn, "saturation")) rcp_put_int(ps, TF_R_SATURATION, v, vn, -4, 4, &r->saturation, "saturation not -4..4");
    else if (rcp_is(k, kn, "tone"))       rcp_put_int(ps, TF_R_TONE, v, vn, -4, 4, &r->tone, "tone not -4..4");
    else if (rcp_is(k, kn, "sharpness"))  rcp_put_int(ps, TF_R_SHARPNESS, v, vn, 0, 7, &r->sharpness, "sharpness not 0..7");
    else if (rcp_is(k, kn, "mono_filter")) rcp_put_choice(ps, TF_R_MONO_FILTER, v, vn, rcp_filters, &r->mono_filter, "bad mono_filter");
    else if (rcp_is(k, kn, "mono_toning")) rcp_put_choice(ps, TF_R_MONO_TONING, v, vn, rcp_tonings, &r->mono_toning, "bad mono_toning");
    else if (rcp_is(k, kn, "wb"))         rcp_put_choice(ps, TF_R_WB, v, vn, rcp_wbs, &r->wb, "bad wb");
    else if (rcp_is(k, kn, "kelvin")) {
        rcp_put_int(ps, TF_R_KELVIN, v, vn, 2500, 10000, &r->kelvin, "kelvin not 2500..10000");
        if (!ps->bad && r->kelvin % 100)
            rcp_fail(ps, "kelvin not a multiple of 100");
    }
    else if (rcp_is(k, kn, "wbs_ba"))     rcp_put_int(ps, TF_R_WBS_BA, v, vn, -9, 9, &r->wbs_ba, "wbs_ba not -9..9");
    else if (rcp_is(k, kn, "wbs_gm"))     rcp_put_int(ps, TF_R_WBS_GM, v, vn, -9, 9, &r->wbs_gm, "wbs_gm not -9..9");
    else if (rcp_is(k, kn, "alo"))        rcp_put_choice(ps, TF_R_ALO, v, vn, rcp_alos, &r->alo, "bad alo");
    else if (rcp_is(k, kn, "htp"))        rcp_put_choice(ps, TF_R_HTP, v, vn, rcp_htps, &r->htp, "bad htp");
    else if (rcp_is(k, kn, "ec"))         rcp_put_ec(ps, v, vn);
    else if (rcp_is(k, kn, "style"))      rcp_mark(ps, TF_R_STYLE);      /* later milestones: accepted, not acted on */
    else if (rcp_is(k, kn, "grain"))      rcp_mark(ps, TF_R_GRAIN);
    else if (rcp_is(k, kn, "halation"))   rcp_mark(ps, TF_R_HALATION);
    else if (rcp_is(k, kn, "finish"))     rcp_mark(ps, TF_R_FINISH);
    /* anything else: unknown key, ignored */
}

static void rcp_do_name(struct pstate *ps, const char *v, unsigned n)
{
    if (ps->r->set & TF_R_NAME)
        return rcp_fail(ps, "name given twice");
    if (n == 0)
        return rcp_fail(ps, "empty name");
    if (n >= TF_RCP_NAME_LEN)
        return rcp_fail(ps, "name too long");
    for (unsigned i = 0; i < n; i++)
        if (v[i] < 0x20 || v[i] > 0x7E)
            return rcp_fail(ps, "bad character in name");
    memcpy(ps->r->name, v, n);
    ps->r->name[n] = 0;
    ps->r->set |= TF_R_NAME;
}

static int rcp_blank(char c)
{
    return c == ' ' || c == '\t';
}

/* v..v+n is the rest of the line, comment and trailing blanks already cut. */
static void rcp_do_hint(struct pstate *ps, const char *v, unsigned n)
{
    while (n && rcp_blank(*v)) {
        v++;
        n--;
    }
    if (ps->r->set & TF_R_HINT)
        return rcp_fail(ps, "hint given twice");
    if (n == 0)
        return rcp_fail(ps, "empty hint");
    if (n >= TF_RCP_HINT_LEN)
        return rcp_fail(ps, "hint too long");
    for (unsigned i = 0; i < n; i++)
        if (v[i] < 0x20 || v[i] > 0x7E)
            return rcp_fail(ps, "bad character in hint");
    memcpy(ps->r->hint, v, n);
    ps->r->hint[n] = 0;
    ps->r->set |= TF_R_HINT;
}

static void rcp_do_line(struct pstate *ps, const char *s, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        if (s[i] == ';') {
            n = i;
            break;
        }
    while (n && rcp_blank(s[n - 1]))
        n--;
    while (n && rcp_blank(*s)) {
        s++;
        n--;
    }
    if (n == 0)
        return;
    if (n >= 5 && rcp_is(s, 4, "name") && s[4] == '=') {
        unsigned vn = n - 5;
        const char *v = s + 5;
        while (vn && rcp_blank(*v)) {
            v++;
            vn--;
        }
        return rcp_do_name(ps, v, vn);
    }
    if (ps->bad)
        return;                         /* after the first error only the name is still wanted */
    unsigned i = 0;
    while (i < n) {
        unsigned ks = i;
        while (i < n && !rcp_blank(s[i]) && s[i] != '=')
            i++;
        if (i >= n || s[i] != '=' || i == ks)
            return rcp_fail(ps, "bad line (expected key=value)");
        unsigned kn = i - ks, vs = ++i;
        if (rcp_is(s + ks, kn, "hint"))
            return rcp_do_hint(ps, s + vs, n - vs);     /* the rest of the line, spaces and all */
        while (i < n && !rcp_blank(s[i]))
            i++;
        if (i == vs)
            return rcp_fail(ps, "missing value");
        rcp_do_pair(ps, s + ks, kn, s + vs, i - vs);
        if (ps->bad)
            return;
        while (i < n && rcp_blank(s[i]))
            i++;
    }
}

static void rcp_cross_checks(struct pstate *ps)
{
    struct tf_recipe *r = ps->r;
    unsigned sliders = TF_R_CONTRAST | TF_R_SATURATION | TF_R_TONE | TF_R_SHARPNESS | TF_R_MONO_FILTER | TF_R_MONO_TONING;
    int mono = (r->set & TF_R_BASE) && r->base == TF_BASE_MONOCHROME;

    if ((r->set & sliders) && !(r->set & TF_R_BASE))
        rcp_fail(ps, "sliders need a base style");
    else if (mono && (r->set & (TF_R_SATURATION | TF_R_TONE)))
        rcp_fail(ps, "no saturation/tone with monochrome");
    else if (!mono && (r->set & (TF_R_MONO_FILTER | TF_R_MONO_TONING)))
        rcp_fail(ps, "mono_filter/toning need base=monochrome");
    else if ((r->set & TF_R_KELVIN) && !((r->set & TF_R_WB) && r->wb == TF_WB_KELVIN))
        rcp_fail(ps, "kelvin needs wb=kelvin");
    else if ((r->set & TF_R_WB) && r->wb == TF_WB_KELVIN && !(r->set & TF_R_KELVIN))
        rcp_fail(ps, "wb=kelvin needs kelvin");
}

int tf_recipe_parse(const char *buf, unsigned len, struct tf_recipe *r)
{
    char keep[sizeof r->file];
    memcpy(keep, r->file, sizeof keep);     /* the caller's file name survives */
    memset(r, 0, sizeof *r);
    memcpy(r->file, keep, sizeof keep);
    r->file[sizeof r->file - 1] = 0;
    r->valid = 1;
    struct pstate ps = { r, 0 };

    if (len > TF_RCP_MAX_BYTES) {
        rcp_fail(&ps, "file too large");
        return 0;
    }
    for (unsigned i = 0; i < len; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (c >= 0x7F || (c < 0x20 && c != '\t' && c != '\r' && c != '\n')) {
            rcp_fail(&ps, "not plain ASCII");
            break;
        }
    }
    unsigned start = 0;
    for (unsigned i = 0; i <= len && !(ps.bad && (r->set & TF_R_NAME)); i++) {
        if (i == len || buf[i] == '\n') {
            unsigned n = i - start;
            if (n && buf[start + n - 1] == '\r')
                n--;
            if (n > 160)
                rcp_fail(&ps, "line too long");
            else
                rcp_do_line(&ps, buf + start, n);       /* after an error this only looks for name= */
            start = i + 1;
        }
    }
    if (!ps.bad)
        rcp_cross_checks(&ps);
    return r->valid;
}

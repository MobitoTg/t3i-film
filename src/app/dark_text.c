/* dark_text.c - see dark_text.h. */
#include <string.h>
#include "main.h"
#include "dark_text.h"

static char *num(char *p, unsigned v) { return tf_put_int(p, (int)v); }

/* "IMG_9840.JPG" -> "IMG_9840" */
static char *put_name(char *p, const char *name)
{
    unsigned n = (unsigned)strlen(name);
    if (n > 4 && !strcmp(name + n - 4, ".JPG"))
        n -= 4;
    memcpy(p, name, n);
    p[n] = 0;
    return p + n;
}

void tf_dark_status_line(const struct tf_dark_status *s, char *out, unsigned max)
{
    char b[96], *p = b;
    switch (s->code) {
    case TF_DS_START:
        p = tf_put_str(p, "Darkroom: starting");
        break;
    case TF_DS_FIRST:
        p = tf_put_str(p, "Darkroom: waiting for first button");
        break;
    case TF_DS_IDLE:
        p = tf_put_str(p, "Darkroom: all developed");
        break;
    case TF_DS_SCAN:
        p = tf_put_str(p, "Darkroom: looking for new photos");
        break;
    case TF_DS_DEVELOP:
        if (s->stopping) {
            p = tf_put_str(p, "Stopping: finishing ");
            p = put_name(p, s->name);
            p = tf_put_str(p, " (");
            p = num(p, s->percent);
            p = tf_put_str(p, "%)");
            break;
        }
        p = tf_put_str(p, "Developing ");
        p = num(p, s->index);
        p = tf_put_str(p, " of ");
        p = num(p, s->batch);
        p = tf_put_str(p, ": ");
        p = put_name(p, s->name);
        p = tf_put_str(p, " (");
        p = num(p, s->percent);
        p = tf_put_str(p, "%)");
        break;
    case TF_DS_PAUSED_CARD:
    case TF_DS_PAUSED_BATT:
        p = tf_put_str(p, "Darkroom paused: ");
        p = tf_put_str(p, s->why);
        break;
    case TF_DS_MANUAL:
        if (s->held) {
            p = tf_put_str(p, "Darkroom: stopped, ");
            p = num(p, s->waiting);
            p = tf_put_str(p, " waiting");
            break;
        }
        p = tf_put_str(p, "Darkroom: Manual, ");
        p = num(p, s->waiting);
        p = tf_put_str(p, " waiting");
        break;
    case TF_DS_OFF_MEM:
        p = tf_put_str(p, "Darkroom off: not enough memory");
        break;
    default:                            /* TF_DS_WAITING */
        if (s->forced && s->why[0]) {
            p = tf_put_str(p, "Darkroom paused: ");
            p = tf_put_str(p, s->why);
        } else {
            p = tf_put_str(p, "Darkroom: ");
            p = num(p, s->waiting);
            p = tf_put_str(p, " waiting");
        }
        break;
    }
    unsigned n = (unsigned)(p - b);
    if (n >= max)
        n = max - 1;
    memcpy(out, b, n);
    out[n] = 0;
}

void tf_dark_row_develop(const struct tf_dark_status *s, char *out, unsigned max)
{
    char b[48], *p = tf_put_str(b, "  ");
    if (s->stopping)
        tf_put_str(p, "Stopping... (finishing this photo)");
    else if (s->forced || s->code == TF_DS_DEVELOP)
        tf_put_str(p, "Stop developing");
    else {
        p = tf_put_str(p, "Develop now (");
        p = num(p, s->waiting);
        tf_put_str(p, " waiting)");
    }
    strncpy(out, b, max - 1);
    out[max - 1] = 0;
}

void tf_dark_row_mode(const struct tf_dark_status *s, char *out, unsigned max)
{
    char b[48];
    tf_put_str(tf_put_str(b, "  Darkroom: "), s->mode == 'M' ? "Manual" : "Auto");
    strncpy(out, b, max - 1);
    out[max - 1] = 0;
}

int tf_dark_overlay_line(const struct tf_dark_status *s, int *seen, char *out, unsigned max)
{
    char b[48], *p = b;
    out[0] = 0;
    if (s->code == TF_DS_DEVELOP && s->stopping) {
        p = tf_put_str(p, "Stopping after this photo (");
        p = num(p, s->percent);
        tf_put_str(p, "%)");
    } else if (s->code == TF_DS_DEVELOP) {
        p = tf_put_str(p, "Developing ");
        p = num(p, s->index);
        p = tf_put_str(p, " of ");
        p = num(p, s->batch);
        p = tf_put_str(p, " (");
        p = num(p, s->percent);
        tf_put_str(p, "%)");
    } else if (s->held && s->waiting > 0 && s->code == TF_DS_MANUAL) {
        p = num(tf_put_str(p, "Darkroom: stopped, "), s->waiting);
        tf_put_str(p, " waiting");
    } else if (s->waiting > 0 && s->code != TF_DS_START && s->code != TF_DS_OFF_MEM) {
        p = num(tf_put_str(p, "Darkroom: "), s->waiting);
        tf_put_str(p, " waiting");
    } else if (s->waiting == 0 && *seen && s->code == TF_DS_IDLE) {
        tf_put_str(p, "Darkroom: all developed");
        strncpy(out, b, max - 1);
        out[max - 1] = 0;
        return 1;
    } else
        return 0;
    *seen = 1;
    strncpy(out, b, max - 1);
    out[max - 1] = 0;
    return 1;
}

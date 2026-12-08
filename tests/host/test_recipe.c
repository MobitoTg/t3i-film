/* The .RCP parser: good files, every range limit on both sides, and the malformed input that must flag a recipe invalid. */
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/recipe.c"
#include "../../src/app/gfx.c"
#include "../../src/app/font_data.c"

static struct tf_recipe R;

static int parse(const char *text)
{
    memset(&R, 0, sizeof R);
    strcpy(R.file, "T.RCP");
    return tf_recipe_parse(text, (unsigned)strlen(text), &R);
}

static void parses_the_architecture_example(void)
{
    /* section 7's example, with the L1b/L2 keys it names */
    CHECK(parse("name=PORTRA 400\n"
                "style=CNEG.PST   base=portrait   contrast=-1 saturation=1 tone=1 sharpness=2\n"
                "wb=daylight      wbs_ba=2 wbs_gm=-1\n"
                "alo=low          htp=off\n"
                "grain=fine:2     halation=3\n"
                "finish=P400.LUT  ; optional L2b residual LUT, 0 = off\n"));
    CHECK(!strcmp(R.name, "PORTRA 400"));
    CHECK(!strcmp(R.file, "T.RCP"));
    CHECK_EQ(R.base, TF_BASE_PORTRAIT);
    CHECK_EQ(R.contrast, -1); CHECK_EQ(R.saturation, 1); CHECK_EQ(R.tone, 1); CHECK_EQ(R.sharpness, 2);
    CHECK_EQ(R.wb, TF_WB_SUNNY); CHECK_EQ(R.wbs_ba, 2); CHECK_EQ(R.wbs_gm, -1);
    CHECK_EQ(R.alo, 1); CHECK_EQ(R.htp, 0);
    CHECK(R.set & TF_R_STYLE); CHECK(R.set & TF_R_GRAIN); CHECK(R.set & TF_R_HALATION); CHECK(R.set & TF_R_FINISH);
}

static void case_comments_crlf_and_blank_lines(void)
{
    CHECK(parse("; a comment\r\n\r\n  BASE=standard\r\n"));
    CHECK(!parse("BASE = standard\n"));                                 /* spaces around '=' are not allowed */
    CHECK(parse("BASE=Standard CONTRAST=+2\r\nname=Loud\r\n"));
    CHECK_EQ(R.contrast, 2);
    CHECK(!strcmp(R.name, "Loud"));
    CHECK(parse("\tbase=neutral\t; tab separated\n"));
    CHECK_EQ(R.base, TF_BASE_NEUTRAL);
    CHECK(parse(""));                                                    /* an empty file is a recipe that changes nothing */
    CHECK_EQ(R.set, 0u);
}

static void unknown_keys_are_ignored(void)
{
    CHECK(parse("vignette=3 future_key=whatever base=faithful\n"));
    CHECK_EQ(R.base, TF_BASE_FAITHFUL);
    CHECK(parse("grain=999 halation=-5 finish=nonsense style=whatever.PST\n"));    /* later milestones: not checked here */
}

static void integer_limits(void)
{
    const char *keys[] = { "contrast", "saturation", "tone" };
    for (int k = 0; k < 3; k++) {
        char t[64];
        for (int v = -5; v <= 5; v++) {
            snprintf(t, sizeof t, "base=standard %s=%d\n", keys[k], v);
            CHECK_EQ(parse(t), v >= -4 && v <= 4);
        }
    }
    for (int v = -2; v <= 9; v++) {
        char t[64];
        snprintf(t, sizeof t, "base=standard sharpness=%d\n", v);
        CHECK_EQ(parse(t), v >= 0 && v <= 7);
    }
    for (int v = -11; v <= 11; v++) {
        char t[64];
        snprintf(t, sizeof t, "wbs_ba=%d\n", v);
        CHECK_EQ(parse(t), v >= -9 && v <= 9);
        snprintf(t, sizeof t, "wbs_gm=%d\n", v);
        CHECK_EQ(parse(t), v >= -9 && v <= 9);
    }
    CHECK(parse("wb=kelvin kelvin=2500\n"));
    CHECK(parse("wb=kelvin kelvin=10000\n"));
    CHECK(!parse("wb=kelvin kelvin=2400\n"));
    CHECK(!parse("wb=kelvin kelvin=2499\n"));
    CHECK(!parse("wb=kelvin kelvin=10001\n"));
    CHECK(!parse("wb=kelvin kelvin=10100\n"));
    CHECK(!parse("wb=kelvin kelvin=5550\n"));                            /* Canon steps by 100 K */
    CHECK(!parse("wb=kelvin kelvin=99999999999\n"));
}

static void malformed_values_flag_the_recipe(void)
{
    CHECK(!parse("base=standard contrast=abc\n"));
    CHECK(!parse("base=standard contrast=\n"));
    CHECK(!parse("base=standard contrast=1.5\n"));
    CHECK(!parse("base=standard contrast=--1\n"));
    CHECK(!parse("base=standard contrast=0x2\n"));
    CHECK(!parse("base=standard contrast=\xff\n"));
    CHECK(!parse("base=standard contrast=1 2\n"));                       /* '2' is a stray word */
    CHECK(!parse("base=sepia\n"));
    CHECK(!parse("wb=custom\n"));                                        /* custom WB needs its own data: not offered */
    CHECK(!parse("wb=moonlight\n"));
    CHECK(!parse("alo=medium\n"));
    CHECK(!parse("htp=maybe\n"));
    CHECK(!parse("contrast\n"));
    CHECK(!parse("=3\n"));
    CHECK(!parse("base=standard base=portrait\n"));                      /* repeated key */
    CHECK(!parse("name=A\nname=B\n"));
    CHECK(!parse("name=\n"));
    CHECK(!parse("name=ABCDEFGHIJKLMNOPQRSTUVWXYZ\n"));                  /* longer than the 23 bytes we keep */
    CHECK(parse("name=ABCDEFGHIJKLMNOPQRSTUVW\n"));                      /* exactly 23 */
    CHECK(!strcmp(R.name, "ABCDEFGHIJKLMNOPQRSTUVW"));
}

static void invalid_recipe_keeps_its_name_and_says_why(void)
{
    CHECK(!parse("base=standard contrast=9\nname=Bad one\n"));
    CHECK(!strcmp(R.name, "Bad one"));
    CHECK(!R.valid);
    CHECK(strstr(R.err, "contrast") != NULL);
    CHECK(!parse("name=Bad two\nbase=standard contrast=9\nsaturation=1\n"));
    CHECK(!strcmp(R.name, "Bad two"));
    CHECK(strstr(R.err, "contrast") != NULL);                            /* the first problem is the one reported */
}

static void non_ascii_and_control_bytes(void)
{
    CHECK(!parse("name=caf\xc3\xa9\n"));                                 /* UTF-8 */
    CHECK(!parse("base=standard\x01\n"));
    CHECK(!parse("base=standard\n\x7f\n"));
    char z[] = "base=standard\0contrast=1\n";                            /* an embedded NUL */
    CHECK(!tf_recipe_parse(z, sizeof z - 1, &R));
    CHECK(!parse("name=tab\there\n"));
}

static void size_limits(void)
{
    static char big[TF_RCP_MAX_BYTES + 64];
    memset(big, ' ', sizeof big - 1);
    for (unsigned i = 0; i + 1 < sizeof big; i += 40)
        big[i] = '\n';
    big[sizeof big - 1] = 0;
    CHECK(!tf_recipe_parse(big, TF_RCP_MAX_BYTES + 1, &R));
    CHECK(strstr(R.err, "large") != NULL);
    CHECK(tf_recipe_parse(big, TF_RCP_MAX_BYTES, &R));                   /* all blanks: fits and is empty */
    char line[200];
    memset(line, 'a', sizeof line);
    memcpy(line, "ignored=", 8);
    line[199] = '\n';
    CHECK(!tf_recipe_parse(line, sizeof line, &R));                      /* a 199 byte line */
}

static void cross_field_rules(void)
{
    CHECK(!parse("contrast=1\n"));                                       /* sliders need to know which style */
    CHECK(!parse("saturation=1\n"));
    CHECK(!parse("sharpness=1\n"));
    CHECK(parse("base=standard\n"));
    CHECK(parse("base=monochrome contrast=2 sharpness=4 mono_filter=red mono_toning=sepia\n"));
    CHECK_EQ(R.mono_filter, 3); CHECK_EQ(R.mono_toning, 1);
    CHECK(!parse("base=monochrome saturation=1\n"));                     /* those slots may carry filter/toning on Canon's Monochrome */
    CHECK(!parse("base=monochrome tone=1\n"));
    CHECK(!parse("base=standard mono_filter=red\n"));
    CHECK(!parse("mono_toning=blue\n"));
    CHECK(!parse("base=monochrome mono_filter=purple\n"));
    CHECK(!parse("wb=kelvin\n"));                                        /* needs a temperature */
    CHECK(!parse("wb=sunny kelvin=5600\n"));                             /* temperature only means something in kelvin mode */
    CHECK(!parse("kelvin=5600\n"));
    CHECK(parse("wb=kelvin kelvin=5600 wbs_ba=1\n"));
    CHECK_EQ(R.kelvin, 5600);
}

static void keeps_the_callers_file_name(void)
{
    memset(&R, 0, sizeof R);
    strcpy(R.file, "KEEP.RCP");
    tf_recipe_parse("base=oops", 9, &R);
    CHECK(!strcmp(R.file, "KEEP.RCP"));
    CHECK(!R.valid);
}

static int parse_file(const char *path)
{
    static char buf[TF_RCP_MAX_BYTES + 1];
    FILE *f = fopen(path, "rb");
    if (!f) { CHECK(0); return -1; }
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    memset(&R, 0, sizeof R);
    return tf_recipe_parse(buf, (unsigned)n, &R);
}

static void shipped_samples_and_fixture(void)
{
    CHECK(parse_file("../../samples/RECIPES/TSTWARM.RCP"));
    CHECK(!strcmp(R.name, "TEST warm negative")); CHECK_EQ(R.base, TF_BASE_PORTRAIT); CHECK_EQ(R.wb, TF_WB_CLOUDY);
    CHECK(parse_file("../../samples/RECIPES/TSTBW.RCP"));
    CHECK(!strcmp(R.name, "TEST black and white")); CHECK_EQ(R.base, TF_BASE_MONOCHROME);
    CHECK(parse_file("../../samples/RECIPES/TSTCOOL.RCP"));
    CHECK(!strcmp(R.name, "TEST cool slide")); CHECK_EQ(R.kelvin, 4300); CHECK_EQ(R.wbs_gm, -1);
    CHECK(!parse_file("../../tests/fixtures/RECIPES/TSTBAD.RCP"));
    CHECK(!strcmp(R.name, "TEST invalid")); CHECK(strstr(R.err, "contrast") != NULL);
}

static void hint_takes_the_rest_of_its_line(void)
{
    CHECK(parse("name=A\nbase=standard\n"));
    CHECK(!strcmp(R.hint, "")); CHECK(!(R.set & TF_R_HINT));             /* absent: empty */
    CHECK(parse("hint=Sunny paths, lawns, snapshots\n"));
    CHECK(!strcmp(R.hint, "Sunny paths, lawns, snapshots")); CHECK(R.set & TF_R_HINT);
    CHECK(parse("HINT=  Expose +2/3   \r\nname=X\n"));                    /* trimmed both ends, key ignores case */
    CHECK(!strcmp(R.hint, "Expose +2/3")); CHECK(!strcmp(R.name, "X"));
    CHECK(parse("base=standard contrast=1 hint=after pairs, base=x stays text ; comment\n"));
    CHECK(!strcmp(R.hint, "after pairs, base=x stays text")); CHECK_EQ(R.contrast, 1);
    CHECK(!(R.set & TF_R_SATURATION));
    CHECK(parse("hint=" "%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%" "\n"));    /* exactly 40 */
    CHECK_EQ((int)strlen(R.hint), 40);
    CHECK(!parse("hint=" "%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%" "\n"));   /* 41 */
    CHECK(strstr(R.err, "hint too long") != NULL);
    CHECK(!strcmp(R.hint, ""));
    CHECK(!parse("hint=\n"));
    CHECK(!parse("hint=   ; only a comment\n"));
    CHECK(!parse("hint=a\nhint=b\n"));
    CHECK(!parse("hint=tab\there\n"));
    CHECK(strstr(R.err, "bad character in hint") != NULL);
    CHECK(!parse("hint=caf\xc3\xa9\n"));
    CHECK(!parse("name=Bad hint\nhint=x\x01y\n"));
    CHECK(!strcmp(R.name, "Bad hint"));                                  /* still listed by name, never applied */
}

/* Each shipped hint fits whole beside the shipped names, measured with the real fonts and ui.c's row geometry
 * (ROW_X 40, ROW_W 640, ROW_PAD 16, HINT_GAP 24, column on the 8 px grid: keep in step with place_hints). */
static void shipped_hints_fit_beside_the_names(void)
{
    static const char *const files[] = { "PORTRA", "VELVIA", "GOLD", "FUJI400H", "TRIX" };
    char hints[5][TF_RCP_HINT_LEN];
    int name_w = 0;
    for (unsigned i = 0; i < 5; i++) {
        char path[64] = "../../recipes/";
        strcat(strcat(path, files[i]), ".RCP");
        CHECK(parse_file(path));
        int w = tf_text_width(&tf_font_body, R.name);
        if (w > name_w) name_w = w;
        strcpy(hints[i], R.hint);
    }
    int hint_x = (40 + 16 + tf_text_width(&tf_font_body, "* ") + name_w + 24 + 7) & ~7;
    for (unsigned i = 0; i < 5; i++) {
        int w = tf_text_width(&tf_font_small, hints[i]);
        CHECK(hint_x + w + 1 <= 40 + 640 - 16);                         /* +1: the widest glyph's ink overhang */
        printf("    hint column x=%d, %-36s ends x=%d\n", hint_x, hints[i], hint_x + w);
    }
}

static void shipped_recipes_have_hints(void)
{
    static const char *const files[] = { "PORTRA", "VELVIA", "GOLD", "FUJI400H", "TRIX" };
    for (unsigned i = 0; i < sizeof files / sizeof files[0]; i++) {
        char path[64] = "../../recipes/";
        strcat(strcat(path, files[i]), ".RCP");
        CHECK(parse_file(path));
        CHECK(R.hint[0] != 0);
    }
}

/* ec=: the thirds from -2 to +2, a '+' optional on positive values, everything else invalid */
static void exposure_comp_thirds(void)
{
    static const struct { const char *s; int thirds; } good[] = {
        { "-2", -6 }, { "-5/3", -5 }, { "-4/3", -4 }, { "-1", -3 }, { "-2/3", -2 }, { "-1/3", -1 }, { "0", 0 },
        { "+1/3", 1 }, { "+2/3", 2 }, { "+1", 3 }, { "+4/3", 4 }, { "+5/3", 5 }, { "+2", 6 },
        { "1/3", 1 }, { "2/3", 2 }, { "1", 3 }, { "4/3", 4 }, { "5/3", 5 }, { "2", 6 } };
    for (unsigned i = 0; i < sizeof good / sizeof good[0]; i++) {
        char t[32];
        snprintf(t, sizeof t, "base=standard ec=%s\n", good[i].s);
        CHECK(parse(t));
        CHECK(R.set & TF_R_EC);
        CHECK_EQ(R.ec, good[i].thirds);
    }
    CHECK(parse("EC=-1/3\n")); CHECK_EQ(R.ec, -1);                         /* key ignores case; ec alone is fine */
    CHECK(parse("base=standard\n")); CHECK(!(R.set & TF_R_EC)); CHECK_EQ(R.ec, 0);
    static const char *const bad[] = { "3", "+3", "-3", "7/3", "-7/3", "6/3", "3/3", "0/3", "-0", "+0", "1/2", "2/6",
        "1/4", "+1/3x", "1/3/3", "1.0", "0.33", "+", "-", "/3", "1/", "1//3", "01", "+01/3", "+2/3+", "a", "1/3;", "++1" };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char t[32];
        snprintf(t, sizeof t, "name=X\nec=%s\n", bad[i]);
        int ok = parse(t);
        if (!strcmp(bad[i], "1/3;")) { CHECK(ok); continue; }           /* ';' starts a comment: that is ec=1/3 */
        CHECK(!ok);
        CHECK(strstr(R.err, "ec not") != NULL);
        CHECK(!strcmp(R.name, "X"));
    }
    CHECK(!parse("ec=\n"));
    CHECK(!parse("ec=1/3 ec=1/3\n")); CHECK(strstr(R.err, "twice") != NULL);
}

/* thirds to Canon's eighths: the table ML's rounding accepts (remainders 0, 3, 5) */
static void exposure_comp_eighths_table(void)
{
    static const int want[13] = { -16, -13, -11, -8, -5, -3, 0, 3, 5, 8, 11, 13, 16 };
    for (int t = -6; t <= 6; t++) {
        int e = tf_recipe_ec_eighths(t);
        CHECK_EQ(e, want[t + 6]);
        int r = (e < 0 ? -e : e) % 8;
        CHECK(r == 0 || r == 3 || r == 5);
    }
    CHECK_EQ(tf_recipe_ec_eighths(7), TF_EC_BAD);
    CHECK_EQ(tf_recipe_ec_eighths(-7), TF_EC_BAD);
}

/* the five film recipes carry the agreed exposure compensation */
static void shipped_recipes_exposure_comp(void)
{
    static const struct { const char *f; int thirds; } want[] = {
        { "PORTRA", 2 }, { "VELVIA", -1 }, { "GOLD", 1 }, { "FUJI400H", 3 }, { "TRIX", 0 } };
    for (unsigned i = 0; i < sizeof want / sizeof want[0]; i++) {
        char path[64] = "../../recipes/";
        strcat(strcat(path, want[i].f), ".RCP");
        CHECK(parse_file(path));
        CHECK(R.set & TF_R_EC);
        CHECK_EQ(R.ec, want[i].thirds);
    }
}

int main(void)
{
    RUN(parses_the_architecture_example);
    RUN(case_comments_crlf_and_blank_lines);
    RUN(unknown_keys_are_ignored);
    RUN(integer_limits);
    RUN(malformed_values_flag_the_recipe);
    RUN(invalid_recipe_keeps_its_name_and_says_why);
    RUN(non_ascii_and_control_bytes);
    RUN(size_limits);
    RUN(cross_field_rules);
    RUN(keeps_the_callers_file_name);
    RUN(shipped_samples_and_fixture);
    RUN(hint_takes_the_rest_of_its_line);
    RUN(shipped_hints_fit_beside_the_names);
    RUN(shipped_recipes_have_hints);
    RUN(exposure_comp_thirds);
    RUN(exposure_comp_eighths_table);
    RUN(shipped_recipes_exposure_comp);
    return TEST_RESULT;
}

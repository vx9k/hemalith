/* The twelve-lead ECG (ecg12.c, health.c, hud.c): each lead's normal
 * beat, what an injury current, a dead wall, a healing wall and a wide
 * beat do to it, the machine's reading, the body's printed beat, the
 * troponin that follows dead muscle, and the printout's key. */
#include "hud.h"
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

/* Extremes of a lead's printed beat between t0 and t1 (s). */
static void span(const ecg12_beat *b, int lead, float t0, float t1, float *lo, float *hi)
{
    *lo = 1e9f;
    *hi = -1e9f;
    for (int i = 0; i <= 400; i++) {
        const float v = ecg12_sample(b, lead, t0 + (t1 - t0) * (float)i / 400.0f);
        *lo = fminf(*lo, v);
        *hi = fmaxf(*hi, v);
    }
}

/* The time of a lead's tallest point between t0 and t1. */
static float peak_t(const ecg12_beat *b, int lead, float t0, float t1)
{
    float best = -1e9f, at = t0;
    for (int i = 0; i <= 400; i++) {
        const float t = t0 + (t1 - t0) * (float)i / 400.0f, v = ecg12_sample(b, lead, t);
        if (v > best) {
            best = v;
            at = t;
        }
    }
    return at;
}

/* A normal heart: the biggest R in II, aVR all negative, V1's deep S, the
 * R growing across the chest, a P wave before each QRS. */
static void test_normal(void)
{
    ecg12_beat b = {.qt = 0.38f};
    float lo = 0.0f, hi = 0.0f;
    span(&b, LEAD_II, 0.18f, 0.3f, &lo, &hi);
    CHECK(hi > 0.9f);
    span(&b, LEAD_AVR, 0.18f, 0.3f, &lo, &hi);
    CHECK(lo < -0.6f && hi < 0.15f);
    span(&b, LEAD_V1, 0.18f, 0.3f, &lo, &hi);
    CHECK(lo < -0.8f);
    float r1 = 0.0f, r5 = 0.0f;
    span(&b, LEAD_V1, 0.18f, 0.3f, &lo, &r1);
    span(&b, LEAD_V5, 0.18f, 0.3f, &lo, &r5);
    CHECK(r5 > 3.0f * r1);
    span(&b, LEAD_II, 0.03f, 0.11f, &lo, &hi);
    CHECK(hi > 0.12f);
    b.no_p = 1;
    span(&b, LEAD_II, 0.03f, 0.11f, &lo, &hi);
    CHECK(hi < 0.02f);
    CHECK(!strcmp(ecg12_lead_name(LEAD_AVR), "aVR") && !strcmp(ecg12_lead_name(LEAD_V4), "V4"));
    CHECK(ecg12_lead_name(-1)[0] == '\0' && ecg12_lead_name(LEAD_COUNT)[0] == '\0');
    CHECK(ecg12_sample(&b, LEAD_COUNT, 0.2f) == 0.0f && ecg12_sample(&b, -1, 0.2f) == 0.0f);
}

/* What disease adds: the ST offset from the J point on (and not before
 * the QRS), a deep Q and a shrunken R over dead wall, a T turned over,
 * a wide QRS whose peak comes late. */
static void test_changes(void)
{
    ecg12_beat a = {.qt = 0.38f}, b = a;
    b.st[LEAD_III] = 0.25f;
    CHECK(fabsf(ecg12_sample(&b, LEAD_III, 0.1f) - ecg12_sample(&a, LEAD_III, 0.1f)) < 1e-4f);
    CHECK(fabsf(ecg12_sample(&b, LEAD_III, 0.33f) - ecg12_sample(&a, LEAD_III, 0.33f) - 0.25f) < 0.02f);
    b = a;
    b.q[LEAD_II] = 1.0f;
    float lo0 = 0.0f, hi0 = 0.0f, lo1 = 0.0f, hi1 = 0.0f;
    span(&a, LEAD_II, 0.19f, 0.225f, &lo0, &hi0);
    span(&b, LEAD_II, 0.19f, 0.225f, &lo1, &hi1);
    CHECK(lo1 < lo0 - 0.3f);
    span(&a, LEAD_II, 0.2f, 0.3f, &lo0, &hi0);
    span(&b, LEAD_II, 0.2f, 0.3f, &lo1, &hi1);
    CHECK(hi1 < 0.5f * hi0);
    b = a;
    b.t_inv[LEAD_V3] = 1.0f;
    const float tt = 0.2f + 0.38f - 0.08f;
    CHECK(ecg12_sample(&a, LEAD_V3, tt) > 0.3f && ecg12_sample(&b, LEAD_V3, tt) < -0.3f);
    b = a;
    b.wide = 1;
    CHECK(peak_t(&b, LEAD_V5, 0.18f, 0.3f) > peak_t(&a, LEAD_V5, 0.18f, 0.3f) + 0.015f);
}

static int reads(const ecg12_beat *b, int ok, const char *what)
{
    char buf[96] = {0};
    ecg12_reading(b, ok, buf, sizeof buf);
    return strstr(buf, what) != NULL;
}

/* The machine names the wall of an acute infarct from its ST, an old one
 * from its Q waves, and otherwise a wide beat, ischaemia or a normal
 * trace. */
static void test_reading(void)
{
    ecg12_beat b = {.qt = 0.38f};
    CHECK(reads(&b, 1, "Normal ECG") && reads(&b, 0, "No organised beats"));
    infarct_st(MI_RCA, 0.25f, b.st);
    CHECK(reads(&b, 1, "inferior: ACUTE MI") && !reads(&b, 1, "anterior"));
    infarct_st(MI_LAD, 0.25f, b.st);
    CHECK(reads(&b, 1, "anterior") && reads(&b, 1, "ACUTE MI"));
    infarct_st(MI_LCX, 0.25f, b.st);
    CHECK(reads(&b, 1, "lateral: ACUTE MI"));
    infarct_st(MI_RCA, 0.05f, b.st); /* too small to call */
    CHECK(reads(&b, 1, "Normal ECG"));
    memset(b.st, 0, sizeof b.st);
    b.q[LEAD_II] = b.q[LEAD_III] = 0.6f;
    CHECK(reads(&b, 1, "Q waves, inferior: old infarct"));
    memset(b.q, 0, sizeof b.q);
    b.wide = 1;
    CHECK(reads(&b, 1, "Wide QRS"));
    b.wide = 0;
    for (int l = 0; l < LEAD_COUNT; l++) b.st[l] = -0.1f;
    CHECK(reads(&b, 1, "ST depression"));
    char tiny[1] = {'x'};
    ecg12_reading(&b, 1, tiny, 0); /* no room: nothing written */
    CHECK(tiny[0] == 'x');
}

/* The body's printed beat: none in VF; an RCA attack's ST in II, III and
 * aVF, its Q waves as the wall dies, its T turning over once the artery
 * has opened; a beat from the ventricles printed wide. */
static void test_body(void)
{
    health_env e = calm_env();
    health *h = new_body(71);
    ecg12_beat b = {0};
    CHECK(health_ecg12(h, &b) == 1);
    CHECK(reads(&b, 1, "Normal ECG") && b.qt > 0.25f && b.qt < 0.6f && !b.wide && !b.no_p);
    health_heart_attack(h, MI_RCA);
    h->mi_min = 120.0f;
    h->mi_dead = 0.55f;
    live(h, &e, 1.0);
    CHECK(health_ecg12(h, &b) == 1 && reads(&b, 1, "inferior: ACUTE MI"));
    CHECK(b.q[LEAD_III] > 0.5f && b.q[LEAD_II] > 0.4f && b.q[LEAD_V2] == 0.0f && b.t_inv[LEAD_III] == 0.0f);
    h->mi_open = 1;
    h->mi_open_min = 400.0f;
    CHECK(health_ecg12(h, &b) == 1 && b.t_inv[LEAD_III] > 0.9f && reads(&b, 1, "Q waves, inferior"));
    h->rhythm = RHYTHM_VT;
    CHECK(health_ecg12(h, &b) == 1 && b.wide && b.no_p);
    health_arrest(h, RHYTHM_VF);
    CHECK(health_ecg12(h, &b) == 0 && b.st[LEAD_II] == 0.0f);
    mem_free(h);
}

/* Troponin follows heart muscle lost: none at first, rising from about an
 * hour, a healthy body's level stays under the normal limit. */
static void test_troponin(void)
{
    health_env e = calm_env();
    health *h = new_body(72);
    live(h, &e, 600.0);
    CHECK(h->troponin < 14.0f);
    h->organ[ORG_HEART] -= 0.05f;
    live(h, &e, 1800.0);
    const float half = h->troponin;
    live(h, &e, 5400.0);
    CHECK(half < 30.0f && h->troponin > 40.0f && h->troponin > 3.0f * half);
    CHECK(h->trop_cells + h->trop_lymph > 0.02f);
    mem_free(h);
}

/* The panel's key prints only from a worn vest whose knob is on, keeps
 * the printed beat, and puts it away again; turning the knob off does
 * too. */
static void test_printout(void)
{
    health *h = new_body(73);
    hud_state s;
    memset(&s, 0, sizeof s);
    s.ecg12_req = 1;
    hud_update(&s, h, 0.1f);
    CHECK(!s.ecg12 && strstr(s.msg, "G puts it on") && s.ecg12_req == 0);
    health_vest_wear(h);
    health_defib_knob(h, DEFIB_KNOB_OFF, 0.0f);
    s.ecg12_req = 1;
    hud_update(&s, h, 0.1f);
    CHECK(!s.ecg12 && strstr(s.msg, "knob on"));
    health_defib_knob(h, DEFIB_KNOB_MONITOR, 0.0f);
    h->troponin = 321.0f;
    s.ecg12_req = 1;
    hud_update(&s, h, 0.1f);
    CHECK(s.ecg12 && s.ecg12_ok && s.ecg12_trop == 321.0f && strstr(s.msg, "printed"));
    h->troponin = 999.0f;
    hud_update(&s, h, 0.1f);
    CHECK(s.ecg12 && s.ecg12_trop == 321.0f); /* paper doesn't change */
    s.ecg12_req = 1;
    hud_update(&s, h, 0.1f);
    CHECK(!s.ecg12);
    s.ecg12_req = 1;
    hud_update(&s, h, 0.1f);
    CHECK(s.ecg12);
    health_defib_knob(h, DEFIB_KNOB_OFF, 0.0f);
    hud_update(&s, h, 0.1f);
    CHECK(!s.ecg12);
    mem_free(h);
}

/* Each lead's normal QRS points the way the heart's axis (about +60°)
 * projects on it: up in I, II, aVF and V4-V6, down in aVR and V1; a
 * normal T follows its QRS. */
static void test_axis(void)
{
    static const int UP[] = {LEAD_I, LEAD_II, LEAD_AVF, LEAD_V4, LEAD_V5, LEAD_V6};
    static const int DOWN[] = {LEAD_AVR, LEAD_V1};
    ecg12_beat b = {.qt = 0.38f};
    const float tt = 0.2f + 0.38f - 0.08f;
    float lo = 0.0f, hi = 0.0f;
    for (size_t i = 0; i < sizeof UP / sizeof UP[0]; i++) {
        span(&b, UP[i], 0.18f, 0.3f, &lo, &hi);
        CHECK(hi > -lo && hi > 0.3f);
        CHECK(ecg12_sample(&b, UP[i], tt) > 0.05f);
    }
    for (size_t i = 0; i < sizeof DOWN / sizeof DOWN[0]; i++) {
        span(&b, DOWN[i], 0.18f, 0.3f, &lo, &hi);
        CHECK(-lo > hi);
    }
    CHECK(ecg12_sample(&b, LEAD_AVR, tt) < 0.0f);
    /* The baseline before the P wave and after the T wave is flat. */
    for (int l = 0; l < LEAD_COUNT; l++) {
        CHECK(fabsf(ecg12_sample(&b, l, 0.0f)) < 0.01f);
        CHECK(fabsf(ecg12_sample(&b, l, ECG12_BEAT_S - 0.01f)) < 0.01f);
    }
    /* A shorter QT brings the T wave in sooner. */
    ecg12_beat s = b;
    s.qt = 0.28f;
    CHECK(peak_t(&s, LEAD_V4, 0.3f, 0.7f) < peak_t(&b, LEAD_V4, 0.3f, 0.7f) - 0.05f);
}

/* A wide beat's T points against its QRS. */
static void test_wide_t(void)
{
    ecg12_beat b = {.qt = 0.38f, .wide = 1};
    float lo = 0.0f, hi = 0.0f;
    span(&b, LEAD_V5, 0.18f, 0.32f, &lo, &hi);
    CHECK(hi > -lo);
    span(&b, LEAD_V5, 0.4f, 0.62f, &lo, &hi);
    CHECK(-lo > hi);
}

/* A heart starved everywhere (no clot) lowers ST in most leads and lifts
 * aVR, which the machine reads as ischaemia, not an infarct. */
static void test_diffuse(void)
{
    health *h = new_body(74);
    ecg12_beat b = {0};
    h->ischemia = 2.5f;
    CHECK(health_ecg12(h, &b) == 1);
    CHECK(b.st[LEAD_AVR] > 0.1f && b.st[LEAD_V5] < -0.1f && b.st[LEAD_II] < -0.1f);
    CHECK(reads(&b, 1, "ST depression") && !reads(&b, 1, "ACUTE"));
    /* No P wave in atrial fibrillation; a narrow QRS still. */
    h->ischemia = 0.0f;
    h->rhythm = RHYTHM_AF;
    CHECK(health_ecg12(h, &b) == 1 && b.no_p && !b.wide);
    /* A paced beat is wide. */
    h->rhythm = RHYTHM_SINUS;
    h->cond.paced = 1;
    CHECK(health_ecg12(h, &b) == 1 && b.wide && !b.no_p);
    h->cond.paced = 0;
    h->dead = 1;
    CHECK(health_ecg12(h, &b) == 0);
    mem_free(h);
}

/* Troponin in the blood clears over days once the damage stops, and it
 * travels with the body to other players. */
static void test_trop_clears(void)
{
    health *h = new_body(75), *g = new_body(76);
    health_env e = calm_env();
    h->troponin = 1000.0f;
    h->trop_injury = h->scar + (1.0f - h->organ[ORG_HEART]);
    live(h, &e, 600.0);
    CHECK(h->troponin < 1000.0f && h->troponin > 900.0f);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(h, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0 && g->troponin == h->troponin);
    mem_free(buf);
    mem_free(h);
    mem_free(g);
}

/* Two bodies with the same seed print the same troponin to the bit. */
static void test_trop_replay(void)
{
    health_env e = calm_env();
    health *a = new_body(77), *b = new_body(77);
    health_heart_attack(a, MI_LAD);
    health_heart_attack(b, MI_LAD);
    a->mi_min = b->mi_min = 60.0f;
    live(a, &e, 300.0);
    live(b, &e, 300.0);
    CHECK(a->troponin > 0.0f && a->troponin == b->troponin && a->trop_lymph == b->trop_lymph);
    mem_free(a);
    mem_free(b);
}

void test_ecg12_all(void)
{
    TEST_PART(test_normal);
    TEST_PART(test_changes);
    TEST_PART(test_reading);
    TEST_PART(test_body);
    TEST_PART(test_troponin);
    TEST_PART(test_printout);
    TEST_PART(test_axis);
    TEST_PART(test_wide_t);
    TEST_PART(test_diffuse);
    TEST_PART(test_trop_clears);
    TEST_PART(test_trop_replay);
}

/* Long QT and torsades de pointes (health.c, ecg12.c): potassium and
 * magnesium lost to diarrhoea and drink and won back from food, the QT
 * they stretch, the twisting pulseless VT a long QT starts, its course,
 * and the magnesium that ends it and keeps it away. */
#include "health.h"
#include "hud.h"
#include "inventory.h"
#include "item.h"
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

static int treat(health *h, inventory *inv, int what, char *msg, size_t n)
{
    return health_treat(h, inv, BP_CHEST, what, 0, msg, n);
}

static int heart_says(const health *h, const char *what)
{
    char buf[64] = {0};
    health_organ_status(h, ORG_HEART, buf, sizeof buf);
    return strstr(buf, what) != NULL;
}

static int alerted(const health *h, const char *what)
{
    hud_state hs;
    memset(&hs, 0, sizeof hs);
    hud_update(&hs, h, 0.1f);
    int said = 0;
    for (int i = 0; i < hs.alert_count; i++) said |= strstr(hs.alerts[i].text, what) != NULL;
    return said;
}

/* A body with a long QT, torsades due within a couple of minutes. */
static health *long_qt(uint32_t seed)
{
    health *h = new_body(seed);
    health_injure(h, health_debug_find("long-qt"), -1);
    return h;
}

/* Diarrhoea wastes potassium and magnesium over game hours; a meal wins
 * them back; an injection's extra magnesium is cleared. */
static void test_salts(void)
{
    health_env e = calm_env();
    health *h = new_body(141);
    const double game_h = 3600.0 / HEALTH_CLOCK;
    CHECK(fabsf(h->potassium - 4.2f) < 1e-6f && fabsf(h->magnesium - 0.85f) < 1e-6f);
    h->gut_upset = 12.0f;
    live(h, &e, 10.0 * game_h);
    CHECK(h->potassium < 3.9f && h->magnesium < 0.8f);
    const float k_low = h->potassium, mg_low = h->magnesium;
    h->gut_upset = 0.0f;
    for (int meal = 0; meal < 6; meal++) {
        h->stomach_kcal = 400.0f;
        live(h, &e, game_h);
    }
    CHECK(h->potassium > k_low + 0.1f && h->magnesium > mg_low);
    mem_free(h);
    /* Drink wastes magnesium through the kidneys. */
    health *a = new_body(142), *b = new_body(142);
    b->bac = 2.0f;
    live(a, &e, 2.0 * game_h);
    live(b, &e, 2.0 * game_h);
    CHECK(b->magnesium < a->magnesium);
    mem_free(a);
    mem_free(b);
}

/* The QT: normal at normal salts, past half a second when both are low,
 * which the heart's status and the twelve-lead read. */
static void test_qt(void)
{
    health_env e = calm_env();
    health *a = new_body(143), *b = new_body(143);
    live(a, &e, 20.0);
    live(b, &e, 20.0);
    b->potassium = 2.5f;
    b->magnesium = 0.35f;
    b->tdp_due = 50.0f; /* keep this one from twisting */
    live(a, &e, 30.0);
    live(b, &e, 30.0);
    CHECK(health_qtc(a) > 0.36f && health_qtc(a) < 0.44f && health_qtc(b) > 0.5f);
    CHECK(b->cond.apd > a->cond.apd + 0.08f);
    CHECK(heart_says(b, "long QT") && !heart_says(a, "long QT"));
    ecg12_beat beat = {0};
    char buf[96] = {0};
    CHECK(health_ecg12(b, &beat) == 1 && beat.qtc > 0.5f);
    ecg12_reading(&beat, 1, buf, sizeof buf);
    CHECK(strstr(buf, "Long QT") != NULL);
    CHECK(health_ecg12(a, &beat) == 1);
    ecg12_reading(&beat, 1, buf, sizeof buf);
    CHECK(strstr(buf, "Long QT") == NULL);
    mem_free(a);
    mem_free(b);
}

/* A long QT twists into torsades: pulseless, shockable, named on the
 * panel and the HUD; its complexes flip about the baseline. */
static void test_onset(void)
{
    health_env e = calm_env();
    health *h = long_qt(144);
    int t = 0;
    for (; t < 240 && !h->tdp; t++) live(h, &e, 1.0);
    CHECK(h->tdp && h->rhythm == RHYTHM_PVT && t > 5);
    CHECK(!health_rhythm_perfusing(h->rhythm) && health_rhythm_shockable(h->rhythm));
    CHECK(heart_says(h, "TORSADES") && alerted(h, "Torsades"));
    live(h, &e, 0.5);
    if (h->tdp) {
        float hi = 0.0f, lo = 0.0f;
        for (int i = 0; i < HEALTH_WAVE_LEN; i++) {
            hi = fmaxf(hi, h->ecg[i]);
            lo = fminf(lo, h->ecg[i]);
        }
        CHECK(hi > 0.5f && lo < -0.5f);
    }
    mem_free(h);
}

/* Magnesium steadies a long QT: the vial is used, and with a fresh
 * threshold and the salts still low no torsades comes for two minutes.
 * A body in torsades can't inject itself; given by someone else,
 * magnesium ends it within seconds. */
static void test_magnesium(void)
{
    health_env e = calm_env();
    health *h = long_qt(145);
    h->tdp_due = 50.0f;
    live(h, &e, 5.0);
    inventory inv = {0};
    inv_init(&inv);
    char msg[128] = {0};
    CHECK(!treat(h, &inv, TREAT_MAGNESIUM, msg, sizeof msg) && strstr(msg, "No magnesium"));
    inv_add(&inv, I_MAGNESIUM, 1);
    CHECK(treat(h, &inv, TREAT_MAGNESIUM, msg, sizeof msg) && strstr(msg, "steadies") && !inv_count(&inv, I_MAGNESIUM));
    CHECK(h->magnesium > 1.0f && h->mg_given > 7.0f);
    h->potassium = 2.5f;
    h->tdp_risk = 0.0f;
    h->tdp_due = 0.02f;
    live(h, &e, 120.0);
    CHECK(!h->tdp && h->tdp_risk < 0.02f && health_qtc(h) > 0.48f);
    mem_free(h);

    health *t = long_qt(148);
    for (int i = 0; i < 240 && !t->tdp; i++) live(t, &e, 1.0);
    CHECK(t->tdp);
    inv_add(&inv, I_MAGNESIUM, 1);
    CHECK(!treat(t, &inv, TREAT_MAGNESIUM, msg, sizeof msg) && inv_count(&inv, I_MAGNESIUM) == 1);
    t->mg_given = 8.0f; /* a rescuer's injection */
    live(t, &e, 20.0);
    CHECK(!t->tdp && health_rhythm_perfusing(t->rhythm));
    mem_free(t);
}

/* Left alone, torsades ends by itself (often) or decays into VF; it never
 * lasts long. */
static void test_course(void)
{
    health_env e = calm_env();
    int stopped = 0, vf = 0;
    for (uint32_t s = 0; s < 4; s++) {
        health *h = long_qt(150u + s);
        for (int t = 0; t < 240 && !h->tdp; t++) live(h, &e, 1.0);
        CHECK(h->tdp);
        live(h, &e, 90.0);
        CHECK(!h->tdp);
        stopped += health_rhythm_perfusing(h->rhythm);
        vf += h->rhythm == RHYTHM_VF;
        mem_free(h);
    }
    CHECK(stopped + vf == 4 && stopped >= 2);
}

/* Over the wire and alike to the bit. */
static void test_replay(void)
{
    health_env e = calm_env();
    health *a = long_qt(146), *b = long_qt(146), *g = new_body(147);
    live(a, &e, 150.0);
    live(b, &e, 150.0);
    CHECK(a->rhythm == b->rhythm && a->tdp == b->tdp && a->tdp_risk == b->tdp_risk && a->hr == b->hr);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0);
    CHECK(g->magnesium == a->magnesium && g->tdp == a->tdp && g->tdp_due == a->tdp_due);
    mem_free(buf);
    mem_free(a);
    mem_free(b);
    mem_free(g);
}

void test_torsades_all(void)
{
    TEST_PART(test_salts);
    TEST_PART(test_qt);
    TEST_PART(test_onset);
    TEST_PART(test_magnesium);
    TEST_PART(test_course);
    TEST_PART(test_replay);
}

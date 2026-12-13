/* Venous thromboembolism (vte.c, health.c, circulation.c): how often a
 * leg's deep veins clot and throw pieces, what a clot in the lungs does
 * to the right heart, the breathing and the ECG, its signs, and how the
 * body clears it. Week-long risks are checked from the rates, not by
 * living weeks. */
#include "hud.h"
#include "mem.h"
#include "test_util.h"
#include "vte.h"

#include <math.h>
#include <string.h>

static int says(const health *h, int part, const char *what)
{
    char buf[256] = {0};
    health_part_status(h, part, buf, sizeof buf);
    return strstr(buf, what) != NULL;
}

static int lungs_say(const health *h, const char *what)
{
    char buf[64] = {0};
    health_organ_status(h, ORG_LUNGS, buf, sizeof buf);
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

/* Chance of a clot within a week of game hours at a steady cause. */
static float week_risk(float cause) { return 1.0f - expf(-vte_onset_rate(cause, 1.0f) * 168.0f); }

/* About half of broken legs clot within a week; a week in bed alone,
 * fewer; someone walking about with water to drink, none. A body that
 * clots faster clots sooner. */
static void test_rates(void)
{
    const float broken = week_risk(vte_cause(1, 0.0f, 0.0f));
    const float bed = week_risk(vte_cause(0, 168.0f, 0.0f));
    CHECK(broken > 0.35f && broken < 0.65f);
    CHECK(bed > 0.08f && bed < 0.3f);
    CHECK(vte_cause(0, 6.0f, 0.0f) == 0.0f && vte_onset_rate(0.0f, 1.3f) == 0.0f);
    CHECK(vte_cause(0, 0.0f, 0.1f) > vte_cause(0, 0.0f, 0.04f) && vte_cause(0, 0.0f, 0.02f) == 0.0f);
    CHECK(vte_onset_rate(1.0f, 1.35f) > vte_onset_rate(1.0f, 0.75f));
    /* A clot fills the vein over a day or two while the cause lasts. */
    float dvt = 0.05f;
    for (int g = 0; g < 48; g++) dvt += vte_grow_rate(dvt, 1.0f);
    CHECK(dvt > 0.6f && dvt < 1.0f && vte_grow_rate(0.5f, 0.0f) == 0.0f);
    /* Walking throws pieces off more often; an empty vein throws none. */
    CHECK(vte_throw_rate(0.8f, 1) > 2.5f * vte_throw_rate(0.8f, 0) && vte_throw_rate(0.0f, 1) == 0.0f);
}

/* Most pieces are small; one that blocks more than half the lungs is
 * rare, about one throw in ten from a full clot. */
static void test_pieces(void)
{
    int small = 0, massive = 0;
    const int n = 1000;
    for (int i = 0; i < n; i++) {
        const float piece = vte_piece(((float)i + 0.5f) / (float)n);
        CHECK(piece >= 0.1f && piece <= 0.9f);
        small += VTE_LUNG_SHARE * piece < 0.3f;
        massive += VTE_LUNG_SHARE * piece > 0.5f;
    }
    CHECK(small > n / 2 && massive > n / 20 && massive < n / 5);
}

/* A clot across half the lungs: the pulmonary pressure climbs, breathing
 * speeds up, oxygen falls and the CO2 breathed out drops (the blocked
 * part is breathed for nothing), but the right ventricle copes. */
static void test_submassive(void)
{
    health_env e = calm_env();
    health *a = new_body(81), *b = new_body(81);
    live(a, &e, 30.0);
    live(b, &e, 30.0);
    b->pe = 0.5f;
    live(a, &e, 240.0);
    live(b, &e, 240.0);
    CHECK(b->pa_peak > a->pa_peak + 5.0f && b->rv_isch < 0.1f);
    CHECK(b->rr > a->rr + 6.0f && b->sao2 < a->sao2 - 0.02f && b->etco2 < 0.7f * a->etco2);
    CHECK(b->sbp > 100.0f && health_rhythm_perfusing(b->rhythm));
    CHECK(lungs_say(b, "CLOT (embolism)") && b->part[BP_CHEST].pain > 2.0f && !alerted(a, "Clot in the lungs"));
    CHECK(alerted(b, "Clot in the lungs"));
    ecg12_beat beat = {0};
    CHECK(health_ecg12(b, &beat) == 1 && beat.rv_strain > 0.0f);
    b->pe = 0.2f;
    CHECK(lungs_say(b, "clot (embolism)") && !alerted(b, "Clot in the lungs"));
    mem_free(a);
    mem_free(b);
}

/* A massive clot: the right ventricle can't push against it, starves and
 * fails; the pressure falls, the neck veins fill, the heart races, and
 * the ECG shows the strain. */
static void test_massive(void)
{
    health_env e = calm_env();
    health *h = new_body(82);
    live(h, &e, 30.0);
    const float hr0 = h->hr;
    health_injure(h, health_debug_find("pe"), -1);
    live(h, &e, 600.0);
    CHECK(h->rv_isch > 0.5f && h->sbp < 105.0f && h->hr > hr0 + 10.0f && h->cv.p_ra_mean > 3.0f);
    CHECK(lungs_say(h, "CLOT") && says(h, BP_CHEST, "neck veins full"));
    ecg12_beat b = {0};
    char buf[96] = {0};
    CHECK(health_ecg12(h, &b) == 1 && b.rv_strain > 0.5f && b.t_inv[LEAD_V1] > 0.5f && b.t_inv[LEAD_III] > 0.5f);
    ecg12_reading(&b, 1, buf, sizeof buf);
    CHECK(strstr(buf, "S1 Q3 T3") != NULL);
    mem_free(h);
}

/* The strain pattern as printed: a deep S in I, a Q in III, a taller R in
 * V1; the reading gives way to an infarct's ST elevation. */
static void test_strain_ecg(void)
{
    ecg12_beat a = {.qt = 0.38f}, b = a;
    b.rv_strain = 1.0f;
    const float s_t = 0.2f + 0.058f, q_t = 0.2f + 0.012f, r_t = 0.2f + 0.035f;
    CHECK(ecg12_sample(&b, LEAD_I, s_t) < ecg12_sample(&a, LEAD_I, s_t) - 0.3f);
    CHECK(ecg12_sample(&b, LEAD_III, q_t) < ecg12_sample(&a, LEAD_III, q_t) - 0.1f);
    CHECK(ecg12_sample(&b, LEAD_V1, r_t) > ecg12_sample(&a, LEAD_V1, r_t) + 0.2f);
    CHECK(fabsf(ecg12_sample(&b, LEAD_V5, r_t) - ecg12_sample(&a, LEAD_V5, r_t)) < 1e-6f);
    char buf[96] = {0};
    ecg12_reading(&b, 1, buf, sizeof buf);
    CHECK(strstr(buf, "right heart strain") != NULL);
    infarct_st(MI_RCA, 0.25f, b.st);
    ecg12_reading(&b, 1, buf, sizeof buf);
    CHECK(strstr(buf, "ACUTE MI") != NULL);
}

/* A clot in a leg: the calf swells and aches; while the leg stays broken
 * the clot keeps growing; the body dissolves a clot in the lungs over
 * days, and one left without a cause more slowly. */
static void test_course(void)
{
    health_env e = calm_env();
    health *h = new_body(83);
    health_injure(h, health_debug_find("dvt"), -1);
    CHECK(says(h, BP_LLEG, "calf swollen") || h->dvt > 0.3f);
    live(h, &e, 5.0);
    CHECK(says(h, BP_LLEG, "calf swollen") && !says(h, BP_RLEG, "calf swollen") && h->part[BP_LLEG].pain > 0.5f);
    h->pe = 0.4f;
    const float dvt0 = h->dvt, pe0 = h->pe;
    const double game_h = 3600.0 / HEALTH_CLOCK;
    live(h, &e, 6.0 * game_h);
    /* Lying in a test world isn't walking, but six hours aren't yet a
     * cause: the clot shrinks (or threw a piece), the lungs' clears. */
    CHECK(h->dvt < dvt0 && h->pe < pe0 * expf(-6.0f / VTE_PE_CLEAR_H) + 0.01f && h->pe > 0.3f);
    mem_free(h);
}

/* The legs' pump: idle hours build up without walking and drain away
 * four times as fast with it. */
static void test_still(void)
{
    health_env e = calm_env();
    health *h = new_body(84);
    const double game_h = 3600.0 / HEALTH_CLOCK;
    live(h, &e, 2.0 * game_h);
    CHECK(fabsf(h->still_h - 2.0f) < 0.05f);
    e.speed = 1.4;
    live(h, &e, 0.25 * game_h);
    CHECK(fabsf(h->still_h - 1.0f) < 0.05f);
    mem_free(h);
}

/* The circuit alone: blocking the lungs' arteries raises the pressure the
 * right ventricle pushes against, gently at first and steeply past half. */
static void test_circuit(void)
{
    float pa[4] = {0};
    const float block[4] = {0.0f, 0.3f, 0.6f, 0.85f};
    for (int k = 0; k < 4; k++) {
        health_env e = calm_env();
        health *h = new_body(85);
        h->pe = block[k];
        live(h, &e, 60.0);
        pa[k] = h->pa_peak;
        mem_free(h);
    }
    CHECK(pa[1] - pa[0] < pa[2] - pa[1] && pa[2] - pa[1] < pa[3] - pa[2]);
    CHECK(pa[0] < 20.0f && pa[3] > 40.0f);
}

/* Troponin from a starved right ventricle, the fields over the wire, and
 * two bodies alike to the bit. */
static void test_replay(void)
{
    health_env e = calm_env();
    health *a = new_body(86), *b = new_body(86), *g = new_body(87);
    a->pe = b->pe = 0.85f;
    a->dvt = b->dvt = 0.5f;
    a->dvt_leg = b->dvt_leg = BP_RLEG;
    live(a, &e, 900.0);
    live(b, &e, 900.0);
    CHECK(a->rv_isch > 0.5f && a->trop_cells + a->trop_lymph > 0.01f);
    CHECK(a->pe == b->pe && a->rv_isch == b->rv_isch && a->sbp == b->sbp && a->dvt == b->dvt);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0);
    CHECK(g->pe == a->pe && g->dvt == a->dvt && g->dvt_leg == BP_RLEG && g->rv_isch == a->rv_isch);
    mem_free(buf);
    mem_free(a);
    mem_free(b);
    mem_free(g);
}

/* A clot starts when its hazard, summed over game hours, passes the
 * body's threshold: a broken leg's sum grows, a walking body's doesn't,
 * the body's random stream is untouched until the clot starts, and a
 * body saved before thresholds existed draws one. */
static void test_onset(void)
{
    health_env e = calm_env();
    health *a = new_body(88), *b = new_body(88);
    CHECK(a->vte_due > 0.0f && a->vte_due < 20.0f && a->vte_due == b->vte_due);
    health *other = new_body(89);
    CHECK(other->vte_due != a->vte_due);
    mem_free(other);
    const double game_h = 3600.0 / HEALTH_CLOCK;
    a->part[BP_RLEG].fracture = FX_CLOSED;
    b->part[BP_RLEG].fracture = FX_CLOSED;
    b->vte_due = 1e-3f;
    /* Long idle legs only add to the sum: no draws until a clot starts. */
    health *idle = new_body(95), *twin = new_body(95);
    idle->still_h = 100.0f;
    live(idle, &e, 600.0);
    live(twin, &e, 600.0);
    CHECK(idle->vte_risk > 0.0f && twin->vte_risk == 0.0f && idle->rng == twin->rng);
    mem_free(idle);
    mem_free(twin);
    live(a, &e, game_h);
    live(b, &e, game_h);
    CHECK(a->vte_risk > 0.002f && a->vte_risk < 0.01f && a->dvt == 0.0f);
    CHECK(b->dvt > 0.0f && b->dvt_leg == BP_RLEG && b->vte_risk < a->vte_risk && b->vte_due > 1e-3f);
    /* Walking with sound legs and water: nothing builds up. */
    health *w = new_body(90);
    e.speed = 1.4;
    live(w, &e, game_h);
    CHECK(w->vte_risk == 0.0f && w->dvt == 0.0f);
    mem_free(w);
    /* An old save: no threshold yet. */
    a->vte_due = 0.0f;
    e.speed = 0.0;
    live(a, &e, 1.0);
    CHECK(a->vte_due > 0.0f);
    mem_free(a);
    mem_free(b);
}

void test_vte_all(void)
{
    TEST_PART(test_rates);
    TEST_PART(test_pieces);
    TEST_PART(test_submassive);
    TEST_PART(test_massive);
    TEST_PART(test_strain_ecg);
    TEST_PART(test_course);
    TEST_PART(test_still);
    TEST_PART(test_circuit);
    TEST_PART(test_replay);
    TEST_PART(test_onset);
}

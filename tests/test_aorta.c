/* Aortic dissection (aorta.c, health.c): how often a crisis tears the
 * aorta, how often a torn one bursts, the tearing pain, the two arms'
 * different pressures, the starved beds of a type B, and where a burst
 * goes. Day-long risks are checked from the rates. */
#include "hud.h"
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

static int says(const health *h, int part, const char *what)
{
    char buf[256] = {0};
    health_part_status(h, part, buf, sizeof buf);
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

/* Chance of a burst within some hours at a steady pressure. */
static float burst_by(int type, float sbp, float hours)
{
    return 1.0f - expf(-aorta_burst_rate(type, sbp, 0.0f) * hours * 3600.0f);
}

/* Untreated, a fifth to a quarter of type A dissections burst within a
 * day and over a third within two; type B far fewer. High pressure drives
 * it, low pressure spares it, and a wall that has scarred for two days
 * holds better. Only a crisis tears a healthy aorta. */
static void test_rates(void)
{
    const float day = burst_by(AD_TYPE_A, 130.0f, 24.0f), two = burst_by(AD_TYPE_A, 130.0f, 48.0f);
    CHECK(day > 0.15f && day < 0.3f && two > 0.3f && two < 0.5f);
    CHECK(burst_by(AD_TYPE_B, 130.0f, 48.0f) < 0.4f * two);
    CHECK(aorta_burst_rate(AD_TYPE_A, 90.0f, 0.0f) < 0.4f * aorta_burst_rate(AD_TYPE_A, 150.0f, 0.0f));
    CHECK(aorta_burst_rate(AD_TYPE_A, 130.0f, 3000.0f) < 0.5f * aorta_burst_rate(AD_TYPE_A, 130.0f, 0.0f));
    CHECK(aorta_burst_rate(AD_NONE, 200.0f, 0.0f) == 0.0f && aorta_burst_rate(AD_COUNT, 200.0f, 0.0f) == 0.0f);
    CHECK(aorta_tear_rate(170.0f) == 0.0f);
    const float crisis = 1.0f - expf(-aorta_tear_rate(240.0f) * 600.0f);
    CHECK(crisis > 0.003f && crisis < 0.03f && aorta_tear_rate(260.0f) > aorta_tear_rate(220.0f));
    CHECK(aorta_spread_rate(170.0f) > aorta_spread_rate(110.0f) && aorta_spread_rate(80.0f) > 0.0f);
    CHECK(aorta_arm_factor(0.0f) == 1.0f && fabsf(aorta_arm_factor(1.0f) - 0.6f) < 1e-6f);
    CHECK(aorta_arm_factor(2.0f) == aorta_arm_factor(1.0f));
}

/* Type A: the tearing pain through to the back, the tear spreading, the
 * right arm's pulse weak and its pressure well below the left's. */
static void test_type_a(void)
{
    health_env e = calm_env();
    health *h = new_body(91);
    live(h, &e, 10.0);
    CHECK(!says(h, BP_CHEST, "tearing") && !says(h, BP_LARM, "BP"));
    health_injure(h, health_debug_find("dissection"), -1);
    CHECK(h->ad_type == AD_TYPE_A && h->ad_arm == BP_RARM && h->ad_extent > 0.2f);
    live(h, &e, 300.0);
    float rs = 0.0f, rd = 0.0f, ls = 0.0f, ld = 0.0f;
    health_arm_bp(h, BP_RARM, &rs, &rd);
    health_arm_bp(h, BP_LARM, &ls, &ld);
    CHECK(h->ad_extent > 0.6f && ls - rs > 20.0f && rd < ld && ls == h->sbp);
    CHECK(says(h, BP_CHEST, "tearing pain to back") && says(h, BP_RARM, "weak pulse") && says(h, BP_LARM, "BP") &&
          !says(h, BP_LARM, "weak"));
    CHECK(h->part[BP_CHEST].pain > 5.0f && alerted(h, "Torn aorta"));
    CHECK(fabsf(h->ad_min - 5.0f) < 0.1f);
    mem_free(h);
}

/* Type B: the flap narrows the kidneys' and the gut's arteries, so less
 * blood reaches them than in an untorn twin; the pain is lower down. */
static void test_type_b(void)
{
    health_env e = calm_env();
    health *a = new_body(92), *b = new_body(92);
    live(a, &e, 10.0);
    live(b, &e, 10.0);
    health_injure(b, health_debug_find("dissection-b"), -1);
    live(a, &e, 300.0);
    live(b, &e, 300.0);
    CHECK(b->ad_type == AD_TYPE_B && b->ad_arm == BP_LARM);
    CHECK(b->cv.q_bed[CB_RENAL] < 0.8f * a->cv.q_bed[CB_RENAL]);
    CHECK(b->cv.q_bed[CB_SPLANCH] < 0.95f * a->cv.q_bed[CB_SPLANCH]);
    CHECK(b->part[BP_ABDOMEN].pain > b->part[BP_CHEST].pain - 0.5f);
    /* A second tear can't start on a torn aorta. */
    health_injure(b, health_debug_find("dissection"), -1);
    CHECK(b->ad_type == AD_TYPE_B);
    mem_free(a);
    mem_free(b);
}

/* A burst type A goes into the sac around the heart (most often) or the
 * chest; it bursts only once. Into the sac, it fills it within a minute
 * and the pressure collapses. */
static void test_burst(void)
{
    int sac = 0, chest = 0;
    health *into_sac = NULL;
    for (uint32_t s = 0; s < 12; s++) {
        health *h = new_body(100u + s);
        health_injure(h, health_debug_find("dissection"), -1);
        health_aorta_burst(h);
        CHECK(h->ad_burst == 1);
        const float leak = h->peri_leak, bleed = h->part[BP_CHEST].internal;
        health_aorta_burst(h);
        CHECK(h->peri_leak == leak && h->part[BP_CHEST].internal == bleed);
        if (leak > 0.2f) {
            sac++;
            if (!into_sac) {
                into_sac = h;
                continue;
            }
        } else if (bleed > 1000.0f) chest++;
        mem_free(h);
    }
    CHECK(sac > chest && chest > 0 && into_sac);
    if (into_sac) {
        health_env e = calm_env();
        live(into_sac, &e, 50.0);
        CHECK(into_sac->cv.p_peri > 5.0f && into_sac->sbp < 90.0f);
        mem_free(into_sac);
    }
    /* An untorn aorta has nothing to burst. */
    health *h = new_body(120);
    health_aorta_burst(h);
    CHECK(!h->ad_burst && h->peri_leak == 0.0f);
    mem_free(h);
}

/* Over the wire and alike to the bit. */
static void test_replay(void)
{
    health_env e = calm_env();
    health *a = new_body(93), *b = new_body(93), *g = new_body(94);
    health_injure(a, health_debug_find("dissection"), -1);
    health_injure(b, health_debug_find("dissection"), -1);
    live(a, &e, 120.0);
    live(b, &e, 120.0);
    CHECK(a->ad_extent == b->ad_extent && a->sbp == b->sbp && a->ad_burst == b->ad_burst);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0);
    CHECK(g->ad_type == AD_TYPE_A && g->ad_arm == BP_RARM && g->ad_extent == a->ad_extent && g->ad_min == a->ad_min);
    mem_free(buf);
    mem_free(a);
    mem_free(b);
    mem_free(g);
}

/* A crisis's pressure sums toward the body's threshold and tears the
 * aorta when it passes; a calm body's sum stays at nothing. */
static void test_crisis(void)
{
    health_env e = calm_env();
    health *h = new_body(96), *calm = new_body(96);
    health_injure(h, health_debug_find("crisis"), -1);
    h->ad_due = 1e-5f;
    live(h, &e, 120.0);
    live(calm, &e, 120.0);
    CHECK(h->ad_type != AD_NONE && h->ad_risk < 1e-5f && h->ad_due > 1e-5f);
    CHECK(calm->ad_type == AD_NONE && calm->ad_risk == 0.0f);
    mem_free(h);
    mem_free(calm);
}

void test_aorta_all(void)
{
    TEST_PART(test_rates);
    TEST_PART(test_type_a);
    TEST_PART(test_type_b);
    TEST_PART(test_burst);
    TEST_PART(test_replay);
    TEST_PART(test_crisis);
}

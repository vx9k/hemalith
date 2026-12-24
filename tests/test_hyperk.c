/* Potassium on the strip (health.c) and heat stroke as a syndrome: the
 * ECG changes in the order the textbook gives them, and a body cooking in
 * hot air stops sweating, cooks its kidneys and liver, and breaks muscle
 * down into the same potassium. */
#include <math.h>
#include <string.h>

#include "chem.h"
#include "health.h"
#include "hud.h"
#include "mem.h"
#include "test_util.h"

/* One real second is HEALTH_CLOCK game seconds. */
#define GH(hours) ((double)(hours) * 3600.0 / HEALTH_CLOCK)

/* The strip as an eye reads it: the R wave, the tallest peak in the window
 * after it (the T), the tallest before it (the P), and how many samples the
 * complex stays above a fifth of the R (the QRS width). */
typedef struct {
    float r;
    float t;
    float p;
    float qrs_ms;
} strip;

static strip read_strip(const health *h)
{
    strip s = {0.0f, 0.0f, 0.0f, 0.0f};
    int ri = 0;
    for (int i = 0; i < HEALTH_WAVE_LEN; i++)
        if (h->ecg[i] > s.r) {
            s.r = h->ecg[i];
            ri = i;
        }
    if (s.r <= 0.0f) return s;
    for (int d = (int)(0.10 * HEALTH_WAVE_HZ); d < (int)(0.55 * HEALTH_WAVE_HZ); d++) {
        float v = h->ecg[(ri + d) % HEALTH_WAVE_LEN];
        if (v > s.t) s.t = v;
    }
    for (int d = (int)(0.08 * HEALTH_WAVE_HZ); d < (int)(0.22 * HEALTH_WAVE_HZ); d++) {
        float v = h->ecg[(ri - d + HEALTH_WAVE_LEN) % HEALTH_WAVE_LEN];
        if (v > s.p) s.p = v;
    }
    int w = 0;
    for (int d = -40; d <= 40; d++)
        if (h->ecg[(ri + d + HEALTH_WAVE_LEN) % HEALTH_WAVE_LEN] > 0.2f * s.r) w++;
    s.qrs_ms = 1000.0f * (float)w / (float)HEALTH_WAVE_HZ;
    return s;
}

/* Holds the potassium where it is put: the kidneys clear it, so without
 * this the number drifts back while the strip is being filled. */
static strip strip_at(float k)
{
    health_env e = calm_env();
    health *h = new_body(1);
    live(h, &e, 20.0);
    for (int i = 0; i < 8; i++) {
        h->potassium = k;
        live(h, &e, 1.0);
    }
    h->potassium = k;
    strip s = read_strip(h);
    mem_free(h);
    return s;
}

/* At a normal potassium nothing changes: every factor is exactly one, so
 * the strip is the one every other test in the suite reads. */
static void test_normal_strip_untouched(void)
{
    strip a = strip_at(4.2f);
    strip b = strip_at(4.5f); /* still under the threshold */
    CHECK(a.r > 0.5f);
    CHECK(fabsf(a.t - b.t) < 1e-3f);
    CHECK(fabsf(a.p - b.p) < 1e-3f);
    CHECK(fabsf(a.qrs_ms - b.qrs_ms) < 1e-3f);
}

/* The T wave peaks first: tall and narrow, before anything else moves. */
static void test_t_peaks_first(void)
{
    strip normal = strip_at(4.2f), mid = strip_at(6.5f), high = strip_at(8.5f);
    CHECK(mid.t > normal.t * 1.2f);
    CHECK(high.t > mid.t);
    /* It is the T that grew, not the whole strip. */
    CHECK(fabsf(mid.r - normal.r) < 0.1f);
    CHECK(mid.t / mid.r > 0.35f);
    CHECK(high.t / high.r > 0.6f);
    /* And at 6.5 the QRS has not widened yet: the order matters. */
    CHECK(mid.qrs_ms < normal.qrs_ms + 5.0f);
}

/* Then the atria go quiet and the P wave flattens out. */
static void test_p_wave_goes(void)
{
    strip normal = strip_at(4.2f), mid = strip_at(6.5f), high = strip_at(8.5f);
    CHECK(normal.p > 0.1f);
    CHECK(mid.p > 0.1f); /* not yet at 6.5 */
    CHECK(high.p < 0.5f * normal.p);
}

/* Then the ventricle conducts slowly and the QRS widens, until it and the
 * T are one wave: the sine wave before arrest. */
static void test_qrs_widens(void)
{
    strip normal = strip_at(4.2f), high = strip_at(8.5f), worst = strip_at(10.0f);
    CHECK(high.qrs_ms > normal.qrs_ms * 1.8f);
    CHECK(worst.qrs_ms > high.qrs_ms);
    CHECK(worst.qrs_ms > 90.0f);
}

/* A body in hot air stops sweating, and that is the turn: before it, the
 * sweat is what holds the core down; after it, nothing does. */
static void test_sweating_fails(void)
{
    health_env e = calm_env();
    e.air_temp = 44.0;
    e.contact_temp = 44.0;
    health *h = new_body(1);
    health_injure(h, health_debug_find("heat-stroke"), BP_HEAD);
    live(h, &e, GH(2.0));
    const float early = h->sweat_w;
    CHECK(early > 100.0f); /* still cooling itself */
    const float t_early = h->temp;

    for (int i = 0; i < 5; i++) live(h, &e, GH(2.0)); /* to ~12 game hours */
    CHECK(h->sweat_w < 0.5f * early);
    /* And with the sweat gone the core turns back upward. */
    for (int i = 0; i < 4; i++) live(h, &e, GH(2.0));
    CHECK(h->temp > t_early - 0.5f);
    CHECK(h->sweat_w < 10.0f);
    mem_free(h);
}

/* Heat stroke takes the kidneys and the liver together: it is the organ
 * failure, not the temperature, that finishes it. */
static void test_heat_cooks_the_organs(void)
{
    health_env e = calm_env();
    e.air_temp = 44.0;
    e.contact_temp = 44.0;
    health *h = new_body(1);
    health_injure(h, health_debug_find("heat-stroke"), BP_HEAD);
    for (int i = 0; i < 10; i++) {
        live(h, &e, GH(2.0));
        if (h->dead) break;
    }
    CHECK(h->organ[ORG_KIDNEYS] < 0.5f);
    CHECK(h->organ[ORG_LIVER] < 0.95f);
    /* The acid the dead kidneys no longer hold back. */
    CHECK(h->serum.bicarb < BICARB_NORMAL - 2.0f);
    mem_free(h);
}

/* Cooked muscle lets its potassium go through the same path a crush does,
 * so heat reaches the heart without any injury at all. */
static void test_heat_breaks_muscle_down(void)
{
    health_env e = calm_env();
    e.air_temp = 44.0;
    e.contact_temp = 44.0;
    health *h = new_body(1);
    const float k0 = h->potassium;
    health_injure(h, health_debug_find("heat-stroke"), BP_HEAD);
    for (int i = 0; i < 10; i++) {
        live(h, &e, GH(2.0));
        if (h->dead) break;
    }
    CHECK(h->potassium > k0 + 0.3f);
    /* Nothing was crushed: this came out of the heat. */
    for (int i = 0; i < BP_COUNT; i++) CHECK(h->part[i].crush == 0.0f);
    mem_free(h);
}

/* A body that is merely warm is not in heat stroke: it sweats, and the
 * sweat holds it. */
static void test_warm_is_not_heat_stroke(void)
{
    health_env e = calm_env();
    e.air_temp = 32.0;
    e.contact_temp = 32.0;
    health *h = new_body(1);
    for (int i = 0; i < 6; i++) {
        live(h, &e, GH(2.0));
        h->stomach_water = 0.5f; /* drinking, as anyone would */
    }
    CHECK(!h->dead);
    CHECK(h->temp < 39.5f);
    CHECK(h->organ[ORG_KIDNEYS] > 0.5f);
    mem_free(h);
}

/* The HUD tells the two apart: a crush is named a crush, and potassium
 * from anywhere else is named for itself, because the advice differs. */
static void test_hud_names_the_cause(void)
{
    char buf[128] = {0};
    health_env e = calm_env();
    health *h = new_body(7);
    live(h, &e, 1.0);
    h->potassium = 7.2f;
    hud_condition(h, buf, sizeof buf);
    CHECK(strstr(buf, "Potassium") != NULL);
    CHECK(strstr(buf, "Crush") == NULL);
    mem_free(h);

    /* With the myoglobin of a real crush it goes back to naming that. */
    h = new_body(7);
    live(h, &e, 1.0);
    h->potassium = 7.2f;
    h->myoglobin = 20.0f;
    hud_condition(h, buf, sizeof buf);
    CHECK(strstr(buf, "Crush") != NULL);
    mem_free(h);
}

/* And once the sweating has failed it says so, because hot dry skin is
 * the thing that has to be recognised. */
static void test_hud_names_heat_stroke(void)
{
    char buf[128] = {0};
    health_env e = calm_env();
    e.air_temp = 44.0;
    e.contact_temp = 44.0;
    health *h = new_body(7);
    health_injure(h, health_debug_find("heat-stroke"), BP_HEAD);
    for (int i = 0; i < 7; i++) live(h, &e, GH(2.0));
    CHECK(h->temp > 40.0f);
    CHECK(h->sweat_w < 100.0f);
    hud_condition(h, buf, sizeof buf);
    CHECK(strstr(buf, "Heat stroke") != NULL);
    mem_free(h);
}

void test_hyperk_all(void)
{
    TEST_PART(test_normal_strip_untouched);
    TEST_PART(test_t_peaks_first);
    TEST_PART(test_p_wave_goes);
    TEST_PART(test_qrs_widens);
    TEST_PART(test_sweating_fails);
    TEST_PART(test_heat_cooks_the_organs);
    TEST_PART(test_heat_breaks_muscle_down);
    TEST_PART(test_warm_is_not_heat_stroke);
    TEST_PART(test_hud_names_the_cause);
    TEST_PART(test_hud_names_heat_stroke);
}

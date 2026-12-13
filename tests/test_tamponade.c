/* Cardiac tamponade (health.c, circulation.c): a hole in the heart's wall
 * bleeding into the pericardial sac, the sac's stiff wall turning that
 * blood into pressure the heart can't fill against, its signs, the
 * wounds that cause it, and the needle that drains it. */
#include "hud.h"
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

static int same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

static health *stabbed(uint32_t seed)
{
    health *h = new_body(seed);
    health_injure(h, health_debug_find("tamponade"), -1);
    return h;
}

static int chest_says(const health *h, const char *what)
{
    char buf[256] = {0};
    health_part_status(h, BP_CHEST, buf, sizeof buf);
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

/* The sac alone: a circuit with blood held around the heart fills less,
 * and the sac's pressure, the veins' and the output follow the volume. */
static void test_sac_curve(void)
{
    float co[3] = {0}, peri[3] = {0}, ra[3] = {0};
    const float ml[3] = {0.0f, 250.0f, 350.0f};
    for (int k = 0; k < 3; k++) {
        health *h = new_body(7);
        health_env e = calm_env();
        live(h, &e, 20.0);
        for (int i = 0; i < 90 * 60; i++) {
            h->peri_ml = ml[k];
            health_step(h, &e, 1.0 / 60.0);
        }
        co[k] = h->co;
        peri[k] = h->cv.p_peri;
        ra[k] = h->cv.p_ra_mean;
        mem_free(h);
    }
    CHECK(peri[0] < 0.5f && peri[1] > 3.0f && peri[2] > 12.0f);
    CHECK(ra[1] > ra[0] + 3.0f && ra[2] > ra[1] + 5.0f);
    CHECK(co[1] < 0.85f * co[0] && co[2] < 0.45f * co[0]);
}

/* Untreated: the sac fills over minutes, the heart sounds go first, then
 * the neck veins fill and the pulse narrows as the pressure falls, and
 * the heart stops within about half an hour. The blood in the sac has
 * left the circuit. */
static void test_course(void)
{
    health_env e = calm_env();
    health *h = stabbed(61);
    const float blood0 = h->blood;
    live(h, &e, 360.0);
    CHECK(h->peri_ml > 100.0f && h->peri_ml < 220.0f && chest_says(h, "heart sounds muffled"));
    CHECK(!chest_says(h, "neck veins") && h->sbp > 100.0f);
    live(h, &e, 540.0);
    CHECK(h->cv.p_peri > 5.0f && chest_says(h, "neck veins full") && alerted(h, "Blood around the heart"));
    CHECK(h->sbp < 95.0f && h->sbp - h->dbp < 25.0f && h->hr > 85.0f);
    CHECK(h->blood < blood0 - 0.1f);
    live(h, &e, 1500.0);
    CHECK(health_heart_stopped(h) || h->dead);
    mem_free(h);
}

/* A drained sac: the pressure is gone within seconds and the pressure
 * comes back up; the hole still bleeds, so the sac fills again. */
static void test_drain(void)
{
    health_env e = calm_env();
    inventory inv = {0};
    char msg[128] = {0};
    health *h = stabbed(62);
    live(h, &e, 900.0);
    const float sbp0 = h->sbp, sac0 = h->peri_ml;
    int tries = 0;
    while (h->peri_ml > sac0 - 50.0f && tries < 10) {
        CHECK(health_treat(h, &inv, BP_ABDOMEN, TREAT_DECOMPRESS, 0, msg, sizeof msg) == 1);
        tries++;
    }
    CHECK(tries < 10 && strstr(msg, "Drew") && h->bag.used[MB_NEEDLE] == (uint32_t)tries);
    CHECK(h->part[BP_ABDOMEN].pain_spike >= 5.0f && h->ptx_valve == PTX_NONE && h->pneumothorax == 0.0f);
    live(h, &e, 30.0);
    CHECK(h->cv.p_peri < 2.0f && h->sbp > sbp0 + 15.0f);
    const float after = h->peri_ml;
    live(h, &e, 300.0);
    CHECK(h->peri_ml > after + 50.0f);
    mem_free(h);
}

/* Blind, one tap in five misses a full sac; on an empty sac it draws
 * nothing, and one in five nicks the heart. */
static void test_taps(void)
{
    inventory inv = {0};
    char msg[128] = {0};
    int miss = 0, nicked = 0;
    for (uint32_t s = 0; s < 300; s++) {
        health *h = new_body(500u + s);
        h->peri_ml = 200.0f;
        health_treat(h, &inv, BP_ABDOMEN, TREAT_DECOMPRESS, 0, msg, sizeof msg);
        miss += h->peri_ml == 200.0f;
        CHECK(h->peri_ml == 200.0f ? strstr(msg, "missed") != NULL : h->peri_ml >= 50.0f && h->peri_ml <= 120.0f);
        mem_free(h);
        h = new_body(900u + s);
        health_treat(h, &inv, BP_ABDOMEN, TREAT_DECOMPRESS, 0, msg, sizeof msg);
        CHECK(h->peri_ml == 0.0f && strstr(msg, "No blood came"));
        nicked += h->peri_leak > 0.0f;
        mem_free(h);
    }
    CHECK(miss > 40 && miss < 80 && nicked > 40 && nicked < 80);
}

/* What makes the hole: a deep cut over the heart about one time in four,
 * a cut elsewhere never, and the hardest blows to the chest sometimes. */
static void test_causes(void)
{
    int deep = 0, arm = 0, blow = 0;
    for (uint32_t s = 0; s < 400; s++) {
        health *h = new_body(2000u + s);
        health_cut(h, BP_CHEST, 1.0f, 0, 0.0f);
        deep += h->peri_leak > 0.0f;
        mem_free(h);
        h = new_body(3000u + s);
        health_cut(h, BP_LARM, 1.0f, 1, 0.0f);
        arm += h->peri_leak > 0.0f;
        mem_free(h);
        h = new_body(4000u + s);
        health_blunt(h, BP_CHEST, 25.0);
        blow += h->peri_leak > 0.0f;
        mem_free(h);
    }
    CHECK(deep > 70 && deep < 130 && arm == 0 && blow > 10 && blow < 140);
    health *h = new_body(1);
    health_cut(h, BP_CHEST, 0.4f, 0, 0.0f);
    CHECK(h->peri_leak == 0.0f);
    mem_free(h);
}

/* A small hole clots: the sac stops filling short of tamponade and
 * slowly gives its blood back. */
static void test_small_hole(void)
{
    health_env e = calm_env();
    health *h = new_body(63);
    h->peri_leak = 0.005f;
    live(h, &e, 2.0 * 3600.0);
    CHECK(h->peri_leak < 0.0005f && h->peri_ml > 20.0f && h->peri_ml < 150.0f && h->cv.p_peri < 2.0f);
    const float sac = h->peri_ml;
    live(h, &e, 3600.0);
    CHECK(h->peri_ml < sac && !h->dead && !health_heart_stopped(h));
    mem_free(h);
}

/* Two stabbed bodies stay alike to the bit. */
static void test_replay(void)
{
    health_env e = calm_env();
    health *a = stabbed(91), *b = stabbed(91);
    live(a, &e, 400.0);
    live(b, &e, 400.0);
    CHECK(same(a, b, sizeof *a));
    mem_free(a);
    mem_free(b);
}

void test_tamponade_all(void)
{
    TEST_PART(test_sac_curve);
    TEST_PART(test_course);
    TEST_PART(test_drain);
    TEST_PART(test_taps);
    TEST_PART(test_causes);
    TEST_PART(test_small_hole);
    TEST_PART(test_replay);
}

/* Tension pneumothorax (health.c): the one-way leak a torn lung can
 * become, the air it traps breath by breath, the signs and the shock it
 * builds to, and needle decompression, its misses and its harm in a
 * sound chest. */
#include "hud.h"
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

static int same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

static health *tense(uint32_t seed)
{
    health *h = new_body(seed);
    health_injure(h, health_debug_find("tension-ptx"), -1);
    return h;
}

static int part_says(const health *h, int part, const char *what)
{
    char buf[256] = {0};
    health_part_status(h, part, buf, sizeof buf);
    return strstr(buf, what) != NULL;
}

/* Untreated: the lung goes down to half, then the pressure climbs and
 * the signs come in order, neck veins before the windpipe; the body
 * breathes fast and goes blue long before the pressure falls, and the
 * heart stops within about twenty minutes. */
static void test_course(void)
{
    health_env e = calm_env();
    health *h = tense(61);
    CHECK(h->ptx_valve == PTX_VALVE && h->ptx_tension == 0.0f);
    char buf[64] = {0};
    live(h, &e, 120.0);
    CHECK(fabsf(h->pneumothorax - 0.5f) < 0.01f && h->ptx_tension > 0.5f && h->ptx_tension < 5.0f);
    CHECK(!part_says(h, BP_CHEST, "neck veins"));
    const float map0 = h->map;
    live(h, &e, 240.0);
    CHECK(h->ptx_tension > 6.0f && h->ptx_tension < 15.0f && part_says(h, BP_CHEST, "neck veins full"));
    CHECK(!part_says(h, BP_CHEST, "windpipe") && health_organ_status(h, ORG_LUNGS, buf, sizeof buf) == 3 &&
          strstr(buf, "UNDER TENSION"));
    CHECK(h->rr > 30.0f && h->sao2 < 0.85f && health_awake(h) && h->map > map0 - 15.0f);
    hud_state hs = {0};
    memset(&hs, 0, sizeof hs);
    hud_update(&hs, h, 0.1f);
    int said = 0;
    for (int i = 0; i < hs.alert_count; i++) said |= strstr(hs.alerts[i].text, "Air trapped in the chest") != NULL;
    CHECK(said);
    live(h, &e, 240.0);
    CHECK(h->ptx_tension > 15.0f && part_says(h, BP_CHEST, "windpipe shifted"));
    live(h, &e, 900.0);
    CHECK(health_heart_stopped(h) || h->dead);
    mem_free(h);
}

/* A plain pneumothorax, with no flap, never builds pressure; and the
 * flap pumps only with breaths. */
static void test_needs_valve_and_breath(void)
{
    health_env e = calm_env();
    health *h = new_body(62);
    h->pneumothorax = 0.3f;
    live(h, &e, 300.0);
    CHECK(h->ptx_tension == 0.0f && h->pneumothorax <= 0.3f);
    mem_free(h);
    h = tense(63);
    e.airway = AIRWAY_WATER;
    const float p0 = h->pneumothorax;
    live(h, &e, 10.0);
    CHECK(!h->breathing && h->pneumothorax <= p0 + 0.02f && h->ptx_tension == 0.0f);
    mem_free(h);
}

/* One decompression on n bodies of the given mass (with the pressure up):
 * the share whose needle missed. */
static float miss_rate(uint32_t base, int n, float mass)
{
    int miss = 0;
    inventory inv = {0};
    char msg[128] = {0};
    for (int i = 0; i < n; i++) {
        health *h = tense(base + (uint32_t)i);
        h->base.mass = mass;
        h->pneumothorax = 0.5f;
        h->ptx_tension = 15.0f;
        CHECK(health_treat(h, &inv, BP_CHEST, TREAT_DECOMPRESS, 0, msg, sizeof msg) == 1);
        miss += h->ptx_valve == PTX_VALVE;
        CHECK(h->ptx_valve == PTX_VALVE ? strstr(msg, "No hiss") != NULL : strstr(msg, "rush of air") != NULL);
        mem_free(h);
    }
    return (float)miss / (float)n;
}

/* About a third of needles miss a mean chest, more a heavy one. */
static void test_miss_rate(void)
{
    const float mean = miss_rate(1000u, 400, 75.0f), heavy = miss_rate(2000u, 400, 95.0f);
    const float light = miss_rate(3000u, 400, 55.0f);
    CHECK(mean > 0.26f && mean < 0.40f);
    CHECK(heavy > mean + 0.1f && light < mean - 0.1f);
}

/* A needle that reaches the air: the pressure is gone in seconds, the
 * breathing settles, the needle is counted from the bag and a second
 * one is refused; when the lung has healed the vent is gone too. */
static void test_vent(void)
{
    health_env e = calm_env();
    inventory inv = {0};
    char msg[128] = {0};
    health *h = NULL;
    for (uint32_t s = 70;; s++) {
        h = tense(s);
        live(h, &e, 600.0);
        CHECK(h->ptx_tension > 10.0f);
        health_treat(h, &inv, BP_CHEST, TREAT_DECOMPRESS, 0, msg, sizeof msg);
        if (h->ptx_valve == PTX_VENTED) break;
        mem_free(h);
    }
    const float rr0 = h->rr;
    CHECK(h->bag.used[MB_NEEDLE] == 1 && h->part[BP_CHEST].pain_spike >= 6.0f);
    live(h, &e, 15.0);
    CHECK(h->ptx_tension < 1.0f && !part_says(h, BP_CHEST, "neck veins"));
    live(h, &e, 120.0);
    CHECK(h->rr < rr0 && fabsf(h->pneumothorax - 0.5f) < 0.01f);
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_DECOMPRESS, 0, msg, sizeof msg) == 0 && h->bag.used[MB_NEEDLE] == 1);
    h->pneumothorax = 1e-4f;
    live(h, &e, 30.0);
    CHECK(h->pneumothorax == 0.0f && h->ptx_valve == PTX_NONE);
    mem_free(h);
}

/* A needle into a chest with no air in it lets some in. */
static void test_sound_chest(void)
{
    inventory inv = {0};
    char msg[128] = {0};
    int harmed = 0;
    for (uint32_t s = 80; s < 120; s++) {
        health *h = new_body(s);
        CHECK(health_treat(h, &inv, BP_CHEST, TREAT_DECOMPRESS, 0, msg, sizeof msg) == 1);
        if (h->ptx_valve == PTX_VENTED) {
            harmed++;
            CHECK(h->pneumothorax > 0.1f && strstr(msg, "let some in"));
        } else {
            CHECK(h->pneumothorax == 0.0f);
        }
        mem_free(h);
    }
    CHECK(harmed >= 15 && harmed <= 35);
}

/* About one rib-torn lung in five becomes a valve. */
static void test_tear_share(void)
{
    int torn = 0, valves = 0;
    for (uint32_t s = 0; s < 1500; s++) {
        health *h = new_body(4000u + s);
        health_blunt(h, BP_CHEST, 20.0);
        if (h->pneumothorax > 0.0f) {
            torn++;
            valves += h->ptx_valve == PTX_VALVE;
        }
        mem_free(h);
    }
    const float share = (float)valves / (float)(torn > 0 ? torn : 1);
    CHECK(torn > 100 && share > 0.14f && share < 0.27f);
}

/* Two bodies under tension stay alike to the bit. */
static void test_replay(void)
{
    health_env e = calm_env();
    health *a = tense(91), *b = tense(91);
    live(a, &e, 200.0);
    live(b, &e, 200.0);
    CHECK(same(a, b, sizeof *a));
    mem_free(a);
    mem_free(b);
}

void test_tension_all(void)
{
    TEST_PART(test_course);
    TEST_PART(test_needs_valve_and_breath);
    TEST_PART(test_miss_rate);
    TEST_PART(test_vent);
    TEST_PART(test_sound_chest);
    TEST_PART(test_tear_share);
    TEST_PART(test_replay);
}

/* Fainting on getting up (health.c): a brain short of blood in the first
 * minute on the feet greys the view, narrows it and tips into the reflex
 * faint; the body goes down and comes round in ten to twenty seconds. */
#include "health.h"
#include "mem.h"
#include "test_util.h"

#include <string.h>

static int logged(const health *h, const char *what)
{
    for (int i = 0; i < HEALTH_LOG; i++)
        if (strstr(h->log[i], what)) return 1;
    return 0;
}

static health_env flat(health_env e)
{
    e.posture.given = 1;
    e.posture.lying = 1;
    return e;
}

/* A hot body lying three minutes, then on its feet: seconds of tunnel
 * vision. Returns the seconds until it is out (-1 never). */
static float rise(health *h, health_env e, float *tunnel)
{
    const health_env down = flat(e);
    live(h, &down, 180.0);
    *tunnel = 0.0f;
    for (int i = 0; i < 600; i++) {
        live(h, &e, 0.1);
        const health_senses s = health_get_senses(h);
        if (health_awake(h) && s.tunnel > *tunnel) *tunnel = s.tunnel;
        if (!health_awake(h)) return 0.1f * (float)(i + 1);
    }
    return -1.0f;
}

static health_env hot(void)
{
    health_env e = calm_env();
    e.air_temp = 42.0;
    return e;
}

/* Heat: getting up greys and narrows the view, then it goes; flat, the
 * faint lasts ten to twenty seconds. */
static void test_heat(void)
{
    health_env e = hot();
    health *h = new_body(191);
    h->temp = 38.8f;
    float tunnel = 0.0f;
    const float out = rise(h, e, &tunnel);
    CHECK(out > 3.0f && out < 45.0f);
    CHECK(tunnel > 0.5f && logged(h, "greys and narrows"));
    const health_env down = flat(e);
    int t = 0;
    for (; t < 400 && !health_awake(h); t++) live(h, &down, 0.1);
    CHECK(t >= 100 && t <= 200);
    mem_free(h);
}

/* A healthy body gets up without trouble. */
static void test_healthy(void)
{
    health *h = new_body(192);
    float tunnel = 1.0f;
    CHECK(rise(h, calm_env(), &tunnel) < 0.0f);
    CHECK(tunnel < 0.2f && h->orth_risk < 0.01f);
    mem_free(h);
}

/* A body long on its feet does not get the standing faint, however
 * short its brain is (blood loss takes it its own way); sitting resets
 * the clock. */
static void test_only_on_rising(void)
{
    health_env e = calm_env();
    health *h = new_body(193);
    CHECK(h->upright_s >= 600.0f);
    h->blood *= 0.85f;
    live(h, &e, 30.0);
    CHECK(h->orth_risk == 0.0f);
    health_env sit = e;
    sit.posture = (health_posture){1, 0.6f, 0.2f, -0.2f, 0.0f, 0.0f, HEALTH_UPRIGHT, 0.0f};
    live(h, &sit, 1.0);
    CHECK(h->upright_s == 0.0f);
    live(h, &e, 2.0);
    CHECK(h->upright_s > 1.5f && h->upright_s < 2.5f);
    mem_free(h);
}

/* The view greys and narrows as the brain's oxygen falls, whatever the
 * reason. */
static void test_senses(void)
{
    health *h = new_body(194);
    h->brain_o2 = 1.0f;
    health_senses s = health_get_senses(h);
    CHECK(s.tunnel < 0.05f && s.grey < 0.05f);
    h->brain_o2 = 0.65f;
    s = health_get_senses(h);
    CHECK(s.tunnel > 0.8f && s.grey > 0.9f);
    mem_free(h);
}

/* Getting up with a sixth of the blood gone, most go down; with a
 * twentieth, none. */
static int bled_out(float kept)
{
    int out = 0;
    for (uint32_t s = 0; s < 4; s++) {
        health *h = new_body(400u + s);
        h->blood *= kept;
        float tunnel = 0.0f;
        out += rise(h, calm_env(), &tunnel) > 0.0f;
        mem_free(h);
    }
    return out;
}

static void test_bled(void)
{
    CHECK(bled_out(0.82f) >= 3);
    CHECK(bled_out(0.95f) == 0);
}

/* Replay and the wire. */
static void test_wire(void)
{
    health *a = new_body(195), *b = new_body(195), *g = new_body(196);
    float t = 0.0f;
    a->temp = b->temp = 38.8f;
    const float fa = rise(a, hot(), &t), fb = rise(b, hot(), &t);
    CHECK(fa == fb && a->orth_due == b->orth_due);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0);
    CHECK(g->orth_risk == a->orth_risk && g->orth_due == a->orth_due && g->upright_s == a->upright_s);
    mem_free(buf);
    mem_free(a);
    mem_free(b);
    mem_free(g);
}

void test_rising_all(void)
{
    TEST_PART(test_heat);
    TEST_PART(test_healthy);
    TEST_PART(test_only_on_rising);
    TEST_PART(test_senses);
    TEST_PART(test_bled);
    TEST_PART(test_wire);
}

/* Training adaptation (health.c): hard exercise builds fitness over game
 * days, which slows the resting heart, enlarges each beat and lifts the
 * aerobic ceiling; without it, fitness fades. */
#include "health.h"
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

static health_env run_env(double speed)
{
    health_env e = calm_env();
    e.on_ground = 1;
    e.speed = speed;
    return e;
}

static int logged(const health *h, const char *what)
{
    for (int i = 0; i < HEALTH_LOG; i++)
        if (strstr(h->log[i], what)) return 1;
    return 0;
}

/* At rest the trained heart beats slower and moves more per beat, for
 * about the same output and pressure. */
static void test_rest(void)
{
    health_env e = calm_env();
    health *a = new_body(161), *b = new_body(161);
    b->fitness = 1.0f;
    live(a, &e, 120.0);
    live(b, &e, 120.0);
    const float sva = a->co / a->hr, svb = b->co / b->hr;
    CHECK(b->hr < a->hr - 8.0f && b->hr > 45.0f);
    CHECK(svb > 1.1f * sva);
    CHECK(fabsf(b->map - a->map) < 10.0f && b->co > 0.85f * a->co);
    char buf[64] = {0};
    health_organ_status(b, ORG_HEART, buf, sizeof buf);
    CHECK(strstr(buf, "trained") != NULL);
    health_organ_status(a, ORG_HEART, buf, sizeof buf);
    CHECK(strstr(buf, "trained") == NULL);
    mem_free(a);
    mem_free(b);
}

/* The same hard run: the trained body takes up more oxygen, stays under
 * its threshold and keeps its reserve, the untrained one goes sour. */
static void test_hard_run(void)
{
    health_env r = run_env(5.0), e = calm_env();
    health *a = new_body(162), *b = new_body(162);
    b->fitness = 1.0f;
    live(a, &e, 30.0);
    live(b, &e, 30.0);
    live(a, &r, 300.0);
    live(b, &r, 300.0);
    CHECK(b->lactate < 0.5f * a->lactate);
    CHECK(b->wbal > a->wbal + 1000.0f);
    CHECK(b->co / b->hr > a->co / a->hr);
    mem_free(a);
    mem_free(b);
}

/* Fitness grows with hard work, not with a stroll, and a day's effort at
 * a fixed pace gives less as the body adapts to it. */
static void test_build(void)
{
    health_env r = run_env(4.0), w = run_env(1.0), e = calm_env();
    health *h = new_body(163), *s = new_body(163);
    live(s, &w, 300.0);
    CHECK(s->fitness < 0.01f);
    float gains[3] = {0};
    for (int d = 0; d < 3; d++) {
        const float before = h->fitness;
        live(h, &r, 300.0);
        live(h, &e, 120.0);
        gains[d] = h->fitness - before;
    }
    CHECK(gains[0] > 0.1f && gains[0] < 0.3f);
    CHECK(gains[1] > 0.0f && gains[1] < gains[0] && gains[2] < gains[1]);
    mem_free(h);
    mem_free(s);
}

/* Detraining: a half-life of about two weeks of game days. */
static void test_fade(void)
{
    health_env e = calm_env();
    health *h = new_body(164);
    h->fitness = 1.0f;
    const double game_h = 3600.0 / HEALTH_CLOCK;
    live(h, &e, 2.0 * game_h);
    const float per_h = -logf(h->fitness) / 2.0f, half_days = logf(2.0f) / per_h / 24.0f;
    CHECK(half_days > 10.0f && half_days < 20.0f);
    h->fitness = 0.4002f;
    live(h, &e, game_h);
    CHECK(h->fitness < 0.4f && logged(h, "fading"));
    mem_free(h);
}

/* Crossing half fitness is told in the events. */
static void test_milestone(void)
{
    health_env r = run_env(4.0);
    health *h = new_body(165);
    h->fitness = 0.49f;
    live(h, &r, 60.0);
    CHECK(h->fitness >= 0.5f && logged(h, "Training shows"));
    mem_free(h);
}

/* The debug entry, the wire and replay. */
static void test_wire(void)
{
    health_env r = run_env(4.0);
    health *a = new_body(166), *b = new_body(166), *g = new_body(167);
    live(a, &r, 60.0);
    live(b, &r, 60.0);
    CHECK(a->fitness > 0.0f && a->fitness == b->fitness && a->hr == b->hr);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0 && g->fitness == a->fitness);
    health_injure(g, health_debug_find("trained"), -1);
    CHECK(g->fitness == 1.0f);
    mem_free(buf);
    mem_free(a);
    mem_free(b);
    mem_free(g);
}

void test_training_all(void)
{
    TEST_PART(test_rest);
    TEST_PART(test_hard_run);
    TEST_PART(test_build);
    TEST_PART(test_fade);
    TEST_PART(test_milestone);
    TEST_PART(test_wire);
}

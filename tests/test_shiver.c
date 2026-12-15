/* Shivering and tremor (health.c, avatar.c): the heat shivering makes,
 * the shake it puts in the hands and on the figure others see, and the
 * trembling of muscles worn to their last reserve. */
#include "avatar.h"
#include "health.h"
#include "mem.h"
#include "test_util.h"

#include <math.h>

/* A cooling core shivers, for heat, and the hands shake with it; a warm
 * one does not; out cold, nothing shivers. */
static void test_cold(void)
{
    health_env e = calm_env();
    health *c = new_body(201), *w = new_body(201);
    for (int i = 0; i < 40; i++) { /* the core held cool while oxygen uptake catches up */
        c->temp = 35.4f;
        live(c, &e, 1.0);
    }
    live(w, &e, 40.0);
    CHECK(c->shiver > 200.0f && health_shivering(c) > 0.6f);
    CHECK(w->shiver < 40.0f && health_shivering(w) == 0.0f);
    CHECK(health_get_senses(c).tremor >= health_shivering(c) - 1e-6f);
    CHECK(c->power > w->power + 150.0f); /* it is work: heat from the muscles */
    /* Deep in hypothermia it gives up. */
    c->temp = 31.0f;
    live(c, &e, 0.5);
    CHECK(c->shiver == 0.0f);
    c->temp = 32.5f;
    live(c, &e, 0.1);
    CHECK(c->shiver > 100.0f && c->shiver < 300.0f);
    c->level = 0.0f;
    health_injure(c, health_debug_find("overdose"), -1);
    live(c, &e, 30.0);
    if (!health_awake(c)) CHECK(c->shiver == 0.0f && health_shivering(c) == 0.0f);
    mem_free(c);
    mem_free(w);
}

/* Muscles spent to their last reserve tremble; rested, they do not. */
static void test_spent(void)
{
    health *h = new_body(202);
    CHECK(health_get_senses(h).tremor < 0.05f);
    h->wbal = 0.0f;
    CHECK(health_get_senses(h).tremor >= 0.55f);
    h->wbal = 30000.0f;
    CHECK(health_get_senses(h).tremor < 0.05f);
    mem_free(h);
}

/* The figure hunches over arms drawn in and shakes about ten times a
 * second. */
static void test_figure(void)
{
    avatar_anim a = {0}, s = {0};
    s.shiver = 1.0f;
    float ra[SK_BONES][3] = {{0}}, rs[SK_BONES][3] = {{0}}, rs2[SK_BONES][3] = {{0}};
    avatar_angles(&a, 0.0f, ra);
    avatar_angles(&s, 0.0f, rs);
    CHECK(rs[SK_SHOULDER_R + 1][0] > ra[SK_SHOULDER_R + 1][0] + 25.0f); /* the elbow drawn in */
    s.time = 0.025f;
    avatar_angles(&s, 0.0f, rs2);
    float moved = 0.0f;
    for (int b = 0; b < SK_BONES; b++)
        for (int k = 0; k < 3; k++) moved = fmaxf(moved, fabsf(rs2[b][k] - rs[b][k]));
    CHECK(moved > 0.5f && moved < 10.0f);
}

/* Easing toward a level: about a second, alike at 30 and 144 fps, and
 * deaf to garbage. */
static void test_ease(void)
{
    avatar_anim a = {0}, b = {0};
    for (int i = 0; i < 30; i++) avatar_anim_shiver(&a, 1.0f, 1.0f / 30.0f);
    for (int i = 0; i < 144; i++) avatar_anim_shiver(&b, 1.0f, 1.0f / 144.0f);
    CHECK(a.shiver > 0.65f && a.shiver < 0.8f && fabsf(a.shiver - b.shiver) < 1e-4f);
    avatar_anim_shiver(&a, NAN, 0.1f);
    avatar_anim_shiver(&a, 1.0f, -1.0f);
    CHECK(a.shiver > 0.65f && a.shiver < 0.8f);
    avatar_anim_shiver(&a, 5.0f, 100.0f);
    CHECK(a.shiver <= 1.0f);
    a.shiver = NAN;
    avatar_anim_shiver(&a, 0.0f, 0.1f);
    CHECK(a.shiver == 0.0f);
}

/* Over the wire. */
static void test_wire(void)
{
    health_env e = calm_env();
    health *a = new_body(203), *g = new_body(204);
    a->temp = 35.5f;
    live(a, &e, 1.0);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0 && g->shiver == a->shiver && a->shiver > 0.0f);
    mem_free(buf);
    mem_free(a);
    mem_free(g);
}

void test_shiver_all(void)
{
    TEST_PART(test_cold);
    TEST_PART(test_spent);
    TEST_PART(test_figure);
    TEST_PART(test_ease);
    TEST_PART(test_wire);
}

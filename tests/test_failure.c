/* Heart failure (health.c): a weak left ventricle, the salt and water the
 * kidneys hold for it, the pressure that backs up into the lungs, fluid
 * there when lying flat, and failure growing out of a large infarct. */
#include "health.h"
#include "hud.h"
#include "infarct.h"
#include "mem.h"
#include "test_util.h"

#include <string.h>

static int says(const health *h, int organ, const char *what)
{
    char buf[64] = {0};
    health_organ_status(h, organ, buf, sizeof buf);
    return strstr(buf, what) != NULL;
}

static int part_says(const health *h, int part, const char *what)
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

static health_env lying_env(void)
{
    health_env e = calm_env();
    e.posture.given = 1;
    e.posture.lying = 1;
    return e;
}

/* The weak ventricle alone, before the kidneys answer: it fills further
 * to keep its stroke (Starling), so it ejects a smaller share, with
 * higher pressure behind it. */
static void test_weak(void)
{
    health_env e = calm_env();
    health *a = new_body(171), *b = new_body(171);
    b->hf = 0.75f;
    live(a, &e, 60.0);
    live(b, &e, 60.0);
    const float ef_a = (a->cv.edv - a->cv.esv) / a->cv.edv, ef_b = (b->cv.edv - b->cv.esv) / b->cv.edv;
    CHECK(ef_b < 0.8f * ef_a && b->cv.edv > a->cv.edv);
    CHECK(b->ppv > a->ppv + 1.0f && a->ppv > 0.0f && a->ppv < 8.0f);
    CHECK(says(b, ORG_HEART, "failing") && !says(a, ORG_HEART, "failing"));
    mem_free(a);
    mem_free(b);
}

/* The kidneys hold salt and water: the volume grows towards a fifth more
 * at the most, where a healthy body's stays put. */
static void test_retention(void)
{
    health_env e = calm_env();
    health *a = new_body(172), *b = new_body(172);
    b->hf = 1.0f;
    live(a, &e, 900.0);
    live(b, &e, 900.0);
    const float n = health_blood_normal(a);
    CHECK(a->blood < 1.01f * n);
    CHECK(b->blood > 1.04f * n && b->blood < 1.21f * n);
    mem_free(a);
    mem_free(b);
}

/* Upright, the lungs stay dry; flat, fluid seeps in, breathing quickens
 * and oxygen falls; sitting up again lets it clear. */
static void test_lying_flat(void)
{
    health_env up = calm_env(), flat = lying_env();
    health *h = new_body(173);
    health_injure(h, health_debug_find("heart-failure"), -1);
    live(h, &up, 120.0);
    const float rr_up = h->rr;
    CHECK(h->lung_water < 0.01f && h->ppv < 12.0f);
    CHECK(part_says(h, BP_LLEG, "ankles swollen") && part_says(h, BP_RLEG, "ankles swollen"));
    live(h, &flat, 600.0);
    CHECK(h->ppv > 13.0f && h->lung_water > 0.1f && h->rr > rr_up + 3.0f);
    CHECK(says(h, ORG_LUNGS, "failing heart") && alerted(h, "sit up"));
    const float wet = h->lung_water;
    live(h, &up, 300.0);
    CHECK(h->lung_water < wet - 0.05f && h->ppv < 12.0f);
    mem_free(h);
}

/* A healthy body lying flat has no such trouble. */
static void test_healthy_flat(void)
{
    health_env flat = lying_env();
    health *h = new_body(174);
    live(h, &flat, 600.0);
    CHECK(h->lung_water < 0.001f && h->ppv < 10.0f && !alerted(h, "sit up"));
    CHECK(!part_says(h, BP_LLEG, "ankles"));
    mem_free(h);
}

/* A large dead wall remodels into failure over game hours, up to 1.2x
 * its share; no infarct, no failure. */
static void test_remodel(void)
{
    health_env e = calm_env();
    health *h = new_body(175), *c = new_body(175);
    h->mi_artery = MI_LAD;
    h->mi_dead = 1.0f;
    h->mi_open = 1;
    const double game_h = 3600.0 / HEALTH_CLOCK;
    live(h, &e, 2.0 * game_h);
    live(c, &e, 2.0 * game_h);
    CHECK(h->hf > 0.005f && h->hf < 1.2f * infarct_share(MI_LAD));
    CHECK(c->hf == 0.0f);
    const float before = h->hf;
    live(h, &e, game_h);
    CHECK(h->hf > before);
    mem_free(h);
    mem_free(c);
}

/* Replay and the wire. */
static void test_wire(void)
{
    health_env flat = lying_env();
    health *a = new_body(176), *b = new_body(176), *g = new_body(177);
    a->hf = b->hf = 0.8f;
    live(a, &flat, 60.0);
    live(b, &flat, 60.0);
    CHECK(a->ppv == b->ppv && a->blood == b->blood && a->lung_water == b->lung_water);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0 && g->hf == a->hf && g->ppv == a->ppv);
    mem_free(buf);
    mem_free(a);
    mem_free(b);
    mem_free(g);
}

void test_failure_all(void)
{
    TEST_PART(test_weak);
    TEST_PART(test_retention);
    TEST_PART(test_lying_flat);
    TEST_PART(test_healthy_flat);
    TEST_PART(test_remodel);
    TEST_PART(test_wire);
}

/* Valve disease (circulation.c, health.c): the left heart's four lesions
 * in the circuit, what each does to the pressures, and the infarct and
 * the torn aorta that damage valves. */
#include "aorta.h"
#include "circulation.h"
#include "health.h"
#include "infarct.h"
#include "mem.h"
#include "test_util.h"

#include <string.h>

static int heart_says(const health *h, const char *what)
{
    char buf[64] = {0};
    health_organ_status(h, ORG_HEART, buf, sizeof buf);
    return strstr(buf, what) != NULL;
}

static float lv_peak(const health *h)
{
    float m = 0.0f;
    for (int i = 0; i < h->cv.pv_n; i++) m = m > h->cv.pv_p[i] ? m : h->cv.pv_p[i];
    return m;
}

/* A body with one lesion at s, and a healthy twin, both after a minute. */
static void pair(health **a, health **b, int lesion, float s, uint32_t seed)
{
    health_env e = calm_env();
    *a = new_body(seed);
    *b = new_body(seed);
    (*b)->valve[lesion] = s;
    live(*a, &e, 60.0);
    live(*b, &e, 60.0);
}

/* Aortic stenosis: the ventricle has to push far above the aorta to get
 * its blood through, and a run gets less out of it. */
static void test_aortic_stenosis(void)
{
    health *a = NULL, *b = NULL;
    pair(&a, &b, CV_AS, 0.8f, 181);
    CHECK(lv_peak(a) - a->sbp < 10.0f);
    CHECK(lv_peak(b) - b->sbp > 25.0f);
    CHECK(heart_says(b, "aortic stenosis") && !heart_says(a, "aortic"));
    health_env r = calm_env();
    r.on_ground = 1;
    r.speed = 3.0;
    live(a, &r, 90.0);
    live(b, &r, 90.0);
    CHECK(b->co < a->co - 0.3f && lv_peak(b) - b->sbp > 50.0f);
    mem_free(a);
    mem_free(b);
}

/* Aortic regurgitation: blood falls back in diastole, so the diastolic
 * pressure drops, the pulse widens and the ventricle swells. */
static void test_aortic_leak(void)
{
    health *a = NULL, *b = NULL;
    pair(&a, &b, CV_AR, 0.8f, 182);
    CHECK(b->dbp < a->dbp - 15.0f && b->sbp - b->dbp > 70.0f);
    CHECK(b->cv.edv > a->cv.edv + 30.0f);
    CHECK(heart_says(b, "aortic leak"));
    mem_free(a);
    mem_free(b);
}

/* Mitral stenosis: the lungs' veins back up, most on effort, and a long
 * hard run wets the lungs. */
static void test_mitral_stenosis(void)
{
    health *a = NULL, *b = NULL;
    pair(&a, &b, CV_MS, 0.8f, 183);
    CHECK(b->ppv > a->ppv + 4.0f && b->cv.edv < a->cv.edv);
    health_env r = calm_env();
    r.on_ground = 1;
    r.speed = 3.0;
    live(a, &r, 120.0);
    live(b, &r, 120.0);
    CHECK(b->ppv > 25.0f && a->ppv < 12.0f);
    CHECK(b->lung_water > 0.01f && a->lung_water < 0.001f);
    CHECK(heart_says(b, "mitral stenosis"));
    mem_free(a);
    mem_free(b);
}

/* Mitral regurgitation: part of each beat goes back into the atrium, so
 * the ventricle swells, the lungs' veins rise and less goes forward. */
static void test_mitral_leak(void)
{
    health *a = NULL, *b = NULL;
    pair(&a, &b, CV_MR, 0.8f, 184);
    CHECK(b->cv.edv > a->cv.edv + 30.0f && b->ppv > a->ppv + 3.0f);
    CHECK(b->co < a->co);
    CHECK(heart_says(b, "mitral leak"));
    mem_free(a);
    mem_free(b);
}

/* A dead inferior wall's papillary muscle lets the mitral valve leak; a
 * front-wall infarct leaves it; half of type A tears open the aortic
 * valve, a type B never. */
static void test_causes(void)
{
    health_env e = calm_env();
    health *r = new_body(185), *l = new_body(185);
    r->mi_artery = MI_RCA;
    l->mi_artery = MI_LAD;
    r->mi_min = l->mi_min = 600.0f;
    live(r, &e, 1.0);
    live(l, &e, 1.0);
    CHECK(r->valve[CV_MR] > 0.3f && r->valve[CV_MR] < 0.6f && l->valve[CV_MR] == 0.0f);
    mem_free(r);
    mem_free(l);
    int leak_a = 0, leak_b = 0;
    for (uint32_t s = 0; s < 16; s++) {
        health *h = new_body(300u + s);
        health_injure(h, health_debug_find(s & 1u ? "dissection-b" : "dissection"), -1);
        if (s & 1u) leak_b += h->valve[CV_AR] > 0.0f;
        else leak_a += h->valve[CV_AR] > 0.0f;
        mem_free(h);
    }
    CHECK(leak_a >= 1 && leak_a <= 7 && leak_b == 0);
}

/* Healthy valves are exactly as before: no leak, no gradient; and the
 * lesions travel over the wire. */
static void test_wire(void)
{
    health_env e = calm_env();
    health *a = new_body(186), *g = new_body(187);
    for (int v = 0; v < CV_COUNT; v++) CHECK(a->valve[v] == 0.0f);
    a->valve[CV_AR] = 0.3f;
    a->valve[CV_MS] = 0.6f;
    live(a, &e, 10.0);
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(g, buf, n) == 0);
    CHECK(g->valve[CV_AR] == a->valve[CV_AR] && g->valve[CV_MS] == a->valve[CV_MS] && g->valve[CV_AS] == 0.0f);
    mem_free(buf);
    mem_free(a);
    mem_free(g);
}

void test_valves_all(void)
{
    TEST_PART(test_aortic_stenosis);
    TEST_PART(test_aortic_leak);
    TEST_PART(test_mitral_stenosis);
    TEST_PART(test_mitral_leak);
    TEST_PART(test_causes);
    TEST_PART(test_wire);
}

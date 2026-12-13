/* Heart attacks by territory (infarct.c, health.c): each artery's share
 * of the muscle, the wavefront of dying cells, the ST pattern on the
 * twelve leads, and what a shut artery does to a body: pain where it
 * spreads, a weaker squeeze, dead wall, the RCA's slow AV node, the first
 * hour's VF and the clot that sometimes clears. */
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

static int same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

static health *attack(uint32_t seed, int artery)
{
    health *h = new_body(seed);
    health_heart_attack(h, artery);
    return h;
}

/* The shares add to the whole left ventricle; the wavefront follows
 * Reimer et al.'s dogs. */
static void test_territories(void)
{
    CHECK(fabsf(infarct_share(MI_LAD) + infarct_share(MI_RCA) + infarct_share(MI_LCX) - 1.0f) < 1e-6f);
    CHECK(infarct_share(MI_NONE) == 0.0f && infarct_share(MI_COUNT) == 0.0f && infarct_share(-1) == 0.0f);
    CHECK(infarct_share(MI_LAD) > infarct_share(MI_RCA) && infarct_share(MI_RCA) > infarct_share(MI_LCX));
    CHECK(infarct_necrosis(0.0f) == 0.0f && infarct_necrosis(20.0f) == 0.0f && infarct_necrosis(-5.0f) == 0.0f);
    CHECK(fabsf(infarct_necrosis(40.0f) - 0.38f) < 0.02f && fabsf(infarct_necrosis(180.0f) - 0.57f) < 0.04f);
    CHECK(fabsf(infarct_necrosis(360.0f) - 0.71f) < 0.06f && fabsf(infarct_necrosis(1440.0f) - 0.85f) < 0.04f);
    float last = 0.0f;
    for (int m = 0; m < 3000; m += 7) {
        const float f = infarct_necrosis((float)m);
        CHECK(f >= last && f <= 0.9f);
        last = f;
    }
    CHECK(!strcmp(infarct_short(MI_RCA), "RCA") && !strcmp(infarct_name(MI_LAD), "Front wall (LAD)"));
    CHECK(infarct_name(MI_NONE)[0] == '\0' && infarct_short(9)[0] == '\0');
}

/* Each territory lifts ST in the leads facing it and lowers it opposite. */
static void test_leads(void)
{
    float l[LEAD_COUNT] = {0};
    infarct_st(MI_RCA, 0.2f, l);
    CHECK(l[LEAD_II] > 0.1f && l[LEAD_III] > 0.15f && l[LEAD_AVF] > 0.15f && l[LEAD_AVL] < -0.08f && l[LEAD_I] < 0.0f);
    infarct_st(MI_LAD, 0.2f, l);
    CHECK(l[LEAD_V2] > 0.15f && l[LEAD_V3] > 0.15f && l[LEAD_V1] > 0.0f && l[LEAD_III] < -0.05f);
    infarct_st(MI_LCX, 0.2f, l);
    CHECK(l[LEAD_V6] > 0.1f && l[LEAD_AVL] > 0.1f && l[LEAD_V2] < -0.1f);
    infarct_st(MI_NONE, 0.2f, l);
    for (int i = 0; i < LEAD_COUNT; i++) CHECK(l[i] == 0.0f);
}

/* An RCA attack in a body: ST up in II within ten minutes (the monitor's
 * lead, and the readout), pain in the chest and upper belly, the heart
 * named on the panel; the wall dies over hours, kept apart from the
 * arrest's patchy scar and its VF hazard. */
static void test_rca_body(void)
{
    health_env e = calm_env();
    health *h = attack(61, MI_RCA);
    live(h, &e, 600.0);
    float l[LEAD_COUNT] = {0};
    health_st_leads(h, l);
    CHECK(l[LEAD_II] > 0.15f && l[LEAD_III] > 0.2f && health_read(h).st_mv > 0.15f);
    CHECK(h->part[BP_CHEST].pain > 5.0f && h->part[BP_ABDOMEN].pain > 2.0f && h->part[BP_LARM].pain < 1.0f);
    char buf[64] = {0};
    CHECK(health_organ_status(h, ORG_HEART, buf, sizeof buf) == 3 && strstr(buf, "INFARCT: RCA"));
    CHECK(h->mi_dead == 0.0f && h->scar == 0.0f);
    live(h, &e, 50.0 * 60.0);
    if (!h->mi_open && !h->dead) CHECK(h->mi_dead > 0.3f && h->scar < 0.05f);
    mem_free(h);
}

/* A LAD attack hurts down the left arm and in the jaw; the shut artery
 * weakens the squeeze (stroke volume) before any cell has died. */
static void test_lad_body(void)
{
    health_env e = calm_env();
    health *a = new_body(62), *b = new_body(62);
    live(a, &e, 30.0);
    live(b, &e, 30.0);
    health_heart_attack(b, MI_LAD);
    for (int i = 0; i < 5 * 60 * 60; i++) {
        b->part[BP_CHEST].pain = 0.0f; /* the comparison is the muscle's, not the fright's */
        health_step(a, &e, 1.0 / 60.0);
        health_step(b, &e, 1.0 / 60.0);
    }
    CHECK(b->mi_dead == 0.0f && b->cv.edv - b->cv.esv < 0.9f * (a->cv.edv - a->cv.esv));
    CHECK(b->part[BP_LARM].pain > 2.0f && b->part[BP_HEAD].pain > 1.5f && b->part[BP_ABDOMEN].pain < 1.0f);
    float l[LEAD_COUNT] = {0};
    health_st_leads(b, l);
    CHECK(l[LEAD_V2] > 0.1f && l[LEAD_II] < 0.0f);
    /* A second clot while one artery is shut changes nothing. */
    health_heart_attack(b, MI_RCA);
    CHECK(b->mi_artery == MI_LAD && b->mi_min > 4.0f);
    mem_free(a);
    mem_free(b);
}

/* Once the artery opens the dying stops, the territory is stunned, the
 * pain and the ST elevation settle within hours. */
static void test_reopen(void)
{
    health_env e = calm_env();
    health *h = attack(63, MI_LCX);
    live(h, &e, 30.0 * 60.0);
    if (h->dead || health_heart_stopped(h)) {
        mem_free(h);
        return; /* the first hour's VF: test_population counts those */
    }
    h->mi_open = 1;
    h->stun = 0.0f;
    const float dead = h->mi_dead;
    live(h, &e, 1.0);
    live(h, &e, 3.0 * 3600.0);
    float l[LEAD_COUNT] = {0};
    health_st_leads(h, l);
    CHECK(h->mi_dead == dead && h->part[BP_CHEST].pain < 1.0f && fabsf(l[LEAD_V6]) < 0.05f);
    char buf[64] = {0};
    health_organ_status(h, ORG_HEART, buf, sizeof buf);
    CHECK(!strstr(buf, "INFARCT"));
    mem_free(h);
}

/* The hazards: about one in ten fibrillates in the first hour and few
 * after; the RCA's node blocks in the first hours only; few arteries open
 * on their own by four hours and about a third by a day. Integrated, not
 * sampled: a body-hour takes seconds to simulate. */
static void test_hazards(void)
{
    double vf1 = 0.0, vf2 = 0.0, block = 0.0, lad_block = 0.0;
    for (int s = 0; s < 3600; s++) {
        vf1 += (double)infarct_vf_rate((float)s / 60.0f);
        vf2 += (double)infarct_vf_rate(60.0f + (float)s / 60.0f);
    }
    for (int m = 0; m < 1440; m++) {
        block += 60.0 * (double)infarct_block_rate(MI_RCA, (float)m);
        lad_block += (double)infarct_block_rate(MI_LAD, (float)m);
    }
    const double p1 = 1.0 - exp(-vf1), p2 = 1.0 - exp(-vf2);
    CHECK(p1 > 0.08 && p1 < 0.13 && p2 < 0.5 * p1);
    CHECK(block > 0.5 && block < 2.0 && lad_block == 0.0);
    CHECK(infarct_block_rate(MI_RCA, 100.0f) > 0.0f && infarct_block_rate(MI_RCA, 800.0f) == 0.0f);
    const double r = (double)infarct_reopen_rate();
    CHECK(1.0 - exp(-r * 4 * 3600) < 0.15 && fabs(1.0 - exp(-r * 18 * 3600) - 0.35) < 0.1);
}

/* One body whose first hour fibrillated, found by seed: the hazard
 * reaches the rhythm. */
static void test_vf_body(void)
{
    health_env e = calm_env();
    int found = 0;
    for (uint32_t s = 0; s < 40 && !found; s++) {
        health *h = attack(8000u + s, MI_LCX);
        for (int i = 0; i < 6 * 60 && !found; i++) {
            live(h, &e, 1.0);
            found = h->rhythm == RHYTHM_VF;
        }
        mem_free(h);
    }
    CHECK(found);
}

/* Hard blows to the chest sometimes tear the LAD shut; light ones never. */
static void test_blow(void)
{
    int shut = 0, light = 0;
    for (uint32_t s = 0; s < 600; s++) {
        health *h = new_body(5000u + s);
        health_blunt(h, BP_CHEST, 25.0);
        shut += h->mi_artery == MI_LAD;
        CHECK(h->mi_artery == MI_NONE || h->mi_artery == MI_LAD);
        mem_free(h);
        h = new_body(6000u + s);
        health_blunt(h, BP_CHEST, 12.0);
        light += h->mi_artery != MI_NONE;
        mem_free(h);
    }
    CHECK(shut >= 5 && shut <= 40 && light == 0);
}

/* A wall that has died keeps the left ventricle weak after its artery
 * opens (a lower ejection fraction), but brings none of an arrest's scar
 * or its VF hazard. When the dead wall counted as scar, a body with 60%
 * of its front wall dead fibrillated about once an hour: half lived out
 * 40 minutes. */
static void test_dead_wall(void)
{
    health_env e = calm_env();
    health *a = new_body(64), *b = new_body(64);
    live(a, &e, 30.0);
    live(b, &e, 30.0);
    health_heart_attack(b, MI_LAD);
    b->mi_open = 1;
    b->mi_dead = 0.6f;
    for (int i = 0; i < 20 * 60 * 60; i++) {
        health_step(a, &e, 1.0 / 60.0);
        health_step(b, &e, 1.0 / 60.0);
    }
    const float ef_a = (a->cv.edv - a->cv.esv) / a->cv.edv, ef_b = (b->cv.edv - b->cv.esv) / b->cv.edv;
    CHECK(b->scar < 0.01f && ef_b < 0.9f * ef_a);
    int alive = 0;
    for (uint32_t s = 0; s < 5; s++) {
        health *h = new_body(9100u + s);
        health_heart_attack(h, MI_LAD);
        h->mi_open = 1;
        h->mi_dead = 0.6f;
        live(h, &e, 2400.0);
        alive += !h->dead && !health_heart_stopped(h);
        mem_free(h);
    }
    CHECK(alive == 5);
    mem_free(a);
    mem_free(b);
}

/* Two attacks stay alike to the bit. */
static void test_replay(void)
{
    health_env e = calm_env();
    health *a = attack(91, MI_LAD), *b = attack(91, MI_LAD);
    live(a, &e, 900.0);
    live(b, &e, 900.0);
    CHECK(same(a, b, sizeof *a));
    mem_free(a);
    mem_free(b);
}

void test_infarct_all(void)
{
    TEST_PART(test_territories);
    TEST_PART(test_leads);
    TEST_PART(test_rca_body);
    TEST_PART(test_lad_body);
    TEST_PART(test_reopen);
    TEST_PART(test_hazards);
    TEST_PART(test_vf_body);
    TEST_PART(test_blow);
    TEST_PART(test_dead_wall);
    TEST_PART(test_replay);
}

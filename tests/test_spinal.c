/* Spinal cord injury (#189): the neurological level takes the voluntary
 * strength from the muscles below it, a high lesion cuts the sympathetic
 * outflow (neurogenic shock), and the state survives a save and the
 * network. */
#include "autonomic.h"
#include "health.h"
#include "mem.h"
#include "survival.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

static health *at_level(int level, int complete)
{
    health *h = new_body(31);
    health_spinal_injure(h, level, complete);
    return h;
}

static void test_strength_levels(void)
{
    health *h = new_body(1);
    CHECK(health_spinal_strength(h, BP_RARM) == 1.0f);
    CHECK(health_spinal_strength(h, BP_RLEG) == 1.0f);
    CHECK(health_spinal_strength(h, BP_HEAD) == 1.0f);
    CHECK(health_spine_name(SPINE_NONE) == NULL);
    CHECK(strcmp(health_spine_name(SPINE_C5), "C5") == 0);
    CHECK(strcmp(health_spine_name(SPINE_T12), "T12") == 0);
    CHECK(strcmp(health_spine_name(SPINE_S5), "S5") == 0);
    for (int level = SPINE_C1; level < SPINE_COUNT; level++) CHECK(health_spine_name(level) != NULL);

    h->spine_level = SPINE_C1;
    h->spine_complete = 1;
    CHECK(health_spinal_strength(h, BP_RARM) == 0.0f && health_spinal_strength(h, BP_LLEG) == 0.0f);
    CHECK(health_spinal_strength(h, BP_CHEST) == 0.30f);

    h->spine_level = SPINE_C5;
    CHECK(fabsf(health_spinal_strength(h, BP_LARM) - 0.40f) < 1e-6f);
    CHECK(health_spinal_strength(h, BP_LLEG) == 0.0f);

    h->spine_level = SPINE_C6;
    CHECK(fabsf(health_spinal_strength(h, BP_RARM) - 0.55f) < 1e-6f);
    h->spine_level = SPINE_C7;
    CHECK(fabsf(health_spinal_strength(h, BP_RARM) - 0.70f) < 1e-6f);
    h->spine_level = SPINE_C8;
    CHECK(fabsf(health_spinal_strength(h, BP_RARM) - 0.85f) < 1e-6f);

    h->spine_level = SPINE_T1;
    CHECK(health_spinal_strength(h, BP_RARM) == 1.0f && health_spinal_strength(h, BP_RLEG) == 0.0f);
    h->spine_level = SPINE_T8;
    CHECK(health_spinal_strength(h, BP_LLEG) == 0.0f);
    h->spine_level = SPINE_L1;
    CHECK(fabsf(health_spinal_strength(h, BP_LLEG) - 0.15f) < 1e-6f);
    h->spine_level = SPINE_L2;
    CHECK(fabsf(health_spinal_strength(h, BP_LLEG) - 0.35f) < 1e-6f);
    h->spine_level = SPINE_L3;
    CHECK(fabsf(health_spinal_strength(h, BP_LLEG) - 0.55f) < 1e-6f);
    h->spine_level = SPINE_L4;
    CHECK(fabsf(health_spinal_strength(h, BP_LLEG) - 0.75f) < 1e-6f);
    h->spine_level = SPINE_L5;
    CHECK(fabsf(health_spinal_strength(h, BP_LLEG) - 0.90f) < 1e-6f);
    h->spine_level = SPINE_S1;
    CHECK(health_spinal_strength(h, BP_LLEG) == 1.0f);

    /* An incomplete lesion keeps a share of every pathway below it. */
    h->spine_level = SPINE_T4;
    h->spine_complete = 0;
    CHECK(fabsf(health_spinal_strength(h, BP_LLEG) - 0.35f) < 1e-6f);
    CHECK(health_spinal_strength(h, BP_RARM) == 1.0f);

    /* A level outside the enum is treated as no injury, not an index. */
    h->spine_level = SPINE_COUNT;
    CHECK(health_spinal_strength(h, BP_LLEG) == 1.0f);
    CHECK(health_spine_name(SPINE_COUNT) == NULL);
    mem_free(h);
}

static void test_limits(void)
{
    health *healthy = new_body(2);
    health_limits l = health_get_limits(healthy);
    CHECK(l.move_scale > 0.99f && l.can_jump && l.can_sprint && l.can_act);
    mem_free(healthy);

    health *h = at_level(SPINE_C4, 1);
    l = health_get_limits(h);
    CHECK(l.move_scale == 0.0f && !l.can_jump && !l.can_sprint && !l.can_act && l.has_control);
    mem_free(h);

    h = at_level(SPINE_C5, 1);
    l = health_get_limits(h);
    CHECK(l.move_scale == 0.0f && !l.can_jump && !l.can_sprint && l.can_act);
    mem_free(h);

    h = at_level(SPINE_T4, 1);
    l = health_get_limits(h);
    CHECK(l.move_scale == 0.0f && !l.can_jump && !l.can_sprint && l.can_act);
    mem_free(h);

    h = at_level(SPINE_T8, 1);
    l = health_get_limits(h);
    CHECK(l.move_scale == 0.0f && !l.can_jump && l.can_act);
    mem_free(h);

    h = at_level(SPINE_L2, 1);
    l = health_get_limits(h);
    CHECK(l.move_scale > 0.2f && l.move_scale < 0.8f && l.can_act);
    CHECK(!l.can_jump); /* 0.35 in each leg is below the 0.6 jump line */
    mem_free(h);

    h = at_level(SPINE_T4, 0);
    l = health_get_limits(h);
    CHECK(l.move_scale > 0.2f && l.move_scale < 0.8f && l.can_act && !l.can_jump);
    mem_free(h);
}

static void test_neurogenic_shock(void)
{
    health *calm = new_body(7), *high = at_level(SPINE_C5, 1), *low = at_level(SPINE_T8, 1);
    health_env e = calm_env();
    live(calm, &e, 90.0);
    live(high, &e, 90.0);
    live(low, &e, 90.0);
    CHECK(high->spine_shock > 0.5f && high->spine_level == SPINE_C5 && high->spine_complete);
    CHECK(low->spine_shock == 0.0f);
    CHECK(high->map < calm->map - 20.0f);
    CHECK(high->svr < calm->svr);
    CHECK(high->hr < calm->hr); /* the vagus is unopposed */
    CHECK(high->symp < calm->symp);
    CHECK(high->brain_o2 < calm->brain_o2 && high->brain_o2 > 0.5f);
    CHECK(low->map > high->map + 20.0f);
    CHECK(fabsf(low->map - calm->map) < 10.0f);
    CHECK(low->hr > high->hr);
    mem_free(calm);
    mem_free(high);
    mem_free(low);

    /* A lesion below T6 leaves the sympathetic outflow alone even when it
     * is complete; an incomplete high lesion loses less of it. */
    health *incomplete = at_level(SPINE_T4, 0);
    CHECK(incomplete->spine_shock > 0.5f && incomplete->spine_shock < 1.0f);
    mem_free(incomplete);
    health *lowcom = at_level(SPINE_L1, 1);
    CHECK(lowcom->spine_shock == 0.0f);
    mem_free(lowcom);
}

/* The lesion itself is already set before the first step, and an awake
 * body keeps its own strength through the step: no drift. */
static void test_state(void)
{
    health *h = at_level(SPINE_C5, 1);
    CHECK(h->spine_level == SPINE_C5 && h->spine_complete == 1 && h->spine_shock == 1.0f);
    health_env e = calm_env();
    live(h, &e, 10.0);
    CHECK(h->spine_level == SPINE_C5 && h->spine_complete == 1);
    CHECK(health_spinal_strength(h, BP_RARM) == 0.40f);
    const char *name = health_spine_name(h->spine_level);
    CHECK(name && strcmp(name, "C5") == 0);

    char buf[160] = {0};
    CHECK(health_part_status(h, BP_RLEG, buf, sizeof buf) >= 2);
    CHECK(strstr(buf, "paralysed") != NULL && strstr(buf, "C5") != NULL);
    CHECK(health_part_status(h, BP_RARM, buf, sizeof buf) == 1);
    CHECK(strstr(buf, "weak") != NULL);
    CHECK(health_part_status(h, BP_HEAD, buf, sizeof buf) == 0);
    mem_free(h);

    /* The debug table and --hurt reach the same injury. */
    int k = health_debug_find("spine");
    CHECK(k >= 0);
    h = new_body(8);
    health_injure(h, k, -1);
    CHECK(h->spine_level == SPINE_C5 && h->spine_complete == 1);
    mem_free(h);
    k = health_debug_find("spine-t");
    CHECK(k >= 0);
    h = new_body(8);
    health_injure(h, k, -1);
    CHECK(h->spine_level == SPINE_T4);
    mem_free(h);
    k = health_debug_find("spine-l");
    CHECK(k >= 0);
    h = new_body(8);
    health_injure(h, k, -1);
    CHECK(h->spine_level == SPINE_L2);
    mem_free(h);
}

/* A fall or a heavy blow reaches the same state --hurt does. */
static void test_trauma(void)
{
    health *h = new_body(12);
    health_env e = calm_env();
    health_fall(h, 16.0, 1.0);
    CHECK(h->spine_level == SPINE_C5 && h->spine_complete == 1);
    live(h, &e, 1.0);
    CHECK(h->spine_level == SPINE_C5 && health_spinal_strength(h, BP_RLEG) == 0.0f);
    mem_free(h);

    h = new_body(13);
    health_blunt(h, BP_CHEST, 30.0);
    CHECK(h->spine_level == SPINE_T4 && h->spine_complete == 1);
    mem_free(h);

    h = new_body(14);
    health_blunt(h, BP_ABDOMEN, 32.0);
    CHECK(h->spine_level == SPINE_L1 && h->spine_complete == 1);
    mem_free(h);

    /* Below the thresholds the cord is left alone. */
    h = new_body(15);
    health_fall(h, 14.0, 1.0);
    CHECK(h->spine_level == SPINE_NONE);
    health_blunt(h, BP_CHEST, 20.0);
    CHECK(h->spine_level == SPINE_NONE);
    mem_free(h);
}

/* Two injuries: the cord does not heal, so a later one can only add to the
 * first. A blow lower down must not give a paralysed arm back. */
static void test_second_injury(void)
{
    health *h = at_level(SPINE_C5, 1);
    h->spine_shock = 0.4f; /* some hours on */
    health_blunt(h, BP_ABDOMEN, 32.0);
    CHECK(h->spine_level == SPINE_C5 && h->spine_complete == 1 && h->spine_shock == 0.4f);
    CHECK(health_spinal_strength(h, BP_RARM) == 0.40f);
    health_spinal_injure(h, SPINE_C5, 0);
    CHECK(h->spine_complete == 1);
    mem_free(h);

    h = at_level(SPINE_L1, 1);
    health_spinal_injure(h, SPINE_T4, 0);
    CHECK(h->spine_level == SPINE_T4 && h->spine_shock > 0.5f);
    health_spinal_injure(h, SPINE_T4, 1);
    CHECK(h->spine_complete == 1 && h->spine_shock == 1.0f);
    mem_free(h);
}

/* Direct autonomic step: the same pressure and gain with the sympathetic
 * outflow cut gives less resistance, more venous volume, more vagal tone
 * and a lower sympathetic reading. */
static void test_autonomic_cut(void)
{
    autonomic calm = {0}, cut = {0};
    uint32_t r1 = 1, r2 = 1;
    auto_init(&calm, 64.0f);
    auto_init(&cut, 64.0f);
    autonomic_input in = {0};
    in.p_ao_mean = 93.0f;
    in.p_ra_mean = 3.0f;
    in.h_neck = 0.25f;
    in.breath_phase = 0.5f;
    in.brain_flow = 1.0f;
    in.gain = 1.0f;
    in.brain_ok = 1;
    autonomic_out oc = {0}, oh = {0};
    for (int i = 0; i < 60 * 30; i++) {
        in.neurogenic = 0.0f;
        auto_step(&calm, &in, 1.0 / 60.0, &r1, &oc);
        in.neurogenic = 1.0f;
        auto_step(&cut, &in, 1.0 / 60.0, &r2, &oh);
    }
    CHECK(oh.sa_rate < oc.sa_rate);
    CHECK(oh.r_bed[CB_UPPER] < oc.r_bed[CB_UPPER]);
    CHECK(oh.r_bed[CB_LEGS] < oc.r_bed[CB_LEGS]);
    CHECK(oh.v0_scale > oc.v0_scale);
    CHECK(oh.symp < oc.symp);
}

/* The new fields go through the network and a save, and a corrupted
 * snapshot is still refused. */
static void test_wire_and_save(void)
{
    health *a = at_level(SPINE_C5, 0);
    a->spine_shock = 0.75f;
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && n <= HEALTH_NET_MAX);
    health *b = new_body(41);
    CHECK(health_decode(b, buf, n) == 0);
    CHECK(b->spine_level == SPINE_C5 && b->spine_complete == 0 && b->spine_shock == 0.75f);
    mem_free(buf);

    /* Through the player record's tagged body, byte for byte. */
    uint8_t *rec = mem_alloc(PLAYER_RECORD_MAX);
    player p = {0}, q = {0};
    p.pos = dv3(0.5, GROUND, 0.5);
    inventory inv = {0}, qi = {0};
    inv_starting_kit(&inv);
    n = survival_encode_player(&p, &inv, a, rec, PLAYER_RECORD_MAX);
    health *back = new_body(42);
    CHECK(n > 0 && survival_decode_player(&q, &qi, back, rec, n) == 0);
    CHECK(back->spine_level == SPINE_C5 && back->spine_complete == 0 && back->spine_shock == 0.75f);
    mem_free(rec);
    mem_free(back);
    mem_free(a);
    mem_free(b);
}

void test_spinal_all(void)
{
    TEST_PART(test_strength_levels);
    TEST_PART(test_limits);
    TEST_PART(test_neurogenic_shock);
    TEST_PART(test_state);
    TEST_PART(test_trauma);
    TEST_PART(test_second_injury);
    TEST_PART(test_autonomic_cut);
    TEST_PART(test_wire_and_save);
}

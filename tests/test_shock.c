/* Electric shock (shock.c, health_electrocute): the path's impedance and
 * heart-current factors, the fibrillation and let-go currents, the
 * vulnerable window of a short shock, a lightning impulse's asystole and
 * apnoea, burns at the contacts, and exact replay. */
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

#define VF_SIGMA_Z (2.576 * 0.35) /* ln of the 50% current over the 0.5% one */

static health *varied(uint32_t seed)
{
    health *h = mem_alloc(sizeof *h);
    health_init_varied(h, seed);
    return h;
}

/* Heart-current factors as the open paper tabulates the standard's. */
static void test_factors(void)
{
    CHECK(shock_heart_factor(BP_LARM, SHOCK_FEET) == 1.0 && shock_heart_factor(BP_LARM, BP_LLEG) == 1.0);
    CHECK(shock_heart_factor(BP_RARM, SHOCK_FEET) == 0.8);
    CHECK(shock_heart_factor(BP_LARM, BP_RARM) == 0.4 && shock_heart_factor(BP_RARM, BP_LARM) == 0.4);
    CHECK(shock_heart_factor(BP_LLEG, BP_RLEG) == 0.04);
    CHECK(shock_heart_factor(BP_CHEST, BP_LARM) == 1.5 && shock_heart_factor(BP_RARM, BP_CHEST) == 1.3);
    CHECK(shock_heart_factor(BP_ABDOMEN, BP_LARM) == 0.7 && shock_heart_factor(BP_ABDOMEN, BP_RARM) == 0.3);
    /* No path: the same part twice, a foot against both feet, an unknown part. */
    CHECK(shock_heart_factor(BP_LARM, BP_LARM) == 0.0 && shock_heart_factor(BP_LLEG, SHOCK_FEET) == 0.0);
    CHECK(shock_heart_factor(BP_LARM, 99) == 0.0 && shock_body_ohm(230.0, BP_LARM, BP_LARM, 0, 0.0) == 0.0);
}

/* Skin falls with voltage and wetness, the body inside does not. */
static void test_impedance(void)
{
    double dry25 = shock_body_ohm(25.0, BP_LARM, SHOCK_FEET, 0, 0.0);
    double dry230 = shock_body_ohm(230.0, BP_LARM, SHOCK_FEET, 0, 0.0);
    double dry700 = shock_body_ohm(700.0, BP_LARM, SHOCK_FEET, 0, 0.0);
    double wet230 = shock_body_ohm(230.0, BP_LARM, SHOCK_FEET, 1, 0.0);
    double soak = shock_body_ohm(230.0, BP_LARM, SHOCK_FEET, 2, 0.0);
    CHECK(dry25 > 5000.0 && dry25 < 15000.0);
    CHECK(dry230 > 1000.0 && dry230 < 3000.0 && dry230 < dry25);
    CHECK(dry700 < 400.0); /* the skin has gone */
    CHECK(wet230 < 0.5 * dry230 && wet230 > soak);
    CHECK(soak > 300.0 && soak < 400.0); /* water: 300 to 400 ohm hand to foot */
    /* Two feet beat one; a moister (low z) body conducts better; the same
     * body gives the same ohms. */
    CHECK(shock_body_ohm(100.0, BP_LARM, SHOCK_FEET, 0, 0.0) < shock_body_ohm(100.0, BP_LARM, BP_LLEG, 0, 0.0));
    CHECK(shock_body_ohm(100.0, BP_LARM, SHOCK_FEET, 0, -1.6) < shock_body_ohm(100.0, BP_LARM, SHOCK_FEET, 0, 1.6));
    CHECK(shock_body_ohm(100.0, BP_LARM, SHOCK_FEET, 0, 0.3) == shock_body_ohm(100.0, BP_LARM, SHOCK_FEET, 0, 0.3));
}

/* Dalziel's 0.5% line, direct current, frequency, and the lognormal around it. */
static void test_thresholds(void)
{
    CHECK(fabs(shock_vf_threshold_a(50.0, 50.0, 1.0) - 0.116) < 1e-9);
    CHECK(fabs(shock_vf_threshold_a(70.0, 50.0, 1.0) - 0.157) < 1e-9);
    CHECK(shock_vf_threshold_a(90.0, 50.0, 1.0) > shock_vf_threshold_a(60.0, 50.0, 1.0));
    CHECK(fabs(shock_vf_threshold_a(70.0, 50.0, 0.25) / shock_vf_threshold_a(70.0, 50.0, 1.0) - 2.0) < 1e-9);
    /* Past 5 s the line stops falling: ~50 mA for a long shock. */
    CHECK(shock_vf_threshold_a(50.0, 50.0, 60.0) == shock_vf_threshold_a(50.0, 50.0, 5.0));
    CHECK(fabs(shock_vf_threshold_a(50.0, 50.0, 5.0) - 0.0519) < 0.001);
    /* Direct current: the same under 0.2 s, three times past 2 s. */
    CHECK(shock_vf_threshold_a(70.0, 0.0, 0.1) == shock_vf_threshold_a(70.0, 50.0, 0.1));
    CHECK(fabs(shock_vf_threshold_a(70.0, 0.0, 3.0) / shock_vf_threshold_a(70.0, 50.0, 3.0) - 3.0) < 1e-9);
    double mid = shock_vf_threshold_a(70.0, 0.0, 0.6) / shock_vf_threshold_a(70.0, 50.0, 0.6);
    CHECK(mid > 1.5 && mid < 2.0);
    /* Higher frequency needs more current; 50 and 60 Hz are the data. */
    CHECK(shock_vf_threshold_a(70.0, 1000.0, 1.0) > 2.5 * shock_vf_threshold_a(70.0, 60.0, 1.0));
    CHECK(shock_vf_threshold_a(70.0, 60.0, 1.0) == shock_vf_threshold_a(70.0, 50.0, 1.0));
    /* 0.5% at the line, a half at 2.5 times, and growing with current. */
    double th = shock_vf_threshold_a(70.0, 50.0, 1.0);
    CHECK(fabs(shock_vf_risk(th, 70.0, 50.0, 1.0) - 0.005) < 1e-4);
    CHECK(fabs(shock_vf_risk(th * exp(VF_SIGMA_Z), 70.0, 50.0, 1.0) - 0.5) < 1e-6);
    CHECK(shock_vf_risk(0.5 * th, 70.0, 50.0, 1.0) < 1e-4 && shock_vf_risk(10.0 * th, 70.0, 50.0, 1.0) > 0.999);
    CHECK(shock_vf_risk(0.0, 70.0, 50.0, 1.0) == 0.0);
    /* An impulse's standstill: even odds at 2 A. */
    CHECK(fabs(shock_standstill_risk(2.0) - 0.5) < 1e-9 && shock_standstill_risk(0.1) < 1e-6 &&
          shock_standstill_risk(1000.0) > 0.999 && shock_standstill_risk(0.0) == 0.0);
}

/* VF over many bodies for one current. */
static int vf_count(double amps_scale, double hz, double seconds, int from, int to, int n)
{
    health_env e = calm_env();
    int vf = 0;
    for (int i = 0; i < n; i++) {
        health *h = varied((uint32_t)(900 + i));
        live(h, &e, 1.0);
        /* Whatever the body's mass, the current is a multiple of its own 50% line. */
        double amps = amps_scale * shock_vf_threshold_a((double)h->base.mass, hz, seconds) * exp(VF_SIGMA_Z) /
                      fmax(shock_heart_factor(from, to), 1e-9);
        health_shock_amps(h, amps, hz, seconds, from, to);
        if (h->rhythm == RHYTHM_VF) {
            CHECK(!health_rhythm_perfusing(h->rhythm) && h->cause == DEATH_CARDIAC);
            vf++;
        }
        mem_free(h);
    }
    return vf;
}

static void test_vf_rates(void)
{
    /* Under the 0.5% line (here 0.5 of it, a tenth of the 50% one) never. */
    CHECK(vf_count(0.2, 50.0, 2.0, BP_LARM, SHOCK_FEET, 300) == 0);
    /* At the 50% line for two seconds: about half. */
    int half = vf_count(1.0, 50.0, 2.0, BP_LARM, SHOCK_FEET, 300);
    CHECK(half > 110 && half < 190);
    /* Well above it: nearly all. */
    CHECK(vf_count(3.0, 50.0, 2.0, BP_LARM, SHOCK_FEET, 100) > 95);
}

/* The same body current through a longer way round the heart is safer;
 * direct current needs more than alternating. */
static void test_path_and_dc(void)
{
    health_env e = calm_env();
    int lh = 0, hh = 0, rh = 0, dc = 0;
    for (int i = 0; i < 200; i++) {
        for (int k = 0; k < 4; k++) {
            health *h = varied((uint32_t)(1500 + i));
            live(h, &e, 1.0);
            double amps = shock_vf_threshold_a((double)h->base.mass, 50.0, 2.0) * exp(VF_SIGMA_Z);
            if (k == 0) health_shock_amps(h, amps, 50.0, 2.0, BP_LARM, SHOCK_FEET);
            if (k == 1) health_shock_amps(h, amps, 50.0, 2.0, BP_LARM, BP_RARM);
            if (k == 2) health_shock_amps(h, amps, 50.0, 2.0, BP_RARM, SHOCK_FEET);
            if (k == 3) health_shock_amps(h, amps, 0.0, 2.0, BP_LARM, SHOCK_FEET);
            int vf = h->rhythm == RHYTHM_VF;
            lh += k == 0 && vf;
            hh += k == 1 && vf;
            rh += k == 2 && vf;
            dc += k == 3 && vf;
            mem_free(h);
        }
    }
    CHECK(lh > 70 && lh < 130);
    CHECK(rh < lh && hh < rh); /* 0.8 and 0.4 of the left hand's */
    CHECK(hh < 10 && dc < 5);
}

/* A shock shorter than a beat only fibrillates the heart when it spans
 * the moment 10-30 ms before the T wave's peak. */
static void test_vulnerable_window(void)
{
    health_env e = calm_env();
    int in = 0, out = 0, edge = 0;
    for (int i = 0; i < 40; i++) {
        for (int k = 0; k < 3; k++) {
            health *h = new_body((uint32_t)(300 + i));
            live(h, &e, 1.0);
            double peak = 0.04 + 0.25 * sqrt(60.0 / fmax((double)h->hr, 1.0));
            /* A shock of 5 ms at 20 A: a certain VF if it lands. */
            double since = k == 0 ? peak - 0.02 : (k == 1 ? peak + 0.3 : peak - 0.05);
            h->last_r = h->t - since;
            health_shock_amps(h, 20.0, 50.0, 0.005, BP_LARM, SHOCK_FEET);
            int vf = h->rhythm == RHYTHM_VF;
            in += k == 0 && vf;
            out += k == 1 && vf;
            edge += k == 2 && vf;
            if (k != 0) CHECK(h->rhythm == RHYTHM_SINUS);
            mem_free(h);
        }
    }
    CHECK(in == 40 && out == 0 && edge == 0);
}

/* A lightning impulse: asystole and apnoea, the heart back by itself in
 * seconds to a minute, the breathing not. */
static void test_lightning(void)
{
    health_env e = calm_env();
    int restarted = 0, apnoeic = 0;
    for (int i = 0; i < 12; i++) {
        health *h = new_body((uint32_t)(700 + i));
        live(h, &e, 1.0);
        CHECK(health_lightning(h, 2000.0, 2e-4, BP_LARM, SHOCK_FEET) == 1);
        CHECK(h->rhythm == RHYTHM_ASYSTOLE && h->sa_stun >= 5.0f && h->sa_stun <= 60.0f && h->resp_stun >= 120.0f);
        live(h, &e, 1.0);
        CHECK(h->rhythm == RHYTHM_ASYSTOLE && !h->breathing && !h->dead);
        live(h, &e, 61.0);
        restarted += h->rhythm == RHYTHM_SINUS;
        apnoeic += !h->breathing;
        mem_free(h);
    }
    CHECK(restarted == 12 && apnoeic == 12);

    /* A small side flash is no impulse of that class. */
    health *h = new_body(5);
    live(h, &e, 1.0);
    health_lightning(h, 0.3, 2e-4, BP_LARM, SHOCK_FEET);
    CHECK(h->rhythm == RHYTHM_SINUS && h->resp_stun < 1.0f && h->sa_stun == 0.0f);
    mem_free(h);

    /* An ordinary shock never stops the heart this way. */
    h = new_body(6);
    live(h, &e, 1.0);
    health_shock_amps(h, 3.0, 0.0, 0.5, BP_LARM, SHOCK_FEET);
    CHECK(h->rhythm != RHYTHM_ASYSTOLE);
    mem_free(h);
}

/* No breath for minutes ends in a hypoxic arrest, from about six
 * minutes on; a shorter apnoea ends in breathing again. */
static void test_apnoea_arrest(void)
{
    health_env e = calm_env();
    int long_apnoea = 0, short_apnoea = 0;
    for (int i = 0; i < 10; i++) {
        health *h = new_body((uint32_t)(800 + i));
        live(h, &e, 1.0);
        health_lightning(h, 2000.0, 2e-4, BP_LARM, SHOCK_FEET);
        const float rs = h->resp_stun;
        live(h, &e, 380.0);
        const int arrested = !health_rhythm_perfusing(h->rhythm) || h->dead;
        if (rs > 480.0f) {
            long_apnoea++;
            CHECK(arrested && !h->breathing);
        } else if (rs < 300.0f) {
            short_apnoea++;
            CHECK(!arrested && h->breathing);
        }
        mem_free(h);
    }
    CHECK(long_apnoea >= 3 && short_apnoea >= 3);
}

/* Contacts burn with current and time; a trickle leaves nothing. */
static void test_burns(void)
{
    health_env e = calm_env();
    health *h = new_body(11);
    live(h, &e, 1.0);
    health_shock_amps(h, 0.001, 50.0, 5.0, BP_LARM, SHOCK_FEET);
    for (int p = 0; p < BP_COUNT; p++) CHECK(h->part[p].burn_omega == 0.0f && h->part[p].burn == 0);
    mem_free(h);

    float om[3] = {0};
    const double amps[3] = {4.0, 4.0, 5.0}, secs[3] = {1.5, 2.0, 2.0};
    for (int k = 0; k < 3; k++) {
        h = new_body(11);
        health_shock_amps(h, amps[k], 50.0, secs[k], BP_LARM, BP_RARM);
        om[k] = h->part[BP_LARM].burn_omega;
        CHECK(h->part[BP_LARM].burn_omega == h->part[BP_RARM].burn_omega); /* entry and exit alike */
        CHECK(h->part[BP_CHEST].burn_omega == 0.0f && h->part[BP_LLEG].burn_omega == 0.0f);
        mem_free(h);
    }
    CHECK(om[0] > 0.0f && om[1] > om[0] && om[2] > om[1]);

    /* Hand to feet: a burn on the hand and on each sole, a log line. */
    h = new_body(11);
    health_shock_amps(h, 12.0, 50.0, 3.0, BP_LARM, SHOCK_FEET);
    CHECK(h->part[BP_LARM].burn >= 1 && h->part[BP_LLEG].burn >= 1 && h->part[BP_RLEG].burn >= 1);
    CHECK(h->part[BP_RARM].burn == 0 && h->part[BP_CHEST].burn == 0);
    mem_free(h);

    /* Dry mains for a second warms the hand but does not burn it; a
     * thousand volts breaks the skin down and drives amps through it. */
    h = new_body(11);
    health_electrocute(h, 230.0, 50.0, 1.0, BP_LARM, SHOCK_FEET, 0);
    CHECK(h->part[BP_LARM].burn == 0 && h->part[BP_LARM].burn_omega == 0.0f);
    mem_free(h);
    h = new_body(11);
    health_electrocute(h, 1000.0, 50.0, 3.0, BP_LARM, SHOCK_FEET, 0);
    CHECK(h->part[BP_LARM].burn >= 2 && h->part[BP_LLEG].burn == 0); /* the soles spread it */
    mem_free(h);
}

/* The grip: held shut from the body's let-go current up, only by a hand. */
static void test_letgo(void)
{
    health_env e = calm_env();
    health *h = new_body(21);
    double lg = health_letgo_current(h, 50.0);
    CHECK(lg > 0.006 && lg < 0.024);
    CHECK(health_letgo_current(h, 0.0) > 4.0 * lg);
    CHECK(health_shock_amps(h, 0.99 * lg, 50.0, 0.1, BP_LARM, SHOCK_FEET) == 0);
    CHECK(health_shock_amps(h, 1.01 * lg, 50.0, 0.1, BP_LARM, SHOCK_FEET) == 1);
    CHECK(health_shock_amps(h, 1.01 * lg, 50.0, 0.1, BP_RARM, BP_LARM) == 1);
    CHECK(health_shock_amps(h, 10.0 * lg, 50.0, 0.1, BP_CHEST, SHOCK_FEET) == 0);
    CHECK(health_shock_amps(h, 1.01 * lg, 0.0, 0.1, BP_LARM, SHOCK_FEET) == 0); /* DC lets go at more */
    mem_free(h);
    /* The extremes of the population span the 6 to 24 mA of the data. */
    CHECK(fabs(shock_letgo_a(50.0, -2.576) - 0.006) < 1e-4 && fabs(shock_letgo_a(50.0, 2.576) - 0.024) < 4e-4);
    (void)e;
}

/* The mains through a body: a jolt, pain, the grip, the chest locked
 * past 18 mA; nothing for a tiny current. */
static void test_effects(void)
{
    health_env e = calm_env();
    health *h = new_body(31);
    live(h, &e, 1.0);
    CHECK(health_electrocute(h, 230.0, 50.0, 1.0, BP_LARM, SHOCK_FEET, 0) == 1);
    CHECK(h->hurt_flash > 0.3f && h->part[BP_LARM].pain_spike > 5.0f && h->part[BP_LLEG].pain_spike > 5.0f);
    CHECK(h->resp_stun >= 1.0f);
    live(h, &e, 0.1);
    CHECK(!h->breathing);
    live(h, &e, 1.5);
    CHECK(h->resp_stun == 0.0f);
    mem_free(h);

    h = new_body(31);
    live(h, &e, 1.0);
    float flash = h->hurt_flash;
    CHECK(health_shock_amps(h, 0.0002, 50.0, 1.0, BP_LARM, SHOCK_FEET) == 0);
    CHECK(h->hurt_flash == flash && h->part[BP_LARM].pain_spike == 0.0f && h->resp_stun == 0.0f);
    /* The foot-to-foot path misses the chest: no locked breathing at 20 mA. */
    health_shock_amps(h, 0.02, 50.0, 1.0, BP_LLEG, BP_RLEG);
    CHECK(h->resp_stun == 0.0f);
    /* A dead body, no voltage and no path do nothing. */
    CHECK(health_electrocute(h, 0.0, 50.0, 1.0, BP_LARM, SHOCK_FEET, 0) == 0);
    CHECK(health_electrocute(h, 230.0, 50.0, 1.0, BP_LARM, BP_LARM, 0) == 0);
    CHECK(health_electrocute(h, 230.0, 50.0, 0.0, BP_LARM, SHOCK_FEET, 0) == 0);
    h->dead = 1;
    CHECK(health_electrocute(h, 230.0, 50.0, 1.0, BP_LARM, SHOCK_FEET, 0) == 0);
    mem_free(h);

    /* Wet skin turns the same mains into far more current: more VF. */
    int dry_vf = 0, wet_vf = 0;
    for (int i = 0; i < 150; i++) {
        for (int wet = 0; wet < 2; wet++) {
            health *b = varied((uint32_t)(2000 + i));
            live(b, &e, 1.0);
            health_electrocute(b, 230.0, 50.0, 2.0, BP_LARM, SHOCK_FEET, wet);
            if (b->rhythm == RHYTHM_VF) {
                if (wet) wet_vf++;
                else dry_vf++;
            }
            mem_free(b);
        }
    }
    CHECK(wet_vf > dry_vf + 20);
}

/* The two debug entries, after the original ten, and what they do. */
static void test_debug_entries(void)
{
    int ac = health_debug_find("shock-ac"), lt = health_debug_find("lightning");
    CHECK(ac == 44 && lt == 45 && HEALTH_DEBUG_COUNT == 46);
    CHECK(health_debug_find("bleed") == 0 && health_debug_find("infection") == 9);
    health_env e = calm_env();
    health *h = new_body(41);
    live(h, &e, 1.0);
    health_injure(h, ac, BP_LARM);
    CHECK(h->part[BP_LARM].pain_spike > 5.0f);
    health_injure(h, lt, -1);
    CHECK(h->rhythm == RHYTHM_ASYSTOLE && h->part[BP_LARM].burn >= 2);
    mem_free(h);
}

/* Two identical bodies and shocks end identical, byte for byte. */
static void test_replay(void)
{
    health_env e = calm_env();
    health *a = varied(77), *b = varied(77);
    for (int k = 0; k < 2; k++) {
        health *h = k ? b : a;
        live(h, &e, 2.0);
        health_electrocute(h, 230.0, 50.0, 0.3, BP_LARM, SHOCK_FEET, 1);
        live(h, &e, 5.0);
        health_lightning(h, 3000.0, 3e-4, BP_CHEST, SHOCK_FEET);
        live(h, &e, 90.0);
    }
    static uint8_t ea[HEALTH_NET_MAX], eb[HEALTH_NET_MAX];
    size_t na = health_encode(a, ea, sizeof ea), nb = health_encode(b, eb, sizeof eb);
    CHECK(na > 0 && na == nb && memcmp(ea, eb, na) == 0);
    CHECK(a->sa_stun == b->sa_stun && a->resp_stun == b->resp_stun && a->rng == b->rng);
    mem_free(a);
    mem_free(b);
}

void test_shock_all(void)
{
    TEST_PART(test_factors);
    TEST_PART(test_impedance);
    TEST_PART(test_thresholds);
    TEST_PART(test_vf_rates);
    TEST_PART(test_path_and_dc);
    TEST_PART(test_vulnerable_window);
    TEST_PART(test_lightning);
    TEST_PART(test_apnoea_arrest);
    TEST_PART(test_burns);
    TEST_PART(test_letgo);
    TEST_PART(test_effects);
    TEST_PART(test_debug_entries);
    TEST_PART(test_replay);
}

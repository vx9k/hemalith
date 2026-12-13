/* The transcutaneous pacer (pacer.c, the demand pacer in conduction.c and
 * the PACE knob position in health.c): the capture threshold and what
 * raises it, the device's steps, demand timing, capture or its absence in
 * a body in complete heart block, the spike on the trace, the twitch and
 * the pain of each pulse, the controls, and exact replay. */
#include "hud.h"
#include "mem.h"
#include "test_util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define TICK (1.0 / 60.0)

/* A healthy 75 kg heart captures in the 40-80 mA band; everything that
 * sickens the muscle, and a bigger chest, raises it. */
static void test_threshold(void)
{
    const pacer_heart well = {75.0f, 0.0f, 4.2f, 1.0f, 0.0f, 0.0f};
    const float base = pacer_threshold(&well);
    CHECK(base > 40.0f && base < 80.0f && fabsf(base - 60.0f) < 0.01f);
    pacer_heart p = well;
    p.mass = 90.0f;
    CHECK(pacer_threshold(&p) > base);
    p.mass = 60.0f;
    CHECK(pacer_threshold(&p) < base);
    p = well;
    p.ischemia = 2.0f;
    CHECK(pacer_threshold(&p) > 1.2f * base);
    p = well;
    p.potassium = 7.5f;
    CHECK(pacer_threshold(&p) > 1.2f * base);
    p = well;
    p.lactate = 14.0f;
    CHECK(pacer_threshold(&p) > 1.2f * base);
    p = well;
    p.stun = 1.0f;
    p.scar = 0.3f;
    CHECK(pacer_threshold(&p) > 2.0f * base);
    /* Far outside the body's range it stays finite. */
    p = well;
    p.mass = 1e6f;
    p.ischemia = 1e6f;
    CHECK(isfinite(pacer_threshold(&p)));
}

/* The dials step and hold at their stops; a reading between steps snaps. */
static void test_steps(void)
{
    CHECK(pacer_step_ma(0.0f, 1) == 5.0f && pacer_step_ma(0.0f, -1) == 0.0f);
    CHECK(pacer_step_ma(PACER_MA_MAX, 1) == PACER_MA_MAX && pacer_step_ma(62.0f, 0) == 60.0f);
    CHECK(pacer_step_ma(-10.0f, 0) == 0.0f && pacer_step_ma(1000.0f, -1) == PACER_MA_MAX - PACER_MA_STEP);
    CHECK(pacer_step_rate(70.0f, 1) == 80.0f && pacer_step_rate(70.0f, -1) == 60.0f);
    CHECK(pacer_step_rate(PACER_RATE_MIN, -1) == PACER_RATE_MIN &&
          pacer_step_rate(PACER_RATE_MAX, 1) == PACER_RATE_MAX);
    CHECK(pacer_step_rate(0.0f, 0) == PACER_RATE_MIN && pacer_step_rate(74.0f, 0) == 70.0f);
}

/* The chest twitches well before the heart captures; the pain grows with
 * the current, to about 6 of 10 at a volunteer's threshold. */
static void test_muscle(void)
{
    CHECK(pacer_twitch(0.0f) == 0.0f && pacer_twitch(10.0f) == 0.0f);
    CHECK(pacer_twitch(30.0f) > 0.0f && pacer_twitch(30.0f) < pacer_twitch(50.0f) && pacer_twitch(70.0f) == 1.0f);
    CHECK(pacer_pain(0.0f) == 0.0f && pacer_pain(40.0f) < pacer_pain(80.0f));
    CHECK(fabsf(pacer_pain(80.0f) - 5.8f) < 0.01f && pacer_pain(PACER_MA_MAX) <= 10.0f);
}

/* Ventricular beats and pacing pulses over n ticks of conduction. */
static void run_cond(conduction *k, const conduction_input *in, int n, int *beats, int *pulses, int *paced)
{
    double t = 0.0, last = k->last_pace;
    *beats = *pulses = *paced = 0;
    for (int i = 0; i < n; i++) {
        const int fired = cond_step(k, in, t, TICK);
        *beats += fired;
        if (k->last_pace != last) (*pulses)++;
        if (fired && k->paced) (*paced)++;
        last = k->last_pace;
        t += TICK;
    }
}

/* Demand pacing: in complete heart block a capturing pacer at 70 takes
 * over from the 36-a-minute escape; one that does not capture only adds
 * its pulses, one 0.86 s after each escape beat, before the next resets
 * it; a sinus rhythm faster than the set rate holds it back altogether;
 * off, there are none. */
static void test_cond_demand(void)
{
    conduction k;
    conduction_input in = {0};
    in.sa_rate = 80.0f;
    in.av_delay = 0.16f;
    in.rhythm = RHYTHM_AVB3;
    in.pace_rate = 70.0f;
    in.pace_capture = 1;
    int beats = 0, pulses = 0, paced = 0;
    cond_init(&k);
    k.rng = 3u;
    run_cond(&k, &in, 3600, &beats, &pulses, &paced);
    CHECK(beats >= 69 && beats <= 71 && paced >= 69 && pulses == beats);

    cond_init(&k);
    k.rng = 3u;
    in.pace_capture = 0;
    run_cond(&k, &in, 3600, &beats, &pulses, &paced);
    CHECK(beats >= 30 && beats <= 40 && paced == 0 && abs(pulses - beats) <= 1);

    cond_init(&k);
    k.rng = 3u;
    in.rhythm = RHYTHM_SINUS;
    in.pace_rate = 60.0f;
    in.pace_capture = 1;
    run_cond(&k, &in, 3600, &beats, &pulses, &paced);
    CHECK(beats >= 78 && beats <= 82 && pulses == 0 && paced == 0);

    in.rhythm = RHYTHM_AVB3;
    in.pace_rate = 0.0f;
    run_cond(&k, &in, 600, &beats, &pulses, &paced);
    CHECK(pulses == 0 && paced == 0);
}

/* A body in complete heart block with the vest's pacer on. */
static health *blocked(uint32_t seed, float ma)
{
    health *h = new_body(seed);
    health_injure(h, health_debug_find("heart-block"), -1);
    health_vest_wear(h);
    health_defib_turn(h, DEFIB_POSITIONS - 1);
    h->defib.pace_ma = ma;
    return h;
}

/* Below the threshold the spikes come and the heart keeps its escape;
 * above, each spike brings a beat, the rate climbs to the set 70 and the
 * pressure with it. Every pulse jerks the chest and hurts. */
static void test_body_capture(void)
{
    health_env e = calm_env();
    health *low = blocked(41, 30.0f), *high = blocked(41, 100.0f);
    CHECK(low->rhythm == RHYTHM_AVB3 && health_pacing(low) && health_pace_threshold(low) > 30.0f);
    CHECK(health_pace_threshold(high) < 100.0f);
    live(low, &e, 30.0);
    live(high, &e, 30.0);
    CHECK(low->rhythm == RHYTHM_AVB3 && high->rhythm == RHYTHM_AVB3);
    CHECK(low->hr < 45.0f && low->cond.last_pace > low->t - 1.0 && !low->cond.paced);
    CHECK(high->hr > 65.0f && high->hr < 75.0f && high->cond.paced);
    CHECK(high->map > low->map + 5.0f);
    CHECK(low->part[BP_CHEST].pain_spike > 1.0f && high->part[BP_CHEST].pain_spike > low->part[BP_CHEST].pain_spike);

    /* The twitch follows each pulse and is gone a fraction of a second
     * later; the spike stands out of the trace. */
    float most = 0.0f, least = 1.0f, peak = -9.0f;
    for (int i = 0; i < 120; i++) {
        live(high, &e, TICK);
        most = fmaxf(most, high->pace_twitch);
        least = fminf(least, high->pace_twitch);
    }
    for (int i = 0; i < HEALTH_WAVE_LEN; i++) peak = fmaxf(peak, high->ecg[i]);
    CHECK(most > 0.8f && least < 0.05f && peak > 1.8f);

    /* Turned away from PACE, or with the current at 0, it stops. */
    health_defib_turn(high, 1);
    CHECK(!health_pacing(high));
    const double last = high->cond.last_pace;
    live(high, &e, 5.0);
    CHECK(high->cond.last_pace == last);
    health_defib_turn(high, DEFIB_POSITIONS - 1);
    high->defib.pace_ma = 0.0f;
    CHECK(!health_pacing(high));
    health_vest(high, 0);
    high->defib.knob = DEFIB_KNOB_PACE;
    high->defib.pace_ma = 100.0f;
    CHECK(!health_pacing(high));
    mem_free(low);
    mem_free(high);
}

/* Nothing captures in an arrest whatever the current. In asystole the
 * pulses go and nothing follows; VF's own activity is sensed, and holds
 * the pacer back as a beating heart would. */
static void test_no_capture_in_arrest(void)
{
    health_env e = calm_env();
    static const int RHYTHMS[2] = {RHYTHM_ASYSTOLE, RHYTHM_VF};
    for (int i = 0; i < 2; i++) {
        health *h = new_body(50u + (uint32_t)i);
        health_vest_wear(h);
        health_defib_turn(h, DEFIB_POSITIONS - 1);
        h->defib.pace_ma = PACER_MA_MAX;
        health_arrest(h, RHYTHMS[i]);
        live(h, &e, 0.5);
        const double t0 = h->t;
        live(h, &e, 5.0);
        CHECK((i == 0 ? h->cond.last_pace > t0 : h->cond.last_pace < 0.0) && !h->cond.paced && health_heart_stopped(h));
        mem_free(h);
    }
}

/* The keys: ; ' set the current, , . the rate, only on PACE; charge,
 * sync and disarm say what PACE takes instead. */
static void test_controls(void)
{
    health *h = new_body(43);
    inventory inv = {0};
    char msg[128] = {0};
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_PACE_MORE, 0, msg, sizeof msg) == 0); /* no vest */
    health_vest_wear(h);
    CHECK(h->defib.pace_rate == PACER_RATE_START && h->defib.pace_ma == 0.0f);
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_PACE_MORE, 0, msg, sizeof msg) == 0 && strstr(msg, "PACE"));
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_DEFIB_SET + DEFIB_POSITIONS - 1, 0, msg, sizeof msg) == 1);
    CHECK(h->defib.knob == DEFIB_KNOB_PACE && health_defib_position(h) == DEFIB_POSITIONS - 1);
    CHECK(!strcmp(health_defib_position_name(DEFIB_POSITIONS - 1), "PACE"));
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_PACE_LESS, 0, msg, sizeof msg) == 1 && strstr(msg, "no pulses"));
    for (int i = 0; i < 40; i++) health_treat(h, &inv, BP_CHEST, TREAT_PACE_MORE, 0, msg, sizeof msg);
    CHECK(h->defib.pace_ma == PACER_MA_MAX && strstr(msg, "Pacing at 140 mA"));
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_PACE_FASTER, 0, msg, sizeof msg) == 1 && h->defib.pace_rate == 80.0f);
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_PACE_SLOWER, 0, msg, sizeof msg) == 1 && h->defib.pace_rate == 70.0f);
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_DEFIB_CHARGE, 0, msg, sizeof msg) == 0 && strstr(msg, "Pacing"));
    CHECK(health_treat(h, &inv, BP_CHEST, TREAT_SHOCK, 0, msg, sizeof msg) == 0 && h->defib.shocks == 0);
    CHECK(health_arrest_control(TREAT_PACE_MORE) && health_arrest_control(TREAT_PACE_SLOWER));
    CHECK(!health_arrest_control(TREAT_PACE_SLOWER + 1));
    /* Turning the knob away and back keeps the settings. */
    health_defib_turn(h, 2);
    health_defib_turn(h, DEFIB_POSITIONS - 1);
    CHECK(h->defib.pace_ma == PACER_MA_MAX && h->defib.pace_rate == 70.0f);
    mem_free(h);
}

/* The HUD on PACE: the four manual keys give way to the pacer's two
 * readouts, and the status says what it is doing. */
static void test_hud_pacer(void)
{
    enum { MAXQ = 8192 };
    ui_vertex *mem = mem_alloc(sizeof(ui_vertex) * 4 * MAXQ);
    health *h = blocked(44, 0.0f);
    for (int on = 0; on < 2; on++) {
        h->defib.pace_ma = on ? 80.0f : 0.0f;
        hud_state hs = {0};
        memset(&hs, 0, sizeof hs);
        hud_update(&hs, h, 0.1f);
        int said = 0;
        for (int i = 0; i < hs.alert_count; i++)
            said |= strstr(hs.alerts[i].text, on ? "Pacer: 80 mA at 70 a minute" : "Pacer at 0 mA") != NULL;
        CHECK(said);
        ui u = {0};
        ui_begin(&u, mem, MAXQ, 1280, 720);
        hs.panel = 1;
        hud_draw(&u, h, &hs);
        CHECK(u.overflow == 0);
    }
    mem_free(h);
    mem_free(mem);
}

static int same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

/* Two bodies paced alike stay alike to the bit. */
static void test_replay(void)
{
    health_env e = calm_env();
    health *a = blocked(45, 90.0f), *b = blocked(45, 90.0f);
    live(a, &e, 20.0);
    live(b, &e, 20.0);
    CHECK(same(a, b, sizeof *a));
    mem_free(a);
    mem_free(b);
}

void test_pacer_all(void)
{
    TEST_PART(test_threshold);
    TEST_PART(test_steps);
    TEST_PART(test_muscle);
    TEST_PART(test_cond_demand);
    TEST_PART(test_body_capture);
    TEST_PART(test_no_capture_in_arrest);
    TEST_PART(test_controls);
    TEST_PART(test_hud_pacer);
    TEST_PART(test_replay);
}

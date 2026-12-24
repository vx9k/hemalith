/* The body's chemistry; see chem.h for what each quantity is and why
 * these come before the illnesses that push them. */
#include "chem.h"

#include <math.h>

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static float maxf2(float a, float b) { return a > b ? a : b; }

static float ramp01(float v, float lo, float hi)
{
    if (hi <= lo) return v >= hi ? 1.0f : 0.0f;
    return clampf((v - lo) / (hi - lo), 0.0f, 1.0f);
}

/* Toward target with a time constant of tau seconds. */
static float lag(float v, float target, double dt, double tau)
{
    if (tau <= 0.0) return target;
    const float k = (float)(1.0 - exp(-dt / tau));
    return v + (target - v) * k;
}

void chem_init(chem *c)
{
    c->glucose = GLUCOSE_NORMAL;
    c->bicarb = BICARB_NORMAL;
    c->urine = URINE_NORMAL;
    c->creatinine = CREATININE_NORMAL;
    c->bilirubin = BILIRUBIN_NORMAL;
    c->ammonia = AMMONIA_NORMAL;
    c->clotting = 1.0f;
    c->due = 0.0f;
}

float chem_ph(const chem *c, float paco2)
{
    /* pH = 6.1 + log10(HCO3 / (0.03 x PaCO2)): 24 against 40 mmHg gives
     * 7.40, as it should. Both are held away from zero so the logarithm
     * stays finite in a body whose chemistry has collapsed. */
    const float co2 = 0.03f * clampf(paco2, 5.0f, 150.0f);
    return 6.1f + log10f(clampf(c->bicarb, 1.0f, 45.0f) / co2);
}

/* The chemistry over one whole second; see chem_step. */
static void step_once(chem *c, const chem_input *in, double dt)
{
    /* ---- sugar. The liver holds it near 5 mmol/L out of its glycogen,
     * and once that is gone it makes it from fat and protein instead, more
     * slowly: that is why starving brings the sugar down over hours rather
     * than at once. A liver that is failing cannot do either. */
    const float store = ramp01(in->glycogen, 0.0f, 120.0f);
    const float spare = maxf2(store, ramp01(in->fat, 0.0f, 3000.0f) * 0.75f);
    /* The liver has a great deal in hand: it holds the sugar up until
     * most of it is gone, which is why losing a quarter of a liver costs
     * nothing and losing nine tenths costs everything. */
    const float able = ramp01(in->liver, 0.05f, 0.35f);
    float target = GLUCOSE_NORMAL * able * spare;
    /* Food arriving puts it up. Only work past resting pulls it down,
     * since the liver matches resting without trying, and it pulls harder
     * once there is no glycogen left to answer with. */
    target += 0.6f * clampf(in->fed, 0.0f, 4.0f) -
              0.5f * clampf(maxf2(0.0f, in->exertion - 1.0f), 0.0f, 8.0f) * (1.0f - 0.5f * store);
    /* Insulin takes it into the tissues whatever the liver is doing, which
     * is the one way a body with food in it still runs out of sugar. */
    target *= 1.0f - 0.85f * clampf(in->insulin, 0.0f, 1.0f);
    target = clampf(target, 0.0f, 25.0f);
    /* Minutes, not hours: the blood's sugar is a small pool and it moves. */
    c->glucose = clampf(lag(c->glucose, target, dt, 240.0), 0.0f, 30.0f);

    /* ---- acid and base. Lactate eats bicarbonate as it rises, and the
     * kidneys make it back; kidneys that have failed also hold on to the
     * day's own acid, which is the other half of a renal acidosis. */
    const float eaten = maxf2(0.0f, in->lactate - 1.0f);
    const float retained = 12.0f * (1.0f - in->kidneys);
    target = clampf(BICARB_NORMAL - eaten - retained, 2.0f, 40.0f);
    /* The kidneys take hours over it, and take longer the less of them
     * there is; the buffering itself is immediate, so a rising lactate
     * pulls the bicarbonate down faster than the kidneys put it back. */
    const double tau = target < c->bicarb ? 300.0 : 3600.0 / (0.05 + (double)in->kidneys);
    c->bicarb = clampf(lag(c->bicarb, target, dt, tau), 1.0f, 45.0f);

    /* ---- urine. It needs pressure to make any at all: filtration stops
     * below about 50 mmHg, which is why a body in shock stops passing
     * water long before its kidneys are hurt. A dry body holds on to what
     * it has instead (ADH), and makes less for that reason too. */
    const float pressure = ramp01(in->map, 40.0f, 75.0f);
    const float holding = 1.0f - 0.75f * clampf(in->dehydration * 5.0f, 0.0f, 1.0f);
    c->urine = URINE_NORMAL * in->kidneys * pressure * holding;

    /* ---- what the kidneys have not cleared. Muscle makes creatinine at
     * a steady rate; the kidneys clear it in proportion to what is left
     * of them, so half a kidney settles at twice the level and no
     * kidneys at all climbs without stopping. */
    const float made = CREATININE_NORMAL / 12.0f / 3600.0f * in->muscle; /* umol/L/s at rest */
    c->creatinine += (made - c->creatinine * in->kidneys * pressure / 12.0f / 3600.0f) * (float)dt;
    c->creatinine = clampf(c->creatinine, 10.0f, 3000.0f);

    /* ---- and what the liver has not. Bilirubin the same way, and the
     * clotting factors are made rather than cleared, so they run down
     * over hours as the ones in the blood are used up: a liver that
     * fails now bleeds badly later. */
    const float bili = BILIRUBIN_NORMAL / 6.0f / 3600.0f;
    c->bilirubin += (bili - c->bilirubin * in->liver / 6.0f / 3600.0f) * (float)dt;
    c->bilirubin = clampf(c->bilirubin, 2.0f, 600.0f);
    c->clotting = clampf(lag(c->clotting, in->liver, dt, 6.0 * 3600.0), 0.0f, 1.0f);

    /* Ammonia: the gut makes it out of protein and the liver turns it
     * into urea, so a failed liver lets it into the blood and from
     * there into the brain. That is hepatic encephalopathy, and it is
     * how liver failure actually takes someone: confused, then asleep,
     * then not wakeable, with nothing else obviously wrong. */
    const float nh3 = AMMONIA_NORMAL / 2.0f / 3600.0f;
    c->ammonia += (nh3 - c->ammonia * in->liver / 2.0f / 3600.0f) * (float)dt;
    c->ammonia = clampf(c->ammonia, 5.0f, 600.0f);
}

#define CHEM_TICK 1.0f /* s of gathered time per integration */

void chem_step(chem *c, const chem_input *in, double dt)
{
    c->due += (float)dt;
    while (c->due >= CHEM_TICK) {
        step_once(c, in, (double)CHEM_TICK);
        c->due -= CHEM_TICK;
    }
}

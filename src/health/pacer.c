/* The transcutaneous pacer (pacer.h). */
#include "pacer.h"

#include <math.h>

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float ramp(float v, float lo, float hi) { return clampf((v - lo) / (hi - lo), 0.0f, 1.0f); }

/* Healthy hearts capture at 40 to 80 mA through the pads (CREDITS.md):
 * 60 for the mean 75 kg body, more for a bigger chest. An ischaemic,
 * hyperkalaemic or acidotic myocardium needs more, stunned or scarred
 * muscle more again, which is why pacing so often fails the sickest
 * hearts. */
float pacer_threshold(const pacer_heart *p)
{
    float ma = 60.0f * powf(clampf(p->mass, 40.0f, 150.0f) / 75.0f, 0.75f);
    ma *= 1.0f + 0.25f * clampf(p->ischemia - 1.0f, 0.0f, 3.0f);
    ma *= 1.0f + 0.12f * fmaxf(0.0f, p->potassium - 5.5f);
    ma *= 1.0f + 0.03f * clampf(p->lactate - 4.0f, 0.0f, 16.0f);
    ma *= 1.0f + 0.6f * clampf(p->stun, 0.0f, 1.0f) + 1.5f * clampf(p->scar, 0.0f, 1.0f);
    return ma;
}

float pacer_step_ma(float ma, int dir)
{
    float v = roundf(clampf(ma, 0.0f, PACER_MA_MAX) / PACER_MA_STEP) * PACER_MA_STEP + (float)dir * PACER_MA_STEP;
    return clampf(v, 0.0f, PACER_MA_MAX);
}

float pacer_step_rate(float rate, int dir)
{
    float v = roundf(clampf(rate, PACER_RATE_MIN, PACER_RATE_MAX) / PACER_RATE_STEP) * PACER_RATE_STEP +
              (float)dir * PACER_RATE_STEP;
    return clampf(v, PACER_RATE_MIN, PACER_RATE_MAX);
}

/* The pectoral and intercostal muscles under the pads twitch from about
 * 20 mA, well below the heart's threshold, and are fully driven by the
 * time the heart captures. */
float pacer_twitch(float ma) { return ramp(ma, 15.0f, 70.0f); }

/* Volunteers paced just past capture (~80 mA) rated it a little over the
 * middle of a five-point scale (Chapman et al. 1992, CREDITS.md): 6 of
 * 10 here, rising to 9 at the device's top. */
float pacer_pain(float ma) { return 8.0f * ramp(ma, 20.0f, 120.0f) + 1.0f * ramp(ma, 10.0f, 20.0f); }

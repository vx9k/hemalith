#include "aorta.h"

static float ramp(float v, float a, float b)
{
    const float x = (v - a) / (b - a);
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

/* Only a crisis tears a healthy aorta: about one in a hundred over ten
 * minutes at 240 mmHg. Tuned. */
float aorta_tear_rate(float sbp)
{
    const float r = ramp(sbp, 180.0f, 260.0f);
    return 3e-5f * r * r;
}

/* Untreated, about a fifth of dissections are dead within a day and over
 * a third within two (Hirst, Johns and Kime 1958, CREDITS.md): 1% an hour
 * at an ordinary pressure, more when it is high, less when it is low. */
float aorta_burst_rate(int type, float sbp, float minutes)
{
    if (type != AD_TYPE_A && type != AD_TYPE_B) return 0.0f;
    const float base = (type == AD_TYPE_A ? 0.01f : 0.002f) / 3600.0f;
    const float pressure = 0.3f + 1.2f * ramp(sbp, 90.0f, 150.0f);
    const float scarring = minutes < 2880.0f ? 1.0f : 0.2f;
    return base * pressure * scarring;
}

/* Over minutes, faster the harder each beat hits the wall. */
float aorta_spread_rate(float sbp) { return (0.3f + ramp(sbp, 100.0f, 180.0f)) / 300.0f; }

float aorta_arm_factor(float extent) { return 1.0f - 0.4f * ramp(extent, 0.0f, 1.0f); }

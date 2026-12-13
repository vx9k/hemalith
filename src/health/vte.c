#include "vte.h"

static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

float vte_cause(int broken_leg, float still_h, float dehyd)
{
    /* Two days in bed weigh about a third of a broken leg; dehydration
     * thickens the blood. */
    return (broken_leg ? 1.0f : 0.0f) + 0.3f * clamp01((still_h - 12.0f) / 36.0f) +
           0.75f * clamp01((dehyd - 0.03f) / 0.05f);
}

/* About half of unprotected broken legs clot within a week, tuned to Geerts et al.
 * (1994, CREDITS.md): 1 - exp(-0.004 * 168) = 0.49. */
float vte_onset_rate(float cause, float clot_gain) { return cause > 0.0f ? 0.004f * clot_gain * cause : 0.0f; }

/* Filling the vein over a day or two. */
float vte_grow_rate(float dvt, float cause)
{
    return cause > 0.0f ? 0.03f * (cause < 1.0f ? cause : 1.0f) * (1.0f - clamp01(dvt)) : 0.0f;
}

float vte_throw_rate(float dvt, int walking) { return 0.003f * clamp01(dvt) * (walking ? 3.0f : 1.0f); }

float vte_piece(float u)
{
    const float x = clamp01(u);
    return 0.1f + 0.8f * x * x * x;
}

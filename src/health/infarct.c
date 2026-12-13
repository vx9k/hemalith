#include "infarct.h"

#include <math.h>

/* Shares of the left ventricle's mass in a right-dominant heart, the
 * usual pattern: the LAD's front wall and septum, the RCA's bottom wall,
 * the circumflex's side wall. */
static const float SHARE[MI_COUNT] = {0.0f, 0.45f, 0.30f, 0.25f};

float infarct_share(int artery) { return artery > MI_NONE && artery < MI_COUNT ? SHARE[artery] : 0.0f; }

/* Reimer et al.'s wavefront (CREDITS.md): no cells die in the first 20
 * minutes, then the death spreads from the inner wall out: 38% of the
 * territory at 40 minutes, 57% at three hours, 71% at six and 85% at a
 * day, which a logarithm in time follows to within a few percent. */
float infarct_necrosis(float minutes)
{
    if (!(minutes > 20.0f)) return 0.0f;
    if (minutes < 40.0f) return 0.38f * (minutes - 20.0f) / 20.0f;
    return fminf(0.9f, 0.38f + 0.126f * logf(minutes / 40.0f));
}

/* Primary VF comes early: a hazard that halves in about forty minutes,
 * integrating to one in ten over the first hour (CREDITS.md). */
float infarct_vf_rate(float minutes) { return 4.5e-5f * expf(-fmaxf(minutes, 0.0f) / 60.0f) + 1e-6f; }

/* The bottom wall's AV node block comes in the first hours and passes:
 * this feeds the conduction grades' hazard (health.c). */
float infarct_block_rate(int artery, float minutes)
{
    if (artery != MI_RCA) return 0.0f;
    const float m = fmaxf(minutes, 0.0f);
    return 5e-5f * (m < 240.0f ? 1.0f : m > 720.0f ? 0.0f : (720.0f - m) / 480.0f);
}

/* DeWood et al. 1980 (CREDITS.md) found 87% of arteries shut within four
 * hours and 65% at 12-24: one opening in about 36 hours. */
float infarct_reopen_rate(void) { return 1.0f / (36.0f * 3600.0f); }

/* Each territory's ST pattern, as a share of the injury current: the
 * leads facing the wall rise, the opposite ones fall (reciprocal
 * change). The RCA's bottom wall faces II, III and aVF, its right
 * ventricle lifts V1 a little; the LAD's front wall the chest leads V1-V4
 * and the high side leads I and aVL; the circumflex's side wall I, aVL,
 * V5 and V6, and its back wall pushes V1-V3 down. */
static const float PATTERN[MI_COUNT][LEAD_COUNT] = {
    /*        I      II     III    aVR    aVL    aVF    V1     V2     V3     V4     V5     V6 */
    [MI_LAD] = {0.3f, -0.1f, -0.4f, -0.1f, 0.4f, -0.3f, 0.5f, 1.0f, 1.0f, 0.8f, 0.4f, 0.1f},
    [MI_RCA] = {-0.3f, 0.8f, 1.0f, -0.3f, -0.6f, 0.9f, 0.2f, -0.2f, -0.1f, 0.0f, 0.1f, 0.2f},
    [MI_LCX] = {0.5f, 0.2f, -0.2f, -0.3f, 0.6f, 0.0f, -0.5f, -0.6f, -0.4f, 0.1f, 0.7f, 0.8f},
};

void infarct_st(int artery, float st_mv, float out[LEAD_COUNT])
{
    const int a = artery > MI_NONE && artery < MI_COUNT ? artery : MI_NONE;
    for (int i = 0; i < LEAD_COUNT; i++) out[i] = PATTERN[a][i] * st_mv;
}

float infarct_facing(int artery, int lead)
{
    if (artery <= MI_NONE || artery >= MI_COUNT || lead < 0 || lead >= LEAD_COUNT) return 0.0f;
    return PATTERN[artery][lead];
}

const char *infarct_name(int artery)
{
    switch (artery) {
    case MI_LAD: return "Front wall (LAD)";
    case MI_RCA: return "Bottom wall (RCA)";
    case MI_LCX: return "Side wall (LCx)";
    default: return "";
    }
}

const char *infarct_short(int artery)
{
    switch (artery) {
    case MI_LAD: return "LAD";
    case MI_RCA: return "RCA";
    case MI_LCX: return "LCx";
    default: return "";
    }
}

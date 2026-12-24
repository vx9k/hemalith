/* The motor centres and their tracts; see brain.h for what emerges and
 * why nothing here names a posture. */
#include "brain.h"

static float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

static float ramp01(float v, float lo, float hi)
{
    if (hi <= lo) return v >= hi ? 1.0f : 0.0f;
    return clamp01((v - lo) / (hi - lo));
}

/* How fast each centre dies without oxygen, relative to the cortex.
 * Cortical neurons go first and the brainstem's last, which is why a
 * drowned or arrested body postures on the way down and why the
 * brainstem's own work (breathing, the pupils) is the last to stop
 * (the selective vulnerability of the hierarchy, Brierley & Graham). */
static const float O2_HARDINESS[BR_CENTRES] = {
    [BR_CORTEX] = 1.00f, [BR_RED] = 0.45f, [BR_VESTIB] = 0.30f, [BR_PONTINE] = 0.30f, [BR_MEDULLARY] = 0.20f,
};

/* The pressure at which a swelling brain reaches each centre. It presses
 * from the top down, so the midbrain goes before the pons and the pons
 * before the medulla: the rostral-to-caudal march of central herniation.
 * The cortex suffers earlier still, from its own falling perfusion. */
static const float ICP_MMHG[BR_CENTRES] = {
    [BR_CORTEX] = 30.0f, [BR_RED] = 40.0f, [BR_VESTIB] = 50.0f, [BR_PONTINE] = 50.0f, [BR_MEDULLARY] = 60.0f,
};

/* How deep a blow has to be to shear each centre, as a share of
 * head_injury's severity. Grade 1 of diffuse axonal injury marks the
 * cortex and the white matter under it, grade 2 the corpus callosum, and
 * only grade 3 reaches the brainstem (Adams et al. 1989, CREDITS.md). */
static const float TRAUMA_AT[BR_CENTRES] = {
    [BR_CORTEX] = 0.35f, [BR_RED] = 0.85f, [BR_VESTIB] = 1.05f, [BR_PONTINE] = 1.05f, [BR_MEDULLARY] = 1.25f,
};

void brain_init(brain *b)
{
    for (int c = 0; c < BR_CENTRES; c++)
        for (int s = 0; s < BR_SIDES; s++) b->ok[c][s] = 1.0f;
}

void brain_injure(brain *b, int centre, int side, float amount)
{
    if (centre < 0 || centre >= BR_CENTRES || amount <= 0.0f) return;
    for (int s = 0; s < BR_SIDES; s++)
        if (side < 0 || side == s) b->ok[centre][s] = clamp01(b->ok[centre][s] - amount);
}

void brain_trauma(brain *b, float s)
{
    for (int c = 0; c < BR_CENTRES; c++) {
        /* Past the depth it takes to reach a centre, the damage grows
         * with how much harder the blow was than that. */
        const float over = s - TRAUMA_AT[c];
        if (over > 0.0f) brain_injure(b, c, -1, clamp01(over * 2.0f));
    }
}

void brain_step(brain *b, const brain_input *in, double dt)
{
    const float fdt = (float)dt;
    /* Five minutes of no flow at all kills the cortex; the deeper centres
     * take longer in proportion to their hardiness. Delivery above about
     * a third of normal keeps the lights on (the model's own threshold
     * for losing consciousness sits above it). */
    const float starve = ramp01(0.3f - in->o2, 0.0f, 0.3f);
    for (int c = 0; c < BR_CENTRES; c++) {
        float hurt = starve / O2_HARDINESS[c] > 0.0f ? starve * O2_HARDINESS[c] / 300.0f : 0.0f;
        /* Pressure squeezes a centre once it is past that centre's depth;
         * by 20 mmHg beyond it the centre is going fast. */
        hurt += ramp01(in->icp - ICP_MMHG[c], 0.0f, 20.0f) / 120.0f;
        if (hurt > 0.0f)
            for (int s = 0; s < BR_SIDES; s++) b->ok[c][s] = clamp01(b->ok[c][s] - hurt * fdt);
    }
}

void brain_drive(const brain *b, brain_tracts *t)
{
    for (int s = 0; s < BR_SIDES; s++) {
        const float cortex = b->ok[BR_CORTEX][s];
        t->cortico[s] = cortex;
        t->rubro[s] = b->ok[BR_RED][s];
        /* The two extensor tracts add: either alone still holds a body up. */
        t->extensor[s] = clamp01(b->ok[BR_VESTIB][s] + b->ok[BR_PONTINE][s]);
        /* The medullary formation only damps extensor tone while the
         * cortex drives it: that gate is the whole of why losing the
         * cortex releases the extensors (Magoun & Rhines 1946). */
        t->inhibit[s] = b->ok[BR_MEDULLARY][s] * cortex;
    }
}

/* A centre counts as lost once more than half of it has gone. */
static int gone(const brain *b, int centre) { return b->ok[centre][0] < 0.5f && b->ok[centre][1] < 0.5f; }

int brain_depth(const brain *b)
{
    int d = 0;
    while (d < BR_CENTRES && gone(b, d)) d++;
    return d;
}

/* What the limbs do follows from which tracts are left, the same way the
 * drive does: arms bent needs the red nucleus with the cortex gone, arms
 * extended needs the extensor tracts without it, and nothing at all
 * means nothing is left to drive them. */
static int postured(const brain *b, int *flexing)
{
    brain_tracts t = {0};
    brain_drive(b, &t);
    *flexing = 0;
    for (int s = 0; s < BR_SIDES; s++) {
        const float released = t.extensor[s] * (1.0f - t.inhibit[s]);
        if (t.cortico[s] > 0.5f || released < 0.5f) continue; /* in control, or nothing to release */
        if (t.rubro[s] > 0.5f) *flexing = 1;
        return 1;
    }
    return 0;
}

int brain_motor_score(const brain *b)
{
    int flexing = 0;
    if (!postured(b, &flexing)) {
        /* Still in charge of itself, or at least able to pull away. */
        if (b->ok[BR_CORTEX][0] > 0.5f || b->ok[BR_CORTEX][1] > 0.5f) return 6;
        return brain_depth(b) >= BR_VESTIB ? 1 : 4;
    }
    return flexing ? 3 : 2;
}

const char *brain_posture_name(const brain *b)
{
    int flexing = 0;
    if (postured(b, &flexing)) return flexing ? "decorticate" : "decerebrate";
    return brain_motor_score(b) <= 1 ? "flaccid" : "normal";
}

#include "ecg12.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* A normal heart's complex in each lead, mV: P, Q, R, S and T. With the
 * frontal axis near +60 degrees lead II sees the biggest R, aVR sees the
 * whole beat move away (all negative); across the chest the R grows from
 * V1, which sees the septum's small r and the big S of the ventricles
 * moving away, to V5 and V6 (the R-wave progression). */
static const float LEAD_P[LEAD_COUNT] = {0.08f, 0.15f, 0.06f, -0.10f, 0.03f, 0.10f,
                                         0.05f, 0.08f, 0.08f, 0.08f,  0.08f, 0.07f};
static const float LEAD_Q[LEAD_COUNT] = {0.05f, 0.05f, 0.03f, 0.0f,  0.05f, 0.03f,
                                         0.0f,  0.0f,  0.0f,  0.05f, 0.08f, 0.08f};
static const float LEAD_R[LEAD_COUNT] = {0.6f, 1.1f, 0.5f, 0.1f, 0.35f, 0.8f, 0.2f, 0.4f, 0.8f, 1.2f, 1.1f, 0.9f};
static const float LEAD_S[LEAD_COUNT] = {0.1f, 0.15f, 0.2f, 0.8f, 0.3f, 0.1f, 1.0f, 1.3f, 0.8f, 0.4f, 0.2f, 0.1f};
static const float LEAD_T[LEAD_COUNT] = {0.2f, 0.3f, 0.1f, -0.25f, 0.1f, 0.2f, -0.05f, 0.35f, 0.45f, 0.4f, 0.3f, 0.25f};

static const char *const NAMES[LEAD_COUNT] = {"I",  "II", "III", "aVR", "aVL", "aVF",
                                              "V1", "V2", "V3",  "V4",  "V5",  "V6"};

const char *ecg12_lead_name(int lead) { return lead >= 0 && lead < LEAD_COUNT ? NAMES[lead] : ""; }

/* The walls the leads look at, as a reading groups them. */
static const struct {
    const char *name;
    int leads[4], n;
} WALLS[3] = {
    {"inferior", {LEAD_II, LEAD_III, LEAD_AVF, 0}, 3},
    {"anterior", {LEAD_V1, LEAD_V2, LEAD_V3, LEAD_V4}, 4},
    {"lateral", {LEAD_I, LEAD_AVL, LEAD_V5, LEAD_V6}, 4},
};

/* The walls (bit per WALLS entry) with two leads past the mark. */
static int walls_with(const ecg12_beat *b, int q)
{
    int bits = 0;
    for (int w = 0; w < 3; w++) {
        int hits = 0;
        for (int k = 0; k < WALLS[w].n; k++) {
            const int l = WALLS[w].leads[k];
            const float mark = l == LEAD_V2 || l == LEAD_V3 ? 0.15f : 0.1f;
            hits += q ? b->q[l] >= 0.3f : b->st[l] >= mark;
        }
        if (hits >= 2) bits |= 1 << w;
    }
    return bits;
}

static void name_walls(int bits, char *buf, size_t n)
{
    buf[0] = '\0';
    for (int w = 0; w < 3; w++) {
        if (!(bits & (1 << w))) continue;
        const size_t len = strlen(buf);
        snprintf(buf + len, n - len, "%s%s", len ? " and " : "", WALLS[w].name);
    }
}

void ecg12_reading(const ecg12_beat *b, int ok, char *buf, size_t n)
{
    if (n == 0) return;
    if (!ok) {
        snprintf(buf, n, "No organised beats: read the rhythm strip");
        return;
    }
    char walls[40] = {0};
    const int st = walls_with(b, 0), q = walls_with(b, 1);
    int low = 0;
    for (int l = 0; l < LEAD_COUNT; l++) low += b->st[l] <= -0.05f;
    if (st) {
        name_walls(st, walls, sizeof walls);
        snprintf(buf, n, "ST elevation, %s: ACUTE MI", walls);
    } else if (b->rv_strain >= 0.3f && !b->wide) {
        snprintf(buf, n, "S1 Q3 T3: right heart strain");
    } else if (b->qtc >= 0.5f && !b->wide) {
        snprintf(buf, n, "Long QT (QTc %.0f ms): risk of torsades", (double)(b->qtc * 1000.0f));
    } else if (q) {
        name_walls(q, walls, sizeof walls);
        snprintf(buf, n, "Q waves, %s: old infarct", walls);
    } else if (b->wide) {
        snprintf(buf, n, "Wide QRS: a ventricular beat");
    } else if (low >= 6) {
        snprintf(buf, n, "ST depression: ischaemia");
    } else {
        snprintf(buf, n, "Normal ECG");
    }
}

static float bump(float t, float mid, float width)
{
    const float x = (t - mid) / width;
    return expf(-x * x);
}

/* The QRS starts at 0.2 s, after the P wave and the PR interval. */
#define QRS_T0 0.2f

float ecg12_sample(const ecg12_beat *b, int lead, float t)
{
    if (lead < 0 || lead >= LEAD_COUNT) return 0.0f;
    const float q = fminf(fmaxf(b->q[lead], 0.0f), 1.0f), inv = fminf(fmaxf(b->t_inv[lead], 0.0f), 1.0f);
    const float wq = b->wide ? 1.6f : 1.0f; /* a wide beat's QRS crawls through the muscle */
    float v = 0.0f;
    if (!b->no_p) v += LEAD_P[lead] * bump(t, 0.07f, 0.035f);
    /* Dead wall under a lead leaves it looking through the hole at the
     * far wall moving away: a deep, wide Q and a smaller R. */
    /* A strained right ventricle swings the axis right: a deep S in I, a
     * Q and a taller R in III, a taller R in V1 (S1 Q3 T3). */
    const float rs = fminf(fmaxf(b->rv_strain, 0.0f), 1.0f);
    const float qd = LEAD_Q[lead] + 0.5f * q * LEAD_R[lead] + (lead == LEAD_III ? 0.15f * rs : 0.0f);
    const float r = LEAD_R[lead] + (lead == LEAD_III || lead == LEAD_V1 ? 0.3f * rs : 0.0f);
    v -= qd * bump(t, QRS_T0 + 0.012f * wq, 0.010f * wq * (1.0f + q));
    v += r * (1.0f - 0.75f * q) * bump(t, QRS_T0 + 0.035f * wq, 0.011f * wq);
    v -= (LEAD_S[lead] + (lead == LEAD_I ? 0.4f * rs : 0.0f)) * bump(t, QRS_T0 + 0.058f * wq, 0.011f * wq);
    /* From the J point on, the injury current's offset; the T wave sits on
     * it, turned over as the wall heals, and a wide beat's T opposes its
     * QRS. */
    const float j = QRS_T0 + 0.075f * wq, t_end = QRS_T0 + fmaxf(b->qt, 0.25f);
    const float st_on = 1.0f / (1.0f + expf(-(t - j) / 0.006f)) * (1.0f - 1.0f / (1.0f + expf(-(t - t_end) / 0.02f)));
    v += b->st[lead] * st_on;
    float tw = LEAD_T[lead] * (1.0f - 2.0f * inv);
    if (b->wide) tw = -0.8f * (LEAD_R[lead] - LEAD_S[lead]) * 0.5f;
    v += tw * bump(t, t_end - 0.08f, 0.05f);
    return v;
}

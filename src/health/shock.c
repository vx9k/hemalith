#include "shock.h"

#include "health.h"

#include <math.h>

/* Internal resistance of the trunk and limbs between two contacts, once
 * the skin is out of the way: "about 300 ohm" (Fish and Geddes 2009). It
 * is the whole total when the body sits in water. */
#define Z_INTERNAL 300.0
/* What is left of a contact when the skin has broken down or is soaked:
 * the conductor's own contact and the tissue right under it (this
 * model's value, so a large current still heats the patch). */
#define Z_CONTACT 20.0
/* Skin and contact under one patch at low voltage, dry: Fish and Geddes
 * put it between 1 and 100 kohm by area, moisture and condition. The
 * median and spread are this model's choice inside that range: 5 kohm,
 * 5th to 95th percentile 1.5 to 17 kohm. */
#define Z_SKIN_MEDIAN 5000.0
#define Z_SKIN_SIGMA 0.74 /* in ln(ohm) */
#define WET_SKIN 0.1      /* wet skin keeps a tenth of the dry resistance (this model's) */
#define BREAKDOWN_V 500.0 /* V: the outer skin layer is gone (Fish and Geddes 2009) */
#define SKIN_FULL_V 220.0 /* V up to which the skin model holds (Schneeweiss et al. 2021) */

/* Skin conductivity (mS/m) with touch voltage (Schneeweiss et al. 2021,
 * their Table 2): it grows by a factor of six from 25 to 220 V. */
static const double SKIN_V[4] = {25.0, 50.0, 100.0, 220.0};
static const double SKIN_G[4] = {0.14, 0.19, 0.27, 0.85};

static double skin_conductivity(double volts)
{
    if (volts <= SKIN_V[0]) return SKIN_G[0];
    for (int i = 1; i < 4; i++) {
        if (volts > SKIN_V[i]) continue;
        double f = log(volts / SKIN_V[i - 1]) / log(SKIN_V[i] / SKIN_V[i - 1]);
        return exp(log(SKIN_G[i - 1]) + f * (log(SKIN_G[i]) - log(SKIN_G[i - 1])));
    }
    return SKIN_G[3];
}

double shock_patch_ohm(double volts, int wet, double z)
{
    double v = fmax(volts, 0.0);
    double skin = Z_SKIN_MEDIAN * exp(Z_SKIN_SIGMA * z) * SKIN_G[0] / skin_conductivity(v);
    /* From 220 V the skin is passing more and more by breakdown, and has
     * gone by 500 V. */
    skin *= 1.0 - fmin(fmax((v - SKIN_FULL_V) / (BREAKDOWN_V - SKIN_FULL_V), 0.0), 1.0);
    if (wet >= 2) skin = 0.0;
    else if (wet == 1) skin *= WET_SKIN;
    return skin + Z_CONTACT;
}

typedef enum { K_LHAND, K_RHAND, K_CHEST, K_HEAD, K_ABDOMEN, K_FEET, K_COUNT, K_NONE } contact_kind;

static contact_kind kind_of(int part)
{
    switch (part) {
    case BP_LARM: return K_LHAND;
    case BP_RARM: return K_RHAND;
    case BP_CHEST: return K_CHEST;
    case BP_HEAD: return K_HEAD;
    case BP_ABDOMEN: return K_ABDOMEN;
    case BP_LLEG:
    case BP_RLEG:
    case SHOCK_FEET: return K_FEET;
    default: return K_NONE;
    }
}

/* Heart-current factors by pair of contacts. The standard's values as the
 * paper below tabulates them (Sam's cadaver measurements): left hand to
 * feet 1, right hand to feet 0.8, hand to hand 0.4, foot to foot 0.04,
 * chest to left hand 1.5 and to right hand 1.3, back to left hand 0.7 and
 * to right hand 0.3. Not in the standard, and this model's: the head and
 * the chest to the feet or to each other count 1 (that paper's own
 * simulation gives about 1 for every lengthwise path), a hand to the head
 * 1, and the belly stands in for the back, with the feet at the foot
 * to foot value (the current stays below the heart). */
static const double HEART_F[K_COUNT][K_COUNT] = {
    /*            LH   RH   CHEST HEAD ABD  FEET */
    /* LH   */ {0.0, 0.4, 1.5, 1.0, 0.7, 1.0},
    /* RH   */ {0.4, 0.0, 1.3, 1.0, 0.3, 0.8},
    /* CHEST*/ {1.5, 1.3, 0.0, 1.0, 1.0, 1.0},
    /* HEAD */ {1.0, 1.0, 1.0, 0.0, 1.0, 1.0},
    /* ABD  */ {0.7, 0.3, 1.0, 1.0, 0.0, 0.04},
    /* FEET */ {1.0, 0.8, 1.0, 1.0, 0.04, 0.04},
};

double shock_heart_factor(int from, int to)
{
    contact_kind a = kind_of(from), b = kind_of(to);
    if (from == to || a == K_NONE || b == K_NONE) return 0.0;
    /* Both feet on one end and a foot on the other is the same limbs. */
    if (a == K_FEET && b == K_FEET && (from == SHOCK_FEET || to == SHOCK_FEET)) return 0.0;
    return HEART_F[a][b];
}

double shock_body_ohm(double volts, int from, int to, int wet, double z)
{
    contact_kind a = kind_of(from), b = kind_of(to);
    if (from == to || a == K_NONE || b == K_NONE) return 0.0;
    if (a == K_FEET && b == K_FEET && (from == SHOCK_FEET || to == SHOCK_FEET)) return 0.0;
    double patch = shock_patch_ohm(volts, wet, z);
    /* Two feet on the ground are two patches in parallel. */
    double r_from = from == SHOCK_FEET ? 0.5 * patch : patch, r_to = to == SHOCK_FEET ? 0.5 * patch : patch;
    return Z_INTERNAL + r_from + r_to;
}

double shock_patch_area(int part)
{
    /* A gripped conductor covers ~50 cm^2 of a hand (the large contacts of
     * the standard's own tests are 50 to 100 cm^2); the sole is 0.015 m^2
     * (health.c's SOLE_G); the rest are this model's guesses. */
    switch (kind_of(part)) {
    case K_LHAND:
    case K_RHAND:
    case K_HEAD: return 0.005;
    case K_FEET: return 0.015;
    default: return 0.01;
    }
}

/* A cardiac muscle's strength-duration (Lapicque) rise with frequency: a
 * 3 ms chronaxie puts the corner near 333 Hz. This model's choice, with
 * the rise taken relative to the 60 Hz of the data below. */
static double freq_factor(double hz)
{
    if (hz <= 0.0) return 1.0;
    return fmax(1.0, sqrt(1.0 + (hz / 333.0) * (hz / 333.0)) / sqrt(1.0 + (60.0 / 333.0) * (60.0 / 333.0)));
}

/* Let-go current spread: most adults let go below 6 mA and at 22 mA more
 * than 99% cannot (Fish and Geddes 2009 after Dalziel); Dalziel's means
 * are 16 mA for men and 10.5 for women. A lognormal through 6 and 24 mA
 * at its 0.5th and 99.5th percentiles: median 12 mA. Direct current
 * lets go at 76 mA (Dalziel's mean for men) against 16, 4.75 times. */
#define LETGO_MEDIAN_A 0.012
#define LETGO_SIGMA 0.269
#define LETGO_DC_RATIO (76.0 / 16.0)

double shock_letgo_a(double hz, double z)
{
    return LETGO_MEDIAN_A * exp(LETGO_SIGMA * z) * (hz > 0.0 ? freq_factor(hz) : LETGO_DC_RATIO);
}

/* Dalziel and Lee (1968): the heart current that fibrillates 0.5% of
 * subjects is k / sqrt(t) for shocks from about 8 ms to 5 s, with k 0.116
 * A*sqrt(s) at 50 kg and 0.157 at 70 kg (Dalziel 1972). Linear in body
 * mass between the two and past them. */
#define DALZIEL_K50 0.116
#define DALZIEL_K70 0.157
#define DALZIEL_T_MIN 0.0083
#define DALZIEL_T_MAX 5.0

/* Direct current needs three times the current for shocks past 2 s (150
 * against 50 mA) and the same as alternating for those under 0.2 s
 * (Bernstein 1989, as Fish and Geddes 2009 report it); log-linear
 * between. */
static double dc_factor(double seconds)
{
    if (seconds <= 0.2) return 1.0;
    if (seconds >= 2.0) return 3.0;
    return pow(3.0, log(seconds / 0.2) / log(10.0));
}

double shock_vf_threshold_a(double mass_kg, double hz, double seconds)
{
    double k = DALZIEL_K50 + (mass_kg - 50.0) * (DALZIEL_K70 - DALZIEL_K50) / 20.0;
    double t = fmin(fmax(seconds, DALZIEL_T_MIN), DALZIEL_T_MAX);
    return fmax(k, 0.02) / sqrt(t) * freq_factor(hz) * (hz > 0.0 ? 1.0 : dc_factor(seconds));
}

/* The spread of the fibrillation threshold between bodies: Dalziel's
 * curve is the 0.5% line and the paper gives no 50% line we can cite, so
 * this is this model's choice: a lognormal of 0.35 in ln(current), which
 * puts the median 2.5 times the 0.5% current. */
#define VF_SIGMA 0.35
#define Z_995 2.576

static double normal_cdf(double z) { return 0.5 * erfc(-z / 1.4142135623730951); }

double shock_vf_risk(double heart_a, double mass_kg, double hz, double seconds)
{
    if (!(heart_a > 0.0)) return 0.0;
    double th = shock_vf_threshold_a(mass_kg, hz, seconds);
    return normal_cdf((log(heart_a / th) - Z_995 * VF_SIGMA) / VF_SIGMA);
}

/* 2 A is where "cardiac standstill and internal organ damage" starts in
 * the NIOSH table (Fish and Geddes 2009); the spread is the same
 * lognormal. Used only for impulses: Kroll et al. 2023 show a man-made
 * direct current fibrillates rather than stops the heart. */
double shock_standstill_risk(double amps)
{
    if (!(amps > 0.0)) return 0.0;
    return normal_cdf(log(amps / 2.0) / VF_SIGMA);
}

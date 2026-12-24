#include "health.h"
#include "block.h"
#include "chance.h"
#include "mem.h"
#include "vte.h"
#include "wire.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Physiological constants for a fit 75 kg adult. */
#define BMR_W 85.0f          /* resting metabolic power */
#define CRIT_POWER 1400.0f   /* W metabolic, running ~4.4 m/s: sustainable ceiling */
#define VO2MAX_W 1500.0f     /* W metabolic at VO2max (60 mL/kg/min) */
#define WPRIME 60000.0f      /* J anaerobic reserve above critical power */
#define J_PER_ML_O2 20.1f
#define HR_REST 64.0f
#define MAP_SET 93.0f
#define O2_VOL 10.0f         /* L: lungs after a breath plus blood and myoglobin stores */
#define HEAT_CAP (75.0f * 3500.0f)
#define SVR0 18.75f          /* systemic vascular resistance at rest, mmHg min/L */
/* Resting flows of the simulated circulation (circulation.c), standing
 * still: what the brain's, the heart's and a finger's flow are measured
 * against. */
#define Q_BRAIN_REST 10.0f   /* mL/s, ~600 mL/min */
#define Q_COR_REST 3.0f      /* mL/s, ~4% of output */
#define Q_FINGER_REST 14.0f  /* mL/s into the arms' bed */
#define DEFIB_ANALYSE_S 6.0f /* AEDs take 5-15 s to analyse a rhythm */
#define DEFIB_CHARGE_S 6.0f  /* and under 10 s to charge */
#define DEFIB_CLEAR_S 3.0f   /* the "stand clear" countdown of a fully automatic AED */
#define DEFIB_J 150.0f       /* biphasic: an AED's first shock, then DEFIB_J_NEXT */
#define DEFIB_J_NEXT 200.0f  /* and every later one, the escalation BIPHASIC favours */
#define DEFIB_MANUAL_S 5.0f  /* a manual device charges to 200 J in about 5 s */
#define DEFIB_HOLD_S 30.0f   /* a charge left unused this long is dumped internally */
#define DEFIB_SYNC_S 3.0f    /* a synchronised press waits this long for an R wave */
#define CPR_FIT_S 4.0f       /* s to strap the compression device on */
#define CPR_RATE 1.7f        /* compressions per second: 102 a minute, a mechanical device's rate */
#define CPR_INTERVAL_S 120.0f /* s of compressions between an AED's analyses (ERC 2021) */
/* mmHg the device's push adds around the ventricles per cm of depth: this
 * model's fit, for about a quarter of normal output at 5 cm. */
#define CPR_MMHG_PER_CM 3.6f
#define VEST_FIT_S 3.0f      /* s to throw the vest on and close it */

/* Rhythms and the circulating catecholamines. */
#define ADR_HALF_S 150.0f    /* s, plasma half-life of adrenaline (2-3 min) */
#define ADR_BETA_EC50 0.5f   /* ng/mL: heart rate and contractility respond to low levels */
#define ADR_ALPHA_EC50 5.0f  /* ng/mL: vasoconstriction only at pressor levels (Clutter et al. 1980) */
#define SURGE_NG_S 0.02f     /* ng/mL/s released in a surge: a 30 s fright reaches ~0.5 ng/mL */
#define DOWN_S 25.0f         /* s a body that came round stays down */
#define SIT_S 5.0f           /* of which it spends the last sitting up */
/* How much of its recent cerebral delivery the brain must still be
 * getting before the body counts toward rising (step_consciousness).
 * A body holding its own wanders below its own reference only in
 * passing, by a few per cent at the beat and at worst about a twentieth
 * where the circulation swings slowly, as a failing heart's does; one
 * losing ground stays under. So the margin only delays a body that is
 * steady and stops one that is still going downhill. */
#define STAND_MARGIN 0.98f
#define CRISIS_NG_S 0.05f    /* ng/mL/s from a phaeochromocytoma: holds ~11 ng/mL */
#define FEAR_NG_S 0.006f     /* ng/mL/s at full fear: holds ~1.3 ng/mL, the range of acute terror */

/* Drugs. Oral morphine: 10 mg absorbed over about half an hour, a 3 h
 * half-life (longer when the liver fails), analgesia from a few mg, and
 * breathing held down by a sigmoid that halves the rate near 30 mg; alcohol
 * shifts it left. Ethanol spreads through the body's water (Widmark, r =
 * 0.68): 14 g, one drink, raises a 75 kg adult ~0.27 g/L, and the liver
 * clears ~0.15 g/L an hour whatever the level. The breathing curve is
 * steep (Hill 3): a tablet does little, six bring the rate near apnoea. */
#define MORPHINE_MG 10.0f
#define OPI_ABS_H 0.5f
#define OPI_HALF_H 3.0f
#define OPI_PAIN_EC50 8.0f
#define OPI_RESP_EC50 30.0f
#define DRINK_G 14.0f
#define WIDMARK (0.68f * 75.0f)
#define ALC_ELIM 0.15f
#define NALOXONE_H 1.0f /* shorter than morphine lasts: it can wear off first */
#define MG_NORMAL 0.85f /* mmol/L of magnesium in the plasma */
#define MG_GIVEN_H 8.0f /* game hours a 2 g injection steadies the heart */
/* A vasovagal spell: ~20 s of warning (pallor, sweat, nausea, greying),
 * then the faint if the head stays up. Falling flat brings the blood back
 * to the brain, so the reflex fades within seconds of fainting. */
#define FAINT_S 20.0f

static const float PAIN_SCALE = 10.0f;
#define DEG "\x7f" /* the UI font's degree sign */

/* Heat exchange with the surroundings (ISO 7730/9920 conventions). */
#define BODY_AREA 1.9f       /* m^2, DuBois area of a 75 kg, 1.78 m adult */
#define H_RAD 4.7f           /* W/m^2K, linearised radiation to surroundings near room temperature */
#define ABSORB 0.95f         /* skin and most fabrics absorb ~95% of infrared */
#define LATENT 2.43e6f       /* J/kg to evaporate water near skin temperature */
#define SHOE_W_K 1.0f        /* W/K per foot through the sole to the ground (~2 W/K for both) */
#define SOLE_G 67.0f         /* W/m^2K: the same through the 0.015 m^2 of a sole, for burns */
#define CLOTHES_WATER 1.2f   /* kg of water soaked clothes hold */
#define AIR_RH 0.5f          /* relative humidity assumed for evaporation */
#define COOL_G 400.0f        /* W/m^2K: running water on skin */
#define CLOTHED_AREA (0.91f * BODY_AREA)
/* The burn layer: epidermis and upper dermis (~0.75 mm, rho c ~4 MJ/m^3K)
 * over the shell. With these, bare skin under 10 kW/m^2 blisters in about
 * 11 s and under 20 kW/m^2 in about 5 s (Stoll and Chianta 1969: 12-14 s
 * and ~5 s), while 2 kW/m^2 settles near the 44-45 C pain threshold. */
#define BURN_C 3000.0f       /* J/m^2K */
#define BURN_G 250.0f        /* W/m^2K: conduction and skin blood flow into the shell */
/* Henriques-Moritz (1947): dOmega/dt = P exp(-E/RT) above 44 C at the basal
 * layer; Omega 0.53 is a first-degree burn, 1 second degree, 10^4 third. */
#define BURN_LN_P 226.785      /* ln(3.1e98 1/s) */
#define BURN_E_R 75000.0       /* K */
#define FLAME_C 800.0        /* degrees C of the gas in a wood fire */

/* Per part: rule-of-nines share of the body surface (Wallace), clothing
 * insulation (m^2K/W; ~0.9 clo on average: the trunk layered, thin sleeves
 * on the arms, whose shell is the bare hand, a bare head), the bare
 * fraction, the area facing a fire (m^2 of projected area, 0.6 in all),
 * the share of a part flames reach when standing in a fire (they climb
 * from the feet), and the skin blood-flow conductance from constricted to
 * dilated (W/m^2K; ~10 W/K for the whole body constricted, ~190 W/K or
 * 3 L/min of skin blood flow dilated, more under local heat). */
static const float NINES[BP_COUNT] = {0.09f, 0.18f, 0.19f, 0.09f, 0.09f, 0.18f, 0.18f};
static const float CLO_R[BP_COUNT] = {0.0f, 0.2f, 0.2f, 0.03f, 0.03f, 0.14f, 0.14f};
static const float BARE[BP_COUNT] = {1.0f, 0.0f, 0.0f, 0.25f, 0.25f, 0.0f, 0.0f};
static const float PROJ[BP_COUNT] = {0.05f, 0.12f, 0.1f, 0.05f, 0.05f, 0.115f, 0.115f};
static const float FLAMES[BP_COUNT] = {0.1f, 0.25f, 0.5f, 0.35f, 0.35f, 1.0f, 1.0f};
static const float K_MIN[BP_COUNT] = {10.0f, 9.0f, 9.0f, 1.5f, 1.5f, 1.5f, 1.5f};
static const float K_MAX[BP_COUNT] = {40.0f, 90.0f, 90.0f, 120.0f, 120.0f, 120.0f, 120.0f};
/* J/m^2K of the shell: ~7 mm of tissue over the head and trunk, and the
 * thin fingers and toes for the limbs, which is why they cool first. */
static const float SHELL_C[BP_COUNT] = {25000.0f, 25000.0f, 25000.0f, 10000.0f, 10000.0f, 10000.0f, 10000.0f};
/* Crush: muscle mass (kg), the area a resting weight bears on (m^2) and the
 * static force that breaks the part's bone (N). */
static const float MUSCLE_KG[BP_COUNT] = {0.5f, 6.0f, 6.0f, 3.5f, 3.5f, 11.0f, 11.0f};
static const float PRESS_AREA[BP_COUNT] = {0.02f, 0.08f, 0.08f, 0.03f, 0.03f, 0.06f, 0.06f};
static const float BREAK_N[BP_COUNT] = {6000.0f, 3500.0f, 4000.0f, 2000.0f, 2000.0f, 4000.0f, 4000.0f};

/* ------------------------------------------------------------ helpers */

static float frand_s(uint32_t *state) { return chance_unit(state); }

static float frand(health *h) { return frand_s(&h->rng); }

static uint32_t hash32(uint32_t x) { return chance_hash(x); }

/* A bounded wander for short-term variability: each call redraws the
 * target within +-amp and eases `cur` toward it over `tau` seconds, so the
 * result never leaves [-amp, amp] and stays smooth from step to step. */
static float wander(uint32_t *rng, float cur, double dt, double tau, float amp)
{
    float target = (frand_s(rng) * 2.0f - 1.0f) * amp;
    return cur + (target - cur) * (float)(1.0 - exp(-dt / tau));
}

static float fclamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float maxf(float a, float b) { return a > b ? a : b; }
static float minf(float a, float b) { return a < b ? a : b; }

/* 0 below a, 1 above b, smooth in between. */
static float ramp(float v, float a, float b)
{
    float t = fclamp((v - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float lag(float cur, float target, double dt, double tau)
{
    return cur + (target - cur) * (float)(1.0 - exp(-dt / tau));
}

/* Adrenoceptor occupancy by circulating adrenaline, as Emax models: beta
 * effects (rate, contractility, beta-2 vasodilation) come at a fraction
 * of the levels that clamp the vessels through alpha receptors, which is
 * why a small dose lowers diastolic pressure and a large one raises it. */
static float catechol_beta(const health *h) { return h->catechol / (h->catechol + ADR_BETA_EC50); }

static float catechol_alpha(const health *h)
{
    float c2 = h->catechol * h->catechol;
    return c2 / (c2 + ADR_ALPHA_EC50 * ADR_ALPHA_EC50);
}

/* Haemoglobin saturation from PO2 (Severinghaus 1979). */
static float severinghaus(float po2)
{
    if (po2 <= 0.0f) return 0.0f;
    double p = (double)po2;
    return (float)(1.0 / (23400.0 / (p * p * p + 150.0 * p) + 1.0));
}

static float dehydration(const health *h) { return maxf(0.0f, 1.0f - h->water / WATER_NORMAL); }
static float hct(const health *h) { return h->blood > 0.05f ? h->rbc / h->blood : 0.0f; }
float health_hb(const health *h) { return hct(h) * 33.3f; }
/* Training lifts the aerobic ceiling by up to a sixth (VO2max 60 -> 69
 * mL/kg/min) and the power held at threshold with it. */
static float aero_gain(const health *h) { return h->base.metab_gain * (1.0f + 0.15f * h->fitness); }

static float vo2max_l(float gain) { return VO2MAX_W * gain / J_PER_ML_O2 * 0.06f; }

/* Opioid the brain sees: naloxone takes its receptors while it lasts. */
static float opioid_free(const health *h) { return h->naloxone > 0.0f ? 0.03f * h->opioid : h->opioid; }

float health_resp_depression(const health *h)
{
    float o = opioid_free(h), ec = OPI_RESP_EC50 / (1.0f + h->bac / 0.8f);
    float o3 = o * o * o, d_o = o3 / (o3 + ec * ec * ec);
    float d_a = 0.9f * ramp(h->bac, 2.5f, 5.0f);
    return 1.0f - (1.0f - d_o) * (1.0f - d_a);
}

float health_sedation(const health *h)
{
    float o = opioid_free(h);
    return o / (o + 40.0f) + h->bac / 3.5f;
}

static int is_limb(int part) { return part >= BP_LARM; }
static int is_leg(int part) { return part == BP_LLEG || part == BP_RLEG; }
static int is_arm(int part) { return part == BP_LARM || part == BP_RARM; }

static void die(health *h, int cause);

void health_log(health *h, const char *fmt, ...)
{
    memmove(h->log[1], h->log[0], sizeof h->log[0] * (HEALTH_LOG - 1));
    memmove(&h->log_age[1], &h->log_age[0], sizeof h->log_age[0] * (HEALTH_LOG - 1));
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(h->log[0], sizeof h->log[0], fmt, ap);
    va_end(ap);
    h->log_age[0] = 0.0f;
    h->log_count++;
}

static const char *const PART_NAMES[BP_COUNT] = {"Head",      "Chest",    "Abdomen",  "Left arm",
                                                 "Right arm", "Left leg", "Right leg"};
static const char *const PART_NAMES_LC[BP_COUNT] = {"head",      "chest",    "abdomen",  "left arm",
                                                    "right arm", "left leg", "right leg"};
static const char *const BONE_NAMES[BP_COUNT] = {"skull",         "ribs",       "pelvis",     "left forearm",
                                                 "right forearm", "left tibia", "right tibia"};
static const char *const ORGAN_NAMES[ORG_COUNT] = {"Brain", "Heart", "Lungs", "Liver", "Kidneys", "Gut"};

static const char *const RHYTHM_NAMES[RHYTHM_COUNT] = {"Sinus rhythm",
                                                       "Ventricular fibrillation",
                                                       "Asystole",
                                                       "Atrial fibrillation",
                                                       "Ventricular tachycardia",
                                                       "Pulseless ventricular tachycardia",
                                                       "Pulseless electrical activity",
                                                       "Complete heart block",
                                                       "First-degree AV block",
                                                       "Second-degree AV block (Wenckebach)",
                                                       "Second-degree AV block (Mobitz II)",
                                                       "Atrial flutter",
                                                       "Supraventricular tachycardia"};
/* What a monitor prints under the heart rate: 12 characters at most. */
static const char *const RHYTHM_SHORT[RHYTHM_COUNT] = {"SINUS",      "VF",           "ASYSTOLE",  "AF",
                                                       "VT",         "PULSELESS VT", "PEA",       "AV BLOCK III",
                                                       "AV BLOCK I", "WENCKEBACH",   "MOBITZ II", "FLUTTER",
                                                       "SVT"};

const char *health_rhythm_name(int rhythm) { return rhythm >= 0 && rhythm < RHYTHM_COUNT ? RHYTHM_NAMES[rhythm] : "?"; }
const char *health_rhythm_short(int rhythm)
{
    return rhythm >= 0 && rhythm < RHYTHM_COUNT ? RHYTHM_SHORT[rhythm] : "?";
}

int health_rhythm_perfusing(int rhythm)
{
    return rhythm == RHYTHM_SINUS || rhythm == RHYTHM_AF || rhythm == RHYTHM_VT || rhythm == RHYTHM_AVB3 ||
           rhythm == RHYTHM_AVB1 || rhythm == RHYTHM_WENCK || rhythm == RHYTHM_MOBITZ2 || rhythm == RHYTHM_FLUTTER ||
           rhythm == RHYTHM_SVT;
}

int health_rhythm_shockable(int rhythm) { return rhythm == RHYTHM_VF || rhythm == RHYTHM_PVT; }

const char *health_part_name(int part) { return part >= 0 && part < BP_COUNT ? PART_NAMES[part] : "?"; }
const char *health_bone_name(int part) { return part >= 0 && part < BP_COUNT ? BONE_NAMES[part] : "?"; }
const char *health_organ_name(int organ) { return organ >= 0 && organ < ORG_COUNT ? ORGAN_NAMES[organ] : "?"; }

const char *health_death_text(int cause)
{
    switch (cause) {
    case DEATH_BLOOD_LOSS: return "Bled to death (haemorrhagic shock)";
    case DEATH_DROWNING: return "Drowned";
    case DEATH_SUFFOCATION: return "Suffocated";
    case DEATH_HEAD_INJURY: return "Fatal head injury";
    case DEATH_CARDIAC: return "Cardiac arrest";
    case DEATH_SEPSIS: return "Septic shock from an infected wound";
    case DEATH_DEHYDRATION: return "Died of dehydration";
    case DEATH_STARVATION: return "Starved to death";
    case DEATH_HYPOTHERMIA: return "Hypothermia";
    case DEATH_HYPERTHERMIA: return "Heat stroke";
    case DEATH_TRAUMA: return "Crushed";
    case DEATH_BURNS: return "Burns (burn shock)";
    case DEATH_OVERDOSE: return "Overdose: breathing stopped";
    default: return "Alive";
    }
}

/* --------------------------------------------------------------- init */

/* The heart and vessels of this constitution, full and at rest. */
static void start_circulation(health *h)
{
    circ_init(&h->cv, h->base.blood_per_kg * 75.0f, h->base.heart_size, h->base.art_stiff);
    cond_init(&h->cond);
    /* A neutral body's heart keeps the same time whatever its seed, as
     * the rest of it does; a varied one's has a stream of its own. */
    h->cond.rng = h->base.vary ? hash32(h->rng ^ 0xC0DE5EEDu) : 0xC0DE5EEDu;
    auto_init(&h->ans, h->base.hr_rest);
    h->blood = circ_volume(&h->cv) / 1000.0f;
    h->rbc = h->blood * 0.45f;
}

/* An exponential threshold for a summed hazard (mean 1), from 32 random
 * bits. */
static float due_after(uint32_t bits) { return -logf(((float)(bits >> 8) + 0.5f) * (1.0f / 16777216.0f)); }

/* Sums a rare onset's hazard; 1 once it passes the threshold, which then
 * starts over. A body saved before thresholds existed draws its own. */
static int onset_due(health *h, float *risk, float *due, float rate)
{
    if (rate <= 0.0f) return 0;
    if (*due <= 0.0f) *due = due_after(chance_next(&h->rng));
    *risk += rate;
    if (*risk < *due) return 0;
    *risk = 0.0f;
    *due = due_after(chance_next(&h->rng));
    return 1;
}

void health_init(health *h, uint32_t seed)
{
    memset(h, 0, sizeof *h);
    h->rng = seed;
    h->vrng = hash32(h->rng ^ 0xA5A5A5A5u);
    h->vte_due = due_after(hash32(seed ^ 0x7E1A0C10u));
    h->ad_due = due_after(hash32(seed ^ 0xA0127A00u));
    h->tdp_due = due_after(hash32(seed ^ 0x7D9C0A00u));
    h->orth_due = due_after(hash32(seed ^ 0x0A7B5000u));
    h->upright_s = 600.0f; /* long on its feet: no rise to faint from */
    h->base.hr_rest = HR_REST;
    h->base.map_set = MAP_SET;
    h->base.pain_gain = h->base.clot_gain = h->base.metab_gain = 1.0f;
    h->base.heart_size = h->base.art_stiff = h->base.baro_gain = h->base.venous_tone = h->base.symp_noise = 1.0f;
    h->base.hr_max = 200.0f;
    h->sa_reserve = 1.0f;
    h->base.mass = 75.0f;
    h->base.blood_per_kg = 70.0f;
    for (int i = 0; i < BP_COUNT; i++) {
        h->part[i].integrity = 1.0f;
        h->part[i].skin = is_limb(i) ? 31.0f : 33.5f; /* clothed at rest in 20 C air */
    }
    for (int i = 0; i < ORG_COUNT; i++) h->organ[i] = 1.0f;

    h->blood = BLOOD_NORMAL;
    h->rbc = BLOOD_NORMAL * 0.45f;
    h->water = WATER_NORMAL;
    h->stomach_water = 0.2f;
    h->stomach_kcal = 250.0f;
    h->glycogen = 1600.0f;
    h->fat = FAT_NORMAL;

    h->hr = h->base.hr_rest;
    h->sv = 75.0f;
    h->co = h->base.hr_rest * 75.0f / 1000.0f;
    h->svr = SVR0;
    h->map = h->base.map_set;
    h->sbp = 120.0f;
    h->dbp = 80.0f;
    h->symp = 0.15f;
    h->rhythm = RHYTHM_SINUS;
    h->last_r = h->prev_r = h->next_r = h->atria_prev = -1.0;
    h->cpr_since = 1e6f;
    h->cpr.depth = CPR_GUIDE;
    h->brain_flow = 1.0f;

    h->rr = 14.0f;
    h->breathing = 1;
    h->o2_store = O2_VOL * 100.0f / 713.0f;
    h->pao2 = 100.0f;
    h->sao2 = h->spo2_shown = 0.975f;
    h->paco2 = 40.0f;
    h->etco2 = 37.0f;

    h->power = BMR_W;
    h->vo2 = BMR_W / J_PER_ML_O2 * 0.06f;
    h->wbal = WPRIME;
    h->lactate = 1.0f;
    h->temp = 37.0f;
    h->vaso = 0.2f;
    h->air_temp = 20.0f;
    h->potassium = 4.2f;
    h->magnesium = MG_NORMAL;

    h->brain_o2 = 1.0f;
    chem_init(&h->serum);
    h->brain_ref = 1.0f;
    h->woke_s = DOWN_S;
    brain_init(&h->mind);
    h->icp = 10.0f;
    h->conscious = CONS_ALERT;
    h->level = 1.0f;

    for (int i = 0; i < HEALTH_WAVE_LEN; i++) {
        h->art[i] = 80.0f;
        h->pleth[i] = 0.0f;
    }
    for (int i = 0; i < HEALTH_LOG; i++) h->log_age[i] = 1e9f;
    start_circulation(h);
}

/* Nobody is born mid-collapse: the circuit starts from resting lying-down
 * volumes, and standing up from them drains the chest into the legs and
 * sets the reflex racing. Settle a copy standing still for half a minute
 * and keep its blood, reflex state and readings, so the first frame
 * already shows a body at rest. Its clocks and logs are thrown away. */
void health_settle(health *h)
{
    health *t = mem_alloc(sizeof *t);
    memcpy(t, h, sizeof *t);
    health_env e = {0};
    e.on_ground = 1;
    e.airway = AIRWAY_AIR;
    e.water_temp = e.air_temp = e.contact_temp = 20.0;
    /* Stop as the atria fire, the start of a beat, and start this body's
     * sinus node at that same instant so the copied volumes fit the beat. */
    double fired = -1.0;
    for (int i = 0; i < 40 * 60; i++) {
        health_step(t, &e, 1.0 / 60.0);
        if (i >= 30 * 60 && fired >= 0.0 && t->cond.t_atria != fired) break;
        fired = t->cond.t_atria;
    }
    h->cond.sa_phase = 1.0f;
    /* The whole circuit, last beat's readings included, on this body's clock. */
    long long steps = h->cv.steps;
    h->cv = t->cv;
    h->cv.steps = steps;
    h->cv.beat_t = -1.0;
    h->ans = t->ans;
    h->hr = t->hr;
    h->sv = t->sv;
    h->co = t->co;
    h->svr = t->svr;
    h->map = t->map;
    h->sbp = t->sbp;
    h->dbp = t->dbp;
    /* And the monitor's history, or the first sweep after a spawn shows
     * the buffers' flat fill and then steps up into the real waves. */
    memcpy(h->ecg, t->ecg, sizeof h->ecg);
    memcpy(h->art, t->art, sizeof h->art);
    memcpy(h->pleth, t->pleth, sizeof h->pleth);
    memcpy(h->capno, t->capno, sizeof h->capno);
    h->wave_pos = t->wave_pos;
    h->wave_n = t->wave_n;
    mem_free(t);
}

void health_bench_body(health *h, health_env *e, uint32_t seed)
{
    health_init_varied(h, seed);
    health_settle(h);
    health_injure(h, health_debug_find("afib"), -1);
    health_injure(h, health_debug_find("artery"), BP_LLEG);
    *e = (health_env){0};
    e->speed = 4.0;
    e->on_ground = 1;
    e->airway = AIRWAY_AIR;
    e->water_temp = e->air_temp = e->contact_temp = 2.0;
}

void health_init_varied(health *h, uint32_t seed)
{
    health_init(h, seed);
    /* Drawn from a hash of seed, not h->rng itself: the constitution must
     * not depend on how it happens to be mixed, and must not shift the
     * sequence health_init already handed out to injuries. */
    uint32_t s = hash32(seed);
    h->base.hr_rest = 55.0f + 30.0f * frand_s(&s);   /* bpm */
    h->base.map_set = 85.0f + 16.0f * frand_s(&s);   /* mmHg */
    h->base.pain_gain = 0.8f + 0.4f * frand_s(&s);
    h->base.clot_gain = 0.75f + 0.6f * frand_s(&s);
    h->base.metab_gain = 0.92f + 0.18f * frand_s(&s);
    h->base.cold_bias = -0.4f + 0.8f * frand_s(&s);
    h->base.heart_size = 0.85f + 0.3f * frand_s(&s);
    h->base.art_stiff = 0.75f + 0.5f * frand_s(&s);
    h->base.blood_per_kg = 65.0f + 10.0f * frand_s(&s);
    h->base.baro_gain = 0.7f + 0.6f * frand_s(&s);
    h->base.venous_tone = 0.9f + 0.2f * frand_s(&s);
    h->base.symp_noise = 0.5f + 1.0f * frand_s(&s);
    h->base.vary = 1;
    h->vrng = hash32(s); /* a stream of its own for the short-term wander */
    h->base.hr_max = 185.0f + 30.0f * frand_s(&s); /* drawn last: the earlier draws stay as they were */
    h->base.mass = 60.0f + 30.0f * frand_s(&s);
    h->base.accessory = frand_s(&s) < 0.002f;
    h->base.dual_node = frand_s(&s) < 0.0033f;

    h->hr = h->base.hr_rest;
    h->co = h->base.hr_rest * 75.0f / 1000.0f;
    h->map = h->base.map_set;
    start_circulation(h);
    h->power = BMR_W * h->base.metab_gain;
    h->vo2 = h->power / J_PER_ML_O2 * 0.06f;
}

/* ------------------------------------------------------------ injuries */

static wound *add_wound(health *h, int part, int kind, float depth, int arterial, float contamination)
{
    wound *w = NULL;
    if (h->wound_count < HEALTH_MAX_WOUNDS) {
        w = &h->wounds[h->wound_count++];
    } else {
        /* Merge into the least severe existing wound rather than drop it. */
        w = &h->wounds[0];
        for (int i = 1; i < h->wound_count; i++)
            if (h->wounds[i].bleed0 < w->bleed0) w = &h->wounds[i];
    }
    memset(w, 0, sizeof *w);
    w->part = (uint8_t)part;
    w->kind = (uint8_t)kind;
    w->depth = fclamp(depth, 0.0f, 1.0f);
    w->arterial = (uint8_t)arterial;
    /* Capillary/venous ooze grows with depth; a severed artery pours, and
     * deeper cuts reach bigger arteries (a femoral bleed tops 1 L/min). */
    w->bleed0 = arterial ? 150.0f + 850.0f * w->depth * w->depth : 3.0f + 60.0f * w->depth * w->depth;
    w->bleed = w->bleed0;
    w->contamination = fclamp(contamination, 0.0f, 1.0f);
    return w;
}

static void break_bone(health *h, int part, int open)
{
    body_part *p = &h->part[part];
    if (p->fracture == FX_OPEN || (p->fracture == FX_CLOSED && !open)) return;
    p->fracture = (uint8_t)(open ? FX_OPEN : FX_CLOSED);
    p->fracture_heal = 0.0f;
    p->splinted = 0;
    if (open) add_wound(h, part, WOUND_OPEN_FRACTURE, 0.6f, 0, 0.45f);
    /* Broken long bones and the pelvis bleed into the surrounding tissue. */
    if (part == BP_ABDOMEN) p->internal += 60.0f + 90.0f * frand(h);
    else if (is_leg(part)) p->internal += 20.0f + 25.0f * frand(h);
    else if (is_limb(part)) p->internal += 5.0f + 10.0f * frand(h);
    health_log(h, "%s fracture: %s", open ? "Open" : "Closed", BONE_NAMES[part]);
}

static void head_injury(health *h, float s)
{
    if (s < 0.1f) return;
    body_part *p = &h->part[BP_HEAD];
    p->integrity = maxf(0.0f, p->integrity - 0.6f * minf(s, 1.0f));
    if (s > 0.35f) {
        h->concussion = maxf(h->concussion, 5.0f + 60.0f * (s - 0.35f));
        health_log(h, "Knocked out: concussion");
    }
    h->confusion = maxf(h->confusion, 60.0f + 600.0f * minf(s, 1.0f));
    if (frand(h) < ramp(s, 0.55f, 0.9f)) break_bone(h, BP_HEAD, s > 0.85f && frand(h) < 0.5f);
    if (frand(h) < ramp(s, 0.5f, 0.95f)) {
        h->ich_rate += 3.0f + 20.0f * minf(s, 1.0f) * frand(h);
        health_log(h, "Bleeding inside the skull");
    }
    if (s > 1.0f) {
        h->organ[ORG_BRAIN] = maxf(0.0f, h->organ[ORG_BRAIN] - (s - 1.0f) * 2.5f);
        h->ich_rate += 40.0f * (s - 1.0f);
    }
    /* The same blow shears the motor centres, the cortex first and the
     * brainstem only when it is hard enough to reach that deep. */
    brain_trauma(&h->mind, s);
}

/* A rib's end that tore the lung: about one tear in five leaves a flap
 * that lets air out of the lung and won't let it back, and the
 * pneumothorax goes on to tension. One already vented by a needle stays
 * vented. */
static void ptx_tear(health *h)
{
    if (h->ptx_valve == PTX_NONE && frand(h) < 0.2f) h->ptx_valve = PTX_VALVE;
}

/* mV of injury current the shut artery's territory shows on its leads:
 * it rises over the first minutes, holds while the artery stays shut and
 * eases as the dead wall stops carrying it (days); once the artery
 * opens it settles within an hour or two. */
static float mi_st(const health *h)
{
    if (h->mi_artery == MI_NONE) return 0.0f;
    const float shut = h->mi_min - (h->mi_open ? h->mi_open_min : 0.0f);
    const float st = 0.25f * ramp(shut, 0.0f, 10.0f) * (1.0f - 0.7f * ramp(shut, 720.0f, 4320.0f));
    return h->mi_open ? st * expf(-h->mi_open_min / 30.0f) + 0.03f * h->mi_dead : st;
}

/* The shut artery's ischaemic, still living muscle: it doesn't squeeze. */
static int mi_shut(const health *h) { return h->mi_artery != MI_NONE && !h->mi_open; }

/* An infarct's dead wall never squeezes again; while the artery is shut
 * its living muscle doesn't either. The RCA also feeds most of the right
 * ventricle. */
static void mi_squeeze(const health *h, circ_input *ci)
{
    const float share = infarct_share(h->mi_artery);
    ci->emax_l *= 1.0f - share * h->mi_dead;
    if (!mi_shut(h)) return;
    ci->emax_l *= 1.0f - 0.8f * share * (1.0f - h->mi_dead) / maxf(1.0f - share * h->mi_dead, 0.1f);
    if (h->mi_artery == MI_RCA) ci->emax_r *= 0.7f;
}

/* /s hazard of VF from a shut artery (infarct.c). */
static float mi_vf(const health *h) { return mi_shut(h) ? infarct_vf_rate(h->mi_min) : 0.0f; }

void health_st_leads(const health *h, float out[LEAD_COUNT])
{
    infarct_st(h->mi_artery, mi_st(h), out);
    /* A heart starved everywhere (demand, not a clot) lowers ST in most
     * leads and lifts it in aVR. */
    const float d = h->ischemia > 1.0f ? 0.08f * minf(h->ischemia, 3.0f) : 0.0f;
    for (int i = 0; i < LEAD_COUNT; i++) out[i] += i == LEAD_AVR ? 0.6f * d : (i == LEAD_V1 ? 0.0f : -d);
}

/* A wound through the heart's wall: g is mL/s per mmHg of the right
 * ventricle's pressure, so 0.02 bleeds about 10 mL a minute into the sac
 * from a resting heart. */
static void heart_hole(health *h, float g)
{
    h->peri_leak = minf(1.0f, h->peri_leak + g);
    health_log(h, "Bleeding around the heart");
}

static void chest_injury(health *h, float s)
{
    if (s < 0.1f) return;
    body_part *p = &h->part[BP_CHEST];
    p->integrity = maxf(0.0f, p->integrity - 0.5f * minf(s, 1.0f));
    if (frand(h) < ramp(s, 0.3f, 0.8f)) {
        break_bone(h, BP_CHEST, 0);
        if (frand(h) < 0.35f) {
            h->pneumothorax = minf(1.0f, h->pneumothorax + 0.15f + 0.45f * frand(h));
            health_log(h, "Collapsed lung (pneumothorax)");
            ptx_tear(h);
        }
    }
    h->organ[ORG_LUNGS] = maxf(0.0f, h->organ[ORG_LUNGS] - 0.4f * ramp(s, 0.4f, 1.2f));
    float heart = 0.4f * ramp(s, 0.65f, 1.3f);
    if (heart > 0.01f) {
        h->organ[ORG_HEART] = maxf(0.0f, h->organ[ORG_HEART] - heart);
        health_log(h, "Heart contusion");
        /* A blow hard enough to bruise the heart can split its thin
         * right ventricle. */
        if (frand(h) < 0.3f * ramp(s, 0.7f, 1.3f)) heart_hole(h, 0.005f + 0.02f * frand(h));
        /* Or tear the lining of the artery just under the breastbone, the
         * LAD, and shut it: a heart attack from a blow. */
        if (frand(h) < 0.05f * ramp(s, 0.7f, 1.3f)) health_heart_attack(h, MI_LAD);
    }
    if (s > 0.8f) p->internal += 30.0f * (s - 0.8f) / 0.2f * frand(h);
}

static void abdomen_injury(health *h, float s)
{
    if (s < 0.1f) return;
    body_part *p = &h->part[BP_ABDOMEN];
    p->integrity = maxf(0.0f, p->integrity - 0.5f * minf(s, 1.0f));
    if (frand(h) < ramp(s, 0.45f, 1.0f)) {
        float cut = 0.2f + 0.3f * frand(h);
        h->organ[ORG_LIVER] = maxf(0.0f, h->organ[ORG_LIVER] - cut);
        p->internal += 30.0f + 120.0f * minf(s, 1.2f) * frand(h);
        health_log(h, "Liver or spleen torn: internal bleeding");
    }
    if (frand(h) < ramp(s, 0.4f, 1.0f)) h->organ[ORG_KIDNEYS] = maxf(0.0f, h->organ[ORG_KIDNEYS] - 0.2f);
    if (frand(h) < ramp(s, 0.4f, 1.0f)) h->organ[ORG_GUT] = maxf(0.0f, h->organ[ORG_GUT] - 0.3f);
}

/* A shoulder (anterior, from a fall on the outstretched hand or a blow)
 * or an elbow out of joint. Arms only. */
static void dislocate(health *h, int part, int kind)
{
    body_part *p = &h->part[part];
    if (!is_arm(part) || p->dislocated || p->fracture) return;
    p->dislocated = (uint8_t)kind;
    p->pain_spike = PAIN_SCALE;
    health_log(h, "Dislocated %s %s", part == BP_LARM ? "left" : "right", kind == DISLOC_ELBOW ? "elbow" : "shoulder");
}

static void limb_injury(health *h, int part, float s)
{
    if (s < 0.1f) return;
    body_part *p = &h->part[part];
    p->integrity = maxf(0.0f, p->integrity - 0.6f * minf(s, 1.0f));
    if (frand(h) < ramp(s, 0.3f, 0.9f)) break_bone(h, part, s > 0.8f && frand(h) < 0.5f);
    else if (is_arm(part) && frand(h) < 0.4f * ramp(s, 0.2f, 0.6f)) dislocate(h, part, DISLOC_SHOULDER);
    else if (frand(h) < ramp(s, 0.15f, 0.5f)) {
        p->sprain = maxf(p->sprain, 0.3f + 0.5f * frand(h));
        health_log(h, "%s sprained", PART_NAMES[part]);
    }
}

void health_fall(health *h, double dv, double cushion)
{
    if (h->dead) return;
    float v = (float)(dv * cushion);
    if (v < 5.0f) return;
    h->hurt_flash = minf(1.0f, h->hurt_flash + (v - 4.0f) * 0.15f);

    /* Legs take the landing: bruising, sprained ankles, then fractures. */
    for (int leg = BP_LLEG; leg <= BP_RLEG; leg++) {
        body_part *p = &h->part[leg];
        p->integrity = maxf(0.0f, p->integrity - fclamp((v - 5.0f) * 0.05f, 0.0f, 0.9f));
        float t = fclamp((v - 6.5f) / 6.0f, 0.0f, 1.0f);
        if (frand(h) < t * t) {
            break_bone(h, leg, v > 11.0f && frand(h) < 0.6f * ramp(v, 11.0f, 16.0f));
        } else if (frand(h) < 0.6f * ramp(v, 5.5f, 9.0f)) {
            p->sprain = maxf(p->sprain, 0.3f + 0.5f * frand(h));
            health_log(h, "%s sprained", PART_NAMES[leg]);
        }
    }
    /* Arms brace the fall: wrist fractures, or the load levers the
     * shoulder (sometimes the elbow) out of joint. */
    for (int arm = BP_LARM; arm <= BP_RARM; arm++) {
        h->part[arm].integrity = maxf(0.0f, h->part[arm].integrity - fclamp((v - 7.0f) * 0.04f, 0.0f, 0.6f));
        if (frand(h) < 0.5f * ramp(v, 8.0f, 14.0f)) break_bone(h, arm, 0);
        else if (v > 6.5f && frand(h) < 0.3f * ramp(v, 6.5f, 11.0f))
            dislocate(h, arm, frand(h) < 0.7f ? DISLOC_SHOULDER : DISLOC_ELBOW);
    }
    /* Hard landings travel up the skeleton. */
    if (v > 9.0f) {
        float s = (v - 9.0f) / 8.0f;
        if (frand(h) < ramp(v, 10.0f, 17.0f)) break_bone(h, BP_ABDOMEN, 0);
        abdomen_injury(h, s * (0.6f + 0.6f * frand(h)));
        chest_injury(h, (v - 10.0f) / 7.0f * (0.6f + 0.6f * frand(h)));
    }
    if (v > 11.0f) head_injury(h, (v - 11.0f) / 9.0f * (0.5f + 0.7f * frand(h)));
    /* A hard landing on the head or feet can burst a cervical vertebra
     * and crush the cord. The threshold is the impact speed that starts
     * to fracture the spine in the model; a fall from about 16 m. */
    if (v >= 16.0f) health_spinal_injure(h, SPINE_C5, 1);
}

void health_blunt(health *h, int part, double dv)
{
    if (h->dead || part < 0 || part >= BP_COUNT) return;
    float s = ((float)dv - 6.0f) / 12.0f;
    if (s <= 0.0f) return;
    h->hurt_flash = minf(1.0f, h->hurt_flash + s);
    switch (part) {
    case BP_HEAD: head_injury(h, s); break;
    case BP_CHEST: chest_injury(h, s); break;
    case BP_ABDOMEN: abdomen_injury(h, s); break;
    default: limb_injury(h, part, s); break;
    }
    /* The spine fails at the impact that also bruises the part over it:
     * the neck under a head blow, the thoracic cord under the chest, the
     * lumbar roots under the abdomen. */
    if (part == BP_HEAD && dv >= 24.0) health_spinal_injure(h, SPINE_C5, 1);
    else if (part == BP_CHEST && dv >= 30.0) health_spinal_injure(h, SPINE_T4, 1);
    else if (part == BP_ABDOMEN && dv >= 32.0) health_spinal_injure(h, SPINE_L1, 1);
}

/* The neurological level a lesion takes its strength from. The key
 * myotomes are C5 elbow flexion, C6 wrist extension, C7 elbow extension,
 * C8 finger flexion, T1 finger abduction, L2 hip flexion, L3 knee
 * extension, L4 ankle dorsiflexion, L5 long-toe extension and S1 ankle
 * plantar flexion (Kirshblum et al. 2011, CREDITS.md). The model lumps
 * each limb into one strength, so the values between those levels are a
 * smooth estimate, not a grade for every muscle. */
static float spine_arm_strength(int level)
{
    if (level <= SPINE_C4) return 0.0f;
    if (level == SPINE_C5) return 0.40f;
    if (level == SPINE_C6) return 0.55f;
    if (level == SPINE_C7) return 0.70f;
    if (level == SPINE_C8) return 0.85f;
    return 1.0f;
}

static float spine_leg_strength(int level)
{
    if (level <= SPINE_T12) return 0.0f;
    if (level == SPINE_L1) return 0.15f;
    if (level == SPINE_L2) return 0.35f;
    if (level == SPINE_L3) return 0.55f;
    if (level == SPINE_L4) return 0.75f;
    if (level == SPINE_L5) return 0.90f;
    return 1.0f;
}

static float spine_trunk_strength(int level)
{
    if (level <= SPINE_C4) return 0.30f;
    if (level <= SPINE_T5) return 0.45f;
    if (level <= SPINE_T12) return 0.70f;
    return 1.0f;
}

float health_spinal_strength(const health *h, int part)
{
    if (!h->spine_level || h->spine_level >= SPINE_COUNT || h->spine_level == SPINE_NONE) return 1.0f;
    float s = 1.0f;
    if (part == BP_LARM || part == BP_RARM) s = spine_arm_strength(h->spine_level);
    else if (part == BP_LLEG || part == BP_RLEG) s = spine_leg_strength(h->spine_level);
    else if (part == BP_CHEST || part == BP_ABDOMEN) s = spine_trunk_strength(h->spine_level);
    /* An incomplete lesion leaves a share of the pathways: the cord below
     * it still carries some voluntary drive. */
    if (!h->spine_complete) s = 0.35f + 0.65f * s;
    return s;
}

const char *health_spine_name(int level)
{
    static const char *const NAMES[SPINE_COUNT] = {
        NULL, "C1", "C2",  "C3",  "C4",  "C5", "C6", "C7", "C8", "T1", "T2", "T3", "T4", "T5", "T6", "T7",
        "T8", "T9", "T10", "T11", "T12", "L1", "L2", "L3", "L4", "L5", "S1", "S2", "S3", "S4", "S5",
    };
    return level > SPINE_NONE && level < SPINE_COUNT ? NAMES[level] : NULL;
}

const brain *health_brain(const health *h) { return &h->mind; }

float health_ph(const health *h) { return chem_ph(&h->serum, h->paco2); }

void health_tracts(const health *h, brain_tracts *t)
{
    brain_drive(&h->mind, t);
    /* Whatever the brain sends, the cord has to carry it. A complete
     * lesion stops every tract below it alike: that is why a cord injury
     * leaves a limb slack rather than posturing. The arms take the arm's
     * myotomes and the legs the leg's, as the voluntary drive does. */
    const float arms = health_spinal_strength(h, BP_RARM), legs = health_spinal_strength(h, BP_RLEG);
    const float through = minf(arms, legs);
    for (int s = 0; s < BR_SIDES; s++) {
        t->cortico[s] *= through;
        t->rubro[s] *= arms;
        t->extensor[s] *= through;
    }
}

void health_spinal_injure(health *h, int level, int complete)
{
    if (h->dead || level <= SPINE_NONE || level >= SPINE_COUNT) return;
    /* The cord does not heal, so a second injury only adds to the first:
     * the higher level stands, and it is complete if either lesion is. With
     * one level for the whole cord that overstates a partial lesion above a
     * complete one, but never gives a paralysed limb back. */
    complete = complete || h->spine_complete;
    if (h->spine_level != SPINE_NONE && h->spine_level < level) level = h->spine_level;
    if (h->spine_level == level && h->spine_complete == complete) return;
    h->spine_level = level;
    h->spine_complete = complete;
    /* The sympathetic preganglionic neurons sit in T1 to L2 and lose their
     * supraspinal drive below the lesion. A lesion at T6 or above takes the
     * splanchnic bed and, at the cervical levels, the cardiac accelerators
     * too: vasodilation, venous pooling and a pulse the vagus alone slows
     * (Furlan & Fehlings 2008, CREDITS.md). */
    const int high = level <= SPINE_T6;
    h->spine_shock = maxf(h->spine_shock, high ? (h->spine_complete ? 1.0f : 0.55f) : 0.0f);
    h->hurt_flash = maxf(h->hurt_flash, 0.4f);
    health_log(h, "%s spinal cord injury at %s", h->spine_complete ? "Complete" : "Incomplete",
               health_spine_name(level));
    if (h->spine_shock > 0.1f) health_log(h, "Neurogenic shock");
}

/* Commotio cordis (Link et al. 1998 and 2003, CREDITS.md): in swine, a
 * baseball-sized blow over the heart started VF in 68% of impacts at 40
 * mph (17.9 m/s), 7% at 25, fewer again at 50 and none at 20; the pressure
 * spike it raises in the ventricle has to fall in a band. Modelled as a
 * bell over the log of the speed, scaled by how hard the object is (soft
 * balls carried the least risk). */
#define COMMOTIO_V 17.9
#define COMMOTIO_P 0.68
#define COMMOTIO_SPREAD 0.32   /* in ln(speed): 7% at 25 mph as measured, under 1% at 20 */
#define COMMOTIO_OVER_HEART 0.5 /* share of chest blows that land over the heart's outline */

static void stop_heart(health *h, int rhythm, int airway);

double health_commotio_risk(double speed, double hardness)
{
    if (speed <= 0.0 || hardness <= 0.0) return 0.0;
    double z = log(speed / COMMOTIO_V) / COMMOTIO_SPREAD;
    return COMMOTIO_P * fmin(hardness, 1.0) * exp(-z * z);
}

/* s after the R wave of the T wave's peak, as the ECG draws it. */
static float t_peak(const health *h) { return 0.04f + 0.25f * sqrtf(60.0f / maxf(h->hr, 1.0f)); }

int health_chest_blow(health *h, double speed, double hardness)
{
    if (h->dead || !health_rhythm_perfusing(h->rhythm) || h->rhythm == RHYTHM_VT) return 0;
    /* Only 10 to 30 ms before the T wave's peak, when part of the
     * ventricle has recovered and part has not: no other moment of the
     * cycle started VF. */
    float since = (float)(h->t - h->last_r), peak = t_peak(h);
    if (since < peak - 0.03f || since > peak - 0.01f) return 0;
    if ((double)frand(h) >= COMMOTIO_OVER_HEART || (double)frand(h) >= health_commotio_risk(speed, hardness)) return 0;
    stop_heart(h, RHYTHM_VF, AIRWAY_AIR);
    h->cause = DEATH_CARDIAC;
    health_log(h, "Chest blow stopped the heart (commotio cordis)");
    return 1;
}

void health_struck(health *h, double mass, double speed, double height, double softness)
{
    if (h->dead || mass <= 0.0 || speed <= 0.0) return;
    double e = 0.5 * mass * speed * speed * (1.0 - (double)fclamp((float)softness, 0.0f, 0.98f));
    if (e < 20.0) return;
    /* Severity on a log scale between a harmless and a devastating blow. */
#define SEV(lo, hi) (float)((log10(e) - log10(lo)) / (log10(hi) - log10(lo)))
    int part = 0;
    if (height >= 0.87) part = BP_HEAD;
    else if (height >= 0.6) part = frand(h) < 0.6f ? BP_CHEST : (frand(h) < 0.5f ? BP_LARM : BP_RARM);
    else if (height >= 0.45) part = BP_ABDOMEN;
    else part = frand(h) < 0.5f ? BP_LLEG : BP_RLEG;

    h->hurt_flash = 1.0f;
    health_log(h, "Hit by a %.0f kg block at %.1f m/s", mass, speed);
    switch (part) {
    case BP_HEAD: {
        float s = SEV(30.0, 3000.0);
        head_injury(h, s);
        /* A heavy load landing on the head also loads the neck and chest. */
        if (mass > 150.0) chest_injury(h, SEV(300.0, 20000.0));
        if (s > 1.3f) {
            h->dead = 1;
            h->cause = DEATH_TRAUMA;
            health_log(h, "Crushed by a falling block");
        }
        break;
    }
    case BP_CHEST:
        health_chest_blow(h, speed, 1.0 - softness);
        chest_injury(h, SEV(100.0, 10000.0));
        break;
    case BP_ABDOMEN: abdomen_injury(h, SEV(100.0, 8000.0)); break;
    default: limb_injury(h, part, SEV(50.0, 3000.0)); break;
    }
#undef SEV
}

void health_cut(health *h, int part, float severity, int arterial, float contamination)
{
    if (h->dead || part < 0 || part >= BP_COUNT) return;
    wound *w = add_wound(h, part, WOUND_CUT, severity, arterial, contamination);
    h->part[part].integrity = maxf(0.0f, h->part[part].integrity - 0.1f * severity);
    h->hurt_flash = minf(1.0f, h->hurt_flash + 0.3f + severity);
    if (arterial) health_log(h, "Artery cut on the %s: %.0f mL/min", PART_NAMES_LC[part], (double)w->bleed0);
    else health_log(h, "%s cut on the %s", severity > 0.5f ? "Deep" : "Shallow", PART_NAMES_LC[part]);
    /* A deep wound over the heart can reach it: the right ventricle lies
     * just behind the breastbone. */
    if (part == BP_CHEST && frand(h) < 0.25f * ramp(severity, 0.5f, 1.0f)) heart_hole(h, 0.01f + 0.03f * frand(h));
}

void health_break_bone(health *h, int part, int open)
{
    if (h->dead || part < 0 || part >= BP_COUNT) return;
    break_bone(h, part, open);
    h->hurt_flash = minf(1.0f, h->hurt_flash + 0.6f);
}

void health_dislocate(health *h, int part)
{
    if (h->dead || !is_arm(part)) return;
    dislocate(h, part, DISLOC_SHOULDER);
    h->hurt_flash = minf(1.0f, h->hurt_flash + 0.5f);
}

void health_abrasion(health *h, int part, float area_fraction, float contamination)
{
    if (h->dead || part < 0 || part >= BP_COUNT || !(area_fraction > 0.0f)) return;
    float area = fclamp(area_fraction, 0.01f, 1.0f);
    wound *w = add_wound(h, part, WOUND_ABRASION, 0.08f + 0.12f * area, 0, contamination);
    /* Shallow and wide: capillary ooze from the whole scraped area. */
    w->bleed0 = w->bleed = 2.0f + 25.0f * area;
    w->area = area;
    h->part[part].integrity = maxf(0.0f, h->part[part].integrity - 0.1f * area);
    h->hurt_flash = minf(1.0f, h->hurt_flash + 0.3f + area);
    health_log(h, "Skin scraped off the %s (%.0f%% of it)", PART_NAMES_LC[part], (double)(area * 100.0f));
}

/* Muscle under more than capillary pressure (~4 kPa, 30 mmHg) is starved of
 * blood; after a few hours it dies, sooner under a heavier load (the
 * clinical threshold for crush syndrome is about an hour of a limb under
 * rubble). Damage runs on the survival clock; bones give way at once. */
void health_crush(health *h, int part, double mass_kg, double dt)
{
    if (h->dead || part < 0 || part >= BP_COUNT || !(mass_kg > 0.0) || !(dt > 0.0)) return;
    body_part *p = &h->part[part];
    p->crush_next += (float)mass_kg;
    float force = (float)mass_kg * 9.81f, pressure = force / PRESS_AREA[part];
    float gh = (float)(dt * HEALTH_CLOCK / 3600.0);
    p->crush = minf(1.0f, p->crush + 0.5f * ramp(pressure, 4000.0f, 40000.0f) * gh);
    p->integrity = minf(p->integrity, 1.0f - 0.7f * p->crush);
    if (force > BREAK_N[part] && !p->fracture) {
        break_bone(h, part, 0);
        h->hurt_flash = 1.0f;
    }
    if (part == BP_HEAD && force > 2.0f * BREAK_N[BP_HEAD]) {
        health_log(h, "Skull crushed under %.0f kg", mass_kg);
        die(h, DEATH_TRAUMA);
    }
}

static wound *part_wound(health *h, int part, int kind)
{
    for (int i = 0; i < h->wound_count; i++)
        if (h->wounds[i].part == part && h->wounds[i].kind == kind) return &h->wounds[i];
    return NULL;
}

static const char *ordinal(int n) { return n == 1 ? "1st" : (n == 2 ? "2nd" : "3rd"); }

/* Turns a part's damage integral into a burn degree. Second and third
 * degree burns are open wounds (they leak plasma, get contaminated and
 * are dressed like one); third degree destroys the full thickness. */
static void burn_degree(health *h, int part)
{
    body_part *p = &h->part[part];
    float om = p->burn_omega;
    int deg = om >= 1e4f ? 3 : (om >= 1.0f ? 2 : (om >= 0.53f ? 1 : 0));
    if (deg <= p->burn) return;
    if (!p->burn) {
        p->burn_age = 0.0f;
        p->burn_cooled = p->cool_time > 0.0f;
    }
    if (p->burn_area < 0.01f) p->burn_area = 0.5f * (BARE[part] > 0.0f ? BARE[part] : 1.0f);
    p->burn = (uint8_t)deg;
    h->hurt_flash = minf(1.0f, h->hurt_flash + 0.3f * (float)deg);
    if (deg >= 2) {
        wound *w = part_wound(h, part, WOUND_BURN);
        if (!w) w = add_wound(h, part, WOUND_BURN, 0.4f, 0, 0.15f);
        w->depth = deg == 3 ? 0.9f : 0.4f;
        w->bleed0 = w->bleed = 0.0f;
        w->area = p->burn_area;
        if (deg == 3) p->integrity = minf(p->integrity, 1.0f - 0.8f * p->burn_area);
    }
    health_log(h, "%s-degree burn on the %s, %.0f%% of body", ordinal(deg), PART_NAMES_LC[part],
               (double)(p->burn_area * NINES[part] * 100.0f));
}

void health_burn(health *h, int part, double omega)
{
    if (h->dead || part < 0 || part >= BP_COUNT || !(omega > 0.0)) return;
    body_part *p = &h->part[part];
    p->burn_omega = maxf(p->burn_omega, (float)fmin(omega, 1e6));
    if (p->burn_area < 0.01f) p->burn_area = 0.5f;
    burn_degree(h, part);
}

/* ------------------------------------------------------------ electric shock */

/* Where this body sits in the population, drawn from its own constitution
 * so a replay gives the same one (and the mean body the median): more
 * blood and body water per kg conduct better, so a lower skin impedance;
 * a body that feels pain more keeps less of a grip against the current. */
static double shock_z_skin(const health *h)
{
    const double u = (double)fclamp((h->base.blood_per_kg - 65.0f) / 10.0f, 0.0f, 1.0f);
    return -(2.0 * u - 1.0) * 1.645;
}

static double shock_z_letgo(const health *h)
{
    const double u = (double)fclamp((h->base.pain_gain - 0.8f) / 0.4f, 0.0f, 1.0f);
    return -(2.0 * u - 1.0) * 2.576;
}

double health_letgo_current(const health *h, double hz) { return shock_letgo_a(hz, shock_z_letgo(h)); }

/* 1 if a shock of this length, starting now, spans the moment of the beat
 * that commotio cordis found vulnerable (10 to 30 ms before the T wave's
 * peak). Fish and Geddes: past one cardiac cycle it always does. */
static int shock_hits_vulnerable(const health *h, double seconds)
{
    const double rr = 60.0 / (double)maxf(h->hr, 1.0f);
    if (seconds >= rr) return 1;
    const double since = h->t - h->last_r, peak = (double)t_peak(h);
    for (int k = 0; k < 2; k++) {
        double lo = peak - 0.03 + k * rr, hi = peak - 0.01 + k * rr;
        if (since <= hi && since + seconds >= lo) return 1;
    }
    return 0;
}

/* The skin under a contact heats by the current squared through its
 * resistance, over the patch, into the burn layer (BURN_C of heat, BURN_G
 * lost to the tissue below); the Henriques-Moritz integral reads the
 * temperature. Stepped, since an impulse and a long grip differ by orders
 * of magnitude in time. */
static double shock_burn_omega(double amps, double ohm, double area, double seconds)
{
    const int n = 48;
    const double dt = seconds / n, q = amps * amps * ohm / area;
    double t_skin = 33.0, omega = 0.0;
    for (int i = 0; i < n; i++) {
        t_skin += (q - (double)BURN_G * (t_skin - 33.0)) * dt / (double)BURN_C;
        omega += dt * exp(fmin(BURN_LN_P - BURN_E_R / (t_skin + 273.15), 30.0));
    }
    return omega;
}

/* A burn under one contact carrying share (0..1) of the current. */
static void shock_burn(health *h, int part, double share, double amps, double ohm, double seconds)
{
    double omega = shock_burn_omega(amps * share, ohm, shock_patch_area(part), seconds);
    if (omega < 0.05) return;
    body_part *p = &h->part[part];
    float frac = (float)fmin(shock_patch_area(part) / ((double)NINES[part] * (double)BODY_AREA), 0.5);
    if (p->burn_area < 0.01f) p->burn_area = maxf(frac, 0.02f);
    health_burn(h, part, omega);
}

/* The body current is amps; r_from and r_to are the ohms of the skin
 * under each contact (the heat goes there). impulse is a lightning-class
 * pulse. Returns 1 while the grip is held shut. */
static int shock_apply(health *h, double amps, double hz, double seconds, int from, int to, double r_from, double r_to,
                       int impulse)
{
    const double f = shock_heart_factor(from, to);
    if (h->dead || !(amps > 0.0) || !(seconds > 0.0) || f <= 0.0) return 0;
    const double heart = amps * f, letgo = health_letgo_current(h, hz);
    const int grip = amps >= letgo && (is_arm(from) || is_arm(to));

    /* The jolt and the pain, from a twitch to the let-go current. */
    const float feel = (float)fmin(amps / letgo, 1.0);
    h->hurt_flash = minf(1.0f, h->hurt_flash + (feel > 0.1f ? 0.1f + 0.5f * feel : 0.0f));
    const int ends[2] = {from, to};
    for (int i = 0; i < 2 && feel > 0.1f; i++) {
        const int first = ends[i] == SHOCK_FEET ? BP_LLEG : ends[i], last = ends[i] == SHOCK_FEET ? BP_RLEG : ends[i];
        for (int part = first; part <= last; part++)
            h->part[part].pain_spike = maxf(h->part[part].pain_spike, PAIN_SCALE * feel);
    }
    if (feel > 0.1f)
        health_log(h, grip ? "Electric shock: the hand clamps shut on it" : "Electric shock through the %s and %s",
                   from == SHOCK_FEET ? "feet" : PART_NAMES_LC[from], to == SHOCK_FEET ? "feet" : PART_NAMES_LC[to]);
    /* Past 18 mA across the chest its muscles lock and breathing stops
     * for as long as the current flows (Dalziel 1956, as Fish and Geddes
     * 2009 report it). Paths with a heart-current factor over 0.3 cross it. */
    if (f >= 0.3 && amps >= 0.018) h->resp_stun = maxf(h->resp_stun, (float)seconds);

    /* The heart. An impulse's current can stop the whole myocardium at
     * once; anything else can start VF when it lands in the vulnerable
     * moment, more readily the longer it lasts and the closer to the heart. */
    if (health_rhythm_perfusing(h->rhythm)) {
        if (impulse && (double)frand(h) < shock_standstill_risk(heart)) {
            stop_heart(h, RHYTHM_ASYSTOLE, AIRWAY_AIR);
            h->cause = DEATH_CARDIAC;
            /* Sources give no durations, only "seconds to a minute" for
             * the sinus node: this model draws 5 to 60 s. */
            h->sa_stun = 5.0f + 55.0f * frand(h);
        } else if (shock_hits_vulnerable(h, seconds) &&
                   (double)frand(h) < shock_vf_risk(heart, (double)h->base.mass, hz, seconds)) {
            stop_heart(h, RHYTHM_VF, AIRWAY_AIR);
            h->cause = DEATH_CARDIAC;
        }
    }
    /* The medulla's paralysis outlasts the heart's: 2 to 15 minutes in
     * this model, so that without breaths most bodies arrest from hypoxia
     * (Pfortmueller et al. 2012, Kroll et al. 2023). */
    if (impulse && (double)frand(h) < shock_standstill_risk(amps))
        h->resp_stun = maxf(h->resp_stun, 120.0f + 780.0f * frand(h));

    /* Burns at each contact. The tissue between them is heated too, but
     * the muscle damage of a current's path (rhabdomyolysis) waits for
     * the muscles' energy model.
     * TODO(B3): "Muscles into physiology" in #189. */
    for (int i = 0; i < 2; i++) {
        const double r = i == 0 ? r_from : r_to;
        if (ends[i] == SHOCK_FEET) {
            shock_burn(h, BP_LLEG, 0.5, amps, r, seconds);
            shock_burn(h, BP_RLEG, 0.5, amps, r, seconds);
        } else shock_burn(h, ends[i], 1.0, amps, r, seconds);
    }
    return grip;
}

int health_electrocute(health *h, double volts, double hz, double seconds, int from, int to, int wet)
{
    const double z = shock_z_skin(h), ohm = shock_body_ohm(volts, from, to, wet, z);
    if (h->dead || !(volts > 0.0) || ohm <= 0.0) return 0;
    const double patch = shock_patch_ohm(volts, wet, z);
    return shock_apply(h, volts / ohm, hz, seconds, from, to, patch, patch, 0);
}

int health_shock_amps(health *h, double amps, double hz, double seconds, int from, int to)
{
    const double broken = shock_patch_ohm(1e4, 0, 0.0);
    return shock_apply(h, amps, hz, seconds, from, to, broken, broken, 0);
}

int health_lightning(health *h, double amps, double seconds, int from, int to)
{
    const double broken = shock_patch_ohm(1e4, 0, 0.0);
    return shock_apply(h, amps, 0.0, seconds, from, to, broken, broken, 1);
}

/* ------------------------------------------------------------ treatment */

/* The two treatments that bypass a safeguard: adrenaline, which on a
 * living circulation races the heart, and a shock the AED did not advise. */
static int treat_adrenaline(health *h, inventory *inv, char *msg, size_t msg_size)
{
    if (!inv_take(inv, I_ADRENALINE, 1)) {
        snprintf(msg, msg_size, "No adrenaline auto-injector");
        return 0;
    }
    /* 0.3 mg into the thigh: on a living circulation it peaks in minutes
     * and races the heart; in arrest it is what is given every few
     * minutes, and it can coarsen a flat line into a shockable one. */
    h->catechol += 1.5f;
    if (!health_rhythm_perfusing(h->rhythm)) {
        if ((h->rhythm == RHYTHM_ASYSTOLE || h->rhythm == RHYTHM_PEA) && frand(h) < 0.15f) {
            h->rhythm = RHYTHM_VF;
            h->vf_coarse = 0.5f; /* a starved heart's VF, never as coarse as a fresh one */
            health_log(h, "Adrenaline: the heart fibrillates again (shockable)");
        }
        snprintf(msg, msg_size, "Injected adrenaline into a stopped heart");
    } else {
        snprintf(msg, msg_size,
                 h->catechol > 3.0f ? "Adrenaline again: heart pounding, pressure soaring"
                                    : "Injected adrenaline: heart racing, hands shaking");
    }
    return 1;
}

/* Morphine, naloxone and a drink. */
static int treat_drug(health *h, inventory *inv, int what, char *msg, size_t msg_size)
{
    if (what == TREAT_MORPHINE) {
        if (!inv_take(inv, I_MORPHINE, 1)) {
            snprintf(msg, msg_size, "No morphine left");
            return 0;
        }
        h->opioid_gut += MORPHINE_MG;
        float total = h->opioid + h->opioid_gut;
        snprintf(msg, msg_size,
                 total > 25.0f ? (h->bac > 0.5f ? "Morphine on top of drink: breathing may stop"
                                                : "More morphine (%.0f mg): breathing will slow")
                               : "Took 10 mg of morphine: relief in half an hour",
                 (double)total);
        return 1;
    }
    if (what == TREAT_MAGNESIUM) {
        if (!inv_take(inv, I_MAGNESIUM, 1)) {
            snprintf(msg, msg_size, "No magnesium");
            return 0;
        }
        /* 2 g over a few minutes lifts the plasma level by about a third
         * and calms the after-depolarisations that start torsades, even at
         * a normal level. */
        h->magnesium = maxf(h->magnesium, MG_NORMAL) + 0.35f;
        h->mg_given = MG_GIVEN_H;
        snprintf(msg, msg_size,
                 h->tdp ? "Magnesium in: the twisting rhythm should settle"
                        : "Magnesium in: steadies the heart for hours");
        return 1;
    }
    if (what == TREAT_NALOXONE) {
        if (!inv_take(inv, I_NALOXONE, 1)) {
            snprintf(msg, msg_size, "No naloxone");
            return 0;
        }
        /* Snatching the receptors back all at once: the pain returns, and
         * with it a surge of adrenaline. */
        float was = opioid_free(h);
        h->naloxone = NALOXONE_H;
        if (was > 5.0f) {
            h->surge = maxf(h->surge, 15.0f);
            h->surge_ng = maxf(h->surge_ng, SURGE_NG_S);
            health_log(h, "Naloxone: the opioid lets go");
            snprintf(msg, msg_size, "Naloxone: breathing returns. It wears off in an hour; morphine may not");
        } else {
            snprintf(msg, msg_size, "Naloxone: no opioid to reverse");
        }
        return 1;
    }
    if (h->stomach_water > 1.5f) {
        snprintf(msg, msg_size, "Too full to drink");
        return 0;
    }
    if (!inv_take(inv, I_SPIRITS, 1)) {
        snprintf(msg, msg_size, "No spirits (4 apples and glass over a fire)");
        return 0;
    }
    h->alcohol_gut += DRINK_G;
    h->stomach_water += 0.04f;
    float bac = h->bac + h->alcohol_gut / WIDMARK;
    snprintf(msg, msg_size,
             bac > 2.0f ? "Another drink: that's far too much" : (bac > 0.8f ? "Another drink" : "A drink of brandy"));
    return 1;
}

static int treat_shock(health *h, char *msg, size_t msg_size)
{
    if (h->defib.phase == DEFIB_OFF) {
        snprintf(msg, msg_size, "Put the defibrillator vest on first");
        return 0;
    }
    if (h->defib.knob == DEFIB_KNOB_MANUAL) {
        const int sync = h->defib.sync;
        if (!health_defib_shock(h)) {
            snprintf(msg, msg_size, "Not charged: V charges to %.0f J", (double)h->defib.dial);
            return 0;
        }
        snprintf(msg, msg_size, sync ? "Synchronised: the shock waits for the R wave" : "Shock delivered");
        return 1;
    }
    if (h->defib.knob != DEFIB_KNOB_AED) {
        snprintf(msg, msg_size, "The knob is on %s: it can't shock",
                 health_defib_position_name(health_defib_position(h)));
        return 0;
    }
    /* The override skips the analysis that keeps an AED from shocking a
     * beating heart. */
    health_shock(h, h->defib.shocks > 0 ? DEFIB_J_NEXT : DEFIB_J);
    h->defib.shocks++;
    h->defib.since_shock = 0.0f;
    snprintf(msg, msg_size, health_rhythm_perfusing(h->rhythm) ? "Shocked a beating heart" : "Shock delivered");
    return 1;
}

/* The vest's own controls: the knob, and on manual the charge, sync and
 * disarm buttons. */
static int treat_device(health *h, int what, char *msg, size_t msg_size)
{
    defib_state *d = &h->defib;
    if (d->phase == DEFIB_OFF) {
        snprintf(msg, msg_size, "Put the defibrillator vest on first");
        return 0;
    }
    if (what == TREAT_DEFIB_UP || what == TREAT_DEFIB_DOWN ||
        (what >= TREAT_DEFIB_SET && what < TREAT_DEFIB_SET + DEFIB_POSITIONS)) {
        const int at = health_defib_position(h);
        const int to = what >= TREAT_DEFIB_SET ? what - TREAT_DEFIB_SET : at + (what == TREAT_DEFIB_UP ? 1 : -1);
        if (to < 0 || to >= DEFIB_POSITIONS) {
            snprintf(msg, msg_size, "The knob is at its stop");
            return 0;
        }
        health_defib_turn(h, to);
        if (d->knob == DEFIB_KNOB_AED) snprintf(msg, msg_size, "Knob on AED: it analyses and shocks");
        else if (d->knob == DEFIB_KNOB_MONITOR) snprintf(msg, msg_size, "Knob on monitor: no shocks");
        else if (d->knob == DEFIB_KNOB_OFF) snprintf(msg, msg_size, "Defibrillator off");
        else if (d->knob == DEFIB_KNOB_PACE)
            snprintf(msg, msg_size, "Pacer, %.0f mA at %.0f a minute: ; ' set the current, , . the rate",
                     (double)d->pace_ma, (double)d->pace_rate);
        else snprintf(msg, msg_size, "Manual, %.0f J: you read, charge and shock", (double)d->dial);
        return 1;
    }
    if (what >= TREAT_PACE_MORE) {
        if (d->knob != DEFIB_KNOB_PACE) {
            snprintf(msg, msg_size, "Turn the knob to PACE first");
            return 0;
        }
        if (what == TREAT_PACE_MORE || what == TREAT_PACE_LESS)
            d->pace_ma = pacer_step_ma(d->pace_ma, what == TREAT_PACE_MORE ? 1 : -1);
        else d->pace_rate = pacer_step_rate(d->pace_rate, what == TREAT_PACE_FASTER ? 1 : -1);
        if (d->pace_ma > 0.0f)
            snprintf(msg, msg_size, "Pacing at %.0f mA, %.0f a minute", (double)d->pace_ma, (double)d->pace_rate);
        else snprintf(msg, msg_size, "Pacer at 0 mA: no pulses");
        return 1;
    }
    if (d->knob == DEFIB_KNOB_PACE) {
        snprintf(msg, msg_size, "Pacing: ; ' set the current, , . the rate");
        return 0;
    }
    if (d->knob != DEFIB_KNOB_MANUAL) {
        snprintf(msg, msg_size, "Turn the knob ([ ]) to an energy first");
        return 0;
    }
    if (what == TREAT_DEFIB_SYNC) {
        health_defib_sync(h, !d->sync);
        snprintf(msg, msg_size, d->sync ? "Sync on: shocks land on the R wave" : "Sync off: shocks go at once");
    } else if (what == TREAT_DEFIB_CHARGE) {
        health_defib_charge(h);
        snprintf(msg, msg_size, "Charging to %.0f J", (double)d->dial);
    } else if (!health_defib_disarm(h)) {
        snprintf(msg, msg_size, "Nothing to disarm");
        return 0;
    } else {
        snprintf(msg, msg_size, "Charge dumped");
    }
    return 1;
}

/* Needle decompression: a long cannula through the chest wall at the
 * second intercostal space. About a third of chests are thicker there
 * than the needle is long, and the cannula never reaches the air (Ahmad
 * et al. 2025, CREDITS.md); a bigger body's more often. Where there was
 * no air, the needle lets some in. */
/* Pericardiocentesis: the needle in under the breastbone, aimed at the
 * left shoulder, drawing on a syringe until blood comes. Blind, it finds
 * the sac most times when there is blood to find; the steep wall means a
 * syringe or two is enough to let the heart fill again. With nothing
 * there it can nick the heart itself. */
static int treat_pericardium(health *h, char *msg, size_t msg_size)
{
    medbag_take(&h->bag, MB_NEEDLE);
    body_part *a = &h->part[BP_ABDOMEN];
    a->pain_spike = maxf(a->pain_spike, 5.0f);
    if (h->peri_ml < 30.0f) {
        snprintf(msg, msg_size, "No blood came: there is little around the heart");
        if (frand(h) < 0.2f) heart_hole(h, 0.003f);
        return 1;
    }
    if (frand(h) < 0.2f) {
        snprintf(msg, msg_size, "No blood: the needle missed the sac");
        return 1;
    }
    const float drawn = minf(h->peri_ml, 80.0f + 70.0f * frand(h));
    h->peri_ml -= drawn;
    snprintf(msg, msg_size, "Drew %.0f mL of blood from around the heart", (double)drawn);
    return 1;
}

static int treat_decompress(health *h, int part, char *msg, size_t msg_size)
{
    if (part == BP_ABDOMEN) return treat_pericardium(h, msg, msg_size);
    if (h->ptx_valve == PTX_VENTED) {
        snprintf(msg, msg_size, "A needle is already in: the air has a way out");
        return 0;
    }
    medbag_take(&h->bag, MB_NEEDLE);
    body_part *c = &h->part[BP_CHEST];
    c->pain_spike = maxf(c->pain_spike, 6.0f);
    const float miss = fclamp(0.33f + 0.012f * (h->base.mass - 75.0f), 0.1f, 0.7f);
    if (frand(h) < miss) {
        snprintf(msg, msg_size, "No hiss: the needle didn't reach the air");
        return 1;
    }
    const int tense = h->ptx_tension > 1.0f;
    if (h->pneumothorax < 0.05f) {
        h->pneumothorax = 0.15f;
        health_log(h, "Collapsed lung (needle)");
        snprintf(msg, msg_size, "No air came out: the needle let some in");
    } else {
        snprintf(msg, msg_size, tense ? "A rush of air: the pressure is out" : "A little air hissed out");
    }
    h->ptx_valve = PTX_VENTED;
    return 1;
}

static int treat_vest(health *h, char *msg, size_t msg_size)
{
    if (h->vest.worn || h->vest.fitting > 0.0f) {
        health_vest(h, 0);
        snprintf(msg, msg_size, "Took the vest off");
        return 1;
    }
    if (!health_vest(h, 1)) {
        snprintf(msg, msg_size, "The vest won't go on in water");
        return 0;
    }
    snprintf(msg, msg_size, "Putting the defibrillator vest on...");
    return 1;
}

static int treat_cpr(health *h, char *msg, size_t msg_size)
{
    if (h->cpr.worn || h->cpr.fitting > 0.0f) {
        health_cpr(h, 0);
        snprintf(msg, msg_size, "Took the compression device off");
        return 1;
    }
    health_cpr(h, 1);
    snprintf(msg, msg_size, "Strapping the compression device on...");
    return 1;
}

static int treat_cpr_run(health *h, char *msg, size_t msg_size)
{
    if (!h->cpr.worn) {
        snprintf(msg, msg_size,
                 h->cpr.fitting > 0.0f ? "The compression device isn't on yet"
                                       : "Strap the compression device on first (U)");
        return 0;
    }
    health_cpr_run(h, !h->cpr.running);
    if (h->cpr.running)
        snprintf(msg, msg_size, "Compressions started (%.0f cm)", (double)health_cpr_depth_cm(h->cpr.depth));
    else snprintf(msg, msg_size, "Compressions stopped");
    return 1;
}

static int treat_cpr_depth(health *h, int dir, char *msg, size_t msg_size)
{
    if (!h->cpr.worn) {
        snprintf(msg, msg_size, "No compression device on");
        return 0;
    }
    const int to = h->cpr.depth + dir;
    if (to < CPR_SHALLOW || to > CPR_DEEP) {
        snprintf(msg, msg_size, "Already at its %s (%.0f cm)", dir > 0 ? "deepest" : "shallowest",
                 (double)health_cpr_depth_cm(h->cpr.depth));
        return 0;
    }
    health_cpr_depth(h, to);
    snprintf(msg, msg_size, "Compression depth %.0f cm", (double)health_cpr_depth_cm(to));
    return 1;
}

/* Doses of the painkiller (1 g each) the liver takes in a day: 4, down to
 * 2 after days of heavy drinking. */
static float pk_limit(const health *h) { return 4.0f - 2.0f * ramp(h->drink_load, 60.0f, 200.0f); }

int health_arrest_control(int what)
{
    switch (what) {
    case TREAT_SHOCK:
    case TREAT_DEFIB_UP:
    case TREAT_DEFIB_DOWN:
    case TREAT_DEFIB_CHARGE:
    case TREAT_DEFIB_SYNC:
    case TREAT_DEFIB_DISARM:
    case TREAT_PACE_MORE:
    case TREAT_PACE_LESS:
    case TREAT_PACE_FASTER:
    case TREAT_PACE_SLOWER:
    case TREAT_CPR_RUN:
    case TREAT_CPR_DEEPER:
    case TREAT_CPR_SHALLOWER: return 1;
    default: return what >= TREAT_DEFIB_SET && what < TREAT_DEFIB_SET + DEFIB_POSITIONS;
    }
}

/* The device a resuscitation control belongs to is on. */
static int control_worn(const health *h, int what)
{
    const int cpr = what == TREAT_CPR_RUN || what == TREAT_CPR_DEEPER || what == TREAT_CPR_SHALLOWER;
    return cpr ? h->cpr.worn : h->vest.worn;
}

/* A queued control, carried out once the fog's wait is over. */
static int treat_control(health *h, int what, char *msg, size_t msg_size)
{
    switch (what) {
    case TREAT_SHOCK: return treat_shock(h, msg, msg_size);
    case TREAT_CPR_RUN: return treat_cpr_run(h, msg, msg_size);
    case TREAT_CPR_DEEPER:
    case TREAT_CPR_SHALLOWER: return treat_cpr_depth(h, what == TREAT_CPR_DEEPER ? 1 : -1, msg, msg_size);
    default: return treat_device(h, what, msg, msg_size);
    }
}

/* Out cold, only a stopped heart leaves anything to do: the worn
 * devices' own controls (the vest's knob, charge, sync, disarm and shock,
 * the compressor's run key and depth), one at a time and as slowly as the
 * starving brain allows (step_vest carries it out). Out cold with a
 * beating heart nothing answers. Held here, so the panel and a host wait
 * too. */
static int treat_out_cold(health *h, int what, char *msg, size_t msg_size)
{
    if (!health_heart_stopped(h) || !health_arrest_control(what) || !control_worn(h, what)) {
        snprintf(msg, msg_size, "You are unconscious");
        return 0;
    }
    snprintf(msg, msg_size, "...");
    if (h->vest.queued) return 0;
    h->vest.queued = what + 1;
    h->vest.wait = health_action_delay(h);
    return 1;
}

int health_treat(health *h, inventory *inv, int part, int what, int water_nearby, char *msg, size_t msg_size)
{
    if (h->dead) {
        snprintf(msg, msg_size, "You are dead");
        return 0;
    }
    if (!health_awake(h)) return treat_out_cold(h, what, msg, msg_size);
    /* A stopped heart is the whole game while it lasts: only the vest and
     * the compressor, and putting them on, still answer. */
    if (health_heart_stopped(h) && !health_arrest_control(what) && what != TREAT_VEST && what != TREAT_CPR) {
        snprintf(msg, msg_size, "Your heart has stopped: only the vest and the compressor matter");
        return 0;
    }
    if (part < 0 || part >= BP_COUNT) part = BP_CHEST;
    const char *pn = PART_NAMES_LC[part];

    switch (what) {
    case TREAT_BANDAGE: {
        int need = 0;
        for (int i = 0; i < h->wound_count; i++) {
            const wound *w = &h->wounds[i];
            if (w->part == part && (!w->bandage || w->bandage_age > 24.0f || w->bleed > 5.0f)) need = 1;
        }
        if (!need) {
            snprintf(msg, msg_size, "No open wound to dress on the %s", pn);
            return 0;
        }
        int kind = 0;
        if (inv_take(inv, I_BANDAGE, 1)) {
            kind = BANDAGE_STERILE;
        } else if (inv_count(inv, I_FIBRE) >= 2) {
            inv_take(inv, I_FIBRE, 2);
            kind = BANDAGE_IMPROVISED;
        } else {
            snprintf(msg, msg_size, "No bandages (2 plant fibre make one)");
            return 0;
        }
        int burns = 0, others = 0;
        for (int i = 0; i < h->wound_count; i++) {
            wound *w = &h->wounds[i];
            if (w->part != part) continue;
            w->bandage = (uint8_t)kind;
            w->bandage_age = 0.0f;
            if (kind == BANDAGE_IMPROVISED) w->contamination = minf(1.0f, w->contamination + 0.08f);
            if (w->kind == WOUND_BURN) burns++;
            else others++;
        }
        snprintf(msg, msg_size, "%s the %s (%s)", burns && !others ? "Dressed the burn on" : "Pressure dressing on", pn,
                 kind == BANDAGE_STERILE ? "sterile" : "improvised");
        return 1;
    }
    case TREAT_SPLINT: {
        body_part *p = &h->part[part];
        if (!is_limb(part) && part != BP_ABDOMEN) {
            snprintf(msg, msg_size, "The %s can't be splinted", pn);
            return 0;
        }
        if ((!p->fracture && p->sprain < 0.05f) || p->splinted) {
            snprintf(msg, msg_size, p->splinted ? "The %s is already splinted" : "Nothing to splint on the %s", pn);
            return 0;
        }
        int have = inv_take(inv, I_SPLINT, 1);
        if (!have && inv_count(inv, I_STICK) >= 2 && inv_count(inv, I_FIBRE) >= 1) {
            inv_take(inv, I_STICK, 2);
            inv_take(inv, I_FIBRE, 1);
            have = 1;
        }
        if (!have) {
            snprintf(msg, msg_size, "No splint (2 sticks + 1 fibre make one)");
            return 0;
        }
        p->splinted = 1;
        snprintf(msg, msg_size, part == BP_ABDOMEN ? "Pelvic binder tied" : "Splinted the %s", pn);
        return 1;
    }
    case TREAT_DISINFECT: {
        int any = 0;
        for (int i = 0; i < h->wound_count; i++) any |= h->wounds[i].part == part;
        if (!any) {
            snprintf(msg, msg_size, "No wound on the %s", pn);
            return 0;
        }
        float c_mul = 0.0f, i_mul = 0.0f;
        if (inv_take(inv, I_ANTISEPTIC, 1)) {
            c_mul = 0.15f;
            i_mul = 0.5f;
        } else if (inv_take(inv, I_SPIRITS, 1)) {
            /* 40% ethanol kills bacteria on contact, though less surely
             * than a 70% antiseptic. */
            c_mul = 0.3f;
            i_mul = 0.7f;
        } else if (water_nearby) {
            c_mul = 0.5f;
            i_mul = 1.0f;
        } else {
            snprintf(msg, msg_size, "No antiseptic or spirits, and no water to rinse with");
            return 0;
        }
        for (int i = 0; i < h->wound_count; i++) {
            wound *w = &h->wounds[i];
            if (w->part != part) continue;
            w->contamination *= c_mul;
            /* Surface antisepsis only reaches an early, shallow infection. */
            w->infection *= w->infection < 0.35f ? i_mul : 0.9f;
        }
        h->part[part].pain = minf(PAIN_SCALE, h->part[part].pain + 2.0f);
        snprintf(msg, msg_size,
                 c_mul < 0.2f
                     ? "Cleaned the %s wounds with antiseptic"
                     : (c_mul < 0.4f ? "Cleaned the %s wounds with spirits" : "Rinsed the %s wounds with water"),
                 pn);
        return 1;
    }
    case TREAT_PAINKILLER: {
        if (!inv_take(inv, I_PAINKILLER, 1)) {
            snprintf(msg, msg_size, "No painkillers left");
            return 0;
        }
        /* Paracetamol-type: about 4 g a day is safe. Past that, the liver's
         * glutathione runs out and a toxic metabolite kills its cells, a day
         * or two later, not at once. */
        h->pk_load += 1.0f;
        /* Steady drinking induces the enzyme (CYP2E1) that makes the toxic
         * metabolite and drains glutathione: the safe dose halves. */
        float limit = pk_limit(h);
        if (h->pk_load > limit) {
            h->hepatotox = minf(1.0f, h->hepatotox + 0.12f * (h->pk_load - limit));
            health_log(h, limit < 4.0f ? "Painkiller on top of heavy drinking: the liver will suffer"
                                       : "Over 4 g of painkiller in a day: the liver will suffer");
        }
        h->painkiller = 6.0f;
        snprintf(msg, msg_size,
                 h->pk_load > limit ? "Took a painkiller (6 h). Too many today" : "Took a painkiller (6 h)");
        return 1;
    }
    case TREAT_ANTIBIOTIC: {
        if (!inv_take(inv, I_ANTIBIOTIC, 1)) {
            snprintf(msg, msg_size, "No antibiotics left");
            return 0;
        }
        float worst = h->sepsis;
        for (int i = 0; i < h->wound_count; i++) worst = maxf(worst, h->wounds[i].infection);
        h->antibiotic = 7.0f * 24.0f;
        if (worst < 0.05f) {
            /* Nothing to treat: they only clear the gut's own bacteria. */
            h->gut_upset = 12.0f;
            h->organ[ORG_GUT] = maxf(0.0f, h->organ[ORG_GUT] - 0.03f);
            snprintf(msg, msg_size, "No infection to treat: the antibiotics upset your gut");
            return 1;
        }
        snprintf(msg, msg_size, "Started a 7-day course of antibiotics");
        return 1;
    }
    case TREAT_EAT: {
        /* The food in hand, else the best there is. */
        static const item_id PREF[] = {I_COOKED_MEAT, I_APPLE, I_RAW_MEAT};
        const item_stack *held = inv_held(inv);
        item_id food = held->count && item_food(held->id, NULL) > 0.0f ? held->id : 0;
        for (size_t k = 0; !food && k < sizeof PREF / sizeof PREF[0]; k++)
            if (inv_count(inv, PREF[k]) > 0) food = PREF[k];
        if (!food) {
            snprintf(msg, msg_size, "No food (apples drop from leaves)");
            return 0;
        }
        if (h->stomach_kcal > 1200.0f) {
            snprintf(msg, msg_size, "Too full to eat");
            return 0;
        }
        float water = 0.0f, kcal = item_food(food, &water);
        inv_take(inv, food, 1);
        h->stomach_kcal += kcal;
        h->stomach_water += water;
        snprintf(msg, msg_size, "Ate %s (%.0f kcal)", food == I_APPLE ? "an apple" : "meat", (double)kcal);
        return 1;
    }
    case TREAT_DRINK:
        if (!water_nearby) {
            snprintf(msg, msg_size, "No water within reach");
            return 0;
        }
        if (h->stomach_water > 1.5f) {
            snprintf(msg, msg_size, "Too full to drink");
            return 0;
        }
        h->stomach_water += 0.25f;
        snprintf(msg, msg_size, "Drank 250 mL of water");
        return 1;
    case TREAT_COOL: {
        /* First aid for burns: cool running water carries off the heat still
         * in the skin, and cooling within about 3 hours limits how far the
         * zone around a burn goes on to die (Cuttle 2008). */
        body_part *p = &h->part[part];
        if (!p->burn && p->surface < 3.0f && p->skin < 40.0f) {
            snprintf(msg, msg_size, "No burn to cool on the %s", pn);
            return 0;
        }
        if (!water_nearby) {
            snprintf(msg, msg_size, "No water to cool the burn with");
            return 0;
        }
        p->cool_time = 30.0f;
        int in_time = !p->burn || p->burn_age < 3.0f;
        if (in_time) p->burn_cooled = 1;
        h->wet = minf(1.0f, h->wet + 0.3f * NINES[part]);
        snprintf(msg, msg_size,
                 in_time ? "Cooling the %s under water" : "Cooled the %s (too late to stop the burn deepening)", pn);
        return 1;
    }
    case TREAT_REDUCE: {
        body_part *p = &h->part[part];
        if (!p->dislocated) {
            snprintf(msg, msg_size, "Nothing out of joint on the %s", pn);
            return 0;
        }
        if (p->fracture) {
            snprintf(msg, msg_size, "The %s is broken as well: splint it, don't force the joint", pn);
            return 0;
        }
        /* Traction against the body usually slides the joint home; muscle
         * spasm from pain fights it, and a painkiller relaxes it. */
        const char *joint = p->dislocated == DISLOC_ELBOW ? "elbow" : "shoulder";
        const char *side = part == BP_LARM ? "left" : "right";
        float chance = 0.55f + (h->painkiller > 0.0f ? 0.25f : 0.0f) - 0.04f * maxf(0.0f, h->pain - 5.0f);
        p->pain_spike = PAIN_SCALE;
        h->hurt_flash = minf(1.0f, h->hurt_flash + 0.4f);
        if (frand(h) < fclamp(chance, 0.2f, 0.9f)) {
            p->dislocated = DISLOC_NONE;
            p->sprain = maxf(p->sprain, 0.35f); /* the torn capsule still needs rest */
            snprintf(msg, msg_size, "Popped the %s %s back in", side, joint);
            health_log(h, "Reduced the %s %s", side, joint);
        } else {
            snprintf(msg, msg_size, "The %s %s won't go back in. Try again (a painkiller helps)", side, joint);
        }
        return 1;
    }
    case TREAT_VEST: return treat_vest(h, msg, msg_size);
    case TREAT_DECOMPRESS: return treat_decompress(h, part, msg, msg_size);
    case TREAT_CPR: return treat_cpr(h, msg, msg_size);
    case TREAT_CPR_RUN: return treat_cpr_run(h, msg, msg_size);
    case TREAT_CPR_DEEPER:
    case TREAT_CPR_SHALLOWER: return treat_cpr_depth(h, what == TREAT_CPR_DEEPER ? 1 : -1, msg, msg_size);
    case TREAT_ADRENALINE: return treat_adrenaline(h, inv, msg, msg_size);
    case TREAT_SHOCK: return treat_shock(h, msg, msg_size);
    case TREAT_MORPHINE:
    case TREAT_NALOXONE:
    case TREAT_MAGNESIUM:
    case TREAT_SPIRITS: return treat_drug(h, inv, what, msg, msg_size);
    case TREAT_DEFIB_UP:
    case TREAT_DEFIB_DOWN:
    case TREAT_DEFIB_CHARGE:
    case TREAT_DEFIB_SYNC:
    case TREAT_DEFIB_DISARM:
    case TREAT_PACE_MORE:
    case TREAT_PACE_LESS:
    case TREAT_PACE_FASTER:
    case TREAT_PACE_SLOWER: return treat_device(h, what, msg, msg_size);
    default:
        if (what >= TREAT_DEFIB_SET && what < TREAT_COUNT) return treat_device(h, what, msg, msg_size);
        snprintf(msg, msg_size, "?");
        return 0;
    }
}

/* ------------------------------------------------------- waveforms */

static float gauss(float t, float mu, float sigma)
{
    float d = (t - mu) / sigma;
    return expf(-0.5f * d * d);
}

/* Potassium rewrites the ECG in a fixed order, because it raises the
 * resting potential from the outside in: the T wave peaks first (the
 * repolarising current it speeds), then the atria go quiet and the P
 * wave flattens out, then conduction through the ventricle slows and the
 * QRS widens until it merges with the T as a sine wave. The thresholds
 * are the textbook ones (ERC 2021) and the slopes are this model's fit;
 * individuals vary enough that the ECG is a poor guide to the number,
 * which is the point of showing it. */
static float k_tall_t(float k) { return 1.0f + 1.8f * ramp(k, 5.5f, 9.0f); }
static float k_wide_qrs(float k) { return 1.0f + 1.6f * ramp(k, 6.5f, 10.0f); }
static float k_p_left(float k) { return 1.0f - ramp(k, 6.5f, 8.0f); }

/* The P wave of an atrial activation t s ago (lead II, mV). */
static float ecg_p(float t, float k)
{
    if (t < -0.1f || t > 0.3f) return 0.0f;
    return 0.15f * k_p_left(k) * gauss(t, 0.05f, 0.025f);
}

/* The QRS and T wave of a ventricular activation t s ago; rr sets the QT.
 * A beat that starts in the ventricle itself (ectopic, VT, an escape
 * below a block) spreads cell to cell: wide and bizarre, its T wave
 * turned against it. */
/* The delta wave: the slurred start of a beat the accessory pathway began,
 * before the node's impulse arrives and finishes it sharply. */
static float ecg_delta(float t)
{
    if (t < 0.0f || t > 0.15f) return 0.0f;
    return 0.35f * minf(t / 0.05f, 1.0f) * expf(-maxf(t - 0.05f, 0.0f) / 0.02f);
}

/* A ventricular complex t seconds after its activation. Repolarisation,
 * the T wave, comes as the beat's own action potential (apd, s) ends. */
static float ecg_qrst(float t, float apd, int wide, float st_shift, float k)
{
    if (t < -0.1f || t > 1.2f) return 0.0f;
    float qt = 0.926f * apd / 0.30f; /* 1 for a resting beat's 0.30 s, as sqrt(0.857 s) */
    const float w = k_wide_qrs(k), tall = k_tall_t(k);
    if (wide)
        return 1.4f * gauss(t, 0.04f * w, 0.03f * w) - 0.7f * gauss(t, 0.11f * w, 0.03f * w) -
               0.45f * tall * gauss(t, 0.04f * w + 0.32f * qt, 0.065f * qt);
    /* The T stands up as it peaks: taller and narrower together, so a
     * potassium of 7 gives the tented T that is the first thing seen. */
    float v = -0.12f * gauss(t, 0.005f, 0.01f) + 1.2f * gauss(t, 0.04f * w, 0.012f * w) -
              0.3f * gauss(t, 0.075f * w, 0.012f * w) +
              0.33f * tall * gauss(t, 0.04f * w + 0.25f * qt, 0.045f * qt / tall);
    if (st_shift != 0.0f && t > 0.09f && t < 0.2f * qt + 0.14f) v += st_shift;
    return v;
}

/* Fills the monitor traces for this step. The arterial line and the
 * finger's pulse are the circulation's own (art_s, pleth_s: ns samples,
 * taken at the sample times as the circuit reached them); the ECG draws a
 * complex for each activation the conduction system fired. */
/* mV the ST segment sits off the baseline: an ischaemic heart's falls. */
static float ecg_st(const health *h)
{
    float leads[LEAD_COUNT] = {0};
    health_st_leads(h, leads);
    return leads[LEAD_II]; /* the monitor's lead */
}

static void write_samples(health *h, const health_env *e, double dt, const float *art_s, const float *pleth_s, int ns)
{
    h->wave_acc += (float)(dt * HEALTH_WAVE_HZ);
    const double ds = 1.0 / HEALTH_WAVE_HZ;
    const double t0 = h->t - dt;
    const conduction *c = &h->cond;
    const int r = h->rhythm;
    const float st = ecg_st(h);
    const float kk = h->potassium;
    /* Mobitz II is disease of the bundle branches, so its beats are wide too. */
    const int wide = r == RHYTHM_VT || r == RHYTHM_PVT || r == RHYTHM_AVB3 || r == RHYTHM_MOBITZ2;
    int k = 0;
    while (h->wave_acc >= 1.0f) {
        h->wave_acc -= 1.0f;
        double ts = t0 + ds * ++k;
        if (ts > h->t) ts = h->t;
        float ecg = 0.0f, art = 0.0f, pleth = 0.0f, capno = 0.0f;
        const float s = (float)ts;
        if (!h->dead && r != RHYTHM_VF && r != RHYTHM_ASYSTOLE) {
            const int newest = ts >= c->t_vent;
            double tv = newest ? c->t_vent : c->prev_vent;
            /* A paced beat starts in the ventricle too: wide. */
            int ectopic = newest ? c->last_ectopic || c->paced : c->prev_ectopic || c->prev_paced;
            /* A beat the pathway began: in sinus the node's impulse joins it
             * 0.05 s later (a delta wave, then a normal QRS); from flutter or
             * AF the pathway carries all of it, wide. */
            int pre = newest ? c->preexcited : c->prev_pre;
            float apd = newest ? c->apd : c->apd_prev;
            const int fast_atria = r == RHYTHM_AF || r == RHYTHM_FLUTTER;
            if (tv >= 0.0 && pre && !fast_atria)
                ecg += ecg_delta((float)(ts - tv)) + ecg_qrst((float)(ts - tv) - 0.05f, apd, 0, st, kk);
            else if (tv >= 0.0) ecg += ecg_qrst((float)(ts - tv), apd, wide || ectopic || pre, st, kk);
            /* At a fast rate the beat before is still repolarising: its T
             * wave runs on under this one. */
            if (newest && c->prev_vent >= 0.0)
                ecg += ecg_qrst((float)(ts - c->prev_vent) - (c->prev_pre && !fast_atria ? 0.05f : 0.0f), c->apd_prev,
                                wide || c->prev_ectopic || c->prev_paced || (c->prev_pre && fast_atria), st, kk);
            double ta = ts >= c->t_atria ? c->t_atria : h->atria_prev;
            if (ta >= 0.0 && cond_atria_on(r) > 0.0f) ecg += ecg_p((float)(ts - ta), kk);
            /* Torsades: the complexes swell and shrink and flip about the
             * baseline every second or two, twisting on their points. */
            if (h->tdp) ecg *= 1.3f * cosf(2.6f * s);
            /* Flutter's sawtooth: each wave a slow fall and a sharp return. */
            if (r == RHYTHM_FLUTTER && c->t_atria >= 0.0) {
                double ph = fmod(ts - c->t_atria, COND_FLUTTER_CYCLE) / COND_FLUTTER_CYCLE;
                ecg += 0.12f - 0.24f * (float)(ph < 0.0 ? ph + 1.0 : ph);
            }
            /* AF's fibrillatory baseline. */
            if (r == RHYTHM_AF) ecg += 0.05f * sinf(37.7f * s + 0.8f * sinf(2.3f * s)) + 0.03f * sinf(51.0f * s);
        } else if (r == RHYTHM_VF && !h->dead) {
            /* Coarse VF fading to fine VF as the myocardium runs out of energy. */
            float amp = 0.55f * h->vf_coarse + 0.08f;
            ecg = amp * (0.6f * sinf(25.8f * s + 1.3f * sinf(1.7f * s)) + 0.4f * sinf(33.3f * s + 0.7f) +
                         0.3f * sinf(41.9f * s + 2.0f * sinf(0.9f * s)));
        }
        /* The pacer's pulse: one tall, narrow spike, whether or not the
         * heart follows it. */
        if (c->last_pace >= 0.0 && ts >= c->last_pace && ts - c->last_pace < ds) ecg += 1.5f;
        /* Baseline wander with breathing, and motion artefact when moving. */
        ecg += 0.04f * sinf(6.2831853f * h->breath_phase) +
               (frand(h) - 0.5f) * (0.02f + 0.03f * (float)fclamp((float)e->speed, 0.0f, 8.0f));

        if (ns > 0) {
            int j = k - 1 < ns ? k - 1 : ns - 1;
            art = art_s[j];
            pleth = pleth_s[j];
        } else {
            art = h->map;
            pleth = 0.0f;
        }
        if (h->breathing && h->rr > 0.5f) {
            float ph = h->breath_phase;
            if (ph < 0.4f) capno = h->etco2 * (1.0f - ramp(ph, 0.0f, 0.06f));
            else capno = h->etco2 * (0.85f * ramp(ph, 0.4f, 0.5f) + 0.15f * (ph - 0.4f) / 0.6f);
        } else {
            capno = 0.0f;
        }
        int i = h->wave_pos;
        h->ecg[i] = ecg;
        h->art[i] = art;
        h->pleth[i] = pleth;
        h->capno[i] = capno;
        h->wave_pos = (i + 1) % HEALTH_WAVE_LEN;
        h->wave_n++;
        if (h->breathing) {
            h->breath_phase += (float)(ds * (double)h->rr / 60.0);
            if (h->breath_phase >= 1.0f) h->breath_phase -= 1.0f;
        }
    }
}

health_readout health_read(const health *h)
{
    health_readout o = {0};
    o.t = h->t;
    o.last_r = h->last_r;
    o.prev_r = h->prev_r;
    o.next_r = h->next_r;
    o.samples = h->wave_n;
    o.wave_pos = h->wave_pos;
    o.rhythm = h->rhythm;
    o.last_beat_pvc = h->last_beat_pvc;
    o.preexcited = h->cond.preexcited;
    o.hr = h->hr;
    o.st_mv = ecg_st(h);
    return o;
}

/* ---------------------------------------------------------------- step */

static int arrest_cause(const health *h, int airway)
{
    if (airway == AIRWAY_WATER && h->sao2 < 0.7f) return DEATH_DROWNING;
    if ((airway == AIRWAY_BLOCKED || h->part[BP_CHEST].crush_load > 60.0f) && h->sao2 < 0.7f) return DEATH_SUFFOCATION;
    if (h->burn_tbsa > 10.0f && h->blood < health_blood_normal(h) * 0.8f) return DEATH_BURNS;
    if (h->ich > 25.0f || h->icp > 40.0f) return DEATH_HEAD_INJURY;
    if (h->blood < health_blood_normal(h) * 0.72f) return DEATH_BLOOD_LOSS;
    if (h->sepsis > 0.6f) return DEATH_SEPSIS;
    if (h->temp < 30.0f) return DEATH_HYPOTHERMIA;
    if (h->temp > 41.5f) return DEATH_HYPERTHERMIA;
    if (dehydration(h) > 0.12f) return DEATH_DEHYDRATION;
    if (h->lung_water > 0.3f) return h->hf > 0.2f ? DEATH_CARDIAC : DEATH_DROWNING;
    if (health_resp_depression(h) > 0.5f) return DEATH_OVERDOSE;
    if (h->fat <= 0.0f && h->glycogen <= 0.0f) return DEATH_STARVATION;
    return DEATH_CARDIAC;
}

static void die(health *h, int cause)
{
    if (h->dead) return;
    h->dead = 1;
    h->cause = cause;
    h->rhythm = RHYTHM_ASYSTOLE;
    h->conscious = CONS_UNCONSCIOUS;
    h->level = 0.0f;
    health_log(h, "%s", health_death_text(cause));
}

int health_dying(const health *h)
{
    return !h->dead && !health_awake(h) && (!health_rhythm_perfusing(h->rhythm) || h->organ[ORG_BRAIN] < 0.9f);
}

void health_give_up(health *h)
{
    if (!health_dying(h)) return;
    int cause = health_rhythm_perfusing(h->rhythm) || !h->cause ? arrest_cause(h, AIRWAY_AIR) : h->cause;
    health_log(h, "Gave up");
    die(h, cause);
}

/* A sinus node stunned by an impulse starts up again by itself. */
static void step_sa_stun(health *h, float fdt)
{
    if (h->rhythm != RHYTHM_ASYSTOLE || h->sa_stun <= 0.0f || h->dead) return;
    h->sa_stun -= fdt;
    if (h->sa_stun > 0.0f) return;
    h->sa_stun = 0.0f;
    h->rhythm = RHYTHM_SINUS;
    h->hr = HR_REST;
    health_rosc(h);
    health_log(h, "The heart starts beating again by itself");
}

/* VF's coarseness. Without flow the fibrillating myocardium uses up its
 * energy and the waves shrink (amplitude e-folds in ~4 min); at about a
 * quarter of the first amplitude, ~5 min unsupported, it is no longer told
 * from a flat line, and shocks seldom work long before that (the amplitude
 * spectrum area, Young et al. 2004, CREDITS.md). Compressions feed it and
 * coarsen it again, towards ~85% within a couple of minutes. The rates
 * are this model's fit, not measured. */
static void step_vf(health *h, float fdt)
{
    if (h->cpr_since < 1.0f) h->vf_coarse += (0.85f - h->vf_coarse) * (1.0f - expf(-fdt / 60.0f));
    else h->vf_coarse *= expf(-fdt / 240.0f);
    if (h->vf_coarse < 0.2865f) { /* e^-1.25: 300 s unsupported */
        h->rhythm = RHYTHM_ASYSTOLE;
        health_log(h, "The fibrillation fades to a flat line (asystole)");
    }
}

static void stop_heart(health *h, int rhythm, int airway)
{
    if (!health_rhythm_perfusing(h->rhythm)) return;
    h->rhythm = rhythm;
    h->sa_stun = 0.0f;
    h->arrest_time = 0.0f;
    h->vf_coarse = 1.0f;
    h->cause = arrest_cause(h, airway);
    switch (rhythm) {
    case RHYTHM_VF: health_log(h, "Ventricular fibrillation!"); break;
    case RHYTHM_PVT: health_log(h, "Pulseless ventricular tachycardia!"); break;
    case RHYTHM_PEA: health_log(h, "No pulse: electrical activity without output (PEA)"); break;
    default: health_log(h, "Heart stopped (asystole)"); break;
    }
}

/* A change between rhythms that keep a pulse, or back to sinus. The
 * conduction system (conduction.c) takes it from the next event. */
static void set_rhythm(health *h, int rhythm)
{
    if (h->rhythm == rhythm || !health_rhythm_perfusing(h->rhythm)) return;
    h->rhythm = rhythm;
    if (rhythm == RHYTHM_SINUS) health_log(h, "The heart is back in sinus rhythm");
    else health_log(h, "%s", RHYTHM_NAMES[rhythm]);
}

/* The posture the circulation feels: what the environment gives, or
 * standing. */
static health_posture posture_of(const health_env *e)
{
    if (e->posture.given) return e->posture;
    return (health_posture){1, 0.3f, 0.12f, -0.6f, -0.2f, 0.0f, HEALTH_UPRIGHT, 0.0f};
}

static int start_faint(health *h);

/* Getting the legs up toward the heart (a crouch, sitting down) keeps the
 * blood from pooling in them and squeezes their veins: it eases the
 * reflex, a full crouch to about half. Lying flat (out cold) ends it. */
static void step_vagal(health *h, const health_env *e, double dt, int awake)
{
    float vagal_t = 0.0f;
    const float legs_up = fclamp((0.6f + posture_of(e).h_legs) / 0.3f, 0.0f, 1.0f);
    if (h->faint_drive > 0.0f && awake) vagal_t = 1.0f - 0.55f * legs_up;
    /* In the first minute after getting up, too little reaching the brain
     * (blood lost, heat's open skin) tips into the reflex: the half-empty
     * ventricle squeezing hard sets it off, and the body goes down
     * (Wieling et al. 2009, CREDITS.md). */
    h->upright_s = legs_up < 0.1f ? minf(h->upright_s + (float)dt, 600.0f) : 0.0f;
    const float starved = awake && legs_up < 0.1f && h->upright_s < 60.0f ? ramp(0.85f - h->brain_o2, 0.0f, 0.2f)
                                                                          : 0.0f;
    if (onset_due(h, &h->orth_risk, &h->orth_due, 0.6f * starved * (float)dt) && start_faint(h))
        health_log(h, "Standing, the world greys and narrows");
    h->vagal = lag(h->vagal, vagal_t, dt, vagal_t > h->vagal ? 4.0 : 5.0);
    h->faint_drive = maxf(0.0f, h->faint_drive - (float)dt);
}

/* Sets off the vasovagal reflex unless it is already running. Returns 1
 * if it started. */
static int start_faint(health *h)
{
    if (h->faint_drive > 0.0f || h->vagal > 0.1f) return 0;
    h->faint_drive = FAINT_S;
    return 1;
}

/* Where each part's wounds open into the circuit: the bed whose artery a
 * cut artery bleeds from, and the veins a venous cut drains. */
static int part_bed(int part)
{
    if (is_leg(part)) return CB_LEGS;
    if (part == BP_ABDOMEN) return CB_SPLANCH;
    return part == BP_CHEST ? -1 : CB_UPPER;
}

static int part_vein(int part)
{
    if (is_leg(part)) return CC_LEGS;
    if (part == BP_ABDOMEN) return CC_SPLANCH;
    return part == BP_CHEST ? CC_SVC : CC_UPPER;
}

/* mmHg a wound's vessel normally holds standing, the posture a wound's
 * rate (bleed0) is given for: the column of blood below the heart adds
 * to the legs' and the gut's. Lying down, or raising the limb, lowers
 * it, and the wound bleeds less. */
static float vein_ref(int vein)
{
    if (vein == CC_LEGS) return 45.0f;
    if (vein == CC_SPLANCH) return 16.0f;
    return vein == CC_UPPER ? 6.0f : 4.0f;
}

static float bed_ref(int bed) { return 93.0f + (bed == CB_LEGS ? 47.0f : bed == CB_SPLANCH ? 16.0f : 0.0f); }

/* Wounds bleed through the circulation: each clots (less when the limb
 * is used, more when dressed) and becomes an opening of some conductance,
 * sized so it bleeds bleed0 at the pressure its vessel normally holds
 * standing. What actually comes out is then the circuit's: it falls as
 * pressure falls, and a leg bleeds harder standing than raised. Broken
 * bones and torn organs bleed inside, into the gut's veins. Returns the
 * conductances in `in`. */
static void step_bleeding(health *h, const health_env *e, double dt, float gh, circ_input *in)
{
    const float fdt = (float)dt;
    /* The factors themselves (chem.c), not the liver that makes them:
     * they are used up over hours, so a liver that fails now bleeds
     * badly later, and one that is mended still bleeds until it has
     * made more. */
    float coag = sqrtf(h->serum.clotting) *
                 (h->temp < 35.0f ? fclamp(1.0f - (35.0f - h->temp) * 0.15f, 0.3f, 1.0f) : 1.0f) *
                 fclamp(hct(h) / 0.3f, 0.3f, 1.0f) * (1.0f - 0.5f * h->sepsis) * h->base.clot_gain;
    float ext = 0.0f;
    for (int i = 0; i < h->wound_count; i++) {
        wound *w = &h->wounds[i];
        float bf = 1.0f, tau = 0.0f;
        if (w->bandage == BANDAGE_STERILE) bf = w->arterial ? 0.35f : 0.08f;
        else if (w->bandage == BANDAGE_IMPROVISED) bf = w->arterial ? 0.5f : 0.15f;
        if (w->arterial) tau = w->bandage ? 600.0f : 1e9f;
        else tau = (60.0f + 400.0f * w->depth) / maxf(coag, 0.05f) / (w->bandage ? 2.0f : 1.0f);
        w->clot += (1.0f - w->clot) * (float)(1.0 - exp(-dt / (double)tau));
        /* Using the limb tears the clot off an undressed wound. */
        if (!w->bandage) {
            if (is_leg(w->part) && e->speed > 2.0) w->clot *= 1.0f - 0.02f * fdt * (float)e->speed;
            if (w->part == BP_RARM && e->actions) w->clot *= 0.85f;
        }
        float rate = w->bleed0 * (1.0f - w->clot) * bf * (1.0f - w->closure); /* mL/min at the reference pressure */
        float g = 0.0f, p = 0.0f; /* mL/s/mmHg, and the pressure driving it out */
        int bed = part_bed(w->part);
        if (w->arterial && bed >= 0) {
            g = rate / 60.0f / bed_ref(bed);
            in->drain_art[bed] += g;
            /* The circuit drains the bed's artery at its own height. */
            float h_bed = bed == CB_LEGS ? in->h_legs : bed == CB_SPLANCH ? in->h_splanch : 0.0f;
            p = h->cv.p[bed == CB_UPPER ? CC_AO : CC_AA] - 78.0f * h_bed;
        } else {
            int vein = w->arterial ? CC_AO : part_vein(w->part);
            g = rate / 60.0f / (w->arterial ? 93.0f : vein_ref(vein));
            in->drain[vein] += g;
            p = h->cv.p[vein];
        }
        w->bleed = g * maxf(p, 0.0f) * 60.0f;
        ext += w->bleed;
    }
    /* A fresh rush of blood is what sets off the blood-injury faint; blood
     * that has been running a while no longer does. A cut artery's flow
     * builds over several beats; only a bleed at least doubling what the
     * eyes have already seen is a new sight, so one rush is one chance. */
    if (health_awake(h) && ext > 2.0f * h->blood_seen + 30.0f) {
        if (frand(h) < 0.15f && start_faint(h)) health_log(h, "The sight of the blood makes you woozy");
        h->blood_seen = ext;
    }
    /* Getting used to it is a reflex of the moment, in real seconds. */
    h->blood_seen = maxf(ext, h->blood_seen * expf(-fdt / 25.0f));
    float internal = 0.0f;
    for (int i = 0; i < BP_COUNT; i++) {
        body_part *bp = &h->part[i];
        if (bp->internal <= 0.0f) continue;
        /* Tamponade and clotting slowly contain bleeding into tissue. */
        bp->internal *= (float)exp(-dt * (double)coag / (300.0 + 3.0 * (double)bp->internal));
        if (is_leg(i) && bp->fracture && !bp->splinted && e->speed > 0.5) bp->internal += 0.3f * (float)e->speed * fdt;
        if (bp->internal < 0.05f) bp->internal = 0.0f;
        float g = bp->internal / 60.0f / vein_ref(CC_SPLANCH);
        in->drain[CC_SPLANCH] += g;
        internal += g * maxf(h->cv.p[CC_SPLANCH], 0.0f) * 60.0f;
    }
    h->bleed_ext = ext;
    h->bleed_int = internal;
    h->ich += h->ich_rate * fdt / 60.0f;
    h->ich_rate *= (float)exp(-dt / 600.0);
    if (h->rbc < health_blood_normal(h) * 0.45f) h->rbc += 0.02f / 24.0f * gh * h->organ[ORG_KIDNEYS];
}

/* Blood the circuit lost to wounds takes its red cells and water with it;
 * plasma refills from the tissues over hours (Starling forces), on the
 * survival clock, which dilutes the red cells that are left. The
 * capillaries can only move so much fluid, though: a few hundred mL in
 * the first hour, about 0.25 mL/kg/min at the most, in real time. Without
 * that cap the survival clock's speed-up refilled hundreds of mL a minute
 * and an open artery never emptied the body. */
#define REFILL_MAX_ML_S (0.25f * 75.0f / 60.0f)
static void account_blood(health *h, float lost_ml, float gh, float dehyd, float dt)
{
    float lost = lost_ml / 1000.0f;
    h->rbc -= lost * hct(h);
    h->water -= lost * 0.8f;
    float vol = circ_volume(&h->cv);
    /* A failing heart's kidneys see too little flow and hold salt and
     * water, so the volume they defend grows by up to a fifth. */
    h->plasma_deficit = maxf(0.0f, h->base.blood_per_kg * 75.0f * (1.0f + 0.2f * h->hf) - vol -
                                       h->leg_pool); /* held in the legs, not lost */
    /* Past what the nerves alone can hold, about a sixth of the blood,
     * vasopressin and renin's angiotensin II pour out over a minute or
     * two and carry the vessels' tone through a third lost (Schadt and
     * Ludbrook 1991, see CREDITS.md); they linger for many minutes. A
     * pressure back up at the baroreceptors shuts their release off. */
    float want = maxf(ramp(h->plasma_deficit / (h->base.blood_per_kg * 75.0f), 0.04f, 0.25f) *
                          (1.0f - ramp(h->map, 95.0f, 120.0f)),
                      1.0f - ramp(h->map, 50.0f, 80.0f));
    h->pressor = lag(h->pressor, want, (double)dt, want > h->pressor ? 60.0 : 900.0);
    if (h->plasma_deficit > 0.0f && dehyd < 0.15f) {
        float refill = minf(h->plasma_deficit * (1.0f - expf(-gh / 8.0f)), REFILL_MAX_ML_S * dt);
        circ_add(&h->cv, CC_IVC, refill);
        h->water -= refill * 0.0002f; /* the interstitium pays (L), which shows up as thirst */
    }
    h->blood = circ_volume(&h->cv) / 1000.0f;
    if (h->rbc < 0.05f) h->rbc = 0.05f;
    if (h->rbc > h->blood * 0.9f) h->rbc = h->blood * 0.9f;
}

/* Relative closure speed: burns re-epithelialise from the edges and from
 * surviving hair follicles in 2-3 weeks, full-thickness ones and dead
 * frostbitten tissue much slower. */
static float wound_heal_rate(const wound *w)
{
    switch (w->kind) {
    case WOUND_OPEN_FRACTURE: return 0.5f;
    case WOUND_BURN: return w->depth > 0.6f ? 0.15f : 0.4f;
    case WOUND_FROSTBITE: return 0.2f;
    default: return 1.0f;
    }
}

/* Contamination, infection, sepsis and wound closure, on the survival clock. */
static void step_wounds(health *h, const health_env *e, float gh, float dehyd)
{
    float max_inf = 0.0f;
    float immune = 0.04f * (h->glycogen < 50.0f ? 0.5f : 1.0f) * (1.0f - fclamp(dehyd * 4.0f, 0.0f, 0.5f)) *
                   (1.0f - 0.5f * h->sepsis);
    float abx = h->antibiotic > 0.0f ? 0.3f : 0.0f;
    for (int i = 0; i < h->wound_count; i++) {
        wound *w = &h->wounds[i];
        w->bandage_age += gh;
        /* An old sterile dressing is as dirty as none; a cloth one lets a little in. */
        if (!w->bandage || (w->bandage == BANDAGE_STERILE && w->bandage_age > 24.0f)) w->contamination += 0.01f * gh;
        else if (w->bandage == BANDAGE_IMPROVISED) w->contamination += 0.004f * gh;
        if (e->submerged > 0.3) w->contamination += 0.2f * gh;
        w->contamination = fclamp(w->contamination, 0.0f, 1.0f);
        float seed = w->contamination > 0.1f ? w->contamination * 0.02f : 0.0f;
        float grow = 0.12f * w->infection * (1.0f - w->infection) * fclamp(w->contamination / 0.3f, 0.0f, 1.5f);
        w->infection = fclamp(w->infection + (seed + grow - (immune + abx) * w->infection) * gh, 0.0f, 1.0f);
        if (w->infection > 0.3f && w->infection - (seed + grow) * gh <= 0.3f)
            health_log(h, "Wound on the %s is infected", PART_NAMES_LC[w->part]);
        max_inf = maxf(max_inf, w->infection);
        if (w->bleed < 1.0f)
            w->closure += gh / (24.0f * (3.0f + 7.0f * w->depth)) * (w->infection < 0.3f ? 1.0f : 0.3f) *
                          (w->bandage ? 1.2f : 1.0f) * wound_heal_rate(w);
        if (w->closure >= 1.0f) { h->wounds[i--] = h->wounds[--h->wound_count]; }
    }
    /* A kidney full of infection seeds the blood as readily as a wound
     * does, and more quietly: there is nothing to look at. */
    float sepsis_t = fclamp(maxf(maxf((max_inf - 0.45f) / 0.4f, (h->pyelo - 0.4f) / 0.4f),
                                 (h->peritonitis - 0.3f) / 0.4f),
                            0.0f, 1.0f);
    h->sepsis = fclamp(h->sepsis + (sepsis_t - h->sepsis) * minf(1.0f, 0.1f * gh), 0.0f, 1.0f);
}

/* ---- heat and cold
 *
 * Each part has a shell (skin and the tissue under it) between the core and
 * the surroundings. Blood carries heat from the core into the shell with a
 * conductance set by vasomotor tone; the shell loses it through clothing to
 * the air by convection (h_c = 3.1 + 8.3 sqrt(v) W/m^2K, still air to
 * wind) and radiation (4.7 W/m^2K), to water when submerged, to the ground
 * through the soles, and by evaporating sweat and the water in wet clothes.
 * Clothing loses most of its insulation when soaked. Fires add radiant heat
 * on the side facing them (0.6 m^2 of the body) and, standing in one,
 * flames at ~800 C that climb from the feet.
 *
 * Calibration: at rest in still 20 C air, clothed, the skin carries off
 * the ~68 W the old whole-body model lost (0.8 of resting metabolism; the
 * rest leaves by breathing and diffusion through the skin) with the vessels
 * mostly constricted, so the core stays at 37 C. In water the core still
 * loses heat through the calibrated whole-body immersion conductance
 * (25 W/K); the shells follow the water so a swimmer's hands still chill.
 *
 * Cold: vessels in the hands and feet close first (they also shut with
 * local cold), so the limbs drift toward the air temperature, broken by
 * cold-induced vasodilation only while the core and the rest of the skin
 * are still warm. Tissue freezes below
 * -0.5 C: frostnip, then superficial and deep frostbite with time frozen.
 *
 * Heat: a thin burn layer over each shell takes the flux on the skin facing
 * the source and heats in seconds; its temperature drives the
 * Henriques-Moritz damage integral. */

static float sat_vp(float t) /* kPa, Tetens over water, and over ice below 0 C */
{
    return t >= 0.0f ? 0.6108f * expf(17.27f * t / (t + 237.3f)) : 0.6108f * expf(21.87f * t / (t + 265.5f));
}

/* How much of a part is under water when `s` of the body is (feet first). */
static float part_submerged(int part, float s)
{
    switch (part) {
    case BP_LLEG:
    case BP_RLEG: return fclamp(s / 0.45f, 0.0f, 1.0f);
    case BP_ABDOMEN: return fclamp((s - 0.4f) / 0.2f, 0.0f, 1.0f);
    case BP_HEAD: return fclamp((s - 0.85f) / 0.15f, 0.0f, 1.0f);
    default: return fclamp((s - 0.55f) / 0.3f, 0.0f, 1.0f);
    }
}

/* W/m^2 from flames onto skin at ts: convection from the hot gas
 * (h ~ 25 W/m^2K) plus radiation from a sooty flame of emissivity ~0.3,
 * about 40 kW/m^2 onto cool skin. */
static float flame_flux(float ts)
{
    const double tg = FLAME_C + 273.15, tk = (double)ts + 273.15;
    return (float)(25.0 * (tg - tk) + 0.3 * 5.67e-8 * (tg * tg * tg * tg - tk * tk * tk * tk));
}

float health_part_area(int part) { return part >= 0 && part < BP_COUNT ? NINES[part] : 0.0f; }

float health_skin_mean(const health *h)
{
    float t = 0.0f;
    for (int i = 0; i < BP_COUNT; i++) t += NINES[i] * h->part[i].skin;
    return t;
}

/* Frostbite from how long, and how far below freezing, the tissue has
 * been frozen; frostnip only freezes the surface and clears within a
 * minute or so of thawing. */
static void step_frost(health *h, int i, float fdt)
{
    body_part *bp = &h->part[i];
    if (bp->skin < -0.5f) bp->freeze_time += fdt * (1.0f + (-0.5f - bp->skin) / 3.0f);
    else if (bp->frost <= FROST_NIP && bp->skin > 5.0f) bp->freeze_time = maxf(0.0f, bp->freeze_time - 3.0f * fdt);
    int stage = bp->freeze_time > 900.0f
                    ? FROST_DEEP
                    : (bp->freeze_time > 240.0f ? FROST_SUPERFICIAL : (bp->freeze_time > 15.0f ? FROST_NIP : 0));
    if (stage > bp->frost) {
        bp->frost = (uint8_t)stage;
        bp->frost_heal = 0.0f;
        if (stage == FROST_NIP) health_log(h, "Frostnip: the %s is white and numb", PART_NAMES_LC[i]);
        else if (stage == FROST_SUPERFICIAL) health_log(h, "Frostbite on the %s", PART_NAMES_LC[i]);
        else {
            /* Frozen through: the tissue dies and becomes an open, dirty wound. */
            bp->integrity = minf(bp->integrity, 0.5f);
            if (!part_wound(h, i, WOUND_FROSTBITE)) add_wound(h, i, WOUND_FROSTBITE, 0.7f, 0, 0.25f)->bleed0 = 0.0f;
            health_log(h, "Deep frostbite: the %s is frozen through", PART_NAMES_LC[i]);
        }
    } else if (bp->frost == FROST_NIP && bp->freeze_time <= 0.0f) {
        bp->frost = FROST_NONE;
        health_log(h, "Feeling returns to the %s", PART_NAMES_LC[i]);
    }
}

/* Heat gets into the burn layer faster than it leaves: the damage integral
 * runs above 44 C, and the area burned is what faced the source. */
static void step_burn_layer(health *h, int i, const health_env *e, float fdt, float si, float tau_cl)
{
    body_part *bp = &h->part[i];
    float ts = bp->skin, td = ts + bp->surface, g = 0.0f, gt = 0.0f, area = 0.0f;
    float tau = BARE[i] > 0.0f ? 1.0f : tau_cl; /* the most exposed skin of the part */
    float q = (float)e->radiant * ABSORB * tau;
    if (q > 1500.0f) area = 0.5f * (BARE[i] > 0.0f ? BARE[i] : 1.0f);
    if (e->in_fire) {
        q += FLAMES[i] * flame_flux(td) * (BARE[i] > 0.0f ? 1.0f : 0.7f); /* burning cloth protects little */
        area = maxf(area, FLAMES[i]);
    }
    if (is_leg(i) && e->contact_temp > (double)td && si < 0.5f) {
        g += SOLE_G;
        gt += SOLE_G * (float)e->contact_temp;
        if (e->contact_temp > 50.0) area = maxf(area, 0.06f);
    }
    float cool = bp->cool_time > 0.0f ? COOL_G : 150.0f * si;
    g += cool;
    gt += cool * (float)e->water_temp;
    /* Implicit step of C dS/dt = q + sum g (T - ts - S) - G S. */
    bp->surface = (BURN_C * bp->surface + fdt * (q + gt - g * ts)) / (BURN_C + fdt * (BURN_G + g));
    td = ts + bp->surface;
    if (td > 44.0f) {
        double rate = exp(fmin(BURN_LN_P - BURN_E_R / ((double)td + 273.15), 30.0));
        bp->burn_omega = (float)fmin((double)bp->burn_omega + rate * (double)fdt, 1e6);
        if (td > 46.0f && area > bp->burn_area) bp->burn_area = area;
        burn_degree(h, i);
    }
}

/* One step of the whole heat balance. p is metabolic power (W); returns
 * the litres of sweat evaporated. */
static float step_heat(health *h, const health_env *e, double dt, float gh, float p)
{
    const float fdt = (float)dt;
    const float ta = (float)e->air_temp, tw = (float)e->water_temp, tg = (float)e->contact_temp, tc = h->temp;
    const float sub = fclamp((float)e->submerged, 0.0f, 1.0f);
    /* Air speed over the skin: the body's own motion and the wind. */
    const float v = fclamp((float)sqrt(e->speed * e->speed + e->wind * e->wind), 0.0f, 40.0f);
    const float rad = maxf((float)e->radiant, 0.0f);
    const float hc = 3.1f + 8.3f * sqrtf(v), hcr = hc + H_RAD;
    const float set = 37.0f + 2.5f * h->sepsis;
    const float tsk = health_skin_mean(h);
    h->air_temp = ta;
    h->radiant = rad;
    h->in_fire = e->in_fire;

    /* Thermoregulation: skin vessels open as the core warms and close as it
     * or the skin cools; sweating starts just above the set point. */
    /* Alcohol opens the skin's vessels whatever the core needs: the warm
     * glow of a drink is heat leaving the body. */
    float vaso_t = fclamp(0.1f + 2.5f * (tc - set) + 0.06f * (tsk - 32.0f) + 0.8f * ramp(h->bac, 0.2f, 1.0f), 0.0f,
                          1.0f);
    h->vaso = lag(h->vaso, vaso_t, dt, 20.0);
    float sweat = fclamp(800.0f * (tc - set - 0.1f + 0.1f * (tsk - 34.0f)), 0.0f, 900.0f) * (1.0f - sub);
    /* Sweat is water the body has to have: a litre down, the rate falls,
     * and at four or five there is nothing left to give. This is the loop
     * heat stroke turns on - the hotter it gets the more it sweats, the
     * less water is left, and the less it can cool itself. */
    sweat *= 1.0f - ramp(dehydration(h), 0.02f, 0.1f);
    /* And past about 41 C the glands fail with the hypothalamus driving
     * them. Hot dry skin is what separates heat stroke from the
     * exhaustion that comes before it (ERC 2021). */
    sweat *= 1.0f - ramp(tc, 41.0f, 42.5f);
    h->sweat_w = sweat;

    /* Wet clothes: soaked in seconds under water; they dry by evaporation,
     * faster in warm, dry, moving air (Lewis relation: h_e = 16.5 h_c
     * W/m^2kPa) and when a fire's heat drives the water off. Drying runs
     * on the survival clock like the rest of the slow processes. */
    float evap = 0.0f;
    if (sub > h->wet) {
        h->wet = lag(h->wet, sub, dt, 2.0);
    } else if (h->wet > 0.0f) {
        float tev = ta + 0.4f * (tsk - ta);
        float dp = maxf(0.0f, sat_vp(tev) - AIR_RH * sat_vp(ta));
        evap = (16.5f * hc * dp * CLOTHED_AREA * h->wet + 0.5f * rad * ABSORB * 0.55f * minf(1.0f, 3.0f * h->wet)) *
               (1.0f - sub);
        h->wet -= evap / LATENT / CLOTHES_WATER * gh * 3600.0f;
        if (h->wet < 0.01f) h->wet = 0.0f;
    }

    float core_out = 0.0f, flow = fclamp(h->co / 3.0f, 0.05f, 1.0f);
    for (int i = 0; i < BP_COUNT; i++) {
        body_part *bp = &h->part[i];
        const float a = NINES[i] * BODY_AREA, si = part_submerged(i, sub);
        const float r_cl = CLO_R[i] * (1.0f - 0.8f * h->wet);
        const float fcl = r_cl <= 0.078f ? 1.0f + 1.29f * r_cl : 1.05f + 0.645f * r_cl; /* ISO 9920 area factor */
        const float r_out = 1.0f / (fcl * hcr);
        const float u_air = 1.0f / (r_cl + r_out);
        /* The share of heat absorbed on the clothing that reaches the skin. */
        const float tau_cl = BARE[i] + (1.0f - BARE[i]) * r_out / (r_cl + r_out);

        /* Skin blood flow. Limbs also constrict with local cold, then open
         * again in cold-induced vasodilation while the core is warm; local
         * heat flushes the skin with blood. */
        float dil = h->vaso, k = 0.0f;
        if (is_limb(i)) {
            dil *= 0.3f + 0.7f * ramp(bp->skin, 8.0f, 26.0f);
            k = K_MIN[i] + (K_MAX[i] - K_MIN[i]) * dil +
                3.0f * ramp(12.0f - bp->skin, 0.0f, 6.0f) * ramp(tc, 36.3f, 37.0f) * ramp(tsk, 20.0f, 28.0f);
        } else {
            k = K_MIN[i] + (K_MAX[i] - K_MIN[i]) * dil;
        }
        k = (k + 250.0f * ramp(bp->skin, 38.0f, 43.0f)) * flow;

        /* Conductances (W/K) to the core, air, water, ground and cooling water. */
        float g_core = k * a, g_air = u_air * a * (1.0f - si);
        float g_water = a * si / (r_cl + 1.0f / (100.0f + 200.0f * sqrtf(v)));
        float g_ground = is_leg(i) ? SHOE_W_K * (1.0f - si) : 0.0f;
        float g_cool = bp->cool_time > 0.0f ? COOL_G * 0.3f * a : 0.0f;
        /* Sources (W): fire, and the part's share of evaporation. */
        float q = rad * ABSORB * PROJ[i] * tau_cl;
        if (e->in_fire) q += FLAMES[i] * a * flame_flux(bp->skin + bp->surface) * (BARE[i] + (1.0f - BARE[i]) * 0.7f);
        q -= sweat * a / BODY_AREA * (1.0f - si);
        q -= 0.6f * evap * (1.0f - BARE[i]) * a / CLOTHED_AREA;
        float c = SHELL_C[i] * a;
        float gsum = g_core + g_air + g_water + g_ground + g_cool;
        float num = c * bp->skin + fdt * (g_core * tc + g_air * ta + (g_water + g_cool) * tw + g_ground * tg + q);
        bp->skin = num / (c + fdt * gsum);
        core_out += g_core * (tc - bp->skin) * (1.0f - si);

        if (bp->cool_time > 0.0f) bp->cool_time = maxf(0.0f, bp->cool_time - fdt);
        if (!e->invulnerable) {
            step_burn_layer(h, i, e, fdt, si, tau_cl);
            step_frost(h, i, fdt);
        } else {
            bp->surface = 0.0f;
        }
    }

    /* The core: 0.8 of metabolic heat reaches the skin; water takes heat
     * straight from the core through the whole-body immersion conductance. */
    float immersion = 25.0f * sub * (tc - tw);
    h->heat_loss = core_out + immersion;
    h->temp += (0.8f * p - core_out - immersion) / HEAT_CAP * fdt;
    /* Fever: chills and shut-down skin raise the core toward a raised set
     * point within hours, which on the survival clock is minutes. (Only
     * the fever's part: this does not rewarm a hypothermic body.) */
    float fever = set - maxf(h->temp, 37.0f);
    if (fever > 0.05f) h->temp += fever * minf(1.0f, gh / 1.5f);
    return sweat / LATENT * fdt;
}

/* Burns on the survival clock: an uncooled burn deepens for the first
 * hours as the zone around it dies; deep burns leak plasma into the
 * tissue in proportion to their area, front-loaded, and past ~20% of the
 * body the leak turns body-wide. Parkland's 4 mL/kg per % of body surface
 * in the first day also refills the swollen tissue; about half of it
 * (2 mL/kg per %) leaves the circulation faster than the interstitium
 * refills it. Burns heal as their wounds close. Frostbite heals here too. */
static void step_burns(health *h, float gh)
{
    float tbsa = 0.0f, leak = 0.0f;
    for (int i = 0; i < BP_COUNT; i++) {
        body_part *bp = &h->part[i];
        if (bp->frost == FROST_SUPERFICIAL) {
            bp->frost_heal += gh / (24.0f * 10.0f);
            if (bp->frost_heal >= 1.0f) bp->frost = FROST_NONE;
        } else if (bp->frost == FROST_DEEP && !part_wound(h, i, WOUND_FROSTBITE)) {
            bp->frost = FROST_NONE;
        }
        if (bp->frost == FROST_NONE && bp->skin > -0.5f) bp->freeze_time = 0.0f;
        if (!bp->burn) continue;
        bp->burn_age += gh;
        if (bp->burn == 2 && !bp->burn_cooled && bp->burn_age < 3.0f) {
            bp->burn_omega = minf(1e6f, bp->burn_omega * expf(0.8f * gh));
            burn_degree(h, i);
        }
        if (bp->burn == 1) {
            if (bp->burn_age > 96.0f) bp->burn = 0; /* peels and heals in a few days */
        } else {
            wound *w = part_wound(h, i, WOUND_BURN);
            if (!w) {
                bp->burn = 0; /* closed (a third-degree scar keeps integrity capped) */
            } else {
                w->area = bp->burn_area;
                float pct = bp->burn_area * NINES[i] * 100.0f * (1.0f - w->closure);
                tbsa += pct;
                leak += 0.15f * pct * expf(-bp->burn_age / 12.0f) / 12.0f; /* L per game hour */
            }
        }
        if (!bp->burn) {
            bp->burn_omega = bp->burn_area = bp->burn_age = 0.0f;
            bp->burn_cooled = 0;
        }
    }
    h->burn_tbsa = tbsa;
    float lost = leak * (0.25f + 0.75f * ramp(tbsa, 10.0f, 25.0f)) * gh;
    h->blood -= lost;                              /* plasma only: the blood thickens */
    h->water -= 0.3f * lost + 0.002f * tbsa * gh; /* and evaporation from the open surface */
}

/* Crush syndrome. A weight lifted off dead muscle lets blood back in, and
 * what the cells held washes out over about an hour: myoglobin (~4 g per
 * kg of muscle) clogs the kidney tubules, worse when dehydrated, and
 * potassium (what gets past the cells' buffering, ~6 mmol per kg, into
 * ~15 L of extracellular fluid) makes the heart irritable. Working kidneys
 * clear both. */
/* Stones and infection in the kidney.
 *
 * A stone caught in the ureter gives renal colic: waves of pain as bad
 * as anything a body produces, a few minutes apart, from a thing that
 * does no lasting harm as long as it moves. While it sits there that
 * kidney is blocked and does no work. Water pushes it along, which is
 * why drinking is the whole of the treatment for a small one.
 *
 * Infection that has risen into a kidney is the other way about: it
 * barely hurts at first, burns the kidney away while it lasts, and
 * seeds the blood. Antibiotics are what stop it. */
/* How hard the colic is biting just now, 0..1: it comes in waves two or
 * three minutes apart, and that pattern is how renal colic is told from
 * everything else that hurts in a flank. */
static float colic(const health *h)
{
    if (h->stone <= 0.0f) return 0.0f;
    const float w = h->stone_wave < 80.0f ? h->stone_wave / 80.0f : (160.0f - h->stone_wave) / 80.0f;
    return (0.35f + 0.65f * w) * ramp(h->stone, 0.0f, 0.15f);
}

/* Of the kidneys' work that is actually being done: a stone sitting in a
 * ureter blocks that side without harming it, so the pair do half the
 * work until it passes and all of it again afterwards. */
static float kidney_working(const health *h)
{
    return h->organ[ORG_KIDNEYS] * (1.0f - 0.5f * ramp(h->stone, 0.1f, 0.5f));
}

static void step_kidney(health *h, float gh, float fdt, float dehyd)
{
    if (h->stone > 0.0f) {
        /* It moves down with the water passing it, and a dry body makes
         * too little to shift it at all. */
        const float flow = fclamp(1.4f - 6.0f * dehyd, 0.15f, 1.4f);
        h->stone = maxf(0.0f, h->stone - 0.09f * gh * flow);
        h->stone_wave += fdt;
        if (h->stone_wave >= 160.0f) h->stone_wave = 0.0f;
        if (h->stone <= 0.0f) {
            h->stone_wave = 0.0f;
            health_log(h, "The stone passes");
        }
    }
    if (h->pyelo > 0.0f) {
        const float abx = h->antibiotic > 0.0f ? 1.2f : 0.0f;
        /* The body's own defence is slower than the infection unless the
         * antibiotics help it. */
        const float immune = 0.1f * (1.0f - fclamp(dehyd * 4.0f, 0.0f, 0.5f));
        h->pyelo = fclamp(h->pyelo + (0.35f * h->pyelo * (1.0f - h->pyelo) - (immune + abx) * h->pyelo) * gh, 0.0f,
                          1.0f);
        /* It eats the kidney while it is there, and the kidney does not
         * all come back. */
        h->organ[ORG_KIDNEYS] = maxf(0.0f, h->organ[ORG_KIDNEYS] - 0.05f * h->pyelo * gh);
    }
}

/* Amatoxin: the poison of the mushrooms that look like the good ones.
 *
 * It is not modelled as a dose that does harm at once, because that is
 * not what kills people. It does nothing at all for the better part of
 * a day, then brings violent sickness for a day, then appears to let
 * go, and only after that does the liver fail. The gap is the whole
 * danger: someone who ate it feels well again on the second day and
 * believes it is over, while the liver is already going. */
static void step_amatoxin(health *h, float gh)
{
    if (h->amatox <= 0.0f) return;
    const float was = h->amatox_h;
    h->amatox_h += gh;
    const float t = h->amatox_h;
    if (was < 10.0f && t >= 10.0f) health_log(h, "Suddenly, violent stomach cramps");
    if (t >= 10.0f && t < 24.0f) {
        /* The sickness: enough fluid goes that this alone can kill. */
        h->gut_upset = maxf(h->gut_upset, 2.0f);
        /* Enough fluid goes that someone who cannot drink is in danger
         * from the sickness alone, well before the liver is the
         * problem; someone who can drink gets through this part. */
        h->water -= 0.1f * h->amatox * gh;
    }
    if (was < 24.0f && t >= 24.0f) health_log(h, "The sickness passes. You feel much better");
    /* The liver was being destroyed from the first hour; it only starts
     * to show now. */
    if (t >= 24.0f) {
        h->organ[ORG_LIVER] = maxf(0.0f, h->organ[ORG_LIVER] - 0.02f * h->amatox * gh);
        if (was < 48.0f && t >= 48.0f && h->organ[ORG_LIVER] < 0.6f) health_log(h, "Yellow in the whites of your eyes");
    }
    if (t > 168.0f) h->amatox = 0.0f; /* whatever is left of the liver is what there is */
}

/* The gut.
 *
 * Appendicitis, an obstruction, dead bowel and food poisoning are four
 * different illnesses with two shared endings: peritonitis, from
 * anything that bursts or any length of bowel that dies, and the water
 * a sick gut loses. Peritonitis is what actually kills, by seeding the
 * blood the way an infected kidney does.
 *
 * The appendix is the clearest of them because it is a clock: it swells
 * whatever anyone does, and either it comes out or it bursts. The pain
 * moves while it swells, vague around the navel at first and sharp and
 * low on the right by the end, which is the sign that tells it from
 * everything else in an abdomen. */
static void step_gut(health *h, float gh, float dehyd)
{
    if (h->appendix > 0.0f) {
        const float was = h->appendix;
        h->appendix += 0.05f * gh;
        if (was < 0.35f && h->appendix >= 0.35f) health_log(h, "A vague ache around your navel");
        if (was < 0.7f && h->appendix >= 0.7f) health_log(h, "The ache has moved: sharp and low on the right");
        if (h->appendix >= 1.0f) {
            /* It bursts, the pain eases for an hour, and then the
             * peritonitis starts: the ease is the trap. */
            h->peritonitis = maxf(h->peritonitis, 0.35f);
            h->appendix = 0.0f;
            health_log(h, "Something gives inside, and the pain eases");
        }
    }
    if (h->obstruct > 0.0f) {
        /* Nothing passes, so nothing is absorbed, and the body's own
         * water pours into the bowel above the blockage and is lost to
         * it: an obstruction dries a body out while it drinks. */
        /* Enough to dry a body out over a day or two, which is what an
         * obstruction does; it is the water that kills first. */
        h->water -= 0.1f * h->obstruct * gh;
        /* And the bowel above it keeps filling, so it tightens. */
        h->obstruct = minf(1.0f, h->obstruct + 0.01f * gh);
        if (h->stomach_kcal > 10.0f || h->stomach_water > 0.05f) {
            h->stomach_kcal *= maxf(0.0f, 1.0f - 0.6f * gh);
            h->stomach_water *= maxf(0.0f, 1.0f - 0.6f * gh);
        }
        /* Bowel stretched tight long enough loses its blood supply and
         * dies, and dead bowel leaks. */
        if (h->obstruct > 0.6f) {
            h->organ[ORG_GUT] = maxf(0.0f, h->organ[ORG_GUT] - 0.035f * h->obstruct * gh);
            if (h->organ[ORG_GUT] < 0.45f) h->peritonitis = maxf(h->peritonitis, 0.3f);
        }
    }
    /* Gut killed by anything else -- shock, a burn, a tear -- leaks too. */
    if (h->organ[ORG_GUT] < 0.15f) h->peritonitis = maxf(h->peritonitis, 0.4f);
    if (h->peritonitis > 0.0f) {
        const float abx = h->antibiotic > 0.0f ? 0.9f : 0.0f;
        h->peritonitis = fclamp(h->peritonitis +
                                    (0.3f * h->peritonitis * (1.0f - h->peritonitis) - (0.06f + abx) * h->peritonitis) *
                                        gh,
                                0.0f, 1.0f);
        /* Fluid pours into the inflamed belly and out of the blood. */
        h->water -= 0.15f * h->peritonitis * gh;
        h->organ[ORG_GUT] = maxf(0.0f, h->organ[ORG_GUT] - 0.02f * h->peritonitis * gh);
    }
    if (h->food_poison > 0.0f) {
        const float was = h->food_poison_h;
        h->food_poison_h += gh;
        if (was < 6.0f && h->food_poison_h >= 6.0f) health_log(h, "Your stomach turns");
        if (h->food_poison_h >= 6.0f) {
            h->gut_upset = maxf(h->gut_upset, 1.0f);
            h->water -= 0.12f * h->food_poison * gh * (1.0f + 2.0f * ramp(dehyd, 0.0f, 0.1f) * 0.0f);
        }
        /* It is self-limiting: the body wins in a day or two, and what
         * it has to survive is the water, not the bug. */
        if (h->food_poison_h > 18.0f) h->food_poison = maxf(0.0f, h->food_poison - 0.08f * gh);
    }
}

static void step_crush(health *h, float gh, float dehyd)
{
    for (int i = 0; i < BP_COUNT; i++) {
        body_part *bp = &h->part[i];
        float load = bp->crush_next;
        bp->crush_next = 0.0f;
        if (load <= 0.0f && bp->crush_load > 0.0f && bp->crush > bp->crush_released + 0.01f) {
            h->reperfused += (bp->crush - bp->crush_released) * MUSCLE_KG[i];
            bp->crush_released = bp->crush;
            if (bp->crush > 0.1f) health_log(h, "Freed: the crushed %s swells as blood returns", PART_NAMES_LC[i]);
        }
        bp->crush_load = load;
        if (load <= 0.0f && bp->crush > 0.0f) {
            bp->crush = maxf(0.0f, bp->crush - 0.004f * gh); /* muscle regenerates over weeks */
            bp->crush_released = minf(bp->crush_released, bp->crush);
        }
    }
    /* Heat breaks muscle down the way a crush does: past about 40 C the
     * fibres come apart, and what they held leaves through the same path.
     * This is how heat stroke reaches the heart - not the temperature
     * itself but the potassium the cooked muscle lets go. */
    if (h->temp > 40.0f) h->reperfused += (h->temp - 40.0f) * 1.2f * gh;
    float kid = h->organ[ORG_KIDNEYS];
    float wash = h->reperfused * minf(1.0f, gh);
    h->reperfused -= wash;
    h->myoglobin += 4.0f * wash;
    h->potassium += 6.0f * wash / 15.0f;
    h->organ[ORG_KIDNEYS] -= 0.0022f * h->myoglobin * gh * (0.6f + 8.0f * dehyd);
    h->myoglobin -= h->myoglobin * minf(1.0f, 0.3f * gh * maxf(kid, 0.1f));
    if (h->potassium > 4.2f) h->potassium -= (h->potassium - 4.2f) * minf(1.0f, 0.25f * gh * kid);
    /* Kidneys that fail stop excreting the potassium every meal brings. */
    if (kid < 0.5f) h->potassium += 0.15f * (0.5f - kid) * gh;
}

/* Bones and bruises heal, splints come off, and each part's pain adds up. */
static void step_parts(health *h, const health_env *e, double dt, float gh, int awake)
{
    const float fdt = (float)dt;
    int moving = e->speed > 0.5;
    for (int i = 0; i < BP_COUNT; i++) {
        body_part *bp = &h->part[i];
        float cap_i = bp->fracture ? 0.8f : 1.0f;
        /* Dead tissue does not bounce back like a bruise. */
        cap_i = minf(cap_i, 1.0f - 0.7f * bp->crush);
        if (bp->burn == 3) cap_i = minf(cap_i, 1.0f - 0.8f * bp->burn_area);
        if (bp->frost == FROST_DEEP) cap_i = minf(cap_i, 0.5f);
        if (bp->integrity < cap_i) bp->integrity = minf(cap_i, bp->integrity + 0.012f * gh);
        if (bp->sprain > 0.0f) bp->sprain = maxf(0.0f, bp->sprain - 0.004f * gh * (bp->splinted ? 1.5f : 1.0f));
        if (bp->fracture) {
            float rate = gh / (24.0f * (bp->splinted ? 42.0f : 70.0f));
            if (bp->fracture == FX_OPEN) {
                int open_wound = 0;
                for (int k = 0; k < h->wound_count; k++)
                    if (h->wounds[k].part == i && h->wounds[k].kind == WOUND_OPEN_FRACTURE) open_wound = 1;
                if (open_wound) rate *= 0.5f;
            }
            bp->fracture_heal += rate * (h->glycogen > 50.0f ? 1.0f : 0.6f);
            /* Walking on an unsplinted broken leg can drive the bone through the skin. */
            if (is_leg(i) && !bp->splinted && bp->fracture == FX_CLOSED && e->speed > 1.5 && frand(h) < 0.005f * fdt)
                break_bone(h, i, 1);
            if (bp->fracture_heal >= 1.0f) {
                bp->fracture = FX_NONE;
                bp->splinted = 0;
                health_log(h, "%s fracture has healed", PART_NAMES[i]);
            }
        } else if (bp->splinted && bp->sprain <= 0.0f) {
            bp->splinted = 0;
        }
        /* Local pain. */
        float pn = 5.0f * (1.0f - bp->integrity);
        if (bp->fracture) {
            float f = bp->fracture == FX_OPEN ? 8.0f : 6.0f;
            if (bp->splinted) f *= 0.5f;
            if (is_leg(i) && moving) f += bp->splinted ? 1.0f : 2.5f;
            pn += f;
        }
        pn += 4.0f * bp->sprain * (is_leg(i) && moving ? 1.5f : 1.0f);
        if (bp->internal > 1.0f && (i == BP_ABDOMEN || i == BP_CHEST)) pn += 3.0f;
        if (bp->dislocated) pn += 7.0f;
        /* Heat hurts from ~43 C (the nociceptors' threshold); a partial-
         * thickness burn hurts most, a full-thickness one kills the nerves
         * at its centre. Cold aches until the skin goes numb. */
        pn += 8.0f * ramp(bp->skin + bp->surface, 42.0f, 48.0f);
        if (bp->burn) pn += (bp->burn == 1 ? 1.5f : (bp->burn == 2 ? 4.0f : 1.5f)) * (0.5f + minf(0.5f, bp->burn_area));
        pn += 2.5f * ramp(-bp->skin, -15.0f, -8.0f) * ramp(bp->skin, 1.0f, 5.0f);
        /* Rewarmed frostbite throbs. */
        if (bp->frost >= FROST_SUPERFICIAL && bp->skin > 10.0f)
            pn += (bp->frost == FROST_DEEP ? 6.0f : 3.0f) * (1.0f - bp->frost_heal);
        if (bp->crush_load > 0.0f) pn += 3.0f + 4.0f * bp->crush;
        else pn += 5.0f * bp->crush;
        /* The flank: a stone on its way down, and an infected kidney. */
        if (i == BP_ABDOMEN)
            pn += 9.0f * colic(h) + 4.0f * h->pyelo + 9.0f * h->peritonitis + 7.0f * ramp(h->appendix, 0.2f, 0.95f) +
                  7.0f * h->obstruct * h->obstruct +
                  (h->food_poison > 0.0f && h->food_poison_h >= 6.0f ? 3.0f * h->food_poison : 0.0f) +
                  (h->amatox > 0.0f && h->amatox_h >= 10.0f && h->amatox_h < 24.0f ? 6.0f * h->amatox : 0.0f);
        bp->pain_spike = maxf(0.0f, bp->pain_spike * (float)exp(-dt / 20.0));
        bp->pain = pn + bp->pain_spike;
    }
    for (int i = 0; i < h->wound_count; i++) {
        const wound *w = &h->wounds[i];
        h->part[w->part].pain += (1.0f + 3.0f * w->depth + (w->kind == WOUND_ABRASION ? 4.0f * w->area : 0.0f)) *
                                     (1.0f - w->closure) +
                                 3.0f * w->infection;
    }
    /* Angina from an ischaemic myocardium; the pounding headache of a
     * hypertensive crisis. */
    h->part[BP_CHEST].pain += 3.0f * h->pneumothorax + 6.0f * ramp(h->ischemia, 0.8f, 2.5f) +
                              (health_cpr_pumping(h) ? 5.0f : 0.0f);
    /* A heart attack's crushing pain for its first hours,
     * spreading down the left arm and to the jaw, or for the bottom wall
     * into the upper belly. */
    if (mi_shut(h) && h->mi_min < 720.0f) {
        h->part[BP_CHEST].pain += 6.0f;
        if (h->mi_artery == MI_RCA) h->part[BP_ABDOMEN].pain += 2.5f;
        else {
            h->part[BP_LARM].pain += 3.0f;
            h->part[BP_HEAD].pain += 2.0f;
        }
    }
    /* A torn aorta's tearing pain, through to the back (here the chest and,
     * lower down, the belly), easing after the first hours. */
    if (h->ad_type != AD_NONE) {
        const float early = h->ad_min < 720.0f ? 1.0f : 0.3f;
        h->part[BP_CHEST].pain += early * (h->ad_type == AD_TYPE_A ? 7.0f : 4.0f);
        h->part[BP_ABDOMEN].pain += early * (h->ad_type == AD_TYPE_A ? 2.0f : 5.0f);
    }
    /* A clot in the lungs hurts with each breath; one in the calf aches. */
    h->part[BP_CHEST].pain += 4.0f * ramp(h->pe, 0.05f, 0.3f);
    if (h->dvt > 0.0f) h->part[h->dvt_leg].pain += 2.0f * ramp(h->dvt, 0.2f, 0.6f);
    h->part[BP_HEAD].pain += minf(4.0f, h->ich * 0.15f) + (h->confusion > 0.0f ? 1.5f : 0.0f) +
                             3.0f * ramp(h->sbp, 180.0f, 230.0f);
    float sum2 = 0.0f;
    for (int i = 0; i < BP_COUNT; i++) {
        h->part[i].pain = minf(PAIN_SCALE, h->part[i].pain);
        sum2 += h->part[i].pain * h->part[i].pain;
    }
    float pain = minf(PAIN_SCALE, sqrtf(sum2) * h->base.pain_gain) * (h->painkiller > 0.0f ? 0.45f : 1.0f);
    /* Opioids work on top of the painkiller (as in co-codamol); drink
     * dulls a little. */
    float opi = opioid_free(h);
    pain *= (1.0f - 0.7f * opi / (opi + OPI_PAIN_EC50)) * (1.0f - 0.3f * ramp(h->bac, 0.0f, 1.5f));
    /* A sudden jump in pain sets off fight-or-flight: a short adrenaline
     * surge, longer the worse the jump, which then dulls the pain itself
     * (stress-induced analgesia). */
    if (awake && pain - h->pain_ref > 3.0f && h->surge < 5.0f) {
        h->surge = minf(60.0f, 10.0f + 5.0f * (pain - h->pain_ref));
        h->surge_ng = SURGE_NG_S;
        health_log(h, "Adrenaline rush");
        /* In some, the rush overshoots into the opposite reflex: the vagus
         * takes over within seconds and the rush is cut short. */
        if (frand(h) < 0.2f * ramp(pain - h->pain_ref, 4.0f, 8.0f) && start_faint(h)) {
            h->surge = minf(h->surge, 5.0f);
            h->pain_ref = pain; /* spent: the short rush must not fire again for the same jump */
            health_log(h, "The pain turns your stomach; you go pale");
        }
    }
    h->pain_ref = lag(h->pain_ref, pain, dt, 20.0);
    /* Fear does the same without a wound: a predator closing in fast
     * startles a short rush out of the adrenal glands, and as long as it
     * keeps hunting they keep releasing (step_catechol). A sleeper or an
     * unconscious body feels nothing. */
    const float threat = awake ? fclamp(e->fear, 0.0f, 1.0f) : 0.0f;
    h->fear = lag(h->fear, threat, dt, 1.0);
    /* The eyes take a few seconds to register a change of light, so a
     * glance into a hole is not "pitch black" at once. */
    h->dark = lag(h->dark, fclamp(e->dark, 0.0f, 1.0f), dt, 3.0);
    if (h->fear - h->fear_ref > 0.3f && h->surge < 5.0f) {
        /* Sized by what was seen, not by how far the feeling has caught up. */
        h->surge = minf(30.0f, 10.0f + 25.0f * (threat - h->fear_ref));
        h->surge_ng = SURGE_NG_S;
        health_log(h, "Adrenaline rush: something is hunting you");
    }
    /* One startle per fright: while a rush lasts, the fear still climbing
     * as the wolf closes in is part of it. */
    h->fear_ref = h->surge > 0.0f ? maxf(h->fear_ref, h->fear) : lag(h->fear_ref, h->fear, dt, 30.0);
    pain *= 1.0f - 0.4f * catechol_beta(h);
    h->pain = awake ? lag(h->pain, pain, dt, 1.0) : 0.0f;
    h->painkiller = maxf(0.0f, h->painkiller - gh);
    h->pk_load = maxf(0.0f, h->pk_load - gh / 6.0f); /* one dose cleared every 6 game hours */
    if (h->hepatotox > 0.0f) {
        /* The damage unfolds over about a day; the nausea comes first. */
        float d = minf(h->hepatotox, 0.04f * gh);
        if (h->hepatotox > 0.1f && h->organ[ORG_LIVER] > 0.9f && h->stomach_kcal > 50.0f) {
            h->stomach_kcal *= 0.3f;
            h->stomach_water *= 0.3f;
            h->potassium = maxf(1.5f, h->potassium - 0.15f); /* lost in it, and to the kidneys after */
            health_log(h, "Nauseous: you vomit");
        }
        h->organ[ORG_LIVER] = maxf(0.0f, h->organ[ORG_LIVER] - d);
        h->hepatotox -= d;
    }
    if (h->gut_upset > 0.0f) {
        h->water -= 0.08f * gh; /* diarrhoea */
        h->gut_upset = maxf(0.0f, h->gut_upset - gh);
    }
    h->antibiotic = maxf(0.0f, h->antibiotic - gh);
}

/* ------------------------------------------------------ defibrillation */

/* The vest's pads on the chest: the AED analyses at once, or is reset. */
static void defib_attach(health *h, int on)
{
    defib_state *d = &h->defib;
    memset(d, 0, sizeof *d);
    d->pace_rate = PACER_RATE_START;
    if (!on) return;
    d->seen = -1;
    d->since_shock = 1e9f;
    d->phase = DEFIB_ANALYSE; /* an AED analyses as soon as its pads are on */
    d->timer = DEFIB_ANALYSE_S;
}

/* Seconds to put the vest on: about 3, half as long again for a body
 * that has been working hard, whose hands are clumsy and chest heaving. */
static float vest_fit_s(const health *h)
{
    const float work = fclamp((h->power - BMR_W) / (VO2MAX_W * h->base.metab_gain - BMR_W), 0.0f, 1.0f);
    return VEST_FIT_S * (1.0f + 0.5f * work);
}

int health_vest(health *h, int on)
{
    if (!on) {
        h->vest.worn = 0;
        h->vest.fitting = 0.0f;
        defib_attach(h, 0);
        return 1;
    }
    if (h->dead || h->vest.wet) return 0;
    if (h->vest.worn || h->vest.fitting > 0.0f) return 1;
    medbag_take(&h->bag, MB_VEST);
    h->vest.fitting = vest_fit_s(h);
    return 1;
}

int health_heart_stopped(const health *h) { return !h->dead && !health_rhythm_perfusing(h->rhythm); }

/* The vest's pacer, for the heart's timing: a pulse past the threshold
 * fires the ventricles, unless they fibrillate or have stopped answering
 * at all. */
static void pace_input(const health *h, conduction_input *ki)
{
    if (!health_pacing(h)) return;
    ki->pace_rate = h->defib.pace_rate;
    ki->pace_capture = h->rhythm != RHYTHM_VF && h->rhythm != RHYTHM_ASYSTOLE &&
                       h->defib.pace_ma >= health_pace_threshold(h);
}

/* Every pulse jerks the chest wall, captured or not, and hurts. */
static void pace_pulse(health *h)
{
    h->pace_twitch = maxf(h->pace_twitch, pacer_twitch(h->defib.pace_ma));
    h->part[BP_CHEST].pain_spike = maxf(h->part[BP_CHEST].pain_spike, pacer_pain(h->defib.pace_ma));
}

float health_pace_threshold(const health *h)
{
    const pacer_heart p = {h->base.mass, h->ischemia, h->potassium, h->lactate, h->stun, h->scar};
    return pacer_threshold(&p);
}

int health_pacing(const health *h)
{
    const defib_state *d = &h->defib;
    return !h->dead && h->vest.worn && d->phase != DEFIB_OFF && d->knob == DEFIB_KNOB_PACE && d->pace_ma > 0.0f;
}

int health_quick_key(const health *h, int what)
{
    if (!health_can_operate(h)) return 0;
    if (what == TREAT_VEST || what == TREAT_CPR) return health_awake(h); /* off out cold, never back on */
    return health_heart_stopped(h) && health_arrest_control(what) && control_worn(h, what);
}

void health_respawn(health *h, uint32_t seed)
{
    const medbag bag = h->bag;
    health_init_varied(h, seed);
    h->bag = bag;
}

int health_can_operate(const health *h)
{
    return !h->dead && (health_awake(h) || (health_heart_stopped(h) && (h->vest.worn || h->cpr.worn)));
}

/* How far gone the brain is, out cold: 0 as consciousness goes (the
 * oxygen store near 0.35 at rest), 1 with it all but spent at 0.05 or with
 * half the brain dead. */
static float brain_fog(const health *h)
{
    if (h->dead || health_awake(h)) return 0.0f;
    return maxf(ramp(0.35f - h->brain_o2, 0.0f, 0.3f), ramp(1.0f - h->organ[ORG_BRAIN], 0.0f, 0.5f));
}

float health_action_delay(const health *h) { return health_awake(h) ? 0.0f : 0.4f + 2.1f * brain_fog(h); }

float health_panel_drift(const health *h) { return brain_fog(h); }

float health_arrest_alarm(const health *h)
{
    if (!health_heart_stopped(h) || !health_awake(h)) return 0.0f;
    /* Starts at its peak, so the first frame of the arrest already warns. */
    const float beat = 0.5f + 0.5f * cosf(6.2831853f * h->arrest_time);
    return 0.2f + 0.8f * beat * beat;
}

void health_vest_wear(health *h)
{
    if (h->dead) return;
    h->vest.worn = 1;
    h->vest.fitting = 0.0f;
    defib_attach(h, 1);
}

/* Fitting, and the water rule: a vest can't go on or stay on in water. */
static void step_vest(health *h, const health_env *e, float fdt)
{
    h->vest.wet = part_submerged(BP_CHEST, (float)e->submerged) > 0.5f;
    if ((h->vest.worn || h->vest.fitting > 0.0f) && h->vest.wet) {
        if (h->vest.worn) health_log(h, "The vest came off in the water");
        health_vest(h, 0);
        return;
    }
    if (h->vest.queued) {
        h->vest.wait -= fdt;
        if (h->vest.wait <= 0.0f) {
            const int what = h->vest.queued - 1;
            h->vest.queued = 0;
            h->vest.wait = 0.0f;
            char msg[64] = {0};
            /* A pulse back before the hand got there leaves nothing to do:
             * a late shock would land on a beating heart. */
            if (health_heart_stopped(h) && control_worn(h, what) && treat_control(h, what, msg, sizeof msg))
                health_log(h, "%s", msg);
        }
    }
    if (h->vest.fitting <= 0.0f) return;
    if (h->dead || !health_awake(h)) {
        h->vest.fitting = 0.0f; /* hands that go slack drop it */
        return;
    }
    h->vest.fitting -= fdt;
    if (h->vest.fitting <= 0.0f) {
        health_vest_wear(h);
        health_log(h, "Vest on: it shocks by itself if the heart fibrillates");
    }
}

int health_cpr(health *h, int on)
{
    if (!on) {
        memset(&h->cpr, 0, sizeof h->cpr);
        h->cpr.depth = CPR_GUIDE;
        return 1;
    }
    if (h->dead) return 0;
    if (h->cpr.worn || h->cpr.fitting > 0.0f) return 1;
    medbag_take(&h->bag, MB_COMPRESSOR);
    h->cpr.fitting = CPR_FIT_S;
    return 1;
}

void health_cpr_wear(health *h)
{
    if (h->dead) return;
    h->cpr.worn = 1;
    h->cpr.fitting = 0.0f;
}

int health_cpr_run(health *h, int on)
{
    if (!on) {
        h->cpr.running = 0;
        h->cpr.interval = 0.0f;
        return 1;
    }
    if (!h->cpr.worn || h->dead) return 0;
    if (!h->cpr.running) h->cpr.t0 = h->t;
    h->cpr.running = 1;
    return 1;
}

void health_cpr_depth(health *h, int depth)
{
    h->cpr.depth = depth < CPR_SHALLOW ? CPR_SHALLOW : depth > CPR_DEEP ? CPR_DEEP : depth;
}

int health_cpr_pumping(const health *h)
{
    if (h->dead || !h->cpr.worn || !h->cpr.running) return 0;
    const defib_state *d = &h->defib;
    const int hold = h->vest.worn && d->knob == DEFIB_KNOB_AED &&
                     (d->phase == DEFIB_ANALYSE || d->phase == DEFIB_CLEAR);
    return !hold;
}

float health_cpr_depth_cm(int depth)
{
    return 4.0f + (float)(depth < CPR_SHALLOW ? CPR_SHALLOW : depth > CPR_DEEP ? CPR_DEEP : depth);
}

float health_cpr_squeeze(const health *h, double t)
{
    if (!health_cpr_pumping(h)) return 0.0f;
    const double ph = fmod((t - h->cpr.t0) * (double)CPR_RATE, 1.0);
    const float push = ph >= 0.0 && ph < 0.5 ? sinf(3.1415927f * (float)ph / 0.5f) : 0.0f;
    return push * health_cpr_depth_cm(h->cpr.depth) / 6.0f;
}

/* Chance per minute of compressions cracking a rib: about a third of
 * chests after ten minutes at 5 cm, nearly two in three at 6 cm, about
 * 2.5 times the rate per extra cm, since injuries climb steeply past
 * 6 cm (Hellevuo et al. 2013, CREDITS.md). */
float health_cpr_rib_rate(int depth) { return 0.04f * powf(2.5f, health_cpr_depth_cm(depth) - 5.0f); }

/* Strapping on, and what each push does to the chest. */
static void step_cpr(health *h, float fdt)
{
    if (h->cpr.fitting > 0.0f) {
        h->cpr.fitting -= fdt;
        if (!health_awake(h)) {
            h->cpr.fitting = 0.0f; /* hands that go slack drop it */
        } else if (h->cpr.fitting <= 0.0f) {
            health_cpr_wear(h);
            health_log(h, "Compression device on: Z starts it");
        }
    }
    if (!health_cpr_pumping(h)) return;
    h->cpr_since = 0.0f;
    if (frand(h) < health_cpr_rib_rate(h->cpr.depth) / 60.0f * fdt) {
        if (h->part[BP_CHEST].fracture == FX_NONE) {
            break_bone(h, BP_CHEST, 0);
            health_log(h, "Compressions cracked a rib");
        }
        /* A broken rib's end can puncture the lung. */
        if (frand(h) < 0.1f) {
            h->pneumothorax = minf(1.0f, h->pneumothorax + 0.1f + 0.3f * frand(h));
            health_log(h, "Collapsed lung (pneumothorax)");
            ptx_tear(h);
        }
    }
}

/* Re-arrest after the pulse returns: the spell's instability, raised by
 * exertion and by cold (this model's fit). */
float health_rearrest_rate(const health *h, float ex)
{
    return 2e-4f * h->rosc * (1.0f + 4.0f * fclamp(ex, 0.0f, 1.0f)) * (1.0f + 3.0f * ramp(36.5f - h->temp, 0.0f, 2.5f));
}

void health_rosc(health *h) { h->rosc = maxf(h->rosc, fclamp(0.15f + h->arrest_time / 600.0f, 0.0f, 1.0f)); }

int health_memory_gap(const health *h)
{
    if (h->anoxic < 0.05f || h->dead) return 0;
    /* Every 40 s or so a few seconds go missing, more the worse the
     * injury: the gaps fall on the body's own clock. */
    return fmod(h->t, 40.0) < 10.0 * (double)fminf(h->anoxic, 1.0f);
}

float health_reaction_lag(const health *h) { return h->anoxic < 0.02f ? 0.0f : 0.4f * minf(h->anoxic, 1.0f); }

void health_arrest(health *h, int rhythm)
{
    if (h->dead || rhythm < 0 || rhythm >= RHYTHM_COUNT || health_rhythm_perfusing(rhythm)) return;
    stop_heart(h, rhythm, AIRWAY_AIR);
}

/* Chance that a shock of `joules` stops VF or pulseless VT. Energy
 * against termination is fitted to the BIPHASIC trial (Stiell et al.
 * 2007, CREDITS.md): a first shock stops VF 87% of the time at 150 J and
 * 89% at 200 J, almost flat; VF that has already needed a shock is harder
 * (71% at 150 J, 82% on the 200-360 J ladder). The fit is a saturating
 * curve, pmax / (1 + (j50 / J)^n). Odds then scale with:
 * - coarseness: fine VF seldom stops (h->vf_coarse, Young et al. 2004);
 * - the pre-shock pause: each 5 s less hands-off time after compressions
 *   multiplies the odds by 1.86 (Edelson et al. 2006, CREDITS.md), up to
 *   20 s, past which CPR's gain is gone and the coarseness carries it;
 * - potassium out of range and acidosis, which destabilise the membrane
 *   so VF restarts (ERC 2021);
 * - a damaged heart;
 * - a heart colder than about 30 C, which seldom responds until it is
 *   rewarmed (ERC 2021).
 * The modifiers' slopes are this model's fit. */
static float shock_success(const health *h, float joules)
{
    const int later = h->defib.shocks > 0;
    const float j50 = later ? 60.0f : 30.6f, n = later ? 1.345f : 1.77f;
    float p = 0.92f / (1.0f + powf(j50 / maxf(joules, 1.0f), n));
    float odds = p / (1.0f - p);
    if (h->rhythm == RHYTHM_VF) odds *= expf(3.0f * (fclamp(h->vf_coarse, 0.0f, 1.0f) - 1.0f));
    odds *= powf(1.86f, (20.0f - fclamp(h->cpr_since, 0.0f, 20.0f)) / 5.0f);
    const float k = h->potassium;
    odds *= expf(-0.6f * maxf(0.0f, k - 5.5f) - 0.8f * maxf(0.0f, 3.0f - k));
    odds *= expf(-0.12f * maxf(0.0f, h->lactate - 4.0f));
    odds *= 0.25f + 0.75f * fclamp(h->organ[ORG_HEART], 0.0f, 1.0f);
    odds *= 0.05f + 0.95f * ramp(h->temp, 28.0f, 31.0f);
    return fclamp(odds / (1.0f + odds), 0.01f, 0.97f);
}

/* Chance that a shock converts AF, flutter or VT to sinus: half of AF at
 * 150 J, more above (guidelines now start AF at 200 J or more), 70% of VT
 * at 150 J; flutter, one organised circuit, 85% at 50 J. */
static float cardiovert_success(int rhythm, float joules)
{
    const float j = maxf(joules, 1.0f);
    if (rhythm == RHYTHM_FLUTTER || rhythm == RHYTHM_SVT) return 0.95f / (1.0f + (17.0f / j) * (17.0f / j));
    if (rhythm == RHYTHM_AF) return 0.9f / (1.0f + (134.0f / j) * (134.0f / j));
    return 0.95f / (1.0f + (89.6f / j) * (89.6f / j));
}

void health_shock(health *h, float joules)
{
    if (h->dead) return;
    /* Current crowds at the pad edges: the skin under them (two pads, ~6%
     * of the chest) reddens after a few shocks and blisters after many.
     * The heat goes with the energy: about one patient in four or five
     * has a superficial burn after a series of 150-200 J shocks. */
    body_part *chest = &h->part[BP_CHEST];
    chest->burn_area = maxf(chest->burn_area, 0.06f);
    chest->burn_omega = minf(1e6f, chest->burn_omega + (0.12f + 0.12f * frand(h)) * joules / 150.0f);
    burn_degree(h, BP_CHEST);
    chest->pain_spike = PAIN_SCALE; /* every chest muscle jerks */
    /* Each shock stuns the myocardium, more at higher energy (Xie et al.
     * 1997, CREDITS.md), and a little of the damage stays. */
    h->stun = minf(1.0f, h->stun + 0.04f * joules / 200.0f);
    h->scar = minf(1.0f, h->scar + 0.002f * joules / 200.0f);
    if (health_rhythm_shockable(h->rhythm)) {
        float u = frand(h), p = shock_success(h, joules);
        const char *what = h->rhythm == RHYTHM_VF ? "fibrillation" : "tachycardia";
        /* After a few minutes the starved myocardium tends to answer a
         * shock with asystole rather than a beat (Weisfeldt and Becker
         * 2002). */
        float asys = p * 0.6f * ramp(h->arrest_time, 180.0f, 420.0f);
        if (u < p - asys) {
            h->rhythm = RHYTHM_SINUS;
            h->hr = HR_REST; /* the sinus node restarts; the baroreflex takes it from there */
            health_rosc(h);
            health_log(h, "Shock restored a heartbeat (%.0f J)", (double)joules);
        } else if (u < p) {
            h->rhythm = RHYTHM_ASYSTOLE;
            health_log(h, "Shock stopped the %s, but no beat: asystole", what);
        } else {
            health_log(h, "Shock (%.0f J) did not stop the %s", (double)joules, what);
        }
    } else if (health_rhythm_perfusing(h->rhythm)) {
        /* A beating heart gains nothing. On the upstroke of the T wave, where
         * the ventricle is half recovered, a shock can start VF: why
         * cardioversion is synchronised to the R wave. */
        float qt = sqrtf(60.0f / maxf(h->hr, 1.0f)), since = (float)(h->t - h->last_r);
        h->hurt_flash = 1.0f;
        if (since > 0.2f * qt && since < 0.25f * qt && frand(h) < 0.5f) {
            stop_heart(h, RHYTHM_VF, AIRWAY_AIR);
            h->cause = DEATH_CARDIAC;
        } else if (h->rhythm == RHYTHM_VT) {
            /* VT's T waves fill most of the cycle, so an unsynchronised
             * shock lands on one often. */
            float u = frand(h), conv = cardiovert_success(RHYTHM_VT, joules);
            const int on_r = since >= 0.0f && since < 0.05f;
            if (u < conv) set_rhythm(h, RHYTHM_SINUS);
            else if (!on_r && u < conv + 0.15f) {
                stop_heart(h, RHYTHM_VF, AIRWAY_AIR);
                h->cause = DEATH_CARDIAC;
            }
        } else if ((h->rhythm == RHYTHM_AF || h->rhythm == RHYTHM_FLUTTER || h->rhythm == RHYTHM_SVT) &&
                   frand(h) < cardiovert_success(h->rhythm, joules)) {
            set_rhythm(h, RHYTHM_SINUS);
        }
    }
}

/* A shock from the device: through the pads, counted, and the charge
 * spent. */
static void defib_fire(health *h)
{
    defib_state *d = &h->defib;
    health_shock(h, d->joules);
    d->shocks++;
    d->since_shock = 0.0f;
    d->joules = 0.0f;
}

/* A manual defibrillator's energy steps. */
static const float DIAL_J[] = {50.0f, 70.0f, 100.0f, 150.0f, 200.0f, 300.0f, 360.0f};
enum { DIAL_N = (int)(sizeof DIAL_J / sizeof DIAL_J[0]), DIAL_FIRST = 3, DIAL_PACE = DIAL_FIRST + DIAL_N };
_Static_assert(DIAL_PACE == DEFIB_POSITIONS - 1, "the knob reads OFF, MON, AED, then the energies, then PACE");

int health_defib_position(const health *h)
{
    const defib_state *d = &h->defib;
    if (d->knob == DEFIB_KNOB_OFF) return 0;
    if (d->knob == DEFIB_KNOB_MONITOR) return 1;
    if (d->knob == DEFIB_KNOB_AED) return 2;
    if (d->knob == DEFIB_KNOB_PACE) return DIAL_PACE;
    const float j = health_defib_step(d->dial, 0);
    for (int i = 0; i < DIAL_N; i++)
        if (DIAL_J[i] == j) return DIAL_FIRST + i;
    return DIAL_FIRST;
}

void health_defib_turn(health *h, int position)
{
    if (position < 0) position = 0;
    if (position >= DEFIB_POSITIONS) position = DEFIB_POSITIONS - 1;
    static const int KNOB[DIAL_FIRST] = {DEFIB_KNOB_OFF, DEFIB_KNOB_MONITOR, DEFIB_KNOB_AED};
    if (position < DIAL_FIRST) health_defib_knob(h, KNOB[position], h->defib.dial);
    else if (position == DIAL_PACE) health_defib_knob(h, DEFIB_KNOB_PACE, h->defib.dial);
    else health_defib_knob(h, DEFIB_KNOB_MANUAL, DIAL_J[position - DIAL_FIRST]);
}

const char *health_defib_position_name(int position)
{
    static const char *const NAMES[DEFIB_POSITIONS] = {"OFF", "MON", "AED", "50",  "70",  "100",
                                                       "150", "200", "300", "360", "PACE"};
    return position >= 0 && position < DEFIB_POSITIONS ? NAMES[position] : "";
}

float health_defib_step(float joules, int dir)
{
    int best = 0;
    for (int i = 1; i < DIAL_N; i++)
        if (fabsf(DIAL_J[i] - joules) < fabsf(DIAL_J[best] - joules)) best = i;
    if (dir > 0 && best < DIAL_N - 1) best++;
    else if (dir < 0 && best > 0) best--;
    return DIAL_J[best];
}

void health_defib_knob(health *h, int knob, float joules)
{
    defib_state *d = &h->defib;
    d->knob = knob >= DEFIB_KNOB_AED && knob <= DEFIB_KNOB_PACE ? knob : DEFIB_KNOB_AED;
    d->dial = health_defib_step(joules, 0);
    if (d->phase == DEFIB_OFF) return;
    /* Turning the knob dumps the charge, as on a real device. */
    d->joules = 0.0f;
    d->seen = -1;
    d->advice = 0;
    d->phase = d->knob == DEFIB_KNOB_AED ? DEFIB_ANALYSE : DEFIB_MONITOR;
    d->timer = d->knob == DEFIB_KNOB_AED ? DEFIB_ANALYSE_S : 0.0f;
}

void health_defib_sync(health *h, int on) { h->defib.sync = on != 0; }

int health_defib_charge(health *h)
{
    defib_state *d = &h->defib;
    if (d->phase == DEFIB_OFF || d->knob != DEFIB_KNOB_MANUAL) return 0;
    if (d->phase == DEFIB_MONITOR) {
        d->phase = DEFIB_CHARGE;
        d->dial = health_defib_step(d->dial, 0);
        d->joules = 0.0f;
        d->timer = DEFIB_MANUAL_S * d->dial / 200.0f;
    }
    return 1;
}

int health_defib_disarm(health *h)
{
    defib_state *d = &h->defib;
    if (d->knob != DEFIB_KNOB_MANUAL || (d->phase != DEFIB_CHARGE && d->phase != DEFIB_READY && d->phase != DEFIB_SYNC))
        return 0;
    d->joules = 0.0f;
    d->phase = DEFIB_MONITOR;
    return 1;
}

int health_defib_shock(health *h)
{
    defib_state *d = &h->defib;
    if (d->phase != DEFIB_READY) return 0;
    if (d->sync) {
        d->phase = DEFIB_SYNC;
        d->timer = DEFIB_SYNC_S;
    } else {
        defib_fire(h);
        d->phase = DEFIB_MONITOR;
    }
    return 1;
}

/* The manual and monitor settings: the device charges and shocks only
 * when told, and a synchronised shock goes on the first R wave it sees.
 * VF and asystole have none it can find. */
static void step_defib_manual(health *h, float fdt)
{
    defib_state *d = &h->defib;
    if (d->phase == DEFIB_CHARGE) {
        const float full = DEFIB_MANUAL_S * d->dial / 200.0f;
        d->joules = d->dial * fclamp(1.0f - d->timer / full, 0.0f, 1.0f);
        if (d->timer <= 0.0f) {
            d->joules = d->dial;
            d->phase = DEFIB_READY;
            d->timer = DEFIB_HOLD_S;
        }
    } else if (d->phase == DEFIB_READY) {
        if (d->timer <= 0.0f) {
            d->joules = 0.0f;
            d->phase = DEFIB_MONITOR;
            health_log(h, "Defibrillator: unused charge dumped");
        }
    } else if (d->phase == DEFIB_SYNC) {
        const double since = h->t - h->last_r;
        const int has_r = h->rhythm != RHYTHM_VF && h->rhythm != RHYTHM_ASYSTOLE;
        if (has_r && since >= 0.0 && since < 2.0 * (double)fdt + 1e-4) {
            defib_fire(h);
            d->phase = DEFIB_MONITOR;
        } else if (d->timer <= 0.0f) {
            d->phase = DEFIB_READY;
            d->timer = DEFIB_HOLD_S;
        }
    }
}

/* The defibrillator on the physics clock. Nobody else is there to press a
 * button, so it works like a fully automatic AED: it watches the rhythm
 * through the pads, analyses a pulseless one, charges for VF and shocks
 * after a countdown, then analyses again. It disarms if the rhythm stops
 * being shockable. Hydrogel pads let go of wet skin, and no AED may shock
 * in water. */
static void step_defib(health *h, float fdt)
{
    defib_state *d = &h->defib;
    if (d->phase == DEFIB_OFF) return;
    int shockable = health_rhythm_shockable(h->rhythm);
    d->since_shock += fdt;
    d->timer -= fdt;
    if (d->knob != DEFIB_KNOB_AED) {
        step_defib_manual(h, fdt);
        return;
    }
    const float dose = d->shocks > 0 ? DEFIB_J_NEXT : DEFIB_J;
    if (!h->cpr.running) h->cpr.interval = 0.0f;
    if (d->phase == DEFIB_MONITOR && h->cpr.interval > 0.0f) {
        /* Two minutes of compressions between analyses, as a rescuer
         * would give them; a pulse ends them early. */
        h->cpr.interval -= fdt;
        if (!health_heart_stopped(h)) h->cpr.interval = 0.0f;
        else if (h->cpr.interval <= 0.0f) {
            h->cpr.interval = 0.0f;
            d->phase = DEFIB_ANALYSE;
            d->timer = DEFIB_ANALYSE_S;
        }
    } else if (d->phase == DEFIB_MONITOR) {
        if (h->rhythm != RHYTHM_SINUS && h->rhythm != d->seen) {
            d->phase = DEFIB_ANALYSE;
            d->timer = DEFIB_ANALYSE_S;
        }
    } else if (d->phase == DEFIB_ANALYSE) {
        if (d->timer > 0.0f) return;
        d->seen = h->rhythm;
        d->advice = shockable;
        d->phase = shockable ? DEFIB_CHARGE : DEFIB_MONITOR;
        d->timer = DEFIB_CHARGE_S;
        if (!shockable && health_heart_stopped(h) && h->cpr.running) h->cpr.interval = CPR_INTERVAL_S;
    } else if (!shockable) {
        d->phase = DEFIB_MONITOR;
        d->seen = h->rhythm;
        d->advice = 0;
        d->joules = 0.0f;
    } else if (d->phase == DEFIB_CHARGE) {
        d->joules = dose * fclamp(1.0f - d->timer / DEFIB_CHARGE_S, 0.0f, 1.0f);
        if (d->timer <= 0.0f) {
            d->phase = DEFIB_CLEAR;
            d->timer = DEFIB_CLEAR_S;
        }
    } else if (d->timer <= 0.0f) {
        defib_fire(h);
        d->phase = DEFIB_ANALYSE;
        d->timer = DEFIB_ANALYSE_S;
        if (h->cpr.running) {
            d->phase = DEFIB_MONITOR;
            d->seen = h->rhythm;
            h->cpr.interval = CPR_INTERVAL_S;
        }
    }
}

/* The strain dose: how long the heart has worked against a pressure out
 * of range, in crisis-minutes. A mean pressure well above what exercise
 * explains loads the left ventricle (a mean of 160 mmHg adds about one a
 * minute); a diastolic below ~45 mmHg drops the coronaries under their
 * autoregulation range; a ventricle an arrhythmia drives past 130 bpm,
 * or adrenaline past its sinus node's own top rate, never rests. Exercise, with its high systolic, adds nothing. Once all
 * is back in range it wears off over about ten minutes, and a stroke of
 * bad luck aside the heart recovers. */
static void step_strain(health *h, float ex, float fdt)
{
    /* The pressure rises with the will to move, before oxygen uptake
     * catches up, and stays up for minutes after effort while the muscles'
     * metabolites wash out; that is normal too. */
    ex = maxf(ex, maxf(h->ans.command, h->ans.metab));
    float over = fclamp((h->map - h->base.map_set - 30.0f * ex - 20.0f) / 40.0f, 0.0f, 2.0f);
    float under = fclamp((45.0f - h->dbp) / 20.0f, 0.0f, 2.0f);
    float fast = h->rhythm != RHYTHM_SINUS ? fclamp((h->hr - 130.0f) / 60.0f, 0.0f, 1.5f)
                                           : fclamp((h->hr - h->base.hr_max) / (0.1f * h->base.hr_max), 0.0f, 1.5f);
    float load = over + under + fast;
    if (load > 0.0f) h->strain = minf(h->strain + load * fdt / 60.0f, 30.0f);
    else if (h->strain > 0.0f) h->strain *= expf(-fdt / 450.0f);
    /* Hypertensive intracerebral haemorrhage: above a mean pressure of
     * ~140-150 the brain's arterioles can no longer hold back the pressure
     * (the upper limit of autoregulation), and its small arteries give way,
     * more likely the longer the crisis has gone on. */
    float stroke = 3e-4f * ramp(h->map, 140.0f, 190.0f) * minf(h->strain, 10.0f);
    if (stroke > 0.0f && frand(h) < stroke * fdt) {
        h->ich_rate += 1.0f + 3.0f * frand(h);
        health_log(h, "Stroke: bleeding in the brain");
    }
}

/* The AV node's conduction time (auto_av_delay) over which a vagal surge
 * breaks SVT's circuit, and the hazard per second above it. Set so that
 * 15 s of bearing down and letting go breaks about one episode in six,
 * as the standard Valsalva manoeuvre did in the REVERT trial (Appelboam
 * et al. 2015, CREDITS.md); the dive reflex, held, breaks most. */
#define SVT_VAGAL_LO 0.175f
#define SVT_VAGAL_HI 0.181f
#define SVT_VAGAL_BREAK 0.09f

/* Arrhythmias of a heart that still beats. Irritability (the strain
 * dose, ischaemia, catecholamines, potassium) raises the hazard of each
 * rhythm starting; they stop again once the cause has gone. One random
 * number a step, and only while some hazard is above zero, so a healthy
 * heart replays exactly as before any of this existed. */
static void step_arrhythmia(health *h, int airway, float fdt, float beta)
{
    float irr = 1.0f * maxf(0.0f, h->strain - 2.0f) + maxf(0.0f, h->ischemia - 1.0f) +
                beta * beta * (0.5f + 0.1f * h->strain) + 0.5f * maxf(0.0f, h->potassium - 6.0f);
    /* Ischaemia of the AV node, hyperkalaemia and deep cold block conduction. */
    float block = 2e-4f * maxf(0.0f, h->ischemia - 1.0f) + 1e-3f * maxf(0.0f, h->potassium - 7.0f) +
                  (h->temp < 30.0f ? 3e-4f : 0.0f);
    /* The RCA feeds the AV node in most hearts: a bottom-wall attack
     * often blocks it for its first hours. */
    if (mi_shut(h)) block += infarct_block_rate(h->mi_artery, h->mi_min);
    float to_af = 0.0f, to_vt = 0.0f, to_vf = 0.0f, to_block = 0.0f, to_sinus = 0.0f, to_stop = 0.0f;
    float to_avb1 = 0.0f, to_wenck = 0.0f, to_mobitz = 0.0f, to_flutter = 0.0f, to_svt = 0.0f;
    /* An accessory pathway passes fast atrial rhythms nearly unfiltered:
     * past ~180 a minute the ventricles may fibrillate (the reason WPW can
     * kill), and its own re-entry makes AF likelier to start. */
    const int pathway = h->base.accessory;
    const float through_pathway = pathway ? 1e-2f * ramp(h->hr, 180.0f, 240.0f) : 0.0f;
    int relax = RHYTHM_SINUS; /* where a block eases to once its cause has gone */
    switch (h->rhythm) {
    case RHYTHM_SINUS:
    case RHYTHM_AVB1:
        /* Stretched, irritable atria fibrillate first; cold below ~32 C
         * brings AF on by itself. */
        to_af = (pathway ? 4e-4f : 2e-4f) * irr + (h->temp < 32.0f ? 3e-4f : 0.0f);
        to_flutter = 5e-5f * irr;
        /* Re-entry needs a circuit: two ways into the node, or a pathway
         * beside it. An early beat or a burst of adrenaline sets it going. */
        if (h->base.dual_node || pathway) to_svt = 2e-5f + 2e-4f * irr + 3e-4f * beta * beta;
        to_vt = 5e-5f * irr;
        to_vf = 1e-5f * irr;
        /* A block mostly deepens a grade at a time, but hyperkalaemia or a
         * large infarct can block the node at once. */
        if (h->rhythm == RHYTHM_SINUS) {
            to_avb1 = 2.0f * block;
            to_block = 0.5f * block;
        } else {
            to_wenck = 1.5f * block;
            to_mobitz = 0.5f * block;
            to_block = 0.5f * block;
            to_sinus = block <= 0.0f ? 1.0f / 900.0f : 0.0f;
        }
        break;
    case RHYTHM_FLUTTER:
        /* Flutter outlasts a paroxysm of AF, and often breaks down into it. */
        to_af = 1.0f / 900.0f;
        to_vt = 5e-5f * irr;
        to_vf = 1e-5f * irr + through_pathway;
        to_sinus = irr < 0.3f && h->temp > 34.0f ? 1.0f / 600.0f : 0.0f;
        break;
    case RHYTHM_SVT:
        /* The circuit runs through the AV node, so whatever blocks the node
         * for a beat breaks it: a surge of vagal tone (bearing down and
         * letting go, the face in cold water). Otherwise it lasts minutes to
         * hours and stops as suddenly as it began. */
        to_vt = 5e-5f * irr;
        to_vf = 1e-5f * irr;
        to_sinus = 1.0f / 1800.0f + SVT_VAGAL_BREAK * ramp(auto_av_delay(&h->ans), SVT_VAGAL_LO, SVT_VAGAL_HI);
        break;
    case RHYTHM_WENCK:
        /* A nodal block: it goes on to complete block only while the cause
         * lasts, and eases back over minutes once it clears. */
        to_block = block;
        to_sinus = block <= 0.0f ? 1.0f / 600.0f : 0.0f;
        relax = RHYTHM_AVB1;
        break;
    case RHYTHM_MOBITZ2:
        /* Below the node, the dangerous one: it goes on to complete block
         * unpredictably, cause or not, and seldom eases. */
        to_block = 3.0f * block + 2e-4f;
        to_sinus = block <= 0.0f ? 1.0f / 1800.0f : 0.0f;
        relax = RHYTHM_AVB1;
        break;
    case RHYTHM_AF:
        to_vt = 5e-5f * irr;
        to_vf = 1e-5f * irr + through_pathway;
        /* Paroxysmal AF mostly converts by itself once the trigger is gone. */
        to_sinus = irr < 0.3f && h->temp > 34.0f ? 1.0f / 240.0f : 0.0f;
        break;
    case RHYTHM_VT:
        /* VT too weak to feel at the wrist is pulseless VT: an arrest. */
        if (h->co < 1.5f) {
            stop_heart(h, RHYTHM_PVT, airway);
            return;
        }
        /* Sustained VT degenerates into VF, sooner in an ischaemic heart;
         * VT whose trigger has gone often stops by itself. */
        to_vf = 0.002f + 0.01f * maxf(0.0f, h->ischemia - 1.0f) + 5e-4f * irr;
        to_sinus = irr < 1.0f ? 0.01f : 0.002f;
        break;
    case RHYTHM_AVB3:
        /* The escape focus can fail (a Stokes-Adams attack); a block from a
         * transient cause lifts when the cause clears. */
        to_stop = 5e-4f + 1e-3f * maxf(0.0f, h->ischemia - 1.0f);
        to_sinus = block <= 0.0f && h->strain < 3.0f ? 1.0f / 200.0f : 0.0f;
        break;
    default: return;
    }
    const float hazard[11] = {to_af,   to_vt,    to_vf,     to_block,   to_stop, to_sinus,
                              to_avb1, to_wenck, to_mobitz, to_flutter, to_svt};
    const int next[11] = {RHYTHM_AF,   RHYTHM_VT,    RHYTHM_VF,      RHYTHM_AVB3,    RHYTHM_ASYSTOLE, relax,
                          RHYTHM_AVB1, RHYTHM_WENCK, RHYTHM_MOBITZ2, RHYTHM_FLUTTER, RHYTHM_SVT};
    float sum = 0.0f;
    for (int i = 0; i < 11; i++) sum += hazard[i];
    if (sum <= 0.0f) return;
    float u = frand(h), acc = 0.0f;
    for (int i = 0; i < 11; i++) {
        acc += hazard[i] * fdt;
        if (u >= acc) continue;
        if (health_rhythm_perfusing(next[i])) set_rhythm(h, next[i]);
        else stop_heart(h, next[i], airway);
        return;
    }
}

/* Circulating adrenaline: released while a surge lasts, cleared in
 * minutes by neuronal uptake and COMT/MAO. */
static void step_catechol(health *h, double dt)
{
    if (h->surge > 0.0f) {
        h->surge = maxf(0.0f, h->surge - (float)dt);
        h->catechol += (h->surge_ng > 0.0f ? h->surge_ng : SURGE_NG_S) * (float)dt;
    }
    h->catechol += FEAR_NG_S * h->fear * (float)dt;
    /* Heavy sympathetic traffic also drives the adrenal medulla: hard
     * exercise and shock raise plasma adrenaline to 1-2 ng/mL. */
    h->catechol += 0.06f * maxf(0.0f, h->symp - 0.42f) * (float)dt;
    h->catechol *= (float)exp(-dt * 0.6931472 / (double)ADR_HALF_S);
    /* A rush is paid for afterwards: the longer it ran high, the longer the
     * shaky, tired spell once it wears off. */
    float beta = catechol_beta(h);
    if (beta > 0.4f) h->crash = minf(1.0f, h->crash + (float)dt / 90.0f);
    else if (beta < 0.15f) h->crash = maxf(0.0f, h->crash - (float)dt / 240.0f);
}

/* Absorption and clearance of morphine and alcohol, on the survival clock
 * like the painkiller, and the vomiting they bring on: in someone out
 * cold, what comes up can go down into the lungs. */
static void step_drugs(health *h, float fdt, float gh, int awake, int lying)
{
    float a = h->opioid_gut * (1.0f - expf(-gh / OPI_ABS_H));
    h->opioid_gut -= a;
    /* The liver turns morphine into a metabolite that is stronger than
     * the drug and is cleared by the kidneys rather than the liver, so a
     * body whose kidneys have failed goes on being dosed by its own last
     * dose: the ordinary way a careful amount becomes an overdose. */
    float half = OPI_HALF_H / maxf(h->organ[ORG_LIVER], 0.2f);
    half *= 0.5f + 0.5f / maxf(h->organ[ORG_KIDNEYS], 0.15f);
    h->opioid = (h->opioid + a) * expf(-gh * 0.6931472f / half);
    h->naloxone = maxf(0.0f, h->naloxone - gh);
    /* Food in the stomach slows alcohol on its way to the gut. */
    float tau = h->stomach_kcal > 200.0f ? 1.0f : 0.5f;
    float e = h->alcohol_gut * (1.0f - expf(-gh / tau));
    h->alcohol_gut -= e;
    h->bac += e / WIDMARK;
    h->water -= 0.01f * e; /* alcohol holds back ADH: ~10 mL more urine a gram */
    h->drink_load = (h->drink_load + e) * expf(-gh / 48.0f);
    h->bac = maxf(0.0f, h->bac - ALC_ELIM * gh * maxf(h->organ[ORG_LIVER], 0.2f));
    if (h->opioid < 1e-3f && h->opioid_gut < 1e-3f) h->opioid = h->opioid_gut = 0.0f;

    float p = 0.05f * ramp(h->bac, 1.8f, 3.0f) + 0.01f * ramp(opioid_free(h), 15.0f, 40.0f);
    int full = h->stomach_kcal > 20.0f || h->stomach_water > 0.1f || h->alcohol_gut > 1.0f;
    if (p <= 0.0f || !full || frand(h) >= p * fdt) return;
    h->stomach_kcal *= 0.3f;
    h->stomach_water *= 0.3f;
    h->alcohol_gut *= 0.3f;
    h->potassium = maxf(1.5f, h->potassium - 0.15f);
    if (awake) {
        health_log(h, "You vomit");
        return;
    }
    /* On a side or face down it runs out of the mouth. */
    if (lying == HEALTH_LIE_SIDE || lying == HEALTH_LIE_FRONT) {
        health_log(h, "Vomited while unconscious");
        return;
    }
    h->lung_water += 0.12f;
    h->organ[ORG_LUNGS] = maxf(0.0f, h->organ[ORG_LUNGS] - 0.08f);
    health_log(h, "Vomited while unconscious and breathed it in");
}

/* Tension pneumothorax: each breath draws air through the flap into the
 * chest and none goes back. The lung goes down first, until half of
 * what the lungs do is lost; after that the trapped air builds pressure
 * around the heart, about 1 mmHg per minute of breathing at 15 a
 * minute, faster the harder the body breathes, so the shock and the
 * arrest it ends in come over a quarter of an hour. A needle's vent
 * lets it out within seconds. */
#define PTX_FULL 0.5f
#define PTX_MAX_MMHG 40.0f
static void step_tension(health *h, float fdt)
{
    if (h->ptx_valve == PTX_VENTED) h->ptx_tension *= expf(-fdt / 3.0f);
    if (h->ptx_valve != PTX_VALVE || !h->breathing) return;
    const float breaths = h->rr / 15.0f * fdt / 60.0f; /* resting minutes' worth of breathing */
    if (h->pneumothorax < PTX_FULL) h->pneumothorax = minf(PTX_FULL, h->pneumothorax + 0.06f * breaths);
    else h->ptx_tension = minf(PTX_MAX_MMHG, h->ptx_tension + 1.0f * breaths);
}

/* Tamponade: a hole in the heart's wall bleeds into the pericardial sac
 * (circulation.c moves the blood), and the sac's stiff wall turns a few
 * hundred mL into pressure the heart can't fill against. A small hole
 * clots over a quarter of an hour or so, faster while the sac's
 * pressure holds it shut; the sac takes the blood back over days. */
/* A coronary artery shut by a clot (infarct.c): the muscle it feeds
 * stops squeezing at once and starts dying after twenty minutes, from
 * the inside out, until the artery opens again; what has died never
 * squeezes again. It is kept apart from `scar`, whose VF hazard is sized
 * for the patchy scar an arrest leaves, not a healed wall.
 * Without a hospital nothing opens it but the body's own clot-dissolving
 * system: about one artery in eight is open again at four hours and a
 * third by a day (DeWood et al. 1980, CREDITS.md). The opened territory
 * is stunned and recovers over hours. */
/* A leg's deep veins clot where blood stands still, the wall is injured
 * or the blood is thick (Virchow's triad): a broken leg, days without
 * walking, dehydration. A clot grows while the cause lasts and pieces
 * break off and lodge in the lungs, more often as the calf's muscles
 * squeeze it; the body dissolves both over days (vte.h has the rates). */
/* On foot and moving: the calves' muscle pump is working. */
static int walking(const health_env *e, int awake, int lying)
{
    return awake && !lying && e->on_ground && e->speed > 0.5;
}

static void step_vte(health *h, float gh, float dehyd, int walking)
{
    h->still_h = walking ? maxf(0.0f, h->still_h - 4.0f * gh) : h->still_h + gh;
    int broken = 0;
    for (int leg = BP_LLEG; leg <= BP_RLEG; leg++)
        if (h->part[leg].fracture != FX_NONE && h->part[leg].fracture_heal < 1.0f) broken = leg;
    const float cause = vte_cause(broken, h->still_h, dehyd);
    if (h->dvt <= 0.0f) {
        if (onset_due(h, &h->vte_risk, &h->vte_due, vte_onset_rate(cause, h->base.clot_gain) * gh)) {
            h->dvt = 0.05f;
            h->dvt_leg = broken ? broken : (frand(h) < 0.5f ? BP_LLEG : BP_RLEG);
        }
    } else if (cause > 0.0f) h->dvt = minf(1.0f, h->dvt + vte_grow_rate(h->dvt, cause) * gh);
    else h->dvt *= expf(-gh / VTE_DVT_CLEAR_H);
    if (h->dvt > 0.0f && frand(h) < vte_throw_rate(h->dvt, walking) * gh) {
        const float piece = h->dvt * vte_piece(frand(h));
        h->dvt -= piece;
        h->pe = minf(0.95f, h->pe + VTE_LUNG_SHARE * piece);
        if (piece > 0.1f) health_log(h, "Sudden breathlessness and a sharp pain in the chest");
    }
    if (h->dvt < 0.01f) h->dvt = 0.0f;
    h->pe *= expf(-gh / VTE_PE_CLEAR_H);
    if (h->pe < 0.005f) h->pe = 0.0f;
}

/* The right ventricle is thin and built for a low-pressure circuit: made
 * to push against much more than a mean of 40 mmHg all at once (a big
 * clot in the lungs) it stretches, its own blood supply falls behind,
 * and it weakens, which starves it more as the pressure that feeds it
 * falls (McIntyre and Sasahara 1971, CREDITS.md). */
static void step_rv(health *h, float fdt)
{
    h->pa_peak = maxf(h->cv.p[CC_PA], h->pa_peak - 5.0f * fdt);
    const float load = ramp(h->pa_peak, 30.0f, 48.0f) * (1.0f + ramp(70.0f - h->dbp, 0.0f, 30.0f));
    const float tau = load > h->rv_isch ? 90.0f : 600.0f;
    h->rv_isch = fclamp(h->rv_isch + (minf(load, 1.0f) - h->rv_isch) * minf(1.0f, fdt / tau), 0.0f, 1.0f);
}

/* The lining tears and blood splits the wall along the aorta. Type A can
 * shut the right coronary artery as it starts; either type's flap can
 * narrow an arm's artery. */
static void aorta_tear(health *h, int type)
{
    if (h->dead || h->ad_type != AD_NONE) return;
    h->ad_type = type;
    h->ad_min = 0.0f;
    h->ad_extent = 0.3f;
    h->ad_burst = 0;
    h->ad_arm = 0;
    if (frand(h) < (type == AD_TYPE_A ? 0.4f : 0.15f))
        h->ad_arm = type == AD_TYPE_B || frand(h) < 0.5f ? BP_LARM : BP_RARM;
    health_log(h, "A tearing pain rips through the chest into the back");
    if (type == AD_TYPE_A && frand(h) < 0.1f) health_heart_attack(h, MI_RCA);
    /* A type A tear that reaches the root unhinges the aortic valve's
     * cusps in about half (Hagan et al. 2000, CREDITS.md). */
    if (type == AD_TYPE_A && frand(h) < 0.5f) h->valve[CV_AR] = maxf(h->valve[CV_AR], 0.5f);
}

/* A burst type A floods the sac around the heart (tamponade) or the
 * chest; a type B the left chest. */
void health_aorta_burst(health *h)
{
    if (h->ad_type == AD_NONE || h->ad_burst) return;
    h->ad_burst = 1;
    if (h->ad_type == AD_TYPE_A && frand(h) < 0.7f) {
        h->peri_leak = 1.0f; /* the sac's leak at its fullest: aortic blood floods it */
        health_log(h, "The torn aorta bursts into the sac around the heart");
    } else {
        h->part[BP_CHEST].internal += 1500.0f;
        health_log(h, "The torn aorta bursts into the chest");
    }
}

static void step_aorta(health *h, float fdt)
{
    if (h->ad_type == AD_NONE) {
        if (onset_due(h, &h->ad_risk, &h->ad_due, aorta_tear_rate(h->sbp) * fdt))
            aorta_tear(h, frand(h) < AORTA_SHARE_A ? AD_TYPE_A : AD_TYPE_B);
        return;
    }
    h->ad_min += fdt / 60.0f;
    h->ad_extent = minf(1.0f, h->ad_extent + (1.0f - h->ad_extent) * aorta_spread_rate(h->sbp) * fdt);
    if (!h->ad_burst && frand(h) < aorta_burst_rate(h->ad_type, h->sbp, h->ad_min) * fdt) health_aorta_burst(h);
}

/* The false channel squeezes the true one where branches leave it: a
 * type B starves the kidneys and the gut, a type A can starve the brain. */
static void aorta_beds(const health *h, circ_input *ci)
{
    const float x = h->ad_extent;
    if (h->ad_type == AD_TYPE_B) {
        ci->r_bed[CB_RENAL] *= 1.0f + 1.5f * x;
        ci->r_bed[CB_SPLANCH] *= 1.0f + 0.8f * x;
    } else if (h->ad_type == AD_TYPE_A) ci->r_bed[CB_BRAIN] *= 1.0f + 0.3f * x;
}

void health_arm_bp(const health *h, int arm, float *sys, float *dia)
{
    const float f = arm == h->ad_arm && h->ad_type != AD_NONE ? aorta_arm_factor(h->ad_extent) : 1.0f;
    *sys = h->sbp * f;
    *dia = h->dbp * (0.5f + 0.5f * f);
}

/* Low potassium and low magnesium slow the currents that end the action
 * potential, so it, and the QT, lengthen (for potassium, Yang and Roden 1996,
 * CREDITS.md; the sizes are tuned). */
static float qt_stretch(const health *h)
{
    return 1.0f + 0.35f * ramp(h->potassium, 3.5f, 2.3f) + 0.15f * ramp(h->magnesium, 0.7f, 0.35f);
}

float health_shivering(const health *h) { return h->dead ? 0.0f : ramp(h->shiver, 40.0f, 300.0f); }

float health_qtc(const health *h)
{
    const float rr = 60.0f / maxf(h->hr, 30.0f);
    return (h->cond.apd + 0.08f) / sqrtf(rr); /* Bazett */
}

/* Neurogenic shock is the acute loss of sympathetic tone after a high
 * lesion. The isolated cord slowly regains some resting tone, but the
 * supraspinal control does not return: a quarter of the loss stays as
 * the chronic orthostatic intolerance of a high injury (Krassioukov &
 * Claydon 2006, CREDITS.md). The e-folding is six game hours, so the
 * first hours are the dangerous ones. */
#define SPINE_SHOCK_TAU 6.0f
static void step_spine(health *h, float gh)
{
    if (h->spine_level == SPINE_NONE || h->spine_shock <= 0.0f) return;
    const float floor = h->spine_level <= SPINE_T6 ? 0.25f : 0.0f;
    h->spine_shock = floor + (h->spine_shock - floor) * expf(-gh / SPINE_SHOCK_TAU);
    if (h->spine_shock < 0.01f) h->spine_shock = 0.0f;
}

/* Diarrhoea, vomiting (above) and drink waste potassium and magnesium;
 * meals bring them back, and the kidneys clear an injection's extra. */
static void step_salts(health *h, float gh)
{
    if (h->gut_upset > 0.0f) {
        h->potassium -= 0.05f * gh;
        h->magnesium -= 0.008f * gh;
    }
    h->magnesium -= 0.004f * h->bac * gh;
    const float fed = h->stomach_kcal > 10.0f ? 0.1f : 0.005f;
    if (h->potassium < 4.2f) h->potassium += (4.2f - h->potassium) * minf(1.0f, fed * gh);
    if (h->magnesium < MG_NORMAL) h->magnesium += (MG_NORMAL - h->magnesium) * minf(1.0f, 0.5f * fed * gh);
    else h->magnesium -= (h->magnesium - MG_NORMAL) * minf(1.0f, 0.15f * gh);
    h->potassium = maxf(1.5f, h->potassium);
    h->magnesium = maxf(0.2f, h->magnesium);
    h->mg_given = maxf(0.0f, h->mg_given - gh);
}

/* A QT past half a second lets an after-depolarisation fire during the
 * long repolarisation: torsades de pointes, a fast polymorphic VT whose
 * axis twists. It often stops by itself within seconds (a faint) or
 * decays into VF; magnesium stops it and keeps it away. */
static void step_tdp(health *h, float fdt, int airway)
{
    if (h->tdp && h->rhythm != RHYTHM_PVT) h->tdp = 0;
    const float mg = h->mg_given > 0.0f ? 1.0f : 0.0f;
    if (h->tdp) {
        const float u = frand(h);
        if (u < fdt * (1.0f + 4.0f * mg) / 12.0f) {
            h->tdp = 0;
            h->rhythm = RHYTHM_SINUS;
            h->hr = HR_REST;
            health_rosc(h);
            health_log(h, "The twisting rhythm stopped by itself");
        } else if (u > 1.0f - fdt / 90.0f) {
            h->tdp = 0;
            h->rhythm = RHYTHM_VF;
            h->vf_coarse = 1.0f;
            health_log(h, "Torsades decayed into fibrillation");
        }
        return;
    }
    if (h->dead || !health_rhythm_perfusing(h->rhythm)) return;
    const float r = ramp(health_qtc(h), 0.5f, 0.65f);
    if (onset_due(h, &h->tdp_risk, &h->tdp_due, 0.004f * r * r * (1.0f - 0.9f * mg) * fdt)) {
        stop_heart(h, RHYTHM_PVT, airway);
        h->tdp = 1;
        health_log(h, "Torsades de pointes: the heart twists into a racing, pulseless rhythm");
    }
}

static void step_infarct(health *h, float fdt)
{
    if (h->mi_artery == MI_NONE) return;
    const float share = infarct_share(h->mi_artery);
    h->mi_min += fdt / 60.0f;
    if (h->mi_open) {
        h->mi_open_min += fdt / 60.0f;
    } else {
        h->mi_dead = maxf(h->mi_dead, infarct_necrosis(h->mi_min));
        /* The mitral valve's posterior papillary muscle hangs from the
         * right or circumflex artery's wall: dead, it lets the valve leak. */
        if (h->mi_artery != MI_LAD) h->valve[CV_MR] = maxf(h->valve[CV_MR], 0.6f * ramp(h->mi_dead, 0.3f, 1.0f));
        if (frand(h) < fdt * infarct_reopen_rate()) {
            h->mi_open = 1;
            h->stun = maxf(h->stun, 0.8f * share * (1.0f - h->mi_dead));
            health_log(h, "The blocked artery has opened again");
        }
    }
}

int health_ecg12(const health *h, ecg12_beat *out)
{
    memset(out, 0, sizeof *out);
    const int r = h->rhythm;
    if (h->dead || r == RHYTHM_VF || r == RHYTHM_ASYSTOLE) return 0;
    health_st_leads(h, out->st);
    out->qt = fclamp(h->cond.apd + 0.08f, 0.25f, 0.65f);
    out->qtc = health_qtc(h);
    out->wide = r == RHYTHM_VT || r == RHYTHM_PVT || r == RHYTHM_AVB3 || r == RHYTHM_MOBITZ2 || h->cond.last_ectopic ||
                h->cond.paced;
    out->no_p = r == RHYTHM_AF || r == RHYTHM_FLUTTER || r == RHYTHM_VT || r == RHYTHM_PVT || r == RHYTHM_SVT;
    /* A strained right ventricle turns the T over in the leads over it and
     * in III. */
    out->rv_strain = maxf(h->rv_isch, ramp(h->pa_peak, 24.0f, 40.0f));
    static const int RIGHT[] = {LEAD_III, LEAD_V1, LEAD_V2, LEAD_V3};
    for (size_t i = 0; i < sizeof RIGHT / sizeof RIGHT[0]; i++) out->t_inv[RIGHT[i]] = out->rv_strain;
    if (h->mi_artery == MI_NONE) return 1;
    /* Q waves come as the wall dies through (hours); the T wave turns
     * over in the hours after the artery opens, or late in a wall left
     * shut. */
    const float q = ramp(h->mi_dead, 0.2f, 0.7f);
    const float inv = h->mi_open ? ramp(h->mi_open_min, 30.0f, 360.0f) : ramp(h->mi_min, 720.0f, 2880.0f);
    for (int i = 0; i < LEAD_COUNT; i++) {
        const float f = infarct_facing(h->mi_artery, i);
        if (f < 0.3f) continue;
        out->q[i] = q * minf(f, 1.0f);
        out->t_inv[i] = maxf(out->t_inv[i], inv * minf(f, 1.0f));
    }
    return 1;
}

/* Troponin follows damage to the heart muscle wherever it comes from (a
 * clot, a starved heart, a bruise, shocks): the cells spill it into the
 * tissue fluid over hours and the lymph carries it to the blood, so the
 * blood's level rises from about an hour after the damage, peaks within
 * a day and clears over days (CREDITS.md). */
#define TROP_NG 15000.0f /* ng/L in the blood per unit of the heart lost */
static void step_troponin(health *h, float fdt)
{
    const float injury = h->scar + (1.0f - h->organ[ORG_HEART]) + infarct_share(h->mi_artery) * h->mi_dead +
                         0.05f * h->rv_isch;
    if (injury > h->trop_injury) h->trop_cells += injury - h->trop_injury;
    h->trop_injury = injury;
    const float out_cells = h->trop_cells * fdt / (4.0f * 3600.0f), out_lymph = h->trop_lymph * fdt / (4.0f * 3600.0f);
    h->trop_cells -= out_cells;
    h->trop_lymph += out_cells - out_lymph;
    h->troponin = h->troponin * expf(-fdt / (30.0f * 3600.0f)) + TROP_NG * out_lymph;
}

void health_heart_attack(health *h, int artery)
{
    if (h->dead || artery <= MI_NONE || artery >= MI_COUNT || mi_shut(h)) return;
    h->mi_artery = artery;
    h->mi_open = 0;
    h->mi_min = h->mi_open_min = h->mi_dead = 0.0f;
    health_log(h, "Heart attack: %s", infarct_name(artery));
}

static void step_tamponade(health *h, float fdt)
{
    if (h->peri_leak > 0.0f) {
        h->peri_leak *= expf(-fdt * (1.0f + h->cv.p_peri / 10.0f) / 1800.0f);
        if (h->peri_leak < 1e-5f) h->peri_leak = 0.0f;
    }
    if (h->peri_ml > 0.0f) h->peri_ml *= expf(-fdt / 172800.0f);
}

/* Breathing and the blood gases: the rate the brainstem asks for, what
 * reaches the alveoli, and the oxygen and CO2 that leaves in the blood. */
static void step_breathing(health *h, const health_env *e, int arrest, int awake, float vo2_frac, float hb, double dt)
{
    const float fdt = (float)dt;
    float lung_eff = h->organ[ORG_LUNGS] * (1.0f - h->pneumothorax) * (1.0f - fclamp(h->lung_water / 1.5f, 0.0f, 0.9f));
    /* Air under tension pushes the heart and windpipe across and squeezes
     * the other lung too. */
    lung_eff *= 1.0f - 0.5f * ramp(h->ptx_tension, 5.0f, 25.0f);
    h->resp_stun = maxf(0.0f, h->resp_stun - fdt);
    int drive_ok = h->organ[ORG_BRAIN] > 0.08f && !(arrest && h->arrest_time > 20.0f) && h->resp_stun <= 0.0f;
    /* A weight on the chest (or, less, on the belly, splinting the
     * diaphragm) stops the ribs rising: traumatic asphyxia past ~250 kg. */
    float vent = 1.0f - ramp(h->part[BP_CHEST].crush_load + 0.5f * h->part[BP_ABDOMEN].crush_load, 30.0f, 250.0f);
    /* Out cold on the back, the slack tongue narrows the throat; on a side
     * or the front it falls forward, clear of it, which is the point of
     * the recovery position. */
    if (!awake && e->posture.given && e->posture.lying == HEALTH_LIE_BACK) vent *= 1.0f - h->tongue;
    int can_air = e->airway == AIRWAY_AIR && vent > 0.08f;
    /* Tissues extract less as the store runs dry and the brain shuts down. */
    h->o2_store = maxf(0.0f, h->o2_store - h->vo2 * fclamp(h->pao2 / 25.0f, 0.3f, 1.0f) / 60.0f * fdt);
    const float dep = health_resp_depression(h), rr_floor = 4.0f * (1.0f - dep);
    if (can_air && drive_ok) {
        h->breathing = 1;
        float rr_need = 12.0f + 26.0f * vo2_frac;
        /* Pain and distress add fast, shallow breaths: they raise the rate
         * far more than they clear CO2. */
        float shallow = minf(0.5f * h->pain, 6.0f) + 18.0f * h->pneumothorax + 0.6f * h->ptx_tension +
                        10.0f * h->lung_water + 20.0f * h->pe + 10.0f * ramp(h->ppv, 10.0f, 20.0f);
        float rr_t = rr_need + 1.2f * maxf(0.0f, h->paco2 - 40.0f) + 60.0f * maxf(0.0f, 0.93f - h->sao2) + shallow +
                     (h->lactate > 4.0f ? 0.9f * (h->lactate - 4.0f) : 0.0f) + 2.0f * maxf(0.0f, h->temp - 37.5f);
        if (!awake) rr_t = minf(rr_t, 24.0f);
        if (h->organ[ORG_BRAIN] < 0.3f) rr_t *= h->organ[ORG_BRAIN] / 0.3f;
        /* Opioids and alcohol damp the brainstem's answer to CO2 and to low
         * oxygen alike: the rate falls whatever the blood gases say. Past
         * ~80 mmHg CO2 itself sedates the brainstem (CO2 narcosis), so a
         * depressed drive spirals down instead of being rescued. */
        rr_t *= (1.0f - dep) * (1.0f - (dep > 0.0f ? 0.8f * ramp(h->paco2, 80.0f, 110.0f) : 0.0f));
        if (h->base.vary) {
            h->rr_noise = wander(&h->vrng, h->rr_noise, dt, 6.0, 1.0f); /* breaths/min, breath-to-breath jitter */
            rr_t += h->rr_noise;
        }
        h->rr = lag(h->rr, fclamp(rr_t, rr_floor, 55.0f), dt, 4.0);
        float pao2_target = maxf(0.0f, 0.21f * 713.0f - h->paco2 / 0.8f);
        float store_t = O2_VOL * pao2_target / 713.0f;
        h->o2_store = lag(h->o2_store, store_t, dt, 6.0 * 14.0 / (double)maxf(h->rr * vent, 1.0f));
        float alveolar = maxf(h->rr - 0.6f * minf(shallow, maxf(h->rr - rr_need, 0.0f)), maxf(rr_floor, 0.5f)) * vent;
        h->paco2 = lag(h->paco2, 40.0f * rr_need / alveolar, dt, 20.0);
        h->apnea_time = 0.0f;
        h->gasp_timer = 0.0f;
    } else {
        h->breathing = 0;
        h->rr = lag(h->rr, 0.0f, dt, 1.0);
        h->apnea_time += fdt;
        h->paco2 += 0.13f * powf(maxf(h->vo2, 0.1f) / 0.254f, 0.6f) * fdt;
        /* Holding breath ends at the breaking point: an involuntary gasp. */
        int breakpoint = h->paco2 > 52.0f || h->sao2 < 0.65f || !awake;
        if (e->airway == AIRWAY_WATER && drive_ok && breakpoint) {
            h->gasp_timer -= fdt;
            if (h->gasp_timer <= 0.0f) {
                h->gasp_timer = 3.0f;
                h->lung_water += 0.06f;
                h->organ[ORG_LUNGS] = maxf(0.0f, h->organ[ORG_LUNGS] - 0.03f);
                if (h->lung_water < 0.07f) health_log(h, "Inhaled water!");
            }
        }
    }
    h->paco2 = fclamp(h->paco2, 15.0f, 150.0f);
    h->pao2 = h->o2_store / O2_VOL * 713.0f;
    /* A clot in the lungs sends all the blood through what is left open,
     * too fast to load fully, while the blocked part is breathed for
     * nothing. */
    float shunt = 0.02f + 0.6f * (1.0f - lung_eff) + 0.25f * h->pe;
    float delivery = h->co * 13.4f * hb * h->sao2;                /* mL O2/min */
    float svo2 = delivery > 1.0f ? fclamp(h->sao2 * (1.0f - h->vo2 * 1000.0f / delivery), 0.05f, 0.95f) : 0.1f;
    h->sao2 = fclamp((1.0f - shunt) * severinghaus(h->pao2) + shunt * svo2, 0.0f, 1.0f);
    h->spo2_shown = lag(h->spo2_shown, h->sao2, dt, 5.0);
    if (h->base.vary) {
        h->spo2_noise = wander(&h->vrng, h->spo2_noise, dt, 8.0, 0.005f); /* pulse-ox wander, +-0.5% */
        h->spo2_shown = fclamp(h->spo2_shown + h->spo2_noise, 0.0f, 1.0f);
    }
    h->etco2 = h->breathing
                   ? maxf(0.0f, (h->paco2 - 3.0f) * (1.0f - 0.5f * h->pe) - 25.0f * maxf(0.0f, 1.0f - h->co / 4.0f))
                   : 0.0f;
}

/* One cause's level, for a quantity whose lower values are worse (negate
 * one whose higher values are): 1 down to `fine`, 0.85 at `confused` (the
 * edge of alert), 0.3 at `out` (where the eyes close) and none at all as
 * far again below. Between them it runs straight. */
static float cons_low(float x, float fine, float confused, float out)
{
    if (x >= fine) return 1.0f;
    if (x >= confused) return 0.85f + 0.15f * (x - confused) / (fine - confused);
    if (x >= out) return 0.3f + 0.55f * (x - out) / (confused - out);
    return maxf(0.0f, 0.3f * (1.0f - (out - x) / (confused - out)));
}

int health_cons_of(float level)
{
    static const float EDGE[CONS_ALERT] = {0.1f, 0.2f, 0.3f, 0.6f, 0.85f}; /* lowest level of each step above */
    int c = CONS_UNCONSCIOUS;
    while (c < CONS_ALERT && level >= EDGE[c]) c++;
    return c;
}

int health_awake(const health *h) { return h->conscious >= CONS_DROWSY; }

int health_rise(const health *h)
{
    if (h->dead || !health_awake(h) || h->down > SIT_S) return 0;
    return h->down > 0.0f ? 1 : 2;
}

int health_depth(const health *h)
{
    if (health_awake(h)) return 0;
    if (h->conscious == CONS_VOICE) return 1;
    return h->conscious == CONS_PAIN ? 2 : 3;
}

const char *health_depth_word(int depth)
{
    static const char *const WORDS[4] = {NULL, "drifting", "deep", "barely there"};
    return depth >= 0 && depth <= 3 ? WORDS[depth] : NULL;
}

int health_impaired(const health *h) { return h->conscious == CONS_DROWSY || h->conscious == CONS_CONFUSED; }

const char *health_cons_name(int cons)
{
    static const char *const NAME[CONS_ALERT + 1] = {"Unresponsive", "Pain only", "Voice only",
                                                     "Drowsy",       "Confused",  "Alert"};
    return cons >= 0 && cons <= CONS_ALERT ? NAME[cons] : "?";
}

/* The brain's metabolic rate relative to 37 °C. */
static float brain_q10(float temp) { return powf(2.3f, (temp - 37.0f) / 10.0f); }

/* The brain's oxygen, its injuries, and how awake that leaves the body. */
/* Seconds the brain's oxygen store lasts once flow stops. Witnessed
 * cardiac arrest takes consciousness in about 10-15 s at rest (Rossen et
 * al. 1943, CREDITS.md, measured 5-10 s with no flow at all; a fibrillating
 * heart's flow takes a few seconds to die away). A body that was working
 * hard arrives with the blood in its brain already drawn down, so the same
 * arrest after a run takes it in 6-9 s, fitted with the window tests. */
static double brain_store_tau(const health *h)
{
    const float work = fclamp((h->power - BMR_W) / (VO2MAX_W * h->base.metab_gain - BMR_W), 0.0f, 1.0f);
    return 10.0 / (1.0 + 0.9 * (double)work);
}

float health_brain_reserve(const health *h) { return fclamp((h->brain_o2 - 0.4f) / 0.6f, 0.0f, 1.0f); }

static void step_brain(health *h, float cao2_rel, float dehyd, double dt)
{
    const float fdt = (float)dt;
    /* The brain bed's flow already carries its CO2 and oxygen reactivity
     * (brain_want above) and the pressure behind it. */
    h->brain_o2 = lag(h->brain_o2, h->brain_flow * cao2_rel, dt, brain_store_tau(h));
    /* What the brain has been getting lately, for deciding whether a body
     * that went down can get back up (step_consciousness). Twenty seconds
     * is long enough to see a trend through the beat-to-beat wobble and
     * short enough to follow a real recovery. */
    h->brain_ref = lag(h->brain_ref, h->brain_o2, dt, 20.0);
    /* The motor centres take what the oxygen and the pressure in the
     * skull do to them, each at its own pace (brain.c). */
    const brain_input bin = {.o2 = h->brain_o2, .icp = h->icp};
    brain_step(&h->mind, &bin, dt);
    /* Starved neurons die at the pace of their metabolism, which falls with
     * temperature by a Q10 of about 2.3 (McCullough 1999, CREDITS.md):
     * five minutes without oxygen at 37 °C, about a quarter of an hour
     * at 25 °C, which is why a body pulled cold from icy water can
     * still come back. Fever speeds it the same way. */
    if (h->brain_o2 < 0.3f) h->organ[ORG_BRAIN] -= (0.3f - h->brain_o2) / 0.3f * fdt / 300.0f * brain_q10(h->temp);
    if (h->icp > 40.0f) h->organ[ORG_BRAIN] -= fdt / 120.0f;
    if (h->temp > 41.0f) h->organ[ORG_BRAIN] -= (h->temp - 41.0f) * fdt / 600.0f;
    h->organ[ORG_BRAIN] = maxf(0.0f, h->organ[ORG_BRAIN]);
    h->concussion = maxf(0.0f, h->concussion - fdt);
    h->confusion = maxf(0.0f, h->confusion - fdt);
    /* Minutes of poor flow leave a brain that heals over days: ten with
     * almost none fill the load. Past a quarter it keeps the mind
     * confused while awake. */
    h->anoxic = minf(1.0f, h->anoxic + ramp(0.5f - h->brain_o2, 0.0f, 0.4f) * fdt / 600.0f);
    if (h->brain_o2 > 0.6f) h->anoxic *= expf(-fdt * (float)(HEALTH_CLOCK / 3600.0) / 24.0f);
    if (h->anoxic > 0.25f && health_awake(h)) h->confusion = maxf(h->confusion, 5.0f);

    /* The brain extracts more oxygen as delivery falls, so function holds
     * until delivery is roughly halved: confusion near 55%, the eyes
     * closing below about 40%. Extra flow cannot make up for very low
     * arterial oxygen, though: oxygen has to diffuse into the tissue, and
     * acute hypoxaemia blacks people out near SaO2 50% whatever the flow.
     * Each cause gives its own level and the worst one rules: a clouded
     * mind is as clear as its worst insult allows. */
    const float sed = health_sedation(h);
    float want = minf(cons_low(h->brain_o2, 0.7f, 0.55f, 0.4f), cons_low(h->sao2, 0.85f, 0.7f, 0.5f));
    const float bn = health_blood_normal(h);
    want = minf(want, cons_low(h->blood, 0.8f * bn, 0.7f * bn, 0.4f * bn));
    /* Mild hypothermia (32-35 C) already brings confusion and poor
     * judgement; consciousness is lost near 30. */
    want = minf(want, minf(cons_low(h->temp, 35.5f, 34.5f, 30.0f), cons_low(-h->temp, -39.0f, -40.0f, -41.5f)));
    want = minf(want, minf(cons_low(-h->sepsis, -0.5f, -0.7f, -0.92f), cons_low(-sed, -0.3f, -0.45f, -0.85f)));
    want = minf(want, minf(cons_low(h->organ[ORG_BRAIN], 1.0f, 0.6f, 0.3f), cons_low(-h->icp, -20.0f, -28.0f, -35.0f)));
    want = minf(want, minf(cons_low(-dehyd, -0.05f, -0.1f, -0.25f), cons_low(h->fat, 3000.0f, 2000.0f, 500.0f)));
    /* The brain burns sugar and keeps almost none by it, so the blood's
     * glucose is what it has: confused in the threes, out below about
     * 1.5 mmol/L, whatever the body's stores hold (chem.c). That is why
     * too much insulin puts a well-fed body on the floor. */
    want = minf(want, cons_low(h->serum.glucose, GLUCOSE_LOW, 2.6f, GLUCOSE_OUT));
    /* Hepatic encephalopathy: the ammonia a failed liver lets through
     * reaches the brain. Negated, since here it is the high number that
     * is the dangerous one. */
    want = minf(want, cons_low(-h->serum.ammonia, -90.0f, -150.0f, -300.0f));
    if (h->confusion > 0.0f) want = minf(want, 0.75f);
    /* Out in a faint, the reflex's vagal tone outlasts the fall: the
     * slow heart and slack vessels keep the brain short until it fades,
     * so the faint lasts ten to twenty seconds, not the few the brain
     * itself needs. */
    if (!health_awake(h) && h->vagal > 0.08f) want = minf(want, 0.3f);
    /* Consciousness goes within a second or two of the brain's oxygen
     * failing, and comes back more slowly once it returns; a blow to the
     * head or a stopped heart switches it off at once. */
    h->level = fclamp(lag(h->level, want, dt, want < h->level ? 1.0 : 4.0), 0.0f, 1.0f);
    if (h->concussion > 0.0f) h->level = 0.0f;
    /* Being awake is the cortex's doing, so a body that has lost it
     * cannot be: that is why a posturing body never answers. Half a
     * hemisphere is enough to be in the world, which is why a stroke
     * down one side leaves the mind there (brain.c). */
    h->level = minf(h->level, maxf(h->mind.ok[BR_CORTEX][0], h->mind.ok[BR_CORTEX][1]));
    int cons = health_cons_of(h->level);
    /* A drowsy mind drifts off for a second or three now and then (micro-
     * sleeps, absence-like lapses), more often the deeper it is, and
     * catches itself without falling into a faint's long lie. */
    h->lapse = maxf(0.0f, h->lapse - fdt);
    if (cons < CONS_DROWSY) h->lapse = 0.0f;
    else if (h->lapse <= 0.0f && frand(h) < 0.08f * (1.0f - ramp(h->level, 0.3f, 0.6f)) * fdt)
        h->lapse = 1.0f + 2.0f * frand(h);
    /* Below the reach of the world the eyes still open on it now and then
     * for a moment, as a stuporous patient's do: more often for one that
     * answers to a voice than to pain alone, never past reach. */
    if (cons >= CONS_DROWSY || cons == CONS_UNCONSCIOUS) h->glimpse = 0.0f;
    else if (h->glimpse <= 0.0f && frand(h) < (cons == CONS_VOICE ? 0.12f : 0.04f) * fdt)
        h->glimpse = 0.4f + 0.8f * frand(h);
    else h->glimpse = maxf(0.0f, h->glimpse - fdt); /* closed for a step at least before the next */
    if (cons < CONS_DROWSY && health_awake(h)) {
        health_log(h, "Lost consciousness");
        /* How far the tongue and soft palate fall back into the throat if
         * the body ends up on its back: in most unconscious people lying
         * supine the pharynx narrows, often to closing (Nandi et al. 1991,
         * see CREDITS.md); about four in ten keep a clear airway. Drawn
         * from a hash of the stream, so the draw shifts no injury. */
        uint32_t x = hash32(h->rng ^ 0x70C6E5u);
        float u = (float)(x >> 8) / 16777216.0f;
        h->tongue = u < 0.4f ? 0.0f : 0.5f + 0.45f * (u - 0.4f) / 0.6f;
    }
    /* Coming round soon after a shock: a sharp flash of the pain of it. */
    if (cons >= CONS_DROWSY && !health_awake(h) && h->defib.shocks > 0 && h->defib.since_shock < 30.0f)
        h->wake_flash = 1.0f;
    /* Someone who fainted comes round lying where they fell and stays
     * down a while: lying is what brought the blood back to the brain,
     * and getting up at once would only drop them again. */
    /* Lying down is what brought the blood back, so the body only counts
     * toward getting up while the brain is not losing ground on what it
     * has lately been getting. A body still bleeding never stops losing
     * it and stays where it fell, instead of rising on a timer, dropping
     * its pressure as the column of blood comes back, and going down
     * again: before this it cycled that way until it died (#125). The
     * test is relative, since a damaged lung or a failing heart settles
     * at its own lower delivery and must still be able to stand. */
    if (cons < CONS_DROWSY) h->woke_s = 0.0f;
    else h->woke_s = minf(DOWN_S, h->woke_s + fdt);
    if (cons < CONS_DROWSY) h->down = DOWN_S;
    else if (h->brain_o2 >= h->brain_ref * STAND_MARGIN) h->down = maxf(0.0f, h->down - fdt);
    h->conscious = cons;
}

/* Organs failing under low pressure, dehydration and sepsis (real time). */
static void organ_stress(health *h, float dehyd, float fdt)
{
    if (h->map < 60.0f) h->organ[ORG_KIDNEYS] -= (60.0f - h->map) / 60.0f * fdt / 1800.0f;
    if (dehyd > 0.08f) h->organ[ORG_KIDNEYS] -= (dehyd - 0.08f) * fdt / 600.0f;
    /* Heat stroke: above about 40 C the tubules cook, which is why heat
     * stroke and kidney failure arrive together. The liver cooks with
     * them - it is the organ heat stroke damages most reliably, and the
     * jaundice and the lost clotting factors follow a day or two later. */
    if (h->temp > 40.0f) {
        h->organ[ORG_KIDNEYS] -= (h->temp - 40.0f) * fdt / 240.0f;
        h->organ[ORG_LIVER] -= (h->temp - 40.0f) * fdt / 600.0f;
    }
    if (h->sepsis > 0.5f) {
        h->organ[ORG_KIDNEYS] -= (h->sepsis - 0.5f) * fdt / 900.0f;
        h->organ[ORG_LIVER] -= (h->sepsis - 0.5f) * fdt / 1500.0f;
    }
    if (h->map < 50.0f) {
        h->organ[ORG_LIVER] -= (50.0f - h->map) / 50.0f * fdt / 2400.0f;
        h->organ[ORG_GUT] -= (50.0f - h->map) / 50.0f * fdt / 1800.0f;
    }
    for (int i = 0; i < ORG_COUNT; i++) h->organ[i] = fclamp(h->organ[i], 0.0f, 1.0f);
}

/* The sinus node's reserve for a surge past its top rate: ten seconds at
 * the full tenth over spends it, two minutes at or under refill it. */
static void spend_sa_reserve(health *h, float sa, float fdt)
{
    float over = (sa - h->base.hr_max) / (0.1f * h->base.hr_max);
    if (over > 0.0f) h->sa_reserve = maxf(0.0f, h->sa_reserve - over * fdt / 10.0f);
    else h->sa_reserve = minf(1.0f, h->sa_reserve + fdt / 120.0f);
}

/* The worst diseased valve past a third, or -1. */
static int valve_worst(const health *h)
{
    int worst = -1;
    for (int v = 0; v < CV_COUNT; v++)
        if (h->valve[v] > 0.3f && (worst < 0 || h->valve[v] > h->valve[worst])) worst = v;
    return worst;
}

/* Heart failure. A wall that died in an infarct leaves the rest to
 * stretch and thin over the following weeks (remodelling), so a large
 * infarct grows into failure over game days; a body can also start with
 * it. The weak ventricle is kept filled by held salt and water (in
 * account_blood) at the cost of high pressure behind it, in the lungs'
 * veins. Past about 17 mmHg in a real chest (12 in this model, whose
 * pressures there run about 5 lower) fluid seeps into the lungs faster
 * than the lymph clears it. Lying flat returns more blood to the chest
 * and exertion pushes the pressure higher, so the breathlessness comes
 * lying down and on effort (Guyton and Lindsey 1959, CREDITS.md). */
static void step_failure(health *h, float gh, float fdt)
{
    const float remodel = 1.2f * infarct_share(h->mi_artery) * h->mi_dead;
    if (h->hf < remodel) h->hf += (remodel - h->hf) * minf(1.0f, 0.01f * gh);
    h->ppv = lag(h->ppv, h->cv.p[CC_PV], (double)fdt, 20.0);
    const int diseased = h->hf > 0.0f || h->valve[CV_AS] + h->valve[CV_AR] + h->valve[CV_MS] + h->valve[CV_MR] > 0.0f;
    if (diseased) h->lung_water += 0.03f * maxf(0.0f, h->ppv - 12.0f) * gh;
}

/* W of shivering for this cold drive, none out cold. Below about 33 C the cold muscles
 * and the failing hypothalamus give up: it fades out by 31.5, and the
 * core falls faster. */
static float shiver_heat(const health *h, float skin_drive, int awake)
{
    if (!awake) return 0.0f;
    return minf(400.0f, 250.0f * maxf(0.0f, 36.5f - h->base.cold_bias - h->temp) + 20.0f * skin_drive) *
           ramp(h->temp, 31.5f, 33.5f);
}

/* Training: work past ~half of VO2max builds fitness over a few game
 * days of an hour or two's hard effort, and it fades with a half-life of
 * about two weeks without (Coyle et al. 1984, CREDITS.md; the rates are
 * compressed to the game's days). A fit heart
 * holds more blood and squeezes harder, so each beat moves more and the
 * resting rate falls by up to a fifth. */
static void step_training(health *h, float ex, float gh)
{
    const float before = h->fitness;
    h->fitness += (0.1f * ramp(ex, 0.45f, 0.8f) * (1.0f - h->fitness) - 0.002f * h->fitness) * gh;
    h->fitness = fclamp(h->fitness, 0.0f, 1.0f);
    if (before < 0.5f && h->fitness >= 0.5f) health_log(h, "Training shows: a slower resting pulse, more in reserve");
    if (before >= 0.4f && h->fitness < 0.4f) health_log(h, "Out of training: your fitness is fading");
}

/* Organs mending on the survival clock. */
static void organ_recover(health *h, float dehyd, float gh)
{
    if (h->brain_o2 > 0.8f) h->organ[ORG_BRAIN] += 0.0005f * gh;
    if (h->ischemia < 0.5f) h->organ[ORG_HEART] += 0.001f * gh;
    h->organ[ORG_LUNGS] += 0.01f * gh;
    h->lung_water = maxf(0.0f, h->lung_water - 0.04f * gh);
    if (h->sepsis < 0.3f) h->organ[ORG_LIVER] += 0.004f * gh;
    if (h->map > 65.0f && dehyd < 0.05f) h->organ[ORG_KIDNEYS] += 0.003f * gh;
    h->organ[ORG_GUT] += 0.005f * gh;
    for (int i = 0; i < ORG_COUNT; i++) h->organ[i] = fclamp(h->organ[i], 0.0f, 1.0f);
    /* A lung still leaking through its flap doesn't seal; once it has
     * re-expanded, the needle comes out. */
    if (h->ptx_valve != PTX_VALVE)
        h->pneumothorax = maxf(0.0f, h->pneumothorax - (h->pneumothorax < 0.3f ? 0.01f : 0.005f) * gh);
    if (h->pneumothorax <= 0.0f && h->ptx_valve == PTX_VENTED) h->ptx_valve = PTX_NONE;
    h->ich = maxf(0.0f, h->ich - 0.2f * gh);
}

/* The blood's chemistry for this step (chem.c): the sugar the liver
 * holds up, the acid the kidneys and lungs balance, and what either
 * organ has failed to clear. carb and digest are this step's own
 * carbohydrate burned and energy absorbed, against which basal is what
 * the same step would burn at rest. */
static void step_chem(health *h, double dt, float gh, float carb, float digest, float basal, float dehyd)
{
    const float map = h->dbp + (h->sbp - h->dbp) / 3.0f;
    /* Crushed muscle makes no creatinine, and a small body makes less
     * than a large one. */
    float lost = 0.0f;
    for (int i = 0; i < BP_COUNT; i++) lost += h->part[i].crush;
    const float rest = maxf(0.4f * basal, 1e-6f);
    const chem_input ci = {
        .glycogen = h->glycogen,
        .fat = h->fat,
        /* Against what this same step's resting burn would be, so the
         * world's clock speed falls out of it. */
        .exertion = carb / rest,
        .fed = digest / rest,
        .lactate = h->lactate,
        .liver = h->organ[ORG_LIVER],
        .kidneys = kidney_working(h),
        .map = map,
        .dehydration = dehyd,
        .muscle = fclamp(h->base.mass / 75.0f * (1.0f - lost / (float)BP_COUNT), 0.1f, 2.0f),
        .insulin = h->insulin,
    };
    /* On the survival clock, as every other quantity that moves over
     * hours or days is: creatinine, bilirubin and the clotting factors
     * belong to the same hours as hunger, thirst, healing and the
     * clearance of a drug, not to the wall clock. */
    chem_step(&h->serum, &ci, dt * HEALTH_CLOCK);
    h->insulin = maxf(0.0f, h->insulin - gh / 6.0f); /* a long-acting dose: most of a day */
}

void health_step(health *h, const health_env *e, double dt)
{
    /* No time, or none that is a number, moves nothing: a step backwards
     * would rewind clocks the rest of the model only counts forward. */
    if (!(dt > 0.0) || !isfinite(dt)) return;
    h->t += dt;
    for (int i = 0; i < HEALTH_LOG; i++) h->log_age[i] += (float)dt;
    h->hurt_flash = maxf(0.0f, h->hurt_flash - (float)dt * 0.8f);
    h->wake_flash = maxf(0.0f, h->wake_flash - (float)dt * 0.8f);
    h->pace_twitch *= expf(-(float)dt / 0.08f); /* a 40 ms pulse's twitch, gone within a tenth of a second */
    if (h->dead) {
        /* Death takes the vest off, so nothing half-fitted or armed waits
         * on the body for the respawn. */
        if (h->vest.worn || h->vest.fitting > 0.0f || h->vest.queued) {
            health_vest(h, 0);
            h->vest.queued = 0;
            h->vest.wait = 0.0f;
        }
        if (h->cpr.worn || h->cpr.fitting > 0.0f) health_cpr(h, 0);
        h->hr = h->rr = 0.0f;
        h->breathing = 0;
        h->map = lag(h->map, 0.0f, dt, 20.0);
        h->sbp = h->dbp = h->map;
        h->co = h->sv = 0.0f;
        h->brain_flow = 0.0f;
        write_samples(h, e, dt, NULL, NULL, 0);
        return;
    }
    step_vest(h, e, (float)dt);
    h->cpr_since = minf(h->cpr_since + (float)dt, 1e6f);
    step_cpr(h, (float)dt);
    step_defib(h, (float)dt);
    const float gh = (float)(dt * HEALTH_CLOCK / 3600.0); /* survival-clock hours this step */
    const float fdt = (float)dt;
    const int awake = health_awake(h);
    const float dehyd = dehydration(h);
    const float hb = health_hb(h);
    const float cao2_rel = (hb / 15.0f) * (h->sao2 / 0.975f);
    const int arrest = !health_rhythm_perfusing(h->rhythm);

    /* ---- metabolism: power demand, stamina, VO2, lactate */
    const float bmr = BMR_W * h->base.metab_gain, crit_power = CRIT_POWER * aero_gain(h),
                vo2max_w = VO2MAX_W * aero_gain(h);
    float p = bmr * (1.0f + 0.1f * maxf(0.0f, h->temp - 37.0f));
    int swimming = e->submerged > 0.5;
    if (awake) {
        if (swimming) p += 60.0f + 450.0f * (float)minf((float)e->speed, 3.0f); /* sculling + strokes */
        else if (e->on_ground) p += 300.0f * minf((float)e->speed, 9.0f);
        else p += 60.0f;
        if (e->jumped) h->wbal -= 1500.0f;
        h->wbal -= 300.0f * (float)e->actions;
    }
    /* Shivering, driven by a cooling core, and by cold skin unless the core
     * is already warm. */
    float skin_drive = maxf(0.0f, 27.0f - health_skin_mean(h)) * fclamp((37.1f - h->temp) / 0.3f, 0.0f, 1.0f);
    h->shiver = shiver_heat(h, skin_drive, awake);
    p += h->shiver;
    float cap = cao2_rel * h->organ[ORG_HEART] * fclamp(h->blood / health_blood_normal(h), 0.0f, 1.0f) *
                (h->glycogen > 50.0f ? 1.0f : 0.7f) * (1.0f - fclamp(dehyd * 3.0f, 0.0f, 0.4f));
    cap = fclamp(cap, 0.05f, 1.0f);
    float cp = crit_power * cap, aer_max = vo2max_w * cap;
    if (p > cp) {
        h->wbal -= (p - cp) * fdt;
        h->lactate += (p - cp) / 5000.0f * fdt;
    } else {
        float tau = 316.0f + 546.0f * expf(-0.0025f * (cp - p));
        h->wbal = lag(h->wbal, WPRIME, dt, (double)tau);
    }
    h->wbal = fclamp(h->wbal, 0.0f, WPRIME);
    h->power = lag(h->power, minf(p, aer_max), dt, 25.0); /* VO2 on-kinetics */
    h->vo2 = h->power / J_PER_ML_O2 * 0.06f;
    float vo2_frac = h->vo2 / vo2max_l(aero_gain(h));
    float do2_rel = (h->co / 4.8f) * cao2_rel;
    if (do2_rel < 0.5f) h->lactate += (0.5f - do2_rel) * 0.05f * fdt; /* shock: tissues starved of oxygen */
    /* Prolonged severe hypoperfusion poisons the heart and vessels
     * (acidosis, inflammatory mediators): past a point, restoring volume
     * no longer restores pressure. Slowly repaid once perfusion returns. */
    if (!arrest && do2_rel < 0.4f) h->shock_debt += (0.4f - do2_rel) / 0.4f * fdt / 60.0f;
    else h->shock_debt = maxf(0.0f, h->shock_debt - fdt / 1800.0f);
    h->lactate -= (h->lactate - 1.0f) * 0.0012f * h->organ[ORG_LIVER] * fdt;
    h->lactate = fclamp(h->lactate, 0.5f, 30.0f);

    /* ---- heat: skin, core, wet clothes, burns and frostbite */
    float sweat = step_heat(h, e, dt, gh, p);

    /* ---- water */
    float absorb = minf(h->stomach_water, 1.2f * gh * h->organ[ORG_GUT] * (1.0f - fclamp(h->obstruct, 0.0f, 1.0f)));
    h->stomach_water -= absorb;
    /* A step's sweat is far below the float resolution of the body's water:
     * collect it first. */
    h->sweat_acc += sweat;
    if (h->sweat_acc > 1e-3f) {
        h->water -= h->sweat_acc;
        h->sweat_acc = 0.0f;
    }
    h->water += absorb - 0.104f * gh * (1.0f + 0.1f * maxf(0.0f, h->temp - 37.0f));
    if (h->water > WATER_NORMAL + 0.5f) h->water -= (h->water - WATER_NORMAL) * 0.5f * gh * h->organ[ORG_KIDNEYS];

    /* ---- energy */
    float kcal_basal = bmr * 3600.0f / 4184.0f * gh;
    float kcal_ex = maxf(0.0f, p - bmr) * fdt / 4184.0f;
    float carb = 0.4f * kcal_basal + (0.5f + 0.45f * fclamp(p / crit_power, 0.0f, 1.0f)) * kcal_ex;
    float digest = minf(h->stomach_kcal, 250.0f * gh * h->organ[ORG_GUT] * (1.0f - fclamp(h->obstruct, 0.0f, 1.0f)));
    h->stomach_kcal -= digest;
    h->glycogen += digest - carb;
    h->fat -= kcal_basal + kcal_ex - carb;
    if (h->glycogen > GLYCOGEN_MAX) {
        h->fat += h->glycogen - GLYCOGEN_MAX;
        h->glycogen = GLYCOGEN_MAX;
    }
    if (h->glycogen < 0.0f) {
        h->fat += h->glycogen;
        h->glycogen = 0.0f;
    }
    /* With the fat gone the body burns its own protein, the heart's muscle
     * among it, and the brain runs short of glucose: starvation kills
     * through a failing heart and a starving brain, not at a line. */
    if (h->fat < 0.0f) {
        h->organ[ORG_HEART] = maxf(0.0f, h->organ[ORG_HEART] + h->fat / 20000.0f);
        h->organ[ORG_BRAIN] = maxf(0.0f, h->organ[ORG_BRAIN] - 0.04f * gh);
        h->fat = 0.0f;
    }

    /* ---- sugar, acid and what the kidneys and liver clear (chem.c).
     * It runs after the energy, so it sees this step's own burning. */
    step_chem(h, dt, gh, carb, digest, kcal_basal, dehyd);

    step_drugs(h, fdt, gh, awake, e->posture.given ? e->posture.lying : HEALTH_UPRIGHT);
    step_burns(h, gh);
    step_crush(h, gh, dehyd);
    step_kidney(h, gh, fdt, dehyd);
    step_amatoxin(h, gh);
    step_gut(h, gh, dehyd);
    step_spine(h, gh);

    /* ---- circulation: the nerves, then the heart's timing, then the blood
     * itself (autonomic.c, conduction.c, circulation.c). */
    step_vagal(h, e, dt, awake);
    h->icp = 10.0f + 0.8f * h->ich + 0.012f * h->ich * h->ich;
    const int cushing = h->icp > 30.0f;
    const float chemo = fclamp((0.92f - h->sao2) / 0.3f, 0.0f, 1.0f) +
                        0.6f * fclamp((h->paco2 - 45.0f) / 25.0f, 0.0f, 1.0f);
    /* Exercise intensity for the heart's strain: central command at once,
     * the metabolic part following oxygen uptake. */
    const float ex = fclamp(0.35f * minf(p / vo2max_w, 1.0f) + 0.65f * vo2_frac, 0.0f, 1.0f);
    step_training(h, ex, gh);
    /* Out cold or swimming, the body lies flat. Coming round, it lies a
     * while, then sits up hunched before it stands. Otherwise it is held
     * as the posture says. */
    const int lying = !awake || swimming || h->down > SIT_S || (e->posture.given && e->posture.lying);
    const int sitting = !lying && h->down > 0.0f;
    health_posture pos = posture_of(e);
    if (sitting) pos = (health_posture){1, 0.2f, 0.07f, -0.3f, -0.1f, 0.0f, HEALTH_UPRIGHT, 0.0f};
    /* What the brain's vessels aim for: more flow with CO2 and with low
     * oxygen, and thinner blood flows faster. */
    const float brain_want = fclamp(1.0f + 0.025f * (h->paco2 - 40.0f), 0.6f, 1.6f) *
                             (1.0f + 0.5f * maxf(0.0f, 0.9f - h->sao2)) *
                             fclamp(powf(15.0f / maxf(hb, 3.0f), 0.8f), 1.0f, 1.8f);

    autonomic_input ai = {0};
    /* Each body's baroreceptors hold their own set point. */
    ai.p_ao_mean = h->cv.p_ao_mean + (MAP_SET - h->base.map_set);
    ai.p_ra_mean = h->cv.p_ra_mean;
    /* The carotid sinus sits 25 cm above the heart standing, but the
     * aortic arch receptors sit at heart level and share the work: the
     * pressure the reflex holds is about halfway between. */
    ai.h_neck = lying ? 0.0f : pos.h_neck;
    ai.effort = awake ? fclamp((p - bmr) / (vo2max_w - bmr), 0.0f, 1.0f) : 0.0f;
    ai.muscle_o2_debt = 1.0f - h->wbal / WPRIME;
    ai.chemo = chemo;
    ai.pain = h->pain / 10.0f;
    ai.fear = h->fear;
    ai.vagal_surge = h->vagal;
    ai.diving = e->airway == AIRWAY_WATER && awake ? 1.0f : 0.0f;
    ai.breath_phase = h->breathing ? h->breath_phase : 0.5f;
    ai.brain_flow = h->brain_flow / brain_want;
    ai.gain = h->base.baro_gain;
    ai.noise_amp = h->base.vary ? h->base.symp_noise : 0.0f;
    ai.neurogenic = h->spine_shock;
    ai.brain_ok = h->organ[ORG_BRAIN] >= 0.15f;
    autonomic_out ao = {0};
    /* A trained heart rests on more vagal tone. */
    h->ans.t0 = 60.0f / (h->base.hr_rest * (1.0f - 0.2f * h->fitness));
    auto_step(&h->ans, &ai, dt, &h->vrng, &ao);
    h->symp = ao.symp;
    step_catechol(h, dt);
    const float beta = catechol_beta(h), alpha = catechol_alpha(h);

    /* The sinus node: cold slows it, fever and adrenaline speed it, a
     * crushed brainstem (Cushing) and deep hypoxia brake it. Its own top
     * rate is base.hr_max, whatever is wrong with the muscle behind it: a
     * damaged heart driven that hard pays in ischaemia and arrhythmia, not
     * with a lower ceiling. A surge of adrenaline can push the node a tenth
     * past it for some seconds, drawing on a reserve that refills over
     * minutes; the strain dose counts what that costs the heart. */
    const float top = h->base.hr_max * (1.0f + 0.1f * h->sa_reserve * ramp(h->catechol, 1.0f, 4.0f));
    /* Fever: about 8.5 bpm per degree, 0.12 of a resting rate (Karjalainen
     * and Viitasalo 1986, CREDITS.md). Sepsis's cytokines speed the node
     * beyond what the fever explains (the SIRS heart rate). Adrenaline at
     * a fright's 0.5 ng/mL adds ~10 bpm, ~20 at exercise's 1.5 (Clutter et
     * al. 1980, CREDITS.md), but only into the headroom left below the
     * body's top rate: a node the nerves already drive hard for a run has
     * little more to give, so fright on a jog adds ~20 bpm, not 45. */
    float sa = ao.sa_rate * (1.0f + 0.12f * maxf(0.0f, h->temp - 37.0f)) * (1.0f + 0.15f * h->sepsis);
    float headroom = fclamp((top - sa) / (top - 70.0f), 0.0f, 1.0f);
    sa *= 1.0f + 0.6f * headroom * h->catechol / (h->catechol + 1.5f);
    if (h->temp < 35.0f) sa *= fclamp(1.0f - (35.0f - h->temp) * 0.08f, 0.3f, 1.0f);
    if (cushing) sa = minf(sa, 50.0f);
    if (h->sao2 < 0.5f) sa *= 0.35f + 0.65f * h->sao2 / 0.5f;
    sa = minf(sa, top);
    spend_sa_reserve(h, sa, fdt);

    /* Ectopic beats a minute: a healthy heart throws a few an hour; an
     * ischaemic, hyperkalaemic, adrenaline-soaked, acidotic, cold or
     * strained one many more. */
    float irr = 0.05f + 8.0f * maxf(0.0f, h->ischemia - 1.0f) + 2.0f * maxf(0.0f, h->potassium - 5.5f) +
                1.5f * beta * beta + (h->lactate > 10.0f ? 3.5f : 0.0f) +
                (h->organ[ORG_KIDNEYS] < 0.15f ? 4.0f : 0.0f) + (h->temp < 32.0f ? 3.5f : 0.0f) +
                minf(1.4f * h->strain, 14.0f) + 2.0f * h->stun + 6.0f * h->scar;
    /* Sympathetic tone and adrenaline shorten the action potential and so
     * the contraction (lusitropy), which is what leaves a racing heart time
     * to fill. */
    conduction_input ki = {sa,
                           ao.av_delay,
                           irr,
                           h->rhythm,
                           h->base.accessory,
                           (1.0f - 0.16f * fminf(1.0f, h->symp + 0.5f * beta)) * qt_stretch(h),
                           0.0f,
                           0};
    pace_input(h, &ki);
    double ta_old = h->cond.t_atria, pace_old = h->cond.last_pace;
    /* The heart's timing draws on a stream of its own: nothing else that
     * draws (breathing's jitter, the nerves' noise) moves an ectopic beat,
     * and no beat moves the rolls for injuries. */
    cond_step(&h->cond, &ki, h->t - dt, dt);
    if (h->cond.t_atria != ta_old) h->atria_prev = ta_old;
    if (h->cond.last_pace != pace_old) pace_pulse(h);

    circ_input ci = {0};
    ci.t_atria = h->cond.t_atria;
    ci.t_atria_prev = h->atria_prev;
    ci.t_vent = h->cond.t_vent;
    ci.t_vent_prev = h->cond.prev_vent;
    double beat_rr = h->cond.prev_vent >= 0.0 ? h->cond.t_vent - h->cond.prev_vent : 60.0 / (double)sa;
    /* The atria's contraction shortens with the cycle and, as the
     * ventricles' does, with sympathetic tone and adrenaline. */
    ci.rr = (float)fmin(beat_rr, 2.0) * (1.0f - 0.3f * fminf(1.0f, h->symp + 0.5f * beta));
    ci.apd = h->cond.apd;
    ci.apd_prev = h->cond.apd_prev;
    ci.atria_on = cond_atria_on(h->rhythm);
    /* PEA: the ventricles fire but barely squeeze. */
    ci.vent_on = h->rhythm == RHYTHM_PEA ? 0.1f : cond_vent_on(h->rhythm);
    /* Contractility: the nerves, adrenaline, and a myocardium that is
     * damaged, starved, acidotic, strained or poisoned by long shock. VT's
     * wide beat squeezes out of step; pulseless VT barely at all. */
    float emax = ao.emax * (1.0f + 1.2f * beta) * (1.0f + 0.2f * h->fitness) * h->organ[ORG_HEART] *
                 (h->lactate > 8.0f ? 0.8f : 1.0f) * (h->sao2 < 0.6f ? 0.3f + 0.7f * h->sao2 / 0.6f : 1.0f) /
                 (1.0f + 0.02f * h->strain) / (1.0f + 0.25f * h->shock_debt * h->shock_debt);
    if (h->rhythm == RHYTHM_VT) emax *= 0.55f;
    else if (h->rhythm == RHYTHM_PVT) emax *= 0.15f;
    /* A stunned myocardium squeezes weakly for hours after a code (Kern et
     * al. 1996, CREDITS.md); scar not at all. */
    emax *= (1.0f - 0.45f * h->stun) * (1.0f - h->scar);
    ci.emax_l = ci.emax_r = emax;
    mi_squeeze(h, &ci);
    ci.emax_l *= 1.0f - 0.5f * h->hf; /* the failing wall, remodelled */
    ci.emax_r *= 1.0f - 0.7f * h->rv_isch;
    /* Resistance: the nerves; adrenaline (alpha tightens at pressor
     * levels, beta-2 opens vessels, mostly the muscles', so a fright's
     * diastolic pressure falls); sepsis and long shock slacken it; a hot
     * skin opens its vessels (against its resting state, vaso 0.2). */
    float r_scale = (1.0f + 1.5f * alpha) * (1.0f - 0.1f * beta * (1.0f - alpha)) * (1.0f - 0.5f * h->sepsis) /
                    (1.0f + 0.15f * h->shock_debt * h->shock_debt) * (cushing ? 1.3f : 1.0f) *
                    (1.0f + 0.3f * h->pressor) * (1.0f - 0.5f * h->rosc);
    float skin = (1.0f + 1.5f * 0.2f) / (1.0f + 1.5f * h->vaso);
    for (int b = 0; b < CB_COUNT; b++) ci.r_bed[b] = ao.r_bed[b] * (b == CB_BRAIN ? 1.0f / brain_want : r_scale);
    float beta2 = 1.0f - 0.35f * beta * (1.0f - alpha);
    ci.r_bed[CB_UPPER] *= skin * beta2;
    ci.r_bed[CB_LEGS] *= skin * beta2;
    /* The veins: tone from the nerves and this body's own, slackened by
     * sepsis and warm skin (fully open, the skin's veins hold ~340 mL more,
     * the central volume heat stress costs), tightened by adrenaline. Hard exercise also
     * squeezes the gut's veins empty, moving about a litre toward the
     * heart. */
    ci.v0_scale = ao.v0_scale * h->base.venous_tone * (1.0f + 0.12f * h->sepsis) * (1.0f - 0.07f * alpha) *
                  (1.0f + 0.12f * (h->vaso - 0.2f)) * (1.0f - 0.2f * ex) * (1.0f + 0.15f * h->rosc);
    /* Standing, the head sits 30 cm above the heart and the legs' veins
     * 60 cm below it (posture.c has the rest). */
    if (!lying) {
        ci.h_head = pos.h_head;
        ci.h_legs = pos.h_legs;
        ci.h_splanch = pos.h_splanch;
    }
    /* Each stride squeezes the calves' veins: the muscle pump. A crouch
     * folds the legs, squeezing their veins and kinking their arteries;
     * standing up lets them fill again all at once, which is the dizzy
     * moment after getting up from a squat. */
    if (awake && e->on_ground && !swimming && e->speed > 0.5) {
        float cadence = 0.9f + 0.25f * (float)e->speed;
        ci.leg_squeeze = 60.0f * maxf(0.0f, sinf(6.2831853f * cadence * (float)fmod(h->t, 1000.0)));
    }
    if (!lying && pos.legs_folded > 0.0f) {
        ci.leg_squeeze += 25.0f * pos.legs_folded;
        ci.r_bed[CB_LEGS] *= 1.0f + 1.5f * pos.legs_folded;
    }
    /* Breathing in lowers the pressure around the heart; straining against
     * a closed throat raises it (and the belly's), and air trapped in the
     * chest squeezes the heart from outside. */
    float insp = h->breathing && h->breath_phase < 0.4f ? sinf(3.1415927f * h->breath_phase / 0.4f) : 0.0f;
    /* Straining takes a waking body: one passed out lets go. */
    const float strain = health_awake(h) ? e->bearing_down : 0.0f;
    ci.p_thorax = -4.0f - 4.0f * insp + 40.0f * strain + 12.0f * h->pneumothorax * h->pneumothorax + h->ptx_tension;
    ci.p_abdomen = 40.0f * strain;
    ci.peri_ml = h->peri_ml;
    ci.peri_leak = h->peri_leak;
    ci.pulm_block = h->pe;
    _Static_assert(sizeof ci.valve == sizeof h->valve, "health's valves are the circuit's");
    memcpy(ci.valve, h->valve, sizeof ci.valve);
    aorta_beds(h, &ci);
    if (health_cpr_pumping(h)) {
        ci.cpr_p = CPR_MMHG_PER_CM * health_cpr_depth_cm(h->cpr.depth);
        ci.cpr_rate = CPR_RATE;
        ci.cpr_t0 = h->cpr.t0;
    }

    /* Standing still, the legs' capillaries sit under 60-90 mmHg of
     * hydrostatic pressure and filter plasma into the tissues faster than
     * the lymph takes it back: about a tenth of the plasma within half an
     * hour of quiet standing, the blood thickening as it goes (Hagan et
     * al. 1978, see CREDITS.md). Sitting, less; walking, the calves pump
     * most of it back; lying, it returns over about twenty minutes. Only
     * a body whose posture is given counts it. */
    if (e->posture.given) {
        float plasma = h->blood * 1000.0f * (1.0f - hct(h));
        float quiet = e->speed > 0.5 ? 0.3f : 1.0f;
        float target = lying ? 0.0f : 0.12f * plasma * ramp(-pos.h_legs, 0.2f, 0.6f) * quiet;
        float tau = target > h->leg_pool ? 600.0f : (lying ? 1200.0f : 300.0f);
        float d = (target - h->leg_pool) * (1.0f - expf(-fdt / tau));
        h->leg_pool += d;
        h->blood -= d / 1000.0f;
    }

    /* Blood volume changed from outside (a burn's plasma, a debug shock):
     * every compartment takes its share. */
    float vol_now = circ_volume(&h->cv);
    if (vol_now > 1.0f && fabsf(h->blood * 1000.0f - vol_now) > 0.002f) {
        double k = (double)(h->blood * 1000.0f) / (double)vol_now;
        for (int i = 0; i < CC_COUNT; i++) h->cv.v[i] *= k;
    }
    step_bleeding(h, e, dt, gh, &ci);

    /* Step the circuit to each monitor sample time in turn: it integrates
     * absolute time in fixed sub-steps, so the split changes nothing, and
     * the traces get the circuit's real pressure and finger flow. */
    float art_s[64], pleth_s[64]; /* fully written below before any read, up to ns */
    int ns = 0;
    float lost = 0.0f;
    double tc = h->t - dt, q_ao = 0.0, q_brain = 0.0, q_cor = 0.0;
    {
        float acc = h->wave_acc + (float)(dt * HEALTH_WAVE_HZ);
        int kk = 0;
        for (;;) {
            double te = h->t;
            int sample = acc >= 1.0f;
            if (sample) {
                acc -= 1.0f;
                te = fmin(h->t - dt + ++kk / (double)HEALTH_WAVE_HZ, h->t);
            }
            if (te > tc) {
                circ_step(&h->cv, &ci, tc, te - tc);
                lost += h->cv.lost;
                h->peri_ml += h->cv.peri_in;
                ci.peri_ml = h->peri_ml;
                q_ao += (double)h->cv.q_ao * (te - tc);
                q_brain += (double)h->cv.q_bed[CB_BRAIN] * (te - tc);
                q_cor += (double)h->cv.q_cor * (te - tc);
                tc = te;
            }
            if (!sample) break;
            if (ns < 64) {
                art_s[ns] = h->cv.wave_ao;
                pleth_s[ns] = maxf(0.0f, h->cv.wave_finger / Q_FINGER_REST - 0.5f);
                ns++;
            }
        }
        q_ao /= dt;
        q_brain /= dt;
        q_cor /= dt;
    }
    /* The wounds' rates above were priced at the pressures the step
     * started from; what reads out is what the circuit actually lost,
     * shared out in those proportions. */
    float read = h->bleed_ext + h->bleed_int;
    if (read > 0.0f && dt > 0.0) {
        float k = (float)((double)lost / dt * 60.0) / read;
        h->bleed_ext *= k;
        h->bleed_int *= k;
        for (int i = 0; i < h->wound_count; i++) h->wounds[i].bleed *= k;
    }
    account_blood(h, lost, gh, dehyd, (float)dt);

    /* The vitals, from the last completed beat; with no beat for a while
     * (or none that pumps), from the circuit as it is now. */
    if (h->cond.t_vent >= 0.0 && h->cond.t_vent != h->last_r) {
        h->prev_r = h->last_r;
        h->last_r = h->cond.t_vent;
        h->last_beat_pvc = h->cond.last_ectopic;
    }
    const int pumping = health_rhythm_perfusing(h->rhythm);
    const int fresh = pumping && h->cv.beat_len > 0.0f && h->t - h->last_r < 2.5;
    if (pumping) {
        double rr_now = h->prev_r >= 0.0 ? h->last_r - h->prev_r : 60.0 / (double)sa;
        rr_now = fmax(rr_now, h->t - h->last_r); /* a long pause shows as it happens */
        h->hr = lag(h->hr, (float)(60.0 / fmax(rr_now, 0.05)), dt, 1.0); /* a monitor averages a few beats */
    } else {
        h->hr = 0.0f;
    }
    h->next_r = cond_next_vent(&h->cond);
    /* Readings are against the air outside: an emptied, collapsed aorta
     * sits a few mmHg under it, which a monitor shows as zero. */
    if (fresh) {
        h->sbp = maxf(0.0f, h->cv.p_ao_max);
        h->dbp = maxf(0.0f, h->cv.p_ao_min);
        h->map = maxf(0.0f, h->cv.p_ao_mean);
        h->sv = maxf(0.0f, h->cv.edv - h->cv.esv);
        h->co = lag(h->co, h->cv.beat_q_ao * 0.06f, dt, 2.0); /* output is averaged over a few beats */
        q_brain = (double)h->cv.beat_q_bed[CB_BRAIN];
        q_cor = (double)h->cv.beat_q_cor;
    } else {
        h->map = lag(h->map, maxf(0.0f, h->cv.p[CC_AO]), dt, 0.5);
        h->sbp = h->dbp = h->map;
        h->sv = 0.0f;
        h->co = lag(h->co, (float)q_ao * 0.06f, dt, 0.5);
    }
    h->svr = h->map / maxf(h->co, 0.1f);
    h->brain_flow = (float)q_brain / Q_BRAIN_REST;

    /* Myocardial oxygen: rate-pressure product against coronary supply. */
    if (!arrest) {
        /* Catecholamines make the myocardium burn more oxygen than its
         * rate-pressure product accounts for. */
        float demand = h->hr * h->sbp / (h->base.hr_rest * 120.0f) * (1.0f + 0.4f * beta);
        float coronary = (float)q_cor / Q_COR_REST * cao2_rel; /* the circuit's coronary flow, mostly diastolic */
        float supply = 6.0f * coronary * sqrtf(h->organ[ORG_HEART]) / (1.0f + 0.04f * h->strain);
        float ratio = demand / maxf(supply, 0.01f);
        if (ratio > 1.0f) h->ischemia += (ratio - 1.0f) * 0.08f * fdt;
        else h->ischemia = maxf(0.0f, h->ischemia - 0.02f * fdt);
        /* Profoundly hypoxic blood starves the myocardium however slowly
         * it beats: the path from drowning to arrest. */
        if (h->sao2 < 0.3f) h->ischemia += (0.3f - h->sao2) / 0.3f * 0.05f * fdt;
        h->ischemia = minf(h->ischemia, 10.0f);
        if (h->ischemia > 1.5f)
            h->organ[ORG_HEART] = maxf(0.0f, h->organ[ORG_HEART] - 0.0015f * (h->ischemia - 1.5f) * fdt);
        float vf = (h->ischemia > 3.0f ? 0.1f * (h->ischemia - 3.0f) : 0.0f) + (h->temp < 28.0f ? 0.05f : 0.0f) +
                   (h->organ[ORG_KIDNEYS] < 0.05f ? 0.01f : 0.0f) + 0.01f * maxf(0.0f, h->potassium - 7.5f) +
                   health_rearrest_rate(h, ex) + 0.001f * h->scar + mi_vf(h);
        step_strain(h, ex, fdt);
        /* Stunning wears off over a day or two (Kern et al. 1996). The
         * spell after a code passes in a couple of game hours of rest,
         * warmth and water, and lasts while any of them is missing. */
        h->stun *= expf(-gh / 8.0f);
        const float unrest = 1.0f + 3.0f * ex + 2.0f * ramp(36.5f - h->temp, 0.0f, 2.5f) +
                             2.0f * ramp(dehyd, 0.03f, 0.1f);
        h->rosc *= expf(-gh / (1.5f * unrest));
        /* The heart muscle feeds on the pressure it makes: some seconds
         * with next to none starve it, and an empty heart's firing stops
         * making a pulse. A faint's brief dip doesn't. */
        h->empty_t = h->map < 18.0f && h->co < 0.3f ? h->empty_t + fdt : 0.0f;
        if (frand(h) < vf * fdt) stop_heart(h, RHYTHM_VF, e->airway);
        else if (h->hr < 20.0f) stop_heart(h, RHYTHM_ASYSTOLE, e->airway);
        /* An empty or obstructed heart still firing: the arrest of
         * exsanguination and tension pneumothorax. */
        else if (h->empty_t > 10.0f) stop_heart(h, RHYTHM_PEA, e->airway);
        else step_arrhythmia(h, e->airway, fdt, beta);
    } else {
        h->arrest_time += fdt;
        h->hr = 0.0f;
        step_sa_stun(h, fdt);
        /* Every minute without flow stuns the myocardium and scars a
         * little of it; compressions' coronary flow spares most of that. */
        const float starve = health_cpr_pumping(h) ? 0.4f : 1.0f;
        h->stun = minf(1.0f, h->stun + 0.05f * starve * fdt / 60.0f);
        h->scar = minf(1.0f, h->scar + 0.003f * starve * fdt / 60.0f);
        if (h->rhythm == RHYTHM_VF) step_vf(h, fdt);
        /* Pulseless VT degenerates into VF within a minute or two. */
        else if (h->rhythm == RHYTHM_PVT && frand(h) < 0.02f * fdt) {
            h->rhythm = RHYTHM_VF;
            h->vf_coarse = 1.0f;
            health_log(h, "Ventricular fibrillation!");
        }
    }

    step_breathing(h, e, arrest, awake, vo2_frac, hb, dt);
    step_tension(h, (float)dt);
    step_tamponade(h, (float)dt);
    step_infarct(h, (float)dt);
    step_rv(h, (float)dt);
    step_aorta(h, (float)dt);
    step_tdp(h, (float)dt, e->airway);
    step_troponin(h, (float)dt);

    step_brain(h, cao2_rel, dehyd, dt);

    organ_stress(h, dehyd, fdt);

    /* ---- slow processes on the survival clock: infection and healing */
    step_wounds(h, e, gh, dehyd);
    step_vte(h, gh, dehyd, walking(e, awake, lying));
    step_salts(h, gh);
    step_failure(h, gh, (float)dt);
    step_parts(h, e, dt, gh, awake);

    organ_recover(h, dehyd, gh);

    /* ---- death */
    /* The brain is the judge: a stopped heart, cold, heat or hunger kill by
     * starving it, so a body is dead when its brain is, and help that
     * comes in time still counts. Only bleeding has a line of its own. */
    if (h->blood < HEALTH_BLED_OUT * health_blood_normal(h)) die(h, DEATH_BLOOD_LOSS);
    else if (h->organ[ORG_BRAIN] <= 0.0f)
        die(h, h->ich > 20.0f ? DEATH_HEAD_INJURY : arrest ? h->cause : arrest_cause(h, e->airway));
    else if (dehyd >= 0.2f) die(h, DEATH_DEHYDRATION);

    write_samples(h, e, dt, art_s, pleth_s, ns);
}

/* -------------------------------------------------------------- limits */

health_senses health_get_senses(const health *h)
{
    health_senses v = {0};
    if (h->dead) return v;
    float beta = catechol_beta(h);
    float crash = h->crash * (1.0f - fclamp(beta / 0.4f, 0.0f, 1.0f));
    /* Muscles spent to the last of their reserve tremble too. */
    const float spent = 0.6f * ramp(1.0f - h->wbal / WPRIME, 0.7f, 1.0f);
    v.tremor = fclamp(maxf(maxf(maxf(0.8f * ramp(beta, 0.3f, 0.9f), 0.7f * crash),
                                maxf(0.5f * ramp(150.0f - h->glycogen, 0.0f, 150.0f), health_shivering(h))),
                           spent),
                      0.0f, 1.0f);
    v.sway = fclamp(1.4f * (1.0f - h->organ[ORG_BRAIN]) + (h->confusion > 0.0f ? 0.5f : 0.0f) +
                        (h->concussion > 0.0f ? 0.3f : 0.0f) + 0.8f * ramp(h->bac, 0.5f, 2.5f) +
                        0.4f * ramp(opioid_free(h), 15.0f, 40.0f),
                    0.0f, 1.0f);
    v.tunnel = maxf(maxf(ramp(beta, 0.6f, 0.95f), ramp(h->vagal, 0.3f, 0.8f)), /* greying out */
                    ramp(0.82f - h->brain_o2, 0.0f, 0.2f));
    v.sway = minf(1.0f, v.sway + 0.4f * h->vagal);
    /* Yellow comes from the bilirubin in the blood, so it arrives hours
     * after the liver is hurt and stays for days after it is better. */
    v.jaundice = fclamp((h->serum.bilirubin - 40.0f) / 120.0f, 0.0f, 1.0f);
    /* Post-concussion vision clears over the last two minutes of the
     * confusion; the eyes stop tracking together (double vision) only in
     * its first minutes, or once the blood alcohol passes about 2 per mille. */
    v.blur = fclamp(0.7f * ramp(h->confusion, 0.0f, 120.0f) + 1.2f * (1.0f - h->organ[ORG_BRAIN]) +
                        0.5f * ramp(h->bac, 1.0f, 3.0f),
                    0.0f, 1.0f);
    v.doubled = fclamp(0.8f * ramp(h->confusion, 60.0f, 300.0f) + 0.6f * ramp(h->bac, 2.0f, 3.5f), 0.0f, 1.0f);
    /* Below alert, reactions slow (to about a third of a second when
     * drowsy), hands miss what they reach for, feet catch, and the body
     * sways. */
    const float fog = 1.0f - ramp(h->level, 0.3f, 0.85f);
    v.lag = 0.35f * fog;
    v.drop = 0.5f * fog;
    v.stumble = 0.5f * fog;
    v.sway = minf(1.0f, v.sway + 0.6f * fog);
    v.blackout = fclamp(h->lapse / 0.3f, 0.0f, 1.0f);
    /* A retina short of oxygen loses colour first and then the edges of
     * the view, before the brain itself goes: the grey-out, tunnel vision
     * and black-out pilots describe under g. Drowsy lids let in less
     * light. */
    /* As it starves the senses go in order: colour, then sharpness, then
     * hearing, then light. The edge of the view goes as an uneven dark,
     * pulsing with what beat is left, and it pulls back for a moment when
     * a shock jolts the body. */
    const float b = h->brain_o2;
    v.grey = ramp(0.85f - b, 0.0f, 0.2f);
    v.blur = maxf(v.blur, ramp(0.7f - b, 0.0f, 0.15f));
    v.muffle = ramp(0.6f - b, 0.0f, 0.15f);
    v.ragged = ramp(0.75f - b, 0.0f, 0.3f);
    if (health_rhythm_perfusing(h->rhythm) && h->sbp > h->dbp + 1.0f) {
        const float p = h->art[(h->wave_pos + HEALTH_WAVE_LEN - 1) % HEALTH_WAVE_LEN];
        v.beat = fclamp((p - h->dbp) / (h->sbp - h->dbp), 0.0f, 1.0f);
    }
    v.dim = maxf(maxf(0.4f * fog, v.blackout), ramp(0.5f - b, 0.0f, 0.1f));
    if (!health_awake(h)) {
        /* Black, but for the glimpses: a dim, grey, blurred slit of the
         * world that closes again over its last fifth of a second. */
        const float open = fclamp(h->glimpse / 0.2f, 0.0f, 1.0f);
        v.dim = 1.0f - 0.6f * open;
        v.grey = maxf(v.grey, 0.7f);
        v.blur = maxf(v.blur, 0.8f);
        v.ragged = maxf(v.ragged, 1.0f - 0.5f * open);
        v.muffle = maxf(v.muffle, 0.8f);
        v.dream = ramp(0.2f - b, 0.0f, 0.15f);
    }
    if (h->defib.shocks > 0) v.ragged *= 1.0f - 0.4f * expf(-h->defib.since_shock / 1.5f);
    /* Coming round: light first, smeared and doubled, hands slow, clearing
     * over several seconds. The down time starts on the waking step. */
    if (health_awake(h) && h->woke_s < DOWN_S) {
        v.surface = expf(-h->woke_s / 3.0f);
        v.blur = maxf(v.blur, 0.8f * v.surface);
        v.doubled = maxf(v.doubled, 0.7f * v.surface);
        v.lag += 0.3f * v.surface;
    }
    return v;
}

health_limits health_get_limits(const health *h)
{
    health_limits l = {0.0f, 0, 0, 0, 0};
    if (h->dead || !health_awake(h) || h->lapse > 0.0f) return l;
    float leg[2] = {0};
    for (int k = 0; k < 2; k++) {
        const body_part *p = &h->part[BP_LLEG + k];
        float f = 1.0f;
        if (p->fracture) f = p->splinted ? 0.45f : 0.15f;
        f *= 1.0f - 0.6f * p->sprain * (p->splinted ? 0.5f : 1.0f);
        f *= 0.4f + 0.6f * p->integrity;
        f *= 1.0f - 0.6f * p->crush;
        if (p->burn >= 2) f *= 1.0f - 0.4f * p->burn_area; /* tight, raw skin over the joints */
        f *= health_spinal_strength(h, BP_LLEG + k);
        leg[k] = f;
    }
    /* A complete thoracic lesion leaves nothing below it to walk on; a
     * partial one leaves a share. The floor the old model put under a hurt
     * leg would let a paralysed body still shuffle. */
    float mob = sqrtf(leg[0] * leg[1]);
    mob = mob < 0.03f ? 0.0f : maxf(mob, 0.12f);
    float sys = 1.0f;
    float dehyd = dehydration(h);
    if (h->wbal < 0.05f * WPRIME) sys *= 0.55f;
    if (h->glycogen < 50.0f) sys *= 0.8f;
    if (dehyd > 0.1f) sys *= 0.6f;
    else if (dehyd > 0.06f) sys *= 0.85f;
    float v = h->blood / health_blood_normal(h);
    if (v < 0.65f) sys *= 0.5f;
    else if (v < 0.8f) sys *= 0.75f;
    if (h->sao2 < 0.85f) sys *= 0.7f;
    if (h->pain > 7.0f) sys *= 0.7f;
    if (health_impaired(h)) sys *= 0.7f;
    if (h->temp < 34.0f) sys *= 0.7f;
    /* A damaged heart cannot raise its output, a failing liver tires, and
     * a rush lends strength the crash after it takes back: to a fresh
     * body, not one whose reserve is already spent (hard exercise raises
     * adrenaline too). */
    float heart = h->organ[ORG_HEART], beta = catechol_beta(h);
    sys *= 0.5f + 0.5f * heart;
    if (h->organ[ORG_LIVER] < 0.5f) sys *= 0.85f;
    sys *= (1.0f - 0.3f * ramp(h->bac, 0.8f, 3.0f)) * (1.0f - 0.3f * ramp(opioid_free(h), 15.0f, 40.0f));
    sys *= 1.0f + 0.12f * beta * fclamp(2.0f * h->wbal / WPRIME - 1.0f, 0.0f, 1.0f) -
           0.2f * h->crash * (1.0f - fclamp(beta / 0.4f, 0.0f, 1.0f));
    sys *= 1.0f - 0.4f * h->anoxic;
    l.move_scale = mob * sys;
    if (h->vest.worn) l.move_scale *= 0.97f; /* about 2 kg on the chest */
    if (h->cpr.worn) l.move_scale *= 0.9f;   /* about 8 kg strapped round the chest */
    l.can_jump = leg[0] >= 0.6f && leg[1] >= 0.6f && h->wbal > 1500.0f && l.move_scale > 0.5f;
    l.can_sprint = mob > 0.85f && sys > 0.8f && h->wbal > 0.1f * WPRIME && h->pain < 7.0f && heart > 0.5f &&
                   h->anoxic < 0.4f;
    int arms_ok = 0;
    for (int k = BP_LARM; k <= BP_RARM; k++) {
        const body_part *p = &h->part[k];
        arms_ok += !(p->fracture && !p->splinted) && !p->dislocated && p->crush < 0.6f && p->crush_load <= 0.0f &&
                   health_spinal_strength(h, k) >= 0.30f;
    }
    l.can_act = arms_ok > 0;
    l.has_control = 1;
    return l;
}

/* -------------------------------------------------- debug injuries */

/* The 10 original --hurt names keep their exact parameters and parts:
 * changing them would change what a saved --hurt command line does.
 * Everything after "infection" is new, for the debug menu and for --hurt
 * to reach conditions that had no direct trigger before. */
const health_debug_kind HEALTH_DEBUG_KINDS[HEALTH_DEBUG_COUNT] = {
    {"bleed", "Bleeding (venous cut)", HDBG_ANY, BP_LLEG, -1},
    {"artery", "Arterial bleed", HDBG_ANY, BP_LLEG, -1},
    {"fracture", "Closed fracture", HDBG_ANY, BP_RARM, -1},
    {"open-fracture", "Open fracture", HDBG_ANY, BP_RLEG, -1},
    {"concussion", "Concussion", HDBG_HEAD, BP_HEAD, ORG_BRAIN},
    {"burn", "Burn (2nd degree)", HDBG_ANY, BP_LARM, -1},
    {"dislocation", "Dislocated shoulder", HDBG_ARM, BP_RARM, -1},
    {"abrasion", "Abrasion (road rash)", HDBG_ANY, BP_LLEG, -1},
    {"crush", "Crush injury", HDBG_ANY, BP_LLEG, -1},
    {"infection", "Infected wound", HDBG_ANY, BP_LARM, -1},
    {"burn1", "Burn (1st degree)", HDBG_ANY, BP_LARM, -1},
    {"burn3", "Burn (3rd degree)", HDBG_ANY, BP_LARM, -1},
    {"frostnip", "Frostnip", HDBG_ANY, BP_LARM, -1},
    {"frostbite", "Frostbite (superficial)", HDBG_ANY, BP_LARM, -1},
    {"deep-frostbite", "Frostbite (deep, frozen)", HDBG_ANY, BP_LARM, -1},
    {"hypothermia", "Hypothermia (core 33" DEG "C)", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"hyperthermia", "Hyperthermia (core 40.5" DEG "C)", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"pain", "Severe local pain", HDBG_ANY, BP_ABDOMEN, -1},
    {"shock", "Hypovolemic shock", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"sepsis", "Sepsis", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"vfib", "Cardiac arrest (V-fib)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"asystole", "Cardiac arrest (asystole)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"afib", "Atrial fibrillation", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"vtach", "Ventricular tachycardia", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"pvt", "Cardiac arrest (pulseless VT)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"pea", "Cardiac arrest (PEA)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"heart-block", "Complete heart block", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"crisis", "Hypertensive crisis (10 min)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"strain", "Strained heart (long crisis)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"drunk", "Drunk (2 g/L)", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"overdose", "Opioid overdose (60 mg)", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"faint", "Vasovagal faint", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"brain-damage", "Brain damage (hypoxic)", HDBG_SYSTEMIC, BP_HEAD, ORG_BRAIN},
    {"heart-damage", "Damaged heart muscle", HDBG_SYSTEMIC, BP_CHEST, ORG_HEART},
    {"lung-damage", "Damaged lungs", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"liver-failure", "Failing liver", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_LIVER},
    {"kidney-failure", "Failing kidneys", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_KIDNEYS},
    {"gut-damage", "Damaged gut", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_GUT},
    {"av-block-1", "AV block (first degree)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"wenckebach", "AV block (Wenckebach)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"mobitz-2", "AV block (Mobitz II)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"flutter", "Atrial flutter", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"wpw", "Accessory pathway (WPW)", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"svt", "Supraventricular tachycardia", HDBG_SYSTEMIC, BP_HEAD, ORG_HEART},
    {"shock-ac", "Electric shock (230 V, 1 s)", HDBG_SYSTEMIC, BP_LARM, -1},
    {"lightning", "Lightning strike", HDBG_SYSTEMIC, BP_LARM, -1},
    {"tension-ptx", "Tension pneumothorax", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"tamponade", "Stab into the heart (tamponade)", HDBG_SYSTEMIC, BP_CHEST, -1}, /* Heart's page is full */
    {"mi-lad", "Heart attack, front wall (LAD)", HDBG_SYSTEMIC, BP_CHEST, -1},
    {"mi-rca", "Heart attack, bottom wall (RCA)", HDBG_SYSTEMIC, BP_CHEST, -1},
    {"mi-lcx", "Heart attack, side wall (LCx)", HDBG_SYSTEMIC, BP_CHEST, -1},
    {"pe", "Clot in the lungs (massive)", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"dvt", "Clot in a leg's deep veins", HDBG_SYSTEMIC, BP_LLEG, -1},
    {"dissection", "Torn aorta (type A)", HDBG_SYSTEMIC, BP_CHEST, -1},
    {"dissection-b", "Torn aorta (type B)", HDBG_SYSTEMIC, BP_CHEST, -1},
    {"long-qt", "Low potassium, magnesium (long QT)", HDBG_SYSTEMIC, BP_HEAD, ORG_KIDNEYS}, /* Heart's page is full */
    {"trained", "Weeks of training", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"heart-failure", "Heart failure", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"aortic-stenosis", "Aortic stenosis (severe)", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"aortic-leak", "Aortic regurgitation", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"mitral-stenosis", "Mitral stenosis (severe)", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"mitral-leak", "Mitral regurgitation", HDBG_SYSTEMIC, BP_CHEST, ORG_LUNGS},
    {"spine", "Spinal cord injury (C5)", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"spine-t", "Spinal cord injury (T4)", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"spine-l", "Spinal cord injury (L2)", HDBG_SYSTEMIC, BP_HEAD, -1},
    {"cortex", "Brain: cortex destroyed", HDBG_SYSTEMIC, BP_HEAD, ORG_BRAIN},
    {"midbrain", "Brain: lesion below the midbrain", HDBG_SYSTEMIC, BP_HEAD, ORG_BRAIN},
    {"pons", "Brain: lesion below the pons", HDBG_SYSTEMIC, BP_HEAD, ORG_BRAIN},
    {"medulla", "Brain: the brainstem destroyed", HDBG_SYSTEMIC, BP_HEAD, ORG_BRAIN},
    {"starve", "Nothing left to burn", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_GUT},
    {"dehydrate", "Badly short of water", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_KIDNEYS},
    {"low-sugar", "Too much insulin", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_LIVER},
    {"acidosis", "Lactic acidosis", HDBG_SYSTEMIC, BP_CHEST, ORG_KIDNEYS},
    {"stone", "Kidney stone (renal colic)", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_KIDNEYS},
    {"kidney-infection", "Infection risen into a kidney", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_KIDNEYS},
    {"mushroom", "Amatoxin (death cap)", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_LIVER},
    {"liver-tear", "Torn liver", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_LIVER},
    {"appendicitis", "Appendicitis", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_GUT},
    {"obstruction", "Blocked bowel", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_GUT},
    {"food-poisoning", "Food poisoning", HDBG_SYSTEMIC, BP_ABDOMEN, ORG_GUT},
    {"hyperkalemia", "High potassium (6.5 mmol/L)", HDBG_SYSTEMIC, BP_CHEST, ORG_KIDNEYS},
    {"heat-stroke", "Heat stroke (core 40.5" DEG "C)", HDBG_SYSTEMIC, BP_HEAD, ORG_KIDNEYS},
};

int health_debug_find(const char *name)
{
    for (int i = 0; i < HEALTH_DEBUG_COUNT; i++)
        if (!strcmp(HEALTH_DEBUG_KINDS[i].name, name)) return i;
    return -1;
}

/* Sets a frostbite stage directly, through the same state step_frost
 * reads (freeze_time), so the result survives the next health_step
 * instead of being read back down to none. */
static void set_frostbite(health *h, int part, int stage)
{
    body_part *bp = &h->part[part];
    bp->freeze_time = stage == FROST_DEEP ? 1000.0f : (stage == FROST_SUPERFICIAL ? 300.0f : 20.0f);
    step_frost(h, part, 0.0f);
}

void health_injure(health *h, int kind, int part)
{
    if (h->dead || kind < 0 || kind >= HEALTH_DEBUG_COUNT) return;
    const health_debug_kind *k = &HEALTH_DEBUG_KINDS[kind];
    int p = k->default_part;
    if ((k->part_kind == HDBG_ANY && part >= 0 && part < BP_COUNT) || (k->part_kind == HDBG_ARM && is_arm(part)))
        p = part;
    switch (kind) {
    case 0: health_cut(h, p, 0.6f, 0, 0.3f); break;                    /* bleed */
    case 1: health_cut(h, p, 0.7f, 1, 0.2f); break;                    /* artery */
    case 2: health_break_bone(h, p, 0); break;                         /* fracture */
    case 3: health_break_bone(h, p, 1); break;                         /* open-fracture */
    case 4: health_blunt(h, BP_HEAD, 12.0); break;                     /* concussion */
    case 5: health_burn(h, p, 5.0); break;                             /* burn (2nd degree) */
    case 6: health_dislocate(h, p); break;                             /* dislocation */
    case 7: health_abrasion(h, p, 0.3f, 0.7f); break;                  /* abrasion */
    case 8: health_crush(h, p, 400.0, 600.0); break;                   /* crush */
    case 9:                                                            /* infection */
        if (h->wound_count < HEALTH_MAX_WOUNDS) {
            health_cut(h, p, 0.5f, 0, 0.9f);
            h->wounds[h->wound_count - 1].infection = 0.45f;
        }
        break;
    case 10: health_burn(h, p, 0.6); break;                            /* burn1 */
    case 11: health_burn(h, p, 2e4); break;                            /* burn3 */
    case 12: set_frostbite(h, p, FROST_NIP); break;                    /* frostnip */
    case 13: set_frostbite(h, p, FROST_SUPERFICIAL); break;            /* frostbite */
    case 14: set_frostbite(h, p, FROST_DEEP); break;                   /* deep-frostbite */
    case 15:                                                           /* hypothermia */
        h->temp = 33.0f;
        health_log(h, "Debug: hypothermia induced");
        break;
    case 16: /* hyperthermia */
        h->temp = 40.5f;
        health_log(h, "Debug: hyperthermia induced");
        break;
    case 17: h->part[p].pain_spike = 10.0f; break;                     /* pain */
    case 18:                                                           /* shock: sudden 45% blood loss */
        h->blood *= 0.55f;
        h->rbc *= 0.55f;
        h->shock_debt = maxf(h->shock_debt, 2.0f);
        health_log(h, "Debug: hypovolemic shock induced");
        break;
    case 19: /* sepsis */
        h->sepsis = maxf(h->sepsis, 0.7f);
        health_log(h, "Debug: sepsis induced");
        break;
    case 20: health_arrest(h, RHYTHM_VF); break;                       /* vfib */
    case 21: health_arrest(h, RHYTHM_ASYSTOLE); break;                 /* asystole */
    case 22: set_rhythm(h, RHYTHM_AF); break;
    case 23: set_rhythm(h, RHYTHM_VT); break;
    case 24: health_arrest(h, RHYTHM_PVT); break;
    case 25: health_arrest(h, RHYTHM_PEA); break;
    case 26: set_rhythm(h, RHYTHM_AVB3); break;
    case 27: /* crisis: a catecholamine surge, as from a phaeochromocytoma */
        h->surge = maxf(h->surge, 600.0f);
        h->surge_ng = CRISIS_NG_S;
        h->catechol = maxf(h->catechol, CRISIS_NG_S * ADR_HALF_S / 0.6931472f); /* the surge's plateau */
        health_log(h, "Debug: catecholamine surge");
        break;
    case 28: /* strain: the dose of about ten minutes of crisis */
        h->strain = maxf(h->strain, 10.0f);
        health_log(h, "Debug: strained heart");
        break;
    case 29: /* drunk: about seven drinks, absorbed */
        h->bac = maxf(h->bac, 2.0f);
        health_log(h, "Debug: drunk");
        break;
    case 30: /* overdose: six tablets' worth in the blood at once */
        h->opioid = maxf(h->opioid, 60.0f);
        health_log(h, "Debug: opioid overdose");
        break;
    case 31: /* faint */
        h->faint_drive = FAINT_S;
        health_log(h, "Debug: vasovagal reflex");
        break;
    case 32: /* brain-damage: what minutes without oxygen leave behind */
        h->organ[ORG_BRAIN] = minf(h->organ[ORG_BRAIN], 0.35f);
        health_log(h, "Debug: brain damage");
        break;
    case 33: /* heart-damage: what a large infarct leaves */
    case 34: /* lung-damage: contusion or smoke */
    case 35: /* liver-failure */
    case 36: /* kidney-failure */
    case 37: /* gut-damage: ischaemic bowel */
    {
        static const float LEFT[5] = {0.45f, 0.45f, 0.25f, 0.15f, 0.35f};
        const health_debug_kind *dk = &HEALTH_DEBUG_KINDS[kind];
        h->organ[dk->organ] = minf(h->organ[dk->organ], LEFT[kind - 33]);
        health_log(h, "Debug: %s", dk->label);
        break;
    }
    case 38: set_rhythm(h, RHYTHM_AVB1); break;
    case 39: set_rhythm(h, RHYTHM_WENCK); break;
    case 40: set_rhythm(h, RHYTHM_MOBITZ2); break;
    case 41: set_rhythm(h, RHYTHM_FLUTTER); break;
    case 42:
        h->base.accessory = 1;
        health_log(h, "Debug: accessory pathway (WPW)");
        break;
    case 43: set_rhythm(h, RHYTHM_SVT); break;
    case 44: health_electrocute(h, 230.0, 50.0, 1.0, p, SHOCK_FEET, 0); break; /* shock-ac */
    case 45: health_lightning(h, 2000.0, 2e-4, p, SHOCK_FEET); break; /* lightning */
    case 46: /* tension-ptx: a collapsed lung whose tear has become a valve */
        h->pneumothorax = maxf(h->pneumothorax, 0.4f);
        h->ptx_valve = PTX_VALVE;
        health_log(h, "Debug: tension pneumothorax");
        break;
    case 47: /* tamponade: a hole in the right ventricle, about 25 mL a minute */
        h->peri_leak = maxf(h->peri_leak, 0.05f);
        health_log(h, "Debug: stab into the heart");
        break;
    case 48: health_heart_attack(h, MI_LAD); break; /* mi-lad */
    case 49: health_heart_attack(h, MI_RCA); break; /* mi-rca */
    case 50: health_heart_attack(h, MI_LCX); break; /* mi-lcx */
    case 51: /* pe: a big piece of clot across both lungs' arteries */
        h->pe = maxf(h->pe, 0.8f);
        health_log(h, "Debug: clot in the lungs");
        break;
    case 52: /* dvt: a clot filling a leg's deep veins, ready to throw */
        h->dvt = maxf(h->dvt, 0.6f);
        h->dvt_leg = BP_LLEG;
        health_log(h, "Debug: clot in the left leg's deep veins");
        break;
    case 58: /* aortic-stenosis, aortic-leak, mitral-stenosis, mitral-leak */
    case 59:
    case 60:
    case 61:
        h->valve[kind - 58] = 0.8f;
        health_log(h, "Debug: a diseased valve");
        break;
    case 57: /* heart-failure: a weak ventricle, the salt and water it holds already held */
        h->hf = maxf(h->hf, 0.75f);
        h->blood = maxf(h->blood, 1.15f * health_blood_normal(h));
        health_log(h, "Debug: heart failure");
        break;
    case 56: /* trained: the heart and muscles of weeks of hard exercise */
        h->fitness = 1.0f;
        health_log(h, "Debug: trained");
        break;
    case 55: /* long-qt: a few days of diarrhoea and drink; torsades follows in a minute or so */
        h->potassium = minf(h->potassium, 2.5f);
        h->magnesium = minf(h->magnesium, 0.35f);
        h->tdp_risk = 0.0f;
        h->tdp_due = 0.02f;
        health_log(h, "Debug: low potassium and magnesium");
        break;
    case 53: /* dissection: type A, its flap across the right arm's artery */
    case 54: /* dissection-b: type B, across the left's */
        aorta_tear(h, kind == 53 ? AD_TYPE_A : AD_TYPE_B);
        if (h->ad_type != AD_NONE) h->ad_arm = kind == 53 ? BP_RARM : BP_LARM;
        break;
    case 62: health_spinal_injure(h, SPINE_C5, 1); break; /* spine */
    case 63: health_spinal_injure(h, SPINE_T4, 1); break; /* spine-t */
    case 64:
        health_spinal_injure(h, SPINE_L2, 1);
        break; /* spine-l */
    /* A lesion takes everything above it with it, and leaves the centres
     * below intact and driving: that is the whole point of the level.
     * Nothing here says what the limbs then do. */
    case 65: /* cortex */
    case 66: /* midbrain */
    case 67: /* pons */
    case 68: /* medulla */
    {
        /* The lowest centre each lesion reaches. */
        static const int LOWEST[] = {BR_CORTEX, BR_RED, BR_PONTINE, BR_MEDULLARY};
        for (int c = 0; c <= LOWEST[kind - 65]; c++) brain_injure(&h->mind, c, -1, 1.0f);
        health_log(h, "Debug: brain lesion");
        break;
    }
    /* These four start a process rather than setting its end: the body
     * walks into the state over minutes or hours from here, and can be
     * caught on the way. */
    case 69: /* starve: the stores all but gone, so it burns protein next */
        h->glycogen = 0.0f;
        h->fat = 300.0f;
        h->stomach_kcal = 0.0f;
        health_log(h, "Debug: nothing left to burn");
        break;
    case 70: /* dehydrate: a tenth of the body's water gone, and still losing */
        h->water = WATER_NORMAL * 0.9f;
        h->stomach_water = 0.0f;
        health_log(h, "Debug: badly short of water");
        break;
    case 71: /* low-sugar: insulin takes it away though the stores are full */
        h->insulin = 1.0f;
        health_log(h, "Debug: too much insulin");
        break;
    case 72: /* acidosis: acid faster than the liver and kidneys clear it */
        h->lactate = maxf(h->lactate, 12.0f);
        health_log(h, "Debug: lactic acidosis");
        break;
    case 73: /* stone: one well up the ureter, with its whole journey to go */
        h->stone = 1.0f;
        h->stone_wave = 0.0f;
        health_log(h, "Debug: a stone in the ureter");
        break;
    case 74: /* kidney-infection: enough to take hold */
        h->pyelo = maxf(h->pyelo, 0.3f);
        health_log(h, "Debug: infection in a kidney");
        break;
    case 75: /* mushroom: a full meal of them, and the clock starts */
        h->amatox = 1.0f;
        h->amatox_h = 0.0f;
        health_log(h, "Debug: a meal of death caps");
        break;
    case 77: /* appendicitis: it has started, and it is now a clock */
        h->appendix = maxf(h->appendix, 0.05f);
        health_log(h, "Debug: appendicitis");
        break;
    case 78: /* obstruction: nothing is passing */
        h->obstruct = maxf(h->obstruct, 0.8f);
        health_log(h, "Debug: a blocked bowel");
        break;
    case 79: /* food-poisoning: eaten, and the clock starts */
        h->food_poison = 1.0f;
        h->food_poison_h = 0.0f;
        health_log(h, "Debug: food poisoning");
        break;
    case 76: /* liver-tear: blunt trauma to the right upper abdomen */
        h->organ[ORG_LIVER] = minf(h->organ[ORG_LIVER], 0.55f);
        h->part[BP_ABDOMEN].internal = maxf(h->part[BP_ABDOMEN].internal, 22.0f);
        health_log(h, "Debug: a torn liver");
        break;
    case 80: /* hyperkalemia: high enough to show on the ECG, not to arrest */
        h->potassium = maxf(h->potassium, 6.5f);
        health_log(h, "Debug: high potassium");
        break;
    case 81: /* heat-stroke: at the core temperature where it runs away */
        h->temp = maxf(h->temp, 40.5f);
        h->water = minf(h->water, WATER_NORMAL * 0.93f); /* sweated out getting there */
        health_log(h, "Debug: heat stroke");
        break;
    default: break;
    }
}

static const char *const DEBUG_TARGETS[HDBG_TARGET_COUNT] = {"Head",      "Chest",     "Abdomen",   "Left arm",
                                                             "Right arm", "Left leg",  "Right leg", "Brain",
                                                             "Heart",     "Lungs",     "Liver",     "Kidneys",
                                                             "Gut",       "Whole body"};

const char *health_debug_target_name(int target)
{
    return target >= 0 && target < HDBG_TARGET_COUNT ? DEBUG_TARGETS[target] : "";
}

int health_debug_fits(int kind, int target)
{
    if (kind < 0 || kind >= HEALTH_DEBUG_COUNT || target < 0 || target >= HDBG_TARGET_COUNT) return 0;
    const health_debug_kind *k = &HEALTH_DEBUG_KINDS[kind];
    if (target < BP_COUNT) {
        if (k->part_kind == HDBG_ANY) return 1;
        if (k->part_kind == HDBG_ARM) return is_arm(target);
        return k->part_kind == HDBG_HEAD && target == BP_HEAD;
    }
    if (target < HDBG_TARGET_BODY) return k->organ == target - HDBG_TARGET_ORGAN;
    return k->part_kind == HDBG_SYSTEMIC && k->organ < 0;
}

int health_debug_target_part(int target) { return target >= 0 && target < BP_COUNT ? target : -1; }

static void cat(char *buf, size_t n, size_t *len, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 4, 5)))
#endif
    ;

void health_debug_describe(const health *h, int target, char *buf, size_t n)
{
    if (!buf || n == 0) return;
    buf[0] = '\0';
    size_t len = 0;
    if (target < 0 || target >= HDBG_TARGET_COUNT) return;
    if (target == HDBG_TARGET_BODY) {
        cat(buf, n, &len, "HR %.0f  BP %.0f/%.0f  SpO2 %d%%  core %.1f" DEG "C  blood %.2f L", (double)h->hr,
            (double)h->sbp, (double)h->dbp, health_spo2_reading(h), (double)h->temp, (double)h->blood);
        if (h->spine_level != SPINE_NONE)
            cat(buf, n, &len, "  %s spinal cord injury", h->spine_complete ? "complete" : "incomplete");
        return;
    }
    if (target >= HDBG_TARGET_ORGAN) {
        cat(buf, n, &len, "%s: function %.0f%%", DEBUG_TARGETS[target],
            100.0 * (double)h->organ[target - HDBG_TARGET_ORGAN]);
        return;
    }
    const body_part *bp = &h->part[target];
    float bleed = bp->internal;
    for (int i = 0; i < h->wound_count; i++)
        if (h->wounds[i].part == target) bleed += h->wounds[i].bleed;
    if (bleed > 0.5f) cat(buf, n, &len, "bleeding %.0f mL/min  ", (double)bleed);
    if (bp->fracture != FX_NONE) cat(buf, n, &len, "%s fracture  ", bp->fracture == FX_OPEN ? "open" : "closed");
    if (bp->dislocated != DISLOC_NONE) cat(buf, n, &len, "dislocated  ");
    if (bp->integrity < 0.9f) cat(buf, n, &len, "bruised (%.0f%%)  ", 100.0 * (double)bp->integrity);
    if (bp->burn > 0) cat(buf, n, &len, "burn (degree %d)  ", (int)bp->burn);
    if (bp->frost != FROST_NONE) cat(buf, n, &len, "frostbite  ");
    if (bp->crush > 0.05f) cat(buf, n, &len, "crushed  ");
    if (maxf(bp->pain, bp->pain_spike) > 1.0f)
        cat(buf, n, &len, "pain %.0f/10", (double)maxf(bp->pain, bp->pain_spike));
    if (len == 0) cat(buf, n, &len, "intact");
}

int health_debug_severity(const health *h, int target)
{
    if (target < 0 || target >= HDBG_TARGET_COUNT) return 0;
    if (target == HDBG_TARGET_BODY) {
        const float bn = health_blood_normal(h);
        if (!health_rhythm_perfusing(h->rhythm) || h->blood < bn * 0.7f) return 3;
        if (h->blood < bn * 0.85f || h->temp < 35.0f || h->temp > 39.0f || h->sepsis > 0.3f) return 2;
        return h->sepsis > 0.05f || h->bac > 0.5f || h->opioid > 10.0f || h->rhythm != RHYTHM_SINUS ? 1 : 0;
    }
    if (target >= HDBG_TARGET_ORGAN) {
        float f = h->organ[target - HDBG_TARGET_ORGAN];
        return f < 0.3f ? 3 : f < 0.6f ? 2 : f < 0.9f ? 1 : 0;
    }
    const body_part *bp = &h->part[target];
    float bleed = bp->internal;
    for (int i = 0; i < h->wound_count; i++)
        if (h->wounds[i].part == target) bleed += h->wounds[i].bleed;
    /* An arterial bleed empties the body in minutes; deep frostbite and
     * an open fracture cost the limb. */
    if (bleed > 50.0f || bp->fracture == FX_OPEN || bp->burn >= 3 || bp->frost == FROST_DEEP || bp->crush > 0.3f)
        return 3;
    if (bleed > 5.0f || bp->fracture != FX_NONE || bp->dislocated != DISLOC_NONE || bp->burn >= 2 ||
        bp->frost != FROST_NONE || bp->crush > 0.05f)
        return 2;
    return bleed > 0.5f || bp->burn > 0 || maxf(bp->pain, bp->pain_spike) > 1.0f || bp->integrity < 0.9f ? 1 : 0;
}

/* ------------------------------------------------------------- display */

int health_spo2_reading(const health *h)
{
    if (h->dead || !health_rhythm_perfusing(h->rhythm) || h->sbp - h->dbp < 10.0f || h->map < 35.0f) return -1;
    return (int)lroundf(fclamp(h->spo2_shown, 0.0f, 1.0f) * 100.0f);
}

float health_hydration(const health *h) { return fclamp(1.0f - dehydration(h) / 0.15f, 0.0f, 1.0f); }

float health_hunger(const health *h)
{
    return fclamp(1.5f * (1.0f - h->glycogen / GLYCOGEN_MAX) - h->stomach_kcal / 800.0f, 0.0f, 1.0f);
}

float health_stamina(const health *h) { return h->wbal / WPRIME; }

static void cat(char *buf, size_t n, size_t *len, const char *fmt, ...)
{
    if (*len >= n) return;
    va_list ap;
    va_start(ap, fmt);
    int w = vsnprintf(buf + *len, n - *len, fmt, ap);
    va_end(ap);
    if (w > 0) *len += (size_t)w < n - *len ? (size_t)w : n - *len - 1;
}

/* A status line built from comma-separated findings; sev is the worst. */
typedef struct {
    char *buf;
    size_t n, len;
    int sev;
} status_text;

static void status_add(status_text *s, int sev, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

static void status_add(status_text *s, int sev, const char *fmt, ...)
{
    if (s->len) cat(s->buf, s->n, &s->len, ", ");
    char item[96] = {0};
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(item, sizeof item, fmt, ap);
    va_end(ap);
    cat(s->buf, s->n, &s->len, "%s", item);
    if (sev > s->sev) s->sev = sev;
}

/* Bones, joints and weight on the part. */
static void status_structure(const health *h, int part, status_text *s)
{
    const body_part *p = &h->part[part];
    if (p->crush_load > 0.0f) status_add(s, part == BP_CHEST ? 3 : 2, "pinned under %.0f kg", (double)p->crush_load);
    if (p->fracture)
        status_add(s, 2, "%s fracture%s", p->fracture == FX_OPEN ? "open" : "closed", p->splinted ? " (splinted)" : "");
    if (p->dislocated) status_add(s, 2, "dislocated %s", p->dislocated == DISLOC_ELBOW ? "elbow" : "shoulder");
    if (p->sprain > 0.05f) status_add(s, 1, "sprain%s", p->splinted ? " (braced)" : "");
    if ((is_arm(part) || is_leg(part)) && h->spine_level != SPINE_NONE) {
        const float strength = health_spinal_strength(h, part);
        if (strength < 0.05f) status_add(s, 2, "paralysed (%s injury)", health_spine_name(h->spine_level));
        else if (strength < 0.85f) status_add(s, 1, "weak (%s injury)", health_spine_name(h->spine_level));
    }
}

/* Cuts, grazes, burns, cold injury and infection. */
static void status_wounds(const health *h, int part, status_text *s)
{
    const body_part *p = &h->part[part];
    float bleed = 0.0f, inf = 0.0f;
    int wounds = 0, grazes = 0, bandaged = 0, arterial = 0, burn_dressed = 0;
    for (int i = 0; i < h->wound_count; i++) {
        const wound *w = &h->wounds[i];
        if (w->part != part) continue;
        inf = maxf(inf, w->infection);
        if (w->kind == WOUND_BURN || w->kind == WOUND_FROSTBITE) {
            burn_dressed |= w->kind == WOUND_BURN && w->bandage != 0;
            continue; /* named below */
        }
        wounds++;
        grazes += w->kind == WOUND_ABRASION;
        bleed += w->bleed;
        bandaged += w->bandage != 0;
        arterial |= w->arterial && w->bleed > 20.0f;
    }
    if (p->burn)
        status_add(s, p->burn == 3 || h->burn_tbsa > 15.0f ? 3 : p->burn, "%s-degree burn, %.0f%% of body%s",
                   ordinal(p->burn), (double)fmaxf(1.0f, p->burn_area * NINES[part] * 100.0f),
                   burn_dressed ? " (dressed)" : "");
    static const char *const FROST[] = {"", "frostnip", "frostbite", "deep frostbite"};
    if (p->frost) status_add(s, p->frost, "%s", FROST[p->frost]);
    else if (p->skin < 12.0f) status_add(s, 1, "numb with cold (%.0f" DEG "C)", (double)p->skin);
    if (wounds) {
        char what[48] = {0}, extra[48] = "";
        if (wounds == 1) snprintf(what, sizeof what, "%s", arterial ? "cut artery" : (grazes ? "abrasion" : "wound"));
        else if (grazes == wounds) snprintf(what, sizeof what, "%d abrasions", wounds);
        else snprintf(what, sizeof what, "%d wounds%s", wounds, arterial ? ", artery" : "");
        if (bleed >= 1.0f) snprintf(extra, sizeof extra, " bleeding %.0f mL/min", (double)bleed);
        status_add(s, bleed > 30.0f || arterial ? 3 : 1, "%s%s%s", what, extra,
                   bandaged ? (bandaged == wounds ? " (dressed)" : " (partly dressed)") : "");
    }
    if (inf > 0.1f)
        status_add(s, inf > 0.6f ? 3 : 2, "%s infection", inf > 0.6f ? "severe" : (inf > 0.3f ? "spreading" : "early"));
}

/* Bleeding inside, crushed muscle and bruising. */
static void status_tissue(const health *h, int part, status_text *s)
{
    const body_part *p = &h->part[part];
    if (p->internal > 1.0f)
        status_add(s, p->internal > 20.0f ? 3 : 2, "internal bleeding %.0f mL/min", (double)p->internal);
    /* Tension's signs, as a rescuer finds them: the neck veins fill as
     * the heart can't take their blood, and late the windpipe is pushed
     * aside. */
    if (part == BP_CHEST && h->ptx_tension > 15.0f) status_add(s, 3, "windpipe shifted");
    if (part == BP_CHEST && (h->ptx_tension > 6.0f || h->cv.p_peri > 5.0f || h->pe > 0.35f))
        status_add(s, 2, "neck veins full");
    if (part == h->dvt_leg && h->dvt > 0.3f) status_add(s, 2, "calf swollen, tender");
    if ((part == BP_LLEG || part == BP_RLEG) && h->hf > 0.25f && h->blood > 1.06f * health_blood_normal(h))
        status_add(s, 1, "ankles swollen");
    if (part == BP_CHEST && h->ad_type != AD_NONE) status_add(s, 3, "tearing pain to back");
    /* The two arms' pressures differ when the flap narrows one artery. */
    if (is_arm(part) && h->ad_type != AD_NONE && h->ad_arm) {
        float sys = 0.0f, dia = 0.0f;
        health_arm_bp(h, part, &sys, &dia);
        status_add(s, part == h->ad_arm ? 2 : 1, "%sBP %.0f/%.0f", part == h->ad_arm ? "weak pulse, " : "", (double)sys,
                   (double)dia);
    }
    /* Blood around the heart muffles its sounds (Beck's triad, with the
     * full neck veins and the falling pressure). */
    if (part == BP_CHEST && h->peri_ml > 100.0f) status_add(s, 2, "heart sounds muffled");
    if (p->crush > 0.05f) status_add(s, p->crush > 0.5f ? 3 : 2, "crushed muscle %.0f%%", (double)(p->crush * 100.0f));
    else if (p->integrity < 0.95f)
        status_add(s, p->integrity < 0.3f ? 2 : 1, "%s", p->integrity < 0.5f ? "badly bruised" : "bruised");
}

int health_part_status(const health *h, int part, char *buf, size_t n)
{
    status_text s = {buf, n, 0, 0};
    buf[0] = 0;
    status_structure(h, part, &s);
    status_wounds(h, part, &s);
    status_tissue(h, part, &s);
    if (!s.len) cat(buf, n, &s.len, "OK");
    return s.sev;
}

int health_organ_status(const health *h, int organ, char *buf, size_t n)
{
    float f = h->organ[organ];
    const char *s = NULL;
    int sev = f > 0.85f ? 0 : (f > 0.6f ? 1 : (f > 0.3f ? 2 : 3));
    switch (organ) {
    case ORG_BRAIN:
        if (h->icp > 25.0f) {
            s = "raised pressure";
            sev = 3;
        } else if (!health_awake(h)) {
            s = "unresponsive";
            sev = sev > 2 ? sev : 2;
        } else if (health_impaired(h)) {
            s = h->concussion > 0 || h->confusion > 0 ? "concussed" : "confused";
            sev = sev > 1 ? sev : 1;
        } else s = f > 0.85f ? "normal" : "damaged";
        break;
    case ORG_HEART:
        /* 14 characters at most: the panel's organ column. */
        if (h->rhythm == RHYTHM_VF) {
            s = "FIBRILLATING";
            sev = 3;
        } else if (h->rhythm == RHYTHM_ASYSTOLE) {
            s = "STOPPED";
            sev = 3;
        } else if (h->tdp) {
            s = "TORSADES";
            sev = 3;
        } else if (h->rhythm == RHYTHM_PVT) {
            s = "PULSELESS VT";
            sev = 3;
        } else if (h->rhythm == RHYTHM_PEA) {
            s = "NO OUTPUT: PEA";
            sev = 3;
        } else if (h->rhythm == RHYTHM_VT) {
            s = "V-tachycardia";
            sev = 3;
        } else if (h->rhythm == RHYTHM_AVB3) {
            s = "heart block";
            sev = sev > 2 ? sev : 2;
        } else if (h->rhythm == RHYTHM_WENCK || h->rhythm == RHYTHM_MOBITZ2) {
            s = "dropping beats";
            sev = sev > 2 ? sev : 2;
        } else if (h->rhythm == RHYTHM_AVB1) {
            s = "slow AV node";
            sev = sev > 1 ? sev : 1;
        } else if (h->rhythm == RHYTHM_AF) {
            s = "irregular (AF)";
            sev = sev > 2 ? sev : 2;
        } else if (h->rhythm == RHYTHM_FLUTTER) {
            s = "flutter";
            sev = sev > 2 ? sev : 2;
        } else if (h->rhythm == RHYTHM_SVT) {
            s = "racing (SVT)";
            sev = sev > 2 ? sev : 2;
        } else if (mi_shut(h)) {
            s = h->mi_artery == MI_LAD ? "INFARCT: LAD" : h->mi_artery == MI_RCA ? "INFARCT: RCA" : "INFARCT: LCx";
            sev = 3;
        } else if (h->ischemia > 1.0f) {
            s = "ischaemic";
            sev = sev > 2 ? sev : 2;
        } else if (h->potassium > 6.0f) {
            s = "high potassium";
            sev = sev > 2 ? sev : 2;
        } else if (health_qtc(h) > 0.5f) {
            s = "long QT";
            sev = sev > 2 ? sev : 2;
        } else if (h->hf > 0.3f) {
            s = "failing";
            sev = sev > 2 ? sev : 2;
        } else if (valve_worst(h) >= 0) {
            static const char *const LESION[CV_COUNT] = {"aortic stenosis", "aortic leak", "mitral stenosis",
                                                         "mitral leak"};
            s = LESION[valve_worst(h)];
            sev = sev > 1 ? sev : 1;
        } else if (h->strain > 4.0f) {
            s = "strained";
            sev = sev > 1 ? sev : 1;
        } else if (f <= 0.85f) {
            s = "weakened";
        } else s = h->fitness > 0.5f ? "sinus, trained" : "sinus rhythm";
        break;
    case ORG_LUNGS:
        if (h->ptx_tension > 5.0f) {
            s = "UNDER TENSION";
            sev = 3;
        } else if (h->pe > 0.08f) {
            s = h->pe > 0.3f ? "CLOT (embolism)" : "clot (embolism)";
            sev = h->pe > 0.3f ? 3 : 2;
        } else if (h->pneumothorax > 0.05f) {
            s = "partly collapsed";
            sev = sev > 2 ? sev : 2;
        } else if (h->lung_water > 0.05f) {
            s = h->hf > 0.2f ? "wet (failing heart)" : "water inhaled";
            sev = sev > 2 ? sev : 2;
        } else if (!h->breathing) {
            s = "not breathing";
            sev = 3;
        } else s = f > 0.85f ? "clear" : "contused";
        break;
    case ORG_KIDNEYS:
        if (h->myoglobin > 2.0f) {
            s = f > 0.3f ? "myoglobin, dark urine" : "failing (myoglobin)";
            sev = sev > 2 ? sev : 2;
        } else s = f > 0.85f ? "normal" : (f > 0.3f ? "injured" : "failing");
        break;
    default: s = f > 0.85f ? "normal" : (f > 0.3f ? "injured" : "failing"); break;
    }
    snprintf(buf, n, "%3.0f%%  %s", (double)(f * 100.0f), s);
    return sev;
}

/* ---------------------------------------------------------------- network */

#define H(f) WIRE_F32(health, f)
#define HD(f) WIRE_F64(health, f)
#define HI(f) WIRE_I32(health, f)
static const wire_field HEALTH_FIELDS[] = {
    H(organ[0]),
    H(organ[1]),
    H(organ[2]),
    H(organ[3]),
    H(organ[4]),
    H(organ[5]),
    WIRE_I32R(health, wound_count, 0, HEALTH_MAX_WOUNDS),
    H(blood),
    H(rbc),
    H(water),
    H(stomach_water),
    H(stomach_kcal),
    H(glycogen),
    H(fat),
    H(bleed_ext),
    H(bleed_int),
    H(hr),
    H(sv),
    H(co),
    H(svr),
    H(map),
    H(sbp),
    H(dbp),
    H(symp),
    H(ischemia),
    H(strain),
    H(catechol),
    H(surge),
    H(surge_ng),
    WIRE_I32R(health, rhythm, 0, RHYTHM_COUNT - 1),
    H(sa_reserve),
    H(arrest_time),
    H(vf_coarse),
    H(cpr_since),
    HI(last_beat_pvc),
    HD(last_r),
    HD(prev_r),
    HD(next_r),
    WIRE_I32R(health, defib.phase, DEFIB_OFF, DEFIB_SYNC),
    WIRE_I32R(health, defib.seen, -1, RHYTHM_COUNT - 1),
    HI(defib.advice),
    HI(defib.shocks),
    H(defib.timer),
    H(defib.joules),
    H(defib.since_shock),
    WIRE_I32R(health, defib.knob, DEFIB_KNOB_AED, DEFIB_KNOB_PACE),
    WIRE_I32R(health, defib.sync, 0, 1),
    H(defib.dial),
    H(defib.pace_ma),
    H(defib.pace_rate),
    WIRE_I32R(health, vest.worn, 0, 1),
    H(vest.fitting),
    WIRE_I32R(health, vest.queued, 0, TREAT_COUNT),
    H(vest.wait),
    WIRE_I32R(health, cpr.worn, 0, 1),
    H(cpr.fitting),
    WIRE_I32R(health, cpr.running, 0, 1),
    WIRE_I32R(health, cpr.depth, CPR_SHALLOW, CPR_DEEP),
    H(cpr.interval),
    HD(cpr.t0),
    H(stun),
    H(scar),
    H(rosc),
    H(brain_flow),
    H(plasma_deficit),
    /* The heart view needs the chambers' sizes and the flow through each
     * valve; the rest of the circuit stays on the authority. */
    HD(cv.v[CC_RA]),
    HD(cv.v[CC_RV]),
    HD(cv.v[CC_LA]),
    HD(cv.v[CC_LV]),
    HD(cv.v0[CC_RA]),
    HD(cv.v0[CC_RV]),
    HD(cv.v0[CC_LA]),
    HD(cv.v0[CC_LV]),
    H(cv.q_tv),
    H(cv.q_pv),
    H(cv.q_mv),
    H(cv.q_ao),
    HD(cond.t_atria),
    HD(cond.t_vent),
    HD(cond.last_pace),
    WIRE_I32R(health, cond.paced, 0, 1),
    H(rr),
    H(breath_phase),
    HI(breathing),
    H(o2_store),
    H(pao2),
    H(sao2),
    H(spo2_shown),
    H(paco2),
    H(etco2),
    H(lung_water),
    H(pneumothorax),
    H(ptx_tension),
    WIRE_I32R(health, ptx_valve, PTX_NONE, PTX_VENTED),
    H(peri_ml),
    H(peri_leak),
    WIRE_I32R(health, mi_artery, MI_NONE, MI_COUNT - 1),
    WIRE_I32R(health, mi_open, 0, 1),
    H(mi_min),
    H(mi_open_min),
    H(mi_dead),
    H(trop_injury),
    H(trop_cells),
    H(trop_lymph),
    H(troponin),
    H(dvt),
    H(pe),
    H(still_h),
    WIRE_I32R(health, dvt_leg, BP_HEAD, BP_COUNT - 1),
    H(pa_peak),
    H(rv_isch),
    WIRE_I32R(health, ad_type, AD_NONE, AD_COUNT - 1),
    WIRE_I32R(health, ad_arm, 0, BP_COUNT - 1),
    WIRE_I32R(health, ad_burst, 0, 1),
    H(ad_min),
    H(ad_extent),
    H(vte_risk),
    H(vte_due),
    H(ad_risk),
    H(ad_due),
    H(apnea_time),
    H(gasp_timer),
    H(power),
    H(vo2),
    H(wbal),
    H(lactate),
    H(shock_debt),
    H(temp),
    H(vaso),
    H(pressor),
    H(sweat_w),
    H(sweat_acc),
    H(wet),
    H(heat_loss),
    H(burn_tbsa),
    H(air_temp),
    H(radiant),
    HI(in_fire),
    H(reperfused),
    H(myoglobin),
    H(potassium),
    H(magnesium),
    H(mg_given),
    WIRE_I32R(health, tdp, 0, 1),
    H(tdp_risk),
    H(tdp_due),
    H(fitness),
    H(hf),
    H(valve[0]),
    H(valve[1]),
    H(valve[2]),
    H(valve[3]),
    H(ppv),
    H(orth_risk),
    H(orth_due),
    H(upright_s),
    H(shiver),
    H(brain_o2),
    H(ich),
    H(ich_rate),
    H(icp),
    H(concussion),
    H(confusion),
    H(anoxic),
    H(brain_ref),
    H(woke_s),
    WIRE_I32R(health, spine_level, 0, SPINE_S5),
    WIRE_I32R(health, spine_complete, 0, 1),
    H(spine_shock),
    H(pain),
    H(painkiller),
    H(pk_load),
    H(hepatotox),
    H(gut_upset),
    H(crash),
    H(pain_ref),
    H(opioid_gut),
    H(opioid),
    H(naloxone),
    H(alcohol_gut),
    H(bac),
    H(drink_load),
    H(vagal),
    H(faint_drive),
    H(blood_seen),
    H(down),
    H(tongue),
    H(leg_pool),
    H(level),
    H(lapse),
    H(glimpse),
    H(empty_t),
    H(fear),
    H(fear_ref),
    H(dark),
    H(antibiotic),
    H(sepsis),
    WIRE_I32R(health, conscious, CONS_UNCONSCIOUS, CONS_ALERT),
    HI(dead),
    WIRE_I32R(health, cause, DEATH_NONE, DEATH_OVERDOSE),
    H(hurt_flash),
    H(pace_twitch),
    H(wake_flash),
    HD(t),
    WIRE_U32(health, rng),
    H(base.hr_rest),
    H(base.map_set),
    H(base.pain_gain),
    H(base.clot_gain),
    H(base.metab_gain),
    H(base.cold_bias),
    H(base.heart_size),
    H(base.art_stiff),
    H(base.blood_per_kg),
    H(base.baro_gain),
    H(base.venous_tone),
    H(base.symp_noise),
    H(base.hr_max),
    H(base.mass),
    HI(base.vary),
    WIRE_U32(health, vrng),
    H(rr_noise),
    H(spo2_noise),
    WIRE_I32R(health, wave_pos, 0, HEALTH_WAVE_LEN - 1),
    H(wave_acc),
    H(log_age[0]),
    H(log_age[1]),
    H(log_age[2]),
    H(log_age[3]),
    H(log_age[4]),
    /* The chemistry and the motor centres, last so the fields before
     * them keep their places in the message. */
    H(serum.glucose),
    H(serum.bicarb),
    H(serum.urine),
    H(serum.creatinine),
    H(serum.bilirubin),
    H(serum.clotting),
    H(insulin),
    H(stone),
    H(stone_wave),
    H(pyelo),
    H(amatox),
    H(amatox_h),
    H(appendix),
    H(peritonitis),
    H(obstruct),
    H(food_poison),
    H(food_poison_h),
    H(mind.ok[0][0]),
    H(mind.ok[0][1]),
    H(mind.ok[1][0]),
    H(mind.ok[1][1]),
    H(mind.ok[2][0]),
    H(mind.ok[2][1]),
    H(mind.ok[3][0]),
    H(mind.ok[3][1]),
    H(mind.ok[4][0]),
    H(mind.ok[4][1]),
};
#undef H
#undef HD
#undef HI

#define P(f) WIRE_F32(body_part, f)
static const wire_field PART_FIELDS[] = {
    P(integrity),
    WIRE_U8R(body_part, fracture, FX_NONE, FX_OPEN),
    WIRE_U8(body_part, splinted),
    WIRE_U8R(body_part, dislocated, DISLOC_NONE, DISLOC_ELBOW),
    P(fracture_heal),
    P(sprain),
    P(internal),
    P(pain),
    P(pain_spike),
    P(skin),
    P(surface),
    P(burn_omega),
    P(burn_area),
    P(burn_age),
    P(cool_time),
    WIRE_U8R(body_part, burn, 0, 3),
    WIRE_U8(body_part, burn_cooled),
    WIRE_U8R(body_part, frost, FROST_NONE, FROST_DEEP),
    P(freeze_time),
    P(frost_heal),
    P(crush),
    P(crush_released),
    P(crush_load),
    P(crush_next),
};
#undef P

#define W(f) WIRE_F32(wound, f)
static const wire_field WOUND_FIELDS[] = {
    WIRE_U8R(wound, part, 0, BP_COUNT - 1),
    WIRE_U8R(wound, kind, WOUND_CUT, WOUND_FROSTBITE),
    WIRE_U8R(wound, bandage, BANDAGE_NONE, BANDAGE_IMPROVISED),
    WIRE_U8(wound, arterial),
    W(depth),
    W(bleed0),
    W(bleed),
    W(clot),
    W(contamination),
    W(infection),
    W(closure),
    W(bandage_age),
    W(area),
};
#undef W

#define NFIELDS(t) (sizeof(t) / sizeof((t)[0]))

/* The newest HEALTH_NET_WAVE samples of a trace, oldest first. */
static void put_wave(wire_w *w, const float *ring, int pos)
{
    for (int i = HEALTH_NET_WAVE; i > 0; i--) wire_f32(w, ring[(pos - i + HEALTH_WAVE_LEN) % HEALTH_WAVE_LEN]);
}

static void get_wave(wire_r *r, float *ring, int pos)
{
    for (int i = HEALTH_NET_WAVE; i > 0; i--) ring[(pos - i + HEALTH_WAVE_LEN) % HEALTH_WAVE_LEN] = wire_get_f32(r);
}

size_t health_encode(const health *h, uint8_t *out, size_t cap)
{
    wire_w w = wire_writer(out, cap);
    wire_put_fields(&w, h, HEALTH_FIELDS, NFIELDS(HEALTH_FIELDS));
    for (int i = 0; i < BP_COUNT; i++) wire_put_fields(&w, &h->part[i], PART_FIELDS, NFIELDS(PART_FIELDS));
    for (int i = 0; i < h->wound_count && i < HEALTH_MAX_WOUNDS; i++)
        wire_put_fields(&w, &h->wounds[i], WOUND_FIELDS, NFIELDS(WOUND_FIELDS));
    for (int i = 0; i < HEALTH_LOG; i++) wire_str(&w, h->log[i], sizeof h->log[i] - 1);
    put_wave(&w, h->ecg, h->wave_pos);
    put_wave(&w, h->art, h->wave_pos);
    put_wave(&w, h->pleth, h->wave_pos);
    put_wave(&w, h->capno, h->wave_pos);
    return w.bad ? 0 : w.len;
}

int health_decode(health *h, const uint8_t *in, size_t len)
{
    /* Too big for the stack; the older trace samples carry over from h. */
    health *t = mem_alloc(sizeof *t);
    memcpy(t, h, sizeof *t);
    memset(t->wounds, 0, sizeof t->wounds);
    wire_r r = wire_reader(in, len);
    wire_get_fields(&r, t, HEALTH_FIELDS, NFIELDS(HEALTH_FIELDS));
    for (int i = 0; i < BP_COUNT; i++) wire_get_fields(&r, &t->part[i], PART_FIELDS, NFIELDS(PART_FIELDS));
    for (int i = 0; i < t->wound_count && !r.bad; i++)
        wire_get_fields(&r, &t->wounds[i], WOUND_FIELDS, NFIELDS(WOUND_FIELDS));
    for (int i = 0; i < HEALTH_LOG; i++) wire_get_str(&r, t->log[i], sizeof t->log[i]);
    if (!r.bad) {
        get_wave(&r, t->ecg, t->wave_pos);
        get_wave(&r, t->art, t->wave_pos);
        get_wave(&r, t->pleth, t->wave_pos);
        get_wave(&r, t->capno, t->wave_pos);
    }
    int ok = !r.bad && r.pos == len;
    if (ok) memcpy(h, t, sizeof *h);
    mem_free(t);
    return ok ? 0 : -1;
}

float health_blood_normal(const health *h) { return h->base.blood_per_kg * 75.0f / 1000.0f; }

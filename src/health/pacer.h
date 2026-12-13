/* The defibrillator's transcutaneous pacer: what its pulses do to a body,
 * as numbers. Pads on the chest send a current pulse at a set rate,
 * held back while the heart beats on its own faster than that (demand
 * pacing); a pulse past the heart's capture threshold fires the
 * ventricles. The chest's skeletal muscle is captured at a far lower
 * current than the heart, so every pulse jerks the chest wall and hurts
 * (CREDITS.md, Research: transcutaneous pacing).
 *
 * It holds the device's ranges, the threshold and the muscle's response.
 * When a pulse goes is conduction.c's, and what it does to the body
 * health.c's; it knows nothing of either's state. */
#ifndef HM_PACER_H
#define HM_PACER_H

#define PACER_RATE_MIN 30.0f  /* ppm */
#define PACER_RATE_MAX 180.0f
#define PACER_RATE_STEP 10.0f
#define PACER_RATE_START 70.0f
#define PACER_MA_MAX 140.0f   /* mA */
#define PACER_MA_STEP 5.0f

/* What raises the current a heart needs, besides its size. */
typedef struct {
    float mass;      /* kg, the whole body: a bigger chest puts the heart further from the pads */
    float ischemia;  /* the myocardium's oxygen debt (health.h) */
    float potassium; /* mmol/L */
    float lactate;   /* mmol/L */
    float stun, scar; /* 0..1 of the myocardium */
} pacer_heart;

/* mA a pulse needs to fire this heart's ventricles. */
float pacer_threshold(const pacer_heart *p);

/* The next current or rate a press reaches from ma or rate, dir +-1 (0
 * snaps to the nearest step within the range). */
float pacer_step_ma(float ma, int dir);
float pacer_step_rate(float rate, int dir);

/* 0..1, how hard a pulse of ma jerks the chest's muscles. */
float pacer_twitch(float ma);

/* 0..10, the pain one pulse of ma gives someone awake to feel it. */
float pacer_pain(float ma);

#endif

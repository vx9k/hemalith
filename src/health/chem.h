/* The body's chemistry: the sugar the liver holds up, the acid the
 * kidneys and the lungs balance between them, and what either organ
 * fails to clear when it is hurt.
 *
 * These are the numbers every illness of the kidneys, the liver and the
 * gut works through, so they come first and the illnesses push them
 * afterwards. Each is a real quantity in its real unit, and none of them
 * is a score: a body with half its kidneys left clears creatinine half
 * as fast and settles at twice the level, because that is what the
 * arithmetic gives.
 *
 * - **Glucose** is held near 5 mmol/L by the liver, which makes it from
 *   its glycogen and, once that is gone, from fat and protein. A liver
 *   that cannot, or a body with nothing left to make it from, runs low,
 *   and the brain is what notices (health.c).
 * - **Bicarbonate** is the metabolic half of the acid-base balance.
 *   Lactate consumes it as it rises, and the kidneys make it back; the
 *   lungs' half is PaCO2, and the pH follows from the two together by
 *   Henderson-Hasselbalch.
 * - **Urine** falls with the pressure the kidneys see and with how much
 *   of them is left. It is the earliest thing a body can notice going
 *   wrong, long before anything hurts.
 * - **Creatinine** and **bilirubin** are what the kidneys and the liver
 *   have failed to clear, each made at a steady rate and cleared in
 *   proportion to the organ that clears it.
 * - **Clotting factors** are the liver's too, and they run out over
 *   hours rather than at once, which is why a failing liver bleeds later
 *   rather than straight away.
 *
 * It holds no organs of its own and hurts nothing: health.c reads the
 * organ function to it and acts on what comes back. Deterministic: no
 * randomness and no clock. */
#ifndef HM_CHEM_H
#define HM_CHEM_H

#define GLUCOSE_NORMAL 5.0f    /* mmol/L */
#define BICARB_NORMAL 24.0f    /* mmol/L */
#define URINE_NORMAL 60.0f     /* mL/h */
#define CREATININE_NORMAL 80.0f /* umol/L */
#define BILIRUBIN_NORMAL 10.0f
#define AMMONIA_NORMAL 30.0f    /* umol/L: the gut makes it, the liver clears it */

/* Below this the brain is in trouble, and below the second it stops
 * (health.c acts on them; they are here because they are this unit). */
#define GLUCOSE_LOW 3.5f
#define GLUCOSE_OUT 1.5f

typedef struct {
    float glucose;    /* mmol/L in the blood */
    float bicarb;     /* mmol/L: the metabolic half of the acid-base balance */
    float urine;      /* mL/h the kidneys are making */
    float creatinine; /* umol/L the kidneys have not cleared */
    float bilirubin;  /* umol/L the liver has not cleared */
    float clotting;   /* 0..1 of the clotting factors the liver makes */
    float ammonia;    /* umol/L the liver has not turned into urea */
    /* Seconds waiting to be taken. These quantities move over hours, so a
     * single 60 Hz step changes creatinine by less than half the last bit
     * of a float holding it, and the whole change rounds away: the body's
     * water has the same trouble with a step's sweat (health.c). Gather
     * the time up and take it a second at a time instead. */
    float due;
} chem;

/* What the rest of the body is doing to its chemistry this step. */
typedef struct {
    float glycogen;  /* kcal the liver and muscles still hold */
    float fat;       /* kcal left to make sugar out of once the glycogen is gone */
    /* Both as a multiple of what the body burns as carbohydrate at rest,
     * so neither depends on how fast the world's clock runs: 1 is resting,
     * 4 is working hard. An absolute rate would not do, since the game's
     * hours pass many times faster than its seconds. */
    float exertion;  /* carbohydrate burned, of resting */
    float fed;       /* energy arriving from the gut, of resting burn */
    float lactate;   /* mmol/L */
    float liver;     /* 0..1 of the liver working */
    float kidneys;   /* 0..1 of the kidneys working */
    float map;       /* mmHg the kidneys are perfused at */
    float dehydration; /* 0..1 short of the body's normal water */
    float muscle;    /* 0..1 of normal muscle mass, which makes the creatinine */
    float insulin;   /* 0..1 of insulin above what the body asked for: it drives sugar
                      * into the tissues whether there is any to spare or not */
} chem_input;

void chem_init(chem *c);

/* One step of real seconds. */
void chem_step(chem *c, const chem_input *in, double dt);

/* The blood's pH, from the kidneys' bicarbonate and the lungs' PaCO2
 * (mmHg) by Henderson-Hasselbalch. */
float chem_ph(const chem *c, float paco2);

#endif

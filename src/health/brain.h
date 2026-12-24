/* The motor centres of the brain and the tracts that descend from them.
 *
 * Posture is not stated anywhere. Each centre is a unit with its own
 * health, hurt by the things that hurt brain tissue: too little oxygen,
 * pressure inside the skull, and trauma. What survives decides what
 * reaches the cord, and the classic postures fall out of that:
 *
 * - with the cortex gone, the medullary reticular formation loses the
 *   drive that made it damp extensor tone, so the extensors run
 *   unopposed, while the red nucleus still bends the arms: the arms come
 *   up onto the chest and the legs push down (decorticate);
 * - with the red nucleus gone as well, nothing bends the arms and they
 *   extend with the legs (decerebrate);
 * - below the vestibular nuclei there is nothing left to drive anything,
 *   and the body is flaccid.
 *
 * The order the centres fail in is anatomy, not a script. Oxygen runs out
 * in the cortex first and the brainstem last, which is why a brain
 * starved slowly postures before it goes slack. Pressure in the skull
 * squeezes from the top down, so it reaches the midbrain before the pons
 * and the pons before the medulla. A blow reaches the cortex easily and
 * the brainstem only when it is hard enough to shear that deep.
 *
 * It knows nothing of muscles or joints: it reports what each tract is
 * carrying, and motor.h turns that into what each muscle is asked for.
 * Deterministic: no randomness and no clock. */
#ifndef HM_BRAIN_H
#define HM_BRAIN_H

/* The motor centres, rostral (highest) first. The order is the order
 * pressure in the skull reaches them, and brain_depth depends on it. */
typedef enum {
    BR_CORTEX,    /* motor cortex and corticospinal tract: voluntary movement,
                   * and the only thing that drives BR_MEDULLARY */
    BR_RED,       /* red nucleus, midbrain; rubrospinal: bends the arms */
    BR_VESTIB,    /* lateral vestibular nucleus; vestibulospinal: antigravity extensors */
    BR_PONTINE,   /* pontine reticular formation; medial reticulospinal: extensors too */
    BR_MEDULLARY, /* medullary reticular formation; lateral reticulospinal:
                   * damps extensor tone, but only while the cortex drives it */
    BR_CENTRES
} brain_centre;

#define BR_SIDES 2 /* 0 the right hemisphere and its nuclei, 1 the left */

/* What the body is doing to its brain this step. */
typedef struct {
    float o2;  /* 0..1 of normal cerebral oxygen delivery (health's brain_o2) */
    float icp; /* mmHg inside the skull */
} brain_input;

/* What each tract is carrying to the cord, 0..1, by side. A tract's side
 * is the side of the body it acts on: the crossing is already done. */
typedef struct {
    float cortico[BR_SIDES];  /* voluntary drive */
    float rubro[BR_SIDES];    /* facilitates the arms' flexors */
    float extensor[BR_SIDES]; /* vestibulospinal and pontine together: antigravity extensors */
    float inhibit[BR_SIDES];  /* medullary: damps extensor tone, gated by the cortex */
} brain_tracts;

/* 0..1 of each centre still working, by side. */
typedef struct {
    float ok[BR_CENTRES][BR_SIDES];
} brain;

void brain_init(brain *b);

/* One step: the centres take what the oxygen and the pressure do to them.
 * Real seconds, as the rest of the nervous system runs. */
void brain_step(brain *b, const brain_input *in, double dt);

/* What the surviving centres send down, after the gating between them. */
void brain_drive(const brain *b, brain_tracts *t);

/* Hurts one centre on one side by `amount` of its function (side < 0:
 * both). Used by the debug injuries and by anything that damages a named
 * structure. */
void brain_injure(brain *b, int centre, int side, float amount);

/* A blow to the head of severity `s` (head_injury's scale, where 1 is
 * about the worst a body survives). Shearing reaches the cortex first and
 * the brainstem only when it is severe, after the depth grading of
 * diffuse axonal injury (Adams et al. 1989, CREDITS.md). */
void brain_trauma(brain *b, float s);

/* How far down the brainstem the damage reaches, 0 (nothing) to
 * BR_CENTRES: how many centres from the top are more than half gone.
 * The motor score and the breathing pattern follow it. */
int brain_depth(const brain *b);

/* The best motor response the body could give, as the Glasgow Coma
 * Scale grades it: 6 obeys, 5 localises, 4 withdraws, 3 abnormal flexion
 * (decorticate), 2 extension (decerebrate), 1 none. */
int brain_motor_score(const brain *b);

/* The name of what the body is doing with its limbs, for the debug
 * readout: "normal", "decorticate", "decerebrate" or "flaccid". */
const char *brain_posture_name(const brain *b);

#endif

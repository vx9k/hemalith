/* The descending drive: what the brain's surviving tracts ask of each
 * muscle.
 *
 * It is handed what each tract is carrying (brain.h works that out, and
 * knows nothing of muscles) and turns it into an involuntary pull on
 * every muscle, which muscle.h holds whatever the voluntary drive is.
 *
 * No posture is written down here. Each tract facilitates a kind of
 * action, as the real ones do: the vestibulospinal and reticulospinal
 * tracts the muscles that straighten a limb against gravity, the
 * rubrospinal tract the ones that bend an arm. Which muscles those are
 * is worked out from the skeleton, not from a table: a muscle straightens
 * a joint if pulling on it carries the limb further from its root, which
 * follows from the moment arms muscle.h already computes. The ankle comes
 * out right for the same reason the knee does, without either being named.
 *
 * It decides nothing about consciousness or which tracts survive
 * (brain.h), and moves nothing itself (muscle.h, ragdoll.h).
 * Deterministic: no randomness and no clock. */
#ifndef HM_MOTOR_H
#define HM_MOTOR_H

#include "muscle.h"

#define MOTOR_SIDES 2 /* 0 the body's right, 1 its left */

/* What reaches the cord, 0..1, by the side of the body it acts on.
 * brain.h's tracts, copied across: this module stays clear of health. */
typedef struct {
    float cortico[MOTOR_SIDES];  /* voluntary drive */
    float rubro[MOTOR_SIDES];    /* bends the arms */
    float extensor[MOTOR_SIDES]; /* straightens the limbs against gravity */
    float inhibit[MOTOR_SIDES];  /* damps the extensors, while the cortex drives it */
} motor_tracts;

/* Fills c->urge from what the tracts carry, for the body posed as r.
 * Leaves the rest of c alone: the caller still says what the body is
 * trying to do with it. */
void motor_drive(const ragdoll *r, const motor_tracts *t, muscle_cmd *c);

/* Whether these tracts hold the muscles at anything at all. A body whose
 * cortex still damps the brainstem is simply slack, and the caller can
 * leave the muscles out of the step entirely. */
int motor_posturing(const motor_tracts *t);

/* Which way link j straightens the joint it turns: +1 if a rising angle
 * brings the part below it into line with the part above, -1 if it bends
 * it, 0 where it does neither, as a forearm turning over does. For the
 * tests. */
int motor_extends(const ragdoll *r, int j);

#endif

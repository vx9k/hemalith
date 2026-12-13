/* Aortic dissection as numbers: how likely the aorta's lining is to tear
 * under pressure, how the tear spreads, how often the weakened wall
 * bursts, and how much the flap narrows an arm's artery (CREDITS.md,
 * Research: aortic dissection).
 *
 * Rates are per second of real time, like the heart's. What a tear does
 * to the circulation and the body (pain, a burst into the sac around the
 * heart, a shut coronary artery) is health.c's. */
#ifndef HM_AORTA_H
#define HM_AORTA_H

/* Stanford types: A involves the ascending aorta, just out of the heart;
 * B starts past the arm arteries, in the descending aorta. */
typedef enum { AD_NONE, AD_TYPE_A, AD_TYPE_B, AD_COUNT } aorta_type;

/* Share of tears that are type A (IRAD: 62%). */
#define AORTA_SHARE_A 0.62f

/* Chance per second that the lining tears at a systolic pressure. */
float aorta_tear_rate(float sbp);

/* Chance per second that a torn aorta bursts, minutes after tearing: for
 * type A about 1% an hour for the first two days, then less as the wall
 * scars; a few times less for type B. Pressure drives it. */
float aorta_burst_rate(int type, float sbp, float minutes);

/* How fast (per second) the tear spreads along the wall toward its full
 * length, at a systolic pressure. */
float aorta_spread_rate(float sbp);

/* x an arm's systolic pressure when the flap reaches its artery, for how
 * far the tear has spread (0..1). */
float aorta_arm_factor(float extent);

#endif

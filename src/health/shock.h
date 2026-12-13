/* Electric shock: the numbers between a voltage and what it does to a
 * body. How much current a path lets through (skin, then the tissue
 * inside), what share of it reaches the heart, the current that holds a
 * hand shut and the one that fibrillates the ventricles.
 *
 * Every figure comes from open literature (CREDITS.md) and approximates
 * the curves of IEC 60479-1, whose text was not available to this
 * project; none of its tables is reproduced. It only computes: starting
 * a rhythm, burning skin and the rest of what follows is health.c's,
 * through health_electrocute. */
#ifndef HM_SHOCK_H
#define HM_SHOCK_H

/* Stands for both feet where a body part id is expected (a person
 * standing on the ground), so "hand to feet" can be asked for. */
#define SHOCK_FEET (-1)

/* Share of the body current that counts as current through the heart
 * (the heart-current factor): 1 for a path as dangerous as left hand to
 * feet. 0 for a path that is not a path (the same part twice, an unknown
 * part). */
double shock_heart_factor(int from, int to);

/* Ohms of the skin and the contact under one patch at a touch voltage.
 * wet is 0 dry, 1 wet skin, 2 immersed. z is how many standard
 * deviations above the population's median this body's skin sits (the
 * body's own draw, about -1.6..1.6). */
double shock_patch_ohm(double volts, int wet, double z);

/* Ohms of the whole path: the tissue inside plus the skin at each end
 * (two feet are two patches side by side). 0 for no path. */
double shock_body_ohm(double volts, int from, int to, int wet, double z);

/* m^2 the skin under a contact on this part touches the conductor. */
double shock_patch_area(int part);

/* Amps at which this body's grip can no longer open, at frequency hz
 * (0 = direct current). z is the body's own draw, in standard deviations:
 * negative is a sensitive one. */
double shock_letgo_a(double hz, double z);

/* Heart current (A) at which 0.5% of bodies of mass_kg fibrillate when it
 * flows for the given seconds at frequency hz (0 = direct current): the
 * lowest line of the risk curve. */
double shock_vf_threshold_a(double mass_kg, double hz, double seconds);

/* Chance that a heart current, flowing through the vulnerable period of
 * the beat for that long, starts ventricular fibrillation. */
double shock_vf_risk(double heart_a, double mass_kg, double hz, double seconds);

/* Chance that an impulse's heart current leaves the myocardium
 * depolarised all at once (asystole), or that its body current stuns
 * the breathing centre; both from the same current, 2 A for even odds. */
double shock_standstill_risk(double amps);

#endif

/* The twelve-lead ECG's printed beat: one representative complex per
 * lead, as monitors print them beside the rhythm strip ("median beats").
 * Each lead sees the same electrical events from its own angle: a
 * normal heart's P, QRS and T in each lead, then what disease adds to
 * them, the ST segment's offset (an injury current), a pathological Q
 * where muscle has died, a T wave turned over in a healing wall, a wide
 * QRS for a beat that started in a ventricle.
 *
 * It holds the leads' shapes and draws the waveform. Which leads a
 * disease changes and by how much are infarct.c's and health.c's; the
 * rhythm itself is the monitor's lead II strip. */
#ifndef HM_ECG12_H
#define HM_ECG12_H

#include "infarct.h"

#include <stddef.h>

#define ECG12_BEAT_S 0.8f /* s of the printed beat, from before the P wave to after the T */

typedef struct {
    float st[LEAD_COUNT];   /* mV off the baseline from the J point through the T wave */
    float q[LEAD_COUNT];    /* 0..1 how deep a pathological Q wave is (dead wall under the lead) */
    float t_inv[LEAD_COUNT]; /* 0..1 how far the T wave has turned over */
    float qt;               /* s from the QRS's start to the T wave's end */
    float rv_strain;        /* 0..1 a right ventricle pushing too hard (a clot in the lungs) */
    float qtc;              /* s, the QT corrected for the rate; 0 unknown */
    int wide;               /* the QRS started in a ventricle: 0.14 s instead of 0.09 */
    int no_p;               /* no P wave before the QRS (AF, flutter, VT, junctional) */
} ecg12_beat;

/* mV in a lead t s into the printed beat. */
float ecg12_sample(const ecg12_beat *b, int lead, float t);

/* The machine's reading of a printed beat (ok 0: no organised beats to
 * print), as a printout's top line: ST elevation in two neighbouring
 * leads of a wall (0.1 mV, 0.15 in V2 and V3) names that wall's acute
 * infarct; else a strained right ventricle (S1 Q3 T3), a QTc past 0.5 s
 * (long QT), Q waves naming
 * an old infarct, a wide QRS, then ST
 * lowered across the leads (ischaemia), else normal. */
void ecg12_reading(const ecg12_beat *b, int ok, char *buf, size_t n);

/* "I", "aVR", "V4"; "" for an unknown lead. */
const char *ecg12_lead_name(int lead);

#endif

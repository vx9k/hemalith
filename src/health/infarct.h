/* A heart attack by territory: one coronary artery shut by a clot, and
 * what that does to the muscle it feeds, as numbers. The left anterior
 * descending artery (LAD) feeds the front wall and most of the septum,
 * the right coronary (RCA) the bottom wall, the right ventricle and, in
 * most hearts, the AV node, and the circumflex (LCx) the side wall
 * (CREDITS.md, Research: myocardial infarction).
 *
 * It holds each territory's share of the muscle, how fast the dying
 * spreads through it while the artery stays shut, and the ST segment
 * each ECG lead shows. When an artery shuts or opens, and what the dead
 * muscle does to the circulation and the rhythm, are health.c's. */
#ifndef HM_INFARCT_H
#define HM_INFARCT_H

typedef enum { MI_NONE, MI_LAD, MI_RCA, MI_LCX, MI_COUNT } mi_artery;

/* The twelve leads of a standard ECG, in their usual order. */
typedef enum {
    LEAD_I,
    LEAD_II,
    LEAD_III,
    LEAD_AVR,
    LEAD_AVL,
    LEAD_AVF,
    LEAD_V1,
    LEAD_V2,
    LEAD_V3,
    LEAD_V4,
    LEAD_V5,
    LEAD_V6,
    LEAD_COUNT
} ecg_lead;

/* 0..1 of the left ventricle's muscle the artery feeds; 0 for none. */
float infarct_share(int artery);

/* 0..1 of the territory dead after minutes with the artery shut: none
 * for the first twenty, then a wavefront from the inner wall outward
 * that has taken over a third by forty minutes and most of it by a day. */
float infarct_necrosis(float minutes);

/* /s hazards while the artery is shut, after minutes of it: VF, highest
 * in the first hour, when about one in ten fibrillate; a step down the
 * AV node's grades, for the RCA, which feeds the node in most hearts;
 * and the body's own clot-dissolving system opening the artery, about
 * one in eight by four hours and a third by a day. */
float infarct_vf_rate(float minutes);
float infarct_block_rate(int artery, float minutes);
float infarct_reopen_rate(void);

/* mV the ST segment sits off the baseline in each lead for an injury
 * current of st_mv (> 0) in the artery's territory: raised in the leads
 * that face it, lowered in those opposite. */
void infarct_st(int artery, float st_mv, float out[LEAD_COUNT]);

/* How squarely a lead faces the artery's wall: > 0 facing it (the share
 * of the injury current it shows), < 0 opposite. */
float infarct_facing(int artery, int lead);

/* "Front wall (LAD)" and "LAD"; "" for none. */
const char *infarct_name(int artery);
const char *infarct_short(int artery);

#endif

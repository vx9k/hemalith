/* The heart view: the simulated heart as a frontal cutaway in the ui
 * batch, for the arrest view and the watch-only view out cold (#189).
 *
 * Every shape follows the body and nothing is canned: the right and left
 * blood spaces' areas follow the mean of each side's atrial and ventricular
 * volumes, the valves open with the flow through them, the conduction
 * system lights with the activation times conduction.c keeps, VF shimmers
 * with its coarse flag, compressions squeeze with the device's phase, and
 * the wall's colour follows ischaemia, stun and scar. The layout follows
 * OpenStax's heart figure, the wall proportions Ho's review of the left
 * ventricle and the conduction paths Anderson et al.'s of the conduction
 * system (CREDITS.md).
 *
 * It only draws: heart_view_read reads the body and changes nothing, and
 * heart_view_draw writes quads. The HUD hides it while the player is awake
 * with a heart that pumps. */
#ifndef HM_HEART_VIEW_H
#define HM_HEART_VIEW_H

#include "health.h"
#include "ui.h"

enum { HV_RA, HV_RV, HV_LA, HV_LV, HV_CH_COUNT };
enum { HV_TV, HV_PV, HV_MV, HV_AOV, HV_VALVE_COUNT };

typedef struct {
    float fill[HV_CH_COUNT];      /* 0..1 of the chamber's full size */
    float valve[HV_VALVE_COUNT];  /* 0 shut .. 1 wide open */
    float act_atria, act_vent;    /* 0..1 the activation's sweep, -1 none */
    float vf;                     /* 0..1 VF's shimmer: the walls' amplitude */
    float squeeze;                /* 0..1 the compression device's push */
    float flash;                  /* 0..1 white after a shock */
    int af;                       /* the atria fibrillate or flutter */
    int paced;                    /* a pacing pulse just fired */
    const char *rhythm;           /* the rhythm's short name, for the label */
    uint32_t blood_left, blood_right; /* oxygenated and venous blood */
    uint32_t wall;                /* myocardium, tinted by damage */
} heart_view;

/* Reads the body at time t (the health step's own clock). */
void heart_view_read(heart_view *v, const health *h, double t);

/* Draws it in the box (x, y, w, h), with the chamber and rhythm labels if
 * labels is set (they follow the still-to-come help level). */
void heart_view_draw(ui *u, const heart_view *v, float x, float y, float w, float h, double t, int labels);

#endif

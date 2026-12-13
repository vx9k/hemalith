/* Venous thromboembolism as numbers: how likely a leg's deep veins are to
 * clot, how fast a clot grows, how often pieces break off and how big
 * they are (CREDITS.md, Research: venous thromboembolism).
 *
 * Rates are per game hour (the survival clock). What counts as a broken
 * leg or as walking, and what a clot in the lungs does to the circulation
 * and the breathing, are health.c's and circulation.c's. */
#ifndef HM_VTE_H
#define HM_VTE_H

/* How strongly the blood is pushed to clot, from Virchow's triad: a
 * broken leg (1), game hours without walking, and dehydration (0..1). */
float vte_cause(int broken_leg, float still_h, float dehyd);

/* Chance per game hour that a clot starts, for a cause and the body's
 * clotting speed (1 average). */
float vte_onset_rate(float cause, float clot_gain);

/* A clot's growth per game hour while the cause lasts. */
float vte_grow_rate(float dvt, float cause);

/* Chance per game hour that a piece breaks off a clot; walking squeezes
 * the calf's veins and loosens it. */
float vte_throw_rate(float dvt, int walking);

/* The share of the clot that breaks off, for u uniform in 0..1: most
 * pieces are small, a few take most of it. */
float vte_piece(float u);

/* Share of the lungs' arterial bed a piece blocks, per share of a full
 * clot. */
#define VTE_LUNG_SHARE 0.9f

/* Game hours a clot left without a cause, and one in the lungs, take to
 * shrink to about a third (the body's fibrinolysis). */
#define VTE_DVT_CLEAR_H 240.0f
#define VTE_PE_CLEAR_H 120.0f

#endif

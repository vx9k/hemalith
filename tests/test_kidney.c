/* The kidneys (health.c): a stone that passes and one that cannot, an
 * infection that burns the kidney away unless it is treated, heat
 * stroke taking the tubules, and morphine outliving its own half-life
 * in a body whose kidneys have failed. */
#include <math.h>
#include <string.h>

#include "chem.h"
#include "health.h"
#include "mem.h"
#include "test_util.h"

/* Renal colic comes in waves, and the waves are what tell it apart from
 * everything else that hurts in a flank. */
static void test_stone_waves(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    health_injure(h, health_debug_find("stone"), BP_ABDOMEN);
    CHECK(h->stone > 0.9f);

    float low = 99.0f, high = 0.0f;
    for (int i = 0; i < 200; i++) {
        live(h, &e, 2.0);
        const float p = h->part[BP_ABDOMEN].pain;
        if (p < low) low = p;
        if (p > high) high = p;
    }
    CHECK(high > 7.0f);        /* as bad as anything a body does */
    CHECK(low < high - 3.0f);  /* and it comes and goes */

    /* It blocks that kidney while it sits there, but only the one, and
     * blocking is not harm: the organ itself is untouched, and what
     * shows is the work the pair are no longer doing. */
    CHECK(h->organ[ORG_KIDNEYS] > 0.99f);
    CHECK(h->serum.urine < URINE_NORMAL * 0.75f);
    CHECK(h->serum.urine > URINE_NORMAL * 0.25f);
    mem_free(h);
}

/* Water pushes it along; a dry body cannot shift it. */
static void test_stone_passes(void)
{
    health_env e = calm_env();
    health *wet = new_body(1);
    health_injure(wet, health_debug_find("stone"), BP_ABDOMEN);
    live(wet, &e, 1800.0);
    CHECK(wet->stone == 0.0f);                 /* passed */
    CHECK(wet->organ[ORG_KIDNEYS] > 0.9f);     /* and the kidney is fine again */
    CHECK(wet->part[BP_ABDOMEN].pain < 2.0f);  /* and it stops hurting */
    CHECK(wet->serum.urine > URINE_NORMAL * 0.8f);

    health *dry = new_body(1);
    health_injure(dry, health_debug_find("dehydrate"), BP_ABDOMEN);
    health_injure(dry, health_debug_find("stone"), BP_ABDOMEN);
    live(dry, &e, 600.0);
    health *ok = new_body(1);
    health_injure(ok, health_debug_find("stone"), BP_ABDOMEN);
    live(ok, &e, 600.0);
    CHECK(dry->stone > ok->stone); /* still on its way down */
    mem_free(ok);
    mem_free(dry);
    mem_free(wet);
}

/* An infected kidney burns itself away and seeds the blood. */
static void test_kidney_infection(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    health_injure(h, health_debug_find("kidney-infection"), BP_ABDOMEN);
    CHECK(h->pyelo > 0.0f);
    CHECK(h->sepsis < 0.1f); /* not yet */

    live(h, &e, 1800.0);
    CHECK(h->pyelo > 0.5f);                /* it has taken hold */
    CHECK(h->organ[ORG_KIDNEYS] < 0.85f);  /* and eaten into the kidney */
    CHECK(h->sepsis > 0.1f);               /* and reached the blood */
    CHECK(h->temp > 37.4f);                /* which is the fever */

    /* Antibiotics turn it round, and the kidney does not all come back. */
    const float was = h->organ[ORG_KIDNEYS];
    h->antibiotic = 7.0f * 24.0f;
    live(h, &e, 1800.0);
    CHECK(h->pyelo < 0.1f);
    CHECK(h->organ[ORG_KIDNEYS] < 1.0f);
    CHECK(h->organ[ORG_KIDNEYS] >= was - 0.2f);
    mem_free(h);
}

/* Heat stroke and kidney failure arrive together. */
static void test_heat_stroke(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    h->temp = 41.5f;
    const float was = h->organ[ORG_KIDNEYS];
    live(h, &e, 120.0);
    CHECK(h->organ[ORG_KIDNEYS] < was);

    health *cool = new_body(1);
    const float cwas = cool->organ[ORG_KIDNEYS];
    live(cool, &e, 120.0);
    CHECK(cool->organ[ORG_KIDNEYS] >= cwas - 0.001f);
    mem_free(cool);
    mem_free(h);
}

/* Morphine's active metabolite is the kidneys' to clear, so a body
 * whose kidneys have failed goes on being dosed by its last dose. */
static void test_morphine_lingers(void)
{
    health_env e = calm_env();
    health *good = new_body(1);
    health *bad = new_body(1);
    health_injure(bad, health_debug_find("kidney-failure"), BP_ABDOMEN);

    good->opioid = 20.0f;
    bad->opioid = 20.0f;
    live(good, &e, 1200.0);
    live(bad, &e, 1200.0);
    CHECK(good->opioid < 20.0f);        /* both are clearing it */
    CHECK(bad->opioid > good->opioid);  /* but one far more slowly */
    CHECK(bad->opioid > 1.5f * good->opioid);
    mem_free(bad);
    mem_free(good);
}

/* Failing kidneys hold on to potassium and acid alike: the two things
 * that make renal failure kill. */
static void test_failure_chemistry(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    const float k = h->potassium;
    health_injure(h, health_debug_find("kidney-failure"), BP_ABDOMEN);
    live(h, &e, 1800.0);
    CHECK(h->potassium > k);
    CHECK(h->serum.creatinine > CREATININE_NORMAL);
    CHECK(h->serum.bicarb < BICARB_NORMAL);
    CHECK(health_ph(h) < 7.4f);
    CHECK(h->serum.urine < URINE_NORMAL);
    mem_free(h);
}

void test_kidney_all(void)
{
    TEST_PART(test_stone_waves);
    TEST_PART(test_stone_passes);
    TEST_PART(test_kidney_infection);
    TEST_PART(test_heat_stroke);
    TEST_PART(test_morphine_lingers);
    TEST_PART(test_failure_chemistry);
}

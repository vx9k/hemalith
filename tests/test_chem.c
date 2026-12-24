/* The body's chemistry (chem.c): a resting body holds its numbers, the
 * pH follows from the kidneys' bicarbonate and the lungs' PaCO2, sugar
 * falls when there is nothing to hold it up or too much insulin taking
 * it away, half a kidney settles at twice the creatinine, urine needs
 * pressure, and a failing liver yellows before it bleeds. */
#include <math.h>
#include <string.h>

#include "chem.h"
#include "health.h"
#include "mem.h"
#include "test_util.h"

/* A body at rest with everything working. */
static chem_input resting(void)
{
    const chem_input in = {
        .glycogen = 1600.0f,
        .fat = 100000.0f,
        .exertion = 1.0f, /* resting */
        .fed = 0.0f,
        .lactate = 1.0f,
        .liver = 1.0f,
        .kidneys = 1.0f,
        .map = 93.0f,
        .dehydration = 0.0f,
        .muscle = 1.0f,
        .insulin = 0.0f,
    };
    return in;
}

static void run(chem *c, const chem_input *in, double secs)
{
    for (int i = 0; i < (int)lround(secs * 60.0); i++) chem_step(c, in, 1.0 / 60.0);
}

static void test_rest(void)
{
    chem c = {0};
    chem_init(&c);
    CHECK(c.glucose == GLUCOSE_NORMAL);
    CHECK(c.bicarb == BICARB_NORMAL);
    CHECK(c.clotting == 1.0f);

    const chem_input in = resting();
    run(&c, &in, 6.0 * 3600.0); /* six hours of nothing happening */
    CHECK(c.glucose > 3.9f && c.glucose < 5.6f);
    CHECK(c.bicarb > 23.0f && c.bicarb < 25.0f);
    CHECK(c.urine > 50.0f && c.urine < 70.0f);
    CHECK(c.creatinine > 60.0f && c.creatinine < 100.0f);
    CHECK(c.bilirubin > 5.0f && c.bilirubin < 15.0f);
    CHECK(c.clotting > 0.95f);
    const float ph = chem_ph(&c, 40.0f);
    CHECK(ph > 7.36f && ph < 7.44f);
}

/* Both halves of the acid-base balance, and each on its own. */
static void test_ph(void)
{
    chem c = {0};
    chem_init(&c);
    CHECK(fabs((double)chem_ph(&c, 40.0f) - 7.40) < 0.01);

    /* Holding the breath: CO2 up, pH down, with the bicarbonate untouched. */
    CHECK(chem_ph(&c, 80.0f) < 7.15f);
    /* Breathing it off: the other way. */
    CHECK(chem_ph(&c, 20.0f) > 7.65f);

    /* Losing bicarbonate does it without the CO2 moving at all. */
    c.bicarb = 12.0f;
    CHECK(chem_ph(&c, 40.0f) < 7.15f);
    /* And a body that blows off CO2 to make up for it comes back toward
     * normal, which is what a gasping acidotic body is doing. */
    CHECK(chem_ph(&c, 22.0f) > 7.3f);

    /* It stays finite where the chemistry has collapsed entirely. */
    c.bicarb = 0.0f;
    CHECK(isfinite((double)chem_ph(&c, 0.0f)));
}

/* Lactate eats the bicarbonate as it rises, and the kidneys put it back
 * afterwards, slowly. */
static void test_lactate_eats_base(void)
{
    chem c = {0};
    chem_init(&c);
    chem_input in = resting();
    in.lactate = 13.0f;
    run(&c, &in, 1800.0);
    CHECK(c.bicarb < 14.0f);
    CHECK(chem_ph(&c, 40.0f) < 7.25f);

    /* Cleared, and the kidneys take hours to make the base back. */
    in.lactate = 1.0f;
    run(&c, &in, 600.0);
    const float part = c.bicarb;
    CHECK(part < BICARB_NORMAL - 1.0f); /* not back yet */
    run(&c, &in, 6.0 * 3600.0);
    CHECK(c.bicarb > part);
    CHECK(c.bicarb > 22.0f);
}

/* Kidneys that have failed hold on to the day's own acid as well. */
static void test_renal_acidosis(void)
{
    chem c = {0};
    chem_init(&c);
    chem_input in = resting();
    in.kidneys = 0.1f;
    run(&c, &in, 12.0 * 3600.0);
    CHECK(c.bicarb < 16.0f);
    CHECK(chem_ph(&c, 40.0f) < 7.33f);
}

/* Sugar: the liver holds it up while it has anything to hold it up with. */
static void test_sugar(void)
{
    chem c = {0};
    chem_init(&c);
    chem_input in = resting();

    /* Nothing left in store and nothing to make it from: it falls. */
    in.glycogen = 0.0f;
    in.fat = 0.0f;
    run(&c, &in, 3600.0);
    CHECK(c.glucose < GLUCOSE_LOW);

    /* Fat alone holds it short of normal but off the floor, which is why
     * a starving body is not an unconscious one. */
    chem f = {0};
    chem_init(&f);
    in.fat = 60000.0f;
    run(&f, &in, 3600.0);
    CHECK(f.glucose > c.glucose);
    CHECK(f.glucose > 2.5f);

    /* A liver that has failed cannot hold it up however full the stores. */
    chem l = {0};
    chem_init(&l);
    in = resting();
    in.liver = 0.1f;
    run(&l, &in, 3600.0);
    CHECK(l.glucose < GLUCOSE_LOW);

    /* Insulin takes it away though the stores are full: the one way a
     * well-fed body still runs out. */
    chem i = {0};
    chem_init(&i);
    in = resting();
    in.insulin = 1.0f;
    run(&i, &in, 1800.0);
    CHECK(i.glucose < GLUCOSE_LOW);
    /* And it comes back once the insulin is gone. */
    in.insulin = 0.0f;
    run(&i, &in, 3600.0);
    CHECK(i.glucose > 4.0f);

    /* Food puts it up. */
    chem e = {0};
    chem_init(&e);
    in = resting();
    in.fed = 2.0f;
    run(&e, &in, 1800.0);
    CHECK(e.glucose > GLUCOSE_NORMAL);
}

/* Clearance is in proportion to the organ, so the arithmetic alone gives
 * the textbook numbers. */
static void test_clearance(void)
{
    chem half = {0};
    chem_init(&half);
    chem_input in = resting();
    in.kidneys = 0.5f;
    /* It climbs for days before it settles, which is why a creatinine
     * taken the morning after an injury still reads almost normal. */
    run(&half, &in, 24.0 * 3600.0);
    const float day = half.creatinine;
    CHECK(day > 110.0f && day < 145.0f);
    run(&half, &in, 6.0 * 24.0 * 3600.0);
    /* Half the kidneys, twice the creatinine, once it has got there. */
    CHECK(half.creatinine > day);
    CHECK(half.creatinine > 150.0f && half.creatinine < 175.0f);

    chem none = {0};
    chem_init(&none);
    in.kidneys = 0.0f;
    run(&none, &in, 24.0 * 3600.0);
    /* Nothing clears it, so it only goes up: about a day's worth a day. */
    CHECK(none.creatinine > 200.0f);
    const float first = none.creatinine;
    run(&none, &in, 24.0 * 3600.0);
    CHECK(none.creatinine > first + 100.0f);
    CHECK(none.urine < 1.0f);

    /* More muscle makes more of it, which is why a big body reads higher
     * on the same kidneys. */
    chem big = {0};
    chem_init(&big);
    in = resting();
    in.muscle = 1.6f;
    run(&big, &in, 24.0 * 3600.0);
    CHECK(big.creatinine > 100.0f);
}

/* Urine needs pressure to make at all, and a dry body holds on to it. */
static void test_urine(void)
{
    chem c = {0};
    chem_init(&c);
    chem_input in = resting();
    run(&c, &in, 60.0);
    CHECK(c.urine > 50.0f);

    /* In shock, filtration stops long before the kidneys are hurt. */
    in.map = 45.0f;
    run(&c, &in, 60.0);
    CHECK(c.urine < 15.0f);

    /* Dry, it holds on to what it has. */
    in = resting();
    in.dehydration = 0.2f;
    run(&c, &in, 60.0);
    CHECK(c.urine < 20.0f);
    CHECK(c.urine > 0.0f);
}

/* A failing liver yellows first and bleeds later. */
static void test_liver(void)
{
    chem c = {0};
    chem_init(&c);
    chem_input in = resting();
    in.liver = 0.05f;

    run(&c, &in, 3600.0);
    CHECK(c.bilirubin > BILIRUBIN_NORMAL); /* already rising */
    CHECK(c.clotting > 0.8f);              /* but still clotting */

    run(&c, &in, 23.0 * 3600.0);
    CHECK(c.bilirubin > 40.0f); /* visibly jaundiced by the next day */
    CHECK(c.clotting < 0.2f);   /* and now it bleeds */

    /* Losing part of a liver costs the sugar nothing: it has that much
     * in hand, and only a liver nearly gone lets the sugar fall. */
    chem part = {0};
    chem_init(&part);
    chem_input mild = resting();
    mild.liver = 0.5f;
    run(&part, &mild, 2.0 * 3600.0);
    CHECK(part.glucose > 4.5f);
    CHECK(part.clotting < 0.9f); /* though the clotting already suffers */
}

/* The whole body: the four debug triggers each start their process. */
static void test_triggers(void)
{
    health_env e = calm_env();

    health *s = new_body(1);
    health_injure(s, health_debug_find("starve"), BP_ABDOMEN);
    CHECK(s->glycogen == 0.0f);
    live(s, &e, 600.0);
    CHECK(s->serum.glucose < GLUCOSE_NORMAL);
    mem_free(s);

    health *d = new_body(1);
    const float water = d->water;
    health_injure(d, health_debug_find("dehydrate"), BP_ABDOMEN);
    CHECK(d->water < water);
    live(d, &e, 600.0);
    CHECK(d->serum.urine < URINE_NORMAL * 0.6f); /* holding on to it */
    mem_free(d);

    /* Low sugar is not starvation: the stores stay full and it comes back. */
    health *g = new_body(1);
    health_injure(g, health_debug_find("low-sugar"), BP_ABDOMEN);
    CHECK(g->glycogen > 100.0f);
    live(g, &e, 180.0); /* ~1 game hour: it bites quickly */
    CHECK(g->serum.glucose < GLUCOSE_LOW);
    mem_free(g);

    health *a = new_body(1);
    health_injure(a, health_debug_find("acidosis"), BP_CHEST);
    CHECK(a->lactate >= 12.0f);
    live(a, &e, 900.0);
    CHECK(a->serum.bicarb < 20.0f);
    CHECK(health_ph(a) < 7.38f);
    mem_free(a);
}

/* The brain runs on the blood's sugar, not on the body's stores: too
 * much insulin puts a well-fed body down, and feeding it brings it back. */
static void test_sugar_and_the_brain(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    live(h, &e, 5.0);
    CHECK(health_awake(h));
    CHECK(h->glycogen > 1000.0f); /* well fed throughout */

    health_injure(h, health_debug_find("low-sugar"), BP_ABDOMEN);
    live(h, &e, 180.0); /* ~1 game hour */
    CHECK(h->serum.glucose < GLUCOSE_LOW);
    CHECK(h->conscious < CONS_ALERT); /* confused at least */
    CHECK(h->glycogen > 1000.0f);     /* with the stores still full */

    /* Once the insulin is gone the liver puts it back out of the stores
     * that were full all along, and the body comes round: hypoglycaemia
     * is survivable, which is the point of it. The dose is a long-acting
     * one, so that takes most of a game day. */
    live(h, &e, 1200.0);
    CHECK(h->serum.glucose > 4.5f);
    CHECK(h->conscious == CONS_ALERT);
    mem_free(h);
}

/* The chemistry keeps the body's own hours, not the wall clock. A
 * liver that has failed must yellow the blood within a game day or so,
 * as hunger and healing move in game days; integrated in real seconds
 * the bilirubin barely left normal while the body lived through weeks,
 * and the organ failures were invisible in play. */
static void test_survival_clock(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    CHECK(h->serum.bilirubin < 12.0f);
    /* A day and a half of game time, which is about an hour of play. */
    for (int i = 0; i < 18; i++) {
        h->organ[ORG_LIVER] = 0.05f;
        live(h, &e, 2.0 * 3600.0 / HEALTH_CLOCK);
    }
    CHECK(h->serum.bilirubin > 40.0f); /* ~11 on the wall clock */
    CHECK(h->serum.clotting < 0.3f);
    mem_free(h);
}

void test_chem_all(void)
{
    TEST_PART(test_rest);
    TEST_PART(test_ph);
    TEST_PART(test_lactate_eats_base);
    TEST_PART(test_renal_acidosis);
    TEST_PART(test_sugar);
    TEST_PART(test_clearance);
    TEST_PART(test_urine);
    TEST_PART(test_liver);
    TEST_PART(test_triggers);
    TEST_PART(test_sugar_and_the_brain);
    TEST_PART(test_survival_clock);
}

/* The gut (health.c): appendicitis as a clock, an obstruction that
 * dries a body out and then strangles the bowel, food poisoning that
 * is survivable if the water is, and peritonitis as what all of them
 * come to in the end. */
#include <math.h>
#include <string.h>

#include "health.h"
#include "mem.h"
#include "test_util.h"

#define GH(hours) ((double)(hours) * 3600.0 / HEALTH_CLOCK)

/* Fed and watered, so the illness is the only thing at work. */
static void keep(health *h, const health_env *e, double hours, double step)
{
    const int n = (int)(hours / step);
    for (int i = 0; i < n; i++) {
        live(h, e, GH(step));
        h->stomach_water = 0.5f;
        h->stomach_kcal = 300.0f;
    }
}

/* An appendix is a clock: it swells whatever anyone does, the pain
 * moves while it swells, and then it bursts. The trap is that bursting
 * eases the pain. */
static void test_appendix_bursts(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    health_injure(h, health_debug_find("appendicitis"), BP_ABDOMEN);
    CHECK(h->appendix > 0.0f);
    CHECK(h->part[BP_ABDOMEN].pain < 1.0f); /* nothing much, at first */

    keep(h, &e, 16.0, 2.0);
    CHECK(h->appendix > 0.7f);
    const float worst = h->part[BP_ABDOMEN].pain;
    CHECK(worst > 5.0f); /* and by now it is bad */
    CHECK(h->peritonitis == 0.0f);

    /* It bursts: the appendix is spent, the pain eases, and the thing
     * that will actually kill has just started. */
    keep(h, &e, 6.0, 1.0);
    CHECK(h->appendix == 0.0f);
    CHECK(h->peritonitis > 0.2f);
    CHECK(h->part[BP_ABDOMEN].pain < worst);
    mem_free(h);
}

/* Peritonitis seeds the blood the way an infected kidney does, and the
 * fever follows the sepsis. */
static void test_peritonitis_to_sepsis(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    h->peritonitis = 0.4f;
    CHECK(h->sepsis < 0.05f);

    keep(h, &e, 16.0, 2.0);
    CHECK(h->peritonitis > 0.4f); /* it grows by itself */
    CHECK(h->sepsis > 0.2f);
    CHECK(h->temp > 37.3f);
    CHECK(h->part[BP_ABDOMEN].pain > 4.0f);

    /* Antibiotics turn it round. */
    h->antibiotic = 7.0f * 24.0f;
    keep(h, &e, 16.0, 2.0);
    CHECK(h->peritonitis < 0.1f);
    mem_free(h);
}

/* Behind a blockage nothing is absorbed, however much is drunk, and
 * the body's own water pours into the bowel and is lost. */
static void test_obstruction_dries(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    health_injure(h, health_debug_find("obstruction"), BP_ABDOMEN);
    const float water = h->water;

    health *well = new_body(1);
    keep(h, &e, 12.0, 2.0);
    keep(well, &e, 12.0, 2.0);
    CHECK(h->water < water - 0.5f);     /* drying out */
    CHECK(well->water > h->water);      /* while a well body is not */
    CHECK(h->stomach_water > 0.2f);     /* it is sitting there undrunk */
    CHECK(h->part[BP_ABDOMEN].pain > 4.0f);
    mem_free(well);
    mem_free(h);
}

/* Bowel held tight long enough loses its blood supply and dies, and
 * dead bowel leaks: obstruction, then strangulation, then peritonitis. */
static void test_obstruction_strangles(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    health_injure(h, health_debug_find("obstruction"), BP_ABDOMEN);
    keep(h, &e, 10.0, 2.0);
    CHECK(h->organ[ORG_GUT] < 0.9f);
    CHECK(h->peritonitis == 0.0f); /* not yet */

    keep(h, &e, 16.0, 2.0);
    CHECK(h->organ[ORG_GUT] < 0.5f);
    CHECK(h->peritonitis > 0.2f);
    CHECK(h->sepsis > 0.0f);
    mem_free(h);
}

/* Food poisoning does nothing for hours, then everything at once, and
 * then lets go: what has to be survived is the water, not the bug. */
static void test_food_poisoning(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    health_injure(h, health_debug_find("food-poisoning"), BP_ABDOMEN);

    keep(h, &e, 4.0, 1.0);
    CHECK(h->part[BP_ABDOMEN].pain < 1.0f); /* the quiet hours */
    CHECK(h->gut_upset == 0.0f);

    keep(h, &e, 6.0, 1.0);
    CHECK(h->gut_upset > 0.0f);
    CHECK(h->part[BP_ABDOMEN].pain > 1.5f);
    const float water = h->water;

    /* It is self-limiting, and it leaves the gut itself undamaged. */
    keep(h, &e, 24.0, 2.0);
    CHECK(h->food_poison < 0.3f);
    CHECK(h->water < water);           /* having cost a good deal of water */
    CHECK(h->organ[ORG_GUT] > 0.9f);   /* but the gut is fine */
    CHECK(h->peritonitis == 0.0f);     /* and it is not that kind of illness */
    mem_free(h);
}

/* Gut killed by anything at all leaks, not only by a blockage. */
static void test_dead_gut_leaks(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    h->organ[ORG_GUT] = 0.05f;
    live(h, &e, 5.0);
    CHECK(h->peritonitis > 0.0f);
    mem_free(h);
}

void test_gut_all(void)
{
    TEST_PART(test_appendix_bursts);
    TEST_PART(test_peritonitis_to_sepsis);
    TEST_PART(test_obstruction_dries);
    TEST_PART(test_obstruction_strangles);
    TEST_PART(test_food_poisoning);
    TEST_PART(test_dead_gut_leaks);
}

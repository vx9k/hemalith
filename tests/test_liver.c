/* The liver (health.c, chem.c): the amatoxin course that kills by
 * looking survivable, the encephalopathy and coagulopathy that are how
 * liver failure actually takes someone, and a torn liver. */
#include <math.h>
#include <string.h>

#include "chem.h"
#include "health.h"
#include "mem.h"
#include "test_util.h"

/* One real second is HEALTH_CLOCK game seconds, so the quantities that
 * move over hours and days are reached in minutes of play. */
#define GH(hours) ((double)(hours) * 3600.0 / HEALTH_CLOCK)

/* A liver that stays failed. The debug entry knocks it down to a
 * quarter, but a liver regrows, so left alone it climbs back and the
 * chemistry settles partway: to see what fulminant failure does, hold
 * it where it is while the body runs. */
static void failed_liver(health *h, const health_env *e, double hours)
{
    const int steps = (int)(hours / 2.0);
    for (int i = 0; i < steps; i++) {
        h->organ[ORG_LIVER] = 0.05f;
        live(h, e, GH(2.0));
        h->stomach_water = 0.5f; /* fed and watered: the liver is the only trouble */
        h->stomach_kcal = 300.0f;
    }
    h->organ[ORG_LIVER] = 0.05f;
}

/* Amatoxin kills by looking survivable: nothing at all for most of a
 * day, then violent sickness, then an apparent recovery, and only then
 * the liver. The gap is the whole danger. */
static void test_amatoxin_course(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    health_injure(h, health_debug_find("mushroom"), BP_ABDOMEN);

    /* The quiet hours: nothing to feel and nothing to measure. */
    live(h, &e, GH(6.0));
    h->stomach_water = 0.5f;
    h->stomach_kcal = 300.0f;
    CHECK(h->part[BP_ABDOMEN].pain < 1.0f);
    CHECK(h->organ[ORG_LIVER] > 0.99f);
    CHECK(h->conscious == CONS_ALERT);

    /* Then the sickness. */
    live(h, &e, GH(8.0)); /* ~14 h */
    CHECK(h->part[BP_ABDOMEN].pain > 3.0f);
    CHECK(h->gut_upset > 0.0f);
    h->stomach_water = 0.5f;
    h->stomach_kcal = 300.0f;

    /* Then it lets go, and the body feels well: still no jaundice, no
     * confusion, nothing wrong to find. This is when someone decides
     * they are better. */
    for (int i = 0; i < 7; i++) {
        live(h, &e, GH(2.0)); /* to ~28 h, drinking through it */
        h->stomach_water = 0.5f;
        h->stomach_kcal = 300.0f;
    }
    CHECK(h->part[BP_ABDOMEN].pain < 1.0f);
    CHECK(h->conscious == CONS_ALERT);
    CHECK(h->serum.bilirubin < 15.0f);
    /* But the liver has been going the whole time. */
    CHECK(h->organ[ORG_LIVER] < 0.95f);
    mem_free(h);
}

/* And then it finishes: the clotting factors run out and the ammonia
 * the liver no longer clears puts the brain out. */
static void test_amatoxin_kills(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    health_injure(h, health_debug_find("mushroom"), BP_ABDOMEN);
    for (int i = 0; i < 24; i++) {
        live(h, &e, GH(4.0));
        h->stomach_water = 0.5f; /* drinking through the sickness */
        h->stomach_kcal = 300.0f;
    }
    CHECK(h->amatox_h > 90.0f);
    CHECK(h->organ[ORG_LIVER] < 0.1f);
    CHECK(h->serum.bilirubin > 40.0f);  /* yellow */
    CHECK(h->serum.clotting < 0.2f);    /* and bleeding */
    CHECK(h->serum.ammonia > 150.0f);   /* and not wakeable */
    CHECK(!health_awake(h));
    mem_free(h);
}

/* Hepatic encephalopathy: a liver that cannot turn ammonia into urea
 * puts the brain out with nothing else obviously wrong. */
static void test_encephalopathy(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    CHECK(fabsf(h->serum.ammonia - AMMONIA_NORMAL) < 1.0f);

    failed_liver(h, &e, 36.0);
    CHECK(h->serum.ammonia > 100.0f);
    CHECK(h->conscious < CONS_ALERT);
    /* The blood and the breathing are fine: nothing in the circulation
     * explains it. (The sugar goes too, since the same liver holds that
     * up; in a real failure both arrive together.) */
    CHECK(h->sao2 > 0.85f);
    CHECK(h->rhythm == RHYTHM_SINUS);
    mem_free(h);

    /* The coupling on its own: ammonia in an otherwise well body. */
    health *w = new_body(1);
    live(w, &e, 5.0);
    CHECK(w->conscious == CONS_ALERT);
    w->serum.ammonia = 200.0f;
    live(w, &e, 5.0);
    CHECK(w->serum.glucose > GLUCOSE_LOW); /* the sugar is fine */
    CHECK(w->conscious < CONS_ALERT);      /* and still the brain is not */
    mem_free(w);
}

/* The clotting factors are made, not cleared, so a liver that fails now
 * bleeds badly later: the body bleeds worse a day on than it did at the
 * moment the liver went. */
static void test_coagulopathy_lags(void)
{
    health_env e = calm_env();
    health *early = new_body(1);
    early->organ[ORG_LIVER] = 0.05f;
    live(early, &e, GH(0.5));
    CHECK(early->serum.clotting > 0.8f); /* the factors are still in there */

    health *late = new_body(1);
    failed_liver(late, &e, 24.0);
    CHECK(late->serum.clotting < 0.2f);
    mem_free(late);
    mem_free(early);
}

/* Yellow comes from the bilirubin, so it arrives late and stays after
 * the liver itself is better. */
static void test_jaundice_follows_bilirubin(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    failed_liver(h, &e, 2.0);
    health_senses v = health_get_senses(h);
    CHECK(v.jaundice < 0.05f); /* not yet: the bilirubin has not built up */

    failed_liver(h, &e, 48.0);
    CHECK(h->serum.bilirubin > 60.0f);
    v = health_get_senses(h);
    CHECK(v.jaundice > 0.1f);

    /* Mend the liver: the yellow outlasts it. */
    h->organ[ORG_LIVER] = 1.0f;
    live(h, &e, GH(2.0));
    h->organ[ORG_LIVER] = 1.0f;
    v = health_get_senses(h);
    CHECK(v.jaundice > 0.05f);
    mem_free(h);
}

/* A torn liver bleeds into the abdomen. */
static void test_liver_tear(void)
{
    health_env e = calm_env();
    health *h = new_body(1);
    const float blood = h->blood;
    health_injure(h, health_debug_find("liver-tear"), BP_ABDOMEN);
    CHECK(h->part[BP_ABDOMEN].internal > 10.0f);
    live(h, &e, 60.0);
    CHECK(h->blood < blood); /* losing it inside */
    CHECK(h->organ[ORG_LIVER] < 0.7f);
    mem_free(h);
}

void test_liver_all(void)
{
    TEST_PART(test_amatoxin_course);
    TEST_PART(test_amatoxin_kills);
    TEST_PART(test_encephalopathy);
    TEST_PART(test_coagulopathy_lags);
    TEST_PART(test_jaundice_follows_bilirubin);
    TEST_PART(test_liver_tear);
}

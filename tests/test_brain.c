/* The motor centres (brain.c) and the drive they send down (motor.c):
 * oxygen takes the cortex before the brainstem, pressure in the skull
 * marches from the top down, a blow reaches the brainstem only when it is
 * severe, every joint's straightening direction is read off the skeleton,
 * and the classic postures come out of which tracts are left rather than
 * out of any table. */
#include <math.h>
#include <string.h>

#include "brain.h"
#include "health.h"
#include "mem.h"
#include "motor.h"
#include "physics.h"
#include "test_util.h"

#define PI_D 3.14159265358979323846
#define DEG (PI_D / 180.0)

/* A brain with everything from the top down to `lowest` destroyed. */
static void lesion(brain *b, int lowest)
{
    brain_init(b);
    for (int c = 0; c <= lowest; c++) brain_injure(b, c, -1, 1.0f);
}

static void test_whole_brain(void)
{
    brain b = {0};
    brain_init(&b);
    for (int c = 0; c < BR_CENTRES; c++)
        for (int s = 0; s < BR_SIDES; s++) CHECK(b.ok[c][s] == 1.0f);
    CHECK(brain_depth(&b) == 0);
    CHECK(brain_motor_score(&b) == 6);
    CHECK(!strcmp(brain_posture_name(&b), "normal"));

    brain_tracts t = {0};
    brain_drive(&b, &t);
    for (int s = 0; s < BR_SIDES; s++) {
        CHECK(t.cortico[s] == 1.0f);
        CHECK(t.rubro[s] == 1.0f);
        CHECK(t.extensor[s] == 1.0f);
        CHECK(t.inhibit[s] == 1.0f); /* the cortex is there to drive it */
    }
}

/* The postures are not written down anywhere: they are what is left when
 * each level goes. Losing the cortex releases the extensors but leaves
 * the red nucleus bending the arms; losing the midbrain too takes that
 * away; below the pons nothing drives anything. */
static void test_lesion_levels(void)
{
    brain b = {0};

    lesion(&b, BR_CORTEX);
    CHECK(brain_depth(&b) == 1);
    CHECK(!strcmp(brain_posture_name(&b), "decorticate"));
    CHECK(brain_motor_score(&b) == 3);
    brain_tracts t = {0};
    brain_drive(&b, &t);
    CHECK(t.cortico[0] == 0.0f);
    CHECK(t.rubro[0] == 1.0f);       /* still bending the arms */
    CHECK(t.extensor[0] > 0.0f);     /* and the extensors are up */
    CHECK(t.inhibit[0] == 0.0f);     /* nothing damping them: the gate is shut */

    lesion(&b, BR_RED);
    CHECK(brain_depth(&b) == 2);
    CHECK(!strcmp(brain_posture_name(&b), "decerebrate"));
    CHECK(brain_motor_score(&b) == 2);
    brain_drive(&b, &t);
    CHECK(t.rubro[0] == 0.0f);
    CHECK(t.extensor[0] > 0.0f);

    lesion(&b, BR_PONTINE);
    CHECK(!strcmp(brain_posture_name(&b), "flaccid"));
    CHECK(brain_motor_score(&b) == 1);
    brain_drive(&b, &t);
    CHECK(t.extensor[0] == 0.0f);
}

/* One hemisphere gone and the other whole: the body still has a side
 * that works, so it is not posturing. */
static void test_one_side(void)
{
    brain b = {0};
    brain_init(&b);
    brain_injure(&b, BR_CORTEX, 0, 1.0f);
    CHECK(b.ok[BR_CORTEX][0] == 0.0f);
    CHECK(b.ok[BR_CORTEX][1] == 1.0f);
    CHECK(brain_depth(&b) == 0); /* not lost: half of it still works */
    brain_tracts t = {0};
    brain_drive(&b, &t);
    CHECK(t.cortico[0] == 0.0f);
    CHECK(t.cortico[1] == 1.0f);
    CHECK(t.inhibit[0] == 0.0f); /* that side's extensors are released */
    CHECK(t.inhibit[1] == 1.0f);
    CHECK(!strcmp(brain_posture_name(&b), "decorticate")); /* on the one side */
}

/* Cortical neurons go first and the brainstem's last. */
static void test_hypoxia_takes_the_cortex_first(void)
{
    brain b = {0};
    brain_init(&b);
    const brain_input none = {.o2 = 0.0f, .icp = 10.0f};
    for (int i = 0; i < 60 * 120; i++) brain_step(&b, &none, 1.0 / 60.0); /* two minutes */
    CHECK(b.ok[BR_CORTEX][0] < b.ok[BR_RED][0]);
    CHECK(b.ok[BR_RED][0] < b.ok[BR_MEDULLARY][0]);
    CHECK(b.ok[BR_MEDULLARY][0] > 0.5f); /* the brainstem is still going */

    /* Delivery that keeps the lights on costs the brain nothing. */
    brain fed = {0};
    brain_init(&fed);
    const brain_input ok = {.o2 = 1.0f, .icp = 10.0f};
    for (int i = 0; i < 60 * 600; i++) brain_step(&fed, &ok, 1.0 / 60.0);
    CHECK(fed.ok[BR_CORTEX][0] == 1.0f);

    /* Long enough without any and it postures on the way down: the
     * cortex is gone while the rest is still driving. */
    brain dying = {0};
    brain_init(&dying);
    for (int i = 0; i < 60 * 240; i++) brain_step(&dying, &none, 1.0 / 60.0); /* four minutes */
    CHECK(dying.ok[BR_CORTEX][0] < 0.5f);
    CHECK(dying.ok[BR_RED][0] > 0.5f);
    CHECK(!strcmp(brain_posture_name(&dying), "decorticate"));
    /* It goes on down from there: the arms straighten once the midbrain
     * follows the cortex, and by a quarter of an hour nothing is left. */
    for (int i = 0; i < 60 * 240; i++) brain_step(&dying, &none, 1.0 / 60.0);
    CHECK(!strcmp(brain_posture_name(&dying), "decerebrate"));
    for (int i = 0; i < 60 * 480; i++) brain_step(&dying, &none, 1.0 / 60.0);
    CHECK(!strcmp(brain_posture_name(&dying), "flaccid"));
}

/* A swelling brain is squeezed from the top down. */
static void test_pressure_marches_down(void)
{
    brain b = {0};
    brain_init(&b);
    const brain_input high = {.o2 = 1.0f, .icp = 45.0f};
    for (int i = 0; i < 60 * 120; i++) brain_step(&b, &high, 1.0 / 60.0);
    CHECK(b.ok[BR_CORTEX][0] < b.ok[BR_RED][0]);
    CHECK(b.ok[BR_RED][0] < 1.0f);        /* 45 mmHg is past the midbrain */
    CHECK(b.ok[BR_MEDULLARY][0] == 1.0f); /* but not the medulla */

    /* Normal pressure does nothing at all. */
    brain calm = {0};
    brain_init(&calm);
    const brain_input low = {.o2 = 1.0f, .icp = 12.0f};
    for (int i = 0; i < 60 * 600; i++) brain_step(&calm, &low, 1.0 / 60.0);
    CHECK(calm.ok[BR_CORTEX][0] == 1.0f);
}

/* A blow marks the cortex easily and the brainstem only when it is hard
 * enough to shear that deep. */
static void test_blow_depth(void)
{
    brain mild = {0};
    brain_init(&mild);
    brain_trauma(&mild, 0.5f);
    CHECK(mild.ok[BR_CORTEX][0] < 1.0f);
    CHECK(mild.ok[BR_RED][0] == 1.0f);
    CHECK(mild.ok[BR_MEDULLARY][0] == 1.0f);

    brain bad = {0};
    brain_init(&bad);
    brain_trauma(&bad, 1.3f);
    CHECK(bad.ok[BR_CORTEX][0] < 0.5f);
    CHECK(bad.ok[BR_RED][0] < 1.0f);
    CHECK(bad.ok[BR_VESTIB][0] < 1.0f);

    /* A knock that does not reach the threshold leaves the centres alone. */
    brain tap = {0};
    brain_init(&tap);
    brain_trauma(&tap, 0.2f);
    CHECK(tap.ok[BR_CORTEX][0] == 1.0f);
}

/* Which way a joint straightens is read off the skeleton, not a table.
 * The ankle is the one that catches a rule built on joint angles alone:
 * pointing the foot down is what straightens the leg, and it is what an
 * extended body does, though the angle grows the same way the knee's
 * bending one does. */
static void test_joint_roles(void)
{
    ragdoll *r = mem_alloc(sizeof *r);
    ragdoll_init(r, 75.0f);
    int bends = 0, straightens = 0, ankle = 0, knee = 0, elbow = 0;
    for (int j = 0; j < r->links; j++) {
        const int e = motor_extends(r, j);
        CHECK(e >= -1 && e <= 1);
        if (e > 0) straightens++;
        else if (e < 0) bends++;
        if (r->bone[j] == SK_HIP_R + 1 && e) knee++;
        if (r->bone[j] == SK_HIP_R + 2 && e) ankle++;
        if (r->bone[j] == SK_SHOULDER_R + 1 && e) elbow++;
    }
    /* Every limb joint that bends has a direction, both ways are used,
     * and the knee, ankle and elbow each have exactly one axis that
     * lengthens the limb: the others only twist it. */
    CHECK(bends > 0);
    CHECK(straightens > 0);
    CHECK(knee == 1);
    CHECK(ankle == 1);
    CHECK(elbow == 1);

    /* It is the same for both sides, since it comes from the skeleton. */
    for (int j = 0; j < r->links; j++) {
        if (r->bone[j] != SK_HIP_R + 1) continue;
        for (int k = 0; k < r->links; k++)
            if (r->bone[k] == SK_HIP_L + 1 && r->axis[k] == r->axis[j])
                CHECK(motor_extends(r, j) == motor_extends(r, k) || motor_extends(r, k) == 0);
    }
    mem_free(r);
}

/* The link that bends a bone, or -1. */
static int bend_link(const ragdoll *r, int bone)
{
    for (int j = 0; j < r->links; j++)
        if (r->bone[j] == bone && motor_extends(r, j)) return j;
    return -1;
}

/* How far a joint has been taken toward bending, in radians: positive
 * means more bent, whichever way its angle happens to run. */
static double bent(const ragdoll *r, int j) { return r->q[j] * -motor_extends(r, j); }

/* What a run leaves the limbs at, in radians bent from where they began. */
typedef struct {
    double elbow, hip, knee;
} limbs;

/* Hangs a body from its pelvis with nothing but the given tracts
 * reaching it, and reports where its limbs end up. */
static limbs posture_run(const brain *b)
{
    test_world t = {0};
    tw_init(&t);
    ragdoll *r = mem_alloc(sizeof *r);
    muscles *ms = mem_alloc(sizeof *ms);
    muscle_cmd *c = mem_alloc(sizeof *c);
    ragdoll_init(r, 75.0f);
    /* Held clear of the ground, so what the limbs do is the muscles'
     * doing and not the floor's. */
    for (int k = 0; k < 3; k++) r->root[k] = k == 1 ? GROUND + 3.0 : 0.5;
    memcpy(r->pin, r->root, sizeof r->pin);
    r->pin_k = 75.0 * 25.0 * 25.0;
    r->pin_rot[3] = 1.0;
    r->pin_kr = 2000.0;
    muscle_init(ms);
    muscle_cmd_init(c);
    c->drive = 0.0f; /* past deciding anything: only the tracts are left */
    c->aim = NULL;

    brain_tracts bt = {0};
    brain_drive(b, &bt);
    motor_tracts mt = {0};
    for (int s = 0; s < MOTOR_SIDES; s++) {
        mt.cortico[s] = bt.cortico[s];
        mt.rubro[s] = bt.rubro[s];
        mt.extensor[s] = bt.extensor[s];
        mt.inhibit[s] = bt.inhibit[s];
    }
    motor_drive(r, &mt, c);

    const int ej = bend_link(r, SK_SHOULDER_R + 1), hj = bend_link(r, SK_HIP_R), kj = bend_link(r, SK_HIP_R + 1);
    CHECK(ej >= 0 && hj >= 0 && kj >= 0);
    limbs was = {0}, now = {0};
    if (ej < 0 || hj < 0 || kj < 0) {
        mem_free(c);
        mem_free(ms);
        mem_free(r);
        tw_free(&t);
        return now; /* CHECK goes on after a failure */
    }
    was.elbow = bent(r, ej);
    was.hip = bent(r, hj);
    was.knee = bent(r, kj);
    for (int i = 0; i < (int)lround(4.0 * PHYS_HZ); i++) {
        muscle_step(ms, r, c, PHYS_DT);
        ragdoll_step(r, &t.w, PHYS_DT);
    }
    now.elbow = bent(r, ej) - was.elbow;
    now.hip = bent(r, hj) - was.hip;
    now.knee = bent(r, kj) - was.knee;
    mem_free(c);
    mem_free(ms);
    mem_free(r);
    tw_free(&t);
    return now;
}

/* The headline: nothing in the code says "decorticate" or "decerebrate",
 * and yet the arms come up with the cortex gone and go down with the
 * midbrain gone too, while the legs push out in both. */
static void test_posture_emerges(void)
{
    brain b = {0};
    brain_init(&b);
    /* A body whose brain is whole, but which is past driving it: a faint
     * leaves it limp, because the cortex is still damping the posturing. */
    const limbs fainted = posture_run(&b);

    lesion(&b, BR_CORTEX);
    const limbs cort = posture_run(&b);
    lesion(&b, BR_RED);
    const limbs dec = posture_run(&b);
    lesion(&b, BR_MEDULLARY);
    const limbs flat = posture_run(&b);

    /* Nothing is driving anything in either of those two, and they come
     * out alike: hanging, not held. */
    CHECK(fabs(fainted.elbow - flat.elbow) < 1.0 * DEG);
    CHECK(fabs(fainted.hip - flat.hip) < 1.0 * DEG);

    /* Decorticate: the arms bend, well past where they merely hang. */
    CHECK(cort.elbow > flat.elbow + 20.0 * DEG);
    /* Decerebrate: they are driven the other way instead. */
    CHECK(dec.elbow < cort.elbow - 20.0 * DEG);
    CHECK(dec.elbow < flat.elbow);

    /* The legs push out in both, since the extensors are released in
     * both: that is what tells the arms apart from the legs. The hip is
     * where it shows, carrying the whole leg. */
    CHECK(cort.hip < flat.hip - 20.0 * DEG);
    CHECK(dec.hip < flat.hip - 20.0 * DEG);
    CHECK(fabs(cort.hip - dec.hip) < 10.0 * DEG); /* alike: the same tracts do it */
    /* The knee straightens too, though a hanging leg has little room. */
    CHECK(cort.knee < flat.knee);
    CHECK(dec.knee < flat.knee);
}

/* A cord injury stops the tracts the same way it stops the voluntary
 * drive, which is why a broken neck leaves a body slack rather than
 * posturing, however intact its brainstem is. */
static void test_cord_stops_the_tracts(void)
{
    health *h = new_body(1);
    brain_tracts t = {0};
    health_tracts(h, &t);
    CHECK(t.extensor[0] > 0.0f);

    /* C5 spares the shoulder and the biceps, so some of the arm's drive
     * still gets through, while nothing reaches the legs at all. */
    health_spinal_injure(h, SPINE_C5, 1);
    health_tracts(h, &t);
    CHECK(t.rubro[0] > 0.2f && t.rubro[0] < 0.6f);
    CHECK(t.extensor[0] == 0.0f);
    /* The brain itself is untouched: it is the road that is cut. */
    CHECK(health_brain(h)->ok[BR_CORTEX][0] == 1.0f);
    mem_free(h);

    /* Higher up, nothing gets through at all: a broken neck leaves the
     * body slack however intact its brainstem is. */
    health *n = new_body(1);
    health_spinal_injure(n, SPINE_C3, 1);
    health_tracts(n, &t);
    CHECK(t.rubro[0] == 0.0f);
    CHECK(t.extensor[0] == 0.0f);
    CHECK(t.cortico[0] == 0.0f);
    CHECK(!strcmp(brain_posture_name(health_brain(n)), "normal"));
    mem_free(n);
}

/* The debug lesions reach the centres, so a lesion level can be walked
 * through in game. */
static void test_debug_lesions(void)
{
    static const char *const NAMES[] = {"cortex", "midbrain", "pons", "medulla"};
    static const int DEPTH[] = {1, 2, 4, 5};
    for (int i = 0; i < 4; i++) {
        health *h = new_body(1);
        const int k = health_debug_find(NAMES[i]);
        CHECK(k >= 0);
        health_injure(h, k, BP_HEAD);
        CHECK(brain_depth(health_brain(h)) == DEPTH[i]);
        mem_free(h);
    }

    /* A hard blow to the head gets there by itself, with no debug entry. */
    health *h = new_body(1);
    health_blunt(h, BP_HEAD, 14.0);
    CHECK(health_brain(h)->ok[BR_CORTEX][0] < 1.0f);
    mem_free(h);
}

/* Being awake is the cortex's doing. */
static void test_no_cortex_no_waking(void)
{
    health *h = new_body(1);
    health_env e = calm_env();
    live(h, &e, 5.0);
    CHECK(health_awake(h));

    brain_injure(&h->mind, BR_CORTEX, -1, 1.0f);
    live(h, &e, 5.0);
    CHECK(!health_awake(h));
    CHECK(!strcmp(brain_posture_name(health_brain(h)), "decorticate"));

    /* One hemisphere is enough to stay in the world. */
    health *half = new_body(1);
    brain_injure(&half->mind, BR_CORTEX, 0, 1.0f);
    live(half, &e, 5.0);
    CHECK(health_awake(half));
    mem_free(half);
    mem_free(h);
}

/* What the tracts ask of the muscles, for a body posed at rest. */
static void urges(const brain *b, muscle_cmd *c, const ragdoll *r)
{
    brain_tracts bt = {0};
    brain_drive(b, &bt);
    motor_tracts mt = {0};
    for (int s = 0; s < MOTOR_SIDES; s++) {
        mt.cortico[s] = bt.cortico[s];
        mt.rubro[s] = bt.rubro[s];
        mt.extensor[s] = bt.extensor[s];
        mt.inhibit[s] = bt.inhibit[s];
    }
    motor_drive(r, &mt, c);
}

static int any_urge(const muscle_cmd *c)
{
    for (int m = 0; m < MU_COUNT; m++)
        if (c->urge[m] > 0.0f) return 1;
    return 0;
}

/* The drive itself: nothing asked of the muscles while the cortex is
 * damping the brainstem, something asked once it is gone, the same
 * answer every time, and a cut nerve still has the last word. */
static void test_drive(void)
{
    ragdoll *r = mem_alloc(sizeof *r);
    muscle_cmd *c = mem_alloc(sizeof *c);
    ragdoll_init(r, 75.0f);
    brain b = {0};

    /* A whole brain asks for nothing: it is in charge instead. */
    brain_init(&b);
    muscle_cmd_init(c);
    urges(&b, c, r);
    CHECK(!any_urge(c));
    brain_tracts bt = {0};
    brain_drive(&b, &bt);
    motor_tracts mt = {0};
    for (int s = 0; s < MOTOR_SIDES; s++) {
        mt.inhibit[s] = bt.inhibit[s];
        mt.extensor[s] = bt.extensor[s];
    }
    CHECK(!motor_posturing(&mt));

    /* With the cortex gone it does, and the same every time. */
    lesion(&b, BR_CORTEX);
    muscle_cmd_init(c);
    urges(&b, c, r);
    CHECK(any_urge(c));
    muscle_cmd *again = mem_alloc(sizeof *again);
    muscle_cmd_init(again);
    urges(&b, again, r);
    for (int m = 0; m < MU_COUNT; m++) CHECK(again->urge[m] == c->urge[m]);

    /* Both sides alike, since both hemispheres went. */
    int left = 0, right = 0;
    for (int m = 0; m < MU_SIDE; m++) {
        if (c->urge[m] > 0.0f) right++;
        if (c->urge[m + MU_SIDE] > 0.0f) left++;
    }
    CHECK(right > 0);
    CHECK(right == left);

    /* Nothing reaches a muscle whose nerve is gone, however hard the
     * brainstem pulls: muscle_step takes strength off the urge too. */
    muscles *ms = mem_alloc(sizeof *ms);
    muscle_init(ms);
    memset(c->strength, 0, sizeof c->strength);
    muscle_step(ms, r, c, PHYS_DT);
    for (int m = 0; m < MU_COUNT; m++) CHECK(ms->u[m] == 0.0f);

    mem_free(ms);
    mem_free(again);
    mem_free(c);
    mem_free(r);
}

/* Half a centre is not a lost one, and the damage adds up. */
static void test_partial(void)
{
    brain b = {0};
    brain_init(&b);
    brain_injure(&b, BR_CORTEX, -1, 0.3f);
    CHECK(b.ok[BR_CORTEX][0] > 0.65f && b.ok[BR_CORTEX][0] < 0.75f);
    CHECK(brain_depth(&b) == 0);
    brain_tracts t = {0};
    brain_drive(&b, &t);
    CHECK(t.inhibit[0] > 0.65f); /* still damping, in proportion */

    brain_injure(&b, BR_CORTEX, -1, 0.5f);
    CHECK(b.ok[BR_CORTEX][0] < 0.25f);
    CHECK(brain_depth(&b) == 1);
    /* It never goes below nothing, nor above whole. */
    brain_injure(&b, BR_CORTEX, -1, 5.0f);
    CHECK(b.ok[BR_CORTEX][0] == 0.0f);
    brain_injure(&b, BR_CORTEX, -1, -1.0f); /* refused */
    CHECK(b.ok[BR_CORTEX][0] == 0.0f);
    /* An index off the end is ignored rather than written through. */
    brain_injure(&b, BR_CENTRES, -1, 1.0f);
    brain_injure(&b, -1, -1, 1.0f);
}

void test_brain_all(void)
{
    test_whole_brain();
    test_lesion_levels();
    test_one_side();
    test_hypoxia_takes_the_cortex_first();
    test_pressure_marches_down();
    test_blow_depth();
    test_joint_roles();
    test_posture_emerges();
    test_cord_stops_the_tracts();
    test_debug_lesions();
    test_no_cortex_no_waking();
    test_drive();
    test_partial();
}

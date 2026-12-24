/* The descending drive; see motor.h for why no posture is named here. */
#include "motor.h"

#include "mem.h"
#include "skeleton.h"

#include <math.h>

/* How hard each tract can pull on a muscle it facilitates, as activation.
 * Decerebrate rigidity is the stronger of the two: with the cortex gone
 * the extensors have nothing damping them and a body in it is stiff
 * enough to be held out straight by the head and heels. */
#define EXTENSOR_PULL 0.70f
#define RUBRO_PULL 0.55f

/* Below this share of its largest moment arm a muscle is not doing that
 * joint's bending or straightening, whatever else it crosses. */
#define PRINCIPAL 0.5

typedef enum { REG_TRUNK, REG_ARM, REG_LEG } region;

static region region_of(int bone)
{
    if (bone >= SK_HIP_R) return REG_LEG;
    if (bone >= SK_SCAPULA_R) return REG_ARM;
    return REG_TRUNK;
}

/* The side of the body a bone is on, or -1 for the midline. */
static int side_of(int bone)
{
    if (bone >= SK_HIP_L) return 1;
    if (bone >= SK_HIP_R) return 0;
    if (bone >= SK_SCAPULA_L) return 1;
    if (bone >= SK_SCAPULA_R) return 0;
    return -1;
}

static int sign_of(double v, double scale) { return v > scale ? 1 : v < -scale ? -1 : 0; }

/* Which way each link straightens its limb. It depends only on the
 * skeleton, since it is read off a pose of the skeleton's own making, so
 * it is worked out once, as muscle.c fits its muscles once. */
static int g_ext[RAG_LINKS];
static int g_ext_ready;

typedef struct {
    double pivot[RAG_LINKS][3], axis[RAG_LINKS][3], rot[SK_BONES][3][3], at[SK_BONES][3];
} frames;

static void build_ext(const ragdoll *r)
{
    /* Read it off a pose halfway through every joint's range. At the ends
     * of a range the limb is straight and turning the joint barely changes
     * its reach, so the sign there says nothing; halfway bent it is
     * unambiguous, and it is the same pose for every body. The body is
     * stood at the origin unturned, which changes no sign: both the reach
     * and the swing turn with it. */
    ragdoll *ref = mem_alloc(sizeof *ref);
    *ref = *r;
    for (int k = 0; k < 3; k++) ref->root[k] = 0.0;
    ref->rot[0] = ref->rot[1] = ref->rot[2] = 0.0;
    ref->rot[3] = 1.0;
    for (int k = 0; k < ref->links; k++) {
        ref->q[k] = 0.5 * (ref->lo[k] + ref->hi[k]);
        ref->qd[k] = 0.0;
    }
    frames *f = mem_alloc(sizeof *f);
    ragdoll_frames(ref, f->pivot, f->axis, f->rot, f->at);

    for (int j = 0; j < RAG_LINKS; j++) g_ext[j] = 0;
    for (int j = 0; j < ref->links; j++) {
        const int bone = ref->bone[j];
        const sk_bone *sb = skel_bone(bone);
        if (!sb || sb->parent < 0) continue;

        /* Straightening a joint brings the part below it into line with
         * the part above: that is what extension is, and it is local, so
         * it needs no notion of which way is up and no table of joints.
         * It reads the ankle right for the same reason it reads the knee
         * right, since a pointed foot carries on the line of the shin;
         * and a forearm turning over changes no angle, so it comes out as
         * neither a bend nor a straightening. */
        double above[3] = {0.0, 0.0, 0.0}, below[3] = {0.0, 0.0, 0.0};
        /* A limb hangs from the trunk rather than carrying on from the
         * short step out to the shoulder or the hip, so for those the
         * line above the joint is the trunk's own, running down it. */
        if (region_of(bone) != REG_TRUNK && region_of(sb->parent) == REG_TRUNK) {
            for (int k = 0; k < 3; k++) above[k] = f->at[SK_PELVIS][k] - f->at[SK_CHEST][k];
        } else {
            for (int k = 0; k < 3; k++) above[k] = f->at[bone][k] - f->at[sb->parent][k];
        }
        /* The line below is the next bone along, not the far tip: the
         * forearm, not the fingers. Taking the tip would let a wrist or a
         * forearm turning over swing the far end about and look like a
         * bend, when the segment itself has not moved at all. */
        double far = -1.0, tip[3] = {0.0, 0.0, 0.0};
        for (int b = 0; b < SK_BONES; b++) {
            const sk_bone *cb = skel_bone(b);
            if (!cb || cb->parent != bone) continue;
            double d = 0.0;
            for (int k = 0; k < 3; k++) {
                const double g = f->at[b][k] - f->at[bone][k];
                d += g * g;
            }
            if (d > far) {
                far = d;
                for (int k = 0; k < 3; k++) tip[k] = f->at[b][k];
            }
        }
        if (far <= 0.0) continue;
        for (int k = 0; k < 3; k++) below[k] = tip[k] - f->at[bone][k];
        const double la = sqrt(above[0] * above[0] + above[1] * above[1] + above[2] * above[2]);
        const double lb = sqrt(below[0] * below[0] + below[1] * below[1] + below[2] * below[2]);
        if (la <= 1e-6 || lb <= 1e-6) continue;
        for (int k = 0; k < 3; k++) {
            above[k] /= la;
            below[k] /= lb;
        }
        /* Turning the joint swings the part below it; the two come into
         * line as that swing carries it along the line above. */
        const double *a = f->axis[j];
        const double v[3] = {a[1] * below[2] - a[2] * below[1], a[2] * below[0] - a[0] * below[2],
                             a[0] * below[1] - a[1] * below[0]};
        const double swing = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (swing <= 1e-6) continue;
        double dot = 0.0;
        for (int k = 0; k < 3; k++) dot += v[k] * above[k];
        g_ext[j] = sign_of(dot / swing, 0.25);
    }
    mem_free(f);
    mem_free(ref);
    g_ext_ready = 1;
}

int motor_extends(const ragdoll *r, int j)
{
    if (!g_ext_ready) build_ext(r);
    return j >= 0 && j < r->links ? g_ext[j] : 0;
}

typedef struct {
    double len[MU_COUNT], arm[MU_COUNT][MU_LINKS];
} drive_work;

int motor_posturing(const motor_tracts *t)
{
    for (int s = 0; s < MOTOR_SIDES; s++) {
        const float released = 1.0f - t->inhibit[s];
        if ((t->extensor[s] * EXTENSOR_PULL + t->rubro[s] * RUBRO_PULL) * released > 0.01f) return 1;
    }
    return 0;
}

void motor_drive(const ragdoll *r, const motor_tracts *t, muscle_cmd *c)
{
    if (!g_ext_ready) build_ext(r);
    drive_work *wk = mem_alloc(sizeof *wk);
    muscle_paths(r, wk->len, wk->arm);

    for (int m = 0; m < MU_COUNT; m++) {
        const mu_fit *fit = muscle_fit(m);
        /* The joint this muscle mostly works, and which way it takes it. */
        double most = 0.0;
        for (int k = 0; k < fit->links; k++) most = fmax(most, fabs(wk->arm[m][k]));
        float urge = 0.0f;
        if (most > 0.0) {
            for (int k = 0; k < fit->links; k++) {
                const int j = fit->link[k];
                const double a = wk->arm[m][k];
                if (fabs(a) < PRINCIPAL * most || !g_ext[j]) continue;
                int side = side_of(r->bone[j]);
                /* A muscle across the midline answers to both sides; take
                 * the stronger, as the stronger half of the brain wins. */
                const int lo = side < 0 ? 0 : side, hi = side < 0 ? MOTOR_SIDES - 1 : side;
                /* It straightens the joint if its pull turns the joint the
                 * way that carries the limb further out. */
                const int straightens = (a > 0.0) == (g_ext[j] > 0);
                for (side = lo; side <= hi; side++) {
                    /* The medullary formation damps the posturing tone,
                     * and the cortex is what drives it to: that is why a
                     * body whose cortex is working goes limp when it
                     * faints, and why one that has lost it stiffens. */
                    const float released = 1.0f - t->inhibit[side];
                    float pull = 0.0f;
                    if (straightens) pull = EXTENSOR_PULL * t->extensor[side] * released;
                    else if (region_of(r->bone[j]) == REG_ARM) pull = RUBRO_PULL * t->rubro[side] * released;
                    if (pull > urge) urge = pull;
                }
            }
        }
        c->urge[m] = urge;
    }
    mem_free(wk);
}

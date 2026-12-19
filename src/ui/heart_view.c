/* The heart view (heart_view.h): the simulated heart's geometry, drawn as
 * a frontal cutaway with the ui batch's quads, lines and polygons. */
#include "heart_view.h"

#include <math.h>

#include "mathlib.h"

#define HV_PI 3.14159265358979323846f
#define HV_MAX_PTS 16
#define HV_FLOW_REF 420.0f /* mL/s, about a resting heart's peak forward flow */
#define HV_HEART_SCALE 15.0f /* mL, the left ventricle's unstressed volume at heart_size 1 */

/* The four chambers' displayed full volumes in millilitres, in the order
 * of the templates below: at that volume the chamber fills the box. */
static const float HV_FULL[HV_CH_COUNT] = {75.0f, 145.0f, 85.0f, 165.0f};
static const int HV_CHAMBER[HV_CH_COUNT] = {CC_RA, CC_RV, CC_LA, CC_LV};

/* Frontal cutaway coordinates, 0 at the top left of the heart's box. The
 * right heart is the viewer's left, as in the anatomical plates. */
static const float HV_RA_UV[] = {0.10f, 0.10f, 0.34f, 0.08f, 0.40f, 0.20f, 0.38f, 0.38f, 0.16f, 0.40f, 0.08f, 0.24f};
static const float HV_RV_UV[] = {0.12f, 0.40f, 0.34f, 0.38f, 0.46f, 0.46f, 0.44f,
                                 0.68f, 0.34f, 0.88f, 0.18f, 0.82f, 0.10f, 0.58f};
static const float HV_LA_UV[] = {0.56f, 0.08f, 0.82f, 0.10f, 0.88f, 0.22f, 0.82f, 0.36f, 0.58f, 0.38f, 0.52f, 0.22f};
static const float HV_LV_UV[] = {0.48f, 0.38f, 0.72f, 0.36f, 0.84f, 0.44f, 0.82f, 0.64f,
                                 0.70f, 0.88f, 0.58f, 0.98f, 0.46f, 0.70f, 0.44f, 0.50f};
/* The heart's outer silhouette, a convex hull around the four chambers:
 * the myocardium between them is one body, not a gap. */
static const float HV_BODY_UV[] = {0.06f, 0.50f, 0.08f, 0.20f, 0.20f, 0.06f, 0.40f, 0.04f, 0.52f, 0.06f,
                                   0.72f, 0.06f, 0.90f, 0.18f, 0.92f, 0.36f, 0.86f, 0.56f, 0.78f, 0.82f,
                                   0.62f, 0.98f, 0.48f, 0.94f, 0.30f, 0.92f, 0.12f, 0.74f};
static const struct {
    const float *uv;
    int n;
    float cx, cy; /* the pivot the chamber's fill moves about */
} HV_SHAPE[HV_CH_COUNT] = {
    {HV_RA_UV, (int)(sizeof HV_RA_UV / sizeof HV_RA_UV[0] / 2), 0.24f, 0.24f},
    {HV_RV_UV, (int)(sizeof HV_RV_UV / sizeof HV_RV_UV[0] / 2), 0.27f, 0.62f},
    {HV_LA_UV, (int)(sizeof HV_LA_UV / sizeof HV_LA_UV[0] / 2), 0.70f, 0.23f},
    {HV_LV_UV, (int)(sizeof HV_LV_UV / sizeof HV_LV_UV[0] / 2), 0.64f, 0.64f},
};

typedef struct {
    float x, y, w, h;
} hv_frame;

typedef struct {
    float p[2 * HV_MAX_PTS];
    int n;
} hv_shape;

static uint32_t hv_mix(uint32_t a, uint32_t b, float t)
{
    const int aa = (int)(a >> 24), ar = (int)(a & 255u), ag = (int)((a >> 8) & 255u), ab = (int)((a >> 16) & 255u);
    const int ba = (int)(b >> 24), br = (int)(b & 255u), bg = (int)((b >> 8) & 255u), bb = (int)((b >> 16) & 255u);
    const float k = clampf(t, 0.0f, 1.0f);
    const int ca = (int)((float)aa + ((float)ba - (float)aa) * k + 0.5f);
    const int cr = (int)((float)ar + ((float)br - (float)ar) * k + 0.5f);
    const int cg = (int)((float)ag + ((float)bg - (float)ag) * k + 0.5f);
    const int cb = (int)((float)ab + ((float)bb - (float)ab) * k + 0.5f);
    return ui_rgba(cr, cg, cb, ca);
}

/* 0..1 how open a valve is, from the flow through it. The root keeps a
 * small flow visible as a partly open valve, since a mean over a frame is
 * never the peak the leaflets follow. */
static float hv_opening(float q)
{
    if (!(q > 0.0f)) return 0.0f;
    return sqrtf(clampf(q / HV_FLOW_REF, 0.0f, 1.0f));
}

static float hv_fill(const health *h, int ch, float hs)
{
    const float v0 = (float)h->cv.v0[HV_CHAMBER[ch]];
    const float full = HV_FULL[ch] * hs;
    const float den = full - v0;
    if (!(den > 1.0f)) return 0.0f;
    return clampf(((float)h->cv.v[HV_CHAMBER[ch]] - v0) / den, 0.0f, 1.0f);
}

/* 0..1 how far an activation has swept by now, -1 when none has started or
 * its wave has passed. */
static float hv_sweep(double t, double at, double dur)
{
    if (at < 0.0) return -1.0f;
    const double age = t - at;
    if (age < 0.0 || age > dur) return -1.0f;
    return (float)(age / dur);
}

void heart_view_read(heart_view *v, const health *h, double t)
{
    *v = (heart_view){0};
    float hs = (float)h->cv.v0[CC_LV] / HV_HEART_SCALE;
    if (!(hs > 0.3f) || !isfinite(hs)) hs = 1.0f;
    for (int k = 0; k < HV_CH_COUNT; k++) v->fill[k] = hv_fill(h, k, hs);

    v->valve[HV_TV] = hv_opening(h->cv.q_tv);
    v->valve[HV_PV] = hv_opening(h->cv.q_pv);
    v->valve[HV_MV] = hv_opening(h->cv.q_mv);
    v->valve[HV_AOV] = hv_opening(h->cv.q_ao);
    /* A leaking valve does not shut cleanly: its leaflets stay a little
     * apart while the ventricle squeezes blood back through them. */
    v->valve[HV_MV] = fmaxf(v->valve[HV_MV], 0.18f * clampf(h->valve[CV_MR], 0.0f, 1.0f));
    v->valve[HV_AOV] = fmaxf(v->valve[HV_AOV], 0.18f * clampf(h->valve[CV_AR], 0.0f, 1.0f));

    v->af = h->rhythm == RHYTHM_AF || h->rhythm == RHYTHM_FLUTTER;
    v->act_atria = v->af ? -1.0f : hv_sweep(t, h->cond.t_atria, 0.10);
    v->act_vent = h->rhythm == RHYTHM_VF || h->rhythm == RHYTHM_ASYSTOLE ? -1.0f : hv_sweep(t, h->cond.t_vent, 0.28);
    v->vf = h->rhythm == RHYTHM_VF ? clampf(h->vf_coarse, 0.0f, 1.0f) : 0.0f;
    v->squeeze = health_cpr_squeeze(h, t);
    v->flash = h->defib.since_shock >= 0.0f && h->defib.since_shock < 0.22f ? 1.0f - h->defib.since_shock / 0.22f
                                                                            : 0.0f;
    v->paced = h->cond.paced && h->cond.last_pace >= 0.0 && t - h->cond.last_pace < 0.08;
    v->rhythm = health_rhythm_short(h->rhythm);

    const float sat = clampf(h->sao2, 0.0f, 1.0f);
    v->blood_left = hv_mix(ui_rgba(96, 10, 16, 255), ui_rgba(198, 34, 42, 255), sat);
    v->blood_right = hv_mix(ui_rgba(52, 6, 10, 255), ui_rgba(122, 22, 28, 255), sat);

    /* Ischaemia dusks the wall, a stunned wall pales, and scar is fixed
     * grey. A dead infarct wall is partly dusky even before it scars. */
    const float dusk = fmaxf(clampf(h->ischemia / 10.0f, 0.0f, 1.0f), 0.6f * clampf(h->mi_dead, 0.0f, 1.0f));
    const float pale = clampf(h->stun, 0.0f, 1.0f);
    const float grey = clampf(h->scar, 0.0f, 1.0f);
    uint32_t wall = hv_mix(ui_rgba(154, 44, 48, 255), ui_rgba(64, 38, 56, 255), dusk);
    wall = hv_mix(wall, ui_rgba(180, 150, 148, 255), 0.6f * pale);
    v->wall = hv_mix(wall, ui_rgba(116, 112, 108, 255), grey);
}

static void hv_pt(const hv_frame *f, float u, float v, float out[2])
{
    out[0] = f->x + u * f->w;
    out[1] = f->y + v * f->h;
}

/* A polygon's points from its template: scaled about its pivot by how full
 * it is, then squeezed by compressions around a fixed base. */
static void hv_build(const hv_frame *f, const float *uv, int n, float fill, float cx, float cy, float squeeze,
                     float base, float jolt, hv_shape *s)
{
    const float k = 0.50f + 0.50f * clampf(fill, 0.0f, 1.0f);
    const float sy = 1.0f - 0.35f * clampf(squeeze, 0.0f, 1.0f);
    const float sx = 1.0f + 0.12f * clampf(squeeze, 0.0f, 1.0f);
    if (n > HV_MAX_PTS) n = HV_MAX_PTS; /* the templates are small; this stops a future one overflowing */
    s->n = n;
    for (int i = 0; i < n; i++) {
        float u = cx + (uv[2 * i] - cx) * k;
        float v = cy + (uv[2 * i + 1] - cy) * k;
        v = base + (v - base) * sy;
        u = cx + (u - cx) * sx + jolt;
        hv_pt(f, u, v, &s->p[2 * i]);
    }
}

static void hv_fill_poly(ui *u, const hv_shape *s, uint32_t c)
{
    for (int i = 1; i + 1 < s->n; i++) {
        float q[8] = {s->p[0],         s->p[1],         s->p[2 * i],     s->p[2 * i + 1],
                      s->p[2 * i + 2], s->p[2 * i + 3], s->p[2 * i + 2], s->p[2 * i + 3]};
        ui_quad(u, q, c);
    }
}

static void hv_outline(ui *u, const hv_shape *s, float thick, uint32_t c)
{
    for (int i = 0; i < s->n; i++) {
        const int j = (i + 1) % s->n;
        ui_line(u, s->p[2 * i], s->p[2 * i + 1], s->p[2 * j], s->p[2 * j + 1], thick, c);
    }
}

static void hv_vessel(ui *u, const hv_frame *f, float u0, float v0, float u1, float v1, float outer,
                      const heart_view *v, uint32_t blood)
{
    float a[2] = {0}, b[2] = {0};
    hv_pt(f, u0, v0, a);
    hv_pt(f, u1, v1, b);
    ui_line(u, a[0], a[1], b[0], b[1], outer, v->wall);
    ui_line(u, a[0], a[1], b[0], b[1], fmaxf(outer - f->h * 0.012f, 1.0f), blood);
}

/* A valve's two leaflets, meeting when shut and swinging apart when open. */
static void hv_valve(ui *u, const hv_frame *f, float cx, float cy, float halfw, float len, float open, float flash,
                     uint32_t c)
{
    float ctr[2] = {0};
    hv_pt(f, cx, cy, ctr);
    const float ca = cosf(HV_PI * 0.5f * clampf(open, 0.0f, 1.0f));
    const float sa = sinf(HV_PI * 0.5f * clampf(open, 0.0f, 1.0f));
    const float hw = halfw * f->w, l = len * f->h;
    const uint32_t col = flash > 0.0f ? hv_mix(c, ui_rgba(255, 255, 255, 255), flash) : c;
    const float thick = fmaxf(f->h * 0.012f, 1.0f);
    ui_line(u, ctr[0] - hw, ctr[1], ctr[0] - hw + hw * ca, ctr[1] + l * sa, thick, col);
    ui_line(u, ctr[0] + hw, ctr[1], ctr[0] + hw - hw * ca, ctr[1] + l * sa, thick, col);
}

/* A small bright dot at a normalized point, for a wavefront. */
static void hv_dot(ui *u, const hv_frame *f, float u0, float v0, float size, uint32_t c)
{
    float p[2] = {0};
    hv_pt(f, u0, v0, p);
    ui_rect(u, p[0] - size * 0.5f, p[1] - size * 0.5f, size, size, c);
}

/* One segment of the conduction path, brightened up to how far the wave
 * has come. from/to are fractions of the path's whole length. */
static void hv_conduction_seg(ui *u, const hv_frame *f, float u0, float v0, float u1, float v1, float thick, float from,
                              float to, float sweep, uint32_t faint, uint32_t lit)
{
    if (sweep < from) return;
    const float a = clampf((sweep - from) / fmaxf(to - from, 1e-3f), 0.0f, 1.0f);
    float p0[2] = {0}, p1[2] = {0};
    hv_pt(f, u0, v0, p0);
    hv_pt(f, u1, v1, p1);
    ui_line(u, p0[0], p0[1], p1[0], p1[1], thick, faint);
    ui_line(u, p0[0], p0[1], p0[0] + (p1[0] - p0[0]) * a, p0[1] + (p1[1] - p0[1]) * a, thick, lit);
}

static void hv_conduction(ui *u, const hv_frame *f, const heart_view *v, double t)
{
    const uint32_t faint = ui_rgba(236, 224, 160, 62);
    const uint32_t lit = ui_rgba(255, 246, 190, 220);
    const float thick = fmaxf(f->h * 0.008f, 1.0f);
    const float sa_u = 0.20f, sa_v = 0.15f, av_u = 0.44f, av_v = 0.39f;
    float sa[2] = {0}, av[2] = {0};
    hv_pt(f, sa_u, sa_v, sa);
    hv_pt(f, av_u, av_v, av);
    ui_line(u, sa[0], sa[1], av[0], av[1], thick, v->flash > 0.0f ? lit : faint);

    /* Atria: from the sinus node across both atria. Flutter and
     * fibrillation have no one wave, so they flicker instead (below). */
    if (v->act_atria >= 0.0f) {
        hv_conduction_seg(u, f, sa_u, sa_v, 0.12f, 0.28f, thick, 0.0f, 0.45f, v->act_atria, faint, lit);
        hv_conduction_seg(u, f, sa_u, sa_v, 0.46f, 0.18f, thick, 0.0f, 0.45f, v->act_atria, faint, lit);
        hv_dot(u, f, sa_u - (sa_u - av_u) * v->act_atria, sa_v - (sa_v - av_v) * v->act_atria,
               fmaxf(f->h * 0.022f, 2.0f), lit);
    } else if (v->af) {
        for (int k = 0; k < 5; k++) {
            const float ph = (float)k * 1.7f;
            const float u0 = 0.18f + 0.22f * (0.5f + 0.5f * sinf((float)t * 11.0f + ph));
            const float v0 = 0.14f + 0.18f * (0.5f + 0.5f * cosf((float)t * 13.0f + ph * 1.3f));
            hv_dot(u, f, u0, v0, fmaxf(f->h * 0.016f, 1.0f), ui_rgba(255, 238, 175, 150));
        }
        hv_dot(u, f, 0.69f, 0.15f, fmaxf(f->h * 0.014f, 1.0f), ui_rgba(255, 238, 175, 120));
        hv_dot(u, f, 0.75f, 0.29f, fmaxf(f->h * 0.014f, 1.0f), ui_rgba(255, 238, 175, 120));
    }

    /* Ventricles: AV node, His bundle, the two branches, then the apex. */
    const float his_v = 0.52f, branch_v = 0.66f, apex_v = 0.90f;
    if (v->act_vent >= 0.0f) {
        hv_conduction_seg(u, f, av_u, av_v, 0.47f, his_v, thick, 0.0f, 0.30f, v->act_vent, faint, lit);
        hv_conduction_seg(u, f, 0.47f, his_v, 0.42f, branch_v, thick, 0.30f, 0.60f, v->act_vent, faint, lit);
        hv_conduction_seg(u, f, 0.47f, his_v, 0.58f, branch_v, thick, 0.30f, 0.60f, v->act_vent, faint, lit);
        hv_conduction_seg(u, f, 0.58f, branch_v, 0.58f, apex_v, thick, 0.60f, 1.0f, v->act_vent, faint, lit);
        hv_dot(u, f, 0.58f, apex_v, fmaxf(f->h * 0.022f, 2.0f), ui_alpha(lit, v->act_vent > 0.8f ? 1.0f : 0.35f));
    } else {
        ui_line(u, av[0], av[1], f->x + 0.47f * f->w, f->y + his_v * f->h, thick, faint);
    }
    if (v->paced) {
        float p0[2] = {0}, p1[2] = {0};
        hv_pt(f, 0.46f, 0.36f, p0);
        hv_pt(f, 0.46f, 0.50f, p1);
        ui_line(u, p0[0], p0[1], p1[0], p1[1], fmaxf(f->h * 0.018f, 1.0f), ui_rgba(255, 255, 255, 235));
    }
}

/* VF's fast, uneven shimmer across both ventricles, its size following how
 * coarse the fibrillation still is. */
static void hv_shimmer(ui *u, const hv_frame *f, const heart_view *v, double t)
{
    if (v->vf <= 0.0f) return;
    const uint32_t c = ui_rgba(255, 210, 205, (int)(150.0f * v->vf));
    for (int k = 0; k < 5; k++) {
        float px = 0.0f, py = 0.0f;
        for (int i = 0; i <= 8; i++) {
            const float u0 = 0.18f + 0.66f * (float)i / 8.0f;
            const float v0 = 0.48f + 0.09f * (float)k + 0.018f * v->vf * sinf((float)t * 19.0f + u0 * 15.0f + (float)k);
            float p[2] = {0};
            hv_pt(f, u0, v0, p);
            if (i > 0) ui_line(u, px, py, p[0], p[1], fmaxf(f->h * 0.006f, 1.0f), c);
            px = p[0];
            py = p[1];
        }
    }
}

void heart_view_draw(ui *u, const heart_view *v, float x, float y, float w, float h, double t, int labels)
{
    if (!u || !v || w < 8.0f || h < 8.0f) return;
    const hv_frame f = {x, y, w, h};
    const float jolt = 0.012f * v->flash * sinf((float)t * 90.0f);

    /* The great vessels first, so the chambers sit in front of their
     * roots: the venae cavae into the right atrium, the pulmonary trunk and
     * arteries out of the right ventricle, the pulmonary veins into the left
     * atrium, and the aorta out of the left ventricle. */
    const float vw = fmaxf(h * 0.040f, 3.0f);
    hv_vessel(u, &f, 0.18f, -0.01f, 0.22f, 0.14f, vw, v, v->blood_right);
    hv_vessel(u, &f, 0.16f, 1.01f, 0.20f, 0.42f, vw, v, v->blood_right);
    hv_vessel(u, &f, 0.30f, 0.36f, 0.34f, 0.10f, vw, v, v->blood_right);
    hv_vessel(u, &f, 0.34f, 0.10f, 0.10f, 0.01f, vw * 0.8f, v, v->blood_right);
    hv_vessel(u, &f, 0.34f, 0.10f, 0.54f, 0.01f, vw * 0.8f, v, v->blood_right);
    hv_vessel(u, &f, 1.01f, 0.14f, 0.82f, 0.16f, vw * 0.7f, v, v->blood_left);
    hv_vessel(u, &f, 1.01f, 0.29f, 0.82f, 0.30f, vw * 0.7f, v, v->blood_left);
    hv_vessel(u, &f, 0.58f, 0.36f, 0.60f, 0.12f, vw * 1.1f, v, v->blood_left);
    hv_vessel(u, &f, 0.60f, 0.12f, 0.82f, 0.01f, vw * 1.1f, v, v->blood_left);
    hv_vessel(u, &f, 0.82f, 0.01f, 0.88f, 0.18f, vw * 1.1f, v, v->blood_left);

    /* One body of myocardium behind the chambers, so the wall between
     * them reads as muscle instead of a gap. */
    hv_shape body = {0};
    hv_build(&f, HV_BODY_UV, (int)(sizeof HV_BODY_UV / sizeof HV_BODY_UV[0] / 2), 1.0f, 0.5f, 0.5f, 0.0f, 0.5f, 0.0f,
             &body);
    hv_fill_poly(u, &body, hv_mix(v->wall, ui_rgba(30, 8, 10, 255), 0.55f));
    hv_outline(u, &body, fmaxf(h * 0.010f, 1.0f), hv_mix(v->wall, ui_rgba(16, 3, 5, 255), 0.70f));

    hv_shape s[HV_CH_COUNT] = {0};
    for (int k = 0; k < HV_CH_COUNT; k++) {
        const int vent = k == HV_RV || k == HV_LV;
        hv_build(&f, HV_SHAPE[k].uv, HV_SHAPE[k].n, v->fill[k], HV_SHAPE[k].cx, HV_SHAPE[k].cy,
                 vent ? v->squeeze : 0.0f, vent ? 0.38f : HV_SHAPE[k].cy, vent ? jolt : 0.0f, &s[k]);
    }
    for (int k = 0; k < HV_CH_COUNT; k++)
        hv_fill_poly(u, &s[k], k == HV_RA || k == HV_RV ? v->blood_right : v->blood_left);
    /* The left ventricle's wall is about three times the right's. */
    for (int k = 0; k < HV_CH_COUNT; k++) {
        const float thick = k == HV_LV   ? fmaxf(h * 0.020f, 1.5f)
                            : k == HV_RV ? fmaxf(h * 0.007f, 1.0f)
                                         : fmaxf(h * 0.006f, 1.0f);
        hv_outline(u, &s[k], thick, hv_mix(v->wall, ui_rgba(18, 4, 6, 255), 0.60f));
    }
    /* The atrioventricular groove and the septum: the lines that divide
     * the body into its chambers on the surface. */
    const uint32_t groove = hv_mix(v->wall, ui_rgba(12, 2, 4, 255), 0.75f);
    const float gw = fmaxf(h * 0.008f, 1.0f);
    ui_line(u, x + 0.12f * w, y + 0.40f * h, x + 0.34f * w, y + 0.43f * h, gw, groove);
    ui_line(u, x + 0.34f * w, y + 0.43f * h, x + 0.54f * w, y + 0.41f * h, gw, groove);
    ui_line(u, x + 0.54f * w, y + 0.41f * h, x + 0.78f * w, y + 0.39f * h, gw, groove);
    ui_line(u, x + 0.78f * w, y + 0.39f * h, x + 0.90f * w, y + 0.34f * h, gw, groove);
    /* The septum, drawn a little thicker at the left side. */
    ui_line(u, x + 0.46f * w, y + 0.38f * h, x + 0.58f * w, y + 0.92f * h, fmaxf(h * 0.014f, 1.0f), groove);

    /* The coronary arteries on the surface, and the left anterior
     * descending branch down to the apex. */
    const uint32_t cor = ui_alpha(v->blood_left, 0.8f);
    const float ct = fmaxf(h * 0.006f, 1.0f);
    ui_line(u, x + 0.48f * w, y + 0.40f * h, x + 0.78f * w, y + 0.43f * h, ct, cor);
    ui_line(u, x + 0.78f * w, y + 0.43f * h, x + 0.80f * w, y + 0.58f * h, ct, cor);
    ui_line(u, x + 0.56f * w, y + 0.40f * h, x + 0.60f * w, y + 0.94f * h, ct, cor);
    ui_line(u, x + 0.60f * w, y + 0.66f * h, x + 0.72f * w, y + 0.80f * h, ct * 0.8f, cor);
    ui_line(u, x + 0.60f * w, y + 0.78f * h, x + 0.48f * w, y + 0.90f * h, ct * 0.8f, cor);

    /* The four valves: tricuspid, pulmonary, mitral, aortic. */
    const uint32_t leaflet = ui_rgba(228, 218, 205, 235);
    hv_valve(u, &f, 0.26f, 0.395f, 0.10f, 0.055f, v->valve[HV_TV], v->flash, leaflet);
    hv_valve(u, &f, 0.32f, 0.34f, 0.07f, 0.045f, v->valve[HV_PV], v->flash, leaflet);
    hv_valve(u, &f, 0.66f, 0.375f, 0.10f, 0.055f, v->valve[HV_MV], v->flash, leaflet);
    hv_valve(u, &f, 0.60f, 0.34f, 0.075f, 0.045f, v->valve[HV_AOV], v->flash, leaflet);

    hv_conduction(u, &f, v, t);
    hv_shimmer(u, &f, v, t);

    if (labels) {
        const uint32_t ink = ui_rgba(236, 232, 224, 215);
        const struct {
            const char *name;
            float u, v0;
        } lab[] = {{"RA", 0.22f, 0.20f}, {"RV", 0.24f, 0.64f}, {"LA", 0.71f, 0.20f}, {"LV", 0.68f, 0.62f}};
        for (int k = 0; k < 4; k++) {
            const float tx = x + lab[k].u * w - ui_text_width(lab[k].name, 1) * 0.5f;
            ui_text(u, tx, y + lab[k].v0 * h, 1, ink, lab[k].name);
        }
        if (v->rhythm) {
            const float tx = x + (w - ui_text_width(v->rhythm, 1)) * 0.5f;
            ui_text(u, tx, y + h - 9.0f, 1, ink, v->rhythm);
        }
    }
}

/* The heart view (heart_view.h): the simulated heart's geometry, drawn as
 * a frontal cutaway with the ui batch's quads, lines and polygons. */
#include "heart_view.h"

#include <math.h>

#include "mathlib.h"

#define HV_PI 3.14159265358979323846f
#define HV_MAX_PTS 48
#define HV_FLOW_REF 420.0f /* mL/s, about a resting heart's peak forward flow */
#define HV_HEART_SCALE 15.0f /* mL, the left ventricle's unstressed volume at heart_size 1 */

/* The four chambers' displayed full volumes in millilitres, in the order
 * of the templates below: at that volume the chamber fills the box. */
static const float HV_FULL[HV_CH_COUNT] = {75.0f, 145.0f, 85.0f, 165.0f};
static const int HV_CHAMBER[HV_CH_COUNT] = {CC_RA, CC_RV, CC_LA, CC_LV};

/* Frontal cutaway coordinates, 0 at the top left of the heart's box. The
 * right heart is the viewer's left, as in the anatomical plates: the right
 * atrium's border and the right ventricle's outflow stay on the left, the
 * left ventricle makes the left border and the apex on the right, and the
 * great vessels leave the base at the top. The chamber outlines are the
 * endocardial surface, not the outside of the heart: the myocardium is the
 * gap between them and the body below. */
static const float HV_BODY_UV[] = {
    0.12f, 0.28f, 0.14f, 0.20f, 0.20f, 0.14f, 0.30f, 0.13f, 0.38f, 0.18f, 0.42f, 0.24f, 0.50f,
    0.18f, 0.60f, 0.13f, 0.72f, 0.15f, 0.82f, 0.22f, 0.88f, 0.32f, 0.90f, 0.44f, 0.90f, 0.56f,
    0.86f, 0.68f, 0.82f, 0.80f, 0.76f, 0.90f, 0.70f, 0.98f, 0.62f, 0.98f, 0.54f, 0.94f, 0.44f,
    0.90f, 0.34f, 0.86f, 0.24f, 0.80f, 0.16f, 0.70f, 0.10f, 0.58f, 0.08f, 0.44f, 0.09f, 0.34f,
};
/* The blood spaces of the two sides, each continuous through its
 * atrioventricular valve: the right cavity's waist is the tricuspid ring,
 * the left's the mitral ring. The atria are the upper lobes and the
 * ventricles the lower ones; the valves are drawn in the waists. */
static const float HV_RIGHT_UV[] = {
    0.13f, 0.27f, 0.16f, 0.20f, 0.24f, 0.17f, 0.32f, 0.18f, 0.38f, 0.23f, 0.40f, 0.30f, 0.40f, 0.37f, 0.36f,
    0.42f, 0.30f, 0.45f, 0.34f, 0.49f, 0.40f, 0.54f, 0.38f, 0.62f, 0.39f, 0.70f, 0.42f, 0.78f, 0.40f, 0.85f,
    0.34f, 0.86f, 0.27f, 0.83f, 0.20f, 0.77f, 0.15f, 0.68f, 0.12f, 0.58f, 0.11f, 0.47f, 0.11f, 0.36f,
};
static const float HV_LEFT_UV[] = {
    0.50f, 0.40f, 0.49f, 0.33f, 0.50f, 0.26f, 0.54f, 0.19f, 0.60f, 0.15f, 0.68f, 0.15f, 0.76f,
    0.19f, 0.82f, 0.25f, 0.85f, 0.33f, 0.85f, 0.40f, 0.80f, 0.43f, 0.74f, 0.46f, 0.77f, 0.50f,
    0.82f, 0.56f, 0.85f, 0.64f, 0.84f, 0.72f, 0.80f, 0.81f, 0.74f, 0.90f, 0.68f, 0.96f, 0.62f,
    0.90f, 0.58f, 0.82f, 0.55f, 0.73f, 0.52f, 0.63f, 0.50f, 0.53f, 0.49f, 0.46f,
};

typedef struct {
    float u, v;
} hv_uv;

/* The great vessels, drawn over the body and under the blood so their
 * roots disappear into the chambers. Aorta first: the pulmonary trunk
 * crosses in front of it. */
static const hv_uv HV_AORTA[] = {{0.53f, 0.35f}, {0.54f, 0.27f}, {0.55f, 0.20f}, {0.57f, 0.14f}, {0.60f, 0.10f},
                                 {0.64f, 0.07f}, {0.68f, 0.05f}, {0.72f, 0.03f}, {0.76f, 0.01f}};
static const hv_uv HV_SVC[] = {{0.23f, 0.00f}, {0.23f, 0.08f}, {0.24f, 0.14f}};
static const hv_uv HV_IVC[] = {{0.24f, 1.00f}, {0.24f, 0.90f}, {0.24f, 0.82f}};
static const hv_uv HV_PA[] = {{0.41f, 0.35f}, {0.42f, 0.28f}, {0.43f, 0.22f}, {0.43f, 0.16f}, {0.43f, 0.00f}};
static const hv_uv HV_PV1[] = {{1.00f, 0.24f}, {0.94f, 0.24f}, {0.88f, 0.25f}, {0.84f, 0.27f}};
static const hv_uv HV_PV2[] = {{1.00f, 0.33f}, {0.94f, 0.33f}, {0.88f, 0.34f}, {0.85f, 0.35f}};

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
    v->blood_left = hv_mix(ui_rgba(96, 14, 22, 255), ui_rgba(205, 42, 50, 255), sat);
    v->blood_right = hv_mix(ui_rgba(60, 14, 26, 255), ui_rgba(150, 42, 58, 255), sat);

    /* Ischaemia dusks the wall, a stunned wall pales, and scar is fixed
     * grey. A dead infarct wall is partly dusky even before it scars. */
    const float dusk = fmaxf(clampf(h->ischemia / 10.0f, 0.0f, 1.0f), 0.6f * clampf(h->mi_dead, 0.0f, 1.0f));
    const float pale = clampf(h->stun, 0.0f, 1.0f);
    const float grey = clampf(h->scar, 0.0f, 1.0f);
    uint32_t wall = hv_mix(ui_rgba(196, 104, 98, 255), ui_rgba(112, 62, 70, 255), dusk);
    wall = hv_mix(wall, ui_rgba(212, 174, 168, 255), 0.6f * pale);
    v->wall = hv_mix(wall, ui_rgba(150, 144, 138, 255), grey);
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
    const float k = 0.72f + 0.28f * clampf(fill, 0.0f, 1.0f);
    const float sy = 1.0f - 0.35f * clampf(squeeze, 0.0f, 1.0f);
    const float sx = 1.0f + 0.04f * clampf(squeeze, 0.0f, 1.0f);
    if (n > HV_MAX_PTS) n = HV_MAX_PTS; /* the templates are small; this stops a future one overflowing */
    s->n = n;
    for (int i = 0; i < n; i++) {
        float u = cx + (uv[2 * i] - cx) * k;
        float v = cy + (uv[2 * i + 1] - cy) * k;
        if (v > base) v = base + (v - base) * sy; /* the compressor only squeezes the ventricles */
        u = cx + (u - cx) * sx;
        if (jolt != 0.0f && uv[2 * i + 1] > base) u += jolt;
        hv_pt(f, u, v, &s->p[2 * i]);
    }
}

static float hv_cross(const float *a, const float *b, const float *c)
{
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
}

static int hv_in_tri(const float *p, const float *a, const float *b, const float *c, int ccw)
{
    const float d1 = hv_cross(a, b, p), d2 = hv_cross(b, c, p), d3 = hv_cross(c, a, p);
    const float eps = -1e-5f;
    return ccw ? (d1 >= eps && d2 >= eps && d3 >= eps) : (d1 <= -eps && d2 <= -eps && d3 <= -eps);
}

static void hv_tri(ui *u, const float *a, const float *b, const float *c, uint32_t col)
{
    const float q[8] = {a[0], a[1], b[0], b[1], c[0], c[1], c[0], c[1]};
    ui_quad(u, q, col);
}

/* Fills a simple polygon, concave or not, by clipping ears: the ui batch
 * has no triangle primitive, so each ear becomes a quad with one corner
 * repeated. A convex polygon's ears are all its corners, so this is also
 * the old fan in the common case. */
static void hv_fill_poly(ui *u, const hv_shape *s, uint32_t c)
{
    if (s->n < 3) return;
    int idx[HV_MAX_PTS] = {0};
    int n = s->n;
    for (int i = 0; i < n; i++) idx[i] = i;
    float area = 0.0f;
    for (int i = 0; i < s->n; i++) {
        const int j = (i + 1) % s->n;
        area += s->p[2 * i] * s->p[2 * j + 1] - s->p[2 * j] * s->p[2 * i + 1];
    }
    const int ccw = area > 0.0f;
    int guard = 0;
    while (n > 3 && guard++ < HV_MAX_PTS * HV_MAX_PTS) {
        int ear = -1;
        for (int i = 0; i < n && ear < 0; i++) {
            const int pi = (i + n - 1) % n, ni = (i + 1) % n;
            const float *a = &s->p[2 * idx[pi]], *b = &s->p[2 * idx[i]], *d = &s->p[2 * idx[ni]];
            const float cross = hv_cross(a, b, d);
            if ((ccw && cross <= 1e-6f) || (!ccw && cross >= -1e-6f)) continue;
            int inside = 0;
            for (int j = 0; j < n && !inside; j++) {
                if (j == pi || j == i || j == ni) continue;
                inside = hv_in_tri(&s->p[2 * idx[j]], a, b, d, ccw);
            }
            if (inside) continue;
            hv_tri(u, a, b, d, c);
            for (int k = i; k + 1 < n; k++) idx[k] = idx[k + 1];
            n--;
            ear = i;
        }
    }
    if (n == 3) {
        hv_tri(u, &s->p[2 * idx[0]], &s->p[2 * idx[1]], &s->p[2 * idx[2]], c);
    } else if (n > 3) {
        for (int i = 1; i + 1 < n; i++) hv_tri(u, &s->p[2 * idx[0]], &s->p[2 * idx[i]], &s->p[2 * idx[i + 1]], c);
    }
}

static void hv_outline(ui *u, const hv_shape *s, float thick, uint32_t c)
{
    for (int i = 0; i < s->n; i++) {
        const int j = (i + 1) % s->n;
        ui_line(u, s->p[2 * i], s->p[2 * i + 1], s->p[2 * j], s->p[2 * j + 1], thick, c);
    }
}

/* A great vessel: a capsule around the centreline, wall colour outside and
 * blood inside, with rounded cut ends. The strip is one polygon, so a bend
 * has no beaded joints; the caps are discs at the two ends. */
#define HV_MAX_TUBE 16
static void hv_capsule(ui *u, const float *sp, const float *nx, const float *ny, int n, float hw, uint32_t c)
{
    hv_shape s = {0};
    s.n = 2 * n;
    for (int i = 0; i < n; i++) {
        s.p[2 * i] = sp[2 * i] + nx[i] * hw;
        s.p[2 * i + 1] = sp[2 * i + 1] + ny[i] * hw;
        s.p[2 * (2 * n - 1 - i)] = sp[2 * i] - nx[i] * hw;
        s.p[2 * (2 * n - 1 - i) + 1] = sp[2 * i + 1] - ny[i] * hw;
    }
    hv_fill_poly(u, &s, c);
}

static void hv_tube(ui *u, const hv_frame *f, const hv_uv *pts, int n, float width, const heart_view *v, uint32_t blood)
{
    if (n < 2) return;
    if (n > HV_MAX_TUBE) n = HV_MAX_TUBE;
    float sp[2 * HV_MAX_TUBE] = {0}, nx[HV_MAX_TUBE] = {0}, ny[HV_MAX_TUBE] = {0};
    for (int i = 0; i < n; i++) hv_pt(f, pts[i].u, pts[i].v, &sp[2 * i]);
    for (int i = 0; i < n; i++) {
        int a = i, b = i;
        if (i > 0) a = i - 1;
        if (i + 1 < n) b = i + 1;
        float dx = sp[2 * b] - sp[2 * a], dy = sp[2 * b + 1] - sp[2 * a + 1];
        const float len = sqrtf(dx * dx + dy * dy);
        if (len < 1e-4f) {
            nx[i] = 0.0f;
            ny[i] = 1.0f;
        } else {
            nx[i] = -dy / len;
            ny[i] = dx / len;
        }
    }
    const uint32_t outer = hv_mix(v->wall, ui_rgba(20, 4, 6, 255), 0.35f);
    hv_capsule(u, sp, nx, ny, n, width * 0.5f, outer);
    hv_capsule(u, sp, nx, ny, n, fmaxf(width * 0.375f, 0.5f), blood);
}

static void hv_polyline(ui *u, const hv_frame *f, const hv_uv *pts, int n, float width, uint32_t c)
{
    float prev[2] = {0};
    for (int i = 0; i < n; i++) {
        float cur[2] = {0};
        hv_pt(f, pts[i].u, pts[i].v, cur);
        if (i > 0) ui_line(u, prev[0], prev[1], cur[0], cur[1], width, c);
        prev[0] = cur[0];
        prev[1] = cur[1];
    }
}

/* A papillary muscle: a small muscular bump on the ventricular wall, drawn
 * in the blood space. */
static void hv_papillary(ui *u, const hv_frame *f, const hv_uv *pts, int n, uint32_t c, uint32_t edge)
{
    hv_shape s = {0};
    s.n = n;
    for (int i = 0; i < n; i++) hv_pt(f, pts[i].u, pts[i].v, &s.p[2 * i]);
    hv_fill_poly(u, &s, c);
    hv_outline(u, &s, fmaxf(f->h * 0.004f, 1.0f), edge);
}

/* A valve's two leaflets, meeting when shut and swinging apart when open. */
static void hv_valve(ui *u, const hv_frame *f, float cx, float cy, float halfw, float len, float open, float tilt,
                     float flash, uint32_t c)
{
    float ctr[2] = {0};
    hv_pt(f, cx, cy, ctr);
    const float ca = cosf(HV_PI * 0.5f * clampf(open, 0.0f, 1.0f));
    const float sa = sinf(HV_PI * 0.5f * clampf(open, 0.0f, 1.0f));
    const float ct = cosf(tilt), st = sinf(tilt);
    const float hw = halfw * f->w, l = len * f->h;
    const float lhx = ctr[0] - hw * ct, lhy = ctr[1] - hw * st;
    const float rhx = ctr[0] + hw * ct, rhy = ctr[1] + hw * st;
    const float ltx = ctr[0] + (-hw + hw * ca) * ct - (l * sa) * st;
    const float lty = ctr[1] + (-hw + hw * ca) * st + (l * sa) * ct;
    const float rtx = ctr[0] + (hw - hw * ca) * ct - (l * sa) * st;
    const float rty = ctr[1] + (hw - hw * ca) * st + (l * sa) * ct;
    const uint32_t col = flash > 0.0f ? hv_mix(c, ui_rgba(255, 255, 255, 255), flash) : c;
    const float thick = fmaxf(f->h * 0.008f, 1.0f);
    /* The annulus is the fibrous ring; the AV band already draws it. */
    ui_line(u, lhx, lhy, ltx, lty, thick, col);
    ui_line(u, rhx, rhy, rtx, rty, thick, col);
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
    const uint32_t faint = ui_rgba(236, 224, 160, 42);
    const uint32_t lit = ui_rgba(255, 246, 190, 220);
    const float thick = fmaxf(f->h * 0.006f, 1.0f);
    const float sa_u = 0.22f, sa_v = 0.22f, av_u = 0.34f, av_v = 0.46f;
    float sa[2] = {0}, av[2] = {0};
    hv_pt(f, sa_u, sa_v, sa);
    hv_pt(f, av_u, av_v, av);
    ui_line(u, sa[0], sa[1], av[0], av[1], thick, v->flash > 0.0f ? lit : faint);

    /* Atria: from the sinus node across both atria. Flutter and
     * fibrillation have no one wave, so they flicker instead (below). */
    if (v->act_atria >= 0.0f) {
        hv_conduction_seg(u, f, sa_u, sa_v, 0.14f, 0.34f, thick, 0.0f, 0.45f, v->act_atria, faint, lit);
        hv_conduction_seg(u, f, sa_u, sa_v, 0.48f, 0.22f, thick, 0.0f, 0.45f, v->act_atria, faint, lit);
        hv_dot(u, f, sa_u - (sa_u - av_u) * v->act_atria, sa_v - (sa_v - av_v) * v->act_atria,
               fmaxf(f->h * 0.022f, 2.0f), lit);
    } else if (v->af) {
        for (int k = 0; k < 5; k++) {
            const float ph = (float)k * 1.7f;
            const float u0 = 0.16f + 0.20f * (0.5f + 0.5f * sinf((float)t * 11.0f + ph));
            const float v0 = 0.18f + 0.20f * (0.5f + 0.5f * cosf((float)t * 13.0f + ph * 1.3f));
            hv_dot(u, f, u0, v0, fmaxf(f->h * 0.016f, 1.0f), ui_rgba(255, 238, 175, 150));
        }
        hv_dot(u, f, 0.58f, 0.22f, fmaxf(f->h * 0.014f, 1.0f), ui_rgba(255, 238, 175, 120));
        hv_dot(u, f, 0.68f, 0.30f, fmaxf(f->h * 0.014f, 1.0f), ui_rgba(255, 238, 175, 120));
        hv_dot(u, f, 0.78f, 0.24f, fmaxf(f->h * 0.014f, 1.0f), ui_rgba(255, 238, 175, 120));
    }

    /* Ventricles: AV node, His bundle, the two branches, then the apex. */
    const float his_v = 0.52f, branch_v = 0.66f, apex_v = 0.90f;
    if (v->act_vent >= 0.0f) {
        hv_conduction_seg(u, f, av_u, av_v, 0.43f, his_v, thick, 0.0f, 0.30f, v->act_vent, faint, lit);
        hv_conduction_seg(u, f, 0.43f, his_v, 0.42f, branch_v, thick, 0.30f, 0.60f, v->act_vent, faint, lit);
        hv_conduction_seg(u, f, 0.43f, his_v, 0.53f, branch_v, thick, 0.30f, 0.60f, v->act_vent, faint, lit);
        hv_conduction_seg(u, f, 0.53f, branch_v, 0.55f, apex_v, thick, 0.60f, 1.0f, v->act_vent, faint, lit);
        hv_dot(u, f, 0.55f, apex_v, fmaxf(f->h * 0.022f, 2.0f), ui_alpha(lit, v->act_vent > 0.8f ? 1.0f : 0.35f));
    } else {
        ui_line(u, av[0], av[1], f->x + 0.43f * f->w, f->y + his_v * f->h, thick, faint);
    }
    if (v->paced) {
        float p0[2] = {0}, p1[2] = {0};
        hv_pt(f, 0.34f, 0.42f, p0);
        hv_pt(f, 0.34f, 0.52f, p1);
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
            const float u0 = 0.17f + 0.65f * (float)i / 8.0f;
            const float v0 = 0.48f + 0.085f * (float)k +
                             0.018f * v->vf * sinf((float)t * 19.0f + u0 * 15.0f + (float)k);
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
    const uint32_t deep = hv_mix(v->wall, ui_rgba(120, 50, 46, 255), 0.35f);
    const uint32_t band = hv_mix(v->wall, ui_rgba(160, 76, 68, 255), 0.30f);
    const uint32_t edge = hv_mix(v->wall, ui_rgba(76, 20, 20, 255), 0.70f);

    /* The venae cavae run behind the body, so only their short cut ends
     * show above and below the right atrium. */
    const float vc_w = fmaxf(h * 0.060f, 2.0f);
    hv_tube(u, &f, HV_SVC, (int)(sizeof HV_SVC / sizeof HV_SVC[0]), vc_w, v, v->blood_right);
    hv_tube(u, &f, HV_IVC, (int)(sizeof HV_IVC / sizeof HV_IVC[0]), vc_w, v, v->blood_right);

    /* One body of myocardium: the chambers' blood is inset from it below,
     * so the wall between and around them is the real thickness. */
    hv_shape body = {0};
    hv_build(&f, HV_BODY_UV, (int)(sizeof HV_BODY_UV / sizeof HV_BODY_UV[0] / 2), 1.0f, 0.5f, 0.5f, 0.0f, 0.5f, 0.0f,
             &body);
    hv_fill_poly(u, &body, deep);
    hv_outline(u, &body, fmaxf(h * 0.009f, 1.0f), edge);
    /* The rounded free wall catches the light; the right border is darker. */
    static const hv_uv HI[] = {{0.21f, 0.11f}, {0.15f, 0.27f}, {0.13f, 0.45f}, {0.17f, 0.62f}, {0.27f, 0.79f}};
    static const hv_uv SHADOW[] = {{0.83f, 0.24f}, {0.88f, 0.42f}, {0.85f, 0.61f}, {0.78f, 0.79f}, {0.68f, 0.91f}};
    hv_polyline(u, &f, HI, (int)(sizeof HI / sizeof HI[0]), fmaxf(h * 0.030f, 1.0f),
                ui_alpha(hv_mix(v->wall, ui_rgba(255, 214, 195, 255), 0.35f), 0.22f));
    hv_polyline(u, &f, SHADOW, (int)(sizeof SHADOW / sizeof SHADOW[0]), fmaxf(h * 0.030f, 1.0f),
                ui_alpha(ui_rgba(20, 2, 4, 255), 0.28f));

    /* The aorta is behind the blood but in front of the wall, so its
     * descending end disappears behind the left atrium. */
    const float ao_w = fmaxf(h * 0.065f, 2.0f);
    hv_tube(u, &f, HV_AORTA, (int)(sizeof HV_AORTA / sizeof HV_AORTA[0]), ao_w, v, v->blood_left);

    /* The two blood spaces, each a continuous cavity through its valve.
     * Their free walls contract towards the septum at the valve rings. */
    hv_shape right = {0}, left = {0};
    const float fr = 0.5f * (v->fill[HV_RA] + v->fill[HV_RV]);
    const float fl = 0.5f * (v->fill[HV_LA] + v->fill[HV_LV]);
    hv_build(&f, HV_RIGHT_UV, (int)(sizeof HV_RIGHT_UV / sizeof HV_RIGHT_UV[0] / 2), fr, 0.34f, 0.46f, v->squeeze,
             0.46f, jolt, &right);
    hv_build(&f, HV_LEFT_UV, (int)(sizeof HV_LEFT_UV / sizeof HV_LEFT_UV[0] / 2), fl, 0.74f, 0.46f, v->squeeze, 0.46f,
             jolt, &left);
    hv_fill_poly(u, &right, v->blood_right);
    hv_fill_poly(u, &left, v->blood_left);
    hv_outline(u, &right, fmaxf(h * 0.004f, 1.0f),
               ui_alpha(hv_mix(v->blood_right, ui_rgba(20, 2, 4, 255), 0.55f), 0.55f));
    hv_outline(u, &left, fmaxf(h * 0.004f, 1.0f),
               ui_alpha(hv_mix(v->blood_left, ui_rgba(20, 2, 4, 255), 0.55f), 0.55f));

    /* The atrioventricular groove and the interventricular septum are the
     * fibrous skeleton and the muscle between the cavities; both are wall,
     * not blood, so they are drawn over the cavities' meeting edges. */

    /* The coronary arteries on the epicardial surface: the left anterior
     * descending in the interventricular groove, the circumflex and right
     * coronary in the atrioventricular groove, and small border branches. */
    const uint32_t cor = ui_alpha(v->blood_left, 0.85f);
    const float ct = fmaxf(h * 0.005f, 1.0f);
    static const hv_uv LAD[] = {{0.45f, 0.44f}, {0.46f, 0.56f}, {0.48f, 0.68f}, {0.51f, 0.80f}, {0.54f, 0.88f}};
    static const hv_uv CIRC[] = {{0.87f, 0.46f}, {0.89f, 0.52f}, {0.88f, 0.58f}, {0.86f, 0.64f}};
    static const hv_uv RCA[] = {{0.11f, 0.44f}, {0.09f, 0.50f}, {0.09f, 0.56f}, {0.10f, 0.62f}};
    static const hv_uv MARGINAL[] = {{0.86f, 0.64f}, {0.84f, 0.72f}, {0.81f, 0.80f}, {0.76f, 0.87f}};
    hv_polyline(u, &f, LAD, (int)(sizeof LAD / sizeof LAD[0]), ct, cor);
    hv_polyline(u, &f, CIRC, (int)(sizeof CIRC / sizeof CIRC[0]), ct, cor);
    hv_polyline(u, &f, RCA, (int)(sizeof RCA / sizeof RCA[0]), ct, cor);
    hv_polyline(u, &f, MARGINAL, (int)(sizeof MARGINAL / sizeof MARGINAL[0]), ct * 0.8f, cor);

    /* The auricles are the ear-shaped atrial appendages that overlap the
     * great vessels; without them the atria read as plain domes. */
    static const hv_uv AURICLE_RA[] = {{0.09f, 0.17f}, {0.12f, 0.13f}, {0.16f, 0.14f}, {0.17f, 0.19f}, {0.13f, 0.22f}};
    static const hv_uv AURICLE_LA[] = {{0.84f, 0.17f}, {0.87f, 0.14f}, {0.91f, 0.17f}, {0.90f, 0.22f}, {0.86f, 0.23f}};
    hv_papillary(u, &f, AURICLE_RA, 5, v->blood_right, edge);
    hv_papillary(u, &f, AURICLE_LA, 5, v->blood_left, edge);

    /* The fibrous atrioventricular plane: a thin band of wall, not a
     * transparent gap, with the tricuspid and mitral orifices left open for
     * their valves. It is what makes the atria and ventricles one organ. */
    static const hv_uv AV_LEFT[] = {{0.10f, 0.43f}, {0.16f, 0.44f}, {0.22f, 0.45f}, {0.27f, 0.46f}};
    static const hv_uv AV_MID[] = {{0.36f, 0.47f}, {0.40f, 0.48f}, {0.45f, 0.49f}, {0.50f, 0.49f},
                                   {0.55f, 0.48f}, {0.60f, 0.47f}, {0.65f, 0.46f}};
    static const hv_uv AV_RIGHT[] = {{0.81f, 0.46f}, {0.85f, 0.47f}, {0.88f, 0.48f}};
    const uint32_t avband = hv_mix(v->wall, ui_rgba(60, 18, 18, 255), 0.75f);
    hv_polyline(u, &f, AV_LEFT, (int)(sizeof AV_LEFT / sizeof AV_LEFT[0]), fmaxf(h * 0.040f, 3.0f), avband);
    hv_polyline(u, &f, AV_MID, (int)(sizeof AV_MID / sizeof AV_MID[0]), fmaxf(h * 0.040f, 3.0f), avband);
    hv_polyline(u, &f, AV_RIGHT, (int)(sizeof AV_RIGHT / sizeof AV_RIGHT[0]), fmaxf(h * 0.040f, 3.0f), avband);
    hv_polyline(u, &f, AV_LEFT, (int)(sizeof AV_LEFT / sizeof AV_LEFT[0]), fmaxf(h * 0.010f, 1.0f), edge);
    hv_polyline(u, &f, AV_MID, (int)(sizeof AV_MID / sizeof AV_MID[0]), fmaxf(h * 0.010f, 1.0f), edge);
    hv_polyline(u, &f, AV_RIGHT, (int)(sizeof AV_RIGHT / sizeof AV_RIGHT[0]), fmaxf(h * 0.010f, 1.0f), edge);

    const float pa_w = fmaxf(h * 0.080f, 2.0f), pv_w = fmaxf(h * 0.018f, 1.0f);
    hv_tube(u, &f, HV_PV1, (int)(sizeof HV_PV1 / sizeof HV_PV1[0]), pv_w, v, v->blood_left);
    hv_tube(u, &f, HV_PV2, (int)(sizeof HV_PV2 / sizeof HV_PV2[0]), pv_w, v, v->blood_left);
    hv_tube(u, &f, HV_PA, (int)(sizeof HV_PA / sizeof HV_PA[0]), pa_w, v, v->blood_right);

    /* The ventricular lining: trabeculae, the moderator band that crosses
     * the right cavity, and the papillary muscles the valve leaflets are
     * tied to. The fossa ovalis is the depression in the atrial septum. */
    static const hv_uv RV_PAP1[] = {{0.20f, 0.63f}, {0.22f, 0.61f}, {0.25f, 0.63f}, {0.26f, 0.66f}, {0.23f, 0.68f}};
    static const hv_uv RV_PAP2[] = {{0.29f, 0.70f}, {0.32f, 0.69f}, {0.34f, 0.72f}, {0.34f, 0.75f}, {0.31f, 0.77f}};
    static const hv_uv LV_PAP1[] = {{0.58f, 0.64f}, {0.61f, 0.62f}, {0.63f, 0.65f}, {0.63f, 0.68f}, {0.60f, 0.71f}};
    static const hv_uv LV_PAP2[] = {{0.70f, 0.70f}, {0.73f, 0.68f}, {0.75f, 0.71f}, {0.75f, 0.74f}, {0.72f, 0.76f}};
    hv_papillary(u, &f, RV_PAP1, 5, band, edge);
    hv_papillary(u, &f, RV_PAP2, 5, band, edge);
    hv_papillary(u, &f, LV_PAP1, 5, band, edge);
    hv_papillary(u, &f, LV_PAP2, 5, band, edge);
    static const hv_uv MODERATOR[] = {{0.43f, 0.75f}, {0.30f, 0.77f}, {0.20f, 0.78f}};
    hv_polyline(u, &f, MODERATOR, (int)(sizeof MODERATOR / sizeof MODERATOR[0]), fmaxf(h * 0.006f, 1.0f), band);
    const uint32_t trab = ui_alpha(band, 0.55f);
    const float tt = fmaxf(h * 0.004f, 1.0f);
    ui_line(u, x + 0.13f * w, y + 0.56f * h, x + 0.18f * w, y + 0.60f * h, tt, trab);
    ui_line(u, x + 0.15f * w, y + 0.66f * h, x + 0.20f * w, y + 0.70f * h, tt, trab);
    ui_line(u, x + 0.22f * w, y + 0.76f * h, x + 0.27f * w, y + 0.80f * h, tt, trab);
    ui_line(u, x + 0.84f * w, y + 0.58f * h, x + 0.79f * w, y + 0.62f * h, tt, trab);
    ui_line(u, x + 0.83f * w, y + 0.68f * h, x + 0.77f * w, y + 0.72f * h, tt, trab);
    ui_line(u, x + 0.78f * w, y + 0.80f * h, x + 0.72f * w, y + 0.84f * h, tt, trab);

    /* The four valves: tricuspid and mitral downward into the ventricles,
     * pulmonary and aortic upward into their vessels. */
    const uint32_t leaflet = ui_rgba(206, 186, 154, 205);
    hv_valve(u, &f, 0.30f, 0.460f, 0.070f, 0.040f, v->valve[HV_TV], 0.20f, v->flash, leaflet);
    hv_valve(u, &f, 0.74f, 0.460f, 0.070f, 0.040f, v->valve[HV_MV], 0.10f, v->flash, leaflet);
    hv_valve(u, &f, 0.41f, 0.340f, 0.045f, -0.030f, v->valve[HV_PV], 0.0f, v->flash, leaflet);
    hv_valve(u, &f, 0.53f, 0.350f, 0.050f, -0.030f, v->valve[HV_AOV], 0.0f, v->flash, leaflet);

    /* Chordae tendineae: the pale threads from each atrioventricular
     * leaflet to its papillary muscle. */
    const uint32_t chorda = ui_alpha(leaflet, 0.55f);
    const float cht = fmaxf(h * 0.003f, 1.0f);
    ui_line(u, x + 0.28f * w, y + 0.49f * h, x + 0.23f * w, y + 0.61f * h, cht, chorda);
    ui_line(u, x + 0.36f * w, y + 0.49f * h, x + 0.32f * w, y + 0.69f * h, cht, chorda);
    ui_line(u, x + 0.71f * w, y + 0.49f * h, x + 0.61f * w, y + 0.62f * h, cht, chorda);
    ui_line(u, x + 0.79f * w, y + 0.49f * h, x + 0.73f * w, y + 0.68f * h, cht, chorda);

    hv_conduction(u, &f, v, t);
    hv_shimmer(u, &f, v, t);

    if (labels) {
        const uint32_t ink = ui_rgba(236, 232, 224, 215);
        const struct {
            const char *name;
            float u, v0;
        } lab[] = {{"RA", 0.23f, 0.27f}, {"RV", 0.24f, 0.62f}, {"LA", 0.68f, 0.25f}, {"LV", 0.68f, 0.62f}};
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

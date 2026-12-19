/* The heart view (heart_view.c): every shape follows the simulated body.
 * The chambers' areas follow the circuit's volumes, the valves open with the
 * flow through them, conduction follows the activation times, VF and
 * compressions follow their flags, and the drawn quads stay on screen with
 * and without labels. Also the network fields the view needs and the HUD's
 * two places for it (awake in arrest, and out cold). */
#include "health.h"
#include "heart_view.h"
#include "hud.h"
#include "mem.h"
#include "test_util.h"
#include "ui.h"

#include <math.h>
#include <string.h>

static heart_view read_hv(health *h)
{
    heart_view v;
    heart_view_read(&v, h, h->t);
    return v;
}

static int colour_sum(uint32_t c) { return (int)((c >> 16) & 255u) + (int)((c >> 8) & 255u) + (int)(c & 255u); }

static int colour_spread(uint32_t c)
{
    const int r = (int)((c >> 16) & 255u), g = (int)((c >> 8) & 255u), b = (int)(c & 255u);
    const int hi = r > g && r > b ? r : (g > b ? g : b);
    const int lo = r < g && r < b ? r : (g < b ? g : b);
    return hi - lo;
}

/* Each chamber's area follows its own volume, and a bigger heart's same
 * volume is a smaller fraction of it. */
static void test_chamber_fill(void)
{
    health *h = new_body(189);
    health_env e = calm_env();
    live(h, &e, 20.0);
    heart_view v = read_hv(h);
    for (int k = 0; k < HV_CH_COUNT; k++) CHECK(v.fill[k] > 0.05f && v.fill[k] < 0.95f);

    static const int CH[HV_CH_COUNT] = {CC_RA, CC_RV, CC_LA, CC_LV};
    for (int k = 0; k < HV_CH_COUNT; k++) {
        const double v0 = h->cv.v0[CH[k]];
        h->cv.v[CH[k]] = v0 + 0.5;
        v = read_hv(h);
        CHECK(v.fill[k] < 0.05f);
        h->cv.v[CH[k]] = v0 + 5000.0;
        v = read_hv(h);
        CHECK(v.fill[k] > 0.95f);
        h->cv.v[CH[k]] = v0 + 1.0;
    }
    /* A heart twice the size needs twice the blood for the same fill. */
    h->cv.v[CC_LV] = 100.0;
    v = read_hv(h);
    const float small = v.fill[HV_LV];
    h->cv.v0[CC_LV] *= 2.0;
    v = read_hv(h);
    CHECK(v.fill[HV_LV] < small - 0.15f);
    mem_free(h);
}

/* The four valves open with the flow through them, a leaking one does not
 * shut cleanly, and the circuit's means show each valve's flow over a beat. */
static void test_valves(void)
{
    health *h = new_body(190);
    h->cv.q_tv = h->cv.q_pv = h->cv.q_mv = h->cv.q_ao = 0.0f;
    heart_view v = read_hv(h);
    for (int k = 0; k < HV_VALVE_COUNT; k++) CHECK(v.valve[k] == 0.0f);
    h->cv.q_tv = h->cv.q_pv = h->cv.q_mv = h->cv.q_ao = 420.0f;
    v = read_hv(h);
    for (int k = 0; k < HV_VALVE_COUNT; k++) CHECK(v.valve[k] > 0.95f);

    h->cv.q_ao = 0.0f;
    h->valve[CV_AR] = 1.0f;
    v = read_hv(h);
    CHECK(v.valve[HV_AOV] > 0.1f);
    h->cv.q_mv = 0.0f;
    h->valve[CV_MR] = 1.0f;
    v = read_hv(h);
    CHECK(v.valve[HV_MV] > 0.1f);

    /* The circulation fills the means the view reads: the aortic valve
     * passes a surge in systole and nothing in diastole. */
    health *b = new_body(191);
    health_env e = calm_env();
    live(b, &e, 20.0);
    float ao_max = 0.0f, ao_min = 1e9f, mv_max = 0.0f;
    for (int i = 0; i < 180; i++) {
        live(b, &e, 1.0 / 60.0);
        ao_max = fmaxf(ao_max, b->cv.q_ao);
        ao_min = fminf(ao_min, b->cv.q_ao);
        mv_max = fmaxf(mv_max, b->cv.q_mv);
    }
    CHECK(ao_max > 100.0f && ao_min < 10.0f);
    CHECK(mv_max > 50.0f);
    mem_free(h);
    mem_free(b);
}

/* Conduction follows the activation times: a wave that just started is at
 * the sinus node, one that has passed is gone; AF flickers, VF and asystole
 * have no coordinated ventricular wave, and a pacing pulse is white. */
static void test_conduction(void)
{
    health *h = new_body(192);
    health_env e = calm_env();
    live(h, &e, 2.0); /* a positive clock: an activation time before 0 is "never" */
    h->rhythm = RHYTHM_SINUS;
    h->cond.t_atria = h->t - 0.05;
    h->cond.t_vent = h->t - 0.14;
    heart_view v = read_hv(h);
    CHECK(v.act_atria > 0.4f && v.act_atria < 0.6f);
    CHECK(v.act_vent > 0.4f && v.act_vent < 0.6f);
    h->cond.t_atria = h->t - 1.0;
    h->cond.t_vent = h->t - 1.0;
    v = read_hv(h);
    CHECK(v.act_atria < 0.0f && v.act_vent < 0.0f);
    h->cond.t_atria = h->t + 1.0; /* not yet */
    v = read_hv(h);
    CHECK(v.act_atria < 0.0f);

    h->rhythm = RHYTHM_AF;
    h->cond.t_atria = h->t - 0.05;
    v = read_hv(h);
    CHECK(v.af && v.act_atria < 0.0f);
    h->rhythm = RHYTHM_FLUTTER;
    v = read_hv(h);
    CHECK(v.af);

    h->rhythm = RHYTHM_VF;
    h->vf_coarse = 0.6f;
    h->cond.t_vent = h->t - 0.1;
    v = read_hv(h);
    CHECK(v.vf > 0.55f && v.vf < 0.65f && v.act_vent < 0.0f);
    h->rhythm = RHYTHM_ASYSTOLE;
    v = read_hv(h);
    CHECK(v.vf == 0.0f && v.act_vent < 0.0f);

    h->rhythm = RHYTHM_SINUS;
    h->cond.paced = 1;
    h->cond.last_pace = h->t - 0.02;
    v = read_hv(h);
    CHECK(v.paced);
    h->cond.last_pace = h->t - 0.2;
    v = read_hv(h);
    CHECK(!v.paced);

    /* A shock flashes the conduction system white (the time is
     * since_shock's own clock). */
    h->defib.since_shock = 0.0f;
    v = read_hv(h);
    CHECK(v.flash > 0.95f);
    h->defib.since_shock = 0.5f;
    v = read_hv(h);
    CHECK(v.flash == 0.0f);
    mem_free(h);
}

/* Compressions squeeze with the device's real phase and depth, and stop
 * while the AED holds it still to analyse. */
static void test_squeeze(void)
{
    health *h = new_body(193);
    h->cpr.worn = 1;
    h->cpr.running = 1;
    h->cpr.t0 = 0.0;
    h->cpr.depth = CPR_GUIDE; /* 5 cm */
    h->vest.worn = 0;
    h->defib.knob = DEFIB_KNOB_OFF;
    CHECK(health_cpr_squeeze(h, 0.0) == 0.0f);
    const float peak = health_cpr_squeeze(h, 0.25 / 1.7);
    CHECK(peak > 0.8f && peak < 0.85f);
    CHECK(health_cpr_squeeze(h, 0.6 / 1.7) == 0.0f);
    heart_view v;
    heart_view_read(&v, h, 0.25 / 1.7);
    CHECK(v.squeeze > 0.8f && v.squeeze < 0.85f);
    h->cpr.depth = CPR_DEEP;
    CHECK(health_cpr_squeeze(h, 0.25 / 1.7) > 0.98f);
    h->vest.worn = 1;
    h->defib.knob = DEFIB_KNOB_AED;
    h->defib.phase = DEFIB_ANALYSE;
    CHECK(health_cpr_squeeze(h, 0.25 / 1.7) == 0.0f);
    mem_free(h);
}

/* Venous blood is darker than arterial, both darken as saturation falls,
 * and the wall dusks, pales or greys with the damage. */
static void test_colours(void)
{
    health *h = new_body(194);
    h->sao2 = 1.0f;
    heart_view v = read_hv(h);
    const uint32_t left = v.blood_left, right = v.blood_right;
    CHECK(colour_sum(left) > colour_sum(right));
    h->sao2 = 0.3f;
    v = read_hv(h);
    CHECK(colour_sum(v.blood_left) < colour_sum(left));
    CHECK(colour_sum(v.blood_right) < colour_sum(right));

    h->ischemia = 0.0f;
    h->stun = h->scar = h->mi_dead = 0.0f;
    v = read_hv(h);
    const uint32_t normal = v.wall;
    h->ischemia = 10.0f;
    v = read_hv(h);
    CHECK(colour_spread(v.wall) < colour_spread(normal));
    h->ischemia = 0.0f;
    h->scar = 1.0f;
    v = read_hv(h);
    CHECK(colour_spread(v.wall) < colour_spread(normal));
    h->scar = 0.0f;
    h->stun = 1.0f;
    v = read_hv(h);
    CHECK(colour_sum(v.wall) > colour_sum(normal));
    h->stun = 0.0f;
    h->mi_dead = 1.0f;
    v = read_hv(h);
    CHECK(colour_spread(v.wall) < colour_spread(normal));
    mem_free(h);
}

static int draw_quads(heart_view *v, int labels, float w, float hh, ui_vertex *mem, int max)
{
    ui u;
    ui_begin(&u, mem, max, 640, 360);
    heart_view_draw(&u, v, 40.0f, 20.0f, w, hh, 1.0, labels);
    for (int q = 0; q < u.quads; q++)
        for (int k = 0; k < 4; k++) CHECK(isfinite(u.v[q * 4 + k].x) && isfinite(u.v[q * 4 + k].y));
    CHECK(u.overflow == 0);
    return u.quads;
}

/* The drawing stays inside the batch at every size, labels add text and
 * VF adds its shimmer. */
static void test_draw(void)
{
    health *h = new_body(195);
    heart_view v = read_hv(h);
    ui_vertex *mem = mem_alloc(sizeof(ui_vertex) * 4 * 4096);
    const int plain = draw_quads(&v, 0, 200.0f, 240.0f, mem, 4096);
    const int labelled = draw_quads(&v, 1, 200.0f, 240.0f, mem, 4096);
    CHECK(plain > 50);
    CHECK(labelled > plain + 10);
    CHECK(draw_quads(&v, 1, 120.0f, 140.0f, mem, 4096) > 0);
    CHECK(draw_quads(&v, 1, 50.0f, 60.0f, mem, 4096) > 0);
    for (int k = 0; k < HV_CH_COUNT; k++) v.fill[k] = 0.0f;
    CHECK(draw_quads(&v, 1, 200.0f, 240.0f, mem, 4096) > 0);
    for (int k = 0; k < HV_CH_COUNT; k++) v.fill[k] = 1.0f;
    CHECK(draw_quads(&v, 1, 200.0f, 240.0f, mem, 4096) > 0);
    v.vf = 0.0f;
    const int still = draw_quads(&v, 0, 200.0f, 240.0f, mem, 4096);
    v.vf = 1.0f;
    const int shimmer = draw_quads(&v, 0, 200.0f, 240.0f, mem, 4096);
    CHECK(shimmer > still + 30);
    mem_free(mem);
    mem_free(h);
}

/* The view's fields travel to a client with the rest of the body, so its
 * arrest view is the authority's. */
static void test_wire(void)
{
    health *a = new_body(196), *b = new_body(197);
    health_env e = calm_env();
    live(a, &e, 5.0);
    a->cond.t_atria = a->t - 0.03;
    a->cond.t_vent = a->t - 0.12;
    a->cond.paced = 1;
    a->cond.last_pace = a->t - 0.02;
    uint8_t *buf = mem_alloc(HEALTH_NET_MAX);
    const size_t n = health_encode(a, buf, HEALTH_NET_MAX);
    CHECK(n > 0 && health_decode(b, buf, n) == 0);
    CHECK(b->cv.v[CC_RA] == a->cv.v[CC_RA] && b->cv.v[CC_RV] == a->cv.v[CC_RV]);
    CHECK(b->cv.v[CC_LA] == a->cv.v[CC_LA] && b->cv.v[CC_LV] == a->cv.v[CC_LV]);
    CHECK(b->cv.v0[CC_RA] == a->cv.v0[CC_RA] && b->cv.v0[CC_LV] == a->cv.v0[CC_LV]);
    CHECK(b->cv.q_tv == a->cv.q_tv && b->cv.q_pv == a->cv.q_pv);
    CHECK(b->cv.q_mv == a->cv.q_mv && b->cv.q_ao == a->cv.q_ao);
    CHECK(b->cond.t_atria == a->cond.t_atria && b->cond.t_vent == a->cond.t_vent);
    CHECK(b->cond.paced == 1 && b->cond.last_pace == a->cond.last_pace);
    const heart_view va = read_hv(a), vb = read_hv(b);
    for (int k = 0; k < HV_CH_COUNT; k++) CHECK(fabsf(vb.fill[k] - va.fill[k]) < 1e-6f);
    for (int k = 0; k < HV_VALVE_COUNT; k++) CHECK(vb.valve[k] == va.valve[k]);
    CHECK(vb.act_atria == va.act_atria && vb.act_vent == va.act_vent && vb.paced == va.paced);
    mem_free(buf);
    mem_free(a);
    mem_free(b);
}

/* The HUD shows it awake in arrest and out cold, and nothing overflows at
 * the smallest window. */
static void test_hud(void)
{
    health *h = new_body(198);
    health_env e = calm_env();
    live(h, &e, 20.0);
    hud_state s;
    memset(&s, 0, sizeof s);
    ui_vertex *mem = mem_alloc(sizeof(ui_vertex) * 4 * 16384);
    const int sizes[3][2] = {{480, 270}, {640, 360}, {1920, 1080}};
    for (int i = 0; i < 3; i++) {
        ui u;
        ui_begin(&u, mem, 16384, sizes[i][0], sizes[i][1]);
        hud_draw(&u, h, &s);
        const int healthy = u.quads;
        h->rhythm = RHYTHM_ASYSTOLE;
        h->arrest_time = 1.0f;
        ui_begin(&u, mem, 16384, sizes[i][0], sizes[i][1]);
        hud_draw(&u, h, &s);
        CHECK(u.quads > healthy + 30 && u.overflow == 0);
        h->rhythm = RHYTHM_SINUS;
        h->conscious = CONS_UNCONSCIOUS;
        h->level = 0.0f;
        ui_begin(&u, mem, 16384, sizes[i][0], sizes[i][1]);
        hud_draw(&u, h, &s);
        CHECK(u.quads > 30 && u.overflow == 0);
        h->vest.worn = 1;
        h->defib.phase = DEFIB_MONITOR;
        h->rhythm = RHYTHM_ASYSTOLE;
        ui_begin(&u, mem, 16384, sizes[i][0], sizes[i][1]);
        hud_draw(&u, h, &s);
        CHECK(u.quads > 30 && u.overflow == 0);
        h->vest.worn = 0;
        h->defib.phase = DEFIB_OFF;
        h->rhythm = RHYTHM_SINUS;
        h->conscious = CONS_ALERT;
    }
    mem_free(mem);
    mem_free(h);
}

/* Reading the view changes nothing in the body: every field is the same
 * afterwards, so drawing can't feed back into the model. */
static void test_read_only(void)
{
    health *h = new_body(199);
    health_env e = calm_env();
    live(h, &e, 3.0);
    const double lv = h->cv.v[CC_LV], tvent = h->cond.t_vent;
    const float qao = h->cv.q_ao, sao2 = h->sao2;
    const int depth = h->cpr.depth;
    heart_view v;
    heart_view_read(&v, h, h->t + 10.0);
    CHECK(h->cv.v[CC_LV] == lv && h->cond.t_vent == tvent && h->cv.q_ao == qao && h->sao2 == sao2);
    CHECK(h->cpr.depth == depth);
    mem_free(h);
}

/* The chamber's area grows with its volume and a valve opens further with
 * more flow, with no jumps or reversals in between. */
static void test_monotonic(void)
{
    health *h = new_body(200);
    const double v0 = h->cv.v0[CC_LV];
    float last = -1.0f;
    for (int i = 0; i < 8; i++) {
        h->cv.v[CC_LV] = v0 + (double)i * 20.0;
        const heart_view v = read_hv(h);
        CHECK(v.fill[HV_LV] >= last - 1e-6f);
        last = v.fill[HV_LV];
    }
    last = -1.0f;
    for (int i = 0; i < 6; i++) {
        static const float Q[6] = {0.0f, 42.0f, 105.0f, 210.0f, 420.0f, 1000.0f};
        h->cv.q_ao = Q[i];
        const heart_view v = read_hv(h);
        CHECK(v.valve[HV_AOV] >= last);
        CHECK(v.valve[HV_AOV] >= 0.0f && v.valve[HV_AOV] <= 1.0f);
        last = v.valve[HV_AOV];
    }
    mem_free(h);
}

/* The same state draws the same vertices, and a heart box at any edge of
 * the smallest and largest window stays on screen. */
static void test_deterministic(void)
{
    health *h = new_body(201);
    heart_view v = read_hv(h);
    v.vf = 0.5f;
    v.squeeze = 0.4f;
    ui_vertex *a = mem_alloc(sizeof(ui_vertex) * 4 * 4096);
    ui_vertex *b = mem_alloc(sizeof(ui_vertex) * 4 * 4096);
    ui ua, ub;
    ui_begin(&ua, a, 4096, 640, 360);
    ui_begin(&ub, b, 4096, 640, 360);
    heart_view_draw(&ua, &v, 40.0f, 30.0f, 200.0f, 240.0f, 2.0, 1);
    heart_view_draw(&ub, &v, 40.0f, 30.0f, 200.0f, 240.0f, 2.0, 1);
    CHECK(ua.quads == ub.quads && ua.quads > 50);
    CHECK(memcmp(ua.v, ub.v, (size_t)ua.quads * 4 * sizeof(ui_vertex)) == 0);

    const int sizes[3][2] = {{480, 270}, {640, 360}, {1920, 1080}};
    for (int i = 0; i < 3; i++) {
        ui u;
        ui_begin(&u, a, 4096, sizes[i][0], sizes[i][1]);
        const float lw = u.w, lh = u.h, fw = lw * u.scale, fh = lh * u.scale;
        const float boxes[4][4] = {{12.0f, 12.0f, 200.0f, 240.0f},
                                   {lw - 212.0f, 12.0f, 200.0f, 240.0f},
                                   {12.0f, lh - 252.0f, 200.0f, 240.0f},
                                   {lw - 212.0f, lh - 252.0f, 200.0f, 240.0f}};
        for (int k = 0; k < 4; k++) {
            ui_begin(&u, a, 4096, sizes[i][0], sizes[i][1]);
            heart_view_draw(&u, &v, boxes[k][0], boxes[k][1], boxes[k][2], boxes[k][3], 1.0, 1);
            CHECK(u.quads > 50 && u.overflow == 0);
            for (int q = 0; q < u.quads; q++)
                for (int j = 0; j < 4; j++)
                    CHECK(u.v[q * 4 + j].x >= -0.5f && u.v[q * 4 + j].x <= fw + 0.5f && u.v[q * 4 + j].y >= -0.5f &&
                          u.v[q * 4 + j].y <= fh + 0.5f);
        }
    }
    mem_free(a);
    mem_free(b);
    mem_free(h);
}

/* A compression is a half-sine push: nothing at the start and after the
 * halfway point, its peak in between, and a deeper set squeezes harder. */
static void test_cpr_cycle(void)
{
    health *h = new_body(202);
    h->cpr.worn = 1;
    h->cpr.running = 1;
    h->cpr.t0 = 0.0;
    h->vest.worn = 0;
    h->defib.knob = DEFIB_KNOB_OFF;
    float peak[CPR_DEPTHS] = {0};
    for (int d = 0; d < CPR_DEPTHS; d++) {
        h->cpr.depth = d;
        for (int i = 0; i <= 20; i++) {
            const double t = (double)i / 20.0 / 1.7;
            const float sq = health_cpr_squeeze(h, t);
            CHECK(sq >= 0.0f && sq <= 1.0f);
            if (i == 0 || i >= 10) CHECK(sq < 0.01f);
            peak[d] = fmaxf(peak[d], sq);
        }
    }
    CHECK(peak[CPR_SHALLOW] < peak[CPR_GUIDE] && peak[CPR_GUIDE] < peak[CPR_DEEP]);
    mem_free(h);
}

void test_heart_view_all(void)
{
    TEST_PART(test_chamber_fill);
    TEST_PART(test_valves);
    TEST_PART(test_conduction);
    TEST_PART(test_squeeze);
    TEST_PART(test_colours);
    TEST_PART(test_draw);
    TEST_PART(test_wire);
    TEST_PART(test_hud);
    TEST_PART(test_read_only);
    TEST_PART(test_monotonic);
    TEST_PART(test_deterministic);
    TEST_PART(test_cpr_cycle);
}

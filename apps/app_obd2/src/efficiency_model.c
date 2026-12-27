#include "efficiency_model.h"

#include <math.h>
#include <string.h>

#define SIM_CYCLE_DURATION_S 24.0f

static float clampf(float val, float min_v, float max_v)
{
    if (val < min_v) return min_v;
    if (val > max_v) return max_v;
    return val;
}

static float lerpf(float a, float b, float t)
{
    return a + (b - a) * clampf(t, 0.0f, 1.0f);
}

static void reset_default_bounds(eff_tracker_t *tracker)
{
    tracker->x_tier = 0;
    tracker->x_low_ext = false;
    tracker->y_tier = 0;
    tracker->y_low_ext = false;

    tracker->snapshot.bounds.x_min = 10.0f;
    tracker->snapshot.bounds.x_max = 60.0f;
    tracker->snapshot.bounds.x_step = 10.0f;
    tracker->snapshot.bounds.y_min = 6.0f;
    tracker->snapshot.bounds.y_max = 16.0f;
    tracker->snapshot.bounds.y_step = 2.0f;
}

static void push_history_point(eff_tracker_t *tracker, float speed_kmh, float kml, float delta_kml)
{
    eff_trail_point_t pt = {
        .speed_kmh = speed_kmh,
        .kml = kml,
        .delta_kml = delta_kml,
        .valid = true,
    };
    tracker->history[tracker->history_head] = pt;
    tracker->history_head = (tracker->history_head + 1) % EFF_TRAIL_HISTORY_CAP;
    if (tracker->history_count < EFF_TRAIL_HISTORY_CAP) {
        tracker->history_count++;
    }
}

static void update_axis_bounds(eff_tracker_t *tracker)
{
    eff_snapshot_t *snap = &tracker->snapshot;
    bool has_any = false;
    float min_v = 0.0f, max_v = 0.0f, min_y = 0.0f, max_y = 0.0f;

    for (int i = 0; i < snap->trail_count; i++) {
        if (!snap->trail[i].valid) continue;
        float vx = snap->trail[i].speed_kmh;
        float vy = snap->trail[i].kml;
        if (!has_any) {
            min_v = max_v = vx;
            min_y = max_y = vy;
            has_any = true;
        } else {
            if (vx < min_v) min_v = vx;
            if (vx > max_v) max_v = vx;
            if (vy < min_y) min_y = vy;
            if (vy > max_y) max_y = vy;
        }
    }

    if (snap->trip_valid) {
        float vx = snap->trip_avg_speed_kmh;
        float vy = snap->trip_avg_kml;
        if (!has_any) {
            min_v = max_v = vx;
            min_y = max_y = vy;
            has_any = true;
        } else {
            if (vx < min_v) min_v = vx;
            if (vx > max_v) max_v = vx;
            if (vy < min_y) min_y = vy;
            if (vy > max_y) max_y = vy;
        }
    }

    if (!has_any) {
        reset_default_bounds(tracker);
        return;
    }

    if (tracker->x_tier == 0) {
        if (max_v > 60.0f) tracker->x_tier = 1;
    } else if (tracker->x_tier == 1) {
        if (max_v > 80.0f) tracker->x_tier = 2;
        else if (max_v < 54.0f) tracker->x_tier = 0;
    } else if (tracker->x_tier == 2) {
        if (max_v > 100.0f) tracker->x_tier = 3;
        else if (max_v < 74.0f) tracker->x_tier = 1;
    } else {
        if (max_v < 94.0f) tracker->x_tier = 2;
    }

    if (max_v > 100.0f) tracker->x_tier = 3;
    else if (max_v > 80.0f && tracker->x_tier < 2) tracker->x_tier = 2;
    else if (max_v > 60.0f && tracker->x_tier < 1) tracker->x_tier = 1;

    if (!tracker->x_low_ext && min_v < 9.0f) tracker->x_low_ext = true;
    else if (tracker->x_low_ext && min_v > 12.0f) tracker->x_low_ext = false;

    if (tracker->x_tier == 0) {
        snap->bounds.x_min = tracker->x_low_ext ? 0.0f : 10.0f;
        snap->bounds.x_max = 60.0f;
        snap->bounds.x_step = 10.0f;
    } else if (tracker->x_tier == 1) {
        snap->bounds.x_min = 0.0f;
        snap->bounds.x_max = 80.0f;
        snap->bounds.x_step = 20.0f;
    } else if (tracker->x_tier == 2) {
        snap->bounds.x_min = 0.0f;
        snap->bounds.x_max = 100.0f;
        snap->bounds.x_step = 20.0f;
    } else {
        snap->bounds.x_min = 0.0f;
        snap->bounds.x_max = 120.0f;
        snap->bounds.x_step = 30.0f;
    }

    if (tracker->y_tier == 0) {
        if (max_y > 16.0f) tracker->y_tier = 1;
    } else if (tracker->y_tier == 1) {
        if (max_y > 22.0f) tracker->y_tier = 2;
        else if (max_y < 14.5f) tracker->y_tier = 0;
    } else {
        if (max_y < 20.0f) tracker->y_tier = 1;
    }

    if (max_y > 22.0f) tracker->y_tier = 2;
    else if (max_y > 16.0f && tracker->y_tier < 1) tracker->y_tier = 1;

    if (!tracker->y_low_ext && min_y < 5.5f) tracker->y_low_ext = true;
    else if (tracker->y_low_ext && min_y > 7.0f) tracker->y_low_ext = false;

    if (tracker->y_tier == 0) {
        if (tracker->y_low_ext) {
            snap->bounds.y_min = 0.0f;
            snap->bounds.y_max = 16.0f;
            snap->bounds.y_step = 4.0f;
        } else {
            snap->bounds.y_min = 6.0f;
            snap->bounds.y_max = 16.0f;
            snap->bounds.y_step = 2.0f;
        }
    } else if (tracker->y_tier == 1) {
        snap->bounds.y_min = tracker->y_low_ext ? 0.0f : 6.0f;
        snap->bounds.y_max = 22.0f;
        snap->bounds.y_step = 4.0f;
    } else {
        snap->bounds.y_min = 4.0f;
        snap->bounds.y_max = 28.0f;
        snap->bounds.y_step = 6.0f;
    }
}

float eff_model_expected_kml(float speed_kmh)
{
    if (!isfinite(speed_kmh)) {
        return clampf(EFF_CURVE_COEF_C, 2.0f, 30.0f);
    }
    float v = fmaxf(speed_kmh, 0.0f);
    float expected = (EFF_CURVE_COEF_A * v * v) + (EFF_CURVE_COEF_B * v) + EFF_CURVE_COEF_C;
    return clampf(expected, 2.0f, 30.0f);
}

void eff_model_ideal_throttle(float speed_kmh, float *center, float *min_pct, float *max_pct)
{
    float v = isfinite(speed_kmh) ? clampf(speed_kmh, 0.0f, 140.0f) : 0.0f;
    float c = clampf(EFF_IDEAL_TPS_BASE + EFF_IDEAL_TPS_SLOPE * v,
                     EFF_IDEAL_TPS_MIN,
                     EFF_IDEAL_TPS_MAX);
    float mn = clampf(c - EFF_IDEAL_TPS_HALF_BAND, 0.0f, 100.0f);
    float mx = clampf(c + EFF_IDEAL_TPS_HALF_BAND, 0.0f, 100.0f);
    if (center != NULL) *center = c;
    if (min_pct != NULL) *min_pct = mn;
    if (max_pct != NULL) *max_pct = mx;
}

void eff_tracker_init(eff_tracker_t *tracker)
{
    if (tracker == NULL) return;
    memset(tracker, 0, sizeof(*tracker));
    reset_default_bounds(tracker);
}

void eff_tracker_reset_trip(eff_tracker_t *tracker)
{
    if (tracker == NULL) return;
    tracker->trip_dist_km = 0.0;
    tracker->trip_fuel_l = 0.0;
    tracker->trip_time_s = 0.0;
    tracker->trip_throttle_sum = 0.0;
    tracker->trip_throttle_time_s = 0.0;

    tracker->snapshot.trip_valid = false;
    tracker->snapshot.trip_avg_speed_kmh = 0.0f;
    tracker->snapshot.trip_avg_kml = 0.0f;
    tracker->snapshot.trip_avg_throttle_pct = 0.0f;
    update_axis_bounds(tracker);
}

void eff_tracker_update(eff_tracker_t *tracker,
                        float dt_sec,
                        float speed_obd_kmh,
                        float fuel_flow_l_s,
                        float kml_10s,
                        float throttle_pct,
                        bool throttle_valid,
                        bool obd_active)
{
    if (tracker == NULL) return;
    eff_snapshot_t *snap = &tracker->snapshot;

    if (!obd_active) {
        snap->live_valid = false;
        snap->throttle_valid = false;
        snap->trail_count = 0;
        snap->speed_obd_kmh = 0.0f;
        snap->kml_10s = 0.0f;
        snap->expected_kml = eff_model_expected_kml(0.0f);
        snap->delta_kml = 0.0f;
        snap->throttle_pct = 0.0f;
        eff_model_ideal_throttle(0.0f,
                                 &snap->ideal_throttle_pct,
                                 &snap->ideal_throttle_min_pct,
                                 &snap->ideal_throttle_max_pct);
        if (!snap->trip_valid) reset_default_bounds(tracker);
        else update_axis_bounds(tracker);
        return;
    }

    float clean_dt = (isfinite(dt_sec) && dt_sec > 0.0f) ? dt_sec : 0.0f;
    float clean_speed = (isfinite(speed_obd_kmh) && speed_obd_kmh > 0.0f) ? speed_obd_kmh : 0.0f;
    float clean_flow = (isfinite(fuel_flow_l_s) && fuel_flow_l_s > 0.0f) ? fuel_flow_l_s : 0.0f;
    float clean_kml_10s = (isfinite(kml_10s) && kml_10s > 0.0f) ? kml_10s : 0.0f;
    float clean_tps = (throttle_valid && isfinite(throttle_pct)) ? clampf(throttle_pct, 0.0f, 100.0f) : 0.0f;

    if (clean_dt > 0.0f && (clean_flow > 0.0f || clean_speed > 0.5f)) {
        tracker->trip_dist_km += (double)clean_speed * ((double)clean_dt / 3600.0);
        tracker->trip_fuel_l += (double)clean_flow * (double)clean_dt;
        tracker->trip_time_s += (double)clean_dt;
        if (throttle_valid && isfinite(throttle_pct)) {
            tracker->trip_throttle_sum += (double)clean_tps * (double)clean_dt;
            tracker->trip_throttle_time_s += (double)clean_dt;
        }
    }

    snap->trip_valid = (tracker->trip_time_s >= 2.0 &&
                        tracker->trip_fuel_l > 0.0005 &&
                        tracker->trip_dist_km > 0.005);
    if (snap->trip_valid) {
        snap->trip_avg_kml = clampf((float)(tracker->trip_dist_km / tracker->trip_fuel_l), 0.0f, 30.0f);
        snap->trip_avg_speed_kmh = (float)(tracker->trip_dist_km / (tracker->trip_time_s / 3600.0));
        snap->trip_avg_throttle_pct = (tracker->trip_throttle_time_s > 0.0)
            ? clampf((float)(tracker->trip_throttle_sum / tracker->trip_throttle_time_s), 0.0f, 100.0f)
            : 0.0f;
    } else {
        snap->trip_avg_kml = 0.0f;
        snap->trip_avg_speed_kmh = 0.0f;
        snap->trip_avg_throttle_pct = 0.0f;
    }

    snap->speed_obd_kmh = clean_speed;
    snap->kml_10s = clean_kml_10s;
    snap->expected_kml = eff_model_expected_kml(clean_speed);
    snap->delta_kml = clean_kml_10s - snap->expected_kml;

    snap->throttle_valid = throttle_valid && isfinite(throttle_pct);
    snap->throttle_pct = clean_tps;
    eff_model_ideal_throttle(clean_speed,
                             &snap->ideal_throttle_pct,
                             &snap->ideal_throttle_min_pct,
                             &snap->ideal_throttle_max_pct);

    snap->live_valid = (clean_speed >= 1.0f && clean_kml_10s > 0.1f);
    if (snap->live_valid) {
        tracker->trail_elapsed_s += clean_dt;
        if (tracker->trail_elapsed_s >= EFF_TRAIL_STEP_SEC) {
            push_history_point(tracker, clean_speed, clean_kml_10s, snap->delta_kml);
            while (tracker->trail_elapsed_s >= EFF_TRAIL_STEP_SEC) {
                tracker->trail_elapsed_s -= EFF_TRAIL_STEP_SEC;
            }
        }
        int out_idx = 0;
        int start = (tracker->history_count < EFF_TRAIL_HISTORY_CAP) ? 0 : tracker->history_head;
        for (int i = 0; i < tracker->history_count; i++) {
            int ring_idx = (start + i) % EFF_TRAIL_HISTORY_CAP;
            snap->trail[out_idx++] = tracker->history[ring_idx];
        }
        eff_trail_point_t live_pt = {
            .speed_kmh = clean_speed,
            .kml = clean_kml_10s,
            .delta_kml = snap->delta_kml,
            .valid = true,
        };
        snap->trail[out_idx++] = live_pt;
        snap->trail_count = out_idx;
    } else {
        snap->trail_count = 0;
    }
    update_axis_bounds(tracker);
}

void eff_tracker_get_snapshot(const eff_tracker_t *tracker, eff_snapshot_t *out_snap)
{
    if (tracker == NULL || out_snap == NULL) return;
    *out_snap = tracker->snapshot;
}

static void eval_sim_phase(float phase_t, float *out_speed, float *out_kml, float *out_tps)
{
    float t = fmodf(phase_t, SIM_CYCLE_DURATION_S);
    if (t < 0.0f) t += SIM_CYCLE_DURATION_S;

    float v = 24.0f, kml = 8.0f, tps = 18.0f;
    if (t < 6.0f) {
        float u = t / 6.0f;
        v = lerpf(22.0f, 40.0f, u);
        tps = lerpf(23.0f, 31.0f, sinf(u * 3.1415926f * 0.5f));
        kml = eff_model_expected_kml(v) - lerpf(1.4f, 1.9f, u);
    } else if (t < 12.0f) {
        float u = (t - 6.0f) / 6.0f;
        v = lerpf(40.0f, 48.0f, u);
        tps = lerpf(31.0f, 15.0f, u);
        kml = eff_model_expected_kml(v) + lerpf(-1.9f, 1.3f, u);
    } else if (t < 18.0f) {
        float u = (t - 12.0f) / 6.0f;
        v = lerpf(48.0f, 74.0f, u);
        tps = lerpf(15.0f, 17.0f, u);
        kml = eff_model_expected_kml(v) + lerpf(1.3f, 1.6f, u);
    } else {
        float u = (t - 18.0f) / 6.0f;
        v = lerpf(74.0f, 22.0f, u);
        tps = lerpf(17.0f, 11.0f, clampf(u * 2.0f, 0.0f, 1.0f));
        float bump = sinf(u * 3.1415926f) * 3.2f;
        kml = lerpf(eff_model_expected_kml(v) + 1.6f, eff_model_expected_kml(22.0f) - 1.4f, u) + bump;
        if (u > 0.75f) {
            tps = lerpf(11.0f, 23.0f, (u - 0.75f) / 0.25f);
        }
    }

    *out_speed = clampf(v, 10.0f, 110.0f);
    *out_kml = clampf(kml, 3.0f, 24.0f);
    *out_tps = clampf(tps, 0.0f, 60.0f);
}

void eff_sim_init(eff_sim_t *sim)
{
    if (sim == NULL) return;
    memset(sim, 0, sizeof(*sim));
    eff_tracker_init(&sim->tracker);

    sim->tracker.trip_dist_km = 6.2;
    sim->tracker.trip_fuel_l = 0.5;
    sim->tracker.trip_time_s = 6.2 / (38.0 / 3600.0);
    sim->tracker.trip_throttle_sum = 15.2 * sim->tracker.trip_time_s;
    sim->tracker.trip_throttle_time_s = sim->tracker.trip_time_s;

    sim->phase_time_s = 2.0f;
    for (int i = 0; i < EFF_TRAIL_HISTORY_CAP; i++) {
        float v = 0.0f, kml = 0.0f, tps = 0.0f;
        eval_sim_phase(sim->phase_time_s, &v, &kml, &tps);
        float flow = (kml > 0.1f) ? (v / (kml * 3600.0f)) : 0.0f;
        eff_tracker_update(&sim->tracker, EFF_TRAIL_STEP_SEC, v, flow, kml, tps, true, true);
        sim->phase_time_s += EFF_TRAIL_STEP_SEC;
    }
}

void eff_sim_step(eff_sim_t *sim, float dt_sec, eff_snapshot_t *out_snap, float *out_sim_speed_kmh)
{
    if (sim == NULL) return;
    float clean_dt = (isfinite(dt_sec) && dt_sec > 0.0f) ? dt_sec : 0.0f;
    sim->phase_time_s = fmodf(sim->phase_time_s + clean_dt, SIM_CYCLE_DURATION_S);

    float v = 0.0f, kml = 0.0f, tps = 0.0f;
    eval_sim_phase(sim->phase_time_s, &v, &kml, &tps);

    double prev_dist = sim->tracker.trip_dist_km;
    double prev_fuel = sim->tracker.trip_fuel_l;
    double prev_time = sim->tracker.trip_time_s;
    double prev_tps_sum = sim->tracker.trip_throttle_sum;
    double prev_tps_t = sim->tracker.trip_throttle_time_s;

    float flow = (kml > 0.1f) ? (v / (kml * 3600.0f)) : 0.0f;
    eff_tracker_update(&sim->tracker, clean_dt, v, flow, kml, tps, true, true);

    if (sim->tracker.trip_time_s > 600.0) {
        sim->tracker.trip_dist_km = prev_dist * 0.995 + (double)v * ((double)clean_dt / 3600.0);
        sim->tracker.trip_fuel_l = prev_fuel * 0.995 + (double)flow * (double)clean_dt;
        sim->tracker.trip_time_s = prev_time * 0.995 + (double)clean_dt;
        sim->tracker.trip_throttle_sum = prev_tps_sum * 0.995 + (double)tps * (double)clean_dt;
        sim->tracker.trip_throttle_time_s = prev_tps_t * 0.995 + (double)clean_dt;
    }

    if (out_snap != NULL) eff_tracker_get_snapshot(&sim->tracker, out_snap);
    if (out_sim_speed_kmh != NULL) *out_sim_speed_kmh = v;
}

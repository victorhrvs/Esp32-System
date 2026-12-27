#ifndef EFFICIENCY_MODEL_H
#define EFFICIENCY_MODEL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Curva quadratica esperada Civic LX 2005: a * v^2 + b * v + c */
#define EFF_CURVE_COEF_A          0.00001f
#define EFF_CURVE_COEF_B          0.178f
#define EFF_CURVE_COEF_C          4.42f

/* Faixa ideal de borboleta (%) por velocidade */
#define EFF_IDEAL_TPS_BASE        11.0f
#define EFF_IDEAL_TPS_SLOPE       0.085f
#define EFF_IDEAL_TPS_MIN         11.0f
#define EFF_IDEAL_TPS_MAX         22.0f
#define EFF_IDEAL_TPS_HALF_BAND   1.5f

/* Trilha dos ultimos 10 segundos (-10s, -8s, -6s, -4s, -2s, 0s) */
#define EFF_TRAIL_MAX_POINTS      6
#define EFF_TRAIL_HISTORY_CAP     (EFF_TRAIL_MAX_POINTS - 1)
#define EFF_TRAIL_STEP_SEC        2.0f

typedef struct {
    float speed_kmh;
    float kml;
    float delta_kml;
    bool valid;
} eff_trail_point_t;

typedef struct {
    float x_min;
    float x_max;
    float x_step;
    float y_min;
    float y_max;
    float y_step;
} eff_axis_bounds_t;

typedef struct {
    bool live_valid;
    float speed_obd_kmh;
    float kml_10s;
    float expected_kml;
    float delta_kml;

    eff_trail_point_t trail[EFF_TRAIL_MAX_POINTS];
    int trail_count;

    bool trip_valid;
    float trip_avg_speed_kmh;
    float trip_avg_kml;
    float trip_avg_throttle_pct;

    bool throttle_valid;
    float throttle_pct;
    float ideal_throttle_pct;
    float ideal_throttle_min_pct;
    float ideal_throttle_max_pct;

    eff_axis_bounds_t bounds;
} eff_snapshot_t;

typedef struct {
    double trip_dist_km;
    double trip_fuel_l;
    double trip_time_s;
    double trip_throttle_sum;
    double trip_throttle_time_s;

    eff_trail_point_t history[EFF_TRAIL_HISTORY_CAP];
    int history_head;
    int history_count;
    float trail_elapsed_s;

    int x_tier;
    bool x_low_ext;
    int y_tier;
    bool y_low_ext;

    eff_snapshot_t snapshot;
} eff_tracker_t;

typedef struct {
    eff_tracker_t tracker;
    float phase_time_s;
} eff_sim_t;

float eff_model_expected_kml(float speed_kmh);
void eff_model_ideal_throttle(float speed_kmh, float *center, float *min_pct, float *max_pct);

void eff_tracker_init(eff_tracker_t *tracker);
void eff_tracker_reset_trip(eff_tracker_t *tracker);
void eff_tracker_update(eff_tracker_t *tracker,
                        float dt_sec,
                        float speed_obd_kmh,
                        float fuel_flow_l_s,
                        float kml_10s,
                        float throttle_pct,
                        bool throttle_valid,
                        bool obd_active);
void eff_tracker_get_snapshot(const eff_tracker_t *tracker, eff_snapshot_t *out_snap);

void eff_sim_init(eff_sim_t *sim);
void eff_sim_step(eff_sim_t *sim, float dt_sec, eff_snapshot_t *out_snap, float *out_sim_speed_kmh);

#ifdef __cplusplus
}
#endif

#endif /* EFFICIENCY_MODEL_H */

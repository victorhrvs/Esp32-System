#include "ui_status_bar.h"
#include "ui_fonts.h"
#include "ui_theme.h"
#include "ble_service.h"
#include "wifi_service.h"
#include "system_config_storage.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

int ui_status_bar_voltage_to_pct(float voltage_v)
{
    static const struct {
        float v;
        float pct;
    } k_lipo_curve[] = {
        { 3.30f,   0.0f },
        { 3.50f,   8.0f },
        { 3.60f,  15.0f },
        { 3.68f,  28.0f },
        { 3.75f,  50.0f },
        { 3.85f,  68.0f },
        { 3.95f,  82.0f },
        { 4.08f,  93.0f },
        { 4.20f, 100.0f },
    };
    const int n = (int)(sizeof(k_lipo_curve) / sizeof(k_lipo_curve[0]));
    if (voltage_v <= k_lipo_curve[0].v) {
        return 0;
    }
    if (voltage_v >= k_lipo_curve[n - 1].v) {
        return 100;
    }
    for (int i = 0; i < n - 1; i++) {
        float v0 = k_lipo_curve[i].v;
        float v1 = k_lipo_curve[i + 1].v;
        if (voltage_v <= v1) {
            float p0 = k_lipo_curve[i].pct;
            float p1 = k_lipo_curve[i + 1].pct;
            float pct = p0 + ((voltage_v - v0) / (v1 - v0)) * (p1 - p0);
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;
            return (int)(pct + 0.5f);
        }
    }
    return 100;
}

int32_t ui_status_bar_get_height(bool narrow)
{
    return narrow ? UI_STATUS_BAR_HEIGHT_V : UI_STATUS_BAR_HEIGHT_H;
}

#ifndef HOST_TESTING

#define SB_BG_COLOR       lv_color_hex(ui_theme_get_active()->bg_status_bar)
#define SB_DIV_COLOR      lv_color_hex(ui_theme_get_active()->status_divider)
#define SB_TEXT_PRIMARY   lv_color_hex(ui_theme_get_active()->text_primary)
#define SB_ICON_ACTIVE    lv_color_hex(ui_theme_get_active()->icon_color)
#define SB_ICON_MID       lv_color_hex(ui_theme_get_active()->text_secondary)
#define SB_ICON_INACTIVE  lv_color_make(74, 83, 99)    /* #4A5363 */
#define SB_BAT_OUTLINE    lv_color_make(154, 164, 181) /* #9AA4B5 */
#define SB_BAT_CHARGING   lv_color_make(0, 184, 101)   /* #00B865 */
#define SB_BAT_LOW        lv_color_make(229, 57, 53)   /* #E53935 */

static void set_label_dirty(lv_obj_t *lbl, const char *text)
{
    if (lbl == NULL || text == NULL) {
        return;
    }
    const char *cur = lv_label_get_text(lbl);
    if (cur == NULL || strcmp(cur, text) != 0) {
        lv_label_set_text(lbl, text);
    }
}

static void apply_icon_state(lv_obj_t *icon, bool active, bool hide_inactive)
{
    if (icon == NULL) {
        return;
    }
    if (!active && hide_inactive) {
        lv_obj_set_hidden(icon, true);
        return;
    }
    lv_obj_set_hidden(icon, false);
    lv_obj_set_style_text_color(icon, active ? SB_ICON_ACTIVE : SB_ICON_INACTIVE, 0);
    lv_obj_set_style_text_opa(icon, LV_OPA_COVER, 0);
}

void ui_status_bar_create(ui_status_bar_t *sb,
                          lv_obj_t *parent,
                          ui_status_bar_mode_t mode,
                          const char *title_text)
{
    if (sb == NULL || parent == NULL) {
        return;
    }
    memset(sb, 0, sizeof(*sb));
    sb->mode = mode;

    lv_display_t *disp = lv_display_get_default();
    int32_t dw = (disp != NULL) ? lv_display_get_horizontal_resolution(disp) : 320;
    if (dw <= 0) {
        dw = 320;
    }
    bool narrow = (dw < 240);
    sb->narrow = narrow;

    int32_t bh = ui_status_bar_get_height(narrow);
    lv_obj_t *bar = lv_obj_create(parent);
    lv_obj_set_size(bar, dw, bh);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(bar, SB_BG_COLOR, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(bar, SB_DIV_COLOR, 0);
    lv_obj_set_style_border_width(bar, 1, 0);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_radius(bar, 0, 0);
    lv_obj_set_style_pad_hor(bar, narrow ? 6 : 10, 0);
    lv_obj_set_style_pad_ver(bar, 0, 0);
    lv_obj_set_scrollable(bar, false);
    lv_obj_set_clickable(bar, false);
    sb->bar = bar;

    /* Lado esquerdo contextual */
    lv_obj_t *left = lv_obj_create(bar);
    lv_obj_set_size(left, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left, 0, 0);
    lv_obj_set_style_pad_all(left, 0, 0);
    lv_obj_set_style_pad_column(left, 6, 0);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(left, false);
    lv_obj_set_clickable(left, false);
    lv_obj_align(left, LV_ALIGN_LEFT_MID, 0, 0);

    if (mode == UI_STATUS_BAR_LAUNCHER_H) {
        lv_obj_t *clk = lv_label_create(left);
        lv_label_set_text(clk, "--:--");
        lv_obj_set_style_text_font(clk, &ui_font_12, 0);
        lv_obj_set_style_text_color(clk, SB_TEXT_PRIMARY, 0);
        sb->clock_lbl = clk;

        lv_obj_t *dt = lv_label_create(left);
        lv_label_set_text(dt, "-- --");
        lv_obj_set_style_text_font(dt, &ui_font_10, 0);
        lv_obj_set_style_text_color(dt, SB_ICON_MID, 0);
        sb->left_lbl = dt;
    } else if (mode == UI_STATUS_BAR_LAUNCHER_V) {
        lv_obj_t *dt = lv_label_create(left);
        lv_label_set_text(dt, "-- --");
        lv_obj_set_style_text_font(dt, &ui_font_10, 0);
        lv_obj_set_style_text_color(dt, SB_ICON_MID, 0);
        sb->left_lbl = dt;
    } else if (mode == UI_STATUS_BAR_CLOCK_ONLY) {
        lv_obj_t *clk = lv_label_create(left);
        lv_label_set_text(clk, "--:--");
        lv_obj_set_style_text_font(clk, &ui_font_10, 0);
        lv_obj_set_style_text_color(clk, SB_TEXT_PRIMARY, 0);
        sb->clock_lbl = clk;
    } else {
        lv_obj_t *title = lv_label_create(left);
        lv_label_set_text(title, (title_text != NULL) ? title_text : (narrow ? "Sys Info" : "System Info"));
        lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_max_width(title, narrow ? (dw - 102) : (dw - 140), 0);
        lv_obj_set_style_text_font(title, narrow ? &ui_font_10 : &ui_font_12, 0);
        lv_obj_set_style_text_color(title, SB_TEXT_PRIMARY, 0);
        sb->left_lbl = title;
    }

    /* Cluster direito unificado: GPS . SD . BT . Wi-Fi . Bateria (sem borda/pilula) */
    lv_obj_t *grp = lv_obj_create(bar);
    lv_obj_set_size(grp, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(grp, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grp, 0, 0);
    lv_obj_set_style_pad_all(grp, 0, 0);
    lv_obj_set_style_pad_column(grp, narrow ? 4 : 6, 0);
    lv_obj_set_flex_flow(grp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(grp, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(grp, false);
    lv_obj_set_clickable(grp, false);
    lv_obj_align(grp, LV_ALIGN_RIGHT_MID, 0, 0);

    const lv_font_t *icon_font = &ui_font_10;

    lv_obj_t *gps = lv_label_create(grp);
    lv_label_set_text(gps, LV_SYMBOL_GPS);
    lv_obj_set_style_text_font(gps, icon_font, 0);
    lv_obj_set_style_text_color(gps, SB_ICON_INACTIVE, 0);
    sb->gps_icon = gps;

    lv_obj_t *sd = lv_label_create(grp);
    lv_label_set_text(sd, LV_SYMBOL_SD_CARD);
    lv_obj_set_style_text_font(sd, icon_font, 0);
    lv_obj_set_style_text_color(sd, SB_ICON_INACTIVE, 0);
    sb->sd_icon = sd;

    lv_obj_t *bt = lv_label_create(grp);
    lv_label_set_text(bt, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_text_font(bt, icon_font, 0);
    lv_obj_set_style_text_color(bt, SB_ICON_INACTIVE, 0);
    sb->bt_icon = bt;

    lv_obj_t *wifi = lv_label_create(grp);
    lv_label_set_text(wifi, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(wifi, icon_font, 0);
    lv_obj_set_style_text_color(wifi, SB_ICON_INACTIVE, 0);
    sb->wifi_icon = wifi;

    /* Bateria sem borda/pilula externa */
    lv_obj_t *bat_grp = lv_obj_create(grp);
    lv_obj_set_size(bat_grp, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(bat_grp, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bat_grp, 0, 0);
    lv_obj_set_style_pad_all(bat_grp, 0, 0);
    lv_obj_set_style_pad_column(bat_grp, narrow ? 2 : 3, 0);
    lv_obj_set_flex_flow(bat_grp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bat_grp, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(bat_grp, false);
    lv_obj_set_clickable(bat_grp, false);
    sb->bat_grp = bat_grp;

    lv_obj_t *bat_glyph = lv_obj_create(bat_grp);
    lv_obj_set_size(bat_glyph, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(bat_glyph, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bat_glyph, 0, 0);
    lv_obj_set_style_pad_all(bat_glyph, 0, 0);
    lv_obj_set_style_pad_column(bat_glyph, 1, 0);
    lv_obj_set_flex_flow(bat_glyph, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bat_glyph, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(bat_glyph, false);
    lv_obj_set_clickable(bat_glyph, false);

    lv_obj_t *bat_outline = lv_obj_create(bat_glyph);
    lv_obj_set_size(bat_outline, narrow ? 13 : 14, 8);
    lv_obj_set_style_bg_opa(bat_outline, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(bat_outline, SB_BAT_OUTLINE, 0);
    lv_obj_set_style_border_width(bat_outline, 1, 0);
    lv_obj_set_style_radius(bat_outline, 2, 0);
    lv_obj_set_style_pad_all(bat_outline, 1, 0);
    lv_obj_set_scrollable(bat_outline, false);
    lv_obj_set_clickable(bat_outline, false);
    sb->bat_outline = bat_outline;

    lv_obj_t *bat_fill = lv_obj_create(bat_outline);
    lv_obj_set_size(bat_fill, narrow ? 7 : 8, 4);
    lv_obj_align(bat_fill, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_bg_color(bat_fill, SB_ICON_ACTIVE, 0);
    lv_obj_set_style_bg_opa(bat_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bat_fill, 0, 0);
    lv_obj_set_style_radius(bat_fill, 1, 0);
    lv_obj_set_scrollable(bat_fill, false);
    lv_obj_set_clickable(bat_fill, false);
    sb->bat_fill = bat_fill;

    lv_obj_t *bat_cap = lv_obj_create(bat_glyph);
    lv_obj_set_size(bat_cap, 2, 4);
    lv_obj_set_style_bg_color(bat_cap, SB_BAT_OUTLINE, 0);
    lv_obj_set_style_bg_opa(bat_cap, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bat_cap, 0, 0);
    lv_obj_set_style_radius(bat_cap, 1, 0);
    lv_obj_set_scrollable(bat_cap, false);
    lv_obj_set_clickable(bat_cap, false);
    sb->bat_cap = bat_cap;

    lv_obj_t *bat_lbl = lv_label_create(bat_grp);
    lv_label_set_text(bat_lbl, "--%");
    lv_obj_set_style_text_font(bat_lbl, &ui_font_10, 0);
    lv_obj_set_style_text_color(bat_lbl, SB_ICON_ACTIVE, 0);
    sb->bat_lbl = bat_lbl;

    ui_status_bar_update(sb, NULL);
}

void ui_status_bar_update(ui_status_bar_t *sb, const system_hal_info_t *info_opt)
{
    if (sb == NULL || sb->bar == NULL) {
        return;
    }

    if (sb->mode == UI_STATUS_BAR_LAUNCHER_H ||
        sb->mode == UI_STATUS_BAR_LAUNCHER_V ||
        sb->mode == UI_STATUS_BAR_CLOCK_ONLY) {
        static const char *k_wdays[7] = { "DOM", "SEG", "TER", "QUA", "QUI", "SEX", "SÁB" };
        time_t now = time(NULL);
        struct tm *lt = localtime(&now);
        char clk_buf[16];
        char date_buf[16];
        if (lt != NULL) {
            snprintf(clk_buf, sizeof(clk_buf), "%02d:%02d", lt->tm_hour, lt->tm_min);
            int wd = (lt->tm_wday >= 0 && lt->tm_wday < 7) ? lt->tm_wday : 0;
            snprintf(date_buf, sizeof(date_buf), "%s %02d", k_wdays[wd], lt->tm_mday);
        } else {
            snprintf(clk_buf, sizeof(clk_buf), "--:--");
            snprintf(date_buf, sizeof(date_buf), "-- --");
        }
        set_label_dirty(sb->clock_lbl, clk_buf);
        set_label_dirty(sb->left_lbl, date_buf);
    }

    system_hal_info_t local_info;
    const system_hal_info_t *info = info_opt;
    if (info == NULL) {
        if (system_hal_get_info(&local_info)) {
            info = &local_info;
        }
    }

    bool hide_inactive = system_config_load_status_hide_inactive(false);
    bool show_bat_pct = system_config_load_status_bat_pct(true);

    phone_gps_status_t gst = phone_sync_get_gps_status_now();
    sb->rendered_gps_state = gst;
    if (sb->gps_icon != NULL) {
        if (gst == PHONE_GPS_DISCONNECTED && hide_inactive) {
            lv_obj_set_hidden(sb->gps_icon, true);
        } else {
            lv_obj_set_hidden(sb->gps_icon, false);
            lv_color_t gcol = SB_ICON_INACTIVE;
            if (gst == PHONE_GPS_VALID) {
                gcol = SB_ICON_ACTIVE;
            } else if (gst == PHONE_GPS_CONNECTED_NO_FIX) {
                gcol = SB_ICON_MID;
            }
            lv_obj_set_style_text_color(sb->gps_icon, gcol, 0);
            lv_obj_set_style_text_opa(sb->gps_icon, LV_OPA_COVER, 0);
        }
    }

    bool sd_on = (info != NULL && info->sd_mounted);
    apply_icon_state(sb->sd_icon, sd_on, hide_inactive);
    apply_icon_state(sb->bt_icon, ble_service_is_active(), hide_inactive);
    apply_icon_state(sb->wifi_icon, wifi_service_is_active(), hide_inactive);

    bool has_bat = (info != NULL && info->has_battery);
    if (sb->bat_grp != NULL) {
        lv_obj_set_hidden(sb->bat_grp, !has_bat);
        if (has_bat) {
            int bat_pct = ui_status_bar_voltage_to_pct(info->battery_voltage_v);
            int32_t max_w = sb->narrow ? 9 : 10;
            int32_t fill_w = (bat_pct * max_w) / 100;
            if (fill_w < 1) {
                fill_w = 1;
            }
            if (fill_w > max_w) {
                fill_w = max_w;
            }
            bool is_low_bat = !info->battery_charging &&
                              (bat_pct <= 20 || (info->battery_voltage_v >= 2.0f &&
                                                 info->battery_voltage_v <= 3.45f));
            if (sb->bat_fill != NULL) {
                lv_obj_set_width(sb->bat_fill, fill_w);
                lv_color_t fcol = SB_ICON_ACTIVE;
                if (info->battery_charging) {
                    fcol = SB_BAT_CHARGING;
                } else if (is_low_bat) {
                    fcol = SB_BAT_LOW;
                }
                lv_obj_set_style_bg_color(sb->bat_fill, fcol, 0);
            }
            if (sb->bat_lbl != NULL) {
                lv_obj_set_hidden(sb->bat_lbl, !show_bat_pct);
                if (show_bat_pct) {
                    char bat_buf[12];
                    snprintf(bat_buf, sizeof(bat_buf), "%d%%", bat_pct);
                    lv_obj_set_style_text_color(sb->bat_lbl,
                                                is_low_bat ? SB_BAT_LOW : SB_TEXT_PRIMARY,
                                                0);
                    set_label_dirty(sb->bat_lbl, bat_buf);
                }
            }
        }
    }
}

phone_gps_status_t ui_status_bar_get_rendered_gps_state(const ui_status_bar_t *sb)
{
    if (sb == NULL) {
        return PHONE_GPS_DISCONNECTED;
    }
    return sb->rendered_gps_state;
}

#else
void ui_status_bar_create(ui_status_bar_t *sb,
                          lv_obj_t *parent,
                          ui_status_bar_mode_t mode,
                          const char *title_text)
{
    (void)parent; (void)mode; (void)title_text;
    if (sb != NULL) {
        memset(sb, 0, sizeof(*sb));
    }
}

void ui_status_bar_update(ui_status_bar_t *sb, const system_hal_info_t *info_opt)
{
    (void)sb; (void)info_opt;
}

phone_gps_status_t ui_status_bar_get_rendered_gps_state(const ui_status_bar_t *sb)
{
    (void)sb;
    return PHONE_GPS_DISCONNECTED;
}
#endif

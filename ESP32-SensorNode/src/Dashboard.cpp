
#include "Dashboard.h"
#include <math.h>

// ================= CONFIGURATION =================

#define SCREEN_WIDTH       320
#define SCREEN_HEIGHT      240

#define TANK_INNER_WIDTH   82
#define TANK_INNER_HEIGHT  142

#define WARNING_PERCENT    70
#define DANGER_PERCENT     90

// ================= COLORS =================

#define COLOR_BG          0x081522
#define COLOR_PANEL       0x142638
#define COLOR_TANK        0x0B1B2A

#define COLOR_WATER       0x13A8D2
#define COLOR_SURFACE     0xA1F1FF

#define COLOR_GREEN       0x26C281
#define COLOR_ORANGE      0xF3A83B
#define COLOR_RED         0xF04F59

#define COLOR_WHITE       0xFFFFFF
#define COLOR_GRAY        0xA5B5C4

// ================= OBJECTS =================

// Tank
static lv_obj_t *tank_frame;
static lv_obj_t *tank_inner;
static lv_obj_t *tank_water;
static lv_obj_t *tank_surface;
static lv_obj_t *tank_shimmer;
static void start_surface_animation();
static void animate_water_level(int32_t target_height);

// Labels
static lv_obj_t *level_label;
static lv_obj_t *percent_label;
static lv_obj_t *status_label;
static lv_obj_t *distance_label;
static lv_obj_t *height_label;


// ================= HELPER =================

static lv_obj_t *create_label(
    lv_obj_t *parent,
    const char *text,
    int x,
    int y,
    uint32_t color
) {
    lv_obj_t *label = lv_label_create(parent);

    lv_label_set_text(label, text);

    lv_obj_set_style_text_color(
        label,
        lv_color_hex(color),
        0
    );

    lv_obj_set_style_text_font(
        label,
        &lv_font_montserrat_14,
        0
    );

    lv_obj_set_pos(label, x, y);

    return label;
}

// ================= CREATE HEADER =================

static void create_header(lv_obj_t *screen)
{
    create_label(
        screen,
        "FLOOD MONITORING",
        8,
        7,
        COLOR_WHITE
    );

    lv_obj_t *subtitle = create_label(
        screen,
        "LIVE TANK LEVEL",
        195,
        8,
        COLOR_GRAY
    );
}

// ================= CREATE TANK =================

static void create_tank(lv_obj_t *screen)
{
    // Tank title
    create_label(
        screen,
        "WATER TANK",
        43,
        34,
        COLOR_WHITE
    );

    // Outer tank frame
    tank_frame = lv_obj_create(screen);

    lv_obj_set_size(
        tank_frame,
        100,
        158
    );

    lv_obj_set_pos(
        tank_frame,
        15,
        54
    );

    lv_obj_set_style_bg_opa(
        tank_frame,
        LV_OPA_TRANSP,
        0
    );

    lv_obj_set_style_border_color(
        tank_frame,
        lv_color_hex(COLOR_GRAY),
        0
    );

    lv_obj_set_style_border_width(
        tank_frame,
        3,
        0
    );

    lv_obj_set_style_radius(
        tank_frame,
        8,
        0
    );

    lv_obj_set_style_pad_all(
        tank_frame,
        0,
        0
    );

    lv_obj_remove_flag(
        tank_frame,
        LV_OBJ_FLAG_SCROLLABLE
    );

    // Inner tank
    tank_inner = lv_obj_create(tank_frame);

    lv_obj_set_size(
        tank_inner,
        TANK_INNER_WIDTH,
        TANK_INNER_HEIGHT
    );

    lv_obj_align(
        tank_inner,
        LV_ALIGN_CENTER,
        0,
        0
    );

    lv_obj_set_style_bg_color(
        tank_inner,
        lv_color_hex(COLOR_TANK),
        0
    );

    lv_obj_set_style_bg_opa(
        tank_inner,
        LV_OPA_COVER,
        0
    );

    lv_obj_set_style_border_width(
        tank_inner,
        0,
        0
    );

    lv_obj_set_style_radius(
        tank_inner,
        4,
        0
    );

    lv_obj_set_style_pad_all(
        tank_inner,
        0,
        0
    );

    // Clip water inside tank
    lv_obj_set_style_clip_corner(
        tank_inner,
        true,
        0
    );

    lv_obj_remove_flag(
        tank_inner,
        LV_OBJ_FLAG_SCROLLABLE
    );

    // Water fill
    tank_water = lv_obj_create(tank_inner);

    lv_obj_set_width(
        tank_water,
        TANK_INNER_WIDTH
    );

    lv_obj_set_height(
        tank_water,
        71
    );

    lv_obj_align(
        tank_water,
        LV_ALIGN_BOTTOM_MID,
        0,
        0
    );

    lv_obj_set_style_bg_color(
        tank_water,
        lv_color_hex(COLOR_WATER),
        0
    );

    lv_obj_set_style_bg_opa(
        tank_water,
        LV_OPA_COVER,
        0
    );

    lv_obj_set_style_border_width(
        tank_water,
        0,
        0
    );

    lv_obj_set_style_radius(
        tank_water,
        4,
        0
    );

    lv_obj_set_style_pad_all(
        tank_water,
        0,
        0
    );

    lv_obj_remove_flag(
        tank_water,
        LV_OBJ_FLAG_SCROLLABLE
    );

    // Water surface
    tank_surface = lv_obj_create(tank_water);

    lv_obj_set_size(
        tank_surface,
        TANK_INNER_WIDTH,
        3
    );

    lv_obj_set_pos(
        tank_surface,
        0,
        0
    );

    lv_obj_set_style_bg_color(
        tank_surface,
        lv_color_hex(COLOR_SURFACE),
        0
    );

    lv_obj_set_style_bg_opa(
        tank_surface,
        LV_OPA_COVER,
        0
    );

    lv_obj_set_style_border_width(
        tank_surface,
        0,
        0
    );

    lv_obj_set_style_radius(
        tank_surface,
        LV_RADIUS_CIRCLE,
        0
    );

    lv_obj_remove_flag(
        tank_surface,
        LV_OBJ_FLAG_SCROLLABLE
    );


    // Moving highlight
    tank_shimmer = lv_obj_create(tank_water);

    lv_obj_set_size(
        tank_shimmer,
        28,
        3
    );

    lv_obj_set_pos(
        tank_shimmer,
        0,
        0
    );

    lv_obj_set_style_bg_color(
        tank_shimmer,
        lv_color_hex(0xFFFFFF),
        0
    );

    lv_obj_set_style_bg_opa(
        tank_shimmer,
        LV_OPA_60,
        0
    );

    lv_obj_set_style_border_width(
        tank_shimmer,
        0,
        0
    );

    lv_obj_set_style_radius(
        tank_shimmer,
        LV_RADIUS_CIRCLE,
        0
    );

    lv_obj_remove_flag(
        tank_shimmer,
        LV_OBJ_FLAG_SCROLLABLE
    );
    start_surface_animation();
}

// ================= CREATE INFORMATION PANEL =================

static void create_info_panel(lv_obj_t *screen)
{
    lv_obj_t *panel = lv_obj_create(screen);

    lv_obj_set_size(
        panel,
        181,
        158
    );

    lv_obj_set_pos(
        panel,
        128,
        54
    );

    lv_obj_set_style_bg_color(
        panel,
        lv_color_hex(COLOR_PANEL),
        0
    );

    lv_obj_set_style_bg_opa(
        panel,
        LV_OPA_COVER,
        0
    );

    lv_obj_set_style_border_width(
        panel,
        0,
        0
    );

    lv_obj_set_style_radius(
        panel,
        10,
        0
    );

    lv_obj_set_style_pad_all(
        panel,
        8,
        0
    );

    lv_obj_remove_flag(
        panel,
        LV_OBJ_FLAG_SCROLLABLE
    );

    // Water level title
    create_label(
        panel,
        "WATER LEVEL",
        3,
        3,
        COLOR_GRAY
    );

    // Water level value
    level_label = create_label(
        panel,
        "50.0 cm",
        3,
        23,
        COLOR_WHITE
    );

    // Percentage
    percent_label = create_label(
        panel,
        "50% FULL",
        3,
        45,
        COLOR_WATER
    );

    // Status
    status_label = lv_label_create(panel);

    lv_label_set_text(
        status_label,
        "NORMAL"
    );

    lv_obj_set_pos(
        status_label,
        3,
        70
    );

    lv_obj_set_style_text_color(
        status_label,
        lv_color_hex(COLOR_WHITE),
        0
    );

    lv_obj_set_style_bg_color(
        status_label,
        lv_color_hex(COLOR_GREEN),
        0
    );

    lv_obj_set_style_bg_opa(
        status_label,
        LV_OPA_COVER,
        0
    );

    lv_obj_set_style_radius(
        status_label,
        5,
        0
    );

    lv_obj_set_style_pad_hor(
        status_label,
        7,
        0
    );

    lv_obj_set_style_pad_ver(
        status_label,
        3,
        0
    );

    lv_obj_set_style_text_font(
        status_label,
        &lv_font_montserrat_14,
        0
    );

    // Divider
    lv_obj_t *divider = lv_obj_create(panel);

    lv_obj_set_size(
        divider,
        158,
        1
    );

    lv_obj_set_pos(
        divider,
        3,
        103
    );

    lv_obj_set_style_bg_color(
        divider,
        lv_color_hex(0x526577),
        0
    );

    lv_obj_set_style_bg_opa(
        divider,
        LV_OPA_COVER,
        0
    );

    lv_obj_set_style_border_width(
        divider,
        0,
        0
    );

    // Sensor distance
    create_label(
        panel,
        "SENSOR DISTANCE",
        3,
        109,
        COLOR_GRAY
    );

    distance_label = create_label(
        panel,
        "50.0 cm",
        3,
        130,
        COLOR_WHITE
    );
}

// ================= CREATE DASHBOARD =================

void create_dashboard()
{
    lv_obj_t *screen = lv_screen_active();

    lv_obj_set_style_bg_color(
        screen,
        lv_color_hex(COLOR_BG),
        0
    );

    lv_obj_set_style_bg_opa(
        screen,
        LV_OPA_COVER,
        0
    );

    lv_obj_remove_flag(
        screen,
        LV_OBJ_FLAG_SCROLLABLE
    );

    create_header(screen);

    create_tank(screen);

    create_info_panel(screen);


}
// ================= FORMAT FLOAT TO LABEL =================

static void set_cm_label(lv_obj_t *label, float value)
{
    if (label == nullptr || !isfinite(value)) {
        return;
    }

    // Convert float to integer with 1 decimal digit
    int32_t value_x10 = (int32_t)lroundf(value * 10.0f);

    bool negative = value_x10 < 0;

    uint32_t magnitude = (uint32_t)(
        negative ? -(int64_t)value_x10 : value_x10
    );

    uint32_t integer_part = magnitude / 10;
    uint32_t decimal_part = magnitude % 10;

    lv_label_set_text_fmt(
        label,
        "%s%lu.%lu cm",
        negative ? "-" : "",
        (unsigned long)integer_part,
        (unsigned long)decimal_part
    );
}

// ================= UPDATE TANK =================

void dashboard_update_tank(
    float water_level_cm,
    float tank_height_cm,
    float sensor_distance_cm
)
{
    if (tank_water == nullptr ||
        level_label == nullptr ||
        !isfinite(water_level_cm) ||
        !isfinite(tank_height_cm) ||
        !isfinite(sensor_distance_cm) ||
        tank_height_cm <= 0.0f) {
        return;
    }

    // Clamp water level
    if (water_level_cm < 0.0f) {
        water_level_cm = 0.0f;
    }

    if (water_level_cm > tank_height_cm) {
        water_level_cm = tank_height_cm;
    }

    // Calculate percentage
    float percentage =
        water_level_cm * 100.0f / tank_height_cm;

    if(percentage > 100.0f)
    {
        percentage = 100.0f;
    }
    if(percentage < 0.0f)
    {
        percentage = 0.0f;
    }

    int percent = (int)(percentage + 0.5f);

    // Calculate water fill height
    int height = (int)(
        TANK_INNER_HEIGHT * percentage / 100.0f
        + 0.5f
    );

    // Set water height
    animate_water_level(height);

    // Update measurement labels
    set_cm_label(level_label, water_level_cm);

    lv_label_set_text_fmt(
        percent_label,
        "%d%% FULL",
        percent
    );

    set_cm_label(distance_label, sensor_distance_cm);

    // Determine status
    uint32_t status_color;
    uint32_t water_color;

    const char *status_text;

    if (percent >= DANGER_PERCENT) {

        status_text = "DANGER";
        status_color = COLOR_RED;
        water_color = COLOR_RED;

    } else if (percent >= WARNING_PERCENT) {

        status_text = "WARNING";
        status_color = COLOR_ORANGE;
        water_color = COLOR_ORANGE;

    } else {

        status_text = "NORMAL";
        status_color = COLOR_GREEN;
        water_color = COLOR_WATER;
    }

    // Update status
    lv_label_set_text(
        status_label,
        status_text
    );

    lv_obj_set_style_bg_color(
        status_label,
        lv_color_hex(status_color),
        0
    );

    // Update water color
    lv_obj_set_style_bg_color(
        tank_water,
        lv_color_hex(water_color),
        0
    );
}

// ================= WATER HEIGHT ANIMATION =================

static void water_height_anim_cb(
    void *var,
    int32_t height
) {
    lv_obj_t *water = (lv_obj_t *)var;

    if (water == nullptr) {
        return;
    }

    if (height < 0) {
        height = 0;
    }

    lv_obj_set_height(
        water,
        height
    );

    // Keep water attached to tank bottom
    lv_obj_align(
        water,
        LV_ALIGN_BOTTOM_MID,
        0,
        0
    );
}
// ================= ANIMATE WATER LEVEL =================

static void animate_water_level(int32_t target_height)
{
    if (tank_water == nullptr) {
        return;
    }

    // Stop previous animation if a new sensor value arrives
    lv_anim_delete(
        tank_water,
        water_height_anim_cb
    );

    // Get current height
    int32_t current_height = lv_obj_get_height(
        tank_water
    );

    // No animation needed
    if (current_height == target_height) {
        return;
    }

    lv_anim_t anim;

    lv_anim_init(&anim);

    // Target object
    lv_anim_set_var(
        &anim,
        tank_water
    );

    // Callback
    lv_anim_set_exec_cb(
        &anim,
        water_height_anim_cb
    );

    // Current level -> Target level
    lv_anim_set_values(
        &anim,
        current_height,
        target_height
    );

    // Animation duration
    lv_anim_set_duration(
        &anim,
        800
    );

    // Smooth movement
    lv_anim_set_path_cb(
        &anim,
        lv_anim_path_ease_in_out
    );

    lv_anim_start(&anim);
}

// ================= SURFACE SHIMMER ANIMATION =================

static void start_surface_animation()
{
    if (tank_shimmer == nullptr) {
        return;
    }

    lv_anim_t anim;

    lv_anim_init(&anim);

    lv_anim_set_var(
        &anim,
        tank_shimmer
    );

    lv_anim_set_exec_cb(
        &anim,
        (lv_anim_exec_xcb_t)lv_obj_set_x
    );

    lv_anim_set_values(
        &anim,
        0,
        TANK_INNER_WIDTH - 28
    );

    lv_anim_set_duration(
        &anim,
        1500
    );

    lv_anim_set_reverse_duration(
        &anim,
        1500
    );

    lv_anim_set_repeat_count(
        &anim,
        LV_ANIM_REPEAT_INFINITE
    );

    lv_anim_set_path_cb(
        &anim,
        lv_anim_path_ease_in_out
    );

    lv_anim_start(&anim);
}

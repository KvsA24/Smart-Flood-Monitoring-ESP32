#ifndef DASHBOARD_H
#define DASHBOARD_H

#include <lvgl.h>
#include "global.h"

void create_dashboard();

void dashboard_update_tank(
    float water_level_cm,
    float tank_height_cm,
    float sensor_distance_cm
);

#endif
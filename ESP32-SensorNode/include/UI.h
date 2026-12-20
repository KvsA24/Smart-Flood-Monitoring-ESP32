#ifndef UI_H
#define UI_H

void ui_init();

void ui_update_tank(
    float water_level_cm,
    float tank_height_cm,
    float sensor_distance_cm
);

#endif
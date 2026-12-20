#include "UI.h"
#include "Dashboard.h"

void ui_init()
{
    create_dashboard();
}

void ui_update_tank(
    float water_level_cm,
    float tank_height_cm,
    float sensor_distance_cm
)
{
    dashboard_update_tank(
        water_level_cm,
        tank_height_cm,
        sensor_distance_cm
    );
}
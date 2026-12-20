#ifndef GLOBAL_H
#define GLOBAL_H

#include "lvgl.h"
#include <math.h>
#include <Arduino.h>

#define UART_BAUDRATE 115200
#define UART_VERSION 1

struct WaterData {
    float water_level_cm;
    float tank_height_cm;
    float sensor_distance_cm;

    bool valid;
};

extern QueueHandle_t pumpWaterQueue;
extern QueueHandle_t pumpCommandQueue;
extern QueueHandle_t pumpStatusQueue;

#endif
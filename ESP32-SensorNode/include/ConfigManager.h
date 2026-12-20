#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "TankConfig.h"

bool load_tank_config(TankConfig &config);
bool save_tank_config(float new_height);
bool update_tank_config(float new_height, QueueHandle_t configQueue);

#endif
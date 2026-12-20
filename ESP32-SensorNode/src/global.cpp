#include "global.h"
#include <stdlib.h>

QueueHandle_t pumpWaterQueue = nullptr;
QueueHandle_t pumpCommandQueue = nullptr;
QueueHandle_t pumpStatusQueue = nullptr;
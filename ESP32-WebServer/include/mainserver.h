#ifndef MAIN_SERVER_H
#define MAIN_SERVER_H

#include "global.h"
#include "WiFiManager.h"

void webserver_init();

void webserver_task(void *pvParameters);

#endif
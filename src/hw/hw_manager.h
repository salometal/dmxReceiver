// hw_manager.h
#ifndef HW_MANAGER_H
#define HW_MANAGER_H

#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include "config.h"

void hw_identify();
void hw_boot();
void hw_init();
void hw_loop();

#endif
#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <esp_dmx.h>
#include <LittleFS.h>

// --- PIN HARDWARE FISSI ---
#define DMX_TX_PIN 17 
#define DMX_RX_PIN 16
#define LED_PIN 4
#define BTN_PIN 25

// --- COSTANTI ---
#define DMX_CHANNELS DMX_PACKET_SIZE
#define ARTNET_PORT 6454

// --- STRUTTURA DATI ---
struct Config {
    // 1. Tipi a 32-bit
    uint32_t refreshRate;   // 4 byte

    // 2. Tipi a 16-bit
    uint16_t universe;      // 2 byte

    // 3. Tipi a 8-bit e Array di byte
    uint8_t ip[4];
    uint8_t gateway[4];
    uint8_t subnet[4];
    uint8_t use_dhcp;

    // 4. Stringhe fisse — sempre in fondo
    char ssid[32];
    char pass[32];
    char hostname[32];

    // 5. Setup
    uint8_t ledMode = 0; // 0=Always On, 1=Always Off, 2=Pulse
};

// --- VARIABILI GLOBALI ---
extern Config settings;
extern uint8_t *main_dmx_buffer;
extern volatile SemaphoreHandle_t dmx_mutex;
extern bool dmxDriverInstalled;
extern dmx_port_t dmxPort;
extern bool artnetConfirmed;
extern uint32_t lastPacketTime;
extern TaskHandle_t dmxTaskHandle;
extern TaskHandle_t netTaskHandle;

#endif
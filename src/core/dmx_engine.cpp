#include "dmx_engine.h" 
#include <esp_dmx.h>
#include <esp_task_wdt.h>

// Riferimenti globali
extern dmx_port_t dmxPort; 
extern bool dmxDriverInstalled;
extern volatile SemaphoreHandle_t dmx_mutex;
extern uint8_t *main_dmx_buffer;
extern TaskHandle_t dmxTaskHandle;

void dmxTask(void *pvParameters) {
    while (!dmxDriverInstalled || dmx_mutex == NULL || main_dmx_buffer == NULL) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    Serial.println("[DMX] Task operativo su Core 0.");
    
    uint8_t local_buffer[DMX_PACKET_SIZE]; 
    memset(local_buffer, 0, DMX_PACKET_SIZE);
    
    uint32_t lastHeartbeat = 0;
    TickType_t xLastWakeTime = xTaskGetTickCount();

    while (true) {
        esp_task_wdt_reset();

        // Heartbeat
        if (millis() - lastHeartbeat > 5000) {
            Serial.println("[CORE 0] DMX Task vivo");
            lastHeartbeat = millis();
        }

        // Shadow Copy dal buffer principale
        if (xSemaphoreTake(dmx_mutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            memcpy(local_buffer, main_dmx_buffer, DMX_PACKET_SIZE);
            xSemaphoreGive(dmx_mutex); 
        }
        
        // Invio fisico DMX
        dmx_write(dmxPort, local_buffer, DMX_PACKET_SIZE);
        dmx_send(dmxPort);
        dmx_wait_sent(dmxPort, pdMS_TO_TICKS(30));

        // Timing basato sul Refresh Rate
        uint32_t currentHz = (settings.refreshRate > 0) ? settings.refreshRate : 30;
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(1000 / currentHz));
    }
}
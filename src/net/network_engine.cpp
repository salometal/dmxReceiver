#include <ESPAsyncWebServer.h>
#include <WiFiUdp.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include "network_engine.h"
#include "core/artnet_engine.h"
#include "update_engine.h"
#include "../hw/hw_manager.h"
#include "../config.h"
#include "sse_engine.h"

// Riferimenti esterni
extern AsyncWebServer server;
extern WiFiUDP udp;
extern bool udpActive;
extern uint8_t packetBuffer[600];
extern String wifiScanResults;
extern bool artnetConfirmed;

// --- FUNZIONE SALVATAGGIO ---
void saveConfiguration() {
    File file = LittleFS.open("/config.bin", "w");
    if (file) {
        file.write((const uint8_t*)&settings, sizeof(Config));
        file.close();
        Serial.println("[FS] Configurazione salvata.");
    } else {
        Serial.println("[FS] Errore scrittura config!");
    }
}

// --- CONFIGURAZIONE WEB SERVER ---
void setupWebServer() {

    server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
        if (LittleFS.exists("/index.html")) {
            request->send(LittleFS, "/index.html", "text/html");
        } else {
            request->send(404, "text/plain", "index.html mancante");
        }
    });

    server.on("/wifi_list", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "text/plain", wifiScanResults);
    });

#include "../core/device_state.h"

server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request){
    String currentSSID = (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : "DISCONNECTED";
    String currentIP   = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : WiFi.softAPIP().toString();

    StaticJsonDocument<512> doc;
    doc["ssid"]     = currentSSID;
    doc["ip"]       = currentIP;
    doc["universe"] = settings.universe;
    doc["refresh"]  = settings.refreshRate;
    doc["hostname"] = settings.hostname;
    doc["artnet"]   = artnetConfirmed;
    doc["uptime"]   = (uint32_t)(millis() / 1000);
    doc["running"]  = artnetConfirmed;
    doc["state"]    = getDeviceState();
    doc["type"]     = "receiver";

    size_t fsTotal = LittleFS.totalBytes();
    size_t fsUsed  = LittleFS.usedBytes();
    doc["fs"] = (fsTotal > 0) ? (int)((fsUsed * 100) / fsTotal) : 0;

    String out;
    serializeJson(doc, out);
    request->send(200, "application/json", out);
});

    server.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(404, "text/plain", "");
    });

    server.on("/connect", HTTP_GET, [](AsyncWebServerRequest *request){
        if (request->hasParam("s")) strncpy(settings.ssid,     request->getParam("s")->value().c_str(), 31);
        if (request->hasParam("p")) strncpy(settings.pass,     request->getParam("p")->value().c_str(), 31);
        if (request->hasParam("h")) strncpy(settings.hostname, request->getParam("h")->value().c_str(), 31);

        settings.use_dhcp = request->hasParam("dhcp");

        auto parseAndSet = [&](const char* pName, uint8_t* target) {
            if (request->hasParam(pName)) {
                IPAddress ip;
                if (ip.fromString(request->getParam(pName)->value())) {
                    for(int i=0; i<4; i++) target[i] = ip[i];
                }
            }
        };

        if (!settings.use_dhcp) {
            parseAndSet("ip", settings.ip);
            parseAndSet("gw", settings.gateway);
            parseAndSet("sn", settings.subnet);
        }

        request->send(200, "text/plain", "Parametri salvati. Riavvio in corso...");
        saveConfiguration();
        delay(2000);
        ESP.restart();
    });

    server.on("/set-hostname", HTTP_GET, [](AsyncWebServerRequest *request){
        if (request->hasParam("h")) {
            strlcpy(settings.hostname, request->getParam("h")->value().c_str(), sizeof(settings.hostname));
            saveConfiguration();
            AsyncWebServerResponse *response = request->beginResponse(200, "text/plain", "Hostname salvato. Riavvio...");
            response->addHeader("Connection", "close");
            request->send(response);
            uint32_t wait = millis();
            while(millis() - wait < 1000) yield();
            ESP.restart();
        } else {
            request->send(400, "text/plain", "Parametro mancante");
        }
    });

    // --- GET SETUP ---
    server.on("/get_setup", HTTP_GET, [](AsyncWebServerRequest *request){
        String s = String(settings.universe);
        s += "|" + String(settings.refreshRate);
        s += "|" + String(settings.ledMode);
        request->send(200, "text/plain", s);
    });

    // --- SAVE SETUP ---
    server.on("/save_setup", HTTP_GET, [](AsyncWebServerRequest *request){
        if (request->hasParam("universe"))   settings.universe    = request->getParam("universe")->value().toInt();
        if (request->hasParam("refresh"))    settings.refreshRate = request->getParam("refresh")->value().toInt();
        if (request->hasParam("ledmode"))    settings.ledMode     = request->getParam("ledmode")->value().toInt();
        saveConfiguration();
        request->send(200, "text/plain", "OK");
    });

    server.on("/identify", HTTP_GET, [](AsyncWebServerRequest *request){
        hw_identify();
        request->send(200, "text/plain", "OK");
    });

    server.on("/update", HTTP_GET, [](AsyncWebServerRequest *request){
        if (LittleFS.exists("/update.html")) {
            request->send(LittleFS, "/update.html", "text/html");
        } else {
            request->send(404, "text/plain", "update.html mancante");
        }
    });

    server.on("/factoryreset", HTTP_GET, [](AsyncWebServerRequest *request){
        memset(settings.ssid,    0, sizeof(settings.ssid));
        memset(settings.pass,    0, sizeof(settings.pass));
        memset(settings.ip,      0, sizeof(settings.ip));
        memset(settings.gateway, 0, sizeof(settings.gateway));
        memset(settings.subnet,  0, sizeof(settings.subnet));
        saveConfiguration();
        request->send(200, "text/plain", "Reset effettuato. Riavvio...");
        esp_task_wdt_reset();
        delay(1500);
        ESP.restart();
    });
server.on("/download-config", HTTP_GET, [](AsyncWebServerRequest *request){
    if (LittleFS.exists("/config.bin")) {
        request->send(LittleFS, "/config.bin", "application/octet-stream");
    } else {
        request->send(404, "text/plain", "File config.bin non trovato.");
    }
});
    setupUpdateEndpoints(server);
    server.serveStatic("/", LittleFS, "/");
    setupSSE(server);
    server.begin();
}

// --- TASK PRINCIPALE NETWORK ---
void networkTask(void *pvParameters) {
    esp_task_wdt_add(NULL);

    while (true) {
        esp_task_wdt_reset();

        if (main_dmx_buffer == NULL || dmx_mutex == NULL || !dmxDriverInstalled) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        // Apri socket se non attivo
        if (!udpActive) {
            udp.stop();
            vTaskDelay(pdMS_TO_TICKS(50));
            if (udp.begin(6454)) {
                udpActive = true;
                Serial.println("[NET] Socket Art-Net aperto.");
            } else {
                Serial.println("[NET] Errore apertura socket!");
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
        }

        int packetSize = udp.parsePacket();
        if (packetSize >= 18) {
            if (xSemaphoreTake(dmx_mutex, pdMS_TO_TICKS(5)) == pdTRUE) {
                readArtDmx(main_dmx_buffer);
                xSemaphoreGive(dmx_mutex);
            }
        } else if (udp.available() > 0) {
            udp.flush();
        }

        // Timeout segnale perso
        if (artnetConfirmed && lastPacketTime > 0) {
            if (millis() - lastPacketTime > 5000) {
                artnetConfirmed = false;
                Serial.println("[ARTNET] Segnale perso.");
            }
        }

        vTaskDelay(pdMS_TO_TICKS(2));
    }
}
#include "update_engine.h"
#include <LittleFS.h>
#include <Update.h>
#define DEST_FS_USES_LITTLEFS
#include <ESP32-targz.h>
#include <vector>
#include <esp_task_wdt.h>
#include "../config.h"
#include "network_engine.h"

// --------------------------------------------------------------------------
// UTILITY: Serializza config in JSON string
// --------------------------------------------------------------------------
static String configToJson() {
    String j = "{";
    j += "\"ssid\":\""     + String(settings.ssid)     + "\",";
    j += "\"pass\":\""     + String(settings.pass)     + "\",";
    j += "\"hostname\":\"" + String(settings.hostname) + "\",";
    j += "\"ip\":["        + String(settings.ip[0])    + "," + String(settings.ip[1])    + "," + String(settings.ip[2])    + "," + String(settings.ip[3])    + "],";
    j += "\"gateway\":["   + String(settings.gateway[0])+ "," + String(settings.gateway[1])+ "," + String(settings.gateway[2])+ "," + String(settings.gateway[3])+ "],";
    j += "\"subnet\":["    + String(settings.subnet[0]) + "," + String(settings.subnet[1]) + "," + String(settings.subnet[2]) + "," + String(settings.subnet[3]) + "],";
    j += "\"use_dhcp\":"   + String(settings.use_dhcp)    + ",";
    j += "\"universe\":"   + String(settings.universe)    + ",";
    j += "\"refreshRate\":" + String(settings.refreshRate) + ",";
    j += "\"ledMode\":"    + String(settings.ledMode)     ;
    j += "}";
    return j;
}

// --------------------------------------------------------------------------
// UTILITY: Applica JSON config a settings
// --------------------------------------------------------------------------
static void applyJsonToConfig(const String& json) {
    auto extractStr = [&](const char* key, char* dest, size_t maxLen) {
        String search = String("\"") + key + "\":\"";
        int pos = json.indexOf(search);
        if (pos < 0) return;
        pos += search.length();
        int end = json.indexOf("\"", pos);
        if (end < 0) return;
        strlcpy(dest, json.substring(pos, end).c_str(), maxLen);
    };

    auto extractInt = [&](const char* key) -> long {
        String search = String("\"") + key + "\":";
        int pos = json.indexOf(search);
        if (pos < 0) return -1;
        pos += search.length();
        return json.substring(pos).toInt();
    };

    auto extractArray4 = [&](const char* key, uint8_t* arr) {
        String search = String("\"") + key + "\":[";
        int pos = json.indexOf(search);
        if (pos < 0) return;
        pos += search.length();
        for (int i = 0; i < 4; i++) {
            arr[i] = (uint8_t)json.substring(pos).toInt();
            pos = json.indexOf(",", pos);
            if (pos < 0) break;
            pos++;
        }
    };

    extractStr("ssid",     settings.ssid,     sizeof(settings.ssid));
    extractStr("pass",     settings.pass,     sizeof(settings.pass));
    extractStr("hostname", settings.hostname, sizeof(settings.hostname));

    extractArray4("ip",      settings.ip);
    extractArray4("gateway", settings.gateway);
    extractArray4("subnet",  settings.subnet);

    long v;
    v = extractInt("use_dhcp");    if (v >= 0) settings.use_dhcp    = (uint8_t)v;
    v = extractInt("universe");    if (v >= 0) settings.universe    = (uint16_t)v;
    v = extractInt("refreshRate"); if (v >= 0) settings.refreshRate = (uint32_t)v;
    v = extractInt("ledMode");     if (v >= 0) settings.ledMode     = (uint8_t)v;
}

// --------------------------------------------------------------------------
// SETUP ENDPOINTS
// --------------------------------------------------------------------------
void setupUpdateEndpoints(AsyncWebServer &srv) {

    // GET /backup — solo config JSON, niente .dat
    srv.on("/backup", HTTP_GET, [](AsyncWebServerRequest *request) {
        String json = configToJson();
        File f = LittleFS.open("/backup_config.json", "w");
        if (!f) {
            request->send(500, "text/plain", "Errore scrittura config");
            return;
        }
        f.print(json);
        f.close();

        std::vector<TAR::dir_entity_t> dirEntities;
        TAR::dir_entity_t cfgEntry;
        cfgEntry.path = "/backup_config.json";
        cfgEntry.is_dir = false;
        File cfgF = LittleFS.open("/backup_config.json", "r");
        cfgEntry.size = cfgF ? cfgF.size() : 0;
        if (cfgF) cfgF.close();
        dirEntities.push_back(cfgEntry);

        const char* backupPath = "/dmxreceiver_backup.tar.gz";
        LittleFS.remove(backupPath);

        size_t compressedSize = TarGzPacker::compress(
            &LittleFS, dirEntities, &LittleFS, backupPath
        );

        LittleFS.remove("/backup_config.json");

        if (compressedSize == 0) {
            request->send(500, "text/plain", "Errore generazione backup");
            return;
        }

        AsyncWebServerResponse *response = request->beginResponse(
            LittleFS, backupPath, "application/gzip", true
        );
        response->addHeader("Content-Disposition",
            "attachment; filename=\"dmxreceiver_backup.tar.gz\"");
        request->send(response);
    });

    // POST /restore
    srv.on("/restore", HTTP_POST,
        [](AsyncWebServerRequest *request) {
            if (LittleFS.exists("/restore_done.flag")) {
                LittleFS.remove("/restore_done.flag");
                request->send(200, "text/plain", "OK");
                delay(1500);
                ESP.restart();
            } else {
                request->send(500, "text/plain", "ERRORE");
            }
        },
        [](AsyncWebServerRequest *request, String filename,
           size_t index, uint8_t *data, size_t len, bool final) {
            static File uploadFile;
            if (index == 0) {
                LittleFS.remove("/restore_upload.tar.gz");
                LittleFS.remove("/restore_done.flag");
                uploadFile = LittleFS.open("/restore_upload.tar.gz", "w");
            }
            if (uploadFile) uploadFile.write(data, len);
            if (final) {
                if (uploadFile) uploadFile.close();

                TarGzUnpacker *unpacker = new TarGzUnpacker();
                unpacker->haltOnError(true);
                unpacker->setTarVerify(false);
                unpacker->setupFSCallbacks(targzTotalBytesFn, targzFreeBytesFn);
                unpacker->setGzProgressCallback(BaseUnpacker::targzNullProgressCallback);
                unpacker->setTarProgressCallback(BaseUnpacker::targzNullProgressCallback);
                unpacker->setTarStatusProgressCallback(BaseUnpacker::defaultTarStatusProgressCallback);
                unpacker->setLoggerCallback(BaseUnpacker::targzPrintLoggerCallback);

                bool ok = unpacker->tarGzExpander(LittleFS, "/restore_upload.tar.gz", LittleFS, "/");
                delete unpacker;
                LittleFS.remove("/restore_upload.tar.gz");

                if (ok) {
                    File cfg = LittleFS.open("/backup_config.json", "r");
                    if (cfg) {
                        String jsonStr = cfg.readString();
                        cfg.close();
                        applyJsonToConfig(jsonStr);
                        saveConfiguration();
                        LittleFS.remove("/backup_config.json");
                    }
                    File flag = LittleFS.open("/restore_done.flag", "w");
                    if (flag) { flag.print("1"); flag.close(); }
                }
            }
        }
    );

    // POST /update/firmware
    srv.on("/update/firmware", HTTP_POST,
        [](AsyncWebServerRequest *request) {
            bool ok = !Update.hasError();
            AsyncWebServerResponse *response = request->beginResponse(200, "text/plain", ok ? "OK" : "ERRORE");
            response->addHeader("Connection", "close");
            request->send(response);
            if (ok) { delay(500); ESP.restart(); }
        },
        [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
            if (index == 0 && !Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) Update.printError(Serial);
            if (Update.write(data, len) != len) Update.printError(Serial);
            if (final && !Update.end(true)) Update.printError(Serial);
            esp_task_wdt_reset();
        }
    );

    // POST /update/fs
    srv.on("/update/fs", HTTP_POST,
        [](AsyncWebServerRequest *request) {
            bool ok = !Update.hasError();
            AsyncWebServerResponse *response = request->beginResponse(200, "text/plain", ok ? "OK" : "ERRORE");
            response->addHeader("Connection", "close");
            request->send(response);
            if (ok) { delay(500); ESP.restart(); }
        },
        [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
            if (index == 0 && !Update.begin(UPDATE_SIZE_UNKNOWN, U_SPIFFS)) Update.printError(Serial);
            if (Update.write(data, len) != len) Update.printError(Serial);
            if (final && !Update.end(true)) Update.printError(Serial);
            esp_task_wdt_reset();
        }
    );

    // GET /update/progress
    srv.on("/update/progress", HTTP_GET, [](AsyncWebServerRequest *request) {
        int progress = 0;
        if (Update.isRunning()) {
            size_t total = Update.size();
            size_t written = Update.progress();
            if (total > 0) progress = (int)((written * 100) / total);
        }
        request->send(200, "text/plain", String(progress));
    });

    Serial.println("[UPDATE] Endpoint registrati.");
}
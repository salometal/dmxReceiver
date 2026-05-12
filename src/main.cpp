#include <Arduino.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_dmx.h>
#include <esp_task_wdt.h>
#include <ESPAsyncWebServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "config.h"
#include "core/artnet_engine.h"
#include "core/dmx_engine.h"
#include "net/network_engine.h"
#include "hw/hw_manager.h"
#include "net/sse_engine.h"



// --- GLOBALI ---
AsyncWebServer server(80);
WiFiUDP udp;
uint8_t packetBuffer[600];
Config settings; 
uint8_t *main_dmx_buffer = NULL; 
volatile SemaphoreHandle_t dmx_mutex = NULL; 
bool dmxDriverInstalled = false; 
dmx_port_t dmxPort = 1; 
String wifiScanResults = "";
bool udpActive = false;
bool artnetConfirmed = false;
uint32_t lastPacketTime = 0;
TaskHandle_t dmxTaskHandle = NULL;
TaskHandle_t netTaskHandle = NULL;

// Provisioning
const char* PROV_SSID = "DMX-TOOLBOX-PRV";
const char* PROV_PASS = "Dmx7oolbox!Prv9";


bool tryProvisioning() {
    Serial.println("[PROV] Tentativo connessione AP provisioning...");
    
    WiFi.begin(PROV_SSID, PROV_PASS);
    unsigned long startMs = millis();
    
    while (WiFi.status() != WL_CONNECTED && millis() - startMs < 8000) {
        delay(500);
        Serial.print(".");
        esp_task_wdt_reset();
    }
    
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("\n[PROV] AP provisioning non trovato");
        WiFi.disconnect();
        return false;
    }
    
    Serial.println("\n[PROV] Connesso all'AP provisioning");
    
    // Scarica config
    HTTPClient http;
    http.begin("http://192.168.4.1/provision");
    int code = http.GET();
    
    if (code != 200) {
        Serial.printf("[PROV] Errore download config: %d\n", code);
        http.end();
        WiFi.disconnect();
        return false;
    }
    
    String payload = http.getString();
    http.end();
    
    // Parsa JSON
    StaticJsonDocument<256> doc;
    if (deserializeJson(doc, payload) != DeserializationError::Ok) {
        Serial.println("[PROV] Errore parsing JSON");
        WiFi.disconnect();
        return false;
    }
    
    // Salva credenziali — sempre DHCP
    strlcpy(settings.ssid, doc["ssid"] | "", sizeof(settings.ssid));
    strlcpy(settings.pass, doc["pass"] | "", sizeof(settings.pass));
    settings.use_dhcp = 1;
    saveConfiguration();
    
    Serial.printf("[PROV] Config salvata — SSID: %s\n", settings.ssid);
    WiFi.disconnect();
    return true;
}

void initWiFiConnection() {
    const char* apSSID = "DMX-receiver";
    const char* apPASS = "12345678";
    IPAddress apIP(192, 168, 1, 1);
    IPAddress apSubnet(255, 255, 255, 0);

    if (strlen(settings.ssid) > 0) {
        Serial.printf("[NET] Tentativo connessione a: %s\n", settings.ssid);
        
        if (settings.use_dhcp == 0) {
            WiFi.config(
                IPAddress(settings.ip[0], settings.ip[1], settings.ip[2], settings.ip[3]),
                IPAddress(settings.gateway[0], settings.gateway[1], settings.gateway[2], settings.gateway[3]),
                IPAddress(settings.subnet[0], settings.subnet[1], settings.subnet[2], settings.subnet[3])
            );
        }
        
        WiFi.begin(settings.ssid, settings.pass);
        unsigned long startAttemptTime = millis();
        
        while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < 30000) {
            delay(500);
            Serial.print(".");
            esp_task_wdt_reset();
        }

        if (WiFi.status() == WL_CONNECTED) {
            Serial.println("\n[NET] WiFi Connesso con successo!");
            return;
        } else {
            Serial.println("\n[NET] Timeout raggiunto.");
        }
    }

    // ← TENTATIVO PROVISIONING prima del fallback AP
    WiFi.disconnect();
    WiFi.mode(WIFI_STA);
    if (tryProvisioning()) {
        // Config salvata — riavvia per connettersi con le nuove credenziali
        Serial.println("[PROV] Riavvio per applicare config...");
        delay(1000);
        ESP.restart();
    }

    // --- FALLBACK AP ---
    Serial.printf("[NET] Avvio AP: %s\n", apSSID);
    WiFi.disconnect(); 
    WiFi.mode(WIFI_AP);
    WiFi.softAPConfig(apIP, apIP, apSubnet);
    
    if (WiFi.softAP(apSSID, apPASS)) {
        Serial.print("[NET] AP Pronto. IP: ");
        Serial.println(WiFi.softAPIP());
    } else {
        Serial.println("[ERR] Errore avvio Access Point!");
    }
}

String resolveHostname(const char* baseHostname) {
    String candidate = String(baseHostname);
    int found = MDNS.queryHost(candidate + ".local");
    if (found == 0) return candidate;
    
    for (int i = 1; i <= 20; i++) {
        candidate = String(baseHostname) + "-" + String(i);
        found = MDNS.queryHost(candidate + ".local");
        if (found == 0) return candidate;
    }
    return String(baseHostname) + "-" + String(millis() % 9999);
}



void setupMDNS(const char* hostname) {
    if (strlen(hostname) < 3) {
        hostname = "dmxreceiver";
        Serial.println("[mDNS] Hostname non valido, uso default: dmxreceiver");
    }

    if (!MDNS.begin(hostname)) {
        Serial.println("Errore configurazione mDNS!");
    } else {
        Serial.printf("mDNS avviato: http://%s.local\n", hostname);
        MDNS.addService("http", "tcp", 80);
        MDNS.addService("artnet", "udp", 6454);
        MDNS.addService("dmxtoolbox", "tcp", 80);
        MDNS.addServiceTxt("dmxtoolbox", "tcp", "type", "receiver");
        MDNS.addServiceTxt("dmxtoolbox", "tcp", "version", "1.0");
        MDNS.addServiceTxt("dmxtoolbox", "tcp", "caps", "artnet,dmxout");
        // UUID chip
        uint64_t mac = ESP.getEfuseMac();
        char uuid[17];
        snprintf(uuid, sizeof(uuid), "%04X%08X", (uint16_t)(mac >> 32), (uint32_t)mac);
        MDNS.addServiceTxt("dmxtoolbox", "tcp", "uuid", String(uuid));
        Serial.printf("[mDNS] UUID: %s\n", uuid);
    }
}

void setup() {
    Serial.begin(115200);

     hw_init();   


    
    // Inizializzazione Watchdog (10 secondi)
    esp_task_wdt_init(10, true);
    esp_task_wdt_add(NULL); 

    // Inizializzazione Mutex e Buffer
    dmx_mutex = xSemaphoreCreateMutex();
    main_dmx_buffer = (uint8_t *)heap_caps_malloc(516, MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
    if (main_dmx_buffer != NULL) memset(main_dmx_buffer, 0, 516);

    delay(1000);


    // LittleFS
if(LittleFS.begin(true)) {
    if (LittleFS.exists("/config.bin")) {
        File file = LittleFS.open("/config.bin", "r");
        if (file) {
            file.read((uint8_t*)&settings, sizeof(Config));
            file.close();
            Serial.println("[FS] Configurazione caricata.");
        }
    } else {
        // --- PRIMO AVVIO IN ASSOLUTO ---
            memset(&settings, 0, sizeof(Config));
            strlcpy(settings.hostname, "dmxreceiver", sizeof(settings.hostname));
            settings.refreshRate = 25;
            settings.universe = 0;
            saveConfiguration();
    }
 

}


    // --- PROTEZIONE ANTI-ZERO E LIMITI ---
    // Se il file non esiste o è corrotto, settings.refreshRate potrebbe essere 0
    if (settings.refreshRate < 10 || settings.refreshRate > 44) {
        settings.refreshRate = 25; // Default Standard
        Serial.println("[SYSTEM] Refresh Rate resettato a 25Hz (Safe Default)");
    }

    // Altre sicurezze opzionali (se vuoi evitare blocchi)
    if (settings.universe > 32767) settings.universe = 0;
    
    // Scansione WiFi (solo al boot)
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    int n = WiFi.scanNetworks();
    wifiScanResults = "";
    for (int i = 0; i < n; i++) {
        wifiScanResults += WiFi.SSID(i) + "|" + String(WiFi.RSSI(i)) + (i < n - 1 ? "," : "");
    }
    WiFi.scanDelete();




    // --- INSTALLAZIONE UNICA DEL DRIVER DMX ---
    if (!dmxDriverInstalled) {
        dmx_config_t dmx_cfg = DMX_CONFIG_DEFAULT;
        dmx_personality_t personalities[] = {{1, "Default"}};
        if (dmx_driver_install(dmxPort, &dmx_cfg, personalities, 1)) {
            dmx_set_pin(dmxPort, 17, 16, -1); 
            dmxDriverInstalled = true;
            Serial.println("[DMX] Driver installato stabilmente.");
        }
    }



    // Gestione Connessione WiFi
   initWiFiConnection();


    if (WiFi.status() == WL_CONNECTED) {
        String resolvedName = resolveHostname(settings.hostname);
        if (resolvedName != String(settings.hostname)) {
            Serial.printf("[mDNS] Conflitto hostname — uso temporaneamente: %s\n", resolvedName.c_str());
        }
        hw_boot();
        setupMDNS(resolvedName.c_str());
    } else {
        hw_boot();
        setupMDNS(settings.hostname);
    }
    setupWebServer();


    // --- AVVIO TASK (UNA VOLTA SOLA) ---
    xTaskCreatePinnedToCore(dmxTask, "DMX_Core0", 8192, NULL, 15, &dmxTaskHandle, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    xTaskCreatePinnedToCore(networkTask, "Net_Core1", 8192, NULL, 3, &netTaskHandle, 1);

   
    Serial.println("--- SISTEMA PRONTO ---");
}

void loop() { 
   hw_loop();
    esp_task_wdt_reset();
    
    

    vTaskDelay(pdMS_TO_TICKS(100)); 
}
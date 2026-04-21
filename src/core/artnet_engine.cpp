#include "artnet_engine.h"
#include <WiFiUdp.h>
#include <WiFi.h>
#include "../config.h"

extern WiFiUDP udp;
extern bool artnetConfirmed;
extern uint32_t lastPacketTime;

static const uint8_t artnetId[] = "Art-Net";

bool readArtDmx(uint8_t* dmxBuffer) {
    if (dmxBuffer == NULL) return false;

    static uint8_t tempBuffer[530];
    memset(tempBuffer, 0, 530);

    int readLen = udp.read(tempBuffer, 530);
    if (readLen <= 0) return false;

    if (readLen >= 12 && memcmp(tempBuffer, "Art-Net", 7) == 0) {
        uint16_t opCode = (tempBuffer[9] << 8) | tempBuffer[8];

        if (opCode == 0x5000) {
            if (readLen < 18) return false;

            uint16_t incomingUniv = tempBuffer[14] | (tempBuffer[15] << 8);
            uint16_t dataLen = (tempBuffer[16] << 8) | tempBuffer[17];

            if (incomingUniv == settings.universe) {
                if (dataLen > 512) dataLen = 512;
                uint16_t available = (readLen > 18) ? (uint16_t)(readLen - 18) : 0;
                if (dataLen > available) dataLen = available;
                if (dataLen == 0) return false;

                memcpy(dmxBuffer + 1, tempBuffer + 18, dataLen);
                dmxBuffer[0] = 0;
                artnetConfirmed = true;
                lastPacketTime = millis();
                return true;
            }
        }
    }

    return false;
}
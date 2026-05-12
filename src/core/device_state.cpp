#include "device_state.h"

extern bool artnetConfirmed;

const char* getDeviceState() {
    if (!artnetConfirmed) return "ARTNET_SEARCHING";
    return "ARTNET_ACTIVE";
}
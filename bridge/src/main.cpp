#include <Arduino.h>

#include "core/Version.hpp"

void setup()
{
    Serial.begin(115200);
    Serial.printf("OAE bridge %s\n", bridge::kBridgeVersion);
}

void loop() {}

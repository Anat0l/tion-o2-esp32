#ifndef _TIONO2MQTT_h
#define _TIONO2MQTT_h

#include <Arduino.h>
#include <WiFi.h>
#include <MQTT.h>
#include <ArduinoJson.h>

extern "C" {
#include "tiono2.h"
}


static void RetuntNewData(struct TionParametrWork TionParametr);

void tiono2mqttConfig();
void tiono2mqttConnect();
void tiono2mqttLoop();


#endif // TIONO2MQTT_h
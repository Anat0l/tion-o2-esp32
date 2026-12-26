#include "tiono2mqtt.h"

#define DEVICE_NAME "tionO2"
#define DEVICE_ID "230410"

#define MQTT_HOST "192.168.1.100"
#define MQTT_PORT 1883
#define MQTT_USER "YOUR_MQTT_USER"
#define MQTT_PASS "YOUR_MQTT_PASSWORD"

#define STATE_JSON_MAX_SIZE 1024



WiFiClient net;
MQTTClient mqttclient;


static const char *Tion_MQTT = "TionO2_MQTT";

static uint32_t DeviceDecID;
static char DeviceHEXID[6] = {0};
static char DeviceNameID[32] = {0};
static char MQTTMainTopic[64] ={};

static struct TionParametrWork TionParamettMQTT;

void tiono2mqttMSGReceived(String &topic, String &payload);

void RetuntNewData(struct TionParametrWork TionParametr)
{

  uint8_t data_change = 0;
  DynamicJsonDocument jdoc(STATE_JSON_MAX_SIZE);
  String payload ((char *)0);
  payload.reserve(256);

  if (TionParametr.fan != TionParamettMQTT.fan)
  {
    TionParamettMQTT.fan = TionParametr.fan;
    data_change = 1;
  }
  if (TionParametr.damper != TionParamettMQTT.damper)
  {
    TionParamettMQTT.damper = TionParametr.damper;
    data_change = 1;
  }
  if (TionParametr.heater != TionParamettMQTT.heater)
  {
    TionParamettMQTT.heater = TionParametr.heater;
    data_change = 1;
  }

  if (TionParametr.error != TionParamettMQTT.error)
  {
    TionParamettMQTT.error = TionParametr.error;
    data_change = 1;
  }

  if (data_change)
  {
    ESP_LOGI(Tion_MQTT, "FAN: %d; DAMPER: %d; HEATER: %d", TionParametr.fan, TionParametr.damper, TionParametr.heater);

    jdoc["fan"] =  TionParametr.fan;
    //jdoc["fan_stat"] =  TionParametr.fan;
    jdoc["damper"] =  TionParametr.damper;
    jdoc["heater"] =  TionParametr.heater;
    jdoc["error"] =  TionParametr.error;
    jdoc["rssi"] = WiFi.RSSI();
    jdoc["state"] = (TionParametr.fan/* + TionParametr.damper + TionParametr.heater*/) ? "ON" : "OFF";

    serializeJson(jdoc, payload);
    jdoc.clear();

    bool ret = mqttclient.publish(MQTTMainTopic, payload.c_str(), true, 0);
    if (!ret)
    {
      ESP_LOGI(Tion_MQTT, "Error publishing a state MQTT message");
    } 
  }
  
}


void tiono2mqttConfig() {

  uint8_t mac[6];
  char _deviceHexId[9] = {0};
  char _topic_availability[64] = {0};
	WiFi.macAddress(&mac[0]);

  setCallbackFunc(RetuntNewData);

	snprintf_P(DeviceHEXID, sizeof(DeviceHEXID), PSTR("%02X%02X%02X"),  mac[3], mac[4], mac[5]);
  ESP_LOGI(Tion_MQTT, "Device ID (HEX): %s", DeviceHEXID);

  snprintf_P(_deviceHexId, sizeof(_deviceHexId), PSTR("%d%d%d"),  mac[3], mac[4], mac[5]);
  ESP_LOGI(Tion_MQTT, "Device ID (STR): %s", _deviceHexId);

  DeviceDecID = atoi(_deviceHexId);
  ESP_LOGI(Tion_MQTT, "Device ID (DEC): %d", DeviceDecID);

  snprintf_P(DeviceNameID, sizeof(DeviceNameID), PSTR("tionO2-%d"), DeviceDecID);
  ESP_LOGI(Tion_MQTT, "Device full name: >%s<", DeviceNameID);

  snprintf_P(MQTTMainTopic, sizeof(MQTTMainTopic), PSTR("%s/%d"), DEVICE_NAME, DeviceDecID);
  ESP_LOGI(Tion_MQTT, "Main MQTT topic: >%s<", MQTTMainTopic);

  mqttclient.begin(MQTT_HOST, MQTT_PORT, net);
  mqttclient.onMessage(tiono2mqttMSGReceived);

  snprintf_P(_topic_availability, sizeof(_topic_availability), PSTR("%s/availability"), MQTTMainTopic);
  mqttclient.setWill(_topic_availability, PSTR("offline"), true, 0); // set retained will message
}

void tiono2mqttConnect() {

  char _topic_availability[64] = {0};
  char _temp_data[64] = {0};
  struct TionParametrWork TionParametrs;
  DynamicJsonDocument jdoc(STATE_JSON_MAX_SIZE);
  String payload ((char *)0);
  payload.reserve(256);

  Serial.print("Checking wifi...");
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print(".");
    delay(1000);
  }

  Serial.print("\nConnecting to MQTT server...");
  while (!mqttclient.connect(DeviceNameID, MQTT_USER, MQTT_PASS)) {
    Serial.print(".");
    delay(1000);
  }

  Serial.println("\nConnected to MQTT!");

  /* Подписка на все сообщения своего топика
  */
  snprintf_P(_topic_availability, sizeof(_topic_availability), PSTR("%s/#"), MQTTMainTopic);
  mqttclient.subscribe(_topic_availability);

  snprintf_P(_topic_availability, sizeof(_topic_availability), PSTR("%s/availability"), MQTTMainTopic);
  mqttclient.publish(_topic_availability, "online");

  TionParametrs = tionGetParametrs();
  ESP_LOGI(Tion_MQTT, "Fan: %d; Damper: %d; Heater: %d;", TionParametrs.fan,TionParametrs.damper, TionParametrs.heater );

  jdoc["fan"] =  TionParametrs.fan;
  jdoc["damper"] =  TionParametrs.damper;
  jdoc["heater"] =  TionParametrs.heater;
  jdoc["error"] =  TionParametrs.error;
  jdoc["rssi"] = WiFi.RSSI();
  jdoc["state"] = (TionParametrs.fan) ? "ON" : "OFF";

	serializeJson(jdoc, payload);
  jdoc.clear();

  bool ret = mqttclient.publish(MQTTMainTopic, payload.c_str(), true, 0);
  if (!ret)
  {
    ESP_LOGI(Tion_MQTT, "Error publishing a state MQTT message");
  }







  snprintf_P(_temp_data, sizeof(_temp_data), PSTR("%s/speed_cmd"), MQTTMainTopic);

  ret = mqttclient.publish(_temp_data, "3,0", true, 0);
  if (!ret)
  {
    ESP_LOGI(Tion_MQTT, "Error publishing a state MQTT message");
  }




//  https://templates.blakadder.com/arlec_AWDC001HA.html
  String hassioTopic =((char *)0);
  hassioTopic.reserve(256);
  char uniq_id[32] = {0};

  hassioTopic.clear();
  snprintf_P(uniq_id, sizeof(uniq_id), PSTR("fan_%d"), DeviceDecID);

	jdoc["name"] = "Fan";
	jdoc["uniq_id"] = uniq_id;

	jdoc["dev"]["ids"][0] = DeviceDecID;
	jdoc["dev"]["ids"][1] = DeviceHEXID;
	jdoc["dev"]["name"] = "TION O2";
	jdoc["dev"]["mdl"] = "O2";
	jdoc["dev"]["mf"] = "TION.RU";
	jdoc["dev"]["cu"] = "http://" + WiFi.localIP().toString() + "/";	// configuration_url

  jdoc["percentage_state_topic"] = MQTTMainTopic;
  jdoc["percentage_value_template"] = "{{ value_json.fan }}";
  
  snprintf_P(_temp_data, sizeof(_temp_data), PSTR("%s/speed_cmd"), MQTTMainTopic);
  jdoc["percentage_command_topic"] = _temp_data;

  jdoc["percentage_command_template"] = "3,{{ value }}";
  jdoc["speed_range_max"] = 4;

  jdoc["state_topic"] = MQTTMainTopic; 					// state_topic
	jdoc["state_value_template"] ="{{ value_json.state }}" ; 				// value_template

  snprintf_P(_temp_data, sizeof(_temp_data), PSTR("%s/set_fan"), MQTTMainTopic);
  jdoc["command_topic"] = _temp_data;

  jdoc["avty_t"] = _topic_availability;				// availability_topic
 
  payload.clear();
	serializeJson(jdoc, payload);
	jdoc.clear();

  hassioTopic += "homeassistant/fan/";
  hassioTopic += DeviceNameID;
  hassioTopic += "/";
  hassioTopic += uniq_id;
  hassioTopic += "/config";


  ret = mqttclient.publish(hassioTopic, payload.c_str(), true, 0);
  if (!ret)
  {
    ESP_LOGI(Tion_MQTT, "Error publishing a state MQTT message: hassio fan");
  }

/* Heater power
*/
  hassioTopic.clear();
  snprintf_P(uniq_id, sizeof(uniq_id), PSTR("heater_power_%d"), DeviceDecID);

	jdoc["name"] = "Heater power";
	jdoc["uniq_id"] = uniq_id;

	jdoc["dev"]["ids"][0] = DeviceDecID;
	jdoc["dev"]["ids"][1] = DeviceHEXID;


  jdoc["percentage_state_topic"] = MQTTMainTopic;
  jdoc["percentage_value_template"] = "{{ value_json.heater_power }}";
  
  snprintf_P(_temp_data, sizeof(_temp_data), PSTR("%s/heater_cmd"), MQTTMainTopic);
  jdoc["percentage_command_topic"] = _temp_data;

  jdoc["percentage_command_template"] = "4,{{ value }}";
  jdoc["speed_range_max"] = 15;

  jdoc["state_topic"] = MQTTMainTopic; 					// state_topic
	jdoc["state_value_template"] ="{{ value_json.state }}" ; 				// value_template

  snprintf_P(_temp_data, sizeof(_temp_data), PSTR("%s/set_heater_power"), MQTTMainTopic);
  jdoc["command_topic"] = _temp_data;

  jdoc["avty_t"] = _topic_availability;				// availability_topic
 
  payload.clear();
	serializeJson(jdoc, payload);
	jdoc.clear();

  hassioTopic += "homeassistant/fan/";
  hassioTopic += DeviceNameID;
  hassioTopic += "/";
  hassioTopic += uniq_id;
  hassioTopic += "/config";


  ret = mqttclient.publish(hassioTopic, payload.c_str(), true, 0);
  if (!ret)
  {
    ESP_LOGI(Tion_MQTT, "Error publishing a state MQTT message: hassio heater");
  }












/* Damper config in hassio
*/

  hassioTopic.clear();
  snprintf_P(uniq_id, sizeof(uniq_id), PSTR("damper_%d"), DeviceDecID);

	jdoc["name"] = "Damper";
	jdoc["uniq_id"] = uniq_id;

	jdoc["dev"]["ids"][0] = DeviceDecID;
	jdoc["dev"]["ids"][1] = DeviceHEXID;

  jdoc["state_topic"] = MQTTMainTopic; 					      // state_topic
	jdoc["value_template"] ="{{ value_json.damper }}" ; // value_template
  jdoc["state_on"] = "1";
  jdoc["state_off"] = "0";

  snprintf_P(_temp_data, sizeof(_temp_data), PSTR("%s/set_damper"), MQTTMainTopic);
  jdoc["command_topic"] = _temp_data; 

  jdoc["payload_on"] = "ON";
  jdoc["payload_off"] = "OFF";

	//jdoc["icon"] = "mdi:window-shutter";							// icon
 	jdoc["icon"] = "mdi:valve";							// icon
  
	jdoc["avty_t"] = _topic_availability;				// availability_topic

  payload.clear();
	serializeJson(jdoc, payload);
	jdoc.clear();

  hassioTopic += "homeassistant/switch/";
  hassioTopic += DeviceNameID;
  hassioTopic += "/";
  hassioTopic += uniq_id;
  hassioTopic += "/config";


  ret = mqttclient.publish(hassioTopic, payload.c_str(), true, 0);
  if (!ret)
  {
    ESP_LOGI(Tion_MQTT, "Error publishing a state MQTT message: hassio damper");
  }


/*Fan config in hassio end*/

/* Heater config in hassio
*/
/*
  hassioTopic.clear();
  snprintf_P(uniq_id, sizeof(uniq_id), PSTR("heater_%d"), DeviceDecID);

	jdoc["name"] = "Heater";
	jdoc["uniq_id"] = uniq_id;

	jdoc["dev"]["ids"][0] = DeviceDecID;
	jdoc["dev"]["ids"][1] = DeviceHEXID;

  jdoc["state_topic"] = MQTTMainTopic; 					      // state_topic
	jdoc["value_template"] ="{{ value_json.heater }}" ; // value_template
  jdoc["state_on"] = "1";
  jdoc["state_off"] = "0";

  snprintf_P(_temp_data, sizeof(_temp_data), PSTR("%s/set_heater"), MQTTMainTopic);
  jdoc["command_topic"] = _temp_data; 

  jdoc["payload_on"] = "ON";
  jdoc["payload_off"] = "OFF";

 	jdoc["icon"] = "mdi:heat-wave";							// icon
  
	jdoc["avty_t"] = _topic_availability;				// availability_topic

  payload.clear();
	serializeJson(jdoc, payload);
	jdoc.clear();

  hassioTopic += "homeassistant/switch/";
  hassioTopic += DeviceNameID;
  hassioTopic += "/";
  hassioTopic += uniq_id;
  hassioTopic += "/config";


  ret = mqttclient.publish(hassioTopic, payload.c_str(), true, 0);
  if (!ret)
  {
    ESP_LOGI(Tion_MQTT, "Error publishing a state MQTT message: hassio heater");
  }

*/
/*Heater config in hassio end*/

/* rssi config in hassio
*/
/*
  hassioTopic.clear();
  snprintf_P(uniq_id, sizeof(uniq_id), PSTR("rssi_%d"), DeviceDecID);

	jdoc["name"] = "rssi";
	jdoc["uniq_id"] = uniq_id;

	jdoc["dev"]["ids"][0] = DeviceDecID;
	jdoc["dev"]["ids"][1] = DeviceHEXID;

  jdoc["stat_t"] = MQTTMainTopic; 					// state_topic
	jdoc["val_tpl"] ="{{ value_json.rssi }}" ; 				// value_template
	//doc["icon"] = "mdi:water-boiler-alert";							// icon
	jdoc["avty_t"] = _topic_availability;				// availability_topic
	//doc["entity_category"] = "diagnostic";							// entity_category

  payload.clear();
	serializeJson(jdoc, payload);
	jdoc.clear();

  hassioTopic += "homeassistant/sensor/";
  hassioTopic += DeviceNameID;
  hassioTopic += "/rssi/config";

  ret = mqttclient.publish(hassioTopic, payload.c_str(), true, 0);
  if (!ret)
  {
    ESP_LOGI(Tion_MQTT, "Error publishing a state MQTT message: hassio rssi");
  }
*/
/*rssi config in hassio end*/

}

void tiono2mqttLoop()
{
  mqttclient.loop();

  if (!mqttclient.connected()) {
    tiono2mqttConnect();
  }
}

void tiono2mqttMSGReceived(String &fullTopic, String &payload) {
  
  String topic((char *)0);
  topic.reserve(127);

  int fanSpeed, heaterPower;

  int index = fullTopic.lastIndexOf('/');

  ESP_LOGI(Tion_MQTT, "Incoming MSG: >%s< - >%s<", fullTopic.c_str(), payload.c_str());

	if (index != -1)
	{
		topic = fullTopic.substring(index + 1);
	}
	else
	{
		topic = fullTopic;
	}

	// ignore what we send
	// игнорируем, потому что эти топики отправляем мы сами
	if (topic == "config" || topic == "state" || topic == "availability")
	{
    ESP_LOGI(Tion_MQTT, "Ignore MSG: >%s< - >%s<", topic.c_str(), payload.c_str());
		return;
	}

  ESP_LOGI(Tion_MQTT, "We process MSG: >%s< - >%s<", topic.c_str(), payload.c_str());

  if(topic == "speed_cmd")
  {
    index = payload.lastIndexOf(',');
    if (index != -1)
    {
      fanSpeed = atoi(payload.substring(index+1).c_str());
      if (fanSpeed >= 0 && fanSpeed <5 )
        ESP_LOGI(Tion_MQTT, "Set fan speed: >%d<", fanSpeed);
        tionSetFanSpeed(fanSpeed);
    }
    
  }

  if(topic == "set_fan")
  {
    if (payload == "OFF")
    {
      fanSpeed = 0;
      if (fanSpeed >= 0 && fanSpeed <5 )
        ESP_LOGI(Tion_MQTT, "Set fan speed: >%d<", fanSpeed);
        tionSetFanSpeed(fanSpeed);
    } else if (payload == "ON" && TionParamettMQTT.fan == 0)
    {
      tionSetFanSpeed(3);
    }
  }

  if(topic == "set_damper")
  {
    if (payload == "OFF")
    {
      ESP_LOGI(Tion_MQTT, "Set damper: >%d<", 0);
      tionSetDamper(0);
    } else if (payload == "ON")
    {
      ESP_LOGI(Tion_MQTT, "Set damper: >%d<", 1);
      tionSetDamper(1);
    }
  }

/*  if(topic == "set_heater")
  {
    if (payload == "OFF")
    {
      ESP_LOGI(Tion_MQTT, "Set heater: >%d<", 0);
      tionSetHeater(0);
    } else if (payload == "ON")
    {
      ESP_LOGI(Tion_MQTT, "Set heater: >%d<", 1);
      tionSetHeater(1);
    }
  }
*/

  if(topic == "heater_cmd")
  {
    index = payload.lastIndexOf(',');
    if (index != -1)
    {
      heaterPower = atoi(payload.substring(index+1).c_str());
      if (heaterPower >= 0 && heaterPower <-16 )
        ESP_LOGI(Tion_MQTT, "Set heater power: >%d<", heaterPower);
        tionSetHeater(heaterPower);
    }
    
  }

  // Note: Do not use the client in the callback to publish, subscribe or
  // unsubscribe as it may cause deadlocks when other things arrive while
  // sending and receiving acknowledgments. Instead, change a global variable,
  // or push to a queue and handle it in the loop after calling `client.loop()`.
}

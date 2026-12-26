#include <Arduino.h>

#include <SimpleCLI.h>

#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include "SPIFFS.h"
//#include <Arduino_JSON.h>
#include <ArduinoJson.h>
#include <AsyncElegantOTA.h>

#include "tiono2mqtt.h"

extern "C" {
#include "tiono2.h"
}

// Замените на свой учетные данные сети
// Search for parameter in HTTP POST request
const char* PARAM_INPUT_1 = "ssid";
const char* PARAM_INPUT_2 = "pass";
const char* PARAM_INPUT_3 = "ip";
const char* PARAM_INPUT_4 = "gateway";

//Variables to save values from HTML form
String ssid;
String pass;
String ip;
String gateway;

// File paths to save input values permanently
const char* ssidPath = "/ssid.txt";
const char* passPath = "/pass.txt";
const char* ipPath = "/ip.txt";
const char* gatewayPath = "/gateway.txt";

IPAddress localIP;
//IPAddress localIP(192, 168, 55, 130); // hardcoded

// Set your Gateway IP address
IPAddress localGateway;
//IPAddress localGateway(192, 168, 55, 254); //hardcoded
IPAddress subnet(255, 255, 255, 0);

// Timer variables
unsigned long previousMillis = 0;
const long interval = 10000;  // interval to wait for Wi-Fi connection (milliseconds)

 
// Создаем сервер через 80 порт
AsyncWebServer server(80);
 
// Создаем объект WebSocket
AsyncWebSocket ws("/ws");
 
// Указываем количество выходов
#define NUM_OUTPUTS  4
 
// Присваиваем каждому GPIO свой выход
int outputGPIOs[NUM_OUTPUTS] = {2, 4, 12, 14};



SimpleCLI cli;
// Commands
Command cmdTionOn;
Command cmdTionOff;
Command cmdTionFanSet;
Command cmdTionFanGet;
Command cmdTionDamperSet;
Command cmdTionDamperGet;
Command cmdTionHeaterSet;
Command cmdTionHeaterGet;

Command cmdHelp;

/* ******************************************************************************************* */
// Initialize SPIFFS
void initSPIFFS() {
  if (!SPIFFS.begin(true)) {
    Serial.println("An error has occurred while mounting SPIFFS");
  }
  Serial.println("SPIFFS mounted successfully");
}

// Read File from SPIFFS
String readFile(fs::FS &fs, const char * path){
  Serial.printf("Reading file: %s\r\n", path);

  File file = fs.open(path);
  if(!file || file.isDirectory()){
    Serial.println("- failed to open file for reading");
    return String();
  }
  
  String fileContent;
  while(file.available()){
    fileContent = file.readStringUntil('\n');
    break;     
  }
  return fileContent;
}

// Write file to SPIFFS
void writeFile(fs::FS &fs, const char * path, const char * message){
  Serial.printf("Writing file: %s\r\n", path);

  File file = fs.open(path, FILE_WRITE);
  if(!file){
    Serial.println("- failed to open file for writing");
    return;
  }
  if(file.print(message)){
    Serial.println("- file written");
  } else {
    Serial.println("- write failed");
  }
}

// Initialize WiFi
bool initWiFi() {
  if(ssid=="" || ip==""){
    Serial.println("Undefined SSID or IP address.");
    return false;
  }

  WiFi.mode(WIFI_STA);
  localIP.fromString(ip.c_str());
  localGateway.fromString(gateway.c_str());


  if (!WiFi.config(localIP, localGateway, subnet)){
    Serial.println("STA Failed to configure");
    return false;
  }
  WiFi.begin(ssid.c_str(), pass.c_str());
  Serial.println("Connecting to WiFi...");

  unsigned long currentMillis = millis();
  previousMillis = currentMillis;

  while(WiFi.status() != WL_CONNECTED) {
    currentMillis = millis();
    if (currentMillis - previousMillis >= interval) {
      Serial.println("Failed to connect.");
      return false;
    }
  }

  Serial.println(WiFi.localIP());
  return true;
}

String getOutputStates(){
  DynamicJsonDocument myArray(1024);
  for (int i =0; i<NUM_OUTPUTS; i++){
    myArray["gpios"][i]["output"] = String(outputGPIOs[i]);
    myArray["gpios"][i]["state"] = String(digitalRead(outputGPIOs[i]));
  }
  //String jsonString = JSON.stringify(myArray);
  String jsonString;
  serializeJson(myArray, jsonString);
  Serial.printf("json string: %s \n", jsonString.c_str());
  return jsonString;
}
 
void notifyClients(String state) {
  ws.textAll(state);
}
 
void handleWebSocketMessage(void *arg, uint8_t *data, size_t len) {
  AwsFrameInfo *info = (AwsFrameInfo*)arg;
  if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT) {
    data[len] = 0;
    if (strcmp((char*)data, "states") == 0) {
      notifyClients(getOutputStates());
    }
    else{
      int gpio = atoi((char*)data);
      digitalWrite(gpio, !digitalRead(gpio));
      Serial.printf("Return state: %d \n", gpio);
      notifyClients(getOutputStates());
    }
  }
}
 
void onEvent(AsyncWebSocket *server, AsyncWebSocketClient *lclient,AwsEventType type,
             void *arg, uint8_t *data, size_t len) {
  switch (type) {
    case WS_EVT_CONNECT:
      Serial.printf("WebSocket client #%u connected from %s\n", lclient->id(), lclient->remoteIP().toString().c_str());
      break;
    case WS_EVT_DISCONNECT:
      Serial.printf("WebSocket client #%u disconnected\n", lclient->id());
      break;
    case WS_EVT_DATA:
      handleWebSocketMessage(arg, data, len);
      break;
    case WS_EVT_PONG:
    case WS_EVT_ERROR:
      break;
  }
}
 
void initWebSocket() {
    ws.onEvent(onEvent);
    server.addHandler(&ws);
}
 

/* ******************************************************************************************* */


// Callback function
void clbkTionFanSet(cmd* c) {
    Command cmd(c);               // Create wrapper object

    int argNum = cmd.countArgs(); // Get number of arguments

    // Go through all arguments and add their value up
    if (argNum == 1) {
        Argument arg      = cmd.getArg(0);
        String   argValue = arg.getValue();
        int argIntValue   = argValue.toInt();

        if (argIntValue >= 0 && argIntValue < 5)
        {
          tionSetFanSpeed(argIntValue);
          Serial.printf("Tion fan speed set: %d\n", argIntValue);
        }
        else
        {
          Serial.printf("Tion fan speed set: unknown value <%d>, valid values are 0, 1, 2, 3, 4.\n", argIntValue);
        }
    }
    else
    {
      Serial.printf("Tion fan speed set: wrong number of arguments, valid values are 0, 1, 2, 3, 4.\n");
    }

}

void clbkTionDamperSet(cmd* c) {
    Command cmd(c);               // Create wrapper object

    int argNum = cmd.countArgs(); // Get number of arguments

    // Go through all arguments and add their value up
    if (argNum == 1) {
      Argument arg      = cmd.getArg(0);
      String   argValue = arg.getValue();
      int argIntValue   = argValue.toInt();

      if (argIntValue >= 0 && argIntValue < 2)
      {
        tionSetDamper(argIntValue);
        Serial.printf("Tion damper set: %d\n", argIntValue);
      }
      else
      {
        Serial.printf("Tion damper set: unknown value <%d>, valid values are 0 or 1.\n", argIntValue);
      }
    }
    else 
    {
      Serial.printf("Tion damper set: wrong number of arguments, valid values are 0 or 1.\n");
    }

}

void clbkTionHeaterSet(cmd* c) {
    Command cmd(c);               // Create wrapper object

    int argNum = cmd.countArgs(); // Get number of arguments

    // Go through all arguments and add their value up
    if (argNum == 1) {
        Argument arg      = cmd.getArg(0);
        String   argValue = arg.getValue();
        int argIntValue   = argValue.toInt();

        if (argIntValue >= 0 && argIntValue < 2)
        {
          tionSetHeater(argIntValue);
          Serial.printf("Tion heater set: %d\n", argIntValue);
        }
        else
        {
          Serial.printf("Tion heater set: unknown value <%d>, valid values are 0 or 1.\n", argIntValue);
        }
        
    }
    else 
    {
      Serial.printf("Tion heater set: wrong number of arguments, valid values are 0 or 1.\n");
    }
}


void setup() 
{
  Serial.begin(115200);
  Serial.println();
  Serial.println("Starting up...");

  tionConfiguration();

/* ***************************************************************************************** */
  cmdTionOn = cli.addCmd("tionon");
  cmdTionOn.setDescription("Turning on the device with the last saved settings.");

  cmdTionOff = cli.addCmd("tionoff");
  cmdTionOff.setDescription("Turn off the device, enter standby mode.");

  cmdTionFanGet = cli.addCmd("tionfanget");
  cmdTionFanGet.setDescription("Check the current fan speed.");

  cmdTionFanSet = cli.addBoundlessCommand("tionfanset", clbkTionFanSet);
  cmdTionFanSet.setDescription("Set the current fan speed.");

  cmdTionDamperGet = cli.addCmd("tiondamperget");
  cmdTionDamperGet.setDescription("Check the current damper move.");

  cmdTionDamperSet = cli.addBoundlessCommand("tiondamperset", clbkTionDamperSet);
  cmdTionDamperSet.setDescription("Set the current damper move.");

  cmdTionHeaterGet = cli.addCmd("tionheaterget");
  cmdTionHeaterGet.setDescription("Check the current heater status.");

  cmdTionHeaterSet = cli.addBoundlessCommand("tionheaterset", clbkTionHeaterSet);
  cmdTionHeaterSet.setDescription("Set the current heater status.");

  cmdHelp = cli.addCommand("help");
  cmdHelp.setDescription(" Get help!");

  Serial.setTimeout(3000);
/* ***************************************************************************************** */

  // Назначаем GPIO выходами
  for (int i =0; i<NUM_OUTPUTS; i++){
    pinMode(outputGPIOs[i], OUTPUT);
  }
  initSPIFFS();

  // Load values saved in SPIFFS
  ssid = readFile(SPIFFS, ssidPath);
  pass = readFile(SPIFFS, passPath);
  ip = readFile(SPIFFS, ipPath);
  gateway = readFile (SPIFFS, gatewayPath);
  Serial.println(ssid);
  Serial.println(pass);
  Serial.println(ip);
  Serial.println(gateway);





  if(initWiFi()) {
    // Route for root / web page
    initWebSocket();
  
    // Начальная страница
    server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
      request->send(SPIFFS, "/index.html", "text/html",false);
    });
  
    server.serveStatic("/", SPIFFS, "/");

    // Запускаем ElegantOTA
    AsyncElegantOTA.begin(&server);
    
    // Запускаем сервер
    server.begin();


    tiono2mqttConfig();


  }
  else {
    // Connect to Wi-Fi network with SSID and password
    Serial.println("Setting AP (Access Point)");
    // NULL sets an open Access Point
    WiFi.softAP("ESP-WIFI-MANAGER", NULL);

    IPAddress IP = WiFi.softAPIP();
    Serial.print("AP IP address: ");
    Serial.println(IP); 

    // Web Server Root URL
    server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
      request->send(SPIFFS, "/wifimanager.html", "text/html");
    });
    
    server.serveStatic("/", SPIFFS, "/");
    
    server.on("/", HTTP_POST, [](AsyncWebServerRequest *request) {
      int params = request->params();
      for(int i=0;i<params;i++){
        AsyncWebParameter* p = request->getParam(i);
        if(p->isPost()){
          // HTTP POST ssid value
          if (p->name() == PARAM_INPUT_1) {
            ssid = p->value().c_str();
            Serial.print("SSID set to: ");
            Serial.println(ssid);
            // Write file to save value
            writeFile(SPIFFS, ssidPath, ssid.c_str());
          }
          // HTTP POST pass value
          if (p->name() == PARAM_INPUT_2) {
            pass = p->value().c_str();
            Serial.print("Password set to: ");
            Serial.println(pass);
            // Write file to save value
            writeFile(SPIFFS, passPath, pass.c_str());
          }
          // HTTP POST ip value
          if (p->name() == PARAM_INPUT_3) {
            ip = p->value().c_str();
            Serial.print("IP Address set to: ");
            Serial.println(ip);
            // Write file to save value
            writeFile(SPIFFS, ipPath, ip.c_str());
          }
          // HTTP POST gateway value
          if (p->name() == PARAM_INPUT_4) {
            gateway = p->value().c_str();
            Serial.print("Gateway set to: ");
            Serial.println(gateway);
            // Write file to save value
            writeFile(SPIFFS, gatewayPath, gateway.c_str());
          }
          //Serial.printf("POST[%s]: %s\n", p->name().c_str(), p->value().c_str());
        }
      }
      request->send(200, "text/plain", "Done. ESP will restart, connect to your router and go to IP address: " + ip);
      delay(3000);
      ESP.restart();
    });
    AsyncElegantOTA.begin(&server);
    server.begin();
  }








/* ***************************************************************************************** */
  Serial.println("Ready.");
}

void loop() 
{

  tiono2mqttLoop();

  ws.cleanupClients();

  if (Serial.available()) {
      String input = Serial.readStringUntil('\n');

      if (input.length() > 0) {
          Serial.print("# ");
          Serial.println(input);

          cli.parse(input);
      }
  }

  if (cli.available()) {
      Command c = cli.getCmd();

      int argNum = c.countArgs();

      Serial.print("> ");
      Serial.print(c.getName());
      Serial.print(' ');

      for (int i = 0; i<argNum; ++i) {
          Argument arg = c.getArgument(i);
          // if(arg.isSet()) {
          Serial.print(arg.toString());
          Serial.print(' ');
          // }
      }

      Serial.println();

      if (c == cmdTionOn)
      {
        Serial.printf("Tion start ... \n");
      }
      else if (c == cmdTionOff)
      {
        Serial.printf("Tion off ... \n");
      }
      else if (c == cmdTionFanGet)
      {
        Serial.printf("Tion fan speed : %d\n", tionGetFanSpeed());
      }
      else if (c == cmdTionDamperGet)
      {
        Serial.printf("Tion damper move : %d\n", tionGetDamper());
      }
      else if (c == cmdTionHeaterGet)
      {
        Serial.printf("Tion damper move : %d\n", tionGetHeater());
      }
      else if (c == cmdHelp) {
          Serial.println("Help:");
          Serial.println(cli.toString());
      }
  }

  if (cli.errored()) {
      CommandError cmdError = cli.getError();

      Serial.print("ERROR: ");
      Serial.println(cmdError.toString());

      if (cmdError.hasCommand()) {
          Serial.print("Did you mean \"");
          Serial.print(cmdError.getCommand().toString());
          Serial.println("\"?");
      }
  }

}

#include <Arduino.h>

#include <IotWebConf.h>
#include <IotWebConfMultipleWifi.h>

#include "tiono2.h"

// -- Initial name of the Thing. Used e.g. as SSID of the own Access Point.
const char thingName[] = "testThing";

// -- Initial password to connect to the Thing, when it creates an own Access Point.
const char wifiInitialApPassword[] = "smrtTHNG8266";

#define STRING_LEN 128
#define NUMBER_LEN 32

// -- Configuration specific key. The value should be modified if config structure was changed.
#define CONFIG_VERSION "tion.230312"

// -- Status indicator pin.
//      First it will light up (kept LOW), on Wifi connection it will blink,
//      when connected to the Wifi it will turn off (kept HIGH).
#define STATUS_PIN LED_BUILTIN



#define STACK_SIZE 4096
#define INPUT_PIN 19
#define OUTPUT_PIN 16

struct PulseQueueItem
{
    unsigned int cycle; // when did it happen
    byte newLevel; // raise = 1, fall = 0
};


static xQueueHandle signal_queue = NULL;
unsigned int last_cycle = 0;

TaskHandle_t xHandle_task_write_data = NULL;


const uint32_t ONE_SYMBOL_PERIOD_US = 5000;
const uint32_t LONG_PULSE = 3500; // 70
const uint32_t SHORT_PULSE = 1500;  // 30

const uint32_t SHORT_PULSE_MAX = ONE_SYMBOL_PERIOD_US * (30 + 5) / 100; // 1750
const uint32_t SHORT_PULSE_MIN = ONE_SYMBOL_PERIOD_US * (30 - 5) / 100; // 1250
const uint32_t LONG_PULSE_MAX  = ONE_SYMBOL_PERIOD_US * (70 + 5) / 100; // 3750
const uint32_t LONG_PULSE_MIN  = ONE_SYMBOL_PERIOD_US * (70 - 5) / 100; // 3250

const uint32_t INIT_PAUSE_MIN  = ONE_SYMBOL_PERIOD_US * 2;        // 10000
const uint32_t INIT_PAUSE_MAX  = ONE_SYMBOL_PERIOD_US * 2 + 1000; // 11000

const uint32_t DATA_PAUSE_MIN  = ONE_SYMBOL_PERIOD_US * 11;       // 55000
const uint32_t DATA_PAUSE_MAX  = ONE_SYMBOL_PERIOD_US * 24;       // 95000


//const uint32_t LONG_PULSE = 3350; // 67
//const uint32_t SHORT_PULSE = 1650;  // 33
const uint32_t PB_SHORT_PULSE_MAX = ONE_SYMBOL_PERIOD_US * (33 + 5) / 100; // 1900
const uint32_t PB_SHORT_PULSE_MIN = ONE_SYMBOL_PERIOD_US * (33 - 5) / 100; // 1400
const uint32_t PB_LONG_PULSE_MAX  = ONE_SYMBOL_PERIOD_US * (67 + 5) / 100; // 3600
const uint32_t PB_LONG_PULSE_MIN  = ONE_SYMBOL_PERIOD_US * (67 - 5) / 100; // 3100

const uint32_t PB_DATA_PAUSE_MIN  = ONE_SYMBOL_PERIOD_US * 30 - ONE_SYMBOL_PERIOD_US * 30 / 100 * 20;       // 55000
const uint32_t PB_DATA_PAUSE_MAX  = ONE_SYMBOL_PERIOD_US * 30 + ONE_SYMBOL_PERIOD_US * 30 / 100 * 20;       // 95000


enum PacketStatus status_paket = UNKNOWN;
enum PacketStatus MAKE_BIT_STATUS = UNKNOWN;
enum PacketStatus pulse_len = UNKNOWN;

uint32_t tion_data = 0;
uint8_t tion_data_len = 0;
uint32_t tion_data_last = 0;

uint8_t tion_byte;

uint8_t send_data_num_bits = 0;
uint8_t bit_is_send = 0;


static esp_timer_handle_t timer_period = NULL;
static esp_timer_handle_t timer_bit = NULL;
static esp_timer_handle_t timer_start_write = NULL;

// Буфер под служебные данные задачи
static StaticTask_t xTaskBuffer;
// Буфер под стек задачи
static StackType_t xStack[STACK_SIZE];




static void IRAM_ATTR isrSignalChange(void* arg);
void signal_exec(void *pvParameters);
int IRAM_ATTR gpio_get_level_IRAM(int gpio_num);
void IRAM_ATTR gpio_set_level_IRAM(int gpio_num, int level);
uint8_t hmi_get_fan_speed(int fan_mask);
uint8_t pb_get_fan_speed(int fan_mask);
void tionHMIRead(bool StatusToPin, int len_t, int NeedProc = 1);
void tionHMIPulseCalc(bool StatusToPin, int len_t);
void tionPBRead(bool StatusToPin, int len_t, int NeedProc = 1);
void tionPBPulseCalc(bool StatusToPin, int len_t);
void send_data(uint32_t data, uint8_t *bit_number);
void task_write_data(void *pvParameters);

static void timer_callback(void *args);
static void timer_start_write_callback(void *arg);
uint32_t input_status = 0;


// -- Method declarations.
void handleRoot();
// -- Callback methods.
bool formValidator(iotwebconf::WebRequestWrapper* webRequestWrapper);

DNSServer dnsServer;
WebServer server(80);

IotWebConf iotWebConf(thingName, &dnsServer, &server, wifiInitialApPassword, CONFIG_VERSION);

iotwebconf::ChainedWifiParameterGroup chainedWifiParameterGroups[] = {
  iotwebconf::ChainedWifiParameterGroup("wifi1"),
  iotwebconf::ChainedWifiParameterGroup("wifi2"),
  iotwebconf::ChainedWifiParameterGroup("wifi3")
};

iotwebconf::MultipleWifiAddition multipleWifiAddition(
  &iotWebConf,
  chainedWifiParameterGroups,
  sizeof(chainedWifiParameterGroups)  / sizeof(chainedWifiParameterGroups[0]));

iotwebconf::OptionalGroupHtmlFormatProvider optionalGroupHtmlFormatProvider;


void setup() {

  Serial.begin(115200);
  Serial.println();
  Serial.println("Starting up...");

//-----------------------------------------------------------------------
//-----------------------------------------------------------------------
//-----------------------------------------------------------------------

  // Создаем входящую очередь задачи
  signal_queue = xQueueCreate(32, sizeof(struct PulseQueueItem));

  xTaskCreatePinnedToCore(signal_exec, "signal_exec", 4096, NULL, 5, NULL, 1);

  gpio_pad_select_gpio(OUTPUT_PIN);
  gpio_set_direction((gpio_num_t)OUTPUT_PIN, GPIO_MODE_OUTPUT_OD); //GPIO_MODE_OUTPUT_OD - выход в режиме открытого стока
  gpio_set_pull_mode((gpio_num_t)OUTPUT_PIN, GPIO_FLOATING);    // GPIO_FLOATING - подтягивающий резистор отключен
  gpio_set_level_IRAM(OUTPUT_PIN, 1);


  gpio_pad_select_gpio(INPUT_PIN);
	gpio_set_direction((gpio_num_t)INPUT_PIN, GPIO_MODE_INPUT);   // GPIO_MODE_INPUT – порт работает только на вход
	gpio_set_pull_mode((gpio_num_t)INPUT_PIN, GPIO_PULLUP_ONLY);  // GPIO_PULLUP_ONLY – подтяжка к питанию +3,3В
	
  esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
	if (err  != ESP_OK && err  != ESP_ERR_INVALID_STATE)          // ESP_ERR_INVALID_STATE -> already initialized
	{
		Serial.printf("Error installing isr, %d\n", err);
		//return false;
	}

  err = gpio_isr_handler_add((gpio_num_t)INPUT_PIN, isrSignalChange, NULL); // Регистрируем обработчик прерывания при изменении сигнала
	if (err != ESP_OK)
	{
		Serial.printf("Error adding isr handler, %d\n", err);
		//return false;
	}

  gpio_set_intr_type((gpio_num_t)INPUT_PIN, GPIO_INTR_ANYEDGE); // GPIO_INTR_ANYEDGE – генерация события по любому изменению сигнала
	gpio_intr_enable((gpio_num_t)INPUT_PIN);                      // Разрешаем прерывания




  // Настраиваем параметры таймера
  esp_timer_create_args_t config = {
    .callback = timer_callback,        // Указатель на функцию обратного вызова для таймера
    .arg = (int*)0,                       // Какие-либо аргументы, которые можно передать в callback
    .dispatch_method = ESP_TIMER_TASK, // Обработчик будет вызыван из задачи (другой вариант - из ISR)
    //.skip_unhandled_events = false     // Если какое-либо срабатывание таймера было пропущено, то обработать его в любом случае
    .name = "timer_period"              // Условное название таймера, ни на что не влияет
  }; 


  // Создаем таймер
  esp_timer_create(&config, &timer_period);
  if (timer_period == NULL) {
  //  ESP_LOGE("main", "Failed to timer create");
    return;
  };


  config = {
    .callback = timer_callback,        // Указатель на функцию обратного вызова для таймера
    .arg = (int*)1,                       // Какие-либо аргументы, которые можно передать в callback
    .dispatch_method = ESP_TIMER_TASK, // Обработчик будет вызыван из задачи (другой вариант - из ISR)
    //.skip_unhandled_events = false     // Если какое-либо срабатывание таймера было пропущено, то обработать его в любом случае
    .name = "timer_bit"               // Условное название таймера, ни на что не влияет
  }; 


  // Создаем таймер
  esp_timer_create(&config, &timer_bit);
  if (timer_bit == NULL) {
  //  ESP_LOGE("main", "Failed to timer create");
    return;
  };

  input_status = 1;
  gpio_set_level_IRAM((gpio_num_t)OUTPUT_PIN,  input_status);

  config = {
    .callback = timer_start_write_callback, // Указатель на функцию обратного вызова для таймера
    .arg = NULL,                            // Какие-либо аргументы, которые можно передать в callback
    .dispatch_method = ESP_TIMER_TASK,      // Обработчик будет вызыван из задачи (другой вариант - из ISR)
    //.skip_unhandled_events = false        // Если какое-либо срабатывание таймера было пропущено, то обработать его в любом случае
    .name = "timer_start_write"             // Условное название таймера, ни на что не влияет
  }; 


  // Создаем таймер
  esp_timer_create(&config, &timer_start_write);
  if (timer_start_write == NULL) {
  //  ESP_LOGE("main", "Failed to timer create");
    return;
  };


  // Запускаем таймер в периодическом режиме с интервалом 3 секунды
  //esp_timer_start_periodic(_timer, 100);
  //ESP_LOGI("main", "Software timer stated");


//-----------------------------------------------------------------------
//-----------------------------------------------------------------------
//-----------------------------------------------------------------------



  iotWebConf.setStatusPin(STATUS_PIN);
  //iotWebConf.setConfigPin(CONFIG_PIN);

  // -- Initializing the configuration.
  multipleWifiAddition.init();
  // -- Note: multipleWifiAddition.init() calls setFormValidator, that
  // overwrites existing formValidator setup. Thus setFormValidator
  // should be called _after_ multipleWifiAddition.init() .
  iotWebConf.setFormValidator(&formValidator);
  iotWebConf.setHtmlFormatProvider(&optionalGroupHtmlFormatProvider);
  iotWebConf.init();

  // -- Set up required URL handlers on the web server.
  server.on("/", handleRoot);
  server.on("/config", []{ iotWebConf.handleConfig(); });
  server.onNotFound([](){ iotWebConf.handleNotFound(); });

  Serial.println("Ready.");











  bit_is_send = 1;
  send_data_num_bits = 23;



  // Запуск задачи с статическим выделением памяти
  xHandle_task_write_data = xTaskCreateStaticPinnedToCore(task_write_data, "task_write_data", STACK_SIZE, NULL, 5, xStack, &xTaskBuffer, 1);
  // Проверим, создалась ли задача
  if (xHandle_task_write_data == NULL) {
    Serial.println("task_write_data : Failed to task create");
  };
  //vTaskSuspend(xHandle_task_write_data);






}

void loop() {

  // -- doLoop should be called as frequently as possible.
  iotWebConf.doLoop();
}


void task_write_data(void *pvParameters)
{
  // Организуем бесконечный цикл
  while(1) {

    //Serial.printf("send_data_num_bits = %d , bit_is_send = %d \n", send_data_num_bits,  bit_is_send);
    while (send_data_num_bits > 0)
    {
      if (bit_is_send == 1)
      {
        send_data_num_bits = send_data_num_bits - 1; 
        //send_data(0x07FF99, &send_data_num_bits);  // ничего не делаем, все выключено
        send_data(0x07FFB1, &send_data_num_bits);  // Вентилятор на третьей скорости
        //send_data(0x07B399, &send_data_num_bits);  // Инициализация
      }
    }
    
    if (send_data_num_bits == 0 && bit_is_send == 1)
    { 
      bit_is_send = 0;
      esp_timer_stop(timer_bit);
      esp_timer_stop(timer_period);
      esp_timer_stop(timer_start_write);
      //Serial.println("-------------------------------------------TASK PAUSE-----------------------------------------------");

      esp_timer_start_once(timer_bit, SHORT_PULSE); // По завершениию передачи нужно поднять уровень коротким
      esp_timer_start_once(timer_start_write, 80000);
      // Приостановка задачей самой себя.
      vTaskSuspend(xHandle_task_write_data);

    }

  };
  // Сюда мы не должны добраться никогда. Но если "что-то пошло не так" - нужно всё-таки удалить задачу из памяти
  vTaskDelete(NULL);
}




void send_data(uint32_t data, uint8_t *bit_number)
{
  uint8_t data_bit;

  data_bit = (data >> *bit_number) & 0x01;

  //Serial.printf("BIT : %d \n", data_bit);

  bit_is_send = 0;
  esp_timer_stop(timer_bit);
  esp_timer_stop(timer_period);

  esp_timer_start_once(timer_period, ONE_SYMBOL_PERIOD_US);
  if (data_bit)
  {
    esp_timer_start_once(timer_bit, SHORT_PULSE);
  } else
  {
    esp_timer_start_once(timer_bit, LONG_PULSE);
  }

}

/**
 * Handle web requests to "/" path.
 */
void handleRoot()
{
  // -- Let IotWebConf test and handle captive portal requests.
  if (iotWebConf.handleCaptivePortal())
  {
    // -- Captive portal request were already served.
    return;
  }
  String s = "<!DOCTYPE html><html lang=\"en\"><head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1, user-scalable=no\"/>";
  s += "<title>IotWebConf 14 Group chain</title></head><body><div>Status page of ";
  s += iotWebConf.getThingName();
  s += ".</div>";

/*
  ActionGroup* group = &actionGroup1;
  while(group != nullptr)
  {
    if (group->isActive())
    {
      s += "<div>Action:</div>";
      s += "<ul>";
      s += "<li>Action type: ";
      s += group->actionTypeValue;
      s += "<li>MQTT topic: ";
      s += group->mqttTopicValue;
      s += "<li>MQTT message pattern: ";
      s += group->mqttMsgPatternValue;
      s += "<li>Delay (secs): ";
      s += atoi(group->delaySecsValue);
      s += "</ul>";
    }
    group = (ActionGroup*)group->getNext();
  }
*/

  s += "Go to <a href='config'>configure page</a> to change values.";
  s += "</body></html>\n";

  server.send(200, "text/html", s);
}


bool formValidator(iotwebconf::WebRequestWrapper* webRequestWrapper)
{
  Serial.println("Validating form.");
  // -- Note: multipleWifiAddition.formValidator() should be called, as
  // we have override this setup.
  bool valid = multipleWifiAddition.formValidator(webRequestWrapper);

/*
  int l = webRequestWrapper->arg(stringParam.getId()).length();
  if (l < 3)
  {
    stringParam.errorMessage = "Please provide at least 3 characters for this test!";
    valid = false;
  }
*/
  return valid;
}



void IRAM_ATTR gpio_set_level_IRAM(int gpio_num, int level)
{
	if (gpio_num < 32)
	{
		if (level)
		{
			GPIO.out_w1ts = 1 << gpio_num;
		}
		else
		{
			GPIO.out_w1tc = 1 << gpio_num;
		}
	}
	else
	{
		if (level)
		{
			GPIO.out1_w1ts.data = 1 << (gpio_num - 32);
		}
		else
		{
			GPIO.out1_w1tc.data = 1 << (gpio_num - 32);
		}
	}
}

int IRAM_ATTR gpio_get_level_IRAM(int gpio_num)
{
	if (gpio_num < 32)
	{
		return (GPIO.in >> gpio_num) & 0x1;
	}
	else
	{
		return (GPIO.in1.data >> (gpio_num - 32)) & 0x1;
	}
}

// Функция обратного вызова таймера
static void timer_callback(void *args)
{
  // Это не обработчик прерываний, поэтому можно использовать ESP_LOGx
  gpio_set_level_IRAM((gpio_num_t)OUTPUT_PIN,  (int)args);
  //Serial.println((int)args);
  if ((int)args == 0)
    bit_is_send = 1;
}


static void timer_start_write_callback(void *args)
{
  // Это не обработчик прерываний, поэтому можно использовать ESP_LOGx
  //Serial.println("-------------------------------------------timer_start_write_callback-----------------------------------------------");
  send_data_num_bits = 23;
  bit_is_send = 1;
  gpio_set_level_IRAM(OUTPUT_PIN, 0);
  vTaskResume( xHandle_task_write_data );
}


// Функция задачи оработки сигнала
void signal_exec(void *pvParameters)
{
  struct PulseQueueItem item;

  for(;;) {
    // Ждем события нажатия кнопки в очереди
    if (xQueueReceive(signal_queue, &item, portMAX_DELAY)) {
      //Serial.printf("level : %d ; long : %d \n", item.newLevel, int(item.cycle - last_cycle)/240);

      //tionHMIPulseCalc(item.newLevel, int((item.cycle - last_cycle)/240));
      //tionHMIRead(item.newLevel, int((item.cycle - last_cycle)/240), 1);

      tionPBPulseCalc(item.newLevel, int((item.cycle - last_cycle)/240));
      tionPBRead(item.newLevel, int((item.cycle - last_cycle)/240), 1);

      last_cycle = item.cycle;


    };
  };
  vTaskDelete(NULL);
}

// Обработчик прерывания по изменению сигнала
static void IRAM_ATTR isrSignalChange(void* arg)
{
  // Переменные для переключения контекста
  BaseType_t xHigherPriorityTaskWoken = pdFALSE;
  struct PulseQueueItem item;
  
  item.cycle = xthal_get_ccount();
  item.newLevel = (bool)gpio_get_level_IRAM(INPUT_PIN);

  // Отправляем в очередь задачи событие "Изменение фронта"
  xQueueSendFromISR(signal_queue, &item, &xHigherPriorityTaskWoken);
  if (xHigherPriorityTaskWoken)
	{
		portYIELD_FROM_ISR();
	}
}

uint8_t hmi_get_fan_speed(int fan_mask)
{
  uint8_t fan_speed = 0xFF;

  if (fan_mask == HMI_FAN_SPEED_0)
    fan_speed = 0;
  else if (fan_mask == HMI_FAN_SPEED_1)
    fan_speed = 1;
  else if (fan_mask == HMI_FAN_SPEED_2)
    fan_speed = 2;
  else if (fan_mask == HMI_FAN_SPEED_3)
    fan_speed = 3;
  else if (fan_mask == HMI_FAN_SPEED_4)
    fan_speed = 4;
  else
    fan_speed = fan_mask;

  return fan_speed;
}

uint8_t pb_get_fan_speed(int fan_mask)
{
  uint8_t fan_speed = 0xFF;

  if (fan_mask == PB_FAN_SPEED_0)
    fan_speed = 0;
  else if (fan_mask == PB_FAN_SPEED_1)
    fan_speed = 1;
  else if (fan_mask == PB_FAN_SPEED_2)
    fan_speed = 2;
  else if (fan_mask == PB_FAN_SPEED_3)
    fan_speed = 3;
  else if (fan_mask == PB_FAN_SPEED_4)
    fan_speed = 4;
  else
    fan_speed = fan_mask;

  return fan_speed;
}

void tionHMIRead(bool StatusToPin, int len_t, int NeedProc)
{

  uint8_t tion_heater_power = 0;

  if (status_paket == PRE_START_DATA && NeedProc)
  {
    Serial.printf("%d : %d : %s \n", StatusToPin, len_t, "PRE_START_DATA");
    NeedProc = 0;
  }
  else if (status_paket == START_DATA && NeedProc)
  {
    Serial.printf("%d : %d : %s \n", StatusToPin, len_t, "START_DATA");
    NeedProc = 0;
  }
  else if (status_paket == HALF_BIT && NeedProc)
  {
    if (MAKE_BIT_STATUS == UNKNOWN)
    {
      MAKE_BIT_STATUS = F_HALF_BIT;
    } 
    else if (MAKE_BIT_STATUS == F_HALF_BIT)
    {
      MAKE_BIT_STATUS = L_HALF_BIT;
    }
    else if (MAKE_BIT_STATUS == L_HALF_BIT)
    {
      MAKE_BIT_STATUS = F_HALF_BIT;
    }

    //Serial.printf("%d : %d : %s \n", StatusToPin, len_t, "HALF_BIT");

    if (MAKE_BIT_STATUS == L_HALF_BIT && pulse_len == PULSE_LONG)
    {
      tion_data = tion_data << 1;
      tion_data = tion_data | 0x01;
      tion_data_len++;
      //Serial.printf("%d : %d : %s \n", 1, len_t, "BIT");
    }
    if (MAKE_BIT_STATUS == L_HALF_BIT && pulse_len == PULSE_SHORT)
    {
      tion_data = tion_data << 1;
      tion_data = tion_data | 0x00;
      tion_data_len++;
      //Serial.printf("%d : %d : %s \n", 0, len_t, "BIT");
    }

    if ((tion_data_len == 23) && (tion_data_last<<9 != tion_data<<9) && (tion_data_last<<9 != (~tion_data)<<9))
    {
      
      Serial.printf("DATA SRC: %02X %02X %02X\n", (tion_data & 0x00FF0000) >> 16, (tion_data & 0x0000FF00) >> 8, (tion_data & 0x000000FF) );

      if ((tion_data >> 16) == 0x00000007 || (tion_data >> 16) == 0x00000078) // Это какие то данные их нужно обработать...
      {
        
        if ((tion_data >> 16) == 0x00000078)
        {
          tion_data = ~tion_data;
        }
        tion_byte = (tion_data & 0x000000FF);
        tion_heater_power = (int)0x0F - ((tion_data & 0x00000F00)>>8);
        Serial.printf("FAN : %d; DAMPER : %s; HEATER : %s; HEATER POWER: %d \n", hmi_get_fan_speed((tion_byte & 0x78)>>3), (tion_byte & 0x03) == 1 ? "OFF" : "ON", (tion_byte & 0x84) == 0x80 ? "OFF" : "ON", tion_heater_power);
      }
      else if (  (tion_data == 0x07B399) || (tion_data == 0x784C66)  // Похоже на инициализацию всегда первые 12 пакетов после включения
              || (tion_data == 0x079399) || (tion_data == 0x786C66)
              )
      { // 07 B3 99  // 78 4C 66 - шторка нормально закрыта         // Отключение питание в режиме сна
        // 07 93 99  // 78 6C 66
        Serial.printf("INITIALIZATION... (%02X %02X %02X) \n", (tion_data & 0x00FF0000) >> 16, (tion_data & 0x0000FF00) >> 8, (tion_data & 0x000000FF) );
      }
      else if ((tion_data == 0x07939A) || (tion_data == 0x786C65))
      { // 07 93 9A  // 78 6C 65 - шторка не была закрыта до конца  // Отключение питания во время работы
        Serial.printf("INITIALIZATION... (The damper was not closed when the power was turned off) \n");
      }
      else if ((tion_data == 0x07B39A) || (tion_data == 0x784C65))
      { // 07 B3 9A  // 78 4C 65 - шторка не была открыта до конца  // Отключение питания во время работы
        Serial.printf("INITIALIZATION... (The damper was not closed when the power was turned off) \n");
      }
      else // необработанные команды
      {

        //  70 00 CC  -- Скорость 4
        //  70 00 9C  -- Скорость 3
        //  70 00 AC  -- Скорость 2
        //  70 00 DC  -- Скорость 1


        Serial.printf("DATA UNK: %02X %02X %02X\n", (tion_data & 0x00FF0000) >> 16, (tion_data & 0x0000FF00) >> 8, (tion_data & 0x000000FF));
      }

      tion_data_len = 0;
      tion_data_last = tion_data;
      tion_data = 0;
    }

    NeedProc = 0;
  }
  else if (status_paket == INIT_PAUSE && NeedProc)
  {
    //Serial.printf("%d : %d : %s \n", StatusToPin, len_t, "INIT_PAUSE");
    tion_data_len = 0;
    tion_data = 0;
    NeedProc = 0;
  }
  else if (status_paket == DATA_PAUSE && NeedProc)
  { 
    //Serial.printf("%d : %d : %s \n", StatusToPin, len_t, "DATA_PAUSE");
    tion_data_len = 0;
    tion_data = 0;
    NeedProc = 0;
  }
  else if (status_paket == UNKNOWN && NeedProc)
  {
    Serial.printf("%d : %d : %s \n", StatusToPin, len_t, "UNKNOWN");
    NeedProc = 0;
  }

}

void tionPBRead(bool StatusToPin, int len_t, int NeedProc)
{
  if (status_paket == START_DATA && NeedProc)
  {
//    logStream().printf("%d : %d : %s \n", StatusToPin, len_t, "START_DATA");
    NeedProc = 0;
  }
  else if (status_paket == HALF_BIT && NeedProc)
  {
    if (MAKE_BIT_STATUS == UNKNOWN)
    {
      MAKE_BIT_STATUS = F_HALF_BIT;
    } 
    else if (MAKE_BIT_STATUS == F_HALF_BIT)
    {
      MAKE_BIT_STATUS = L_HALF_BIT;
    }
    else if (MAKE_BIT_STATUS == L_HALF_BIT)
    {
      MAKE_BIT_STATUS = F_HALF_BIT;
    }

//    logStream().printf("%d : %d : %s \n", StatusToPin, len_t, "HALF_BIT");

    if (MAKE_BIT_STATUS == L_HALF_BIT && pulse_len == PULSE_LONG)
    {
      tion_data = tion_data << 1;
      tion_data = tion_data | 0x01;
      tion_data_len++;
    //  logStream().printf("%d : %d : %s \n", 1, len_t, "BIT");
    }
    if (MAKE_BIT_STATUS == L_HALF_BIT && pulse_len == PULSE_SHORT)
    {
      tion_data = tion_data << 1;
      tion_data = tion_data | 0x00;
      tion_data_len++;
    //  logStream().printf("%d : %d : %s \n", 0, len_t, "BIT");
    }
    NeedProc = 0;
  }
  else if (status_paket == DATA_END && NeedProc)
  {
    //logStream().printf("%d : %d : %s \n", StatusToPin, len_t, "DATA_END");
    if(tion_data_len == 8)
    {
      //logStream().printf("%s : %02X\n", "TION DATA", tion_data);

      if (tion_data > 0x80)
        {
          tion_byte = tion_data & 0x000000FF;
        } 
        else
        {
          tion_byte = ~(tion_data & 0x000000FF);
        }

        Serial.printf("FAN : %d; DAMPER : %s; OTHER : %d\n", pb_get_fan_speed((tion_byte & 0x78)>>3), (tion_byte & 0x03) == 1 ? "OFF" : "ON", (tion_byte & 0x84));
    }

    tion_data_len = 0;
    tion_data = 0;
    NeedProc = 0;
  }
  else if (status_paket == DATA_PAUSE && NeedProc)
  { 
    //logStream().printf("%d : %d : %s \n", StatusToPin, len_t, "DATA_PAUSE");
    tion_data_len = 0;
    tion_data = 0;
    NeedProc = 0;
  }
  else if (status_paket == UNKNOWN && NeedProc)
  {
    Serial.printf("%d : %d : %s \n", StatusToPin, len_t, "UNKNOWN");
    NeedProc = 0;
  }

}

void tionHMIPulseCalc(bool StatusToPin, int len_t )
{
    
    if (len_t > ONE_SYMBOL_PERIOD_US && status_paket == UNKNOWN && StatusToPin == LOW)  // Ищим начало пакета данных
    { 
      status_paket = PRE_START_DATA;
      pulse_len = UNKNOWN;
    }
    else if (len_t > ONE_SYMBOL_PERIOD_US && status_paket == PRE_START_DATA && StatusToPin == HIGH)  // Ищим начало пакета данных
    { 
      status_paket = START_DATA;
      pulse_len = UNKNOWN;
    }
    else if (len_t > SHORT_PULSE_MIN && len_t < SHORT_PULSE_MAX && (status_paket == START_DATA || status_paket == HALF_BIT || status_paket == INIT_PAUSE || status_paket == DATA_PAUSE || status_paket == PRE_START_DATA))
    {
      status_paket = HALF_BIT;
      pulse_len = PULSE_SHORT;
    }
    else if (len_t > LONG_PULSE_MIN && len_t < LONG_PULSE_MAX && (status_paket == START_DATA || status_paket == HALF_BIT || status_paket == INIT_PAUSE || status_paket == DATA_PAUSE || status_paket == PRE_START_DATA))
    {
      status_paket = HALF_BIT;
      pulse_len = PULSE_LONG;
    }
    else if (len_t > INIT_PAUSE_MIN && len_t < INIT_PAUSE_MAX && status_paket == HALF_BIT && StatusToPin == LOW)
    {
      status_paket = INIT_PAUSE;
      pulse_len = UNKNOWN;
    }
    else if (len_t > DATA_PAUSE_MIN && len_t < DATA_PAUSE_MAX && status_paket == HALF_BIT)
    {
      status_paket = DATA_PAUSE;
      pulse_len = UNKNOWN;
    }
    else
    {
      status_paket = UNKNOWN;
      pulse_len = UNKNOWN;
    }

}

void tionPBPulseCalc(bool StatusToPin, int len_t)
{
    
    if (len_t > PB_DATA_PAUSE_MAX && (status_paket == UNKNOWN || status_paket == DATA_END) && StatusToPin == LOW)  // Ищим начало пакета данных
    { 
      status_paket = START_DATA;
      pulse_len = UNKNOWN;
    }
    else if (len_t > PB_SHORT_PULSE_MIN && len_t < PB_SHORT_PULSE_MAX && (status_paket == START_DATA || status_paket == HALF_BIT || status_paket == DATA_PAUSE))
    {
      status_paket = HALF_BIT;
      pulse_len = PULSE_SHORT;
    }
    else if (len_t > PB_LONG_PULSE_MIN && len_t < PB_LONG_PULSE_MAX && (status_paket == START_DATA || status_paket == HALF_BIT || status_paket == DATA_PAUSE))
    {
      status_paket = HALF_BIT;
      pulse_len = PULSE_LONG;
    }
    else if (len_t > PB_DATA_PAUSE_MIN && len_t < PB_DATA_PAUSE_MAX && (status_paket == DATA_END || status_paket == UNKNOWN) )
    {
      status_paket = DATA_PAUSE;
      pulse_len = UNKNOWN;
    }
    else if (len_t > INIT_PAUSE_MIN && len_t < INIT_PAUSE_MAX && status_paket == HALF_BIT && StatusToPin == HIGH)
    {
      status_paket = DATA_END;
      pulse_len = UNKNOWN;
      //тут нужно запустить задачу с новыми данными
      //erial.println("-------------------------------------------TASK TIMER START-----------------------------------------------");
      esp_timer_start_once(timer_start_write, 20000);
    }
    else
    {
      status_paket = UNKNOWN;
      pulse_len = UNKNOWN;
    }

}
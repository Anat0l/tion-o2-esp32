#include "tiono2.h"

#define BYTE_TO_BINARY_PATTERN "%c%c %c%c %c%c %c%c"
#define BYTE_TO_BINARY(byte)  \
  ((byte) & 0x80 ? '1' : '0'), \
  ((byte) & 0x40 ? '1' : '0'), \
  ((byte) & 0x20 ? '1' : '0'), \
  ((byte) & 0x10 ? '1' : '0'), \
  ((byte) & 0x08 ? '1' : '0'), \
  ((byte) & 0x04 ? '1' : '0'), \
  ((byte) & 0x02 ? '1' : '0'), \
  ((byte) & 0x01 ? '1' : '0') 


uint32_t input_status = 0;
uint8_t send_data_num_bits = 0;
uint8_t bit_is_send = 0;

uint8_t g_tion_byte = 0;

static const char *Tion_TAG = "TionO2";

static intr_handle_t timer_period = NULL;               // Указатель на таймер формирования периода сигнала
static intr_handle_t timer_bit = NULL;                  // Указатель на таймер формирования полупериода/бита сигнала
static esp_timer_handle_t timer_start_write = NULL;     // Указатель на таймер формирования пайзы между пакетами данных


static xQueueHandle tion_signal_queue = NULL;           // Очередь данных - Изменении сигнала
static TaskHandle_t xHandle_task_write_data = NULL;     // Указатель на задачу передачи пакета данных

static StackType_t xStack[STACK_SIZE];                  // Буфер под стек задачи
static StaticTask_t xTaskBuffer;                        // Буфер под служебные данные задачи

struct TionParametrWork TionParametrsSet;               // Для установки параметров / утановка настроек
struct TionParametrWork TionParametrsGet;               // Для получения параметров / текущии настройки 


static void IRAM_ATTR timer_callback(void *args);       // Обработчик таймера передачи бита данных
static void timer_start_write_callback(void *args);     // Обработчик таймера формирования паузы между пакетами

static void IRAM_ATTR isrSignalChange(void* arg);       // Обработчик прерывания по изменению сигнала

void tionPBPulseCalc(bool StatusToPin, int len_t, enum PacketStatus *status_paket, enum PacketStatus *pulse_len);
void tionPBRead(bool StatusToPin, int len_t, int NeedProc, enum PacketStatus status_paket, enum PacketStatus pulse_len, enum PacketStatus *MAKE_BIT_STATUS, uint32_t *tion_data, uint8_t *tion_data_len);

void send_data(uint32_t data, uint8_t *bit_number, bool invert);

void pb_signal_change(void *pvParameters);              // Обработчик изменения сигнала
void task_write_data(void *pvParameters);               // Обработчик задачи передачи пакета данных

void (*callbackFunc)(struct TionParametrWork TionParametr);

void setCallbackFunc(void (*func) (struct TionParametrWork TionParametr))
{
 callbackFunc=func;
}

struct TionParametrWork tionGetParametrs()
{
  struct TionParametrWork TionParametrs = TionParametrsGet;
  return TionParametrs;
}

unsigned int tionGetFanSpeed()
{
  return TionParametrsGet.fan;
}

void tionSetFanSpeed(unsigned int fanSpeed)
{
  TionParametrsSet.fan = fanSpeed;
}

unsigned int tionGetDamper()
{
  return TionParametrsGet.damper;
}

void tionSetDamper(unsigned int damper)
{
  TionParametrsSet.damper = damper;
}

unsigned int tionGetHeater()
{
  return TionParametrsGet.heater;
}

void tionSetHeater(unsigned int heater)
{
  TionParametrsSet.heater = heater;
}



void BlankFunction(){}

// Конфигурация пинов, задач, таймеров, очередей
bool tionConfiguration()
{

  callbackFunc=BlankFunction;
  TionParametrsGet.error = 0;
  TionParametrsSet.error = 0;

  esp_log_level_set(Tion_TAG, ESP_LOG_VERBOSE);
  ESP_LOGI(Tion_TAG, "Tion module loading.....");

  tion_signal_queue = xQueueCreate(32, sizeof(struct PulseQueueItem));  // Очередь на изменение сигнала
  xTaskCreatePinnedToCore(pb_signal_change, "pb_sgl_chg", 4096, NULL, 5, NULL, tskNO_AFFINITY); // Задача обработки измененного сигнала

  // Настройка пина для генерации сигнала
  gpio_pad_select_gpio(TION_OUTPUT_PIN);
  gpio_set_direction((gpio_num_t)TION_OUTPUT_PIN, GPIO_MODE_OUTPUT_OD); //GPIO_MODE_OUTPUT_OD - выход в режиме открытого стока
  //gpio_set_direction((gpio_num_t)TION_OUTPUT_PIN, GPIO_MODE_OUTPUT); // Использовать для отладки без подключения
  gpio_set_pull_mode((gpio_num_t)TION_OUTPUT_PIN, GPIO_FLOATING);    // GPIO_FLOATING - подтягивающий резистор отключен
  // После настройки нужно подять уровень
  gpio_set_level_IRAM(TION_OUTPUT_PIN, 1);

  // Настрока пина для захвата сигнала
  gpio_pad_select_gpio(TION_INPUT_PIN);
  gpio_set_direction((gpio_num_t)TION_INPUT_PIN, GPIO_MODE_INPUT);   // GPIO_MODE_INPUT – порт работает только на вход
  gpio_set_pull_mode((gpio_num_t)TION_INPUT_PIN, GPIO_PULLUP_ONLY);  // GPIO_PULLUP_ONLY – подтяжка к питанию +3,3В
	
  esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
  if (err  != ESP_OK && err  != ESP_ERR_INVALID_STATE)          // ESP_ERR_INVALID_STATE -> already initialized
  {
    ESP_LOGE(Tion_TAG, "Error installing isr, %d\n", err);
	return false;
  }

  err = gpio_isr_handler_add((gpio_num_t)TION_INPUT_PIN, isrSignalChange, NULL); // Регистрируем обработчик прерывания при изменении сигнала
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Error adding isr handler, %d\n", err);
    return false;
  }

  gpio_set_intr_type((gpio_num_t)TION_INPUT_PIN, GPIO_INTR_ANYEDGE); // GPIO_INTR_ANYEDGE – генерация события по любому изменению сигнала
  gpio_intr_enable((gpio_num_t)TION_INPUT_PIN);                      // Разрешаем прерывания
  
  ESP_LOGI(Tion_TAG, "Pins and interrupts configured");

  // Натройка таймеров для генерации сигнала

  // Настраиваем параметры таймера
  timer_config_t config1_1 = {
    .alarm_en = TIMER_ALARM_EN,         // Разрешить генерацию тревожного события (прерывания) по переполнению счетчика
    .counter_en = TIMER_PAUSE,          // При создании таймера он будет "поставлен на паузу", его нужно позже запустить вручную
    .intr_type = TIMER_INTR_LEVEL,      // Будет срабатывать когда досчитает до значения "alarm"
    .counter_dir = TIMER_COUNT_UP,      // Нормальное направление счета (вверх / на увеличение)
    .auto_reload = TIMER_AUTORELOAD_DIS, // Выключить автоматическую перезагрузку: чип не перезапустит счетчик после тревожного события
    .divider = 80,                      // Задаем параметры предделителя (80 = минимальный интервал 1 микросекунда)
  }; // default clock source is APB
  timer_init(TIMER_GROUP_1, TIMER_0, &config1_1);

  /* Настраиваем НАЧАЛЬНОЕ значение счетчика
  // Счетчик таймера начнёт свой счет со значения, указанного ниже. 
  // Если установлено auto_reload, это значение будет также автоматически устанавливаться при тревоге
  */
  timer_set_counter_value(TIMER_GROUP_1, TIMER_0, 0);

  /* Настраиваем ПОРОГОВОЕ значение счетчика, при достижении которого будет сгенерировано событие тревоги
  // Значение задается в TIMER_BASE_CLK / TIMER_DIVIDER, то есть в нашем случае это: 80 MHz / 80 = 1MHz или 1 микросекунда
  // В нашаем случае это ONE_SYMBOL_PERIOD_US
  */
  //timer_set_alarm_value(TIMER_GROUP_1, TIMER_0, ONE_SYMBOL_PERIOD_US);

  /* Регистрация функции обратного вызова, будет выполняться при каждом срабатывании таймера
  */
  //timer_isr_callback_add(TIMER_GROUP_1, TIMER_0, timer_callback, (int*)0, 0);  // данная функция есть только во фреймворке ESP-IDF
  timer_isr_register(TIMER_GROUP_1, TIMER_0, &timer_callback, (int*)0, 0, &timer_period);
  
  // Разрешаем прерывания для данного таймера
  timer_enable_intr(TIMER_GROUP_1, TIMER_0);

  // Запускаем таймер, запускать сразу не будем, только когда будем передавать данные
  //timer_start(TIMER_GROUP_1, TIMER_0);


  timer_init(TIMER_GROUP_1, TIMER_1, &config1_1);

  /* Настраиваем НАЧАЛЬНОЕ значение счетчика
  // Счетчик таймера начнёт свой счет со значения, указанного ниже. 
  // Если установлено auto_reload, это значение будет также автоматически устанавливаться при тревоге
  */
  timer_set_counter_value(TIMER_GROUP_1, TIMER_1, 0);

  /* Настраиваем ПОРОГОВОЕ значение счетчика, при достижении которого будет сгенерировано событие тревоги
  // Значение задается в TIMER_BASE_CLK / TIMER_DIVIDER, то есть в нашем случае это: 80 MHz / 80 = 1MHz или 1 микросекунда
  // В нашаем случаии это будут каждый раз разные значения, поэтому пропускаем. Будем устанавливать непосредственно перед запуском
  */
  //timer_set_alarm_value(TIMER_GROUP_1, TIMER_1, ONE_SYMBOL_PERIOD_US);

  /* Регистрация функции обратного вызова, будет выполняться при каждом срабатывании таймера
  */
  //timer_isr_callback_add(TIMER_GROUP_1, TIMER_0, timer_callback, (int*)0, 0);  // данная функция есть только во фреймворке ESP-IDF
  timer_isr_register(TIMER_GROUP_1, TIMER_1, &timer_callback, (int*)1, 0, &timer_bit);

  // Разрешаем прерывания для данного таймера
  timer_enable_intr(TIMER_GROUP_1, TIMER_1);


  /* Настройка таймера для формирования паузы между передачами
  // Это будет простой программный таймер
  */
  esp_timer_create_args_t config3 = {
    .callback = timer_start_write_callback, // Указатель на функцию обратного вызова для таймера
    .arg = NULL,                            // Какие-либо аргументы, которые можно передать в callback
    .dispatch_method = ESP_TIMER_TASK,      // Обработчик будет вызыван из задачи (другой вариант - из ISR)
    //.skip_unhandled_events = false        // Если какое-либо срабатывание таймера было пропущено, то обработать его в любом случае
    .name = "timer_start_write"             // Условное название таймера, ни на что не влияет
  }; 

  // Создаем таймер  для формирования паузы между передачами
  esp_timer_create(&config3, &timer_start_write);
  if (timer_start_write == NULL) {
    ESP_LOGE(Tion_TAG, "Failed to timer create: %s", config3.name);
    return false;
  };
  
  ESP_LOGI(Tion_TAG, "Timers configured");


  // Поднимание линию для готовности передавать данные
  input_status = 1;
  gpio_set_level_IRAM((gpio_num_t)TION_OUTPUT_PIN,  input_status);

  ESP_LOGI(Tion_TAG, "Data transfer readiness level set");


  bit_is_send = 1;
  send_data_num_bits = 23;


  // Задача передачи пакета данных
  xHandle_task_write_data = xTaskCreateStaticPinnedToCore(task_write_data, "tsk_wrt_data", 4096, NULL, 4, xStack, &xTaskBuffer, tskNO_AFFINITY);
  // Проверим, создалась ли задача
  if (xHandle_task_write_data == NULL) {
    ESP_LOGE(Tion_TAG, "Failed to task create: %s", "task_write_data");
    return false;
  };
  //vTaskSuspend(xHandle_task_write_data);


/*//{ В такой конфигурации задачи, контроллер зависает
  xTaskCreatePinnedToCore(task_write_data, "tsk_wrt_data", 4096, NULL, 5, &xHandle_task_write_data, 1); // Задача обработки измененного сигнала
  configASSERT( xHandle_task_write_data );
  // Use the handle to delete the task.
  if( xHandle_task_write_data != NULL )
  {
    ESP_LOGE(Tion_TAG, "Failed to task create: %s", "task_write_data");
    vTaskDelete( xHandle_task_write_data );
  }
//}*/

  ESP_LOGI(Tion_TAG, "All tasks are successfully configured!");

  return true;
}

// Установка бита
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

// Чтение бита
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


// Обработчик прерывания по изменению сигнала
static void IRAM_ATTR isrSignalChange(void* arg)
{
  // Переменные для переключения контекста
  BaseType_t xHigherPriorityTaskWoken = pdFALSE;
  struct PulseQueueItem item;
  
  item.cTime = xthal_get_ccount();
  item.newLevel = (bool)gpio_get_level_IRAM(TION_INPUT_PIN);

  //ESP_DRAM_LOGE(Tion_TAG, "Signal: %d; Time: %d; \n", item.newLevel ,item.cTime ); // радотает только при использовании С++
  // Отправляем в очередь задачи событие "Изменение фронта"
  xQueueSendFromISR(tion_signal_queue, &item, &xHigherPriorityTaskWoken);
  if (xHigherPriorityTaskWoken)
  {
    portYIELD_FROM_ISR();
  }
}

// Функция задачи оработки сигнала
void pb_signal_change(void *pvParameters)
{
  struct PulseQueueItem item;
  unsigned int tion_last_time_imp_change = 0;

  enum PacketStatus status_paket = UNKNOWN;
  enum PacketStatus pulse_len = UNKNOWN;
  enum PacketStatus MAKE_BIT_STATUS = UNKNOWN;
 
  uint32_t tion_data = 0;
  uint8_t tion_data_len = 0;

  for(;;) {
    // Ждем события изменения сигнала 
    if (xQueueReceive(tion_signal_queue, &item, portMAX_DELAY)) { // читаем данные из очереди, в нее поступили новые данные

      //tionHMIPulseCalc(item.newLevel, int((item.cycle - last_cycle)/240));
      //tionHMIRead(item.newLevel, int((item.cycle - last_cycle)/240), 1);

      tionPBPulseCalc(item.newLevel, ((item.cTime - tion_last_time_imp_change)/240), &status_paket, &pulse_len);
      tionPBRead(item.newLevel, ((item.cTime - tion_last_time_imp_change)/240), 1, status_paket, pulse_len ,&MAKE_BIT_STATUS, &tion_data, &tion_data_len);

      tion_last_time_imp_change = item.cTime;
      item.lTime = item.cTime;
    };
  };
  vTaskDelete(NULL);
}

// Функция обратного вызова таймера
static void IRAM_ATTR timer_callback(void *args)
{
  gpio_set_level_IRAM((gpio_num_t)TION_OUTPUT_PIN,  (int)args);
  
  if ((int)args == 0)
  {
    bit_is_send = 1;

    TIMERG1.int_clr_timers.t0 = 1;                  // Сброс флага прирывания таймера
    TIMERG1.hw_timer[TIMER_0].config.alarm_en = 1;  // Сброс флага alarm
    TIMERG1.hw_timer[TIMER_0].config.enable = 0;    // Выключаем таймер, как ни странно он продолжает тикать и сново вызывает прерывание по alarm
    //TIMERG1.hw_timer[TIMER_0].config.val = 0;     // Установка нового значения таймера, может произойти неожиданное завершение программы и перезагрузка
  } else 
  {
    TIMERG1.int_clr_timers.t1 = 1;                  // Сброс флага прирывания таймера
    TIMERG1.hw_timer[TIMER_1].config.alarm_en = 1;  // Сброс флага alarm
    TIMERG1.hw_timer[TIMER_1].config.enable = 0;    // Выключаем таймер, как ни странно он продолжает тикать и сново вызывает прерывание по alarm
    //TIMERG1.hw_timer[TIMER_1].config.val = 0;     // Установка нового значения таймера, может произойти неожиданное завершение программы и перезагрузка
  }
  
//  ESP_LOGI(Tion_TAG, "timer_callback end: %d", args); // тут такую функцию вызывать нельзя. Исключительно во время отладки =(
//  return false;
}

static void timer_start_write_callback(void *args)
{
  send_data_num_bits = 23;
  bit_is_send = 1;
  gpio_set_level_IRAM(TION_OUTPUT_PIN, 0);
  vTaskResume( xHandle_task_write_data );
}


/* Основная фунциия организации передачи / отправки данных
*/
void task_write_data(void *pvParameters)
{

  uint32_t magic_byte = 0x07FF00;

  unsigned int write_data = 0x07FF99; // ничего не делаем, все выключено
  //unsigned int write_data = 0x07FFB1; // Вентилятор на третьей скорости
  //unsigned int write_data = 0x07B399; // Инициализация, особо ни на что не влияет, силовая плата реагрует сразу на команды

  for(;;)  // Организуем бесконечный цикл
  {
    while (send_data_num_bits > 0)
    {
      if (bit_is_send == 1)
      {
        //ESP_LOGI(Tion_TAG, "while send_data_num_bits = %d , bit_is_send = %d", send_data_num_bits,  bit_is_send);
        send_data_num_bits = send_data_num_bits - 1;
        send_data(write_data, &send_data_num_bits, false); 
      }
    }
    
    if (send_data_num_bits == 0 && bit_is_send == 1)
    { 
      bit_is_send = 0;
      esp_timer_stop(timer_start_write);

      timer_set_counter_value(TIMER_GROUP_1, TIMER_1, 0);
      timer_set_alarm_value(TIMER_GROUP_1, TIMER_1, HMI_SHORT_PULSE);
      timer_start(TIMER_GROUP_1, TIMER_1);

      magic_byte = 0x07FF00;

      if (TionParametrsSet.heater >= 0 && TionParametrsSet.heater <= 15)
      {
      //  //tion_heater_power = (int)0x0F - ((tion_data & 0x00000F00)>>8);
        magic_byte = ((0x07FF00 >> 8) - TionParametrsSet.heater) << 8;
      }

      write_data = magic_byte + (int)hmi_set_fan_speed(TionParametrsSet.fan) 
                              + (int)(TionParametrsSet.damper == 1 ? 0x02 : 0x01) 
                              + (int)(TionParametrsSet.heater > 0 ? 0x00 : 0x80);

      //ESP_LOGI(Tion_TAG,"%s : %02X", "ALL DATA",  write_data);
      //ESP_LOGI(Tion_TAG,"%s : %02X ; %s : %02X\n ; %s : %02X", "MAIN", 0x07FF80, "FAN", hmi_set_fan_speed(TionParametrsSet.fan) , "DAMPER" , TionParametrsSet.damper == 1 ? 0x02 : 0x01);

      esp_timer_start_once(timer_start_write, 25000);  // Если силовя плата не ответит в течении 25 мс то будем повторять запрос
      // Приостановка задачей самой себя.
      vTaskSuspend(xHandle_task_write_data);
    }

  };
  // Сюда мы не должны добраться никогда. Но если "что-то пошло не так" - нужно всё-таки удалить задачу из памяти
  vTaskDelete(NULL);
}

/* Функция отправки бита данных 
*/
void send_data(uint32_t data, uint8_t *bit_number, bool invert)
{
  uint8_t data_bit;

  data_bit = (data >> *bit_number) & 0x01;

  //ESP_LOGI(Tion_TAG, "BIT : %d", data_bit);

  bit_is_send = 0;

  timer_set_counter_value(TIMER_GROUP_1, TIMER_0, 0);
  timer_set_alarm_value(TIMER_GROUP_1, TIMER_0, ONE_SYMBOL_PERIOD_US);
  timer_start(TIMER_GROUP_1, TIMER_0);

  timer_set_counter_value(TIMER_GROUP_1, TIMER_1, 0);
  if (data_bit)
  { 
    timer_set_alarm_value(TIMER_GROUP_1, TIMER_1, HMI_SHORT_PULSE);
  } else {
    timer_set_alarm_value(TIMER_GROUP_1, TIMER_1, HMI_LONG_PULSE);
  }
  timer_start(TIMER_GROUP_1, TIMER_1);
}

void tionPBPulseCalc(bool StatusToPin, int len_t, enum PacketStatus *status_paket, enum PacketStatus *pulse_len)
{
    if (len_t > PB_DATA_PAUSE_MAX && (*status_paket == UNKNOWN || *status_paket == DATA_END) && StatusToPin == LOW)  // Ищим начало пакета данных
    { 
      *status_paket = START_DATA;
      *pulse_len = UNKNOWN;
    }
    else if (len_t > PB_SHORT_PULSE_MIN && len_t < PB_SHORT_PULSE_MAX && (*status_paket == START_DATA || *status_paket == HALF_BIT || *status_paket == DATA_PAUSE))
    {
      *status_paket = HALF_BIT;
      *pulse_len = PULSE_SHORT;
      esp_timer_stop(timer_start_write);
      esp_timer_start_once(timer_start_write, 25000);
    }
    else if (len_t > PB_LONG_PULSE_MIN && len_t < PB_LONG_PULSE_MAX && (*status_paket == START_DATA || *status_paket == HALF_BIT || *status_paket == DATA_PAUSE))
    {
      *status_paket = HALF_BIT;
      *pulse_len = PULSE_LONG;
      esp_timer_stop(timer_start_write);
      esp_timer_start_once(timer_start_write, 25000);
    }
    else if (len_t > PB_DATA_PAUSE_MIN && len_t < PB_DATA_PAUSE_MAX && (*status_paket == DATA_END || *status_paket == UNKNOWN) )
    {
      *status_paket = DATA_PAUSE;
      *pulse_len = UNKNOWN;
      esp_timer_stop(timer_start_write);
      esp_timer_start_once(timer_start_write, 25000);
    }
    else if (len_t > HMI_INIT_PAUSE_MIN && len_t < HMI_INIT_PAUSE_MAX && *status_paket == HALF_BIT && StatusToPin == HIGH)
    {
      *status_paket = DATA_END;
      *pulse_len = UNKNOWN;

      //тут нужно запустить задачу с новыми данными
      //ESP_LOGI(Tion_TAG, "-------------------------------------------TASK TIMER START-----------------------------------------------");
      esp_timer_stop(timer_start_write);
      esp_timer_start_once(timer_start_write, 25000);
    }
    else
    {
      *status_paket = UNKNOWN;
      *pulse_len = UNKNOWN;
    }
}

void tionPBRead(bool StatusToPin, int len_t, int NeedProc, enum PacketStatus status_paket, enum PacketStatus pulse_len, enum PacketStatus *MAKE_BIT_STATUS, uint32_t *tion_data, uint8_t *tion_data_len)
{

  uint8_t tion_byte , _tion_byte;

  if (status_paket == START_DATA && NeedProc)
  {
//    logStream().printf("%d : %d : %s \n", StatusToPin, len_t, "START_DATA");
    NeedProc = 0;
  }
  else if (status_paket == HALF_BIT && NeedProc)
  {
    if (*MAKE_BIT_STATUS == UNKNOWN)
    {
      *MAKE_BIT_STATUS = F_HALF_BIT;
    } 
    else if (*MAKE_BIT_STATUS == F_HALF_BIT)
    {
      *MAKE_BIT_STATUS = L_HALF_BIT;
    }
    else if (*MAKE_BIT_STATUS == L_HALF_BIT)
    {
      *MAKE_BIT_STATUS = F_HALF_BIT;
    }

//    logStream().printf("%d : %d : %s \n", StatusToPin, len_t, "HALF_BIT");

    if (*MAKE_BIT_STATUS == L_HALF_BIT && pulse_len == PULSE_LONG)
    {
      *tion_data = *tion_data << 1;
      *tion_data = *tion_data | 0x01;
      *tion_data_len = *tion_data_len + 1;
    //  logStream().printf("%d : %d : %s \n", 1, len_t, "BIT");
    }
    if (*MAKE_BIT_STATUS == L_HALF_BIT && pulse_len == PULSE_SHORT)
    {
      *tion_data = *tion_data << 1;
      *tion_data = *tion_data | 0x00;
      *tion_data_len = *tion_data_len + 1;
    //  logStream().printf("%d : %d : %s \n", 0, len_t, "BIT");
    }
    NeedProc = 0;
  }
  else if (status_paket == DATA_END && NeedProc)
  {
    if(*tion_data_len == 8)
    {
      //logStream().printf("%s : %02X\n", "TION DATA", tion_data);

      _tion_byte = *tion_data & 0x000000FF;
      //TionParametrsGet.heater = (_tion_byte & 0x80)>>7 /*== 128 ? 0 : 1*/;
      //ESP_LOGI(Tion_TAG, "TION heater status: %d", TionParametrsGet.heater);

  /*    if ((*tion_data & 0x04) == 0)
        {
*/          tion_byte = *tion_data & 0x000000FF;
/*        } 
        else
        {
          tion_byte = ~(*tion_data & 0x000000FF);
        }
*/
  	  //xQueueSend(tion_signal_queue, &tion_byte,  ( TickType_t ) 0);
      //ESP_LOGI(Tion_TAG, "FAN : %d; DAMPER : %s; OTHER : %d;", pb_get_fan_speed((tion_byte & 0x78)>>3), (tion_byte & 0x03) == 1 ? "OFF" : "ON", (((tion_byte & 0x84)>>2) & 0x01) + ((tion_byte & 0x84)>>6));
      //ESP_LOGI(Tion_TAG, "=TION BYTE: %s, %02X, "BYTE_TO_BINARY_PATTERN, (_tion_byte == tion_byte) ? "==HEAT" : "<>HEAT", tion_byte, BYTE_TO_BINARY(tion_byte));
      //ESP_LOGI(Tion_TAG, "!TION BYTE: %s, %02X, "BYTE_TO_BINARY_PATTERN, (_tion_byte == tion_byte) ? "==HEAT" : "<>HEAT", _tion_byte, BYTE_TO_BINARY(_tion_byte));

      ESP_LOGI(Tion_TAG, "SRC RECIVE DATA: %02X", *tion_data);

      if(g_tion_byte != _tion_byte)
      {
        ESP_LOGI(Tion_TAG, "ORG - TION BYTE: H:%02X, D:%d, "BYTE_TO_BINARY_PATTERN, _tion_byte, _tion_byte, BYTE_TO_BINARY(_tion_byte));
        g_tion_byte = _tion_byte;
        pb_get_fan_speed(_tion_byte);
      }
      
      //ESP_LOGI(Tion_TAG, "REV - TION BYTE: %02X, "BYTE_TO_BINARY_PATTERN, tion_byte, BYTE_TO_BINARY(tion_byte));
      
      //_tion_byte = (_tion_byte & 0X80) + ((_tion_byte & 0X60) >> 2) + ((_tion_byte & 0X18) << 2) + (_tion_byte & 0X07);

      //ESP_LOGI(Tion_TAG, "EDT - TION BYTE: %02X, "BYTE_TO_BINARY_PATTERN, _tion_byte, BYTE_TO_BINARY(_tion_byte));

      //ESP_LOGI(Tion_TAG, "FAN: %d",pb_get_fan_speed(_tion_byte));

      //ESP_LOGI(Tion_TAG,"Leading text :"BYTE_TO_BINARY_PATTERN, );

      

      //TionParametrsGet.heater = ((tion_byte & 0x80)>>7) == 1 ? 0 : 1;
      //TionParametrsGet.fan = pb_get_fan_speed((tion_byte & 0x78)>>3);
      //TionParametrsGet.heater = (tion_byte & 0x84) /*== 128 ? 0 : 1*/;
      //TionParametrsGet.damper = (tion_byte & 0x03) == 1 ? 0 : 1;

      //if (TionParametrsGet.fan > 4)
      {

        //ESP_LOGI(Tion_TAG, "!TION EROOR: %02X, "BYTE_TO_BINARY_PATTERN" FAN: %d", tion_byte, BYTE_TO_BINARY(tion_byte), TionParametrsGet.fan);

        //TionParametrsGet.fan = 0;
      //  TionParametrsGet.error = 1;

        //TionParametrsSet.damper = 0;
       // TionParametrsSet.heater = 0;
        //TionParametrsSet.fan = 0;

        

      }
      
      callbackFunc(TionParametrsGet);
    }

    *tion_data_len = 0;
    *tion_data = 0;
    NeedProc = 0;
  }
  else if (status_paket == DATA_PAUSE && NeedProc)
  { 
    //logStream().printf("%d : %d : %s \n", StatusToPin, len_t, "DATA_PAUSE");
    *tion_data_len = 0;
    *tion_data = 0;
    NeedProc = 0;
  }
  else if (status_paket == UNKNOWN && NeedProc)
  {
    ESP_LOGI(Tion_TAG, "%d : %d : %s \n", StatusToPin, len_t, "UNKNOWN");
	//!!!
    NeedProc = 0;
  }

}

uint8_t hmi_set_fan_speed(int fan_speed)
{
  uint8_t fan_mask = 0x00;

  if (fan_speed == 0)
    fan_mask = HMI_FAN_SPEED_0 << 3;
  else if (fan_speed == 1)
    fan_mask = HMI_FAN_SPEED_1 << 3;
  else if (fan_speed == 2)
    fan_mask = HMI_FAN_SPEED_2 << 3;
  else if (fan_speed == 3)
    fan_mask = HMI_FAN_SPEED_3 << 3;
  else if (fan_speed == 4)
    fan_mask = HMI_FAN_SPEED_4 << 3;

  return fan_mask;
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
  uint8_t line = 1; // 1 прямое увеличение, 2 обратное увеличение 

/*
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
*/





/**/  if (((fan_mask > 0x3D) && (fan_mask < 0x4E) && (line == 1)) || ((fan_mask > 0xB1) && (fan_mask < 0xC2) && (line == 2)))
  {                   /*61*/               /*78*/                 /*177*/              /*194*/
    fan_speed = 4;
    ESP_LOGI(Tion_TAG, "FAN: %d", fan_speed);
  }
/**/ if (((fan_mask > 0x5D) && (fan_mask < 0x6E) && (line == 1)) || ((fan_mask > 0x91) && (fan_mask < 0xA2) && (line == 2))) 
  {                   /*93*/              /*110*/                               /*145*/              /*162*/
    fan_speed = 3;
    ESP_LOGI(Tion_TAG, "FAN: %d", fan_speed);
  }

/**/  if (((fan_mask > 0x65)  && (fan_mask < 0x76) && (line == 1)) || ((fan_mask > 0x89) && (fan_mask < 0x9A) && (line == 2))) 
  {                   /*101*/               /*118*/                                /*137*/               /*154*/                
    fan_speed = 2;
    ESP_LOGI(Tion_TAG, "FAN: %d", fan_speed);
  }
/**/ if (((fan_mask > 0x7D)  && (fan_mask < 0x8E) && (line == 1)) || ((fan_mask > 0x70) && (fan_mask < 0x82) && (line == 2))) 
  {                 /*125*/               /*141*/                               /*112*/              /*130*/                
    fan_speed = 1;
    ESP_LOGI(Tion_TAG, "FAN: %d", fan_speed);
  }
  //if ((fan_mask & 0XF0) == 0x80 || (fan_mask & 0XF0) == 0x70)
/**/ if (((fan_mask > 117) && (fan_mask < 134) && (line == 1)) || ((fan_mask > 121)  && (fan_mask < 139) && (line == 2)))
  {
    fan_speed = 0;
    ESP_LOGI(Tion_TAG, "FAN: %d", fan_speed);
  }
  //ESP_LOGI(Tion_TAG, "FAN: %d", fan_speed);
  return fan_speed;
}

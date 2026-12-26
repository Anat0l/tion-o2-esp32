#ifndef _TIONO2_h
#define _TIONO2_h

#include <Arduino.h>
#include <driver/timer.h>

enum PacketStatus
{ 
  PRE_START_DATA,
  START_DATA,
  START,
  HALF_BIT,
  INIT_PAUSE,
  DATA_PAUSE,
  DATA_END,
  F_HALF_BIT,
  L_HALF_BIT,
  PULSE_LONG,
  PULSE_SHORT,
  UNKNOWN,
};

struct PulseQueueItem
{
  unsigned int cTime; //curent time change
  unsigned int lTime; //last time change
  byte newLevel;      // raise = 1, fall = 0
};

struct TionParametrWork
{
  unsigned int fan;
  unsigned int heater;
  unsigned int damper;
  unsigned int error;
};

const uint32_t ONE_SYMBOL_PERIOD_US = 5000;


const uint32_t HMI_LONG_PERCENT = 70;
const uint32_t HMI_SHORT_PERCENT = 30;
const uint32_t HMI_DEVIACTION = 5;

#define TION_INPUT_PIN 19
#define TION_OUTPUT_PIN 16
#define STACK_SIZE 4096 // Размер стека для выполняемых задач, очередей ... etc

#define HMI_LONG_PULSE ONE_SYMBOL_PERIOD_US / 100 * HMI_LONG_PERCENT    // 3500
#define HMI_SHORT_PULSE ONE_SYMBOL_PERIOD_US / 100 * HMI_SHORT_PERCENT  // 1500

#define HMI_SHORT_PULSE_MAX  ONE_SYMBOL_PERIOD_US * (HMI_SHORT_PERCENT + HMI_DEVIACTION) / 100  // 1750
#define HMI_SHORT_PULSE_MIN  ONE_SYMBOL_PERIOD_US * (HMI_SHORT_PERCENT - HMI_DEVIACTION) / 100  // 1250
#define HMI_LONG_PULSE_MAX   ONE_SYMBOL_PERIOD_US * (HMI_LONG_PERCENT + HMI_DEVIACTION) / 100  // 3750
#define HMI_LONG_PULSE_MIN   ONE_SYMBOL_PERIOD_US * (HMI_LONG_PERCENT - HMI_DEVIACTION) / 100  // 3250

#define HMI_INIT_PAUSE_MIN   ONE_SYMBOL_PERIOD_US * 2               // 10000
#define HMI_INIT_PAUSE_MAX   ONE_SYMBOL_PERIOD_US * 2 + 1000        // 11000

#define DATA_PAUSE_MIN   ONE_SYMBOL_PERIOD_US * 11              // 55000
#define DATA_PAUSE_MAX   ONE_SYMBOL_PERIOD_US * 24              // 95000


const uint32_t PB_LONG_PERCENT = 67;
const uint32_t PB_SHORT_PERCENT = 33;
const uint32_t PB_DEVIACTION = 5;

#define PB_LONG_PULSE ONE_SYMBOL_PERIOD_US / 100 * PB_LONG_PERCENT    // 3350
#define PB_SHORT_PULSE ONE_SYMBOL_PERIOD_US / 100 * PB_SHORT_PERCENT  // 1650

#define PB_SHORT_PULSE_MAX  ONE_SYMBOL_PERIOD_US * (PB_SHORT_PERCENT + PB_DEVIACTION) / 100 // 1900
#define PB_SHORT_PULSE_MIN  ONE_SYMBOL_PERIOD_US * (PB_SHORT_PERCENT - PB_DEVIACTION) / 100 // 1400
#define PB_LONG_PULSE_MAX   ONE_SYMBOL_PERIOD_US * (PB_LONG_PERCENT + PB_DEVIACTION) / 100 // 3600
#define PB_LONG_PULSE_MIN   ONE_SYMBOL_PERIOD_US * (PB_LONG_PERCENT - PB_DEVIACTION) / 100 // 3100

#define PB_DATA_PAUSE_MIN ONE_SYMBOL_PERIOD_US * 30 - ONE_SYMBOL_PERIOD_US * 30 / 100 * 20       // 55000
#define PB_DATA_PAUSE_MAX ONE_SYMBOL_PERIOD_US * 30 + ONE_SYMBOL_PERIOD_US * 30 / 100 * 20       // 95000


const uint8_t HMI_FAN_SPEED_0 = 0X03; //OFF ¯\_(ツ)_/¯
const uint8_t HMI_FAN_SPEED_1 = 0X02;
const uint8_t HMI_FAN_SPEED_2 = 0X05;
const uint8_t HMI_FAN_SPEED_3 = 0X06;
const uint8_t HMI_FAN_SPEED_4 = 0X0A;


const uint8_t PB_FAN_SPEED_0 = 0X01; //OFF ¯\_(ツ)_/¯
const uint8_t PB_FAN_SPEED_1 = 0X00;
const uint8_t PB_FAN_SPEED_2 = 0X03;
const uint8_t PB_FAN_SPEED_3 = 0X04;
const uint8_t PB_FAN_SPEED_4 = 0X08;


const uint8_t DAMPER_01 = 0x01;
const uint8_t DAMPER_02 = 0x02;


void setCallbackFunc(void (*func)(struct TionParametrWork TionParametr));


struct TionParametrWork tionGetParametrs();

bool         tionConfiguration();

unsigned int tionGetFanSpeed();
void         tionSetFanSpeed(unsigned int fanSpeed);
unsigned int tionGetDamper();
void         tionSetDamper(unsigned int damper);
unsigned int tionGetHeater();
void         tionSetHeater(unsigned int heater);


int IRAM_ATTR gpio_get_level_IRAM(int gpio_num);
void IRAM_ATTR gpio_set_level_IRAM(int gpio_num, int level);

uint8_t hmi_get_fan_speed(int fan_mask);
uint8_t hmi_set_fan_speed(int fan_speed);
uint8_t pb_get_fan_speed(int fan_mask);

#endif // TIONO2_h

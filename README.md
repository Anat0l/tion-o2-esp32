# tion-o2-esp32 — Наработки по управлению бризером Tion O2 на ESP32 (линия PB ↔ HMI)

Экспериментальный проект (**PlatformIO / ESP32 / Arduino**) по исследованию протокола обмена и управлению бризером **Tion O2** по внутренней однопроводной линии связи между силовой платой (**PB**) и панелью управления/экраном (**HMI**).

> **Статус проекта:** исследовательские наработки (проект не доведён до финального рабочего релиза, сохранён как база знаний по протоколу обмена PB ↔ HMI).

---

## Что реализовано в наработках

- **Протокол обмена с силовой платой PB (`src/tionO2.c`, `include/tionO2.h`):**
  - Приём и разбор посылок от силовой платы (`tionPBRead`, `tionPBPulseCalc`, прерывание `IRAM_ATTR isrSignalChange`).
  - Передача управляющих посылок с точными таймингами через **аппаратный таймер ESP32** (`driver/timer.h`, `IRAM_ATTR timer_callback`, `send_data`).
  - Управление скоростью вентилятора (`tionSetFanSpeed`), заслонкой (`tionSetDamper`), нагревателем (`tionSetHeater`), обработка ошибок (`TionParametrWork.error`) и callback-уведомления (`setCallbackFunc`).
- **Референс чтения панели HMI (`content/reference_hmi_reader_v1.cpp`):**
  - Сохранённый код ранней версии v1 с функциями `tionHMIRead()` и `tionHMIPulseCalc()` для разбора посылок со стороны штатного экрана HMI.
- **Веб-интерфейс и WiFiManager (`src/main.cpp`, `data/`):**
  - SPIFFS + `ESPAsyncWebServer` + WebSocket (`data/index.html`, `wifimanager.html`, `script.js`, `style.css`), OTA-обновление (`AsyncElegantOTA`).
- **Интеграция с MQTT / Home Assistant (`src/tiono2mqtt.cpp`, `include/tiono2mqtt.h`).**
- **Материалы отладки протокола:** скриншоты логического анализатора (`content/Tion02 - bug in data.png`, `content/Tion02 - bug in data 2.png`).

---

## Подключение (по умолчанию в `platformio.ini`)

- Плата: `esp32doit-devkit-v1`
- `TION_INPUT_PIN = 19` (вход линии данных)
- `TION_OUTPUT_PIN = 16` (выход линии данных)

---

## Структура репозитория

```text
TionO2-ESP32-V3/
├── platformio.ini                   # Конфигурация PlatformIO (env:usb, env:ota)
├── private_config.ini.example       # Шаблон локальных настроек (скопировать в private_config.ini)
├── include/
│   ├── tionO2.h                     # Структуры и API драйвера протокола Tion O2
│   └── tiono2mqtt.h                 # Заголовок MQTT-модуля
├── src/
│   ├── main.cpp                     # Инициализация ESP32, SPIFFS, WiFiManager, WebSocket
│   ├── tionO2.c                     # Реализация протокола PB ↔ ESP32 (таймер, ISR, команды)
│   └── tiono2mqtt.cpp               # Публикация состояния и управление по MQTT
├── data/                            # Файлы SPIFFS (веб-интерфейс + шаблоны Wi-Fi)
└── content/
    ├── reference_hmi_reader_v1.cpp  # Референс разбора пакетов штатного экрана HMI (из v1)
    ├── Tion02 - bug in data.png     # Скриншот осциллограммы/отладки протокола
    └── Tion02 - bug in data 2.png   # Скриншот осциллограммы/отладки протокола
```

---

## Сборка (PlatformIO)

1. Скопируйте `private_config.ini.example` в `private_config.ini` и укажите свой COM-порт, пароль OTA и пароль точки доступа.
2. Укажите параметры вашего MQTT-брокера в `src/tiono2mqtt.cpp` (`MQTT_HOST`, `MQTT_USER`, `MQTT_PASS`) и параметры Wi-Fi в `data/*.txt` (или через WiFiManager после прошивки).
3. Соберите прошивку и образ файловой системы SPIFFS в PlatformIO (`env:usb` или `env:ota`).

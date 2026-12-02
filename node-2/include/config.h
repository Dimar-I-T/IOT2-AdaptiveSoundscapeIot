#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/timers.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>

#define ms(x) pdMS_TO_TICKS(x)
#define fori for(;;)

#define OLED_SDA_PIN 21
#define OLED_SCL_PIN 22
#define OLED_WIDTH 128
#define OLED_HEIGHT 64
#define OLED_I2C_ADDR 0x3C

#define BUTTON_PIN 4
#define BUTTON_RTC_GPIO GPIO_NUM_4

#define LED_RED_PIN 18
#define LED_YELLOW_PIN 5
#define LED_GREEN_PIN 17

#define BUZZER_PIN 19

#define WIFI_SSID "WIFISSID"
#define WIFI_PASSWORD "WIFIPASSWORD"

#define MQTT_BROKER "broker.hivemq.com"
#define MQTT_PORT 1883
#define MQTT_CLIENT_ID "ESP32_NODE2_DESK_01"

#define TOPIC_TELEMETRY "soundmask_kel02/node1/telemetry"
#define TOPIC_STATUS "soundmask_kel02/node1/status"
#define TOPIC_CMD_RECORD "soundmask_kel02/command/record"
#define TOPIC_RESULT_READY "soundmask_kel02/result/ready"

#define DEFAULT_SOUND_PROFILE "rain_real"
#define DEFAULT_TEXTURE_MIX 0.8f
#define DEFAULT_WHITEN 1

#define QUIET_LIMIT_DB 60.0f
#define NOISE_THRESHOLD_DB 70.0f

#define DELAY_BUTTON_MS 30
#define DELAY_UI_MS 100
#define DELAY_NETWORK_MS 50

#define TIMER_IDLE_DEEPSLEEP_MS 900000
#define TIMER_BUZZER_STEP_MS 150

enum Node2State {
    N2_STATE_CONNECTING,
    N2_STATE_MONITORING,
    N2_STATE_RECOMMEND_MASK,
    N2_STATE_RECORDING,
    N2_STATE_ANALYZING,
    N2_STATE_READY
};

struct Node2DisplayState {
    Node2State state;
    float currentDb;
    // "quiet", "moderate", "noisy"
    char envStatus[16];     
    bool recommendMask;
    int recordProgressSec; 
    char activeSound[24];
    bool mqttConnected;
};

#endif
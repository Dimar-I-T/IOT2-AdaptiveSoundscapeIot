#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/timers.h>

#define ms(x) pdMS_TO_TICKS(x)
#define fori for(;;)

#define I2S_WS_PIN 4
#define I2S_SCK_PIN 5
#define I2S_SD_PIN 6
#define LED_GREEN_PIN 15  
#define LED_RED_PIN 16  

#define WIFI_SSID "WIFISSID"
#define WIFI_PASSWORD "WIFIPASSWORD"

#define MQTT_BROKER "broker.hivemq.com"
#define MQTT_PORT 1883
#define MQTT_CLIENT_ID "ESP32_S3_NODE1_01"

#define TOPIC_TELEMETRY "soundmask_kel02/node1/telemetry"
#define TOPIC_STATUS "soundmask_kel02/node1/status"
#define TOPIC_CMD_RECORD "soundmask_kel02/command/record"
#define TOPIC_RESULT_READY "soundmask_kel02/result/ready"

#define API_HOST "adaptive-soundscape-api.vercel.app"
#define API_PORT  443
#define API_PATH_ANALYZE "/api/sound/analyze"

#define SAMPLE_RATE 22050
#define BITS_PER_SAMPLE 16
#define NUM_CHANNELS 1
#define RECORD_SECONDS 30
#define WAV_HEADER_SIZE 44
#define PCM_DATA_SIZE (SAMPLE_RATE * (BITS_PER_SAMPLE / 8) * NUM_CHANNELS * RECORD_SECONDS) 
#define TOTAL_WAV_SIZE (WAV_HEADER_SIZE + PCM_DATA_SIZE) 

#define DB_CALIBRATION_OFFSET 118.0f
#define NOISE_THRESHOLD_DB 70.0f  
#define LIGHT_SLEEP_LIMIT_DB 60.0f 

#define DELAY_AUDIO_MS 50
#define DELAY_MQTT_MS 100
#define TIMER_TELEMETRY_MS 1000  
#define TIMER_NOISE_FILTER_MS 5000   
#define TIMER_RECORD_MS 30000  

enum SystemState {
    STATE_MONITORING,
    STATE_RECORDING,
    STATE_UPLOADING
};

struct TelemetryData {
    float db;
    // "quiet", "moderate", "noisy"
    char status[16];  
    bool recommendMask;
    // "monitoring", "recording", "uploading"
    char stateStr[16];    
};

struct RecordCommand {
    // "default", "rain_real", "water_stream_real", "wind_real", "sea_waves_real"
    char sound[32];       
    float textureMix;
    int whiten;
};

#endif
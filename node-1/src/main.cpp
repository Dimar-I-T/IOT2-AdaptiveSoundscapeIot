#include <Arduino.h>
#include "config.h"
#include "debug_utils.h"
#include "audio_i2s.h"
#include "network_comms.h"
#include "rtos_tasks.h"

void setup() {
    Serial.begin(115200);
    delay(1000);

    pinMode(LED_GREEN_PIN, OUTPUT);
    pinMode(LED_RED_PIN, OUTPUT);
    digitalWrite(LED_GREEN_PIN, LOW);
    digitalWrite(LED_RED_PIN, LOW);

    initDebugUtils();
    printStr("BOOTING NODE 1: ESP32-S3 ACOUSTIC SENSOR and RECORDER");

    if (!initAudioHardware()) {
        printStr("CRITICAL HALT: Periksa PSRAM atau wiring I2S INMP441!");
        fori { delay(1000); }
    }

    initNetwork();
    initRtosObjectsAndTasks();

    printStr("Semua FreeRTOS Task Node 1 berhasil dijalankan!");
}

void loop() {
}
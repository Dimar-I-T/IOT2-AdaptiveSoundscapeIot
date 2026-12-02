#include <Arduino.h>
#include <esp_sleep.h>
#include "config.h"
#include "debug_utils.h"
#include "ui_peripherals.h"
#include "network_comms.h"
#include "rtos_tasks.h"

void setup() {
    Serial.begin(115200);
    delay(500);

    rtc_gpio_deinit(BUTTON_RTC_GPIO);
    pinMode(BUTTON_PIN, INPUT_PULLUP);

    initDebugUtils();
    printStr("BOOTING NODE 2: DESK MONITOR, TRIGGER and POWER MANAGER");

    esp_sleep_wakeup_cause_t wakeupReason = esp_sleep_get_wakeup_cause();
    bool wokenByButton = (wakeupReason == ESP_SLEEP_WAKEUP_EXT0);
    if (wokenByButton) {
        printStr("Wakeup Reason: ESP_SLEEP_WAKEUP_EXT0 (Tombol Fisik Ditekan)");
    } else {
        printStr("Wakeup Reason: Normal Power On / Reset");
    }

    if (!initUiPeripherals()) {
        printStr("CRITICAL HALT: Periksa kabel SDA (GPIO 21) dan SCL (GPIO 22) OLED!");
        fori { delay(1000); }
    }

    initNetwork();
    initRtosObjectsAndTasks(wokenByButton);

    printStr("Semua FreeRTOS Task Node 2 berhasil dijalankan!");
}

void loop() {
}
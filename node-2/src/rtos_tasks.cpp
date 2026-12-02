#include "rtos_tasks.h"
#include "debug_utils.h"
#include "ui_peripherals.h"
#include "network_comms.h"
#include <esp_sleep.h>

// Modul 1 dan 2
static TaskHandle_t hNetworkTask = NULL;
static TaskHandle_t hUiDisplayTask = NULL;
static TaskHandle_t hButtonPowerTask = NULL;

// Modul 3 dan 4
static QueueHandle_t displayQueue = NULL;
static SemaphoreHandle_t i2cStateMutex = NULL;
static SemaphoreHandle_t buttonTriggerSemaphore = NULL;

// Modul 5
static TimerHandle_t timerIdleDeepSleep = NULL;
static TimerHandle_t timerReadyReset = NULL;

static Node2DisplayState sharedState = {
    N2_STATE_CONNECTING,
    40.0f,
    "quiet",
    false,
    0,
    DEFAULT_SOUND_PROFILE,
    false
};

static volatile bool deepSleepPendingFlag = false;
static volatile bool previousRecommendState = false;

void onIdleDeepSleepTimer(TimerHandle_t xTimer) {
    deepSleepPendingFlag = true;
}

void onReadyResetTimer(TimerHandle_t xTimer) {
    if (xSemaphoreTake(i2cStateMutex, ms(50)) == pdTRUE) {
        if (sharedState.state == N2_STATE_READY) {
            sharedState.state = N2_STATE_MONITORING;
            sharedState.recommendMask = false;
            xQueueSend(displayQueue, &sharedState, 0);
        }

        xSemaphoreGive(i2cStateMutex);
    }
}

void handleTelemetryFromNode1(float db, const char* status, bool recommendMask) {
    if (xSemaphoreTake(i2cStateMutex, ms(50)) == pdTRUE) {
        sharedState.currentDb = db;
        strlcpy(sharedState.envStatus, status, sizeof(sharedState.envStatus));
        sharedState.recommendMask = recommendMask;

        if (db >= QUIET_LIMIT_DB) {
            xTimerReset(timerIdleDeepSleep, 0);
            setCpuFrequencyMhz(160);
        } else {
            setCpuFrequencyMhz(80);
        }

        if (sharedState.state == N2_STATE_CONNECTING || sharedState.state == N2_STATE_MONITORING || sharedState.state == N2_STATE_RECOMMEND_MASK) {
            if (recommendMask) {
                sharedState.state = N2_STATE_RECOMMEND_MASK;
                if (!previousRecommendState) {
                    printStr("PERINGATAN BISING! Rekomendasi Sound Mask aktif.");
                    triggerBuzzerBeeps(2);
                }
            } else {
                sharedState.state = N2_STATE_MONITORING;
            }
        }

        previousRecommendState = recommendMask;
        xQueueSend(displayQueue, &sharedState, 0);
        xSemaphoreGive(i2cStateMutex);
    }
}

void handleActiveSoundUpdate(const char* soundProfile) {
    if (soundProfile == nullptr || soundProfile[0] == '\0') return;
    if (xSemaphoreTake(i2cStateMutex, ms(50)) == pdTRUE) {
        strlcpy(sharedState.activeSound, soundProfile, sizeof(sharedState.activeSound));
        xQueueSend(displayQueue, &sharedState, 0);
        xSemaphoreGive(i2cStateMutex);
    }
}

void handleStatusFromNode1(const char* status, int progressSec, const char* soundProfile) {
    if (xSemaphoreTake(i2cStateMutex, ms(50)) == pdTRUE) {
        xTimerReset(timerIdleDeepSleep, 0);
        if (soundProfile != nullptr && soundProfile[0] != '\0') {
            strlcpy(sharedState.activeSound, soundProfile, sizeof(sharedState.activeSound));
        }
        String st = String(status);

        if (st == "recording") {
            setCpuFrequencyMhz(240);
            sharedState.state = N2_STATE_RECORDING;
            sharedState.recordProgressSec = progressSec;
            sharedState.recommendMask = false;
            previousRecommendState = false;
        } else if (st == "uploading") {
            sharedState.state = N2_STATE_ANALYZING;
        } else if (st == "error") {
            sharedState.state = N2_STATE_MONITORING;
            triggerBuzzerBeeps(3);
        }

        xQueueSend(displayQueue, &sharedState, 0);
        xSemaphoreGive(i2cStateMutex);
    }
}

void handleResultReadyFromNode1() {
    if (xSemaphoreTake(i2cStateMutex, ms(50)) == pdTRUE) {
        sharedState.state = N2_STATE_READY;
        sharedState.recommendMask = false;
        previousRecommendState = false;
        triggerBuzzerBeeps(1); 
        xTimerStart(timerReadyReset, 0);
        xQueueSend(displayQueue, &sharedState, 0);
        xSemaphoreGive(i2cStateMutex);
    }
}

void networkTask(void* par) {
    TickType_t lastWakeTime = xTaskGetTickCount();
    bool lastMqttStatus = false;
    printStr("NetworkTask berjalan di Core 0.");

    fori {
        bool connected = maintainMqttConnection();

        if (connected != lastMqttStatus) {
            lastMqttStatus = connected;
            if (xSemaphoreTake(i2cStateMutex, ms(50)) == pdTRUE) {
                sharedState.mqttConnected = connected;
                if (connected && sharedState.state == N2_STATE_CONNECTING) {
                    sharedState.state = N2_STATE_MONITORING;
                }
                xQueueSend(displayQueue, &sharedState, 0);
                xSemaphoreGive(i2cStateMutex);
            }
        }

        if (connected && xSemaphoreTake(buttonTriggerSemaphore, 0) == pdTRUE) {
            xTimerReset(timerIdleDeepSleep, 0);
            setCpuFrequencyMhz(240);
            if (publishRecordCommand(DEFAULT_SOUND_PROFILE)) {
                triggerBuzzerBeeps(1);
                if (xSemaphoreTake(i2cStateMutex, ms(50)) == pdTRUE) {
                    sharedState.state = N2_STATE_RECORDING;
                    sharedState.recordProgressSec = 0;
                    xQueueSend(displayQueue, &sharedState, 0);
                    xSemaphoreGive(i2cStateMutex);
                }
            }
        }

        vTaskDelayUntil(&lastWakeTime, ms(DELAY_NETWORK_MS));
    }
}

void uiDisplayTask(void* par) {
    Node2DisplayState rxState;
    printStr("UiDisplayTask berjalan di Core 1.");

    renderOledScreen(sharedState);

    fori {
        if (xQueueReceive(displayQueue, &rxState, ms(250)) == pdTRUE) {
            if (xSemaphoreTake(i2cStateMutex, ms(100)) == pdTRUE) {
                renderOledScreen(rxState);
                xSemaphoreGive(i2cStateMutex);
            }
        }
    }
}

void buttonPowerTask(void* par) {
    TickType_t lastWakeTime = xTaskGetTickCount();
    int lastBtnReading = HIGH;
    unsigned long lastDebounceTime = 0;
    printStr("ButtonPowerTask berjalan di Core 1.");

    fori {
        int reading = digitalRead(BUTTON_PIN);
        if (reading != lastBtnReading) {
            lastDebounceTime = millis();
        }

        if ((millis() - lastDebounceTime) > 50) {
            static int stableBtnState = HIGH;
            if (reading != stableBtnState) {
                stableBtnState = reading;
                if (stableBtnState == LOW) {
                    printStr("Tombol Fisik GPIO 4 ditekan! Memicu perekaman Sound Mask...");
                    xSemaphoreGive(buttonTriggerSemaphore);
                }
            }
        }
        lastBtnReading = reading;

        if (deepSleepPendingFlag) {
            printStr("Hening > 15 menit! Mematikan OLED dan masuk DEEP SLEEP (Wakeup via Tombol GPIO 4)...");
            vTaskDelay(ms(100));

            vTaskSuspend(hNetworkTask);
            vTaskSuspend(hUiDisplayTask);

            if (xSemaphoreTake(i2cStateMutex, ms(200)) == pdTRUE) {
                turnOffOledForDeepSleep();
                xSemaphoreGive(i2cStateMutex);
            }

            rtc_gpio_pullup_en(BUTTON_RTC_GPIO);
            rtc_gpio_pulldown_dis(BUTTON_RTC_GPIO);
            esp_sleep_enable_ext0_wakeup(BUTTON_RTC_GPIO, 0);

            Serial.flush();
            esp_deep_sleep_start();
        }

        vTaskDelayUntil(&lastWakeTime, ms(DELAY_BUTTON_MS));
    }
}

void initRtosObjectsAndTasks(bool wokenFromDeepSleepByButton) {
    displayQueue = xQueueCreate(6, sizeof(Node2DisplayState));
    i2cStateMutex = xSemaphoreCreateMutex();
    buttonTriggerSemaphore = xSemaphoreCreateBinary();

    timerIdleDeepSleep = xTimerCreate("TmrDeepSlp", ms(TIMER_IDLE_DEEPSLEEP_MS), pdFALSE, NULL, onIdleDeepSleepTimer);
    timerReadyReset = xTimerCreate("TmrReadyRst", ms(5000), pdFALSE, NULL, onReadyResetTimer);

    xTimerStart(timerIdleDeepSleep, 0);

    if (wokenFromDeepSleepByButton) {
        printStr("Wakeup dari Deep Sleep via Tombol EXT0! Otomatis memicu perekaman...");
        xSemaphoreGive(buttonTriggerSemaphore);
    }

    xTaskCreatePinnedToCore(networkTask, "NetworkTask", 6144, NULL, 2, &hNetworkTask, 0);
    xTaskCreatePinnedToCore(uiDisplayTask, "UiDisplayTask", 4096, NULL, 2, &hUiDisplayTask, 1);
    xTaskCreatePinnedToCore(buttonPowerTask, "ButtonPowerTask", 3072, NULL, 3, &hButtonPowerTask, 1);
}
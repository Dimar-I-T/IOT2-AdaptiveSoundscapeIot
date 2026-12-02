#include "rtos_tasks.h"
#include "debug_utils.h"
#include "audio_i2s.h"
#include "network_comms.h"
#include <esp_wifi.h>
#include <esp_sleep.h>

// modul 1 & 2
static TaskHandle_t hAudioTask = NULL;
static TaskHandle_t hMqttTask = NULL;
static TaskHandle_t hHttpUploadTask = NULL;

// modul 3
static QueueHandle_t telemetryQueue = NULL;

// modul 4
static SemaphoreHandle_t psramMutex = NULL;
static SemaphoreHandle_t recordDoneSemaphore = NULL;

// modul 5
static TimerHandle_t timerTelemetry1s = NULL;
static TimerHandle_t timerNoiseFilter5s = NULL;
static TimerHandle_t timerRecord30s = NULL;

static volatile SystemState currentState = STATE_MONITORING;
static volatile bool telemetryDueFlag = false;
static volatile bool sustainedNoiseConfirmed = false;
static volatile bool noiseTimerRunning = false;
static volatile int recordElapsedSec = 0;
static RecordCommand activeRecordCmd = {"default", 0.8f, 1};

// callback software timer | modul 5 
void onTelemetryTimer(TimerHandle_t xTimer) {
    telemetryDueFlag = true;
    if (currentState == STATE_RECORDING) {
        recordElapsedSec++;
    }
}

void onNoiseFilterTimer(TimerHandle_t xTimer) {
    sustainedNoiseConfirmed = true;
    noiseTimerRunning = false;
}

void onRecord30sTimer(TimerHandle_t xTimer) {
    if (currentState == STATE_RECORDING) {
        currentState = STATE_UPLOADING;
        xSemaphoreGive(recordDoneSemaphore);
    }
}

void triggerStartRecording(const RecordCommand& cmd) {
    if (currentState != STATE_MONITORING) {
        printStr("Abaikan perintah rekam: sistem sedang sibuk.");
        return;
    }

    activeRecordCmd = cmd;
    sustainedNoiseConfirmed = false;
    noiseTimerRunning = false;
    xTimerStop(timerNoiseFilter5s, 0);

    setCpuFrequencyMhz(240);
    digitalWrite(LED_RED_PIN, HIGH);
    recordElapsedSec = 0;

    if (xSemaphoreTake(psramMutex, ms(200)) == pdTRUE) {
        resetWavBuffer();
        currentState = STATE_RECORDING;
        xSemaphoreGive(psramMutex);

        xTimerStart(timerRecord30s, 0);
        publishNodeStatus("recording", 0);
        printStr("MULAI REKAM 30 DETIK | Sound: " + String(cmd.sound));
    }
}

// task 1 audio i2s dan power management
void audioTask(void* par) {
    TickType_t lastWakeTime = xTaskGetTickCount();
    printStr("AudioTask berjalan di Core 1.");

    fori {
        if (currentState == STATE_MONITORING) {
            float db = readCurrentNoiseDb();
            if (db >= NOISE_THRESHOLD_DB) {
                if (!noiseTimerRunning && !sustainedNoiseConfirmed) {
                    noiseTimerRunning = true;
                    xTimerStart(timerNoiseFilter5s, 0);
                    printStr("Bising terdeteksi (" + String(db, 1) + " dB), mulai validasi timer 5s...");
                }
            } else {
                if (noiseTimerRunning) {
                    xTimerStop(timerNoiseFilter5s, 0);
                    noiseTimerRunning = false;
                    printStr("Suara kembali quiet (<70 dB), reset timer 5s.");
                }
                sustainedNoiseConfirmed = false;
            }

            if (telemetryDueFlag) {
                telemetryDueFlag = false;
                TelemetryData data;
                data.db = db;
                data.recommendMask = sustainedNoiseConfirmed;
                strlcpy(data.stateStr, "monitoring", sizeof(data.stateStr));

                if (db >= NOISE_THRESHOLD_DB) {
                    strlcpy(data.status, "noisy", sizeof(data.status));
                } else if (db >= LIGHT_SLEEP_LIMIT_DB) {
                    strlcpy(data.status, "moderate", sizeof(data.status));
                } else {
                    strlcpy(data.status, "quiet", sizeof(data.status));
                }

                xQueueSend(telemetryQueue, &data, 0);

                // Power Management kontinu tanpa memutus clock I2S | modul 8 
                if (db < LIGHT_SLEEP_LIMIT_DB && currentState == STATE_MONITORING) {
                    setCpuFrequencyMhz(80);
                    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
                } else {
                    setCpuFrequencyMhz(160);
                    esp_wifi_set_ps(WIFI_PS_NONE);
                }
            }

            vTaskDelayUntil(&lastWakeTime, ms(DELAY_AUDIO_MS));
        } 
        else if (currentState == STATE_RECORDING) {
            if (xSemaphoreTake(psramMutex, ms(10)) == pdTRUE) {
                captureAudioChunkToPsram();
                xSemaphoreGive(psramMutex);
            }
            vTaskDelay(ms(5));
        } 
        else {
            vTaskDelay(ms(100));
        }
    }
}

// task 2 mqtt dan telemetri
void mqttTask(void* par) {
    TickType_t lastWakeTime = xTaskGetTickCount();
    TelemetryData rxData;
    int lastSentProgress = -1;
    printStr("MqttTask berjalan di Core 0.");

    fori {
        maintainMqttConnection();

        if (currentState == STATE_MONITORING) {
            if (xQueueReceive(telemetryQueue, &rxData, 0) == pdTRUE) {
                printStr("dB: " + String(rxData.db, 1) + " | Status: " + String(rxData.status) + " | RecMask: " + String(rxData.recommendMask ? "YA" : "TIDAK"));
                publishTelemetry(rxData);
            }

        } else if (currentState == STATE_RECORDING) {
            if (recordElapsedSec != lastSentProgress) {
                lastSentProgress = recordElapsedSec;
                printStr("Merekam... " + String(recordElapsedSec) + "/30 detik");
                publishNodeStatus("recording", recordElapsedSec);
            }
        }

        vTaskDelayUntil(&lastWakeTime, ms(DELAY_MQTT_MS));
    }
}

// task 3 http multipart uploader
void httpUploadTask(void* par) {
    printStr("HttpUploadTask siap di Core 0.");

    fori {
        if (xSemaphoreTake(recordDoneSemaphore, portMAX_DELAY) == pdTRUE) {
            digitalWrite(LED_RED_PIN, LOW);
            printStr("Rekaman 30 detik selesai! Menangguhkan MqttTask sementara upload...");

            publishNodeStatus("uploading", 30);
            vTaskDelay(ms(50));
            vTaskSuspend(hMqttTask);

            String backendJsonResponse = "";
            bool uploadSuccess = false;

            if (xSemaphoreTake(psramMutex, ms(1000)) == pdTRUE) {
                finalizeWavHeader();
                uploadSuccess = uploadWavToBackend(activeRecordCmd, backendJsonResponse);
                xSemaphoreGive(psramMutex);
            }

            vTaskResume(hMqttTask);
            vTaskDelay(ms(500)); 

            if (uploadSuccess) {
                printStr("Sukses! Mengirim hasil analisis & R2 URL ke Web & Node 2...");
                publishNodeStatus("ready", 30);
                publishAnalysisResult(backendJsonResponse);
            } else {
                printStr("Upload gagal (Detail: " + backendJsonResponse + "). Kembali ke monitoring.");
                publishNodeStatus("error", 0);
            }

            setCpuFrequencyMhz(80);
            currentState = STATE_MONITORING;
        }
    }
}

// inisialisasi object dan task
void initRtosObjectsAndTasks() {
    telemetryQueue = xQueueCreate(5, sizeof(TelemetryData));
    psramMutex = xSemaphoreCreateMutex();
    recordDoneSemaphore = xSemaphoreCreateBinary();

    timerTelemetry1s = xTimerCreate("TmrTele1s", ms(TIMER_TELEMETRY_MS), pdTRUE, NULL, onTelemetryTimer);
    timerNoiseFilter5s = xTimerCreate("TmrNoise5s", ms(TIMER_NOISE_FILTER_MS), pdFALSE, NULL, onNoiseFilterTimer);
    timerRecord30s = xTimerCreate("TmrRec30s", ms(TIMER_RECORD_MS), pdFALSE, NULL, onRecord30sTimer);

    xTimerStart(timerTelemetry1s, 0);

    xTaskCreatePinnedToCore(audioTask, "AudioTask", 4096, NULL, 3, &hAudioTask, 1);
    xTaskCreatePinnedToCore(mqttTask, "MqttTask", 6144, NULL, 2, &hMqttTask, 0);
    xTaskCreatePinnedToCore(httpUploadTask, "HttpUploadTask", 8192, NULL, 2, &hHttpUploadTask, 0);
}
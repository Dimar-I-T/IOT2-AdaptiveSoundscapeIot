#include "ui_peripherals.h"
#include "debug_utils.h"
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

static Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
static TimerHandle_t buzzerTimer = NULL;
static volatile int remainingBuzzerToggles = 0;
static volatile bool buzzerPinState = false;

void onBuzzerTimer(TimerHandle_t xTimer) {
    if (remainingBuzzerToggles > 0) {
        buzzerPinState = !buzzerPinState;
        digitalWrite(BUZZER_PIN, buzzerPinState ? HIGH : LOW);
        remainingBuzzerToggles--;
    } else {
        digitalWrite(BUZZER_PIN, LOW);
        buzzerPinState = false;
        xTimerStop(buzzerTimer, 0);
    }
}

bool initUiPeripherals() {
    pinMode(LED_RED_PIN, OUTPUT);
    pinMode(LED_YELLOW_PIN, OUTPUT);
    pinMode(LED_GREEN_PIN, OUTPUT);
    pinMode(BUZZER_PIN, OUTPUT);

    setStatusLeds(false, true, false); 
    digitalWrite(BUZZER_PIN, LOW);

    buzzerTimer = xTimerCreate("BuzzerTmr", ms(TIMER_BUZZER_STEP_MS), pdTRUE, NULL, onBuzzerTimer);

    Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
    if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR)) {
        printStr("ERROR: OLED SSD1306 tidak terdeteksi di alamat 0x3C!");
        return false;
    }

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 16);
    display.println("ADAPTIVE SOUND MASK");
    display.setCursor(0, 32);
    display.println("Booting Node 2...");
    display.display();

    printStr("OLED SSD1306, 3 LED Indikator, dan Buzzer berhasil diinisialisasi.");
    return true;
}

void setStatusLeds(bool red, bool yellow, bool green) {
    digitalWrite(LED_RED_PIN, red ? HIGH : LOW);
    digitalWrite(LED_YELLOW_PIN, yellow ? HIGH : LOW);
    digitalWrite(LED_GREEN_PIN, green ? HIGH : LOW);
}

void triggerBuzzerBeeps(int count) {
    if (buzzerTimer == NULL || count <= 0) return;
    remainingBuzzerToggles = count * 2; 
    buzzerPinState = false;
    xTimerStart(buzzerTimer, 0);
}

void renderOledScreen(const Node2DisplayState& uiState) {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("SOUND MASK MONITOR");
    display.setCursor(110, 0);
    display.print(uiState.mqttConnected ? "ON" : "--");
    display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

    if (uiState.state == N2_STATE_CONNECTING) {
        setStatusLeds(false, true, false); 
        display.setCursor(0, 24);
        display.println("Menghubungkan WiFi");
        display.setCursor(0, 38);
        display.println("& MQTT Broker...");
    }
    else if (uiState.state == N2_STATE_MONITORING || uiState.state == N2_STATE_RECOMMEND_MASK) {
        display.setTextSize(2);
        display.setCursor(0, 16);
        display.print(uiState.currentDb, 1);
        display.setTextSize(1);
        display.print(" dB");

        if (uiState.recommendMask || uiState.state == N2_STATE_RECOMMEND_MASK) {
            setStatusLeds(true, false, false); 
            display.setCursor(0, 38);
            display.println("NOISY! Rec: Gen Mask");
            display.setCursor(0, 50);
            display.println("[TEKAN TOMBOL REKAM]");
        } else if (uiState.currentDb >= QUIET_LIMIT_DB) {
            setStatusLeds(false, true, false); 
            display.setCursor(0, 38);
            display.println("Status: MODERATE");
            display.setCursor(0, 50);
            display.println("Monitoring Aktif");
        } else {
            setStatusLeds(false, false, true);
            display.setCursor(0, 38);
            display.println("Status: QUIET");
            display.setCursor(0, 50);
            display.println("Power Save: LightSlp");
        }
    }
    else if (uiState.state == N2_STATE_RECORDING) {
        setStatusLeds(true, true, false); 
        display.setTextSize(1);
        display.setCursor(0, 18);
        display.print("RECORDING AUDIO: ");
        display.print(uiState.recordProgressSec);
        display.println("/30s");

        display.drawRect(0, 32, 128, 12, SSD1306_WHITE);
        int barWidth = map(constrain(uiState.recordProgressSec, 0, 30), 0, 30, 0, 124);
        display.fillRect(2, 34, barWidth, 8, SSD1306_WHITE);

        display.setCursor(0, 50);
        display.print("Profile: ");
        display.println(uiState.activeSound);
    }
    else if (uiState.state == N2_STATE_ANALYZING) {
        setStatusLeds(false, true, true); 
        display.setTextSize(1);
        display.setCursor(0, 22);
        display.println("UPLOADING WAV...");
        display.setCursor(0, 36);
        display.println("Dynamic STFT Analysis");
        display.setCursor(0, 50);
        display.println("Mohon tunggu...");
    }
    else if (uiState.state == N2_STATE_READY) {
        setStatusLeds(false, false, true); 
        display.setTextSize(1);
        display.setCursor(0, 20);
        display.println("SOUND MASK READY!");
        display.setCursor(0, 34);
        display.println("Audio siap di Web UI");
        display.setCursor(0, 50);
        display.print("Mode: ");
        display.println(uiState.activeSound);
    }

    display.display();
}

void turnOffOledForDeepSleep() {
    setStatusLeds(false, false, false);
    digitalWrite(BUZZER_PIN, LOW);
    display.clearDisplay();
    display.display();
    display.ssd1306_command(SSD1306_DISPLAYOFF);
}

#include "network_comms.h"
#include "debug_utils.h"
#include "audio_i2s.h"
#include "rtos_tasks.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

static WiFiClient wifiClient;
static PubSubClient mqttClient(wifiClient);

void mqttCallback(char* topic, byte* payload, unsigned int length) {
    String msg;
    for (unsigned int i = 0; i < length; i++) {
        msg += (char)payload[i];
    }

    printStr("MQTT Masuk [" + String(topic) + "]: " + msg);

    if (String(topic) == TOPIC_CMD_RECORD) {
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, msg);
        if (!err && doc["action"] == "start_record") {
            RecordCommand cmd;
            strlcpy(cmd.sound, doc["sound"] | "default", sizeof(cmd.sound));
            cmd.textureMix = doc["texture_mix"] | 0.8f;
            cmd.whiten = doc["whiten"] | 1;
            triggerStartRecording(cmd);
        }
    }
}

void initNetwork() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    printStr("Menghubungkan ke WiFi: " + String(WIFI_SSID));

    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }

    Serial.println();
    printStr("WiFi Terhubung! IP: " + WiFi.localIP().toString());

    mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
    mqttClient.setCallback(mqttCallback);
    mqttClient.setBufferSize(4096);
}

void maintainMqttConnection() {
    if (WiFi.status() != WL_CONNECTED) {
        WiFi.reconnect();
        return;
    }

    if (!mqttClient.connected()) {
        printStr("Menghubungkan ke MQTT Broker...");
        String uniqueClientId = String(MQTT_CLIENT_ID) + "_" + String((uint32_t)ESP.getEfuseMac(), HEX);
        if (mqttClient.connect(uniqueClientId.c_str())) {
            printStr("MQTT Terhubung!");
            mqttClient.subscribe(TOPIC_CMD_RECORD);
            digitalWrite(LED_GREEN_PIN, HIGH);
        } else {
            printStr("Gagal konek MQTT, rc=" + String(mqttClient.state()));
        }
    }
    mqttClient.loop();
}

void publishTelemetry(const TelemetryData& data) {
    if (!mqttClient.connected()) {
        return;
    }

    JsonDocument doc;
    doc["device_id"] = MQTT_CLIENT_ID;
    doc["db"] = round(data.db * 10.0) / 10.0;
    doc["status"] = data.status;
    doc["recommend_mask"] = data.recommendMask;
    doc["state"] = data.stateStr;

    char buffer[256];
    serializeJson(doc, buffer);
    mqttClient.publish(TOPIC_TELEMETRY, buffer);
}

void publishNodeStatus(const char* statusMsg, int progressSec) {
    unsigned long waitStart = millis();
    while (!mqttClient.connected() && (millis() - waitStart < 3000)) {
        vTaskDelay(ms(100));
    }

    if (!mqttClient.connected()) {
        return;
    }

    JsonDocument doc;
    doc["device_id"] = MQTT_CLIENT_ID;
    doc["status"] = statusMsg;
    doc["progress_s"] = progressSec;

    char buffer[192];
    serializeJson(doc, buffer);
    mqttClient.publish(TOPIC_STATUS, buffer);
}

void publishAnalysisResult(const String& jsonPayload) {
    if (!mqttClient.connected()) {
        return;
    }

    bool ok = mqttClient.publish(TOPIC_RESULT_READY, jsonPayload.c_str());
    printStr(ok ? "Hasil Sound Mask berhasil dipublish ke MQTT!" : "Gagal publish hasil ke MQTT!");
}

bool uploadWavToBackend(const RecordCommand& cmd, String& responseJson) {
    WiFiClientSecure secureClient;
    secureClient.setInsecure();
    secureClient.setTimeout(30);

    printStr("Menghubungkan HTTPS ke " + String(API_HOST) + "...");
    if (!secureClient.connect(API_HOST, API_PORT)) {
        printStr("ERROR: Koneksi HTTPS ke Vercel gagal!");
        return false;
    }

    String boundary = "----ESP32SoundMaskBoundary7MA4YWxkTrZu0gW";

    String head = "--" + boundary + "\r\n";
    head += "Content-Disposition: form-data; name=\"sound\"\r\n\r\n" + String(cmd.sound) + "\r\n";
    head += "--" + boundary + "\r\n";
    head += "Content-Disposition: form-data; name=\"texture_mix\"\r\n\r\n" + String(cmd.textureMix, 2) + "\r\n";
    head += "--" + boundary + "\r\n";
    head += "Content-Disposition: form-data; name=\"whiten\"\r\n\r\n" + String(cmd.whiten) + "\r\n";
    head += "--" + boundary + "\r\n";
    head += "Content-Disposition: form-data; name=\"file\"; filename=\"esp32_env.wav\"\r\n";
    head += "Content-Type: audio/wav\r\n\r\n";

    String tail = "\r\n--" + boundary + "--\r\n";

    size_t totalWavBytes = WAV_HEADER_SIZE + recordedBytes;
    size_t contentLength = head.length() + totalWavBytes + tail.length();

    secureClient.println("POST " + String(API_PATH_ANALYZE) + " HTTP/1.1");
    secureClient.println("Host: " + String(API_HOST));
    secureClient.println("Content-Type: multipart/form-data; boundary=" + boundary);
    secureClient.println("Content-Length: " + String(contentLength));
    secureClient.println("Connection: close");
    secureClient.println();

    secureClient.print(head);

    printStr("Mengunggah WAV (" + String(totalWavBytes) + " bytes)...");
    size_t sent = 0;
    const size_t CHUNK_SIZE = 4096;
    while (sent < totalWavBytes) {
        size_t toSend = (totalWavBytes - sent > CHUNK_SIZE) ? CHUNK_SIZE : (totalWavBytes - sent);
        size_t written = secureClient.write(wavPsramBuffer + sent, toSend);
        if (written == 0) {
            printStr("ERROR: Terputus saat streaming WAV!");
            secureClient.stop();
            return false;
        }

        sent += written;
        vTaskDelay(ms(1)); 
    }

    secureClient.print(tail);
    printStr("Upload selesai, menunggu respons STFT Analysis dari backend...");

    bool isBody = false;
    int httpCode = 0;
    responseJson = "";

    unsigned long timeoutStart = millis();
    while (secureClient.connected() || secureClient.available()) {
        if (millis() - timeoutStart > 30000) {
            printStr("ERROR: Timeout menunggu respons backend!");
            secureClient.stop();
            return false;
        }

        if (secureClient.available()) {
            if (!isBody) {
                String line = secureClient.readStringUntil('\n');
                if (line.startsWith("HTTP/1.")) {
                    httpCode = line.substring(9, 12).toInt();
                }
                if (line == "\r") {
                    isBody = true;
                }
            } else {
                responseJson += secureClient.readString();
            }
        }

        vTaskDelay(ms(5));
    }

    secureClient.stop();

    printStr("HTTP Response Code: " + String(httpCode));
    if (httpCode >= 400) {
        printStr("Detail Error Backend: " + responseJson);
    }

    return (httpCode >= 200 && httpCode < 300);
}
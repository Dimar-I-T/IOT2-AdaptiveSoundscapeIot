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
        if (!err) {
            const char* action = doc["action"] | "";
            if (strcmp(action, "start_record") == 0) {
                RecordCommand cmd;
                strlcpy(cmd.sound, doc["sound"] | "default", sizeof(cmd.sound));
                cmd.textureMix = doc["texture_mix"] | 0.8f;
                cmd.whiten = doc["whiten"] | 1;
                triggerStartRecording(cmd);
            } else if (strcmp(action, "stop_record") == 0) {
                triggerStopRecording();
            }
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
    mqttClient.setBufferSize(8192);
    mqttClient.setKeepAlive(60);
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

void publishNodeStatus(const char* statusMsg, int progressSec, const char* soundProfile, const char* errorMsg) {
    unsigned long waitStart = millis();
    while (!mqttClient.connected() && (millis() - waitStart < 5000)) {
        vTaskDelay(ms(100));
    }

    if (!mqttClient.connected()) {
        return;
    }

    JsonDocument doc;
    doc["device_id"] = MQTT_CLIENT_ID;
    doc["status"] = statusMsg;
    doc["progress_s"] = progressSec;
    if (soundProfile != nullptr && soundProfile[0] != '\0') {
        doc["sound"] = soundProfile;
    }
    if (errorMsg != nullptr && errorMsg[0] != '\0') {
        doc["message"] = errorMsg;
    }

    char buffer[512];
    serializeJson(doc, buffer);
    mqttClient.publish(TOPIC_STATUS, buffer);
}

static String extractCleanJson(const String& rawBody) {
    int firstBrace = rawBody.indexOf('{');
    int lastBrace = rawBody.lastIndexOf('}');
    if (firstBrace >= 0 && lastBrace > firstBrace) {
        return rawBody.substring(firstBrace, lastBrace + 1);
    }
    return rawBody;
}

void publishAnalysisResult(const String& jsonPayload, const char* soundProfile) {
    unsigned long waitStart = millis();
    while (!mqttClient.connected() && (millis() - waitStart < 8000)) {
        vTaskDelay(ms(100));
    }

    if (!mqttClient.connected()) {
        printStr("ERROR: MQTT masih terputus, gagal publish hasil analisis!");
        return;
    }

    String cleanJson = extractCleanJson(jsonPayload);
    String payloadToSend = cleanJson;

    if (soundProfile != nullptr && soundProfile[0] != '\0') {
        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, cleanJson);
        if (!err) {
            doc["requested_sound"] = soundProfile;
            doc["device_id"] = MQTT_CLIENT_ID;
            payloadToSend = "";
            serializeJson(doc, payloadToSend);
        }
    }

    bool ok = mqttClient.publish(TOPIC_RESULT_READY, payloadToSend.c_str());
    printStr(ok ? "Hasil Sound Mask berhasil dipublish ke MQTT!" : "Gagal publish hasil ke MQTT (cek ukuran buffer)!");
}

bool uploadWavToBackend(const RecordCommand& cmd, String& responseJson) {
    WiFiClientSecure secureClient;
    secureClient.setInsecure();
    secureClient.setTimeout(60);

    printStr("Menghubungkan HTTPS ke " + String(API_HOST) + "...");
    if (!secureClient.connect(API_HOST, API_PORT)) {
        printStr("ERROR: Koneksi HTTPS ke Vercel gagal!");
        responseJson = "Failed to connect to analysis backend over HTTPS.";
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
            responseJson = "Connection dropped while streaming WAV audio.";
            return false;
        }

        sent += written;
        vTaskDelay(ms(1)); 
    }

    secureClient.print(tail);
    printStr("Upload selesai, menunggu respons STFT Analysis dari backend...");

    bool isBody = false;
    bool isChunked = false;
    int httpCode = 0;
    String rawBody = "";
    responseJson = "";

    unsigned long timeoutStart = millis();
    while (secureClient.connected() || secureClient.available()) {
        if (millis() - timeoutStart > 60000) {
            printStr("ERROR: Timeout menunggu respons backend!");
            secureClient.stop();
            responseJson = "Backend analysis request timed out.";
            return false;
        }

        if (secureClient.available()) {
            if (!isBody) {
                String line = secureClient.readStringUntil('\n');
                if (line.startsWith("HTTP/1.")) {
                    httpCode = line.substring(9, 12).toInt();
                }
                String lowerLine = line;
                lowerLine.toLowerCase();
                if (lowerLine.indexOf("transfer-encoding:") >= 0 && lowerLine.indexOf("chunked") >= 0) {
                    isChunked = true;
                }
                if (line == "\r" || line.length() == 0) {
                    isBody = true;
                }
            } else if (isChunked) {
                String sizeLine = secureClient.readStringUntil('\n');
                sizeLine.trim();
                if (sizeLine.length() == 0) continue;
                int chunkSize = (int)strtol(sizeLine.c_str(), NULL, 16);
                if (chunkSize <= 0) break;
                int remaining = chunkSize;
                while (remaining > 0 && (secureClient.connected() || secureClient.available())) {
                    if (secureClient.available()) {
                        rawBody += (char)secureClient.read();
                        remaining--;
                    } else {
                        vTaskDelay(ms(1));
                    }
                }
            } else {
                rawBody += secureClient.readString();
            }
        }

        vTaskDelay(ms(5));
    }

    secureClient.stop();
    responseJson = extractCleanJson(rawBody);

    printStr("HTTP Response Code: " + String(httpCode));
    if (httpCode >= 400) {
        printStr("Detail Error Backend: " + responseJson);
    }

    return (httpCode >= 200 && httpCode < 300);
}
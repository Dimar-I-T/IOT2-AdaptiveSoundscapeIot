#include "network_comms.h"
#include "debug_utils.h"
#include "rtos_tasks.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

static WiFiClient wifiClient;
static PubSubClient mqttClient(wifiClient);
static bool node1Busy = false;

void mqttCallback(char* topic, byte* payload, unsigned int length) {
    String msg;
    for (unsigned int i = 0; i < length; i++) {
        msg += (char)payload[i];
    }

    String topicStr = String(topic);
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, msg);
    if (err) {
        printStr("ERROR: Gagal parse JSON dari topik " + topicStr);
        return;
    }

    if (topicStr == TOPIC_TELEMETRY) {
        float db = doc["db"] | 40.0f;
        const char* status = doc["status"] | "quiet";
        bool recommend = doc["recommend_mask"] | false;
        const char* node1State = doc["state"] | "";

        if (node1Busy && String(node1State) == "monitoring") {
            node1Busy = false;
            handleStatusFromNode1("monitoring", 0);
        }

        handleTelemetryFromNode1(db, status, recommend);
    }
    else if (topicStr == TOPIC_CMD_RECORD) {
        const char* action = doc["action"] | "";
        const char* sound = doc["sound"] | "";
        if (strcmp(action, "start_record") == 0 && sound[0] != '\0') {
            handleActiveSoundUpdate(sound);
        }
    }
    else if (topicStr == TOPIC_STATUS) {
        const char* status = doc["status"] | "monitoring";
        int progress = doc["progress_s"] | 0;
        const char* sound = doc["sound"] | "";
        printStr("Status Node 1 [" + String(status) + "] progress=" + String(progress) + "s");

        if (strcmp(status, "recording") == 0 || strcmp(status, "uploading") == 0) {
            node1Busy = true;
        } else {
            node1Busy = false;
        }

        handleStatusFromNode1(status, progress, sound);
    }
    else if (topicStr == TOPIC_RESULT_READY) {
        node1Busy = false;
        const char* reqSound = doc["requested_sound"] | "";
        if (reqSound[0] != '\0') {
            handleActiveSoundUpdate(reqSound);
        }
        printStr("Hasil Sound Mask diterima dari Node 1 / Backend!");
        handleResultReadyFromNode1();
    }
}

void initNetwork() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    printStr("Menghubungkan ke WiFi: " + String(WIFI_SSID));
    while (WiFi.status() != WL_CONNECTED) {
        delay(400);
        Serial.print(".");
    }
    
    Serial.println();
    printStr("WiFi Terhubung! IP: " + WiFi.localIP().toString());

    mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
    mqttClient.setCallback(mqttCallback);
    mqttClient.setBufferSize(8192);
    mqttClient.setSocketTimeout(3); 
}

bool maintainMqttConnection() {
    static unsigned long lastMqttRetry = 0;

    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }

    if (!mqttClient.connected()) {
        if (millis() - lastMqttRetry > 3000) {
            lastMqttRetry = millis();
            printStr("Menghubungkan ke MQTT Broker...");
            String uniqueClientId = String(MQTT_CLIENT_ID) + "_" + String((uint32_t)ESP.getEfuseMac(), HEX);
            if (mqttClient.connect(uniqueClientId.c_str())) {
                printStr("MQTT Node 2 Terhubung!");
                mqttClient.subscribe(TOPIC_TELEMETRY);
                mqttClient.subscribe(TOPIC_STATUS);
                mqttClient.subscribe(TOPIC_CMD_RECORD);
                mqttClient.subscribe(TOPIC_RESULT_READY);
            } else {
                printStr("Gagal konek MQTT, rc=" + String(mqttClient.state()));
                return false;
            }
        } else {
            return false;
        }
    }

    mqttClient.loop();
    return true;
}

bool publishRecordCommand(const char* soundProfile) {
    if (!mqttClient.connected()) {
        printStr("Gagal kirim perintah rekam: MQTT belum terhubung.");
        return false;
    }

    JsonDocument doc;
    doc["action"] = "start_record";
    doc["sound"] = soundProfile;
    doc["texture_mix"] = DEFAULT_TEXTURE_MIX;
    doc["whiten"] = DEFAULT_WHITEN;
    doc["source"] = "node2_physical_button";

    char buffer[256];
    serializeJson(doc, buffer);

    bool ok = mqttClient.publish(TOPIC_CMD_RECORD, buffer);
    printStr(ok ? "Perintah RECORD 30s dikirim ke Node 1: " + String(buffer) : "ERROR: Gagal publish perintah RECORD!");
    return ok;
}
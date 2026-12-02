#ifndef NETWORK_COMMS_H
#define NETWORK_COMMS_H

#include "config.h"

void initNetwork();
void maintainMqttConnection();
void publishTelemetry(const TelemetryData& data);
void publishNodeStatus(const char* statusMsg, int progressSec = 0, const char* soundProfile = nullptr, const char* errorMsg = nullptr);
void publishAnalysisResult(const String& jsonPayload, const char* soundProfile = nullptr);
bool uploadWavToBackend(const RecordCommand& cmd, String& responseJson);

#endif
#ifndef NETWORK_COMMS_H
#define NETWORK_COMMS_H

#include "config.h"

void initNetwork();
bool maintainMqttConnection();
bool publishRecordCommand(const char* soundProfile);

#endif
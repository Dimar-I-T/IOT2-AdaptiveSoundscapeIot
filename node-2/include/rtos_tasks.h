#ifndef RTOS_TASKS_H
#define RTOS_TASKS_H

#include "config.h"

void initRtosObjectsAndTasks(bool wokenFromDeepSleepByButton);
void handleTelemetryFromNode1(float db, const char* status, bool recommendMask);
void handleStatusFromNode1(const char* status, int progressSec, const char* soundProfile = nullptr);
void handleActiveSoundUpdate(const char* soundProfile);
void handleResultReadyFromNode1();

#endif
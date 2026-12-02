#ifndef RTOS_TASKS_H
#define RTOS_TASKS_H

#include "config.h"

void initRtosObjectsAndTasks();
void triggerStartRecording(const RecordCommand& cmd);
void triggerStopRecording();

#endif
#include "debug_utils.h"

static SemaphoreHandle_t serialMutex = NULL;

void initDebugUtils() {
    serialMutex = xSemaphoreCreateMutex();
}

String tickStr(TickType_t currTime) {
    return "[" + String(currTime) + "]";
}

void printStr(String str) {
    TickType_t currTime = xTaskGetTickCount();
    if (serialMutex != NULL && xSemaphoreTake(serialMutex, ms(50)) == pdTRUE) {
        Serial.println(tickStr(currTime) + " [Core " + String(xPortGetCoreID()) + "] " + str);
        xSemaphoreGive(serialMutex);
    } else {
        Serial.println(tickStr(currTime) + " " + str);
    }
}

#ifndef UI_PERIPHERALS_H
#define UI_PERIPHERALS_H

#include "config.h"

bool initUiPeripherals();
void setStatusLeds(bool red, bool yellow, bool green);
void triggerBuzzerBeeps(int count);
void renderOledScreen(const Node2DisplayState& uiState);
void turnOffOledForDeepSleep();

#endif

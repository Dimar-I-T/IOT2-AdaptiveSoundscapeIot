#ifndef AUDIO_I2S_H
#define AUDIO_I2S_H

#include "config.h"

extern uint8_t* wavPsramBuffer;
extern volatile size_t recordedBytes;

bool initAudioHardware();
float readCurrentNoiseDb();
void resetWavBuffer();
size_t captureAudioChunkToPsram();
void finalizeWavHeader();

#endif
#include "audio_i2s.h"
#include "debug_utils.h"
#include <driver/i2s.h>
#include <math.h>

#define I2S_PORT I2S_NUM_0
#define I2S_READ_SAMPLES 512

uint8_t* wavPsramBuffer = NULL;
volatile size_t recordedBytes = 0;
static int32_t rawI2sBuffer[I2S_READ_SAMPLES];

bool initAudioHardware() {
    // mengalokasi buffer wav 30 detik di psram | modul 3
    if (!psramFound()) {
        printStr("ERROR: PSRAM tidak terdeteksi! Pastikan board ESP32-S3 N16R8 dan opsi OPI PSRAM aktif.");
        return false;
    }

    wavPsramBuffer = (uint8_t*)ps_malloc(TOTAL_WAV_SIZE);
    if (wavPsramBuffer == NULL) {
        printStr("ERROR: Gagal alokasi ps_malloc sebesar " + String(TOTAL_WAV_SIZE) + " bytes!");
        return false;
    }

    printStr("PSRAM Berhasil dialokasikan: " + String(TOTAL_WAV_SIZE) + " bytes. Free PSRAM: " + String(ESP.getFreePsram()));

    i2s_config_t i2s_config = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
        .sample_rate = SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 8,
        .dma_buf_len = 512,
        .use_apll = false,
        .tx_desc_auto_clear = false,
        .fixed_mclk = 0
    };

    i2s_pin_config_t pin_config = {
        .bck_io_num = I2S_SCK_PIN,
        .ws_io_num = I2S_WS_PIN,
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num = I2S_SD_PIN
    };

    if (i2s_driver_install(I2S_PORT, &i2s_config, 0, NULL) != ESP_OK) {
        printStr("ERROR: Gagal install driver I2S!");
        return false;
    }
    
    if (i2s_set_pin(I2S_PORT, &pin_config) != ESP_OK) {
        printStr("ERROR: Gagal set pin I2S!");
        return false;
    }

    i2s_zero_dma_buffer(I2S_PORT);
    printStr("I2S INMP441 siap pada 22050 Hz.");
    return true;
}

float readCurrentNoiseDb() {
    size_t bytesRead = 0;
    i2s_read(I2S_PORT, rawI2sBuffer, sizeof(rawI2sBuffer), &bytesRead, ms(40));
    int samplesRead = bytesRead / sizeof(int32_t);
    if (samplesRead == 0) {
        return 35.0f;
    } 

    double mean = 0.0;
    bool allZero = true;
    for (int i = 0; i < samplesRead; i++) {
        if (rawI2sBuffer[i] != 0) {
            allZero = false;
        }

        mean += (double)(rawI2sBuffer[i] >> 12);
    }

    if (allZero) {
        static unsigned long lastWarn = 0;
        if (millis() - lastWarn > 2000) {
            lastWarn = millis();
            printStr("WARNING: Sampel I2S bernilai 0! Periksa solderan & kabel SD(6), SCK(5), WS(4), L/R(GND), 3V3.");
        }

        return 30.0f;
    }

    mean /= samplesRead;

    double sumSquares = 0.0;
    for (int i = 0; i < samplesRead; i++) {
        // mengonversi 24 bit ke 16 bit signed dengan digital gain
        double sample16 = (double)(rawI2sBuffer[i] >> 12) - mean;
        if (sample16 > 32767.0) {
            sample16 = 32767.0;
        }

        if (sample16 < -32768.0) {
            sample16 = -32768.0;
        }

        double norm = sample16 / 32768.0;
        sumSquares += norm * norm;
    }

    double rms = sqrt(sumSquares / samplesRead);
    float dbfs = 20.0f * log10f((float)rms + 1e-6f);
    float dbSpl = dbfs + DB_CALIBRATION_OFFSET;

    if (dbSpl < 30.0f) {
        dbSpl = 30.0f;
    }

    if (dbSpl > 110.0f) {
        dbSpl = 110.0f;
    }

    return dbSpl;
}

void resetWavBuffer() {
    recordedBytes = 0;
    memset(wavPsramBuffer, 0, WAV_HEADER_SIZE);
}

size_t captureAudioChunkToPsram() {
    if (recordedBytes >= PCM_DATA_SIZE) {
        return 0;
    }

    size_t bytesRead = 0;
    i2s_read(I2S_PORT, rawI2sBuffer, sizeof(rawI2sBuffer), &bytesRead, ms(30));
    int samplesRead = bytesRead / sizeof(int32_t);

    int16_t* pcmDest = (int16_t*)(wavPsramBuffer + WAV_HEADER_SIZE + recordedBytes);
    size_t bytesWritten = 0;

    for (int i = 0; i < samplesRead; i++) {
        if (recordedBytes + bytesWritten + 2 > PCM_DATA_SIZE) {
            break;
        } 

        // digital gain + konversi ke 16 bit pcm
        int32_t sample16 = rawI2sBuffer[i] >> 13;
        if (sample16 > 32767) {
            sample16 = 32767;
        }

        if (sample16 < -32768) {
            sample16 = -32768;
        }

        pcmDest[i] = (int16_t)sample16;
        bytesWritten += 2;
    }

    recordedBytes += bytesWritten;
    return bytesWritten;
}

void finalizeWavHeader() {
    uint32_t dataSize = recordedBytes;
    uint32_t fileSize = dataSize + 36;
    uint32_t sampleRate = SAMPLE_RATE;
    uint16_t numChannels = NUM_CHANNELS;
    uint16_t bitsPerSample = BITS_PER_SAMPLE;
    uint32_t byteRate = sampleRate * numChannels * (bitsPerSample / 8);
    uint16_t blockAlign = numChannels * (bitsPerSample / 8);

    memcpy(wavPsramBuffer + 0, "RIFF", 4);
    memcpy(wavPsramBuffer + 4, &fileSize, 4);
    memcpy(wavPsramBuffer + 8, "WAVE", 4);
    memcpy(wavPsramBuffer + 12, "fmt ", 4);
    uint32_t subchunk1Size = 16;
    uint16_t audioFormat = 1;
    memcpy(wavPsramBuffer + 16, &subchunk1Size, 4);
    memcpy(wavPsramBuffer + 20, &audioFormat, 2);
    memcpy(wavPsramBuffer + 22, &numChannels, 2);
    memcpy(wavPsramBuffer + 24, &sampleRate, 4);
    memcpy(wavPsramBuffer + 28, &byteRate, 4);
    memcpy(wavPsramBuffer + 32, &blockAlign, 2);
    memcpy(wavPsramBuffer + 34, &bitsPerSample, 2);
    memcpy(wavPsramBuffer + 36, "data", 4);
    memcpy(wavPsramBuffer + 40, &dataSize, 4);

    printStr("WAV Header selesai ditulis. Total ukuran file: " + String(WAV_HEADER_SIZE + dataSize) + " bytes.");
}
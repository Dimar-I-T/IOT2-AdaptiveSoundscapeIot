# Adaptive Soundscape and Sound Masking System
    ```
    Group 2:
    1. Dimar Ilham Tamara - 2406413804
    2. Naufal Rahman - 2406413142
    3. Sabbia Meilandri Putri Delarosya - 2406351131
    4. Valiant Joshua - 2406352153
    ```

## Introduction

   Unpredictable ambient noise in shared workspaces and study environments often disrupts focus and productivity. Conventional sound masking tools rely on static audio loops that cannot adapt to shifting acoustic conditions in a room. This project implements a distributed Internet of Things sound masking system built around two cooperating ESP32 microcontrollers, an MQTT messaging layer, and a cloud spectral analysis backend.

   The system separates acoustic sensing from desk level interaction. One node continuously monitors ambient decibel levels and captures environmental audio on demand, while a second node sits on the user desk to display live noise telemetry, indicate room comfort levels through visual and audible cues, and trigger remote audio recordings with a single button press. Recorded audio is sent to a FastAPI service hosted on Vercel, where Short Time Fourier Transform analysis shapes a tailored sound masking profile such as `rain_real`.

## Implementation

   ### System Architecture

   The firmware on both microcontrollers runs on a dual core FreeRTOS architecture that isolates time critical hardware tasks on Core 1 from wireless networking and cloud communication on Core 0. Inter task queues, mutexes, and binary semaphores coordinate data flow safely across cores without blocking user interaction or audio sampling.

   ```mermaid
    flowchart TD
      MIC[INMP441 I2S Microphone] ==>|22050 Hz PCM Stream| N1C1[Node 1 Core 1 Audio Task]
      N1C1 ==>|RMS dB Telemetry| N1C0[Node 1 Core 0 Network Task]
      N1C1 ==>|30s Audio Buffer in PSRAM| N1C0
      N1C0 ==>|Publish Telemetry & Status| MQTT[MQTT Broker]
      MQTT ==>|Deliver Telemetry & Status| N2C0[Node 2 Core 0 Network Task]
      N2C0 ==>|Display Queue| N2C1[Node 2 Core 1 UI & Button Task]
      N2C1 ==>|Render Status| UI[OLED Display, LEDs & Buzzer]
      N2C1 ==>|Binary Semaphore| N2C0
      BTN[Tactile Push Button GPIO 4] ==>|EXT0 & Debounce Trigger| N2C1
      N2C0 ==>|Publish Record Command| MQTT
      MQTT ==>|Deliver Record Command| N1C0
      N1C0 ==>|HTTPS Multipart WAV Upload| API[Vercel FastAPI STFT Backend]
      API ==>|Spectral Masking Parameters| N1C0
      N1C0 ==>|Publish Result Ready| MQTT
      MQTT <==>|Telemetry, Commands & Results WSS| FE[Web Frontend]
      FE -->|Render Dashboard & Audio Playback| WEB[Web Dashboard]
   ```

   ### Node 1 Acoustic Sensor and Recorder

   Node 1 uses an ESP32 S3 board equipped with external PSRAM and an INMP441 omnidirectional I2S digital microphone. On Core 1, the audio task samples ambient sound continuously at 22050 Hz, calculates root mean square sound pressure levels in decibels, and determines whether background noise exceeds the comfort threshold.

   When a recording command arrives, Node 1 raises its CPU frequency to 240 MHz and captures 30 seconds of raw mono PCM audio directly into PSRAM, producing a 1323044 byte WAV file complete with a standard 44 byte header. Core 0 temporarily suspends MQTT polling during the upload phase to dedicate full network bandwidth to streaming the WAV payload in 4096 byte chunks over HTTPS to the Vercel backend.

   ### Node 2 Desk Monitor and Trigger Controller

   Node 2 uses an ESP32 WROOM 32 board connected to a 0.96 inch SSD1306 I2C OLED display, three status LEDs in green, yellow, and red, an active buzzer on GPIO 19, and a tactile push button on GPIO 4. All peripheral pins are mapped to a single side of the microcontroller board for compact breadboard assembly.

   On Core 1, the interface task renders real time decibel readings, room classification, and recording progress bars on the OLED screen under mutex protection while monitoring button presses with software debouncing. Pressing the button triggers an audible confirmation beep and signals Core 0 to publish a JSON recording command. During extended quiet periods, Node 2 powers down the OLED and enters deep sleep, waking immediately through RTC hardware interrupt support on GPIO 4 when the button is pressed.

   ### Communication Protocol and Cloud Processing

   Both nodes communicate over MQTT using MAC derived unique client identifiers so neither device disconnects the other on public brokers. Four dedicated topics coordinate system state:

   - `soundmask_kel02/node1/telemetry` carries live decibel readings, room status, and masking recommendations every second.
   - `soundmask_kel02/node1/status` reports recording progress in seconds, upload state, and error recovery signals.
   - `soundmask_kel02/command/record` delivers start triggers along with target sound profile parameters such as `rain_real`, texture mix ratio, and spectral whitening flags.
   - `soundmask_kel02/result/ready` notifies subscribers when the cloud backend finishes spectral processing.

   ### Deployment & Deliverables
    - **Final Project Report (PDF):** [Final Project Report IoT - Group 2 - Adaptive Soundscape and Sound Masking System.pdf](./Final%20Project%20Report%20IoT%20-%20Group%202%20-%20Adaptive%20Soundscape%20and%20Sound%20Masking%20System.pdf)
    - **Web Dashboard (Production, Next.js 16 / React 19):** https://adaptive-soundscape-fe.vercel.app/
    - **Frontend Repository:** https://github.com/naufalthecodemaker/adaptive-soundscape-fe
    - **Cloud Backend (Production, FastAPI / STFT / Cloudflare R2 / PostgreSQL):** https://adaptive-soundscape-api.vercel.app/
    - **Backend Repository:** https://github.com/Dimar-I-T/adaptive-soundscape-api
    - **End-to-End Hardware & Dashboard Testing Video:** https://youtube.com/shorts/saK3C49JLSc?feature=share

## Testing and Evaluation

   System integration testing evaluated FreeRTOS task stability, cross-node MQTT latency, PSRAM WAV packaging, cloud spectral analysis, and web dashboard synchronization.

   - **Dual-Core Stability and Network Resilience:** Isolating network sockets onto Core 0 and assigning unique hardware-derived MQTT client identifiers eliminated task watchdog resets and prevented session collisions during extended operation.
   - **Acoustic Sensor Hardware and I2S Calibration:** Resolving physical header contact resistance through full pin soldering and configuring dual-slot I2S reception (`I2S_CHANNEL_FMT_RIGHT_LEFT` with active left-channel selection) eliminated zeroed sample frames on the ESP32-S3, yielding responsive real-time decibel telemetry across quiet, moderate, and noisy room states.
   - **End-to-End Remote Trigger and Cloud Spectral Pipeline:** Pressing the physical button on Node 2 or triggering capture from the web dashboard reliably initiated a 30-second capture on Node 1, synchronized second-by-second progress onto both the Node 2 OLED display and web interface, completed the 1,323,044-byte HTTPS multipart WAV upload to the Vercel FastAPI backend (`HTTP 200`), and delivered STFT spectral parameters to load a looping sound masking player in the browser.

   ### Hardware Assembly & Verification Photos

   All original breadboard hardware and live system state captures are stored in [`./photos/`](./photos):

   | Hardware Node 1 (ESP32-S3 + INMP441) | Hardware Node 2 (ESP32 + OLED + LEDs + Buzzer + Button) |
   | --- | --- |
   | ![Node 1 Hardware](./photos/01_node1_hardware.jpg) | ![Node 2 Hardware](./photos/02_node2_hardware.jpg) |

   | Web Dashboard Telemetry | Sound Mask Profile Controls |
   | --- | --- |
   | ![Dashboard Telemetry](./photos/03_dashboard_telemetry.jpg) | ![Dashboard Profiles](./photos/04_dashboard_profiles.jpg) |

   | Quiet State Monitoring | Moderate / Noisy Alert | 30s Synchronized Recording |
   | --- | --- | --- |
   | ![Quiet State](./photos/05_state_quiet.jpg) | ![Moderate Noisy State](./photos/06_state_moderate_noisy.jpg) | ![Recording State](./photos/07_state_recording.jpg) |

   | Analyzing State (Web UI) | Analyzing State (Node 2 OLED) | Sound Mask Ready (Web UI) | Sound Mask Ready (Node 2 OLED) |
   | --- | --- | --- | --- |
   | ![Analyzing Web](./photos/08_state_analyzing_web.jpg) | ![Analyzing OLED](./photos/09_state_analyzing_oled.jpg) | ![Ready Web](./photos/10_state_mask_ready_web.jpg) | ![Ready OLED](./photos/11_state_mask_ready_oled.jpg) |

## Conclusion

   The two-node ESP32 sound masking architecture successfully integrates real-time acoustic telemetry, responsive desk-level controls, cloud-based STFT spectral analysis, and synchronized web dashboard playback within a stable FreeRTOS framework. Splitting audio capture, user interface rendering, and network streaming across dual processor cores ensures smooth operation even during large WAV file transfers over HTTPS.

## References

   1. Espressif Systems, ESP32 and ESP32 S3 Technical Reference Manuals, 2024.
   2. FreeRTOS Project, Real Time Operating System Kernel Documentation for Dual Core Microcontrollers, 2024.
   3. OASIS Open, MQTT Version 3.1.1 Messaging Protocol Specification, 2014.
   4. TDK InvenSense, INMP441 Omnidirectional Microphone with Bottom Port and I2S Digital Output Datasheet.

## Installation

   Assuming the breadboard hardware circuits for Node 1 and Node 2 are already assembled, follow these steps to configure and flash the firmware using PlatformIO in Visual Studio Code:

   1. Clone this repository to your local machine and open Visual Studio Code with the PlatformIO IDE extension installed.

      ```bash
      git clone https://github.com/Dimar-I-T/IOT2-AdaptiveSoundscapeIot.git
      ```

   2. Open the `node-1` folder first through **File** then **Open Folder** so PlatformIO recognizes `platformio.ini` at the project root.
   3. Open `include/config.h` inside `node-1` and set `WIFI_SSID`, `WIFI_PASSWORD`, `MQTT_BROKER`, and the four MQTT topic strings to match your network environment.
   4. Click the **Build** checkmark icon on the bottom PlatformIO toolbar. PlatformIO will automatically download all required dependencies including `PubSubClient` and `ArduinoJson`.
   5. Connect the ESP32 S3 board via USB and click **Upload** on the PlatformIO toolbar, then open the Serial Monitor at `115200` baud to verify WiFi connection, PSRAM allocation, and MQTT telemetry output.
   6. Repeat the same open, configure, build, and upload sequence for the `node-2` folder on the ESP32 WROOM 32 board, ensuring that `WIFI_SSID`, `WIFI_PASSWORD`, `MQTT_BROKER`, and all MQTT topics in `node-2/include/config.h` match `node-1` exactly.

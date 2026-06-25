# Air Cam Firmware

ESP IDF v5.x firmware for an autonomous IoT camera. Captures images from an OV5640 sensor and uploads them to an MQTT broker over either LTE through a SIM7670G modem or WiFi, switchable per build. The firmware handles chunked upload, the retry path and the field versus office mode flag so the same image upload code runs against either transport.

Read `CASE_STUDY.pdf` first for the engineering write up.

## What it solves

The project sits in remote field monitoring. An operator with a camera site that is too far from mains power and too far from WiFi, a remote pump house, a fence line, a livestock paddock, needs the camera to take a frame, upload it to a broker and go back to sleep. Cellular is the only transport in those sites, and a single image at 5 MP is larger than the UART buffer between the ESP32-S3 and the LTE modem will hold, so the upload has to chunk. The firmware handles the chunking and the retry inside the transport layer so the application code does not see the difference, and the same code path runs in office mode over WiFi for bench testing without a SIM card.

## Folders

| Folder | What it is |
|---|---|
| `main/` | Application entry, the upload state machine, the mode switch. |
| `components/` | The board support package, the cloud client, the modem driver, the camera driver. |
| `test/` | On device test entry. |
| `tools/` | Helper scripts for bring up and config. |
| `diagram.json`, `wokwi.toml` | Wokwi simulation entry for the firmware without physical hardware. |

## Stack

ESP IDF v5.x on ESP32-S3, OV5640 sensor on DVP, SIM7670G LTE Cat 1 modem over UART with AT commands, MQTT over TCP with chunked payloads.

## Build sketch

Pick the transport in menuconfig under the project Kconfig. Run `idf.py build` and `idf.py -p COMx flash monitor`. The simulation mode under Kconfig skips the camera and the modem and feeds a baked test image and a mocked modem so the upload path can be exercised on a bench without a SIM card.

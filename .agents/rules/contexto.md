---
trigger: always_on
---

Este projeto é um sistema operacional embarcado leve com Launcher horizontal de aplicativos para a placa **Waveshare ESP32-S3-Touch-LCD-1.47** (ESP32-S3R8, 16 MB Flash, 8 MB OPI PSRAM, display 320×172 JD9853, touch AXS5106L, microSD SDMMC 4-bit).

Apenas **1 aplicativo** roda por vez. Rádios (BLE e Wi-Fi) são iniciados sob demanda via reference counting. Cada aplicativo vive em sua própria pasta isolada em `apps/<app_id>/`.

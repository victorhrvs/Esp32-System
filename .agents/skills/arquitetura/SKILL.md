---
name: arquitetura
description: >-
  Arquitetura em camadas nativa ESP-IDF com isolamento de aplicativos em pastas proprias (apps/<app_id>/) para o ESP32-S3-Touch-LCD-1.47. Use sempre que criar, refatorar ou organizar componentes, servicos, drivers ou aplicativos.
---

# Arquitetura em Camadas com Apps Isolados (ESP32-S3)

```text
system/
├── CMakeLists.txt
├── partitions.csv               # 16 MB Flash (OTA 4M+4M + coredump)
├── sdkconfig.defaults           # ESP32-S3R8, 8 MB OPI PSRAM, LVGL 9.6
├── main/
│   ├── CMakeLists.txt
│   ├── idf_component.yml
│   └── main.c                   # Orquestrador enxuto (boot, NVS, BSP, LVGL, registro de apps)
│
├── apps/                        # Cada aplicativo isolado em sua própria pasta
│   └── app_example/
│       ├── CMakeLists.txt
│       ├── include/
│       ├── src/
│       └── test/
│
├── components/
│   ├── core/                    # Framework do Launcher, Shell UI, System Info, Settings, Power
│   │   ├── CMakeLists.txt
│   │   ├── include/
│   │   ├── src/
│   │   └── test/
│   ├── services/                # Serviços compartilhados sob demanda
│   │   ├── bluetooth/           # NimBLE ref-counted (acquire/release)
│   │   ├── wifi/                # Wi-Fi ref-counted (acquire/release)
│   │   └── storage_service/     # SD Card + NVS (rotação e brilho)
│   ├── drivers/
│   │   └── system_hal/          # HAL de telemetria (chip, temp, RAM/PSRAM, Flash, bateria, SD)
│   ├── esp_bsp/                 # Pinagem e init Waveshare ESP32-S3-Touch-LCD-1.47
│   ├── esp_lcd_jd9853/          # Driver LCD JD9853
│   └── esp_lcd_touch_axs5106/   # Driver Touch AXS5106L (endurecido)
│
├── pc_simulator/                # Simulador nativo Windows LVGL 9.6
└── unity-app/                   # App de testes Unity para esp32s3
```

## Regras de Dependência

1. `main/` apenas orquestra inicialização, registra aplicativos e lança `screen_power_task`.
2. `components/core/` **nunca** chama diretamente registradores de hardware, `gpio_*`, `esp_lcd_*`, `driver/adc*` ou NVS. Ele consome abstrações de `system_hal`, `storage_service`, `bluetooth` e `wifi`.
3. `apps/<app_id>/` depende apenas de `core` (e opcionalmente `services/*` ou `drivers/*` se explicitamente necessário). **Um app nunca importa headers de outro app.**
4. Cada componente modificado ou criado deve manter `test/CMakeLists.txt` e testes Unity compiláveis em `unity-app/`.
5. Lógica pura (máquina de estados de swipe, potência de tela, ciclo de vida de apps) deve compilar sem dependências de hardware (`#ifndef HOST_TESTING` / `#ifndef PC_SIMULATOR` onde aplicável).

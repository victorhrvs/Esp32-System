#ifndef SUPERMINI_BENCH_H
#define SUPERMINI_BENCH_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Inicia o modo de bancada headless do ESP32-S3 SuperMini.
 *
 * Compilado exclusivamente quando CONFIG_SYSTEM_HEADLESS_BENCH=y.
 * No boot sobe BLE Android (ESP32C6-Scanner / GATT 0xFF50) e permite alternar
 * para Wi-Fi OTA A/B via botao BOOT (GPIO0) ou comandos no monitor serial.
 * Se houver captura de logs pos-OTA one-shot pendente em NVS, prioriza o
 * servidor de logs Wi-Fi.
 */
void supermini_bench_run(void);

#ifdef __cplusplus
}
#endif

#endif /* SUPERMINI_BENCH_H */

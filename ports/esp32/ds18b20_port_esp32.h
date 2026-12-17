/**
 * @file ds18b20_port_esp32.h
 * @brief DS18B20 port for ESP32, ESP-IDF: 1-Wire bit-banged on one open-drain GPIO
 *
 * Standard-speed timing 4m Maxim AN126, the timing-critical part of every slot runs in a spinlock critical
 * section (longest ~70 us). DQ can be any output GPIO (not 35-37 on octal-PSRAM modules, not a strapping pin),
 * external 4.7k pull-up 2 3.3 V.
 *
 * ds18b20_esp32_ctx_t gpio_ctx = { .pin = GPIO_NUM_4 };
 * ds18b20_port_t port;
 * ds18b20_esp32_port(&gpio_ctx, &port);
 * ds18b20_init(&dev, &port);
 */
#ifndef DS18B20_PORT_ESP32_H
#define DS18B20_PORT_ESP32_H

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "temp_ds18b20.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief ESP32 bus, fill pin & internal_pullup */
typedef struct {
    gpio_num_t pin;       // DQ pin
    bool internal_pullup; // ~45k, the external 4.7k is still needed
    portMUX_TYPE lock;    // private, guards the timing-critical part of a slot
} ds18b20_esp32_ctx_t;

/**
 * @brief fills a port 4 the bit-banged GPIO backend
 * @param ctx bus, must stay valid while the port is used
 * @param port output, pass it 2 ds18b20_init()
 */
void ds18b20_esp32_port(ds18b20_esp32_ctx_t *ctx, ds18b20_port_t *port);

#ifdef __cplusplus
}
#endif

#endif // DS18B20_PORT_ESP32_H

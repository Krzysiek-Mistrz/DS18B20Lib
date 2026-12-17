/**
 * @file ds18b20_port_stm32.h
 * @brief DS18B20 port for STM32 HAL, any family: 1-Wire over a half-duplex U(S)ART
 *
 * The bit timing comes from the UART hw so an RTOS cant disturb it. The UART TX pin is DQ, alternate function
 * OPEN-DRAIN, external 4.7k pull-up 2 3.3 V. Needs the HAL UART module.
 *
 * ds18b20_stm32_ctx_t uart_ctx = { .huart = &huart1 };
 * ds18b20_port_t port;
 * ds18b20_stm32_port(&uart_ctx, &port);
 * ds18b20_init(&dev, &port);
 */
#ifndef DS18B20_PORT_STM32_H
#define DS18B20_PORT_STM32_H

// main.h pulls in the right HAL header, or set DS18B20_STM32_HAL_INCLUDE e.g. "stm32f4xx_hal.h"
#ifdef DS18B20_STM32_HAL_INCLUDE
#  include DS18B20_STM32_HAL_INCLUDE
#else
#  include "main.h"
#endif
#ifndef HAL_UART_MODULE_ENABLED
#  error "ds18b20_port_stm32: needs the HAL UART module"
#endif

#include "temp_ds18b20.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief STM32 bus, fill huart & optionally delay_ms */
typedef struct {
    UART_HandleTypeDef *huart;      // U(S)ART whose TX pin is the DQ line
    void (*delay_ms)(uint32_t ms);  // optional, NULL = HAL_Delay(), use osDelay() under an RTOS
    uint32_t baud;                  // private
} ds18b20_stm32_ctx_t;

/**
 * @brief fills a port 4 the half-duplex U(S)ART backend
 * @param ctx bus, must stay valid while the port is used
 * @param port output, pass it 2 ds18b20_init()
 */
void ds18b20_stm32_port(ds18b20_stm32_ctx_t *ctx, ds18b20_port_t *port);

#ifdef __cplusplus
}
#endif

#endif // DS18B20_PORT_STM32_H

/**
 * @file ds18b20_port_stm32.c
 * @brief DS18B20 port, STM32 HAL any family
 *
 * 1-Wire from a U(S)ART in single-wire half-duplex mode, the bit timing comes from the UART hw so an RTOS
 * cant disturb it:
 *  - reset / presence: 9600 baud, send 0xF0, the echo changes if a sensor pulls DQ low
 *  - write bit: 115200 baud, send 0x00 (0) or 0xFF (1)
 *  - read bit: 115200 baud, send 0xFF, echo 0xFF = 1, anything else = 0
 * The UART TX pin is DQ, alternate function OPEN-DRAIN, external 4.7k pull-up 2 3.3 V.
 */
#include "ds18b20_port_stm32.h"

#define OW_BAUD_RESET 9600U
#define OW_BAUD_DATA  115200U
#define OW_TIMEOUT_MS 10U // HAL tx / rx timeout per byte

/**
 * @brief switches the UART 2 a baud rate in half-duplex 8N1
 * @param hw bus
 * @param baudrate wanted baud rate
 * @return DS18B20_OK or DS18B20_ERR_BUS if the HAL init fails
 * @note re-inits only if the baud rate really changes
 */
static ds18b20_status_t ow_set_baud(ds18b20_stm32_ctx_t *hw, uint32_t baudrate)
{
    if (hw->baud == baudrate) {
        return DS18B20_OK;
    }

    UART_HandleTypeDef *huart = hw->huart;
    HAL_UART_DeInit(huart);

    huart->Init.BaudRate   = baudrate;
    huart->Init.WordLength = UART_WORDLENGTH_8B;
    huart->Init.StopBits   = UART_STOPBITS_1;
    huart->Init.Parity     = UART_PARITY_NONE;
    huart->Init.Mode       = UART_MODE_TX_RX;
    huart->Init.HwFlowCtl  = UART_HWCONTROL_NONE;

    if (HAL_HalfDuplex_Init(huart) != HAL_OK) {
        hw->baud = 0;

        return DS18B20_ERR_BUS;
    }

    hw->baud = baudrate;

    return DS18B20_OK;
}

/**
 * @brief sends a byte & returns what was seen on the wire (the half-duplex echo)
 * @param hw bus
 * @param tx byte 2 send
 * @param rx echoed byte
 * @return DS18B20_OK or DS18B20_ERR_BUS on a HAL error or timeout
 */
static ds18b20_status_t ow_txrx(ds18b20_stm32_ctx_t *hw, uint8_t tx, uint8_t *rx)
{
    if (HAL_UART_Transmit(hw->huart, &tx, 1, OW_TIMEOUT_MS) != HAL_OK) {
        return DS18B20_ERR_BUS;
    }
    if (HAL_UART_Receive(hw->huart, rx, 1, OW_TIMEOUT_MS) != HAL_OK) {
        return DS18B20_ERR_BUS;
    }

    return DS18B20_OK;
}

/** @brief ds18b20_port_t::open */
static ds18b20_status_t port_open(void *ctx)
{
    ds18b20_stm32_ctx_t *hw = ctx;

    if (hw == NULL || hw->huart == NULL) {
        return DS18B20_ERR_ARG;
    }

    hw->baud = 0; // force a re-init into half-duplex

    return ow_set_baud(hw, OW_BAUD_RESET);
}

/** @brief ds18b20_port_t::reset */
static ds18b20_status_t port_reset(void *ctx)
{
    ds18b20_stm32_ctx_t *hw = ctx;
    uint8_t rx = 0;

    ds18b20_status_t st = ow_set_baud(hw, OW_BAUD_RESET);

    if (st == DS18B20_OK) {
        st = ow_txrx(hw, 0xF0, &rx);
    }
    if (st != DS18B20_OK) {
        return st;
    }
    if (rx == 0xF0 || rx == 0x00) { // unchanged = nobody answered, 0x00 = line held low
        return DS18B20_ERR_NO_DEVICE;
    }

    return DS18B20_OK;
}

/** @brief ds18b20_port_t::write_bit */
static ds18b20_status_t port_write_bit(void *ctx, uint8_t bit)
{
    ds18b20_stm32_ctx_t *hw = ctx;
    uint8_t rx = 0;

    ds18b20_status_t st = ow_set_baud(hw, OW_BAUD_DATA);

    if (st == DS18B20_OK) {
        st = ow_txrx(hw, bit ? 0xFF : 0x00, &rx);
    }

    return st;
}

/** @brief ds18b20_port_t::read_bit */
static ds18b20_status_t port_read_bit(void *ctx, uint8_t *bit)
{
    ds18b20_stm32_ctx_t *hw = ctx;
    uint8_t rx = 0;

    ds18b20_status_t st = ow_set_baud(hw, OW_BAUD_DATA);

    if (st == DS18B20_OK) {
        st = ow_txrx(hw, 0xFF, &rx);
    }
    if (st == DS18B20_OK) {
        *bit = (rx == 0xFF) ? 1U : 0U;
    }

    return st;
}

/** @brief ds18b20_port_t::delay_ms */
static void port_delay_ms(void *ctx, uint32_t ms)
{
    ds18b20_stm32_ctx_t *hw = ctx;

    if (hw->delay_ms != NULL) {
        hw->delay_ms(ms);
    } else {
        HAL_Delay(ms);
    }
}

void ds18b20_stm32_port(ds18b20_stm32_ctx_t *ctx, ds18b20_port_t *port)
{
    port->ctx       = ctx;
    port->open      = port_open;
    port->reset     = port_reset;
    port->write_bit = port_write_bit;
    port->read_bit  = port_read_bit;
    port->delay_ms  = port_delay_ms;
}

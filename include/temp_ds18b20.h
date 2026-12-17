/**
 * @file temp_ds18b20.h
 * @brief DS18B20 1-Wire temperature sensor driver, platform independent API
 * The core (temp_ds18b20.c) knows nothing about MCUs: no HAL, no ESP-IDF, no RTOS. It talks to the 1-Wire bus
 * only through a ds18b20_port_t, a small table of callbacks -> reset, write bit, read bit, delay, + a context
 * pointer, the same idea as the callbacks of MeshLib. Fill one for your platform, or use a ready one from ports/:
 *  - ports/stm32/ds18b20_port_stm32.h: 1-Wire over a half-duplex U(S)ART, STM32 HAL
 *  - ports/esp32/ds18b20_port_esp32.h: 1-Wire bit-banged on one open-drain GPIO, ESP-IDF
 * The protocol -> ROM / function commands, CRC, temp math, is shared, in temp_ds18b20.c.
 */

#ifndef TEMP_DS18B20_H
#define TEMP_DS18B20_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DS18B20_CMD_SEARCH_ROM        0xF0
#define DS18B20_CMD_READ_ROM          0x33
#define DS18B20_CMD_MATCH_ROM         0x55
#define DS18B20_CMD_SKIP_ROM          0xCC
#define DS18B20_CMD_ALARM_SEARCH      0xEC
#define DS18B20_CMD_CONVERT_T         0x44
#define DS18B20_CMD_READ_SCRATCHPAD   0xBE
#define DS18B20_CMD_WRITE_SCRATCHPAD  0x4E // TH, TL & config
#define DS18B20_CMD_COPY_SCRATCHPAD   0x48 // TH, TL & config -> EEPROM
#define DS18B20_CMD_RECALL_E2         0xB8
#define DS18B20_CMD_READ_POWER_SUPPLY 0xB4
#define DS18B20_FAMILY_CODE           0x28
#define DS18B20_ROM_SIZE              8
#define DS18B20_SCRATCHPAD_SIZE       9 // incl. CRC

/** @brief driver return codes */
typedef enum {
    DS18B20_OK = 0,        // success note
    DS18B20_ERR_ARG,       // NULL or bad param
    DS18B20_ERR_NO_DEVICE, // no presence pulse, check wiring & pull-up
    DS18B20_ERR_CRC,       // CRC mismatch or all-zero data (line stuck low)
    DS18B20_ERR_FAMILY,    // valid ROM, but not a DS18B20
    DS18B20_ERR_BUS,       // backend call failed or read-back differs
} ds18b20_status_t;

/** @brief sensor resolution ie. the number of bits in the temperature reading */
typedef enum {
    DS18B20_RES_9BIT  = 0x1F, // 0.5 degC, 94 ms
    DS18B20_RES_10BIT = 0x3F, // 0.25 degC, 188 ms
    DS18B20_RES_11BIT = 0x5F, // 0.125 degC, 375 ms
    DS18B20_RES_12BIT = 0x7F, // 0.0625 degC, 750 ms
} ds18b20_resolution_t;

/**
 * @brief 1-Wire bus access, implemented by the platform, see ports/
 * @note every callback gets ctx as its first argument. All except open are required.
 */
typedef struct {
    void *ctx; // platform private data, passed to every callback

    /** @brief preps the bus hw -> half-duplex UART / open-drain GPIO, optional, may be NULL */
    ds18b20_status_t (*open)(void *ctx);

    /** @brief reset pulse + presence check, DS18B20_OK if a device answered, DS18B20_ERR_NO_DEVICE if not */
    ds18b20_status_t (*reset)(void *ctx);

    /** @brief writes one bit slot, bit is 0 or 1 */
    ds18b20_status_t (*write_bit)(void *ctx, uint8_t bit);

    /** @brief reads one bit slot, *bit is 0 or 1 */
    ds18b20_status_t (*read_bit)(void *ctx, uint8_t *bit);

    /** @brief delay 4 the conversion & EEPROM waits, under an RTOS it should yield */
    void (*delay_ms)(void *ctx, uint32_t ms);
} ds18b20_port_t;

/** @brief one sensor on the bus */
typedef struct {
    const ds18b20_port_t *port;
    uint8_t rom[DS18B20_ROM_SIZE];  // rom buffer is for storing the 8 B ROM code of the sensor, CRC checked
    bool match_rom; // true = MATCH_ROM, false = SKIP_ROM
    ds18b20_resolution_t resolution; // 4 the conversion timing
} ds18b20_t;

/**
 * @brief opens the bus & attaches 2 the single sensor on it (READ_ROM, so exactly one device)
 * @param dev sensor handle
 * @param port bus access, must stay valid while dev is used
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_init(ds18b20_t *dev, const ds18b20_port_t *port);

/**
 * @brief opens the bus & attaches 2 the sensor w/ the given ROM (multi-drop bus)
 * @param dev sensor handle
 * @param port bus access, must stay valid while dev is used
 * @param rom 8 B ROM code, CRC checked
 * @return DS18B20_OK, DS18B20_ERR_ARG on a bad ROM or another error code
 */
ds18b20_status_t ds18b20_init_rom(ds18b20_t *dev, const ds18b20_port_t *port, const uint8_t rom[DS18B20_ROM_SIZE]);

/**
 * @brief reads the ROM of the single device on the bus
 * @param port bus access
 * @param rom 8 B output
 * @return DS18B20_OK, DS18B20_ERR_CRC on a corrupted read or another error code
 */
ds18b20_status_t ds18b20_read_rom(const ds18b20_port_t *port, uint8_t rom[DS18B20_ROM_SIZE]);

/**
 * @brief reads all 9 scratchpad bytes, CRC checked
 * @param dev sensor handle
 * @param scratchpad 9 B output
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_read_scratchpad(ds18b20_t *dev, uint8_t scratchpad[DS18B20_SCRATCHPAD_SIZE]);

/**
 * @brief writes TH, TL & config 2 the scratchpad (RAM only), verified by read-back
 * @param dev sensor handle
 * @param th high alarm threshold in degC
 * @param tl low alarm threshold in degC
 * @param res new resolution
 * @return DS18B20_OK, DS18B20_ERR_BUS if the read-back differs or another error code
 * @note ds18b20_save_config() keeps the values across power cycles
 */
ds18b20_status_t ds18b20_write_config(ds18b20_t *dev, int8_t th, int8_t tl, ds18b20_resolution_t res);

/**
 * @brief changes only the resolution, TH / TL stay
 * @param dev sensor handle
 * @param res new resolution
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_set_resolution(ds18b20_t *dev, ds18b20_resolution_t res);

/**
 * @brief stores TH, TL & config in the EEPROM, blocks ~10 ms
 * @param dev sensor handle
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_save_config(ds18b20_t *dev);

/**
 * @brief starts a conversion & returns right away
 * @param dev sensor handle
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_start_conversion(ds18b20_t *dev);

/**
 * @brief starts a conversion on every sensor of the bus (SKIP_ROM + CONVERT_T)
 * @param port bus access
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_start_conversion_all(const ds18b20_port_t *port);

/**
 * @brief worst-case conversion time
 * @param res resolution
 * @return 94 / 188 / 375 / 750 ms
 */
uint32_t ds18b20_conversion_time_ms(ds18b20_resolution_t res);

/**
 * @brief reads the last conversion
 * @param dev sensor handle
 * @param raw 1/16 degC, undefined LSBs cleared below 12 bit
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_read_raw(ds18b20_t *dev, int16_t *raw);

/**
 * @brief reads the last conversion in degC
 * @param dev sensor handle
 * @param temp_c temperature in degC
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_read_temp(ds18b20_t *dev, float *temp_c);

/**
 * @brief blocking: starts a conversion, waits, reads degC
 * @param dev sensor handle
 * @param temp_c temperature in degC
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_measure(ds18b20_t *dev, float *temp_c);

/**
 * @brief raw 1-Wire reset + presence check, 4 other 1-Wire devices on the same bus
 * @param port bus access
 * @return DS18B20_OK if a device answered, DS18B20_ERR_NO_DEVICE if not or another error code
 */
ds18b20_status_t ds18b20_bus_reset(const ds18b20_port_t *port);

/**
 * @brief raw 1-Wire write, LSB first
 * @param port bus access
 * @param data bytes 2 send
 * @param size number of bytes
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_bus_write(const ds18b20_port_t *port, const uint8_t *data, size_t size);

/**
 * @brief raw 1-Wire read, LSB first, no CRC check
 * @param port bus access
 * @param data output
 * @param size number of bytes
 * @return DS18B20_OK or an error code
 */
ds18b20_status_t ds18b20_bus_read(const ds18b20_port_t *port, uint8_t *data, size_t size);

/**
 * @brief Dallas / Maxim CRC-8 (x^8 + x^5 + x^4 + 1)
 * @param data input
 * @param size number of bytes
 * @return CRC-8
 */
uint8_t ds18b20_crc8(const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif // TEMP_DS18B20_H

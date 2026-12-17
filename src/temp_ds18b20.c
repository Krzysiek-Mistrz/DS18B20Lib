/**
 * @file temp_ds18b20.c
 * @brief DS18B20 driver, platform independent protocol layer
 * @note public API is documented in temp_ds18b20.h, hardware only through ds18b20_port_t
 */

#include "temp_ds18b20.h"

#include <string.h>

/**
 * @brief checks that the port has every required callback
 * @param port bus access
 * @return true if usable, open is optional
 */
static bool port_valid(const ds18b20_port_t *port)
{
    return port != NULL && port->reset != NULL && port->write_bit != NULL &&
           port->read_bit != NULL && port->delay_ms != NULL;
}

/**
 * @brief calls the optional open callback
 * @param port valid bus access
 * @return DS18B20_OK or the callback error
 */
static ds18b20_status_t port_open(const ds18b20_port_t *port)
{
    return port->open != NULL ? port->open(port->ctx) : DS18B20_OK;
}

/**
 * @brief reset pulse + presence check
 * @param port valid bus access
 * @return DS18B20_OK, DS18B20_ERR_NO_DEVICE or the callback error
 */
static ds18b20_status_t port_reset(const ds18b20_port_t *port)
{
    return port->reset(port->ctx);
}

/**
 * @brief writes one bit slot
 * @param port valid bus access
 * @param bit 0 or 1
 * @return DS18B20_OK or the callback error
 */
static ds18b20_status_t port_write_bit(const ds18b20_port_t *port, uint8_t bit)
{
    return port->write_bit(port->ctx, bit);
}

/**
 * @brief reads one bit slot
 * @param port valid bus access
 * @param bit 0 or 1 output
 * @return DS18B20_OK or the callback error
 */
static ds18b20_status_t port_read_bit(const ds18b20_port_t *port, uint8_t *bit)
{
    return port->read_bit(port->ctx, bit);
}

/**
 * @brief delays through the port
 * @param port valid bus access
 * @param ms delay in ms
 */
static void port_delay_ms(const ds18b20_port_t *port, uint32_t ms)
{
    port->delay_ms(port->ctx, ms);
}

/**
 * @brief writes one byte, LSB first
 * @param port bus access
 * @param byte byte 2 send
 * @return DS18B20_OK or the backend error
 */
static ds18b20_status_t ow_write_byte(const ds18b20_port_t *port, uint8_t byte)
{
    // we write the byte to the bus one bit at a time, starting with the least significant bit in LSB
    for (uint8_t i = 0; i < 8; i++) {
        ds18b20_status_t st = port_write_bit(port, (byte >> i) & 0x01U);
        
        if (st != DS18B20_OK) {
            return st;
        }
    }

    return DS18B20_OK;
}

/**
 * @brief reads bytes, LSB first
 * @param port bus access
 * @param data output
 * @param size number of bytes
 * @return DS18B20_OK or the backend error
 */
static ds18b20_status_t ow_read_bytes(const ds18b20_port_t *port, uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        uint8_t byte = 0;

        for (uint8_t j = 0; j < 8; j++) {
            uint8_t bit = 0;
            ds18b20_status_t st = port_read_bit(port, &bit);

            if (st != DS18B20_OK) {
                return st;
            }

            byte |= (uint8_t)(bit << j);
        }

        data[i] = byte;
    }

    return DS18B20_OK;
}

/**
 * @brief checks if a buffer is all zeros
 * @param data buffer
 * @param size buffer length
 * @return true if every byte is 0
 */
static bool all_zero(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        if (data[i] != 0) {
            return false;
        }
    }

    return true;
}

/**
 * @brief validates a block whose last byte is its CRC-8
 * @param data block incl. the CRC byte
 * @param size block length incl. the CRC byte
 * @return DS18B20_OK or DS18B20_ERR_CRC
 * @note CRC of an all-zero block is 0, so a line stuck low would pass, all-zero data is rejected 2
 */
static ds18b20_status_t check_crc(const uint8_t *data, size_t size)
{
    if (all_zero(data, size) || ds18b20_crc8(data, size - 1) != data[size - 1]) {
        return DS18B20_ERR_CRC;
    }

    return DS18B20_OK;
}

/**
 * @brief resets the bus & addresses the sensor (MATCH_ROM w/ the stored ROM or SKIP_ROM)
 * @param dev sensor handle
 * @return DS18B20_OK or an error code
 */
static ds18b20_status_t select_device(ds18b20_t *dev)
{
    ds18b20_status_t st = port_reset(dev->port);

    if (st != DS18B20_OK) {
        return st;
    }
    if (!dev->match_rom) {
        // if match_rom is false, we use SKIP_ROM to address all devices on the bus
        return ow_write_byte(dev->port, DS18B20_CMD_SKIP_ROM);
    }

    st = ow_write_byte(dev->port, DS18B20_CMD_MATCH_ROM);

    // in loop we write the 8 bytes of the ROM code stored in dev->rom to the bus, LSB first.
    // we do that for bacasue we want 2 address a specific device on the bus, and the MATCH_ROM command requires us to send the ROM code of that device.
    for (uint8_t i = 0; i < DS18B20_ROM_SIZE && st == DS18B20_OK; i++) {
        st = ow_write_byte(dev->port, dev->rom[i]);
    }
    
    return st;
}

/**
 * @brief config register -> resolution, only bits R1:R0 matter
 * @param config scratchpad byte 4
 * @return resolution
 */
static ds18b20_resolution_t res_from_config(uint8_t config)
{
    return (ds18b20_resolution_t)((config & 0x60U) | 0x1FU);
}

uint8_t ds18b20_crc8(const uint8_t *data, size_t size)
{
    uint8_t crc = 0;

    for (size_t i = 0; i < size; i++) {
        uint8_t inbyte = data[i];

        for (uint8_t j = 0; j < 8; j++) {
            uint8_t mix = (crc ^ inbyte) & 0x01U;
            crc >>= 1;

            if (mix) {
                crc ^= 0x8CU;
            }

            inbyte >>= 1;
        }
    }

    return crc;
}

ds18b20_status_t ds18b20_bus_reset(const ds18b20_port_t *port)
{
    if (!port_valid(port)) {
        return DS18B20_ERR_ARG;
    }

    return port_reset(port);
}

ds18b20_status_t ds18b20_bus_write(const ds18b20_port_t *port, const uint8_t *data, size_t size)
{
    if (!port_valid(port) || (data == NULL && size > 0)) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = DS18B20_OK;

    for (size_t i = 0; i < size && st == DS18B20_OK; i++) {
        st = ow_write_byte(port, data[i]);
    }

    return st;
}

ds18b20_status_t ds18b20_bus_read(const ds18b20_port_t *port, uint8_t *data, size_t size)
{
    if (!port_valid(port) || (data == NULL && size > 0)) {
        return DS18B20_ERR_ARG;
    }

    return ow_read_bytes(port, data, size);
}

ds18b20_status_t ds18b20_read_rom(const ds18b20_port_t *port, uint8_t rom[DS18B20_ROM_SIZE])
{
    if (!port_valid(port) || rom == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = port_reset(port);

    if (st == DS18B20_OK) {
        st = ow_write_byte(port, DS18B20_CMD_READ_ROM);
    }
    if (st == DS18B20_OK) {
        st = ow_read_bytes(port, rom, DS18B20_ROM_SIZE);
    }
    if (st == DS18B20_OK) {
        st = check_crc(rom, DS18B20_ROM_SIZE);
    }

    return st;
}

/**
 * @brief checks the family code & reads the current resolution
 * @param dev sensor handle w/ ROM & bus set
 * @return DS18B20_OK, DS18B20_ERR_FAMILY if not a DS18B20 or another error code
 */
static ds18b20_status_t attach(ds18b20_t *dev)
{
    if (dev->rom[0] != DS18B20_FAMILY_CODE) {
        return DS18B20_ERR_FAMILY;
    }

    uint8_t sp[DS18B20_SCRATCHPAD_SIZE];
    ds18b20_status_t st = ds18b20_read_scratchpad(dev, sp);

    if (st == DS18B20_OK) {
        dev->resolution = res_from_config(sp[4]);
    }

    return st;
}

ds18b20_status_t ds18b20_init(ds18b20_t *dev, const ds18b20_port_t *port)
{
    if (dev == NULL || !port_valid(port)) {
        return DS18B20_ERR_ARG;
    }

    memset(dev, 0, sizeof(*dev));
    dev->port = port;
    dev->resolution = DS18B20_RES_12BIT;
    ds18b20_status_t st = port_open(port); // opening the bus is optional, but if it fails, the sensor is unreachable

    if (st == DS18B20_OK) {
        st = ds18b20_read_rom(port, dev->rom); // READ_ROM, so exactly one device on the bus
    }
    if (st == DS18B20_OK) {
        dev->match_rom = true;
        st = attach(dev); // checks the family code & reads the current resolution
    }

    return st;
}

ds18b20_status_t ds18b20_init_rom(ds18b20_t *dev, const ds18b20_port_t *port, const uint8_t rom[DS18B20_ROM_SIZE])
{
    if (dev == NULL || !port_valid(port) || rom == NULL) {
        return DS18B20_ERR_ARG;
    }

    memset(dev, 0, sizeof(*dev));
    dev->port = port;
    dev->resolution = DS18B20_RES_12BIT;
    memcpy(dev->rom, rom, DS18B20_ROM_SIZE);
    dev->match_rom = true;

    if (check_crc(dev->rom, DS18B20_ROM_SIZE) != DS18B20_OK) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = port_open(port);

    if (st == DS18B20_OK) {
        st = attach(dev);
    }

    return st;
}

ds18b20_status_t ds18b20_read_scratchpad(ds18b20_t *dev, uint8_t scratchpad[DS18B20_SCRATCHPAD_SIZE])
{
    if (dev == NULL || dev->port == NULL || scratchpad == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = select_device(dev);

    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->port, DS18B20_CMD_READ_SCRATCHPAD);
    }
    if (st == DS18B20_OK) {
        st = ow_read_bytes(dev->port, scratchpad, DS18B20_SCRATCHPAD_SIZE);
    }
    if (st == DS18B20_OK) {
        st = check_crc(scratchpad, DS18B20_SCRATCHPAD_SIZE);
    }

    return st;
}

ds18b20_status_t ds18b20_write_config(ds18b20_t *dev, int8_t th, int8_t tl, ds18b20_resolution_t res)
{
    if (dev == NULL || dev->port == NULL) {
        return DS18B20_ERR_ARG;
    }
    if (res != DS18B20_RES_9BIT && res != DS18B20_RES_10BIT &&
        res != DS18B20_RES_11BIT && res != DS18B20_RES_12BIT) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = select_device(dev);

    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->port, DS18B20_CMD_WRITE_SCRATCHPAD);
    }
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->port, (uint8_t)th);
    }
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->port, (uint8_t)tl);
    }
    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->port, (uint8_t)res);
    }

    // read back, the sensor must take it
    uint8_t sp[DS18B20_SCRATCHPAD_SIZE];

    if (st == DS18B20_OK) {
        st = ds18b20_read_scratchpad(dev, sp);
    }
    if (st == DS18B20_OK) {
        if (sp[2] != (uint8_t)th || sp[3] != (uint8_t)tl || res_from_config(sp[4]) != res) {
            return DS18B20_ERR_BUS;
        }

        dev->resolution = res;
    }

    return st;
}

ds18b20_status_t ds18b20_set_resolution(ds18b20_t *dev, ds18b20_resolution_t res)
{
    uint8_t sp[DS18B20_SCRATCHPAD_SIZE];
    ds18b20_status_t st = ds18b20_read_scratchpad(dev, sp);

    if (st != DS18B20_OK) {
        return st;
    }

    return ds18b20_write_config(dev, (int8_t)sp[2], (int8_t)sp[3], res);
}

ds18b20_status_t ds18b20_save_config(ds18b20_t *dev)
{
    if (dev == NULL || dev->port == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = select_device(dev);

    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->port, DS18B20_CMD_COPY_SCRATCHPAD);
    }
    if (st == DS18B20_OK) {
        port_delay_ms(dev->port, 10); // EEPROM write
    }

    return st;
}

ds18b20_status_t ds18b20_start_conversion(ds18b20_t *dev)
{
    if (dev == NULL || dev->port == NULL) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = select_device(dev); // select_device() does a reset, so the sensor is ready for the next command

    if (st == DS18B20_OK) {
        st = ow_write_byte(dev->port, DS18B20_CMD_CONVERT_T); // start conversion, returns right away
    }

    return st;
}

ds18b20_status_t ds18b20_start_conversion_all(const ds18b20_port_t *port)
{
    if (!port_valid(port)) {
        return DS18B20_ERR_ARG;
    }

    ds18b20_status_t st = port_reset(port);

    if (st == DS18B20_OK) {
        st = ow_write_byte(port, DS18B20_CMD_SKIP_ROM);
    }
    if (st == DS18B20_OK) {
        st = ow_write_byte(port, DS18B20_CMD_CONVERT_T);
    }

    return st;
}

uint32_t ds18b20_conversion_time_ms(ds18b20_resolution_t res)
{
    switch (res) {
        case DS18B20_RES_9BIT:  return 94;
        case DS18B20_RES_10BIT: return 188;
        case DS18B20_RES_11BIT: return 375;
        case DS18B20_RES_12BIT:
        default:                return 750;
    }
}

ds18b20_status_t ds18b20_read_raw(ds18b20_t *dev, int16_t *raw)
{
    if (raw == NULL) {
        return DS18B20_ERR_ARG;
    }

    uint8_t sp[DS18B20_SCRATCHPAD_SIZE];
    // read scratchpad, checks CRC & all-zero data, in scratchpad there is the 
    // last conversion result in bytes 0 & 1, LSB first
    ds18b20_status_t st = ds18b20_read_scratchpad(dev, sp); 

    if (st != DS18B20_OK) {
        return st;
    }

    // convert the 2 bytes to a signed 16 bit value, LSB first
    uint16_t value = ((uint16_t)sp[1] << 8) | sp[0];

    // below 12 bit the lowest bits are undefined
    switch (res_from_config(sp[4])) {
        case DS18B20_RES_9BIT:  value &= (uint16_t)~0x0007U; break;
        case DS18B20_RES_10BIT: value &= (uint16_t)~0x0003U; break;
        case DS18B20_RES_11BIT: value &= (uint16_t)~0x0001U; break;
        default: break;
    }

    *raw = (int16_t)value;

    return DS18B20_OK;
}

ds18b20_status_t ds18b20_read_temp(ds18b20_t *dev, float *temp_c)
{
    if (temp_c == NULL) {
        return DS18B20_ERR_ARG;
    }

    int16_t raw = 0;
    ds18b20_status_t st = ds18b20_read_raw(dev, &raw);

    if (st == DS18B20_OK) {
        *temp_c = (float)raw / 16.0f; // raw is in 1/16 degC
    }

    return st;
}

ds18b20_status_t ds18b20_measure(ds18b20_t *dev, float *temp_c)
{
    ds18b20_status_t st = ds18b20_start_conversion(dev);

    if (st != DS18B20_OK) {
        return st;
    }
    
    port_delay_ms(dev->port, ds18b20_conversion_time_ms(dev->resolution));

    return ds18b20_read_temp(dev, temp_c);
}

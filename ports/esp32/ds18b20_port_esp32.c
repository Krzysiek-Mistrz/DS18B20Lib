/**
 * @file ds18b20_port_esp32.c
 * @brief DS18B20 port, ESP32 ESP-IDF
 *
 * 1-Wire bit-banged on one open-drain GPIO, standard-speed timing 4m Maxim AN126. The timing-critical part of
 * every slot runs in a spinlock critical section (longest ~70 us). DQ can be any output GPIO (not 35-37 on
 * octal-PSRAM modules, not a strapping pin), external 4.7k pull-up 2 3.3 V.
 */
#include "ds18b20_port_esp32.h"

#include "esp_rom_sys.h"
#include "freertos/task.h"

// slot timing in us
#define OW_T_A  6   // write 1 / read: low time
#define OW_T_B  64  // write 1: recovery
#define OW_T_C  60  // write 0: low time
#define OW_T_D  10  // write 0: recovery
#define OW_T_E  9   // read: release 2 sample
#define OW_T_F  55  // read: rest of the slot
#define OW_T_H  480 // reset: low time
#define OW_T_I  70  // reset: release 2 presence sample
#define OW_T_J  410 // reset: rest of the presence window

/**
 * @brief pulls DQ low
 * @param hw bus
 */
static inline void dq_low(const ds18b20_esp32_ctx_t *hw)  { gpio_set_level(hw->pin, 0); }

/**
 * @brief releases DQ, the pull-up takes it high
 * @param hw bus
 */
static inline void dq_release(const ds18b20_esp32_ctx_t *hw) { gpio_set_level(hw->pin, 1); }

/**
 * @brief samples DQ
 * @param hw bus
 * @return line level
 */
static inline int  dq_read(const ds18b20_esp32_ctx_t *hw) { return gpio_get_level(hw->pin); }

/** @brief ds18b20_port_t::open */
static ds18b20_status_t port_open(void *ctx)
{
    ds18b20_esp32_ctx_t *hw = ctx;

    if (hw == NULL || !GPIO_IS_VALID_OUTPUT_GPIO(hw->pin)) {
        return DS18B20_ERR_ARG;
    }

    portMUX_INITIALIZE(&hw->lock);

    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << hw->pin,
        .mode         = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en   = hw->internal_pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };

    if (gpio_config(&cfg) != ESP_OK) {
        return DS18B20_ERR_BUS;
    }

    dq_release(hw);
    esp_rom_delay_us(OW_T_H); // line settles high

    return DS18B20_OK;
}

/** @brief ds18b20_port_t::reset */
static ds18b20_status_t port_reset(void *ctx)
{
    ds18b20_esp32_ctx_t *hw = ctx;

    if (dq_read(hw) == 0) { // idle must be high, else shorted or no pull-up
        return DS18B20_ERR_NO_DEVICE;
    }

    // the reset pulse has only a minimum length, may be preempted
    dq_low(hw);
    esp_rom_delay_us(OW_T_H);

    portENTER_CRITICAL(&hw->lock);
    dq_release(hw);
    esp_rom_delay_us(OW_T_I);
    int presence = (dq_read(hw) == 0);
    portEXIT_CRITICAL(&hw->lock);

    esp_rom_delay_us(OW_T_J);

    if (dq_read(hw) == 0) { // sensor must release the line after the presence window
        return DS18B20_ERR_NO_DEVICE;
    }

    return presence ? DS18B20_OK : DS18B20_ERR_NO_DEVICE;
}

/** @brief ds18b20_port_t::write_bit */
static ds18b20_status_t port_write_bit(void *ctx, uint8_t bit)
{
    ds18b20_esp32_ctx_t *hw = ctx;

    portENTER_CRITICAL(&hw->lock);
    dq_low(hw);

    if (bit) {
        esp_rom_delay_us(OW_T_A);
        dq_release(hw);
        portEXIT_CRITICAL(&hw->lock);
        esp_rom_delay_us(OW_T_B);
    } else {
        esp_rom_delay_us(OW_T_C);
        dq_release(hw);
        portEXIT_CRITICAL(&hw->lock);
        esp_rom_delay_us(OW_T_D);
    }

    return DS18B20_OK;
}

/** @brief ds18b20_port_t::read_bit */
static ds18b20_status_t port_read_bit(void *ctx, uint8_t *bit)
{
    ds18b20_esp32_ctx_t *hw = ctx;

    portENTER_CRITICAL(&hw->lock);
    dq_low(hw);
    esp_rom_delay_us(OW_T_A);
    dq_release(hw);
    esp_rom_delay_us(OW_T_E);
    int level = dq_read(hw);
    portEXIT_CRITICAL(&hw->lock);

    esp_rom_delay_us(OW_T_F);
    *bit = level ? 1U : 0U;

    return DS18B20_OK;
}

/** @brief ds18b20_port_t::delay_ms */
static void port_delay_ms(void *ctx, uint32_t ms)
{
    (void)ctx;

    TickType_t ticks = pdMS_TO_TICKS(ms);

    if (ticks * portTICK_PERIOD_MS < ms) {
        ticks++; // round up, w/ a 100 Hz tick 94 ms would become 90 ms
    }

    vTaskDelay(ticks > 0 ? ticks : 1);
}

void ds18b20_esp32_port(ds18b20_esp32_ctx_t *ctx, ds18b20_port_t *port)
{
    port->ctx       = ctx;
    port->open      = port_open;
    port->reset     = port_reset;
    port->write_bit = port_write_bit;
    port->read_bit  = port_read_bit;
    port->delay_ms  = port_delay_ms;
}

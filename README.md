# DS18B20Lib: DS18B20 temperature driver

![Version](https://img.shields.io/github/v/tag/Krzysiek-Mistrz/DS18B20Lib) [![CI](https://github.com/Krzysiek-Mistrz/DS18B20Lib/actions/workflows/ci.yml/badge.svg)](https://github.com/Krzysiek-Mistrz/DS18B20Lib/actions/workflows/ci.yml) ![License](https://img.shields.io/badge/license-Modified%20MIT-blue) ![C11](https://img.shields.io/badge/C-11-informational)

One API for the DS18B20 1-Wire sensor. The core is **platform independent**: no HAL, no ESP-IDF, no RTOS.
Hardware reaches it through a `ds18b20_port_t`, a few callbacks + a context pointer, same idea as in MeshLib.
Ready-made ports for STM32 & ESP32 are in `ports/`, for any other MCU you fill the struct yourself.
Part of the same family as [PortaLoRa](https://github.com/Krzysiek-Mistrz/PortaLoRa), written 4 a forest fire detection hackathon project. STM32L412 was the tested target.

The architecture diagram is in [docs/architecture.puml](docs/architecture.puml).

| File | What it is |
|---|---|
| `include/temp_ds18b20.h` | API, types, 1-Wire commands, `ds18b20_port_t` |
| `src/temp_ds18b20.c` | Shared protocol: ROM addressing, scratchpad, CRC, temperature math |
| `ports/stm32/` | STM32 HAL port, 1-Wire on a **half-duplex U(S)ART** |
| `ports/esp32/` | ESP-IDF port, 1-Wire **bit-banged on an open-drain GPIO** |
| `tests/run.sh` | Host tests of the core against a simulated sensor, only a C compiler needed |

## Features

- temperature as float °C or raw 1/16 °C, handy 4 LoRa payloads w/o floats
- one sensor via READ_ROM or several on one bus via a known ROM, `start_conversion_all` for all at once
- 9..12 bit resolution, TH / TL + EEPROM save, verified by read-back
- CRC-8 on ROM & scratchpad, all-zero reads r rejected
- platform independent core, hardware comes in through `ds18b20_port_t`

## Architecture

![architecture](docs/img/architecture.png)

Source in [docs/architecture.puml](docs/architecture.puml).

## Supported platforms and requirements

| Platform | Port | Status |
|---|---|---|
| STM32, any family w/ a half-duplex U(S)ART | `ports/stm32` | tested on STM32L412 |
| ESP32 | `ports/esp32`, bit-banged open-drain GPIO | builds in ESP-IDF, not verified on hardware |
| anything else | your own `ds18b20_port_t` | host tests run it against a simulated sensor |

Requirements: a C11 compiler, one 1-Wire line w/ a 4.7 kΩ pull-up, no parasite power. CMake 3.16+ if u use the provided
`CMakeLists.txt`, ESP-IDF 5.x for the ESP32 port, the vendor HAL for the STM32 port.

## Installation

```bash
git submodule add https://github.com/Krzysiek-Mistrz/DS18B20Lib.git
```

```cmake
# STM32 or any CMake firmware
add_subdirectory(DS18B20Lib)
target_link_libraries(firmware PRIVATE ds18b20)

# ESP-IDF, before include($ENV{IDF_PATH}/tools/cmake/project.cmake)
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/DS18B20Lib")
```

## The port

```c
typedef struct {
    void *ctx;                                          /* passed to every callback */
    ds18b20_status_t (*open)(void *ctx);                /* optional, may be NULL */
    ds18b20_status_t (*reset)(void *ctx);               /* reset pulse + presence, ERR_NO_DEVICE if none */
    ds18b20_status_t (*write_bit)(void *ctx, uint8_t bit);
    ds18b20_status_t (*read_bit)(void *ctx, uint8_t *bit);
    void (*delay_ms)(void *ctx, uint32_t ms);           /* conversion & EEPROM waits */
} ds18b20_port_t;
```

Everything except `open` is required, else `ds18b20_init()` returns `DS18B20_ERR_ARG`. The port must stay valid
while the sensor is used. A port for a new MCU = one `.c` file with these callbacks.

## CMake

`DS18B20_PORT` picks the ready-made port compiled next to the core:

| `DS18B20_PORT` | Compiled |
|---|---|
| `STM32` | core + `ports/stm32` |
| `ESP32` | core + `ports/esp32` |
| `NONE` | core only, bring your own port |
| empty | auto, ESP-IDF build -> `ESP32`, anything else -> `STM32` |

STM32: `add_subdirectory(../DS18B20Lib ${CMAKE_BINARY_DIR}/temp_ds18b20)` and link the `ds18b20` target.
ESP-IDF: `list(APPEND EXTRA_COMPONENT_DIRS ".../DS18B20Lib")` before `include($ENV{IDF_PATH}/...)`, the
component is named like the folder. Without CMake just add the files by hand, there are no platform macros.

## Wiring

```
3V3 ──┬───────────── DS18B20 VDD
      │
     4.7k
      │
MCU ──┴───────────── DS18B20 DQ
GND ──────────────── DS18B20 GND
```

The external 4.7 kΩ pull-up is required, parasite power is not supported.

## STM32

The U(S)ART runs in single-wire half-duplex mode and its TX pin is DQ, so the bit timing comes from the UART
hw and an RTOS cant disturb it. Reset is `0xF0` at 9600 baud, bits are `0x00` / `0xFF` at 115200 baud.

CubeMX: pick a U(S)ART, **Mode = Single Wire (Half-Duplex)**, TX pin as **Alternate Function Open Drain**, no pull
and check that `HAL_UART_MspInit()` says `GPIO_MODE_AF_OD`. DQ must be on a TX pin, e.g. on the Nucleo-32 L412KB
**PA9 = USART1_TX** works, PA8 doesnt. The header includes `main.h`, or set
`-DDS18B20_STM32_HAL_INCLUDE="\"stm32f4xx_hal.h\""`.

```c
#include "temp_ds18b20.h"
#include "ds18b20_port_stm32.h"
#include "usart.h"

static void rtos_delay(uint32_t ms) { osDelay(ms); }   /* optional, default is HAL_Delay() */

static ds18b20_stm32_ctx_t ds_ctx = { .huart = &huart1, .delay_ms = rtos_delay };
static ds18b20_port_t      ds_port;
static ds18b20_t           ds;

void sensor_task(void *arg)
{
    ds18b20_stm32_port(&ds_ctx, &ds_port);

    while (ds18b20_init(&ds, &ds_port) != DS18B20_OK) {
        osDelay(1000);
    }
    ds18b20_set_resolution(&ds, DS18B20_RES_10BIT);   /* 188 ms per conversion */

    for (;;) {
        float t;

        ds18b20_start_conversion(&ds);
        osDelay(ds18b20_conversion_time_ms(ds.resolution));
        if (ds18b20_read_temp(&ds, &t) == DS18B20_OK) {
            /* use t */
        }
        osDelay(5000);
    }
}
```

The driver re-inits the UART on every baud switch, so dont share it with anything else.

## ESP32

The DQ GPIO is open-drain and the slots are bit-banged with `esp_rom_delay_us()`, timing from Maxim AN126.
The timing-critical part of a slot, at most ~70 µs, runs in a spinlock critical section. Any output GPIO
works, avoid strapping pins and GPIO 35-37 on octal-PSRAM modules. Needs `esp_driver_gpio`, `esp_rom`, `freertos`.

```c
#include "temp_ds18b20.h"
#include "ds18b20_port_esp32.h"

static ds18b20_esp32_ctx_t ds_ctx = { .pin = GPIO_NUM_16, .internal_pullup = true };
static ds18b20_port_t      ds_port;
static ds18b20_t           ds;

void temp_task(void *arg)
{
    ds18b20_esp32_port(&ds_ctx, &ds_port);

    while (ds18b20_init(&ds, &ds_port) != DS18B20_OK) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    for (;;) {
        float t;

        if (ds18b20_measure(&ds, &t) == DS18B20_OK) {   /* yields via vTaskDelay */
            ESP_LOGI("ds18b20", "%.2f C", t);
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
```

The port delay rounds up to whole FreeRTOS ticks. Dont share one bus between tasks without a mutex.

## API

| Function | Purpose |
|---|---|
| `ds18b20_init(dev, port)` | Open the bus, READ_ROM of the **single** sensor, check CRC & family, read resolution |
| `ds18b20_init_rom(dev, port, rom)` | Same for a known ROM, several sensors on one bus |
| `ds18b20_read_rom(port, rom)` | READ_ROM, valid only with one device on the bus |
| `ds18b20_start_conversion(dev)` | Start a conversion, returns right away |
| `ds18b20_start_conversion_all(port)` | SKIP_ROM + CONVERT_T, starts every sensor at once |
| `ds18b20_conversion_time_ms(res)` | 94 / 188 / 375 / 750 ms for 9 / 10 / 11 / 12 bit |
| `ds18b20_read_temp(dev, &float)` | Last result in °C |
| `ds18b20_read_raw(dev, &int16)` | Last result in 1/16 °C, handy 4 LoRa payloads without floats |
| `ds18b20_measure(dev, &float)` | Start, wait, read, blocking |
| `ds18b20_set_resolution(dev, res)` | Change the resolution, TH / TL stay |
| `ds18b20_write_config(dev, th, tl, res)` | Write TH, TL & config, verified by read-back |
| `ds18b20_save_config(dev)` | Copy the scratchpad to EEPROM, survives a power cycle |
| `ds18b20_read_scratchpad(dev, buf9)` | Raw 9 bytes, CRC checked |
| `ds18b20_crc8(data, len)` | Dallas/Maxim CRC-8 |

| Code | Meaning |
|---|---|
| `DS18B20_OK` | Success |
| `DS18B20_ERR_NO_DEVICE` | No presence pulse or line stuck low, check wiring & pull-up |
| `DS18B20_ERR_CRC` | Corrupted read, all-zero data is rejected too |
| `DS18B20_ERR_FAMILY` | Not a DS18B20, family code is not `0x28` |
| `DS18B20_ERR_BUS` | A port call failed or a config write did not read back |
| `DS18B20_ERR_ARG` | NULL pointer, invalid parameter or an incomplete port |

The sensor powers up reading **85.0 °C**, always start a conversion before the first read.

## Testing

```bash
tests/run.sh                                                         # ASan + UBSan, only a C compiler
cmake -S . -B build -DDS18B20_PORT=NONE -DDS18B20_BUILD_TESTS=ON    # same tests through CTest
cmake --build build && ctest --test-dir build --output-on-failure
```

The tests run the core against a simulated 1-Wire sensor: ROM commands, scratchpad CRC, resolution, config
write w/ read-back, multi sensor addressing and every error path.

## Examples

The STM32 and ESP32 sections above hold copy-paste code 4 the ready-made ports.

## Contributing

Issues & PRs welcome, see [CONTRIBUTING.md](CONTRIBUTING.md).

## License

Built w/ ❤️ using pure C. Krzychu_Mistrz @ 2026 & See [LICENSE](LICENSE).
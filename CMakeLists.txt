# DS18B20 temperature sensor driver.
#
# The core (src/temp_ds18b20.c) is platform independent, hardware comes in through a ds18b20_port_t.
# Ready-made ports live in ports/, pick one with -DDS18B20_PORT=STM32|ESP32|NONE:
#   STM32 : ports/stm32, 1-Wire over a half-duplex U(S)ART, HAL
#   ESP32 : ports/esp32, bit-banged open-drain GPIO, ESP-IDF
#   NONE  : core only, bring your own ds18b20_port_t, any MCU, host tests ...
# Left empty it is detected: ESP-IDF build -> ESP32, anything else -> STM32.
#
# ESP-IDF : add this directory to EXTRA_COMPONENT_DIRS, it registers itself as a component
#           (named like the folder, so keep it DS18B20Lib).
# others  : add_subdirectory() it and link the `ds18b20` INTERFACE library to the firmware;
#           the sources are compiled with the firmware's own include paths (main.h, HAL).

if(NOT CMAKE_BUILD_EARLY_EXPANSION)  # ESP-IDF evaluates this file once in script mode
    set(DS18B20_PORT "" CACHE STRING "DS18B20 port: STM32, ESP32 or NONE (empty = auto)")
    set_property(CACHE DS18B20_PORT PROPERTY STRINGS "" STM32 ESP32 NONE)
endif()

if(NOT DS18B20_PORT)
    if(ESP_PLATFORM OR COMMAND idf_component_register)
        set(_ds18b20_port ESP32)
    else()
        set(_ds18b20_port STM32)
    endif()
else()
    string(TOUPPER "${DS18B20_PORT}" _ds18b20_port)
endif()

set(_ds18b20_core ${CMAKE_CURRENT_LIST_DIR}/src/temp_ds18b20.c)
set(_ds18b20_inc  ${CMAKE_CURRENT_LIST_DIR}/include)

if(COMMAND idf_component_register)
    if(_ds18b20_port STREQUAL "ESP32")
        idf_component_register(
            SRCS "src/temp_ds18b20.c" "ports/esp32/ds18b20_port_esp32.c"
            INCLUDE_DIRS "include" "ports/esp32"
            REQUIRES esp_driver_gpio freertos
            PRIV_REQUIRES esp_rom)
    elseif(_ds18b20_port STREQUAL "NONE")
        idf_component_register(SRCS "src/temp_ds18b20.c" INCLUDE_DIRS "include")
    else()
        message(FATAL_ERROR "DS18B20_PORT=${_ds18b20_port} is not usable in an ESP-IDF build (ESP32 or NONE)")
    endif()

elseif(_ds18b20_port STREQUAL "STM32" OR _ds18b20_port STREQUAL "NONE")
    add_library(ds18b20 INTERFACE)
    target_sources(ds18b20 INTERFACE ${_ds18b20_core})
    target_include_directories(ds18b20 INTERFACE ${_ds18b20_inc})
    if(_ds18b20_port STREQUAL "STM32")
        target_sources(ds18b20 INTERFACE ${CMAKE_CURRENT_LIST_DIR}/ports/stm32/ds18b20_port_stm32.c)
        target_include_directories(ds18b20 INTERFACE ${CMAKE_CURRENT_LIST_DIR}/ports/stm32)
    endif()

else()
    message(FATAL_ERROR "DS18B20_PORT must be STM32, ESP32 or NONE, got '${DS18B20_PORT}'")
endif()

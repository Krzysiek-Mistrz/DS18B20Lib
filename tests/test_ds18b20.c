// host tests of the DS18B20 core: a simulated 1-Wire sensor behind a ds18b20_port_t, no hardware needed
// build & run: tests/run.sh

#include <stdio.h>
#include <string.h>
#include "temp_ds18b20.h"

#define CHECK(cond) do { if (!(cond)) { printf("  FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static int failures;

typedef enum { S_IDLE, S_ROM_CMD, S_MATCH, S_FUNC, S_SEND, S_RECV } sim_state_t;

typedef struct {
    bool present;            // a sensor is on the bus
    bool open_fails;
    uint8_t rom[8];
    uint8_t scratch[9];      // incl. CRC
    sim_state_t state;
    uint8_t in_byte, in_bits;       // byte being assembled
    uint8_t out[9]; size_t out_len, out_pos; uint8_t out_bit;
    uint8_t match[8]; size_t match_pos;
    uint8_t recv[3]; size_t recv_pos;
    int converts, copies, delay_total, resets, opens;
    bool selected;
} sim_t;

static void sim_fix_crc(sim_t *s) { s->scratch[8] = ds18b20_crc8(s->scratch, 8); }

static void sim_begin_send(sim_t *s, const uint8_t *d, size_t n)
{
    memcpy(s->out, d, n); s->out_len = n; s->out_pos = 0; s->out_bit = 0; s->state = S_SEND;
}

static void sim_byte(sim_t *s, uint8_t b)
{
    switch (s->state) {
    case S_ROM_CMD:
        if (b == 0xCC) { s->selected = true; s->state = S_FUNC; }
        else if (b == 0x33) { sim_begin_send(s, s->rom, 8); }
        else if (b == 0x55) { s->match_pos = 0; s->state = S_MATCH; }
        else s->state = S_IDLE;
        break;
    case S_MATCH:
        s->match[s->match_pos++] = b;
        if (s->match_pos == 8) { s->selected = memcmp(s->match, s->rom, 8) == 0; s->state = s->selected ? S_FUNC : S_IDLE; }
        break;
    case S_FUNC:
        if (b == 0x44) { s->converts++; s->state = S_IDLE; }
        else if (b == 0xBE) { sim_begin_send(s, s->scratch, 9); }
        else if (b == 0x4E) { s->recv_pos = 0; s->state = S_RECV; }
        else if (b == 0x48) { s->copies++; s->state = S_IDLE; }
        else s->state = S_IDLE;
        break;
    case S_RECV:
        s->recv[s->recv_pos++] = b;
        if (s->recv_pos == 3) {
            s->scratch[2] = s->recv[0]; s->scratch[3] = s->recv[1]; s->scratch[4] = s->recv[2];
            sim_fix_crc(s); s->state = S_IDLE;
        }
        break;
    default: break;
    }
}

static ds18b20_status_t p_open(void *c) { sim_t *s = c; s->opens++; return s->open_fails ? DS18B20_ERR_BUS : DS18B20_OK; }

static ds18b20_status_t p_reset(void *c)
{
    sim_t *s = c;
    s->resets++; s->state = S_ROM_CMD; s->in_bits = 0; s->in_byte = 0; s->selected = false;
    return s->present ? DS18B20_OK : DS18B20_ERR_NO_DEVICE;
}

static ds18b20_status_t p_write(void *c, uint8_t bit)
{
    sim_t *s = c;
    s->in_byte |= (uint8_t)((bit & 1U) << s->in_bits);
    if (++s->in_bits == 8) { uint8_t b = s->in_byte; s->in_bits = 0; s->in_byte = 0; sim_byte(s, b); }
    return DS18B20_OK;
}

static ds18b20_status_t p_read(void *c, uint8_t *bit)
{
    sim_t *s = c;
    if (s->state != S_SEND || !s->present) { *bit = 1; return DS18B20_OK; } // idle bus reads high
    *bit = (s->out[s->out_pos] >> s->out_bit) & 1U;
    if (++s->out_bit == 8) { s->out_bit = 0; if (++s->out_pos == s->out_len) s->state = S_IDLE; }
    return DS18B20_OK;
}

static void p_delay(void *c, uint32_t ms) { ((sim_t *)c)->delay_total += (int)ms; }

static void sim_init(sim_t *s, ds18b20_port_t *port)
{
    memset(s, 0, sizeof(*s));
    s->present = true;
    s->rom[0] = 0x28; for (int i = 1; i < 7; i++) s->rom[i] = (uint8_t)(0x10 + i);
    s->rom[7] = ds18b20_crc8(s->rom, 7);
    // 25.0625 degC = 0x0191, TH 75, TL 70, 12 bit
    s->scratch[0] = 0x91; s->scratch[1] = 0x01; s->scratch[2] = 75; s->scratch[3] = 70; s->scratch[4] = 0x7F;
    s->scratch[5] = 0xFF; s->scratch[6] = 0x0C; s->scratch[7] = 0x10;
    sim_fix_crc(s);
    port->ctx = s; port->open = p_open; port->reset = p_reset;
    port->write_bit = p_write; port->read_bit = p_read; port->delay_ms = p_delay;
}

static void test_crc(void)
{
    printf("crc\n");
    // Maxim app note 27 example ROM: 02 1C B8 01 00 00 00 -> crc A2
    const uint8_t rom[7] = { 0x02, 0x1C, 0xB8, 0x01, 0x00, 0x00, 0x00 };
    CHECK(ds18b20_crc8(rom, 7) == 0xA2);
    CHECK(ds18b20_crc8(rom, 0) == 0);
}

static void test_init_and_measure(void)
{
    printf("init & measure\n");
    sim_t s; ds18b20_port_t port; ds18b20_t dev; float t = 0; int16_t raw = 0;
    sim_init(&s, &port);

    CHECK(ds18b20_init(&dev, &port) == DS18B20_OK);
    CHECK(s.opens == 1);
    CHECK(memcmp(dev.rom, s.rom, 8) == 0);
    CHECK(dev.resolution == DS18B20_RES_12BIT);

    CHECK(ds18b20_read_raw(&dev, &raw) == DS18B20_OK);
    CHECK(raw == 0x0191);
    CHECK(ds18b20_read_temp(&dev, &t) == DS18B20_OK);
    CHECK(t > 25.06f && t < 25.07f);

    CHECK(ds18b20_measure(&dev, &t) == DS18B20_OK);
    CHECK(s.converts == 1);
    CHECK(s.delay_total == 750);

    s.scratch[0] = 0x5E; s.scratch[1] = 0xFF; sim_fix_crc(&s); // -10.125 degC
    CHECK(ds18b20_read_temp(&dev, &t) == DS18B20_OK);
    CHECK(t < -10.12f && t > -10.13f);
}

static void test_init_rom_and_config(void)
{
    printf("init_rom & config\n");
    sim_t s; ds18b20_port_t port; ds18b20_t dev;
    sim_init(&s, &port);

    CHECK(ds18b20_init_rom(&dev, &port, s.rom) == DS18B20_OK);
    CHECK(ds18b20_write_config(&dev, 30, -5, DS18B20_RES_10BIT) == DS18B20_OK);
    CHECK(s.scratch[2] == 30 && s.scratch[3] == (uint8_t)-5 && s.scratch[4] == 0x3F);
    CHECK(dev.resolution == DS18B20_RES_10BIT);
    CHECK(ds18b20_set_resolution(&dev, DS18B20_RES_9BIT) == DS18B20_OK);
    CHECK(s.scratch[2] == 30 && s.scratch[4] == 0x1F); // TH / TL kept

    s.delay_total = 0;
    CHECK(ds18b20_save_config(&dev) == DS18B20_OK);
    CHECK(s.copies == 1 && s.delay_total == 10);

    // 9 bit: undefined LSBs cleared
    s.scratch[0] = 0x97; s.scratch[1] = 0x01; sim_fix_crc(&s);
    int16_t raw = 0;
    CHECK(ds18b20_read_raw(&dev, &raw) == DS18B20_OK);
    CHECK(raw == 0x0190);

    uint8_t bad[8]; memcpy(bad, s.rom, 8); bad[7] ^= 0xFF;
    CHECK(ds18b20_init_rom(&dev, &port, bad) == DS18B20_ERR_ARG);
    uint8_t other[8] = { 0x10, 1, 2, 3, 4, 5, 6, 0 }; other[7] = ds18b20_crc8(other, 7);
    CHECK(ds18b20_init_rom(&dev, &port, other) == DS18B20_ERR_FAMILY);

    // a different ROM on the bus must not answer MATCH_ROM
    sim_t s2; ds18b20_port_t port2; sim_init(&s2, &port2);
    s2.rom[1] ^= 1; s2.rom[7] = ds18b20_crc8(s2.rom, 7);
    CHECK(ds18b20_init_rom(&dev, &port2, s.rom) != DS18B20_OK);
}

static void test_errors(void)
{
    printf("errors\n");
    sim_t s; ds18b20_port_t port; ds18b20_t dev; float t;
    sim_init(&s, &port);

    s.present = false;
    CHECK(ds18b20_init(&dev, &port) == DS18B20_ERR_NO_DEVICE);
    CHECK(ds18b20_bus_reset(&port) == DS18B20_ERR_NO_DEVICE);

    sim_init(&s, &port); s.open_fails = true;
    CHECK(ds18b20_init(&dev, &port) == DS18B20_ERR_BUS);

    sim_init(&s, &port);
    CHECK(ds18b20_init(&dev, &port) == DS18B20_OK);
    s.scratch[8] ^= 0x55; // corrupt CRC
    CHECK(ds18b20_read_temp(&dev, &t) == DS18B20_ERR_CRC);

    CHECK(ds18b20_init(NULL, &port) == DS18B20_ERR_ARG);
    CHECK(ds18b20_init(&dev, NULL) == DS18B20_ERR_ARG);
    ds18b20_port_t incomplete = port; incomplete.delay_ms = NULL;
    CHECK(ds18b20_init(&dev, &incomplete) == DS18B20_ERR_ARG);
    ds18b20_port_t no_open = port; no_open.open = NULL; // open is optional
    sim_init(&s, &port);
    CHECK(ds18b20_init(&dev, &no_open) == DS18B20_OK);
    CHECK(ds18b20_write_config(&dev, 0, 0, (ds18b20_resolution_t)0x12) == DS18B20_ERR_ARG);
    CHECK(ds18b20_read_temp(&dev, NULL) == DS18B20_ERR_ARG);
}

static void test_bus_and_misc(void)
{
    printf("bus & misc\n");
    sim_t s; ds18b20_port_t port;
    sim_init(&s, &port);

    CHECK(ds18b20_bus_reset(&port) == DS18B20_OK);
    CHECK(ds18b20_start_conversion_all(&port) == DS18B20_OK);
    CHECK(s.converts == 1);

    uint8_t rom[8] = { 0 };
    CHECK(ds18b20_read_rom(&port, rom) == DS18B20_OK);
    CHECK(memcmp(rom, s.rom, 8) == 0);

    CHECK(ds18b20_conversion_time_ms(DS18B20_RES_9BIT) == 94);
    CHECK(ds18b20_conversion_time_ms(DS18B20_RES_10BIT) == 188);
    CHECK(ds18b20_conversion_time_ms(DS18B20_RES_11BIT) == 375);
    CHECK(ds18b20_conversion_time_ms(DS18B20_RES_12BIT) == 750);
}

int main(void)
{
    test_crc();
    test_init_and_measure();
    test_init_rom_and_config();
    test_errors();
    test_bus_and_misc();

    if (failures) { printf("%d FAILED\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}

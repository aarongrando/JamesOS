#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { EVENT_INIT, EVENT_DELAY, EVENT_COMMAND, EVENT_DATA, EVENT_BAUD };
typedef struct { uint32_t kind, value, first; } event_t;
static event_t events[512];
static uint32_t event_count;

static void record(uint32_t kind, uint32_t value, uint32_t first)
{
    assert(event_count < sizeof events / sizeof events[0]);
    events[event_count++] = (event_t){kind, value, first};
}
static void fm1_lcd_hw_init(void) { record(EVENT_INIT, 0u, 0u); }
static void fm1_delay_ms(uint32_t ms) { record(EVENT_DELAY, ms, 0u); }
static void fm1_lcd_wait(void) { }
static void fm1_lcd_deselect(void) { }
static void fm1_lcd_send_cmd(uint8_t command)
{ record(EVENT_COMMAND, command, 0u); }
static void fm1_lcd_send_data(const void *data, uint32_t length)
{
    /* Check the complete bytes sent for each polarity against FM-1 1.1. */
    static const uint8_t gamma[] = {
        0xd0, 0x0d, 0x14, 0x0b, 0x0b, 0x07, 0x3a, 0x44, 0x50, 0x08, 0x13, 0x13, 0x2d, 0x32
    };
    assert(event_count);
    event_t previous = events[event_count - 1u];
    if (previous.kind == EVENT_COMMAND && (previous.value == 0xe0u || previous.value == 0xe1u)) {
        assert(length == sizeof gamma);
        assert(memcmp(data, gamma, sizeof gamma) == 0);
    }
    record(EVENT_DATA, length, ((const uint8_t *)data)[0]);
}
static void fm1_lcd_baud(uint32_t baud) { record(EVENT_BAUD, baud, 0u); }
/* SMK-37 Pro: lcd.c also drives the RGB pad LEDs on the same bus (BR_CAP_PADS). */
#include "host_product.h"
#if BR_CAP_PADS
static void fm1_padled_send(const void *data, uint32_t length) { (void)data; (void)length; }
static void fm1_padled_done(void) { }
#endif

#include "../firmware/src/lcd.c"

int main(void)
{
    static const event_t prefix[] = {
        {EVENT_INIT, 0u, 0u}, {EVENT_DELAY, 80u, 0u},
#if BR_PRODUCT_SMK37
        {EVENT_COMMAND, 0x01u, 0u}, {EVENT_DELAY, 150u, 0u},
        {EVENT_COMMAND, 0x11u, 0u}, {EVENT_DELAY, 120u, 0u},
        {EVENT_COMMAND, 0xe0u, 0u}, {EVENT_DATA, 14u, 0xd0u},
        {EVENT_COMMAND, 0xe1u, 0u}, {EVENT_DATA, 14u, 0xd0u},
        {EVENT_COMMAND, 0x3au, 0u}, {EVENT_DATA, 1u, 0x55u},
        {EVENT_COMMAND, 0x36u, 0u}, {EVENT_DATA, 1u, 0u},
#else
        /* FM-1: M-VAVE's register values in M-VAVE's order (the newer FM-1s' screens need them) */
        {EVENT_COMMAND, 0x01u, 0u}, {EVENT_DELAY, 150u, 0u},
        {EVENT_COMMAND, 0x28u, 0u}, {EVENT_DELAY, 100u, 0u},
        {EVENT_COMMAND, 0x11u, 0u}, {EVENT_DELAY, 120u, 0u},
        {EVENT_COMMAND, 0xb2u, 0u}, {EVENT_DATA, 5u, 0x0cu},
        {EVENT_COMMAND, 0xb7u, 0u}, {EVENT_DATA, 1u, 0x56u},
        {EVENT_COMMAND, 0xbbu, 0u}, {EVENT_DATA, 1u, 0x18u},
        {EVENT_COMMAND, 0xc0u, 0u}, {EVENT_DATA, 1u, 0x2cu},
        {EVENT_COMMAND, 0xc2u, 0u}, {EVENT_DATA, 1u, 0x01u},
        {EVENT_COMMAND, 0xc3u, 0u}, {EVENT_DATA, 1u, 0x1fu},
        {EVENT_COMMAND, 0xc4u, 0u}, {EVENT_DATA, 1u, 0x20u},
        {EVENT_COMMAND, 0xc6u, 0u}, {EVENT_DATA, 1u, 0x0fu},
        {EVENT_COMMAND, 0xd0u, 0u}, {EVENT_DATA, 2u, 0xa6u},
        {EVENT_COMMAND, 0xe0u, 0u}, {EVENT_DATA, 14u, 0xd0u},
        {EVENT_COMMAND, 0xe1u, 0u}, {EVENT_DATA, 14u, 0xd0u},
        {EVENT_COMMAND, 0x36u, 0u}, {EVENT_DATA, 1u, 0u},
        {EVENT_COMMAND, 0x3au, 0u}, {EVENT_DATA, 1u, 0x55u},
        {EVENT_COMMAND, 0xe7u, 0u}, {EVENT_DATA, 1u, 0u},
        {EVENT_COMMAND, 0x51u, 0u}, {EVENT_DATA, 1u, 0xffu},
#endif
        {EVENT_COMMAND, 0x21u, 0u}, {EVENT_COMMAND, 0x13u, 0u},
        {EVENT_BAUD, 4u, 0u}
    };
    uint32_t i, delays = 0u;
    lcd_init();
    assert(event_count > sizeof prefix / sizeof prefix[0]);
    for (i = 0u; i < sizeof prefix / sizeof prefix[0]; ++i) {
        assert(events[i].kind == prefix[i].kind);
        assert(events[i].value == prefix[i].value);
        assert(events[i].first == prefix[i].first);
    }
    for (i = 0u; i < event_count; ++i)
        if (events[i].kind == EVENT_DELAY) ++delays;
    assert(delays == (BR_PRODUCT_SMK37 ? 3u : 4u));
    assert(events[event_count - 1u].kind == EVENT_COMMAND &&
           events[event_count - 1u].value == 0x29u);
    puts("LCD startup command order and waits: passed");
    return 0;
}

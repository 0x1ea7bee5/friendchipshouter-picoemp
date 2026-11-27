#pragma once

// Driver for single-wire addressable RGB LEDs (IN-PI554FCH, WS2812 and
// compatibles) using one RP2040 PIO state machine.
//
// Usage:
//   static uint32_t led_buf[1];
//   static rgbled_t led;
//   rgbled_init(&led, PIN_NEOPIXEL, led_buf, 1, RGBLED_ORDER_GRB);
//   rgbled_set(&led, 0, 255, 0, 0);
//   rgbled_show(&led);
//
// The driver is not thread-safe: use a given rgbled_t from one core only.
// Port-ish from adafruit library.

#include <stdbool.h>
#include <stdint.h>

#include "hardware/pio.h"
#include "pico/time.h"

#ifdef __cplusplus
extern "C" {
#endif

// Bit rate on the data line.
#ifndef RGBLED_FREQ_HZ
#define RGBLED_FREQ_HZ 800000
#endif

// Minimum low time between frames that makes the LEDs latch new data.
// IN-PI554FCH needs >= 80 us; WS2812B parts need >= 280 us.
#ifndef RGBLED_RESET_US
#define RGBLED_RESET_US 100
#endif

// Order in which the LEDs expect the colour bytes on the wire.
typedef enum {
    RGBLED_ORDER_GRB = 0, // IN-PI554FCH, WS2812(B), SK6812
    RGBLED_ORDER_RGB,
    RGBLED_ORDER_BRG,
} rgbled_order_t;

typedef struct {
    PIO pio;
    uint sm;
    uint offset;
    uint pin;
    uint32_t *pixels;        // caller-owned buffer, 0x00RRGGBB, unscaled
    uint16_t count;
    uint8_t brightness;      // 0-255, applied in rgbled_show()
    rgbled_order_t order;
    absolute_time_t ready_at; // earliest time the next frame may start
} rgbled_t;

// Pack a colour as 0x00RRGGBB.
static inline uint32_t rgbled_rgb(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

// Claim a PIO state machine (pio1 first, then pio0), load the program and
// drive all LEDs off. `pixels` must hold at least `count` entries and stay
// valid while the driver is in use. Returns false if no PIO state machine
// or instruction memory is free.
bool rgbled_init(rgbled_t *led, uint pin, uint32_t *pixels, uint16_t count,
                 rgbled_order_t order);

// Stop the state machine, release it and its program, and return the pin
// to a plain GPIO input.
void rgbled_deinit(rgbled_t *led);

// Set one pixel. Takes effect on the next rgbled_show().
void rgbled_set(rgbled_t *led, uint16_t index, uint8_t r, uint8_t g, uint8_t b);
void rgbled_set_color(rgbled_t *led, uint16_t index, uint32_t rgb);
uint32_t rgbled_get_color(const rgbled_t *led, uint16_t index);

void rgbled_fill(rgbled_t *led, uint32_t rgb);
void rgbled_clear(rgbled_t *led);

// Global brightness, 0 (off) to 255 (full). Stored colours are not altered.
void rgbled_set_brightness(rgbled_t *led, uint8_t brightness);

// True if a new frame can be sent without waiting for the reset period.
bool rgbled_ready(const rgbled_t *led);

// Send the pixel buffer. Waits only if the previous frame's reset period has
// not elapsed yet; returns as soon as the data is queued (roughly 30 us per
// pixel beyond the 8-pixel FIFO depth).
void rgbled_show(rgbled_t *led);

// Non-blocking variant: sends the buffer only if rgbled_ready(), otherwise
// returns false immediately. With 8 LEDs or fewer the whole frame fits in
// the PIO FIFO, so this never waits.
bool rgbled_try_show(rgbled_t *led);

// Convert HSV to 0x00RRGGBB. hue: 0-65535 for one full turn
// (0 = red, 21845 = green, 43690 = blue); sat and val: 0-255.
uint32_t rgbled_hsv(uint16_t hue, uint8_t sat, uint8_t val);

// Perceptual correction (gamma 2.6) for one channel / a packed colour.
uint8_t rgbled_gamma8(uint8_t x);
uint32_t rgbled_gamma32(uint32_t rgb);

#ifdef __cplusplus
}
#endif

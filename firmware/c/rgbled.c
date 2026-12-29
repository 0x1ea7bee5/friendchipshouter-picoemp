/*********************************************************
*
*       PORTED FROM THE ARDUINO LIBARY INTO C
*
***********************************************************/
#include "rgbled.h"

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/timer.h"

#include "rgbled.pio.h"

// Time to clock out one pixel (24 bits), rounded up to whole microseconds.
#define RGBLED_PIXEL_US ((24u * 1000000u + RGBLED_FREQ_HZ - 1) / RGBLED_FREQ_HZ)

static bool claim_on(PIO pio, rgbled_t *led) {
    if (!pio_can_add_program(pio, &rgbled_program)) {
        return false;
    }
    int sm = pio_claim_unused_sm(pio, false);
    if (sm < 0) {
        return false;
    }
    led->pio = pio;
    led->sm = (uint)sm;
    led->offset = (uint)pio_add_program(pio, &rgbled_program);
    return true;
}

bool rgbled_init(rgbled_t *led, uint pin, uint32_t *pixels, uint16_t count,
                 rgbled_order_t order) {
    led->pin = pin;
    led->pixels = pixels;
    led->count = count;
    led->order = order;
    led->brightness = 255;
    led->ready_at = get_absolute_time();

    // pio1 first: the PicoEMP fast trigger uses pio0 SM0 without claiming it.
    if (!claim_on(pio1, led) && !claim_on(pio0, led)) {
        led->pio = NULL;
        return false;
    }

    PIO pio = led->pio;
    uint sm = led->sm;

    pio_gpio_init(pio, pin);
    pio_sm_set_pins_with_mask(pio, sm, 0, 1u << pin);
    pio_sm_set_consecutive_pindirs(pio, sm, pin, 1, true);

    pio_sm_config c = rgbled_program_get_default_config(led->offset);
    sm_config_set_sideset_pins(&c, pin);
    // Shift left (MSB first), autopull after 24 bits.
    sm_config_set_out_shift(&c, false, true, 24);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);

    const uint cycles_per_bit = rgbled_T1 + rgbled_T2 + rgbled_T3;
    float div = (float)clock_get_hz(clk_sys) / ((float)RGBLED_FREQ_HZ * cycles_per_bit);
    sm_config_set_clkdiv(&c, div);

    pio_sm_init(pio, sm, led->offset, &c);
    pio_sm_set_enabled(pio, sm, true);

    // Drive everything off; this also ends the IN-PI554FCH's power-up
    // self-test, which otherwise leaves the blue LED lit.
    rgbled_clear(led);
    rgbled_show(led);
    return true;
}

void rgbled_deinit(rgbled_t *led) {
    if (led->pio == NULL) {
        return;
    }
    pio_sm_set_enabled(led->pio, led->sm, false);
    pio_remove_program(led->pio, &rgbled_program, led->offset);
    pio_sm_unclaim(led->pio, led->sm);
    gpio_init(led->pin);
    led->pio = NULL;
}

void rgbled_set(rgbled_t *led, uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    rgbled_set_color(led, index, rgbled_rgb(r, g, b));
}

void rgbled_set_color(rgbled_t *led, uint16_t index, uint32_t rgb) {
    if (index < led->count) {
        led->pixels[index] = rgb & 0xFFFFFFu;
    }
}

uint32_t rgbled_get_color(const rgbled_t *led, uint16_t index) {
    return index < led->count ? led->pixels[index] : 0;
}

void rgbled_fill(rgbled_t *led, uint32_t rgb) {
    for (uint16_t i = 0; i < led->count; i++) {
        led->pixels[i] = rgb & 0xFFFFFFu;
    }
}

void rgbled_clear(rgbled_t *led) {
    rgbled_fill(led, 0);
}

void rgbled_set_brightness(rgbled_t *led, uint8_t brightness) {
    led->brightness = brightness;
}

bool rgbled_ready(const rgbled_t *led) {
    return absolute_time_diff_us(get_absolute_time(), led->ready_at) <= 0;
}

void rgbled_show(rgbled_t *led) {
    if (led->pio == NULL) {
        return;
    }

    // The previous frame must be followed by a full reset period before new
    // data starts, or the LEDs treat it as a continuation.
    busy_wait_until(led->ready_at);

    // brightness 255 -> scale 256 -> colours unchanged; 0 -> all off.
    const uint32_t scale = (uint32_t)led->brightness + 1;

    for (uint16_t i = 0; i < led->count; i++) {
        uint32_t c = led->pixels[i];
        uint32_t r = (((c >> 16) & 0xFF) * scale) >> 8;
        uint32_t g = (((c >> 8) & 0xFF) * scale) >> 8;
        uint32_t b = ((c & 0xFF) * scale) >> 8;

        uint32_t word;
        switch (led->order) {
            case RGBLED_ORDER_RGB: word = (r << 16) | (g << 8) | b; break;
            case RGBLED_ORDER_BRG: word = (b << 16) | (r << 8) | g; break;
            case RGBLED_ORDER_GRB:
            default:               word = (g << 16) | (r << 8) | b; break;
        }
        // 24 data bits go in the top of the word (MSB-first shift).
        pio_sm_put_blocking(led->pio, led->sm, word << 8);
    }

    // Words still in the FIFO, plus the one being shifted out, must finish
    // before the reset period can start.
    uint32_t pending = pio_sm_get_tx_fifo_level(led->pio, led->sm) + 1;
    led->ready_at = make_timeout_time_us(pending * RGBLED_PIXEL_US + RGBLED_RESET_US);
}

bool rgbled_try_show(rgbled_t *led) {
    if (!rgbled_ready(led)) {
        return false;
    }
    rgbled_show(led);
    return true;
}

uint32_t rgbled_hsv(uint16_t hue, uint8_t sat, uint8_t val) {
    // Split the colour wheel into 6 sectors of 65536/6 each.
    uint32_t h = (uint32_t)hue * 6;
    uint32_t sector = h >> 16;          // 0..5
    uint32_t frac = (h >> 8) & 0xFF;    // position inside the sector

    uint32_t v = val;
    uint32_t p = v * (255 - sat) / 255;
    uint32_t q = v * (255 - (sat * frac) / 255) / 255;
    uint32_t t = v * (255 - (sat * (255 - frac)) / 255) / 255;

    switch (sector) {
        case 0:  return rgbled_rgb(v, t, p);
        case 1:  return rgbled_rgb(q, v, p);
        case 2:  return rgbled_rgb(p, v, t);
        case 3:  return rgbled_rgb(p, q, v);
        case 4:  return rgbled_rgb(t, p, v);
        default: return rgbled_rgb(v, p, q);
    }
}

// round(255 * (i / 255) ^ 2.6)
static const uint8_t gamma_table[256] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   1,   1,   1,   1,   1,   1,   1,   1,
      1,   1,   1,   1,   2,   2,   2,   2,   2,   2,   2,   2,   3,   3,   3,   3,
      3,   3,   4,   4,   4,   4,   5,   5,   5,   5,   5,   6,   6,   6,   6,   7,
      7,   7,   8,   8,   8,   9,   9,   9,  10,  10,  10,  11,  11,  11,  12,  12,
     13,  13,  13,  14,  14,  15,  15,  16,  16,  17,  17,  18,  18,  19,  19,  20,
     20,  21,  21,  22,  22,  23,  24,  24,  25,  25,  26,  27,  27,  28,  29,  29,
     30,  31,  31,  32,  33,  34,  34,  35,  36,  37,  38,  38,  39,  40,  41,  42,
     42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  52,  53,  54,  55,  56,  57,
     58,  59,  60,  61,  62,  63,  64,  65,  66,  68,  69,  70,  71,  72,  73,  75,
     76,  77,  78,  80,  81,  82,  84,  85,  86,  88,  89,  90,  92,  93,  94,  96,
     97,  99, 100, 102, 103, 105, 106, 108, 109, 111, 112, 114, 115, 117, 119, 120,
    122, 124, 125, 127, 129, 130, 132, 134, 136, 137, 139, 141, 143, 145, 146, 148,
    150, 152, 154, 156, 158, 160, 162, 164, 166, 168, 170, 172, 174, 176, 178, 180,
    182, 184, 186, 188, 191, 193, 195, 197, 199, 202, 204, 206, 209, 211, 213, 215,
    218, 220, 223, 225, 227, 230, 232, 235, 237, 240, 242, 245, 247, 250, 252, 255,
};

uint8_t rgbled_gamma8(uint8_t x) {
    return gamma_table[x];
}

uint32_t rgbled_gamma32(uint32_t rgb) {
    return rgbled_rgb(gamma_table[(rgb >> 16) & 0xFF],
                      gamma_table[(rgb >> 8) & 0xFF],
                      gamma_table[rgb & 0xFF]);
}

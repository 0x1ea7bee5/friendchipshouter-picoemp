#include "ledstatus.h"

#include "pico/stdlib.h"
#include "picoemp.h"

// Colour for LED_TRIGGER_WAIT (0xRRGGBB). Solid, since the main loop is
// blocked while waiting for the trigger and can't animate anyway.
#define COLOR_TRIGGER_WAIT 0x0000FF   // blue

#define DEFAULT_BRIGHTNESS 64         // 0-255; full white on 4 LEDs is bright

// Charge-meter thresholds and settings (CHARGE_*) are in ledstatus.h.


// A frame-table animation. ticks_per_frame: how many FRAME_US ticks each row
// of the table is shown (5 ticks = 100 ms). Animations loop.
typedef struct {
    const char *name;                     // shown by the [v]isuals command
    const uint32_t (*frames)[NUM_LEDS];
    uint32_t count;
    uint32_t ticks_per_frame;
} anim_t;

static const anim_t armed_anim   = { "armed",   armed_frames,   ARMED_FRAME_COUNT,   5 }; // 100 ms/frame
static const anim_t charged_anim = { "charged", charged_frames, CHARGED_FRAME_COUNT, 5 }; // 100 ms/frame

// One entry per idle animation, indexed by idle_anim_state_t.
static const anim_t idle_anims[] = {
    [IDLE_RAINBOW_ZAP]     = { "rainbow_zap",     rainbow_zap_frames,     RAINBOW_ZAP_FRAME_COUNT,      5 }, // 100 ms/frame
    [IDLE_RAINBOW_BREATHE] = { "rainbow_breathe", rainbow_breathe_frames, RAINBOW_BREATHE_FRAME_COUNT, 10 }, // 200 ms/frame
    [IDLE_PINK_BLUE_WHITE] = { "pink_blue_white", pink_blue_white,        PINK_BLUE_WHITE_FRAME_COUNT, 10 }, // 200 ms/frame
};
#define IDLE_ANIM_COUNT (sizeof(idle_anims) / sizeof(idle_anims[0]))

static uint32_t led_buf[NUM_LEDS];
static rgbled_t strip;
static bool initialized = false;

static led_state_t state = LED_IDLE;
static idle_anim_state_t idle_anim = IDLE_RAINBOW_ZAP;
static uint32_t tick_count;        // ticks since the current state/animation started
static absolute_time_t next_frame;
static bool meter_on = false;      // currently showing the meter instead of idle
static uint8_t brightness = DEFAULT_BRIGHTNESS;   // for everything except the meter
static int charge_level = 0;       // 0-based meter level, 0..CHARGE_LEVELS-1

// Start the current state/animation from its first frame on the next tick.
static void restart(void) {
    tick_count = 0;
    next_frame = get_absolute_time();
}

bool ledstatus_init(uint pin) {
    initialized = rgbled_init(&strip, pin, led_buf, NUM_LEDS, RGBLED_ORDER_GRB);
    if (initialized) {
        rgbled_set_brightness(&strip, brightness);
    }
    restart();
    return initialized;
}

void ledstatus_set_state(led_state_t new_state) {
    if (new_state == state) {
        return;   // safe to call every loop pass: the animation keeps running
    }
    state = new_state;
    restart();
}

led_state_t ledstatus_get_state(void) {
    return state;
}

void ledstatus_set_idle_anim(idle_anim_state_t anim) {
    if ((uint32_t)anim >= IDLE_ANIM_COUNT || anim == idle_anim) {
        return;
    }
    idle_anim = anim;
    if (state == LED_IDLE) {
        restart();
    }
}

uint32_t ledstatus_next_idle_anim(void) {
    ledstatus_set_idle_anim((idle_anim_state_t)((idle_anim + 1) % IDLE_ANIM_COUNT));
    return (uint32_t)idle_anim;
}

uint32_t ledstatus_idle_anim_count(void) {
    return IDLE_ANIM_COUNT;
}

const char *ledstatus_idle_anim_name(uint32_t index) {
    return index < IDLE_ANIM_COUNT ? idle_anims[index].name : "?";
}

void ledstatus_set_brightness(uint8_t b) {
    brightness = b;
    next_frame = get_absolute_time();   // apply on the next tick
}

// Fill the pixel buffer for the current state and tick.
// Load the row of `a` that is due at the current tick into the pixel buffer.
static void play_anim(const anim_t *a) {
    uint32_t f = (tick_count / a->ticks_per_frame) % a->count;
    for (int i = 0; i < NUM_LEDS; i++) {
        rgbled_set_color(&strip, i, a->frames[f][i]);
    }
}

// Averaged voltage on the CHARGED line, or a negative value if the pin has no
// ADC (the caller then falls back to the state-based animations).
static float read_charge_v(void) {
    uint32_t sum = 0;
    for (int i = 0; i < CHARGE_ADC_AVG; i++) {
        uint32_t raw = picoemp_read_charged_adc();
        if (raw == PICOEMP_ADC_NONE) {
            return -1.0f;
        }
        sum += raw;
    }
    return ADC_TO_V((float)sum / CHARGE_ADC_AVG);
}

// Draw the charge meter for voltage v.
static void play_charge_meter(float v) {
    // Position on the meter in level steps: 0.0 at EMPTY, 3.0 at FULL.
    const float step = (CHARGE_V_EMPTY - CHARGE_V_FULL) / (CHARGE_LEVELS - 1);
    float pos = (CHARGE_V_EMPTY - v) / step;

    // Move to the nearest level, but only once past the midpoint + hysteresis.
    while (charge_level < CHARGE_LEVELS - 1 && pos > charge_level + 0.5f + CHARGE_HYST) {
        charge_level++;
    }
    while (charge_level > 0 && pos < charge_level - 0.5f - CHARGE_HYST) {
        charge_level--;
    }

    int lit = charge_level + 1;                             // 1..4 LEDs
    uint32_t scale = (uint32_t)lit * 256 / CHARGE_LEVELS;   // 25/50/75/100%
    uint32_t r = (((CHARGE_COLOR >> 16) & 0xFF) * scale) >> 8;
    uint32_t g = (((CHARGE_COLOR >> 8) & 0xFF) * scale) >> 8;
    uint32_t b = ((CHARGE_COLOR & 0xFF) * scale) >> 8;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;

    for (int i = 0; i < NUM_LEDS; i++) {
        rgbled_set_color(&strip, i, i < lit ? rgbled_rgb(r, g, b) : 0);
    }
}

static void render(void) {
    rgbled_set_brightness(&strip, brightness);

    // Trigger wait always wins: the loop is blocked, so show it plainly.
    if (state == LED_TRIGGER_WAIT) {
        rgbled_fill(&strip, COLOR_TRIGGER_WAIT);
        return;
    }

    float v = read_charge_v();
    if (v < 0.0f) {
        // No ADC on the CHARGED pin: fall back to the state animations.
        meter_on = false;
        switch (state) {
            case LED_ARMED:   play_anim(&armed_anim);              break;
            case LED_CHARGED: play_anim(&charged_anim);            break;
            default:          play_anim(&idle_anims[idle_anim]);   break;
        }
        return;
    }

    // Idle above CHARGE_V_IDLE, meter below CHARGE_V_METER_ON, armed or not.
    // In between, keep the current display.
    if (meter_on && v > CHARGE_V_IDLE) {
        meter_on = false;
    } else if (!meter_on && v < CHARGE_V_METER_ON) {
        meter_on = true;
    }

    if (meter_on) {
        rgbled_set_brightness(&strip, 255);   // meter brightness is absolute
        play_charge_meter(v);
    } else {
        play_anim(&idle_anims[idle_anim]);
    }
}

void ledstatus_tick(void) {
    if (!initialized) {
        return;
    }

    absolute_time_t now = get_absolute_time();
    if (absolute_time_diff_us(now, next_frame) > 0) {
        return;   // next frame not due yet
    }

    render();
    if (!rgbled_try_show(&strip)) {
        return;   // LED still latching the previous frame; retry next pass
    }
    tick_count++;

    next_frame = delayed_by_us(next_frame, FRAME_US);
    if (absolute_time_diff_us(next_frame, now) > 0) {
        // Fell behind (e.g. main loop blocked during a pulse): resume from
        // now instead of rushing through the missed frames.
        next_frame = delayed_by_us(now, FRAME_US);
    }
}

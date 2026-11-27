#include "ledstatus.h"

#include "pico/stdlib.h"

// Colour for LED_TRIGGER_WAIT (0xRRGGBB). Solid, since the main loop is
// blocked while waiting for the trigger and can't animate anyway.
#define COLOR_TRIGGER_WAIT 0x0000FF   // blue

#define DEFAULT_BRIGHTNESS 64         // 0-255; full white on 4 LEDs is bright

// A frame-table animation. ticks_per_frame: how many FRAME_US ticks each row
// of the table is shown (5 ticks = 100 ms). Animations loop.
typedef struct {
    const uint32_t (*frames)[NUM_LEDS];
    uint32_t count;
    uint32_t ticks_per_frame;
} anim_t;

static const anim_t armed_anim   = { armed_frames,   ARMED_FRAME_COUNT,   5 }; // 100 ms/frame
static const anim_t charged_anim = { charged_frames, CHARGED_FRAME_COUNT, 5 }; // 100 ms/frame

// One entry per idle animation, indexed by idle_anim_state_t.
static const anim_t idle_anims[] = {
    [IDLE_RAINBOW_ZAP]     = { rainbow_zap_frames,     RAINBOW_ZAP_FRAME_COUNT,      5 }, // 100 ms/frame
    [IDLE_RAINBOW_BREATHE] = { rainbow_breathe_frames, RAINBOW_BREATHE_FRAME_COUNT, 10 }, // 200 ms/frame
};
#define IDLE_ANIM_COUNT (sizeof(idle_anims) / sizeof(idle_anims[0]))

static uint32_t led_buf[NUM_LEDS];
static rgbled_t strip;
static bool initialized = false;

static led_state_t state = LED_IDLE;
static idle_anim_state_t idle_anim = IDLE_RAINBOW_ZAP;
static uint32_t tick_count;        // ticks since the current state/animation started
static absolute_time_t next_frame;

// Start the current state/animation from its first frame on the next tick.
static void restart(void) {
    tick_count = 0;
    next_frame = get_absolute_time();
}

bool ledstatus_init(uint pin) {
    initialized = rgbled_init(&strip, pin, led_buf, NUM_LEDS, RGBLED_ORDER_GRB);
    if (initialized) {
        rgbled_set_brightness(&strip, DEFAULT_BRIGHTNESS);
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

void ledstatus_set_brightness(uint8_t brightness) {
    rgbled_set_brightness(&strip, brightness);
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

static void render(void) {
    switch (state) {
        case LED_IDLE:
            play_anim(&idle_anims[idle_anim]);
            break;
        case LED_ARMED:
            play_anim(&armed_anim);
            break;
        case LED_CHARGED:
            play_anim(&charged_anim);
            break;
        case LED_TRIGGER_WAIT:
            rgbled_fill(&strip, COLOR_TRIGGER_WAIT);
            break;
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

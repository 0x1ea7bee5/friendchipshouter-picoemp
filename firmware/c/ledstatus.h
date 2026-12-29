#pragma once
#include "rgbled.h"
#define NUM_LEDS 4
#define FRAME_US 20000
#include <stdint.h>

// Charge meter. The CHARGED line is active-low, 0.84v is roughly fully charged, and 3.15 is roughly
// fully discharged. 
//   above CHARGE_V_IDLE : idle animation (capacitor empty)
//   otherwise           : meter
//   >= CHARGE_V_EMPTY   : level 1 -> LED 1 red at 25%
//   <= CHARGE_V_FULL    : level 4 -> LEDs 1-4 red at 100%
#define CHARGE_V_IDLE      3.16f
// Hold threshold: once idle, the meter only turns on again below this. Between
// CHARGE_V_METER_ON and CHARGE_V_IDLE the display keeps whatever it was
// showing, so ADC noise near the threshold doesn't flicker.
#define CHARGE_V_METER_ON  3.15f
#define CHARGE_V_EMPTY   3.18f
#define CHARGE_V_FULL    0.81f
#define CHARGE_LEVELS    4
#define CHARGE_COLOR     0xFF0000     // red
#define CHARGE_ADC_AVG   8            // ADC samples averaged per frame
// Hysteresis as a fraction of one level step (~0.08 V), so the meter doesn't
// flicker when the voltage sits on a boundary.
#define CHARGE_HYST      0.1f

#define ADC_TO_V(raw)    ((raw) * 3.3f / 4095.0f)

/*
*   Helper for LED status control/
*   Also includes state machine for other cool effects
*
*/

// Defining Overall States
typedef enum {
    LED_IDLE,
    LED_ARMED,
    LED_CHARGED,
    LED_TRIGGER_WAIT
} led_state_t;

// Defining special idle animations
typedef enum {
    IDLE_RAINBOW_ZAP,
    IDLE_RAINBOW_BREATHE,
    IDLE_PINK_BLUE_WHITE,
    //IDLE_PURPLE_SHIMMER,
} idle_anim_state_t;


// Defining the frame buffers for the animations. Each frame is is a hex
static const uint32_t rainbow_zap_frames[][NUM_LEDS] = {
    { 0x000000, 0x000000, 0x000000, 0x000000 }, //-1: nothing
    { 0xFFFFFF, 0x000000, 0x000000, 0x000000 }, //0: White
    { 0xFF0000, 0xFFFFFF, 0x000000, 0x000000 }, //1: White then red
    { 0xFF8800, 0xFF0000, 0xFFFFFF, 0x000000 }, //2: White red orange
    { 0xFFFF00, 0xFF8800, 0xFF0000, 0xFFFFFF }, //3: White red orange yellow
    { 0xFFFFFF, 0xFFFF00, 0xFF8800, 0xFF0000 }, //4: Red orange yellow white
    { 0x00FF00, 0xFFFFFF, 0xFFFF00, 0xFF8800 }, //5: Orange yellow white green
    { 0x00FFFF, 0x00FF00, 0xFFFFFF, 0xFFFF00 }, //6: Yellow white green cyan
    { 0x0000FF, 0x00FFFF, 0x00FF00, 0xFFFFFF }, //7: White green cyan blue
    { 0xFFFFFF, 0x0000FF, 0x00FFFF, 0x00FF00 }, //8: Green cyan blue white
    { 0xBB00FF, 0xFFFFFF, 0x0000FF, 0x00FFFF }, //9: Cyan blue white purple
    { 0xFF00FF, 0xBB00FF, 0xFFFFFF, 0x0000FF }, //10: Blue white purple pink
    { 0x000000, 0xFF00FF, 0xBB00FF, 0xFFFFFF }, //11: white purple pink
    { 0x000000, 0xFF0000, 0xFF00FF, 0xBB00FF }, //12: purple pink red
    { 0x000000, 0x000000, 0x000000, 0xFF00FF }, //13: pink

};

//static const uint32_t rainbow_zap_frames[][NUM_LEDS] = {{ 0x000000, 0x000000, 0x000000, 0x000000 }};


#define RAINBOW_ZAP_FRAME_COUNT \
    (sizeof(rainbow_zap_frames) / sizeof(rainbow_zap_frames[0]))

// Fade between two colors
static const uint32_t rainbow_breathe_frames[][NUM_LEDS] = {
    { 0x00FF00, 0xFFFF00, 0xFF8800, 0xFF0000 }, //   0%  START: green yellow orange red
    { 0x33CC33, 0xF1CC33, 0xCC6D33, 0xCC3333 }, //  20%
    { 0x669966, 0xE49966, 0x995266, 0x996666 }, //  40%
    { 0x996699, 0xD66699, 0x663699, 0x669999 }, //  60%
    { 0xCC33CC, 0xC933CC, 0x331BCC, 0x33CCCC }, //  80%
    { 0xFF00FF, 0xBB00FF, 0x0000FF, 0x00FFFF }, // 100%  END: pink purple blue cyan
    { 0xCC33CC, 0xC933CC, 0x331BCC, 0x33CCCC }, //  80%
    { 0x996699, 0xD66699, 0x663699, 0x669999 }, //  60%
    { 0x669966, 0xE49966, 0x995266, 0x996666 }, //  40%
    { 0x33CC33, 0xF1CC33, 0xCC6D33, 0xCC3333 }, //  20%
};
#define RAINBOW_BREATHE_FRAME_COUNT \
    (sizeof(rainbow_breathe_frames) / sizeof(rainbow_breathe_frames[0]))


static const uint32_t pink_blue_white[][NUM_LEDS] = {
    { 0xFF00FF, 0x00B4FF, 0xFFFFFF, 0x00B4FF }, //   pink blue white blue
    { 0x00B4FF, 0xFF00FF, 0x00B4FF, 0xFFFFFF }, //   blue pink blue white
    { 0xFFFFFF, 0x00B4FF, 0xFF00FF, 0x00B4FF }, //   white blue pink blue
    { 0x00B4FF, 0xFFFFFF, 0x00B4FF, 0xFF00FF }, //   blue white blue pink     
};
#define PINK_BLUE_WHITE_FRAME_COUNT \
    (sizeof(pink_blue_white) / sizeof(pink_blue_white[0]))




static const uint32_t armed_frames[][NUM_LEDS] = {
    { 0x00FF00, 0xFFFF00, 0xFF8800, 0xFF0000 }, //   0%  START: green yellow orange red
};
#define ARMED_FRAME_COUNT \
    (sizeof(armed_frames) / sizeof(armed_frames[0]))


static const uint32_t charged_frames[][NUM_LEDS] = {
    { 0x00FF00, 0xFFFF00, 0xFF8800, 0xFF0000 }, //   0%  START: green yellow orange red
};
#define CHARGED_FRAME_COUNT \
    (sizeof(charged_frames) / sizeof(charged_frames[0]))

// ---------------------------------------------------------------------------
// API (implemented in ledstatus.c). Call everything from core 0 only.
// ---------------------------------------------------------------------------

// Set up the LED chain on `pin` and start in LED_IDLE. Returns false if no
// PIO state machine was free; the other functions are then harmless no-ops.
bool ledstatus_init(uint pin);

// Call on every pass of the main loop. Returns immediately unless a new frame
// is due (every FRAME_US); never waits on the LEDs.
void ledstatus_tick(void);

// Switch status. Calling it again with the current state does nothing, so it
// is safe to call every loop pass. A real change restarts from frame 0 and
// shows on the next ledstatus_tick().
void ledstatus_set_state(led_state_t state);
led_state_t ledstatus_get_state(void);

static inline void ledstatus_idle(void)         { ledstatus_set_state(LED_IDLE); }
static inline void ledstatus_armed(void)        { ledstatus_set_state(LED_ARMED); }
static inline void ledstatus_charged(void)      { ledstatus_set_state(LED_CHARGED); }
static inline void ledstatus_trigger_wait(void) { ledstatus_set_state(LED_TRIGGER_WAIT); }

// Choose which animation plays while idle.
void ledstatus_set_idle_anim(idle_anim_state_t anim);

// Advance to the next idle animation (wraps around). Core 0 only.
// Returns the new animation's index.
uint32_t ledstatus_next_idle_anim(void);

// For the console: number of idle animations and the name of one.
// Read-only constant data, so these are safe to call from either core.
uint32_t ledstatus_idle_anim_count(void);
const char *ledstatus_idle_anim_name(uint32_t index);

// Global brightness, 0-255 (default 64).
void ledstatus_set_brightness(uint8_t brightness);

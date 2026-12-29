#include "picoemp.h"
#include "ledstatus.h"

#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "pico/stdlib.h"

#include <stdio.h>

// Pin map for the Seeed XIAO RP2040 (upstream Pico pin -> XIAO pin)

// Change from 0 -> 6 (D4) //
const uint32_t PIN_IN_TRIGGER = 6;

// Remove Individual LEDs in favor of Neopixels
// TODO: NEOPIXEL state for HV, STATUS, and CHARGE_ON
//const uint32_t PIN_LED_HV = 6;
//const uint32_t PIN_LED_STATUS = 7;
//const uint32_t PIN_LED_CHARGE_ON = 27;

// New: external IN-PI554FCH LED chain on GP2 (D8) //
const uint32_t PIN_NEOPIXEL = 2;

// Change from 11 -> 1 (D7) //
const uint32_t PIN_BTN_PULSE = 1;
// Change from 14 -> 26 (D0) //
// The fast trigger's debug output would be PIN_OUT_HVPULSE + 1 = GP27, which
// is PIN_IN_CHARGED. Keep TRIGGER_DEBUG_OUTPUT (trigger_basic.pio) at 0 with
// this pinout.
const uint32_t PIN_OUT_HVPULSE = 26;
// Change from 18 -> 27 (D1, ADC1) //
const uint32_t PIN_IN_CHARGED = 27;
// Change from 20 -> 7 (D5, PWM slice 3 channel B) //
const uint32_t PIN_OUT_HVPWM = 7;

// Change from 28 -> 0 (D6) //
const uint32_t PIN_BTN_ARM = 0;

static bool pwm_enabled = false;

#define HVPWM_FREQ_HZ 2500

// Keep the duty within 0..PULSE_POWER_MAX whatever the caller passes.
static float clamp_duty(float d) {
    if (!(d > 0.0f)) {          // also catches NaN
        return 0.0f;
    }
    return d > PULSE_POWER_MAX ? PULSE_POWER_MAX : d;
}



// Code from https://www.i-programmer.info/programming/hardware/14849-the-pico-in-c-basic-pwm.html?start=2
uint32_t pwm_set_freq_duty(uint slice_num,
       uint chan, uint32_t f, float d)
{
    uint32_t clock = clock_get_hz(clk_sys);
    uint32_t divider16 = clock / f / 4096 + (clock % (f * 4096) != 0);
    
    if (divider16 / 16 == 0)
        divider16 = 16;
    
    uint32_t wrap = clock * 16 / divider16 / f - 1;
    
    pwm_set_clkdiv_int_frac(slice_num, divider16/16, divider16 & 0xF);
    pwm_set_wrap(slice_num, wrap);
    // Clamp to 0 or 1
    if (d < 0.0f) d = 0.0f;
    if (d > 1.0f) d = 1.0f;
    uint32_t level = (uint32_t)((float)wrap * d);
    if (level > wrap) level = wrap;
    pwm_set_chan_level(slice_num, chan, level);
    
    return wrap;
}

void picoemp_enable_pwm(float duty_frac) {
    if(pwm_enabled) {
        return;
    }

    // Get PWM slice
    uint32_t slice = pwm_gpio_to_slice_num(PIN_OUT_HVPWM);
    gpio_set_function(PIN_OUT_HVPWM, GPIO_FUNC_PWM);
    
    // Set up clock divider
    float target_frequency = 25;
    float divider = clock_get_hz(clk_sys) / target_frequency;
    pwm_config config = pwm_get_default_config();
    pwm_config_set_clkdiv(&config, divider);
    pwm_config_set_wrap(&config, UINT16_MAX);

    // Init PWM, but don't start it yet
    pwm_init(slice, &config, false);
    // pwm_set_chan_level(slice, PWM_CHAN_A, 800); // pretty sure this line is pointless
    // Channel depends on the pin: even GPIOs are channel A, odd are B
    // (GP7 is slice 3, channel B).
    pwm_set_freq_duty(slice, pwm_gpio_to_channel(PIN_OUT_HVPWM), HVPWM_FREQ_HZ,
                      clamp_duty(duty_frac));
    pwm_set_enabled(slice, true);
    pwm_enabled = true;
}

void picoemp_disable_pwm() {
    pwm_enabled = false;
    gpio_init(PIN_OUT_HVPWM);
    gpio_set_dir(PIN_OUT_HVPWM, GPIO_OUT);
    gpio_put(PIN_OUT_HVPWM, false);
}

void picoemp_pulse(uint32_t pulse_time) {
    gpio_put(PIN_OUT_HVPULSE, true);
    sleep_us(pulse_time);
    gpio_put(PIN_OUT_HVPULSE, false);
    sleep_ms(250);
}

void picoemp_configure_pulse_output() {
    // Configure pulse output
    gpio_init(PIN_OUT_HVPULSE);
    gpio_set_dir(PIN_OUT_HVPULSE, GPIO_OUT);
    // No pullups & pulldowns
    gpio_set_pulls(PIN_OUT_HVPULSE, false, false);
    // Adjust slew-rate & drive strength. 
    gpio_set_drive_strength(PIN_OUT_HVPULSE, GPIO_DRIVE_STRENGTH_12MA);
    gpio_set_slew_rate(PIN_OUT_HVPULSE, GPIO_SLEW_RATE_FAST);
    gpio_put(PIN_OUT_HVPULSE, false);
}

void picoemp_configure_pulse_external() {
    // Configure pulse input
    gpio_init(PIN_OUT_HVPULSE);
    gpio_set_dir(PIN_OUT_HVPULSE, GPIO_IN);
    // No pullups & pulldowns
    gpio_set_pulls(PIN_OUT_HVPULSE, false, false);
}

void picoemp_init() {
    // Status LEDs (replace the old HV / STATUS / CHARGE_ON LEDs): claims a
    // PIO state machine and starts in LED_IDLE
    ledstatus_init(PIN_NEOPIXEL);

    // Initialize button GPIOs
    gpio_init(PIN_BTN_ARM);
    gpio_init(PIN_BTN_PULSE);
    gpio_set_dir(PIN_BTN_ARM, GPIO_IN);
    gpio_set_dir(PIN_BTN_PULSE, GPIO_IN);
    // ARM is active high, PULSE is active low
    // Enable ARM pulldown
    gpio_set_pulls(PIN_BTN_ARM, false, true);
    // Enable PULSE pullup
    gpio_set_pulls(PIN_BTN_PULSE, true, false);
    // Invert PULSE input so we can read ARM & PULSE both as active-high
    gpio_set_inover(PIN_BTN_PULSE, GPIO_OVERRIDE_INVERT);


    // Charge-detection coming from HV side
    gpio_init(PIN_IN_CHARGED);
    gpio_set_dir(PIN_IN_CHARGED, GPIO_IN);
    gpio_set_pulls(PIN_IN_CHARGED, false, false);
    // Charge is active-low, so we invert it to make the code seem
    // more logical
    gpio_set_inover(PIN_IN_CHARGED, GPIO_OVERRIDE_INVERT);
    // Also sample the same pin with the ADC (GP26-29 only). adc_gpio_init()
    // is deliberately not used: it disables the digital input, which would
    // break gpio_get(PIN_IN_CHARGED) above.
    if(PIN_IN_CHARGED >= 26 && PIN_IN_CHARGED <= 29) {
        adc_init();
    }

    // Configure pulse output
    picoemp_configure_pulse_output();

    // Configure PWM pin
    picoemp_disable_pwm();
}

// Raw ADC reading (0-4095, 0 V-3.3 V) of the CHARGED line, or
// PICOEMP_ADC_NONE if PIN_IN_CHARGED is not an ADC pin.
// The line is active-low: lower voltage = more opto current = more charged.
uint32_t picoemp_read_charged_adc() {
    if(PIN_IN_CHARGED < 26 || PIN_IN_CHARGED > 29) {
        return PICOEMP_ADC_NONE;
    }
    adc_select_input(PIN_IN_CHARGED - 26);
    return adc_read();
}

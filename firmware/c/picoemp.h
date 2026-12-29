#pragma once

#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"

extern const uint32_t PIN_IN_TRIGGER;
extern const uint32_t PIN_NEOPIXEL;
extern const uint32_t PIN_BTN_PULSE;
extern const uint32_t PIN_OUT_HVPULSE;
extern const uint32_t PIN_IN_CHARGED;
extern const uint32_t PIN_OUT_HVPWM;
extern const uint32_t PIN_BTN_ARM;

// oops may be a hardware bug with the maximum power level.
// seems like it maxes out at about 0.02 (2%) before no longer charging. Something may be saturating
#define PULSE_POWER_MAX 0.75f

void picoemp_enable_pwm(float duty_frac);
void picoemp_disable_pwm();
void picoemp_pulse(uint32_t pulse_time);
void picoemp_configure_pulse_output();
void picoemp_configure_pulse_external();
void picoemp_init();

#define PICOEMP_ADC_NONE 0xFFFFFFFFu
uint32_t picoemp_read_charged_adc();

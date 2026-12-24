/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 *	Ronald Burns <github@ronaldburns.dev>
 */

#include "led_lp5562.h"
#include "config.h"
#include "fault.h"
#include "i2c.h"
#include "led.h"
#include <delay.h>
#include "FreeRTOS.h"
#include "task.h"

/* registers */
enum {
	ENABLES = 0x00,
	MODE = 0x01,
	CURRENT_BLUE = 0x05,
	CURRENT_GREEN = 0x06,
	CURRENT_RED = 0x07,
	CONFIG = 0x08,
	RESET = 0x0D,
	CURRENT_WHITE = 0x0F,
	ENGINE_1 = 0x10, /* the three engines' programs */
	ENGINE_2 = 0x30,
	ENGINE_3 = 0x50,
	LED_MAP = 0x70
};

/* ENABLES */
enum {
	CHIP_ON = 0x40,
	LOG_DIMMING = 0x80,
	RUN_ALL = 0x2A
};

/* MODE */
enum {
	ALL_LOAD = 0x15,
	ALL_RUN = 0x2A
};

/* CONFIG */
enum {
	FAST_PWM = 0x40,
	POWER_SAVE = 0x20,
	OWN_CLOCK = 0x01
};

/* LED_MAP, engine 1 for red or white, 2 green, 3 blue */
enum {
	MAP_RGB = 0x1B,
	MAP_WHITE = 0x40
};

/* the engines' commands */
enum {
	RAMP_DOWN = 0x80,
	SLOW_STEPS = 0x4000, /* in a ramp, 15.6 ms and not 0.49 */
	SET_PWM = 0x4000,
	BRANCH = 0xA000,
	END = 0xC000,
	TRIGGER = 0xE000,
	WAIT_1 = 0x080, /* in a trigger, for engine 1 */
	WAIT_2 = 0x100,
	WAIT_3 = 0x200,
	SEND_1 = 0x002,
	SEND_2 = 0x004,
	SEND_3 = 0x008
};

static const struct led_place *list __attribute__((unused));
static uint8_t count;

/* FAIL_IF(led > count) lets one more through, so there is one more. */
static struct {
	uint8_t chip, failed;
	uint8_t current[4];    /* of red, green, blue, white, % */
	uint8_t brightness[4]; /* the same */
} lp[LEDS + 1] = { [LEDS] = { .chip = 0xFF } };

static uint8_t address(uint8_t chip)
{
	return i2c_address(chip);
}

static bool reg_write(int8_t led, uint8_t reg, uint8_t v)
{
	FAIL_IF(led > count);
	if (lp[led].chip == 0xFF)
		return false;
	if (i2c_write(address(lp[led].chip), reg, v))
		return true;
	if (i2c_write(address(lp[led].chip), reg, v))
		return true;

	lp[led].failed = 1;
	return false;
}

static bool load(int8_t led, uint8_t at, const uint16_t *words, uint8_t n)
{
	bool ok = false;

	FAIL_IF(n >= 0x10);

	for (uint8_t i = 0; i < n; i++) {
		if (!(ok = reg_write(led, at++, (uint8_t)(words[i] >> 8))))
			break;
		if (!(ok = reg_write(led, at++, (uint8_t)words[i])))
			break;
	}

	return ok;
}

static uint16_t ramp(int8_t step, uint32_t ms)
{
	uint32_t slow = 0, down = 0, n = 0;

	if (step < 0) {
		down = RAMP_DOWN;
		step = (int8_t)-step;
	}

	if (step > 2) {
		n = (uint8_t)(step - 1);
		if (n > 0x7F)
			n = 0x7F;
	} else
		down = 0;

	/* the chip counts 2 to 63 steps of 0.49 or 15.6 ms */
	float t = (float)ms / ((float)n + 1.0f) / 0.49f;
	if (t > 63.0f) {
		slow = SLOW_STEPS;
		t = (float)ms / ((float)n + 1.0f) / 15.6f;
	}

	if (t > 2.0f) {
		if (t > 63.0f)
			t = 63.0f;
	} else
		t = 2.0f;
	return (uint16_t)((slow | down | (uint32_t)t << 8 | n) & 0x7FFF);
}

static uint16_t trigger_first(uint8_t at)
{
	return at == ENGINE_1 ? TRIGGER | SEND_2 | SEND_3 : TRIGGER | WAIT_1;
}

static uint16_t trigger_last(uint8_t at)
{
	return at == ENGINE_1 ? TRIGGER | WAIT_2 | WAIT_3 : TRIGGER | SEND_1;
}

static uint16_t again(uint8_t at)
{
	return (uint16_t)(BRANCH | (uint8_t)((at - ENGINE_1) / 2));
}

static bool load_steady(int8_t led, uint8_t at, uint8_t v)
{
	const uint16_t words[2] = { (uint16_t)(SET_PWM | v), END };

	return load(led, at, words, 2);
}

static bool load_blink(int8_t led, uint8_t at, uint8_t v1, uint8_t v2,
                       uint32_t period, float share)
{
	uint32_t both = period << 1;
	uint16_t one = ramp(0, (uint32_t)((float)both * share));
	uint16_t other = ramp(0, (uint32_t)((1.0f - share) * (float)both));
	const uint16_t words[7] = { trigger_first(at),
	                            (uint16_t)(SET_PWM | v1),
	                            one,
	                            (uint16_t)(SET_PWM | v2),
	                            other,
	                            trigger_last(at),
	                            again(at) };

	return load(led, at, words, 7);
}

static bool load_glow(int8_t led, uint8_t at, uint8_t v1, uint8_t v2,
                      uint32_t period)
{
	int8_t step = (int8_t)(((int)v2 - (int)v1) / 2);
	uint16_t up = ramp(step, period >> 2),
		 down = ramp((int8_t)-step, period >> 2);
	const uint16_t words[8] = { trigger_first(at),
	                            (uint16_t)(SET_PWM | v1),
	                            up,
	                            up,
	                            down,
	                            down,
	                            trigger_last(at),
	                            again(at) };

	return load(led, at, words, 8);
}

/* from the first level to the second, to the third and back, ms each */
static bool load_fade(int8_t led, uint8_t at, const uint8_t v[3], uint32_t ms)
{
	uint16_t words[10] = { trigger_first(at), (uint16_t)(SET_PWM | v[0]) };

	for (uint32_t k = 0; k < 3; k++) {
		int8_t step = (int8_t)(((int)v[(k + 1) % 3] - (int)v[k]) / 2);

		words[2 + 2 * k] = words[3 + 2 * k] = ramp(step, ms >> 1);
	}

	words[8] = trigger_last(at);
	words[9] = again(at);

	return load(led, at, words, 10);
}

static bool to_load(int8_t led)
{
	return reg_write(led, MODE, ALL_LOAD);
}

static bool run(int8_t led)
{
	if (!reg_write(led, MODE, ALL_RUN))
		return false;
	return reg_write(led, ENABLES, LOG_DIMMING | CHIP_ON | RUN_ALL);
}

static uint32_t dimmed(uint32_t c, int8_t led)
{
	const uint8_t *b = lp[led].brightness;
	uint32_t w = (uint8_t)((c >> 24) * b[3] / 100),
		 r = (uint8_t)(((c >> 16) & 0xFF) * b[0] / 100);
	uint32_t g = (uint8_t)(((c >> 8) & 0xFF) * b[1] / 100),
		 bl = (uint8_t)((c & 0xFF) * b[2] / 100);
	return w << 24 | r << 16 | g << 8 | bl;
}

static bool steady(int8_t led, uint32_t colour)
{
	FAIL_IF(led > count);
	to_load(led);
	uint32_t c = dimmed(colour, led);
	if (c >> 24) {
		if (!reg_write(led, LED_MAP, MAP_WHITE))
			return false;
		if (!load_steady(led, ENGINE_1, (uint8_t)(c >> 24)))
			return false;
	} else {
		if (!reg_write(led, LED_MAP, MAP_RGB))
			return false;
		if (!load_steady(led, ENGINE_1, (uint8_t)(c >> 16)))
			return false;
		if (!load_steady(led, ENGINE_2, (uint8_t)(c >> 8)))
			return false;
		if (!load_steady(led, ENGINE_3, (uint8_t)c))
			return false;
	}

	return run(led);
}

static void blink(int8_t led, const struct led_show *s)
{
	FAIL_IF(led > count);
	to_load(led);
	uint32_t a = dimmed(s->first, led), b = dimmed(s->second, led);
	if (a >> 24 && b >> 24) {
		if (!reg_write(led, LED_MAP, MAP_WHITE))
			return;
		if (!load_blink(led, ENGINE_1, (uint8_t)(a >> 24),
		                (uint8_t)(b >> 24), s->period, 0.5f))
			return;
		if (!load_blink(led, ENGINE_2, 0, 0, s->period, 0.5f))
			return;
		if (!load_blink(led, ENGINE_3, 0, 0, s->period, 0.5f))
			return;
	} else {
		if (!reg_write(led, LED_MAP, MAP_RGB))
			return;
		if (!load_blink(led, ENGINE_1, (uint8_t)(a >> 16),
		                (uint8_t)(b >> 16), s->period, 0.5f))
			return;
		if (!load_blink(led, ENGINE_2, (uint8_t)(a >> 8),
		                (uint8_t)(b >> 8), s->period, 0.5f))
			return;
		if (!load_blink(led, ENGINE_3, (uint8_t)a, (uint8_t)b,
		                s->period, 0.5f))
			return;
	}

	run(led);
}

static void glow(int8_t led, const struct led_show *s)
{
	FAIL_IF(led > count);
	to_load(led);
	uint32_t a = dimmed(s->first, led), b = dimmed(s->second, led);
	if (a >> 24 && b >> 24) {
		if (!reg_write(led, LED_MAP, MAP_WHITE))
			return;
		if (!load_glow(led, ENGINE_1, (uint8_t)(a >> 24),
		               (uint8_t)(b >> 24), s->period))
			return;
		if (!load_glow(led, ENGINE_2, 0, 0, s->period))
			return;
		if (!load_glow(led, ENGINE_3, 0, 0, s->period))
			return;
	} else {
		if (!reg_write(led, LED_MAP, MAP_RGB))
			return;
		if (!load_glow(led, ENGINE_1, (uint8_t)(a >> 16),
		               (uint8_t)(b >> 16), s->period))
			return;
		if (!load_glow(led, ENGINE_2, (uint8_t)(a >> 8),
		               (uint8_t)(b >> 8), s->period))
			return;
		if (!load_glow(led, ENGINE_3, (uint8_t)a, (uint8_t)b,
		               s->period))
			return;
	}

	run(led);
}

void led_lp5562_fade(int8_t led, const uint32_t c[3], uint32_t ms)
{
	static const uint8_t engine[3] = { ENGINE_1, ENGINE_2, ENGINE_3 };

	FAIL_IF(led > count);
	to_load(led);

	if (!reg_write(led, LED_MAP, MAP_RGB))
		return;
	for (uint32_t e = 0; e < 3; e++) {
		uint8_t v[3];

		for (uint32_t k = 0; k < 3; k++)
			v[k] = (uint8_t)(dimmed(c[k], led) >> (16 - 8 * e));
		if (!load_fade(led, engine[e], v, ms))
			return;
	}

	run(led);
}

static bool chip_start(int8_t led) /* reset, enable, its own clock, dark */
{
	bool ok = false;

	if (lp[led].chip != 0xFF && i2c_probe(address(lp[led].chip)) &&
	    reg_write(led, RESET, 0xFF)) {
		vTaskDelay(2); /* at least one whole tick */
		if (reg_write(led, ENABLES, LOG_DIMMING | CHIP_ON)) {
			delay_us(500);
			if (reg_write(led, CONFIG,
			              FAST_PWM | POWER_SAVE | OWN_CLOCK))
				ok = steady(led, 0);
		}
	}

	lp[led].failed = !ok;
	return ok;
}

static uint8_t current(uint8_t percent)
{
	float f = (float)percent / 100.0f * 255.0f;
	uint32_t n = (uint32_t)f;
	if ((float)n < f)
		n++;
	return (uint8_t)n;
}

static bool settings(int8_t led)
{
	static const char *const names[8] = {
		"led_driver_current_r",    "led_driver_current_g",
		"led_driver_current_b",    "led_driver_current_w",
		"led_driver_brightness_r", "led_driver_brightness_g",
		"led_driver_brightness_b", "led_driver_brightness_w"
	};
	static const uint8_t reg[4] = { CURRENT_RED, CURRENT_GREEN,
	                                CURRENT_BLUE, CURRENT_WHITE };
	FAIL_IF(led > count);

	for (int i = 0; i < 4; i++)
		lp[led].current[i] = (uint8_t)config_int(names[i], 20);
	for (int i = 0; i < 4; i++)
		lp[led].brightness[i] = (uint8_t)config_int(names[4 + i], 100);
	for (int i = 0; i < 4; i++)
		if (!reg_write(led, reg[i], current(lp[led].current[i])))
			return false;
	return true;
}

static int start(const struct led_place *l, uint8_t n)
{
	list = l;
	count = n;
	FAIL_IF(n > LEDS);

	for (uint8_t i = 0; i < n; i++) {
		if (l[i].driver != &led_lp5562) {
			lp[i].chip = 0xFF;
			continue;
		}

		if (lp[i].chip != l[i].at[0]) {
			lp[i].chip = l[i].at[0];
			chip_start((int8_t)i);
		}

		settings((int8_t)i);
	}

	return 0;
}

static void steady_or_restart(int8_t led, uint32_t colour)
{
	FAIL_IF(led > count);
	if (lp[led].failed) {
		lp[led].failed = 0;
		chip_start(led);
		settings(led);
	}

	steady(led, colour);
}

static int off(int8_t led)
{
	FAIL_IF(led > count);
	steady_or_restart(led, 0);

	return 0;
}

static int set(int8_t led, const struct led_show *s)
{
	FAIL_IF(led > count);
	if (s->period)
		blink(led, s);
	else
		steady_or_restart(led, s->first);
	return 0;
}

static int set_glow(int8_t led, const struct led_show *s)
{
	FAIL_IF(led > count);
	if (s->period)
		glow(led, s);
	else
		steady_or_restart(led, s->first);
	return 0;
}

static int sync(int8_t led)
{
	if (!to_load(led))
		return 0;
	return run(led);
}

const struct led_driver led_lp5562 = { start, off, set, set_glow, sync };

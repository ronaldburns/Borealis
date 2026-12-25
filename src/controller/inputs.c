/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 *	Ronald Burns <github@ronaldburns.dev>
 */

/* no fused multiply-add, which rounds differently */
#pragma STDC FP_CONTRACT OFF
#include "inputs.h"
#include "adc.h"
#include "board_def.h"
#include "config.h"
#include "debug.h"
#include "factory.h"
#include "capsense.h"
#include "mapped.h"
#include "radio.h"
#include "spi.h"
#include "msg_transport_wireless.h"
#include "trackpad.h"
#include "vrc.h"
#include "pins.h"
#include <string.h>
#include <math.h>
#include "FreeRTOS.h"
#include "task.h"
#include "inputs_types.h"

#define PAD_TOUCHED 0x100000 /* in the buttons */
#define UNKNOWN 0xFFFF
#define ONE 0x3F800000 /* 1.0f, compared as bits */

static struct {
	uint8_t function;
	int8_t place;
} places[] = { BOARD_PLACES };

int8_t board_place(uint8_t function)
{
	for (unsigned i = 0; i < sizeof places / sizeof *places; i++)
		if (places[i].function == function)
			return places[i].place;
	return -1;
}

void board_place_remove(uint8_t function)
{
	for (unsigned i = 0; i < sizeof places / sizeof *places; i++)
		if (places[i].function == function)
			places[i].place = -1;
}

static int32_t bits(float f)
{
	int32_t i;

	memcpy(&i, &f, 4);
	return i;
}

static void range_set(struct range *r, int32_t low, int32_t high, float dead,
                      float rate)
{
	r->low = (float)low;
	r->high = (float)high;
	r->dead_low = dead;
	r->dead_high = dead;
	r->rate = rate;
	r->smooth = 0;
	r->low_rate = 0;
	r->low_to = (float)low;
	r->high_rate = 0;
	r->high_to = (float)high;
	r->off_at = 0;
	r->on_by = 10.0f;
	r->on = 0;
	r->low_follows = 1;
	r->high_follows = 1;
}

static float range_take(struct range *r, int32_t reading)
{
	float v = (float)reading, x, a, b, c;

	r->raw = v;

	if (r->smooth != 0)
		r->smooth = r->smooth + (v - r->smooth) * r->rate;
	else
		r->smooth = v;

	if (r->low_rate != 0) {
		bool done = false;

		if (!r->reversed && r->smooth > r->low_to &&
		    r->low < r->low_to) {
			r->low = r->low + (r->low_to - r->low) * r->low_rate;
			done = true;
		}

		if (!done && r->smooth < r->low_to && r->low > r->low_to)
			r->low = r->low - (r->low - r->low_to) * r->low_rate;
	}

	if (r->high_rate != 0) {
		bool done = false;

		if (!r->reversed && r->smooth < r->high_to &&
		    r->high > r->high_to) {
			r->high =
				r->high - (r->high - r->high_to) * r->high_rate;
			done = true;
		}

		if (!done && r->smooth > r->high_to && r->high < r->high_to)
			r->high =
				r->high + (r->high_to - r->high) * r->high_rate;
	}

	if (r->high == 0)
		r->low = r->high = r->smooth;
	if (r->high_follows && r->smooth > r->high)
		r->high = r->smooth;
	if (r->low_follows && r->smooth < r->low)
		r->low = r->smooth;

	x = r->high - r->low;
	if (x == 0)
		return 0;

	a = r->dead_low * 0.01f;
	b = (r->dead_low + r->dead_high) * 0.01f;
	c = (v - r->low) - a * x;
	x = c / (x - b * x);
	if (bits(x) > ONE)
		x = 1.0f;
	else if (x < 0)
		x = 0;

	bool on = r->on; /* a switch with two thresholds; nothing reads it */
	a = r->off_at;

	if (r->reversed) {
		a = 1.0f - a;
		on = !on;
	}

	if (on) {
		if (a - r->on_by > x)
			r->on = r->reversed ? 1 : 0;
	} else if (r->on_by + a < x)
		r->on = r->reversed ? 0 : 1;
	return r->reversed ? 1.0f - x : x;
}

struct __attribute__((packed)) state {
	uint64_t buttons;
	uint8_t trigger;
	int16_t x, y;          /* thumbstick or trackpad */
	uint8_t pad_z[2];      /* the trackpad's */
	uint8_t touch;         /* a finger is on the trackpad */
	uint8_t pad_more;      /* the trackpad's */
	uint8_t fingers[6];    /* four curls, then touched and near */
	uint8_t grip, squeeze; /* the two force sensors */
	uint8_t pad[3];
	float stick_x, stick_y; /* -1 to 1, before the dead zone */
	uint8_t pad2[4];
};

static struct state now, sent;
static bool has_trigger, has_stick, has_force, has_mapped;
static bool has_pad;     /* a trackpad (trackpad.c) */
static bool has_fingers; /* capacitive finger tracking (capsense.c) */

static uint8_t enabled = INPUT_ALL;

static bool is_on(uint8_t what)
{
	return (enabled & what) == what;
}

static struct {
	bool moving, rested;
	uint32_t rest, raw, tolerance;
	float smooth;
	uint16_t least, most;
	uint8_t adc;
} trig;

static uint32_t trig_wait; /* the first readings are not used */

static void trigger_read(uint32_t v)
{
	trig.raw = v;
	factory_analog(0, (uint16_t)v);

	if (trig.moving) {
		uint32_t far = v < 0x7FF ? 0x7FF - v : v - 0x7FF;
		float s = trig.smooth, t;
		if (s < 0)
			s = (float)far;
		else
			s = s + ((float)far - s) * 0.1f;

		trig.smooth = s;
		t = (float)trig.least;
		if (!(t < s))
			t = s;

		uint16_t least = (uint16_t)(uint32_t)t;
		trig.least = least;
		t = (float)trig.most;
		if (t > s)
			s = t;

		uint16_t most = (uint16_t)(uint32_t)s;
		trig.most = most;
		uint32_t d = least <= far ? far - least : 0;
		if (trig.tolerance > d)
			d = 0;

		/* one float step below 0.55f */
		s = ((float)d / (float)(int32_t)(most - least) - 0.15f) /
		    0.54999995f;
		if (s > 0 && bits(s) > ONE)
			s = 1.0f;
		else if (!(s > 0))
			s = 0;

		now.trigger = (uint8_t)(uint32_t)(s * 255.0f);
	} else {
		now.trigger = 0;
		if (trig_wait < 0x25)
			trig_wait++;
		else if (trig.rested)
			trig.moving = (trig.rest <= v ?
			                       v - trig.rest :
			                       trig.rest - v) > trig.tolerance;
		else if (trig.tolerance < v) {
			trig.rest = v;
			trig.rested = true;
		}
	}

	vrc_read(READ_TRIGGER);
}

static struct axis {
	uint8_t adc, pad[3];
	struct range up, down; /* above the middle, below it */
	uint16_t middle;       /* UNKNOWN until the first reading */
	uint16_t pad2;
	uint32_t raw;
} stick[2];

static struct {
	float degrees, turn_a, turn_b;
	bool flip_x, flip_y;
	uint16_t dead_raw;
	float dead;
} st;

static float axis_read(struct axis *a, uint32_t v) /* -1 to 1 */
{
	if (a->middle == UNKNOWN) {
		a->middle = (uint16_t)v;
		range_set(&a->down, a->middle, a->middle, 0, 0.8f);
		range_set(&a->up, a->middle, a->middle, 0, 0.8f);
		return 0;
	}

	if (a->middle >= v)
		return range_take(&a->down, (int32_t)v) - 1.0f;
	return range_take(&a->up, (int32_t)v);
}

static void stick_x_read(uint32_t v)
{
	stick[0].raw = v;
	now.stick_x = axis_read(&stick[0], v);
	factory_analog(6, (uint16_t)v);
	vrc_read(READ_STICK_X);
}

static void stick_y_read(uint32_t v)
{
	stick[1].raw = v;
	now.stick_y = axis_read(&stick[1], v);
	factory_analog(8, (uint16_t)v);
	vrc_read(READ_STICK_Y);
}

static void stick_fill(struct state *s)
{
	float x = now.stick_x, y = now.stick_y, dead = st.dead, ox = 0, oy = y,
	      t;
	const struct range *rx = x < 0 ? &stick[0].down : &stick[0].up;
	const struct range *ry = y < 0 ? &stick[1].down : &stick[1].up;
	float wx = rx->high - rx->low, wy = ry->high - ry->low;

	if (wx > 0 && (float)st.dead_raw / wx >= dead)
		dead = (float)st.dead_raw / wx;
	if (wy > 0 && (float)st.dead_raw / wy >= dead)
		dead = (float)st.dead_raw / wy;
	if (dead > 0 && bits(dead) >= ONE)
		dead = 1.0f;
	else if (!(dead > 0))
		dead = 0;
	if (bits(dead + 0.05f) >= ONE)
		oy = 0;
	else {
		float r = __builtin_sqrtf(x * x + y * y);

		t = (r - dead) / (1.0f - dead - 0.05f);
		if (t > 0 && bits(t) >= ONE)
			t = 1.0f;
		else if (!(t > 0))
			t = 0;

		t = t / r;
		ox = t * x;
		oy = t * y;
	}

	/* not a true rotation, both parts are added */
	if (st.degrees != 0) {
		t = st.turn_b * ox + st.turn_a * oy;
		oy = st.turn_b * oy + st.turn_a * ox;
		ox = t;
	}

	if (st.flip_x)
		ox = -ox;
	if (st.flip_y)
		oy = -oy;

	s->x = (int16_t)(int32_t)(ox * 32767.0f);
	s->y = (int16_t)(int32_t)(oy * 32767.0f);
}

static struct force {
	uint8_t adc, pad;
	uint16_t out;
	float least, smooth, at, rest;
	uint32_t raw;
	float a, b, c, d;
} force[2];

static void force_take(struct force *f, uint32_t v, bool touched)
{
	float da = f->d * f->a, top = da / (f->c + 1000.0f) + f->b, x, s;

	f->raw = v;
	x = (4095.0f - (float)v) / 4095.0f;
	if (!(x > 0))
		x = 0;
	if (!(x < top))
		x = top;

	f->at = x;
	if (f->least < 0)
		f->least = f->rest = f->smooth = x;

	s = f->smooth + (x - f->smooth) * 0.1f;
	f->smooth = s;

	if (!touched) {
		if (s > f->least)
			f->least = f->least + (s - f->least) * 0.5f;
		if (s > f->rest)
			f->rest = f->rest + (s - f->rest) * 0.5f;

		f->out = 0;
		return;
	}

	if (s < f->least)
		f->least = f->least + (s - f->least) * 0.5f;
	if (s < f->rest)
		f->rest = f->rest + (s - f->rest) * 0.5f;

	float r0 = da / (f->rest - f->b) - f->c, r = da / (x - f->b) - f->c;
	float t = (r - r0) / ((r0 + 0.6666667f) - r0);
	if (t > 0) {
		if (bits(t) >= ONE)
			t = 1.0f;
	} else
		t = 0;

	f->out = (uint16_t)(uint32_t)(t * 65535.0f);
}

static void grip_read(uint32_t v)
{
	bool touched = now.fingers[0] > 178 || now.fingers[1] > 178 ||
	               now.fingers[2] > 178;

	force_take(&force[0], v, touched);
	now.grip = (uint8_t)(force[0].out >> 8);
	factory_analog(2, (uint16_t)v);
	vrc_read(READ_SQUEEZE);
}

static void squeeze_read(uint32_t v)
{
	force_take(&force[1], v, now.touch != 0);
	now.squeeze = (uint8_t)(force[1].out >> 8);
	factory_analog(4, (uint16_t)v);
	vrc_read(READ_GRIP);
}

static uint8_t mapped_raw[0x22]; /* its kind, its length, the report */

static void mapped_report(const uint8_t *m)
{
	memcpy(mapped_raw, m, sizeof mapped_raw);
	if (m[0] == 1) { /* the short kind */
		uint8_t f = m[7];
		now.trigger = m[2];
		memcpy(&now.x, m + 3, 2);
		memcpy(&now.y, m + 5, 2);
		now.buttons = (f & 1 ? 0x2000u : 0) | (f & 2 ? 0x1000u : 0) |
		              (f & 8 ? 4u : 0) | (f & 0x10 ? 1u : 0) |
		              (f & 4 ? 0x40000u : 0);

		if (f & 0x20) {
			now.touch = 1;
			now.buttons |= PAD_TOUCHED;
		} else {
			now.touch = 0;
			now.x = 0;
			now.y = 0;
		}
	} else if (m[0] != 3) {
		debug_log("[vrc] Error: invalid MI revision %d\n", m[0]);
		return;
	}

	vrc_report_due();
	vrc_read(READ_MAPPED);
}

bool inputs_mapped(void)
{
	return has_mapped;
}

static void clear_off(struct state *s)
{
	if (!is_on(INPUT_FINGERS))
		memset(s->fingers, 0, sizeof s->fingers);
	if (!is_on(INPUT_PAD))
		s->touch = 0;
	if (!is_on(INPUT_TRIGGER))
		s->trigger = 0;
	if (!is_on(INPUT_FORCE | INPUT_FINGERS))
		s->grip = 0;
	if (!is_on(INPUT_FORCE | INPUT_PAD))
		s->squeeze = 0;
}

static void fill(struct state *s)
{
	if (s->buttons & 1)
		s->trigger = 0xFF;
	else if (!has_trigger && !has_mapped)
		s->trigger = 0;
	if ((has_pad || has_mapped) && s->touch) {
		s->buttons |= PAD_TOUCHED;
		return;
	}

	s->x = 0;
	s->y = 0;

	if (has_stick && is_on(INPUT_STICK))
		stick_fill(s);
}

static bool changed(const struct state *s)
{
	bool c = false;

	if (sent.buttons != s->buttons) {
		sent.buttons = s->buttons;
		c = true;
	}

	if (sent.trigger != s->trigger) {
		sent.trigger = s->trigger;
		c = true;
	}

	if (sent.grip != s->grip || sent.squeeze != s->squeeze) {
		sent.grip = s->grip;
		sent.squeeze = s->squeeze;
		c = true;
	}

	if ((has_pad || has_stick || has_mapped) &&
	    (sent.x != s->x || sent.y != s->y)) {
		sent.touch = s->touch;
		sent.x = s->x;
		sent.y = s->y;
		sent.pad_more = s->pad_more;
		c = true;
	}

	if (has_fingers && memcmp(sent.fingers, s->fingers, 6)) {
		memcpy(sent.fingers, s->fingers, 6);
		c = true;
	}

	return c;
}

uint8_t inputs_report(uint32_t pressed, bool anyway, uint8_t *r)
{
	struct state s;

	/* wipes the buttons from a second processor's short report */
	now.buttons = pressed;

	if (has_mapped && mapped_raw[0] == 3) { /* passed on as it is */
		uint8_t raw[sizeof mapped_raw];
		taskENTER_CRITICAL();
		memcpy(raw, mapped_raw, sizeof raw);
		taskEXIT_CRITICAL();
		r[3] = raw[1];
		memcpy(r + 4, raw + 2, 0x20);
		return CONTROLLER_MAPPED;
	}

	taskENTER_CRITICAL();
	s = now;
	taskEXIT_CRITICAL();

	if (has_mapped) {
		s.buttons = pressed & 0x2000;
	} else {
		clear_off(&s);
		fill(&s);
	}

	if (!changed(&s) && !anyway)
		return 0;

	memcpy(r + 8, &sent.buttons, 8);
	r[12] = sent.trigger;

	if (has_fingers || has_force || has_stick) {
		memcpy(r + 0x10, &sent.x, 2);
		memcpy(r + 0x12, &sent.y, 2);
		r[0x14] = 0xA1;
		r[0x15] = sent.fingers[4];
		memcpy(r + 0x16, sent.fingers, 4);
		r[0x1A] = sent.grip;
		r[0x1B] = sent.squeeze;
		return CONTROLLER_FULL;
	}

	memcpy(r + 0x14, &sent.x, 2);
	memcpy(r + 0x16, &sent.y, 2);

	return CONTROLLER_BUTTONS;
}

void inputs_tick(void)
{
	if (is_on(INPUT_FINGERS))
		capsense_tick();
	if (is_on(INPUT_PAD))
		trackpad_tick();
	if (has_trigger && is_on(INPUT_TRIGGER))
		adc_read(trig.adc, trigger_read);
	if (has_mapped)
		mapped_poll(mapped_report);
	if (has_stick && is_on(INPUT_STICK)) {
		adc_read(stick[0].adc, stick_x_read);
		adc_read(stick[1].adc, stick_y_read);
	}

	if (has_force && is_on(INPUT_FORCE | INPUT_FINGERS))
		adc_read(force[0].adc, grip_read);
	if (has_force && is_on(INPUT_FORCE | INPUT_PAD))
		adc_read(force[1].adc, squeeze_read);
}

static uint32_t needed(void)
{
	uint32_t wanted = 0;

	if (has_pad && is_on(INPUT_PAD))
		wanted |= READ_PAD;
	if (has_trigger && is_on(INPUT_TRIGGER))
		wanted |= READ_TRIGGER;
	if (has_stick && is_on(INPUT_STICK))
		wanted |= READ_STICK_X | READ_STICK_Y;
	if (has_force && is_on(INPUT_FORCE | INPUT_FINGERS))
		wanted |= READ_SQUEEZE;
	if (has_force && is_on(INPUT_FORCE | INPUT_PAD))
		wanted |= READ_GRIP;
	return wanted;
}

#ifdef FEATURE_OPENHOUSE
uint32_t inputs_enable(uint8_t what)
{
	taskENTER_CRITICAL();
	enabled = what & INPUT_ALL;
	clear_off(&now);
	taskEXIT_CRITICAL();
	debug_log("[controller] inputs: 0x%02x\n", enabled);

	return needed();
}

uint8_t inputs_available(void)
{
	if (has_mapped)
		return 0;
	return (has_fingers ? INPUT_FINGERS : 0) | (has_pad ? INPUT_PAD : 0) |
	       (has_trigger ? INPUT_TRIGGER : 0) |
	       (has_stick ? INPUT_STICK : 0) | (has_force ? INPUT_FORCE : 0);
}
#endif

static void axis_start(struct axis *a, const char *middle, const char *least,
                       const char *most)
{
	if (!config_has(middle))
		return;

	a->middle = (uint16_t)config_int(middle, UNKNOWN);
	range_set(&a->down, (int32_t)config_int(least, a->middle), a->middle, 0,
	          0.8f);
	range_set(&a->up, a->middle, (int32_t)config_int(most, a->middle), 0,
	          0.8f);
}

uint32_t inputs_start(void)
{
	static const float usual[8] = { -0.1f, -0.1f,  0.823f, 0.811f,
	                                0.12f, 0.122f, 1.0f,   1.0f };

	memset(&now, 0, sizeof now);
	if (strcmp(config_text("mode"), "hmd")) {
		has_pad = trackpad_start();
		has_fingers = capsense_start();
		has_trigger = config_int("trigger", 0) != 0;
		has_mapped = config_int("mapped_input", 0) != 0;
		has_stick = config_int("thumbstick", 0) != 0;
		has_force = config_int("fsr", 0) != 0;
	}

	if (has_mapped) { /* it reads everything itself */
		mapped_start();
		has_trigger = has_stick = has_force = false;
		vrc_read(READ_MAPPED);

		if (!radio_reports(KIND_MAPPED))
			debug_log(
				"[controller] Warning: Mapped input report not supported by radio\n");
		else
			radio_report_kind(KIND_MAPPED);
	}

	if (has_trigger) {
		trig.moving = trig.rested = false;
		trig.adc = (uint8_t)board_place(F_TRIGGER);
		trig.least = (uint16_t)config_int("trigger_field_min", 0xFFFF);
		trig.most = (uint16_t)config_int("trigger_field_max", 0);
		trig.tolerance = config_int("trigger_report_tolerance", 0x1E);
		trig.smooth = -1.0f;
	}

	if (has_stick) {
		st.degrees =
			(float)(int32_t)config_int("thumbstick_rotation", 0);
		float turn = st.degrees * 0.017453292f;
		st.turn_a = (float)sin((double)turn);
		st.turn_b = (float)cos((double)turn);
		st.flip_x = config_int("thumbstick_flip_x", 0) != 0;
		st.flip_y = config_int("thumbstick_flip_y", 0) != 0;
		st.dead_raw =
			(uint16_t)config_int("thumbstick_deadzone_raw", 0);
		st.dead =
			config_float("thumbstick_deadzone_pct", 20.0f) / 100.0f;
		stick[0].middle = stick[1].middle = UNKNOWN;
		stick[0].adc = (uint8_t)board_place(F_STICK_X);
		stick[1].adc = (uint8_t)board_place(F_STICK_Y);
		axis_start(&stick[0], "thumbstick_center_x", "thumbstick_min_x",
		           "thumbstick_max_x");
		axis_start(&stick[1], "thumbstick_center_y", "thumbstick_min_y",
		           "thumbstick_max_y");
	}

	if (has_force) {
		struct force *g = &force[0], *t = &force[1];

		t->adc = (uint8_t)board_place(F_SQUEEZE);
		t->least = -1.0f;
		t->smooth = 0;
		t->rest = 0;
		t->a = config_float("fsr_thumb_A", usual[0]);
		t->b = config_float("fsr_thumb_B", usual[2]);
		t->c = config_float("fsr_thumb_C", usual[4]);
		t->d = config_float("fsr_thumb_D", usual[6]);
		/* g->least stays 0, not taken from the first reading */
		g->adc = (uint8_t)board_place(F_GRIP);
		g->a = config_float("fsr_grip_A", usual[1]);
		g->b = config_float("fsr_grip_B", usual[3]);
		g->c = config_float("fsr_grip_C", usual[5]);
		g->d = config_float("fsr_grip_D", usual[7]);
	}

	return needed();
}

void inputs_pad(const uint8_t v[8])
{
	memcpy(&now.x, v, 8);
}

void inputs_fingers(const uint8_t v[6])
{
	memcpy(now.fingers, v, 6);
}

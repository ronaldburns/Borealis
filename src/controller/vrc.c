/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 *	Ronald Burns <github@ronaldburns.dev>
 */

#include "vrc.h"
#include "capsense.h"
#include "vrc_task.h"
#include "persist.h"
#include "fault.h"
#include "adc.h"
#include "battery.h"
#include "buttons.h"
#include "config.h"
#include "debug.h"
#include "haptics.h"
#include "inputs.h"
#include "led_policy.h"
#include "lep.h"
#include "mapped.h"
#include "power.h"
#include "radio.h"
#include "msg_transport_wireless.h"
#include "recovery.h"
#include "schedule.h"
#include "sob.h"
#include "trackpad.h"
#include "update.h"
#include "usb_manager.h"
#include "identity.h"
#include "msg_router.h"
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "event_groups.h"
#include "vrc_types.h"

/* SteamVR's commands */
enum {
	VRC_MAPPED_WRITE = 0x81,
	VRC_ATTRIBUTES = 0x83,
	VRC_SET = 0x87,
	VRC_GET = 0x89,
	VRC_MAPPED_READ = 0x8A,
	VRC_PULSE = 0x8F,
	VRC_UPDATE_START = 0x91,
	VRC_UPDATE_DATA = 0x92,
	VRC_UPDATE_END = 0x93,
	VRC_UPDATE_STATE = 0x94,
	VRC_RESTART = 0x95,
	VRC_POWER = 0x9F,
	VRC_RADIO_ID = 0xA1,
	VRC_FORGET = 0xAF,
	VRC_RADIO_SETTING = 0xB0
};

/* VRC_SET and VRC_GET */
enum {
	SET_LIGHTHOUSE_2 = 1,
	SET_RAW = 2,
	SET_SCHEDULE = 3,
	SET_INPUTS = 0x40
};

/* VRC_ATTRIBUTES */
enum {
	A_PRODUCT = 0x01,
	A_FIRMWARE = 0x04,
	A_RADIO_VERSION = 0x05,
	A_HARDWARE = 0x09,
	A_BOOTLOADER = 0x0A,
	A_SERIAL = 0x0B,
	A_MAPPED_VERSION = 0x0D,
	A_INPUTS = 0x40
};

enum {
	SUSPEND = 1,
	RESUME = 2,
	COMMAND = 4,
	BATTERY = 8,
	PAD = 0x10,      /* the trackpad's chip has answered */
	CAPSENSE = 0x20, /* and both capacitive sensing chips */
	SONG = 0x40,
	STATE = 0x100
};

/* what the task says it has done */
enum {
	SUSPENDED = 4,
	RESUMED = 8
};

#define IDENTIFY_US 500 /* a haptic pulse this long also blinks the LED */
#define PRIORITY_USUAL 0xF0

static QueueHandle_t queue;
static EventGroupHandle_t events;
static TaskHandle_t task;
static volatile bool running;
/* starts false, so a suspend or resume before the task runs is dropped */
static volatile bool suspended;

bool vrc_suspended(void)
{
	return suspended;
}

static volatile bool accepting = true;   /* room for more commands */
static uint8_t reply[68], update_status; /* the answer to the last question */

static bool due, urgent;
/* what a report needs read first and what has been, READ_... */
static uint32_t wanted = READ_BUTTONS, got;
static bool tell_anyway; /* even if nothing changed */
static uint32_t last_tick;
static uint8_t number; /* of the next report */

/* the newest haptic pulse asked for */
static struct {
	uint16_t us, between_us, count;
	uint8_t priority;
} pulse;

static volatile bool pulse_waiting;

static bool post(const struct event *e, uint32_t done)
{
	if (!running)
		return false;
	if (e->type == COMMAND && e->data[0] == VRC_PULSE) {
		uint32_t m = portSET_INTERRUPT_MASK_FROM_ISR();

		memcpy(&pulse.us, e->data + 3, 2);
		memcpy(&pulse.between_us, e->data + 5, 2);
		memcpy(&pulse.count, e->data + 7, 2);
		pulse.priority = e->data[1] >= 8 ? e->data[9] : PRIORITY_USUAL;
		pulse_waiting = true;
		portCLEAR_INTERRUPT_MASK_FROM_ISR(m);
		return true;
	}

	if (__get_IPSR()) {
		BaseType_t wake = pdFALSE;

		if (uxQueueMessagesWaitingFromISR(queue) >= 20)
			accepting = false;

		FAIL_IF(xQueueSendFromISR(queue, e, &wake) != pdTRUE);
		portYIELD_FROM_ISR(wake);
		return true;
	}

	if (uxQueueMessagesWaiting(queue) >= 20)
		accepting = false;

	FAIL_IF(xQueueSend(queue, e, 0) != pdTRUE);
	if (done) {
		FAIL_IF(xTaskGetCurrentTaskHandle() ==
		        task); /* it would wait for itself */
		xEventGroupWaitBits(events, done, pdTRUE, pdFALSE,
		                    portMAX_DELAY);
	}

	return true;
}

static void send(uint8_t *r, uint8_t what, uint8_t n)
{
	r[0] = 1;
	r[2] = what;
	r[3] = n;
	r[4] = number++;
	msg_send(MSG_CONTROLLER, r, 64);
}

static struct {
	uint32_t bit;
	uint8_t function, button;
} reported[5] = {
	{ 0x00001, BUTTON_TRIGGER, BUTTON_NONE },
	{ 0x00004, 0, BUTTON_NONE },
	{ 0x01000, 4, BUTTON_NONE },
	{ 0x02000, BUTTON_SYSTEM, BUTTON_NONE },
	{ 0x40000, 2, BUTTON_NONE },
};

static uint32_t buttons(void)
{
	uint32_t r = 0;

	for (int i = 0; i < 5; i++)
		if (button_pressed(reported[i].button))
			r |= reported[i].bit;
	return r;
}

static struct {
	bool waiting;
	uint8_t level;
	uint16_t millivolts;
} power;

static void send_battery(void)
{
	uint8_t r[66] = { 0 };

	power.waiting = false;
	memcpy(r + 12, &power.millivolts, 2);
	r[14] = power.level;
	send(r, CONTROLLER_BATTERY, 0x0B);
}

static void __attribute__((noinline)) send_state(void)
{
	uint8_t r[66] = { 0 };

	if (msg_route() == ROUTE_NONE)
		return;

	uint32_t pressed = buttons();
	due = urgent = false;
	got = 0;

	if (power.waiting && msg_ready(MSG_CONTROLLER)) {
		send_battery();
		return;
	}

	uint8_t kind = inputs_report(pressed, tell_anyway, r);
	if (!kind)
		return;
	if (kind == CONTROLLER_MAPPED) {
		r[0] = 1;
		r[2] = CONTROLLER_MAPPED;
		msg_send(MSG_CONTROLLER, r, 64);
		return;
	}

	send(r, kind, 0x3C);
	tell_anyway = false;
}

void vrc_report_due(void)
{
	due = true;
}

void vrc_read(uint32_t what)
{
	struct event e = { .type = STATE };

	got |= what;

	if (!(wanted & what))
		return;

	uint32_t m = portSET_INTERRUPT_MASK_FROM_ISR();
	bool all = !urgent && !(wanted & ~got);
	if (all)
		urgent = true;

	portCLEAR_INTERRUPT_MASK_FROM_ISR(m);
	if (all)
		post(&e, 0);
}

static uint8_t *attribute(uint8_t *w, uint8_t id, uint32_t v)
{
	*w = id;
	memcpy(w + 1, &v, 4);

	return w + 5;
}

static void update_state(uint8_t s)
{
	update_status = s;
	memset(reply, 0, 66);
	reply[0] = VRC_UPDATE_STATE;
	reply[1] = 2;
	reply[2] = s;
}

void vrc_update_state(uint8_t s)
{
	update_state(s);
}

uint8_t vrc_update_status(void)
{
	return update_status;
}

void vrc_update_answer(uint16_t status)
{
	reply[0] = VRC_UPDATE_STATE;
	reply[2] = (uint8_t)status;
	reply[3] = (uint8_t)(status >> 8);
}

static void resume(void)
{
	if (suspended) {
		debug_log("VRC: resume\n");
		got = 0;
		urgent = due = false;
		last_tick = xTaskGetTickCount();
	}

	suspended = false;
}

static void suspend(void)
{
	if (!suspended)
		debug_log("VRC: suspend\n");

	haptics_pulse(0, 0, 0, 0xFFFF);
	suspended = true;
}

static void __attribute__((noinline)) command(const uint8_t *m, bool radio)
{
	uint32_t n = 0, v;
	uint64_t id;

	memset(reply, 0, 64);
	switch (m[0]) {
	case VRC_ATTRIBUTES: {
		uint8_t *w = reply + 2;

		w = attribute(w, 0x00, identity_serial_number());
		w = attribute(w, A_PRODUCT, 0x2300);
		w = attribute(w, 0x02,
		              radio_version() >= 0x5A0B6DD7 ? 0x0B : 0x03);
		w = attribute(w, A_FIRMWARE, identity_firmware_version());
		w = attribute(w, A_HARDWARE, identity_hwid());
		w = attribute(w, A_SERIAL, identity_serial_number());
		w = attribute(w, A_RADIO_VERSION, radio_ask_version());
		w = attribute(w, 0x0C, 0x0201);
		w = attribute(w, A_BOOTLOADER,
		              persist_get(P_BOOTLOADER_VERSION));

		if (inputs_mapped())
			w = attribute(w, A_MAPPED_VERSION, mapped_version());
#ifdef FEATURE_OPENHOUSE
		w = attribute(w, A_INPUTS, inputs_available());
#endif

		reply[0] = VRC_ATTRIBUTES;
		reply[1] = w - reply - 2;
		n = w - reply;
		tell_anyway = true;
		battery_tell();
		break;
	}
	case VRC_SET:
		for (int i = 0; i < m[1] / 3; i++) {
			const uint8_t *s = m + 2 + 3 * i;
			if (s > m + 63)
				break;

			v = s[1] | s[2] << 8;
			if (s[0] == SET_LIGHTHOUSE_2)
				lep_sync_detect(v != 0);
			else if (s[0] == SET_RAW)
				sob_set_raw(v != 0);
			else if (s[0] == SET_SCHEDULE)
				schedule_set((uint8_t)v);
#ifdef FEATURE_OPENHOUSE
			else if (s[0] == SET_INPUTS)
				wanted = READ_BUTTONS |
				         inputs_enable((uint8_t)v);
#endif
		}
		break;
	case VRC_GET:
		reply[0] = VRC_GET;
		reply[1] = 3;
		reply[2] = SET_SCHEDULE;
		reply[3] = schedule_mode();
		reply[4] = 0;
		break;
	case VRC_MAPPED_READ: /* data from a controller's second processor */
		reply[0] = VRC_MAPPED_READ;
		mapped_read(reply + 2, &reply[1]);
		n = reply[1] + 2u;
		break;
	case VRC_MAPPED_WRITE: /* data for it */
		mapped_write(m + 2, m[1]);
		break;
	case 0xA7: /* only matters with other hardware */
		break;
	/* a haptic pulse; in practice they go by play_pulse() */
	case VRC_PULSE: {
		uint16_t us, between, count;

		memcpy(&us, m + 3, 2);
		memcpy(&between, m + 5, 2);
		memcpy(&count, m + 7, 2);

		if (m[2] < 2 && us > IDENTIFY_US - 2 && us < IDENTIFY_US + 2)
			led_identify();

		haptics_pulse(us, count, between,
		              m[1] >= 8 ? m[9] : PRIORITY_USUAL);
		break;
	}
	case VRC_UPDATE_START:
		if (m[1] != 2)
			update_state(UPDATE_FAILED);
		else {
			suspend();
			update_start(m[3]);
		}

		if (radio_connected())
			radio_reply(reply, 66);
		break;
	case VRC_UPDATE_DATA:
		if (m[1])
			update_data(m + 2, m[1]);
		break;
	case VRC_UPDATE_END: {
		uint32_t check;

		memcpy(&check, m + 2, 4);

		if (m[1] != 4)
			update_state(UPDATE_FAILED);
		else
			update_finish(check);
		if (radio_connected())
			radio_reply(reply, 66);

		resume();
		break;
	}
	case VRC_RESTART:
		radio_restarting();
		vTaskDelay(100);
		memcpy(&v, m + 2, 4);
		if (m[1] == 4 && v == BOOTLOADER_MARK)
			reset_to_bootloader();

		reset_chip(RESTART_ASKED);
		break;
	case VRC_POWER:
		if (!memcmp(m + 2, "off!", 4))
			power_request(POWER_OFF);
		else if (!memcmp(m + 2, "doze", 4))
			power_request(POWER_SLEEP);
		else if (!memcmp(m + 2, "stby", 4))
			power_request(POWER_STANDBY);
		else if (!memcmp(m + 2, "wake", 4))
			power_request(POWER_ON);
		break;
	case VRC_RADIO_ID:
		id = radio_ask_id();
		reply[0] = VRC_RADIO_ID;
		reply[1] = 12;
		v = radio_ask_version();
		memcpy(reply + 2, &v, 4);
		memcpy(reply + 6, &id, 8);
		n = 14;
		break;
	case VRC_FORGET:
		radio_forget();
		break;
	case VRC_RADIO_SETTING:
		if (m[1] == 0x18)
			radio_setting(m + 2);
		break;
	default:
		debug_log("VRC: bad set %d (%d bytes)\n", m[0], m[1]);
	}

	if (radio && n)
		radio_reply(reply, n);
}

void vrc_set(const uint8_t *m, uint32_t n, bool radio)
{
	struct event e = { .type = COMMAND, .radio = radio };

	if ((m[0] == VRC_UPDATE_DATA || m[0] == VRC_UPDATE_END) &&
	    update_status == UPDATE_FAILED)
		return;
	if (m[0] >= VRC_UPDATE_START && m[0] <= VRC_UPDATE_END)
		update_state(UPDATE_BUSY);

	memcpy(e.data, m, n < sizeof e.data ? n : sizeof e.data);
	post(&e, 0);
}

void vrc_get(uint8_t id, uint8_t out[64])
{
	if (id == VRC_ATTRIBUTES || id == VRC_GET || id == VRC_MAPPED_READ ||
	    (id >= VRC_UPDATE_START && id <= VRC_UPDATE_STATE) ||
	    id == VRC_RADIO_ID) {
		uint8_t n = (uint8_t)(reply[1] + 2);
		if (n > 0x42)
			ASSERT_FAILED();

		memcpy(out, reply, n < 64 ? n : 64);
	} else
		debug_log("VRC: bad get %d\n", id);
}

bool vrc_accepting(void)
{
	return accepting;
}

static void play_pulse(void)
{
	if (!pulse_waiting)
		return;

	uint32_t m = portSET_INTERRUPT_MASK_FROM_ISR();
	uint16_t us = pulse.us, between = pulse.between_us, count = pulse.count;
	uint8_t priority = pulse.priority;
	pulse_waiting = false;
	portCLEAR_INTERRUPT_MASK_FROM_ISR(m);

	if (us > IDENTIFY_US - 2 && us < IDENTIFY_US + 2 && count == 1)
		led_identify();

	haptics_pulse(us, count, between, priority);
}

static void handle(const struct event *e)
{
	if (e->type == SUSPEND) {
		suspend();
		xEventGroupSetBits(events, SUSPENDED);
	} else if (e->type == SONG)
		haptics_song(e->data[0]);
	else if (e->type == PAD) {
		uint8_t v[8];
		if (trackpad_report(v))
			inputs_pad(v);

		vrc_read(READ_PAD);
	} else if (e->type == CAPSENSE) {
		uint8_t v[6];
		if (capsense_report(v))
			inputs_fingers(v);

		vrc_read(READ_CAPSENSE);
	} else if (e->type == RESUME) {
		resume();
		xEventGroupSetBits(events, RESUMED);
	} else if (e->type == COMMAND)
		command(e->data, e->radio);
	else if (e->type == BATTERY) {
		power.waiting = true;
		power.millivolts = e->millivolts;
		power.level = e->level;

		if (suspended)
			send_battery();
	} else if (e->type == 0x80 || e->type == STATE) {
		/* STATE only wakes the task; 0x80 is unused */
	} else
		ASSERT_FAILED();
	if (uxQueueMessagesWaiting(queue) < 20)
		accepting = true;
}

static void vrc_route_event(uint32_t e)
{
	FAIL_IF(e != ROUTE_CHANGED);
	if (msg_route_of(2) == ROUTE_NONE)
		number = 0;
}

static void vrc_usb_event(uint32_t e)
{
	FAIL_IF(e != USB_UNPLUGGED);
}

void vrc_begin(void)
{
	wanted = READ_BUTTONS | inputs_start();
	for (int i = 0; i < 5; i++)
		reported[i].button = button_for(reported[i].function);

	msg_route_listen(vrc_route_event, ROUTE_CHANGED);
	usb_listen(vrc_usb_event, USB_UNPLUGGED);
	running = true;
}

void vrc_step(void)
{
	struct event e;
	TickType_t wait = portMAX_DELAY;

	if (!suspended) {
		wait = last_tick + (due ? 7 : 8) - xTaskGetTickCount();
		if (wait & 0x10000000)
			wait = 0;
	}

	if (xQueueReceive(queue, &e, wait) == pdTRUE)
		handle(&e);
	if (suspended)
		return;

	play_pulse();

	uint32_t now = xTaskGetTickCount();
	if (due && (urgent || now - last_tick >= 7))
		send_state();
	if (now - last_tick < 8)
		return;

	last_tick = now;
	inputs_tick();
	adc_poll();
	buttons_look();
	vrc_read(READ_BUTTONS);
	due = true;
}

void vrc_suspend(void)
{
	struct event e = { .type = SUSPEND };

	post(&e, SUSPENDED);
}

void vrc_resume(void)
{
	struct event e = { .type = RESUME };

	post(&e, RESUMED);
}

void vrc_song(uint8_t which)
{
	struct event e = { .type = SONG, .data = { which } };

	post(&e, 0);
}

void vrc_battery(uint16_t millivolts, uint8_t level)
{
	struct event e = { .type = BATTERY,
	                   .millivolts = millivolts,
	                   .level = level };

	post(&e, 0);
}

void vrc_start(void)
{
	static StaticEventGroup_t g;
	static StaticQueue_t q;
	static uint8_t space[40 * sizeof(struct event)];

	suspended = true;
	if (!config_int("vrc", 0))
		return;

	events = xEventGroupCreateStatic(&g);
	queue = xQueueCreateStatic(40, sizeof(struct event), space, &q);
	task = vrc_task_start();
}

void vrc_accept(bool on)
{
	accepting = on;
}

void vrc_pad(void)
{
	struct event e = { .type = PAD };

	post(&e, 0);
}

void vrc_capsense(void)
{
	struct event e = { .type = CAPSENSE };

	post(&e, 0);
}

bool vrc_reset(void)
{
	debug_log("[vrc] reset unsupported\n");
	return false;
}

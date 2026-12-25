/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 */

#include "led_policy.h"
#include "battery.h"
#include "battery_ti.h"
#include "board_def.h"
#include "config.h"
#include "fault.h"
#include "led.h"
#include "led_breath.h"
#include "led_gpio.h"
#include "led_lp5562.h"
#include "pins.h"
#include "power.h"
#include "radio.h"
#include "ticks.h"
#include "usb_manager.h"
#include "msg_router.h"

static const struct led_place board_leds[] = { BOARD_LEDS };

#define BOARD_LED_COUNT (sizeof board_leds / sizeof *board_leds)

_Static_assert(BOARD_LED_COUNT <= LEDS, "too many LEDs");

static uint32_t blue = 0x0000FF;
static uint32_t green = 0x00FF00;
static uint32_t red = 0xFF0000;
static uint32_t orange = 0xF02000;
static uint32_t white = 0xFF000000;
static const uint32_t breathe_yellow = 0xB0FF00;
static const uint32_t breathe_purple = 0x1400FF;
static int8_t sys; /* the LED that shows the tracker's state */
static volatile bool changed, shutdown_failed;
static volatile bool identify, identifying; /* asked for; blinking */

void led_changed(void)
{
	changed = true;
}

void led_shutdown_failed(void)
{
	shutdown_failed = changed = true;
}

static void led_radio_event(uint32_t e)
{
	(void)e;
	led_changed();
}

static void led_battery_event(uint32_t e)
{
	(void)e;
	led_changed();
}

static void led_power_event(uint32_t e)
{
	(void)e;
	led_changed();
}

static void led_route_event(uint32_t e)
{
	(void)e;
	led_changed();
}

static void led_usb_event(uint32_t e)
{
	(void)e;
	led_changed();
}

static void led_settings_event(uint32_t e)
{
	FAIL_IF(e != CONFIG_LOAD_FAILED);
	shutdown_failed = true;
	led_changed();
}

static void identify_end(uint32_t arg)
{
	(void)arg;
	identify = identifying = false;
	led_changed();
}

void led_identify(void)
{
	if (!identifying) {
		identify = true;
		led_changed();
	}

	tick_after(identify_end, 750, true, 0);
}

static uint8_t full_at = 95;

#ifdef BOARD_LED_POLICY_TUNDRA
static bool full(void)
{
	if (battery.charge != CHARGE_UNKNOWN)
		return battery.charge == CHARGE_DONE;
	return battery.known && battery.percent >= full_at;
}
#endif

#ifndef BOARD_LED_POLICY_TUNDRA
/* a breathing colour, as strong as this board's orange */
static uint32_t matched(uint32_t c)
{
	uint32_t top = orange >> 16 & 0xFF, out = 0;

	for (unsigned sh = 0; sh <= 16; sh += 8)
		out |= ((c >> sh & 0xFF) * top / 0xFF) << sh;
	return out;
}
#endif

static bool unplugged_while_charging(void)
{
#ifdef BOARD_LED_POLICY_TUNDRA
	return power_state() == POWER_CHARGING;
#else
	return false;
#endif
}

static void policy(void)
{
	bool connected = msg_route() != ROUTE_NONE;

	if (identify) {
		identify = false;
		led_set(sys, white, 0, 100, 0);
		identifying = true;
		return;
	}

	if (identifying)
		return;

	if (shutdown_failed)
		led_set(sys, red, 0, 1000, 0);
	else if (power_state() == POWER_OFF)
		led_off_one(LED_ALL);
	else if (power_state() == POWER_INIT)
		return;
	else if (radio_pairing())
		led_set(sys, blue, 0, 200, 0);
	else if (usb_power()) {
		if (battery_ti_done() && battery.known)
			full_at = 1;
#ifdef BOARD_LED_POLICY_TUNDRA
		if (power_state() == POWER_ON)
			led_set(sys, connected ? green : blue, 0, 0, 0);
		else if (full())
			led_set(sys, white, 0, 0, 0);
		else if (battery.charge == CHARGE_NONE)
			led_set(sys, orange, 0, 1000, 0);
		else if (power_state() == POWER_CHARGING)
			led_breathe(sys, orange, breathe_purple,
			            breathe_yellow);
		else
			led_set(sys, orange, 0, 0, 0);
#else
		if (battery.percent < full_at)
			led_breathe(sys, orange, matched(breathe_purple),
			            matched(breathe_yellow));
		else if (power_state() != POWER_ON)
			led_set(sys, white, 0, 0, 0);
		else
			led_set(sys, connected ? green : blue, 0, 0, 0);
#endif
	} else if ((full_at = 95), unplugged_while_charging())
		led_off_one(sys);
	else if (battery.known && battery.percent <= 15)
		led_set(sys, red, 0, 500, 0);
	else if (connected)
		led_set(sys, green, 0, 0, 0);
	else
		led_set(sys, blue, 0, 0, 400);
}

static bool frozen; /* the factory has set a colour */

void led_factory(uint32_t colour)
{
	frozen = true;
	led_drivers_start();
	led_set(LED_ALL, colour, 0, 0, 0);
}

void led_alarm(void)
{
	frozen = true;
	led_drivers_start();
	led_set(LED_ALL, blue, 0, 50, 0);
}

void led_battery_flat(void)
{
	led_set(sys, red, 0, 0, 0);
}

void led_poll(void)
{
	if (!changed || frozen)
		return;

	changed = false;
	policy();
}

void led_board_start(void)
{
	changed = frozen = false;
	blue = config_int("led_color_blue", blue);
	green = config_int("led_color_green", green);
	red = config_int("led_color_red", red);
	orange = config_int("led_color_orange", orange);
	white = config_int("led_color_white", white);
	sys = (int8_t)config_int("system_led_index", 0);
	FAIL_IF((int)BOARD_LED_COUNT < sys + 1);
	led_init(board_leds, BOARD_LED_COUNT);
#ifdef BOARD_LED_POLICY_TUNDRA
	if (!usb_power())
		led_set(sys, blue, 0, 0, 0);
#else
	led_set(sys, usb_power() ? orange : blue, 0, 0, 0);
#endif
	radio_listen(led_radio_event, RADIO_STATE);
	battery_on_event(led_battery_event, BATTERY_ANY);
	power_listen(led_power_event, POWER_CHANGED);
	config_listen(led_settings_event, CONFIG_LOAD_FAILED);
	msg_route_listen(led_route_event, ROUTE_CHANGED);
	usb_listen(led_usb_event, USB_ANY);
}

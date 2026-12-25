/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 */

#include "board_id.h"
#include "config.h"
#include "schedule_beams.h"

/* the hardware ID's top byte */
enum {
	ETEE = 0xE0,
	MANUS = 0xE1,
	JVC_KENWOOD = 0xE2,
	BIGLEAP = 0xE3,
	XYZ_HELMET = 0xE4,
	XYZ_CONTROLLER = 0xE5,
	TUNDRA_TRACKER = 0xF1
};

static const char *product = "Watchamn Micro Module";

__attribute__((used, retain, noinline)) void board_name_from_hwid(uint32_t hwid)
{
	switch (hwid >> 24) {
	case ETEE:
		product = "TG0 ETEE";
		break;
	case MANUS:
		product = "ManusVR Pro Tracker";
		config_set("system_led_index", 2);
		config_set("no_route_timeout_sec", 600000);
		break;
	case JVC_KENWOOD:
		product = "JVC Kenwood HMD";
		break;
	case BIGLEAP:
		product = "Bigleap";
		break;
	case XYZ_HELMET:
		product = "XYZ Helmet";
		break;
	case XYZ_CONTROLLER:
		product = "XYZ Controller";
		break;
	case TUNDRA_TRACKER:
		product = "Tundra Tracker";
		break;
	default:
		product = "TL448K6D-VR Module";
		break;
	}
}

__attribute__((used, retain, noinline)) const char *board_product(void)
{
	return product;
}

__attribute__((used, retain, noinline)) void board_hwid_settings(uint32_t hwid)
{
	if (hwid >> 24 == MANUS) {
		config_set("battery_manager", 0);
		config_set("system_led_index", 1);
	} else if (hwid >> 24 == TUNDRA_TRACKER) {
		config_set("beam_scheduling", BEAMS_ON);
		config_set("batt_percentage_auto_off", 0);
	}

	if (((hwid >> 8) & 0xFF) == 0)
		config_set("system_led_index", 1);
}

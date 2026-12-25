/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 */

#ifndef LED_POLICY_H
#define LED_POLICY_H

#include "common.h"

void led_board_start(void);
void led_poll(void);
void led_changed(void);
void led_shutdown_failed(void);
void led_identify(void);
void led_factory(uint32_t colour);
void led_alarm(void);
void led_battery_flat(void);

#endif

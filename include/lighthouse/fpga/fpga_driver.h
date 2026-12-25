/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 */

#ifndef FPGA_DRIVER_H
#define FPGA_DRIVER_H

#include "common.h"

/* registers */
enum {
	FR_TIME = 0x08,
	FR_VERSION = 0x10,
	FR_PROTOCOL = 0x11,
	FR_ABILITIES = 0x12,
	FR_ID = 0x13,
	FR_BYTE_ORDER = 0x16, /* reads 0x1234 */
	FR_ENABLE_HIGH = 0x20,
	FR_ENABLE_LOW = 0x21,
	FR_SENSORS = 0x23,
	FR_PULSE = 0x24, /* offsets of its beginning and end */
	FR_BWD = 0x2A,
	FR_ENV_ON_A_HIGH = 0x2B,
	FR_ENV_ON_A_LOW = 0x2C,
	FR_SYNC_PINS_HIGH = 0x30,
	FR_SYNC_PINS_LOW = 0x31,
	FR_SYNC_EDGES = 0x32,
	FR_PIN_OUTPUT = 0x33,
	FR_PIN_IN = 0x34,
	FR_PIN_OUT = 0x35,
	FR_PIN_USE_HIGH = 0x36,
	FR_PIN_USE_LOW = 0x37,
	FR_DEMOD = 0x38,
	FR_CAMERA_0 = 0x50,
	FR_CAMERA_1 = 0x51
};

#define FR_READ 0x80   /* with a register, to read it */
#define FR_NONE 0xDEAD /* read where there is nothing */

extern bool fpga_loaded, fpga_multi, fpga_demod;
void fpga_fix_order(uint16_t *w, uint32_t n);
bool fpga_reg_read(uint8_t reg, uint16_t *v, uint32_t n);
bool fpga_reg_write(uint8_t reg, uint16_t v);
bool fpga_write_words(uint8_t reg, uint16_t *w, uint32_t n);
void fpga_reg_change(uint8_t reg, uint16_t clear, uint16_t set);
void fpga_ids(uint8_t out[4]);
uint16_t fpga_version(void);
bool fpga_answers(void);
bool fpga_identified(void);
void fpga_identify(void);
bool fpga_ready(void);
bool fpga_demod_ready(void);

#endif

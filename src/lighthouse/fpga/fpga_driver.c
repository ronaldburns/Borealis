/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 */

#include "fpga_driver.h"
#include "debug.h"
#include "pins.h"
#include "spi.h"
#include <string.h>

/* FR_ABILITIES */
enum {
	CAN_MULTI = 0x08,
	CAN_SWAP = 0x10 /* the bytes of a word */
};

#define SWAP 0x100 /* in FR_PROTOCOL */
#define PAYLOAD_FLAGS 3
#define VERSION_UNKNOWN 0x33

/* multi means it sends 20 records at a time */
bool fpga_loaded, fpga_multi, fpga_demod;
static bool swaps, version_known;
static bool identified;
static uint8_t protocol;
static uint16_t version = VERSION_UNKNOWN;

void fpga_fix_order(uint16_t *w, uint32_t n)
{
	if (swaps)
		return;
	for (; n--; w++)
		*w = __REV16(*w);
}

bool fpga_reg_read(uint8_t reg, uint16_t *v, uint32_t n)
{
	uint8_t out[2] = { reg | FR_READ, 0 }, in[2];
	const struct spi_part tx[3] = { { out, 2 },
	                                { spi_ones, 2 * n },
	                                { 0, 0 } },
			      rx[3] = { { in, 2 }, { v, 2 * n }, { 0, 0 } };
	if (!fpga_loaded)
		return false;

	bool ok = spi_transfer(SPI_FPGA, rx, tx);
	if (!ok)
		memset(v, 0, 2 * n);

	fpga_fix_order(v, n);
	return ok;
}

bool fpga_reg_write(uint8_t reg, uint16_t v)
{
	uint8_t out[2] = { reg, 0 };
	const struct spi_part tx[3] = { { out, 2 }, { &v, 2 }, { 0, 0 } };

	if (!fpga_loaded)
		return false;

	fpga_fix_order(&v, 1);
	return spi_transfer(SPI_FPGA, 0, tx);
}

bool fpga_write_words(uint8_t reg, uint16_t *w, uint32_t n)
{
	uint8_t out[2] = { reg, 0 };
	const struct spi_part tx[3] = { { out, 2 }, { w, 2 * n }, { 0, 0 } };

	if (!fpga_loaded)
		return false;

	fpga_fix_order(w, n);
	return spi_transfer(SPI_FPGA, 0, tx);
}

void fpga_reg_change(uint8_t reg, uint16_t clear, uint16_t set)
{
	uint16_t v = 0;

	fpga_reg_read(reg, &v, 1);
	fpga_reg_write(reg, (v & ~clear) | set);
}

static uint8_t id_low = 0xFF, id_high = 0x0F;

void fpga_ids(uint8_t out[4])
{
	out[0] = version;
	out[1] = version >> 8;
	out[2] = id_low;
	out[3] = id_high;
}

uint16_t fpga_version(void)
{
	return version;
}

bool fpga_answers(void)
{
	uint16_t v;
	return !fpga_loaded || !identified ||
	       !fpga_reg_read(FR_VERSION, &v, 1) || v == version;
}

bool fpga_identified(void)
{
	return identified;
}

static bool identify(void)
{
	uint16_t v[6] = { 0 };
	bool ok = fpga_loaded;

	swaps = false;
	if (fpga_loaded) {
		ok = fpga_reg_read(FR_BYTE_ORDER, v, 1);
		if (ok && v[0] == 0x1234) {
			ok &= fpga_reg_read(FR_ABILITIES, v, 1);
			if (v[0] & CAN_SWAP) {
				ok &= fpga_reg_read(FR_PROTOCOL, v, 1);
				ok &= fpga_reg_write(FR_PROTOCOL, v[0] | SWAP);
				swaps = true;
			}
		} else if (ok && v[0] == 0x3412)
			swaps = true;

		debug_log("FPGA: SPI byte swap %senabled\n",
		          swaps ? "" : "NOT ");
		if (ok) {
			version_known = fpga_reg_read(FR_VERSION, v, 1);
			version = version_known ? v[0] : 0;
			fpga_reg_read(FR_PROTOCOL, v, 1);
			protocol = v[0];
			fpga_demod = false;

			if (fpga_reg_read(FR_DEMOD, v, 6))
				for (int i = 0; i < 6; i++)
					fpga_demod |= v[i] != FR_NONE;

			debug_log("FPGA: demod support %savailable\n",
			          fpga_demod ? "" : "NOT ");
			debug_log("FPGA: protocol: 0x%x\n", protocol);
			fpga_reg_read(FR_ABILITIES, v, 1);
			fpga_multi = v[0] & CAN_MULTI;
		}
	}

	identified = ok && version_known && protocol == PAYLOAD_FLAGS;
	if (ok && protocol == PAYLOAD_FLAGS)
		return true;
	if (ok) {
		debug_log("FPGA: Unknown protocol 0x%x\n", protocol);
		debug_log("FPGA: Defaulting to Payload Flags FPGA protocol\n");
	} else
		debug_log(
			"FPGA: read reg failed; defaulting to PayloadFlags FPGA protocol\n");

	version = VERSION_UNKNOWN;
	protocol = PAYLOAD_FLAGS;
	fpga_multi = fpga_demod = false;
	fpga_reg_write(FR_PROTOCOL, PAYLOAD_FLAGS | swaps << 8);

	return false;
}

void fpga_identify(void)
{
	uint16_t v;

	identify();
	debug_log("FPGA: Payload Flags protocol%s\n",
	          fpga_multi ? " w/multi read" : "");

	if (fpga_reg_read(FR_ID, &v, 1) && v != FR_NONE) {
		id_low = v;
		id_high = (v >> 8) & 0xF;
	}

	if (!version_known && fpga_reg_read(FR_VERSION, &v, 1)) {
		version = v;
		version_known = true;
	}
}

bool fpga_ready(void)
{
	return fpga_loaded && pin_is_high(PIN_FPGA_READY);
}

bool fpga_demod_ready(void)
{
	return fpga_loaded && fpga_demod && pin_is_high(PIN_FPGA_DEMOD);
}

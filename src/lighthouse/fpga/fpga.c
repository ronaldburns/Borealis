/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 *	YusufOzmen01 <yusufmarquina@gmail.com>
 */

#include "fpga.h"
#include "fpga_task.h"
#include "rtos.h"
#include "debug.h"
#include "fault.h"
#include "fpga_driver.h"
#include "fpga_events.h"
#include "fpga_load.h"
#include "fpga_pins.h"
#include "led_policy.h"
#include "recovery.h"
#include "pins.h"
#include "schedule.h"
#include "FreeRTOS.h"
#include "task.h"
#include "event_groups.h"

/* pins */
enum {
	READY = PIN_FPGA_READY,
	DEMOD_READY = PIN_FPGA_DEMOD,
	RESET = 29,
	POWER = 30
};

static void gpio(uint8_t i)
{
	pin_select(i, false);
	pin_setup(i);
}

/* notifications */
enum {
	N_READY = 1,
	N_SUSPEND = 4,
	N_RESUME = 8,
	N_RESET = 0x10,
	N_DEMOD = 0x20,
	N_SCHEDULE = 0x100,
	N_SENSORS = 0x200
};

/* event bits */
enum {
	STARTED = 1,
	SUSPENDED = 2,
	RESUMED = 4,
	RESET_DONE = 8
};

static TaskHandle_t task;
static EventGroupHandle_t events;
static bool suspended = true, connected;

bool fpga_suspended(void)
{
	return suspended;
}

static void irqs_off(void)
{
	if (fpga_loaded) {
		pin_irq_off(READY);
		pin_irq_off(DEMOD_READY);
	}
}

static void irqs_on(void)
{
	if (fpga_loaded) {
		pin_irq_on(READY);
		if (fpga_demod)
			pin_irq_on(DEMOD_READY);
	}
}

#define CONNECTED 0x100

static void set_connected(bool on)
{
	fpga_reg_change(0x22, CONNECTED, on && !suspended ? CONNECTED : 0);
}

static void nudge(void)
{
	if (!task)
		return;
	if (fpga_ready())
		xTaskNotify(task, N_READY, eSetBits);
	if (fpga_demod_ready())
		xTaskNotify(task, N_DEMOD, eSetBits);
}

static void suspend(void)
{
	debug_log("FPGA: suspend\n");
	if (suspended)
		return;

	set_connected(false);
	suspended = true;
	irqs_off();
}

static void resume(void)
{
	debug_log("FPGA: resume\n");
	if (suspended)
		irqs_on();

	suspended = false;
	set_connected(connected);
	nudge();
}

void fpga_set_connected(bool on)
{
	connected = on;
	set_connected(on);
}

static void ready_irq(uint8_t pin)
{
	if (pin == READY)
		fpga_isr(pin);
}

static void demod_irq(uint8_t pin)
{
	if (pin == DEMOD_READY)
		fpga_isr(pin);
}

static void reset_pulse(void)
{
	irqs_off();
	pin_set_active(RESET, true);
	pin_set_active(RESET, false);
	irqs_on();
}

#define WRONG_DESIGN_MS 3000

static void wrong_design(void)
{
	debug_log(
		"FPGA: the design does not answer, it is not one for this board\n");
	debug_log("FPGA: restarting to the bootloader\n");
	led_alarm();
	vTaskDelay(WRONG_DESIGN_MS);
	reset_to_bootloader();
}

static void fpga_start_up(void)
{
	pin_irq_setup(READY, ready_irq);
	pin_irq_setup(DEMOD_READY, demod_irq);
	gpio(READY);
	gpio(RESET);
	gpio(POWER);
	gpio(DEMOD_READY);
	pin_set_active(POWER, true);
	fpga_loaded = fpga_load();

	vTaskDelay(10);
	reset_pulse();
	fpga_identify();
	if (fpga_loaded && !fpga_identified())
		wrong_design();

	fpga_pins_own();
	irqs_on();
	nudge();
}

void fpga_begin(void)
{
	fpga_start_up();
	xEventGroupSetBits(events, STARTED);
}

void fpga_step(void)
{
	uint32_t bits = 0;
	static struct load_watch share;

	if (fpga_events_busy() || !(fpga_ready() || fpga_demod_ready()))
		xTaskNotifyWait(0, 0xFFFFFFFF, &bits, portMAX_DELAY);

	load_watch(&share, 50);

	if (schedule_waiting())
		schedule_send(8, false);
	if (!fpga_events_busy() && (fpga_ready() || fpga_demod_ready()))
		fpga_events_read(false);
	if (bits & N_SUSPEND) {
		suspend();
		xEventGroupSetBits(events, SUSPENDED);
	}

	if (bits & N_RESUME) {
		resume();
		xEventGroupSetBits(events, RESUMED);
	}

	if (bits & N_SENSORS) {
		/* off and on, so the FPGA powers the sensors up and sets them up again */
		set_connected(false);
		vTaskDelay(2);
		set_connected(connected);
	}

	if (bits & N_RESET) {
		debug_log("FPGA: reset\n");
		reset_pulse();
		xEventGroupSetBits(events, RESET_DONE);
	}
}

void fpga_nudge(void)
{
	BaseType_t wake = pdFALSE;

	if (!task)
		return;

	if (__get_IPSR()) {
		xTaskNotifyFromISR(task, N_SCHEDULE, eSetBits, &wake);
		portYIELD_FROM_ISR(wake);
	} else
		xTaskNotify(task, N_SCHEDULE, eSetBits);
}

void fpga_isr(uint32_t pin)
{
	BaseType_t wake = pdFALSE;

	if (!task)
		return;

	xTaskNotifyFromISR(task, pin == READY ? N_READY : N_DEMOD, eSetBits,
	                   &wake);
	portYIELD_FROM_ISR(wake);
}

static void ask(uint32_t what, uint32_t done)
{
	FAIL_IF(__get_IPSR()); /* it waits, so never from an interrupt */
	if (!task)
		return;

	FAIL_IF(xTaskNotify(task, what, eSetBits) != pdPASS);
	if (!done)
		return;

	/* the FPGA task would wait for itself for ever */
	FAIL_IF(xTaskGetCurrentTaskHandle() == task);
	xEventGroupWaitBits(events, done, pdTRUE, pdFALSE, portMAX_DELAY);
}

void fpga_resume(void)
{
	ask(N_RESUME, RESUMED);
}

void fpga_suspend(void)
{
	ask(N_SUSPEND, SUSPENDED);
}

void fpga_restart_sensors(void)
{
	if (task)
		xTaskNotify(task, N_SENSORS, eSetBits);
}

void fpga_reset(void)
{
	ask(N_RESET, RESET_DONE);
}

void fpga_start(void)
{
	static StaticEventGroup_t e;

	events = xEventGroupCreateStatic(&e);
	task = fpga_task_start();
	FAIL_IF(!events);
	FAIL_IF(!task);
	FAIL_IF(!(xEventGroupWaitBits(events, STARTED, pdTRUE, pdFALSE,
	                              portMAX_DELAY) &
	          STARTED));
}

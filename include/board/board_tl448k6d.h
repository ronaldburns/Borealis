/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Authors:
 *	Nyabsi <nyabsi@sovellus.cc>
 *	Ronald Burns <github@ronaldburns.dev>
 */

/* Tundra Labs TL448K6D-VR [0xE0xxxxxx-0xE5xxxxxx, 0xF0xxxxxx, 0xF1xxxxxx] */

#ifndef BOARD_TL448K6D_H
#define BOARD_TL448K6D_H

#define BOARD_ACCEPTS(hwid) ((hwid) >> 28 != 0x8 && (hwid) >> 24 != 0x11)
/* the hardware ID of a board that has none stored */
#define BOARD_HWID_UNSET 0xF0000009

/* the module has a 32 kHz oscillator, not a crystal */
#define BOARD_SLCK_BYPASS 1

/* the console */
#define BOARD_UART USART3
#define BOARD_UART_FLEXCOM FLEXCOM3
#define BOARD_UART_IRQn FLEXCOM3_IRQn
#define BOARD_UART_Handler FLEXCOM3_Handler

#define BOARD_TWI TWI1
#define BOARD_TWI_FLEXCOM FLEXCOM1
#define BOARD_TWI_IRQn FLEXCOM1_IRQn
#define BOARD_TWI_Handler FLEXCOM1_Handler

/* bus 0 has the SPI flash, trackpad and mapped input */
#define BOARD_SPI0 SPI2
#define BOARD_SPI0_FLEXCOM FLEXCOM2
#define BOARD_SPI0_PDC PDC_SPI2
#define BOARD_SPI0_IRQn FLEXCOM2_IRQn
#define BOARD_SPI0_Handler FLEXCOM2_Handler
#define BOARD_SPI_FLASH 1
#define BOARD_MAPPED

/* bus 1 has the IMU, IMU (fast) and radio */
#define BOARD_SPI1 SPI4
#define BOARD_SPI1_FLEXCOM FLEXCOM4
#define BOARD_SPI1_PDC PDC_SPI4
#define BOARD_SPI1_IRQn FLEXCOM4_IRQn
#define BOARD_SPI1_Handler FLEXCOM4_Handler

/* bus 2 has FPGA data and FPGA configuration */
#define BOARD_SPI2 SPI5
#define BOARD_SPI2_FLEXCOM FLEXCOM5
#define BOARD_SPI2_PDC PDC_SPI5
#define BOARD_SPI2_IRQn FLEXCOM5_IRQn
#define BOARD_SPI2_Handler FLEXCOM5_Handler

#define BOARD_IMU_DRIVERS &imu_invensense, &imu_lsm6d, &imu_bmi160
#define BOARD_LED_POLICY_TUNDRA
#define BOARD_SLEEP_DESIGN 1
/* clang-format off */
#define BOARD_BEAMS                                                       \
        { 0x3F83E0F3,                                                     \
          { 0x080100B0, 0x30808040, 0x05006000, 0x02020003 },             \
          { 0x08000010, 0x20800000, 0x00022000, 0x00008002, 0x00010040,   \
            0x10000080, 0x01000020, 0x02000001, 0x04004000 } }
/* clang-format on */

/* clang-format off */

#define BOARD_PINS                                                             \
        /*  0 UART TX        */ { PA(3), 0, PERIPH | OUTPUT | ACT_HIGH },      \
        /*  1 UART RX        */ { PA(4), 0, PERIPH | ACT_HIGH },               \
        /*  2 SPI bus 0 SCK  */ { PA(15), MUX_B, PERIPH | OUTPUT | ACT_HIGH }, \
        /*  3 SPI bus 0 MISO */ { PA(5), PULLUP, PERIPH | ACT_HIGH },          \
        /*  4 SPI bus 0 MOSI */ { PA(6), 0, PERIPH | OUTPUT | ACT_HIGH },      \
        /*  5 SPI bus 0 CS   */ { PA(9), PULLUP, OUTPUT },                     \
        /*  6 alt. buttons   */ { PA(15), PULLUP | DEBOUNCE, PERIPH },         \
        /*  7                */ { PA(5), PULLUP | DEBOUNCE, PERIPH },          \
        /*  8                */ { PA(6), PULLUP | DEBOUNCE, PERIPH },          \
        /*  9                */ { PA(9), PULLUP | DEBOUNCE, 0 },               \
        /* 10 (unused)       */ { PA(0), 0, 0 },                               \
        /* 11 SPI bus 1 SCK  */ { PB(1), 0, PERIPH | OUTPUT | ACT_HIGH },      \
        /* 12 SPI bus 1 MISO */ { PB(11), 0, PERIPH | ACT_HIGH },              \
        /* 13 SPI bus 1 MOSI */ { PB(10), 0, PERIPH | OUTPUT | ACT_HIGH },     \
        /* 14 IMU CS         */ { PA(1), PULLUP, OUTPUT },                     \
        /* 15 radio CS       */ { PA(19), PULLUP, OUTPUT },                    \
        /* 16 SPI bus 2 SCK  */ { PA(14), 0, PERIPH | OUTPUT | ACT_HIGH },     \
        /* 17 SPI bus 2 MISO */ { PA(12), 0, PERIPH | ACT_HIGH },              \
        /* 18 SPI bus 2 MOSI */ { PA(13), 0, PERIPH | OUTPUT | ACT_HIGH },     \
        /* 19 FPGA CS        */ { PA(11), 0, OUTPUT },                         \
        /* 20 I2C SCL        */ { PB(2), 0, PERIPH | OUTPUT | ACT_HIGH },      \
        /* 21 I2C SDA        */ { PB(3), 0, PERIPH | OUTPUT | ACT_HIGH },      \
        /* 22                */ { PA(17), 0, 0 },                              \
        /* 23                */ { VIRT(0x84), 0, OUTPUT | ACTIVE },            \
        /* 24                */ { PA(24), PULLDOWN | GLITCH, ACT_HIGH },       \
        /* 25 cable (VBUS)   */ { PA(20), DEBOUNCE, ACT_HIGH },                \
        /* 26                */ { PB(8), PULLDOWN | GLITCH, ACT_HIGH },        \
        /* 27 FPGA data rdy  */ { PB(9), PULLDOWN | GLITCH, ACT_HIGH },        \
        /* 28 FPGA_MCU_2     */ { PA(2), PULLDOWN | GLITCH, ACT_HIGH },        \
        /* 29 FPGA reset     */ { PA(0), PULLUP, OUTPUT },                     \
        /* 30 POWER_EN       */ { PA(8), PULLDOWN, OUTPUT | ACT_HIGH },        \
        /* 31                */ { PA(18), PULLUP, OUTPUT },                    \
        /* 32 FPGA CDONE     */ { PB(5), PULLUP, ACT_HIGH },                   \
        /* 33                */ { VIRT(0xC0), 0, OUTPUT },                     \
        /* 34                */ { VIRT(0xC1), 0, OUTPUT },                     \
        /* 35                */ { VIRT(0xC2), 0, OUTPUT },                     \
        /* 36 LED 0          */ { PA(10), 0, OUTPUT },                         \
        /* 37 LED 1          */ { PB(0), 0, OUTPUT },                          \
        /* 38 LED 2          */ { PA(16), 0, OUTPUT },                         \
        /* 39 (unused)       */ { PA(0), 0, 0 },                               \
        /* 40                */ { PA(23), MUX_B, PERIPH | OUTPUT | ACT_HIGH }, \
        /* 41-46 (unused)    */ { PA(0), 0, 0 },                               \
        { PA(0), 0, 0 },                                                       \
        { PA(0), 0, 0 },                                                       \
        { PA(0), 0, 0 },                                                       \
        { PA(0), 0, 0 },                                                       \
        { PA(0), 0, 0 },                                                       \
        /* 47 system button  */ { PB(4), PULLUP | DEBOUNCE, 0 },               \
        /* 48 POWER_EN again */ { PA(8), PULLUP, OUTPUT | ACT_HIGH },          \
        /* 49 USB D+         */ { PA(22), 0, ACT_HIGH },                       \
        /* 50 USB D-         */ { PA(21), 0, ACT_HIGH },                       \
        /* 51                */ { VIRT(0x81), 0, OUTPUT },

#define BOARD_IRQ_PINS                 \
        { 22, FALLS, 0 },              \
        { PIN_CABLE, CHANGES, 0 },     \
        { PIN_IMU, RISES, 1 },         \
        { PIN_RADIO, RISES, 1 },       \
        { PIN_FPGA_READY, RISES, 0 },  \
        { PIN_FPGA_DEMOD, RISES, 0 },  \
        { PIN_BUTTON, CHANGES, 0 },

#define BOARD_PLACES                           \
        { F_FPGA_PIN_4, 23 },                  \
        { 19, 22 },                            \
        { F_IMU, PIN_IMU },                    \
        { F_CABLE, PIN_CABLE },                \
        { F_FPGA_DEMOD, PIN_FPGA_DEMOD },      \
        { F_FPGA_RESET, 29 },                  \
        { F_FPGA_CRESET, 31 },                 \
        { F_FPGA_DONE, 32 },                   \
        { F_FPGA_POWER, 30 },                  \
        { F_HAPTICS_OUT, 2 },                  \
        { F_HAPTICS, 39 },                     \
        { F_TRIGGER, 0 },                      \
        { 6, 1 },                              \
        { F_SYSTEM_BUTTON, PIN_BUTTON },       \
        { 22, 10 },                            \
        { 72, 51 },

#define BOARD_BUTTONS 6, 7, 8, 9, PIN_BUTTON

#define BOARD_BUTTON_FUNCTIONS         \
        { PIN_BUTTON, BUTTON_PAIR },   \
        { PIN_BUTTON, BUTTON_SYSTEM }, \
        { 6, 0 },                      \
        { 7, BUTTON_TRIGGER },         \
        { 9, 2 },                      \
        { 8, 4 },

#define BOARD_ADC                    \
        { 4, 4, 0x0A, 42, 1000 },    \
        { 0, 0, 0, PIN_NONE, 250 },

#define BOARD_TIMERS { 1, 5, 40, PIN_NONE, 0 },

#define BOARD_SPI_DEVICES                                                 \
        [SPI_FLASH] = { 10000000, 1, 0, 5, PIN_NONE, 0, 0, false },       \
        [SPI_IMU] = { 1000000, 1, 0, 14, PIN_NONE, 0, 1, false },         \
        [SPI_RADIO] = { 6000000, 0, 1, 15, 26, 180, 1, true },            \
        [SPI_FPGA] = { 10000000, 0, 0, 19, 27, 0, 2, false },             \
        /* the divider doesn't fit, so really 682 kHz */                  \
        [SPI_ICE40] = { 100000, 1, 0, PIN_NONE, PIN_NONE, 0, 2, false },  \
        /* other boards' chips, on the flash chip's select pin */         \
        [SPI_MAPPED] = { 6000000, 0, 1, 5, PIN_NONE, 122, 0, false },     \
        [SPI_CIRQUE] = { 20000000, 0, 1, 5, PIN_NONE, 0, 0, false },      \
        /* the motion sensor, read faster; unused */                      \
        [SPI_IMU_FAST] = { 20000000, 1, 0, 14, 26, 0, 1, false },

#define BOARD_SPI0_DEVICES 3, { { 5, 255 }, { 5, 255 }, { 5, 255 } }
#define BOARD_SPI1_DEVICES 3, { { 14, 255 }, { 14, 255 }, { 15, 26 } }

#define BOARD_SPI_NAMES                        \
        { "spi_flash", SPI_FLASH },            \
        { "cirque_0", SPI_CIRQUE },            \
        { "mapped_input", SPI_MAPPED },        \
        { "imu_icm20602", SPI_IMU },           \
        { "imu_icm20602_fast", SPI_IMU_FAST }, \
        { "radio", SPI_RADIO },                \
        { "fpga_data", SPI_FPGA },             \
        { "ice40_config", SPI_ICE40 },

#define BOARD_I2C_DEVICES                                             \
        { 400000, 0x6B, "bq24297" },     { 100000, 0x55, "bq27xxx" }, \
        { 100000, 0x0B, "bq27520_rom" }, { 400000, 0x32, "lp5562" },  \
        { 400000, 0x31, "lp5562_1" },    { 400000, 0x09, "mp2667" },

#define BOARD_LEDS                                                            \
        { &led_pins, { PIN_LED0, PIN_LED1, PIN_LED2 } },                      \
        /* on the radio chip, and not there on a Tundra Tracker */            \
        { &led_pins, { 33, 34, 35 } },                                        \
        /* with green and blue swapped, for the ManusVR Pro Tracker */        \
        { &led_pins, { 33, 35, 34 } },

#define BOARD_DEFAULTS                                    \
        { "vrc", FLAG, 1, 0 },                            \
        { "spi_flash", FLAG, 0, 0 },                      \
        { "radio", FLAG, 1, 0 },                          \
        { "haptics", FLAG, 1, 0 },                        \
        { "charge_voltage_limit_mv", NUMBER, 4208, 0 },   \
        { "recharge_voltage_mv", NUMBER, 100, 0 },        \
        { "charge_current_ma", NUMBER, 896, 0 },          \
        { "charge_term_current_ma", NUMBER, 128, 0 },     \
        { "sys_min_voltage_mv", NUMBER, 3500, 0 },        \
        { "batt_percentage_auto_off", NUMBER, 5, 0 },     \
        { "trigger", FLAG, 0, 0 },                        \
        { "pairing_button_press_ms", NUMBER, 2000, 0 },   \
        { "disable_startup_pairing", FLAG, 0, 0 },        \
        { "power_off_button_press_ms", NUMBER, 4000, 0 }, \
        { "led_color_blue", NUMBER, 0x0000FF, 0 },        \
        { "led_color_green", NUMBER, 0x00FF00, 0 },       \
        { "led_color_red", NUMBER, 0xFF0000, 0 },         \
        { "led_color_orange", NUMBER, 0xFF7000, 0 },      \
        { "led_color_white", NUMBER, 0x18FFFF, 0 },       \
        { "fpga_gpio_1", STRING, 0, "gpio_out" },         \
        { "fpga_gpio_4", STRING, 0, "gpio_out" },         \
        { "product_name", STRING, 0, "Tundra Tracker" },  \
        { "low_power_mode", FLAG, 1, 0 },                 \
        { "battery_manager", NUMBER, 1, 0 },

/* clang-format on */

#endif

// Copyright 2017 Jason Williams (Wilba)
// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "i2c_master.h"
#include "is31fl3731.h"
#include <util/twi.h>

#define CHIPS 2
#define BLOCK_SIZE 16
#define CHIP_BLOCKS 9
#define BLOCKS (CHIPS * CHIP_BLOCKS)
#define CONTROL_SIZE 18
#define STUCK_MS 20

const is31fl3731_led_t PROGMEM g_is31fl3731_leds[IS31FL3731_LED_COUNT] = {
    {0, C8_8, C7_8, C6_8}, {0, C9_8, C7_7, C6_7}, {0, C9_7, C8_7, C6_6}, {0, C9_6, C8_6, C7_6},   {0, C9_5, C8_5, C7_5},    {0, C9_4, C8_4, C7_4},    {0, C9_3, C8_3, C7_3},    {0, C9_2, C8_2, C7_2},    {0, C9_1, C8_1, C7_1},    {0, C2_9, C3_9, C4_9}, {0, C1_9, C3_10, C4_10}, {0, C1_10, C2_10, C4_11}, {0, C1_11, C2_11, C3_11}, {0, C1_12, C2_12, C3_12}, {0, C1_7, C2_7, C3_7}, {0, C1_6, C2_6, C3_6}, {0, C1_5, C2_5, C3_5},    {0, C1_4, C2_4, C3_4},    {0, C1_3, C2_3, C3_3},    {0, C1_2, C2_2, C4_3},    {0, C1_1, C3_2, C4_2},    {0, C2_1, C3_1, C4_1},    {0, C9_9, C8_9, C7_9}, {0, C9_10, C8_10, C7_10}, {0, C9_11, C8_11, C7_11}, {0, C9_12, C8_12, C7_12}, {0, C9_13, C8_13, C7_13}, {0, C9_14, C8_14, C7_14}, {0, C1_8, C2_8, C3_8},    {1, C9_6, C8_6, C7_6},    {1, C9_5, C8_5, C7_5}, {1, C9_4, C8_4, C7_4},    {1, C9_3, C8_3, C7_3},
    {1, C9_2, C8_2, C7_2}, {1, C9_1, C8_1, C7_1}, {1, C2_9, C3_9, C4_9}, {1, C1_9, C3_10, C4_10}, {1, C1_10, C2_10, C4_11}, {1, C1_11, C2_11, C3_11}, {1, C1_12, C2_12, C3_12}, {1, C1_13, C2_13, C3_13}, {0, C1_13, C2_13, C3_13}, {1, C9_8, C7_7, C6_7}, {1, C1_5, C2_5, C3_5},   {1, C1_4, C2_4, C3_4},    {1, C1_3, C2_3, C3_3},    {1, C1_2, C2_2, C4_3},    {1, C1_1, C3_2, C4_2}, {1, C9_9, C8_9, C7_9}, {1, C9_10, C8_10, C7_10}, {1, C9_11, C8_11, C7_11}, {1, C9_12, C8_12, C7_12}, {1, C1_14, C2_14, C3_14}, {1, C1_15, C2_15, C3_15}, {1, C1_16, C2_16, C3_16}, {1, C8_8, C7_8, C6_8}, {1, C1_8, C2_8, C3_8},    {1, C1_7, C2_7, C3_7},    {1, C2_1, C3_1, C4_1},    {1, C9_14, C8_14, C7_14}, {1, C9_15, C8_15, C6_14}, {1, C9_16, C7_15, C6_15}, {1, C8_16, C7_16, C6_16}, {1, C1_6, C2_6, C3_6}, {1, C9_13, C8_13, C7_13},
};

static volatile uint8_t pwm[BLOCKS * BLOCK_SIZE];
static volatile bool    dirty[BLOCKS];
static volatile bool    sending;
static uint8_t          block;
static uint16_t         started;
static bool             finish;

static uint8_t chip_address(uint8_t chip) {
    return (chip ? IS31FL3731_I2C_ADDRESS_2 : IS31FL3731_I2C_ADDRESS_1) << 1;
}

static inline __attribute__((always_inline)) bool find_dirty(void) {
    while (block < BLOCKS && !dirty[block]) {
        block++;
    }
    return block < BLOCKS;
}

ISR(TWI_vect) {
    static const volatile uint8_t *next;
    static uint8_t                 left;
    switch (TWSR) {
        case TW_MT_DATA_ACK:
            if (left) {
                left--;
                TWDR = *next++;
                break;
            }
            if (find_dirty()) {
                TWCR = _BV(TWINT) | _BV(TWSTO) | _BV(TWSTA) | _BV(TWEN) | _BV(TWIE);
                return;
            }
            sending = false;
            TWCR    = _BV(TWINT) | _BV(TWSTO) | _BV(TWEN);
            return;
        case TW_START:
        case TW_REP_START:
            TWDR = chip_address(block >= CHIP_BLOCKS);
            break;
        case TW_MT_SLA_ACK:
            dirty[block] = false;
            next         = &pwm[block * BLOCK_SIZE];
            left         = BLOCK_SIZE;
            TWDR         = IS31FL3731_FRAME_REG_PWM + (block >= CHIP_BLOCKS ? block - CHIP_BLOCKS : block) * BLOCK_SIZE;
            break;
        default:
            dirty[block] = true;
            sending      = false;
            TWCR         = _BV(TWINT) | _BV(TWSTO) | _BV(TWEN);
            return;
    }
    TWCR = _BV(TWINT) | _BV(TWEN) | _BV(TWIE);
}

static bool send(void) {
    if (sending) {
        if (timer_elapsed(started) < STUCK_MS) {
            return true;
        }
        TWCR         = 0;
        sending      = false;
        dirty[block] = true;
    }
    block = 0;
    if (!find_dirty()) {
        return false;
    }
    started = timer_read();
    sending = true;
    TWCR    = _BV(TWINT) | _BV(TWSTA) | _BV(TWEN) | _BV(TWIE);
    return true;
}

static void flush(void) {
    bool     more  = send();
    uint16_t begun = timer_read();
    // Suspend blanks the board and then stops the I2C clock: returning early leaves lights on.
    while (finish && more && timer_elapsed(begun) < 2 * STUCK_MS) {
        more = send();
    }
    finish = false;
}

static void set_color(int index, uint8_t red, uint8_t green, uint8_t blue) {
    is31fl3731_led_t led;
    memcpy_P(&led, &g_is31fl3731_leds[index], sizeof(led));
    uint8_t registers[] = {led.r, led.g, led.b};
    uint8_t values[]    = {red, green, blue};
    for (uint8_t i = 0; i < 3; i++) {
        uint16_t at = registers[i] + led.driver * (CHIP_BLOCKS * BLOCK_SIZE);
        if (pwm[at] != values[i]) {
            pwm[at]                = values[i];
            dirty[at / BLOCK_SIZE] = true;
        }
    }
}

static void set_color_all(uint8_t red, uint8_t green, uint8_t blue) {
    for (uint8_t i = 0; i < RGB_MATRIX_LED_COUNT; i++) {
        set_color(i, red, green, blue);
    }
    finish = true;
}

static void write_register(uint8_t address, uint8_t reg, uint8_t value) {
    i2c_write_register(address, reg, &value, 1, 100);
}

static void init(void) {
    uint8_t control[CHIPS][CONTROL_SIZE] = {0};
    for (uint8_t i = 0; i < RGB_MATRIX_LED_COUNT; i++) {
        is31fl3731_led_t led;
        memcpy_P(&led, &g_is31fl3731_leds[i], sizeof(led));
        control[led.driver][led.r / 8] |= _BV(led.r % 8);
        control[led.driver][led.g / 8] |= _BV(led.g % 8);
        control[led.driver][led.b / 8] |= _BV(led.b % 8);
    }
    i2c_init();
    for (uint8_t chip = 0; chip < CHIPS; chip++) {
        uint8_t address = chip_address(chip);
        write_register(address, IS31FL3731_REG_COMMAND, IS31FL3731_COMMAND_FUNCTION);
        write_register(address, IS31FL3731_FUNCTION_REG_SHUTDOWN, 0);
        wait_ms(10);
        write_register(address, IS31FL3731_FUNCTION_REG_CONFIG, IS31FL3731_CONFIG_MODE_PICTURE);
        write_register(address, IS31FL3731_FUNCTION_REG_PICTURE_DISPLAY, 0);
        write_register(address, IS31FL3731_FUNCTION_REG_AUDIO_SYNC, 0);
        write_register(address, IS31FL3731_REG_COMMAND, IS31FL3731_COMMAND_FRAME_1);
        for (uint8_t reg = 0; reg < IS31FL3731_FRAME_REG_PWM + CHIP_BLOCKS * BLOCK_SIZE; reg++) {
            write_register(address, reg, reg < CONTROL_SIZE ? control[chip][reg] : 0);
        }
        write_register(address, IS31FL3731_REG_COMMAND, IS31FL3731_COMMAND_FUNCTION);
        write_register(address, IS31FL3731_FUNCTION_REG_SHUTDOWN, 1);
        write_register(address, IS31FL3731_REG_COMMAND, IS31FL3731_COMMAND_FRAME_1);
    }
}

const rgb_matrix_driver_t rgb_matrix_driver = {
    .init          = init,
    .flush         = flush,
    .set_color     = set_color,
    .set_color_all = set_color_all,
};

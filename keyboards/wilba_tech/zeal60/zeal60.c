// Copyright 2017 Jason Williams (Wilba)
// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"

static const uint8_t PROGMEM row_bits[MATRIX_ROWS] = {_BV(0), _BV(1), _BV(4), _BV(6), _BV(7)};

void matrix_read_cols_on_row(matrix_row_t current_matrix[], uint8_t current_row) {
    uint8_t row = pgm_read_byte(&row_bits[current_row]);
    PORTF &= ~row;
    DDRF |= row;
    matrix_output_select_delay();
    uint8_t b = ~PINB;
    uint8_t c = ~PINC;
    uint8_t d = ~PIND;
    uint8_t f = ~PINF;
    DDRF &= ~row;
    PORTF |= row;

    uint8_t low  = 0;
    uint8_t high = 0;
    if (f & _BV(5)) low |= _BV(0);
    if (d & _BV(5)) low |= _BV(1);
    if (b & _BV(1)) low |= _BV(2);
    if (b & _BV(2)) low |= _BV(3);
    if (b & _BV(3)) low |= _BV(4);
    if (d & _BV(3)) low |= _BV(5);
    if (d & _BV(2)) low |= _BV(6);
    if (c & _BV(7)) low |= _BV(7);
    if (c & _BV(6)) high |= _BV(0);
    if (b & _BV(6)) high |= _BV(1);
    if (b & _BV(5)) high |= _BV(2);
    if (b & _BV(4)) high |= _BV(3);
    if (d & _BV(7)) high |= _BV(4);
    if (d & _BV(6)) high |= _BV(5);
    // Columns pulled low need time to rise, or the key ghosts into the next row.
    if (low | high) {
        matrix_io_delay();
    }
    current_matrix[current_row] = low | (matrix_row_t)high << 8;
}

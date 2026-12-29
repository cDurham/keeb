#include QMK_KEYBOARD_H

const uint16_t PROGMEM keymaps[][MATRIX_ROWS][MATRIX_COLS] = {
    [0] = LAYOUT_60_ansi_split_bs_rshift(
        KC_GRV,  KC_1,        KC_2,         KC_3,         KC_4,         KC_5, KC_6, KC_7,         KC_8,         KC_9,         KC_0,           KC_MINS, KC_EQL,  KC_BSLS, KC_DEL,
        KC_TAB,  KC_Q,        KC_W,         KC_E,         KC_R,         KC_T, KC_Y, KC_U,         KC_I,         KC_O,         KC_P,           KC_LBRC, KC_RBRC, KC_BSPC,
        LGUI_T(KC_BSPC), LT(1, KC_A), LALT_T(KC_S), LSFT_T(KC_D), LCTL_T(KC_F), KC_G, KC_H, RCTL_T(KC_J), RSFT_T(KC_K), RALT_T(KC_L), LT(1, KC_SCLN), KC_QUOT, KC_ENT,
        LCTL_T(KC_ESC), KC_Z,        KC_X,         KC_C,         KC_V,         KC_B, KC_N, KC_M,         KC_COMM,      KC_DOT,       KC_SLSH,        SC_RSPC, CW_TOGG,
        KC_LCTL, KC_LGUI,     KC_LALT,      KC_SPC,       KC_LEFT,      KC_DOWN, KC_UP, KC_RGHT
    ),
    [1] = LAYOUT_60_ansi_split_bs_rshift(
        _______, KC_F1,   KC_F2,   KC_F3,   KC_F4,   KC_F5,   KC_F6,   KC_F7,   KC_F8,   KC_F9,   KC_F10,  KC_F11,  KC_F12,  KC_INS,  KC_DEL,
        _______, _______, KC_HOME, KC_UP,   KC_END,  _______, _______, _______, KC_PSCR, KC_SLCT, KC_BRK,  KC_UP,   _______, _______,
        _______, _______, KC_LEFT, KC_DOWN, KC_RGHT, KC_BSPC, KC_DEL,  _______, _______, _______, KC_PGUP, KC_LEFT, KC_RGHT,
        _______, RM_TOGG, RM_NEXT, RM_VALD, RM_VALU, KC_MPLY, KC_VOLD, KC_VOLU, KC_END,  KC_PGDN, KC_DOWN, _______, _______,
        TG(2),   NK_TOGG, _______, _______, _______, _______, _______, _______
    ),
    [2] = LAYOUT_60_ansi_split_bs_rshift(
        KC_ESC,  KC_1, KC_2, KC_3, KC_4, KC_5, KC_6, KC_7, KC_8,    KC_9,   KC_0,    KC_MINS, KC_EQL,  KC_BSLS, KC_DEL,
        KC_TAB,  KC_Q, KC_W, KC_E, KC_R, KC_T, KC_Y, KC_U, KC_I,    KC_O,   KC_P,    KC_LBRC, KC_RBRC, KC_BSPC,
        KC_LCTL, KC_A, KC_S, KC_D, KC_F, KC_G, KC_H, KC_J, KC_K,    KC_L,   KC_SCLN, KC_QUOT, KC_ENT,
        KC_LSFT, KC_Z, KC_X, KC_C, KC_V, KC_B, KC_N, KC_M, KC_COMM, KC_DOT, KC_SLSH, KC_RSFT, KC_RCTL,
        TG(2),   KC_GRV, KC_LALT, KC_SPC, KC_LEFT, KC_DOWN, KC_UP, KC_RGHT
    ),
};

const char chordal_hold_layout[MATRIX_ROWS][MATRIX_COLS] PROGMEM = LAYOUT_60_ansi_split_bs_rshift(
        'L', 'L', 'L', 'L', 'L', 'L', 'R', 'R', 'R', 'R', 'R', 'R', 'R', 'R', 'R',
        'L', 'L', 'L', 'L', 'L', 'L', 'R', 'R', 'R', 'R', 'R', 'R', 'R', 'R',
        '*', '*', 'L', 'L', 'L', 'L', 'R', 'R', 'R', 'R', '*', 'R', 'R',
        '*', 'L', 'L', 'L', 'L', 'L', 'R', 'R', 'R', 'R', 'R', 'R', 'R',
        '*', '*', '*', '*', '*', '*', '*', '*'
);

static bool is_shift_tap(uint16_t keycode) {
    return IS_QK_MOD_TAP(keycode) && (QK_MOD_TAP_GET_MODS(keycode) & MOD_LSFT);
}

uint16_t get_tapping_term(uint16_t keycode, keyrecord_t *record) {
    return is_shift_tap(keycode) ? SHIFT_TAPPING_TERM : TAPPING_TERM;
}

uint16_t get_flow_tap_term(uint16_t keycode, keyrecord_t *record, uint16_t prev_keycode) {
    if (!is_flow_tap_key(keycode) || !is_flow_tap_key(prev_keycode)) {
        return 0;
    }
    if (is_shift_tap(keycode)) {
        return prev_keycode == KC_SPC ? 0 : SHIFT_FLOW_TAP_TERM;
    }
    return FLOW_TAP_TERM;
}

static bool is_clipboard_chord;

bool get_chordal_hold(uint16_t keycode, keyrecord_t *record, uint16_t other_keycode, keyrecord_t *other_record) {
    bool is_ctrl       = keycode == LCTL_T(KC_F) || keycode == RCTL_T(KC_J);
    is_clipboard_chord = is_ctrl && (other_keycode == KC_X || other_keycode == KC_C || other_keycode == KC_V);
    return is_clipboard_chord || (is_ctrl && other_keycode == KC_Z) || get_chordal_hold_default(record, other_record);
}

bool get_hold_on_other_key_press(uint16_t keycode, keyrecord_t *record) {
    return is_clipboard_chord;
}

void housekeeping_task_user(void) {
    static uint16_t     beat;
    static matrix_row_t held[MATRIX_ROWS];
    if (timer_elapsed(beat) < HOLD_RIPPLE_MS) {
        return;
    }
    beat = timer_read();
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        matrix_row_t now = matrix_get_row(row);
        for (uint8_t col = 0; col < MATRIX_COLS; col++) {
            if (now & held[row] & ((matrix_row_t)1 << col)) {
                rgb_matrix_handle_key_event(row, col, true);
            }
        }
        held[row] = now;
    }
}

static uint16_t key_counts[3][MATRIX_ROWS][MATRIX_COLS];

bool process_record_user(uint16_t keycode, keyrecord_t *record) {
    if (record->event.pressed && !IS_LAYER_ON(2)) {
        bool      held  = (IS_QK_MOD_TAP(keycode) || IS_QK_LAYER_TAP(keycode)) && !record->tap.count;
        uint8_t   table = held ? 2 : read_source_layers_cache(record->event.key) > 0;
        uint16_t *count = &key_counts[table][record->event.key.row][record->event.key.col];
        if (*count < UINT16_MAX) {
            ++*count;
        }
    }
    return true;
}

// Hourly, one read per chunk, so polling cannot reveal what is being typed.
static void release_counts(uint8_t *chunk, uint8_t *out) {
    static uint32_t released;
    static uint8_t  next = UINT8_MAX;
    if (*chunk == 0 && timer_elapsed32(released) >= COUNT_RELEASE_MS) {
        released = timer_read32();
        next     = 0;
    }
    if (*chunk != next || next >= sizeof(key_counts) / 28) {
        *chunk = UINT8_MAX;
        return;
    }
    uint8_t *from = (uint8_t *)key_counts + next * 28;
    memcpy(out, from, 28);
    memset(from, 0, 28);
    next++;
}

uint8_t ripple_hue = 230;
uint8_t ripple_sat = 190;
uint8_t clash_hue  = 133;
uint8_t clash_sat  = 255;

void via_custom_value_command_kb(uint8_t *data, uint8_t length) {
    if (data[0] == id_custom_save) {
        return;
    }
    if (data[0] == id_custom_get_value && data[1] == id_custom_channel && data[2] == 3) {
        release_counts(&data[3], &data[4]);
        return;
    }
    if (data[1] != id_custom_channel || data[2] < 1 || data[2] > 2) {
        data[0] = id_unhandled;
        return;
    }
    uint8_t *hue = data[2] == 1 ? &ripple_hue : &clash_hue;
    uint8_t *sat = data[2] == 1 ? &ripple_sat : &clash_sat;
    if (data[0] == id_custom_set_value) {
        *hue = data[3];
        *sat = data[4];
    } else {
        data[3] = *hue;
        data[4] = *sat;
    }
}

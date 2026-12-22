RGB_MATRIX_EFFECT(RIPPLE)

#ifdef RGB_MATRIX_CUSTOM_EFFECT_IMPLS

#    include "quantum.h"

extern uint8_t ripple_hue;
extern uint8_t ripple_sat;
extern uint8_t clash_hue;
extern uint8_t clash_sat;

static uint16_t ripple_level(uint8_t led, uint8_t *clash) {
    uint16_t level = 0;
    uint8_t  peak  = 0;
    for (uint8_t j = 0; j < g_last_hit_tracker.count; j++) {
        uint16_t radius = scale16by8(g_last_hit_tracker.tick[j], qadd8(rgb_matrix_config.speed, 1));
        if (radius > 255) {
            continue;
        }
        int16_t dx  = g_led_config.point[led].x - g_last_hit_tracker.x[j];
        int16_t dy  = g_led_config.point[led].y - g_last_hit_tracker.y[j];
        int16_t gap = (int16_t)radius - sqrt16(dx * dx + dy * dy);
        if (gap < 0) {
            gap = -gap;
        }
        if (gap < RIPPLE_WIDTH) {
            uint8_t fade = 255 - radius;
            fade         = scale8(fade, scale8(fade, fade));
            fade         = scale8(scale8(255 - gap * (255 / RIPPLE_WIDTH), fade), RIPPLE_STRENGTH);
            peak         = MAX(peak, fade);
            level += fade;
        }
    }
    *clash = peak ? MIN((uint32_t)(level - peak) * 255 / peak, 255) : 0;
    return level;
}

static uint8_t idle_fade(void) {
    uint32_t idle = last_input_activity_elapsed();
    if (idle < IDLE_MS) {
        return 255;
    }
    idle = (idle - IDLE_MS) / 4;
    return idle < 255 ? 255 - idle : 0;
}

static uint16_t led_keycode(uint8_t led, uint8_t layer) {
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        for (uint8_t col = 0; col < MATRIX_COLS; col++) {
            if (g_led_config.matrix_co[row][col] == led) {
                return keymap_key_to_keycode(layer, (keypos_t){.row = row, .col = col});
            }
        }
    }
    return KC_NO;
}

static hsv_t nav_light(uint16_t keycode, uint8_t val) {
    switch (keycode) {
        case KC_NO:
        case KC_TRNS:
            return (hsv_t){0, 0, 0};
        case KC_HOME:
        case KC_PGUP:
        case KC_END ... KC_UP:
            return (hsv_t){clash_hue, clash_sat, val};
        case CONSUMER_KEYCODE_RANGE:
            return (hsv_t){ripple_hue, ripple_sat, val};
    }
    if (IS_BASIC_KEYCODE(keycode)) {
        return (hsv_t){rgb_matrix_config.hsv.h, rgb_matrix_config.hsv.s, val};
    }
    return (hsv_t){0, 0, val};
}

static bool RIPPLE(effect_params_t *params) {
    RGB_MATRIX_USE_LIMITS(led_min, led_max);
    uint8_t layer = get_highest_layer(layer_state);
    uint8_t val   = rgb_matrix_config.hsv.v;
    uint8_t lit   = scale8(val, LAYER_BRIGHTNESS);
    hsv_t   base  = {rgb_matrix_config.hsv.h, rgb_matrix_config.hsv.s, scale8(scale8(val, RIPPLE_BACKGROUND), idle_fade())};
    if (layer == 2) {
        base.h = 0;
        base.s = 255;
    }
    rgb_t ring = rgb_matrix_hsv_to_rgb((hsv_t){ripple_hue, ripple_sat, val});
    rgb_t hit  = rgb_matrix_hsv_to_rgb((hsv_t){clash_hue, clash_sat, val});
    for (uint8_t i = led_min; i < led_max; i++) {
        RGB_MATRIX_TEST_LED_FLAGS();
        hsv_t under = base;
        if (layer == 1) {
            under = nav_light(led_keycode(i, 1), lit);
        }
        if (is_caps_word_on() && led_keycode(i, 0) == CW_TOGG) {
            under = (hsv_t){0, 0, val};
        }
        rgb_t    rgb = rgb_matrix_hsv_to_rgb(under);
        uint8_t  clash;
        uint16_t sum   = ripple_level(i, &clash);
        uint8_t  level = MIN(sum, 255);
        rgb_matrix_set_color(i, qadd8(rgb.r, scale8(blend8(ring.r, hit.r, clash), level)), qadd8(rgb.g, scale8(blend8(ring.g, hit.g, clash), level)), qadd8(rgb.b, scale8(blend8(ring.b, hit.b, clash), level)));
    }
    return rgb_matrix_check_finished_leds(led_max);
}

#endif

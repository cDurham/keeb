RGB_MATRIX_EFFECT(RIPPLE)

#ifdef RGB_MATRIX_CUSTOM_EFFECT_IMPLS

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

static bool RIPPLE(effect_params_t *params) {
    RGB_MATRIX_USE_LIMITS(led_min, led_max);
    uint8_t val  = rgb_matrix_config.hsv.v;
    rgb_t   base = rgb_matrix_hsv_to_rgb((hsv_t){rgb_matrix_config.hsv.h, rgb_matrix_config.hsv.s, scale8(val, RIPPLE_BACKGROUND)});
    rgb_t   ring = rgb_matrix_hsv_to_rgb((hsv_t){ripple_hue, ripple_sat, val});
    rgb_t   hit  = rgb_matrix_hsv_to_rgb((hsv_t){clash_hue, clash_sat, val});
    for (uint8_t i = led_min; i < led_max; i++) {
        RGB_MATRIX_TEST_LED_FLAGS();
        uint8_t  clash;
        uint16_t sum   = ripple_level(i, &clash);
        uint8_t  level = MIN(sum, 255);
        rgb_matrix_set_color(i, qadd8(base.r, scale8(blend8(ring.r, hit.r, clash), level)), qadd8(base.g, scale8(blend8(ring.g, hit.g, clash), level)), qadd8(base.b, scale8(blend8(ring.b, hit.b, clash), level)));
    }
    return rgb_matrix_check_finished_leds(led_max);
}

#endif

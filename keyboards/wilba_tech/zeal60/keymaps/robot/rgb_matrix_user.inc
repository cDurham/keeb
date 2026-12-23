RGB_MATRIX_EFFECT(RIPPLE)
RGB_MATRIX_EFFECT(CREEPS)
RGB_MATRIX_EFFECT(CONWAY)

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

static hsv_t under_light(uint8_t led, uint8_t layer) {
    if (is_caps_word_on() && led_keycode(led, 0) == CW_TOGG) {
        return (hsv_t){0, 0, rgb_matrix_config.hsv.v};
    }
    if (layer == 1) {
        return nav_light(led_keycode(led, 1), scale8(rgb_matrix_config.hsv.v, LAYER_BRIGHTNESS));
    }
    return (hsv_t){0, 0, 0};
}

static bool RIPPLE(effect_params_t *params) {
    RGB_MATRIX_USE_LIMITS(led_min, led_max);
    uint8_t layer = get_highest_layer(layer_state);
    uint8_t val   = rgb_matrix_config.hsv.v;
    rgb_t   ring  = rgb_matrix_hsv_to_rgb(layer == 2 ? (hsv_t){0, 255, val} : (hsv_t){ripple_hue, ripple_sat, val});
    rgb_t   hit   = rgb_matrix_hsv_to_rgb((hsv_t){clash_hue, clash_sat, val});
    for (uint8_t i = led_min; i < led_max; i++) {
        RGB_MATRIX_TEST_LED_FLAGS();
        rgb_t    rgb = rgb_matrix_hsv_to_rgb(under_light(i, layer));
        uint8_t  clash;
        uint16_t sum   = ripple_level(i, &clash);
        uint8_t  level = MIN(sum, 255);
        rgb_matrix_set_color(i, qadd8(rgb.r, scale8(blend8(ring.r, hit.r, clash), level)), qadd8(rgb.g, scale8(blend8(ring.g, hit.g, clash), level)), qadd8(rgb.b, scale8(blend8(ring.b, hit.b, clash), level)));
    }
    return rgb_matrix_check_finished_leds(led_max);
}

#    define LIFE_CELLS 63
#    define SPACE_LED 58

typedef struct {
    uint8_t kind : 2;
    uint8_t fading : 2;
    uint8_t hatch : 3;
    uint8_t ate : 1;
    uint8_t hunger : 4;
    uint8_t full : 2;
} cell_t;

static cell_t cells[LIFE_CELLS];
static cell_t next_cells[LIFE_CELLS];

static uint8_t x_gap(uint8_t a, uint8_t b) {
    return a > b ? a - b : b - a;
}

static bool keys_touch(uint8_t a, uint8_t b) {
    if (a == SPACE_LED) {
        a = b;
        b = SPACE_LED;
    }
    led_point_t p  = g_led_config.point[a];
    led_point_t q  = g_led_config.point[b];
    uint8_t     dy = x_gap(p.y, q.y);
    if (dy > 16) {
        return false;
    }
    uint8_t dx = x_gap(p.x, q.x);
    if (b == SPACE_LED) {
        dx = MIN(dx, MIN(x_gap(p.x, g_led_config.point[63].x), x_gap(p.x, g_led_config.point[64].x)));
    }
    return dx <= (dy ? 15 : p.y == 64 ? 22 : 30);
}

static void grid_spot(uint8_t led, uint8_t *row, uint8_t *left, uint8_t *right) {
    if (led == 41) {
        *row  = 0;
        *left = 14;
    } else if (led > 54) {
        *row  = 4;
        *left = led > SPACE_LED ? led - 49 : led - 55;
    } else {
        *row  = led / 14;
        *left = led % 14;
    }
    *right = led == SPACE_LED ? 9 : *left;
}

static bool grid_touch(uint8_t a, uint8_t b) {
    static const uint8_t last[] = {14, 13, 12, 12, 13};
    uint8_t              ar, al, ah, br, bl, bh;
    grid_spot(a, &ar, &al, &ah);
    grid_spot(b, &br, &bl, &bh);
    uint8_t dy = x_gap(ar, br);
    if (dy > 1 && dy != 4) {
        return false;
    }
    return (al <= bh + 1 && bl <= ah + 1) || (al == 0 && bh == last[br]) || (bl == 0 && ah == last[ar]);
}

static cell_t next_cell(uint8_t i, bool conway, bool lights_out) {
    uint8_t near[4]   = {0};
    uint8_t hungry[4] = {0};
    uint8_t total     = 0;
    cell_t  cell      = cells[i];
    for (uint8_t j = 0; j < LIFE_CELLS; j++) {
        cell_t other = cells[j];
        if (j == i || !other.kind || other.fading || !(conway ? grid_touch(i, j) : keys_touch(i, j))) {
            continue;
        }
        total++;
        near[other.kind]++;
        hungry[other.kind] += !other.full;
    }
    if (!cell.kind) {
        if (!lights_out && (total == 3 || (!conway && (total == 2 || total == 4)))) {
            uint8_t kind = conway ? 0 : random8_max(3);
            uint8_t best = 0;
            for (uint8_t k = 0; k < 3; k++) {
                kind = kind % 3 + 1;
                if (near[kind] > best) {
                    best      = near[kind];
                    cell.kind = kind;
                }
            }
        }
        return cell;
    }
    if (cell.fading) {
        return cell.fading == 3 ? (cell_t){0} : (cell_t){.kind = cell.kind, .fading = cell.fading + 1};
    }
    uint8_t hunter = cell.kind % 3 + 1;
    if (!conway && !lights_out && hungry[hunter] >= 2) {
        return (cell_t){.kind = hunter, .ate = 1, .full = CREEP_FULL_TICKS};
    }
    bool hatching = cell.hatch;
    bool lives    = !lights_out && (total == 2 || total == 3);
    cell.ate      = 0;
    if (cell.hatch) {
        cell.hatch--;
    }
    if (cell.full) {
        cell.full--;
    }
    if (!conway) {
        cell.hunger = near[hunter % 3 + 1] ? 0 : MIN(cell.hunger + 1, 15);
        lives       = lives && cell.hunger <= CREEP_STARVE_TICKS;
    }
    if (!lives && !hatching) {
        return conway ? (cell_t){0} : (cell_t){.kind = cell.kind, .fading = 1};
    }
    return cell;
}

static void hatch_pressed_keys(bool conway) {
    static matrix_row_t before[MATRIX_ROWS];
    static uint8_t      turn;
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        matrix_row_t now   = matrix_get_row(row);
        matrix_row_t fresh = now & ~before[row];
        before[row]        = now;
        for (uint8_t col = 0; fresh; col++, fresh >>= 1) {
            uint8_t led = g_led_config.matrix_co[row][col];
            if ((fresh & 1) && led < LIFE_CELLS) {
                turn       = turn % 3 + 1;
                cells[led] = (cell_t){.kind = conway ? 1 : turn, .hatch = 4};
            }
        }
    }
}

static bool run_life(effect_params_t *params, bool conway) {
    static uint16_t last_tick;
    static bool     ticking;
    RGB_MATRIX_USE_LIMITS(led_min, led_max);
    if (params->init) {
        memset(cells, 0, sizeof(cells));
    }
    if (params->iter == 0) {
        hatch_pressed_keys(conway);
        ticking = timer_elapsed(last_tick) >= 255 - rgb_matrix_config.speed;
        if (ticking) {
            last_tick = timer_read();
        }
    }
    bool    lights_out = last_input_activity_elapsed() > LIFE_IDLE_MS;
    uint8_t layer      = get_highest_layer(layer_state);
    for (uint8_t i = led_min; i < led_max; i++) {
        if (ticking && i < LIFE_CELLS) {
            next_cells[i] = next_cell(i, conway, lights_out);
        }
        RGB_MATRIX_TEST_LED_FLAGS();
        hsv_t  hsv  = under_light(i, layer);
        cell_t cell = cells[i < LIFE_CELLS ? i : SPACE_LED];
        if (!hsv.v && cell.kind) {
            hsv.v = rgb_matrix_config.hsv.v;
            if (cell.fading) {
                hsv.v = scale8(hsv.v, 200 >> cell.fading);
            }
            if (cell.kind == 1) {
                hsv.h = ripple_hue;
                hsv.s = ripple_sat;
            } else if (cell.kind == 2) {
                hsv.h = rgb_matrix_config.hsv.h;
                hsv.s = rgb_matrix_config.hsv.s;
            } else {
                hsv.h = clash_hue;
                hsv.s = clash_sat;
            }
            if (cell.ate) {
                hsv.s = 0;
            }
        }
        rgb_t rgb = rgb_matrix_hsv_to_rgb(hsv);
        rgb_matrix_set_color(i, rgb.r, rgb.g, rgb.b);
    }
    bool more = rgb_matrix_check_finished_leds(led_max);
    if (ticking && !more) {
        memcpy(cells, next_cells, sizeof(cells));
    }
    return more;
}

static bool CREEPS(effect_params_t *params) {
    return run_life(params, false);
}

static bool CONWAY(effect_params_t *params) {
    return run_life(params, true);
}

#endif

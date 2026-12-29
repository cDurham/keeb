#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/sim_io.h>
#include <simavr/sim_irq.h>
#include <simavr/sim_cycle_timers.h>
#include <simavr/avr_ioport.h>
#include <simavr/avr_twi.h>
#include <simavr/avr_usb.h>

#define MS 16000ull
#define ROWS 5
#define COLS 14
static const char    row_port[] = "FFFFF";
static const uint8_t row_bit[]  = {0, 1, 4, 6, 7};
static const char    col_port[] = "FDBBBDDCCBBBDD";
static const uint8_t col_bit[]  = {5, 5, 1, 2, 3, 3, 2, 7, 6, 6, 5, 4, 7, 6};

static avr_t   *avr;
static uint16_t keys[ROWS];
static uint8_t  ddrf, portf;
static uint16_t cols_low, held_low;
static uint64_t col_until[COLS];
static double   rise_us = 5;
static int      nack, frozen;
static int      sleep_bad, sleeps;
static int      in_window;

static uint64_t  *gaps;
static size_t     ngaps, capgaps;
static uint64_t   last_scan;
static uint64_t   scans;
static avr_irq_t *col_irq[COLS];

static void push_gap(uint64_t g) {
    if (ngaps == capgaps) {
        capgaps = capgaps ? capgaps * 2 : 65536;
        gaps    = realloc(gaps, capgaps * 8);
    }
    gaps[ngaps++] = g;
}

static void matrix_update(void) {
    static int f0   = 0;
    int        sel0 = (ddrf & 1) && !(portf & 1);
    if (sel0 && !f0) {
        if (in_window && last_scan) push_gap(avr->cycle - last_scan);
        last_scan = avr->cycle;
        scans++;
    }
    f0           = sel0;
    uint16_t low = 0;
    for (int r = 0; r < ROWS; r++)
        if ((ddrf >> row_bit[r] & 1) && !(portf >> row_bit[r] & 1)) low |= keys[r];
    uint16_t gone = held_low & ~low;
    for (int c = 0; c < COLS; c++)
        if (gone >> c & 1) col_until[c] = avr->cycle + (uint64_t)(rise_us * 16);
    held_low = low;
    for (int c = 0; c < COLS; c++)
        if (!(low >> c & 1) && col_until[c] > avr->cycle) low |= 1 << c;
    uint16_t diff = low ^ cols_low;
    cols_low      = low;
    avr_ioport_external_t f5 = {.name = 'F', .mask = 1 << 5, .value = low & 1 ? 0 : 1 << 5};
    avr_ioctl(avr, AVR_IOCTL_IOPORT_SET_EXTERNAL('F'), &f5);
    for (int c = 0; c < COLS; c++)
        if (diff >> c & 1) avr_raise_irq(col_irq[c], !(low >> c & 1));
}
static void on_ddr(avr_irq_t *i, uint32_t v, void *p) {
    ddrf = v;
    matrix_update();
}
static void on_port(avr_irq_t *i, uint32_t v, void *p) {
    portf = v;
    matrix_update();
}

static struct {
    uint8_t frame[256];
    uint8_t fn[256];
    uint8_t page, reg;
    int     phase;
} chip[128];
static avr_irq_t *twi_in;
static uint64_t   twi_bytes, twi_starts;
static int        twi_addr = -1;
static uint64_t   last_twi;
static void       on_twi(avr_irq_t *i, uint32_t v, void *p) {
    avr_twi_msg_irq_t m;
    m.u.v = v;
    if (m.u.twi.msg & TWI_COND_STOP) {
        twi_addr = -1;
    }
    if (m.u.twi.msg & TWI_COND_START) {
        twi_addr             = m.u.twi.addr >> 1;
        chip[twi_addr].phase = 0;
        twi_starts++;
        if (!nack) avr_raise_irq(twi_in, avr_twi_irq_msg(TWI_COND_ACK, m.u.twi.addr, 1));
    }
    if (m.u.twi.msg & TWI_COND_WRITE && twi_addr >= 0) {
        twi_bytes++;
        last_twi               = avr->cycle;
        uint8_t              d = m.u.twi.data;
        __typeof__(chip[0]) *c = &chip[twi_addr];
        if (c->phase == 0) {
            c->reg   = d;
            c->phase = 1;
        } else {
            if (c->reg == 0xFD)
                c->page = d;
            else if (c->page == 0x0B)
                c->fn[c->reg++] = d;
            else if (c->page == 0)
                c->frame[c->reg++] = d;
        }
        if (!nack) avr_raise_irq(twi_in, avr_twi_irq_msg(TWI_COND_ACK, m.u.twi.addr, 1));
    }
}

static uint32_t *pc_cycles, *pc_hits;
static uint16_t  min_sp = 0xffff;
static uint32_t  min_sp_pc;
static int       usb_up;
static uint64_t  next_poll;
typedef struct {
    uint64_t t;
    uint8_t  ep, len, b[64];
} rep_t;
static rep_t *reps;
static int    nreps;
static int    dead;
static void   nosleep(avr_t *a, avr_cycle_count_t n) {}

static void poll_usb(void) {
    if (!usb_up || avr->cycle < next_poll) return;
    next_poll += MS;
    for (int ep = 1; ep <= 4; ep++) {
        uint8_t           b[64];
        struct avr_io_usb pkt = {ep, 64, b};
        int               r   = avr_ioctl(avr, AVR_IOCTL_USB_READ, &pkt);
        if (r == 0 && pkt.sz) {
            reps            = realloc(reps, (nreps + 1) * sizeof *reps);
            reps[nreps].t   = avr->cycle;
            reps[nreps].ep  = ep;
            reps[nreps].len = pkt.sz;
            memcpy(reps[nreps].b, b, pkt.sz);
            nreps++;
        }
    }
}
static int               was_asleep, lit_at_sleep;
static avr_int_vector_t *vec(int n) {
    for (int i = 0; i < avr->interrupts.vector_count; i++)
        if (avr->interrupts.vector[i]->vector == n) return avr->interrupts.vector[i];
    return 0;
}
static void usb_event(int bit) {
    avr->data[0xE1] |= 1 << bit;
    if (avr->data[0xE2] >> bit & 1) avr_raise_interrupt(avr, vec(10));
}
static void step(void) {
    if (cols_low != held_low) matrix_update();
    if (frozen) {
        avr_int_vector_t *v = vec(36);
        if (v) avr_clear_interrupt(avr, v);
        avr->data[0xbc] &= ~0x80;
    }
    if (avr->state == cpu_Sleeping && !was_asleep) {
        sleeps++;
        if ((avr->data[0x53] >> 1 & 7) == 2 && (twi_addr >= 0)) sleep_bad++;
        if (sleeps == 1)
            for (int a = 0; a < 128; a++)
                for (int i = 0x24; i < 0xB4; i++)
                    if (chip[a].frame[i]) lit_at_sleep++;
    }
    was_asleep  = avr->state == cpu_Sleeping;
    uint32_t pc = avr->pc;
    uint64_t c  = avr->cycle;
    int      s  = avr_run(avr);
    if (s == cpu_Done || s == cpu_Crashed) {
        if (!dead) fprintf(stderr, "cpu dead state=%d pc=%x\n", s, pc);
        dead = 1;
        exit(3);
    }
    if (in_window) {
        pc_cycles[pc >> 1] += avr->cycle - c;
        pc_hits[pc >> 1]++;
    }
    uint16_t sp = avr->data[R_SPL] | avr->data[R_SPH] << 8;
    if (sp > 0x100 && sp < min_sp) {
        min_sp    = sp;
        min_sp_pc = pc;
    }
    poll_usb();
}
static void run_until(uint64_t t) {
    while (avr->cycle < t)
        step();
}
static void run_ms(double ms) {
    run_until(avr->cycle + (uint64_t)(ms * MS));
}
static void setk(int r, int c, int on) {
    if (on)
        keys[r] |= 1 << c;
    else
        keys[r] &= ~(1 << c);
    matrix_update();
}

static int setup(uint8_t rt, uint8_t rq, uint16_t val, uint16_t idx, uint16_t len) {
    uint8_t           b[8] = {rt, rq, val, val >> 8, idx, idx >> 8, len, len >> 8};
    struct avr_io_usb p    = {0, 8, b};
    avr_ioctl(avr, AVR_IOCTL_USB_SETUP, &p);
    uint8_t buf[64];
    for (int i = 0; i < 200; i++) {
        run_ms(0.2);
        struct avr_io_usb q = {0, 64, buf};
        int               r = avr_ioctl(avr, AVR_IOCTL_USB_READ, &q);
        if (r == 0) return 0;
        if (r == AVR_IOCTL_USB_STALL) return -3;
    }
    return -2;
}

static int cmp(const void *a, const void *b) {
    uint64_t x = *(uint64_t *)a, y = *(uint64_t *)b;
    return x < y ? -1 : x > y;
}
static void stats(const char *n, uint64_t *v, size_t k) {
    if (!k) {
        printf("%s n=0\n", n);
        return;
    }
    qsort(v, k, 8, cmp);
    double s = 0;
    for (size_t i = 0; i < k; i++)
        s += v[i];
#define U(x) ((x) / 16.0)
    printf("%s_us n=%zu mean=%.1f p50=%.1f p90=%.1f p99=%.1f max=%.1f\n", n, k, U(s / k), U((double)v[k / 2]), U((double)v[k * 9 / 10]), U((double)v[k * 99 / 100]), U((double)v[k - 1]));
}
static void window(int on) {
    in_window = on;
    if (on) {
        ngaps     = 0;
        last_scan = 0;
    }
}

static const uint8_t plain[][2] = {{0, 1}, {0, 2}, {0, 3}, {0, 4}, {0, 5}, {0, 6}, {0, 7}, {0, 8}, {0, 9}, {0, 10}, {1, 1}, {1, 2}, {1, 3}, {1, 4}, {1, 5}, {1, 6}, {1, 7}, {1, 8}, {1, 9}, {1, 10}, {2, 5}, {2, 6}, {3, 3}, {3, 4}, {3, 5}, {3, 6}, {3, 7}, {3, 8}};
static double        rnd(void) {
    return rand() / (RAND_MAX + 1.0);
}

static void frame_dump(const char *path) {
    FILE *f = fopen(path, "w");
    for (int a = 0; a < 128; a++)
        if (chip[a].fn[0x0A]) {
            fprintf(f, "%02x:", a);
            for (int i = 0; i < 0xB4; i++)
                fprintf(f, " %02x", chip[a].frame[i]);
            fprintf(f, "\n");
        }
    fclose(f);
}

static FILE *logf_;
static void  log_reps(int from) {
    for (int i = from; i < nreps; i++) {
        fprintf(logf_, "ep%d", reps[i].ep);
        for (int j = 0; j < reps[i].len; j++)
            fprintf(logf_, " %02x", reps[i].b[j]);
        fputc('\n', logf_);
    }
}
static int exists(int r, int c) {
    return !((r == 3 && c == 1) || (r == 4 && (c > 2 && c < 10 && c != 7)));
}
static void tap(int r, int c, double d, double g) {
    setk(r, c, 1);
    run_ms(d);
    setk(r, c, 0);
    run_ms(g);
}
typedef struct {
    int r, c, on, ms;
} move_t;
typedef struct {
    const char *name, *want;
    move_t      moves[8];
} chord_t;
static const chord_t chords[] = {
    {"F+V nested", "01:19 ", {{2, 4, 1, 60}, {3, 5, 1, 40}, {3, 5, 0, 30}, {2, 4, 0, 0}}},
    {"F+V, F up first", "01:19 ", {{2, 4, 1, 60}, {3, 5, 1, 30}, {2, 4, 0, 30}, {3, 5, 0, 0}}},
    {"F+C, F up first", "01:06 ", {{2, 4, 1, 60}, {3, 4, 1, 30}, {2, 4, 0, 30}, {3, 4, 0, 0}}},
    {"F+X, F up first", "01:1b ", {{2, 4, 1, 60}, {3, 3, 1, 30}, {2, 4, 0, 30}, {3, 3, 0, 0}}},
    {"F+Z nested", "01:1d ", {{2, 4, 1, 60}, {3, 2, 1, 40}, {3, 2, 0, 30}, {2, 4, 0, 0}}},
    {"fz rolled", "00:09 00:1d ", {{2, 4, 1, 60}, {3, 2, 1, 30}, {2, 4, 0, 30}, {3, 2, 0, 0}}},
    {"F+W", "01:1a ", {{2, 4, 1, 148}, {1, 2, 1, 80}, {1, 2, 0, 40}, {2, 4, 0, 0}}},
    {"F+W, F up first", "01:1a ", {{2, 4, 1, 176}, {1, 2, 1, 60}, {2, 4, 0, 30}, {1, 2, 0, 0}}},
    {"F+W nested", "01:1a ", {{2, 4, 1, 60}, {1, 2, 1, 40}, {1, 2, 0, 30}, {2, 4, 0, 0}}},
    {"fw rolled", "00:09 00:1a ", {{2, 4, 1, 60}, {1, 2, 1, 30}, {2, 4, 0, 30}, {1, 2, 0, 0}}},
    {"lfw", "00:0f 00:09 00:1a ", {{2, 9, 1, 70}, {2, 9, 0, 40}, {2, 4, 1, 60}, {1, 2, 1, 40}, {1, 2, 0, 30}, {2, 4, 0, 0}}},
    {"fr nested", "00:09 00:15 ", {{2, 4, 1, 60}, {1, 4, 1, 40}, {1, 4, 0, 30}, {2, 4, 0, 0}}},
    {"fv right after r", "00:15 00:09 00:19 ", {{1, 4, 1, 60}, {2, 4, 1, 60}, {1, 4, 0, 10}, {3, 5, 1, 30}, {2, 4, 0, 30}, {3, 5, 0, 0}}},
    {"K+F+V", "21:19 ", {{2, 8, 1, 60}, {2, 4, 1, 50}, {3, 5, 1, 40}, {3, 5, 0, 20}, {2, 4, 0, 20}, {2, 8, 0, 0}}},
    {"J+V nested", "10:19 ", {{2, 7, 1, 60}, {3, 5, 1, 40}, {3, 5, 0, 30}, {2, 7, 0, 0}}},
    {"J+V, J up first", "10:19 ", {{2, 7, 1, 60}, {3, 5, 1, 30}, {2, 7, 0, 30}, {3, 5, 0, 0}}},
    {"J+C, J up first", "10:06 ", {{2, 7, 1, 60}, {3, 4, 1, 30}, {2, 7, 0, 30}, {3, 4, 0, 0}}},
    {"ju rolled", "00:0d 00:18 ", {{2, 7, 1, 60}, {1, 7, 1, 30}, {2, 7, 0, 30}, {1, 7, 0, 0}}},
    {"ja rolled", "00:0d 00:04 ", {{2, 7, 1, 60}, {2, 1, 1, 30}, {2, 7, 0, 30}, {2, 1, 0, 0}}},
    {"n, then D+/", "00:11 02:38 ", {{3, 7, 1, 100}, {3, 7, 0, 84}, {2, 3, 1, 168}, {3, 11, 1, 90}, {3, 11, 0, 114}, {2, 3, 0, 0}}},
    {"n, then D+/ sooner", "00:11 02:38 ", {{3, 7, 1, 100}, {3, 7, 0, 40}, {2, 3, 1, 152}, {3, 11, 1, 90}, {3, 11, 0, 102}, {2, 3, 0, 0}}},
    {"n, then D+/ nested", "00:11 02:38 ", {{3, 7, 1, 100}, {3, 7, 0, 40}, {2, 3, 1, 60}, {3, 11, 1, 60}, {3, 11, 0, 20}, {2, 3, 0, 0}}},
    {"r, then K+T", "00:15 20:17 ", {{1, 4, 1, 100}, {1, 4, 0, 40}, {2, 8, 1, 150}, {1, 5, 1, 90}, {1, 5, 0, 60}, {2, 8, 0, 0}}},
    {"edo rolled", "00:08 00:07 00:12 ", {{1, 3, 1, 70}, {2, 3, 1, 30}, {1, 3, 0, 40}, {1, 9, 1, 60}, {2, 3, 0, 40}, {1, 9, 0, 0}}},
    {"ike rolled", "00:0c 00:0e 00:08 ", {{1, 8, 1, 70}, {2, 8, 1, 30}, {1, 8, 0, 40}, {1, 3, 1, 60}, {2, 8, 0, 40}, {1, 3, 0, 0}}},
    {"n, then slow d", "00:11 00:07 ", {{3, 7, 1, 100}, {3, 7, 0, 40}, {2, 3, 1, 160}, {2, 3, 0, 0}}},
    {"left shift tap", "00:29 ", {{3, 0, 1, 60}, {3, 0, 0, 0}}},
    {"left shift + V", "01:19 ", {{3, 0, 1, 60}, {3, 5, 1, 40}, {3, 5, 0, 20}, {3, 0, 0, 0}}},
    {"caps, then w before it is up", "00:2a 00:1a ", {{2, 0, 1, 60}, {1, 2, 1, 20}, {2, 0, 0, 40}, {1, 2, 0, 0}}},
    {"caps tap", "00:2a ", {{2, 0, 1, 60}, {2, 0, 0, 0}}},
    {"caps + W", "08:1a ", {{2, 0, 1, 60}, {1, 2, 1, 40}, {1, 2, 0, 20}, {2, 0, 0, 0}}},
};
static int try_chord(const chord_t *t) {
    char    got[256] = "";
    int     from = nreps, len = 0;
    uint8_t down[6] = {0};
    for (int i = 0; i < 8 && (t->moves[i].r || t->moves[i].c); i++) {
        setk(t->moves[i].r, t->moves[i].c, t->moves[i].on);
        run_ms(t->moves[i].ms);
    }
    run_ms(600);
    for (int i = from; i < nreps; i++) {
        if (reps[i].len != 8) continue;
        for (int j = 2; j < 8; j++)
            if (reps[i].b[j] && !memchr(down, reps[i].b[j], 6) && len < 240) len += sprintf(got + len, "%02x:%02x ", reps[i].b[0], reps[i].b[j]);
        memcpy(down, reps[i].b + 2, 6);
    }
    int bad = strcmp(got, t->want) != 0;
    printf("%s%s: want %s got %s\n", bad ? "FAIL " : "", t->name, t->want, got);
    return bad;
}
static void press_two(int r1, int c1, int gap, int r2, int c2) {
    setk(r1, c1, 1);
    run_ms(gap);
    setk(r2, c2, 1);
    run_ms(40);
    setk(r2, c2, 0);
    run_ms(20);
    setk(r1, c1, 0);
    run_ms(300);
}
static void type_two(int r1, int c1, int r2, int c2) {
    tap(r1, c1, 60, 60);
    tap(r2, c2, 60, 300);
}
static int read_log(const elf_firmware_t *fw) {
    uint32_t clock = 0;
    for (uint32_t i = 0; i < fw->symbolcount; i++)
        if (!strcmp(fw->symbol[i]->symbol, "timer_count")) clock = fw->symbol[i]->addr & 0xffff;
    if (!clock) return 1;
    uint32_t hour = 3600000;
    for (int i = 0, carry = 0; i < 4; i++) {
        int sum              = avr->data[clock + i] + (hour >> 8 * i & 0xff) + carry;
        avr->data[clock + i] = sum;
        carry                = sum >> 8;
    }
    printf("log ");
    for (int chunk = 0; chunk < 28; chunk++) {
        uint8_t           ask[32] = {8, 0, 3, chunk};
        struct avr_io_usb pkt     = {3, 32, ask};
        int               from    = nreps, got = 0;
        avr_ioctl(avr, AVR_IOCTL_USB_WRITE, &pkt);
        run_ms(20);
        for (int i = from; i < nreps; i++)
            if (reps[i].ep == 2 && reps[i].b[3] == chunk) {
                for (int j = 4; j < 32; j++)
                    printf("%02x", reps[i].b[j]);
                got = 1;
            }
        if (!got) {
            printf("\nno answer for chunk %d\n", chunk);
            return 1;
        }
    }
    printf("\n");
    return 0;
}
int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "rig elf scenario [seed] [profile] [frame]\n");
        return 2;
    }
    if (getenv("RISE_US")) rise_us = atof(getenv("RISE_US"));
    const char *sc = argv[2];
    srand(argc > 3 ? atoi(argv[3]) : 1);
    elf_firmware_t fw = {0};
    if (elf_read_firmware(argv[1], &fw)) return 2;
    avr = avr_make_mcu_by_name("atmega32u4");
    avr_init(avr);
    fw.frequency = 16000000;
    avr_load_firmware(avr, &fw);
    avr->frequency = 16000000;
    avr->sleep     = nosleep;
    avr->log       = 1;
    pc_cycles      = calloc(65536, 4);
    pc_hits        = calloc(65536, 4);
    for (int c = 0; c < COLS; c++)
        col_irq[c] = avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ(col_port[c]), col_bit[c]);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('F'), IOPORT_IRQ_DIRECTION_ALL), on_ddr, 0);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('F'), IOPORT_IRQ_REG_PORT), on_port, 0);
    for (int c = 0; c < COLS; c++)
        avr_raise_irq(col_irq[c], 1);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_TWI_GETIRQ(0), TWI_IRQ_OUTPUT), on_twi, 0);
    twi_in = avr_io_getirq(avr, AVR_IOCTL_TWI_GETIRQ(0), TWI_IRQ_INPUT);

    uint64_t boot = 0;
    while (scans < 20 && avr->cycle < 10000 * MS)
        step();
    boot = avr->cycle;
    printf("boot_ms=%.1f scans=%lu\n", boot / (double)MS, scans);
    if (scans < 20) return 3;
    avr_ioctl(avr, AVR_IOCTL_USB_RESET, 0);
    run_ms(5);
    int a = setup(0, 5, 1, 0, 0);
    run_ms(5);
    int b = setup(0, 9, 1, 0, 0);
    run_ms(5);
    usb_up    = 1;
    next_poll = avr->cycle;
    printf("usb addr=%d conf=%d\n", a, b);
    run_ms(1500);
    uint64_t lat[4096];
    int      nlat = 0, miss = 0, wrong = 0;
    uint64_t tb = twi_bytes, t0;
    if (!strcmp(sc, "idle")) {
        window(1);
        t0 = avr->cycle;
        run_ms(3000);
    } else if (!strcmp(sc, "type")) {
        window(1);
        t0 = avr->cycle;
        for (int i = 0; i < 100; i++) {
            int k      = rnd() * 28;
            int before = nreps;
            run_ms(rnd() * 3);
            uint64_t p = avr->cycle;
            setk(plain[k][0], plain[k][1], 1);
            run_ms(45);
            if (nreps > before)
                lat[nlat++] = reps[before].t - p;
            else
                miss++;
            setk(plain[k][0], plain[k][1], 0);
            run_ms(45);
        }
    } else if (!strcmp(sc, "layer")) {
        setk(2, 1, 1);
        run_ms(400);
        window(1);
        t0 = avr->cycle;
        run_ms(2000);
    } else if (!strcmp(sc, "burst")) {
        window(1);
        t0 = avr->cycle;
        for (int i = 0; i < 60; i++) {
            int ks[3];
            for (int j = 0; j < 3; j++) {
                ks[j]           = (int)(rnd() * 9) + j * 9;
                int      before = nreps;
                uint64_t p      = avr->cycle;
                setk(plain[ks[j]][0], plain[ks[j]][1], 1);
                run_ms(18);
                if (nreps > before)
                    lat[nlat++] = reps[before].t - p;
                else
                    miss++;
            }
            for (int j = 0; j < 3; j++) {
                setk(plain[ks[j]][0], plain[ks[j]][1], 0);
                run_ms(8);
            }
        }
    } else if (!strcmp(sc, "keys")) {
        window(1);
        t0    = avr->cycle;
        logf_ = fopen(argv[5], "w");
        int f = nreps;
        for (int r = 0; r < ROWS; r++)
            for (int c = 0; c < COLS; c++)
                if (exists(r, c) && !(r == 4 && c == 0) && !(r == 3 && c == 13)) {
                    fprintf(logf_, "tap %d,%d\n", r, c);
                    f = nreps;
                    tap(r, c, 60, 400);
                    log_reps(f);
                    fprintf(logf_, "hold\n");
                    f = nreps;
                    tap(r, c, 420, 400);
                    log_reps(f);
                }
        for (int i = 0; i < 150; i++) {
            int k[4][2];
            int n = 2 + rnd() * 3;
            for (int j = 0; j < n; j++) {
                do {
                    k[j][0] = rnd() * ROWS;
                    k[j][1] = rnd() * COLS;
                } while (!exists(k[j][0], k[j][1]) || (k[j][0] == 4 && k[j][1] == 0) || (k[j][0] == 3 && k[j][1] >= 12) || (k[j][0] == 3 && k[j][1] == 0));
            }
            fprintf(logf_, "chord");
            for (int j = 0; j < n; j++)
                fprintf(logf_, " %d,%d", k[j][0], k[j][1]);
            fputc('\n', logf_);
            f = nreps;
            for (int j = 0; j < n; j++) {
                setk(k[j][0], k[j][1], 1);
                run_ms(260);
            }
            for (int j = 0; j < n; j++) {
                setk(k[j][0], k[j][1], 0);
                run_ms(60);
            }
            run_ms(400);
            log_reps(f);
        }
        fclose(logf_);
        argc = 5;
    } else if (!strcmp(sc, "chords")) {
        window(1);
        t0 = avr->cycle;
        for (size_t i = 0; i < sizeof(chords) / sizeof(*chords); i++)
            wrong += try_chord(&chords[i]);
    } else if (!strcmp(sc, "misfires")) {
        window(1);
        t0 = avr->cycle;
        press_two(2, 2, 60, 1, 3);
        tap(2, 0, 50, 100);
        tap(2, 0, 50, 300);
        press_two(2, 2, 260, 1, 3);
        run_ms(500);
        press_two(2, 3, 220, 1, 9);
        tap(2, 0, 50, 300);
        type_two(2, 3, 1, 9);
        run_ms(500);
        type_two(2, 0, 1, 2);
        tap(1, 13, 50, 300);
        press_two(2, 0, 260, 1, 2);
        run_ms(500);
        press_two(2, 4, 60, 3, 5);
        press_two(2, 4, 60, 3, 2);
        type_two(2, 4, 3, 5);
        run_ms(500);
        type_two(2, 2, 1, 3);
        tap(1, 13, 50, 300);
        tap(1, 5, 50, 300);
        type_two(2, 1, 2, 2);
        tap(1, 4, 50, 500);
        wrong = read_log(&fw);
    } else if (!strcmp(sc, "caps")) {
        window(1);
        t0 = avr->cycle;
        for (int i = 0; i < 6; i++)
            tap(1, 1 + i, 40, 40);
        tap(3, 13, 50, 2500);
    } else if (!strcmp(sc, "suspend")) {
        window(1);
        t0 = avr->cycle;
        for (int trial = 0; trial < 40; trial++) {
            sleeps = 0;
            for (int i = 0; i < 4; i++)
                tap(plain[i * 5 + trial % 5][0], plain[i * 5 + trial % 5][1], 30, 20);
            run_ms(rnd() * 20);
            usb_event(0);
            run_ms(150);
            printf("%s", sleeps ? "" : "NOSLEEP ");
            usb_event(4);
            run_ms(60);
            int      before = nreps;
            uint64_t p      = avr->cycle;
            setk(1, 3, 1);
            run_ms(60);
            if (nreps > before)
                lat[nlat++] = reps[before].t - p;
            else
                miss++;
            setk(1, 3, 0);
            run_ms(60);
            uint64_t b0 = twi_bytes;
            run_ms(100);
            if (twi_bytes == b0) printf("LIGHTS_DEAD ");
        }
        printf("lit_registers_at_sleep=%d sleep_during_transfer=%d\n", lit_at_sleep, sleep_bad);
    } else if (!strcmp(sc, "nack") || !strcmp(sc, "freeze")) {
        window(1);
        t0        = avr->cycle;
        int *flag = sc[0] == 'n' ? &nack : &frozen;
        for (int i = 0; i < 60; i++) {
            if (i % 20 == 7) *flag = 1;
            if (i % 20 == 12) *flag = 0;
            int k = rnd() * 28, before = nreps;
            run_ms(rnd() * 3);
            uint64_t p = avr->cycle;
            setk(plain[k][0], plain[k][1], 1);
            run_ms(45);
            if (nreps > before)
                lat[nlat++] = reps[before].t - p;
            else
                miss++;
            setk(plain[k][0], plain[k][1], 0);
            run_ms(45);
        }
        tap(3, 13, 50, 2500);
    } else if (!strcmp(sc, "creeps") || !strcmp(sc, "conway")) {
        for (int n = 0; n < (sc[1] == 'r' ? 1 : 2); n++) {
            setk(2, 1, 1);
            run_ms(300);
            tap(3, 3, 50, 50);
            setk(2, 1, 0);
            run_ms(300);
        }
        window(1);
        t0 = avr->cycle;
        for (int i = 0; i < 120; i++) {
            int k = rnd() * 28, before = nreps;
            run_ms(rnd() * 3);
            uint64_t p = avr->cycle;
            setk(plain[k][0], plain[k][1], 1);
            run_ms(45);
            if (nreps > before)
                lat[nlat++] = reps[before].t - p;
            else
                miss++;
            setk(plain[k][0], plain[k][1], 0);
            run_ms(45);
        }
    } else
        return 2;
    double secs = (avr->cycle - t0) / 16e6;
    window(0);
    stats("scan", gaps, ngaps);
    stats("latency", lat, nlat);
    printf("missed=%d reports=%d scans_per_s=%.0f twi_bytes_per_s=%.0f\n", miss, nreps, ngaps / secs, (twi_bytes - tb) / secs);
    printf("min_sp=0x%04x at pc=0x%x stack_used=%d\n", min_sp, min_sp_pc, 0xaff - min_sp);
    if (argc > 4 && argv[4][0] != '-') {
        FILE *f = fopen(argv[4], "w");
        for (int i = 0; i < 65536; i++)
            if (pc_hits[i]) fprintf(f, "%x %u %u\n", i * 2, pc_cycles[i], pc_hits[i]);
        fclose(f);
    }
    if (argc > 5) frame_dump(argv[5]);
    int slow = nlat && lat[nlat - 1] > 9 * MS, stall = strcmp(sc, "suspend") && strcmp(sc, "chords") && ngaps && gaps[ngaps - 1] > 3 * MS;
    if (miss) printf("FAIL missed key presses\n");
    if (slow) printf("FAIL a key press took over 9 ms\n");
    if (stall) printf("FAIL keys went unread for over 3 ms\n");
    if (lit_at_sleep || sleep_bad) printf("FAIL lights still on or sending at sleep\n");
    return wrong || miss || slow || stall || lit_at_sleep || sleep_bad;
}

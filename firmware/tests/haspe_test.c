/* Drive the production event queue, control task, scan matrix and USB MIDI packet queue. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ctl.h"
#include "bank.h"
#include "scan.h"
#include "blemidi.h"
#include "smclog.h"
#include "smclog_host.h"

static struct core_config cfg;
static struct evq events;
static struct midiq midi;
static struct ctl ctl;
static struct scan panel;
static Haspe *const t = &ctl.haspe;
static uint32_t now;
static unsigned checks;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        checks++;                                                                                  \
        if (!(x)) {                                                                                \
            fprintf(stderr, "FAIL line %d at %u: %s\n", __LINE__, now, #x);                        \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
uint32_t input_port_lock(void)
{
    return 0;
}
void input_port_unlock(uint32_t state)
{
    (void)state;
}
static uint32_t clock_now(void)
{
    return now;
}
static void led(void *ctx, unsigned i, bool on)
{
    (void)ctx;
    scan_led(&panel, i, on);
}
static const struct ctl_ops ops = {.led = led};
static void run(uint32_t us)
{
    now = us;
    ctl_run(&ctl, us);
    haspe_dim(&panel,t);
}
/* Fixed neutral score for timing, pitch and legacy bank tests. The musical
 * factory scores have their own complete output and boot checks below. */
static void neutral(void)
{
    static const uint8_t pitch[]={1,8,11,4,3,1,6,3}, pulses[]={3,1,2,2,1,3,2,2};
    t->p=(TPattern){.seed=185,.bpm=135,.octave=4,.division=3};
    for (unsigned j=0;j<8;j++)
        t->p.steps[j]=(TStep){pitch[j],pulses[j],j==2 || j==5 ? T_HOLD : T_REPEAT,0,1,0,0,0,100,{0}};
    t->rng=t->p.seed;
    t->dice=t->p.seed^0x48535032u;
}
static void init(void)
{
    now = 0;
    smclog_host_set_clock(clock_now);
    smclog_reset();
    core_config_factory(&cfg);
    evq_init(&events);
    midiq_init(&midi);
    scan_init(&panel, &scan_default_params, NULL, NULL);
    scan_led_light(&panel,10,1);
    ctl_init(&ctl, &cfg, &events, &midi, &ops);
    neutral();
    run(0);
}
static void input(unsigned type, unsigned i, int value)
{
    struct core_event ev = {.t_us = now, .type = type, .index = i, .value = value};
    CHECK(evq_push(&events, &ev));
    run(now);
}
static void press(unsigned i)
{
    input(CORE_EV_BUTTON, i, 1);
}
static void release(unsigned i)
{
    input(CORE_EV_BUTTON, i, 0);
}
static void tap(unsigned i)
{
    press(i);
    release(i);
}
static void turn(unsigned i, int n)
{
    input(CORE_EV_ENCODER, i, n);
}
/* Keep the existing note and lamp fixtures independent of real-time bytes. */
static const uint8_t *note_peek(void)
{
    const uint8_t *p;
    while ((p=midiq_peek(&midi)) && p[0]==15) {
        CHECK(p[1]==0xf8 || p[1]==0xfa || p[1]==0xfb || p[1]==0xfc);
        midiq_pop(&midi);
    }
    return p;
}
static unsigned note_depth(void)
{
    note_peek();
    unsigned n=0;
    for (unsigned i=0; i<midiq_depth(&midi); ++i)
        n += midi.pkt[(midi.tail+i) % MIDIQ_SIZE][0] != 15;
    return n;
}
static void packet(unsigned cmd, unsigned note, unsigned vel)
{
    const uint8_t *q = note_peek();
    CHECK(q && q[0] == (cmd >> 4) && q[1] == cmd && q[2] == note && q[3] == vel);
    midiq_pop(&midi);
}
static bool lit(unsigned xy)
{
    return (panel.led_rows[xy & 15] & (1u << (xy >> 4))) != 0;
}
static void playhead(int stage)
{
    const unsigned xy[8] = {0x61, 0x62, 0x60, 0x70, 0x33, 0x63, 0x43, 0x53};
    unsigned phase = ((now / 2000u) * 5u) & 7u;
    for (int i = 0; i < 8; i++) {
        unsigned level = t->light[CORE_LED_ENC(i)];
        CHECK((level > 0) == (i == stage));
        CHECK(lit(xy[i]) == (level > phase));
    }
}
static void walk(void)
{
    init();
    playhead(-1);
    CHECK(!haspe_awake(t));
    t->p.bpm = 120;
    for (int i = 0; i < 8; i++) {
        TStep *s = &t->p.steps[i];
        s->mode = T_REPEAT;
        s->note = (uint8_t)(i + 1);
        s->pulses = 1;
    }
    t->p.steps[1].mute = 1;
    t->p.steps[3].mute = 1;
    tap(CORE_BTN_PLAY);
    for (int i = 0; i < 8; i++) {
        run(i * 125000u);
        playhead(i);
        for (int j = 0; j < 8; j++)
            CHECK(!lit(scan_led_pos[4 * j + 3]));
        if (i != 1 && i != 3)
            packet(0x90, 60 + i, 100);
        run(i * 125000u + 50000);
        playhead(i);
        if (i != 1 && i != 3)
            packet(0x80, 60 + i, 0);
        CHECK(!note_depth());
    }
    run(1000000);
    packet(0x90, 60, 100);
    playhead(0);
    tap(CORE_BTN_STOP);
    packet(0x80, 60, 0);
    playhead(-1);
    run(1500000);
    CHECK(!t->sounding && !haspe_awake(t) && !note_depth());
}
static void gestures(void)
{
    init();
    t->p.steps[4].mute=1; /* Jump to a mute, then skip the next strip. */
    t->p.bpm = 120;
    tap(CORE_BTN_PLAY);
    playhead(0);
    packet(0x90, 60, 100);
    press(3);
    turn(6, 1);
    CHECK(t->p.steps[6].oct == 6 && t->p.steps[0].oct == 0);
    playhead(0);
    CHECK(lit(scan_led_pos[3]));
    release(3);
    press(2);
    turn(4, 7);
    release(2);
    CHECK(t->p.steps[4].ratchet == 8 && t->p.steps[0].ratchet == 1);
    press(5);
    turn(7, 1);
    release(5);
    CHECK(t->p.steps[7].div == 19);
    CHECK(!t->p.steps[1].mute);
    tap(19);
    CHECK(t->jump == 4);
    playhead(0);
    run(50000);
    packet(0x80, 60, 0);
    run(125000);
    playhead(4);
    CHECK(!note_depth());
    turn(5, -8);
    CHECK(t->p.steps[5].pulses == 0);
    run(250000);
    playhead(6);
    packet(0x90, 77, 100);
    tap(CORE_BTN_STOP);
    packet(0x80, 77, 0);
    playhead(-1);
    press(7);
    tap(CORE_BTN_REC);
    release(7);
    CHECK(t->clip_ok && !t->running);
    press(27);
    tap(CORE_BTN_PLAY);
    release(27);
    CHECK(!t->running && !memcmp(&t->p.steps[6], &t->p.steps[1], sizeof(TStep)));
    CHECK(!note_depth());
}
/* Emulate two cascaded latch cycles, with active-low switches and LED row bits.
   The playhead is checked at the shift-register pins as well as in RAM. */
static uint32_t latched, shifted;
static uint8_t closed[16];
static unsigned scan_for(unsigned passes)
{
    unsigned seen = 0;
    const uint8_t xy[8] = {0x61, 0x62, 0x60, 0x70, 0x33, 0x63, 0x43, 0x53};
    for (unsigned j = 0; j < passes; j++) {
        for (unsigned k = 0; k < 16; k++) {
            now += SCAN_STEP_US;
            unsigned mask = (~latched) >> 16;
            unsigned col = mask ? ((__builtin_ctz(mask) + 9) & 15) : 0;
            unsigned rows = 15 & ~closed[col];
            latched = shifted;
            shifted = scan_step(&panel, now, rows);
            scan_pass(&panel, now);
            if (panel.led_drive >= 0) {
                for (unsigned i = 0; i < 8; i++) {
                    if ((xy[i] & 15) == panel.led_drive && ((~latched) >> (xy[i] >> 4) & 1))
                        seen |= 1u << i;
                }
            }
        }
        run(now);
    }
    return seen;
}
static void pins(void)
{
    init();
    scan_init(&panel, &scan_default_params, evq_sink, &events);
    t->p.bpm = 120;
    for (unsigned i = 0; i < 8; i++)
        t->p.steps[i].pulses = 1;
    CHECK(scan_for(20) == 0);
    closed[5] = 8; /* play */
    scan_for(20);
    CHECK(t->running);
    closed[5] = 0;
    for (int i = 0; i < 8; i++) {
        CHECK(scan_for(50) == (1u << i));
        midiq_drop_all(&midi);
        if (i < 7) {
            run(t->next);
            scan_for(6);
        }
    }
    closed[6] = 8;
    scan_for(20);
    closed[6] = 0;
    scan_for(20);
    CHECK(!t->running && scan_for(20) == 0);
    closed[4] = 8;
    scan_for(20); /* square one */
    closed[0] = 1;
    scan_for(4);
    closed[15] = 1;
    scan_for(4); /* encoder eight, +1 */
    CHECK(t->p.steps[7].oct == 6 && t->p.steps[7].pulses == 1);
    closed[4] = 0;
    scan_for(20);
    scan_fader(&panel, now, 2, 0);
    run(now);
    CHECK(t->p.steps[2].note == 11);
    for (unsigned j = 0; j < 100; j++) {
        now += 1600;
        scan_fader(&panel, now, 2, 1023);
        run(now);
    }
    CHECK(t->p.steps[2].note == 13 && t->light[CORE_BTN_RIGHT] == 8);
}
/* Exercise the SMC switch matrix through debounce and release. Both
   coordinates below are in the physical order of the white button row. */
static void white_switch(unsigned index, bool down)
{
    const uint8_t xy[8] = {0x03, 0x52, 0x62, 0x72, 0x02, 0x11, 0x21, 0xd1};
    midiq_drop_all(&midi); /* emulate the USB consumer during playback */
    closed[xy[index] >> 4] = down << (xy[index] & 15);
    scan_for(20);
    CHECK(t->down[CORE_BTN_REW+index] == down);
}
static void white_indicator(unsigned selected)
{
    const uint8_t xy[8] = {0xb1, 0xc1, 0xd1, 0xa2, 0xb2, 0xc2, 0x93, 0xa3};
    for (unsigned k = 0; k < 8; ++k) {
        CHECK(t->light[CORE_BTN_REW+k] == (k == selected ? 8 : 0));
        CHECK(lit(xy[k]) == (k == selected));
    }
}
static void white_buttons(void)
{
    const uint8_t choices[2][6] = {
        {T_WALK,T_RANDOM,T_SHUFFLE,T_PENDULUM,T_REVERSE,T_FORWARD},
        {T_REVERSE,T_PENDULUM,T_SHUFFLE,T_RANDOM,T_WALK,T_FORWARD}
    };
    for (unsigned playing = 0; playing < 2; ++playing) {
        init();
        memset(closed, 0, sizeof closed);
        scan_init(&panel, &scan_default_params, evq_sink, &events);
        scan_for(20);
        if (playing) tap(CORE_BTN_PLAY);
        for (unsigned side = 0; side < 2; ++side) {
            for (unsigned j = 0; j < 6; ++j) {
                unsigned expected = choices[side][j];
                for (int down = 1; down >= 0; --down) {
                    white_switch(side, down);
                    CHECK(t->running == playing);
                    CHECK(t->p.direction == expected && t->preview == T_DIR);
                    white_indicator(expected);
                }
            }
        }
        run(now + 1800000u);
        white_indicator(8);
        for (unsigned i = 0; i < 8; ++i) t->p.steps[i].note = i+1;
        tap(8);
        for (unsigned side = 0; side < 2; ++side) {
            white_switch(side, true);
            white_switch(side, false);
            white_indicator(side ? T_FORWARD : T_WALK);
            TPattern before = t->p;
            for (unsigned j = 1; j <= 8; ++j) {
                white_switch(2+side, true);
                white_indicator(2+side);
                white_switch(2+side, false);
                white_indicator(8);
                for (unsigned k = 0; k < 8; ++k) {
                    TStep expected = before.steps[k];
                    expected.note = 1 + ((k + (side ? 8-j : j)) % 8);
                    CHECK(!memcmp(&t->p.steps[k], &expected, sizeof expected));
                }
                CHECK(t->p.direction == before.direction && t->running == playing);
            }
        }
        for (unsigned i = 4; i < 8; ++i) {
            white_switch(i, true);
            if (i < 6) {
                white_indicator(i);
                CHECK(t->p.octave == (i == 4 ? 5 : 4));
            } else {
                CHECK(haspe_expression(t) == (i == 6 ? T_GATE : T_VELOCITY));
                input(CORE_EV_FADER, 2, 0);
                input(CORE_EV_FADER, 2, CORE_FADER_MAX);
                CHECK(t->p.steps[2].gate == (i == 6 ? 100 : 80) && t->p.steps[2].velocity == (i == 6 ? 100 : 127));
            }
            white_switch(i, false);
            white_indicator(8);
            CHECK(!haspe_expression(t));
            press(CORE_BTN_REC);
            white_switch(i, true);
            if (i < 6) {
                CHECK(t->p.bpm == (i == 4 ? 136 : 135));
                white_indicator(i);
            } else {
                CHECK(t->preset == (i == 6 ? 3 : 0));
                white_indicator(t->preset);
            }
            white_switch(i, false);
            release(CORE_BTN_REC);
            CHECK(t->p.octave == (9 - i) && t->running == playing);
            white_indicator(i < 6 ? 8 : t->preset);
        }
        CHECK(!ctl.stats.midi_held);
    }
}
/* A resting fader can pass the ADC hysteresis without picking up a gate
 * or velocity. Feed real filtered samples while a physical arrow is down. */
static void division_scan(unsigned side, bool playing, int excursion)
{
    init();
    memset(closed,0,sizeof closed);
    evq_set_merge(&events,true);
    scan_init(&panel,&scan_default_params,evq_sink,&events);
    if (playing) tap(CORE_BTN_PLAY);
    const unsigned key=CORE_BTN_LEFT+side;
    unsigned reports=0;
    for (unsigned pass=0; pass<480; ++pass) {
        if (pass==80) closed[side ? 13 : 2]=2;
        if (pass==380) closed[side ? 13 : 2]=0;
        midiq_drop_all(&midi);
        if (pass%4==0) {
            for (unsigned i=0; i<8; ++i) {
                int raw=502+i*7;
                if (i==5 && pass>=120 && pass<240) raw+=excursion;
                scan_fader(&panel,now,i,raw);
            }
        }
        scan_for(1);
        if (pass==119) reports=panel.stats.faders;
        if (pass==300) {
            CHECK(t->down[key] && panel.stats.faders>reports);
            CHECK(t->p.division==3);
        }
    }
    CHECK(panel.stats.buttons==2 && !panel.stats.refused && !ctl.stats.midi_held);
    CHECK(!t->down[key] && t->running==playing);
    if (abs(excursion)<20) {
        CHECK(t->p.division==(side ? 4 : 2));
        CHECK(!t->expression_moved);
        white_indicator(t->p.division);
    } else {
        CHECK(t->p.division==3 && (t->expression_moved & (1u<<5)));
        white_indicator(8);
    }
}

static void division_taps(void)
{
    /* A tap changes the inherited rate on release. A hold, another key,
       an actual expression edit or an encoder turn consumes the tap. */
    for (unsigned side=0; side<2; ++side) {
        unsigned key=CORE_BTN_LEFT+side;
        for (unsigned playing=0; playing<2; ++playing)
            for (int sign=-1; sign<=1; sign+=2) {
                division_scan(side,playing,sign*6);
                division_scan(side,playing,sign*18);
                division_scan(side,playing,sign*24);
            }
        for (unsigned d=0; d<8; ++d) {
            init();
            t->p.division=d;
            for (unsigned i=0; i<8; ++i)
                t->p.steps[i].div = i & 1 ? (4*d+i) : 0;
            TPattern expected=t->p;
            press(key);
            run(now+349999);
            CHECK(!memcmp(&t->p,&expected,sizeof expected));
            release(key);
            expected.division = side ? (d==7 ? 7 : d+1) : (d ? d-1 : 0);
            CHECK(!memcmp(&t->p,&expected,sizeof expected));
            white_indicator(expected.division);
            PanelMailbox m={.requested=1};
            panel_capture(&m,t,now);
            CHECK(m.frame[12]==expected.division && !m.frame[97] && !m.frame[98] && m.frame[99]==10);
            for (unsigned i=0; i<8; ++i) {
                CHECK(m.frame[21+9*i]==expected.steps[i].div);
                CHECK(m.frame[143+i]==(i==expected.division ? 8 : 0));
            }
            run(now+1799999);
            white_indicator(expected.division);
            run(now+1);
            white_indicator(8);
        }
        init();
        scan_init(&panel, &scan_default_params, evq_sink, &events);
        scan_for(20);
        white_switch(6+side,true);
        CHECK(t->p.division==3);
        white_switch(6+side,false);
        CHECK(t->p.division==(side ? 4 : 2));
        white_indicator(t->p.division);
        init();
        press(key);run(now+350000);release(key);
        CHECK(t->p.division==3);
        press(key);run(now+1000000);release(key);
        CHECK(t->p.division==3);
        press(key);turn(3,1);release(key);
        CHECK(t->p.division==3);
        for (unsigned i=0; i<8; ++i) {
            for (int sign=-1; sign<=1; sign+=2) {
                init();
                input(CORE_EV_FADER,i,8000);
                press(key);
                input(CORE_EV_FADER,i,8000+80*sign);
                input(CORE_EV_FADER,i,8000+319*sign);
                release(key);
                CHECK(t->p.division==(side ? 4 : 2) && !t->expression_moved);
                t->p.division=3;
                press(key);
                input(CORE_EV_FADER,i,8000+320*sign);
                release(key);
                CHECK(t->p.division==3 && (t->expression_moved & (1u<<i)));
                press(key);input(CORE_EV_FADER,i,0);release(key);
                CHECK(t->p.division==3);
                press(key);input(CORE_EV_FADER,i,CORE_FADER_MAX);release(key);
                CHECK(t->p.division==3);
            }
        }
        for (unsigned k=0; k<CORE_BUTTONS; ++k) if (k!=key)
            for (unsigned order=0; order<4; ++order) {
                init();
                press(order&1 ? k : key);
                press(order&1 ? key : k);
                release(order&2 ? k : key);
                release(order&2 ? key : k);
                CHECK(t->p.division==(k==CORE_BTN_REC && (order&1) ? (side ? 0 : 4) : 3));
            }
        init();
        tap(CORE_BTN_SHIFT);tap(key);tap(key);tap(CORE_BTN_SHIFT);
        CHECK(t->p.division==3);
        press(CORE_BTN_SHIFT);tap(CORE_BTN_PLAY);release(CORE_BTN_SHIFT);
        tap(key);CHECK(t->p.division==3);
    }
    /* The playing pulse keeps its deadline. The next receives the new
       rate unless it has an explicit override. */
    init();
    t->p.bpm=120;
    t->p.steps[0].pulses=2;
    t->p.steps[1].div=2;
    tap(CORE_BTN_PLAY);
    run(now+24000);
    tap(CORE_BTN_LEFT);
    CHECK(t->next==125000 && t->p.division==2);
    run(t->next);
    CHECK(t->active==0 && t->length==166666);
    run(t->next);
    CHECK(t->active==1 && t->length==250000);
}
static void octave_release(void)
{
    for (unsigned k = CORE_BTN_UP; k <= CORE_BTN_DOWN; k++) {
        for (unsigned modifier = 0; modifier < 2; modifier++) {
            unsigned shift = modifier == 1 ? CORE_BTN_REC : CORE_BTN_SHIFT;
            for (unsigned order = 0; order < 2; order++) {
                init();
                turn(0, 5); /* The pulse bar currently covers both octave LEDs. */
                CHECK(t->light[k] == 8);
                if (modifier)
                    press(shift);
                press(k);
                CHECK(t->light[k] == 8);
                run(now + 6000);
                if (modifier && order)
                    release(shift);
                release(k);
                CHECK(!t->down[k] && !t->light[k] && !lit(scan_led_pos[k]));
                if (modifier && !order)
                    release(shift);
                int delta = k == CORE_BTN_UP ? 1 : -1;
                CHECK(t->p.octave == (modifier ? 4 : 4 + delta));
                CHECK(t->p.bpm == (modifier ? 135 + delta : 135));
                CHECK(!t->running);
                turn(0, -1);
                CHECK(t->light[k] == 8);
            }
        }
    }
    init();
    press(CORE_BTN_UP);
    press(CORE_BTN_DOWN);
    release(CORE_BTN_UP);
    CHECK(!t->light[CORE_BTN_UP] && t->light[CORE_BTN_DOWN]);
    release(CORE_BTN_DOWN);
    CHECK(!t->light[CORE_BTN_DOWN] && t->p.octave == 4);
}

static void strip_controls(void)
{
    for (unsigned src=0;src<8;++src) for (unsigned dest=0;dest<8;++dest) {
        init();
        TPattern before=t->p;
        TStep *s=&before.steps[dest];
        for (unsigned row=0;row<4;++row) {
            unsigned key=src*4+row;
            press(key);
            run(now+500000);
            CHECK(!memcmp(&before,&t->p,sizeof before));
            turn(dest,row==0?-25:1);
            release(key);
            if(row==0) s->mod[L_NOTE]=25;
            if(row==1) s->div=19;
            if(row==2) {s->mode=T_REPEAT;s->ratchet=2;}
            if(row==3) s->oct=6;
            CHECK(!memcmp(&before,&t->p,sizeof before));
            CHECK(!t->sounding && !t->running && !note_depth());
        }
    }
}
static void parked_faders(void)
{
    /* At the 10/11 boundary one USB snapshot jumped to 11 and back.
     * Repeat on both sides of every semitone boundary. */
    for (int edge = 0; edge < 12; edge++)
        for (int sign = -1; sign <= 1; sign += 2) {
            init();
            const int middle = (2 * edge + 1) * CORE_FADER_MAX / 24;
            for (int i = 0; i < 8; i++)
                input(CORE_EV_FADER, i, middle + sign * 10);
            TPattern preset = t->p;
            for (int mode = 0; mode <= 2; mode++) {
                if (mode)
                    press(CORE_BTN_LEFT + mode - 1);
                for (int j = 0; j < 32; j++) {
                    run(now + 31000);
                    for (int i = 0; i < 8; i++)
                        input(CORE_EV_FADER, i, middle + sign * (j % 2 ? -128 : 128));
                    CHECK(!memcmp(&preset, &t->p, sizeof preset));
                    CHECK(t->preview == 255);
                }
                if (mode)
                    release(CORE_BTN_LEFT + mode - 1);
            }
            for (int i = 0; i < 8; i++) {
                input(CORE_EV_FADER, i, middle - sign * 480);
                CHECK(t->p.steps[i].note == 1 + edge + (sign < 0));
                input(CORE_EV_FADER, i, middle + sign * 480);
                CHECK(t->p.steps[i].note == 1 + edge + (sign > 0));
            }
        }
}

static void check_meter(unsigned value, unsigned max)
{
    unsigned sum = 0;
    for (unsigned j = 0; j < 8; ++j) {
        unsigned x = t->light[CORE_BTN_REW+j];
        CHECK(x <= 8 && (!x || sum == 8*j));
        sum += x;
    }
    CHECK(sum == (64*value + max/2)/max);
}
static void expression_faders(void)
{
    for (unsigned i = 0; i < 8; ++i) {
        init();
        const unsigned note = t->p.steps[i].note;
        input(CORE_EV_FADER, i, 0);
        press(CORE_BTN_LEFT);
        unsigned initial = t->p.steps[i].pulses;
        turn(i, 1);
        CHECK(t->p.steps[i].pulses == initial + 1 && !t->p.steps[i].gate);
        input(CORE_EV_FADER, i, CORE_FADER_MAX);
        for (int g = 0; g <= 100; g++) {
            input(CORE_EV_FADER, i, g * CORE_FADER_MAX / 100);
            CHECK(t->p.steps[i].gate == g && t->p.steps[i].note == note);
            check_meter(g, 100);
        }
        release(CORE_BTN_LEFT);
        input(CORE_EV_FADER, i, 0);
        CHECK(t->p.steps[i].note == note && t->p.steps[i].gate == 100);
        press(CORE_BTN_RIGHT);
        input(CORE_EV_FADER, i, CORE_FADER_MAX);
        for (int v = 1; v <= 127; v++) {
            input(CORE_EV_FADER, i, (v - 1) * CORE_FADER_MAX / 126);
            CHECK(t->p.steps[i].velocity == v && t->p.steps[i].note == note);
            check_meter(v-1, 126);
        }
        release(CORE_BTN_RIGHT);
        run(now + 30000);
        input(CORE_EV_FADER, i, CORE_FADER_MAX / 2);
        CHECK(t->p.steps[i].note == note && t->p.steps[i].velocity == 127);
        run(now + 150000);
        input(CORE_EV_FADER, i, CORE_FADER_MAX);
        CHECK(t->p.steps[i].note == 13);
    }
}

static void indicators(void)
{
    init();
    const unsigned a = CORE_BTN_REW;
    input(CORE_EV_FADER, 1, CORE_FADER_MAX);
    unsigned key[14] = {0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6, 7, 8};
    for (unsigned n = 1; n <= 13; n++) {
        input(CORE_EV_FADER, 1, (n - 1) * CORE_FADER_MAX / 12);
        CHECK(t->p.steps[1].note == n);
        unsigned flashes = 0;
        for (int j = 0; j < 8; j++) {
            run(now + 2000);
            for (unsigned k = 0; k < 8; k++) {
                bool on = lit(scan_led_pos[a + k]);
                if (on) {
                    CHECK(k + 1 == key[n]);
                    flashes++;
                }
            }
        }
        CHECK(flashes == (key[n] == key[n - 1] ? 0u : 8u));
        unsigned xy=scan_led_pos[a+key[n]-1];
        CHECK(!!(panel.led_glow[xy&15]&(1u<<(xy>>4)))==(key[n]==key[n-1]));
    }
    input(CORE_EV_FADER, 1, 0);
    CHECK(t->p.steps[1].note == 1 && t->light[a] == 8);
    turn(1, 4);
    for (unsigned j = 0; j < 8; j++)
        CHECK(t->light[a + j] == (j < 5 ? 8 : 0));
    press(3);
    CHECK(t->light[a + 4] == 8);
    release(3);
    press(1);
    CHECK(t->light[a + 3] == 8);
    turn(5, -12);
    CHECK(t->light[a] == 8);
    release(1);
    press(a + 6);
    input(CORE_EV_FADER, 5, 0);
    input(CORE_EV_FADER, 5, 40 * CORE_FADER_MAX / 100);
    release(a + 6);
    CHECK(t->p.steps[5].gate == 40);
    press(a + 7);
    input(CORE_EV_FADER, 4, 0);
    input(CORE_EV_FADER, 4, 54 * CORE_FADER_MAX / 126);
    release(a + 7);
    CHECK(t->p.steps[4].velocity == 55);
    press(CORE_BTN_REC);
    tap(a + 4);
    tap(a + 7);
    release(CORE_BTN_REC);
    CHECK(t->p.bpm == 135 && t->preset == 1);
    press(CORE_BTN_REC);
    tap(a + 5);
    tap(a + 6);
    release(CORE_BTN_REC);
    CHECK(t->p.bpm == 135 && t->preset == 0 && !t->running);
    for (int j = 0; j < 8; j++)
        tap(a + 5);
    CHECK(t->p.octave == 0);
    for (int j = 0; j < 8; j++)
        tap(a + 4);
    CHECK(t->p.octave == 7);
    run(now + 1900000);
    CHECK(!haspe_awake(t));
}
static void loops(void)
{
    init();
    press(34);
    tap(5);
    release(34);
    CHECK(t->anchor == 1 && t->light[5] == 8 && t->light[34] == 8);
    run(250000);
    CHECK(t->light[5] == 0 && t->light[34] == 0);
    tap(17);
    CHECK(t->p.loop == T_SKIP && t->p.first == 1 && t->p.last == 4);
    for (int i = 0; i < 8; i++)
        t->p.steps[i].pulses = 1;
    tap(32);
    for (int i = 0; i < 12; i++) {
        playhead(1 + i % 4);
        midiq_drop_all(&midi);
        run(t->next);
    }
    tap(33);
    press(34);
    tap(24);
    release(34);
    tap(4);
    CHECK(t->p.loop == T_MUTE && t->p.first == 6 && t->p.last == 1);
    tap(32);
    for (int i = 0; i < 8; i++) {
        playhead(i);
        CHECK((t->sounding != 0) == (i < 2 || i >= 6));
        midiq_drop_all(&midi);
        run(t->next);
    }
    tap(33);
    press(34);
    tap(0);
    release(34);
    tap(28);
    CHECK(t->p.loop == T_FULL);
    for (int i = 0; i < 8; i++)
        turn(i, -8);
    tap(32);
    playhead(-1);
    run(t->next);
    playhead(-1);
    turn(2, 3);
    midiq_drop_all(&midi);
    run(t->next);
    playhead(2);
    tap(33);
    playhead(-1);
}
/* Simulate 400 us control rounds through the fastest possible 8x ratchet. */
static void fastest(void)
{
    init();
    t->p.bpm = 300;
    t->p.division = 7;
    for (unsigned i = 0; i < 8; i++) {
        TStep *s = &t->p.steps[i];
        s->mode = T_REPEAT;
        s->pulses = 1;
        s->ratchet = 8;
        s->note = (uint8_t)(i + 1);
    }
    run(0x70000000u);
    run(0xe0000000u);
    uint32_t base = 0xfff00000u;
    run(base);
    tap(32);
    unsigned on = 0, off = 0;
    for (uint32_t dt = 0; dt < 5000000; dt += SCAN_PASS_US) {
        run(base + dt);
        playhead((dt / 12500) % 8);
        bool hit = false;
        while (note_depth()) {
            if (note_peek()[1] == 0x90) {
                CHECK(on == off);
                hit = true;
                uint32_t target = 12500 * on / 8;
                CHECK(dt >= target && dt - target < SCAN_PASS_US);
                packet(0x90, 60 + (on / 8) % 8, 100);
                on++;
            } else {
                CHECK(on == off + 1);
                packet(0x80, 60 + (off / 8) % 8, 0);
                off++;
            }
        }
        CHECK((t->light[CORE_LED_ENC(t->active)] == 8) == hit);
    }
    tap(33);
    if (note_depth()) {
        packet(0x80, 67, 0);
        off++;
    }
    CHECK(on == 3200 && off == on && note_depth() == 0);
    CHECK(!ctl.stats.midi_refused && !ctl.stats.midi_bad && !t->sounding);
    playhead(-1);
}

typedef struct {
    uint32_t us;
    uint8_t lamps, pins, levels[8], packet[16];
} Frame;

static void capture(Frame *frame, unsigned preset)
{
    frame->us = now;
    for (unsigned j = 0; j < 8; j++) {
        frame->levels[j] = t->light[CORE_LED_ENC(j)];
        if (frame->levels[j])
            frame->lamps |= (uint8_t)(1u << j);
        if (lit(scan_led_pos[CORE_LED_ENC(j)]))
            frame->pins |= (uint8_t)(1u << j);
    }
    CHECK(frame->lamps && !(frame->lamps & (frame->lamps - 1)));
    static const unsigned tones[4]={1,2,3,3};
    unsigned expected=t->p.steps[t->active].mute ? 0 : tones[preset];
    CHECK(note_depth()==expected);
    for (unsigned i=0;i<expected;i++) {
        memcpy(&frame->packet[4*i], note_peek(), 4);
        midiq_pop(&midi);
    }
    CHECK(!note_depth());
}

/* Simulate NOR flash, including incomplete sector erases and page writes.
 * Only this array survives boot(). No file storage is used by the sequencer. */
static uint8_t flash[TB_END - TB_AT];
static unsigned op, cut, pages, erases;
static bool silent;
static HaspeBank bank;

static bool read_mem(void *ctx, uint32_t addr, uint8_t *data, uint32_t len)
{
    (void)ctx;
    CHECK(addr >= TB_AT && addr < TB_END && len <= TB_END - addr);
    memcpy(data, flash + (addr - TB_AT), len);
    if (++op != cut)
        return true;
    data[0] ^= 1;
    return silent;
}
static bool erase_mem(void *ctx, uint32_t addr)
{
    (void)ctx;
    CHECK(addr == TB_AT || addr == TB_AT + CFGSTORE_SECTOR);
    erases++;
    bool ok = ++op != cut;
    memset(flash + (addr - TB_AT), 255, ok ? CFGSTORE_SECTOR : CFGSTORE_SECTOR / 2);
    return ok || silent;
}
static bool program_mem(void *ctx, uint32_t addr, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    CHECK(addr >= TB_AT && addr < TB_END && !(addr % CFGSTORE_PAGE) && len == CFGSTORE_PAGE);
    pages++;
    bool ok = ++op != cut;
    for (unsigned j = 0; j < (ok ? len : len / 2); j++) {
        uint8_t *v = flash + (addr - TB_AT) + j;
        CHECK(*v == 255);
        *v &= data[j];
    }
    return ok || silent;
}
static const struct cfgstore_flash io = {NULL, read_mem, erase_mem, program_mem};
static void boot(void)
{
    init();
    bank_open(&bank, &io);
    haspe_attach(t, &bank);
}
static void empty(void)
{
    memset(flash, 255, sizeof flash);
    pages = erases = cut = op = 0;
    silent = false;
    boot();
}
static void save(unsigned slot)
{
    press(CORE_BTN_SHIFT);
    press(CORE_BTN_REC);
    tap(4 * slot + 3);
    release(CORE_BTN_REC);
    release(CORE_BTN_SHIFT);
}
static void load(unsigned slot)
{
    press(CORE_BTN_SHIFT);
    tap(CORE_BTN_PLAY);
    release(CORE_BTN_SHIFT);
    CHECK(t->recall_armed);
    tap(4 * slot + 3);
    CHECK(!t->recall_armed);
}
static void slots(void)
{
    empty();
    CHECK(!bank_mask(&bank) && bank_last(&bank) == 8 && !bank.locked && !pages && !erases);
    TPattern initial = t->p, expected[8];
    load(1);
    CHECK(!memcmp(&initial, &t->p, sizeof initial));
    for (unsigned j = 0; j < 6; j++) {
        run(100000 * j);
        for (unsigned i = 0; i < 8; i++)
            CHECK(t->light[4 * i + 3] == ((j & 1) ? 0 : 8));
    }
    run(600000);
    for (unsigned j = 0; j < 24; j++) {
        unsigned i = j % 8;
        t->p.seed = 0xf0020000u + j;
        t->p.direction = j % 6;
        t->p.bpm = 30 + j * 11;
        t->p.octave = 7 - i;
        t->p.division = i;
        t->p.loop = j % 3;
        t->p.first = i;
        t->p.last = (i + 5) % 8;
        t->p.steps[i] =
            (TStep){13 - i, i + 1, T_REPEAT, j % 2, i + 1, 8 - i, i + 1, i * 12, 127 - i, {0}};
        expected[i] = t->p;
        save(i);
        CHECK(!t->clip_ok && !t->running && !note_depth());
        CHECK(t->user_slot == i && bank_last(&bank) == i && pages == 3 * (j + 1));
        for (unsigned k = 0; k < 4; k++) {
            CHECK(t->light[4 * i + 3] == ((k & 1) ? 0 : 8));
            CHECK(t->light[CORE_BTN_REC] == t->light[4 * i + 3]);
            run(now + 150000);
        }
        save(i);
        CHECK(pages == 3 * (j + 1));
        boot();
        CHECK(!memcmp(&t->p, &expected[i], sizeof t->p) && t->user_slot == i);
        for (unsigned f = 0; f < 8; f++)
            input(CORE_EV_FADER, f, CORE_FADER_MAX);
        CHECK(!memcmp(&t->p, &expected[i], sizeof t->p));
        press(CORE_BTN_SHIFT);
        for (unsigned k = 0; k < 8; k++)
            CHECK(t->light[4 * k + 3] == (k == i ? 8 : (k <= j ? 3 : 0)));
        release(CORE_BTN_SHIFT);
    }
    CHECK(erases == 3 && bank_mask(&bank) == 255);
    for (unsigned j = 0; j < 8; j++) {
        load(j);
        CHECK(!memcmp(&t->p, &expected[j], sizeof t->p) && t->user_slot == j);
        CHECK(t->light[4 * j + 3] == 8);
        run(now + 550000);
        CHECK(t->light[4 * j + 3] == 8);
        run(now + 60000);
    }
    load(1);
    boot();
    CHECK(t->user_slot == 7 && pages == 72);
    press(CORE_BTN_REC);
    tap(CORE_BTN_RIGHT);
    release(CORE_BTN_REC);
    CHECK(t->preset == 1 && t->user_slot >= 8 && bank_mask(&bank) == 255);
    TPattern factory = t->p;
    press(CORE_BTN_SHIFT);
    press(CORE_BTN_REC);
    tap(7);
    release(CORE_BTN_SHIFT);
    release(CORE_BTN_REC);
    boot();
    CHECK(t->user_slot == 1 && !memcmp(&t->p, &factory, sizeof factory));
    tap(CORE_BTN_PLAY);
    uint32_t next = t->next;
    unsigned depth = note_depth();
    press(CORE_BTN_REC);
    press(CORE_BTN_SHIFT);
    tap(3);
    release(CORE_BTN_SHIFT);
    release(CORE_BTN_REC);
    CHECK(t->running && t->next == next && note_depth() == depth && !t->clip_ok);
    load(6);
    CHECK(t->running && t->next == next && !memcmp(&t->p, &expected[6], sizeof t->p));
    tap(CORE_BTN_STOP);
    CHECK(!t->sounding);
}
static void faults(void)
{
    empty();
    CHECK(!bank_save(&bank, 8, &t->p) && !bank_load(&bank, 8, &t->p));
    for (unsigned j = 0; j < 10; j++) {
        t->p.seed = 200 + j;
        CHECK(bank_save(&bank, j % 8, &t->p));
    }
    uint8_t baseline[sizeof flash];
    memcpy(baseline, flash, sizeof flash);
    TPattern newer = t->p;
    newer.seed = 999;
    op = 0;
    CHECK(bank_save(&bank, 1, &newer));
    unsigned operations = op;
    CHECK(operations == 1 + CFGSTORE_SECTOR / 64 + 3 + TB_RECORD / 64);
    for (unsigned mode = 0; mode < 2; mode++)
        for (unsigned j = 1; j <= operations; j++) {
            memcpy(flash, baseline, sizeof flash);
            boot();
            CHECK(t->p.seed == 209 && !bank.locked);
            op = 0;
            cut = j;
            silent = mode;
            CHECK(!bank_save(&bank, 1, &newer));
            CHECK(!bank.writing && bank.locked && !bank_save(&bank, 1, &newer));
            cut = 0;
            boot();
            CHECK(t->p.seed == 209 || t->p.seed == 999);
            CHECK(bank_mask(&bank) == 255 && bank_last(&bank) == 1);
            for (unsigned i = 0; i < 8; i++) {
                TPattern p;
                CHECK(bank_load(&bank, i, &p));
                CHECK(p.seed == (i == 1 ? t->p.seed : i ? 200 + i : 208));
            }
        }
    empty();
    save(0);
    t->p.seed = 81;
    save(1);
    flash[2 * TB_RECORD - 1] ^= 1;
    boot();
    CHECK(t->p.seed == 185 && t->user_slot == 0 && bank_mask(&bank) == 1);
    flash[CFGSTORE_SECTOR] = 42;
    boot();
    CHECK(bank.locked && !bank_save(&bank, 0, &t->p) && t->user_slot == 0);
    CHECK(pages == 6 && !erases);
    empty();
    cut = op + 1;
    boot();
    CHECK(bank.locked && !bank_save(&bank, 0, &t->p) && !pages);
}

/* Compare the actual musical output and pin states from physical control events
   to the same pattern authored directly. Panel input goes through a full save and reboot. */
static void render(Frame *frames, unsigned preset, unsigned direction, unsigned variant,
                   bool via_panel)
{
    static const uint32_t seeds[] = {0, 185, 123456789u, 0xffffffffu};
    static const uint16_t tempos[] = {30, 119, 135, 300};
    static const uint8_t ticks[] = {48, 24, 16, 12, 8, 6, 4, 3};
    init();
    t->p.seed = seeds[variant];
    t->p.bpm = tempos[variant];
    if (via_panel) {
        if (preset) press(CORE_BTN_REC);
        for (unsigned j = 0; j < preset; j++)
            tap(CORE_BTN_RIGHT);
        if (preset) release(CORE_BTN_REC);
        for (unsigned j = 0; j < direction; j++)
            tap(CORE_BTN_FF);
    } else {
        haspe_load(t, preset);
        t->p.direction = direction;
    }
    CHECK(t->preset==preset && t->p.direction==direction);
    neutral();
    t->p.direction=direction;
    t->p.seed=seeds[variant];
    t->p.bpm=tempos[variant];
    static const unsigned chords[]={0,1,5,4};
    for (unsigned i = 0; i < 8; i++) {
        TStep *s = &t->p.steps[i];
        s->mod[L_CHORD]=chords[preset];
        unsigned note = (3 * i + variant) % 13 + 1;
        int pulses = (i + variant * 2) % 9;
        int div = (i + variant) % 8 + 1;
        int oct = (i + variant * 5) % 8 + 1;
        int vel = (i * 17 + variant) % 127 + 1;
        if (via_panel) {
            input(CORE_EV_FADER, i, note == 1 ? CORE_FADER_MAX : 0);
            input(CORE_EV_FADER, i, (note - 1) * CORE_FADER_MAX / 12);
            if (pulses != s->pulses)
                turn(i, pulses - s->pulses);
            if (div != 4) {
                press(1);
                static const int offsets[8]={-8,-4,-1,0,3,4,7,8};
                turn(i, offsets[div-1]);
                release(1);
            }
            if (oct != 5) {
                press(3);
                turn(i, oct - 5);
                release(3);
            }
            press(CORE_BTN_RIGHT);
            /* Move through pickup even when the target velocity and the
             * current pitch both sit at the lower rail. */
            input(CORE_EV_FADER, i, 0);
            input(CORE_EV_FADER, i, CORE_FADER_MAX);
            input(CORE_EV_FADER, i, (vel - 1) * CORE_FADER_MAX / 126);
            release(CORE_BTN_RIGHT);
            if (s->mode != T_REPEAT)
                tap(4 * i + 2);
            if (i == variant + 1)
                tap(4 * i);
        } else {
            s->note = note;
            s->pulses = pulses;
            s->mode = T_REPEAT;
            s->mute = i == variant + 1;
            s->div = div;
            s->oct = oct;
            s->velocity = vel;
        }
    }
    if (via_panel) {
        TPattern original = t->p;
        memset(flash, 255, sizeof flash);
        bank_open(&bank, &io);
        haspe_attach(t, &bank);
        save((preset + direction + variant) % 8);
        boot();
        CHECK(!memcmp(&original, &t->p, sizeof original));
    }
    uint64_t elapsed = 0;
    tap(CORE_BTN_PLAY);
    for (unsigned j = 0; j < 48; j++) {
        if (j)
            run((uint32_t)(elapsed / t->p.bpm));
        capture(&frames[2 * j],preset);
        CHECK(t->active < 8);
        TStep *s = &t->p.steps[t->active];
        CHECK(s->pulses && s->div <= 8);
        elapsed += (uint64_t)1250000 * ticks[s->div ? s->div - 1 : 3];
        CHECK(t->next == (uint32_t)(elapsed / t->p.bpm));
        run(t->next - 1);
        capture(&frames[2 * j + 1],preset);
        CHECK(frames[2 * j].lamps == frames[2 * j + 1].lamps);
        CHECK(frames[2 * j].levels[t->active] == (s->mute ? 2 : 8));
        CHECK(frames[2 * j + 1].levels[t->active] == 2);
        if (!s->mute)
            CHECK(frames[2 * j].pins == (1u << t->active));
        CHECK(frames[2 * j].packet[1] == (s->mute ? 0 : 0x90));
        CHECK(frames[2 * j + 1].packet[1] == (s->mute ? 0 : 0x80));
    }
    tap(CORE_BTN_STOP);
    playhead(-1);
}
/* Capture the actual emitted stream either side of flash storage at the
 * 400 us scan cadence, including sub-pulse events and timestamp rollover. */
typedef struct {
    uint32_t us;
    uint8_t msg[4];
} Hit;
static Hit hits[8192];
static unsigned count, rt_count;
static Hit realtime_hits[512];
static void emit(void *ctx, const uint8_t *data, unsigned n, uint16_t cause)
{
    (void)ctx;
    (void)cause;
    if (n==1) {
        CHECK(rt_count<512 && (data[0]==0xfa || data[0]==0xf8 || data[0]==0xfc));
        realtime_hits[rt_count++]=(Hit){now,{data[0]}};
        return;
    }
    CHECK(n == 3 && count < sizeof hits / sizeof hits[0]);
    hits[count].us = now;
    memcpy(hits[count].msg, data, n);
    count++;
}
static unsigned music(void)
{
    struct core_event e = {.type = CORE_EV_BUTTON, .index = CORE_BTN_PLAY, .value = 1};
    rt_count = count = 0;
    for (unsigned us = 0; us < 4000000; us += 400) {
        now = e.t_us = us + 0xffe00000u;
        haspe_event(t, &e, emit, NULL);
        e.type = CORE_EV_TICK;
    }
    e.type = CORE_EV_BUTTON;
    e.index = CORE_BTN_STOP;
    haspe_event(t, &e, emit, NULL);
    e.value = 0;
    haspe_event(t, &e, emit, NULL);
    CHECK(!t->sounding && !t->running && !(count % 2));
    uint8_t on[128] = {0};
    for (unsigned k = 0; k < count; k++) {
        uint8_t *m = hits[k].msg;
        CHECK(m[1] < 128 && m[2] < 128 && (m[0] == 144 ? !on[m[1]] && m[2] : on[m[1]]));
        on[m[1]] = m[0] == 144;
    }
    for (unsigned n = 0; n < 128; n++)
        CHECK(!on[n]);
    return count;
}
/* Exercise both rails on every fader. Mute belongs to the strip even
 * when an edit or rotation changes the pitch underneath it. */
static void pitch_rails(void)
{
    empty();
    t->p.bpm=120;
    for (unsigned i=0; i<8; ++i) {
        t->p.steps[i].pulses=1;
        t->p.steps[i].mode=T_REPEAT;
        input(CORE_EV_FADER,i,CORE_FADER_MAX);
    }
    tap(8);
    for (unsigned i=0; i<8; ++i) {
        input(CORE_EV_FADER,i,0);
        CHECK(t->fader[i]==1 && t->p.steps[i].note==1);
        CHECK(t->p.steps[i].mute==(i==2));
    }
    PanelMailbox panel_state={.requested=1};
    panel_capture(&panel_state,t,now);
    for (unsigned i=0; i<8; ++i) {
        CHECK(panel_state.frame[161+i]==1 && panel_state.frame[16+9*i]==1);
        CHECK(panel_state.frame[19+9*i]==(i==2));
    }
    tap(CORE_BTN_PLAY);
    for (unsigned i=0; i<8; ++i) {
        run(i*125000);
        CHECK(t->active==i);
        if (i!=2) packet(144,60,100);
        run(i*125000+50000);
        if (i!=2) packet(128,60,0);
        CHECK(!note_depth());
    }
    tap(CORE_BTN_STOP);
    input(CORE_EV_FADER,2,CORE_FADER_MAX);
    CHECK(t->p.steps[2].note==13 && t->p.steps[2].mute);
    tap(CORE_BTN_REW+2);
    CHECK(t->p.steps[2].note==1 && t->p.steps[2].mute);
    CHECK(t->p.steps[1].note==13 && !t->p.steps[1].mute);
    tap(8);
    CHECK(!t->p.steps[2].mute);
}

/* Decode actual HSP1, HSP2 and HSP3 records containing the legacy
 * zero pitch. Their emitted MIDI must survive both load and re-save. */
static void legacy_rests(void)
{
    static Hit reference[8192];
    for (unsigned version=1; version<=3; ++version)
        for (unsigned dir=0; dir<6; ++dir)
            for (unsigned slot=0; slot<8; ++slot) {
                empty();
                t->p.direction=dir;
                t->p.seed=0xffffffffu-(slot+11*dir);
                t->p.division=slot;
                unsigned strip=(slot+dir)%8;
                TStep *s=&t->p.steps[strip];
                s->note=0;
                s->mute=dir%2;
                s->pulses=slot+1;
                if (version>=2) {
                    s->mod[L_CHORD]=4;
                    s->mod[L_SCALE]=4;
                }
                if (version==3) {
                    s->mod[L_ROOT]=11;
                    s->div=32;
                }
                TPattern migrated=t->p;
                migrated.steps[strip].note=1;
                migrated.steps[strip].mute=1;
                unsigned n=music();
                memcpy(reference,hits,n*sizeof *hits);
                save(slot);
                CHECK(bank.saved[3]=='0'+version);
                for (unsigned i=0;i<8;++i) {
                    TStep *step=&t->p.steps[i];
                    uint8_t bytes[]={step->note,step->pulses,step->mode,step->mute,
                                     step->ratchet,step->div,step->oct,step->gate,step->velocity};
                    CHECK(!memcmp(&bank.saved[12+84*slot+12+9*i],bytes,9));
                }
                unsigned at=12+84*slot+12+9*strip;
                CHECK(!bank.saved[at] && bank.saved[at+3]==dir%2);
                unsigned writes=pages;
                boot();
                CHECK(pages==writes && !erases && !bank.saved[at]);
                CHECK(t->user_slot==slot && !memcmp(&t->p,&migrated,sizeof migrated));
                CHECK(music()==n && !memcmp(hits,reference,n*sizeof *hits));
                save(slot);
                CHECK(bank.saved[at]==1 && bank.saved[at+3]==1);
                boot();
                CHECK(!memcmp(&t->p,&migrated,sizeof migrated));
                CHECK(music()==n && !memcmp(hits,reference,n*sizeof *hits));
            }
}

static void saved_music(unsigned layers)
{
    static Hit direct[8192];
    for (unsigned d = 0; d < 6; d++)
        for (unsigned p = 0; p < 4; p++)
            for (unsigned r = 1; r <= 8; r++) {
                empty();
                haspe_load(t, p);
                t->p.division=3;
                t->p.direction = d;
                t->p.bpm = 105 + 19 * r;
                t->p.seed = 421 * (r + d + 1);
                for (unsigned j=3; j<r-1; ++j) tap(CORE_BTN_RIGHT);
                for (unsigned j=3; j>r-1; --j) tap(CORE_BTN_LEFT);
                CHECK(t->p.division==r-1);
                t->p.loop = (p + r) % 3;
                t->p.first = (r + 4) % 8;
                t->p.last = (r + 1) % 8;
                t->p.octave = 8 - r;
                for (unsigned i = 0; i < 8; i++) {
                    TStep *s = &t->p.steps[i];
                    s->gate = i % 2 ? 100 : 3;
                    s->velocity = 20 + i * 12;
                    s->ratchet = (s->mode == T_REPEAT) ? r : 1;
                    s->div = (i + r) % 9;
                    s->oct = (i + r * 2) % 9;
                    if (layers) {
                        for (unsigned k = 0; k < 6; k++)
                            s->mod[k] = (19 * k + 11 * i + 7 * r + p * 3) % 101;
                        s->mod[L_CHORD] = (i + r) % 9;
                        s->mod[L_SCALE] = (i + 2 * r) % 9;
                        if (layers==2) {
                            s->mod[L_ROOT]=(i+7*d+r)%12;
                            s->mod[L_STRUM]=(int)((r+i)*17%201)-100;
                            s->mod[L_HUMAN]=(r*37+i)%101;
                            s->mod[L_VCURVE]=(int)((r+i)*41%201)-100;
                            s->mod[L_GCURVE]=(int)((r+i)*97%201)-100;
                        }
                    }
                }
                unsigned n = music();
                Hit rt[512];
                unsigned expected=rt_count;
                CHECK(expected>2 && realtime_hits[0].msg[0]==0xfa && realtime_hits[expected-1].msg[0]==0xfc);
                memcpy(rt,realtime_hits,expected*sizeof(Hit));
                memcpy(direct, hits, n * sizeof(Hit));
                save(r - 1);
                boot();
                CHECK(t->user_slot == r - 1 && music() == n &&
                      !memcmp(direct, hits, n * sizeof(Hit)));
                CHECK(rt_count==expected && !memcmp(rt,realtime_hits,expected*sizeof(Hit)));
            }
}

static void live_chance(void)
{
    init();
    t->p.bpm=120;
    t->p.steps[0].ratchet=8;
    t->p.steps[0].pulses=2;
    tap(CORE_BTN_SHIFT);tap(CORE_BTN_REW+4);
    turn(0,-100);
    CHECK(!t->running && t->solo==1 && t->active==0);
    packet(144,60,100);
    run(15625);packet(128,60,0);
    CHECK(!note_depth());
    turn(0,100);
    run(31250);
    packet(144,60,100);
    turn(0,-100);
    run(46875);packet(128,60,0);
    CHECK(!note_depth());
    tap(CORE_BTN_REW+3);turn(0,-100);
    run(125000);CHECK(t->shown_sub==1 && !t->sounding && !note_depth());
    run(250000);packet(144,60,100);
    CHECK(t->shown_sub==0 && t->active==0);
    turn(0,100);
    run(375000);packet(128,60,0);packet(144,60,100);
    CHECK(t->shown_sub==1 && t->active==0);
    turn(2,-1);CHECK(t->solo==3 && t->active==2);
    packet(128,60,0);packet(144,70,100);
    tap(CORE_BTN_SHIFT);packet(128,70,0);
    run(900000);
    CHECK(!note_depth()&&!t->running&&!t->solo&&!t->sounding&&!t->layer);
    tap(CORE_BTN_PLAY);tap(CORE_BTN_SHIFT);tap(CORE_BTN_REW+3);turn(2,1);tap(CORE_BTN_SHIFT);
    CHECK(t->running && !t->solo && t->active==0 && t->next==1025000);
}
static void probability(bool dump)
{
    /* Compare real note-ons to every planned subdivision, including
     * silent repeats and later attacks, on the actual MIDI queue. */
    unsigned rescued=0,continued=0;
    for(unsigned seed=0;seed<64;++seed) {
        init();
        t->p.seed=seed;t->p.bpm=120;
        TStep *s=&t->p.steps[0];
        s->pulses=8;s->ratchet=8;
        s->mod[L_REPEAT]=50;s->mod[L_HITS]=50;
        tap(CORE_BTN_PLAY);
        bool skipped=false;
        for(unsigned p=0;p<8;++p) {
            unsigned mask=0;
            for(unsigned j=0;j<8;++j) {
                run(125000*p+15625*j);
                const uint8_t *msg=note_peek();
                if(msg && msg[1]==128) {packet(128,60,0);msg=note_peek();}
                if(msg) {
                    packet(144,60,100);
                    mask|=1u<<j;
                    if(j && !(mask & (1u<<(j-1)))) ++rescued;
                }
                CHECK(!note_depth());
                CHECK(t->active==0 && t->shown_sub==p && t->next==125000*(p+1));
                CHECK((t->light[CORE_LED_ENC(0)]>2)==!!(mask&(1u<<j)));
            }
            if(mask && skipped) ++continued;
            if(!mask) skipped=true;
            CHECK(mask==t->hit_bits && (p || (mask&1)));
            if(dump)printf("%02x",mask);
        }
        if(dump)puts("");
        run(1000000);
        CHECK(t->active==1 && t->shown_sub==0 && t->running);
    }
    CHECK(rescued>100 && continued>50);
}
static void resets(void)
{
    enum { SHIFT=CORE_BTN_SHIFT, PAUSE=CORE_BTN_STOP, A=CORE_BTN_REW };
    static const uint8_t pages[8][2]={{L_SCALE,L_ROOT},{L_CHORD,L_STRUM},{L_NOTE,L_OCT},
        {L_REPEAT,L_REPEAT},{L_HITS,L_HITS},{L_HUMAN,L_HUMAN},{L_GATE,L_GCURVE},{L_VEL,L_VCURVE}};
    for (unsigned b=0;b<8;b++) for (unsigned alt=0;alt<2;alt++) {
        init();
        run(0xfff00000u);
        unsigned k=pages[b][alt];
        for (unsigned i=0;i<8;i++) memset(t->p.steps[i].mod,5,13);
        tap(SHIFT); tap(A+b);
        if (alt) tap(A+b);
        CHECK(t->layer==k+1);
        TPattern p=t->p;
        press(PAUSE); run(now+1999999); release(PAUSE); run(now+1);
        CHECK(!memcmp(&p,&t->p,sizeof p));
        press(15);tap(PAUSE);release(15);
        p.steps[3].mod[k]=0;
        CHECK(!memcmp(&p,&t->p,sizeof p));
        press(PAUSE); run(now+1999999);
        CHECK(!memcmp(&p,&t->p,sizeof p));
        run(now+1);
        for (unsigned i=0;i<8;i++) p.steps[i].mod[k]=0;
        CHECK(!memcmp(&p,&t->p,sizeof p) && t->layer==k+1);
        turn(2,k>=L_NOTE && k<=L_REPEAT ? -1 : 1);
        run(now+2000001); release(PAUSE);
        CHECK(t->p.steps[2].mod[k]==1 && t->solo==3);
        tap(SHIFT);CHECK(!t->solo && !t->sounding && !t->layer);
    }
    for (unsigned r=0;r<4;r++) {
        init();
        tap(CORE_BTN_PLAY);
        t->p.steps[0].mode=t->p.steps[6].mode=T_REPEAT;
        TPattern p=t->p;
        press(r);turn(6,r==0?-2:2);
        CHECK(memcmp(&p,&t->p,sizeof p));
        tap(PAUSE);release(r);
        CHECK(!memcmp(&p,&t->p,sizeof p) && t->running && t->jump==255);
        press(r);turn(0,r==0?-2:2);release(r);
        press(r);tap(PAUSE);release(r);
        CHECK(!memcmp(&p,&t->p,sizeof p) && t->running);
    }
    init();
    tap(CORE_BTN_PLAY);
    input(CORE_EV_FADER,5,0);
    t->p.steps[0].gate=50;
    TPattern p=t->p;
    press(A+6);tap(PAUSE);release(A+6);
    CHECK(!memcmp(&p,&t->p,sizeof p) && t->running);
    for (unsigned j=6;j<8;j++) {
        press(A+j);
        input(CORE_EV_FADER,5,j==6?CORE_FADER_MAX:0);
        CHECK(memcmp(&p,&t->p,sizeof p));
        tap(PAUSE);release(A+j);
        CHECK(!memcmp(&p,&t->p,sizeof p) && t->running);
    }
    press(A+6);press(3);tap(PAUSE);release(3);release(A+6);
    p.steps[0].gate=0;
    CHECK(!memcmp(&p,&t->p,sizeof p) && t->running);
    press(3);press(PAUSE);press(CORE_BTN_REC);release(CORE_BTN_REC);release(PAUSE);release(3);
    CHECK(memcmp(&t->p.steps[0],&p.steps[0],sizeof(TStep)));
    CHECK(!memcmp(&t->p.steps[1],&p.steps[1],7*sizeof(TStep)));
    t->p=p;
    tap(SHIFT);tap(A+1);turn(0,3);
    midiq_drop_all(&midi); /* No host thread in these multi-second gesture tests. */
    press(PAUSE);run(now+2000000);release(PAUSE);
    CHECK(t->running && !memcmp(&p,&t->p,sizeof p));
    tap(SHIFT);
    press(SHIFT);press(PAUSE);run(now+1999999);release(SHIFT);
    run(now+100);release(PAUSE);
    CHECK(t->recall_armed==2 && !memcmp(&p,&t->p,sizeof p));
    midiq_drop_all(&midi);
    tap(SHIFT);
    press(SHIFT);press(PAUSE);run(now+1999999);
    CHECK(!memcmp(&p,&t->p,sizeof p));
    run(now+1);release(PAUSE);release(SHIFT);
    CHECK(!t->recall_armed && !t->menu && t->running && !t->sounding && !t->hits);
    for(unsigned i=0;i<8;i++) p.steps[i]=(TStep){1,1,T_REPEAT,0,1,0,0,0,100,{0}};
    CHECK(!memcmp(&p,&t->p,sizeof p));
    tap(PAUSE);CHECK(!t->running);

    /* Long SHIFT + Pause plays clean unison Cs at inherited timing. The
     * short picker still clears to silence, covered separately below. */
    empty();
    t->p.octave=2;t->p.bpm=120;t->p.division=1;
    t->p.direction=T_WALK;t->p.loop=T_MUTE;t->p.first=4;t->p.last=6;
    t->p.steps[0].mod[L_CHORD]=4;t->p.steps[0].mod[L_HUMAN]=60;
    t->p.steps[0].div=8;t->p.steps[0].oct=7;
    TPattern stored=t->p;
    save(0);
    press(SHIFT);press(PAUSE);run(now+2000000);release(PAUSE);release(SHIFT);
    CHECK(!t->running && t->p.direction==T_FORWARD && t->p.loop==T_FULL);
    CHECK(t->p.octave==2 && t->p.division==1 && t->p.bpm==120);
    tap(CORE_BTN_PLAY);
    for (unsigned j=0;j<8;j++) {
        if (j) run(now+200000);
        CHECK(t->active==j && t->p.steps[j].pulses==1);
        packet(144,36,100);
        run(now+50000);
        packet(128,36,0);
        CHECK(!note_depth());
    }
    tap(PAUSE);boot();
    CHECK(!memcmp(&stored,&t->p,sizeof stored));
}
static void musical(const TPattern *p, unsigned chord, unsigned scale, unsigned root,
                    bool factory, bool single)
{
    unsigned held=0, doubles=0;
    for (unsigned j=0;j<8;j++) {
        const TStep *s=&p->steps[j];
        CHECK(s->note>=1 && s->note<=12 && !s->mute && !s->oct && !s->div);
        CHECK(s->pulses>=1 && s->pulses<=3);
        CHECK(s->mode==T_REPEAT || (s->mode==T_HOLD && s->pulses>1));
        if (s->mode==T_HOLD) held|=1u<<j;
        CHECK(s->ratchet==1 || (s->ratchet==2 && s->pulses==1));
        doubles+=s->ratchet==2;
        CHECK(s->mod[L_CHORD]==chord && s->mod[L_SCALE]==scale && s->mod[L_ROOT]==root);
        for (unsigned k=0;k<13;k++)
            if (k<L_CHORD || k>L_ROOT) CHECK(!s->mod[k]);
        if (factory) {
            CHECK(s->velocity==100 && !s->gate && s->ratchet==1);
        } else {
            unsigned base=j%4 ? 80 : 94;
            CHECK(s->gate>=64 && s->gate<=81 && s->velocity>=base && s->velocity<base+10);
        }
    }
    CHECK(doubles<=1);
    if (factory) CHECK((held&15) && (held>>4));
    if (!single) {
        /* The rotation can bring both holds into the same half. No five
         * consecutive stages can pass without at least one sustain. */
        for (unsigned j=0;j<8;j++) CHECK((held | (held<<8)) & (31u<<j));
    }
}

static void factory_music(void)
{
    static const unsigned lengths[4]={15,14,15,15};
    static Hit orig[8192];
    for (unsigned k=0;k<4;k++) {
        empty();
        haspe_load(t,k);
        TPattern original=t->p;
        if (!k) {
            haspe_init(t);
            haspe_attach(t,&bank);
            CHECK(!memcmp(&original,&t->p,sizeof original));
        }
        press(CORE_BTN_REC);tap(CORE_BTN_RIGHT);tap(CORE_BTN_LEFT);release(CORE_BTN_REC);
        CHECK(!memcmp(&original,&t->p,sizeof original));
        unsigned length=0;
        for (unsigned j=0;j<8;j++) length+=t->p.steps[j].pulses;
        CHECK(length==lengths[k]);
        unsigned n=music();
        CHECK(n>0);
        memcpy(orig,hits,n*sizeof(Hit));
        save(k);boot();
        CHECK(t->user_slot==k && music()==n && !memcmp(orig,hits,n*sizeof(Hit)));
    }
}

static void roll(unsigned strip)
{
    press(CORE_BTN_REC);
    press(CORE_BTN_STOP);
    if (strip<8) tap(4*strip+3);
    release(CORE_BTN_STOP);
    release(CORE_BTN_REC);
}
/* Reroll an edited strip with a different key to the rest of the phrase.
 * Use a nonzero neighbour ratchet so the roll must never add another one. */
static void single_strip(void)
{
    static const unsigned masks[9]={0x4a9,0xab5,0x5ad,0x6ad,0x5ab,0x6b5,0x9ad,0x295,0x4a9};
    for (unsigned key=0;key<12;key++)
        for (unsigned scale=0;scale<9;scale++) {
            empty();
            unsigned strip=1+(key+scale)%7;
            t->p.seed=0xffffffffu-13*key-scale;
            t->p.steps[0].ratchet=8;
            TStep *s=&t->p.steps[strip];
            *s=(TStep){1+key,8,T_ONCE,1,8,32,8,3,127,{0}};
            s->mod[L_CHORD]=(scale+key)%9;
            s->mod[L_SCALE]=scale;
            s->mod[L_ROOT]=key;
            s->mod[L_NOTE]=s->mod[L_HUMAN]=100;
            TPattern before=t->p;
            roll(strip);
            CHECK(s->note!=1+key && s->note>0 && s->note<=12);
            CHECK(masks[scale] & (1u<<((s->note+11-key)%12)));
            CHECK(!s->mute && s->ratchet==1 && !s->div && !s->oct);
            CHECK(s->pulses>=1 && s->pulses<=3 && !s->mod[L_NOTE] && !s->mod[L_HUMAN]);
            CHECK(s->mod[L_CHORD]==(scale+key)%9 && s->mod[L_SCALE]==scale && s->mod[L_ROOT]==key);
            before.steps[strip]=*s;
            CHECK(!memcmp(&before,&t->p,sizeof before));
        }
}

static void deep_random(bool dump)
{
    static Hit orig[8192];
    for(unsigned r=0;r<48;++r) {
        empty();
        t->p.seed= r*0x9e3779b9u;
        t->p.direction=r%6;
        t->p.division=r%8;
        for (unsigned j=0;j<8;j++) {
            TStep *s=&t->p.steps[j];
            s->mod[L_CHORD]=(r+j)%9;
            s->mod[L_SCALE]=(r+2*j)%9;
            s->mod[L_ROOT]=(r+3*j)%12;
            s->mute=1;
            s->mod[L_NOTE]=s->mod[L_HITS]=s->mod[L_REPEAT]=s->mod[L_HUMAN]=100;
        }
        for(unsigned i=0;i<2;++i) {
            unsigned strip=i ? r%8 : 8;
            TPattern before=t->p;
            save(0);
            roll(strip);
            TPattern p=t->p;
            musical(&p,r%9,r%9,r%12,false,i);
            CHECK(p.direction==before.direction && p.division==before.division);
            if (i) {
                CHECK(p.steps[strip].note!=before.steps[strip].note);
                before.steps[strip]=p.steps[strip];
                CHECK(!memcmp(&before,&p,sizeof p));
            } else {
                CHECK(p.seed==before.seed+1);
                CHECK(p.steps[0].note==1+r%12 && p.steps[4].note==p.steps[0].note);
                CHECK(p.steps[1].note==p.steps[5].note);
            }
            if(dump) {
                PanelMailbox m={.requested=1};
                panel_capture(&m,t,0);
                for(unsigned j=0;j<8;++j) {
                    for(unsigned k=0;k<9;++k) printf("%02x",m.frame[16+j*9+k]);
                    for(unsigned k=0;k<13;++k) printf("%02x",layer_value(&p.steps[j],k));
                }
                puts("");
            }
            unsigned n=music();
            CHECK(n>0);
            memcpy(orig,hits,n*sizeof(Hit));
            /* Roll the recalled source again, then recall the result itself. */
            boot();roll(strip);
            CHECK(!memcmp(&t->p,&p,sizeof p) && music()==n && !memcmp(orig,hits,n*sizeof(Hit)));
            save(0);boot();
            CHECK(!memcmp(&t->p,&p,sizeof p) && music()==n && !memcmp(orig,hits,n*sizeof(Hit)));
            boot();
        }
    }
    TPattern before=t->p;
    press(CORE_BTN_SHIFT);tap(CORE_BTN_STOP);release(CORE_BTN_SHIFT);
    CHECK(t->recall_armed==2);
    tap(CORE_BTN_SHIFT);
    CHECK(!t->recall_armed && !t->menu && !memcmp(&t->p,&before,sizeof before));
    press(CORE_BTN_SHIFT);tap(CORE_BTN_STOP);release(CORE_BTN_SHIFT);tap(11);
    TStep blank={1,1,T_REPEAT,1,1,0,0,0,100,{0}};
    TPattern after=before;
    after.steps[2]=blank;
    CHECK(!memcmp(&t->p,&after,sizeof after));
    press(CORE_BTN_SHIFT);tap(CORE_BTN_STOP);release(CORE_BTN_SHIFT);tap(CORE_BTN_STOP);
    CHECK(!t->recall_armed && !t->running && t->p.direction==0);
    for(unsigned i=0;i<8;++i) CHECK(!memcmp(&t->p.steps[i],&blank,sizeof blank));
    CHECK(!music());
    tap(0); /* M unmutes the first C after clearing to silence. */
    CHECK(!t->p.steps[0].mute && t->p.steps[0].note==1);
    boot();
    CHECK(!memcmp(&t->p,&before,sizeof before));
}
static void direct_buttons(void)
{
    static const unsigned bases[8]={120000000,60000000,30000000,15000000,7500000,3750000,240000000,480000000};
    static const unsigned mul[4]={1,3,2,4},den[4]={1,2,3,5},level[4]={8,4,2,1};
    unsigned seen=0;
    for(unsigned a=0;a<8;++a) for(unsigned b=0;b<4;++b) {
        empty();
        press(1);
        for(unsigned i=0;i<=b;++i) tap(CORE_BTN_REW+a);
        unsigned xy=scan_led_pos[CORE_BTN_REW+a],on=0;
        for(unsigned i=0;i<8;++i) {
            run(now+2000);
            on+=lit(xy);
            CHECK(t->light[CORE_BTN_REW+a]==level[b]);
            CHECK(!!(panel.led_glow[xy&15]&(1u<<(xy>>4)))==(b==3));
        }
        CHECK(on==(b==0?8:b==1?3:b==2?1:0));
        CHECK(panel.light_q[1]==scan_light_q(&panel,1));
        release(1);
        unsigned id=t->p.steps[0].div;
        CHECK(id>=1 && id<=32);
        seen|=1u<<(id-1);
        CHECK(!t->running && t->p.octave==4 && !t->p.direction && t->p.steps[0].mode==T_REPEAT);
        unsigned expected=(unsigned)((uint64_t)bases[a]*mul[b]/den[b])/t->p.bpm;
        unsigned n=music();
        static Hit orig[8192];
        memcpy(orig,hits,n*sizeof(Hit));
        save(0);
        boot();
        CHECK(t->p.steps[0].div==id && music()==n && !memcmp(orig,hits,n*sizeof(Hit)));
        boot();
        tap(CORE_BTN_PLAY);
        CHECK(t->length==expected);
    }
    CHECK(seen==UINT32_MAX);
    empty();
    press(1);
    turn(0,-99);
    for(unsigned i=0;i<32;++i) {
        unsigned prev=t->preview_span;
        turn(0,1);
        CHECK(i==31 ? prev==t->preview_span : prev>t->preview_span);
    }
    release(1);
    press(0);tap(CORE_BTN_REW);release(0);
    CHECK(t->p.steps[0].mod[L_NOTE]==100 && !t->p.steps[0].mute);
    press(2);tap(CORE_BTN_RIGHT);release(2);
    CHECK(t->p.steps[0].ratchet==8 && t->p.steps[0].mode==T_REPEAT);
    press(3);tap(CORE_BTN_REW);release(3);
    CHECK(t->p.steps[0].oct==1 && !t->sounding);
    for(unsigned j=0;j<2;++j) {
        press(CORE_BTN_LEFT+j);press(7);release(CORE_BTN_LEFT+j);
        for(unsigned i=0;i<4;++i) tap(CORE_BTN_RIGHT);
        release(7);
    }
    CHECK(t->p.steps[1].gate==100 && t->p.steps[1].velocity==127);
    tap(CORE_BTN_SHIFT);tap(CORE_BTN_REW);tap(CORE_BTN_REW);
    press(15);tap(CORE_BTN_REW+3);tap(CORE_BTN_REW+3);release(15);
    CHECK(t->layer==L_ROOT+1 && layer_value(&t->p.steps[3],L_ROOT)==6 && t->solo==4);
    tap(CORE_BTN_REW);
    press(15);tap(CORE_BTN_REW);release(15);
    CHECK(t->layer==L_SCALE+1 && layer_value(&t->p.steps[3],L_SCALE)==1 && !layer_value(&t->p.steps[2],L_SCALE));
    tap(CORE_BTN_SHIFT);
}
static const uint8_t layer_position[] = {2,7,6,2,4,3,1,0,0,1,5,7,6};
static void expression_layers(void)
{
    empty();
    save(0);
    for (unsigned k = 0; k <= L_GCURVE; ++k) {
        unsigned key = CORE_BTN_REW + layer_position[k];
        tap(CORE_BTN_SHIFT);
        CHECK(t->menu);
        if (k==L_ROOT||k==L_STRUM||k==L_OCT||k==L_VCURVE||k==L_GCURVE) {
            tap(key);tap(key);
        }
        press(key);
        CHECK(t->layer==k+1 && haspe_all(t));
        int sign = k >= L_NOTE && k <= L_REPEAT ? -1 : 1;
        for (unsigned i = 0; i < 8; i++) {
            midiq_drop_all(&midi); /* simulate USB consuming the prior audition */
            turn(i, sign);
            midiq_drop_all(&midi);
            for (unsigned j = 0; j < 8; ++j)
                CHECK(layer_value(&t->p.steps[j], k) == layer_value(&t->p.steps[i], k));
            if (k == L_CHORD || k == L_SCALE || k==L_NOTE)
                for (unsigned j=0; j<8; ++j)
                    CHECK(t->light[CORE_BTN_REW+j]==((k==L_NOTE ? j==7 : i==j)?8:0));
            if(k==L_VEL || k==L_GATE) check_meter(i+1,100);
        }
        midiq_drop_all(&midi);
        release(key);
        CHECK(!haspe_all(t));
        uint8_t old=t->p.steps[0].mod[k];
        turn(5,-sign);
        midiq_drop_all(&midi);
        CHECK(t->p.steps[0].mod[k]==old && t->p.steps[5].mod[k]!=old);
        CHECK(t->layer==k+1);
        tap(CORE_BTN_SHIFT);
        CHECK(!t->layer && !t->running && t->user_slot==0 && !t->p.steps[4].mute);
    }
    TPattern stage=t->p;
    for(unsigned slot=1;slot<8;slot++){
        t->p=stage;t->p.steps[slot].mod[L_ROOT]=slot;
        save(slot);boot();CHECK(!memcmp(bank.saved,"HSP3",4));
        CHECK(t->p.steps[slot].mod[L_ROOT]==slot);
    }
    press(CORE_BTN_SHIFT);tap(CORE_BTN_PLAY);release(CORE_BTN_SHIFT);
    CHECK(t->recall_armed&&!t->running&&t->light[3]==8);
    run(now+250000);CHECK(!t->light[3]);tap(CORE_BTN_SHIFT);CHECK(!t->recall_armed);
    for(unsigned slot=1;slot<8;slot++){
        load(slot);
        TPattern expected=stage;
        expected.steps[slot].mod[L_ROOT]=slot;
        CHECK(!memcmp(&t->p,&expected,sizeof expected));
    }
    load(0);CHECK(!t->p.steps[4].mod[L_ROOT]);
    empty();save(0);
    uint8_t before[sizeof flash];memcpy(before,flash,sizeof flash);
    for(unsigned page=1;page<=6;page++){
        memcpy(flash,before,sizeof flash);boot();op=0;cut=page;
        CHECK(!bank_save(&bank,6,&stage));cut=0;boot();
        CHECK(bank_mask(&bank)==1 && !bank.locked);
    }
    init();
    press(CORE_BTN_SHIFT);tap(CORE_BTN_REW);tap(CORE_BTN_REW);release(CORE_BTN_SHIFT);
    turn(0,1);CHECK(t->light[CORE_BTN_REW]==1);
    turn(0,1);CHECK(t->light[CORE_BTN_REW+1]==8);
    packet(144,60,100);
    tap(CORE_BTN_SHIFT);
    packet(128,60,0);
    t->p.steps[0].mod[L_SCALE]=1;
    t->p.steps[0].note=1;
    tap(CORE_BTN_PLAY);packet(144,59,100); // D major snaps C down to B.
    tap(CORE_BTN_STOP);packet(128,59,0);
    for(int dir=-1;dir<=1;dir+=2){
        init();
        TStep *s=&t->p.steps[0];
        s->mod[L_CHORD]=3;s->mod[L_STRUM]=100*dir;s->gate=100;
        tap(CORE_BTN_PLAY);packet(144,dir<0?67:60,100);
        run(37036);CHECK(!note_depth());run(37037);packet(144,64,100);
        tap(CORE_BTN_STOP);packet(128,dir<0?67:60,0);packet(128,64,0);
        run(100000);CHECK(!note_depth());
        init();s=&t->p.steps[0];s->velocity=64;s->gate=50;s->mod[L_VCURVE]=100*dir;
        s->mod[L_GCURVE]=100*dir;
        tap(CORE_BTN_PLAY);packet(144,60,64+31*dir);
        CHECK(t->hit_gate==50+25*dir && s->velocity==64 && s->gate==50);
    }
}

static void layers_test(void)
{
    empty();
    save(0);
    TPattern legacy = t->p;
    for (unsigned k = 0; k < 8; k++) {
        unsigned key = CORE_BTN_REW + layer_position[k];
        press(CORE_BTN_SHIFT);
        press(key);
        if (k % 2) release(key);
        release(CORE_BTN_SHIFT);
        if (!(k % 2)) release(key);
        if (k==L_OCT) tap(key);
        CHECK(t->layer == k + 1 && haspe_awake(t));
        CHECK(t->light[CORE_BTN_SHIFT] && t->light[key]);
        run(now + (k==L_OCT?125000:250000));
        CHECK(!t->light[CORE_BTN_SHIFT] && !t->light[key]);
        run(now + (k==L_OCT?125000:250000));
        CHECK(t->light[CORE_BTN_SHIFT] && t->light[key]);
        for (unsigned i = 0; i < 8; ++i) {
            midiq_drop_all(&midi);
            turn(i, (k >= 3 && k <= 5 ? -1 : 1) * (int)(i + 1));
            CHECK(t->p.steps[i].mod[k] == i + 1);
            midiq_drop_all(&midi);
        }
        tap(CORE_BTN_SHIFT);
        CHECK(!t->layer && !t->light[key] && !t->light[CORE_BTN_SHIFT]);
    }
    CHECK(t->p.bpm == legacy.bpm && t->p.octave == legacy.octave && !t->running);
    TPattern edited = t->p;
    save(1);
    CHECK(!memcmp(bank.saved, "HSP2", 4));
    boot();
    CHECK(!memcmp(&t->p, &edited, sizeof edited));
    load(0);
    CHECK(!memcmp(&t->p, &legacy, sizeof legacy));
    for (int j = 0; j < 20; ++j) {
        load(1);
        t->p.seed = 500 + j;
        save(1);
        boot();
        CHECK(t->p.seed == (unsigned)(500 + j) && bank_mask(&bank)==3);
    }
    load(0);
    save(1);
    CHECK(!memcmp(bank.saved, "HSP1", 4));
    boot();
    CHECK(!memcmp(&t->p, &legacy, sizeof legacy));
    /* Interrupt any of the six HSP2 page writes. */
    empty(); save(0);
    uint8_t before[sizeof flash];
    memcpy(before, flash, sizeof flash);
    for (unsigned page = 1; page <= 6; ++page) {
        memcpy(flash, before, sizeof flash);
        boot();
        op = 0; cut = page;
        CHECK(!bank_save(&bank, 1, &edited));
        cut = 0; boot();
        CHECK(!memcmp(&t->p, &legacy, sizeof legacy));
    }
    init();
    t->p.bpm = 120;
    t->p.steps[0].ratchet = 8;
    t->p.steps[0].mod[L_HITS] = 100;
    t->p.steps[0].mod[L_REPEAT] = 100;
    t->p.steps[0].mod[L_CHORD] = 3;
    t->p.steps[1].mod[L_NOTE] = 100;
    tap(CORE_BTN_PLAY);
    packet(144,60,100);packet(144,64,100);packet(144,67,100);
    CHECK(t->hit_bits == 1);
    press(CORE_BTN_SHIFT);tap(CORE_BTN_REW+1);release(CORE_BTN_SHIFT);
    turn(0,1);
    CHECK(t->running && t->p.steps[0].mod[L_CHORD]==4);
    run(50000);
    packet(128,60,0);packet(128,64,0);packet(128,67,0);
    tap(CORE_BTN_SHIFT);
    for (int i=1;i<=3;i++) {
        run(i*125000);
        CHECK(!note_depth() && !t->sounding);
    }
    tap(CORE_BTN_STOP);
}

static void live_skip(void)
{
    enum { SHIFT=CORE_BTN_SHIFT };
    static Hit reference[8192];
    for(unsigned d=0;d<6;++d) for(unsigned i=0;i<8;++i) {
        empty();
        t->p.direction=d;
        t->p.steps[i].mute=i&1;
        TPattern original=t->p;
        t->p.steps[i].pulses=0;
        unsigned n=music();
        memcpy(reference,hits,n*sizeof(Hit));
        empty();
        t->p=original;
        press(SHIFT); tap(4*i); release(SHIFT);
        CHECK(!t->menu && t->light[4*i]==2 && !memcmp(&original,&t->p,sizeof original));
        CHECK(music()==n && !memcmp(reference,hits,n*sizeof(Hit)));
        release(CORE_BTN_PLAY);
        save(0);
        CHECK(t->live_skip==(1u<<i));
        press(SHIFT); press(4*i); release(SHIFT); release(4*i);
        CHECK(!t->menu && !t->live_skip && !memcmp(&original,&t->p,sizeof original));
        press(SHIFT); tap(4*i); release(SHIFT);
        load(0);
        CHECK(!t->live_skip && !memcmp(&original,&t->p,sizeof original));
    }
    init();
    tap(CORE_BTN_PLAY);
    press(SHIFT);
    for(unsigned i=0;i<8;++i) tap(i*4);
    run(t->next);
    CHECK(t->running && t->active==255 && !t->sounding);
    tap(8); release(SHIFT); run(t->next);
    CHECK(t->active==2 && !t->shown_sub);
    press(SHIFT);tap(0);release(SHIFT);run(t->next);
    CHECK(t->active==2 && t->shown_sub==1);
    tap(CORE_BTN_STOP);
}
static void generated(bool forced)
{
    for (unsigned p = 0; p < 4; p++)
        for (unsigned d = 0; d < 6; d++)
            for (unsigned v = 0; v < 4; v++) {
                Frame direct[96] = {0}, panel_trace[96] = {0};
                render(direct, p, d, v, false);
                render(panel_trace, p, d, v, true);
                if (forced && p == 3 && d == 5 && v == 3)
                    panel_trace[0].packet[2] ^= 1;
                CHECK(!memcmp(direct, panel_trace, sizeof direct));
            }
}
static void modes(void)
{
    init();
    t->p.bpm = 120;
    TStep *s = &t->p.steps[0];
    s->mode = T_HOLD;
    tap(32);
    packet(0x90, 60, 100);
    run(125000);
    run(250000);
    playhead(0);
    CHECK(note_depth() == 0);
    run(375000);
    packet(0x80, 60, 0);
    packet(0x90, 67, 100);
    playhead(1);
    tap(33);
    packet(0x80, 67, 0);
    tap(33); /* rewind after pause */
    s->mode = T_ONCE;
    tap(32);
    packet(0x90, 60, 100);
    run(now + 50000);
    packet(0x80, 60, 0);
    run(t->next);
    run(t->next);
    CHECK(!note_depth());
    playhead(0);
    tap(33);
    tap(3);
    packet(0x90, 60, 100);
    playhead(0);
    CHECK(t->light[CORE_LED_ENC(0)] == 8);
    uint32_t audition = now;
    run(audition + 80000);
    CHECK(t->light[CORE_LED_ENC(0)] == 3);
    run(audition + 150000);
    playhead(-1);
    run(audition + 170000);
    packet(0x80, 60, 0);
    press(2);
    turn(0, 3);
    release(2);
    for (unsigned i = 0; i < 8; i++) {
        if (i)
            run(now + 15625);
        for (unsigned j = 0; j < 8; j++)
            CHECK(t->light[CORE_BTN_REW + j] == ((i % 2 == 0 && j < 4) ? 8 : 0));
    }
    TPattern prev = t->p;
    press(34);
    press(33);
    tap(15);
    release(33);
    release(34);
    CHECK(t->p.steps[3].note != prev.steps[3].note || t->p.steps[3].pulses != prev.steps[3].pulses);
    prev.steps[3] = t->p.steps[3];
    CHECK(!memcmp(&prev, &t->p, sizeof prev) && !t->running);
    press(34);
    tap(33);
    release(34);
    CHECK(!t->running && t->p.seed == prev.seed + 1);
    for (unsigned j = 0; j < 8; j++)
        CHECK(t->p.steps[j].pulses >= 1 && t->p.steps[j].pulses <= 8);
}

/* Check emitted attacks, including late wakeups, not just a free-running blink. */
static void note_lights(void)
{
    for (unsigned rate = 1; rate <= 8; ++rate) {
        init();
        t->p.bpm = 120;
        TStep *s = &t->p.steps[0];
        s->mode = T_REPEAT;
        s->pulses = 2;
        s->ratchet = rate;
        s->gate = (rate & 1) ? 100 : 1;
        tap(32);
        uint32_t interval = 125000u / rate;
        for (unsigned n = 0; n < 2 * rate; n++) {
            uint32_t at = 125000u * (n / rate) + (n % rate) * 125000u / rate;
            if (n)
                run(at);
            if (note_peek() && note_peek()[1] == 0x80)
                packet(0x80, 60, 0);
            packet(0x90, 60, 100);
            CHECK(t->light[CORE_LED_ENC(0)] == 8);
            CHECK(lit(0x61));
            unsigned last = 8, changes = 0;
            for (unsigned j = 1; j < 16; j++) {
                run(at + interval * j / 16u);
                unsigned level = t->light[CORE_LED_ENC(0)];
                CHECK(level <= last && level >= 2);
                if (level < last)
                    changes++;
                last = level;
                if (note_peek())
                    packet(0x80, 60, 0);
                CHECK(!note_depth());
            }
            CHECK(last == 2 && changes >= 5);
        }
        tap(33);
        playhead(-1);
    }
    for (unsigned mode = T_ONCE; mode <= T_HOLD; mode += 2) {
        init();
        t->p.bpm = 120;
        t->p.steps[0].mode = mode;
        tap(32);
        packet(0x90, 60, 100);
        CHECK(t->light[CORE_LED_ENC(0)] == 8);
        run(125000);
        if (mode == T_ONCE)
            packet(0x80, 60, 0);
        CHECK(t->light[CORE_LED_ENC(0)] == 2);
        run(250000);
        CHECK(t->light[CORE_LED_ENC(0)] == 2 && !note_depth());
        tap(33);
        playhead(-1);
    }
    init();
    t->p.bpm = 120;
    t->p.steps[0].ratchet = 8;
    tap(32);
    packet(0x90, 60, 100);
    run(32600); /* One missed subdivision, just one actual retrigger. */
    packet(0x80, 60, 0);
    packet(0x90, 60, 100);
    CHECK(t->light[CORE_LED_ENC(0)] == 8 && !note_depth());
    run(46000);
    CHECK(t->light[CORE_LED_ENC(0)] == 2);
    tap(33);
    playhead(-1);
}

static void mirror_frame(PanelMailbox *m, bool dump)
{
    uint8_t d[PANEL_BYTES];
    Haspe before = *t;
    midiq_drop_all(&midi); /* Simulate the USB consumer between panel captures. */
    panel_capture(m, t, now);
    CHECK(panel_read(m, d, now) == PANEL_BYTES);
    CHECK(!memcmp(d, "HSM1", 4) && d[88] == (t->running || t->solo) && d[89] == t->active);
    CHECK(!memcmp(d + 108, t->light, 53) && !memcmp(d + 161, t->fader, 8));
    CHECK(!memcmp(t, &before, sizeof before));
    CHECK(panel_read(m, d, now) == 0);
    if (dump) {
        for (unsigned i = 0; i < PANEL_BYTES; i++)
            printf("%02x", d[i]);
        puts("");
    }
}

static void mirror_test(bool dump)
{
    PanelMailbox m = {0};
    uint8_t d[PANEL_BYTES];
    init();
    CHECK(!panel_read(&m, d, 0));
    mirror_frame(&m, dump);
    input(CORE_EV_FADER, 2, 0);
    input(CORE_EV_FADER, 2, CORE_FADER_MAX);
    turn(1, 5);
    tap(0);
    mirror_frame(&m, dump);
    CHECK(m.frame[16 + 18] == 13 && m.frame[16 + 9 + 1] == 6 && m.frame[19]);
    press(2);
    turn(4, 7);
    mirror_frame(&m, dump);
    CHECK(m.frame[97] == T_RATCHET && m.frame[102] == 4 && m.frame[16 + 36 + 4] == 8);
    release(2);
    tap(CORE_BTN_PLAY);
    mirror_frame(&m, dump);
    CHECK(m.frame[88] && m.frame[89] == 0 && m.frame[90] == 0);
    run(112000);
    mirror_frame(&m, dump);
    CHECK(m.frame[90] == 1);
    press(CORE_BTN_LEFT);
    input(CORE_EV_FADER, 3, 0);
    input(CORE_EV_FADER, 3, CORE_FADER_MAX / 2);
    mirror_frame(&m, dump);
    CHECK(m.frame[97] == T_GATE && m.frame[16 + 27 + 7] == 50);
    release(CORE_BTN_LEFT);
    press(CORE_BTN_SHIFT);
    mirror_frame(&m, dump);
    CHECK(m.frame[107] & 16);
    release(CORE_BTN_SHIFT);
    tap(CORE_BTN_SHIFT);
    tap(CORE_BTN_STOP);
    mirror_frame(&m, dump);
    press(CORE_BTN_SHIFT);
    tap(CORE_BTN_REW+1);
    release(CORE_BTN_SHIFT);
    turn(4, 3);
    mirror_frame(&m, dump);
    CHECK(m.frame[170] == 7 && m.frame[175] == 3);
    tap(CORE_BTN_SHIFT);
    tap(CORE_BTN_SHIFT);tap(CORE_BTN_REW);tap(CORE_BTN_REW);press(CORE_BTN_REW);
    turn(2,1);mirror_frame(&m,dump);
    CHECK(m.frame[170]==9&&m.frame[179]==6);
    release(CORE_BTN_REW);turn(0,1);
    mirror_frame(&m,dump);
    tap(CORE_BTN_SHIFT);
    tap(CORE_BTN_SHIFT);tap(CORE_BTN_REW+1);tap(CORE_BTN_REW+1);press(CORE_BTN_REW+1);turn(2,-40);mirror_frame(&m,dump);
    release(CORE_BTN_REW+1);tap(CORE_BTN_SHIFT);
    press(CORE_BTN_SHIFT);tap(CORE_BTN_PLAY);release(CORE_BTN_SHIFT);
    mirror_frame(&m,dump);
    panel_capture(&m, t, 1);
    CHECK(!panel_read(&m, d, 150001));
}

/* Exercise both transport queues together before looking at note-only fixtures. */
static struct bleq bluetooth;
static void paired_init(void)
{
    init();
    bleq_init(&bluetooth);
    ctl_set_ble(&ctl,&bluetooth);
    core_set_bluetooth(&ctl.core,1,true);
}
static uint8_t paired_byte(void)
{
    const uint8_t *usb = midiq_peek(&midi);
    const struct bleq_msg *b = bleq_peek(&bluetooth);
    CHECK(usb && b && !memcmp(usb+1,b->m,3));
    uint8_t status = usb[1];
    CHECK(usb[0] == status >> 4);
    if (status >= 0xf8) {
        CHECK(!usb[2] && !usb[3] && bleq_msg_len(status)==1);
        uint8_t buf[20];
        struct blemidi_tx tx;
        blemidi_tx_init(&tx);
        blemidi_tx_begin(&tx,buf,sizeof buf);
        CHECK(blemidi_tx_add(&tx,0,b->m,bleq_msg_len(status)));
        CHECK(blemidi_tx_len(&tx)==3 && buf[2]==status);
    } else CHECK((status==0x80 || status==0x90) && bleq_msg_len(status)==3);
    midiq_pop(&midi);
    bleq_pop(&bluetooth);
    return status;
}
static void paired_empty(void)
{
    CHECK(!midiq_depth(&midi) && !bleq_depth(&bluetooth));
    CHECK(!ctl.stats.midi_bad && !ctl.stats.midi_refused && !ctl.stats.ble_refused);
}
static void transport(void)
{
    paired_init();
    t->p.bpm=120;
    tap(CORE_BTN_STOP);
    press(CORE_BTN_SHIFT);tap(CORE_BTN_PLAY);release(CORE_BTN_SHIFT);tap(CORE_BTN_SHIFT);
    paired_empty();
    tap(3);
    CHECK(paired_byte()==0x90);
    run(170000);
    CHECK(paired_byte()==0x80);
    paired_empty();
    tap(CORE_BTN_PLAY);
    CHECK(paired_byte()==0xfa && paired_byte()==0xf8 && paired_byte()==0x90);
    tap(CORE_BTN_PLAY);
    run(now+20832);
    paired_empty();
    run(now+1);
    CHECK(paired_byte()==0xf8);
    tap(CORE_BTN_STOP);
    CHECK(paired_byte()==0x80 && paired_byte()==0xfc);
    run(now+5000000);
    paired_empty();
    tap(CORE_BTN_PLAY);
    CHECK(paired_byte()==0xfb && paired_byte()==0xf8);
    paired_empty();
    uint32_t resumed=now;
    for(unsigned i=3;i<=6;++i){
        run(resumed + (i*2500000u/120u - 41666u));
        CHECK(paired_byte()==0xf8);
        if (i==6) CHECK(paired_byte()==0x90 && t->shown_sub==1);
        paired_empty();
    }
    tap(CORE_BTN_REC);
    CHECK(paired_byte()==0x80 && paired_byte()==0xfc && paired_byte()==0xfa &&
          paired_byte()==0xf8 && paired_byte()==0x90 && !t->shown_sub);
    tap(CORE_BTN_STOP);
    tap(CORE_BTN_STOP);
    CHECK(paired_byte()==0x80 && paired_byte()==0xfc);
    paired_empty();
    tap(CORE_BTN_PLAY);
    CHECK(paired_byte()==0xfa && paired_byte()==0xf8 && paired_byte()==0x90);
    paired_empty();
    /* An edit is picked up by the notes and clocks on the same pulse. */
    uint32_t start=now;
    t->p.bpm=150;
    for (unsigned i=1;i<=6;++i) {
        run(start+i*2500000u/120u);
        if (i==3) CHECK(paired_byte()==0x80);
        CHECK(paired_byte()==0xf8);
        if (i==6) CHECK(paired_byte()==0x90);
        paired_empty();
    }
    run(now+16665);
    paired_empty();
    run(now+1);
    CHECK(paired_byte()==0xf8);
    run(now+95000);
    while(midiq_depth(&midi)) paired_byte();
    run(now);
    paired_empty();
    /* No outgoing transport from looping stage previews. */
    paired_init();
    press(CORE_BTN_SHIFT);tap(CORE_BTN_REW);release(CORE_BTN_SHIFT);turn(0,1);
    CHECK(t->solo==1);
    for (unsigned i=0;i<1000;++i) {
        run(i*400);
        while (midiq_depth(&midi)) CHECK(paired_byte()<0xf8);
    }
    tap(CORE_BTN_SHIFT);
    while(midiq_depth(&midi)) CHECK(paired_byte()<0xf8);
    paired_empty();
}
static void clock_sweep(void)
{
    static const unsigned bpm[]={30,119,135,300};
    for(unsigned b=0;b<4;++b) for(unsigned d=0;d<=33;++d) {
        static const uint8_t mixed[8]={8,22,8,24,21,8,20,23};
        unsigned scan=d==33 ? 560 : 400;
        paired_init();
        t->p.bpm=bpm[b];
        for (unsigned j=0;j<8;++j) {
            TStep *s=&t->p.steps[j];
            s->div=d==33 ? mixed[j] : d;
            s->mute=(d==0 || j%2);
            s->pulses=d==1 ? 0 : 1;
            s->ratchet=8;
            s->mode=T_REPEAT;
            s->mod[L_CHORD]=8;
        }
        run(0x70000000u); run(0xe0000000u);
        uint32_t origin=0xfff00000u;
        run(origin);
        tap(CORE_BTN_PLAY);
        CHECK(paired_byte()==0xfa);
        unsigned ticks=0;
        for (unsigned us=0;us<2400000;us+=scan) {
            run(origin+us);
            while(midiq_depth(&midi)) {
                uint8_t status=paired_byte();
                if (status==0xf8) {
                    uint32_t ideal=(uint64_t)ticks++ * 2500000u / bpm[b];
                    CHECK(us>=ideal && us-ideal<scan);
                } else CHECK(status==0x90 || status==0x80);
            }
        }
        CHECK(ticks==(((2399999u/scan)*scan+1ull)*bpm[b]+2499999u)/2500000u);
        paired_empty();
    }
}

/* Exercise both directions on the wire, including early releases, mid-roll
 * stop, wraparound, ratchets and the exact position of each clock. */
static void strum_timing(void)
{
    const int amounts[] = {-100,-62,-10,0,10,62,100};
    const uint8_t pitches[]={60,63,67,70};
    for (unsigned rate=1;rate<=8;rate*=2)
    for (unsigned gate=0;gate<=100;gate+=20)
    for (unsigned j=0;j<sizeof amounts/sizeof *amounts;j++) {
        paired_init();
        t->p.bpm=120;
        const uint32_t base=UINT32_MAX-20000, step=125000, period=step/rate;
        const int amount=amounts[j];
        const unsigned gap=period*abs(amount)/400;
        const unsigned duration=gate ? period*gate/100 : (period*85/100<50000 ? period*85/100 : 50000);
        TStep *s=t->p.steps;
        s->mod[L_CHORD]=8; s->mod[L_STRUM]=amount;
        s->ratchet=rate; s->gate=gate; s->mode=T_REPEAT;
        run(0x70000000u); run(0xe0000000u); run(base);
        tap(CORE_BTN_PLAY);
        CHECK(paired_byte()==0xfa);
        unsigned on=0,off=0,clocks=0;
        for(unsigned elapsed=0;elapsed<=step;elapsed+=125) {
            if(elapsed==step) tap(CORE_BTN_STOP);
            else run(base+elapsed);
            while(midiq_depth(&midi)){
                const uint8_t *msg=midiq_peek(&midi);
                const uint8_t pitch=msg[2],status=paired_byte();
                if(status==0xf8){
                    unsigned expected=clocks++*2500000u/120;
                    CHECK(elapsed>=expected && elapsed-expected<125);
                } else if(status==0xfc) CHECK(elapsed==step);
                else {
                    unsigned n=status==0x90 ? on++ : off++;
                    CHECK(n<rate*4 && off<=on);
                    unsigned at=(n/4)*period, end=at+period-(gap ? (period/16<1000 ? period/16 : 1000) : 0);
                    at+=(n%4)*gap;
                    if(status==0x80) at=at+duration<end ? at+duration : end;
                    CHECK(pitch==pitches[amount<0 ? 3-n%4 : n%4]);
                    CHECK(elapsed>=at && elapsed-at<=125);
                }
            }
        }
        CHECK(on==4*rate && on==off && clocks==6 && !t->sounding);
        paired_empty();
    }
}

/* At the mixer tempo, one full triad must use thirds. Exercise the
 * real edit gesture and stop after one voice has already released. */
static void strum_preview(void)
{
    init();
    tap(CORE_BTN_SHIFT);
    tap(CORE_BTN_REW+1);
    turn(0,4);
    tap(CORE_BTN_REW+1);
    turn(0,100);
    CHECK(t->solo==1 && t->layer==L_STRUM+1);
    while (note_peek()) midiq_pop(&midi);
    run(50000);
    while (note_peek()) midiq_pop(&midi);
    uint32_t start=t->next;
    run(start);
    packet(144,60,100);
    run(start+37036); CHECK(!note_depth());
    run(start+37037); packet(144,63,100);
    run(start+50000); packet(128,60,0);
    tap(CORE_BTN_SHIFT); packet(128,63,0);
    run(start+111111); CHECK(!note_depth() && !t->sounding && !t->solo);
    /* A fifth gives the second note half the hit, even at short gate. */
    init();
    t->p.bpm=125;
    t->p.steps[0].mod[L_CHORD]=1;
    t->p.steps[0].mod[L_STRUM]=-100;
    t->p.steps[0].gate=3;
    tap(CORE_BTN_PLAY); packet(144,67,100);
    run(3600); packet(128,67,0);
    run(59999); CHECK(!note_depth());
    run(60000); packet(144,60,100);
    run(63600); packet(128,60,0);
    tap(CORE_BTN_STOP); CHECK(!note_depth() && !t->sounding);
}

static void exclusive_modes(void)
{
    for(unsigned i=0;i<8;i++){
        init();
        unsigned s=4*i+CORE_BTN_S,r=4*i+CORE_BTN_R;
        t->p.steps[i].mode=T_HOLD;
        run(0);
        CHECK(t->light[s] && !t->light[r]);
        press(r);CHECK(!t->light[s] && t->light[r]);
        turn(i,2);
        release(r);
        CHECK(t->p.steps[i].ratchet==3 && t->p.steps[i].mode==T_REPEAT);
        CHECK(!t->light[s] && t->light[r]);
        press(s); CHECK(t->light[s] && !t->light[r]);
        turn(i,1); release(s);
        CHECK(!t->light[s] && t->light[r]);
        press(CORE_BTN_REC);tap(s);release(CORE_BTN_REC);
        CHECK(t->anchor==i && !t->light[r]);
        run(250000); CHECK(!t->light[r] && !t->light[s]);
        tap(s);
        CHECK(!t->light[s] && t->light[r]);
        tap(s);
        CHECK(t->p.steps[i].mode==T_HOLD && t->light[s] && !t->light[r]);
    }
    init();
    t->p.bpm=120;
    t->p.steps[0].ratchet=2;
    tap(CORE_BTN_PLAY);
    for (unsigned j=0;j<4;j++){
        run(31250*j);
        CHECK(!t->light[CORE_BTN_S] && !!t->light[CORE_BTN_R]==!(j&1));
    }
}

int main(int argc, char **argv)
{
    if(argc==2 && !strcmp(argv[1],"--random")) {deep_random(true);return 0;}
    if(argc==2 && !strcmp(argv[1],"--probability")) {probability(true);return 0;}
    bool frames = argc == 2 && !strcmp(argv[1], "--frames");
    mirror_test(frames);
    if (frames)
        return 0;
    transport();
    strum_timing();
    strum_preview();
    exclusive_modes();
    clock_sweep();
    note_lights();
    walk();
    pitch_rails();
    legacy_rests();
    gestures();
    pins();
    white_buttons();
    division_taps();
    octave_release();
    strip_controls();
    direct_buttons();
    resets();
    factory_music();
    live_skip();
    single_strip();
    deep_random(false);
    probability(false);
    live_chance();
    parked_faders();
    expression_faders();
    indicators();
    loops();
    fastest();
    modes();
    slots();
    faults();
    layers_test();
    saved_music(false);
    saved_music(true);
    saved_music(2);
    expression_layers();
    generated(argc == 2 && !strcmp(argv[1], "--force-failure"));
    printf("PASS %u assertions. Haspe occupies %zu bytes of controller state.\n", checks,
           sizeof *t);
    return 0;
}

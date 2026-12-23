#ifndef HASPE_H
#define HASPE_H
#include <stdint.h>
#include <stdbool.h>
#include "core.h"
#include "scan.h"

enum { T_ONCE, T_REPEAT, T_HOLD };
enum { T_FORWARD, T_REVERSE, T_PENDULUM, T_SHUFFLE, T_RANDOM, T_WALK };
enum { T_FULL, T_MUTE, T_SKIP };
enum { T_PULSES, T_RATCHET, T_DIVISION, T_OCTAVE, T_GATE, T_VELOCITY, T_PITCH, T_DIR, T_PRESET, T_CHANCE, T_CLOCK };
enum { L_OCT, L_VEL, L_GATE, L_NOTE, L_HITS, L_REPEAT, L_CHORD, L_SCALE, L_ROOT, L_STRUM, L_HUMAN, L_VCURVE, L_GCURVE };
typedef struct {
    /* Pitch 1..13 = C..C. Mute keeps time. Zero pulses skip the stage. */
    uint8_t note, pulses, mode, mute, ratchet;
    uint8_t div, oct;       /* zero follows the pattern, division ID 1..32, octave 1..8 */
    uint8_t gate, velocity; /* gate 0 is automatic */
    uint8_t mod[13]; /* signed strum and curves are int8_t, zero is neutral */
} TStep;
static inline bool bipolar(unsigned k)
{
    return k == L_STRUM || k == L_VCURVE || k == L_GCURVE;
}
static inline unsigned layer_value(const TStep *s, unsigned k)
{
    if (bipolar(k)) return 100 + (int8_t)s->mod[k];
    return k >= L_NOTE && k <= L_REPEAT ? 100 - s->mod[k] : s->mod[k];
}
typedef struct {
    TStep steps[8];
    uint32_t seed;
    uint16_t bpm;
    uint8_t direction, octave, division, loop, first, last;
} TPattern;
typedef struct {
    TPattern p;
    struct HaspeBank *bank;
    uint32_t bank_at, pause_at;
    uint8_t reset_hold, reset_mode, reset_stage, last_fader;
    uint8_t user_slot, bank_key, bank_feedback, bank_slot;
    uint32_t layer_at, dice;
    uint32_t next_tone, tone_gap, tone_end, human_delay;
    uint8_t notes[4], sent, released, tones, tone_vel;
    int8_t strum;
    uint8_t layer, layer_key, layer_preview, alternate, menu, recall_armed, active_chord, hit_chord, omit;
    int8_t octave_delta;
    uint32_t rng, next, off, pulse_at, length, remainder;
    /* Transport phase is live state only. No change to the saved pattern. */
    uint32_t clock_offset, clock_phase;
    uint16_t clock_bpm;
    uint8_t paused, live_skip;
    uint32_t flash_at, flash_span;
    uint32_t preview_at, preview_span, tap_at, down_at;
    uint8_t order[14], count, pos, sub, previous, jump, active, running;
    uint8_t shown_sub, solo;
    uint8_t sounding, hits, hit, hit_bits, hit_note, hit_gate, hit_vel, held_note;
    uint8_t preset, mode, preview, target, anchor, row, clip_ok;
    /* Lamp levels 0..8 are time-dithered by the controller. */
    uint8_t down[CORE_BUTTONS], used[CORE_BUTTONS], light[CORE_LEDS];
    uint8_t pick_key, pick_count, pick_stage;
    uint8_t owner, mate, moved, random, picked, pending, audition;
    uint8_t fader[8], fader_ready;
    uint8_t expression_moved, expression_active, tap_key;
    uint16_t fader_anchor[8];
    uint32_t expression_released;
    TStep clip, pending_step;
} Haspe;
/* Use the scanner's independent pulse channel for very faint markers.
 * It is normally used to light every unlit button. Only select pixels
 * at level 1, including the sharps and the fourth division choice. */
static inline void haspe_dim(struct scan *scan, const Haspe *t)
{
    uint16_t row[SCAN_LED_COLS]={0};
    for(unsigned i=CORE_BTN_REW;i<=CORE_BTN_RIGHT;++i)
        if(t->light[i]==1) {
            unsigned xy=scan_led_pos[i];
            row[xy&15]|=(uint16_t)(1u<<(xy>>4));
        }
    for(unsigned col=0;col<SCAN_LED_COLS;++col)
        scan->led_glow[col]=row[col];
}
/* The selected arrow is a momentary all-stage modifier. */
static inline bool haspe_all(const Haspe *t)
{
    return t->layer && t->owner>=32 && t->down[t->layer_key];
}
typedef void (*TWrite)(void *ctx, const uint8_t *bytes, unsigned len, uint16_t cause);
static inline unsigned haspe_expression(const Haspe *t)
{
    if (t->down[CORE_BTN_RIGHT] && !t->used[CORE_BTN_RIGHT])
        return T_VELOCITY;
    if (t->down[CORE_BTN_LEFT] && !t->used[CORE_BTN_LEFT])
        return T_GATE;
    return 0;
}
void haspe_init(Haspe *t);
void haspe_load(Haspe *t, unsigned preset);
void haspe_event(Haspe *t, const struct core_event *ev, TWrite write, void *ctx);
void haspe_draw(Haspe *t, uint32_t now);
bool haspe_awake(const Haspe *t);
#endif

/* Haspe. Single-owner control task. Never allocate, sleep or send from the scan IRQ. */
#include "haspe.h"
#include "bank.h"
#include <string.h>

#define NONE 255u
#define PLAY CORE_BTN_PLAY
#define PAUSE CORE_BTN_STOP
#define REC CORE_BTN_REC
#define SHIFT CORE_BTN_SHIFT
#define A CORE_BTN_REW
#define M CORE_BTN_M
#define S CORE_BTN_S
#define R CORE_BTN_R
#define SQ CORE_BTN_SEL
_Static_assert(CORE_LED_ENC(0) == 45 && CORE_LED_ENC(7) == 52, "SMC encoder lamp map");
_Static_assert(CORE_BTN_RIGHT == A + 7 && CORE_BTN_SEL == 3, "SMC button layout");

/* IDs 1..8 are frozen. Each button cycles straight, dotted, triplet,
 * quintuplet. Encoders step in descending duration, independent of IDs. */
static const uint32_t rate_us[32] = {
    60000000u,30000000u,20000000u,15000000u,10000000u,7500000u,5000000u,3750000u,120000000u,180000000u,80000000u,96000000u,90000000u,40000000u,48000000u,45000000u,24000000u,22500000u,12000000u,11250000u,6000000u,5625000u,2500000u,3000000u,240000000u,360000000u,160000000u,192000000u,480000000u,720000000u,320000000u,384000000u
};
static const uint8_t rate_by_key[32] = {9,10,11,12,1,13,14,15,2,16,3,17,4,18,5,19,6,20,7,21,8,22,23,24,25,26,27,28,29,30,31,32};
static const uint8_t rate_by_duration[32] = {30,29,32,26,31,25,28,10,27,9,12,13,11,1,15,16,14,2,17,18,3,4,19,20,5,6,21,22,7,8,24,23};
static const uint8_t brightness[] = {8,4,2,1};
static unsigned position(const uint8_t *map, unsigned id)
{
    for (unsigned j=0; j<32; ++j)
        if (map[j]==id) return j;
    return 0;
}
static const uint8_t pitch_light[14] = {0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6, 7, 8};
static const uint16_t scale[] = {0xfff,0xab5,0x5ad,0x6ad,0x5ab,0x6b5,0x9ad,0x295,0x4a9};
/* The factory scores include their global timing, range and per-stage expression. */
static const TPattern factory[4] = {
    {{
        {1, 1, T_REPEAT, 0, 1, 0, 0, 76, 94, {[L_CHORD]=2, [L_SCALE]=4}},
        {6, 2, T_ONCE, 0, 1, 0, 0, 64, 80, {[L_CHORD]=2, [L_SCALE]=4}},
        {8, 2, T_HOLD, 0, 1, 0, 5, 65, 89, {[L_CHORD]=2, [L_SCALE]=4}},
        {3, 4, T_REPEAT, 0, 1, 0, 0, 76, 80, {[L_CHORD]=2, [L_SCALE]=4}},
        {1, 2, T_HOLD, 0, 1, 0, 0, 0, 100, {0}},
        {6, 1, T_REPEAT, 0, 1, 0, 0, 73, 84, {[L_CHORD]=2, [L_SCALE]=4}},
        {11, 1, T_REPEAT, 0, 1, 0, 0, 75, 81, {[L_CHORD]=2, [L_SCALE]=4}},
        {2, 2, T_HOLD, 0, 1, 0, 0, 78, 81, {[L_CHORD]=2, [L_SCALE]=4}}
    }, 225, 135, 0, 2, 2, 2, 1, 0},
    {{
        {10, 2, T_REPEAT, 0, 2, 2, 0, 71, 99, {[L_CHORD]=2, [L_ROOT]=10, [L_STRUM]=6, [L_HUMAN]=89}},
        {5, 1, T_REPEAT, 0, 1, 0, 5, 75, 81, {[L_ROOT]=10, [L_HUMAN]=52}},
        {8, 2, T_REPEAT, 0, 1, 2, 2, 80, 80, {[L_NOTE]=1, [L_CHORD]=4, [L_ROOT]=10, [L_HUMAN]=82}},
        {5, 2, T_REPEAT, 0, 1, 0, 3, 79, 86, {[L_CHORD]=4, [L_ROOT]=10, [L_HUMAN]=85}},
        {10, 2, T_REPEAT, 0, 1, 0, 0, 78, 100, {[L_CHORD]=4, [L_ROOT]=10}},
        {8, 3, T_HOLD, 0, 1, 0, 0, 80, 89, {[L_CHORD]=4, [L_ROOT]=10}},
        {9, 1, T_REPEAT, 0, 1, 0, 0, 73, 80, {[L_CHORD]=4, [L_ROOT]=10}},
        {1, 1, T_REPEAT, 0, 1, 0, 0, 77, 82, {[L_CHORD]=4, [L_ROOT]=10}}
    }, 211, 135, 0, 3, 0, 2, 0, 3},
    {{
        {5, 1, T_REPEAT, 0, 2, 2, 0, 71, 99, {[L_CHORD]=2, [L_ROOT]=10, [L_STRUM]=6, [L_HUMAN]=89}},
        {10, 2, T_HOLD, 0, 1, 0, 3, 75, 81, {[L_ROOT]=10, [L_HUMAN]=52}},
        {10, 2, T_REPEAT, 0, 1, 2, 2, 80, 80, {[L_NOTE]=1, [L_CHORD]=4, [L_ROOT]=10, [L_HUMAN]=82}},
        {8, 3, T_HOLD, 0, 1, 0, 3, 79, 86, {[L_CHORD]=4, [L_ROOT]=10, [L_HUMAN]=85}},
        {10, 2, T_REPEAT, 0, 1, 0, 0, 78, 100, {[L_CHORD]=4, [L_ROOT]=10}},
        {8, 3, T_HOLD, 0, 1, 0, 0, 80, 89, {[L_CHORD]=4, [L_ROOT]=10}},
        {9, 1, T_REPEAT, 0, 1, 0, 0, 73, 80, {[L_CHORD]=4, [L_ROOT]=10}},
        {1, 1, T_REPEAT, 0, 1, 0, 0, 77, 82, {[L_CHORD]=4, [L_ROOT]=10}}
    }, 211, 135, 0, 3, 0, 2, 0, 3},
    {{
        {5, 2, T_REPEAT, 0, 1, 2, 0, 71, 99, {[L_CHORD]=2, [L_ROOT]=10, [L_STRUM]=6, [L_HUMAN]=89}},
        {10, 2, T_REPEAT, 0, 2, 2, 4, 75, 81, {[L_ROOT]=10, [L_HUMAN]=52}},
        {10, 2, T_REPEAT, 0, 1, 2, 2, 80, 80, {[L_NOTE]=1, [L_CHORD]=4, [L_ROOT]=10, [L_HUMAN]=82}},
        {8, 2, T_HOLD, 0, 1, 0, 3, 79, 86, {[L_CHORD]=4, [L_ROOT]=10, [L_HUMAN]=85}},
        {10, 2, T_REPEAT, 0, 1, 0, 0, 78, 100, {[L_CHORD]=4, [L_ROOT]=10}},
        {8, 3, T_HOLD, 0, 1, 0, 0, 80, 89, {[L_CHORD]=4, [L_ROOT]=10}},
        {9, 1, T_REPEAT, 0, 1, 0, 0, 73, 80, {[L_CHORD]=4, [L_ROOT]=10}},
        {1, 1, T_REPEAT, 0, 1, 0, 0, 77, 82, {[L_CHORD]=4, [L_ROOT]=10}}
    }, 211, 135, 0, 3, 4, 2, 0, 3}
};
/* Negative pulse counts mark a sustained stage in each half of the phrase. */
static const int8_t rhythm[4][8] = {{3, 1,-2, 2, 1,-3, 2, 2},
                                    {1, 2,-3, 1, 1,-2, 1, 1},
                                    {-3,2, 3,-2, 1,-2, 1, 2},
                                    {3, 1, 1,-2, 1, 2, 1,-2}};


static void phrase_step(TStep *s, unsigned note, int count, const uint8_t *key)
{
    *s=(TStep){note, count<0 ? -count : count, count<0 ? T_HOLD : T_REPEAT,
               0,1,0,0,0,100,{[L_CHORD]=key[0], [L_SCALE]=key[1], [L_ROOT]=key[2]}};
}

static uint8_t limit(int v, int lo, int hi)
{
    return (uint8_t)(v < lo ? lo : v > hi ? hi : v);
}
static bool due(uint32_t now, uint32_t at)
{
    return (int32_t)(now - at) >= 0;
}
static unsigned draw(uint32_t *seed, unsigned n)
{
    *seed = *seed * 1664525u + 1013904223u;
    /* High half of a 32 x small integer multiply, without a 64-bit runtime. */
    return (((*seed >> 16) * n) + (((*seed & 65535u) * n) >> 16)) >> 16;
}
static bool outside(const TPattern *p, unsigned i)
{
    return ((i + 8u - p->first) & 7u) > ((p->last + 8u - p->first) & 7u);
}
static bool skipped(const Haspe *t, unsigned i)
{
    const TPattern *p = &t->p;
    return (t->live_skip & (1u << i)) || !p->steps[i].pulses || (p->loop == T_SKIP && outside(p, i));
}
static bool muted(const TPattern *p, unsigned i)
{
    return p->steps[i].mute || (p->loop == T_MUTE && outside(p, i));
}
static uint8_t pitch(const TPattern *p, unsigned i)
{
    const TStep *s = &p->steps[i];
    if (!s->note)
        return 0;
    /* Test degrees on either side of the octave seam. Prefer the lower tie. */
    int n = 12 * (s->oct ? s->oct : p->octave + 1) + s->note - 1;
    unsigned mask = scale[s->mod[L_SCALE]];
    unsigned degree = (n + 12 - s->mod[L_ROOT]) % 12;
    for (int d = 0; d <= 2; ++d) {
        if (mask & (1u << ((degree + 12 - d) % 12)))
            return n - d;
        if (mask & (1u << ((degree + d) % 12)))
            return n + d;
    }
    return n;
}
/* Linear in the centre, quadratic at the two extremes. */
static int curve(int x, int max, int8_t amount)
{
    return limit(x + x * (max - x) * amount / (100 * max), 1, max);
}
static uint32_t numerator(const TPattern *p, unsigned i)
{
    unsigned d = p->steps[i].div;
    return rate_us[d ? d - 1u : p->division];
}
static void reset_path(Haspe *t)
{
    t->pos = t->sub = 0;
    t->paused = 0;
    t->previous = t->jump = NONE;
    t->rng = t->p.seed;
    t->dice = t->p.seed ^ 0x48535032u;
}
static void path(Haspe *t)
{
    const TPattern *p = &t->p;
    unsigned n = 0, start = p->loop == T_SKIP ? p->first : 0;
    for (unsigned j = 0; j < 8; j++) {
        unsigned i = (start + j) & 7u;
        if (!skipped(t, i))
            t->order[n++] = (uint8_t)i;
    }
    if (p->direction == T_REVERSE || p->direction == T_SHUFFLE) {
        uint32_t seed = p->seed;
        for (unsigned end = n; end > (p->direction == T_REVERSE ? n - n / 2 : 1u);) {
            unsigned j = p->direction == T_REVERSE ? n - end : draw(&seed, end);
            uint8_t x = t->order[--end];
            t->order[end] = t->order[j];
            t->order[j] = x;
        }
    } else if (p->direction == T_PENDULUM && n > 2) {
        for (unsigned j = n - 2; j > 0; j--)
            t->order[n++] = t->order[j];
    }
    t->count = (uint8_t)n;
}
/* A live cut changes the path, never the score. Keep the pending strip
 * and its repeat index. If it was cut, start the next strip at pulse one. */
static void toggle_skip(Haspe *t, unsigned i)
{
    path(t);
    unsigned n = t->count, pos = t->pos < n ? t->pos : 0;
    bool returning = t->p.direction == T_PENDULUM && pos > n / 2;
    t->live_skip ^= 1u << i;
    if (t->jump == i) t->jump = NONE;
    if (t->p.direction >= T_RANDOM) {
        t->pos = 0;
        if (t->previous == i) t->sub = 0;
        return;
    }
    if (n && skipped(t,t->order[pos])) {
        pos = (pos + 1) % n;
        t->sub = 0;
    }
    unsigned next = n ? t->order[pos] : NONE;
    path(t);
    t->pos = 0;
    for (unsigned j=0; j<t->count; ++j)
        if (t->order[j]==next) {
            t->pos = j;
            if (!returning) break;
        }
}
/* Single, fifth, octave, major, minor, sus2, sus4, major 7, minor 7.
 * Fold the whole voicing down at the MIDI ceiling. Remember the actual
 * sounding chord rather than looking it up in a possibly edited pattern. */
static const uint8_t offsets[9][3] = {{0},{7},{12},{4,7},{3,7},{2,7},{5,7},{4,7,11},{3,7,10}};
/* A roll releases in playing order. Stop and retrigger cancel future
 * attacks and release only those notes still on the wire. */
static void release_one(Haspe *t, TWrite out, void *ctx)
{
    uint8_t msg[3] = {0x80, t->notes[t->released++], 0};
    out(ctx, msg, 3, 0);
}
static void voice_off(Haspe *t, TWrite out, void *ctx)
{
    while (t->released < t->sent)
        release_one(t, out, ctx);
    t->sent = t->released = t->tones = t->held_note = t->sounding = 0;
}
static void voice_on(Haspe *t, TWrite out, void *ctx, uint8_t note, uint8_t vel,
                     uint32_t now, uint32_t spacing, uint32_t gate)
{
    voice_off(t, out, ctx);
    t->active_chord = t->hit_chord;
    t->sounding = note;
    t->tone_vel = vel;
    const uint8_t *interval = offsets[t->active_chord];
    unsigned size = 1;
    while (size < 4 && interval[size-1]) ++size;
    t->tones = size;
    for (unsigned j = 0; j < size; j++) {
        unsigned k = t->strum < 0 ? size-1-j : j;
        t->notes[j] = note + (k ? interval[k-1] : 0);
    }
    /* At full travel N notes divide the hit into N equal slices. Scale
     * only the gap. Even the longest hit fits uint32_t at x100.
     * Reserve up to 1 ms for release and play sub-scan rolls as block chords. */
    unsigned delay = t->human_delay < gate/4 ? t->human_delay : gate/4;
    if (gate < 6000u) delay = 0;
    unsigned amount = t->strum < 0 ? -t->strum : t->strum;
    t->tone_gap = size > 1 && spacing >= 6000u ? (spacing-delay)*amount/(100u*size) : 0;
    unsigned margin = spacing < 16000u ? spacing/16 : 1000u;
    t->tone_end = now + spacing - (t->tone_gap ? margin : 0);
    t->next_tone = now + delay;
    t->flash_span = spacing < 160000u ? spacing : 160000u;
}
static void sound_due(Haspe *t, uint32_t now, TWrite out, void *ctx)
{
    while (t->sent < t->tones && due(now, t->next_tone)) {
        uint8_t msg[3] = {0x90, t->notes[t->sent++], t->tone_vel};
        out(ctx, msg, 3, 0);
        t->flash_at = now;
        t->next_tone += t->tone_gap;
    }
}
void haspe_load(Haspe *t, unsigned preset)
{
    t->preset = preset & 3u;
    t->user_slot = NONE;
    t->live_skip = 0;
    t->p = factory[t->preset];
    t->remainder = 0;
    t->anchor = NONE;
    reset_path(t);
}
void haspe_init(Haspe *t)
{
    memset(t, 0, sizeof *t);
    t->tap_key = t->active = t->owner = t->mate = t->pending = t->preview = NONE;
    t->bank_key = NONE;
    haspe_load(t, 0);
}
enum { BANK_IDLE, BANK_LOADED, BANK_SAVED, BANK_ERROR };

static bool recall(Haspe *t, unsigned slot)
{
    if (!bank_load(t->bank, slot, &t->p))
        return false;
    t->live_skip = 0;
    t->user_slot = slot;
    t->anchor = t->preview = NONE;
    t->remainder = 0;
    reset_path(t);
    return true;
}

void haspe_attach(Haspe *t, HaspeBank *bank)
{
    t->bank = bank;
    recall(t, bank_last(bank));
}

static void bank_action(Haspe *t, bool save, uint32_t now)
{
    unsigned slot = t->bank_key / 4;
    t->bank_key = NONE;
    t->bank_at = now;
    t->bank_slot = slot;
    if (save) {
        t->used[REC] = 1;
        t->bank_feedback = bank_save(t->bank, slot, &t->p) ? BANK_SAVED : BANK_ERROR;
        if (t->bank_feedback == BANK_SAVED)
            t->user_slot = slot;
    } else {
        t->bank_feedback = recall(t, slot) ? BANK_LOADED : BANK_ERROR;
    }
}

/* A whole phrase follows strip 1. A single roll keeps its own harmony
 * and leaves the transport seed and all neighbouring strips untouched. */
static void randomize(Haspe *t, unsigned only)
{
    TPattern *p=&t->p;
    bool single=only!=NONE;
    t->live_skip &= single ? ~(1u << only) : 0;
    TStep *src=&p->steps[single ? only : 0];
    uint32_t seed=single ? p->seed ^ (only+1)*0x9e3779b9u ^
                                   (src->note+14*src->pulses)*0x85ebca6bu
                         : ++p->seed;
    seed*=0x9e3779b9u;
    uint8_t key[]={src->mod[L_CHORD],src->mod[L_SCALE],src->mod[L_ROOT]};
    unsigned mask=scale[key[1] ? key[1] : 8]; /* Free pitch uses minor pentatonic. */
    uint8_t pool[12];
    unsigned n=0;
    for (unsigned k=0;k<12;k++)
        if (mask & (1u<<k)) pool[n++]=1+(key[2]+k)%12;

    unsigned phrase=draw(&seed,4);
    unsigned rotation=draw(&seed,8);
    unsigned accent=draw(&seed,12);
    unsigned reply=1+draw(&seed,n-1);
    unsigned previous=0;
    if (single)
        for (unsigned j=0;j<8;j++)
            if (j!=only && p->steps[j].ratchet>1) accent=NONE;

    for (unsigned i=0;i<8;i++) {
        unsigned degree=single ? draw(&seed,n) : i%4==0 ? 0 : i%4==1 ? reply :
                        1+(reply+draw(&seed,n-2))%(n-1);
        unsigned gate=64+draw(&seed,18);
        unsigned velocity=(i%4 ? 80 : 94)+draw(&seed,10);
        if (single && i!=only) continue;
        unsigned note=pool[degree];
        if (single && note==src->note) note=pool[(degree+1)%n];
        if (!single && note==previous) note=pool[reply];
        previous=note;
        TStep *s=&p->steps[i];
        phrase_step(s,note,rhythm[phrase][(i+rotation)%8],key);
        if (i==accent && s->pulses==1) s->ratchet=2;
        s->gate=gate;
        s->velocity=velocity;
        if (single) break;
    }
}

static unsigned choose(Haspe *t)
{
    const TPattern *p = &t->p;
    unsigned n = t->count;
    if (!n) {
        reset_path(t);
        return NONE;
    }
    if (t->pos >= n)
        t->pos = t->sub = 0;
    bool free_run = p->direction >= T_RANDOM;
    unsigned jump = t->jump;
    t->jump = NONE;
    if (jump < 8 && !skipped(t, jump)) {
        bool ret = p->direction == T_PENDULUM && t->pos > n / 2;
        for (unsigned k = 0; k < n; k++) {
            unsigned j = ret ? n - 1 - k : k;
            if (t->order[j] == jump) {
                t->pos = (uint8_t)j;
                break;
            }
        }
        t->previous = (uint8_t)jump;
        t->sub = 0;
    } else {
        unsigned last = free_run ? t->previous : t->order[t->pos];
        if (t->sub && (last >= 8 || skipped(t, last) || t->sub >= p->steps[last].pulses)) {
            t->sub = 0;
            t->pos = (t->pos + 1) % n;
        }
        if (free_run && !t->sub) {
            unsigned index = draw(&t->rng, n);
            if (p->direction == T_WALK) {
                index = 0;
                if (last < 8 && !skipped(t, last)) {
                    while (index < n && t->order[index] != last)
                        index++;
                    index = (index + (t->rng < 0x80000000u ? n - 1 : 1)) % n;
                }
            }
            t->previous = t->order[index];
        }
    }
    return free_run ? t->previous : t->order[t->pos];
}
/* MIDI real-time on the performance ports. Use the pulse's exact units
 * (microseconds times BPM) so even non-integral divisions stay in phase. */
enum { CLOCK_PERIOD = 60000000 / 24, CLOCK = 0xF8, START = 0xFA, CONTINUE = 0xFB, STOP = 0xFC };
static void realtime(TWrite out, void *ctx, uint8_t status)
{
    out(ctx, &status, 1, 0);
}

/* Keep the fractional part when dividing by BPM. The current pulse retains
 * its timing and articulation if a knob changes before the next pulse. */
static void pulse(Haspe *t, uint32_t now, TWrite out, void *ctx)
{
    const TPattern *p = &t->p;
    unsigned i;
    if (t->solo) {
        i=t->solo-1;
        t->count=1;
    } else {
        path(t);
        i=choose(t);
    }
    t->active = (uint8_t)i;
    t->shown_sub = t->sub;
    t->pulse_at = t->next;
    t->flash_span = 0; /* A silent pulse cannot inherit an earlier flash. */
    t->hits = t->hit = t->hit_bits = 0;
    uint32_t span = i < 8 ? numerator(p, i) : rate_us[p->division];
    t->clock_bpm = p->bpm;
    t->clock_offset = t->clock_phase + t->remainder;
    t->clock_phase = (t->clock_phase + CLOCK_PERIOD - span % CLOCK_PERIOD) % CLOCK_PERIOD;
    uint32_t num = span + t->remainder;
    t->length = num / p->bpm;
    t->remainder = num % p->bpm;
    t->next += t->length;
    if (i >= 8) {
        voice_off(t, out, ctx);
        return;
    }
    const TStep *s = &p->steps[i];
    /* Fixed independent draws per pulse: a probability edit must never
     * change random walk, timing or any unrelated lane. */
    const uint8_t *m = s->mod;
    unsigned rolls[6];
    for (unsigned j = 0; j < 6; ++j)
        rolls[j] = draw(&t->dice, 100);
    if (!t->sub) {
        t->omit = rolls[L_NOTE] >= 100u - m[L_NOTE];
        t->octave_delta = rolls[L_OCT] < m[L_OCT] ? (rolls[L_OCT] & 1 ? 12 : -12) : 0;
    }
    uint8_t note = !s->pulses || muted(p, i) || t->omit ? 0 : pitch(p, i);
    if (note) {
        int n = note + t->octave_delta;
        if (n > 0 && n <= 115)
            note = n;
    }
    unsigned velocity = limit(curve(s->velocity, 127, m[L_VCURVE]) + ((int)rolls[L_VEL] * 2 - 99) * m[L_VEL] / 100, 1, 127);
    /* Local draws use the pulse seed without consuming a direction or
     * probability draw. All ratchets in a pulse share its feel. */
    uint32_t seed = t->dice ^ 0x5354524du;
    t->human_delay = draw(&seed, 181) * m[L_HUMAN];
    velocity = limit((int)velocity + ((int)draw(&seed, 21) - 10) * m[L_HUMAN] / 100, 1, 127);
    t->strum = (int8_t)m[L_STRUM];
    t->hit_chord = m[L_CHORD];
    if (!note)
        voice_off(t, out, ctx);
    else if (s->mode == T_HOLD) {
        if (!t->sub || !t->held_note || note != t->sounding || t->active_chord != t->hit_chord)
            voice_on(t, out, ctx, note, velocity, now, t->length, t->length);
        t->held_note = 1;
    } else {
        voice_off(t, out, ctx);
        if (!t->sub || (s->mode == T_REPEAT && rolls[L_REPEAT] < 100u - m[L_REPEAT])) {
            /* A repeat miss affects one pulse only. Keep every accepted
             * pulse on the original subdivision grid. Each extra attack
             * has its own draw from this pulse's independent stream. */
            t->hits = s->ratchet;
            /* Evaluate the probability at the actual attack deadline.
             * No change to the grid if edited in the middle of a roll. */
            t->hit_note = note;
            t->hit_gate = s->gate;
            if (m[L_GATE] || m[L_GCURVE]) {
                unsigned spacing = t->length / t->hits;
                int base = s->gate ? s->gate : (int)(5000000u / spacing);
                if (!s->gate && base > 85)
                    base = 85;
                t->hit_gate = limit(curve(base, 100, m[L_GCURVE]) + ((int)rolls[L_GATE] * 2 - 99) * m[L_GATE] / 100, 1, 100);
            }
            t->hit_vel = velocity;
        }
    }
    if (++t->sub >= s->pulses) {
        t->sub = 0;
        t->pos = (t->pos + 1) % t->count;
    }
}
static void sequence(Haspe *t, uint32_t now, TWrite out, void *ctx)
{
    if (t->sounding && !t->held_note) {
        while (t->released < t->sent && due(now, t->off)) {
            release_one(t, out, ctx);
            t->off += t->tone_gap;
        }
        if (t->released == t->tones || due(now, t->tone_end))
            voice_off(t, out, ctx);
    }
    if (!t->running && !t->solo)
        return;
    bool late_clock = false;
    if (due(now, t->next)) {
        /* A fractional division can end just after a clock. The same scan
         * may cross both deadlines before the new pulse rebases its phase. */
        late_clock = t->clock_offset < t->length * t->clock_bpm;
        /* Never dump late notes after a stall. */
        if (now - t->next >= 6250u)
            t->next = now;
        pulse(t, now, out, ctx);
    }
    /* One tick per deadline, even when every strip is muted or skipped.
     * Keep the note grid's floor rounding. Never dump a backlog after sleep. */
    if (t->running) {
        uint32_t through = (now - t->pulse_at + 1u) * t->clock_bpm;
        if (t->clock_offset < through) {
            late_clock = true;
            t->clock_offset += CLOCK_PERIOD * (1u + (through - 1u - t->clock_offset) / CLOCK_PERIOD);
        }
        if (late_clock)
            realtime(out, ctx, CLOCK);
    }
    if (t->hit >= t->hits)
        return;
    uint32_t at = t->pulse_at + t->length * t->hit / t->hits;
    if (!due(now, at))
        return;
    do {
        t->hit++;
    } while (t->hit < t->hits && due(now, t->pulse_at + t->length * t->hit / t->hits));
    uint32_t burst = t->dice ^ 0x52415443u;
    unsigned roll=0;
    for (unsigned j=1;j<t->hit;++j) roll=draw(&burst,100);
    if (t->hit>1 && roll>=100u-t->p.steps[t->active].mod[L_HITS]) {
        t->flash_span=0;
        return;
    }
    t->hit_bits |= 1u<<(t->hit-1);
    uint32_t spacing = t->length / t->hits;
    uint32_t gate = t->hit_gate ? spacing * t->hit_gate / 100 : spacing * 85 / 100;
    if (!t->hit_gate && gate > 50000u)
        gate = 50000u;
    at = t->pulse_at + t->length * (t->hit - 1) / t->hits;
    t->off = at + gate;
    voice_on(t, out, ctx, t->hit_note, t->hit_vel, now, at + spacing - now,
             due(now, t->off) ? 0 : t->off - now);
}

static void tick(Haspe *t, uint32_t now, TWrite out, void *ctx)
{
    sequence(t, now, out, ctx);
    sound_due(t, now, out, ctx);
}

static void preview(Haspe *t, unsigned mode, unsigned i, uint32_t now)
{
    t->preview = (uint8_t)mode;
    t->target = (uint8_t)i;
    t->preview_at = now;
    t->preview_span = numerator(&t->p, i) / t->p.bpm;
}
static void encoder(Haspe *t, unsigned i, int d, uint32_t now)
{
    TStep *s = &t->p.steps[i];
    t->pick_key = NONE;
    if (t->layer) {
        t->alternate = 0;
        unsigned layer = t->layer - 1;
        int dir = layer >= L_NOTE && layer <= L_REPEAT ? -1 : 1;
        unsigned hi = layer == L_ROOT ? 11 : layer == L_SCALE || layer == L_CHORD ? 8 : 100;
        uint8_t value = bipolar(layer)
                            ? (uint8_t)(limit((int)layer_value(s, layer) + d, 0, 200) - 100)
                            : limit(s->mod[layer] + dir * d, 0, hi);
        /* Take the source encoder's resulting value, even at either stop. */
        if (haspe_all(t)) {
            for (unsigned j = 0; j < 8; ++j)
                t->p.steps[j].mod[layer] = value;
        } else {
            s->mod[layer] = value;
        }
        if (!t->running && t->solo!=i+1) {
            t->solo=i+1;
            reset_path(t);
            t->next=now;
            t->remainder=t->hits=0;
        }
        t->target = i;
        t->layer_preview = 1;
        t->preview_at = now;
        return;
    }
    if (t->menu)
        return;
    unsigned k = t->mode;
    switch (k) {
    case T_GATE: case T_VELOCITY: return;
    case T_CHANCE:
        s->mod[L_NOTE] = limit(s->mod[L_NOTE] - d, 0, 100);
        break;
    case T_DIVISION:
        s->div = rate_by_duration[limit((int)position(rate_by_duration,
            s->div ? s->div : t->p.division + 1) + d, 0, 31)];
        break;
    case T_OCTAVE:
        s->oct = limit((s->oct ? s->oct : t->p.octave + 1) + d, 1, 8);
        break;
    case T_RATCHET:
        s->ratchet = limit(s->ratchet + d, 1, 8);
        if (s->ratchet > 1)
            s->mode = T_REPEAT;
        break;
    default:
        s->pulses = limit(s->pulses + d, 0, 8);
        break;
    }
    if (t->mode) {
        t->pick_stage=i;
        t->moved = 1;
        t->used[t->owner] = 1;
    }
    preview(t, k, i, now);
}
static void start(Haspe *t, uint32_t now, bool resume, TWrite out, void *ctx)
{
    voice_off(t, out, ctx);
    if (t->running)
        realtime(out, ctx, STOP);
    if (resume && t->paused) {
        /* The next clock after Continue advances the follower one tick.
         * Rebase the remaining pulse on that same tick, including wrap. */
        uint32_t elapsed = t->clock_offset / t->clock_bpm;
        t->pulse_at = now - (elapsed < t->length ? elapsed : t->length);
        t->next = t->pulse_at + t->length;
        t->paused = 0;
        realtime(out, ctx, CONTINUE);
    } else {
        reset_path(t);
        t->next = now;
        t->clock_phase = t->remainder = t->clock_bpm = 0;
        realtime(out, ctx, START);
    }
    t->running = 1;
    t->solo = t->hits = 0;
}
static void stop(Haspe *t, TWrite out, void *ctx)
{
    voice_off(t, out, ctx);
    if (t->running)
        realtime(out, ctx, STOP);
    t->paused = t->running;
    t->solo = t->running = t->hits = 0;
    t->active = t->jump = NONE;
}
static void arrow(Haspe *t, unsigned a, uint32_t now)
{
    TPattern *p = &t->p;
    int d = (a & 1) ? -1 : 1;
    if (t->down[REC])
        t->used[REC] = 1;
    if (a >= 4 && t->down[REC]) {
        t->used[A + a] = 1;
        if (a <= 5) {
            if ((d > 0 && p->bpm < 300) || (d < 0 && p->bpm > 30))
                p->bpm = (uint16_t)(p->bpm + d);
        } else {
            haspe_load(t, (t->preset + (a == 7 ? 1u : 3u)) & 3u);
            preview(t, T_PRESET, 0, now);
        }
    } else if (a < 2) {
        /* REW and FF follow the direction lights left and right. */
        p->direction = (uint8_t)((p->direction + 6 - d) % 6);
        reset_path(t);
        preview(t, T_DIR, 0, now);
    } else if (a < 4) {
        uint8_t n[8];
        for (unsigned j = 0; j < 8; j++)
            n[j] = p->steps[j].note;
        for (unsigned j = 0; j < 8; j++)
            p->steps[j].note = n[(j + 8 + d) & 7];
        t->preview = NONE;
    } else if (a < 6)
        p->octave = limit(p->octave + d, 0, 7);
    else {
        t->preview = NONE;
        /* Arm only an unmodified arrow. Never alter a pending selection. */
        if (t->recall_armed || t->anchor < 8) return;
        for (unsigned j=0; j<CORE_BUTTONS; ++j)
            if (j != A+a && t->down[j]) return;
        t->tap_key = A+a;
        t->tap_at = now;
    }
}
static int find_key(const Haspe *t, unsigned row, unsigned i)
{
    for (unsigned j = 0; j < 8; j++) {
        unsigned k = 4 * ((j + i) & 7) + row;
        if (t->down[k] && !t->used[k])
            return (int)k;
    }
    return -1;
}
static void unbind(Haspe *t)
{
    t->mode = T_PULSES;
    t->owner = t->mate = NONE;
    t->moved = 0;
}
static void command(Haspe *t, unsigned key, uint32_t now)
{
    unsigned i = key / 4, row = key % 4;
    t->used[key] = 1;
    t->used[REC] = 1;
    if (t->owner == key || t->mate == key)
        unbind(t);
    t->preview = NONE;
    if (row == SQ) {
        if (t->random) {
            t->pending = NONE;
            t->picked = 1;
            randomize(t, i);
            preview(t, T_PULSES, i, now);
        } else {
            t->pending = (uint8_t)i;
            t->pending_step = t->p.steps[i];
        }
    } else if (t->anchor < 8 && row == t->row) {
        TPattern *p = &t->p;
        bool was_skip = p->loop == T_SKIP;
        p->first = t->anchor;
        p->last = (uint8_t)i;
        t->anchor = NONE;
        p->loop = (p->first == i || (!p->first && i == 7)) ? T_FULL : (row == M ? T_MUTE : T_SKIP);
        if (was_skip || p->loop == T_SKIP)
            reset_path(t);
    } else {
        t->row = (uint8_t)row;
        t->anchor = (uint8_t)i;
        t->down_at = now;
    }
}
static void pad(Haspe *t, unsigned k, uint32_t now)
{
    unsigned i = k / 4, r = k % 4;
    if (r == M && t->down[SHIFT] && !t->down[REC] && !t->recall_armed && !t->layer && !t->menu) {
        t->used[k] = t->used[SHIFT] = 1;
        toggle_skip(t, i);
        return;
    }
    if ((r == SQ && t->down[REC]) ||
        ((r == M || r == S) && ((t->down[REC] && !t->random) || (t->anchor < 8 && t->row == r)))) {
        command(t, k, now);
        return;
    }
    if (t->layer || t->menu || t->down[SHIFT] || t->recall_armed) {
        t->used[k]=1;
        if (t->layer && r==SQ) {
            t->owner=k;
            t->pick_stage=i;
            t->pick_key=NONE;
            t->target=i;
            t->layer_preview=1;
            t->preview_at=now;
        }
        return;
    }
    if (r==SQ && haspe_expression(t)) {
        t->owner=k;
        t->used[k]=1;
        t->pick_key=NONE;
        t->pick_stage=i;
        t->mode=haspe_expression(t);
        t->used[t->mode==T_GATE ? CORE_BTN_LEFT : CORE_BTN_RIGHT]=1;
        preview(t,t->mode,i,now);
        return;
    }
    /* The same strip key works on all eight encoders. Only release
     * without a turn performs its tap action. */
    static const uint8_t modes_by_row[] = {T_CHANCE,T_DIVISION,T_RATCHET,T_OCTAVE};
    t->pick_key = NONE;
    t->pick_stage = i;
    t->owner = k;
    t->mode = modes_by_row[r];
    preview(t, t->mode, i, now);
}
static void select_stage(Haspe *t, unsigned i, uint32_t now, TWrite out, void *ctx)
{
    if (t->running) {
        if (!skipped(t, i))
            t->jump = i;
        return;
    }
    uint8_t n = pitch(&t->p, i);
    if (!n)
        return;
    const TStep *s = &t->p.steps[i];
    t->audition = i;
    t->hit_chord = s->mod[L_CHORD];
    t->strum = (int8_t)s->mod[L_STRUM];
    t->human_delay = 0;
    voice_on(t, out, ctx, n, curve(s->velocity, 127, s->mod[L_VCURVE]), now, 170000u, 170000u);
    t->off = now + 170000u;
}
/* A fresh hold always starts with choice one. Repeating the button
 * advances without a double-tap deadline. Releasing/re-pressing the
 * strip, changing buttons, or turning a dial starts over. */
static void shortcut(Haspe *t, unsigned key, uint32_t now)
{
    unsigned a=key-A, i=t->pick_stage;
    TStep *s=&t->p.steps[i];
    t->used[key]=t->used[t->owner]=1;
    t->moved=1;
    t->pick_count = key==t->pick_key ? (t->pick_count+1)&3 : 0;
    t->pick_key=key;
    unsigned n=a*4+t->pick_count;
    unsigned value=(n*100+15)/31;
    if (t->layer) {
        unsigned k=t->layer-1;
        if (k==L_ROOT) {
            static const uint8_t white[]={0,2,4,5,7,9,11,0};
            value=white[a]+((t->pick_count&1) && (a==0||a==1||a==3||a==4||a==5));
        } else if (k==L_CHORD || k==L_SCALE)
            value=(t->pick_count&1) ? 0 : a+1;
        else if (bipolar(k))
            value=n<16 ? (n*100+8)/16 : 100+((n-16)*100+7)/15;
        encoder(t,i,(int)value-(int)layer_value(s,k),now);
        t->pick_key=key;
        return;
    }
    switch(t->mode) {
    case T_CHANCE: s->mod[L_NOTE]=100-value; break;
    case T_DIVISION: s->div=rate_by_key[n]; break;
    case T_RATCHET: s->ratchet=a+1; if(a) s->mode=T_REPEAT; break;
    case T_OCTAVE: s->oct=a+1; break;
    case T_GATE: s->gate=value; break;
    case T_VELOCITY: s->velocity=1+(n*126+15)/31; break;
    default: return;
    }
    preview(t,t->mode,i,now);
}
static void choose_layer(Haspe *t, unsigned key, bool down, uint32_t now)
{
    static const uint8_t first[8] = {L_SCALE,L_CHORD,L_NOTE,L_REPEAT,L_HITS,L_HUMAN,L_GATE,L_VEL};
    static const uint8_t second[8] = {L_ROOT,L_STRUM,L_OCT,L_REPEAT,L_HITS,L_HUMAN,L_GCURVE,L_VCURVE};
    unsigned i = key - A;
    if (down) {
        t->used[key] = 1;
        t->alternate = t->layer && key == t->layer_key;
        t->layer_key = key;
        if (t->alternate)
            return; /* defer a page change until a tap is certain */
        t->layer = first[i]+1;
    } else {
        if (t->layer_key != key || !t->alternate)
            return;
        t->alternate = 0;
        t->layer = (t->layer == first[i]+1 ? second[i] : first[i])+1;
    }
    t->menu = 0;
    t->layer_at = now;
    t->layer_preview = 0;
    t->preview = NONE;
    unbind(t);
}

/* Clearing an active stage also cancels unsent strum tones and repeats.
 * The transport and stored user slots are independent of the edit buffer. */
static void reset_steps(Haspe *t, unsigned stage, bool mute, TWrite out, void *ctx)
{
    t->recall_armed=0;
    t->live_skip &= stage==NONE ? 0 : ~(1u << stage);
    unbind(t);
    if (stage==NONE || stage==t->active) {
        t->hits=0;
        voice_off(t,out,ctx);
    }
    if (stage==NONE) {
        t->p.loop=T_FULL;
        t->p.first=t->p.last=0;
        t->p.direction=T_FORWARD;
        t->anchor=NONE;
        reset_path(t);
    }
    for (unsigned i=0;i<8;++i)
        if (stage==NONE || i==stage)
            t->p.steps[i]=(TStep){1,1,T_REPEAT,mute,1,0,0,0,100,{0}};
    t->preview=NONE;
}

static void reset_layer(Haspe *t, unsigned stage, uint32_t now)
{
    for (unsigned i=0;i<8;++i)
        if (stage==NONE || stage==i)
            t->p.steps[i].mod[t->layer-1]=0;
    t->alternate=0;
    t->layer_preview=1;
    t->preview_at=now;
}

/* A modifier consumes both taps. Fader pickup never selects a strip. */
static bool reset_control(Haspe *t, uint32_t now)
{
    unsigned mode=t->mode ? t->mode : haspe_expression(t);
    unsigned i=t->pick_stage;
    if (t->owner<32) {
        t->used[t->owner]=t->moved=1;
        t->pick_key=NONE;
    } else if (mode) {
        if (!t->last_fader) return true;
        i=t->last_fader-1;
    } else if (t->layer) {
        t->reset_hold=t->layer;
        t->pause_at=now;
        t->alternate=0;
        return true;
    } else return false;
    /* Wait for Pause release. Adding REC before release means Random. */
    t->reset_mode=t->layer ? NONE : mode;
    t->reset_stage=i;
    return true;
}
static void finish_reset(Haspe *t, uint32_t now)
{
    unsigned i=t->reset_stage, mode=t->reset_mode;
    t->reset_mode=0;
    if (mode==NONE) {
        if (t->layer) reset_layer(t,i,now);
    } else {
        TStep *s=&t->p.steps[i];
        switch (mode) {
        case T_CHANCE: s->mod[L_NOTE]=0; break;
        case T_DIVISION: s->div=0; break;
        case T_RATCHET: s->ratchet=1; break;
        case T_OCTAVE: s->oct=0; break;
        case T_GATE: s->gate=0; break;
        case T_VELOCITY: s->velocity=100; break;
        }
        preview(t,mode,i,now);
    }
}

/* Arming a recall must not start playback. No write or load is ever
 * inferred from releasing a modifier. Consume the square on key-down. */
static bool bank_button(Haspe *t, unsigned k, bool down, uint32_t now, TWrite out, void *ctx)
{
    if (!down)
        return false;
    bool shift = t->down[SHIFT], square = k < 32 && k % 4 == SQ;
    if (t->recall_armed==2 && (k==PAUSE || square)) {
        t->used[k]=1;
        reset_steps(t,k==PAUSE ? NONE : k/4,true,out,ctx);
        return true;
    }
    if (t->recall_armed && k == SHIFT) {
        t->recall_armed = 0;
        t->used[SHIFT] = 1;
        return true;
    }
    if (shift && (k == PLAY || k==PAUSE) && !t->down[REC] && !t->layer) {
        t->recall_armed = k==PLAY ? 1 : 2;
        if (k==PAUSE) {
            t->pause_at=now;
            t->reset_hold=NONE;
        }
        t->used[k]=1;
        t->used[SHIFT] = 1;
        t->bank_feedback = BANK_IDLE;
        t->bank_at = now;
        return true;
    }
    if (square && (t->recall_armed || (shift && t->down[REC]))) {
        bool save = !t->recall_armed;
        t->recall_armed = 0;
        t->used[k] = 1;
        unbind(t);
        t->bank_key = k;
        bank_action(t, save, now);
        return true;
    }
    if (shift && t->down[REC] && (k == REC || k == SHIFT)) {
        t->used[REC] = t->used[SHIFT] = 1;
        return true;
    }
    return false;
}

/* Defer single-button actions until release so chords can consume the key
 * without also toggling a mode, pausing playback or restarting the pattern. */
static void button(Haspe *t, unsigned k, bool down, uint32_t now, TWrite out, void *ctx)
{
    if (k >= CORE_BUTTONS || t->down[k] == down)
        return;
    if (k == CORE_BTN_LEFT || k == CORE_BTN_RIGHT)
        t->last_fader = t->expression_active = 0;
    if (!down && (k == CORE_BTN_LEFT || k == CORE_BTN_RIGHT) && haspe_expression(t)) {
        t->expression_released = now;
        if (t->preview == T_GATE || t->preview == T_VELOCITY)
            t->preview = NONE;
    }
    if (t->tap_key == k && !down) {
        t->p.division = limit(t->p.division + (k == CORE_BTN_LEFT ? -1 : 1), 0, 7);
        preview(t, T_CLOCK, 0, now);
    }
    t->tap_key = NONE;
    t->down[k] = down;
    if (down || k==PAUSE || (k==SHIFT && t->reset_hold==NONE))
        t->reset_hold=0;
    /* Octave and tempo keys take the row back from the preceding pitch,
     * pulse or division preview. Release must go dark in this scan. */
    if ((k == CORE_BTN_UP || k == CORE_BTN_DOWN) && t->owner==NONE && (down || !t->used[k]))
        t->preview = NONE;
    if (down)
        t->used[k] = 0;
    if (t->reset_mode) {
        if (k==PAUSE && !down) finish_reset(t,now);
        else if (down) {
            if (k==REC && t->owner<32 && t->owner%4==SQ)
                t->used[t->owner]=0;
            t->reset_mode=0;
        }
    }
    if (k == SHIFT && down && (t->menu || t->layer)) {
        if (t->solo) stop(t,out,ctx);
        unbind(t);
        t->menu = t->layer = t->alternate = t->layer_preview = 0;
        t->used[SHIFT] = 1;
        t->preview = NONE;
        return;
    }
    if (bank_button(t, k, down, now, out, ctx))
        return;
    if (k==PAUSE && down && !t->down[REC] && !t->recall_armed && reset_control(t,now)) {
        t->used[k]=1;
        return;
    }
    if (k == SHIFT && !down && !t->used[SHIFT] && !t->layer && !t->recall_armed) {
        t->menu = 1;
        t->preview = NONE;
        unbind(t);
        return;
    }
    if (k>=A && k<A+8 && t->owner<32 && !t->down[REC] && !t->recall_armed &&
        (t->layer || (t->mode && !t->down[SHIFT]))) {
        if (down) shortcut(t,k,now);
        return;
    }
    if (k >= A && k < A + 8 && (t->layer || t->menu || t->down[SHIFT])) {
        if (t->recall_armed || (t->down[SHIFT] && t->used[SHIFT]))
            t->used[k] = 1;
        else
            choose_layer(t, k, down, now);
        return;
    }
    if (down) {
        if (k < 32) {
            pad(t, k, now);
            return;
        }
        if (k >= A && k < A + 8) {
            arrow(t, k - A, now);
            return;
        }
        int sq = find_key(t, SQ, 0);
        if (k == PLAY) {
            if (sq >= 0) {
                t->used[sq] = 1;
                unbind(t);
                if (t->clip_ok)
                    t->p.steps[sq / 4] = t->clip;
                t->preview = NONE;
            } else if (!t->running)
                start(t, now, true, out, ctx);
        } else if (k == REC || k == PAUSE) {
            if (t->down[REC] && t->down[PAUSE]) {
                t->random = 1;
                t->picked = 0;
                t->used[REC] = t->used[PAUSE] = 1;
                if (t->pending < 8)
                    sq = 4 * t->pending + SQ;
                if (sq >= 0)
                    command(t, (unsigned)sq, now);
            } else if (k == REC) {
                if (sq >= 0)
                    command(t, (unsigned)sq, now);
                else {
                    int key = find_key(t, M, 0);
                    if (key < 0)
                        key = find_key(t, S, 0);
                    if (key >= 0)
                        command(t, (unsigned)key, now);
                }
            }
        }
        return;
    }
    if (t->pending < 8 && (k == REC || k == 4u * t->pending + SQ)) {
        t->clip = t->pending_step;
        t->clip_ok = 1;
        t->pending = NONE;
    }
    if (k == REC || k == PAUSE) {
        if (t->random) {
            t->random = 0;
            if (!t->picked)
                randomize(t, NONE);
        } else if (!t->used[k]) {
            if (k == REC)
                start(t, now, false, out, ctx);
            else
                stop(t, out, ctx);
        }
    } else if (k < 32) {
        if (k == t->owner) {
            if (!t->moved)
                t->preview = NONE;
            unbind(t);
        }
        if (!t->used[k]) {
            TStep *s = &t->p.steps[k / 4];
            if (k % 4 == SQ)
                select_stage(t, k / 4, now, out, ctx);
            else if (k % 4 == M)
                s->mute ^= 1;
            else if (k % 4 == S || k % 4 == R) {
                unsigned mode = k % 4 == S ? T_HOLD : T_REPEAT;
                s->mode = s->mode == mode ? T_ONCE : (uint8_t)mode;
                if (s->mode != T_REPEAT)
                    s->ratchet = 1;
            }
        }
    }
}

void haspe_event(Haspe *t, const struct core_event *ev, TWrite out, void *ctx)
{
    unsigned i = ev->index;
    uint32_t now = ev->t_us;
    /* Ignore resting faders until they actually pick up gate or velocity. */
    if (ev->type == CORE_EV_ENCODER || now-t->tap_at >= 350000u)
        t->tap_key = NONE;
    /* Check on ticks and before the release, including timer wrap. */
    if (t->reset_hold && now-t->pause_at>=2000000u) {
        if (t->reset_hold==NONE)
            reset_steps(t,NONE,false,out,ctx);
        else if (t->layer==t->reset_hold)
            reset_layer(t,NONE,now);
        t->reset_hold=0;
    }
    switch (ev->type) {
    case CORE_EV_BUTTON:
        button(t, i, ev->value != 0, now, out, ctx);
        break;
    case CORE_EV_ENCODER:
        if (i < 8 && ev->value)
            encoder(t, i, ev->value, now);
        break;
    case CORE_EV_FADER:
        if (i < 8 && ev->value >= 0 && ev->value <= CORE_FADER_MAX) {
            /* The entire throw is one octave. Pitch IDs are 1..13, C to C. */
            int scaled = ev->value * 12;
            uint8_t v = 1 + (scaled + CORE_FADER_MAX / 2) / CORE_FADER_MAX;
            /* Initial readings establish pickup without overwriting a preset. */
            unsigned mode = haspe_expression(t);
            unsigned mask = 1u << i;
            if (t->fader_ready & mask) {
                if (mode) {
                    /* A resting strip can send tiny excursions while a different
                     * strip moves. Accumulate travel against its starting point.
                     * Once picked up, keep full 1-unit expression resolution. */
                    int travel = (int)ev->value - t->fader_anchor[i];
                    if (!(t->expression_active & mask) && travel > -320 && travel < 320)
                        break;
                    t->tap_key = NONE;
                    t->expression_active |= mask;
                    /* Use the whole ADC range, before the 13 pitch bins. */
                    unsigned scale = mode == T_GATE ? 100 : 126;
                    unsigned n = (ev->value * scale + CORE_FADER_MAX / 2) / CORE_FADER_MAX;
                    if (mode == T_GATE)
                        t->p.steps[i].gate = n;
                    else
                        t->p.steps[i].velocity = n + 1;
                    t->last_fader=i+1;
                    t->expression_moved |= mask;
                    preview(t, mode, i, now);
                } else if (!(t->expression_moved & mask) ||
                           now - t->expression_released >= 120000u) {
                    /* Consume trailing filtered ADC samples on release. Always
                     * track the physical position, even while pitch is disarmed. */
                    t->expression_moved &= ~mask;
                    /* Schmitt trigger around each pitch boundary. Require 288
                     * counts beyond the midpoint to leave the current bin.
                     * Large moves still reach their destination in one scan. */
                    int distance = scaled - (t->fader[i] - 1) * CORE_FADER_MAX;
                    const int threshold = CORE_FADER_MAX / 2 + 12 * 288;
                    if (distance >= -threshold && distance <= threshold)
                        v = t->fader[i];
                    if (v != t->fader[i]) {
                        t->p.steps[i].note = v;
                        preview(t, T_PITCH, i, now);
                    }
                }
            }
            t->fader_anchor[i] = ev->value;
            t->fader[i] = v;
            t->fader_ready |= mask;
        }
        break;
    default:
        break;
    }
    tick(t, now, out, ctx);
}

static bool flash(uint32_t elapsed, uint32_t span, unsigned hits)
{
    return span && ((elapsed % span) * hits) % span < span / 2;
}

/* Fast attack, curved fall, then a quiet final quarter. The scan driver
 * dithers these levels over the physical 500 Hz LED frames. */
static uint8_t attack_light(const Haspe *t, uint32_t now)
{
    static const uint8_t levels[16] = {8, 8, 8, 7, 7, 6, 5, 4, 3, 2, 1, 1, 0, 0, 0, 0};
    uint32_t elapsed = now - t->flash_at;
    if (elapsed >= t->flash_span)
        return 0;
    return levels[elapsed * 16u / t->flash_span];
}

/* Fill each of the eight LEDs through all eight scan brightness levels
 * before starting the next one. Position zero is fully dark. */
static void meter(uint8_t *row, unsigned value, unsigned max)
{
    int fill = (64 * value + max / 2) / max;
    for (unsigned j = 0; j < 8; j++, fill -= 8)
        row[j] = limit(fill, 0, 8);
}
static void show_pitch(uint8_t *row, unsigned n)
{
    if (n)
        row[pitch_light[n] - 1] = (n == 2 || n == 4 || n == 7 || n == 9 || n == 11) ? 1 : 8;
}

void haspe_draw(Haspe *t, uint32_t now)
{
    uint8_t *l = t->light;
    memset(l, 0, CORE_LEDS);
    /* The encoder row is a dedicated playhead. Never multiplex it with edit feedback. */
    if ((t->running || t->solo) && t->active < 8)
        l[CORE_LED_ENC(t->active)] = 2 + (attack_light(t, now) * 6u + 4u) / 8u;
    else if (!t->running && t->sounding)
        l[CORE_LED_ENC(t->audition)] = attack_light(t, now);
    for (unsigned i = 0; i < 8; i++) {
        const TStep *s = &t->p.steps[i];
        if (t->live_skip & (1u << i))
            l[i * 4 + M] = 2;
        else if (!skipped(t, i)) {
            if (muted(&t->p, i))
                l[i * 4 + M] = 8;
            if (s->mode == T_HOLD)
                l[i * 4 + S] = 8;
            if (s->mode == T_REPEAT)
                l[i * 4 + R] = 8;
            if (s->ratchet > 1 && (t->running || t->solo) && t->active == i &&
                (!t->flash_span || !flash(now - t->pulse_at, t->length, t->hits)))
                l[i * 4 + R] = 0;
        }
        if (t->jump == i)
            l[4 * i + SQ] = 8;
        unsigned base = 4*i;
        for (unsigned k=base; k<base+4; k++)
            if (t->down[k])
                l[k] = 8;
        /* A held modifier or a blinking S loop marker owns the pair. */
        if (t->down[base+S] || (t->anchor==i && t->row==S))
            l[base+R] = 0;
        else if (t->down[base+R])
            l[base+S] = 0;
    }
    l[PLAY] = t->running ? 8 : t->solo ? 2 : 0;
    l[PAUSE] = t->reset_hold ? (((now-t->pause_at)/125000u)&1 ? 0 : 8) : t->running ? 0 : 8;
    l[REC] = t->down[REC] ? 8 : 0;
    l[SHIFT] = t->down[SHIFT] ? 8 : 0;
    if (t->anchor < 8)
        l[REC] = l[4 * t->anchor + t->row] = ((now - t->down_at) / 250000u) & 1 ? 0 : 8;
    if (t->down[SHIFT] && !t->layer && !t->used[SHIFT]) {
        unsigned mask = bank_mask(t->bank);
        for (unsigned j = 0; j < 8; j++) {
            unsigned key = 4 * j + SQ;
            l[key] = t->down[key] || j == t->user_slot ? 8 : (mask & (1u << j) ? 3 : 0);
        }
    }
    if (t->recall_armed) {
        unsigned on = ((now - t->bank_at) / 250000u) & 1 ? 0 : 8;
        l[SHIFT] = l[t->recall_armed==2 ? PAUSE : PLAY] = on;
        for (unsigned j = 0; j < 8; ++j)
            l[4*j + SQ] = (t->recall_armed==2 || (bank_mask(t->bank) & (1u << j))) ? on : 0;
    }
    if (t->bank_feedback) {
        uint32_t elapsed = now - t->bank_at;
        if (elapsed >= 600000u)
            t->bank_feedback = BANK_IDLE;
        else if (t->bank_feedback == BANK_ERROR) {
            for (unsigned j = 0; j < 8; j++)
                l[j * 4 + SQ] = (elapsed / 100000u) & 1 ? 0 : 8;
        } else {
            unsigned level =
                t->bank_feedback == BANK_LOADED ? 8 : (((elapsed / 150000u) & 1) ? 0 : 8);
            l[t->bank_slot * 4 + SQ] = level;
            if (t->bank_feedback == BANK_SAVED)
                l[REC] = level;
        }
    }
    if (t->menu) {
        l[SHIFT] = 8;
        for (unsigned j=0;j<8;j++)
            l[A+j]=2;
        return;
    }
    if (t->layer) {
        unsigned k = t->layer - 1;
        /* Paired secondary pages use two short blinks. */
        unsigned phase = ((now-t->layer_at)/125000u) & 7u;
        bool second = k==L_ROOT || k==L_STRUM || k==L_OCT || k==L_GCURVE || k==L_VCURVE;
        unsigned bright = second ? (phase==0 || phase==2 ? 8 : 0) : ((phase & 2) ? 0 : 8);
        if (!t->running && !t->solo && !t->sounding)
            for (unsigned j = 0; j < 8; j++) {
                unsigned v = layer_value(&t->p.steps[j], k);
                if (bipolar(k)) v = v < 100 ? 100-v : v-100;
                l[CORE_LED_ENC(j)] = k < L_CHORD || k >= L_STRUM ? (v * 8 + 99) / 100 :
                                     k == L_ROOT ? (v * 8 + 10) / 11 : v;
            }
        l[SHIFT] = bright;
        /* Give the arrow row to the edited value, then resume the reminder. */
        if (t->layer_preview && now - t->preview_at < 1800000u) {
            unsigned v = layer_value(&t->p.steps[t->target], k);
            if (k == L_ROOT)
                show_pitch(l + A, v + 1);
            else if (bipolar(k)) {
                int amount = (int)v - 100;
                unsigned fill = ((amount < 0 ? -amount : amount) * 32 + 50) / 100;
                for (int j = 0; j < 4; j++)
                    l[A + (amount < 0 ? 3-j : 4+j)] = limit((int)fill - 8*j, 0, 8);
            } else if (k == L_VEL || k == L_GATE || k >= L_STRUM)
                meter(l + A, v, 100);
            else if (v)
                l[A + (k < L_CHORD ? (v * 8 - 1) / 100 : v - 1)] = 8;
        } else {
            t->layer_preview = 0;
            l[t->layer_key] = bright;
        }
        return;
    }
    if (t->preview != NONE && t->owner == NONE && now - t->preview_at >= 1800000u)
        t->preview = NONE;
    unsigned mode = t->preview, i = t->target;
    if (haspe_expression(t))
        mode = haspe_expression(t);
    if (mode == NONE) {
        for (unsigned j = 0; j < 8; j++)
            if (t->down[A + j])
                l[A + j] = 8;
        return;
    }
    const TStep *s = &t->p.steps[i];
    switch (mode) {
    case T_RATCHET: {
        bool live = t->running && t->active == i;
        if (live && !t->flash_span) break;
        if (flash(now - (live ? t->pulse_at : t->preview_at), live ? t->length : t->preview_span,
                  live ? t->hits : s->ratchet))
            for (unsigned j = 0; j < s->ratchet; j++)
                l[A + j] = 8;
        break;
    }
    case T_PULSES:
        for (unsigned j = 0; j < s->pulses; j++)
            l[A + j] = 8;
        break;
    case T_DIVISION: {
        unsigned n=position(rate_by_key,s->div ? s->div : t->p.division+1);
        l[A+n/4]=brightness[n%4];
        break;
    }
    case T_OCTAVE:
        l[A + (s->oct ? s->oct - 1 : t->p.octave)] = 8;
        break;
    case T_CHANCE: {
        unsigned v = layer_value(s,L_NOTE);
        if (t->owner<32 && t->pick_key!=NONE)
            l[t->pick_key]=brightness[t->pick_count];
        else if (v) l[A+(v*8-1)/100] = 8;
        break;
    }
    case T_PITCH:
        show_pitch(l + A, s->note);
        break;
    case T_CLOCK:
    case T_DIR:
        l[A + (mode == T_CLOCK ? t->p.division : t->p.direction)] = 8;
        break;
    case T_PRESET:
        l[A + t->preset] = 8;
        break;
    case T_GATE:
    case T_VELOCITY:
        if (t->preview == mode) {
            if (mode == T_GATE)
                meter(l + A, s->gate, 100);
            else
                meter(l + A, s->velocity - 1, 126);
        }
        break;
    }
}
bool haspe_awake(const Haspe *t)
{
    return t->menu || t->recall_armed || t->layer || t->running || t->sounding || t->bank_feedback || t->preview != NONE ||
           t->down[CORE_BTN_LEFT] || t->down[CORE_BTN_RIGHT];
}

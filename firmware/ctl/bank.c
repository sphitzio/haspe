/* HSP1–3. Little endian, explicit integer fields. Each record contains the WHOLE
 * bank, including its last saved slot. The last page carries the CRC. Only
 * the sector opposite the most recent good record may ever be erased. */
#include "bank.h"
#include "cfgbin.h"
#include "statestore.h"
#include <string.h>
#include <stddef.h>

/* Only copy the fixed 9-byte HSP1 prefix. Never serialize padding or
 * extensions. Fail the build if the in-memory struct layout ever changes. */
_Static_assert(offsetof(TStep,note)==0 && offsetof(TStep,pulses)==1 &&
               offsetof(TStep,mode)==2 && offsetof(TStep,mute)==3 &&
               offsetof(TStep,ratchet)==4 && offsetof(TStep,div)==5 &&
               offsetof(TStep,oct)==6 && offsetof(TStep,gate)==7 &&
               offsetof(TStep,velocity)==8 && offsetof(TStep,mod)==9, "HSP1 step prefix");

enum { GEN = 4, MASK = 8, LAST = 9, SOUND = 12, CRC = TB_RECORD - 4 };
/* HSP3 keeps HSP1 and HSP2 fields in place. The spare bytes in unit 1
 * hold two slots of 8 x 5 additions and unit 2 holds the other six. */
enum { EX1 = SOUND + TB_SLOTS * TB_PATTERN, EX2 = TB_RECORD + 512 };
_Static_assert(EX1 + 80 <= CRC && EX2 + 240 <= 2 * TB_RECORD - 4, "HSP3 fits");
static unsigned extension(unsigned slot)
{
    return slot < 2 ? EX1 + slot * 40 : EX2 + (slot - 2) * 40;
}
static bool good_extra(const uint8_t *v)
{
    return v[0] <= 11 && (unsigned)((int8_t)v[1]+100) <= 200 && v[2] <= 100 &&
           (unsigned)((int8_t)v[3]+100) <= 200 && (unsigned)((int8_t)v[4]+100) <= 200;
}
_Static_assert(STATESTORE_END == TB_AT && TB_END <= 0x41000u, "isolated bank");
_Static_assert(SOUND + TB_SLOTS * TB_PATTERN <= CRC, "bank fits snapshot");
_Static_assert(TB_PER_SECTOR == 5 && TB_PATTERN == 8 * 9 + 12, "HSP1 layout");

static void put32(uint8_t *v, uint32_t n)
{
    for (unsigned i = 0; i < 4; i++)
        v[i] = (uint8_t)(n >> (i * 8));
}
static uint32_t get32(const uint8_t *v)
{
    return v[0] | ((uint32_t)v[1] << 8) | ((uint32_t)v[2] << 16) | ((uint32_t)v[3] << 24);
}
static void encode(uint8_t *d, const TPattern *p)
{
    put32(d, p->seed);
    d[4] = (uint8_t)p->bpm;
    d[5] = (uint8_t)(p->bpm >> 8);
    d[6] = p->direction;
    d[7] = p->octave;
    d[8] = p->division;
    d[9] = p->loop;
    d[10] = p->first;
    d[11] = p->last;
    for (unsigned i = 0; i < 8; i++)
        memcpy(d + 12 + i*9, &p->steps[i], 9);
}
static bool decode(const uint8_t *d, TPattern *p)
{
    unsigned bpm = d[4] + 256u * d[5];
    if (bpm < 30 || bpm > 300 || d[6] > T_WALK || d[7] > 7 || d[8] > 7 || d[9] > T_SKIP ||
        d[10] > 7 || d[11] > 7)
        return false;
    for (unsigned i = 0; i < 8; i++) {
        const uint8_t *q = d + 12 + i * 9;
        if (q[0] > 13 || q[1] > 8 || q[2] > T_HOLD || q[3] > 1 || !q[4] || q[4] > 8 || q[5] > 32 ||
            q[6] > 8 || q[7] > 100 || !q[8] || q[8] > 127)
            return false;
    }
    if (!p)
        return true;
    p->seed = get32(d);
    p->bpm = bpm;
    p->direction = d[6];
    p->octave = d[7];
    p->division = d[8];
    p->loop = d[9];
    p->first = d[10];
    p->last = d[11];
    memset(p->steps, 0, sizeof p->steps);
    for (unsigned i = 0; i < 8; i++) {
        TStep *s = &p->steps[i];
        memcpy(s, d + 12 + i*9, 9);
        /* Legacy pitch zero becomes a muted C only in the loaded pattern.
         * Keep the stored record and its other slots byte-for-byte intact. */
        if (!s->note) s->note = s->mute = 1;
    }
    return true;
}
/* HSP2 extends HSP1 with 8 stages x 8 bytes per slot. Two contiguous
 * record units, one CRC on the last page. Never span an erase boundary. */
static bool mod_valid(const uint8_t *v)
{
    for (unsigned j = 0; j < 64; ++j)
        if (v[j] > (j % 8 >= L_CHORD ? 8 : 100))
            return false;
    return true;
}
static bool valid(const uint8_t *d, unsigned bytes)
{
    unsigned check = bytes - 4;
    if (d[3] == '3')
        for (unsigned i = 0; i < 64; ++i)
            if (!good_extra(d + extension(i/8) + 5*(i%8)))
                return false;
    if (d[3]!='3')
        for (unsigned i=0;i<8;++i)
            if (d[MASK] & (1u<<i))
                for (unsigned j=0;j<8;++j)
                    if (d[SOUND+i*TB_PATTERN+12+9*j+5]>8) return false;
    if (!get32(d + GEN) || d[LAST] >= TB_SLOTS ||
        !(d[MASK] & (1u << d[LAST])) || get32(d + check) != cfgbin_crc32(0, d, check))
        return false;
    for (unsigned i = 0; i < TB_SLOTS; i++)
        if ((d[MASK] & (1u << i)) && (!decode(d + SOUND + i * TB_PATTERN, NULL) ||
             (bytes > TB_RECORD && !mod_valid(d + TB_RECORD + i * 64))))
            return false;
    return true;
}
static bool blank(const uint8_t *d, unsigned len)
{
    for (unsigned i = 0; i < len; i++)
        if (d[i] != 255)
            return false;
    return true;
}
static uint32_t address(unsigned sector, unsigned index)
{
    return TB_AT + sector * CFGSTORE_SECTOR + index * TB_RECORD;
}
void bank_open(HaspeBank *b, const struct cfgstore_flash *io)
{
    memset(b, 0, sizeof *b);
    b->io = io;
    for (unsigned s = 0; s < 2; s++) {
        for (unsigned i = 0; i <= TB_PER_SECTOR; i++) {
            unsigned len = i == TB_PER_SECTOR ? CFGSTORE_SECTOR - i * TB_RECORD : TB_RECORD;
            if (!io->read(io->ctx, address(s, i), b->work, len)) {
                b->locked = true;
                continue;
            }
            if (blank(b->work, len))
                continue;
            if (i == TB_PER_SECTOR) {
                b->locked = true;
                continue;
            }
            b->next[s] = i + 1;
            /* Refuse an occupied region belonging to another format. */
            if (!memcmp(b->work, "HSP2", 4) || !memcmp(b->work, "HSP3", 4)) {
                ++i;
                if (i >= TB_PER_SECTOR ||
                    !io->read(io->ctx, address(s, i), b->work + TB_RECORD, TB_RECORD)) {
                    b->locked = true;
                    continue;
                }
                b->next[s] = i + 1;
                len += TB_RECORD;
            } else if (memcmp(b->work, "HSP1", 4)) {
                b->locked = true;
                continue;
            }
            if (valid(b->work, len) && get32(b->work + GEN) > get32(b->saved + GEN)) {
                memset(b->saved, 0, sizeof b->saved);
                memcpy(b->saved, b->work, len);
                /* Ignore unassigned extension bytes in old records. */
                if (b->saved[3] != '3') {
                    memset(b->saved + EX1, 0, 80);
                    memset(b->saved + EX2, 0, 240);
                }
                b->sector = s;
            }
        }
    }
}
unsigned bank_mask(const HaspeBank *b)
{
    return b ? b->saved[MASK] : 0;
}
unsigned bank_last(const HaspeBank *b)
{
    return bank_mask(b) ? b->saved[LAST] : TB_SLOTS;
}
bool bank_load(const HaspeBank *b, unsigned slot, TPattern *p)
{
    if (slot >= TB_SLOTS || !(bank_mask(b) & (1u << slot)) ||
        !decode(b->saved + SOUND + slot * TB_PATTERN, p))
        return false;
    if (p && b->saved[3] != '1')
        for (unsigned j = 0; j < 8; ++j) {
            memcpy(p->steps[j].mod, b->saved + TB_RECORD + slot * 64 + j * 8, 8);
            memcpy(p->steps[j].mod + L_ROOT, b->saved + extension(slot) + j * 5, 5);
        }
    return true;
}
bool bank_save(HaspeBank *b, unsigned slot, const TPattern *p)
{
    if (!b || b->locked || slot >= TB_SLOTS || get32(b->saved + GEN) == UINT32_MAX)
        return false;
    uint8_t *d = b->work;
    memcpy(d, b->saved, sizeof b->saved);
    uint8_t *v = d + TB_RECORD + slot * 64;
    for (unsigned j = 0; j < 8; ++j) {
        memcpy(v + j * 8, p->steps[j].mod, 8);
        const uint8_t *m = p->steps[j].mod;
        if (!good_extra(m + L_ROOT))
            return false;
        memcpy(d + extension(slot) + j * 5, m + L_ROOT, 5);
    }
    if (!mod_valid(v))
        return false;
    unsigned units = 1;
    for (unsigned i = 0; i < 512; i++)
        if (d[TB_RECORD + i])
            units = 2;
    bool extended = false;
    for (unsigned i = 0; i < 320; ++i)
        if (d[i < 80 ? EX1+i : EX2+i-80])
            extended = true;
    encode(d + SOUND + slot * TB_PATTERN, p);
    for (unsigned i=0; i<TB_SLOTS; ++i)
        if (i==slot || (d[MASK] & (1u<<i)))
            for (unsigned j=0;j<8;++j)
                if (d[SOUND+i*TB_PATTERN+12+9*j+5]>8) extended=true;
    if (extended)
        units = 2;
    unsigned bytes = units * TB_RECORD, check = bytes - 4;
    memcpy(d, extended ? "HSP3" : units == 2 ? "HSP2" : "HSP1", 4);
    if (units == 2)
        put32(d + CRC, 0);
    d[MASK] |= 1u << slot;
    d[LAST] = slot;
    if (!decode(d + SOUND + slot * TB_PATTERN, NULL))
        return false;
    if (!memcmp(b->saved, d, check))
        return true;
    put32(d + GEN, get32(d + GEN) + 1);
    put32(d + check, cfgbin_crc32(0, d, check));
    b->writing = true;
    unsigned s = b->sector;
    const struct cfgstore_flash *io = b->io;
    if (b->next[s] + units > TB_PER_SECTOR) {
        s ^= 1u;
        if (b->next[s]) {
            if (!io->erase(io->ctx, address(s, 0)))
                goto fail;
            /* Some flash drivers report success before checking the erase. */
            for (unsigned j = 0; j < CFGSTORE_SECTOR; j += 64) {
                uint8_t check[64];
                if (!io->read(io->ctx, address(s, 0) + j, check, sizeof check) ||
                    !blank(check, sizeof check))
                    goto fail;
            }
        }
        b->next[s] = 0;
    }
    uint32_t at = address(s, b->next[s]);
    for (unsigned j = 0; j < bytes; j += CFGSTORE_PAGE) {
        if (!io->program(io->ctx, at + j, d + j, CFGSTORE_PAGE))
            goto fail;
    }
    for (unsigned j = 0; j < bytes; j += 64) {
        uint8_t back[64];
        if (!io->read(io->ctx, at + j, back, sizeof back) || memcmp(back, d + j, sizeof back))
            goto fail;
    }
    b->sector = s;
    b->next[s] += units;
    memcpy(b->saved, d, bytes);
    if (units == 1) memset(b->saved + TB_RECORD, 0, TB_RECORD);
    b->writing = false;
    return true;
fail:
    b->writing = false;
    b->locked = true; /* Do not retry an ambiguous flash operation until a reboot scans it. */
    return false;
}

/* USB panel monitor HSM1. Exactly one request outstanding. On this single-core
 * controller only ctl writes the frame, after drawing LEDs. The USB task copies
 * a completed frame and requests the next one. Neither task waits for the other. */
void panel_capture(PanelMailbox *box, const Haspe *t, uint32_t now)
{
    if (!box->requested)
        return;
    __asm__ volatile("" ::: "memory");
    uint8_t *d = box->frame;
    memcpy(d, "HSM1", 4);
    encode(d + 4, &t->p);
    d[88] = t->running || t->solo;
    d[89] = t->active;
    d[90] = t->shown_sub;
    d[91] = t->jump;
    d[92] = t->preset;
    d[93] = t->user_slot;
    d[94] = (uint8_t)bank_mask(t->bank);
    d[95] = t->bank_feedback;
    d[96] = t->bank_slot;
    d[97] = haspe_expression(t) ? haspe_expression(t) : t->mode;
    d[98] = t->target;
    d[99] = t->preview;
    d[100] = t->anchor;
    d[101] = t->row;
    memset(d + 102, 0, 6);
    for (unsigned k = 0; k < CORE_BUTTONS; ++k)
        if (t->down[k])
            d[102 + k / 8] |= (uint8_t)(1u << (k % 8));
    memcpy(d + 108, t->light, CORE_LEDS);
    memcpy(d + 161, t->fader, 8);
    d[169] = t->fader_ready;
    d[170] = t->layer;
    for (unsigned i = 0; i < 8; ++i)
        d[171+i] = t->layer ? layer_value(&t->p.steps[i], t->layer - 1) :
                    (t->mode == T_CHANCE || t->preview == T_CHANCE) ? layer_value(&t->p.steps[i], L_NOTE) : 0;
    d[179] = t->recall_armed==2 ? 4 : t->recall_armed ? 2 : t->menu ? 3 : (t->solo ? 5 : 0) + haspe_all(t);
    d[180] = t->layer ? t->layer_key : 255;
    box->at = now;
    __asm__ volatile("" ::: "memory");
    box->requested = 0;
}

unsigned panel_read(PanelMailbox *box, uint8_t *out, uint32_t now)
{
    if (box->requested)
        return 0;
    __asm__ volatile("" ::: "memory");
    unsigned n = 0;
    if (box->frame[0] && now - box->at < 150000u) {
        n = sizeof box->frame;
        memcpy(out, box->frame, n);
    }
    __asm__ volatile("" ::: "memory");
    box->requested = 1;
    return n;
}

#ifndef HASPE_BANK_H
#define HASPE_BANK_H
#include "haspe.h"
#include "cfgstore.h"

/* Eight user patterns per snapshot. Five snapshots fit per 4 KiB sector. */
#define TB_AT 0x37000u
#define TB_END (TB_AT + 2u * CFGSTORE_SECTOR)
#define TB_SLOTS 8u
#define TB_PATTERN 84u
#define TB_RECORD (3u * CFGSTORE_PAGE)
#define TB_PER_SECTOR (CFGSTORE_SECTOR / TB_RECORD)

typedef struct HaspeBank {
    const struct cfgstore_flash *io;
    uint8_t saved[2 * TB_RECORD], work[2 * TB_RECORD];
    uint8_t sector, next[2];
    bool locked;
    volatile bool writing;
} HaspeBank;
void bank_open(HaspeBank *b, const struct cfgstore_flash *io);
bool bank_save(HaspeBank *b, unsigned slot, const TPattern *pattern);
bool bank_load(const HaspeBank *b, unsigned slot, TPattern *pattern);
unsigned bank_last(const HaspeBank *b);
unsigned bank_mask(const HaspeBank *b);
void haspe_attach(Haspe *t, HaspeBank *b);
enum { PANEL_LEGACY = 170, PANEL_LAYERS = 179, PANEL_BYTES = 181 };
typedef struct {
    uint32_t at;
    uint8_t frame[PANEL_BYTES];
    volatile uint8_t requested;
} PanelMailbox;
void panel_capture(PanelMailbox *box, const Haspe *t, uint32_t now);
unsigned panel_read(PanelMailbox *box, uint8_t *out, uint32_t now);
#endif

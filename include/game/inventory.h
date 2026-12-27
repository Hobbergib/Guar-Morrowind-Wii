/*
 * inventory.h - the game's side of who has what (world/itemstore.h): the
 * pack's items and the memory for them, what talks ask about the player's
 * things, and the "items" console command, which lists someone's. The window
 * for the player's comes with Phase 10.
 *
 * Memory: MEM2, once at start-up: pack/items.bin (441 KB for the game) and
 * 336 KB for what changes hands.
 */
#ifndef GUAR_GAME_INVENTORY_H
#define GUAR_GAME_INVENTORY_H

/* During start-up, after gamedata_init(). Without items in the pack nobody
 * has anything, and the log says so. */
void inventory_init(void);

/* A new world: everyone has what their record says. */
void inventory_clear(void);

/* How many of an item the player has. */
int inventory_count(const char *id);

#endif

#ifndef DND_SAVE_H
#define DND_SAVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dungeon.h"

enum { BESTIARY_CAPACITY = 32, SAVE_SLOTS = 8 };

/* 图鉴按首次遇到顺序记录怪物。 */
typedef struct {
    const Character *entries[BESTIARY_CAPACITY];
    size_t count;
} Bestiary;

typedef struct {
    bool cleared;
    bool chest_opened;
} RoomState;

/* 一局探险的完整状态，也是存档单位。 */
typedef struct {
    Party party;
    RoomState rooms[ROOM_COUNT];
    size_t room_id;
    int floor_number;
    int max_floor;
    int slot;             /* 1..SAVE_SLOTS，当前使用的存档栏位 */
    uint32_t random_state; /* 战斗随机数状态，续档时接着用 */
    LootLedger ledger;
    Bestiary bestiary;
} GameState;

bool save_exists(int slot);
bool save_any_exists(void);
bool save_write(const GameState *game);
bool save_read(int slot, GameState *game);
void save_clear(int slot);
int save_latest_slot(void);

#endif

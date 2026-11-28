#include "save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static void slot_path(int slot, char *buffer, size_t size)
{
    snprintf(buffer, size, "dnd_save%d.txt", slot);
}

bool save_exists(int slot)
{
    if (slot < 1 || slot > SAVE_SLOTS) {
        return false;
    }
    char path[64];
    slot_path(slot, path, sizeof(path));
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        return false;
    }
    fclose(file);
    return true;
}

bool save_any_exists(void)
{
    for (int slot = 1; slot <= SAVE_SLOTS; ++slot) {
        if (save_exists(slot)) {
            return true;
        }
    }
    return false;
}

/* 先写临时文件再替换，避免写到一半时崩溃留下坏档。 */
static bool commit_save(const char *path, const char *temp, FILE *file)
{
    if (fflush(file) != 0) {
        fclose(file);
        remove(temp);
        return false;
    }
    if (fclose(file) != 0) {
        remove(temp);
        return false;
    }
    remove(path);
    if (rename(temp, path) != 0) {
        remove(temp);
        return false;
    }
    return true;
}

bool save_write(const GameState *game)
{
    if (game->slot < 1 || game->slot > SAVE_SLOTS) {
        return false;
    }
    char path[64];
    char temp[80];
    slot_path(game->slot, path, sizeof(path));
    snprintf(temp, sizeof(temp), "%s.tmp", path);

    FILE *file = fopen(temp, "w");
    if (file == NULL) {
        return false;
    }
    fprintf(file, "DNDSAVE 3\n");
    fprintf(file, "progress %zu %d %d\n",
            game->room_id, game->floor_number, game->max_floor);
    fprintf(file, "random %u\n", (unsigned)game->random_state);
    for (size_t index = 0; index < PARTY_SIZE; ++index) {
        fprintf(file, "member %zu %d %d\n", index,
                game->party.members[index].hp, game->party.members[index].sp);
    }
    for (size_t index = 0; index < ROOM_COUNT; ++index) {
        fprintf(file, "room %zu %d %d\n", index,
                game->rooms[index].cleared ? 1 : 0,
                game->rooms[index].chest_opened ? 1 : 0);
    }
    for (size_t index = 0; index < game->ledger.count; ++index) {
        fprintf(file, "loot %s %d\n",
                game->ledger.items[index].name, game->ledger.items[index].value);
    }
    for (size_t index = 0; index < game->bestiary.count; ++index) {
        fprintf(file, "monster %s\n", game->bestiary.entries[index]->name);
    }
    return commit_save(path, temp, file);
}

bool save_read(int slot, GameState *game)
{
    if (slot < 1 || slot > SAVE_SLOTS) {
        return false;
    }
    char path[64];
    slot_path(slot, path, sizeof(path));
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        return false;
    }

    memset(game, 0, sizeof(*game));
    if (!party_init(&game->party) ||
        !loot_init(&game->ledger, dungeon_loot_capacity(dungeon_map()))) {
        fclose(file);
        return false;
    }
    game->slot = slot;

    char line[256];
    if (fgets(line, sizeof line, file) == NULL || strncmp(line, "DNDSAVE", 7) != 0) {
        loot_destroy(&game->ledger);
        fclose(file);
        return false;
    }

    while (fgets(line, sizeof line, file) != NULL) {
        size_t index;
        int first;
        int second;
        unsigned random_value;
        char name[128];
        if (sscanf(line, "progress %zu %d %d", &index, &first, &second) == 3) {
            game->room_id = index;
            game->floor_number = first;
            game->max_floor = second;
        } else if (sscanf(line, "random %u", &random_value) == 1) {
            game->random_state = (uint32_t)random_value;
        } else if (sscanf(line, "member %zu %d %d", &index, &first, &second) == 3) {
            if (index < PARTY_SIZE) {
                game->party.members[index].hp = first;
                game->party.members[index].sp = second;
            }
        } else if (sscanf(line, "room %zu %d %d", &index, &first, &second) == 3) {
            if (index < ROOM_COUNT) {
                game->rooms[index].cleared = first != 0;
                game->rooms[index].chest_opened = second != 0;
            }
        } else if (sscanf(line, "loot %127s %d", name, &first) == 2) {
            const LootItem *item = dungeon_find_loot(name);
            if (item != NULL) {
                loot_collect(&game->ledger, item, 1);
            }
        } else if (sscanf(line, "monster %127s", name) == 1) {
            const Character *monster = dungeon_find_monster(name);
            if (monster != NULL && game->bestiary.count < BESTIARY_CAPACITY) {
                game->bestiary.entries[game->bestiary.count++] = monster;
            }
        }
    }
    fclose(file);
    return true;
}

void save_clear(int slot)
{
    if (slot < 1 || slot > SAVE_SLOTS) {
        return;
    }
    char path[64];
    slot_path(slot, path, sizeof(path));
    remove(path);
}

int save_latest_slot(void)
{
    int latest = 0;
    time_t best = 0;
    for (int slot = 1; slot <= SAVE_SLOTS; ++slot) {
        char path[64];
        slot_path(slot, path, sizeof(path));
        struct stat info;
        if (stat(path, &info) == 0 && (latest == 0 || info.st_mtime >= best)) {
            best = info.st_mtime;
            latest = slot;
        }
    }
    return latest;
}

#include "dungeon.h"
#include "save.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#endif

typedef enum {
    GAME_QUIT,
    GAME_VICTORY,
    GAME_DEFEAT,
    GAME_ERROR
} GameResult;

/*
 * Windows 控制台默认使用本地代码页（简体中文是 936），而源码里的中文是 UTF-8。
 * 这里主动把控制台切成 UTF-8，避免直接双击或从 cmd 启动时显示乱码。
 */
static void console_init(void)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

static size_t console_width(void)
{
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        int width = info.srWindow.Right - info.srWindow.Left + 1;
        if (width > 0) {
            return (size_t)width;
        }
    }
#endif
    return 80;
}

/* 中文在终端里占两列，这里按 UTF-8 字节粗略估算显示宽度。 */
static size_t display_width(const char *text)
{
    size_t width = 0;
    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        unsigned char byte = *cursor;
        if (byte < 0x80) {
            width += 1;
            cursor += 1;
        } else if ((byte >> 5) == 0x6) {
            width += 1;
            cursor += 2;
        } else if ((byte >> 4) == 0xE) {
            width += 2;
            cursor += 3;
        } else {
            width += 2;
            cursor += 4;
        }
    }
    return width;
}

static void print_centered(const char *text, size_t width)
{
    size_t text_width = display_width(text);
    size_t padding = text_width < width ? (width - text_width) / 2 : 0;
    for (size_t index = 0; index < padding; ++index) {
        putchar(' ');
    }
    puts(text);
}

static void print_right(const char *text, size_t width)
{
    size_t text_width = display_width(text);
    size_t padding = text_width < width ? width - text_width : 0;
    for (size_t index = 0; index < padding; ++index) {
        putchar(' ');
    }
    puts(text);
}

/* 编号选项逐行打印，整个选项块的上下由调用方各留一个空行。 */
static void print_option(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
}

static int read_choice(const char *prompt, int minimum, int maximum, int default_choice)
{
    char line[128];
    for (;;) {
        fputs(prompt, stdout);
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL) {
            return -1;
        }
        if (strchr(line, '\n') == NULL && !feof(stdin)) {
            int character;
            do {
                character = getchar();
            } while (character != '\n' && character != EOF);
            puts("输入过长，请重新输入编号。");
            continue;
        }

        char *start = line;
        while (isspace((unsigned char)*start)) {
            ++start;
        }
        if (*start == '\0' && default_choice >= minimum) {
            return default_choice;
        }
        errno = 0;
        char *end;
        long choice = strtol(start, &end, 10);
        if (end != start && errno == 0 && choice >= minimum && choice <= maximum) {
            while (isspace((unsigned char)*end)) {
                ++end;
            }
            if (*end == '\0') {
                return (int)choice;
            }
        }
        puts("请输入有效编号。");
    }
}

static void bestiary_record(Bestiary *bestiary, const Character *monster)
{
    if (bestiary->count >= BESTIARY_CAPACITY) {
        return;
    }
    for (size_t index = 0; index < bestiary->count; ++index) {
        if (strcmp(bestiary->entries[index]->name, monster->name) == 0) {
            return;
        }
    }
    bestiary->entries[bestiary->count++] = monster;
}

static void print_character_stats(const Character *character)
{
    printf("  %s｜普通攻击 %s\n", character->name, damage_type_text(character->damage_type));
    printf("    生命 %d  SP %d  防御 %d  魔抗 %d\n",
           character->hp, character->sp, character->defense, character->magic_resist);
    printf("    力量 %d  速度 %d  魔力 %d  幸运 %d  声望 %d\n",
           character->strength, character->speed, character->magic,
           character->luck, character->reputation);
}

static void show_party_stats(const Party *party)
{
    puts("[人物属性]");
    for (size_t index = 0; index < PARTY_SIZE; ++index) {
        print_character_stats(&party->members[index]);
    }
}

static void show_bestiary(const Bestiary *bestiary)
{
    if (bestiary == NULL || bestiary->count == 0) {
        puts("[怪物图鉴] 还没有遇到过任何怪物。");
        return;
    }
    printf("[怪物图鉴] 已记录 %zu 种\n", bestiary->count);
    for (size_t index = 0; index < bestiary->count; ++index) {
        print_character_stats(bestiary->entries[index]);
    }
}

static void print_loot_entry(const char *label, const LootItem *item)
{
    printf("[%s] %s（价值 %d）\n", label, item->name, item->value);
}

static bool collect_reward(LootLedger *ledger, const DungeonArea *area)
{
    size_t first = ledger->count;
    if (!loot_collect(ledger, area->loot, area->loot_count)) {
        fputs("战利品记录容量不足。\n", stderr);
        return false;
    }
    for (size_t index = first; index < ledger->count; ++index) {
        print_loot_entry("获得", &ledger->items[index]);
    }
    return true;
}

static void show_room(const DungeonRoom *room, const Party *party)
{
    printf("\n[地点] 第 %d 层 · %s\n", room->floor_number, room->name);
    fputs("小队生命", stdout);
    for (size_t index = 0; index < PARTY_SIZE; ++index) {
        printf("  %s %d", party->members[index].name, party->members[index].hp);
    }
    putchar('\n');
    for (size_t index = 0; index < room->area_count; ++index) {
        printf("  区域：%s\n", room->areas[index].name);
    }
}

static int choose_attack_target(const Combat *combat)
{
    puts("可攻击的目标");
    for (size_t index = 0; index < combat->monster_count; ++index) {
        const Character *monster = &combat->monsters[index];
        if (monster->hp > 0) {
            print_option("  %zu. %s（生命 %d）\n", index + 1, monster->name, monster->hp);
        }
    }
    putchar('\n');
    for (;;) {
        int choice = read_choice("攻击目标 > ", 1, (int)combat->monster_count, -1);
        if (choice < 0 || combat->monsters[choice - 1].hp > 0) {
            return choice;
        }
        puts("该目标已经倒地，请重新选择。");
    }
}

static void report_attack(const Character *actor, const Character *target,
                          const AttackResult *attack)
{
    const char *tag = "";
    if (attack->weak && attack->critical) {
        tag = "·弱点·暴击";
    } else if (attack->weak) {
        tag = "·弱点";
    } else if (attack->critical) {
        tag = "·暴击";
    }
    if (attack->healed > 0) {
        printf("\n\n%s吸收了%d点伤害（%s），%s当前剩余血量：%d。\n",
               target->name, attack->healed, damage_type_text(attack->type),
               target->name, target->hp);
    } else {
        printf("\n\n%s对%s造成了%d点伤害（%s%s），%s当前剩余血量：%d。\n",
               actor->name, target->name, attack->damage,
               damage_type_text(attack->type), tag, target->name, target->hp);
    }
    if (attack->recoil > 0) {
        printf("%s被%s的防御反噬，受到%d点伤害，%s当前剩余血量：%d。\n",
               actor->name, target->name, attack->recoil, actor->name, actor->hp);
    }
    if (attack->reflected > 0) {
        printf("%s被%s的魔抗反弹，受到%d点法术伤害，%s当前剩余血量：%d。\n",
               actor->name, target->name, attack->reflected, actor->name, actor->hp);
    }
    if (attack->extra) {
        printf("%s获得追加行动！\n", actor->name);
    }
    putchar('\n');
}

static const Skill *choose_skill(const Character *actor)
{
    if (actor->skill_count == 0) {
        puts("暂时没有可用的技能。");
        return NULL;
    }
    puts("\n[法术]");
    for (size_t index = 0; index < actor->skill_count; ++index) {
        const Skill *skill = &actor->skills[index];
        print_option("  %zu. %s（SP %d）\n", index + 1, skill->name, skill->sp_cost);
    }
    print_option("  0. 返回\n");
    putchar('\n');
    int choice = read_choice("选择技能 > ", 0, (int)actor->skill_count, -1);
    if (choice <= 0) {
        return NULL;
    }
    return &actor->skills[choice - 1];
}

/* 追加行动时把回合交给队友。返回 false 表示没有可交换的队友。 */
static bool choose_teammate(const Combat *combat, size_t actor_id, size_t *target_id)
{
    size_t candidates[PARTY_SIZE];
    size_t count = 0;
    for (size_t index = 0; index < PARTY_SIZE; ++index) {
        if (index != actor_id && combat->party->members[index].hp > 0) {
            candidates[count++] = index;
        }
    }
    if (count == 0) {
        puts("没有可以交换的队友。");
        return false;
    }
    puts("可交换的队友");
    for (size_t index = 0; index < count; ++index) {
        const Character *member = &combat->party->members[candidates[index]];
        print_option("  %zu. %s（生命 %d）\n", index + 1, member->name, member->hp);
    }
    putchar('\n');
    int choice = read_choice("交换给 > ", 1, (int)count, -1);
    if (choice <= 0) {
        return false;
    }
    *target_id = candidates[choice - 1];
    return true;
}

static CombatResult run_battle(Party *party, const DungeonArea *area, uint32_t *random_state,
                               Bestiary *bestiary)
{
    Combat combat;
    for (size_t index = 0; index < area->encounter.count; ++index) {
        bestiary_record(bestiary, &area->encounter.monsters[index]);
    }
    combat_start(&combat, party, &area->encounter, random_state);
    printf("[开战] %s\n", area->name);
    fputs("[先攻]", stdout);
    for (size_t index = 0; index < combat.turn_count; ++index) {
        const Character *actor = combat_actor(&combat, combat.turn_order[index]);
        printf(" %s(速度 %d)", actor->name, actor->speed);
    }
    putchar('\n');

    CombatResult result;
    while ((result = combat_result(&combat)) == COMBAT_ACTIVE) {
        size_t actor_id = combat.turn_order[combat.turn_index];
        Character *actor = combat_actor(&combat, actor_id);

        if (actor_id >= PARTY_SIZE) {
            size_t target_id = combat_monster_target(&combat);
            Character *target = combat_actor(&combat, target_id);
            AttackResult attack = combat_attack(&combat, target_id);
            report_attack(actor, target, &attack);
            continue;
        }

        printf("轮到%s行动。\n", actor->name);
        bool swapped = false;
        for (;;) {
            bool extra = combat.extra_actor == actor_id;
            putchar('\n');
            print_option("  1. 普通攻击\n");
            print_option("  2. 法术\n");
            if (extra) {
                print_option("  3. 交换队友\n");
            }
            putchar('\n');
            int action = read_choice("行动方式 > ", 1, extra ? 3 : 2, -1);
            if (action < 0) {
                return COMBAT_ACTIVE;
            }
            if (action == 3) {
                size_t mate;
                if (choose_teammate(&combat, actor_id, &mate)) {
                    combat_pass_extra(&combat, mate);
                    swapped = true;
                }
                break;
            }
            if (action == 2) {
                const Skill *skill = choose_skill(actor);
                if (skill == NULL) {
                    continue;
                }
                if (actor->sp < skill->sp_cost) {
                    puts("SP 不足。");
                    continue;
                }
                int choice = choose_attack_target(&combat);
                if (choice < 0) {
                    return COMBAT_ACTIVE;
                }
                size_t target_id = PARTY_SIZE + (size_t)(choice - 1);
                Character *target = combat_actor(&combat, target_id);
                actor->sp -= skill->sp_cost;
                AttackResult attack = combat_cast(&combat, skill, target_id);
                report_attack(actor, target, &attack);
                break;
            }
            int choice = choose_attack_target(&combat);
            if (choice < 0) {
                return COMBAT_ACTIVE;
            }
            size_t target_id = PARTY_SIZE + (size_t)(choice - 1);
            Character *target = combat_actor(&combat, target_id);
            AttackResult attack = combat_attack(&combat, target_id);
            report_attack(actor, target, &attack);
            break;
        }
        if (swapped) {
            continue;
        }
    }
    return result;
}

/* 设置菜单：属性、图鉴、手动保存、退出探险都在这里。返回 true 表示退出探险。 */
static bool run_settings(GameState *game)
{
    for (;;) {
        puts("\n[设置]");
        print_option("  1. 人物属性\n");
        print_option("  2. 怪物图鉴\n");
        print_option("  3. 保存\n");
        print_option("  4. 退出探险\n");
        print_option("  0. 返回\n");
        putchar('\n');
        int choice = read_choice("设置 > ", 0, 4, -1);
        if (choice < 0 || choice == 4) {
            return true;
        }
        if (choice == 0) {
            return false;
        }
        if (choice == 1) {
            show_party_stats(&game->party);
        } else if (choice == 2) {
            show_bestiary(&game->bestiary);
        } else {
            if (save_write(game)) {
                printf("已保存到存档栏位 %d。\n", game->slot);
            } else {
                puts("保存失败。");
            }
        }
    }
}

static GameResult explore(GameState *game)
{
    for (;;) {
        const DungeonRoom *room = dungeon_room(game->room_id);
        RoomState *state = &game->rooms[room->id];
        game->floor_number = room->floor_number;
        if (room->floor_number > game->max_floor) {
            game->max_floor = room->floor_number;
        }

        const DungeonArea *chest = NULL;
        show_room(room, &game->party);
        for (size_t index = 0; index < room->area_count; ++index) {
            const DungeonArea *area = &room->areas[index];
            if (area->kind == AREA_ENCOUNTER && !state->cleared) {
                CombatResult result = run_battle(&game->party, area, &game->random_state,
                                                 &game->bestiary);
                if (result == COMBAT_ACTIVE) {
                    /* 战斗中退出不存档，下次从战前的检查点重新开战。 */
                    return GAME_QUIT;
                }
                if (result == COMBAT_DEFEAT) {
                    save_clear(game->slot);
                    return GAME_DEFEAT;
                }
                state->cleared = true;
                printf("[清理] %s\n", room->name);
                if (!collect_reward(&game->ledger, area)) {
                    return GAME_ERROR;
                }
                if (room->id == ROOM_BOSS) {
                    save_clear(game->slot);
                    return GAME_VICTORY;
                }
            }
            if (area->kind == AREA_CHEST && !state->chest_opened) {
                chest = area;
            }
        }

        const DungeonLinks *exits = dungeon_links(room);
        putchar('\n');
        for (size_t index = 0; index < exits->count; ++index) {
            const DungeonRoom *destination = exits->rooms[index];
            print_option("  %zu. 前往第 %d 层 · %s\n",
                         index + 1, destination->floor_number, destination->name);
        }
        int choice_count = (int)exits->count;
        int chest_choice = 0;
        if (chest != NULL) {
            chest_choice = ++choice_count;
            print_option("  %d. 打开宝箱\n", chest_choice);
        }
        int settings_choice = ++choice_count;
        print_option("  %d. 设置\n", settings_choice);
        putchar('\n');
        int choice = read_choice("探索操作 > ", 1, choice_count, -1);
        if (choice < 0) {
            save_write(game);
            return GAME_QUIT;
        }
        putchar('\n');
        if (chest != NULL && choice == chest_choice) {
            if (!collect_reward(&game->ledger, chest)) {
                return GAME_ERROR;
            }
            state->chest_opened = true;
        } else if (choice == settings_choice) {
            if (run_settings(game)) {
                save_write(game);
                return GAME_QUIT;
            }
        } else {
            game->room_id = exits->rooms[choice - 1]->id;
        }
        save_write(game);
    }
}

static void show_summary(LootLedger *ledger, GameResult result)
{
    puts(result == GAME_VICTORY ? "\n[结果] 通关" : "\n[结果] 全员倒地");
    puts("[战利品结算]");
    loot_sort_for_summary(ledger);
    for (size_t index = 0; index < ledger->count; ++index) {
        print_loot_entry("结算", &ledger->items[index]);
    }
    printf("[总价值] %d\n", ledger->total);
}

static void new_game(GameState *game, int slot, uint32_t seed)
{
    memset(game, 0, sizeof(*game));
    party_init(&game->party);
    loot_init(&game->ledger, dungeon_loot_capacity(dungeon_map()));
    game->room_id = ROOM_ENTRY;
    game->floor_number = 1;
    game->max_floor = 1;
    game->slot = slot;
    game->random_state = seed;
    save_write(game);
}

/* 读取 Y/N 确认。EOF 视为放弃。 */
static bool confirm(const char *prompt)
{
    for (;;) {
        fputs(prompt, stdout);
        fflush(stdout);
        char line[128];
        if (fgets(line, sizeof(line), stdin) == NULL) {
            return false;
        }
        if (strchr(line, '\n') == NULL && !feof(stdin)) {
            int character;
            do {
                character = getchar();
            } while (character != '\n' && character != EOF);
        }
        char *start = line;
        while (isspace((unsigned char)*start)) {
            ++start;
        }
        if (*start == 'y' || *start == 'Y' || *start == '1' ||
            strncmp(start, "是", strlen("是")) == 0) {
            return true;
        }
        if (*start == 'n' || *start == 'N' || *start == '0' ||
            strncmp(start, "否", strlen("否")) == 0) {
            return false;
        }
        puts("请输入 Y 或 N。");
    }
}

/* 选择一个存档栏位。allow_empty 为 false 时，空栏位会被拒绝。 */
static bool choose_slot(bool allow_empty, int *slot)
{
    for (;;) {
        puts("\n[存档栏位]");
        for (int index = 1; index <= SAVE_SLOTS; ++index) {
            GameState probe;
            if (save_read(index, &probe)) {
                print_option(
                    "  %d. 第 %d 层 · 最远 %d 层 · 生命 %d/%d/%d\n",
                    index, probe.floor_number, probe.max_floor,
                    probe.party.members[0].hp, probe.party.members[1].hp,
                    probe.party.members[2].hp);
                loot_destroy(&probe.ledger);
            } else {
                print_option("  %d. 空\n", index);
            }
        }
        print_option("  0. 返回\n");
        putchar('\n');
        int choice = read_choice("选择栏位 > ", 0, SAVE_SLOTS, -1);
        if (choice <= 0) {
            return false;
        }
        if (!allow_empty && !save_exists(choice)) {
            puts("该栏位没有存档。");
            continue;
        }
        *slot = choice;
        return true;
    }
}

static void draw_title(bool has_save, int floor_number, int max_floor)
{
    size_t width = console_width();
    putchar('\n');
    print_centered("DND 地下城探险", width);
    print_centered("（标题占位）", width);
    putchar('\n');
    static const char *const items[] = {
        "1. 开始", "2. 继续", "3. 人物属性", "4. 怪物图鉴", "0. 退出"
    };
    for (size_t index = 0; index < sizeof(items) / sizeof(items[0]); ++index) {
        print_centered(items[index], width);
    }
    putchar('\n');
    char status[128];
    snprintf(status, sizeof(status), "当前层数：%d   最远层数：%d",
             has_save ? floor_number : 0, has_save ? max_floor : 0);
    print_right(status, width);
}

static bool parse_seed(const char *text, uint32_t *seed)
{
    if (!isdigit((unsigned char)text[0])) {
        return false;
    }
    errno = 0;
    char *end;
    uintmax_t value = strtoumax(text, &end, 10);
    if (errno != 0 || *end != '\0' || value > UINT32_MAX) {
        return false;
    }
    *seed = (uint32_t)value;
    return true;
}

int main(int argc, char *argv[])
{
    console_init();
    uint32_t seed = (uint32_t)time(NULL);
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("用法：dnd [--seed 0-4294967295]");
        return EXIT_SUCCESS;
    }
    if (argc != 1 &&
        (argc != 3 || strcmp(argv[1], "--seed") != 0 || !parse_seed(argv[2], &seed))) {
        fputs("用法：dnd [--seed 0-4294967295]\n", stderr);
        return EXIT_FAILURE;
    }

    Party party;
    if (!party_init(&party)) {
        fputs("角色属性超出 0-99 的范围。\n", stderr);
        return EXIT_FAILURE;
    }
    if (!dungeon_validate(dungeon_map())) {
        fputs("地下城里的怪物属性超出 0-99 的范围。\n", stderr);
        return EXIT_FAILURE;
    }

    for (;;) {
        int latest = save_latest_slot();
        GameState preview;
        bool has_preview = latest > 0 && save_read(latest, &preview);
        draw_title(has_preview, has_preview ? preview.floor_number : 0,
                   has_preview ? preview.max_floor : 0);
        int choice = read_choice("请选择 > ", 0, 4, -1);
        if (choice <= 0) {
            if (has_preview) {
                loot_destroy(&preview.ledger);
            }
            break;
        }
        if (choice == 3) {
            show_party_stats(&party);
            if (has_preview) {
                loot_destroy(&preview.ledger);
            }
            continue;
        }
        if (choice == 4) {
            show_bestiary(has_preview ? &preview.bestiary : NULL);
            if (has_preview) {
                loot_destroy(&preview.ledger);
            }
            continue;
        }

        GameState game;
        if (choice == 2) {
            if (!save_any_exists()) {
                puts("没有可以继续的存档。");
                if (has_preview) {
                    loot_destroy(&preview.ledger);
                }
                continue;
            }
            int slot;
            if (!choose_slot(false, &slot) || !save_read(slot, &game)) {
                if (has_preview) {
                    loot_destroy(&preview.ledger);
                }
                continue;
            }
        } else {
            if (save_any_exists() &&
                !confirm("要开始一段新的旅程吗。（Y/N） ")) {
                if (has_preview) {
                    loot_destroy(&preview.ledger);
                }
                continue;
            }
            int slot;
            if (!choose_slot(true, &slot)) {
                if (has_preview) {
                    loot_destroy(&preview.ledger);
                }
                continue;
            }
            if (save_exists(slot) &&
                !confirm("该栏位已有存档，要覆盖吗。（Y/N） ")) {
                if (has_preview) {
                    loot_destroy(&preview.ledger);
                }
                continue;
            }
            new_game(&game, slot, seed);
        }
        if (has_preview) {
            loot_destroy(&preview.ledger);
        }
        GameResult result = explore(&game);
        seed = game.random_state;
        if (result == GAME_VICTORY || result == GAME_DEFEAT) {
            show_summary(&game.ledger, result);
        } else if (result == GAME_QUIT) {
            puts("\n[结果] 已退出探险");
        }
        loot_destroy(&game.ledger);
        if (result == GAME_ERROR) {
            return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}

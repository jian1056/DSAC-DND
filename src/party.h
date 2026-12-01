#ifndef DND_PARTY_H
#define DND_PARTY_H

#include <stdbool.h>
#include <stddef.h>

enum { PARTY_SIZE = 3 };

/* 攻击的伤害属性。死亡类型无视防御、魔抗与一切耐性。 */
typedef enum {
    DAMAGE_SLASH,
    DAMAGE_BLUNT,
    DAMAGE_SPELL,
    DAMAGE_DEATH,
    DAMAGE_FIRE,
    DAMAGE_ICE,
    DAMAGE_THUNDER,
    DAMAGE_WIND,
    DAMAGE_TYPE_COUNT
} DamageType;

/* 职业决定普通攻击的结算方式：法师的平砍有独立的伤害与保底规则。 */
typedef enum {
    JOB_WARRIOR,
    JOB_RANGER,
    JOB_MAGE,
    JOB_MONSTER
} CharacterJob;

/* 对某一种伤害类型的抗性。死亡类型不受它影响。 */
typedef enum {
    RESIST_NORMAL,
    RESIST_WEAK,
    RESIST_STRONG,
    RESIST_NULL,
    RESIST_ABSORB
} Resist;

/*
 * 角色数值。除 name/job/damage_type/resist 外，所有数值都必须落在 0-99，
 * 由 character_stats_valid() 在初始化时校验。
 */
typedef struct {
    const char *name;
    CharacterJob job;
    DamageType damage_type; /* 普通攻击的伤害属性 */
    int hp;
    int sp;
    int defense;       /* 防御值：物理伤害的减伤 */
    int magic_resist;  /* 魔抗：法术伤害的除数，99 为免疫并反弹 */
    int strength;      /* 力量：普通攻击伤害 */
    int speed;         /* 速度：决定行动顺序 */
    int magic;         /* 魔力：法术与元素伤害 */
    int luck;          /* 幸运：暴击率与同速判定 */
    int reputation;    /* 声望：暂未参与计算 */
    unsigned char resist[DAMAGE_TYPE_COUNT];
} Character;

typedef struct {
    Character members[PARTY_SIZE];
} Party;

bool character_stats_valid(const Character *character);
bool party_init(Party *party);
const char *damage_type_text(DamageType type);

#endif

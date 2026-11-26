#ifndef BATTLE_H
#define BATTLE_H

#include "types.h"
#include "oam.h"
#include "structs/sprite.h"

/*
 * M&L-style turn based battles.
 *
 * Flow:
 *  - Sprite contact damage (SpriteUtilTakeDamageFromSprite) calls BattleTryStart, which records a request
 *    instead of hurting Samus.
 *  - InGameHandler sees the request and fades out exactly like the pause screen does (gPauseScreenFlag is set to
 *    PAUSE_SCREEN_BATTLE so the existing "resume from pause" path restores the room afterwards).
 *  - agbmain switches to GM_BATTLE, which runs BattleHandler.
 *  - On victory/escape, GM_INGAME resumes and InitAndLoadGenerics calls BattleApplyResult; on defeat GM_GAMEOVER.
 */

#define BATTLE_MAX_ENEMIES 4
#define BATTLE_MAX_PROJECTILES 4
#define BATTLE_MAX_POPUPS 4

// Flags for struct BattleEnemyDef
#define BEF_NONE        0
#define BEF_FLYING      (1 << 0) // Hovers in the air
#define BEF_CEILING     (1 << 1) // Hangs from the ceiling
#define BEF_SPIKY       (1 << 2) // Landing on it hurts Samus
#define BEF_BIG         (1 << 3) // At most 2 in a battle
#define BEF_NO_CLONES   (1 << 4) // Never duplicated

// How an attack can be countered
#define BATTLE_COUNTER_JUMP   0
#define BATTLE_COUNTER_CHARGE 1

// Attack kinds, each one is a small movement script
#define BATK_DASH       0 // Body, runs along the ground through Samus (jump)
#define BATK_HOP        1 // Body, hops toward Samus (charge, hops are too high to jump over)
#define BATK_SWOOP      2 // Body, dives in an arc down to the ground (jump)
#define BATK_GROUND_SHOT 3 // Projectile rolling along the ground (jump)
#define BATK_RUSH       4 // Body, flies straight at Samus' chest (charge)
#define BATK_DROP       5 // Body, gets above Samus and falls on her (charge)
#define BATK_SHOT       6 // Projectile fired at Samus' chest (charge)
#define BATK_LOB        7 // Projectile lobbed in an arc onto Samus (charge)

// Attack flags
#define BATKF_NONE          0
#define BATKF_FAKEOUT       (1 << 0) // Stops for a moment midway
#define BATKF_HURTS_ON_LAND (1 << 1) // Projectile hurts Samus if she lands on it
#define BATKF_ACCELERATE    (1 << 2) // Speeds up while moving
#define BATKF_RETURN_SHOT   (1 << 3) // Projectile comes back after passing (jump twice)
#define BATKF_WOBBLE        (1 << 4) // Moves in a wave

// Projectile visuals
#define BPROJ_ORB       0
#define BPROJ_FIREBALL  1
#define BPROJ_ROCK      2
#define BPROJ_LASER     3
#define BPROJ_SPARK     4
#define BPROJ_SHARD     5
#define BPROJ_EYE_SHOT  6
#define BPROJ_ZEELA_EYE 7
#define BPROJ_CLONE     8 // A copy of the enemy itself
#define BPROJ_COUNT     9

struct BattleAttack {
    u8 kind;
    u8 counter;
    u8 speed;    // Pixels per frame, 1/4 pixel units
    u8 count;    // Number of passes/hops/projectiles
    u8 windup;   // Frames of telegraph
    u16 power;   // Percentage of the sprite's contact damage
    u8 flags;
    u8 projectile;
};

struct BattleEnemyDef {
    u8 spriteId;
    u8 flags;
    u8 attacks[2]; // Indices in sBattleAttacks, BATTLE_NO_ATTACK if none
    const struct FrameData* pIdleOam;
    const char* name;
};

#define BATTLE_NO_ATTACK 0xFF

#define ARENA_NONE 0xFF

struct BattleArena {
    u8 area;
    u8 room;
    u8 x;
    u8 y;
    u8 width;
    u8 rowStart;
};

struct BattleRequest {
    u8 active;
    u8 primarySlot;
    u8 touchedSlot;
    u8 fromSecondary;
    u8 spriteId;
};

// Result of a battle, applied when gameplay resumes
#define BATTLE_RESULT_NONE    0
#define BATTLE_RESULT_VICTORY 1
#define BATTLE_RESULT_ESCAPED 2
#define BATTLE_RESULT_DEFEAT  3

extern struct BattleRequest gBattleRequest;
extern u8 gBattleResult;

u32 BattleTryStart(struct SpriteData* pSprite);
u32 BattleCheckStartTransition(void);
u32 BattleHandler(void);
void BattleApplyResult(void);

const struct BattleEnemyDef* BattleGetEnemyDef(u8 spriteId);

extern const struct BattleAttack sBattleAttacks[];
extern const struct BattleEnemyDef sBattleEnemyDefs[];
extern const u8 sBattleEnemyDefsCount;
extern const struct BattleArena sBattleArenas[79];
extern const u8 sBattleFont1bpp[];
extern const u16 sBattleUiPal[16];
extern const u16 sBattleOrbGfx[4 * 16];

#endif /* BATTLE_H */

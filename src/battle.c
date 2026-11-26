#include "battle.h"
#include "gba.h"
#include "dma.h"
#include "oam.h"
#include "macros.h"
#include "callbacks.h"
#include "init_helpers.h"
#include "in_game.h"
#include "room.h"
#include "samus.h"
#include "sprite.h"
#include "sprite_util.h"
#include "audio_wrappers.h"
#include "music_wrappers.h"
#include "color_fading.h"
#include "syscall_wrappers.h"
#include "particle.h"
#include "structs/particle.h"
#include "structs/projectile.h"

#include "data/sprite_data.h"
#include "data/projectile_data.h"
#include "data/sprites/dragon.h"
#include "data/sprites/polyp.h"
#include "data/sprites/space_pirate.h"
#include "data/sprites/atomic.h"
#include "data/sprites/skree.h"
#include "data/sprites/searchlight_eye.h"
#include "data/sprites/zeela.h"

#include "constants/audio.h"
#include "constants/color_fading.h"
#include "constants/game_state.h"
#include "constants/particle.h"
#include "constants/projectile.h"
#include "constants/samus.h"
#include "constants/sprite.h"
#include "constants/sprite_util.h"

#include "structs/audio.h"
#include "structs/bg_clip.h"
#include "structs/demo.h"
#include "structs/display.h"
#include "structs/game_state.h"
#include "structs/power_bomb_explosion.h"
#include "structs/room.h"
#include "structs/samus.h"
#include "structs/sprite.h"

extern const struct RoomEntryRom* sAreaRoomEntryPointers[];

/* ------------------------------------------------------------------------------------------------
 * Layout
 * ------------------------------------------------------------------------------------------------ */

#define Q 16 // Positions are stored in 1/16 pixel units
#define TO_Q(px) ((px) * Q)
#define FROM_Q(q) ((q) / Q)

#define FLOOR_Y 112
#define CEILING_Y 40
#define FLYING_Y 78
#define SAMUS_HOME_X 52
#define SAMUS_CHEST_OFFSET 20
#define SAMUS_HALF_WIDTH 7
#define SAMUS_HEIGHT 30
#define SCREEN_W 240

#define GRAVITY 4 // Q per frame^2 (0.25 pixel)
#define LOB_GRAVITY 1 // Lobbed projectiles float down slowly
#define LOB_HEIGHT 48 // How high lobbed projectiles go above where they're thrown from, in pixels

// Battle owned EWRAM (the pause screen clobbers 0x0-0xD800, everything here is free during gameplay too)
#define BATTLE_RLE_BUFFER_BG1 ((u16*)(EWRAM_BASE + 0x10000))
#define BATTLE_RLE_BUFFER_BG2 ((u16*)(EWRAM_BASE + 0x13000))
#define BATTLE_BG3_BUFFER ((u16*)(EWRAM_BASE + 0x16000))
#define BATTLE_OBJ_VRAM_SAVE (EWRAM_BASE + 0x1E000)

// BG layout during battle
#define BG0_MAP ((u16*)(VRAM_BASE + 0x0000))
#define BG1_MAP ((u16*)(VRAM_BASE + 0x1000))
#define BG2_MAP ((u16*)(VRAM_BASE + 0x2000))
#define BG_FONT_TILE 64 // In char base 0, right after BG0's 32x32 map
#define BG_FONT_VRAM (VRAM_BASE + BG_FONT_TILE * 32)
#define BG_TEXT_PAL 1
#define BG_TEXT_PAL_HIGHLIGHT 2
#define BG_TILE_TRANSPARENT 0x40 // Blank common tile (char base 1)

#define FONT_GLYPH_COUNT 47
#define ORB_TILE 30

#define TEXT_ROW_INFO 1
#define TEXT_ROW_MESSAGE 17
#define TEXT_ROW_MENU 18

/* ------------------------------------------------------------------------------------------------
 * State
 * ------------------------------------------------------------------------------------------------ */

enum BattleStage {
    BS_INIT,
    BS_FADE_IN,
    BS_INTRO,
    BS_MENU,
    BS_TARGET,
    BS_SAMUS_ACTION,
    BS_ENEMY_TURN,
    BS_ENEMY_ATTACK,
    BS_CHECK_END,
    BS_VICTORY,
    BS_DEFEAT,
    BS_ESCAPED,
    BS_FADE_OUT
};

enum BattleAction {
    BA_BEAM,
    BA_JUMP,
    BA_MISSILE,
    BA_SUPER,
    BA_POWER_BOMB,
    BA_RUN,

    BA_COUNT
};

static const char* const sBattleActionNames[BA_COUNT] = {
    [BA_BEAM] = "BEAM",
    [BA_JUMP] = "JUMP",
    [BA_MISSILE] = "MISSL",
    [BA_SUPER] = "SUPER",
    [BA_POWER_BOMB] = "P.BOMB",
    [BA_RUN] = "RUN"
};

// Popups (floating text over entities)
enum BattlePopupText {
    BPT_NUMBER,
    BPT_GREAT,
    BPT_COUNTER,
    BPT_OUCH,
    BPT_MISS,
    BPT_NO_EFFECT,
    BPT_BLOCK,
    BPT_FROZEN
};

static const char* const sBattlePopupTexts[] = {
    [BPT_NUMBER] = "",
    [BPT_GREAT] = "GREAT!",
    [BPT_COUNTER] = "COUNTER!",
    [BPT_OUCH] = "OUCH!",
    [BPT_MISS] = "MISS",
    [BPT_NO_EFFECT] = "NO EFFECT",
    [BPT_BLOCK] = "BLOCKED!",
    [BPT_FROZEN] = "FROZEN!"
};

struct BattleEnemy {
    struct SpriteData spr;
    const struct BattleEnemyDef* pDef;
    s32 x;
    s32 y;
    s32 homeX;
    s32 homeY;
    s32 vx;
    s32 vy;
    s16 hbTop;
    s16 hbBottom;
    s16 hbLeft;
    s16 hbRight;
    u16 hp;
    u16 maxHp;
    u16 contactDamage;
    u8 weakness;
    u8 freezeMask; // From the stats: the enemy freezes when (random & freezeMask) == 0
    u8 alive;
    u8 deathTimer;
    u8 flashTimer;
    u8 frozenTurns;
};

struct BattleProj {
    u8 active;
    u8 knocked;
    u8 bounced;
    u8 frame;
    u8 adc;
    s32 x;
    s32 y;
    s32 vx;
    s32 vy;
    s32 targetX;
};

struct BattleShot {
    u8 active;
    u8 life;
    u8 frame;
    u8 adc;
    u8 dir;
    s32 x;
    s32 y;
    s32 vx;
    s32 vy;
    const struct FrameData* pOam;
};

struct BattlePopup {
    u8 timer;
    u8 text;
    u16 value;
    s16 x;
    s16 y;
};

struct BattleData {
    u8 stage;
    u8 phase;
    u16 timer;

    u32 rng;

    u8 enemyCount;
    struct BattleEnemy enemies[BATTLE_MAX_ENEMIES];
    struct BattleProj projs[BATTLE_MAX_PROJECTILES];
    struct BattleShot shot;
    struct BattlePopup popups[BATTLE_MAX_POPUPS];

    // Samus
    s32 samusX;
    s32 samusY;
    s32 samusVx;
    s32 samusVy;
    u8 airborne;
    u8 chargeTimer;
    u8 hurtTimer;
    u8 samusVisible;

    // Menu
    u8 menuItems[BA_COUNT];
    u8 menuCount;
    u8 menuCursor;
    u8 action;
    u8 target;

    // Samus action
    u8 great;
    u8 aPressedEarly;
    u8 charged;
    u8 hits;
    s32 startX;
    s32 startY;
    s32 endX;
    s32 endY;

    // Enemy turn
    u8 actor;
    u8 attack;
    u8 passesLeft;
    u8 projSpawned;
    u8 hitThisPass;
    u8 returning;
    u8 fakeoutDone;
    u8 projTimer;
    u16 attackFrames;
    s32 speed;

    u8 fontSlot;
    u8 powerBombPlaced; // Set on one turn, explodes on the next
    u8 powerBombFrame;
    u8 powerBombAdc;
    s16 powerBombX;
    u8 leadSpriteId;
    u8 flashBldy;
    u8 needInfoRedraw;

    u16 savedMusic;
    u8 savedMusicPriority;
    u16 bg3X;
    u16 bg3Y;

    // Backups of gameplay state that the battle borrows
    struct SamusData samusBackup;
    struct WeaponInfo weaponBackup;
    struct ScrewSpeedAnimation screwBackup;
    struct EnvironmentalEffect envBackup[5];
    u16 bg1XBackup;
    u16 bg1YBackup;
    u16 prevXBackup;
    u16 prevYBackup;
    u8 echoActiveBackup;
    u8 onTopBackup;
    u8 disableDrawingBackup;
};

#define BATTLE_DATA (*(struct BattleData*)(EWRAM_BASE + 0x18000))

/* ------------------------------------------------------------------------------------------------
 * Small helpers
 * ------------------------------------------------------------------------------------------------ */

static u32 BattleRand(void)
{
    BATTLE_DATA.rng = BATTLE_DATA.rng * 1103515245 + 12345;
    return (BATTLE_DATA.rng >> 16) & 0x7FFF;
}

static u32 BattleSqrt(u32 value)
{
    u32 result;
    u32 bit;

    result = 0;
    bit = 1 << 30;
    while (bit > value)
        bit >>= 2;

    while (bit != 0)
    {
        if (value >= result + bit)
        {
            value -= result + bit;
            result = (result >> 1) + bit;
        }
        else
        {
            result >>= 1;
        }
        bit >>= 2;
    }

    return result;
}

static s32 BattleAbs(s32 value)
{
    return value < 0 ? -value : value;
}

static u8 BattleGlyph(char c)
{
    if (c >= '0' && c <= '9')
        return 1 + (c - '0');
    if (c >= 'A' && c <= 'Z')
        return 11 + (c - 'A');

    switch (c)
    {
        case '!': return 37;
        case '?': return 38;
        case '/': return 39;
        case '-': return 40;
        case '.': return 41;
        case ':': return 42;
        case '+': return 43;
        case '>': return 44;
        case '\'': return 45;
        case ',': return 46;
    }

    return 0;
}

// In OBJ VRAM the font occupies a 2D spriteset slot (2 rows of 32 tiles), skipping the orb columns
static u16 BattleObjGlyphTile(u8 glyph)
{
    u16 base;

    base = 0x200 + BATTLE_DATA.fontSlot * 64;
    if (glyph < ORB_TILE)
        return base + glyph;

    return base + glyph + 2;
}

const struct BattleEnemyDef* BattleGetEnemyDef(u8 spriteId)
{
    s32 i;

    for (i = 0; i < sBattleEnemyDefsCount; i++)
    {
        if (sBattleEnemyDefs[i].spriteId == spriteId)
            return &sBattleEnemyDefs[i];
    }

    return NULL;
}

/* ------------------------------------------------------------------------------------------------
 * Text (BG0)
 * ------------------------------------------------------------------------------------------------ */

static void BattleTextClearRow(u8 row)
{
    s32 i;

    for (i = 0; i < 32; i++)
        BG0_MAP[row * 32 + i] = BG_FONT_TILE;
}

static u8 BattleTextPrint(u8 col, u8 row, const char* str, u8 pal)
{
    while (*str != '\0' && col < 30)
    {
        BG0_MAP[row * 32 + col] = (pal << 12) | (BG_FONT_TILE + BattleGlyph(*str));
        str++;
        col++;
    }

    return col;
}

static u8 BattleTextPrintNumber(u8 col, u8 row, u32 value, u8 digits, u8 pal)
{
    s32 i;
    u32 div;

    div = 1;
    for (i = 1; i < digits; i++)
        div *= 10;

    for (i = 0; i < digits; i++)
    {
        BG0_MAP[row * 32 + col] = (pal << 12) | (BG_FONT_TILE + 1 + (value / div) % 10);
        div /= 10;
        col++;
    }

    return col;
}

static void BattleShowMessage(const char* str)
{
    BattleTextClearRow(TEXT_ROW_MESSAGE);
    BattleTextPrint(1, TEXT_ROW_MESSAGE, str, BG_TEXT_PAL);
}

static void BattleDrawInfo(void)
{
    u8 col;

    BattleTextClearRow(TEXT_ROW_INFO);
    col = BattleTextPrint(1, TEXT_ROW_INFO, "EN", BG_TEXT_PAL_HIGHLIGHT);
    col = BattleTextPrintNumber(col + 1, TEXT_ROW_INFO, gEquipment.currentEnergy, 4, BG_TEXT_PAL);
    col = BattleTextPrint(col, TEXT_ROW_INFO, "/", BG_TEXT_PAL);
    col = BattleTextPrintNumber(col, TEXT_ROW_INFO, gEquipment.maxEnergy, 4, BG_TEXT_PAL);

    if (gEquipment.maxMissiles != 0)
    {
        col = BattleTextPrint(col + 1, TEXT_ROW_INFO, "M", BG_TEXT_PAL_HIGHLIGHT);
        col = BattleTextPrintNumber(col, TEXT_ROW_INFO, gEquipment.currentMissiles, 3, BG_TEXT_PAL);
    }

    if (gEquipment.maxSuperMissiles != 0)
    {
        col = BattleTextPrint(col + 1, TEXT_ROW_INFO, "S", BG_TEXT_PAL_HIGHLIGHT);
        col = BattleTextPrintNumber(col, TEXT_ROW_INFO, gEquipment.currentSuperMissiles, 2, BG_TEXT_PAL);
    }

    if (gEquipment.maxPowerBombs != 0)
    {
        col = BattleTextPrint(col + 1, TEXT_ROW_INFO, "P", BG_TEXT_PAL_HIGHLIGHT);
        col = BattleTextPrintNumber(col, TEXT_ROW_INFO, gEquipment.currentPowerBombs, 2, BG_TEXT_PAL);
    }
}

/* ------------------------------------------------------------------------------------------------
 * Graphics setup
 * ------------------------------------------------------------------------------------------------ */

// Expands the 1bpp font into 4bpp tiles, color 1 for the glyph and color 2 for a drop shadow
static void BattleExpandGlyph(u8 glyph, u32* dst)
{
    const u8* src;
    s32 y;
    s32 x;
    u32 row;
    u8 bits;
    u8 above;

    src = &sBattleFont1bpp[glyph * 8];

    for (y = 0; y < 8; y++)
    {
        bits = src[y];
        above = y != 0 ? src[y - 1] : 0;
        row = 0;

        for (x = 0; x < 8; x++)
        {
            if (bits & (1 << x))
                row |= 1 << (x * 4);
            else if ((x != 0 && (above & (1 << (x - 1)))) || (x != 0 && (bits & (1 << (x - 1)))))
                row |= 2 << (x * 4);
        }

        dst[y] = row;
    }
}

static void BattleLoadFont(void)
{
    s32 i;
    u32 tile[8];
    u8* objBase;

    objBase = (u8*)VRAM_OBJ + 0x4000 + BATTLE_DATA.fontSlot * 0x800;

    for (i = 0; i < FONT_GLYPH_COUNT; i++)
    {
        BattleExpandGlyph(i, tile);
        DMA3_COPY_32(tile, BG_FONT_VRAM + i * 32, 8);

        if (i < ORB_TILE)
        {
            DMA3_COPY_32(tile, objBase + i * 32, 8);
        }
        else
        {
            DMA3_COPY_32(tile, objBase + (i + 2) * 32, 8);
        }
    }

    // Orb, 16x16 in 2D mapping: tiles 30, 31, 62, 63 of the slot
    DMA3_COPY_16(&sBattleOrbGfx[0], objBase + ORB_TILE * 32, 16);
    DMA3_COPY_16(&sBattleOrbGfx[16], objBase + (ORB_TILE + 1) * 32, 16);
    DMA3_COPY_16(&sBattleOrbGfx[32], objBase + (ORB_TILE + 32) * 32, 16);
    DMA3_COPY_16(&sBattleOrbGfx[48], objBase + (ORB_TILE + 33) * 32, 16);

    // Palettes
    DMA3_COPY_16(sBattleUiPal, PALRAM_OBJ + (8 + BATTLE_DATA.fontSlot) * PAL_ROW_SIZE, 16);
    DMA3_COPY_16(sBattleUiPal, PALRAM_BASE + BG_TEXT_PAL * PAL_ROW_SIZE, 16);
    DMA3_COPY_16(sBattleUiPal, PALRAM_BASE + BG_TEXT_PAL_HIGHLIGHT * PAL_ROW_SIZE, 16);
    // Highlight palette: glyph is yellow
    ((u16*)PALRAM_BASE)[BG_TEXT_PAL_HIGHLIGHT * 16 + 1] = sBattleUiPal[3];

    // Blank BG0
    for (i = 0; i < 32 * 32; i++)
        BG0_MAP[i] = BG_FONT_TILE;
}

// Picks a spriteset graphics slot that no enemy in the battle uses, for the UI graphics
static u8 BattlePickFontSlot(void)
{
    u8 used;
    s32 i;
    s32 slot;

    used = 0;
    for (i = 0; i < BATTLE_DATA.enemyCount; i++)
    {
        slot = BATTLE_DATA.enemies[i].spr.spritesetGfxSlot;
        used |= 1 << slot;
        // Big sprites can use the next slot as well
        if (slot < 7)
            used |= 1 << (slot + 1);
    }

    for (slot = 7; slot >= 0; slot--)
    {
        if (!(used & (1 << slot)))
            return slot;
    }

    return 7;
}

static void BattleClearBgMap(u16* map)
{
    s32 i;

    for (i = 0; i < 32 * 32; i++)
        map[i] = BG_TILE_TRANSPARENT;
}

static void BattleDrawArenaLayer(const u8* pData, u16* buffer, u16* map, const struct BattleArena* pArena)
{
    s32 width;
    s32 height;
    s32 row;
    s32 col;
    s32 srcX;
    s32 srcY;
    u16 block;
    const u16* pTiles;
    u16* dst;

    width = pData[0];
    height = pData[1];
    RoomRleDecompress(TRUE, pData + 2, (u8*)buffer);

    for (row = pArena->rowStart; row < 10; row++)
    {
        srcY = pArena->y + row;
        if (srcY >= height)
            break;

        for (col = 0; col < 15; col++)
        {
            srcX = pArena->x + (col % pArena->width);
            if (srcX >= width)
                continue;

            block = buffer[srcY * width + srcX];
            pTiles = &gTilemap[block * 4];
            dst = &map[row * 2 * 32 + col * 2];

            dst[0] = pTiles[0];
            dst[1] = pTiles[1];
            dst[32] = pTiles[2];
            dst[33] = pTiles[3];
        }
    }
}

static void BattleLoadArena(void)
{
    const struct BattleArena* pArena;
    const struct RoomEntryRom* pRoom;
    s32 col;

    // The fade to this screen replaced BG3 with the door transition, reload the room's background
    pRoom = &sAreaRoomEntryPointers[gCurrentArea][gCurrentRoom];
    CallLZ77UncompWram(pRoom->pBg3Data + 4, BATTLE_BG3_BUFFER);
    DMA3_COPY_32(BATTLE_BG3_BUFFER, VRAM_BASE + 0x3000, 0x1000 / sizeof(u32));
    BATTLE_DATA.bg3X = ((gBg3XPosition / PIXEL_SIZE) + gBg3Movement.xOffset) & 0x1FF;
    BATTLE_DATA.bg3Y = (gBg3YPosition / PIXEL_SIZE) & 0x1FF;

    BattleClearBgMap(BG1_MAP);
    BattleClearBgMap(BG2_MAP);

    pArena = NULL;
    if (gCurrentRoomEntry.tileset < ARRAY_SIZE(sBattleArenas))
        pArena = &sBattleArenas[gCurrentRoomEntry.tileset];

    if (pArena == NULL || pArena->rowStart == ARENA_NONE)
    {
        // No arena for this tileset, draw a simple floor line with the font's dash
        for (col = 0; col < 30; col++)
            BG0_MAP[(FLOOR_Y / 8) * 32 + col] = (BG_TEXT_PAL << 12) | (BG_FONT_TILE + BattleGlyph('-'));
        return;
    }

    pRoom = &sAreaRoomEntryPointers[pArena->area][pArena->room];

    if (pRoom->bg2Prop & BG_PROP_RLE_COMPRESSED)
        BattleDrawArenaLayer(pRoom->pBg2Data, BATTLE_RLE_BUFFER_BG2, BG2_MAP, pArena);

    if (pRoom->bg1Prop & BG_PROP_RLE_COMPRESSED)
        BattleDrawArenaLayer(pRoom->pBg1Data, BATTLE_RLE_BUFFER_BG1, BG1_MAP, pArena);
}

/* ------------------------------------------------------------------------------------------------
 * OAM drawing
 * ------------------------------------------------------------------------------------------------ */

static void BattleDrawFrame(const struct FrameData* pOam, u16 frame, s32 x, s32 y, u8 xFlip,
    u16 tileOffset, u8 palOffset, u8 priority)
{
    const u16* src;
    u16* dst;
    s32 partCount;
    s32 i;
    u16 part1;
    u16 part2;
    u8 slot;
    u8 offset;

    src = pOam[frame].pFrame;
    partCount = *src++;
    slot = gNextOamSlot;

    if (partCount + slot >= OAM_BUFFER_DATA_SIZE)
        return;

    dst = (u16*)(gOamData + slot);
    for (i = 0; i < partCount; i++)
    {
        part1 = *src++;
        *dst++ = part1;
        part2 = *src++;
        *dst++ = part2;
        *dst++ = *src++;
        dst++;

        gOamData[slot + i].split.y = part1 + y;
        gOamData[slot + i].split.x = part2 + x;
        gOamData[slot + i].split.tileNum += tileOffset;
        gOamData[slot + i].split.paletteNum += palOffset;
        gOamData[slot + i].split.priority = priority;

        if (xFlip)
        {
            gOamData[slot + i].split.xFlip ^= TRUE;
            offset = sOamXFlipOffsets[gOamData[slot + i].split.shape][gOamData[slot + i].split.size];
            gOamData[slot + i].split.x = x - (part2 + offset * 8);
        }
    }

    gNextOamSlot = slot + partCount;
}

static void BattleDrawObjGlyph(s32 x, s32 y, u8 glyph)
{
    u8 slot;

    slot = gNextOamSlot;
    if (slot >= OAM_BUFFER_DATA_SIZE - 1 || glyph == 0)
        return;

    gOamData[slot].all.attr0 = y & 0xFF;
    gOamData[slot].all.attr1 = x & 0x1FF;
    gOamData[slot].all.attr2 = BattleObjGlyphTile(glyph) | (0 << 10) | ((8 + BATTLE_DATA.fontSlot) << 12);
    gNextOamSlot = slot + 1;
}

static void BattleDrawObjString(s32 x, s32 y, const char* str)
{
    while (*str != '\0')
    {
        BattleDrawObjGlyph(x, y, BattleGlyph(*str));
        x += 7;
        str++;
    }
}

static void BattleDrawObjNumber(s32 x, s32 y, u16 value)
{
    char buffer[6];
    s32 i;
    s32 len;

    len = 0;
    do {
        buffer[len++] = '0' + value % 10;
        value /= 10;
    } while (value != 0 && len < 5);

    for (i = len - 1; i >= 0; i--)
    {
        BattleDrawObjGlyph(x, y, BattleGlyph(buffer[i]));
        x += 7;
    }
}

static void BattleDrawOrb(s32 x, s32 y)
{
    u8 slot;

    slot = gNextOamSlot;
    if (slot >= OAM_BUFFER_DATA_SIZE - 1)
        return;

    gOamData[slot].all.attr0 = ((y - 8) & 0xFF) | (OAM_SHAPE_SQUARE << 14);
    gOamData[slot].all.attr1 = ((x - 8) & 0x1FF) | (OAM_SIZE_S_16x16 << 14);
    gOamData[slot].all.attr2 = (0x200 + BATTLE_DATA.fontSlot * 64 + ORB_TILE) | (1 << 10) |
        ((8 + BATTLE_DATA.fontSlot) << 12);
    gNextOamSlot = slot + 1;
}

static void BattleUpdateAnim(const struct FrameData* pOam, u8* pFrame, u8* pAdc)
{
    (*pAdc)++;
    if (pOam[*pFrame].timer < *pAdc)
    {
        *pAdc = 1;
        (*pFrame)++;
        if (pOam[*pFrame].timer == 0)
            *pFrame = 0;
    }
}

/* ------------------------------------------------------------------------------------------------
 * Popups
 * ------------------------------------------------------------------------------------------------ */

static void BattlePopup(u8 text, u16 value, s32 x, s32 y)
{
    s32 i;

    for (i = 0; i < BATTLE_MAX_POPUPS; i++)
    {
        if (BATTLE_DATA.popups[i].timer == 0)
            break;
    }

    if (i == BATTLE_MAX_POPUPS)
        i = 0;

    BATTLE_DATA.popups[i].timer = 50;
    BATTLE_DATA.popups[i].text = text;
    BATTLE_DATA.popups[i].value = value;
    BATTLE_DATA.popups[i].x = x;
    BATTLE_DATA.popups[i].y = y;
}

static void BattleDrawPopups(void)
{
    s32 i;
    struct BattlePopup* pPopup;
    s32 len;
    const char* str;

    for (i = 0; i < BATTLE_MAX_POPUPS; i++)
    {
        pPopup = &BATTLE_DATA.popups[i];
        if (pPopup->timer == 0)
            continue;

        pPopup->timer--;
        if (pPopup->timer > 40)
            pPopup->y--;

        if (pPopup->text == BPT_NUMBER)
        {
            BattleDrawObjNumber(pPopup->x - 6, pPopup->y, pPopup->value);
        }
        else
        {
            str = sBattlePopupTexts[pPopup->text];
            for (len = 0; str[len] != '\0'; len++)
                ;
            BattleDrawObjString(pPopup->x - len * 7 / 2, pPopup->y, str);
        }
    }
}

/* ------------------------------------------------------------------------------------------------
 * Samus
 * ------------------------------------------------------------------------------------------------ */

static void BattleSetSamusPose(SamusPose pose)
{
    if (gSamusData.pose == pose)
        return;

    gSamusData.pose = pose;
    gSamusData.currentAnimationFrame = 0;
    gSamusData.animationDurationCounter = 0;
}

static u8 BattleChargeNeeded(void);

// Mirrors the battle charge into the game's charge counter, so the palette pulses like in gameplay
static void BattleUpdateChargeCounter(void)
{
    u8 need;

    need = BattleChargeNeeded();
    if (BATTLE_DATA.chargeTimer == 0)
        gSamusWeaponInfo.chargeCounter = 0;
    else if (BATTLE_DATA.chargeTimer >= need)
        gSamusWeaponInfo.chargeCounter = CHARGE_BEAM_THRESHOLD + MOD_AND(gFrameCounter8Bit, CHARGE_BEAM_MAX_THRESHOLD - CHARGE_BEAM_THRESHOLD + 1);
    else
        gSamusWeaponInfo.chargeCounter = CHARGE_BEAM_START_THRESHOLD +
            BATTLE_DATA.chargeTimer * (CHARGE_BEAM_THRESHOLD - CHARGE_BEAM_START_THRESHOLD) / need;
}

// Spawns the charging effect at the tip of the arm cannon, like in gameplay
static void BattleUpdateChargeParticle(void)
{
    s32 i;

    SamusCallUpdateArmCannonPositionOffset();
    gArmCannonY = PIXEL_TO_SUB_PIXEL(SUB_PIXEL_TO_PIXEL(gSamusData.yPosition) + gSamusPhysics.armCannonYOffset);
    gArmCannonX = PIXEL_TO_SUB_PIXEL(SUB_PIXEL_TO_PIXEL(gSamusData.xPosition) + gSamusPhysics.armCannonXOffset);

    if (gSamusWeaponInfo.chargeCounter < CHARGE_BEAM_START_THRESHOLD || gEquipment.suitType == SUIT_SUITLESS)
        return;

    for (i = 0; i < MAX_AMOUNT_OF_PARTICLES; i++)
    {
        if (gParticleEffects[i].status & PARTICLE_STATUS_EXISTS && gParticleEffects[i].effect == PE_CHARGING_BEAM)
            return;
    }

    ParticleSet(gArmCannonY, gArmCannonX, PE_CHARGING_BEAM);
}

static void BattleUpdateSamusGraphics(void)
{
    gSamusData.xPosition = FROM_Q(BATTLE_DATA.samusX) * 4;
    gSamusData.yPosition = FROM_Q(BATTLE_DATA.samusY) * 4;
    gPreviousXPosition = gSamusData.xPosition;
    gPreviousYPosition = gSamusData.yPosition;

    gSamusData.animationDurationCounter++;
    if (gSamusData.pose == SPOSE_SCREW_ATTACKING)
    {
        // Animates Samus, the screw attack effect around her, and plays the sound
        SamusScrewAttackingGfx(&gSamusData);
    }
    else
    {
        gScrewSpeedAnimation.flag = SCREW_SPEED_FLAG_NONE;
        if (SamusUpdateAnimation(&gSamusData, FALSE) == SAMUS_ANIM_STATE_ENDED)
            gSamusData.currentAnimationFrame = 0;
    }

    BattleUpdateChargeCounter();
    SamusCallGfxFunctions();
    BattleUpdateChargeParticle();
}

static u8 BattleChargeNeeded(void)
{
    return (gEquipment.beamBombsActivation & BBF_CHARGE_BEAM) ? 20 : 36;
}

// With the screw attack, every jump is a screw attack
static void BattleStartJumpPose(void)
{
    if (gEquipment.suitMiscActivation & SMF_SCREW_ATTACK)
    {
        // The screw attack graphics function plays its own sound
        BattleSetSamusPose(SPOSE_SCREW_ATTACKING);
        gScrewSpeedAnimation.animationDurationCounter = 0;
        gScrewSpeedAnimation.currentAnimationFrame = 0;
    }
    else
    {
        BattleSetSamusPose(SPOSE_SPINNING);
        SoundPlay(SOUND_SPIN_JUMP);
    }
}

static s32 BattleJumpVelocity(void)
{
    if (gEquipment.suitMiscActivation & SMF_HIGH_JUMP)
        return -84; // 5.25 pixels per frame
    return -72;
}

// Applies suit and difficulty reductions, like contact damage does
static u16 BattleScaleDamage(u32 damage)
{
    SuitMiscFlags flags;

    flags = gEquipment.suitMiscActivation;
    if ((flags & SMF_ALL_SUITS) == SMF_ALL_SUITS)
        damage /= 2;
    else if (flags & SMF_GRAVITY_SUIT)
        damage = damage * 7 / 10;
    else if (flags & SMF_VARIA_SUIT)
        damage = damage * 8 / 10;

    if (gDifficulty == DIFF_EASY)
        damage /= 2;
    else if (gDifficulty == DIFF_HARD)
        damage *= 2;

    if (damage == 0)
        damage = 1;

    return damage;
}

static void BattleHurtSamus(u16 damage)
{
    damage = BattleScaleDamage(damage);

    if (gEquipment.currentEnergy > damage)
        gEquipment.currentEnergy -= damage;
    else
        gEquipment.currentEnergy = 0;

    gSamusData.invincibilityTimer = 40;
    BATTLE_DATA.hurtTimer = 20;
    SoundPlay(SOUND_HURT);
    BattlePopup(BPT_NUMBER, damage, FROM_Q(BATTLE_DATA.samusX), FROM_Q(BATTLE_DATA.samusY) - 44);
    BATTLE_DATA.needInfoRedraw = TRUE;
}

/* ------------------------------------------------------------------------------------------------
 * Enemies
 * ------------------------------------------------------------------------------------------------ */

static s32 BattleEnemyTop(struct BattleEnemy* pEnemy)
{
    return pEnemy->y + TO_Q(pEnemy->hbTop);
}

static s32 BattleEnemyCenterY(struct BattleEnemy* pEnemy)
{
    return pEnemy->y + TO_Q(pEnemy->hbTop + pEnemy->hbBottom) / 2;
}

static u32 BattleCountAlive(void)
{
    s32 i;
    u32 count;

    count = 0;
    for (i = 0; i < BATTLE_DATA.enemyCount; i++)
    {
        if (BATTLE_DATA.enemies[i].alive)
            count++;
    }

    return count;
}

// Stomps with the screw attack deal double damage to enemies weak to it
static u16 BattleScrewDamage(struct BattleEnemy* pEnemy, u16 damage)
{
    if ((gEquipment.suitMiscActivation & SMF_SCREW_ATTACK) && (pEnemy->weakness & WEAKNESS_SPEEDBOOSTER_SCREW_ATTACK))
        return damage * 2;

    return damage;
}

static void BattleFreezeEnemy(struct BattleEnemy* pEnemy)
{
    pEnemy->frozenTurns = 2;
    BattlePopup(BPT_FROZEN, 0, FROM_Q(pEnemy->x), FROM_Q(BattleEnemyTop(pEnemy)) - 34);
}

static void BattleDamageEnemy(struct BattleEnemy* pEnemy, u16 damage)
{
    if (!pEnemy->alive)
        return;

    BattlePopup(BPT_NUMBER, damage, FROM_Q(pEnemy->x), FROM_Q(BattleEnemyTop(pEnemy)) - 10);
    pEnemy->flashTimer = 16;

    if (pEnemy->hp > damage)
    {
        pEnemy->hp -= damage;
        SoundPlay(SOUND_ZOOMER_DAMAGED);
    }
    else
    {
        pEnemy->hp = 0;
        pEnemy->alive = FALSE;
        pEnemy->frozenTurns = 0;
        pEnemy->deathTimer = 30;
        SoundPlay(SOUND_SPRITE_EXPLOSION_MEDIUM);
    }
}

// Checks the sprite weaknesses, returns 0 if immune
static u16 BattleEnemyWeaknessDamage(struct BattleEnemy* pEnemy, u16 damage, u8 weakness)
{
    if (pEnemy->weakness & weakness)
        return damage;

    BattlePopup(BPT_NO_EFFECT, 0, FROM_Q(pEnemy->x), FROM_Q(BattleEnemyTop(pEnemy)) - 10);
    return 0;
}

static const u8 sBattleOamDims[3][4][2] = {
    [OAM_SHAPE_SQUARE] = { { 8, 8 }, { 16, 16 }, { 32, 32 }, { 64, 64 } },
    [OAM_SHAPE_HORIZONTAL] = { { 16, 8 }, { 32, 8 }, { 32, 16 }, { 64, 32 } },
    [OAM_SHAPE_VERTICAL] = { { 8, 16 }, { 8, 32 }, { 16, 32 }, { 32, 64 } },
};

// Computes the pixel bounds of the first frame of an animation, slightly shrunk
static void BattleGetFrameBounds(const struct FrameData* pOam, s16* pTop, s16* pBottom, s16* pLeft, s16* pRight)
{
    const u16* src;
    s32 partCount;
    s32 i;
    s32 y;
    s32 x;
    u32 shape;
    u32 size;
    s32 top;
    s32 bottom;
    s32 left;
    s32 right;

    src = pOam[0].pFrame;
    partCount = *src++;

    top = 0x7FFF;
    left = 0x7FFF;
    bottom = -0x7FFF;
    right = -0x7FFF;

    for (i = 0; i < partCount; i++, src += 3)
    {
        y = (s8)(src[0] & 0xFF);
        shape = (src[0] >> 14) & 3;
        x = src[1] & 0x1FF;
        if (x & 0x100)
            x -= 0x200;
        size = (src[1] >> 14) & 3;

        if (shape > OAM_SHAPE_VERTICAL)
            continue;

        if (y < top)
            top = y;
        if (x < left)
            left = x;
        if (y + sBattleOamDims[shape][size][1] > bottom)
            bottom = y + sBattleOamDims[shape][size][1];
        if (x + sBattleOamDims[shape][size][0] > right)
            right = x + sBattleOamDims[shape][size][0];
    }

    if (top > bottom)
    {
        top = -16;
        bottom = 0;
        left = -8;
        right = 8;
    }

    // Graphics usually have a bit of empty space around them
    *pTop = top + 2;
    *pBottom = bottom - 1;
    *pLeft = left + 2;
    *pRight = right - 2;
}

// Copies the drawing information of a sprite currently in the room
static void BattleInitEnemyFromSprite(struct BattleEnemy* pEnemy, struct SpriteData* pSprite,
    const struct BattleEnemyDef* pDef)
{
    u16 health;

    DMA3_COPY_16(pSprite, &pEnemy->spr, sizeof(struct SpriteData) / 2);
    pEnemy->pDef = pDef;
    pEnemy->spr.pOam = pDef->pIdleOam;
    pEnemy->spr.currentAnimationFrame = 0;
    pEnemy->spr.animationDurationCounter = 0;
    pEnemy->spr.status &= ~(SPRITE_STATUS_X_FLIP | SPRITE_STATUS_Y_FLIP | SPRITE_STATUS_NOT_DRAWN);

    if (pSprite->freezeTimer != 0)
        pEnemy->spr.paletteRow = pSprite->absolutePaletteRow;

    // The live sprite's hitbox depends on its pose (e.g. zoomers on walls/ceilings have rotated hitboxes),
    // so use the bounds of the idle animation, which is always the "on the ground, facing left" one
    BattleGetFrameBounds(pDef->pIdleOam, &pEnemy->hbTop, &pEnemy->hbBottom, &pEnemy->hbLeft, &pEnemy->hbRight);

    // Sanitize odd hitboxes
    if (pEnemy->hbBottom - pEnemy->hbTop < 8)
    {
        pEnemy->hbTop = -12;
        pEnemy->hbBottom = 0;
    }
    if (pEnemy->hbRight - pEnemy->hbLeft < 8)
    {
        pEnemy->hbLeft = -8;
        pEnemy->hbRight = 8;
    }

    health = GET_PSPRITE_HEALTH(pSprite->spriteId);
    if (health > 40)
        health = 40 + (health - 40) / 4;
    if (health == 0)
        health = 1;

    pEnemy->hp = health;
    pEnemy->maxHp = health;
    pEnemy->contactDamage = GET_PSPRITE_DAMAGE(pSprite->spriteId);
    if (pEnemy->contactDamage == 0)
        pEnemy->contactDamage = 4;
    pEnemy->weakness = GET_PSPRITE_WEAKNESS(pSprite->spriteId) & 0xFF;
    pEnemy->freezeMask = GET_PSPRITE_WEAKNESS(pSprite->spriteId) >> 8;
    pEnemy->alive = TRUE;
}

static void BattleBuildParty(void)
{
    struct SpriteData* pLead;
    const struct BattleEnemyDef* pDef;
    u8 candidates[MAX_AMOUNT_OF_SPRITES];
    u8 candidateCount;
    s32 i;
    s32 count;
    s32 maxCount;
    u32 roll;
    s32 spacing;
    struct BattleEnemy* pEnemy;
    struct SpriteData* pSource;

    pLead = &gSpriteData[gBattleRequest.primarySlot];
    pDef = BattleGetEnemyDef(pLead->spriteId);
    BATTLE_DATA.leadSpriteId = pLead->spriteId;

    // Other enemies currently in the room
    candidateCount = 0;
    for (i = 0; i < MAX_AMOUNT_OF_SPRITES; i++)
    {
        if (i == gBattleRequest.primarySlot)
            continue;
        if (!(gSpriteData[i].status & SPRITE_STATUS_EXISTS) || gSpriteData[i].properties & (SP_SECONDARY_SPRITE | SP_DESTROYED))
            continue;
        if (gSpriteData[i].health == 0 || gSpriteData[i].freezeTimer != 0)
            continue;
        if (BattleGetEnemyDef(gSpriteData[i].spriteId) == NULL)
            continue;

        candidates[candidateCount++] = i;
    }

    roll = BattleRand() % 16;
    if (roll < 5)
        count = 1;
    else if (roll < 11)
        count = 2;
    else if (roll < 14)
        count = 3;
    else
        count = 4;

    maxCount = (pDef->flags & BEF_BIG) ? 2 : BATTLE_MAX_ENEMIES;
    if ((pDef->flags & BEF_NO_CLONES) && candidateCount == 0)
        maxCount = 1;
    if (count > maxCount)
        count = maxCount;

    BattleInitEnemyFromSprite(&BATTLE_DATA.enemies[0], pLead, pDef);

    for (i = 1; i < count; i++)
    {
        pSource = pLead;
        if (candidateCount != 0 && ((pDef->flags & BEF_NO_CLONES) || BattleRand() % 2))
            pSource = &gSpriteData[candidates[BattleRand() % candidateCount]];

        BattleInitEnemyFromSprite(&BATTLE_DATA.enemies[i], pSource, BattleGetEnemyDef(pSource->spriteId));
    }

    BATTLE_DATA.enemyCount = count;

    // Place them on the right side
    spacing = count > 2 ? 26 : 36;
    for (i = 0; i < count; i++)
    {
        pEnemy = &BATTLE_DATA.enemies[i];
        pEnemy->homeX = TO_Q(SCREEN_W - 32 - (count - 1 - i) * spacing - (i % 2) * 4);

        if (pEnemy->pDef->flags & BEF_CEILING)
            pEnemy->homeY = TO_Q(CEILING_Y + 8 - pEnemy->hbTop);
        else if (pEnemy->pDef->flags & BEF_FLYING)
            pEnemy->homeY = TO_Q(FLYING_Y - (pEnemy->hbTop + pEnemy->hbBottom) / 2) - TO_Q((i % 2) * 10);
        else
            pEnemy->homeY = TO_Q(FLOOR_Y - pEnemy->hbBottom);

        pEnemy->x = pEnemy->homeX;
        pEnemy->y = pEnemy->homeY;
    }
}

// Frozen enemies use the game's freeze palette, like in gameplay
static u8 BattleEnemyPaletteRow(struct BattleEnemy* pEnemy)
{
    struct SpriteData* pSpr;

    pSpr = &pEnemy->spr;
    if (pEnemy->frozenTurns != 0 && pEnemy->alive)
        return NBR_OF_PALETTE_ROWS - (pSpr->spritesetGfxSlot + pSpr->frozenPaletteRowOffset) - SPRITE_FREEZE_PALETTE_OFFSET;

    return pSpr->paletteRow;
}

static void BattleDrawEnemies(void)
{
    s32 i;
    struct BattleEnemy* pEnemy;
    struct SpriteData* pSpr;

    for (i = 0; i < BATTLE_DATA.enemyCount; i++)
    {
        pEnemy = &BATTLE_DATA.enemies[i];
        pSpr = &pEnemy->spr;

        if (!pEnemy->alive)
        {
            if (pEnemy->deathTimer == 0)
                continue;
            pEnemy->deathTimer--;
            if (pEnemy->deathTimer & 2)
                continue;
        }
        else
        {
            if (pEnemy->frozenTurns == 0)
                SpriteUpdateAnimation(pSpr);
        }

        if (pEnemy->flashTimer != 0)
        {
            pEnemy->flashTimer--;
            if (pEnemy->flashTimer & 2)
                continue;
        }

        BattleDrawFrame(pSpr->pOam, pSpr->currentAnimationFrame, FROM_Q(pEnemy->x), FROM_Q(pEnemy->y),
            pEnemy->vx > 0, pSpr->spritesetGfxSlot * 64,
            pSpr->spritesetGfxSlot + BattleEnemyPaletteRow(pEnemy), 1);
    }
}

/* ------------------------------------------------------------------------------------------------
 * Projectile visuals
 * ------------------------------------------------------------------------------------------------ */

static const struct FrameData* BattleProjectileOam(u8 type, struct BattleEnemy* pOwner)
{
    switch (type)
    {
        case BPROJ_FIREBALL:
            return sDragonFireballOam_Moving;
        case BPROJ_ROCK:
            return sPolypProjectileOam_Left;
        case BPROJ_LASER:
            return sSpacePirateLaserOam_Forward;
        case BPROJ_SPARK:
            return sAtomicElectricityOam_MovingHorizontal;
        case BPROJ_SHARD:
            return sSkreeExplosionOam_GoingDown;
        case BPROJ_EYE_SHOT:
            return sSearchlightEyeProjectileOam_Moving;
        case BPROJ_ZEELA_EYE:
            return sZeelaEyesOam_Idle;
        case BPROJ_CLONE:
            return pOwner->pDef->pIdleOam;
    }

    return NULL;
}

static void BattleDrawProjectiles(void)
{
    s32 i;
    struct BattleProj* pProj;
    struct BattleEnemy* pOwner;
    const struct BattleAttack* pAttack;
    const struct FrameData* pOam;

    pOwner = &BATTLE_DATA.enemies[BATTLE_DATA.actor];
    pAttack = &sBattleAttacks[BATTLE_DATA.attack];
    pOam = BattleProjectileOam(pAttack->projectile, pOwner);

    for (i = 0; i < BATTLE_MAX_PROJECTILES; i++)
    {
        pProj = &BATTLE_DATA.projs[i];
        if (!pProj->active)
            continue;

        if (pOam == NULL)
        {
            BattleDrawOrb(FROM_Q(pProj->x), FROM_Q(pProj->y));
        }
        else
        {
            BattleUpdateAnim(pOam, &pProj->frame, &pProj->adc);
            BattleDrawFrame(pOam, pProj->frame, FROM_Q(pProj->x), FROM_Q(pProj->y), pProj->vx > 0,
                pOwner->spr.spritesetGfxSlot * 64, pOwner->spr.spritesetGfxSlot + pOwner->spr.paletteRow, 1);
        }
    }
}

static void BattleDrawShot(void)
{
    struct BattleShot* pShot;

    pShot = &BATTLE_DATA.shot;
    if (!pShot->active)
        return;

    if (pShot->pOam == NULL)
    {
        BattleDrawOrb(FROM_Q(pShot->x), FROM_Q(pShot->y));
        return;
    }

    BattleUpdateAnim(pShot->pOam, &pShot->frame, &pShot->adc);
    // Projectile graphics face left, flip them when going right (vertical shots aren't flipped)
    BattleDrawFrame(pShot->pOam, pShot->frame, FROM_Q(pShot->x), FROM_Q(pShot->y), pShot->dir != ACD_UP && pShot->vx > 0,
        0, 0, 1);
}

static const struct FrameData* BattleBeamOam(u8 charged);

static const struct FrameData* BattleBeamOamDirection(u8 charged, u8 direction)
{
    u16 bba;
    u8 diag;

    if (direction == ACD_FORWARD)
        return BattleBeamOam(charged);

    diag = direction == ACD_DIAGONALLY_UP;
    bba = gEquipment.beamBombsActivation;
    if (gEquipment.suitType == SUIT_SUITLESS)
        return diag ? (charged ? sChargedNormalBeamOam_Diagonal : sNormalBeamOam_Diagonal) :
            (charged ? sChargedNormalBeamOam_Vertical : sNormalBeamOam_Vertical);

    if (bba & BBF_PLASMA_BEAM)
    {
        if (bba & BBF_WAVE_BEAM)
            return diag ? (charged ? sChargedPlasmaBeamOam_Diagonal_Wave : sPlasmaBeamOam_Diagonal_Wave) :
                (charged ? sChargedPlasmaBeamOam_Vertical_Wave : sPlasmaBeamOam_Vertical_Wave);
        return diag ? (charged ? sChargedPlasmaBeamOam_Diagonal_NoWave : sPlasmaBeamOam_Diagonal_NoWave) :
            (charged ? sChargedPlasmaBeamOam_Vertical_NoWave : sPlasmaBeamOam_Vertical_NoWave);
    }
    if (bba & BBF_WAVE_BEAM)
        return diag ? (charged ? sChargedWaveBeamOam_Diagonal : sWaveBeamOam_Diagonal) :
            (charged ? sChargedWaveBeamOam_Vertical : sWaveBeamOam_Vertical);
    if (bba & BBF_ICE_BEAM)
        return diag ? (charged ? sChargedIceBeamOam_Diagonal : sIceBeamOam_Diagonal) :
            (charged ? sChargedIceBeamOam_Vertical : sIceBeamOam_Vertical);
    if (bba & BBF_LONG_BEAM)
        return diag ? (charged ? sChargedLongBeamOam_Diagonal : sLongBeamOam_Diagonal) :
            (charged ? sChargedLongBeamOam_Vertical : sLongBeamOam_Vertical);

    return diag ? (charged ? sChargedNormalBeamOam_Diagonal : sNormalBeamOam_Diagonal) :
        (charged ? sChargedNormalBeamOam_Vertical : sNormalBeamOam_Vertical);
}

static const struct FrameData* BattleBeamOam(u8 charged)
{
    u16 bba;

    bba = gEquipment.beamBombsActivation;
    if (gEquipment.suitType == SUIT_SUITLESS)
        return charged ? sChargedNormalBeamOam_Horizontal : sNormalBeamOam_Horizontal;

    if (bba & BBF_PLASMA_BEAM)
    {
        if (bba & BBF_WAVE_BEAM)
            return charged ? sChargedPlasmaBeamOam_Horizontal_Wave : sPlasmaBeamOam_Horizontal_Wave;
        return charged ? sChargedPlasmaBeamOam_Horizontal_NoWave : sPlasmaBeamOam_Horizontal_NoWave;
    }
    if (bba & BBF_WAVE_BEAM)
        return charged ? sChargedWaveBeamOam_Horizontal : sWaveBeamOam_Horizontal;
    if (bba & BBF_ICE_BEAM)
        return charged ? sChargedIceBeamOam_Horizontal : sIceBeamOam_Horizontal;
    if (bba & BBF_LONG_BEAM)
        return charged ? sChargedLongBeamOam_Horizontal : sLongBeamOam_Horizontal;

    return charged ? sChargedNormalBeamOam_Horizontal : sNormalBeamOam_Horizontal;
}

// Which weaknesses let a beam hurt an enemy
static u8 BattleBeamWeaknessMask(u8 charged)
{
    if (charged)
        return WEAKNESS_BEAM_BOMBS | WEAKNESS_CHARGE_BEAM_PISTOL;

    return WEAKNESS_BEAM_BOMBS;
}

static u16 BattleBeamDamage(u8 charged)
{
    u16 bba;
    u16 damage;

    bba = gEquipment.beamBombsActivation;
    damage = 2;
    if (bba & BBF_LONG_BEAM)
        damage += 1;
    if (bba & BBF_ICE_BEAM)
        damage += 1;
    if (bba & BBF_WAVE_BEAM)
        damage += 1;
    if (bba & BBF_PLASMA_BEAM)
        damage += 2;

    if (charged)
        damage *= 4;

    return damage;
}

/* ------------------------------------------------------------------------------------------------
 * Frame rendering
 * ------------------------------------------------------------------------------------------------ */

static void BattleRender(void)
{
    BattleDrawPopups();
    BattleDrawShot();

    if (BATTLE_DATA.powerBombPlaced)
    {
        BattleUpdateAnim(sPowerBombOam_Slow, &BATTLE_DATA.powerBombFrame, &BATTLE_DATA.powerBombAdc);
        BattleDrawFrame(sPowerBombOam_Slow, BATTLE_DATA.powerBombFrame, BATTLE_DATA.powerBombX, FLOOR_Y - 4,
            FALSE, 0, 0, 1);
    }
    BattleDrawProjectiles();

    if (BATTLE_DATA.samusVisible)
    {
        u8 subGameMode;

        BattleUpdateSamusGraphics();

        // Particles only run while "playing"
        subGameMode = gSubGameMode1;
        gSubGameMode1 = SUB_GAME_MODE_PLAYING;
        ParticleProcessAll();
        gSubGameMode1 = subGameMode;

        SamusDraw();
    }

    BattleDrawEnemies();
    ResetFreeOam();

    if (BATTLE_DATA.needInfoRedraw)
    {
        BATTLE_DATA.needInfoRedraw = FALSE;
        BattleDrawInfo();
    }
}

static void BattleVBlank(void)
{
    DMA3_COPY_32(gOamData, OAM_BASE, OAM_SIZE / sizeof(u32));
    TransferSamusGraphics(TRUE, &gSamusPhysics);

    WRITE_16(REG_BG0HOFS, 0);
    WRITE_16(REG_BG0VOFS, 0);
    WRITE_16(REG_BG1HOFS, 0);
    WRITE_16(REG_BG1VOFS, 0);
    WRITE_16(REG_BG2HOFS, 0);
    WRITE_16(REG_BG2VOFS, 0);
    WRITE_16(REG_BG3HOFS, BATTLE_DATA.bg3X);
    WRITE_16(REG_BG3VOFS, BATTLE_DATA.bg3Y);
    WRITE_16(REG_BLDY, gWrittenToBldy_NonGameplay);
}

static void BattleVBlankEmpty(void)
{
    vu8 c = 0;
}

/* ------------------------------------------------------------------------------------------------
 * Init / exit
 * ------------------------------------------------------------------------------------------------ */

static void BattleBackupSamus(void)
{
    s32 i;

    BATTLE_DATA.samusBackup = gSamusData;
    BATTLE_DATA.weaponBackup = gSamusWeaponInfo;
    BATTLE_DATA.screwBackup = gScrewSpeedAnimation;
    for (i = 0; i < ARRAY_SIZE(gSamusEnvironmentalEffects); i++)
    {
        BATTLE_DATA.envBackup[i] = gSamusEnvironmentalEffects[i];
        gSamusEnvironmentalEffects[i].type = ENV_EFFECT_NONE;
    }

    BATTLE_DATA.bg1XBackup = gBg1XPosition;
    BATTLE_DATA.bg1YBackup = gBg1YPosition;
    BATTLE_DATA.prevXBackup = gPreviousXPosition;
    BATTLE_DATA.prevYBackup = gPreviousYPosition;
    BATTLE_DATA.echoActiveBackup = gSamusEcho.active;
    BATTLE_DATA.onTopBackup = gSamusOnTopOfBackgrounds;
    BATTLE_DATA.disableDrawingBackup = gDisableDrawingSamusAndScrolling;

    gBg1XPosition = 0;
    gBg1YPosition = 0;
    gSamusEcho.active = FALSE;
    gScrewSpeedAnimation.flag = 0;
    gSamusOnTopOfBackgrounds = TRUE;
    gDisableDrawingSamusAndScrolling = FALSE;
    gSamusPhysics.slowedByLiquid = FALSE;

    gSamusData.direction = KEY_RIGHT;
    gSamusData.armCannonDirection = ACD_FORWARD;
    gSamusData.invincibilityTimer = 0;
    gSamusData.turning = FALSE;
    gSamusData.pose = SPOSE_NONE;
    BattleSetSamusPose(SPOSE_STANDING);
    gSamusWeaponInfo.chargeCounter = 0;
    gSamusWeaponInfo.weaponHighlighted = 0;
    gSamusWeaponInfo.beamReleasePaletteTimer = 0;
}

static void BattleRestoreSamus(void)
{
    s32 i;

    gSamusData = BATTLE_DATA.samusBackup;
    gSamusWeaponInfo = BATTLE_DATA.weaponBackup;
    gScrewSpeedAnimation = BATTLE_DATA.screwBackup;
    for (i = 0; i < ARRAY_SIZE(gSamusEnvironmentalEffects); i++)
        gSamusEnvironmentalEffects[i] = BATTLE_DATA.envBackup[i];

    gBg1XPosition = BATTLE_DATA.bg1XBackup;
    gBg1YPosition = BATTLE_DATA.bg1YBackup;
    gPreviousXPosition = BATTLE_DATA.prevXBackup;
    gPreviousYPosition = BATTLE_DATA.prevYBackup;
    gSamusEcho.active = BATTLE_DATA.echoActiveBackup;
    gSamusOnTopOfBackgrounds = BATTLE_DATA.onTopBackup;
    gDisableDrawingSamusAndScrolling = BATTLE_DATA.disableDrawingBackup;
    gSamusWeaponInfo.chargeCounter = 0;

    // No leftover knockback from the contact that started the battle
    gSamusData.xVelocity = 0;
}

static void BattleInit(void)
{
    s32 i;

    CallbackSetVblank(BattleVBlankEmpty);
    WRITE_16(REG_DISPCNT, DCNT_BLANK);

    // Save sprite graphics, restored by InitAndLoadGenerics like after the pause screen
    DMA3_COPY_32(VRAM_OBJ, BATTLE_OBJ_VRAM_SAVE, 0x8000 / sizeof(u32));

    BitFill(3, 0, &BATTLE_DATA, sizeof(BATTLE_DATA), 32);
    BATTLE_DATA.rng = gFrameCounter16Bit * 2654435761u + gSamusData.xPosition + (gSamusData.yPosition << 16);

    BattleBuildParty();
    BATTLE_DATA.fontSlot = BattlePickFontSlot();

    // Room particles shouldn't show up in the battle (they're reset when gameplay resumes)
    for (i = 0; i < MAX_AMOUNT_OF_PARTICLES; i++)
        gParticleEffects[i].status = 0;

    BattleBackupSamus();
    BATTLE_DATA.samusX = TO_Q(SAMUS_HOME_X);
    BATTLE_DATA.samusY = TO_Q(FLOOR_Y);
    BATTLE_DATA.samusVisible = TRUE;

    // The fade to this screen blacked out palette RAM, restore the copy it saved beforehand
    DMA3_COPY_16(COLOR_DATA_BG_EWRAM2, PALRAM_BASE, PAL_SIZE / sizeof(u16));
    DMA3_COPY_16(COLOR_DATA_OBJ_EWRAM2, PALRAM_OBJ, PAL_SIZE / sizeof(u16));

    BattleLoadFont();
    BattleLoadArena();
    BattleDrawInfo();

    WRITE_16(REG_BG0CNT, CREATE_BGCNT(0, 0, BGCNT_HIGH_PRIORITY, BGCNT_SIZE_256x256));
    WRITE_16(REG_BG1CNT, CREATE_BGCNT(1, 2, BGCNT_LOW_MID_PRIORITY, BGCNT_SIZE_256x256));
    WRITE_16(REG_BG2CNT, CREATE_BGCNT(1, 4, BGCNT_LOW_MID_PRIORITY, BGCNT_SIZE_256x256));
    WRITE_16(REG_BG3CNT, (gIoRegistersBackup.BG3CNT & ~3) | BGCNT_LOW_PRIORITY);

    WRITE_16(REG_BLDCNT, BLDCNT_BG0_FIRST_TARGET_PIXEL | BLDCNT_BG1_FIRST_TARGET_PIXEL | BLDCNT_BG2_FIRST_TARGET_PIXEL |
        BLDCNT_BG3_FIRST_TARGET_PIXEL | BLDCNT_OBJ_FIRST_TARGET_PIXEL | BLDCNT_BACKDROP_FIRST_TARGET_PIXEL |
        BLDCNT_BRIGHTNESS_DECREASE_EFFECT);
    gWrittenToBldy_NonGameplay = BLDY_MAX_VALUE;
    WRITE_16(REG_BLDY, gWrittenToBldy_NonGameplay);

    // Music
    BATTLE_DATA.savedMusic = gMusicInfo.musicTrack;
    BATTLE_DATA.savedMusicPriority = gMusicInfo.priority & 0x7F;
    PlayMusic(MUSIC_WORMS_BATTLE, 0);

    gNextOamSlot = 0;
    ResetFreeOam();

    for (i = 0; i < 3; i++)
    {
        gNextOamSlot = 0;
        BattleRender();
    }

    WRITE_16(REG_DISPCNT, DCNT_BG0 | DCNT_BG1 | DCNT_BG2 | DCNT_BG3 | DCNT_OBJ);
    CallbackSetVblank(BattleVBlank);
}

static void BattleExit(void)
{
    WRITE_16(REG_BLDY, BLDY_MAX_VALUE);
    gNextOamSlot = 0;
    ResetFreeOam();
    CallbackSetVblank(BattleVBlankEmpty);

    BattleRestoreSamus();

    // On defeat the game over screen takes care of the music
    if (gBattleResult != BATTLE_RESULT_DEFEAT)
        PlayMusic(BATTLE_DATA.savedMusic, BATTLE_DATA.savedMusicPriority);
}

/* ------------------------------------------------------------------------------------------------
 * Menu
 * ------------------------------------------------------------------------------------------------ */

static u8 BattleActionAvailable(u8 action)
{
    switch (action)
    {
        case BA_MISSILE:
            return gEquipment.currentMissiles != 0;
        case BA_SUPER:
            return gEquipment.currentSuperMissiles != 0;
        case BA_POWER_BOMB:
            return gEquipment.currentPowerBombs != 0;
    }

    return TRUE;
}

static void BattleBuildMenu(void)
{
    u8 count;

    count = 0;
    BATTLE_DATA.menuItems[count++] = BA_BEAM;
    BATTLE_DATA.menuItems[count++] = BA_JUMP;

    if (gEquipment.suitType != SUIT_SUITLESS)
    {
        if (gEquipment.maxMissiles != 0)
            BATTLE_DATA.menuItems[count++] = BA_MISSILE;
        if (gEquipment.maxSuperMissiles != 0)
            BATTLE_DATA.menuItems[count++] = BA_SUPER;
        if (gEquipment.maxPowerBombs != 0)
            BATTLE_DATA.menuItems[count++] = BA_POWER_BOMB;
    }

    BATTLE_DATA.menuItems[count++] = BA_RUN;
    BATTLE_DATA.menuCount = count;
    if (BATTLE_DATA.menuCursor >= count)
        BATTLE_DATA.menuCursor = 0;
}

static void BattleDrawMenu(void)
{
    s32 i;
    u8 col;
    u8 action;
    u8 pal;

    BattleTextClearRow(TEXT_ROW_MENU);
    BattleTextClearRow(TEXT_ROW_MENU + 1);
    col = 1;

    for (i = 0; i < BATTLE_DATA.menuCount; i++)
    {
        action = BATTLE_DATA.menuItems[i];
        pal = (i == BATTLE_DATA.menuCursor) ? BG_TEXT_PAL_HIGHLIGHT : BG_TEXT_PAL;

        if (i == 4)
            col = 1;

        if (i == BATTLE_DATA.menuCursor)
            BattleTextPrint(col, TEXT_ROW_MENU + i / 4, ">", BG_TEXT_PAL_HIGHLIGHT);

        if (BattleActionAvailable(action))
            BattleTextPrint(col + 1, TEXT_ROW_MENU + i / 4, sBattleActionNames[action], pal);
        else
            BattleTextPrint(col + 1, TEXT_ROW_MENU + i / 4, "-----", BG_TEXT_PAL);

        col += 7;
    }
}

static void BattleClearMenu(void)
{
    BattleTextClearRow(TEXT_ROW_MENU);
    BattleTextClearRow(TEXT_ROW_MENU + 1);
}

static u8 BattleNextAliveEnemy(u8 from, s8 direction)
{
    s32 i;
    s32 index;

    index = from;
    for (i = 0; i < BATTLE_DATA.enemyCount; i++)
    {
        index += direction;
        if (index < 0)
            index = BATTLE_DATA.enemyCount - 1;
        else if (index >= BATTLE_DATA.enemyCount)
            index = 0;

        if (BATTLE_DATA.enemies[index].alive)
            return index;
    }

    return from;
}

static void BattleMenu(void)
{
    u8 action;

    if (BATTLE_DATA.timer == 0 && BATTLE_DATA.powerBombPlaced)
    {
        // The power bomb set last turn explodes, that's Samus' whole turn
        BattleClearMenu();
        BATTLE_DATA.action = BA_POWER_BOMB;
        BATTLE_DATA.stage = BS_SAMUS_ACTION;
        BATTLE_DATA.phase = 0;
        return;
    }

    if (BATTLE_DATA.timer == 0)
    {
        BattleBuildMenu();
        BattleDrawMenu();
        BattleShowMessage("SAMUS'S TURN");
    }

    BATTLE_DATA.timer++;

    if (gChangedInput & (KEY_RIGHT | KEY_DOWN))
    {
        BATTLE_DATA.menuCursor = (BATTLE_DATA.menuCursor + 1) % BATTLE_DATA.menuCount;
        SoundPlay(SOUND_SUB_MENU_CURSOR);
        BattleDrawMenu();
    }
    else if (gChangedInput & (KEY_LEFT | KEY_UP))
    {
        BATTLE_DATA.menuCursor = (BATTLE_DATA.menuCursor + BATTLE_DATA.menuCount - 1) % BATTLE_DATA.menuCount;
        SoundPlay(SOUND_SUB_MENU_CURSOR);
        BattleDrawMenu();
    }
    else if (gChangedInput & KEY_A)
    {
        action = BATTLE_DATA.menuItems[BATTLE_DATA.menuCursor];
        if (!BattleActionAvailable(action))
        {
            SoundPlay(SOUND_REFUSE_MENU);
            return;
        }

        SoundPlay(SOUND_ACCEPT_CONFIRM_MENU);
        BATTLE_DATA.action = action;
        BATTLE_DATA.timer = 0;
        BATTLE_DATA.phase = 0;

        if (action == BA_BEAM || action == BA_JUMP || action == BA_MISSILE || action == BA_SUPER)
        {
            BATTLE_DATA.target = BattleNextAliveEnemy(BATTLE_DATA.enemyCount - 1, 1);
            BATTLE_DATA.stage = BS_TARGET;
            BattleShowMessage("CHOOSE A TARGET");
        }
        else
        {
            BattleClearMenu();
            BATTLE_DATA.stage = BS_SAMUS_ACTION;
            BATTLE_DATA.great = FALSE;
            BATTLE_DATA.aPressedEarly = FALSE;
        }
    }
}

static void BattleTarget(void)
{
    struct BattleEnemy* pEnemy;

    if (gChangedInput & (KEY_RIGHT | KEY_DOWN))
    {
        BATTLE_DATA.target = BattleNextAliveEnemy(BATTLE_DATA.target, 1);
        SoundPlay(SOUND_SUB_MENU_CURSOR);
    }
    else if (gChangedInput & (KEY_LEFT | KEY_UP))
    {
        BATTLE_DATA.target = BattleNextAliveEnemy(BATTLE_DATA.target, -1);
        SoundPlay(SOUND_SUB_MENU_CURSOR);
    }
    else if (gChangedInput & KEY_B)
    {
        BATTLE_DATA.stage = BS_MENU;
        BATTLE_DATA.timer = 0;
        return;
    }
    else if (gChangedInput & KEY_A)
    {
        SoundPlay(SOUND_ACCEPT_CONFIRM_MENU);
        BattleClearMenu();
        BATTLE_DATA.stage = BS_SAMUS_ACTION;
        BATTLE_DATA.great = FALSE;
        BATTLE_DATA.aPressedEarly = FALSE;
        BATTLE_DATA.timer = 0;
        BATTLE_DATA.phase = 0;
        return;
    }

    // Cursor over the target
    pEnemy = &BATTLE_DATA.enemies[BATTLE_DATA.target];
    if (gFrameCounter8Bit & 8)
        BattleDrawObjGlyph(FROM_Q(pEnemy->x) - 4, FROM_Q(BattleEnemyTop(pEnemy)) - 14, BattleGlyph('V'));
}

/* ------------------------------------------------------------------------------------------------
 * Samus actions
 * ------------------------------------------------------------------------------------------------ */

static void BattleFireShot(const struct FrameData* pOam, s32 targetX, s32 targetY, s32 speed)
{
    struct BattleShot* pShot;
    s32 dx;
    s32 dy;
    s32 frames;

    pShot = &BATTLE_DATA.shot;
    pShot->active = TRUE;
    pShot->dir = ACD_FORWARD;
    pShot->pOam = pOam;
    pShot->frame = 0;
    pShot->adc = 0;
    pShot->x = BATTLE_DATA.samusX + TO_Q(14);
    pShot->y = BATTLE_DATA.samusY - TO_Q(SAMUS_CHEST_OFFSET + 2);

    dx = targetX - pShot->x;
    dy = targetY - pShot->y;
    frames = BattleAbs(dx);
    if (BattleAbs(dy) > frames)
        frames = BattleAbs(dy);
    frames /= speed;
    if (frames == 0)
        frames = 1;

    pShot->vx = dx / frames;
    pShot->vy = dy / frames;
    pShot->life = frames;
}

// Returns TRUE once the shot reached its target, handles the "press A on impact" action command
static u8 BattleUpdateShotWithCommand(void)
{
    struct BattleShot* pShot;

    pShot = &BATTLE_DATA.shot;
    if (!pShot->active)
        return TRUE;

    if (gChangedInput & KEY_A)
    {
        if (pShot->life <= 6 && !BATTLE_DATA.aPressedEarly)
            BATTLE_DATA.great = TRUE;
        else
            BATTLE_DATA.aPressedEarly = TRUE;
    }

    pShot->x += pShot->vx;
    pShot->y += pShot->vy;
    if (pShot->life != 0)
        pShot->life--;

    if (pShot->life == 0)
    {
        pShot->active = FALSE;
        return TRUE;
    }

    return FALSE;
}

static void BattleApplyGreat(struct BattleEnemy* pEnemy, u16* pDamage)
{
    if (BATTLE_DATA.great && *pDamage != 0)
    {
        *pDamage = *pDamage * 3 / 2 + 1;
        BattlePopup(BPT_GREAT, 0, FROM_Q(pEnemy->x), FROM_Q(BattleEnemyTop(pEnemy)) - 22);
    }
}

static void BattleActionBeam(void)
{
    struct BattleEnemy* pEnemy;
    u16 damage;
    s32 i;
    u8 canFreeze;

    pEnemy = &BATTLE_DATA.enemies[BATTLE_DATA.target];

    switch (BATTLE_DATA.phase)
    {
        case 0:
            // No charging when attacking, that's only for counters
            BattleShowMessage("PRESS A AS IT HITS!");
            BATTLE_DATA.chargeTimer = 0;
            BATTLE_DATA.charged = FALSE;
            BATTLE_DATA.phase++;
            break;

        case 1:
            if (++BATTLE_DATA.timer < 20)
                break;

            BattleFireShot(BattleBeamOam(FALSE), pEnemy->x, BattleEnemyCenterY(pEnemy), TO_Q(4));
            SoundPlay(SOUND_BEAM_SHOT);
            BATTLE_DATA.phase++;
            break;

        case 2:
            if (!BattleUpdateShotWithCommand())
                break;

            // Like the game, the ice beam freezes freezable enemies, even those immune to beams (no damage then)
            canFreeze = (gEquipment.beamBombsActivation & BBF_ICE_BEAM) && (pEnemy->weakness & WEAKNESS_CAN_BE_FROZEN);

            if (canFreeze && !(pEnemy->weakness & BattleBeamWeaknessMask(BATTLE_DATA.charged)))
            {
                BattleFreezeEnemy(pEnemy);
                damage = 0;
            }
            else
            {
                damage = BattleEnemyWeaknessDamage(pEnemy, BattleBeamDamage(BATTLE_DATA.charged),
                    BattleBeamWeaknessMask(BATTLE_DATA.charged));
            }

            BattleApplyGreat(pEnemy, &damage);
            if (damage != 0)
            {
                BattleDamageEnemy(pEnemy, damage);

                // Uses the enemy's freeze chance, and only if the shot didn't kill it
                if (pEnemy->alive && canFreeze && !(BattleRand() & pEnemy->freezeMask))
                    BattleFreezeEnemy(pEnemy);

                // Plasma beams pass through every enemy
                if (gEquipment.beamBombsActivation & BBF_PLASMA_BEAM)
                {
                    for (i = 0; i < BATTLE_DATA.enemyCount; i++)
                    {
                        if (i != BATTLE_DATA.target && BATTLE_DATA.enemies[i].alive &&
                            (BATTLE_DATA.enemies[i].weakness & BattleBeamWeaknessMask(BATTLE_DATA.charged)))
                            BattleDamageEnemy(&BATTLE_DATA.enemies[i], damage / 2 + 1);
                    }
                }
            }

            BATTLE_DATA.timer = 0;
            BATTLE_DATA.phase++;
            break;

        default:
            if (++BATTLE_DATA.timer > 40)
                BATTLE_DATA.stage = BS_CHECK_END;
    }
}

static void BattleActionMissile(u8 super)
{
    struct BattleEnemy* pEnemy;
    u16 damage;
    s32 i;

    pEnemy = &BATTLE_DATA.enemies[BATTLE_DATA.target];

    switch (BATTLE_DATA.phase)
    {
        case 0:
            BATTLE_DATA.timer++;
            if (BATTLE_DATA.timer < 16)
                break;

            if (super)
            {
                gEquipment.currentSuperMissiles--;
                BattleFireShot(sSuperMissileOam_Horizontal, pEnemy->x, BattleEnemyCenterY(pEnemy), TO_Q(4));
                SoundPlay(SOUND_SUPER_MISSILE_SHOT);
            }
            else
            {
                gEquipment.currentMissiles--;
                BattleFireShot(sMissileOam_Horizontal, pEnemy->x, BattleEnemyCenterY(pEnemy), TO_Q(4));
                SoundPlay(SOUND_MISSILE_SHOT);
            }

            BATTLE_DATA.needInfoRedraw = TRUE;
            BattleShowMessage("PRESS A AS IT HITS!");
            BATTLE_DATA.phase++;
            break;

        case 1:
            if (!BattleUpdateShotWithCommand())
                break;

            SoundPlay(SOUND_MISSILE_EXPLOSION);
            if (super)
            {
                // Like the game: super missiles hurt anything weak to missiles or super missiles
                damage = BattleEnemyWeaknessDamage(pEnemy, SUPER_MISSILE_DAMAGE / 2, WEAKNESS_MISSILES | WEAKNESS_SUPER_MISSILES);
                BattleApplyGreat(pEnemy, &damage);
            }
            else
            {
                damage = BattleEnemyWeaknessDamage(pEnemy, MISSILE_DAMAGE / 2, WEAKNESS_MISSILES);
                BattleApplyGreat(pEnemy, &damage);
            }

            if (damage != 0)
                BattleDamageEnemy(pEnemy, damage);

            BATTLE_DATA.timer = 0;
            BATTLE_DATA.phase++;
            break;

        default:
            if (++BATTLE_DATA.timer > 40)
                BATTLE_DATA.stage = BS_CHECK_END;
    }
}

// Moves Samus along an arc between (startX, startY) and (endX, endY), returns TRUE when done
static u8 BattleSamusArc(u16 duration, s32 height)
{
    s32 t;
    s32 arc;

    t = BATTLE_DATA.timer;
    if (t > duration)
        t = duration;

    BATTLE_DATA.samusX = BATTLE_DATA.startX + (BATTLE_DATA.endX - BATTLE_DATA.startX) * t / duration;
    arc = 4 * height * t * (duration - t) / (duration * duration);
    BATTLE_DATA.samusY = BATTLE_DATA.startY + (BATTLE_DATA.endY - BATTLE_DATA.startY) * t / duration - arc;

    BATTLE_DATA.timer++;
    return t == duration;
}

static void BattleSetArc(s32 endX, s32 endY)
{
    BATTLE_DATA.startX = BATTLE_DATA.samusX;
    BATTLE_DATA.startY = BATTLE_DATA.samusY;
    BATTLE_DATA.endX = endX;
    BATTLE_DATA.endY = endY;
    BATTLE_DATA.timer = 0;
}

static void BattleActionJump(void)
{
    struct BattleEnemy* pEnemy;
    u16 damage;
    u8 maxStomps;

    pEnemy = &BATTLE_DATA.enemies[BATTLE_DATA.target];
    maxStomps = (gEquipment.suitMiscActivation & SMF_SPACE_JUMP) ? 3 : 2;

    switch (BATTLE_DATA.phase)
    {
        case 0:
            BattleShowMessage("PRESS A AS YOU LAND!");
            BattleStartJumpPose();
            BattleSetArc(pEnemy->x, BattleEnemyTop(pEnemy));
            BATTLE_DATA.hits = 0;
            BATTLE_DATA.great = FALSE;
            BATTLE_DATA.aPressedEarly = FALSE;
            BATTLE_DATA.phase++;
            break;

        case 1:
            if (gChangedInput & KEY_A)
            {
                if (BATTLE_DATA.timer >= 30 && !BATTLE_DATA.aPressedEarly)
                    BATTLE_DATA.great = TRUE;
                else
                    BATTLE_DATA.aPressedEarly = TRUE;
            }

            if (!BattleSamusArc(36, TO_Q(56)))
                break;

            // Landed on the enemy
            if ((pEnemy->pDef->flags & BEF_SPIKY))
            {
                BattlePopup(BPT_OUCH, 0, FROM_Q(BATTLE_DATA.samusX), FROM_Q(BATTLE_DATA.samusY) - 50);
                BattleHurtSamus(pEnemy->contactDamage / 4 + 1);
                BATTLE_DATA.great = FALSE;
            }
            else
            {
                damage = 3;
                if (gEquipment.suitMiscActivation & SMF_HIGH_JUMP)
                    damage += 2;
                BattleDamageEnemy(pEnemy, BattleScrewDamage(pEnemy, damage));
            }

            BATTLE_DATA.hits++;
            if (BATTLE_DATA.great && pEnemy->alive && BATTLE_DATA.hits < maxStomps)
            {
                BattlePopup(BPT_GREAT, 0, FROM_Q(pEnemy->x), FROM_Q(BattleEnemyTop(pEnemy)) - 22);
                BATTLE_DATA.great = FALSE;
                BATTLE_DATA.aPressedEarly = FALSE;
                BattleSetArc(pEnemy->x, BattleEnemyTop(pEnemy));
                BATTLE_DATA.phase = 2;
            }
            else
            {
                BattleSetArc(TO_Q(SAMUS_HOME_X), TO_Q(FLOOR_Y));
                BATTLE_DATA.phase = 3;
            }
            break;

        case 2:
            // Bounce
            if (gChangedInput & KEY_A)
            {
                if (BATTLE_DATA.timer >= 18 && !BATTLE_DATA.aPressedEarly)
                    BATTLE_DATA.great = TRUE;
                else
                    BATTLE_DATA.aPressedEarly = TRUE;
            }

            if (BattleSamusArc(24, TO_Q(32)))
            {
                // Resolve the landing on the next frame
                BATTLE_DATA.phase = 1;
                BATTLE_DATA.timer = 36;
            }
            break;

        case 3:
            if (!BattleSamusArc(30, TO_Q(40)))
                break;

            BattleSetSamusPose(SPOSE_STANDING);
            BATTLE_DATA.timer = 0;
            BATTLE_DATA.phase++;
            break;

        default:
            if (++BATTLE_DATA.timer > 30)
                BATTLE_DATA.stage = BS_CHECK_END;
    }
}

static void BattleActionPowerBomb(void)
{
    s32 i;
    u16 damage;

    switch (BATTLE_DATA.phase)
    {
        case 0:
            if (!BATTLE_DATA.powerBombPlaced)
            {
                // Place it in front of Samus, it'll explode on her next turn
                gEquipment.currentPowerBombs--;
                BATTLE_DATA.needInfoRedraw = TRUE;
                BATTLE_DATA.powerBombPlaced = TRUE;
                BATTLE_DATA.powerBombFrame = 0;
                BATTLE_DATA.powerBombAdc = 0;
                BATTLE_DATA.powerBombX = FROM_Q(BATTLE_DATA.samusX) + 32;
                BattleShowMessage("POWER BOMB SET!");
                SoundPlay(SOUND_POWER_BOMB_SET);
                BATTLE_DATA.timer = 0;
                BATTLE_DATA.phase = 2;
                break;
            }

            BATTLE_DATA.powerBombPlaced = FALSE;
            BattleShowMessage("POWER BOMB!");
            SoundPlay(SOUND_POWER_BOMB_EXPLOSION);
            WRITE_16(REG_BLDCNT, BLDCNT_BG0_FIRST_TARGET_PIXEL | BLDCNT_BG1_FIRST_TARGET_PIXEL | BLDCNT_BG2_FIRST_TARGET_PIXEL |
                BLDCNT_BG3_FIRST_TARGET_PIXEL | BLDCNT_OBJ_FIRST_TARGET_PIXEL | BLDCNT_BACKDROP_FIRST_TARGET_PIXEL |
                BLDCNT_BRIGHTNESS_INCREASE_EFFECT);
            BATTLE_DATA.timer = 0;
            BATTLE_DATA.phase++;
            break;

        case 1:
            BATTLE_DATA.timer++;
            if (BATTLE_DATA.timer <= 16)
                gWrittenToBldy_NonGameplay = BATTLE_DATA.timer;
            else if (BATTLE_DATA.timer <= 48)
                gWrittenToBldy_NonGameplay = (48 - BATTLE_DATA.timer) / 2;

            if (BATTLE_DATA.timer == 16)
            {
                for (i = 0; i < BATTLE_DATA.enemyCount; i++)
                {
                    if (!BATTLE_DATA.enemies[i].alive)
                        continue;
                    damage = BattleEnemyWeaknessDamage(&BATTLE_DATA.enemies[i], POWER_BOMB_DAMAGE / 2, WEAKNESS_POWER_BOMB);
                    if (damage != 0)
                        BattleDamageEnemy(&BATTLE_DATA.enemies[i], damage);
                }
            }

            if (BATTLE_DATA.timer > 48)
            {
                gWrittenToBldy_NonGameplay = 0;
                WRITE_16(REG_BLDCNT, BLDCNT_BG0_FIRST_TARGET_PIXEL | BLDCNT_BG1_FIRST_TARGET_PIXEL | BLDCNT_BG2_FIRST_TARGET_PIXEL |
                    BLDCNT_BG3_FIRST_TARGET_PIXEL | BLDCNT_OBJ_FIRST_TARGET_PIXEL | BLDCNT_BACKDROP_FIRST_TARGET_PIXEL |
                    BLDCNT_BRIGHTNESS_DECREASE_EFFECT);
                BATTLE_DATA.timer = 0;
                BATTLE_DATA.phase++;
            }
            break;

        default:
            if (++BATTLE_DATA.timer > 30)
                BATTLE_DATA.stage = BS_CHECK_END;
    }
}

static void BattleActionRun(void)
{
    u8 success;

    switch (BATTLE_DATA.phase)
    {
        case 0:
            if (gEquipment.suitMiscActivation & SMF_SPEEDBOOSTER)
                success = TRUE;
            else
                success = BattleRand() % 100 < 60;

            if (success)
            {
                BattleShowMessage("ESCAPED!");
                gSamusData.direction = KEY_LEFT;
                BattleSetSamusPose(SPOSE_RUNNING);
                BATTLE_DATA.phase = 1;
            }
            else
            {
                BattleShowMessage("CAN'T ESCAPE!");
                SoundPlay(SOUND_REFUSE_MENU);
                BATTLE_DATA.phase = 2;
            }
            BATTLE_DATA.timer = 0;
            break;

        case 1:
            BATTLE_DATA.samusX -= TO_Q(3);
            if (BATTLE_DATA.samusX < TO_Q(-24))
            {
                BATTLE_DATA.samusVisible = FALSE;
                BATTLE_DATA.stage = BS_ESCAPED;
                BATTLE_DATA.timer = 0;
            }
            break;

        default:
            if (++BATTLE_DATA.timer > 40)
            {
                // Failed to escape, the enemies play
                BATTLE_DATA.action = 0xFF;
                BATTLE_DATA.stage = BS_ENEMY_TURN;
                BATTLE_DATA.actor = 0;
                BATTLE_DATA.timer = 0;
            }
    }
}

static void BattleSamusAction(void)
{
    switch (BATTLE_DATA.action)
    {
        case BA_BEAM:
            BattleActionBeam();
            break;
        case BA_JUMP:
            BattleActionJump();
            break;
        case BA_MISSILE:
            BattleActionMissile(FALSE);
            break;
        case BA_SUPER:
            BattleActionMissile(TRUE);
            break;
        case BA_POWER_BOMB:
            BattleActionPowerBomb();
            break;
        case BA_RUN:
            BattleActionRun();
            break;
    }
}

/* ------------------------------------------------------------------------------------------------
 * Samus defending
 * ------------------------------------------------------------------------------------------------ */

// Picks the arm cannon direction that best lines up with the closest threat, and gives that threat's position
static u8 BattleAimAtClosestThreat(s32* pTargetX, s32* pTargetY)
{
    struct BattleEnemy* pActor;
    s32 i;
    s32 originX;
    s32 originY;
    s32 targetX;
    s32 targetY;
    s32 bestDist;
    s32 dist;
    s32 dx;
    s32 dy;

    originX = BATTLE_DATA.samusX;
    originY = BATTLE_DATA.samusY - TO_Q(SAMUS_CHEST_OFFSET);

    pActor = &BATTLE_DATA.enemies[BATTLE_DATA.actor];
    targetX = pActor->x;
    targetY = BattleEnemyCenterY(pActor);
    bestDist = BattleAbs(targetX - originX) + BattleAbs(targetY - originY);
    if (!pActor->alive)
        bestDist = 0x7FFFFFFF;

    for (i = 0; i < BATTLE_MAX_PROJECTILES; i++)
    {
        if (!BATTLE_DATA.projs[i].active || BATTLE_DATA.projs[i].knocked)
            continue;

        dist = BattleAbs(BATTLE_DATA.projs[i].x - originX) + BattleAbs(BATTLE_DATA.projs[i].y - originY);
        if (dist < bestDist)
        {
            bestDist = dist;
            targetX = BATTLE_DATA.projs[i].x;
            targetY = BATTLE_DATA.projs[i].y;
        }
    }

    *pTargetX = targetX;
    *pTargetY = targetY;

    dx = targetX - originX;
    dy = originY - targetY; // Positive is up

    // Behind Samus (or nothing to aim at): forward
    if (bestDist == 0x7FFFFFFF || dx < 0)
        return ACD_FORWARD;

    // tan(22.5) ~= 0.414, tan(67.5) ~= 2.414
    if (dy * 1000 <= dx * 414)
        return ACD_FORWARD;
    if (dy * 1000 <= dx * 2414)
        return ACD_DIAGONALLY_UP;

    return ACD_UP;
}

static void BattleSamusDefendInput(u8 counter)
{
    struct BattleShot* pShot;
    s32 targetX;
    s32 targetY;
    s32 dist;
    s32 dx;
    s32 dy;

    // Default target: straight ahead
    targetX = BATTLE_DATA.samusX + TO_Q(64);
    targetY = BATTLE_DATA.samusY - TO_Q(SAMUS_CHEST_OFFSET);

    // Jumping, only against attacks that can be jumped
    if (counter == BATTLE_COUNTER_JUMP && !BATTLE_DATA.airborne && (gChangedInput & KEY_A))
    {
        BATTLE_DATA.airborne = TRUE;
        BATTLE_DATA.samusVy = BattleJumpVelocity();
        BattleStartJumpPose();
    }

    if (BATTLE_DATA.airborne)
    {
        BATTLE_DATA.samusVy += GRAVITY;
        BATTLE_DATA.samusY += BATTLE_DATA.samusVy;
        if (BATTLE_DATA.samusY >= TO_Q(FLOOR_Y))
        {
            BATTLE_DATA.samusY = TO_Q(FLOOR_Y);
            BATTLE_DATA.samusVy = 0;
            BATTLE_DATA.airborne = FALSE;
            BattleSetSamusPose(SPOSE_STANDING);
        }
    }

    // Aim at the closest threat (forward, diagonally up or up), forward if it's behind
    if (counter == BATTLE_COUNTER_CHARGE)
        gSamusData.armCannonDirection = BattleAimAtClosestThreat(&targetX, &targetY);
    else
        gSamusData.armCannonDirection = ACD_FORWARD;

    // Charging, only against attacks that can be shot
    if (counter == BATTLE_COUNTER_CHARGE && (gButtonInput & KEY_B))
    {
        if (BATTLE_DATA.chargeTimer < 255)
            BATTLE_DATA.chargeTimer++;
        if (BATTLE_DATA.chargeTimer == BattleChargeNeeded())
            SoundPlay(SOUND_ARMING_WEAPON);
    }
    else if (BATTLE_DATA.chargeTimer != 0)
    {
        if (BATTLE_DATA.chargeTimer >= BattleChargeNeeded() && !BATTLE_DATA.shot.active)
        {
            // Release a counter shot from the arm cannon, in the direction Samus is aiming
            pShot = &BATTLE_DATA.shot;
            pShot->active = TRUE;
            pShot->frame = 0;
            pShot->adc = 0;
            pShot->dir = gSamusData.armCannonDirection;
            pShot->pOam = BattleBeamOamDirection(TRUE, pShot->dir);
            pShot->x = TO_Q(SUB_PIXEL_TO_PIXEL(gArmCannonX));
            pShot->y = TO_Q(SUB_PIXEL_TO_PIXEL(gArmCannonY));
            // Limited range, the timing matters
            pShot->life = 14;

            // Straight at the threat (the graphics use the closest of the 3 aiming directions),
            // or forward if the threat is behind Samus
            dx = targetX - pShot->x;
            dy = targetY - pShot->y;
            if (pShot->dir == ACD_FORWARD && targetX < BATTLE_DATA.samusX)
            {
                // Behind Samus, fire forward
                dx = TO_Q(1);
                dy = 0;
            }
            else if (dx < 0)
            {
                // Slightly behind the tip of the arm cannon (aiming up), go straight up rather than backwards
                dx = 0;
            }

            if (dx == 0 && dy >= 0)
            {
                dx = TO_Q(1);
                dy = 0;
            }

            dist = BattleAbs(dx) > BattleAbs(dy) ? BattleAbs(dx) + BattleAbs(dy) * 3 / 8 : BattleAbs(dy) + BattleAbs(dx) * 3 / 8;
            pShot->vx = dx * TO_Q(6) / dist;
            pShot->vy = dy * TO_Q(6) / dist;

            SoundPlay(SOUND_CHARGED_BEAM_SHOT);
        }

        BATTLE_DATA.chargeTimer = 0;
    }

    pShot = &BATTLE_DATA.shot;
    if (pShot->active)
    {
        pShot->x += pShot->vx;
        pShot->y += pShot->vy;
        if (pShot->life != 0)
            pShot->life--;
        if (pShot->life == 0)
            pShot->active = FALSE;
    }
}

static u8 BattleBoxTouchesSamus(s32 left, s32 right, s32 top, s32 bottom)
{
    s32 sLeft;
    s32 sRight;
    s32 sTop;
    s32 sBottom;

    sLeft = BATTLE_DATA.samusX - TO_Q(SAMUS_HALF_WIDTH);
    sRight = BATTLE_DATA.samusX + TO_Q(SAMUS_HALF_WIDTH);
    sTop = BATTLE_DATA.samusY - TO_Q(SAMUS_HEIGHT);
    sBottom = BATTLE_DATA.samusY;

    return left < sRight && right > sLeft && top < sBottom && bottom > sTop;
}

// Samus is coming down on top of something
static u8 BattleSamusLandingOn(s32 top)
{
    return BATTLE_DATA.airborne && BATTLE_DATA.samusVy > 0 && BATTLE_DATA.samusY <= top + TO_Q(8);
}

static u8 BattleShotTouches(s32 left, s32 right, s32 top, s32 bottom)
{
    struct BattleShot* pShot;

    pShot = &BATTLE_DATA.shot;
    if (!pShot->active)
        return FALSE;

    return pShot->x + TO_Q(6) > left && pShot->x - TO_Q(6) < right && pShot->y + TO_Q(6) > top && pShot->y - TO_Q(6) < bottom;
}

/* ------------------------------------------------------------------------------------------------
 * Enemy attacks
 * ------------------------------------------------------------------------------------------------ */

static u16 BattleAttackDamage(struct BattleEnemy* pEnemy, const struct BattleAttack* pAttack)
{
    u32 damage;

    damage = pEnemy->contactDamage * pAttack->power / 100;
    if (damage < 3)
        damage = 3;

    return damage;
}

static void BattleSpawnProjectile(struct BattleEnemy* pEnemy, const struct BattleAttack* pAttack)
{
    s32 i;
    struct BattleProj* pProj;
    s32 dx;
    s32 frames;
    s32 dy;

    for (i = 0; i < BATTLE_MAX_PROJECTILES; i++)
    {
        if (!BATTLE_DATA.projs[i].active)
            break;
    }

    if (i == BATTLE_MAX_PROJECTILES)
        return;

    pProj = &BATTLE_DATA.projs[i];
    BitFill(3, 0, pProj, sizeof(*pProj), 16);
    pProj->active = TRUE;
    pProj->x = pEnemy->x + TO_Q(pEnemy->hbLeft);

    switch (pAttack->kind)
    {
        case BATK_GROUND_SHOT:
            pProj->y = TO_Q(FLOOR_Y - 6);
            pProj->vx = -BATTLE_DATA.speed;
            break;

        case BATK_LOB:
            pProj->y = BattleEnemyTop(pEnemy);
            pProj->targetX = BATTLE_DATA.samusX;
            dx = pProj->targetX - pProj->x;

            // A low, floaty arc: rise LOB_HEIGHT above the launch point, then come down at Samus' chest.
            // The flight time follows from the arc, and the horizontal speed from the flight time
            dy = (BATTLE_DATA.samusY - TO_Q(SAMUS_CHEST_OFFSET)) - pProj->y;
            pProj->vy = -(s32)BattleSqrt(2 * LOB_GRAVITY * TO_Q(LOB_HEIGHT));
            frames = (-pProj->vy + (s32)BattleSqrt(pProj->vy * pProj->vy + 2 * LOB_GRAVITY * (dy > 0 ? dy : 0))) / LOB_GRAVITY;
            if (frames < 1)
                frames = 1;
            pProj->vx = dx / frames;
            break;

        default:
            pProj->y = BattleEnemyCenterY(pEnemy);
            pProj->vx = -BATTLE_DATA.speed;
            break;
    }
}

// Moves the attacker for body attacks, returns TRUE when the pass is over
static u8 BattleMoveAttacker(struct BattleEnemy* pEnemy, const struct BattleAttack* pAttack)
{
    s32 relative;
    s32 range;
    s32 lowY;

    if ((pAttack->flags & BATKF_ACCELERATE) && BATTLE_DATA.speed < TO_Q(6))
        BATTLE_DATA.speed += 1;

    // Fake-out: stop for a moment halfway
    if ((pAttack->flags & BATKF_FAKEOUT) && !BATTLE_DATA.fakeoutDone &&
        pEnemy->x < (pEnemy->homeX + BATTLE_DATA.samusX) / 2)
    {
        if (BATTLE_DATA.projTimer < 24)
        {
            BATTLE_DATA.projTimer++;
            return FALSE;
        }
        BATTLE_DATA.fakeoutDone = TRUE;
    }

    switch (pAttack->kind)
    {
        case BATK_DASH:
            pEnemy->vx = -BATTLE_DATA.speed;
            pEnemy->x += pEnemy->vx;
            pEnemy->y = TO_Q(FLOOR_Y - pEnemy->hbBottom);
            break;

        case BATK_HOP:
            pEnemy->vx = -BATTLE_DATA.speed;
            pEnemy->x += pEnemy->vx;
            pEnemy->vy += GRAVITY;
            pEnemy->y += pEnemy->vy;
            if (pEnemy->y >= TO_Q(FLOOR_Y - pEnemy->hbBottom))
            {
                pEnemy->y = TO_Q(FLOOR_Y - pEnemy->hbBottom);
                pEnemy->vy = -56;
            }
            break;

        case BATK_SWOOP:
            pEnemy->vx = -BATTLE_DATA.speed;
            pEnemy->x += pEnemy->vx;
            lowY = TO_Q(FLOOR_Y - 2 - pEnemy->hbBottom);
            range = pEnemy->homeX - BATTLE_DATA.samusX;
            if (range < TO_Q(16))
                range = TO_Q(16);
            relative = (pEnemy->x - BATTLE_DATA.samusX) / Q;
            range /= Q;
            pEnemy->y = lowY + (pEnemy->homeY - lowY) * relative * relative / (range * range);
            if (pEnemy->y < TO_Q(16))
                pEnemy->y = TO_Q(16);
            break;

        case BATK_RUSH:
            pEnemy->vx = -BATTLE_DATA.speed;
            pEnemy->x += pEnemy->vx;
            // Tracks Samus vertically so jumping doesn't help
            lowY = BATTLE_DATA.samusY - TO_Q(SAMUS_CHEST_OFFSET) - TO_Q(pEnemy->hbTop + pEnemy->hbBottom) / 2;
            if (pAttack->flags & BATKF_WOBBLE)
                lowY += ((gFrameCounter8Bit & 16) ? TO_Q(4) : -TO_Q(4));
            if (pEnemy->y < lowY)
                pEnemy->y += TO_Q(2);
            else if (pEnemy->y > lowY)
                pEnemy->y -= TO_Q(2);
            break;

        case BATK_DROP:
            if (BATTLE_DATA.timer < 30)
            {
                // Get above Samus
                pEnemy->x += (BATTLE_DATA.samusX - pEnemy->x) / 6;
                pEnemy->y += (TO_Q(CEILING_Y - 16) - pEnemy->y) / 6;
                pEnemy->vy = 0;
            }
            else if (BATTLE_DATA.timer < 42)
            {
                pEnemy->x += (BATTLE_DATA.samusX - pEnemy->x) / 8;
            }
            else
            {
                if (pEnemy->vy < BATTLE_DATA.speed)
                    pEnemy->vy += GRAVITY * 2;
                pEnemy->y += pEnemy->vy;
                if (pEnemy->y + TO_Q(pEnemy->hbBottom) >= TO_Q(FLOOR_Y))
                {
                    pEnemy->y = TO_Q(FLOOR_Y - pEnemy->hbBottom);
                    return TRUE;
                }
            }
            BATTLE_DATA.timer++;
            return FALSE;
    }

    return pEnemy->x < TO_Q(-32);
}

// Brings the attacker back home, returns TRUE when done
static u8 BattleReturnAttacker(struct BattleEnemy* pEnemy)
{
    s32 dx;
    s32 dy;

    dx = pEnemy->homeX - pEnemy->x;
    dy = pEnemy->homeY - pEnemy->y;

    if (BattleAbs(dx) <= TO_Q(3) && BattleAbs(dy) <= TO_Q(3))
    {
        pEnemy->x = pEnemy->homeX;
        pEnemy->y = pEnemy->homeY;
        pEnemy->vx = 0;
        pEnemy->vy = 0;
        return TRUE;
    }

    pEnemy->vx = dx > 0 ? TO_Q(3) : (dx < 0 ? -TO_Q(3) : 0);
    if (BattleAbs(dx) > TO_Q(3))
        pEnemy->x += pEnemy->vx;
    else
        pEnemy->x = pEnemy->homeX;

    if (BattleAbs(dy) > TO_Q(3))
        pEnemy->y += dy > 0 ? TO_Q(3) : -TO_Q(3);
    else
        pEnemy->y = pEnemy->homeY;

    return FALSE;
}

static void BattleStartPass(struct BattleEnemy* pEnemy, const struct BattleAttack* pAttack)
{
    BATTLE_DATA.hitThisPass = FALSE;
    BATTLE_DATA.fakeoutDone = FALSE;
    BATTLE_DATA.projTimer = 0;
    BATTLE_DATA.speed = pAttack->speed * Q / 4;
    BATTLE_DATA.timer = 0;
    pEnemy->vy = (pAttack->kind == BATK_HOP) ? -56 : 0;
}

static void BattleEnemyTurn(void)
{
    struct BattleEnemy* pEnemy;
    const struct BattleEnemyDef* pDef;

    // Find the next enemy able to act
    while (BATTLE_DATA.actor < BATTLE_DATA.enemyCount)
    {
        pEnemy = &BATTLE_DATA.enemies[BATTLE_DATA.actor];
        if (pEnemy->alive)
        {
            if (pEnemy->frozenTurns == 0)
                break;
            pEnemy->frozenTurns--;
        }
        BATTLE_DATA.actor++;
    }

    if (BATTLE_DATA.actor >= BATTLE_DATA.enemyCount)
    {
        BATTLE_DATA.stage = BS_MENU;
        BATTLE_DATA.timer = 0;
        return;
    }

    pDef = pEnemy->pDef;

    // Mix in the timing of the player's inputs
    BATTLE_DATA.rng += gFrameCounter16Bit;

    if (pDef->attacks[1] != BATTLE_NO_ATTACK && BattleRand() % 2)
        BATTLE_DATA.attack = pDef->attacks[1];
    else
        BATTLE_DATA.attack = pDef->attacks[0];

    BattleShowMessage(pDef->name);
    BattleClearMenu();
    if (sBattleAttacks[BATTLE_DATA.attack].counter == BATTLE_COUNTER_JUMP)
        BattleTextPrint(1, TEXT_ROW_MENU, "A: JUMP TO DODGE", BG_TEXT_PAL_HIGHLIGHT);
    else
        BattleTextPrint(1, TEXT_ROW_MENU, "HOLD B, RELEASE TO SHOOT", BG_TEXT_PAL_HIGHLIGHT);
    BATTLE_DATA.passesLeft = sBattleAttacks[BATTLE_DATA.attack].count;
    BATTLE_DATA.projSpawned = 0;
    BATTLE_DATA.returning = FALSE;
    BATTLE_DATA.phase = 0;
    BATTLE_DATA.timer = 0;
    BATTLE_DATA.chargeTimer = 0;
    BATTLE_DATA.attackFrames = 0;
    BATTLE_DATA.stage = BS_ENEMY_ATTACK;
}

static u8 BattleIsProjectileAttack(const struct BattleAttack* pAttack)
{
    return pAttack->kind == BATK_GROUND_SHOT || pAttack->kind == BATK_SHOT || pAttack->kind == BATK_LOB;
}

static void BattleUpdateProjectiles(struct BattleEnemy* pEnemy, const struct BattleAttack* pAttack)
{
    s32 i;
    struct BattleProj* pProj;
    s32 top;
    s32 targetY;

    for (i = 0; i < BATTLE_MAX_PROJECTILES; i++)
    {
        pProj = &BATTLE_DATA.projs[i];
        if (!pProj->active)
            continue;

        if (pProj->knocked)
        {
            pProj->vy += GRAVITY;
            pProj->x += pProj->vx;
            pProj->y += pProj->vy;
            if (pProj->y > TO_Q(170) || pProj->x > TO_Q(260))
                pProj->active = FALSE;
            continue;
        }

        switch (pAttack->kind)
        {
            case BATK_LOB:
                pProj->vy += LOB_GRAVITY;
                break;

            case BATK_SHOT:
                // Tracks Samus vertically
                targetY = BATTLE_DATA.samusY - TO_Q(SAMUS_CHEST_OFFSET);
                if (pAttack->flags & BATKF_WOBBLE)
                    targetY += (gFrameCounter8Bit & 16) ? TO_Q(6) : -TO_Q(6);
                if (pProj->y < targetY)
                    pProj->vy = TO_Q(1) + TO_Q(1) / 2;
                else if (pProj->y > targetY)
                    pProj->vy = -(TO_Q(1) + TO_Q(1) / 2);
                else
                    pProj->vy = 0;
                break;
        }

        pProj->x += pProj->vx;
        pProj->y += pProj->vy;

        top = pProj->y - TO_Q(6);

        // Counter shot destroys charge-countered projectiles
        if (pAttack->counter == BATTLE_COUNTER_CHARGE &&
            BattleShotTouches(pProj->x - TO_Q(8), pProj->x + TO_Q(8), pProj->y - TO_Q(8), pProj->y + TO_Q(8)))
        {
            pProj->active = FALSE;
            BATTLE_DATA.shot.active = FALSE;
            BattlePopup(BPT_BLOCK, 0, FROM_Q(pProj->x), FROM_Q(pProj->y) - 12);
            SoundPlay(SOUND_MISSILE_EXPLOSION);
            continue;
        }

        if (BattleBoxTouchesSamus(pProj->x - TO_Q(5), pProj->x + TO_Q(5), top, pProj->y + TO_Q(6)))
        {
            if (pAttack->counter == BATTLE_COUNTER_JUMP && BattleSamusLandingOn(top))
            {
                BATTLE_DATA.samusVy = -48;
                if (pAttack->flags & BATKF_HURTS_ON_LAND)
                {
                    pProj->active = FALSE;
                    BattlePopup(BPT_OUCH, 0, FROM_Q(BATTLE_DATA.samusX), FROM_Q(BATTLE_DATA.samusY) - 50);
                    BattleHurtSamus(BattleAttackDamage(pEnemy, pAttack) / 2);
                }
                else
                {
                    // Kicked off the screen
                    pProj->knocked = TRUE;
                    pProj->vx = TO_Q(3);
                    pProj->vy = -TO_Q(3);
                    SoundPlay(SOUND_MISSILE_EXPLOSION);
                }
            }
            else
            {
                pProj->active = FALSE;
                BattleHurtSamus(BattleAttackDamage(pEnemy, pAttack));
            }
            continue;
        }

        if (pProj->x < TO_Q(-16))
        {
            if ((pAttack->flags & BATKF_RETURN_SHOT) && !pProj->bounced)
            {
                pProj->bounced = TRUE;
                pProj->vx = BATTLE_DATA.speed;
            }
            else
            {
                pProj->active = FALSE;
            }
        }
        else if (pProj->x > TO_Q(256) || pProj->y > TO_Q(170) || pProj->y < TO_Q(-64))
        {
            pProj->active = FALSE;
        }
    }
}

static u8 BattleAnyProjectileActive(void)
{
    s32 i;

    for (i = 0; i < BATTLE_MAX_PROJECTILES; i++)
    {
        if (BATTLE_DATA.projs[i].active)
            return TRUE;
    }

    return FALSE;
}

// Attacks countered by charging wait longer, so there's time to see the prompt and charge
static u16 BattleAttackWindup(const struct BattleAttack* pAttack)
{
    if (pAttack->counter == BATTLE_COUNTER_CHARGE)
        return pAttack->windup + BattleChargeNeeded() + 20;

    return pAttack->windup;
}

static void BattleEnemyAttack(void)
{
    struct BattleEnemy* pEnemy;
    const struct BattleAttack* pAttack;
    s32 top;
    u16 damage;

    pEnemy = &BATTLE_DATA.enemies[BATTLE_DATA.actor];
    pAttack = &sBattleAttacks[BATTLE_DATA.attack];

    BattleSamusDefendInput(pAttack->counter);

    // Safety net: no attack lasts more than 12 seconds
    BATTLE_DATA.attackFrames++;
    if (BATTLE_DATA.attackFrames > CONVERT_SECONDS(12.f) && BATTLE_DATA.phase != 3)
    {
        BitFill(3, 0, BATTLE_DATA.projs, sizeof(BATTLE_DATA.projs), 16);
        BATTLE_DATA.shot.active = FALSE;
        pEnemy->x = pEnemy->homeX;
        pEnemy->y = pEnemy->homeY;
        pEnemy->vx = 0;
        pEnemy->vy = 0;
        BATTLE_DATA.phase = 3;
        BATTLE_DATA.timer = 0;
    }

    // The button that counters this attack is shown above Samus for the whole attack (blinking during the wind-up)
    if (BATTLE_DATA.phase != 0 || (gFrameCounter8Bit & 4))
    {
        // Beside Samus' head, so it doesn't hide the arm cannon when she aims up
        BattleDrawObjGlyph(FROM_Q(BATTLE_DATA.samusX) - 22, FROM_Q(BATTLE_DATA.samusY) - 44,
            BattleGlyph(pAttack->counter == BATTLE_COUNTER_JUMP ? 'A' : 'B'));
    }

    switch (BATTLE_DATA.phase)
    {
        case 0:
            // Telegraph: the attacker flashes, and the button to use is shown above Samus
            if (BATTLE_DATA.timer == 0)
                pEnemy->flashTimer = BattleAttackWindup(pAttack);


            if (++BATTLE_DATA.timer >= BattleAttackWindup(pAttack))
            {
                BattleStartPass(pEnemy, pAttack);
                BATTLE_DATA.phase = 1;
            }
            break;

        case 1:
            if (BattleIsProjectileAttack(pAttack))
            {
                // Spawn the projectiles with some spacing
                if (BATTLE_DATA.passesLeft != 0)
                {
                    if (BATTLE_DATA.projTimer == 0)
                    {
                        BattleSpawnProjectile(pEnemy, pAttack);
                        BATTLE_DATA.passesLeft--;
                        BATTLE_DATA.projTimer = 28 + BattleRand() % 16;
                    }
                    else
                    {
                        BATTLE_DATA.projTimer--;
                    }
                }

                BattleUpdateProjectiles(pEnemy, pAttack);

                if (BATTLE_DATA.passesLeft == 0 && !BattleAnyProjectileActive())
                {
                    BATTLE_DATA.phase = 3;
                    BATTLE_DATA.timer = 0;
                }
                break;
            }

            // Body attack
            if (!pEnemy->alive)
            {
                BATTLE_DATA.phase = 3;
                BATTLE_DATA.timer = 0;
                break;
            }

            if (BattleMoveAttacker(pEnemy, pAttack))
            {
                BATTLE_DATA.passesLeft--;
                if (BATTLE_DATA.passesLeft != 0 && pEnemy->alive)
                {
                    // Come back from the right for another pass
                    pEnemy->x = TO_Q(SCREEN_W + 32);
                    pEnemy->y = pEnemy->homeY;
                    BattleStartPass(pEnemy, pAttack);
                }
                else
                {
                    BATTLE_DATA.phase = 2;
                    if (pEnemy->x < TO_Q(0))
                    {
                        pEnemy->x = TO_Q(SCREEN_W + 32);
                        pEnemy->y = pEnemy->homeY;
                    }
                }
                break;
            }

            top = BattleEnemyTop(pEnemy);

            // Charge counter
            if (pAttack->counter == BATTLE_COUNTER_CHARGE &&
                BattleShotTouches(pEnemy->x + TO_Q(pEnemy->hbLeft), pEnemy->x + TO_Q(pEnemy->hbRight), top,
                pEnemy->y + TO_Q(pEnemy->hbBottom)))
            {
                BATTLE_DATA.shot.active = FALSE;

                // The counter shot is a charged beam. Even if the enemy is immune, it's knocked out of its attack
                damage = BattleEnemyWeaknessDamage(pEnemy, BattleBeamDamage(FALSE) + 1, BattleBeamWeaknessMask(TRUE));
                if (damage != 0)
                {
                    BattlePopup(BPT_COUNTER, 0, FROM_Q(pEnemy->x), FROM_Q(top) - 22);
                    BattleDamageEnemy(pEnemy, damage);
                }
                BATTLE_DATA.phase = 2;
                break;
            }

            // Contact with Samus
            if (!BATTLE_DATA.hitThisPass && BattleBoxTouchesSamus(pEnemy->x + TO_Q(pEnemy->hbLeft),
                pEnemy->x + TO_Q(pEnemy->hbRight), top, pEnemy->y + TO_Q(pEnemy->hbBottom)))
            {
                BATTLE_DATA.hitThisPass = TRUE;

                if (pAttack->counter == BATTLE_COUNTER_JUMP && BattleSamusLandingOn(top))
                {
                    BATTLE_DATA.samusVy = -56;
                    if (pEnemy->pDef->flags & BEF_SPIKY)
                    {
                        BattlePopup(BPT_OUCH, 0, FROM_Q(BATTLE_DATA.samusX), FROM_Q(BATTLE_DATA.samusY) - 50);
                        BattleHurtSamus(pEnemy->contactDamage / 4 + 1);
                    }
                    else
                    {
                        BattlePopup(BPT_COUNTER, 0, FROM_Q(pEnemy->x), FROM_Q(top) - 22);
                        damage = 2;
                        if (gEquipment.suitMiscActivation & SMF_HIGH_JUMP)
                            damage++;
                        BattleDamageEnemy(pEnemy, BattleScrewDamage(pEnemy, damage));
                        BATTLE_DATA.passesLeft = 1;
                    }
                }
                else
                {
                    BattleHurtSamus(BattleAttackDamage(pEnemy, pAttack));
                }
            }
            break;

        case 2:
            if (!pEnemy->alive || BattleReturnAttacker(pEnemy))
            {
                BATTLE_DATA.phase = 3;
                BATTLE_DATA.timer = 0;
            }
            break;

        default:
            // Wait for Samus to land before moving on (but never forever)
            if ((BATTLE_DATA.airborne || BATTLE_DATA.shot.active) && BATTLE_DATA.attackFrames < CONVERT_SECONDS(15.f))
                break;

            BATTLE_DATA.shot.active = FALSE;
            if (BATTLE_DATA.airborne)
            {
                BATTLE_DATA.airborne = FALSE;
                BATTLE_DATA.samusVy = 0;
                BATTLE_DATA.samusY = TO_Q(FLOOR_Y);
                BattleSetSamusPose(SPOSE_STANDING);
            }

            if (++BATTLE_DATA.timer > 20)
            {
                pEnemy->vx = 0;
                BATTLE_DATA.chargeTimer = 0;
                gSamusData.armCannonDirection = ACD_FORWARD;
                BATTLE_DATA.actor++;
                BATTLE_DATA.stage = BS_CHECK_END;
            }
    }

    if (gEquipment.currentEnergy == 0)
    {
        BATTLE_DATA.stage = BS_DEFEAT;
        BATTLE_DATA.timer = 0;
    }
}

/* ------------------------------------------------------------------------------------------------
 * Main handler
 * ------------------------------------------------------------------------------------------------ */

static void BattleCheckEnd(void)
{
    if (gEquipment.currentEnergy == 0)
    {
        BATTLE_DATA.stage = BS_DEFEAT;
        BATTLE_DATA.timer = 0;
        return;
    }

    if (BattleCountAlive() == 0)
    {
        BATTLE_DATA.stage = BS_VICTORY;
        BATTLE_DATA.timer = 0;
        return;
    }

    // After Samus' action the enemies play, after an enemy the next one plays
    if (BATTLE_DATA.action != 0xFF)
    {
        BATTLE_DATA.action = 0xFF;
        BATTLE_DATA.actor = 0;
    }

    BATTLE_DATA.stage = BS_ENEMY_TURN;
    BATTLE_DATA.timer = 0;
}

u32 BattleHandler(void)
{
    u32 ended;

    ended = FALSE;

    if (gSubGameMode1 == 0)
    {
        BattleInit();
        BATTLE_DATA.stage = BS_FADE_IN;
        BATTLE_DATA.action = 0xFF;
        gSubGameMode1 = 1;
        return FALSE;
    }

    // Stages can draw extra objects (cursor, hints) before the rest of the scene
    gNextOamSlot = 0;

    switch (BATTLE_DATA.stage)
    {
        case BS_FADE_IN:
            if (gWrittenToBldy_NonGameplay != 0 && (gFrameCounter8Bit & 1))
                gWrittenToBldy_NonGameplay--;
            if (gWrittenToBldy_NonGameplay == 0)
            {
                BATTLE_DATA.stage = BS_INTRO;
                BATTLE_DATA.timer = 0;
                BattleShowMessage(BATTLE_DATA.enemyCount > 1 ? "ENEMIES APPEAR!" : "AN ENEMY APPEARS!");
            }
            break;

        case BS_INTRO:
            if (++BATTLE_DATA.timer > 50)
            {
                BATTLE_DATA.stage = BS_MENU;
                BATTLE_DATA.timer = 0;
            }
            break;

        case BS_MENU:
            BattleMenu();
            break;

        case BS_TARGET:
            BattleTarget();
            break;

        case BS_SAMUS_ACTION:
            BattleSamusAction();
            break;

        case BS_ENEMY_TURN:
            if (++BATTLE_DATA.timer > 16)
                BattleEnemyTurn();
            break;

        case BS_ENEMY_ATTACK:
            BattleEnemyAttack();
            break;

        case BS_CHECK_END:
            BattleCheckEnd();
            break;

        case BS_VICTORY:
            if (BATTLE_DATA.timer == 0)
            {
                BattleShowMessage("VICTORY!");
                BattleClearMenu();
                SoundPlay(MUSIC_GETTING_TANK_JINGLE);
                gBattleResult = BATTLE_RESULT_VICTORY;
            }
            if (++BATTLE_DATA.timer > 120 || (BATTLE_DATA.timer > 30 && (gChangedInput & KEY_A)))
            {
                BATTLE_DATA.stage = BS_FADE_OUT;
                BATTLE_DATA.timer = 0;
            }
            break;

        case BS_ESCAPED:
            gBattleResult = BATTLE_RESULT_ESCAPED;
            if (++BATTLE_DATA.timer > 20)
            {
                BATTLE_DATA.stage = BS_FADE_OUT;
                BATTLE_DATA.timer = 0;
            }
            break;

        case BS_DEFEAT:
            if (BATTLE_DATA.timer == 0)
            {
                BattleShowMessage("SAMUS WAS DEFEATED...");
                BattleClearMenu();
                BATTLE_DATA.shot.active = FALSE;
                StopAllMusicAndSounds();
                SoundPlay(SOUND_DYING);
                gBattleResult = BATTLE_RESULT_DEFEAT;
            }
            BATTLE_DATA.timer++;
            BATTLE_DATA.samusVisible = (BATTLE_DATA.timer < 60) ? (BATTLE_DATA.timer & 4) : FALSE;
            if (BATTLE_DATA.timer > 120)
            {
                BATTLE_DATA.stage = BS_FADE_OUT;
                BATTLE_DATA.timer = 0;
            }
            break;

        case BS_FADE_OUT:
            if (gWrittenToBldy_NonGameplay < BLDY_MAX_VALUE && (gFrameCounter8Bit & 1))
                gWrittenToBldy_NonGameplay++;
            if (gWrittenToBldy_NonGameplay >= BLDY_MAX_VALUE)
            {
                BattleExit();
                ended = TRUE;
            }
            break;
    }

    if (!ended)
        BattleRender();

    return ended;
}

/* ------------------------------------------------------------------------------------------------
 * Gameplay side
 * ------------------------------------------------------------------------------------------------ */

/**
 * @brief Called instead of damaging Samus when a sprite touches her
 *
 * @param pSprite Sprite hurting Samus
 * @return u32 bool, the contact was turned into a battle (no damage should be dealt)
 */
u32 BattleTryStart(struct SpriteData* pSprite)
{
    struct SpriteData* pPrimary;
    u8 slot;

    if (gMainGameMode != GM_INGAME || gSubGameMode1 != SUB_GAME_MODE_PLAYING || gDemoState != 0)
        return FALSE;

    if (gBattleRequest.active)
        return TRUE;

    if (pSprite < gSpriteData || pSprite >= gSpriteData + MAX_AMOUNT_OF_SPRITES)
        return FALSE;

    if (gEquipment.currentEnergy == 0)
        return FALSE;

    if (gCurrentPowerBomb.animationState != 0 || gCurrentPowerBomb.powerBombPlaced)
        return FALSE;

    // Secondary sprites act like their parent
    if (pSprite->properties & SP_SECONDARY_SPRITE)
    {
        slot = pSprite->primarySpriteRamSlot;
        if (slot >= MAX_AMOUNT_OF_SPRITES)
            return FALSE;
        pPrimary = &gSpriteData[slot];
        if (!(pPrimary->status & SPRITE_STATUS_EXISTS) || pPrimary->properties & SP_SECONDARY_SPRITE)
            return FALSE;
    }
    else
    {
        pPrimary = pSprite;
        slot = pSprite - gSpriteData;
    }

    if (slot >= MAX_AMOUNT_OF_SPRITES || BattleGetEnemyDef(pPrimary->spriteId) == NULL)
        return FALSE;

    if (pPrimary->properties & SP_DESTROYED || pPrimary->health == 0)
        return FALSE;

    gBattleRequest.active = TRUE;
    gBattleRequest.primarySlot = slot;
    gBattleRequest.touchedSlot = pSprite - gSpriteData;
    gBattleRequest.fromSecondary = (pSprite->properties & SP_SECONDARY_SPRITE) != 0;
    gBattleRequest.spriteId = pPrimary->spriteId;
    gBattleResult = BATTLE_RESULT_NONE;

    return TRUE;
}

/**
 * @brief Starts the fade to the battle screen if a battle was requested
 *
 * @return u32 bool, started
 */
u32 BattleCheckStartTransition(void)
{
    if (!gBattleRequest.active || gBattleResult != BATTLE_RESULT_NONE)
        return FALSE;

    gPauseScreenFlag = PAUSE_SCREEN_BATTLE;
    gMusicTrackInfo.pauseScreenFlag = PAUSE_SCREEN_NONE;
    ColorFadingStart(COLOR_FADING_CANCEL);
    gSubGameModeStage = 0;
    SoundPlay(SOUND_INTRO_SHIP_FLYING_TOWARDS_CAMERA);

    return TRUE;
}

/**
 * @brief Applies the result of the battle once the room was reloaded
 *
 */
void BattleApplyResult(void)
{
    struct SpriteData* pSprite;
    s32 i;
    u8 slot;

    slot = gBattleRequest.primarySlot;

    if (gBattleResult == BATTLE_RESULT_VICTORY && slot < MAX_AMOUNT_OF_SPRITES)
    {
        pSprite = &gSpriteData[slot];
        if (pSprite->status & SPRITE_STATUS_EXISTS && pSprite->spriteId == gBattleRequest.spriteId &&
            !(pSprite->properties & SP_SECONDARY_SPRITE))
        {
            // Remove the children (projectiles, parts)
            for (i = 0; i < MAX_AMOUNT_OF_SPRITES; i++)
            {
                if (gSpriteData[i].status & SPRITE_STATUS_EXISTS && gSpriteData[i].properties & SP_SECONDARY_SPRITE &&
                    gSpriteData[i].primarySpriteRamSlot == slot)
                    gSpriteData[i].status = 0;
            }

            // Kill it, with the usual explosion and drop
            DMA3_COPY_16(pSprite, &gCurrentSprite, sizeof(struct SpriteData) / 2);
            gSpriteRng = gFrameCounter8Bit & 15;
            gCurrentSprite.properties |= SP_DESTROYED;
            gCurrentSprite.health = 0;
            gCurrentSprite.freezeTimer = 0;
            gCurrentSprite.paletteRow = 0;
            SpriteUtilSpriteDeath(DEATH_NORMAL, gCurrentSprite.yPosition, gCurrentSprite.xPosition, TRUE,
                PE_SPRITE_EXPLOSION_MEDIUM);
            DMA3_COPY_16(&gCurrentSprite, pSprite, sizeof(struct SpriteData) / 2);
        }
    }

    // Invincibility frames after winning or running
    if (gBattleResult == BATTLE_RESULT_VICTORY || gBattleResult == BATTLE_RESULT_ESCAPED)
        gSamusData.invincibilityTimer = CONVERT_SECONDS(1.f);

    // Don't immediately start another battle
    for (i = 0; i < MAX_AMOUNT_OF_SPRITES; i++)
    {
        if (gSpriteData[i].status & SPRITE_STATUS_EXISTS)
            gSpriteData[i].ignoreSamusCollisionTimer = CONVERT_SECONDS(1.f);
    }

    gBattleRequest.active = FALSE;
    gBattleResult = BATTLE_RESULT_NONE;
}

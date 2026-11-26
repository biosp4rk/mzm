#include "battle.h"
#include "macros.h"

#include "constants/sprite.h"

#include "data/sprites/zoomer.h"
#include "data/sprites/zeela.h"
#include "data/sprites/ripper.h"
#include "data/sprites/zeb.h"
#include "data/sprites/skree.h"
#include "data/sprites/sova.h"
#include "data/sprites/multiviola.h"
#include "data/sprites/geruta.h"
#include "data/sprites/squeept.h"
#include "data/sprites/dragon.h"
#include "data/sprites/reo.h"
#include "data/sprites/skultera.h"
#include "data/sprites/dessgeega.h"
#include "data/sprites/waver.h"
#include "data/sprites/mella.h"
#include "data/sprites/hive.h"
#include "data/sprites/space_pirate.h"
#include "data/sprites/gamet.h"
#include "data/sprites/zebbo.h"
#include "data/sprites/geega.h"
#include "data/sprites/parasite.h"
#include "data/sprites/metroid.h"
#include "data/sprites/rinka.h"
#include "data/sprites/polyp.h"
#include "data/sprites/viola.h"
#include "data/sprites/holtz.h"
#include "data/sprites/ripper2.h"
#include "data/sprites/atomic.h"
#include "data/sprites/sidehopper.h"
#include "data/sprites/tangle_vine.h"
#include "data/sprites/baristute.h"
#include "data/sprites/searchlight_eye.h"

#define J BATTLE_COUNTER_JUMP
#define C BATTLE_COUNTER_CHARGE

#define ATK(_kind, _counter, _speed, _count, _windup, _power, _flags, _proj) \
    { .kind = _kind, .counter = _counter, .speed = _speed, .count = _count, .windup = _windup, .power = _power, .flags = _flags, .projectile = _proj }

const struct BattleAttack sBattleAttacks[] = {
    /*  0 Zoomer crawl rush       */ ATK(BATK_DASH,        J,  6, 1, 30, 100, BATKF_NONE, BPROJ_ORB),
    /*  1 Zoomer curl hop         */ ATK(BATK_HOP,         C,  6, 3, 24,  80, BATKF_NONE, BPROJ_ORB),
    /*  2 Zeela charge            */ ATK(BATK_DASH,        J,  8, 1, 24, 100, BATKF_FAKEOUT, BPROJ_ORB),
    /*  3 Zeela eye spit          */ ATK(BATK_SHOT,        C,  8, 1, 30, 100, BATKF_NONE, BPROJ_ZEELA_EYE),
    /*  4 Ripper ram              */ ATK(BATK_RUSH,        C, 10, 1, 30, 100, BATKF_NONE, BPROJ_ORB),
    /*  5 Ripper low pass         */ ATK(BATK_SWOOP,       J,  8, 1, 24, 100, BATKF_ACCELERATE, BPROJ_ORB),
    /*  6 Zeb pipe dive           */ ATK(BATK_SWOOP,       J, 10, 2, 20,  80, BATKF_NONE, BPROJ_ORB),
    /*  7 Zeb buzz                */ ATK(BATK_RUSH,        C, 12, 1, 20, 100, BATKF_WOBBLE, BPROJ_ORB),
    /*  8 Skree drill drop        */ ATK(BATK_DROP,        C, 12, 1, 30, 120, BATKF_NONE, BPROJ_ORB),
    /*  9 Skree shrapnel          */ ATK(BATK_GROUND_SHOT, J, 10, 2, 24,  70, BATKF_HURTS_ON_LAND, BPROJ_SHARD),
    /* 10 Sova flame roll         */ ATK(BATK_DASH,        J, 10, 1, 28, 100, BATKF_ACCELERATE, BPROJ_ORB),
    /* 11 Sova ember              */ ATK(BATK_LOB,         C,  8, 1, 30,  90, BATKF_NONE, BPROJ_ORB),
    /* 12 Multiviola bounce       */ ATK(BATK_HOP,         C, 10, 4, 20,  80, BATKF_NONE, BPROJ_ORB),
    /* 13 Multiviola flare        */ ATK(BATK_RUSH,        C, 10, 1, 24, 100, BATKF_WOBBLE, BPROJ_ORB),
    /* 14 Geruta swoop            */ ATK(BATK_SWOOP,       J, 12, 1, 30, 100, BATKF_ACCELERATE, BPROJ_ORB),
    /* 15 Geruta dive bomb        */ ATK(BATK_DROP,        C, 14, 1, 24, 110, BATKF_NONE, BPROJ_ORB),
    /* 16 Squeept lava leap       */ ATK(BATK_HOP,         C,  8, 2, 26, 100, BATKF_NONE, BPROJ_ORB),
    /* 17 Squeept splash          */ ATK(BATK_LOB,         C,  8, 2, 26,  70, BATKF_NONE, BPROJ_ORB),
    /* 18 Dragon fireball         */ ATK(BATK_SHOT,        C, 10, 2, 30,  80, BATKF_NONE, BPROJ_FIREBALL),
    /* 19 Dragon fire roll        */ ATK(BATK_GROUND_SHOT, J,  8, 3, 30,  70, BATKF_HURTS_ON_LAND, BPROJ_FIREBALL),
    /* 20 Reo swoop               */ ATK(BATK_SWOOP,       J, 10, 2, 24,  90, BATKF_WOBBLE, BPROJ_ORB),
    /* 21 Reo sting               */ ATK(BATK_DROP,        C, 10, 1, 30, 100, BATKF_NONE, BPROJ_ORB),
    /* 22 Skultera bite           */ ATK(BATK_DASH,        J, 10, 1, 28, 100, BATKF_FAKEOUT, BPROJ_ORB),
    /* 23 Skultera lunge          */ ATK(BATK_RUSH,        C, 12, 1, 26, 100, BATKF_NONE, BPROJ_ORB),
    /* 24 Dessgeega leap          */ ATK(BATK_HOP,         C, 12, 2, 30,  90, BATKF_NONE, BPROJ_ORB),
    /* 25 Dessgeega stomp         */ ATK(BATK_DROP,        C, 16, 1, 30, 100, BATKF_NONE, BPROJ_ORB),
    /* 26 Waver wave              */ ATK(BATK_RUSH,        C,  8, 1, 30, 100, BATKF_WOBBLE, BPROJ_ORB),
    /* 27 Waver glide             */ ATK(BATK_SWOOP,       J,  8, 1, 30, 100, BATKF_NONE, BPROJ_ORB),
    /* 28 Mellow swarm            */ ATK(BATK_RUSH,        C, 10, 3, 20,  80, BATKF_NONE, BPROJ_ORB),
    /* 29 Hive burst              */ ATK(BATK_SHOT,        C,  9, 3, 30,  70, BATKF_WOBBLE, BPROJ_ORB),
    /* 30 Hive root shake         */ ATK(BATK_GROUND_SHOT, J,  8, 2, 30,  80, BATKF_NONE, BPROJ_ORB),
    /* 31 Pirate laser            */ ATK(BATK_SHOT,        C, 16, 2, 30,  40, BATKF_NONE, BPROJ_LASER),
    /* 32 Pirate claw leap        */ ATK(BATK_HOP,         C, 10, 1, 30,  40, BATKF_NONE, BPROJ_ORB),
    /* 33 Gamet dive              */ ATK(BATK_SWOOP,       J, 12, 2, 24, 100, BATKF_NONE, BPROJ_ORB),
    /* 34 Gamet formation         */ ATK(BATK_RUSH,        C, 12, 2, 24, 100, BATKF_NONE, BPROJ_ORB),
    /* 35 Zebbo dive              */ ATK(BATK_SWOOP,       J, 12, 1, 24, 100, BATKF_ACCELERATE, BPROJ_ORB),
    /* 36 Zebbo ram               */ ATK(BATK_RUSH,        C, 14, 1, 24, 100, BATKF_NONE, BPROJ_ORB),
    /* 37 Geega swoop             */ ATK(BATK_SWOOP,       J, 10, 1, 24, 100, BATKF_FAKEOUT, BPROJ_ORB),
    /* 38 Geega charge            */ ATK(BATK_RUSH,        C, 10, 1, 24, 100, BATKF_WOBBLE, BPROJ_ORB),
    /* 39 Parasite latch          */ ATK(BATK_HOP,         C,  8, 3, 24, 300, BATKF_NONE, BPROJ_ORB),
    /* 40 Metroid latch           */ ATK(BATK_DROP,        C,  8, 1, 36, 800, BATKF_NONE, BPROJ_ORB),
    /* 41 Metroid glide           */ ATK(BATK_RUSH,        C,  8, 1, 30, 600, BATKF_WOBBLE, BPROJ_ORB),
    /* 42 Rinka ring              */ ATK(BATK_SHOT,        C, 10, 2, 28, 100, BATKF_NONE, BPROJ_CLONE),
    /* 43 Rinka low ring          */ ATK(BATK_GROUND_SHOT, J, 10, 1, 28, 100, BATKF_NONE, BPROJ_CLONE),
    /* 44 Polyp rock lob          */ ATK(BATK_LOB,         C,  8, 2, 30, 100, BATKF_NONE, BPROJ_ROCK),
    /* 45 Polyp rock roll         */ ATK(BATK_GROUND_SHOT, J,  8, 2, 30, 100, BATKF_HURTS_ON_LAND, BPROJ_ROCK),
    /* 46 Viola roll              */ ATK(BATK_DASH,        J, 12, 1, 26, 100, BATKF_NONE, BPROJ_ORB),
    /* 47 Viola bounce            */ ATK(BATK_HOP,         C, 10, 3, 26,  90, BATKF_NONE, BPROJ_ORB),
    /* 48 Holtz dive              */ ATK(BATK_SWOOP,       J, 14, 1, 30,  80, BATKF_ACCELERATE, BPROJ_ORB),
    /* 49 Holtz plunge            */ ATK(BATK_DROP,        C, 14, 1, 30,  80, BATKF_FAKEOUT, BPROJ_ORB),
    /* 50 Ripper II jet           */ ATK(BATK_RUSH,        C, 16, 1, 30,  80, BATKF_ACCELERATE, BPROJ_ORB),
    /* 51 Ripper II strafe        */ ATK(BATK_SWOOP,       J, 12, 1, 26,  80, BATKF_NONE, BPROJ_ORB),
    /* 52 Mella swarm             */ ATK(BATK_RUSH,        C, 10, 3, 20, 100, BATKF_WOBBLE, BPROJ_ORB),
    /* 53 Atomic spark            */ ATK(BATK_SHOT,        C, 10, 2, 30,  70, BATKF_NONE, BPROJ_SPARK),
    /* 54 Atomic static field     */ ATK(BATK_GROUND_SHOT, J,  8, 1, 30,  70, BATKF_HURTS_ON_LAND | BATKF_RETURN_SHOT, BPROJ_SPARK),
    /* 55 Sidehopper big hop      */ ATK(BATK_HOP,         C, 10, 2, 30, 100, BATKF_NONE, BPROJ_ORB),
    /* 56 Sidehopper crush        */ ATK(BATK_DROP,        C, 16, 1, 30, 130, BATKF_NONE, BPROJ_ORB),
    /* 57 Tangle vine lash        */ ATK(BATK_GROUND_SHOT, J, 10, 2, 26, 100, BATKF_HURTS_ON_LAND, BPROJ_ORB),
    /* 58 Tangle vine spores      */ ATK(BATK_LOB,         C,  7, 3, 26,  70, BATKF_NONE, BPROJ_ORB),
    /* 59 Baristute quake hop     */ ATK(BATK_HOP,         C, 12, 3, 30,  40, BATKF_NONE, BPROJ_ORB),
    /* 60 Baristute body slam     */ ATK(BATK_DROP,        C, 18, 1, 30,  60, BATKF_NONE, BPROJ_ORB),
    /* 61 Searchlight eye beam    */ ATK(BATK_SHOT,        C, 14, 3, 30, 800, BATKF_NONE, BPROJ_EYE_SHOT),
    /* 62 Black pirate barrage    */ ATK(BATK_SHOT,        C, 18, 3, 26,  50, BATKF_NONE, BPROJ_LASER),
    /* 63 Black pirate pounce     */ ATK(BATK_HOP,         C, 14, 2, 26,  50, BATKF_FAKEOUT, BPROJ_ORB),
    /* 64 Red zoomer frenzy       */ ATK(BATK_DASH,        J, 10, 2, 26, 100, BATKF_NONE, BPROJ_ORB),
    /* 65 Red zeela eye barrage   */ ATK(BATK_SHOT,        C, 10, 3, 28,  80, BATKF_NONE, BPROJ_ZEELA_EYE),
    /* 66 Purple ripper ram       */ ATK(BATK_RUSH,        C, 14, 1, 26, 100, BATKF_ACCELERATE, BPROJ_ORB),
    /* 67 Blue zeb swarm          */ ATK(BATK_RUSH,        C, 12, 2, 20,  80, BATKF_WOBBLE, BPROJ_ORB),
    /* 68 Blue skree drill        */ ATK(BATK_DROP,        C, 16, 1, 28, 120, BATKF_FAKEOUT, BPROJ_ORB),
    /* 69 Orange sova blaze       */ ATK(BATK_DASH,        J, 14, 2, 26, 100, BATKF_ACCELERATE, BPROJ_ORB),
    /* 70 Green geruta dive       */ ATK(BATK_SWOOP,       J, 16, 2, 26, 100, BATKF_NONE, BPROJ_ORB),
    /* 71 Purple reo sting        */ ATK(BATK_DROP,        C, 14, 1, 26, 100, BATKF_FAKEOUT, BPROJ_ORB),
    /* 72 Red gamet dive          */ ATK(BATK_SWOOP,       J, 14, 3, 22, 100, BATKF_NONE, BPROJ_ORB),
    /* 73 Yellow zebbo ram        */ ATK(BATK_RUSH,        C, 12, 2, 22, 100, BATKF_ACCELERATE, BPROJ_ORB),
    /* 74 White geega swoop       */ ATK(BATK_SWOOP,       J, 12, 2, 22, 100, BATKF_WOBBLE, BPROJ_ORB),
    /* 75 Green rinka ring        */ ATK(BATK_SHOT,        C, 12, 3, 26, 100, BATKF_NONE, BPROJ_CLONE),
    /* 76 Orange viola bounce     */ ATK(BATK_HOP,         C, 12, 4, 24,  90, BATKF_NONE, BPROJ_ORB),
    /* 77 Dessgeega triple leap   */ ATK(BATK_HOP,         C, 12, 3, 28,  90, BATKF_NONE, BPROJ_ORB),
};

#define N BATTLE_NO_ATTACK
#define DEF(_id, _flags, _a0, _a1, _oam, _name) \
    { .spriteId = _id, .flags = _flags, .attacks = { _a0, _a1 }, .pIdleOam = _oam, .name = _name }

const struct BattleEnemyDef sBattleEnemyDefs[] = {
    DEF(PSPRITE_ZOOMER_YELLOW,          BEF_SPIKY,                 0,  1, sZoomerOam_OnGround, "ZOOMER"),
    DEF(PSPRITE_ZOOMER_RED,             BEF_SPIKY,                64,  1, sZoomerOam_OnGround, "ZOOMER"),
    DEF(PSPRITE_ZEELA,                  BEF_NONE,                  2,  3, sZeelaOam_OnGround, "ZEELA"),
    DEF(PSPRITE_ZEELA_RED,              BEF_NONE,                  2, 65, sZeelaOam_OnGround, "ZEELA"),
    DEF(PSPRITE_RIPPER_BROWN,           BEF_FLYING,                4,  5, sRipperOam_Moving, "RIPPER"),
    DEF(PSPRITE_RIPPER_PURPLE,          BEF_FLYING,               66,  5, sRipperOam_Moving, "RIPPER"),
    DEF(PSPRITE_ZEB,                    BEF_FLYING,                6,  7, sZebOam_Idle, "ZEB"),
    DEF(PSPRITE_ZEB_BLUE,               BEF_FLYING,                6, 67, sZebOam_Idle, "ZEB"),
    DEF(PSPRITE_SKREE_GREEN,            BEF_CEILING,               8,  9, sSkreeOam_Idle, "SKREE"),
    DEF(PSPRITE_SKREE_BLUE,             BEF_CEILING,              68,  9, sSkreeOam_Idle, "SKREE"),
    DEF(PSPRITE_SOVA_PURPLE,            BEF_SPIKY,                10, 11, sSovaOam_OnGround, "SOVA"),
    DEF(PSPRITE_SOVA_ORANGE,            BEF_SPIKY,                69, 11, sSovaOam_OnGround, "SOVA"),
    DEF(PSPRITE_MULTIVIOLA,             BEF_FLYING | BEF_SPIKY,   12, 13, sMultiviolaOam_Moving, "MULTIVIOLA"),
    DEF(PSPRITE_GERUTA_RED,             BEF_CEILING,              14, 15, sGerutaOam_Idle, "GERUTA"),
    DEF(PSPRITE_GERUTA_GREEN,           BEF_CEILING,              70, 15, sGerutaOam_Idle, "GERUTA"),
    DEF(PSPRITE_SQUEEPT,                BEF_SPIKY,                16, 17, sSqueeptOam_GoingUp, "SQUEEPT"),
    DEF(PSPRITE_DRAGON,                 BEF_BIG,                  18, 19, sDragonOam_Idle, "DRAGON"),
    DEF(PSPRITE_REO_GREEN_WINGS,        BEF_FLYING,               20, 21, sReoOam_Moving, "REO"),
    DEF(PSPRITE_REO_PURPLE_WINGS,       BEF_FLYING,               20, 71, sReoOam_Moving, "REO"),
    DEF(PSPRITE_SKULTERA,               BEF_NONE,                 22, 23, sSkulteraOam_Idle, "SKULTERA"),
    DEF(PSPRITE_DESSGEEGA,              BEF_SPIKY | BEF_BIG,      24, 25, sDessGeegaOam_Idle, "DESSGEEGA"),
    DEF(PSPRITE_DESSGEEGA_AFTER_LONG_BEAM, BEF_SPIKY | BEF_BIG,   77, 25, sDessGeegaOam_Idle, "DESSGEEGA"),
    DEF(PSPRITE_WAVER,                  BEF_FLYING,               26, 27, sWaverOam, "WAVER"),
    DEF(PSPRITE_MELLOW,                 BEF_FLYING,               28,  N, sMellowOam_Moving, "MELLOW"),
    DEF(PSPRITE_HIVE,                   BEF_BIG | BEF_NO_CLONES,  29, 30, sHiveOam_Idle, "HIVE"),
    DEF(PSPRITE_SPACE_PIRATE,           BEF_BIG,                  31, 32, sSpacePirateOam_Standing, "PIRATE"),
    DEF(PSPRITE_SPACE_PIRATE_WAITING1,  BEF_BIG,                  31, 32, sSpacePirateOam_Standing, "PIRATE"),
    DEF(PSPRITE_SPACE_PIRATE_WAITING2,  BEF_BIG,                  31, 32, sSpacePirateOam_Standing, "PIRATE"),
    DEF(PSPRITE_SPACE_PIRATE_WAITING3,  BEF_BIG,                  31, 32, sSpacePirateOam_Standing, "PIRATE"),
    DEF(PSPRITE_SPACE_PIRATE2,          BEF_BIG,                  31, 32, sSpacePirateOam_Standing, "PIRATE"),
    DEF(PSPRITE_SPACE_PIRATE_CARRYING_POWER_BOMB, BEF_BIG,        31, 32, sSpacePirateOam_Standing, "PIRATE"),
    DEF(PSPRITE_BLACK_SPACE_PIRATE,     BEF_BIG,                  62, 63, sSpacePirateOam_Standing, "BLACK PIRATE"),
    DEF(PSPRITE_GAMET_BLUE_SINGLE,      BEF_FLYING,               33, 34, sGametOam_Idle, "GAMET"),
    DEF(PSPRITE_GAMET_BLUE_LEADER,      BEF_FLYING,               33, 34, sGametOam_Idle, "GAMET"),
    DEF(PSPRITE_GAMET_BLUE_FOLLOWER,    BEF_FLYING,               33, 34, sGametOam_Idle, "GAMET"),
    DEF(PSPRITE_GAMET_RED_SINGLE,       BEF_FLYING,               72, 34, sGametOam_Idle, "GAMET"),
    DEF(PSPRITE_ZEBBO_GREEN,            BEF_FLYING,               35, 36, sZebboOam_Idle, "ZEBBO"),
    DEF(PSPRITE_ZEBBO_GREEN_LEADER,     BEF_FLYING,               35, 36, sZebboOam_Idle, "ZEBBO"),
    DEF(PSPRITE_ZEBBO_GREEN_FOLLOWER,   BEF_FLYING,               35, 36, sZebboOam_Idle, "ZEBBO"),
    DEF(PSPRITE_ZEBBO_YELLOW,           BEF_FLYING,               35, 73, sZebboOam_Idle, "ZEBBO"),
    DEF(PSPRITE_GEEGA,                  BEF_FLYING,               37, 38, sGeegaOam_Idle, "GEEGA"),
    DEF(PSPRITE_GEEGA_LEADER,           BEF_FLYING,               37, 38, sGeegaOam_Idle, "GEEGA"),
    DEF(PSPRITE_GEEGA_FOLLOWER,         BEF_FLYING,               37, 38, sGeegaOam_Idle, "GEEGA"),
    DEF(PSPRITE_GEEGA_WHITE,            BEF_FLYING,               74, 38, sGeegaOam_Idle, "GEEGA"),
    DEF(PSPRITE_PARASITE,               BEF_NONE,                 39,  N, sParasiteOam_Idle, "PARASITE"),
    DEF(PSPRITE_PARASITE_MULTIPLE,      BEF_NONE,                 39,  N, sParasiteOam_Idle, "PARASITE"),
    DEF(PSPRITE_METROID,                BEF_FLYING,               40, 41, sMetroidOam_Moving, "METROID"),
    DEF(PSPRITE_RINKA_ORANGE,           BEF_FLYING,               42, 43, sRinkaOrangeOam_Moving, "RINKA"),
    DEF(PSPRITE_RINKA_GREEN,            BEF_FLYING,               75, 43, sRinkaGreenOam_Moving, "RINKA"),
    DEF(PSPRITE_POLYP,                  BEF_NO_CLONES,            44, 45, sPolypOam_Idle, "POLYP"),
    DEF(PSPRITE_VIOLA_BLUE,             BEF_SPIKY,                46, 47, sViolaOam_Moving, "VIOLA"),
    DEF(PSPRITE_VIOLA_ORANGE,           BEF_SPIKY,                46, 76, sViolaOam_Moving, "VIOLA"),
    DEF(PSPRITE_HOLTZ,                  BEF_CEILING,              48, 49, sHoltzOam_Idle, "HOLTZ"),
    DEF(PSPRITE_RIPPERII,               BEF_FLYING,               50, 51, sRipper2Oam_Moving, "RIPPER II"),
    DEF(PSPRITE_MELLA,                  BEF_FLYING,               52,  N, sMellaOam_Idle, "MELLA"),
    DEF(PSPRITE_ATOMIC,                 BEF_FLYING,               53, 54, sAtomicOam_Idle, "ATOMIC"),
    DEF(PSPRITE_SIDEHOPPER,             BEF_BIG,                  55, 56, sSidehopperOam_Idle, "SIDEHOPPER"),
    DEF(PSPRITE_TANGLE_VINE_TALL,       BEF_SPIKY | BEF_NO_CLONES, 57, 58, sTangleVineTallOam_OnGround, "TANGLE VINE"),
    DEF(PSPRITE_TANGLE_VINE_MEDIUM,     BEF_SPIKY | BEF_NO_CLONES, 57, 58, sTangleVineMediumOam_OnGround, "TANGLE VINE"),
    DEF(PSPRITE_TANGLE_VINE_CURVED,     BEF_SPIKY | BEF_NO_CLONES, 57, 58, sTangleVineCurvedOam_OnGround, "TANGLE VINE"),
    DEF(PSPRITE_TANGLE_VINE_SHORT,      BEF_SPIKY | BEF_NO_CLONES, 57, 58, sTangleVineShortOam_OnGround, "TANGLE VINE"),
    DEF(PSPRITE_BARISTUTE,              BEF_BIG,                  59, 60, sBaristuteOam_Idle, "BARISTUTE"),
    DEF(PSPRITE_BARISTUTE_KRAID_UPPER,  BEF_BIG,                  59, 60, sBaristuteOam_Idle, "BARISTUTE"),
    DEF(PSPRITE_BARISTUTE_KRAID_LOWER,  BEF_BIG,                  59, 60, sBaristuteOam_Idle, "BARISTUTE"),
    DEF(PSPRITE_SEARCHLIGHT_EYE,        BEF_FLYING | BEF_NO_CLONES, 61, N, sSearchlightEyeOam_Idle, "EYE"),
    DEF(PSPRITE_SEARCHLIGHT_EYE2,       BEF_FLYING | BEF_NO_CLONES, 61, N, sSearchlightEyeOam_Idle, "EYE"),
};

const u8 sBattleEnemyDefsCount = ARRAY_SIZE(sBattleEnemyDefs);

const struct BattleArena sBattleArenas[79] = {
#include "battle_arenas.inc"
};

const u8 sBattleFont1bpp[] = {
#include "battle_font.inc"
};

// Colors: 0 transparent, 1 white text, 2 shadow, 3 yellow, 4 red, 5-8 orb shades
const u16 sBattleUiPal[16] = {
    COLOR(0, 0, 0), COLOR(31, 31, 31), COLOR(2, 2, 6), COLOR(31, 28, 6),
    COLOR(31, 8, 6), COLOR(31, 26, 31), COLOR(26, 12, 31), COLOR(16, 4, 22),
    COLOR(8, 0, 12), COLOR(10, 26, 31), COLOR(0, 0, 0), COLOR(0, 0, 0),
    COLOR(0, 0, 0), COLOR(0, 0, 0), COLOR(0, 0, 0), COLOR(0, 0, 0)
};

// A 16x16 energy orb (4 tiles, top-left, top-right, bottom-left, bottom-right), 4bpp
#define ROW(a, b, c, d, e, f, g, h) ((a) | (b) << 4 | (c) << 8 | (d) << 12), ((e) | (f) << 4 | (g) << 8 | (h) << 12)
const u16 sBattleOrbGfx[4 * 16] = {
    // Top left
    ROW(0,0,0,0,0,0,8,8), ROW(0,0,0,0,8,8,7,7), ROW(0,0,0,8,7,7,6,6), ROW(0,0,8,7,6,6,6,5),
    ROW(0,8,7,6,6,5,5,5), ROW(0,8,7,6,5,5,1,1), ROW(8,7,6,6,5,1,1,1), ROW(8,7,6,5,5,1,1,1),
    // Top right
    ROW(8,8,0,0,0,0,0,0), ROW(7,7,8,8,0,0,0,0), ROW(6,6,7,7,8,0,0,0), ROW(5,6,6,6,7,8,0,0),
    ROW(5,5,5,6,6,7,8,0), ROW(1,5,5,5,6,7,8,0), ROW(1,1,5,5,6,6,7,8), ROW(1,1,5,5,5,6,7,8),
    // Bottom left
    ROW(8,7,6,5,5,1,1,1), ROW(8,7,6,6,5,5,1,1), ROW(0,8,7,6,5,5,5,5), ROW(0,8,7,6,6,5,5,5),
    ROW(0,0,8,7,6,6,6,6), ROW(0,0,0,8,7,7,6,6), ROW(0,0,0,0,8,8,7,7), ROW(0,0,0,0,0,0,8,8),
    // Bottom right
    ROW(1,1,5,5,5,6,7,8), ROW(1,5,5,5,6,6,7,8), ROW(5,5,5,5,6,7,8,0), ROW(5,5,5,6,6,7,8,0),
    ROW(6,6,6,6,7,8,0,0), ROW(6,6,7,7,8,0,0,0), ROW(7,7,8,8,0,0,0,0), ROW(8,8,0,0,0,0,0,0),
};
#undef ROW

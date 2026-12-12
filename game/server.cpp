#include "App.h"
#include <iostream>
#include <string>
#include <vector>
#include <cmath>
#include <algorithm>
#include <iomanip>
#include <chrono>
#include <fstream>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <array>
#include <sstream>
#include <cctype>
#include <cstring>
#include <arpa/inet.h>   // inet_ntop — IP игрока текстом (client_ip)
#include <curl/curl.h>   // heartbeat в API (список серверов): libcurl, сборка с -lcurl (libcurl4-openssl-dev)
#include <openssl/hmac.h>     // токен захода: HMAC-SHA256 (join_token_ok), сборка с -lcrypto (libssl-dev)
#include <openssl/evp.h>
#include <openssl/crypto.h>   // CRYPTO_memcmp — сравнение подписи за постоянное время
#include <thread>
#include <atomic>
#include <mutex>                // итоги жизни в API: очередь для потока results_loop
#include <condition_variable>
#include <deque>
#include <csignal>              // SIGTERM / SIGINT — остановка с досылкой итогов (shutdown_server)
#include <cstdlib>
#include <limits>
#include <nlohmann/json.hpp> // Скачай json.hpp
#include <cmath>
using json = nlohmann::json;

#define LOG_INFO "\033[36m[INFO]\033[0m "
#define LOG_RECV "\033[33m[RECV]\033[0m "
#define LOG_SEND "\033[32m[SEND]\033[0m "
#define LOG_WARN "\033[31m[WARN]\033[0m "

#pragma pack(push, 1)

constexpr int CHUNK_SIZE = 100;
// Размер карты в клетках — из файла карты (запись [3, "world", w, h, зерно, острова], load_map), без неё — 230 × 310 (старая
// карта normal). Клиенту — handshake [20], [21]. Массивы клеток — на самую большую карту (WORLD_MAX_*)
constexpr int WORLD_MAX_W = 300;
constexpr int WORLD_MAX_H = 320;
int WORLD_CHUNKS_W = 230;
int WORLD_CHUNKS_H = 310;
int map_seed = 35751;    // handshake [19]: зерно, по нему клиент в Forest строит карту сам (world.generate_world)
int map_islands = 6;     // handshake [22]: сколько островов клиент ищет места при генерации

// Режим (владелец, 2026-11-22: normal и ещё три — vampire, forest, sea farm; у каждого своя карта и конфиг). Номер — как
// WORLD.MODE_* клиента, уходит в handshake [1]: normal — MODE_PVP 0, forest — MODE_LEGACY 4 (клиент кладёт сервер с
// gm "forest" в MODE_LEGACY), vampire — MODE_VAMPIRES 3 (gm "vampires"). Запуск: --mode forest / --mode vampire
constexpr int GAME_MODE_NORMAL  = 0;
constexpr int GAME_MODE_VAMPIRE = 3;
constexpr int GAME_MODE_FOREST  = 4;
constexpr int GAME_MODE_SEAFARM = 7;   // sea farm — у оригинала во вкладке experimental (handshake [1] = 7, MODE_EXPERIMENTAL)
int game_mode = GAME_MODE_NORMAL;
inline bool forest_mode()  { return game_mode == GAME_MODE_FOREST; }
inline bool vampire_mode() { return game_mode == GAME_MODE_VAMPIRE; }
inline bool seafarm_mode() { return game_mode == GAME_MODE_SEAFARM; }
constexpr uint32_t MODE_BIT_FOREST = 1u << GAME_MODE_FOREST, MODE_BIT_SEAFARM = 1u << GAME_MODE_SEAFARM;   // CraftRecipe::modes

// constexpr float PLAYER_RADIUS = 24.0f;
constexpr float PLAYER_RADIUS = 25.0f;
constexpr float MAX_COL_RADIUS = 200.0f; // самый большой col_radius среди объектов игры

constexpr uint64_t WEAPON_DELAY = 550;    // Глобальный кулдаун атаки
// Отладочные команды в чате (inspect, gm, g / give, gs, tp) — доступны ЛЮБОМУ игроку, поэтому на боевых серверах выключены
// (Roadmap, этап 2, п. 3; админов не будет — владелец), тогда это просто текст в чате. Для тестов — ключ запуска
// --debug-commands (службы systemd его не передают)
bool DEBUG_COMMANDS = false;
constexpr uint64_t ANIMATION_DELAY = 300; // Длительность анимации (16-й бит)

// Константы сетевого движка Starve.io
// constexpr float TICK_K = 25000.0f; 
// constexpr uint64_t TICK_MIN_MS = 125;
// constexpr uint64_t TICK_MAX_MS = 1000;
// constexpr float LOOKAHEAD_PX = 50.0f;
// constexpr float MOUNT_ACCEL = 7.0f;
// constexpr float MOUNT_DECEL_SLOW = 2.0f;  
// constexpr float MOUNT_DECEL_FAST = 17.0f; 
// constexpr float MOUNT_DECEL_THRESH = 180.0f;
// constexpr float MOUNT_EMERGENCY_BRAKE = 25.0f; // При ударе об стену или контр-рулении

namespace CRAFT {
    // указываем uint16_t, чтобы занимало мало памяти (хватит на 65535 предметов)
    enum ID : uint16_t {
        FIRE              = 0, // CRAFT
        BIG_FIRE          , // CRAFT
        FURNACE           , // CRAFT
        WORKBENCH         , // CRAFT
        PICK_WOOD         , // CRAFT
        PICK              , // CRAFT
        PICK_GOLD         , // CRAFT
        PICK_DIAMOND      , // CRAFT
        PICK_AMETHYST     , // CRAFT
        PICK_REIDITE      , // CRAFT
        HAMMER            , // CRAFT
        HAMMER_GOLD       , // CRAFT
        HAMMER_DIAMOND    , // CRAFT
        HAMMER_AMETHYST   , // CRAFT
        HAMMER_REIDITE    , // CRAFT
        SUPER_HAMMER      , // CRAFT
        SHOVEL            , // CRAFT
        SHOVEL_GOLD       , // CRAFT
        SHOVEL_DIAMOND    , // CRAFT
        SHOVEL_AMETHYST   , // CRAFT
        WATERING_CAN      , // CRAFT
        WATERING_CAN_FULL , // CRAFT
        PITCHFORK         , // CRAFT
        PITCHFORK2        , // CRAFT
        BOOK              , // CRAFT
        WOOD_SPEAR        , // CRAFT
        SPEAR             , // CRAFT
        GOLD_SPEAR        , // CRAFT
        DIAMOND_SPEAR     , // CRAFT
        AMETHYST_SPEAR    , // CRAFT
        REIDITE_SPEAR     , // CRAFT
        DRAGON_SPEAR      , // CRAFT
        LAVA_SPEAR        , // CRAFT
        CRAB_SPEAR        , // CRAFT
        SWORD_WOOD        , // CRAFT
        SWORD             , // CRAFT
        SWORD_GOLD        , // CRAFT
        SWORD_DIAMOND     , // CRAFT
        SWORD_AMETHYST    , // CRAFT
        REIDITE_SWORD     , // CRAFT
        SEED              , // CRAFT
        WHEAT_SEED        , // CRAFT
        PUMPKIN_SEED      , // CRAFT
        GARLIC_SEED       , // CRAFT
        THORNBUSH_SEED    , // CRAFT
        CARROT_SEED       , // CRAFT
        TOMATO_SEED       , // CRAFT
        WATERMELON_SEED   , // CRAFT
        ALOE_VERA_SEED    , // CRAFT

        COOKED_MEAT       , // CRAFT
        FOODFISH_COOKED   , // CRAFT
        BREAD             , // CRAFT
        COOKIE            , // CRAFT
        CAKE              , // CRAFT
        BANDAGE           , // CRAFT
        WALL              , // CRAFT
        STONE_WALL        , // CRAFT
        GOLD_WALL         , // CRAFT
        DIAMOND_WALL      , // CRAFT
        AMETHYST_WALL     , // CRAFT
        REIDITE_WALL      , // CRAFT
        WOOD_DOOR         , // CRAFT
        STONE_DOOR        , // CRAFT
        GOLD_DOOR         , // CRAFT
        DIAMOND_DOOR      , // CRAFT
        AMETHYST_DOOR     , // CRAFT
        REIDITE_DOOR      , // CRAFT
        SPIKE             , // CRAFT
        STONE_SPIKE       , // CRAFT
        GOLD_SPIKE        , // CRAFT
        DIAMOND_SPIKE     , // CRAFT
        AMETHYST_SPIKE    , // CRAFT
        REIDITE_SPIKE     , // CRAFT
        WOOD_DOOR_SPIKE     , // CRAFT
        STONE_DOOR_SPIKE    , // CRAFT
        GOLD_DOOR_SPIKE     , // CRAFT
        DIAMOND_DOOR_SPIKE  , // CRAFT
        AMETHYST_DOOR_SPIKE , // CRAFT
        REIDITE_DOOR_SPIKE  , // CRAFT
        CHEST             , // CRAFT
        EXPLORER_HAT      , // CRAFT
        PIRATE_HAT        , // CRAFT
        PILOT_HELMET      , // CRAFT
        EARMUFFS          , // CRAFT
        COAT              , // CRAFT
        CAP_SCARF         , // CRAFT
        FUR_HAT           , // CRAFT
        WOOD_HELMET       , // CRAFT
        STONE_HELMET      , // CRAFT
        GOLD_HELMET       , // CRAFT
        DIAMOND_HELMET    , // CRAFT
        AMETHYST_HELMET   , // CRAFT
        REIDITE_HELMET    , // CRAFT
        DIVING_MASK       , // CRAFT
        SUPER_DIVING_SUIT , // CRAFT
        DIAMOND_PROTECTION  , // CRAFT
        AMETHYST_PROTECTION , // CRAFT
        REIDITE_PROTECTION  , // CRAFT

        TURBAN1             , // CRAFT
        TURBAN2             , // CRAFT

        BAG               , // CRAFT
        PAPER             , // CRAFT
        BLUE_CORD         , // CRAFT
        LOCK              , // CRAFT
        LOCKPICK          , // CRAFT
        TOTEM             , // CRAFT
        BRIDGE            , // CRAFT
        ROOF              , // CRAFT
        WOOD_TOWER        , // CRAFT
        PLOT              , // CRAFT
        BOTTLE_EMPTY      , // CRAFT
        BOTTLE_FULL       , // CRAFT
        BOTTLE_FULL_2     , // CRAFT
        BOTTLE_FULL_3     , // CRAFT
        WINDMILL          , // CRAFT
        RESURRECTION      , // CRAFT
        EMERALD_MACHINE   , // CRAFT
        EXTRACTOR_MACHINE_STONE    , // CRAFT
        EXTRACTOR_MACHINE_GOLD     , // CRAFT
        EXTRACTOR_MACHINE_DIAMOND  , // CRAFT
        EXTRACTOR_MACHINE_AMETHYST , // CRAFT
        EXTRACTOR_MACHINE_REIDITE  , // CRAFT
        SPANNER           , // CRAFT
        MACHETE           , // CRAFT
        BREAD_OVEN        , // CRAFT
        SANDWICH          , // CRAFT
        DRAGON_HELMET     , // CRAFT
        LAVA_HELMET       , // CRAFT
        CROWN_CRAB        , // CRAFT
        DRAGON_SWORD      , // CRAFT
        LAVA_SWORD        , // CRAFT
        WOOD_BOW          , // CRAFT
        WOOD_ARROW        , // CRAFT
        STONE_BOW         , // CRAFT
        STONE_ARROW       , // CRAFT
        GOLD_BOW          , // CRAFT
        GOLD_ARROW        , // CRAFT
        DIAMOND_BOW       , // CRAFT
        DIAMOND_ARROW     , // CRAFT
        AMETHYST_BOW      , // CRAFT
        AMETHYST_ARROW    , // CRAFT
        REIDITE_BOW       , // CRAFT
        REIDITE_ARROW     , // CRAFT
        DRAGON_BOW        , // CRAFT
        DRAGON_ARROW      , // CRAFT
        WOOD_SHIELD       , // CRAFT
        STONE_SHIELD      , // CRAFT
        GOLD_SHIELD       , // CRAFT
        DIAMOND_SHIELD    , // CRAFT
        AMETHYST_SHIELD   , // CRAFT
        REIDITE_SHIELD    , // CRAFT
        CROWN_GREEN       , // CRAFT
        CROWN_ORANGE      , // CRAFT
        CROWN_BLUE        , // CRAFT
        HOOD              , // CRAFT
        PEASANT           , // CRAFT
        WINTER_HOOD       , // CRAFT
        WINTER_PEASANT    , // CRAFT
        BUCKET_FULL       , // CRAFT
        BUCKET_EMPTY      , // CRAFT
        WELL              , // CRAFT
        SIGN              , // CRAFT
        BED               , // CRAFT
        BOAT              , // CRAFT
        SLED              , // CRAFT
        SADDLE            , // CRAFT
        PLANE             , // CRAFT
        WITCH             , // CRAFT
        WAND1             , // CRAFT
        WAND2             , // CRAFT
        NIMBUS            , // CRAFT
        EMERALD_SWORD     , // CRAFT  171  изумрудные — в конце, как в клиенте
        EMERALD_SPEAR     , // CRAFT  172
        EMERALD_HELMET    , // CRAFT  173
        WOOD_AXE          , // CRAFT  174  топоры — в конце, как в клиенте
        STONE_AXE         , // CRAFT  175
        GOLD_AXE          , // CRAFT  176
        DIAMOND_AXE       , // CRAFT  177
        AMETHYST_AXE      , // CRAFT  178
        REIDITE_AXE       , // CRAFT  179
        SHOVEL_REIDITE    , // CRAFT  180  владелец, 2026-11-23 — в конце, как в клиенте
        HAMMER_EMERALD    , // CRAFT  181  только Forest
        AQUAMARINE_SPEAR  , // CRAFT  182  только sea farm
        AQUAMARINE_HELMET , // CRAFT  183  только sea farm
        EMERALD_SHIELD    , // CRAFT  184  только sea farm (владелец, 2026-11-25)
    };
}
namespace INV {
    // указываем uint16_t, чтобы занимало мало памяти (хватит на 65535 предметов)
    enum ID : uint16_t {
        SWORD = 0,      // 0
        PICK              , // INV
        FUR               , // INV
        PICK_GOLD         , // INV
        PICK_DIAMOND      , // INV
        SWORD_GOLD        , // INV
        SWORD_DIAMOND     , // INV
        HAND              , // INV
        PICK_WOOD         , // INV
        PIRATE_SWORD      , // INV
        EARMUFFS          , // INV
        COAT              , // INV
        WOOD_SPEAR        , // INV
        SPEAR             , // INV
        GOLD_SPEAR        , // INV
        DIAMOND_SPEAR     , // INV
        DRAGON_SPEAR      , // INV
        LAVA_SPEAR        , // INV
        CRAB_SPEAR        , // INV
        REIDITE_SWORD     , // INV
        DIAMOND_PROTECTION, // INV
        AMETHYST_PROTECTION,// INV
        REIDITE_PROTECTION, // INV
        EXPLORER_HAT      , // INV
        PIRATE_HAT        , // INV
        STONE_HELMET      , // INV
        GOLD_HELMET       , // INV
        DIAMOND_HELMET    , // INV
        BOOK              , // INV
        BAG               , // INV
        SWORD_AMETHYST    , // INV
        PICK_AMETHYST     , // INV
        PICK_REIDITE      , // INV
        AMETHYST_SPEAR    , // INV
        REIDITE_SPEAR     , // INV
        HAMMER            , // INV
        HAMMER_GOLD       , // INV
        HAMMER_DIAMOND    , // INV
        HAMMER_AMETHYST   , // INV
        HAMMER_REIDITE    , // INV
        CAP_SCARF         , // INV

        //Christmas
        CHRISTMAS_HAT     , // INV
        ELF_HAT           , // INV

        AMETHYST_HELMET   , // INV
        REIDITE_HELMET    , // INV
        SUPER_HAMMER      , // INV
        SHOVEL            , // INV
        SUPER_DIVING_SUIT , // INV
        DIVING_MASK       , // INV
        WATERING_CAN_FULL , // INV
        SHOVEL_GOLD       , // INV
        SHOVEL_DIAMOND    , // INV
        SHOVEL_AMETHYST   , // INV
        PITCHFORK         , // INV
        PITCHFORK2         , // INV
        SPANNER           , // INV
        MACHETE           , // INV
        SWORD_WOOD        , // INV
        WOOD_HELMET       , // INV
        DRAGON_HELMET     , // INV
        LAVA_HELMET       , // INV
        CROWN_CRAB        , // INV
        DRAGON_SWORD      , // INV
        LAVA_SWORD        , // INV
        WOOD_BOW          , // INV
        STONE_BOW         , // INV
        GOLD_BOW          , // INV
        DIAMOND_BOW       , // INV
        AMETHYST_BOW      , // INV
        REIDITE_BOW       , // INV
        DRAGON_BOW        , // INV
        WOOD_SHIELD         , // INV
        STONE_SHIELD        , // INV
        GOLD_SHIELD         , // INV
        DIAMOND_SHIELD      , // INV
        AMETHYST_SHIELD     , // INV
        REIDITE_SHIELD      , // INV
        CROWN_GREEN       , // INV
        CROWN_ORANGE      , // INV
        CROWN_BLUE        , // INV
        TURBAN1           , // INV
        TURBAN2           , // INV
        PILOT_HELMET      , // INV
        HOOD              , // INV
        PEASANT           , // INV
        WINTER_HOOD       , // INV
        WINTER_PEASANT    , // INV

        FLOWER_HAT        , // INV
        FUR_HAT           , // INV
        SADDLE            , // INV

        WITCH             , // INV
        NIMBUS            , // INV
        WAND1             , // INV
        WAND2             , // INV
        FIREFLY           , // INV

        WOOD_ARROW        , // INV
        STONE_ARROW       , // INV
        GOLD_ARROW        , // INV
        DIAMOND_ARROW     , // INV
        AMETHYST_ARROW    , // INV
        REIDITE_ARROW     , // INV
        DRAGON_ARROW      , // INV
        // Изумрудные меч, копьё, шлем (владелец: из изумрудного только они). Здесь, а не в конце: в юните игрока
        // предмет в руке и шлем — по 7 бит (id < 128, player_unit_info), а клиент рисует их по SPRITE с тем же
        // номером. В клиенте вставлены в то же место INV и SPRITE; всё, что ниже, сдвинулось на 3
        EMERALD_SWORD     , // INV  102
        EMERALD_SPEAR     , // INV  103
        EMERALD_HELMET    , // INV  104
        // Топоры: тоже в руке — id < 128, в то же место INV и SPRITE клиента; всё ниже сдвинулось ещё на 6
        WOOD_AXE          , // INV  105
        STONE_AXE         , // INV  106
        GOLD_AXE          , // INV  107
        DIAMOND_AXE       , // INV  108
        AMETHYST_AXE      , // INV  109
        REIDITE_AXE       , // INV  110
        // Рейдитовая лопата и вещи из режимов оригинала (владелец, 2026-11-23): изумрудные кирка, молот, лопата, аквамариновые
        // кирка, меч, копьё, шлем. В руке / на голове — id < 128, в то же место INV и SPRITE клиента; всё ниже сдвинулось на 8.
        // Номер предмета в пакетах — 1 байт ([11, id, n] и др.): после них последний — 254, влезет ещё только один
        SHOVEL_REIDITE    , // INV  111
        PICK_EMERALD      , // INV  112
        HAMMER_EMERALD    , // INV  113
        SHOVEL_EMERALD    , // INV  114
        PICK_AQUAMARINE   , // INV  115
        AQUAMARINE_SWORD  , // INV  116
        AQUAMARINE_SPEAR  , // INV  117
        AQUAMARINE_HELMET , // INV  118
        EMERALD_SHIELD    , // INV  119 — изумрудный щит, только sea farm (владелец, 2026-11-25): в руке — 7 бит, поэтому
                            //            до 128, как у клиента (INV и SPRITE); всё ниже +1

        STONE             , // INV
        WOOD              , // INV
        PLANT             , // INV
        GOLD              , // INV
        DIAMOND           , // INV
        FIRE              , // INV
        WORKBENCH         , // INV
        SEED              , // INV
        MEAT              , // INV
        COOKED_MEAT       , // INV
        BIG_FIRE          , // INV
        FURNACE           , // INV
        PAPER             , // INV
        AMETHYST          , // INV
        AMETHYST_WALL     , // INV
        AMETHYST_SPIKE    , // INV
        AMETHYST_DOOR     , // INV
        BRIDGE            , // INV
        SAND              , // INV
        BOTTLE_FULL       , // INV
        BOTTLE_EMPTY      , // INV
        KRAKEN_SKIN       , // INV
        WATERING_CAN      , // INV
        FLOUR             , // INV
        WHEAT_SEED        , // INV
        COOKIE            , // INV
        WILD_WHEAT        , // INV
        WINDMILL          , // INV
        CAKE              , // INV
        FOODFISH          , // INV
        FOODFISH_COOKED   , // INV
        SCALES            , // INV
        GROUND            , // INV
        PLOT              , // INV
        ICE               , // INV
        BREAD             , // INV
        BREAD_OVEN        , // INV
        SANDWICH          , // INV

        FUR_WINTER        , // INV
        BLUE_CORD         , // INV
        LOCK              , // INV
        DRAGON_HEART      , // INV
        LAVA_HEART        , // INV
        RESURRECTION      , // INV
        EMERALD_MACHINE   , // INV

        EXTRACTOR_MACHINE_STONE    , // INV
        EXTRACTOR_MACHINE_GOLD     , // INV
        EXTRACTOR_MACHINE_DIAMOND  , // INV
        EXTRACTOR_MACHINE_AMETHYST , // INV
        EXTRACTOR_MACHINE_REIDITE  , // INV

        LOCKPICK          , // INV
        TOTEM             , // INV
        SPIKE             , // INV
        CORD              , // INV
        WALL              , // INV
        STONE_WALL        , // INV
        GOLD_WALL         , // INV
        DIAMOND_WALL      , // INV
        WOOD_DOOR         , // INV
        CHEST             , // INV
        STONE_SPIKE       , // INV
        GOLD_SPIKE        , // INV
        DIAMOND_SPIKE     , // INV
        STONE_DOOR        , // INV
        GOLD_DOOR         , // INV
        DIAMOND_DOOR      , // INV
        FUR_WOLF          , // INV
        GEMME_GREEN       , // INV
        GEMME_ORANGE      , // INV
        GEMME_BLUE        , // INV
        SPECIAL_FUR       , // INV
        SPECIAL_FUR_2     , // INV
        BUCKET_FULL       , // INV
        BUCKET_EMPTY      , // INV
        WELL              , // INV
        SIGN              , // INV
        DRAGON_CUBE       , // INV
        DRAGON_ORB        , // INV
        LAVA_CUBE         , // INV
        LAVA_ORB          , // INV
        PUMPKIN_SEED      , // INV
        PUMPKIN           , // INV
        ROOF              , // INV
        GARLIC_SEED       , // INV
        GARLIC            , // INV
        THORNBUSH_SEED    , // INV
        THORNBUSH         , // INV
        BANDAGE           , // INV

        CRAB_STICK        , // INV
        CRAB_LOOT         , // INV
        BED               , // INV

        //Christmas
        SUGAR_CAN         , // INV
        CANDY             , // INV
        GARLAND           , // INV

        //LAVA BIOME
        REIDITE            , // INV
        FLAME              , // INV

        //FARMS UPDATE
        CARROT_SEED      , // INV
        CARROT           , // INV
        TOMATO_SEED      , // INV
        TOMATO           , // INV
        WATERMELON_SEED  , // INV
        WATERMELON       , // INV
        ALOE_VERA_SEED   , // INV
        ALOE_VERA        , // INV

        WOOD_DOOR_SPIKE     , // INV
        STONE_DOOR_SPIKE    , // INV
        GOLD_DOOR_SPIKE     , // INV
        DIAMOND_DOOR_SPIKE  , // INV
        AMETHYST_DOOR_SPIKE , // INV
        REIDITE_WALL        , // INV
        REIDITE_DOOR        , // INV
        REIDITE_SPIKE       , // INV
        REIDITE_DOOR_SPIKE  , // INV
        WOOD_TOWER          , // INV
        PENGUIN_FEATHER     , // INV
        BOAT                , // INV
        SLED                , // INV
        MOUNT_BOAR          , // INV
        CRAB_BOSS           , // INV
        BABY_DRAGON         , // INV
        BABY_LAVA           , // INV
        HAWK                , // INV
        PLANE               , // INV
        HAWK_FEATHER        , // INV
        VULTURE_FEATHER     , // INV
        CACTUS              , // INV
        EMERALD             , // INV
        PITCHFORK_PART      , // INV
        PILOT_GLASSES       , // INV
        FUR_BOAR            , // INV
        SANDWORM_JUICE      , // INV
        BABY_MAMMOTH        , // INV
        FUR_MAMMOTH         , // INV  252
        GOLDEN_HEN          , // INV  253
        VULTURE             , // INV  254
        PARROT              , // INV  255 — последний: номер в пакетах — 1 байт, больше не влезет (2026-11-25, +1 изумрудный щит)
    };
};

enum class CATEGORY : uint16_t {
    // указываем uint16_t, чтобы занимало мало памяти (хватит на 65535 предметов)
        TOOLS = 0,
        WEAPONS = 1,
        CLOTHES = 2,
        FOODS = 3,
        UTILS = 4,
        BASES = 5,
};

enum ItemType : uint16_t {
    
	ITEM_PLAYERS        = 0,
	ITEM_FIRE           = 1,
	ITEM_WORKBENCH      = 2,
	ITEM_SEED           = 3,
	ITEM_WALL           = 4,
	ITEM_SPIKE          = 5,
	ITEM_BIG_FIRE       = 6,
	ITEM_STONE_WALL     = 7,
	ITEM_GOLD_WALL      = 8,
	ITEM_DIAMOND_WALL   = 9,
	ITEM_WOOD_DOOR      = 10,
	ITEM_CHEST          = 11,
	ITEM_STONE_SPIKE    = 12,
	ITEM_GOLD_SPIKE     = 13,
	ITEM_DIAMOND_SPIKE  = 14,
	ITEM_STONE_DOOR     = 15,
	ITEM_GOLD_DOOR      = 16,
	ITEM_DIAMOND_DOOR   = 17,
	ITEM_FURNACE        = 18,
	ITEM_AMETHYST_WALL  = 19,
	ITEM_AMETHYST_SPIKE = 20,
	ITEM_AMETHYST_DOOR  = 21,
	ITEM_RESURRECTION   = 22,
	ITEM_EMERALD_MACHINE= 23,

	ITEM_EXTRACTOR_MACHINE_STONE    = 24,
	ITEM_EXTRACTOR_MACHINE_GOLD     = 25,
	ITEM_EXTRACTOR_MACHINE_DIAMOND  = 26,
	ITEM_EXTRACTOR_MACHINE_AMETHYST = 27,
	ITEM_EXTRACTOR_MACHINE_REIDITE  = 28,

	ITEM_TOTEM          = 29,
	ITEM_BRIDGE         = 30,
	ITEM_WHEAT_SEED     = 31,
	ITEM_WINDMILL       = 32,
	ITEM_PLOT           = 33,
	ITEM_BREAD_OVEN     = 34,
	ITEM_WELL           = 35,
	ITEM_SIGN           = 36,
	ITEM_PUMPKIN_SEED   = 37,
	ITEM_ROOF           = 38,
	ITEM_GARLIC_SEED    = 39,
	ITEM_THORNBUSH_SEED = 40,
	ITEM_BED            = 41,
	//Christmas
	ITEM_GARLAND        = 42,
	ITEM_TOMATO_SEED    = 43,
	ITEM_CARROT_SEED    = 44,

	ITEM_WOOD_DOOR_SPIKE     = 45,
	ITEM_STONE_DOOR_SPIKE    = 46,
	ITEM_GOLD_DOOR_SPIKE     = 47,
	ITEM_DIAMOND_DOOR_SPIKE  = 48,
	ITEM_AMETHYST_DOOR_SPIKE = 49,

	ITEM_REIDITE_WALL       = 50,
	ITEM_REIDITE_DOOR       = 51,
	ITEM_REIDITE_SPIKE      = 52,
	ITEM_REIDITE_DOOR_SPIKE = 53,

	ITEM_WATERMELON_SEED    = 54,
	ITEM_ALOE_VERA_SEED     = 55,
	ITEM_WOOD_TOWER         = 56,

	ITEM_WOLF           = 60,
	ITEM_SPIDER         = 61,
	ITEM_FOX            = 62,
	ITEM_BEAR           = 63,
	ITEM_DRAGON         = 64,
	ITEM_PIRANHA        = 65,
	ITEM_KRAKEN         = 66,
	ITEM_CRAB           = 67,
	ITEM_FLAME          = 68,
	ITEM_LAVA_DRAGON    = 69,
	ITEM_BOAR           = 70,
	ITEM_CRAB_BOSS      = 71,
	ITEM_BABY_DRAGON    = 72,
	ITEM_BABY_LAVA      = 73,
	ITEM_HAWK           = 74,
	ITEM_VULTURE        = 75,
	ITEM_SAND_WORM      = 76,
	ITEM_BABY_MAMMOTH   = 77,
	ITEM_MAMMOTH        = 78,

	ITEM_WHEAT_MOB      = 79,
	ITEM_RABBIT         = 80,
	ITEM_TREASURE_CHEST = 81,
	ITEM_DEAD_BOX       = 82,
	ITEM_PUMPKIN_MOB    = 83,
	ITEM_GARLIC_MOB     = 84,
	ITEM_THORNBUSH_MOB  = 85,
	ITEM_CRATE          = 86,

	//Christmas
	ITEM_GIFT           = 87,

	ITEM_PENGUIN        = 88,
	ITEM_ALOE_VERA_MOB  = 89,
	ITEM_FIREFLY        = 90,
	ITEM_SPELL          = 91,
	ITEM_GOLDEN_CHICKEN = 92,   // в клиенте ITEMS.GOLDEN_CHICKEN (добавлен: картинки были, юнита не было)
	ITEM_GOLDEN_HEN     = 93,   // в клиенте ITEMS.GOLDEN_HEN (добавлен, как курица)

	ITEM_FRUIT          = 100,
};

// Структура для одного ингредиента (например: {INV::WOOD, 25})
struct RecipeReq {
    INV::ID item;
    uint16_t amount;
};

struct CraftRecipe { // заготовка
    std::vector<RecipeReq> reqs; 
    
    uint8_t req_workbench; // w - Верстак
    uint8_t req_fire;      // f - Источник тепла (Костер/Печь)
    uint8_t req_water;     // o - Океан/Река (природная вода)
    uint8_t req_well;      // e - Колодец (Постройка)

    CRAFT::ID craft_id;
    INV::ID result_id;
    float time;
    CATEGORY category;
    uint32_t modes = 0;    // 0 — во всех режимах; иначе биты 1 << game_mode (recipe_in_mode), как поле m у клиента
};

// Глобальный массив всех рецептов
const std::vector<CraftRecipe> RECIPES = {
    
    // 0: Огонь (CRAFT::FIRE)    
	{
        {{INV::WOOD, 25}, {INV::STONE, 5}},
        0, 
        0, 
        0, 
        0,
        CRAFT::FIRE,
        INV::FIRE,
        1.0f/5.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::FIRE, 1}, {INV::WOOD, 35}, {INV::STONE, 10}},
        0, 
        0, 
        0, 
        0,
        CRAFT::BIG_FIRE,
        INV::BIG_FIRE,
        1.0f/5.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 150}, {INV::STONE, 50}, {INV::GOLD, 15}},
        1, 
        0, 
        0, 
        0,
        CRAFT::FURNACE,
        INV::FURNACE,
        1.0f/20.0f,
        CATEGORY::UTILS 
    },
    /*HALLOWEEN*//*{ r : [[INV::WOOD, 75], [INV::PUMPKIN, 1]], w : 1, f : 0, o : 0, e : 0, id : CRAFT.FURNACE, id2 : INV::FURNACE, 1.0.0ff/20, t : CATEGORY::UTILS },*/
	{
        {{INV::WOOD, 20}, {INV::STONE, 10}},
        0, 
        0, 
        0, 
        0,
        CRAFT::WORKBENCH,
        INV::WORKBENCH,
        1.0f/6.0f,
        CATEGORY::UTILS
     },

	{
        {{INV::WOOD, 10}},
        0, 
        0, 
        0, 
        0,
        CRAFT::PICK_WOOD,
        INV::PICK_WOOD,
        1.0f/3.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::PICK_WOOD, 1}, {INV::WOOD, 50}, {INV::STONE, 15}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PICK,
        INV::PICK,
        1.0f/8.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::WOOD, 40}, {INV::GOLD, 20}, {INV::STONE, 30}, {INV::PICK, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PICK_GOLD,
        INV::PICK_GOLD,
        1.0f/12.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::DIAMOND, 20}, {INV::GOLD, 50}, {INV::STONE, 80}, {INV::PICK_GOLD, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PICK_DIAMOND,
        INV::PICK_DIAMOND,
        1.0f/20.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::DIAMOND, 40}, {INV::GOLD, 60}, {INV::AMETHYST, 30}, {INV::PICK_DIAMOND, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PICK_AMETHYST,
        INV::PICK_AMETHYST,
        1.0f/60.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::AMETHYST, 30}, {INV::DIAMOND, 40}, {INV::REIDITE, 30}, {INV::PICK_AMETHYST, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PICK_REIDITE,
        INV::PICK_REIDITE,
        1.0f/90.0f,
        CATEGORY::TOOLS
     },

	{
        {{INV::WOOD, 90}, {INV::STONE, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::HAMMER,
        INV::HAMMER,
        1.0f/10.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::WOOD, 160}, {INV::STONE, 120}, {INV::GOLD, 80}, {INV::HAMMER, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::HAMMER_GOLD,
        INV::HAMMER_GOLD,
        1.0f/15.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::DIAMOND, 80}, {INV::STONE, 200}, {INV::GOLD, 150}, {INV::HAMMER_GOLD, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::HAMMER_DIAMOND,
        INV::HAMMER_DIAMOND,
        1.0f/20.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::DIAMOND, 160}, {INV::AMETHYST, 60}, {INV::GOLD, 250}, {INV::HAMMER_DIAMOND, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::HAMMER_AMETHYST,
        INV::HAMMER_AMETHYST,
        1.0f/60.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::AMETHYST, 160}, {INV::REIDITE, 60}, {INV::DIAMOND, 250}, {INV::HAMMER_AMETHYST, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::HAMMER_REIDITE,
        INV::HAMMER_REIDITE,
        1.0f/90.0f,
        CATEGORY::TOOLS
    },
	{   // изумрудный молот — только Forest (владелец, 2026-11-23; рецепт — handshake Forest оригинала: верстак и вода, 70 с)
        {{INV::HAMMER_REIDITE, 1}, {INV::EMERALD, 50}, {INV::REIDITE, 80}, {INV::AMETHYST, 100}},
        1,
        0,
        1,
        0,
        CRAFT::HAMMER_EMERALD,
        INV::HAMMER_EMERALD,
        1.0f/70.0f,
        CATEGORY::TOOLS,
        MODE_BIT_FOREST
    },
	{
        {{INV::HAMMER_REIDITE, 1}, {INV::BOTTLE_FULL, 1}, {INV::KRAKEN_SKIN, 1}, {INV::SCALES, 10}, {INV::AMETHYST, 20}},
        1, 
        1, 
        0, 
        0,
        CRAFT::SUPER_HAMMER,
        INV::SUPER_HAMMER,
        1.0f/120.0f,
        CATEGORY::TOOLS
     },

	{
        {{INV::WOOD, 30}, {INV::STONE, 15}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SHOVEL,
        INV::SHOVEL,
        1.0f/5.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::SHOVEL, 1}, {INV::GOLD, 20}, {INV::STONE, 30}, {INV::WOOD, 40}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SHOVEL_GOLD,
        INV::SHOVEL_GOLD,
        1.0f/10.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::SHOVEL_GOLD, 1}, {INV::DIAMOND, 20}, {INV::GOLD, 50}, {INV::STONE, 80}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SHOVEL_DIAMOND,
        INV::SHOVEL_DIAMOND,
        1.0f/20.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::SHOVEL_DIAMOND, 1}, {INV::GOLD, 60}, {INV::AMETHYST, 30}, {INV::DIAMOND, 40}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SHOVEL_AMETHYST,
        INV::SHOVEL_AMETHYST,
        1.0f/40.0f,
        CATEGORY::TOOLS
     },
	{   // рейдитовая лопата — handshake оригинала (normal, Forest, sea farm одинаково): верстак и огонь, 90 с
        {{INV::SHOVEL_AMETHYST, 1}, {INV::REIDITE, 30}, {INV::AMETHYST, 40}, {INV::DIAMOND, 40}},
        1,
        1,
        0,
        0,
        CRAFT::SHOVEL_REIDITE,
        INV::SHOVEL_REIDITE,
        1.0f/90.0f,
        CATEGORY::TOOLS
     },

	{
        {{INV::WOOD, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WATERING_CAN,
        INV::WATERING_CAN,
        1.0f/5.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::WATERING_CAN, 1}},
        0, 
        0, 
        1, 
        0,
        CRAFT::WATERING_CAN_FULL,
        INV::WATERING_CAN_FULL,
        1.0f/5.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::WOOD, 100}, {INV::STONE, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PITCHFORK,
        INV::PITCHFORK,
        1.0f/10.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::PITCHFORK, 1}, {INV::PITCHFORK_PART, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PITCHFORK2,
        INV::PITCHFORK2,
        1.0f/60.0f,
        CATEGORY::TOOLS
     },

	{
        {{INV::PAPER, 4}, {INV::CORD, 4}, {INV::FUR_WOLF, 4}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BOOK,
        INV::BOOK,
        1.0f/15.0f,
        CATEGORY::TOOLS
     },

	{
        {{INV::WOOD, 40}},
        0, 
        0, 
        0, 
        0,
        CRAFT::WOOD_SPEAR,
        INV::WOOD_SPEAR,
        1.0f/5.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::WOOD_SPEAR, 1}, {INV::WOOD, 60}, {INV::STONE, 10}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SPEAR,
        INV::SPEAR,
        1.0f/10.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::WOOD, 80}, {INV::GOLD, 30}, {INV::STONE, 30}, {INV::SPEAR, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_SPEAR,
        INV::GOLD_SPEAR,
        1.0f/20.0f,
        CATEGORY::WEAPONS
    },
	{
        {{INV::WOOD, 200}, {INV::DIAMOND, 40}, {INV::GOLD, 60}, {INV::GOLD_SPEAR, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_SPEAR,
        INV::DIAMOND_SPEAR,
        1.0f/30.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::AMETHYST, 40}, {INV::DIAMOND, 80}, {INV::GOLD, 90}, {INV::DIAMOND_SPEAR, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_SPEAR,
        INV::AMETHYST_SPEAR,
        1.0f/60.0f,
        CATEGORY::WEAPONS 
    },
	// Рейдитовое копьё: как в handshake оригинала, normal mode (владелец, 2026-11-22, debug/original_handshake_server_response.json,
	// id 61): верстак и огонь, 80 с. Редактор — старый (90 с, 40 рейдита, 90 алмазов, без огня); остальные рецепты — как были (владелец)
	{
        {{INV::REIDITE, 30}, {INV::AMETHYST, 80}, {INV::DIAMOND, 100}, {INV::AMETHYST_SPEAR, 1}},
        1, 
        1, 
        0, 
        0,
        CRAFT::REIDITE_SPEAR,
        INV::REIDITE_SPEAR,
        1.0f/80.0f,
        CATEGORY::WEAPONS
     },
	// Изумрудное копьё: состав, верстак и вода — владелец; время 90 с — handshake оригинала (id 110 меч, 19 копьё, 37 шлем; 2026-11-22), сошлось целиком
	{
        {{INV::EMERALD, 30}, {INV::REIDITE, 50}, {INV::AMETHYST, 50}, {INV::REIDITE_SPEAR, 1}},
        1,
        0,
        1,
        0,
        CRAFT::EMERALD_SPEAR,
        INV::EMERALD_SPEAR,
        1.0f/90.0f,
        CATEGORY::WEAPONS
     },
	{   // аквамариновое копьё — только sea farm (владелец; handshake sea farm оригинала: шлем + 1 изумруд, верстак, огонь, вода, 50 с)
        {{INV::AQUAMARINE_HELMET, 1}, {INV::EMERALD, 1}},
        1,
        1,
        1,
        0,
        CRAFT::AQUAMARINE_SPEAR,
        INV::AQUAMARINE_SPEAR,
        1.0f/50.0f,
        CATEGORY::WEAPONS,
        MODE_BIT_SEAFARM
     },

	// Топоры (редактор: recipes; верстак, без огня и воды). Деревянный — без верстака (владелец, 2026-11-27; у оригинала с ним)
	{
        {{INV::WOOD, 40}},
        0,
        0,
        0,
        0,
        CRAFT::WOOD_AXE,
        INV::WOOD_AXE,
        1.0f/5.0f,
        CATEGORY::WEAPONS
     },
	{
        {{INV::WOOD_AXE, 1}, {INV::STONE, 40}, {INV::WOOD, 50}},
        1,
        0,
        0,
        0,
        CRAFT::STONE_AXE,
        INV::STONE_AXE,
        1.0f/10.0f,
        CATEGORY::WEAPONS
     },
	{
        {{INV::STONE_AXE, 1}, {INV::GOLD, 40}, {INV::STONE, 50}, {INV::WOOD, 60}},
        1,
        0,
        0,
        0,
        CRAFT::GOLD_AXE,
        INV::GOLD_AXE,
        1.0f/20.0f,
        CATEGORY::WEAPONS
     },
	{
        {{INV::GOLD_AXE, 1}, {INV::DIAMOND, 40}, {INV::GOLD, 70}, {INV::STONE, 80}},
        1,
        0,
        0,
        0,
        CRAFT::DIAMOND_AXE,
        INV::DIAMOND_AXE,
        1.0f/30.0f,
        CATEGORY::WEAPONS
     },
	{
        {{INV::DIAMOND_AXE, 1}, {INV::AMETHYST, 40}, {INV::DIAMOND, 70}, {INV::GOLD, 110}},
        1,
        0,
        0,
        0,
        CRAFT::AMETHYST_AXE,
        INV::AMETHYST_AXE,
        1.0f/60.0f,
        CATEGORY::WEAPONS
     },
	{
        {{INV::AMETHYST_AXE, 1}, {INV::REIDITE, 50}, {INV::AMETHYST, 80}, {INV::DIAMOND, 110}},
        1,
        0,
        0,
        0,
        CRAFT::REIDITE_AXE,
        INV::REIDITE_AXE,
        1.0f/90.0f,
        CATEGORY::WEAPONS
     },
	{
        {{INV::BLUE_CORD, 20}, {INV::DRAGON_ORB, 1}, {INV::AMETHYST, 100}, {INV::DRAGON_HEART, 3}},
        1, 
        1, 
        1, 
        0,
        CRAFT::DRAGON_SPEAR,
        INV::DRAGON_SPEAR,
        1.0f/120.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::DRAGON_SPEAR, 1}, {INV::LAVA_ORB, 1}, {INV::REIDITE, 100}, {INV::LAVA_HEART, 2}},
        1, 
        1, 
        1, 
        0,
        CRAFT::LAVA_SPEAR,
        INV::LAVA_SPEAR,
        1.0f/200.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::WOOD_SPEAR, 1}, {INV::CRAB_LOOT, 5}, {INV::CORD, 6}},
        1, 
        0, 
        0, 
        0,
        CRAFT::CRAB_SPEAR,
        INV::CRAB_SPEAR,
        1.0f/30.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::WOOD, 30}},
        0, 
        0, 
        0, 
        0,
        CRAFT::SWORD_WOOD,
        INV::SWORD_WOOD,
        1.0f/5.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::WOOD, 50}, {INV::STONE, 25}, {INV::SWORD_WOOD, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SWORD,
        INV::SWORD,
        1.0f/10.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::WOOD, 60}, {INV::GOLD, 40}, {INV::STONE, 50}, {INV::SWORD, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SWORD_GOLD,
        INV::SWORD_GOLD,
        1.0f/20.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::DIAMOND, 40}, {INV::GOLD, 60}, {INV::STONE, 80}, {INV::SWORD_GOLD, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SWORD_DIAMOND,
        INV::SWORD_DIAMOND,
        1.0f/30.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::DIAMOND, 60}, {INV::GOLD, 100}, {INV::AMETHYST, 40}, {INV::SWORD_DIAMOND, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SWORD_AMETHYST,
        INV::SWORD_AMETHYST,
        1.0f/60.0f,
        CATEGORY::WEAPONS 
    },
	// Рейдитовый меч: как в handshake оригинала, normal mode (владелец, 2026-11-22, debug/original_handshake_server_response.json,
	// id 28): верстак и огонь, 80 с. Редактор — старый (90 с, 80 аметистов, без огня); остальные рецепты — как были (владелец)
	{
        {{INV::DIAMOND, 100}, {INV::AMETHYST, 60}, {INV::REIDITE, 40}, {INV::SWORD_AMETHYST, 1}},
        1, 
        1, 
        0, 
        0,
        CRAFT::REIDITE_SWORD,
        INV::REIDITE_SWORD,
        1.0f/80.0f,
        CATEGORY::WEAPONS
     },
	// Изумрудный меч: состав, верстак и вода — владелец; время 90 с — handshake оригинала (id 110 меч, 19 копьё, 37 шлем; 2026-11-22), сошлось целиком
	{
        {{INV::EMERALD, 40}, {INV::REIDITE, 40}, {INV::AMETHYST, 50}, {INV::REIDITE_SWORD, 1}},
        1,
        0,
        1,
        0,
        CRAFT::EMERALD_SWORD,
        INV::EMERALD_SWORD,
        1.0f/90.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::PLANT, 3}},
        0, 
        1, 
        0, 
        0,
        CRAFT::SEED,
        INV::SEED,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::WILD_WHEAT, 3}},
        0, 
        1, 
        0, 
        0,
        CRAFT::WHEAT_SEED,
        INV::WHEAT_SEED,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::PUMPKIN, 8}},
        0, 
        1, 
        0, 
        0,
        CRAFT::PUMPKIN_SEED,
        INV::PUMPKIN_SEED,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::GARLIC, 8}},
        0, 
        1, 
        0, 
        0,
        CRAFT::GARLIC_SEED,
        INV::GARLIC_SEED,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::THORNBUSH, 8}},
        0, 
        1, 
        0, 
        0,
        CRAFT::THORNBUSH_SEED,
        INV::THORNBUSH_SEED,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::CARROT, 8}},
        0, 
        1, 
        0, 
        0,
        CRAFT::CARROT_SEED,
        INV::CARROT_SEED,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::TOMATO, 8}},
        0, 
        1, 
        0, 
        0,
        CRAFT::TOMATO_SEED,
        INV::TOMATO_SEED,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::WATERMELON, 16}},
        0, 
        1, 
        0, 
        0,
        CRAFT::WATERMELON_SEED,
        INV::WATERMELON_SEED,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::ALOE_VERA, 16}},
        0, 
        1, 
        0, 
        0,
        CRAFT::ALOE_VERA_SEED,
        INV::ALOE_VERA_SEED,
        1.0f/5.0f,
        CATEGORY::FOODS
     },

	{
        {{INV::MEAT, 1}},
        0, 
        1, 
        0, 
        0,
        CRAFT::COOKED_MEAT,
        INV::COOKED_MEAT,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::FOODFISH, 1}},
        0, 
        1, 
        0, 
        0,
        CRAFT::FOODFISH_COOKED,
        INV::FOODFISH_COOKED,
        1.0f/3.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::FLOUR,3}},
        0, 
        1, 
        0, 
        0,
        CRAFT::BREAD,
        INV::BREAD,
        1.0f/3.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::FLOUR, 3}, {INV::PLANT, 1}},
        0, 
        1, 
        0, 
        0,
        CRAFT::COOKIE,
        INV::COOKIE,
        1.0f/3.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::FLOUR, 5}, {INV::PLANT, 2}, {INV::ICE, 2}},
        0, 
        1, 
        0, 
        0,
        CRAFT::CAKE,
        INV::CAKE,
        1.0f/5.0f,
        CATEGORY::FOODS
     },

	{
        {{INV::CORD, 2}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BANDAGE,
        INV::BANDAGE,
        1.0f/5.0f,
        CATEGORY::UTILS
     },

	{
        {{INV::WOOD, 20}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WALL,
        INV::WALL,
        1.0f/5.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::WALL, 1}, {INV::STONE, 17}},
        1, 
        0, 
        0, 
        0,
        CRAFT::STONE_WALL,
        INV::STONE_WALL,
        1.0f/5.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::STONE_WALL, 1}, {INV::GOLD, 14}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_WALL,
        INV::GOLD_WALL,
        1.0f/5.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::GOLD_WALL, 1}, {INV::DIAMOND, 11}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_WALL,
        INV::DIAMOND_WALL,
        1.0f/5.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::DIAMOND_WALL, 1}, {INV::AMETHYST, 8}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_WALL,
        INV::AMETHYST_WALL,
        1.0f/5.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::AMETHYST_WALL, 1}, {INV::REIDITE, 5}},
        1, 
        0, 
        0, 
        0,
        CRAFT::REIDITE_WALL,
        INV::REIDITE_WALL,
        1.0f/5.0f,
        CATEGORY::BASES
     },

	{
        {{INV::WOOD, 30}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WOOD_DOOR,
        INV::WOOD_DOOR,
        1.0f/8.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::WOOD_DOOR, 1}, {INV::STONE, 27}},
        1, 
        0, 
        0, 
        0,
        CRAFT::STONE_DOOR,
        INV::STONE_DOOR,
        1.0f/8.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::STONE_DOOR, 1}, {INV::GOLD, 24}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_DOOR,
        INV::GOLD_DOOR,
        1.0f/8.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::GOLD_DOOR, 1}, {INV::DIAMOND, 21}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_DOOR,
        INV::DIAMOND_DOOR,
        1.0f/8.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::DIAMOND_DOOR, 1}, {INV::AMETHYST, 18}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_DOOR,
        INV::AMETHYST_DOOR,
        1.0f/8.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::AMETHYST_DOOR, 1}, {INV::REIDITE, 15}},
        1, 
        0, 
        0, 
        0,
        CRAFT::REIDITE_DOOR,
        INV::REIDITE_DOOR,
        1.0f/8.0f,
        CATEGORY::BASES
     },

	{
        {{INV::WALL, 1}, {INV::WOOD, 40}, {INV::STONE, 30}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SPIKE,
        INV::SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::STONE_WALL, 1}, {INV::STONE, 70}},
        1, 
        0, 
        0, 
        0,
        CRAFT::STONE_SPIKE,
        INV::STONE_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::GOLD_WALL, 1}, {INV::GOLD, 40}, {INV::STONE, 30}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_SPIKE,
        INV::GOLD_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::DIAMOND_WALL, 1}, {INV::DIAMOND, 40}, {INV::STONE, 30}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_SPIKE,
        INV::DIAMOND_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::AMETHYST_WALL, 1}, {INV::AMETHYST, 40}, {INV::STONE, 30}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_SPIKE,
        INV::AMETHYST_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::REIDITE_WALL, 1}, {INV::REIDITE, 40}, {INV::GOLD, 30}},
        1, 
        0, 
        0, 
        0,
        CRAFT::REIDITE_SPIKE,
        INV::REIDITE_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES
     },

	{
        {{INV::WOOD_DOOR, 1}, {INV::WOOD, 80}, {INV::STONE, 60}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WOOD_DOOR_SPIKE,
        INV::WOOD_DOOR_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::STONE_DOOR, 1}, {INV::STONE, 140}},
        1, 
        0, 
        0, 
        0,
        CRAFT::STONE_DOOR_SPIKE,
        INV::STONE_DOOR_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::GOLD_DOOR, 1}, {INV::GOLD, 80}, {INV::STONE, 60}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_DOOR_SPIKE,
        INV::GOLD_DOOR_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::DIAMOND_DOOR, 1}, {INV::DIAMOND, 80}, {INV::STONE, 60}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_DOOR_SPIKE,
        INV::DIAMOND_DOOR_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::AMETHYST_DOOR, 1}, {INV::AMETHYST, 80}, {INV::STONE, 60}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_DOOR_SPIKE,
        INV::AMETHYST_DOOR_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES 
    },
	{
        {{INV::REIDITE_DOOR, 1}, {INV::REIDITE, 80}, {INV::GOLD, 60}},
        1, 
        0, 
        0, 
        0,
        CRAFT::REIDITE_DOOR_SPIKE,
        INV::REIDITE_DOOR_SPIKE,
        1.0f/20.0f,
        CATEGORY::BASES
     },

	{
        {{INV::WOOD, 25}, {INV::GOLD, 2}},
        1, 
        0, 
        0, 
        0,
        CRAFT::CHEST,
        INV::CHEST,
        1.0f/5.0f,
        CATEGORY::UTILS
     },

	{
        {{INV::PAPER, 1}, {INV::FUR, 1}, {INV::CORD, 2}},
        1, 
        0, 
        0, 
        0,
        CRAFT::EXPLORER_HAT,
        INV::EXPLORER_HAT,
        1.0f/5.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::PAPER, 5}, {INV::PENGUIN_FEATHER, 20}, {INV::BLUE_CORD, 5}, {INV::FUR, 5}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PIRATE_HAT,
        INV::PIRATE_HAT,
        1.0f/30.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::PILOT_GLASSES, 1}, {INV::HAWK_FEATHER, 8}, {INV::VULTURE_FEATHER, 8}, {INV::PENGUIN_FEATHER, 8}, {INV::CORD, 6}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PILOT_HELMET,
        INV::PILOT_HELMET,
        1.0f/60.0f,
        CATEGORY::CLOTHES
     },

	{
        {{INV::FUR, 1}, {INV::CORD, 2}},
        1, 
        0, 
        0, 
        0,
        CRAFT::EARMUFFS,
        INV::EARMUFFS,
        1.0f/5.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::EARMUFFS, 1}, {INV::FUR_WOLF, 5}, {INV::CORD, 4}},
        1, 
        0, 
        0, 
        0,
        CRAFT::COAT,
        INV::COAT,
        1.0f/12.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::COAT, 1}, {INV::FUR_WINTER, 5}, {INV::BLUE_CORD, 4}},
        1, 
        0, 
        0, 
        0,
        CRAFT::CAP_SCARF,
        INV::CAP_SCARF,
        1.0f/30.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::CAP_SCARF, 1}, {INV::FUR_WINTER, 5}, {INV::FUR_MAMMOTH, 10}, {INV::BLUE_CORD, 4}},
        1, 
        0, 
        0, 
        0,
        CRAFT::FUR_HAT,
        INV::FUR_HAT,
        1.0f/50.0f,
        CATEGORY::CLOTHES
     },

	{
        {{INV::WOOD, 50}},
        0, 
        0, 
        0, 
        0,
        CRAFT::WOOD_HELMET,
        INV::WOOD_HELMET,
        1.0f/5.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::STONE, 75}, {INV::WOOD, 75}, {INV::WOOD_HELMET, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::STONE_HELMET,
        INV::STONE_HELMET,
        1.0f/10.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::STONE, 90}, {INV::WOOD, 90}, {INV::GOLD, 90}, {INV::STONE_HELMET, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_HELMET,
        INV::GOLD_HELMET,
        1.0f/20.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::STONE, 100}, {INV::GOLD, 100}, {INV::DIAMOND, 100}, {INV::GOLD_HELMET, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_HELMET,
        INV::DIAMOND_HELMET,
        1.0f/30.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::AMETHYST, 80}, {INV::GOLD, 150}, {INV::DIAMOND, 120}, {INV::DIAMOND_HELMET, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_HELMET,
        INV::AMETHYST_HELMET,
        1.0f/60.0f,
        CATEGORY::CLOTHES 
    },
	// Рейдитовый шлем: как в handshake оригинала, normal mode (владелец, 2026-11-22, debug/original_handshake_server_response.json,
	// id 71): верстак и огонь, 80 с. Редактор — старый (90 с, 150 алмазов, 120 аметистов); остальные рецепты — как были (владелец)
	{
        {{INV::REIDITE, 80}, {INV::DIAMOND, 120}, {INV::AMETHYST, 100}, {INV::AMETHYST_HELMET, 1}},
        1, 
        1, 
        0, 
        0,
        CRAFT::REIDITE_HELMET,
        INV::REIDITE_HELMET,
        1.0f/80.0f,
        CATEGORY::CLOTHES
     },
	// Изумрудный шлем: состав, верстак и вода — владелец; время 90 с — handshake оригинала (id 110 меч, 19 копьё, 37 шлем; 2026-11-22), сошлось целиком (огонь не нужен)
	{
        {{INV::EMERALD, 60}, {INV::REIDITE, 60}, {INV::AMETHYST, 60}, {INV::REIDITE_HELMET, 1}},
        1,
        0,
        1,
        0,
        CRAFT::EMERALD_HELMET,
        INV::EMERALD_HELMET,
        1.0f/90.0f,
        CATEGORY::CLOTHES
     },
	{   // аквамариновый шлем — только sea farm (владелец; handshake sea farm: меч + 1 изумруд, верстак и огонь, 50 с)
        {{INV::AQUAMARINE_SWORD, 1}, {INV::EMERALD, 1}},
        1,
        1,
        0,
        0,
        CRAFT::AQUAMARINE_HELMET,
        INV::AQUAMARINE_HELMET,
        1.0f/50.0f,
        CATEGORY::CLOTHES,
        MODE_BIT_SEAFARM
     },

	{
        {{INV::SCALES, 2}, {INV::DIAMOND, 40}, {INV::CORD, 4}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DIVING_MASK,
        INV::DIVING_MASK,
        1.0f/20.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::DIVING_MASK, 1}, {INV::GOLD, 80}, {INV::KRAKEN_SKIN, 1}, {INV::AMETHYST, 20}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SUPER_DIVING_SUIT,
        INV::SUPER_DIVING_SUIT,
        1.0f/90.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::FLAME, 5}, {INV::DIAMOND, 50}, {INV::BLUE_CORD, 5}},
        1, 
        1, 
        0, 
        0,
        CRAFT::DIAMOND_PROTECTION,
        INV::DIAMOND_PROTECTION,
        1.0f/20.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::DIAMOND_PROTECTION, 1}, {INV::FLAME, 10}, {INV::AMETHYST, 50}},
        1, 
        1, 
        0, 
        0,
        CRAFT::AMETHYST_PROTECTION,
        INV::AMETHYST_PROTECTION,
        1.0f/60.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::AMETHYST_PROTECTION, 1}, {INV::FLAME, 15}, {INV::AMETHYST, 50}, {INV::REIDITE, 50}},
        1, 
        1, 
        0, 
        0,
        CRAFT::REIDITE_PROTECTION,
        INV::REIDITE_PROTECTION,
        1.0f/90.0f,
        CATEGORY::CLOTHES
     },

	{
        {{INV::CORD, 4}, {INV::FUR_BOAR, 2}},
        1, 
        0, 
        0, 
        0,
        CRAFT::TURBAN1,
        INV::TURBAN1,
        1.0f/15.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::TURBAN1, 1}, {INV::CORD, 6}, {INV::FUR_BOAR, 4}, {INV::VULTURE_FEATHER, 12}, {INV::PENGUIN_FEATHER, 4}},
        1, 
        0, 
        0, 
        0,
        CRAFT::TURBAN2,
        INV::TURBAN2,
        1.0f/150.0f,
        CATEGORY::CLOTHES
     },

	{
        {{INV::CORD, 6}, {INV::FUR_WOLF, 5}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BAG,
        INV::BAG,
        1.0f/15.0f,
        CATEGORY::CLOTHES
     },

	{
        {{INV::WOOD, 20}},
        0, 
        1, 
        0, 
        0,
        CRAFT::PAPER,
        INV::PAPER,
        1.0f/3.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::DIAMOND, 1}, {INV::CORD, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BLUE_CORD,
        INV::BLUE_CORD,
        1.0f/3.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::GOLD, 10}},
        1, 
        0, 
        0, 
        0,
        CRAFT::LOCK,
        INV::LOCK,
        1.0f/5.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::GOLD, 250}},
        1, 
        0, 
        0, 
        0,
        CRAFT::LOCKPICK,
        INV::LOCKPICK,
        1.0f/60.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::TOTEM,
        INV::TOTEM,
        1.0f/10.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 15}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BRIDGE,
        INV::BRIDGE,
        1.0f/5.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 30}},
        1, 
        0, 
        0, 
        0,
        CRAFT::ROOF,
        INV::ROOF,
        1.0f/5.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 120}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WOOD_TOWER,
        INV::WOOD_TOWER,
        1.0f/15.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 20}, {INV::GROUND, 15}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PLOT,
        INV::PLOT,
        1.0f/5.0f,
        CATEGORY::UTILS
     },

	{
        {{INV::SAND, 25}},
        1, 
        1, 
        0, 
        0,
        CRAFT::BOTTLE_EMPTY,
        INV::BOTTLE_EMPTY,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::BOTTLE_EMPTY, 1}},
        0, 
        0, 
        1, 
        0,
        CRAFT::BOTTLE_FULL,
        INV::BOTTLE_FULL,
        1.0f/5.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::ICE, 20}, {INV::BOTTLE_EMPTY, 1}},
        0, 
        1, 
        0, 
        0,
        CRAFT::BOTTLE_FULL_2,
        INV::BOTTLE_FULL,
        1.0f/10.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::BOTTLE_EMPTY, 1}},
        0, 
        0, 
        0, 
        1,
        CRAFT::BOTTLE_FULL_3,
        INV::BOTTLE_FULL,
        1.0f/3.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::WOOD, 60}, {INV::STONE, 20}, {INV::CORD, 2}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WINDMILL,
        INV::WINDMILL,
        1.0f/10.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::DIAMOND, 40}, {INV::STONE, 45}},
        1, 
        0, 
        0, 
        0,
        CRAFT::RESURRECTION,
        INV::RESURRECTION,
        1.0f/20.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::RESURRECTION, 1}, {INV::EMERALD, 40}, {INV::SANDWORM_JUICE, 1}},
        1, 
        1, 
        1, 
        0,
        CRAFT::EMERALD_MACHINE,
        INV::EMERALD_MACHINE,
        1.0f/200.0f,
        CATEGORY::UTILS
     },

	{
        {{INV::WOOD, 50}, {INV::STONE, 100}},
        1, 
        0, 
        0, 
        0,
        CRAFT::EXTRACTOR_MACHINE_STONE,
        INV::EXTRACTOR_MACHINE_STONE,
        1.0f/90.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::STONE, 60}, {INV::GOLD, 120}},
        1, 
        0, 
        0, 
        0,
        CRAFT::EXTRACTOR_MACHINE_GOLD,
        INV::EXTRACTOR_MACHINE_GOLD,
        1.0f/90.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::GOLD, 70}, {INV::DIAMOND, 140}},
        1, 
        0, 
        0, 
        0,
        CRAFT::EXTRACTOR_MACHINE_DIAMOND,
        INV::EXTRACTOR_MACHINE_DIAMOND,
        1.0f/90.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::DIAMOND, 80}, {INV::AMETHYST, 160}},
        1, 
        0, 
        0, 
        0,
        CRAFT::EXTRACTOR_MACHINE_AMETHYST,
        INV::EXTRACTOR_MACHINE_AMETHYST,
        1.0f/90.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::AMETHYST, 90}, {INV::REIDITE, 180}},
        1, 
        0, 
        0, 
        0,
        CRAFT::EXTRACTOR_MACHINE_REIDITE,
        INV::EXTRACTOR_MACHINE_REIDITE,
        1.0f/90.0f,
        CATEGORY::UTILS
     },

	{
        {{INV::STONE, 70}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SPANNER,
        INV::SPANNER,
        1.0f/10.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::STONE, 70},{INV::WOOD, 50}},
     
        1, 
        0, 
        0, 
        0,
        CRAFT::MACHETE,
        INV::MACHETE,
        1.0f/10.0f,
        CATEGORY::TOOLS 
    },
        
     
    {{{INV::WOOD, 40}, {INV::STONE, 40}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BREAD_OVEN,
        INV::BREAD_OVEN,
        1.0f/10.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::BREAD, 1}, {INV::COOKED_MEAT, 1}},
        0, 
        0, 
        0, 
        0,
        CRAFT::SANDWICH,
        INV::SANDWICH,
        1.0f/3.0f,
        CATEGORY::FOODS 
    },
	{
        {{INV::BLUE_CORD, 30}, {INV::DRAGON_CUBE, 1}, {INV::AMETHYST, 150}, {INV::DRAGON_HEART, 3}},
        1, 
        1, 
        1, 
        0,
        CRAFT::DRAGON_HELMET,
        INV::DRAGON_HELMET,
        1.0f/120.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::DRAGON_HELMET, 1}, {INV::LAVA_CUBE, 1}, {INV::REIDITE, 150}, {INV::LAVA_HEART, 2}},
        1, 
        1, 
        1, 
        0,
        CRAFT::LAVA_HELMET,
        INV::LAVA_HELMET,
        1.0f/180.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::GOLD_HELMET, 1}, {INV::CRAB_LOOT, 10}, {INV::CRAB_STICK, 10}, {INV::CORD, 10}},
        1, 
        0, 
        0, 
        0,
        CRAFT::CROWN_CRAB,
        INV::CROWN_CRAB,
        1.0f/60.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::BLUE_CORD, 20}, {INV::DRAGON_ORB, 1}, {INV::AMETHYST, 150}, {INV::DRAGON_HEART, 3}},
        1, 
        1, 
        1, 
        0,
        CRAFT::DRAGON_SWORD,
        INV::DRAGON_SWORD,
        1.0f/120.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::DRAGON_SWORD, 1}, {INV::LAVA_ORB, 1}, {INV::REIDITE, 150}, {INV::LAVA_HEART, 2}},
        1, 
        1, 
        1, 
        0,
        CRAFT::LAVA_SWORD,
        INV::LAVA_SWORD,
        1.0f/180.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::WOOD, 100}, {INV::CORD, 4}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WOOD_BOW,
        INV::WOOD_BOW,
        1.0f/20.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::WOOD, 30}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WOOD_ARROW,
        INV::WOOD_ARROW,
        1.0f/5.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::STONE, 200}, {INV::CORD, 8}, {INV::PENGUIN_FEATHER, 4}, {INV::WOOD_BOW, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::STONE_BOW,
        INV::STONE_BOW,
        1.0f/25.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::STONE, 20}, {INV::HAWK_FEATHER, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::STONE_ARROW,
        INV::STONE_ARROW,
        1.0f/5.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::GOLD, 200}, {INV::CORD, 12}, {INV::HAWK_FEATHER, 4}, {INV::PENGUIN_FEATHER, 4}, {INV::STONE_BOW, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_BOW,
        INV::GOLD_BOW,
        1.0f/30.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::GOLD, 20}, {INV::PENGUIN_FEATHER, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_ARROW,
        INV::GOLD_ARROW,
        1.0f/10.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::DIAMOND, 200}, {INV::BLUE_CORD, 10},  {INV::HAWK_FEATHER, 8}, {INV::PENGUIN_FEATHER, 8}, {INV::GOLD_BOW, 1}},
     
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_BOW,
        INV::DIAMOND_BOW,
        1.0f/35.0f,
        CATEGORY::WEAPONS 
    },
        
     
    {
        {{INV::DIAMOND, 10}, {INV::PENGUIN_FEATHER, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_ARROW,
        INV::DIAMOND_ARROW,
        1.0f/10.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::AMETHYST, 200}, {INV::BLUE_CORD, 10}, {INV::PENGUIN_FEATHER, 8}, {INV::VULTURE_FEATHER, 8}, {INV::DIAMOND_BOW, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_BOW,
        INV::AMETHYST_BOW,
        1.0f/40.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::AMETHYST, 10}, {INV::VULTURE_FEATHER, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_ARROW,
        INV::AMETHYST_ARROW,
        1.0f/15.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::REIDITE, 200}, {INV::BLUE_CORD, 10}, {INV::KRAKEN_SKIN, 1}, {INV::AMETHYST_BOW, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::REIDITE_BOW,
        INV::REIDITE_BOW,
        1.0f/45.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::REIDITE, 10}, {INV::VULTURE_FEATHER, 1}, {INV::FLAME, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::REIDITE_ARROW,
        INV::REIDITE_ARROW,
        1.0f/15.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::EMERALD, 200}, {INV::BLUE_CORD, 10}, {INV::DRAGON_ORB, 1}, {INV::REIDITE_BOW, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DRAGON_BOW,
        INV::DRAGON_BOW,
        1.0f/50.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::EMERALD, 10}, {INV::SANDWORM_JUICE, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::DRAGON_ARROW,
        INV::DRAGON_ARROW,
        1.0f/20.0f,
        CATEGORY::WEAPONS
     },


	{
        {{INV::WOOD, 100}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WOOD_SHIELD,
        INV::WOOD_SHIELD,
        1.0f/25.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::WOOD_SHIELD, 1}, {INV::STONE, 100}, {INV::WOOD, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::STONE_SHIELD,
        INV::STONE_SHIELD,
        1.0f/40.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::STONE_SHIELD, 1}, {INV::GOLD, 50}, {INV::STONE, 50}, {INV::WOOD, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::GOLD_SHIELD,
        INV::GOLD_SHIELD,
        1.0f/50.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::GOLD_SHIELD, 1}, {INV::DIAMOND, 50}, {INV::GOLD, 50},  {INV::STONE, 50}},
     
        1, 
        0, 
        0, 
        0,
        CRAFT::DIAMOND_SHIELD,
        INV::DIAMOND_SHIELD,
        1.0f/70.0f,
        CATEGORY::WEAPONS 
    },
        
     
    {
        {{INV::DIAMOND_SHIELD, 1}, {INV::AMETHYST, 50}, {INV::DIAMOND, 50}, {INV::GOLD, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::AMETHYST_SHIELD,
        INV::AMETHYST_SHIELD,
        1.0f/90.0f,
        CATEGORY::WEAPONS 
    },
	{
        {{INV::AMETHYST_SHIELD, 1}, {INV::REIDITE, 50}, {INV::AMETHYST, 50}, {INV::DIAMOND, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::REIDITE_SHIELD,
        INV::REIDITE_SHIELD,
        1.0f/120.0f,
        CATEGORY::WEAPONS
     },

	{
        {{INV::GEMME_GREEN, 1}, {INV::GOLD, 200}},
        1, 
        1, 
        1, 
        0,
        CRAFT::CROWN_GREEN,
        INV::CROWN_GREEN,
        1.0f/60.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::GEMME_ORANGE, 1}, {INV::GOLD, 200}},
        1, 
        1, 
        1, 
        0,
        CRAFT::CROWN_ORANGE,
        INV::CROWN_ORANGE,
        1.0f/60.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::GEMME_BLUE, 1}, {INV::GOLD, 200}, {INV::DRAGON_HEART, 1}},
        1, 
        1, 
        1, 
        0,
        CRAFT::CROWN_BLUE,
        INV::CROWN_BLUE,
        1.0f/60.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::FUR_WOLF, 10}, {INV::FUR, 5}, {INV::CORD, 6}},
        1, 
        0, 
        0, 
        0,
        CRAFT::HOOD,
        INV::HOOD,
        1.0f/10.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::FUR, 3}, {INV::CORD, 2}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PEASANT,
        INV::PEASANT,
        1.0f/10.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::HOOD, 1}, {INV::SPECIAL_FUR_2, 1}, {INV::FUR_WINTER, 15}, {INV::BLUE_CORD, 5}, {INV::PENGUIN_FEATHER, 8}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WINTER_HOOD,
        INV::WINTER_HOOD,
        1.0f/60.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::PEASANT, 1}, {INV::SPECIAL_FUR, 1}, {INV::FUR_WINTER, 10}, {INV::BLUE_CORD, 5}, {INV::PENGUIN_FEATHER, 8}},
        1, 
        0, 
        0, 
        0,
        CRAFT::WINTER_PEASANT,
        INV::WINTER_PEASANT,
        1.0f/60.0f,
        CATEGORY::CLOTHES 
    },
	{
        {{INV::BUCKET_EMPTY, 1}},
        0, 
        0, 
        1, 
        0,
        CRAFT::BUCKET_FULL,
        INV::BUCKET_FULL,
        1.0f/5.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::WOOD, 20}, {INV::CORD, 1}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BUCKET_EMPTY,
        INV::BUCKET_EMPTY,
        1.0f/5.0f,
        CATEGORY::TOOLS 
    },
	{
        {{INV::STONE, 100}, {INV::GROUND, 30}},
        1, 
        1, 
        0, 
        0,
        CRAFT::WELL,
        INV::WELL,
        1.0f/10.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 20}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SIGN,
        INV::SIGN,
        1.0f/5.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 100}, {INV::STONE, 50}, {INV::FUR, 5}, {INV::FUR_WOLF, 5}, {INV::CORD, 6}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BED,
        INV::BED,
        1.0f/20.0f,
        CATEGORY::UTILS
     },

	{
        {{INV::WOOD, 250}, {INV::BLUE_CORD, 10}, {INV::FUR_WINTER, 2}, {INV::SCALES, 2}},
        1, 
        0, 
        0, 
        0,
        CRAFT::BOAT,
        INV::BOAT,
        1.0f/50.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 250}, {INV::CORD, 10}, {INV::FUR_WINTER, 2}, {INV::PENGUIN_FEATHER, 8}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SLED,
        INV::SLED,
        1.0f/50.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::CORD, 10}, {INV::FUR_WOLF, 6}, {INV::FUR, 4}, {INV::SAND, 50}},
        1, 
        0, 
        0, 
        0,
        CRAFT::SADDLE,
        INV::SADDLE,
        1.0f/20.0f,
        CATEGORY::UTILS 
    },
	{
        {{INV::WOOD, 250}, {INV::CORD, 10}, {INV::PAPER, 10}, {INV::HAWK_FEATHER, 8}},
        1, 
        0, 
        0, 
        0,
        CRAFT::PLANE,
        INV::PLANE,
        1.0f/50.0f,
        CATEGORY::UTILS
     },

    // --- Sea farm: свои рецепты тех же вещей (handshake sea farm оригинала, debug/sea_farm_handshake_answer.js [25]; владелец,
    // 2026-11-25: «делать всё по handshake», кроме цветных башен). Номер крафта тот же — запись normal в sea farm прячется
    // (recipe_in_mode: есть запись MODE_BIT_SEAFARM с тем же CRAFT), клиенту новые рецепты уходят в handshake [25] (seafarm_recipes_json).
    // Записи — {ингредиенты}, верстак, огонь, вода, колодец, крафт, предмет, 1 / время, категория, режим
    { {{INV::SPEAR, 1}, {INV::CRAB_LOOT, 2}, {INV::EMERALD, 6}},             1, 0, 0, 0, CRAFT::CRAB_SPEAR,     INV::CRAB_SPEAR,     1.0f/30.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::CRAB_SPEAR, 1}, {INV::KRAKEN_SKIN, 2}, {INV::EMERALD, 8}},      1, 1, 1, 0, CRAFT::EMERALD_SPEAR,  INV::EMERALD_SPEAR,  1.0f/90.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::PIRATE_SWORD, 1}, {INV::KRAKEN_SKIN, 2}, {INV::EMERALD, 12}},   1, 1, 0, 0, CRAFT::EMERALD_SWORD,  INV::EMERALD_SWORD,  1.0f/90.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::STONE_HELMET, 1}, {INV::CRAB_LOOT, 4}, {INV::EMERALD, 6}},      1, 0, 0, 0, CRAFT::CROWN_CRAB,     INV::CROWN_CRAB,     1.0f/30.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::CROWN_CRAB, 1}, {INV::KRAKEN_SKIN, 4}, {INV::EMERALD, 6}},      1, 1, 0, 0, CRAFT::EMERALD_HELMET, INV::EMERALD_HELMET, 1.0f/90.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::REIDITE_SHIELD, 1}, {INV::EMERALD, 2}, {INV::KRAKEN_SKIN, 1}},  1, 1, 0, 0, CRAFT::EMERALD_SHIELD, INV::EMERALD_SHIELD, 1.0f/60.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::HAMMER_REIDITE, 1}, {INV::KRAKEN_SKIN, 1}, {INV::REIDITE, 60}}, 1, 1, 0, 0, CRAFT::SUPER_HAMMER,   INV::SUPER_HAMMER,   1.0f/90.0f, CATEGORY::TOOLS,   MODE_BIT_SEAFARM },
    { {{INV::PITCHFORK, 1}, {INV::WATERMELON, 1}, {INV::LOCKPICK, 1}},       1, 0, 0, 0, CRAFT::PITCHFORK2,     INV::PITCHFORK2,     1.0f/20.0f, CATEGORY::TOOLS,   MODE_BIT_SEAFARM },
    { {{INV::DIAMOND_BOW, 1}, {INV::AMETHYST, 80}, {INV::BLUE_CORD, 4}, {INV::VULTURE_FEATHER, 4}},
                                                                             1, 0, 0, 0, CRAFT::AMETHYST_BOW,   INV::AMETHYST_BOW,   1.0f/60.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::WOOD, 25}},                                                     1, 0, 0, 0, CRAFT::WOOD_ARROW,     INV::WOOD_ARROW,     1.0f/5.0f,  CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::DIAMOND, 14}, {INV::PENGUIN_FEATHER, 4}},                       1, 0, 0, 0, CRAFT::DIAMOND_ARROW,  INV::DIAMOND_ARROW,  1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FUR, 2}, {INV::PENGUIN_FEATHER, 20}, {INV::BLUE_CORD, 4}},      1, 0, 0, 0, CRAFT::PIRATE_HAT,     INV::PIRATE_HAT,     1.0f/5.0f,  CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::GEMME_ORANGE, 1}, {INV::GOLD, 100}},                            1, 1, 1, 0, CRAFT::CROWN_ORANGE,   INV::CROWN_ORANGE,   1.0f/40.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FUR, 5}, {INV::FUR_WOLF, 10}, {INV::CORD, 10}},                 1, 0, 0, 0, CRAFT::HOOD,           INV::HOOD,           1.0f/5.0f,  CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FUR, 3}, {INV::CORD, 2}},                                       1, 0, 0, 0, CRAFT::PEASANT,        INV::PEASANT,        1.0f/4.0f,  CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::PEASANT, 1}, {INV::KRAKEN_SKIN, 1}, {INV::SCALES, 2}},          1, 0, 0, 0, CRAFT::WINTER_PEASANT, INV::WINTER_PEASANT, 1.0f/20.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::PLANT, 3}},                                                     0, 1, 0, 0, CRAFT::SEED,            INV::SEED,            1.0f, CATEGORY::FOODS, MODE_BIT_SEAFARM },
    { {{INV::WILD_WHEAT, 3}},                                                0, 1, 0, 0, CRAFT::WHEAT_SEED,      INV::WHEAT_SEED,      1.0f, CATEGORY::FOODS, MODE_BIT_SEAFARM },
    { {{INV::PUMPKIN, 8}},                                                   0, 1, 0, 0, CRAFT::PUMPKIN_SEED,    INV::PUMPKIN_SEED,    1.0f, CATEGORY::FOODS, MODE_BIT_SEAFARM },
    { {{INV::GARLIC, 8}},                                                    0, 1, 0, 0, CRAFT::GARLIC_SEED,     INV::GARLIC_SEED,     1.0f, CATEGORY::FOODS, MODE_BIT_SEAFARM },
    { {{INV::THORNBUSH, 8}},                                                 0, 1, 0, 0, CRAFT::THORNBUSH_SEED,  INV::THORNBUSH_SEED,  1.0f, CATEGORY::FOODS, MODE_BIT_SEAFARM },
    { {{INV::CARROT, 8}},                                                    0, 1, 0, 0, CRAFT::CARROT_SEED,     INV::CARROT_SEED,     1.0f, CATEGORY::FOODS, MODE_BIT_SEAFARM },
    { {{INV::TOMATO, 8}},                                                    0, 1, 0, 0, CRAFT::TOMATO_SEED,     INV::TOMATO_SEED,     1.0f, CATEGORY::FOODS, MODE_BIT_SEAFARM },
    { {{INV::WATERMELON, 16}},                                               0, 1, 0, 0, CRAFT::WATERMELON_SEED, INV::WATERMELON_SEED, 1.0f, CATEGORY::FOODS, MODE_BIT_SEAFARM },
    { {{INV::WOOD, 100}, {INV::BLUE_CORD, 5}, {INV::SCALES, 2}},             1, 0, 0, 0, CRAFT::BOAT,            INV::BOAT,            1.0f/10.0f, CATEGORY::UTILS, MODE_BIT_SEAFARM },
    { {{INV::WOOD, 20}},                                                     1, 0, 0, 0, CRAFT::BRIDGE,          INV::BRIDGE,          1.0f, CATEGORY::UTILS, MODE_BIT_SEAFARM },
    { {{INV::WOOD, 25}, {INV::STONE, 6}},                                    1, 0, 0, 0, CRAFT::PLOT,            INV::PLOT,            1.0f, CATEGORY::UTILS, MODE_BIT_SEAFARM },
    { {{INV::CORD, 2}},                                                      1, 0, 0, 0, CRAFT::BANDAGE,         INV::BANDAGE,         1.0f/2.0f,  CATEGORY::UTILS, MODE_BIT_SEAFARM },
    { {{INV::WOOD, 100}, {INV::STONE, 50}, {INV::FUR, 5}, {INV::FUR_WOLF, 5}, {INV::CORD, 6}},
                                                                             1, 0, 0, 0, CRAFT::BED,             INV::BED,             1.0f, CATEGORY::UTILS, MODE_BIT_SEAFARM },
    // изумрудная машина у колодца: 7 изумрудов + сок червя (сок — за квест «100 000 очков»), 40 с
    { {{INV::EMERALD, 7}, {INV::SANDWORM_JUICE, 1}},                         1, 1, 1, 1, CRAFT::EMERALD_MACHINE, INV::EMERALD_MACHINE, 1.0f/40.0f, CATEGORY::UTILS, MODE_BIT_SEAFARM },

    // Sea farm — не крафтится: как у оригинала, ингредиент — шляпа с цветком (у оригинала предмет 160 = Flower hat), которую
    // нигде не достать; у экстракторов — ещё их ресурсы. В книге рецепт виден, скрафтить нельзя (владелец, 2026-11-25: «как в
    // оригинале»). Время — из handshake (10 с, рюкзак 1, экстракторы 40)
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::WOOD_AXE,            INV::WOOD_AXE,            1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::STONE_AXE,           INV::STONE_AXE,           1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::GOLD_AXE,            INV::GOLD_AXE,            1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::DIAMOND_AXE,         INV::DIAMOND_AXE,         1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::AMETHYST_AXE,        INV::AMETHYST_AXE,        1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::REIDITE_AXE,         INV::REIDITE_AXE,         1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::DRAGON_SWORD,        INV::DRAGON_SWORD,        1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::DRAGON_SPEAR,        INV::DRAGON_SPEAR,        1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::DRAGON_HELMET,       INV::DRAGON_HELMET,       1.0f/10.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::DRAGON_BOW,          INV::DRAGON_BOW,          1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::DRAGON_ARROW,        INV::DRAGON_ARROW,        1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::LAVA_SWORD,          INV::LAVA_SWORD,          1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::LAVA_SPEAR,          INV::LAVA_SPEAR,          1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::LAVA_HELMET,         INV::LAVA_HELMET,         1.0f/10.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::REIDITE_BOW,         INV::REIDITE_BOW,         1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::REIDITE_ARROW,       INV::REIDITE_ARROW,       1.0f/10.0f, CATEGORY::WEAPONS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::AMETHYST_PROTECTION, INV::AMETHYST_PROTECTION, 1.0f/10.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::REIDITE_PROTECTION,  INV::REIDITE_PROTECTION,  1.0f/10.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::CROWN_BLUE,          INV::CROWN_BLUE,          1.0f/10.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::WINTER_HOOD,         INV::WINTER_HOOD,         1.0f/10.0f, CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::BAG,                 INV::BAG,                 1.0f,       CATEGORY::CLOTHES, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::COOKED_MEAT,         INV::COOKED_MEAT,         1.0f/10.0f, CATEGORY::FOODS,   MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::CAKE,                INV::CAKE,                1.0f/10.0f, CATEGORY::FOODS,   MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::SANDWICH,            INV::SANDWICH,            1.0f/10.0f, CATEGORY::FOODS,   MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::SADDLE,              INV::SADDLE,              1.0f/10.0f, CATEGORY::UTILS,   MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}}, 0, 0, 0, 0, CRAFT::ALOE_VERA_SEED,      INV::ALOE_VERA_SEED,      1.0f/10.0f, CATEGORY::FOODS,   MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}, {INV::DIAMOND, 120}, {INV::GOLD, 60}},
                              0, 0, 0, 0, CRAFT::EXTRACTOR_MACHINE_DIAMOND,  INV::EXTRACTOR_MACHINE_DIAMOND,  1.0f/40.0f, CATEGORY::UTILS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}, {INV::AMETHYST, 120}, {INV::DIAMOND, 60}},
                              0, 0, 0, 0, CRAFT::EXTRACTOR_MACHINE_AMETHYST, INV::EXTRACTOR_MACHINE_AMETHYST, 1.0f/40.0f, CATEGORY::UTILS, MODE_BIT_SEAFARM },
    { {{INV::FLOWER_HAT, 1}, {INV::REIDITE, 160}, {INV::AMETHYST, 100}},
                              0, 0, 0, 0, CRAFT::EXTRACTOR_MACHINE_REIDITE,  INV::EXTRACTOR_MACHINE_REIDITE,  1.0f/40.0f, CATEGORY::UTILS, MODE_BIT_SEAFARM },
    /*
	{ r : [[INV::FUR_WOLF, 5], [INV::FUR, 2], [INV::CORD, 6], [INV::FIREFLY, 2]], w : 1, f : 0, o : 0, e : 0, id : CRAFT.WITCH, id2 : INV::WITCH, time : 1/30, t : CATEGORY::CLOTHES },
	{ r : [[INV::WOOD, 100], [INV::HAWK_FEATHER, 4], [INV::FIREFLY, 2]], w : 1, f : 0, o : 0, e : 0, id : CRAFT.WAND1, id2 : INV::WAND1, time : 1/20, t : CATEGORY::TOOLS },
	{ r : [[INV::WOOD, 100], [INV::PENGUIN_FEATHER, 4], [INV::FIREFLY, 2]], w : 1, f : 0, o : 0, e : 0, id : CRAFT.WAND2, id2 : INV::WAND2, time : 1/30, t : CATEGORY::TOOLS },
	{ r : [[INV::WOOD, 200], [INV::CORD, 6], [INV::FIREFLY, 6]], w : 1, f : 0, o : 0, e : 0, id : CRAFT.NIMBUS, id2 : INV::NIMBUS, time : 1/50, t : CATEGORY::UTILS },
	*/
};
                    // MOBS
                    //  WOLF: 67,           ------- DONE
                    //  SPIDER: 68,         ------- DONE
                    //  FOX: 69,            ------- DONE
                    //  BEAR: 70,           ------- DONE
                    //  DRAGON: 71,         ------- DONE
                    //  PIRANHA: 72,        ------- DONE
                    //  KRAKEN: 73,         ------- DONE
                    //  CRAB: 74,           ------- DONE
                    //  FLAME: 75,          ------- DONE maybe -1 or -2 pixels
                    //  LAVA_DRAGON: 76,
                    //  BOAR: 77,
                    //  CRAB_BOSS: 78,
                    //  BABY_DRAGON: 79,
                    //  BABY_LAVA: 80,
                    //  HAWK: 81,
                    //  VULTURE: 82,
                    //  SAND_WORM: 83,
                    //  BABY_MAMMOTH: 84,
                    //  MAMMOTH: 85,
                    //  PARROT: 86,         ------- DONT NEED THIS SHIT UPDATE
                    //  OCELOT: 87,         ------- DONT NEED THIS SHIT UPDATE
                    //  CROCODILE: 88,      ------- DONT NEED THIS SHIT UPDATE
                    //  GOLDEN_CHICKEN: 89, 
                    //  GOLDEN_HEN: 90,
                    //  RABBIT: 92,
                    //  TREASURE_CHEST: 93, ------- DONE
                    //  DEAD_BOX: 94,       ------- DONE BEFORE
                    //  THORNBUSH_MOB: 97,  ------- DONE BEFORE
                    //  CRATE: 98,          ------- DONE BEFORE
                    //  CHRISTMAS_CRATE: 99,------- DONE (GIFT)

inline bool is_flying_vehicle(uint16_t vehicle) {
    return vehicle == INV::BABY_DRAGON || 
           vehicle == INV::BABY_LAVA || 
           vehicle == INV::HAWK || 
           vehicle == INV::VULTURE ||
           vehicle == INV::PARROT ||
           vehicle == INV::PLANE || 
           vehicle == INV::NIMBUS;
}

// Предметы, на которые садятся (клик в инвентаре = сесть / слезть / пересесть)
inline bool is_vehicle_item(int id) {
    switch (id) {
        case INV::BOAT: case INV::SLED: case INV::NIMBUS: case INV::PLANE:
        case INV::MOUNT_BOAR: case INV::BABY_MAMMOTH: case INV::CRAB_BOSS: case INV::GOLDEN_HEN:
        case INV::BABY_DRAGON: case INV::BABY_LAVA: case INV::HAWK: case INV::VULTURE: case INV::PARROT:
            return true;
        default:
            return false;
    }
}

// inline bool is_inertial_vehicle(uint16_t vehicle) {
//     // Инерция разгона/торможения в Starve.io есть у лодки и саней
//     return vehicle == INV::BOAT || vehicle == INV::SLED;
// }
struct Radii {
    float col; // Физическая коллизия (collisionRadius / radius)
    float hit; // Боевой хитбокс (hitboxRadius / hradius)
};
struct ResourceStats {
    uint16_t drop_item;
    int16_t max_res;
};

struct StaticObject {
    float x, y;
    float col_radius;
    float hit_radius;
    uint16_t type;             // ОСТАВЛЯЕМ! Нужен для отправки клиенту и проверок построек
    
    bool is_building;          // true = стена/печь, false = природа (дерево/камень)
    uint32_t owner_pid;        // 0 = Природа, 1..99 = ID игрока-владельца
    
    int16_t health;            // Текущее ХП (постройка) ИЛИ кол-во ресурсов (природа)
    int16_t max_health;        // Максимум ХП / Максимум ресурсов
    
    int16_t resistance;        // Сопротивление (0=Дерево, 1=Камень...) - для природы
    uint16_t drop_item;        // Что падает (INV::WOOD, INV::STONE) - для природы
    bool in_regen_queue = false; // <--- ДОБАВИЛИ ФЛАГ
    uint32_t uid = 0;            // у постройки: pid * MAX_UNITS + id юнита (по нему её знает клиент)
    uint16_t fruit_id = 0;       // у куста "p": id юнита FRUIT (pid 0), ягоды над кустом. 0 = нет
};
// Структура для очереди (весит копейки)
struct RegenTask {
    int cx, cy;
    float x, y;
};

// Глобальная очередь истощенных объектов
std::vector<RegenTask> regen_queue;
// Глобальный таймер следующего тика регенерации
uint64_t next_regen_time = 0;

// Сколько ресурса в объекте (замер владельца в оригинале: бил до «пусто»). Номер — подтип с карты.
// Зимние sw / gw / dw на карте нет — как обычные. Пещерный камень cs не добывается (в оригинале 0 у всех).
ResourceStats get_resource_stats(const std::string& type, int subtype) {
    auto pick = [subtype](std::initializer_list<int> v) -> int16_t {
        if (subtype < 0 || subtype >= static_cast<int>(v.size())) return 0;
        return static_cast<int16_t>(*(v.begin() + subtype));
    };
    if (type == "t")                  return {INV::WOOD,     pick({60, 60, 45, 45, 20, 20})};
    if (type == "b")                  return {INV::WOOD,     pick({60, 60, 45, 45})};
    if (type == "f")                  return {INV::WOOD,     pick({60, 45, 30})};
    if (type == "plm")                return {INV::WOOD,     pick({30, 45, 60})};
    if (type == "s" || type == "sw")  return {INV::STONE,    pick({60, 45, 30})};
    if (type == "g" || type == "gw")  return {INV::GOLD,     pick({50, 40, 20})};
    if (type == "d" || type == "dw")  return {INV::DIAMOND,  pick({30, 20, 10})};
    if (type == "a")                  return {INV::AMETHYST, pick({30, 20, 10})};
    if (type == "re")                 return {INV::REIDITE,  pick({5, 10, 15})};
    if (type == "m")                  return {INV::EMERALD,  pick({5, 10, 15})};
    if (type == "p")                  return {INV::PLANT,    5};    // куст с ягодами
    if (type == "c")                  return {INV::CACTUS,   1};
    return {0, 0};                    // cs и остальное — ничего
}
// Сопротивление природных ресурсов
int16_t get_resource_resistance(const std::string& type) {
    // if (type == "t" || type == "b" || type == "plm" || type == "f") return 0;  // Wood
    // if (type == "s" || type == "cs" || type == "sw") return 1;                  // Stone
    // if (type == "coa") return 1;                                                // Coal
    // if (type == "cop") return 2;                                                // Copper
    // if (type == "iron") return 3;                                               // Iron
    // if (type == "g" || type == "gw") return 4;                                  // Gold
    // if (type == "topaz") return 5;                                              // Topaz
    // if (type == "d" || type == "dw") return 6;                                  // Diamond
    // if (type == "a") return 7;                                                  // Amethyst
    // if (type == "re") return 8;                                                 // Reidite
    // if (type == "emerald") return 14;                                           // Emerald
    // return 999; // Неразрушимо

    if (type == "t" || type == "b" || type == "plm" || type == "f" || type == "p" || type == "c") return 0;  // Wood
    if (type == "s" || type == "cs" || type == "sw") return 1;                  // Stone
    if (type == "g" || type == "gw") return 2;                                  // Gold
    if (type == "d" || type == "dw") return 3;                                  // Diamond
    if (type == "a") return 4;                                                  // Amethyst
    if (type == "re") return 5;                                                 // Reidite
    if (type == "m") return 5;                                                 // Emerald (замер: аметистовая кирка 1, рейдитовая 2)
    return 999; // Неразрушимо
}

// Сила сбора кирок (Harvesting Power)
constexpr int get_pickaxe_power(uint16_t item_id) {
    // switch (item_id) {
    //     case INV::PICK_WOOD:     return 2;
    //     case INV::PICK:          return 3;  // Каменная
    //     case INV::PICK_COPPER:   return 4;
    //     case INV::PICK_IRON:     return 5;
    //     case INV::PICK_GOLD:     return 6;
    //     case INV::PICK_DIAMOND:  return 8;
    //     case INV::PICK_AMETHYST: return 9;
    //     case INV::PICK_REIDITE:  return 10;
    //     default:                 return 1;  // Голые руки / Мачете
    // }
    switch (item_id) {
        case INV::HAND:          return 1;
        case INV::MACHETE:       return 1;
        case INV::PICK_WOOD:     return 2;
        case INV::PICK:          return 3;  // Каменная
        case INV::PICK_GOLD:     return 4;
        case INV::PICK_DIAMOND:  return 5;
        case INV::PICK_AMETHYST: return 6;
        case INV::PICK_REIDITE:  return 7;
        case INV::PICK_EMERALD:    return 8;   // TODO: сверить (без рецепта, на ступень выше рейдитовой)
        case INV::PICK_AQUAMARINE: return 9;
        default:                 return 0;  // Голые руки / Мачете
    }
}
bool is_combat_weapon(uint16_t id) {
    switch (id) {
        // --- МЕЧИ ---
        case INV::SWORD_WOOD:    case INV::SWORD:           case INV::SWORD_GOLD: 
        case INV::SWORD_DIAMOND: case INV::SWORD_AMETHYST:  case INV::REIDITE_SWORD: 
        case INV::PIRATE_SWORD:  case INV::DRAGON_SWORD:    case INV::LAVA_SWORD:
        case INV::EMERALD_SWORD: case INV::AQUAMARINE_SWORD:
        // --- ЛУКИ И ПОСОХИ ---
        case INV::WOOD_BOW:      case INV::STONE_BOW:       case INV::GOLD_BOW: 
        case INV::DIAMOND_BOW:   case INV::AMETHYST_BOW:    case INV::REIDITE_BOW: 
        case INV::DRAGON_BOW:    case INV::WAND1:           case INV::WAND2:
        // --- КОПЬЯ И АЛЕБАРДЫ (Топоры) ---
        case INV::WOOD_SPEAR:    case INV::SPEAR:           case INV::GOLD_SPEAR: 
        case INV::DIAMOND_SPEAR: case INV::AMETHYST_SPEAR:  case INV::REIDITE_SPEAR:  
        case INV::DRAGON_SPEAR:  case INV::LAVA_SPEAR:      case INV::CRAB_SPEAR:
        case INV::EMERALD_SPEAR: case INV::AQUAMARINE_SPEAR:
        // --- ТОПОРЫ ---
        case INV::WOOD_AXE: case INV::STONE_AXE: case INV::GOLD_AXE: case INV::DIAMOND_AXE:
        case INV::AMETHYST_AXE: case INV::REIDITE_AXE:
            return true; // Это боевое оружие — ЗАМЕДЛЯЕМ!
        
        default:
            return false; // Кирки, еда, постройки, пустые руки — НЕ ЗАМЕДЛЯЮТ
    }
}
std::vector<StaticObject*> depleted_objects;

void mark_object_for_regen(StaticObject* obj) {
    // Регенерирует только природа, и только если её еще нет в очереди
    if (!obj->is_building && !obj->in_regen_queue) {
        obj->in_regen_queue = true;
        
        int cx = static_cast<int>(obj->x / CHUNK_SIZE);
        int cy = static_cast<int>(obj->y / CHUNK_SIZE);
        
        regen_queue.push_back({cx, cy, obj->x, obj->y});
    }
}

// В главном цикле сервера считаем динамический интервал:
uint64_t get_adaptive_resource_delay(size_t current_players, size_t max_players) {
    constexpr double BASE_DELAY = 15000.0;
    constexpr double MIN_DELAY = 3000.0;
    
    if (max_players == 0) return (uint64_t)BASE_DELAY;
    
    double factor = 1.0 - ((double)current_players / (double)max_players);
    double delay = BASE_DELAY * factor;
    
    return static_cast<uint64_t>(std::max(MIN_DELAY, delay));
}
constexpr int16_t get_building_max_hp(uint16_t type) {
    switch (type) {
        // --- СТЕНЫ И ДВЕРИ ---
        case ITEM_WALL:          return 1000;
        case ITEM_WOOD_DOOR:     return 1000;
        case ITEM_STONE_WALL:    return 1500;
        case ITEM_STONE_DOOR:    return 1500;
        case ITEM_GOLD_WALL:     return 2000;
        case ITEM_GOLD_DOOR:     return 2000;
        case ITEM_DIAMOND_WALL:  return 2500;
        case ITEM_DIAMOND_DOOR:  return 2500;
        case ITEM_AMETHYST_WALL: return 3500;
        case ITEM_AMETHYST_DOOR: return 3500;
        case ITEM_REIDITE_WALL:  return 4000;
        case ITEM_REIDITE_DOOR:  return 4000;

        // --- ШИПЫ ---
        case ITEM_SPIKE:          return 150;
        case ITEM_STONE_SPIKE:    return 300;
        case ITEM_GOLD_SPIKE:     return 600;
        case ITEM_DIAMOND_SPIKE:  return 1200;
        case ITEM_AMETHYST_SPIKE: return 2400;
        case ITEM_REIDITE_SPIKE:  return 3000;

        // --- ДВЕРИ С ШИПАМИ ---
        case ITEM_WOOD_DOOR_SPIKE:     return 100;
        case ITEM_STONE_DOOR_SPIKE:    return 200;
        case ITEM_GOLD_DOOR_SPIKE:     return 400;
        case ITEM_DIAMOND_DOOR_SPIKE:  return 800;
        case ITEM_AMETHYST_DOOR_SPIKE: return 1600;
        case ITEM_REIDITE_DOOR_SPIKE:  return 2000;

        // --- ПРОЧЕЕ ---
        case ITEM_WORKBENCH: return 300;
        case ITEM_FIRE:      return 150;   // fire_life
        case ITEM_BIG_FIRE:  return 400;   // big_fire_life
        case ITEM_PLOT:      return 3500;
        case ITEM_ROOF:      return 1000;
        case ITEM_BED:       return 400;
        // В редакторе нет — замер владельца супер-молотом (95 за удар): ударов до слома → HP
        case ITEM_WOOD_TOWER:   return 1000;   // 11 ударов
        case ITEM_CHEST:        return 1000;   // 11
        case ITEM_WELL:         return 1000;
        case ITEM_FURNACE:      return 1000;   // 11
        case ITEM_EMERALD_MACHINE: return 1000;
        case ITEM_GARLAND:      return 1000;   // как крыша (бьёшь обе — ломаются одновременно)
        case ITEM_WINDMILL:     return 2000;
        case ITEM_BREAD_OVEN:   return 2000;   // 21–22
        case ITEM_EXTRACTOR_MACHINE_STONE: case ITEM_EXTRACTOR_MACHINE_GOLD: case ITEM_EXTRACTOR_MACHINE_DIAMOND:
        case ITEM_EXTRACTOR_MACHINE_AMETHYST: case ITEM_EXTRACTOR_MACHINE_REIDITE:
            return 2000;
        case ITEM_BRIDGE:       return 500;    // 6
        case ITEM_TOTEM:        return 300;    // 4, «ровно 300»
        case ITEM_SIGN:         return 200;
        case ITEM_RESURRECTION: return 200;
        case ITEM_CRATE:     return 30;
        case ITEM_DEAD_BOX:  return 300;   // ящик смерти

        // Растения: прочность из описаний клиента (LANG) — верно (владелец, 2026-11-21)
        case ITEM_SEED:       case ITEM_WHEAT_SEED:  case ITEM_PUMPKIN_SEED: case ITEM_GARLIC_SEED:
        case ITEM_CARROT_SEED: case ITEM_TOMATO_SEED: case ITEM_ALOE_VERA_SEED:
            return 700;
        case ITEM_WATERMELON_SEED: return 400;
        case ITEM_THORNBUSH_SEED:  return 1000;
        default:             return 1000; // Резервный дефолт
    }
}
// Молот по постройке материала выше своего — «LEAST VS BUILDINGS» редактора (`*_hammer_building_min_damage`).
// Замер (debug/break.txt, стены и рейдитовый шип, 6 молотов): полный урон по своему материалу и ниже, по материалу
// выше — меньший: каменный — полный по дереву и камню, 5 с золота; золотой — 10 с алмаза; алмазный — 20 с аметиста;
// аметистовый — 40 по рейдиту; рейдитовый и супер — везде полный. Т. е. tool_tier <= tier постройки − 2.
// (Описание молотов в клиенте — «каменный слабее по алмазу и аметисту» — устарело: по золоту тоже 5.)
constexpr int hammer_least_damage(int tool_tier) {
    switch (tool_tier) {
        case 1:  return 5;    // каменный
        case 2:  return 10;   // золотой
        case 3:  return 20;   // алмазный
        case 4:  return 40;   // аметистовый
        case 5:  return 70;   // рейдитовый
        default: return 95;   // супер
    }
}
constexpr int get_building_tier(uint16_t type) {
    switch (type) {
        // --- СТЕНЫ ---
        case ITEM_WALL:           return 1;
        case ITEM_STONE_WALL:     return 2;
        case ITEM_GOLD_WALL:      return 3;
        case ITEM_DIAMOND_WALL:   return 4;
        case ITEM_AMETHYST_WALL:  return 5;
        case ITEM_REIDITE_WALL:   return 6;

        // --- ШИПЫ ---
        case ITEM_SPIKE:          return 1;
        case ITEM_STONE_SPIKE:    return 2;
        case ITEM_GOLD_SPIKE:     return 3;
        case ITEM_DIAMOND_SPIKE:  return 4;
        case ITEM_AMETHYST_SPIKE: return 5;
        case ITEM_REIDITE_SPIKE:  return 6;
        
        // --- ДВЕРИ ---
        case ITEM_WOOD_DOOR:      return 1; // Дерево
        case ITEM_STONE_DOOR:     return 2; // Камень
        case ITEM_GOLD_DOOR:      return 3; // Золото
        case ITEM_DIAMOND_DOOR:   return 4; // Алмаз
        case ITEM_AMETHYST_DOOR:  return 5; // Аметист
        case ITEM_REIDITE_DOOR:   return 6; // Рейдит

        // --- ДВЕРИ С ШИПАМИ ---
        case ITEM_WOOD_DOOR_SPIKE:     return 1;
        case ITEM_STONE_DOOR_SPIKE:    return 2;
        case ITEM_GOLD_DOOR_SPIKE:     return 3;
        case ITEM_DIAMOND_DOOR_SPIKE:  return 4;
        case ITEM_AMETHYST_DOOR_SPIKE: return 5;
        case ITEM_REIDITE_DOOR_SPIKE:  return 6;

        // --- ОСТАЛЬНОЕ ---
        // Владелец: колодец, печь, хлебная печь, камень воскрешения, изумрудная машина и все экстракторы — камень
        // (у экстракторов HP одно, каменный молот ломает любой одинаково)
        case ITEM_WELL:          case ITEM_FURNACE:      case ITEM_BREAD_OVEN:
        case ITEM_RESURRECTION:  case ITEM_EMERALD_MACHINE:
        case ITEM_EXTRACTOR_MACHINE_STONE:   case ITEM_EXTRACTOR_MACHINE_GOLD:  case ITEM_EXTRACTOR_MACHINE_DIAMOND:
        case ITEM_EXTRACTOR_MACHINE_AMETHYST: case ITEM_EXTRACTOR_MACHINE_REIDITE:
            return 2;

        default: return 1;   // дерево
    }
}
// Не молотом (меч, копьё, кирка, рука…) — только эти; остальное ломают лишь молоты и мобы (владелец: даже рейдитовым
// мечом или киркой каменную постройку не поцарапать; сундук, мельница, мост, крыша, гирлянда, грядка — тоже нет)
constexpr bool non_hammer_breaks(uint16_t type) {
    switch (type) {
        case ITEM_WALL: case ITEM_WOOD_DOOR: case ITEM_SPIKE: case ITEM_WOOD_DOOR_SPIKE:
        case ITEM_WORKBENCH: case ITEM_FIRE: case ITEM_BIG_FIRE:
        case ITEM_TOTEM: case ITEM_BED:
        case ITEM_SEED: case ITEM_WHEAT_SEED: case ITEM_PUMPKIN_SEED: case ITEM_GARLIC_SEED: case ITEM_CARROT_SEED:
        case ITEM_TOMATO_SEED: case ITEM_WATERMELON_SEED: case ITEM_THORNBUSH_SEED: case ITEM_ALOE_VERA_SEED:
            return true;
        default:
            return false;   // табличка и деревянная башня — только молот и мобы (владелец)
    }
}
Radii get_unit_radii(uint16_t type) {
    switch (type) {
        // --- МАШИНЫ И ЭКСТРАКТОРЫ ---
        case ITEM_EXTRACTOR_MACHINE_STONE:      case ITEM_EXTRACTOR_MACHINE_GOLD:
        case ITEM_EXTRACTOR_MACHINE_DIAMOND:    case ITEM_EXTRACTOR_MACHINE_AMETHYST:
        case ITEM_EXTRACTOR_MACHINE_REIDITE:    // case ITEM_EXTRACTOR_MACHINE_AQUAMARINE: // new update
        // case ITEM_EXTRACTOR_MACHINE_COAL:       // case ITEM_EXTRACTOR_MACHINE_EMERALD: // new update
        // case ITEM_EXTRACTOR_MACHINE_RUBY:       // case ITEM_EXTRACTOR_MACHINE_SAPPHIRE:// new update
        // case ITEM_EXTRACTOR_MACHINE_COPPER:     // case ITEM_EXTRACTOR_MACHINE_JADE:    // new update
        // case ITEM_EXTRACTOR_MACHINE_IRON:       // case ITEM_EXTRACTOR_MACHINE_TOPAZ:   // new update
            return {45.0f, 60.0f};

        // --- СТЕНЫ, ДВЕРИ, ПЕЧИ И КОЛОДЕЦ ---
        case ITEM_WALL:             case ITEM_STONE_WALL:
        case ITEM_GOLD_WALL:        case ITEM_DIAMOND_WALL:
        case ITEM_AMETHYST_WALL:    case ITEM_REIDITE_WALL:
        case ITEM_WOOD_DOOR:        case ITEM_STONE_DOOR:
        case ITEM_GOLD_DOOR:        case ITEM_DIAMOND_DOOR:
        case ITEM_AMETHYST_DOOR:    case ITEM_REIDITE_DOOR:
        case ITEM_FURNACE:          case ITEM_WINDMILL:
        case ITEM_BREAD_OVEN:       case ITEM_TOTEM:
        case ITEM_WELL:             // ИСПРАВЛЕНО: У колодца есть коллизия 45
            return {45.0f, 55.0f};

        // --- МАШИНЫ С ВОСКРЕШЕНИЕМ ---
        case ITEM_RESURRECTION:
        case ITEM_EMERALD_MACHINE:
            return {40.0f, 45.0f};

        // --- ВЕРСТАК ---
        case ITEM_WORKBENCH:
            return {35.0f, 35.0f};

        // --- ШИПЫ ---
        case ITEM_SPIKE:            case ITEM_STONE_SPIKE:
        case ITEM_GOLD_SPIKE:       case ITEM_DIAMOND_SPIKE:
        case ITEM_AMETHYST_SPIKE:   case ITEM_REIDITE_SPIKE:
            return {35.0f, 40.0f};

        // --- ДВЕРИ С ШИПАМИ ---
        case ITEM_REIDITE_DOOR_SPIKE:   case ITEM_AMETHYST_DOOR_SPIKE:
        case ITEM_DIAMOND_DOOR_SPIKE:   case ITEM_GOLD_DOOR_SPIKE:
        case ITEM_STONE_DOOR_SPIKE:     case ITEM_WOOD_DOOR_SPIKE:
            return {35.0f, 55.0f};

        // --- ИГРОКИ И СУНДУКИ ---
        case ITEM_PLAYERS:
            return {25.0f, 25.0f};
        case ITEM_CHEST:
            return {25.0f, 20.0f};
        case ITEM_SIGN:
            return {0.0f, 25.0f};
        case ITEM_GARLAND:
            return {0.0f, 55.0f};
        case ITEM_SPELL:
            return {25.0f, 15.0f};

        // --- ОБЪЕКТЫ БЕЗ КОЛЛИЗИИ (Сквозные, но бьются) ---
        case ITEM_BIG_FIRE:         case ITEM_FIRE:
        case ITEM_DEAD_BOX:         case ITEM_CRATE:
        case ITEM_WHEAT_MOB:        case ITEM_TREASURE_CHEST:
        case ITEM_PUMPKIN_MOB:      case ITEM_GARLIC_MOB:
        case ITEM_THORNBUSH_MOB:    case ITEM_GIFT:
            return {0.0f, 25.0f};

        // --- ПОСТРОЙКИ БЕЗ КОЛЛИЗИИ ---
        case ITEM_PLOT:             case ITEM_BRIDGE:
        case ITEM_ROOF:             case ITEM_BED:
        case ITEM_WOOD_TOWER:
            return {0.0f, 55.0f}; 

        // --- СЕМЕНА ---
        // Коллизия посадок с плодами — отдельно, plant_fruit_collision (замер)
        case ITEM_SEED:             case ITEM_GARLIC_SEED:
        case ITEM_THORNBUSH_SEED:
        case ITEM_CARROT_SEED:      case ITEM_WATERMELON_SEED:
        case ITEM_ALOE_VERA_SEED:   case ITEM_PUMPKIN_SEED:
        case ITEM_WHEAT_SEED:
            return {0.0f, 35.0f};
        case ITEM_TOMATO_SEED:
            return {0.0f, 55.0f};

        case ITEM_ALOE_VERA_MOB:    return {45.0f, 40.0f};
        // --- МОБЫ (Без коллизии для игроков, но с хитбоксом) ---
        case ITEM_WOLF:             return {0.0f, 50.0f}; 
        case ITEM_SPIDER:           return {0.0f, 65.0f}; 
        case ITEM_FOX:              return {0.0f, 55.0f}; 
        case ITEM_BEAR:             return {0.0f, 55.0f}; 
        case ITEM_DRAGON:           return {0.0f, 85.0f}; 
        case ITEM_PIRANHA:          return {0.0f, 55.0f}; 
        case ITEM_KRAKEN:           return {0.0f, 85.0f}; 
        case ITEM_CRAB:             return {0.0f, 40.0f};   // владелец (скрипт: hitboxRadius 40, attackradius 85)
        case ITEM_FLAME:            return {0.0f, 45.0f}; 
        case ITEM_LAVA_DRAGON:      return {0.0f, 85.0f};   // владелец: как у обычного дракона
        case ITEM_MAMMOTH:          return {0.0f, 85.0f};   // владелец (скрипт: hitboxRadius 85, attackradius 90)
        case ITEM_BOAR:             return {0.0f, 52.0f};   // владелец (скрипт: hitboxRadius 52, attackradius 85)
        case ITEM_CRAB_BOSS:        return {0.0f, 65.0f};   // владелец (скрипт: hitboxRadius 65, attackradius 100)
        case ITEM_BABY_DRAGON:      return {0.0f, 50.0f};   // владелец (скрипт: hitboxRadius 50, attackradius 85)
        case ITEM_BABY_LAVA:        return {0.0f, 50.0f};   // владелец (скрипт: hitboxRadius 50, attackradius 85)
        case ITEM_HAWK:             return {0.0f, 45.0f};   // владелец (скрипт: hitboxRadius 45, attackradius 85); коллизии нет
        case ITEM_VULTURE:          return {0.0f, 45.0f};   // владелец (скрипт: hitboxRadius 45, attackradius 85); коллизии нет
        case ITEM_SAND_WORM:        return {0.0f, 85.0f};   // владелец (скрипт: hitboxRadius 85, attackradius 95); коллизии нет
        case ITEM_BABY_MAMMOTH:     return {0.0f, 55.0f};   // владелец (скрипт: hitboxRadius 55, attackradius 90)
        // case ITEM_PARROT:           return {0.0f, 0.0f}; // new update
        // case ITEM_OCELOT:           return {0.0f, 0.0f}; // new update
        // case ITEM_CROCODILE:        return {0.0f, 0.0f}; // new update
        case ITEM_GOLDEN_CHICKEN:   return {0.0f, 23.0f};   // владелец (скрипт: hitboxRadius 23)
        case ITEM_GOLDEN_HEN:       return {0.0f, 54.0f};   // владелец (скрипт: hitboxRadius 54, attackradius 85)
        case ITEM_RABBIT:           return {0.0f, 22.0f};   // владелец (скрипт: hitboxRadius 22)
        case ITEM_PENGUIN:          return {0.0f, 40.0f};   // владелец (скрипт: hitboxRadius 40)
        default:
            return {0.0f, 0.0f};
    }
}

inline uint64_t get_time_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()
    ).count();
}

constexpr float PI_2 = 6.28318530718f; // 2 * PI

// struct WeaponStats {
//     float offset;
//     float radius;
//     int damage;
// };

enum ToolType {
    TOOL_NONE = 0,
    TOOL_PICKAXE = 1,
    TOOL_MACHETE = 2,
    TOOL_SHOVEL = 3,
    TOOL_HAMMER = 4,
    TOOL_SWORD = 5,
    TOOL_WRENCH = 6,
    TOOL_OTHER = 7      // в руке что-то, что не инструмент и не оружие: книга, щит, лук, вилы, посох, лейка
};

struct ItemStats {
    float radius;           // Ширина удара    
    float offset;           // Дистанция удара
    int damage_entity;      // Урон по игрокам/мобам
    int damage_building;    // Урон по постройкам
    ToolType tool_type;     // ТИП ИНСТРУМЕНТА (Кирка, Лопата и тд)
    int tool_tier;          // УРОВЕНЬ (1=Деревянная, 2=Каменная...)
};

// WeaponStats get_item_stats(uint16_t item_id) {
//     // В будущем здесь будет switch по всем предметам
//     // Пока хардкодим твои замеры для деревянного меча и копья
//     if (item_id == 1) { // Условно копье
//         return {115.0f, 65.0f, 20}; 
//     } 
//     // Дефолт (руки/деревянный меч)
//     return {65.0f, 45.0f, 10}; 
// }


constexpr ItemStats get_item_stats(uint16_t item_id) {
    switch (item_id) {
        // radius, offset, damage_entity (игроки и мобы — одно число), damage_building, tool_type, tool_tier

        // Кирки: 50 / 45. Урон 1..6 (из скрипта). Урон по постройкам 20 — не сверен
        case INV::PICK_WOOD:     return {50.0f, 45.0f, 1, 20, TOOL_PICKAXE, 1};
        case INV::PICK:          return {50.0f, 45.0f, 2, 20, TOOL_PICKAXE, 2};
        case INV::PICK_GOLD:     return {50.0f, 45.0f, 3, 20, TOOL_PICKAXE, 3};
        case INV::PICK_DIAMOND:  return {50.0f, 45.0f, 4, 20, TOOL_PICKAXE, 4};
        case INV::PICK_AMETHYST: return {50.0f, 45.0f, 5, 20, TOOL_PICKAXE, 5};
        case INV::PICK_REIDITE:  return {50.0f, 45.0f, 6, 20, TOOL_PICKAXE, 6};
        // Изумрудная и аквамариновая кирки (владелец, 2026-11-23: в клиент, без рецептов — у оригинала они в Forest с
        // джунглями). Урон и сила — на ступень выше рейдитовой (TODO: сверить с оригиналом, в описаниях чисел нет)
        case INV::PICK_EMERALD:    return {50.0f, 45.0f, 7, 20, TOOL_PICKAXE, 7};
        case INV::PICK_AQUAMARINE: return {50.0f, 45.0f, 8, 20, TOOL_PICKAXE, 8};

        // Молоты: 50 / 45
        case INV::HAMMER:          return {50.0f, 45.0f, 2,  20, TOOL_HAMMER, 1};
        case INV::HAMMER_GOLD:     return {50.0f, 45.0f, 3,  30, TOOL_HAMMER, 2};
        case INV::HAMMER_DIAMOND:  return {50.0f, 45.0f, 4,  40, TOOL_HAMMER, 3};
        case INV::HAMMER_AMETHYST: return {50.0f, 45.0f, 5,  50, TOOL_HAMMER, 4};
        case INV::HAMMER_REIDITE:  return {50.0f, 45.0f, 6,  70, TOOL_HAMMER, 5};   // старый конфиг: 60
        // Изумрудный (только Forest): по постройкам рейдитовый + 10 (владелец, 2026-11-23), по игрокам и мобам 7 (оригинал:
        // «Damage: 7» против 6 у рейдитового); выше рейдита — полный урон по всему
        case INV::HAMMER_EMERALD:  return {50.0f, 45.0f, 7,  80, TOOL_HAMMER, 6};
        case INV::SUPER_HAMMER:    return {50.0f, 45.0f, 12, 95, TOOL_HAMMER, 6};   // старый конфиг: 70

        // Мечи: 45 / 65. Урон по постройкам с "?" — догадка (урон / 3), сверь с LANG клиента
        case INV::SWORD_WOOD:     return {45.0f, 65.0f, 12, 4  /* ? */, TOOL_SWORD, 1};
        case INV::SWORD:          return {45.0f, 65.0f, 19, 6  /* ? */, TOOL_SWORD, 1};
        case INV::SWORD_GOLD:     return {45.0f, 65.0f, 22, 7  /* ? */, TOOL_SWORD, 1};
        case INV::SWORD_DIAMOND:  return {45.0f, 65.0f, 24, 8  /* ? */, TOOL_SWORD, 1};
        case INV::SWORD_AMETHYST: return {45.0f, 65.0f, 27, 9  /* ? */, TOOL_SWORD, 1};
        case INV::REIDITE_SWORD:  return {45.0f, 65.0f, 30, 10, TOOL_SWORD, 1};
        case INV::DRAGON_SWORD:   return {45.0f, 65.0f, 33, 11, TOOL_SWORD, 1};   // владелец: баланс оригинала после изумрудных вещей, в редакторе 30; +3 с драконьим шлемом — в weapon_damage
        case INV::LAVA_SWORD:     return {45.0f, 65.0f, 35, 11, TOOL_SWORD, 1};   // владелец: баланс оригинала после изумрудных вещей, в редакторе 33; +3 с лавовым шлемом — в weapon_damage
        case INV::EMERALD_SWORD:  return {45.0f, 65.0f, 33, 11, TOOL_SWORD, 1};           // владелец: 33 (конфиг 30); сета нет
        // Аквамариновый (sea farm): handshake sea farm оригинала — «Damage: 32, Building damage: 10»; дальность — как у мечей
        case INV::AQUAMARINE_SWORD: return {45.0f, 65.0f, 32, 10, TOOL_SWORD, 1};

        // Топоры (редактор: Weapons & tools → AXES; дальность — замер владельца 35 / 50). По игрокам 14…33, по мобам вдвое
        // (axe_damage_pve), пробитие щита 1…6 (weapon_penetration). Дерево не добывают — «не тот инструмент», как мечи
        // (владелец). По постройкам — треть урона по игрокам, как у всего не-молота (perform_attack)
        case INV::WOOD_AXE:       return {35.0f, 50.0f, 14, 4,  TOOL_SWORD, 1};
        case INV::STONE_AXE:      return {35.0f, 50.0f, 21, 7,  TOOL_SWORD, 1};
        case INV::GOLD_AXE:       return {35.0f, 50.0f, 24, 8,  TOOL_SWORD, 1};
        case INV::DIAMOND_AXE:    return {35.0f, 50.0f, 27, 9,  TOOL_SWORD, 1};
        case INV::AMETHYST_AXE:   return {35.0f, 50.0f, 30, 10, TOOL_SWORD, 1};
        case INV::REIDITE_AXE:    return {35.0f, 50.0f, 33, 11, TOOL_SWORD, 1};

        // Пиратская сабля: 54 / 64
        case INV::PIRATE_SWORD:   return {54.0f, 64.0f, 24, 8 /* ? */, TOOL_SWORD, 1};

        // Копья: 65 / 115
        case INV::WOOD_SPEAR:     return {65.0f, 115.0f, 10, 2, TOOL_SWORD, 1};
        case INV::SPEAR:          return {65.0f, 115.0f, 14, 4, TOOL_SWORD, 1};
        case INV::GOLD_SPEAR:     return {65.0f, 115.0f, 15, 5, TOOL_SWORD, 1};
        case INV::DIAMOND_SPEAR:  return {65.0f, 115.0f, 17, 5, TOOL_SWORD, 1};
        case INV::AMETHYST_SPEAR: return {65.0f, 115.0f, 20, 6, TOOL_SWORD, 1};   // владелец: 20 (конфиг и LANG 18)
        case INV::REIDITE_SPEAR:  return {65.0f, 115.0f, 22, 7, TOOL_SWORD, 1};
        case INV::DRAGON_SPEAR:   return {65.0f, 115.0f, 24, 8, TOOL_SWORD, 1};   // владелец: баланс оригинала после изумрудных вещей, в редакторе 22; +2 с драконьим шлемом — в weapon_damage
        case INV::LAVA_SPEAR:     return {65.0f, 115.0f, 26, 8, TOOL_SWORD, 1};   // владелец: баланс оригинала после изумрудных вещей, в редакторе 24; +2 с лавовым шлемом — в weapon_damage
        case INV::EMERALD_SPEAR:  return {65.0f, 115.0f, 24, 8, TOOL_SWORD, 1};   // владелец: 24 (конфиг 22); сета нет
        // Аквамариновое (sea farm): handshake sea farm оригинала — «Damage: 23, Building damage: 7»
        case INV::AQUAMARINE_SPEAR: return {65.0f, 115.0f, 23, 7, TOOL_SWORD, 1};
        case INV::CRAB_SPEAR:     return {65.0f, 115.0f, 14, 4 /* ? */, TOOL_SWORD, 1};

        // Лопаты: 50 / 45. tool_tier = сила копания
        case INV::SHOVEL:          return {50.0f, 45.0f, 5, 2, TOOL_SHOVEL, 1};
        case INV::SHOVEL_GOLD:     return {50.0f, 45.0f, 5, 2, TOOL_SHOVEL, 2};
        case INV::SHOVEL_DIAMOND:  return {50.0f, 45.0f, 5, 2, TOOL_SHOVEL, 3};
        case INV::SHOVEL_AMETHYST: return {50.0f, 45.0f, 5, 2, TOOL_SHOVEL, 4};
        case INV::SHOVEL_REIDITE:  return {50.0f, 45.0f, 5, 2, TOOL_SHOVEL, 5};   // замер: 5 (в редакторе 4)
        case INV::SHOVEL_EMERALD:  return {50.0f, 45.0f, 5, 2, TOOL_SHOVEL, 6};   // без рецепта; на ступень выше рейдитовой (TODO: сверить)

        // Мачете: 50 / 45
        case INV::MACHETE:
            return {50.0f, 45.0f, 5, 5, TOOL_MACHETE, 1};

        // Чинилка: 50 / 45. По людям 2, по постройкам -70 (чинит), но только стены/двери/мосты/крыши
        case INV::SPANNER:
            return {50.0f, 45.0f, 2, -70, TOOL_WRENCH, 1};

        // Лейка: 50 / 45. Замер: по людям 1, по постройкам 0, дерево не добывает, плоды не собирает — только полив
        case INV::WATERING_CAN_FULL:
            return {50.0f, 45.0f, 1, 0, TOOL_OTHER, 0};

        // Книга: 45 / 40
        case INV::BOOK:
            return {45.0f, 40.0f, 5, 2, TOOL_OTHER, 0};

        // Щиты: 40 / 10
        case INV::WOOD_SHIELD: case INV::STONE_SHIELD: case INV::GOLD_SHIELD:
        case INV::DIAMOND_SHIELD: case INV::AMETHYST_SHIELD: case INV::REIDITE_SHIELD: case INV::EMERALD_SHIELD:
            return {40.0f, 10.0f, 5, 2, TOOL_OTHER, 0};

        // Луки (удар самим луком): 75 / 10, урон ровно 0 (владелец) — бьёт стрела (shoot)
        case INV::WOOD_BOW: case INV::STONE_BOW: case INV::GOLD_BOW: case INV::DIAMOND_BOW:
        case INV::AMETHYST_BOW: case INV::REIDITE_BOW: case INV::DRAGON_BOW:
            return {75.0f, 10.0f, 0, 0, TOOL_OTHER, 0};

        // Вилы: 90 / 130. Замер: удар есть, урона по людям и постройкам нет (только сбор)
        case INV::PITCHFORK: case INV::PITCHFORK2:
            return {90.0f, 130.0f, 0, 0, TOOL_OTHER, 0};

        // Посохи: 75 / 70, урон ровно 0 (владелец) — лечит / ранит заклинание (shoot)
        case INV::WAND1: case INV::WAND2:
            return {75.0f, 70.0f, 0, 0, TOOL_OTHER, 0};

        // Седло: 50 / 45, как кирка; урон 1 (владелец). TODO: сверить с оригиналом — урон по постройкам
        case INV::SADDLE:
            return {50.0f, 45.0f, 1, 2, TOOL_NONE, 0};

        default:
            // Голые руки: 20 / 25, урон 5
            return {20.0f, 25.0f, 5, 2, TOOL_NONE, 0};
    }
}
// constexpr ItemStats get_item_stats(uint16_t item_id) {
//     switch (item_id) {
//         case INV::HAND:
//         return {20.0f, 25.0f, 5, 2, TOOL_NONE, 0}; 
//         case INV::MACHETE:
//         return {50.0f, 45.0f, 5, 5, TOOL_MACHETE, 1}; 
//         // Мечи (Высокий урон по игрокам/мобам)
//         case INV::WOOD_SWORD:
//         return {45.0f, 65.0f, 12, 3, TOOL_SWORD, 1}; // 12 по игроку

//         // Молотки (Высокий урон по постройкам, слабый по игрокам)
//         case INV::STONE_HAMMER:
//         return {50.0f, 45.0f, 2, 20, TOOL_HAMMER, 1}; // 2 по игроку, 20 по стене
//         case INV::GOLD_HAMMER:
//         return {50.0f, 45.0f, 3, 30, TOOL_HAMMER, 2};
//         case INV::DIAMOND_HAMMER:
//         return {50.0f, 45.0f, 4, 40, TOOL_HAMMER, 3};
//         case INV::AMETHYST_HAMMER:
//         return {50.0f, 45.0f, 5, 50, TOOL_HAMMER, 4};
//         case INV::REIDITE_HAMMER:
//         return {50.0f, 45.0f, 6, 70, TOOL_HAMMER, 5};
//         case INV::SUPER_HAMMER:
//         return {50.0f, 45.0f, 12, 95, TOOL_HAMMER, 6}; // 95 по стене!

//         // Гаечный ключ (Лечит постройки)
//         case INV::WRENCH:
//         return {50.0f, 45.0f, 2, -70, TOOL_WRENCH, 1}; // -70 урона = +70 ХП здания
        
//         case INV::PICK_WOOD:
//         return {50.0f, 45.0f, 10, 20, 1};
//         case INV::PICK:
//         return {50.0f, 45.0f, 10, 20, 2};
//         case INV::PICK_GOLD:
//         return {50.0f, 45.0f, 10, 20, 3};
//         case INV::PICK_DIAMOND:
//         return {50.0f, 45.0f, 10, 20, 4};
//         case INV::PICK_AMETHYST:
//         return {50.0f, 45.0f, 10, 20, 5};
//         case INV::PICK_REIDITE:
//         return {50.0f, 45.0f, 10, 20, 6}; 
//         // radius, offset, damage_entity, damage_building, harvest_tier
//         // Other picks from new update, BTW HARVEST OR MINERAL CHANGED GET_ITEM_STATS - CONFIG CAN ADD ARGS LATER 
//         case INV::SWORD_WOOD:
//         case INV::SWORD:
//         case INV::SWORD_GOLD:
//         case INV::SWORD_DIAMOND:
//         case INV::SWORD_AMETHYST:
//         case INV::REIDITE_SWORD:
//             return {45.0f, 65.0f, 25, 5, 0}; // Мечом строения ломать тяжело, тир 0
            
//         default:
//             // Дефолт (Голые руки)
//             return {20.0f, 25.0f, 5, 2, 0}; 
//     }
// }

class StarveRNG {
private:
    double state;
    const double m = 2147483648.0; // 0x80000000
    const double a = 1103515245.0;
    const double c = 12345.0;

public:
    StarveRNG(double seed = 0.0) {
        state = seed != 0.0 ? seed : std::floor(static_cast<double>(std::rand()) / RAND_MAX * (m - 1.0));
    }

    void set_seed(double seed) {
        state = seed;
    }

    float get() {
        // Обязательно используем std::fmod и double, чтобы эмулировать математику JS
        state = std::fmod((a * state + c), m);
        return static_cast<float>(state / m);
    }
};

constexpr uint16_t VEHICLE_NONE = 0;
constexpr uint16_t VEHICLE_BABY_DRAGON = INV::BABY_DRAGON;
constexpr uint16_t VEHICLE_BABY_LAVA_DRAGON = INV::BABY_LAVA;
constexpr uint16_t VEHICLE_HAWK = INV::HAWK;
constexpr uint16_t VEHICLE_BOAR = INV::MOUNT_BOAR;

constexpr float SPEED_WALK = 240.0f;
constexpr float VEHICLE_MIN_SPEED = 30.0f;   // стартовая скорость любого транспорта; слезть можно только на ней
// Наземный маунт встал в препятствие (цель = тело) без клавиши: через ~300 мс −98, на следующем пересчёте ещё −98, пока трение
// 49 не роняет ниже 30 (дальше скорость стоит: 52, 34). Выше 180 так же. Оригинал, сани у дерева (me_1794853259495,
// …853404491, …853426990, …852734610): 230 -> 132 -> 34, 186 -> 89 -> 30, 150 -> 52, 205 -> 107 -> 30.
// TODO: сверить с оригиналом на кабане / мамонте (мерили только сани; может зависеть от торможения маунта)
constexpr float    MOUNT_STUCK_DECEL   = 98.0f;
constexpr uint64_t MOUNT_STUCK_NEXT_MS = 60;     // следующий пересчёт (оригинал: 57–122 мс)
constexpr float SPEED_BOAR = 320.0f;
constexpr float SPEED_DRAGON = 400.0f;

struct UnitData {
    uint8_t pid = 0;
    uint8_t angle = 0;
    uint16_t action = 0;
    uint16_t type = 0;
    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t id = 0;
    uint16_t info = 0;
    uint16_t speed = 0;
    uint16_t extra = 0;
};
#pragma pack(pop)

struct PlayerData;
constexpr int INV_COUNT = INV::PARROT + 1;   // последний предмет в INV
static_assert(INV_COUNT <= 256, "номер предмета в пакетах — 1 байт");

// Всё, что живёт на сокете: только ссылка на игрока. Сокет закрылся — игрок остался в мире.
// ===== Антибот и антифлуд (Roadmap, этап 2, п. 4; владелец, 2026-11-27) =====
// IP — SocketData::addr (client_ip ниже: X-Real-IP от nginx, там — IP игрока из CF-Connecting-IP). Пороги — как limit_conn /
// limit_req в deploy/nginx/frankfurt.conf, atlanta.conf: nginx — первый рубеж, здесь — если его обошли или настроили не так.
constexpr int      NET_MAX_CONN_PER_IP  = 7;             // сокетов с одного IP разом (владелец: 6–7 — общий NAT, быстрый перезаход)
constexpr double   NET_NEW_CONN_BURST   = 10.0;          // новых подключений с IP подряд…
constexpr double   NET_NEW_CONN_PER_SEC = 1.0 / 3.0;     // …дальше одно в 3 с (20 в минуту, как rate=20r/m burst=10 у nginx)
constexpr double   NET_MSG_BURST        = 200.0;         // пакетов от сокета подряд…
constexpr double   NET_MSG_PER_SEC      = 100.0;         // …и в секунду (клиент шлёт единицы: угол — до 5 в с, пинг — раз в минуту)
constexpr uint64_t NET_HANDSHAKE_MS     = 5000;          // сокет без игрока дольше 5 с (не прислал handshake, умер) — закрываем
constexpr int      NET_BAD_HANDSHAKES   = 3;             // столько отказов в handshake на одном сокете — закрываем
constexpr size_t   NET_MAX_BUFFERED     = 4u << 20;      // не читает: исходящих в буфере больше 4 МБ — закрываем (Атланта: 1 ГБ)

// Что API положил в токен захода (api/join.js, shop.game_profile; владелец, 2026-11-27 — «Аккаунт в игре»): кто заходит, его
// уровень, набор за хлеб и косметика, которой он владеет. Нового игрока сервер собирает из этого, а не из handshake
struct JoinInfo {
    bool     ok = false;          // токен был и проверен (без NODE_SECRET / --no-join-token — нет: всё из handshake, уровень 1)
    uint32_t account = 0;         // id аккаунта, 0 — гость
    int      level = 0;           // как у ника в игре и медалей уровня: ⌊√(очки сезона / 20 000)⌋ + 1; гость — 0 (не рисуется)
    bool     bread_kit = false;   // набор за хлеб действует — при появлении рюкзак и книга
    int      skin = 0, accessory = 0, bag = 0, book = 0, crate = 0, dead = 0;   // позиции COSMETICS: бесплатное или своё
};

struct SocketData {
    PlayerData* player = nullptr;   // nullptr, пока не пришёл handshake
    JoinInfo join;                  // из токена захода (upgrade, net_admit)
    std::string addr;               // IP игрока (client_ip) — из upgrade, до handshake
    uint64_t opened_at = 0;         // с этого момента ждём handshake (и после смерти — новый): NET_HANDSHAKE_MS
    double   msg_tokens = NET_MSG_BURST;   // ведро пакетов (net_message_ok)
    uint64_t msg_last = 0;
    int      bad_handshakes = 0;
    bool     counted = false;       // учтён в ip_guard[addr].conns
    bool     closing = false;       // уже закрываем (end), второй раз не трогаем
};

// IP игрока (владелец, 2026-11-26). За nginx сокет всегда с 127.0.0.1 — настоящий адрес nginx кладёт в X-Real-IP (сам берёт его
// из CF-Connecting-IP Cloudflare, deploy/nginx/frankfurt.conf, atlanta.conf). Заголовку верим только от loopback: подключился напрямую (порт
// открыт, отладка) — адрес сокета, подделать X-Real-IP нельзя. raw — адрес сокета байтами (uWS getRemoteAddress: 4 или 16)
std::string socket_ip_text(std::string_view raw) {
    char buf[INET6_ADDRSTRLEN] = {0};
    static const unsigned char V4_MAPPED[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (raw.size() == 4) inet_ntop(AF_INET, raw.data(), buf, sizeof(buf));
    else if (raw.size() == 16 && std::memcmp(raw.data(), V4_MAPPED, 12) == 0) inet_ntop(AF_INET, raw.data() + 12, buf, sizeof(buf));   // IPv4 в IPv6 (двойной стек)
    else if (raw.size() == 16) inet_ntop(AF_INET6, raw.data(), buf, sizeof(buf));
    return buf;
}

std::string client_ip(std::string_view raw_socket, std::string_view real_ip_header) {
    std::string ip = socket_ip_text(raw_socket);
    const bool loopback = ip.rfind("127.", 0) == 0 || ip == "::1";
    bool header_ok = !real_ip_header.empty() && real_ip_header.size() <= 45;
    for (char c : real_ip_header)
        if (!std::isxdigit(static_cast<unsigned char>(c)) && c != '.' && c != ':') { header_ok = false; break; }
    return (loopback && header_ok) ? std::string(real_ip_header) : ip;
}
using WebSocketType = uWS::WebSocket<false, true, SocketData>;

// --- Антибот и антифлуд: состояние и проверки (пороги — NET_* у SocketData; обход раз в 500 мс — net_guard_tick у main) ---
struct IpGuard { int conns = 0; double tokens = NET_NEW_CONN_BURST; uint64_t last = 0; };
std::unordered_map<std::string, IpGuard> ip_guard;              // по IP: сокетов разом и ведро новых подключений
std::unordered_set<WebSocketType*> pending_sockets;             // без игрока: ждут handshake (net_guard_tick закроет через 5 с)
enum NetReject { REJ_CONNS, REJ_RATE, REJ_JOIN, REJ_FLOOD, REJ_HANDSHAKE, REJ_BUFFER, REJ_COUNT };
std::array<uint64_t, REJ_COUNT> net_rejects{};                  // отказы — в лог раз в минуту одной строкой

// Сокет без игрока (только подключился; игрок умер) — ждём handshake не дольше NET_HANDSHAKE_MS
inline void net_watch_socket(WebSocketType* ws, uint64_t now) {
    ws->getUserData()->opened_at = now;
    pending_sockets.insert(ws);
}

// Закрыть: hard — сразу (флуд, буфер не читает), иначе — close frame после уже отправленного ([25], [5] дойдут)
inline void net_drop(WebSocketType* ws, NetReject why, bool hard) {
    SocketData* sd = ws->getUserData();
    if (sd->closing) return;
    sd->closing = true;
    net_rejects[why]++;
    if (hard) ws->close();   // .close вызывается сразу: ws дальше не трогать
    else ws->end(1008, "");
}

// Ведро пакетов сокета: NET_MSG_PER_SEC в секунду, подряд до NET_MSG_BURST. false — флуд (или уже закрываем)
inline bool net_message_ok(SocketData* sd, uint64_t now) {
    if (sd->closing) return false;
    sd->msg_tokens = std::min(NET_MSG_BURST, sd->msg_tokens + static_cast<double>(now - sd->msg_last) / 1000.0 * NET_MSG_PER_SEC);
    sd->msg_last = now;
    if (sd->msg_tokens < 1.0) return false;
    sd->msg_tokens -= 1.0;
    return true;
}

// --- Токен захода (api/join.js: формат и тот же код; правишь там — правь здесь) ---
// <срок, unix с>.<nonce: 12 знаков base64url>.<данные: 9 целых через _>.<подпись: 43 знака base64url>; подпись =
// HMAC-SHA256(join_key, "j2|<срок>|<nonce>|<данные>|<join_ip_key>"), join_key = HMAC-SHA256(NODE_SECRET, "starve2-join-v1").
// Данные — JoinInfo: аккаунт_уровень_набор_скин_аксессуар_рюкзак_книга_ящик_ящик-смерти. Проверка — в памяти, без API
bool join_required = false;                                     // NODE_SECRET задан, самопроверка прошла, нет --no-join-token
unsigned char join_key[32];
std::unordered_map<std::string, uint64_t> join_nonces;          // использованные токены: nonce → срок (токен одноразовый)
constexpr uint64_t JOIN_SKEW_S = 5;                             // часы API (Франкфурт) и ноды могут чуть разойтись
constexpr uint64_t JOIN_MAX_AHEAD_S = 120;                      // API выдаёт на 60 с; «на час вперёд» — не наш

inline uint64_t unix_now_s() {   // get_time_ms — монотонные часы, а срок токена — unix-время API
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void hmac_sha256(const void* key, size_t key_len, std::string_view msg, unsigned char out[32]) {
    unsigned int len = 32;
    HMAC(EVP_sha256(), key, static_cast<int>(key_len), reinterpret_cast<const unsigned char*>(msg.data()), msg.size(), out, &len);
}

// base64url без '=' (как Buffer.toString("base64url") в Node): 32 байта → 43 знака
std::string base64url(const unsigned char* data, size_t n) {
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    out.reserve((n * 4 + 2) / 3);
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < n) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (i + 2 < n) v |= data[i + 2];
        out += A[(v >> 18) & 63];
        out += A[(v >> 12) & 63];
        if (i + 1 < n) out += A[(v >> 6) & 63];
        if (i + 2 < n) out += A[v & 63];
    }
    return out;
}

// IP в подпись: "4:a.b.c.d" (и IPv4 в IPv6 ::ffff:…), "6:<первые 8 байт hex>" — у IPv6 адрес внутри /64 меняется. Не IP — ""
std::string join_ip_key(const std::string& ip) {
    unsigned char b[16];
    char text[INET_ADDRSTRLEN];
    if (inet_pton(AF_INET, ip.c_str(), b) == 1 && inet_ntop(AF_INET, b, text, sizeof(text))) return std::string("4:") + text;
    if (ip.find('%') != std::string::npos || inet_pton(AF_INET6, ip.c_str(), b) != 1) return "";
    static const unsigned char V4_MAPPED[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(b, V4_MAPPED, 12) == 0 && inet_ntop(AF_INET, b + 12, text, sizeof(text))) return std::string("4:") + text;
    static const char HEX[] = "0123456789abcdef";
    std::string key = "6:";
    for (int i = 0; i < 8; i++) { key += HEX[b[i] >> 4]; key += HEX[b[i] & 15]; }
    return key;
}

// Подпись, срок, IP, одноразовость; данные — в out. Принятый nonce запоминается (net_guard_tick чистит истёкшие)
bool join_token_ok(std::string_view token, const std::string& ip, JoinInfo& out) {
    if (token.empty() || token.size() > 200) return false;
    std::string_view part[4], rest = token;
    for (int i = 0; i < 3; i++) {
        const size_t dot = rest.find('.');
        if (dot == std::string_view::npos) return false;
        part[i] = rest.substr(0, dot);
        rest.remove_prefix(dot + 1);
    }
    part[3] = rest;
    const std::string_view exp_s = part[0], nonce = part[1], data = part[2], sig = part[3];
    if (exp_s.empty() || exp_s.size() > 12 || nonce.size() != 12 || data.empty() || data.size() > 100 || sig.size() != 43)
        return false;
    uint64_t exp = 0;
    for (char c : exp_s) {
        if (c < '0' || c > '9') return false;
        exp = exp * 10 + static_cast<uint64_t>(c - '0');
    }
    for (char c : nonce)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
    uint64_t v[9] = {0};   // данные: ровно 9 целых до 10 цифр через '_'
    int n = 0, digits = 0;
    for (char c : data) {
        if (c == '_') {
            if (digits == 0 || n >= 8) return false;
            n++; digits = 0;
            continue;
        }
        if (c < '0' || c > '9' || ++digits > 10) return false;
        v[n] = v[n] * 10 + static_cast<uint64_t>(c - '0');
    }
    if (digits == 0 || n != 8) return false;
    const uint64_t now_s = unix_now_s();
    if (exp + JOIN_SKEW_S < now_s || exp > now_s + JOIN_MAX_AHEAD_S) return false;
    const std::string ipk = join_ip_key(ip);
    if (ipk.empty()) return false;
    std::string msg = "j2|";
    msg += exp_s; msg += '|'; msg += nonce; msg += '|'; msg += data; msg += '|'; msg += ipk;
    unsigned char mac[32];
    hmac_sha256(join_key, sizeof(join_key), msg, mac);
    const std::string want = base64url(mac, sizeof(mac));
    if (CRYPTO_memcmp(want.data(), sig.data(), want.size()) != 0) return false;
    if (!join_nonces.emplace(std::string(nonce), exp).second) return false;   // этим токеном уже заходили
    auto cosmetic = [](uint64_t x) { return x <= 65535 ? static_cast<int>(x) : 0; };   // позицию проверит cosmetic_or_default
    out.ok = true;
    out.account = v[0] <= 0xFFFFFFFFull ? static_cast<uint32_t>(v[0]) : 0;
    out.level = static_cast<int>(std::min<uint64_t>(v[1], 10000));   // гость — 0
    out.bread_kit = v[2] != 0;
    out.skin = cosmetic(v[3]); out.accessory = cosmetic(v[4]); out.bag = cosmetic(v[5]);
    out.book = cosmetic(v[6]); out.crate = cosmetic(v[7]); out.dead = cosmetic(v[8]);
    return true;
}

// Нужны, если задан NODE_SECRET (тот же, что у API) и нет --no-join-token. Самопроверка: HMAC-SHA256 (RFC 4231, тест 2) и
// весь путь подписи (вектор из api/join.js: секрет test-secret-123). Не сошлось — токены не проверяем и громко в лог
void join_init(bool disabled) {
    const char* secret = std::getenv("NODE_SECRET");
    if (disabled) { std::cout << LOG_WARN << "join tokens OFF (--no-join-token): anyone connects without /join" << std::endl; return; }
    if (!secret || !*secret) { std::cout << LOG_WARN << "join tokens OFF: no NODE_SECRET in the environment" << std::endl; return; }
    static const unsigned char RFC4231_2[32] = {
        0x5b, 0xdc, 0xc1, 0x46, 0xbf, 0x60, 0x75, 0x4e, 0x6a, 0x04, 0x24, 0x26, 0x08, 0x95, 0x75, 0xc7,
        0x5a, 0x00, 0x3f, 0x08, 0x9d, 0x27, 0x39, 0x83, 0x9d, 0xec, 0x58, 0xb9, 0x64, 0xec, 0x38, 0x43};
    unsigned char mac[32], key[32], sig[32];
    hmac_sha256("Jefe", 4, "what do ya want for nothing?", mac);
    hmac_sha256("test-secret-123", 15, "starve2-join-v1", key);
    hmac_sha256(key, sizeof(key), "j2|1800000000|AAAAAAAAAAAA|5_3_1_1_2_0_0_1_0|4:1.2.3.4", sig);
    if (std::memcmp(mac, RFC4231_2, sizeof(mac)) != 0 || base64url(sig, sizeof(sig)) != "CwRPy77a3WleUa5lEfRBqHLV3jIb9R5hpNkMOz0FLsY") {
        std::cerr << LOG_WARN << "join tokens OFF: HMAC self-test FAILED — protection is disabled" << std::endl;
        return;
    }
    hmac_sha256(secret, std::strlen(secret), "starve2-join-v1", join_key);
    join_required = true;
    std::cout << LOG_INFO << "join tokens: required (HMAC-SHA256 from NODE_SECRET, self-test OK)" << std::endl;
}

// Значение key из строки запроса upgrade (req->getQuery() — всё после '?'); токен URL-безопасный, декодировать нечего
std::string_view query_param(std::string_view query, std::string_view key) {
    if (!query.empty() && query.front() == '?') query.remove_prefix(1);
    while (!query.empty()) {
        const size_t amp = query.find('&');
        const std::string_view pair = query.substr(0, amp);
        if (pair.size() > key.size() && pair.substr(0, key.size()) == key && pair[key.size()] == '=') return pair.substr(key.size() + 1);
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return {};
}

// Upgrade: пускать ли новое подключение с IP. -1 — да, иначе причина (REJ_CONNS / REJ_RATE → 429, REJ_JOIN → 403).
// Ведро тратится и на отказ по токену: перебирать токены быстрее 20 в минуту нельзя
int net_admit(const std::string& addr, std::string_view query, uint64_t now, JoinInfo& join) {
    IpGuard& g = ip_guard[addr];
    if (g.last != 0) g.tokens = std::min(NET_NEW_CONN_BURST, g.tokens + static_cast<double>(now - g.last) / 1000.0 * NET_NEW_CONN_PER_SEC);
    g.last = now;
    if (g.conns >= NET_MAX_CONN_PER_IP) return REJ_CONNS;
    if (g.tokens < 1.0) return REJ_RATE;
    g.tokens -= 1.0;
    if (join_required && !join_token_ok(query_param(query, "t"), addr, join)) return REJ_JOIN;
    return -1;
}

// Хроно-квесты: порядок — как в окне клиента (world.js QUESTS) и в редакторе (Quests). Код — у update_biomes
// 13, 14 — новые у оригинала (владелец, скрин 2026-11-21; в редакторе их ещё нет): «100 bread in lava, alone, without
// come back» и «Reach 100,000 score alone»
// 15 — только sea farm (владелец, 2026-11-25; handshake sea farm оригинала [38]): «Reach 50 000 points», награда — 2 слота
enum QuestId { Q_DRAGON, Q_AMETHYST, Q_SURVIVE, Q_LUCK, Q_PEACE, Q_FARMER, Q_HOOD, Q_LAVA, Q_REIDITE, Q_FARMER_DESERT,
               Q_EMERALD, Q_SANDWORM, Q_EXPLORER, Q_FARMER_LAVA, Q_SCORE, Q_SCORE50, QUEST_COUNT };

struct PlayerData {
    uint32_t id = 0;                // номер слота, он же id на клиенте (world.players[id])
    bool alive = false;             // слот занят: игрок есть в мире, даже если вкладка закрыта
    WebSocketType* ws = nullptr;    // текущее соединение; nullptr = игрок не в сети
    uint64_t offline_since = 0;     // когда отвалился сокет (0 = в сети)

    // Личность: по этой паре игрок возвращается в своего персонажа
    std::string token;              // генерирует клиент, лежит в куке; к нему привязаны очки
    std::string token_id;           // текущая жизнь: сервер выдаёт новый при каждом рождении
    std::string addr;               // адрес последнего соединения (в inspect уходит хэшем)

    // То, что видят остальные в world.players
    std::string nickname = "Starver";
    int skin = 0, accessory = 0, bag = 0, book = 0, crate = 0, dead = 0;
    int level = 0;                  // уровень аккаунта (токен захода, JoinInfo); гость и без токена — 0: клиент у ника не рисует
    uint32_t account = 0;           // id аккаунта из токена захода, 0 — гость (итоги жизни в API — Roadmap, этап 2, п. 8)
    bool result_sent = false;       // итог этой жизни уже в очереди в API (смерть или остановка сервера) — второй раз не шлём
    uint32_t score = 0;

    // Остальное состояние персонажа, как в inspect оригинала.
    // weapon = equipped_tool, mount = vehicle, x/y = px/py, attacking = is_attacking — они ниже.
    std::array<uint32_t, INV_COUNT> inventory{};   // количество по id предмета (потолок INV_STACK_MAX)
    int helmet = -1;
    int bandage = 0;
    int team = -1;
    int crafting = 0;               // 1, пока идёт крафт
    int craft_recipe = -1;          // индекс в RECIPES
    uint64_t craft_end_time = 0;
    int inv_bonus = 0;              // доп. слоты инвентаря (награды за квесты)
    uint64_t next_build_time = 0;   // build_delay: не чаще раза в секунду
    // Станции рядом (что последним отправили клиенту): верстак, огонь, вода, колодец
    bool st_workbench = false, st_fire = false, st_water = false, st_well = false;
    uint64_t next_station_time = 0;
    bool unit_dirty = false;        // вид игрока изменился (рука, шлем, сумка): разослать юнит на ближайшем тике
    std::vector<std::vector<std::pair<int, int>>> pending_drops;   // выкинутое: ящики появятся на общем тике
    int16_t  hand_lag_item = -1;    // выкинул предмет из руки — юнит ещё показывает его…
    uint8_t  hand_lag_ticks = 0;    // …столько общих тиков (2: тик ящика, на следующем — пустая рука)
    int bed = 0, tower = 0, roof = 0;
    int ghost = 0, fire = 0, spike = 0;
    uint32_t kill = 0;
    uint32_t day = 0;
    float warm = 100.0f;

    // Полоски (значения по умолчанию как в inspect оригинала)
    float health = 200.0f;
    float food = 100.0f;
    float cold = 100.0f;
    float water = 100.0f;
    float oxygen = 100.0f;
    uint64_t next_gauges_time = 0;
    uint32_t gauge_ticks = 0;       // сколько тиков полосок прошло с захода; лечит только на чётном
    bool god = false;               // команда gm: каждый тик все полоски на 100 % — умереть нельзя
    uint64_t born_time = 0;         // когда появился в мире (для ящика смерти: сколько прожил)
    uint64_t next_day_score = 0;    // когда +500 за прожитый день (каждые DAY_LENGTH от появления)
    bool     kit_shop = false;      // магазин китов открыт (новая жизнь, кит ещё не куплен)
    uint32_t kit_bank = 0;          // банк токена на момент появления (handshake [13])
    bool     bank_holder = false;   // держит банк токена (см. token_bank)
    uint64_t ghost_until = 0;       // призрак: до этого воскреснуть (ghost = 1)
    bool     weapon_slow_bug = false;   // умер с оружием: идёт как с оружием, пока не возьмёт что-то в руку (баг оригинала)
    uint64_t weapon_until = 0;      // взял оружие — до этого не убрать и не взять другое (WEAPON_SWITCH_MS)
    uint64_t helmet_until = 0;      // надел шлем — до этого не снять и не сменить (HELMET_SWITCH_MS)
    uint8_t  quest[QUEST_COUNT] = {};   // 0 идёт, 1 провален, 2 выполнен, 3 награда забрана (клиенту — quest_client_state)
    uint16_t quest_chests = 0;          // «5 сундуков с сокровищами»
    uint16_t farm_wheat[3] = {}, farm_flour[3] = {}, farm_bread[3] = {};   // фермеры: [0] зима, [1] пустыня, [2] лава
    bool     farm_in[3] = {};           // фермер зашёл в свой биом — дальше выходить нельзя
    uint32_t explore_ms[4] = {};        // исследователь: лес, зима, лава, пустыня (номера как в [67])
    uint8_t  explore_done = 0;          // биты выполненных биомов
    uint64_t quest_tick = 0;            // прошлый учёт времени исследователя
    uint8_t  auto_flags = 0;            // [40, флаги]: автоеда, есть, пить, лёд, авто-крафт, авто-разбор (AUTO_*)
    int      last_craft = -1;           // последний начатый крафт (номер CRAFT) — его повторяет авто-крафт
    int      last_recycle = -1;         // последний разобранный предмет — его повторяет авто-разбор
    uint64_t next_auto_craft = 0;       // не вышло (нет ресурсов, станции, места) — следующая попытка не раньше
    uint64_t next_autofeed = 0;
    uint16_t units_sent = 0xFFFF;       // счётчик построек, что клиент уже знает ([71])
    bool     pending_death = false; // сломали изумрудную машину (вампир съел чеснок) — умереть на своём тике
    uint8_t  pending_death_cause = 0;   // DIE_* для pending_death
    uint64_t hit_player_at = 0;     // когда последний раз попал по игроку (и по призраку) — для квестов
    uint64_t kit_shop_until = 0;

    // --- Камера ---
    std::unordered_set<uint32_t> known;   // uid юнитов, которые сейчас есть у клиента
    bool cam_valid = false;               // пришёл ли уже [1, x, y]
    float cam_x = 0.0f, cam_y = 0.0f;     // левый верхний угол экрана в мире
    int screen_w = 1920, screen_h = 1080; // экран из handshake (там screen + 200)
    
    uint64_t next_burn_time = 0;    // следующий ожог; 0 = не в пламени (отсчёт не идёт)
    uint64_t next_flame_check = 0;  // пламя проверяем раз в 100 мс
    bool in_flame = false;
    uint64_t next_thorn_hit = 0;    // колючка рядом: следующий укол; 0 = не рядом
    uint64_t web_until = 0;         // паутина паука: до этого времени новый шаг не начинается (текущий доходит)
    std::array<uint64_t, 256> mob_bite_at{};   // по типу моба: когда укус; 0 = мобов этого типа рядом нет
    uint64_t noise_until = 0;       // шапка исследователя: до этого мобы на него агрятся (удар — на 10 с)
    uint64_t next_thorn_check = 0;  // колючки рядом проверяем раз в 100 мс
    uint64_t next_spike_touch = 0;  // шип при касании: свой таймер игрока (0 — ещё не заведён, фаза случайная)
    uint64_t team_wait_until = 0;   // вышел / выгнали / команда распалась — до этого в команду не вступить (30 с)
    uint64_t chat_window_from = 0;  // чат, антиспам: начало окна, сколько сообщений в нём, до когда молчит
    uint8_t  chat_count = 0;
    uint64_t chat_muted_until = 0;
    uint32_t killer_pid = 0;        // кто убил (владелец шипа); засчитывается, только если смерть сразу (killer_at)
    uint64_t killer_at = 0;
    uint8_t death_cause = 0;        // DIE_*: от чего последний урон — уходит в [25] при смерти
    uint64_t steal_since = 0;       // капюшон: с какого момента отсчёт «не трогали» (надел, удар игрока по нему, своя кража)
    uint64_t robbed_until = 0;      // у него украли — до этого момента у него больше никто не украдёт
    bool     dying = false;         // умер, а DELETE и ящик смерти — на следующем тике (finish_player_deaths): слот занят
    uint64_t died_at = 0;
    bool in_thorns = false;         // рядом чужая колючка с плодом
    uint16_t state_pulse = 0;       // STATE.* для ближайшего пакета юнита: HURT / COLD / HUNGER / HEAL, один раз
    uint64_t next_lava_hit = 0;     // следующий ожог лавой; 0 = не в лаве (отсчёт не идёт)
             // стоит в пламени хоть одного костра
    uint64_t next_sand_hit = 0;     // следующий удар песчаной бури
    uint64_t next_blizzard_hit = 0; // следующий удар метели
    bool in_blizzard = false;       // метель бьёт его сейчас: не лечится, клиенту [70, 1]
    bool over_water = false;        // стоит на воде (море, река, озеро, мокрая кромка) — даже на мосту
    // Физическая позиция игрока
    double px = 8200.0;
    double py = 8200.0;

    // Сетевая цель (TO)
    double tx = 8200.0;
    double ty = 8200.0;

    // Ввод пользователя (записывается в .message, читается в диспетчере)
    int input_x = 0;
    int input_y = 0;

    int net_x = 0;   // что прислал клиент, в движение уходит только на тике 62.5 мс
    int net_y = 0;

    // Память направления для честного докатывания инерции
    float last_nx = 0.0f;
    float last_ny = 0.0f;

    uint64_t step_start_time = 0;      // когда начался текущий шаг (для цифры скорости в пакете)
    bool slowed_at_step = false;       // на старте шага атака была зажата или шёл замах — в пакете уже −40

    int prev_in_x = 0, prev_in_y = 0;   // клавиши на прошлом шаге маунта (0,0 — шёл без клавиш)

    // ДОБАВИТЬ ЭТО:
    double last_sent_tx = 0.0;
    double last_sent_ty = 0.0;

    bool     standing = false;      // морковка совпала с телом (упёрся)
    bool     angle_dirty = false;   // пришёл пакет угла
    uint8_t  angle_shown = 0;       // угол в последнем разосланном юните (стоящий повернулся — разослать)
    uint64_t next_fall_time = 0;    // таймер падения скорости ниже 180

    // uint64_t next_angle_speed_time = 0;   // пакет угла меняет скорость не чаще, чем раз в 150 мс
    uint64_t next_angle_speed_time = 0;   // в движении пакет угла меняет скорость не чаще, чем раз в 180 мс
    uint64_t last_angle_packet_time = 0;  // когда пришёл прошлый пакет угла (любой, даже не засчитанный)
    uint8_t  hit_slow_count = 0;          // сколько ударов других игроков пришло с прошлого цикла (каждый — своё замедление)
    int      angle_at_speed = -1;         // угол, на котором скорость последний раз менялась от поворота
    bool     angle_min_step = false;      // наземный маунт без клавиш: пакет угла посреди шага уронил скорость до минимума
                                          // (тычок 39 → 30) — на конце шага всё равно стоп у тела, а не докатка до морковки
    bool     angle_quiet_ok = false;      // новый угол пришёл после перерыва >= 180 мс (нужно, когда маунт упёрся)
    int      angle_quiet_value = -1;      // какой это был угол

    // // --- ФИЗИЧЕСКИЙ АККУМУЛЯТОР ДИСТАНЦИИ ---
    // float move_nx = 0.0f;           // Вектор текущего движения X
    // float move_ny = 0.0f;           // Вектор текущего движения Y
    // float step_target_dist = 0.0f;  // Сколько пикселей нужно пройти в этом тике
    // float step_traveled_dist = 0.0f;// Сколько уже прошли
    // bool is_moving = false;         // В процессе перемещения
    // bool is_coasting = false;       // В процессе докатки до tx/ty после отпускания клавиш
    // uint64_t last_phys_time = 0;    // Для честного расчета dt между вызовами таймера
    // --- ФИЗИЧЕСКИЙ АККУМУЛЯТОР ДИСТАНЦИИ И БАЗОВАЯ СКОРОСТЬ ---
    bool diag_vertical_first = false;
    uint64_t next_step_time = 0;
    double move_nx = 0.0;
    double move_ny = 0.0;
    float step_target_dist = 0.0f;
    float step_traveled_dist = 0.0f;
    float carry_dist = 0.0f;        // недоеханный хвост прошлого шага (цикл 5 мс не попадает в границу шага)
    bool is_moving = false;
    bool is_coasting = false;
    uint64_t last_phys_time = 0;
    float human_base_speed = 240.0f; // <--- ДОБАВЬ ЭТУ СТРОКУ

    bool is_colliding = false; // <--- ДОБАВИТЬ ЭТО
    bool pushed_step = false;  // пешком: шаг начался в коллизии — скорость толчка 100 держится на докатке и стопе
    // bool on_river = false; // Флаг нахождения именно над тайлом реки

    uint64_t next_tick_time = 0;
    float river_mod = 0.0f;   // поправка течения к скорости маунта: -20 / 0 / +30
    // bool next_tick_attack = false;
    // bool next_tick_stop_attack = false;

    // ДОБАВИТЬ ВОТ ЭТИ ДВЕ СТРОКИ:
    uint64_t next_attack_time = 0; 
    uint64_t attack_anim_end = 0;
    uint64_t attack_pulse_tick = 0; // общий тик (g_tick), на котором уйдёт STATE.ATTACK; 0 — нет (HIT_SHOW_TICKS)
    uint64_t attack_ready_tick = 0; // с какого общего тика можно следующий удар (ATTACK_EVERY_TICKS после прошлого)
    bool shoot_pending = false;     // лук / посох: снаряд вылетит вместе с ATTACK
    uint8_t shoot_angle = 0;        // угол на момент удара
    bool attack_queued = false;     // клик пришёл: первый удар — на ближайшем тике движения, после движения      // был замах: отправить STATE.ATTACK ровно в одном пакете
    
    uint8_t angle = 0;
    uint16_t action = 64; 
    uint16_t equipped_tool = INV::HAND; // По дефолту 0 (INV::HAND)
    // bool holding_sword = false; // Потом привяжем к инвентарю
    bool is_attacking = false;  // Флаг замаха (ЛКМ)
    uint8_t flying = 0;

    float speed = SPEED_WALK; 
    // uint16_t vehicle = VEHICLE_BABY_LAVA_DRAGON;   // тест без инвентаря
    uint16_t vehicle = VEHICLE_NONE; 
    // uint16_t vehicle = VEHICLE_BOAR; 

    bool in_water = false;       // Находится ли игрок вообще в воде (для замедления)
    bool in_current = false;     // Находится ли он на течении (для сноса вниз)
    bool in_winter = false;
    bool in_desert = false;
    bool in_lava = false;
    uint64_t next_biome_time = 0;

    // --- Vampire (раздел «Режим Vampire» в CLAUDE.md) ---
    bool     vampire = false;           // вампир (скин VAMPIRE_SKIN); решается при появлении, на всю жизнь
    bool     sun_charge = true;         // солнце: один удар на интервал тика полосок — тратится, на тике снова есть
    bool     sun_covered = false;       // прошлый кадр — под крышей (вышел из-под неё днём с зарядом — удар сразу)
    uint64_t next_garlic_touch = 0;     // чеснок рядом: свой секундный таймер (0 — ещё не заведён, фаза случайная)
};

uint16_t get_client_object_id(const std::string& type, int subtype) {
    if (type == "p") return 0;                     // Plant
    if (type == "s") return 1 + subtype;           // Stones (1-3)
    if (type == "t") return 4 + subtype;           // Trees (4-9)
    if (type == "g") return 10 + subtype;          // Gold (10-12)
    if (type == "d") return 13 + subtype;          // Diamond (13-15)
    if (type == "b") return 16 + subtype;          // Big Tree (16-19)
    if (type == "f") return 20 + subtype;          // Fir (20-22)
    if (type == "sw") return 23 + subtype;         // Stone Winter (23-25)
    if (type == "gw") return 26 + subtype;         // Gold Winter (26-28)
    if (type == "dw") return 29 + subtype;         // Diamond Winter (29-31)
    if (type == "a") return 32 + subtype;          // Amethyst (32-34)
    if (type == "cs") return 35 + subtype;         // Cave Stone (35-38)
    if (type == "plm") return 40 + subtype;        // Palm (40-42)
    if (type == "re") return 50 + subtype;         // Reidite (50-52)
    if (type == "c") return 55;                    // Cactus
    if (type == "m") return 56 + subtype;          // M? (56-58)
    return 4; // Дефолт (дерево)
}

// ==============================================================================
// ХРАНИЛИЩЕ ИГРОКОВ
// Игроки лежат в фиксированном массиве слотов, как world.players на клиенте.
// Адрес слота не меняется, поэтому PlayerData* можно хранить где угодно.
// ==============================================================================
constexpr int PLAYER_SLOTS = 100;            // длина world.players на клиенте; id 0 не используется
PlayerData players[PLAYER_SLOTS];

constexpr float SPAWN_X = 2000.0f;
constexpr float SPAWN_Y = 28000.0f;

// Банк очков на токене (владелец): умер — очки жизни прибавляются к банку (копится); новая жизнь начинается с 0 очков,
// а банк только для кита — кит снимает цену с банка, остаток остаётся. Банк живёт BANK_KEEP_MS с последнего захода
// или смерти на токене (владелец: 16 ч; в оригинале 2–5 ч, заход продлевает).
// Банк держит один персонаж на токене (как оригинал, владелец): первый, кто зашёл, пока держателя нет; остальные с этим
// токеном, пока он жив, к банку не привязаны — кита из банка нет, их очки в банк не идут. Умер держатель — следующий
// зашедший с токеном становится держателем (PlayerData::bank_holder)
constexpr uint64_t BANK_KEEP_MS = 16ull * 60 * 60 * 1000;
struct TokenBank { uint32_t points = 0; uint64_t expire = 0; };
std::unordered_map<std::string, TokenBank> token_bank;

// Банк токена (просроченный — стёрт). nullptr — нет
TokenBank* token_bank_get(const std::string& token, uint64_t now) {
    if (token.empty()) return nullptr;
    auto it = token_bank.find(token);
    if (it == token_bank.end()) return nullptr;
    if (now >= it->second.expire) { token_bank.erase(it); return nullptr; }
    return &it->second;
}
// Последний выданный token_id на токен, чтобы не выдать тот же второй раз подряд
std::unordered_map<std::string, std::string> token_last_id;

// ===== День и ночь =====
// Сутки 480 000 мс, как WORLD.DAY клиента. Первая половина — день, вторая — ночь
// (стрелка часов: 0 — рассвет слева, 1/4 — полдень сверху, 1/2 — закат справа, 3/4 — полночь снизу)
constexpr uint64_t DAY_LENGTH = 480000;
constexpr uint64_t HALF_DAY   = DAY_LENGTH / 2;
uint64_t world_clock_start = 0;   // когда начались первые сутки (ставится в main)

// Сколько мс прошло в текущих сутках: 0 .. 479 999
inline uint64_t world_clock(uint64_t now) { return (now - world_clock_start) % DAY_LENGTH; }
// 0 — день, 1 — ночь (world.time клиента)
inline uint8_t world_is_night(uint64_t now) { return world_clock(now) >= HALF_DAY ? 1 : 0; }

// ===== Vampire (владелец, 2026-11-22, замеры в оригинале; CLAUDE.md, «Режим Vampire») =====
// Вампир — игрок со скином VAMPIRE_SKIN: клиент по нему красит ник, рисует вампира и кладёт себе стартовые крыши
// (user.vampire = скин == WORLD.VAMPIRE_SKIN в MODE_VAMPIRES). Позиция в COSMETICS.SKIN клиента скина с id 20 («Vampire»)
constexpr int   VAMPIRE_SKIN = 28;
constexpr float VAMPIRE_NIGHT_SPEED = 50.0f;     // ночью пешком +50: лето и остров 290 (с оружием 229 ≈ 230), зима, пустыня, лава
                                                 // 250, вода 200 / 150; днём как человек (замер владельца)
constexpr float VAMPIRE_HEAL_NIGHT = 25.0f;      // лечение вместо 12: ночью 25, днём 5
constexpr float VAMPIRE_HEAL_DAY = 5.0f;
constexpr float VAMPIRE_REDUCE_FOOD = 2.0f;      // за тик полосок: еда 2 (человек 3) — и в пустыне, вода 1 (человек 2),
constexpr float VAMPIRE_REDUCE_WATER = 1.0f;     // в пустыне 3 (человек 5); холод как у человека (замер владельца)
constexpr float VAMPIRE_REDUCE_MORE_WATER = 3.0f;
constexpr float DAMAGE_SUNLIGHT = 35.0f;         // редактор damage_sunlight, замер
constexpr float DAMAGE_GARLIC = 20.0f;           // чеснок рядом (раз в секунду) и в инвентаре (на тике полосок)
constexpr float GARLIC_REACH = 150.0f;           // замер владельца: 150 (129.6 бьёт, 150.5 и 186 нет)
constexpr uint64_t GARLIC_EVERY = 1000;          // свой таймер вампира, как у шипа (владелец: за 3 с — 3 удара; стоять не
                                                 // нужно — коснулся радиуса в момент таймера, и ударило)
inline bool is_vampire(const PlayerData* p) { return vampire_mode() && p->vampire; }
inline bool vampire_night(const PlayerData* p, uint64_t now) { return is_vampire(p) && world_is_night(now); }
// Удар человека по вампиру — 85 % урона оружия, вниз, и уже потом защита шлема и щита (замер владельца: каменный меч 19 → 16,
// деревянное копьё 10 → 8, рука 5 → 4, деревянный топор 14 → 11; копьё по золотому шлему (4) — 4 = 8 − 4, а не (10 − 4) · 0.85 = 5;
// меч по шлему — 12; копьё по шлему и золотому щиту — 1; днём и ночью так же). Вампир по вампиру и по человеку — полный, человек
// по человеку — полный (владелец: в оригинале сейчас все бьют всех, хотя вики пишет, что люди друг друга не бьют). Стрелы
// человека — полный (замер: деревянная стрела −14 без защиты), мобы — полный (замер: волк 40)
inline int vampire_hit_damage(bool from_vampire, const PlayerData* t, int dmg) {
    return (!from_vampire && is_vampire(t)) ? dmg * 85 / 100 : dmg;
}

// Полоски: значения из конфига оригинала (index.html, server-data.keys)
// bool gauges_enabled = false;                 // включается флагом --gauges, см. update_gauges
bool gauges_enabled = true;                  // выключается флагом --no-gauges

// constexpr uint64_t DELAY_GAUGES = 5000;
// constexpr float REDUCE_FOOD = 3.0f,  DAMAGE_FOOD = 30.0f;
// constexpr float REDUCE_WATER = 2.0f, REDUCE_MORE_WATER = 5.0f, DAMAGE_WATER = 20.0f;
// constexpr float REDUCE_COLD_DAY = 2.0f, REDUCE_COLD_WATER_DAY = 5.0f, REDUCE_COLD_WINTER_DAY = 25.0f;
// constexpr float INCREASE_COLD_DESERT_DAY = 15.0f, INCREASE_COLD_LAVA = 25.0f;
// constexpr float DAMAGE_COLD = 20.0f, DAMAGE_COLD_WINTER = 40.0f;
// constexpr float REDUCE_OXYGEN = 25.0f, HEAL_OXYGEN = 30.0f, DAMAGE_OXYGEN = 40.0f;
// constexpr float GAUGE_HEAL = 12.0f;
constexpr float MAX_HEALTH = 200.0f;

// STATE клиента для анимаций игрока: бит уходит в одном пакете, клиент сам держит его, пока играет анимация
constexpr uint16_t STATE_HURT = 2, STATE_COLD = 4, STATE_HUNGER = 8, STATE_HEAL = 128, STATE_WEB = 256;

constexpr uint64_t DELAY_GAUGES = 5000;                       // тик полосок 5 с
// Урон за тик полосок
constexpr float DAMAGE_FOOD = 30.0f, DAMAGE_WATER = 20.0f, DAMAGE_COLD = 20.0f, DAMAGE_COLD_WINTER = 40.0f;
constexpr float DAMAGE_HEAT = 25.0f, DAMAGE_OXYGEN = 40.0f;
// Потеря за тик
constexpr float REDUCE_FOOD = 3.0f, REDUCE_WATER = 2.0f, REDUCE_MORE_WATER = 5.0f;   // в пустыне 5
constexpr float REDUCE_OXYGEN = 25.0f, HEAL_OXYGEN = 30.0f;
constexpr float DRINK_WATER = 20.0f;                           // стоит на воде: +20 жажды за тик
// Холод, теряемый за тик (лес / вода / зима, день и ночь)
constexpr float COLD_FOREST_DAY = 2.0f,  COLD_FOREST_NIGHT = 18.0f;
constexpr float COLD_WATER_DAY  = 5.0f,  COLD_WATER_NIGHT  = 25.0f;
constexpr float COLD_WINTER_DAY = 25.0f, COLD_WINTER_NIGHT = 50.0f;
// Тепло, получаемое за тик (минус — охлаждает)
constexpr float WARM_DESERT_DAY = 15.0f, WARM_DESERT_NIGHT = -15.0f, WARM_LAVA = 25.0f;
// Лечение за тик, когда полоски в порядке
constexpr float GAUGE_HEAL = 12.0f, GREEN_CROWN_HEAL = 40.0f, BED_HEAL = 20.0f, BANDAGE_HEAL = 30.0f;
constexpr int   BANDAGE_MAX = 20;                              // больше тиков бинта не бывает
// Sea farm (владелец, 2026-11-27): бинт даёт 100 активаций, предел 100; в остальных режимах — 5 и 20 (BANDAGE_TICKS)
constexpr int   BANDAGE_MAX_SEAFARM = 100, BANDAGE_TICKS_SEAFARM = 100;
inline int bandage_max() { return seafarm_mode() ? BANDAGE_MAX_SEAFARM : BANDAGE_MAX; }
// Костры (furnace греет, только пока горит — топлива у нас пока нет, поэтому не учитывается)
constexpr float FIRE_HEAT_REACH = 200.0f, FIRE_FLAME_REACH = 50.0f, FIRE_FLAME_DAMAGE = 40.0f;
constexpr float FIRE_WARM = 20.0f, FIRE_WARM_FULL = 5.0f;     // рядом с огнём за тик: +20, при полном холоде +5 в жар
constexpr float FLAME_WARM = 25.0f;                            // в пламени за каждый ожог
constexpr uint64_t FLAME_EVERY = 2000;                         // ожог раз в 2 с
// Кровать
constexpr float BED_REACH = 35.0f, BED_FOOD = 1.0f, BED_WATER = 1.0f, BED_WARM_DAY = 1.0f, BED_WARM_NIGHT = 8.0f;
constexpr float ROOF_WARM_DAY = 1.0f, ROOF_WARM_NIGHT = 8.0f;     // под крышей: прибавляется к биому и шапке (и к кровати)
constexpr float FLYER_COLD_DAY = 2.0f, FLYER_COLD_NIGHT = 10.0f;  // летающий транспорт: столько ещё холода, если биом охлаждает
constexpr bool  OVERHEATING = true;                            // правило "Overheating": можно перегреться


// Номер общего тика (move_tick, 61 мс): растёт в начале каждого. Очереди «на тик позже» хранят номер тика, на котором
// сработать. Удар у оригинала — три тика (debug/door_1795206759769.txt, деревянная стена молотом, 42 удара из 43; один —
// всё пришло разом после лага): тряска [13] — сразу, отдельным сообщением (тик T); твой ATTACK — следующим пакетом юнитов
// (T + 1, медиана 61 мс после тряски); жизнь стены — ещё через тик (T + 2, медиана 119 мс). Остальное от удара прежние логи
// мерили от ATTACK (покраснение игрока, моба, ящика, двери, DELETE сломанного ящика — тиком после ATTACK, ящик убитого
// моба — с ATTACK): то же, сдвинуто вместе с ATTACK. Сразу, как тряска: [7], сбор [3], алерты, содержимое ящика, кража
// (тряска природы и сбор — замер door_1795208335525; содержимое ящика и кража — владелец, 2026-11-22: мерить не нужно)
uint64_t g_tick = 0;
constexpr uint64_t HIT_SHOW_TICKS = 1;     // ATTACK, снаряд лука / посоха, ящик убитого моба
constexpr uint64_t HIT_EFFECT_TICKS = 2;   // урон и покраснение, жизнь построек, двери, DELETE сломанного ящика и моба
// Удары — только на общем тике, и первый, и повторные (зажатая кнопка): раз в 9 тиков = 549 мс. Оригинал: тряска у всех
// ударов за ~50–60 мс до ATTACK, и у повторных (debug/door_1795208335525.txt, камень киркой, 35 ударов; door_1795206759769 —
// стена); темп зажатой кнопкой — в среднем 551 мс (там же), 524…587 (door_1795122399633). Было: повторные — по времени, 550 мс,
// в любом кадре (тряска → ATTACK от 0 до 61 мс). Замедление от удара (next_attack_time, 550 мс) — как было
constexpr uint64_t ATTACK_EVERY_TICKS = 9;

inline void send_to(PlayerData* player, std::string_view data, uWS::OpCode op = uWS::OpCode::BINARY) {
    if (player->ws) player->ws->send(data, op);
}

// Всем, кто сейчас в сети
inline void broadcast(std::string_view data, uWS::OpCode op = uWS::OpCode::BINARY) {
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        if (players[i].alive && players[i].ws) players[i].ws->send(data, op);
    }
}

inline int count_online_players() {
    int n = 0;
    for (int i = 1; i < PLAYER_SLOTS; i++) if (players[i].alive && players[i].ws) n++;
    return n;
}

PlayerData* find_player_by_token(const std::string& token, const std::string& token_id) {
    if (token.empty() || token_id.empty()) return nullptr;
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData& p = players[i];
        if (p.alive && p.token == token && p.token_id == token_id) return &p;
    }
    return nullptr;
}

// Свободный слот или nullptr. Никто не выселяется: игрок покидает мир только смертью.
PlayerData* allocate_player() {
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* slot = &players[i];
        if (slot->alive || slot->dying) continue;   // dying — его DELETE ещё не ушёл (finish_player_deaths)
        *slot = PlayerData{};
        slot->id = static_cast<uint32_t>(i);
        slot->alive = true;
        return slot;
    }
    return nullptr;
}

// Сокет закрылся или его вытеснило новое соединение: игрок остаётся в мире.
// Игрок продолжает жить ровно так, как его оставили: зажатые клавиши, атака, инерция маунта.
// Просто пакеты никому не уходят и ни от кого не приходят, пока кто-то не зайдёт на токен.
void detach_socket(PlayerData* player, uint64_t now) {
    player->ws = nullptr;
    player->offline_since = now;
    player->known.clear();       // при перезаходе всё придёт заново ([1, 0, ...])
    player->cam_valid = false;
}

// ==============================================================================
// ИНВЕНТАРЬ
// player->inventory[id] — количество предмета. Рука и сумка места не занимают.
// ==============================================================================
constexpr int INV_SLOTS_WITHOUT_BAG = 10;   // WORLD.WITHOUT_BAG
constexpr int INV_SLOTS_WITH_BAG = 17;      // WORLD.WITH_BAG; у оригинала с рюкзаком 17 (владелец, скрин 2026-11-21; было 16)

inline bool has_item(const PlayerData* player, int item) {
    return item >= 0 && item < INV_COUNT && player->inventory[item] > 0;
}

// Маска или костюм на голове: быстрее в воде
inline bool has_diving_gear(const PlayerData* player) {
    return player->helmet == INV::DIVING_MASK || player->helmet == INV::SUPER_DIVING_SUIT;
}

// Занятые слоты, как их видит клиент (без руки и сумки)
int inventory_items_count(const PlayerData* player) {
    int used = 0;
    for (int i = 0; i < INV_COUNT; i++) {
        if (i == INV::HAND || i == INV::BAG) continue;
        if (player->inventory[i] > 0) used++;
    }
    return used;
}

// Занятые слоты с учётом места, которое держит за собой идущий крафт
int inventory_slots_used(const PlayerData* player) {
    int used = inventory_items_count(player);
    if (player->crafting && player->craft_recipe >= 0) {
        const int result = RECIPES[player->craft_recipe].result_id;
        if (result != INV::BAG && player->inventory[result] == 0) used++;
    }
    return used;
}

// 10 слотов, +6 с сумкой, + бонус за квесты
inline int inventory_slots_max(const PlayerData* player) {
    return INV_SLOTS_WITHOUT_BAG + player->inv_bonus
         + (player->inventory[INV::BAG] > 0 ? (INV_SLOTS_WITH_BAG - INV_SLOTS_WITHOUT_BAG) : 0);
}

// Доп. слоты (награда за квест). Клиенту об этом пока никто не сообщает: нужен пакет квестов.
inline void add_inventory_bonus(PlayerData* player, int slots) {
    player->inv_bonus = std::max(0, player->inv_bonus + slots);
}

// Поместится ли предмет: он уже лежит в слоте или есть свободный слот
bool can_take_item(const PlayerData* player, int item) {
    if (item < 0 || item >= INV_COUNT || item == INV::HAND) return false;
    if (item == INV::BAG) return player->inventory[INV::BAG] == 0;
    if (player->inventory[item] > 0) return true;
    return inventory_slots_used(player) < inventory_slots_max(player);
}

inline void send_inv_full(PlayerData* player) {
    const uint8_t pkt = 10;   // inv_full
    send_to(player, std::string_view(reinterpret_cast<const char*>(&pkt), 1));
}

// Стопка в инвентаре (владелец, 2026-11-22: игроки фармят по 500 000 ягод и больше — 65535 мало). Хранится в uint32_t;
// потолок — миллиард, чтобы сумма двух стопок влезала в int. Клиенту прибавка уходит в gather [3, id, n] u16 — больше 65535
// за раз несколькими парами (клиент складывает: gather, inv.n[o] += n); у клиента количество — обычное число.
constexpr int INV_STACK_MAX = 1000000000;
inline int stack_room(const PlayerData* p, int item) { return INV_STACK_MAX - static_cast<int>(p->inventory[item]); }
// Добавить в стопку до amount (не выше потолка): сколько добавилось
inline int stack_add(PlayerData* p, int item, int amount) {
    const int added = std::max(0, std::min(amount, stack_room(p, item)));
    p->inventory[item] += static_cast<uint32_t>(added);
    return added;
}
// Пара (id, n) в gather [3, id, n, …]: n у клиента u16 — больше 65535 несколькими парами
inline void gather_push(std::vector<uint16_t>& pkt, int item, int n) {
    for (; n > 0; n -= 65535) {
        pkt.push_back(static_cast<uint16_t>(item));
        pkt.push_back(static_cast<uint16_t>(std::min(n, 65535)));
    }
}

// Выдать предмет и сообщить клиенту. false = не поместился (клиенту уходит inv_full).
bool give_item(PlayerData* player, int item, int amount) {
    if (amount <= 0) return false;
    if (!can_take_item(player, item)) {
        send_inv_full(player);
        return false;
    }
    if (item == INV::BAG) {
        player->inventory[INV::BAG] = 1;
        player->unit_dirty = true;
        const uint8_t pkt = 40;   // get_bag: +6 слотов на клиенте
        send_to(player, std::string_view(reinterpret_cast<const char*>(&pkt), 1));
        return true;
    }
    const int added = stack_add(player, item, amount);
    if (added <= 0) return false;   // стопка на потолке

    // gather: Uint16Array [3, id, количество]; больше 65535 — несколькими парами
    std::vector<uint16_t> pkt{3};
    gather_push(pkt, item, added);
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt.data()), pkt.size() * sizeof(uint16_t)));
    return true;
}

// Предмета больше нет в инвентаре: снять его с игрока, если он был надет или в руке
void unequip_if_gone(PlayerData* player, int item) {
    if (player->inventory[item] > 0) return;
    if (player->equipped_tool == item) {
        player->equipped_tool = INV::HAND;
        player->unit_dirty = true;
    }
    if (player->helmet == item) {
        player->helmet = -1;
        player->unit_dirty = true;
    }
    if (player->vehicle != VEHICLE_NONE && player->vehicle == item) {   // маунт пропал из инвентаря — игрок пешком (0 — это и меч)
        player->vehicle = VEHICLE_NONE;
        player->flying = 0;
        player->speed = player->human_base_speed;
        player->unit_dirty = true;
    }
}

// Маунт, на котором сидишь (владелец, 2026-11-20): пока с него нельзя слезть (скорость выше минимальной), последний не
// выкинуть и не положить в сундук; лишние — можно по одному. Слезть можно — можно и выкинуть: игрок оказывается пешком
// (unequip_if_gone). «Выкинуть всё» [6] маунта, на котором сидишь, — нельзя, даже если их несколько (владелец: как в оригинале)
// Выкинул [6] / [28]: предмет ушёл из инвентаря. Был в руке — юнит ещё два общих тика показывает его (ящик на первом,
// пустая рука на втором, как в оригинале — см. flush_pending_drops); на сервере рука пустая сразу (скорость без оружия)
void drop_from_hand(PlayerData* player, int item) {
    const bool in_hand = (player->equipped_tool == item);
    const bool was_dirty = player->unit_dirty;
    unequip_if_gone(player, item);
    if (in_hand && player->equipped_tool != item) {
        player->hand_lag_item = static_cast<int16_t>(item);
        player->hand_lag_ticks = 2;
        player->unit_dirty = was_dirty;   // юнит с пустой рукой уйдёт на втором тике
    }
}

inline bool mount_locked(const PlayerData* p, int item) {
    // VEHICLE_NONE = 0 — это же id каменного меча (INV::SWORD): без проверки пешком не выкинуть меч
    return p->vehicle != VEHICLE_NONE && item == p->vehicle && p->speed > VEHICLE_MIN_SPEED + 0.01f;
}

const char* const INV_NAMES[] = {
    "sword", "pick", "fur", "pick_gold", "pick_diamond", "sword_gold",
    "sword_diamond", "hand", "pick_wood", "pirate_sword", "earmuffs", "coat",
    "wood_spear", "spear", "gold_spear", "diamond_spear", "dragon_spear", "lava_spear",
    "crab_spear", "reidite_sword", "diamond_protection", "amethyst_protection", "reidite_protection", "explorer_hat",
    "pirate_hat", "stone_helmet", "gold_helmet", "diamond_helmet", "book", "bag",
    "sword_amethyst", "pick_amethyst", "pick_reidite", "amethyst_spear", "reidite_spear", "hammer",
    "hammer_gold", "hammer_diamond", "hammer_amethyst", "hammer_reidite", "cap_scarf", "christmas_hat",
    "elf_hat", "amethyst_helmet", "reidite_helmet", "super_hammer", "shovel", "super_diving_suit",
    "diving_mask", "watering_can_full", "shovel_gold", "shovel_diamond", "shovel_amethyst", "pitchfork",
    "pitchfork2", "spanner", "machete", "sword_wood", "wood_helmet", "dragon_helmet",
    "lava_helmet", "crown_crab", "dragon_sword", "lava_sword", "wood_bow", "stone_bow",
    "gold_bow", "diamond_bow", "amethyst_bow", "reidite_bow", "dragon_bow", "wood_shield",
    "stone_shield", "gold_shield", "diamond_shield", "amethyst_shield", "reidite_shield", "crown_green",
    "crown_orange", "crown_blue", "turban1", "turban2", "pilot_helmet", "hood",
    "peasant", "winter_hood", "winter_peasant", "flower_hat", "fur_hat", "saddle",
    "witch", "nimbus", "wand1", "wand2", "firefly", "wood_arrow",
    "stone_arrow", "gold_arrow", "diamond_arrow", "amethyst_arrow", "reidite_arrow", "dragon_arrow",
    "emerald_sword", "emerald_spear", "emerald_helmet",
    "wood_axe", "stone_axe", "gold_axe", "diamond_axe", "amethyst_axe", "reidite_axe",
    "shovel_reidite", "pick_emerald", "hammer_emerald", "shovel_emerald", "pick_aquamarine",
    "aquamarine_sword", "aquamarine_spear", "aquamarine_helmet", "emerald_shield",
    "stone", "wood", "plant", "gold", "diamond", "fire",
    "workbench", "seed", "meat", "cooked_meat", "big_fire", "furnace",
    "paper", "amethyst", "amethyst_wall", "amethyst_spike", "amethyst_door", "bridge",
    "sand", "bottle_full", "bottle_empty", "kraken_skin", "watering_can", "flour",
    "wheat_seed", "cookie", "wild_wheat", "windmill", "cake", "foodfish",
    "foodfish_cooked", "scales", "ground", "plot", "ice", "bread",
    "bread_oven", "sandwich", "fur_winter", "blue_cord", "lock", "dragon_heart",
    "lava_heart", "resurrection", "emerald_machine", "extractor_machine_stone", "extractor_machine_gold", "extractor_machine_diamond",
    "extractor_machine_amethyst", "extractor_machine_reidite", "lockpick", "totem", "spike", "cord",
    "wall", "stone_wall", "gold_wall", "diamond_wall", "wood_door", "chest",
    "stone_spike", "gold_spike", "diamond_spike", "stone_door", "gold_door", "diamond_door",
    "fur_wolf", "gemme_green", "gemme_orange", "gemme_blue", "special_fur", "special_fur_2",
    "bucket_full", "bucket_empty", "well", "sign", "dragon_cube", "dragon_orb",
    "lava_cube", "lava_orb", "pumpkin_seed", "pumpkin", "roof", "garlic_seed",
    "garlic", "thornbush_seed", "thornbush", "bandage", "crab_stick", "crab_loot",
    "bed", "sugar_can", "candy", "garland", "reidite", "flame",
    "carrot_seed", "carrot", "tomato_seed", "tomato", "watermelon_seed", "watermelon",
    "aloe_vera_seed", "aloe_vera", "wood_door_spike", "stone_door_spike", "gold_door_spike", "diamond_door_spike",
    "amethyst_door_spike", "reidite_wall", "reidite_door", "reidite_spike", "reidite_door_spike", "wood_tower",
    "penguin_feather", "boat", "sled", "mount_boar", "crab_boss", "baby_dragon",
    "baby_lava", "hawk", "plane", "hawk_feather", "vulture_feather", "cactus",
    "emerald", "pitchfork_part", "pilot_glasses", "fur_boar", "sandworm_juice", "baby_mammoth",
    "fur_mammoth", "golden_hen", "vulture", "parrot",
};
static_assert(sizeof(INV_NAMES) / sizeof(INV_NAMES[0]) == INV_COUNT, "INV_NAMES должен совпадать с перечнем INV");

// Имя предмета -> id. Понимает имена из перечня INV, несколько имён оригинала и просто число. -1 = нет такого.
int find_item_by_name(std::string name) {
    for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    static const std::pair<const char*, int> aliases[] = {
        {"sword_pirate", INV::PIRATE_SWORD}, {"sword_reidite", INV::REIDITE_SWORD}, {"scarf", INV::CAP_SCARF},
        {"cookies", INV::COOKIE}, {"fish", INV::FOODFISH}, {"cooked_fish", INV::FOODFISH_COOKED},
        {"boar", INV::MOUNT_BOAR}, {"claw", INV::CRAB_LOOT}, {"baby_dragon_mount", INV::BABY_DRAGON},
        {"extractor_stone", INV::EXTRACTOR_MACHINE_STONE}, {"extractor_gold", INV::EXTRACTOR_MACHINE_GOLD},
        {"extractor_diamond", INV::EXTRACTOR_MACHINE_DIAMOND}, {"extractor_amethyst", INV::EXTRACTOR_MACHINE_AMETHYST},
        {"extractor_reidite", INV::EXTRACTOR_MACHINE_REIDITE},
        {"wood_spike_door", INV::WOOD_DOOR_SPIKE}, {"stone_spike_door", INV::STONE_DOOR_SPIKE},
        {"gold_spike_door", INV::GOLD_DOOR_SPIKE}, {"diamond_spike_door", INV::DIAMOND_DOOR_SPIKE},
        {"amethyst_spike_door", INV::AMETHYST_DOOR_SPIKE}, {"reidite_spike_door", INV::REIDITE_DOOR_SPIKE},
        {"reidite_shovel", INV::SHOVEL_REIDITE}, {"sword_emerald", INV::EMERALD_SWORD},
        {"spear_emerald", INV::EMERALD_SPEAR}, {"helmet_emerald", INV::EMERALD_HELMET},
        {"emerald_pickaxe", INV::PICK_EMERALD}, {"emerald_hammer", INV::HAMMER_EMERALD},
        {"emerald_shovel", INV::SHOVEL_EMERALD}, {"aquamarine_pickaxe", INV::PICK_AQUAMARINE},
        {"sword_aquamarine", INV::AQUAMARINE_SWORD}, {"spear_aquamarine", INV::AQUAMARINE_SPEAR},
        {"helmet_aquamarine", INV::AQUAMARINE_HELMET},
        // имена из конфига лута оригинала: башня, шлем краба, защиты от жара (редактор: warm_protection 2 / warm_protection2 4 /
        // warm_protection3 6 — алмазная, аметистовая, рейдитовая)
        {"tower", INV::WOOD_TOWER}, {"crab_helmet", INV::CROWN_CRAB}, {"warm_protection", INV::DIAMOND_PROTECTION},
        {"warm_protection2", INV::AMETHYST_PROTECTION}, {"warm_protection3", INV::REIDITE_PROTECTION},
    };
    for (const auto& a : aliases) if (name == a.first) return a.second;
    for (int i = 0; i < INV_COUNT; i++) if (name == INV_NAMES[i]) return i;
    if (!name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isdigit(c); })) {
        const int id = std::atoi(name.c_str());
        if (id >= 0 && id < INV_COUNT) return id;
    }
    return -1;
}

// ==============================================================================
// КРАФТ
// ==============================================================================
// Рецепт есть в этом режиме (CraftRecipe::modes; у клиента — поле m, recipe_in_mode в const.js): изумрудный молот — только
// Forest, аквамариновые копьё и шлем — только sea farm (владелец, 2026-11-23). Чужого режима — как будто рецепта нет
// Номер крафта, у которого в sea farm своя запись (MODE_BIT_SEAFARM; и «не крафтится» — со шляпой с цветком): запись «во всех
// режимах» с этим номером в sea farm прячется
bool seafarm_hides(int craft_id) {
    static const std::vector<bool> hidden = [] {
        std::vector<bool> h(256, false);
        for (const auto& r : RECIPES)
            if (r.modes == MODE_BIT_SEAFARM && r.craft_id < 256) h[r.craft_id] = true;
        return h;
    }();
    return craft_id >= 0 && craft_id < 256 && hidden[craft_id];
}

inline bool recipe_in_mode(const CraftRecipe& r) {
    if (r.modes != 0) return (r.modes & (1u << game_mode)) != 0;
    return !(seafarm_mode() && seafarm_hides(r.craft_id));
}

// Рецепт этого режима (своя запись sea farm — раньше записи normal с тем же номером)
int find_recipe(int craft_id) {
    for (size_t i = 0; i < RECIPES.size(); i++)
        if (RECIPES[i].craft_id == craft_id && recipe_in_mode(RECIPES[i])) return static_cast<int>(i);
    return -1;
}

// Рецепт предмета для разбора и лута со слома: этого режима, а нет — любой. Клиент на [46] кладёт ресурсы по своему рецепту с
// тем же номером — у него он тот же (handshake [25]); у «не крафтится» sea farm — шляпа (80 % от 1 — 0) и ресурсы экстрактора
int find_recipe_for_item(int item) {
    int any = -1;
    for (size_t i = 0; i < RECIPES.size(); i++) {
        if (RECIPES[i].result_id != item) continue;
        if (recipe_in_mode(RECIPES[i])) return static_cast<int>(i);
        if (any < 0 && RECIPES[i].modes == 0) any = static_cast<int>(i);
    }
    return any;
}

// Handshake [25] в sea farm: рецепты, которые там другие (как у оригинала — {item, recipe, workbench, fire, water, well, time}),
// и «не крафтится» — со шляпой с цветком; у клиента new_recipes меняет свои по номеру крафта. В остальных режимах — []
std::string seafarm_recipes_json() {
    if (!seafarm_mode()) return "[]";
    json list = json::array();
    for (const auto& r : RECIPES) {
        if (r.modes != MODE_BIT_SEAFARM) continue;
        bool has_normal = false;   // своя у клиента есть и в других режимах (иначе — только sea farm, как аквамарин: поле m)
        for (const auto& o : RECIPES) if (o.craft_id == r.craft_id && o.modes == 0) { has_normal = true; break; }
        if (!has_normal) continue;
        json reqs = json::array();
        for (const auto& q : r.reqs) reqs.push_back({static_cast<int>(q.item), static_cast<int>(q.amount)});
        list.push_back({{"item", static_cast<int>(r.craft_id)}, {"recipe", reqs}, {"workbench", r.req_workbench},
                        {"fire", r.req_fire}, {"water", r.req_water}, {"well", r.req_well},
                        {"time", r.time > 0.0f ? std::lround(1.0f / r.time) : 0}});
    }
    return list.dump();
}

// Sea farm: стартовый набор (скрин владельца, 2026-11-25 — как в конфиге 2024, только вместо полной лейки бинт: поливать не надо)
// и рюкзак. Порядок — как в инвентаре на скрине. Костра и 2 ягод normal нет
const std::pair<int, int> SEAFARM_STARTER_KIT[] = {
    {INV::PLANT, 50}, {INV::WHEAT_SEED, 5}, {INV::BIG_FIRE, 3}, {INV::PLOT, 50}, {INV::BRIDGE, 30}, {INV::FUR_WOLF, 4},
    {INV::CORD, 20}, {INV::FUR, 5}, {INV::WINDMILL, 1}, {INV::BOAT, 1}, {INV::PENGUIN_FEATHER, 20}, {INV::CHEST, 5},
    {INV::WORKBENCH, 1}, {INV::BANDAGE, 1},
};

// Рядом ли нужная станция. Вода — природная; верстак, огонь и колодец появятся вместе с постройками.
// Станции считаются по постройкам рядом (блок ПОСТРОЙКИ ниже), вода — природная
bool near_workbench(const PlayerData* player);
bool near_fire(const PlayerData* player);
bool near_well(const PlayerData* player);
void use_well_charge(const PlayerData* player);
bool near_water(const PlayerData* player);

// Клиент выбрал рецепт [7, craft_id]
// quiet — авто-крафт: не вышло — молча (без [10] «инвентарь полон» на каждой попытке)
void start_craft(PlayerData* player, int craft_id, uint64_t now, bool quiet = false) {
    if (player->crafting) return;
    const int index = find_recipe(craft_id);
    if (index < 0) return;
    const CraftRecipe& recipe = RECIPES[index];
    const int result = recipe.result_id;

    if (recipe.req_workbench && !near_workbench(player)) return;
    if (recipe.req_fire && !near_fire(player)) return;
    if (recipe.req_water && !near_water(player)) return;
    if (recipe.req_well && !near_well(player)) return;

    // Сумка одна на жизнь: вторую скрафтить нельзя
    if (result == INV::BAG && player->inventory[INV::BAG] > 0) return;

    for (const auto& req : recipe.reqs) {
        if (player->inventory[req.item] < req.amount) return;
    }

    // Место под результат. Оно есть, если: это сумка (слот не занимает), предмет уже лежит в
    // инвентаре (стакнется), есть свободный слот, либо рецепт забирает какой-то предмет целиком.
    if (result != INV::BAG && player->inventory[result] == 0) {
        int used_after = inventory_items_count(player);
        for (const auto& req : recipe.reqs) {
            if (req.item != INV::HAND && req.item != INV::BAG && req.amount > 0 &&
                player->inventory[req.item] == req.amount) used_after--;
        }
        if (used_after >= inventory_slots_max(player)) {
            if (!quiet) send_inv_full(player);
            return;
        }
    }

    for (const auto& req : recipe.reqs) {
        player->inventory[req.item] -= req.amount;
        unequip_if_gone(player, req.item);
    }
    player->last_craft = craft_id;   // авто-крафт повторяет последний

    float seconds = (recipe.time > 0.0f) ? (1.0f / recipe.time) : 0.0f;
    if (player->equipped_tool == INV::BOOK) seconds /= 3.0f;   // с книгой втрое быстрее, как на клиенте
    player->crafting = 1;
    player->craft_recipe = index;
    player->craft_end_time = now + static_cast<uint64_t>(seconds * 1000.0f);

    // build_ok: клиент сам спишет ингредиенты и запустит полоску
    const uint8_t pkt[2] = {9, static_cast<uint8_t>(craft_id)};
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), 2));
}

// Крафт доделан: предмет в инвентарь. Работает и у игрока без соединения.
// ===== Очки (вики Starve.io «Points», debug/Starve_wiki_points.html; владелец) =====
// Добыча, за штуку: дерево 1, камень 2, золото 3, алмаз 4, аметист 5, рейдит и изумруд 20, ягоды с куста 2, кактус 20
// (владелец; в вики 2). Лопатой минералы — так же, земля / песок / лёд — 0 (в вики их нет; TODO: сверить с оригиналом).
// Урожай с посаженного — 3 за сбор, вилами 6, золотыми вилами 3 (вики «3, вилами 6»; золотые — замер владельца, баг оригинала,
// оставляем). Мобы и приручение — таблица мобов (совпадает с вики).
// Прожил день — 500 (score_per_day; каждые DAY_LENGTH от появления игрока, не по рассвету — владелец), чужая постройка — 10 (score_per_grind), убийство игрока — 15 % его очков (score_per_kill; в вики
// 1/10 — устарело, владелец), призрак — 10 % (когда будет). Крафт — craft_score
constexpr uint32_t SCORE_HARVEST = 3, SCORE_HARVEST_PITCHFORK = 6;   // золотые вилы — 3, как рукой
constexpr uint32_t SCORE_PER_DAY = 500;
constexpr uint32_t SCORE_PER_GRIND = 10;
constexpr uint32_t SCORE_STILL_MOB_PICKUP = 2;   // дикая пшеница / алоэ: вики 52 / 102 = очки моба 50 / 100 + 2. TODO: сверить

constexpr uint32_t gather_score(int item) {
    switch (item) {
        case INV::WOOD:     return 1;
        case INV::STONE:    return 2;
        case INV::GOLD:     return 3;
        case INV::DIAMOND:  return 4;
        case INV::AMETHYST: return 5;
        case INV::REIDITE:  return 20;
        case INV::EMERALD:  return 20;
        case INV::PLANT:    return 2;
        case INV::CACTUS:   return 20;
        default:            return 0;
    }
}

// Крафт — модель вики: вверх(2 × время рецепта в секундах + Σ количество × цена ингредиента). С нашими рецептами сходится
// со всей таблицей вики (140 предметов), кроме бутылок — у них 0 (исключение и в вики). Время — из рецепта (книга не
// влияет), очки — только за готовый предмет. Цены — вики; ягоды и пшеница там «больше 0 и до 1/3» — берём 0.2 (TODO)
constexpr double ingredient_score(int item) {
    switch (item) {
        case INV::WOOD: return 0.2;
        case INV::STONE: return 0.3;
        case INV::GOLD: return 0.5;
        case INV::DIAMOND: return 0.7;
        case INV::AMETHYST: return 0.9;
        case INV::REIDITE: case INV::EMERALD: return 1.8;
        case INV::PUMPKIN: case INV::CARROT: case INV::TOMATO: case INV::THORNBUSH: case INV::GARLIC:
        case INV::WATERMELON: case INV::ALOE_VERA: return 1.0;
        case INV::PLANT: case INV::WILD_WHEAT: return 0.2;
        case INV::MEAT: case INV::FUR: case INV::CRAB_LOOT: return 30.0;
        case INV::FOODFISH: case INV::SCALES: case INV::VULTURE_FEATHER: return 40.0;
        case INV::CORD: case INV::FUR_WOLF: case INV::FUR_BOAR: case INV::FLAME: return 50.0;
        case INV::FUR_WINTER: return 60.0;
        case INV::FUR_MAMMOTH: case INV::DRAGON_HEART: return 200.0;
        case INV::HAWK_FEATHER: return 10.0;
        case INV::PENGUIN_FEATHER: case INV::CRAB_STICK: return 20.0;
        case INV::LAVA_HEART: return 400.0;
        case INV::SANDWORM_JUICE: return 1000.0;
        case INV::KRAKEN_SKIN: return 2000.0;
        case INV::GEMME_GREEN: case INV::GEMME_ORANGE: case INV::GEMME_BLUE:
        case INV::SPECIAL_FUR: case INV::SPECIAL_FUR_2: return 3000.0;
        case INV::DRAGON_ORB: case INV::DRAGON_CUBE: return 4000.0;
        case INV::LAVA_ORB: case INV::LAVA_CUBE: case INV::PITCHFORK_PART: case INV::PILOT_GLASSES: return 8000.0;
        default: return 0.0;   // песок, земля, лёд, мука, бумага, синяя нить, скрафченные предметы
    }
}

uint32_t craft_score(const CraftRecipe& r) {
    if (r.result_id == INV::BOTTLE_EMPTY || r.result_id == INV::BOTTLE_FULL) return 0;
    const double secs = (r.time > 0.0f) ? std::round(1000.0 / r.time) / 1000.0 : 0.0;   // 1/90 во float — ровно 90 с
    double s = 2.0 * secs;
    for (const auto& q : r.reqs) s += q.amount * ingredient_score(q.item);
    return static_cast<uint32_t>(std::ceil(s - 1e-6));
}

void quest_fail_alone(struct PlayerData* p);   // квесты — у update_biomes
void quest_done(struct PlayerData* p, int q);
void quest_fail(struct PlayerData* p, int q);

// ===== Киты (магазин после смерти) =====
// Новая жизнь (не перезаход): клиент открывает магазин, «банк» — handshake [13] (банк токена; свой счёт — 0).
// [21, кит] (1..10): цена ≤ банка — минус цена с банка (остаток остаётся), [35, кит] (kit_ok): клиент сам кладёт предметы по таблице KIT — сервер так
// же, по порядку, пока есть свободный слот (рюкзак — +6 слотов). Один кит за жизнь. Таблица — из клиента (network/client.js,
// KIT): с вики «Survival kits» почти совпадает (у строителя в клиенте кровать вместо каменного копья, у вора 1 ключ, не 4,
// в клиенте ещё морской кит). Магазин закрывается пакетом [60] (hide_shop_kit) ровно через минуту после появления.
constexpr uint64_t KIT_SHOP_MS = 60000;   // владелец: ровно минута после появления
struct KitItem { int item; int amount; };
struct Kit { uint32_t price; std::vector<KitItem> items; };
const std::vector<Kit> KITS = {
    {1000, {{INV::FIRE, 2}, {INV::COOKED_MEAT, 1}, {INV::PLANT, 8}, {INV::BREAD, 1}}},
    {2000, {{INV::BIG_FIRE, 2}, {INV::PICK_WOOD, 1}, {INV::COOKED_MEAT, 2}, {INV::PLANT, 16}, {INV::BREAD, 2}}},
    {4000, {{INV::BIG_FIRE, 3}, {INV::PICK, 1}, {INV::COOKED_MEAT, 4}, {INV::PLANT, 20}, {INV::BREAD, 4}, {INV::WORKBENCH, 1}, {INV::STONE, 80}, {INV::WOOD, 140}}},
    {8000, {{INV::BAG, 1}, {INV::BIG_FIRE, 4}, {INV::PICK_GOLD, 1}, {INV::COOKED_MEAT, 6}, {INV::PLANT, 30}, {INV::BREAD, 6}, {INV::WORKBENCH, 1}, {INV::STONE, 150}, {INV::WOOD, 200}, {INV::GOLD, 60}, {INV::BOTTLE_FULL, 2}}},
    {16000, {{INV::BAG, 1}, {INV::PICK_DIAMOND, 1}, {INV::BED, 1}, {INV::CAKE, 7}, {INV::BOTTLE_FULL, 2}, {INV::BIG_FIRE, 2}, {INV::FURNACE, 1}, {INV::STONE_WALL, 15}, {INV::STONE_DOOR, 2}, {INV::TOTEM, 1}, {INV::SPANNER, 1}, {INV::STONE, 200}, {INV::WOOD, 300}}},
    {16000, {{INV::BAG, 1}, {INV::COAT, 1}, {INV::SHOVEL_GOLD, 1}, {INV::PICK_GOLD, 1}, {INV::CAKE, 10}, {INV::BOTTLE_FULL, 4}, {INV::BIG_FIRE, 6}, {INV::BANDAGE, 3}, {INV::BOOK, 1}, {INV::STONE, 200}, {INV::WOOD, 300}}},
    {16000, {{INV::BAG, 1}, {INV::HOOD, 1}, {INV::HAMMER_GOLD, 1}, {INV::BANDAGE, 3}, {INV::PICK_GOLD, 1}, {INV::CAKE, 7}, {INV::BOTTLE_FULL, 2}, {INV::BIG_FIRE, 4}, {INV::STONE, 150}, {INV::WOOD, 200}, {INV::LOCKPICK, 1}}},
    {16000, {{INV::BAG, 1}, {INV::PEASANT, 1}, {INV::PICK_GOLD, 1}, {INV::CAKE, 7}, {INV::BOTTLE_FULL, 2}, {INV::BIG_FIRE, 4}, {INV::WINDMILL, 2}, {INV::BREAD_OVEN, 4}, {INV::PLOT, 10}, {INV::WHEAT_SEED, 6}, {INV::SEED, 4}, {INV::WATERING_CAN_FULL, 1}, {INV::WOOD, 500}}},
    {16000, {{INV::BAG, 1}, {INV::PICK_GOLD, 1}, {INV::FOODFISH_COOKED, 16}, {INV::BOTTLE_FULL, 1}, {INV::BIG_FIRE, 6}, {INV::BANDAGE, 3}, {INV::DIVING_MASK, 1}, {INV::SWORD, 1}, {INV::BRIDGE, 16}, {INV::STONE, 150}, {INV::WOOD, 200}}},
    {20000, {{INV::BAG, 1}, {INV::PICK_GOLD, 1}, {INV::CAKE, 1}, {INV::BOTTLE_FULL, 1}, {INV::BIG_FIRE, 3}, {INV::BANDAGE, 3}, {INV::GOLD_HELMET, 1}, {INV::SWORD_GOLD, 1}, {INV::DIAMOND_SPEAR, 1}, {INV::GOLD_SPIKE, 2}, {INV::STONE, 50}, {INV::WOOD, 100}}},
};

void close_kit_shop(PlayerData* player) {
    if (!player->kit_shop) return;
    player->kit_shop = false;
    const uint8_t pkt = 60;   // hide_shop_kit
    send_to(player, std::string_view(reinterpret_cast<const char*>(&pkt), 1));
}

void buy_kit(PlayerData* player, int k) {
    if (!player->kit_shop || k < 1 || k > static_cast<int>(KITS.size())) return;
    const Kit& kit = KITS[k - 1];
    if (!player->bank_holder) return;
    TokenBank* bank = token_bank_get(player->token, get_time_ms());
    if (!bank || bank->points < kit.price) return;
    bank->points -= kit.price;   // остаток остаётся на токене
    quest_fail_alone(player);   // кит — провал квестов «одному» (владелец)
    player->kit_shop = false;   // клиент сам закрыл магазин
    for (const auto& it : kit.items) {
        if (inventory_slots_used(player) >= inventory_slots_max(player)) break;   // как клиент: место кончилось — дальше не кладёт
        if (it.item == INV::BAG) { player->inventory[INV::BAG] = 1; player->unit_dirty = true; continue; }
        stack_add(player, it.item, it.amount);
    }
    const uint8_t pkt[2] = {35, static_cast<uint8_t>(k)};   // kit_ok
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), 2));
}

// Сломал постройку — ломавшему 2/3 каждого ингредиента её рецепта, вниз (владелец, замер: рейдитовый экстрактор 90 аметиста +
// 180 рейдита → 60 + 120; семечко пшеницы из 3 пшеницы → 2; рейдитовая дверь с шипами 1 рейдитовая дверь + 80 рейдита + 60 золота →
// 0 + 53 + 40). Одним gather [3, id, n, …], как ящик; не влезает — пропадает, [10] (владелец: в оригинале просто пропадает).
// Только когда сломал игрок (мобы и смерть владельца — без ресурсов)
void give_building_loot(PlayerData* player, int item) {
    if (item < 0 || item >= INV_COUNT) return;
    const int ri = find_recipe_for_item(item);   // рецепт этого режима (sea farm — свой)
    if (ri < 0) return;
    const CraftRecipe* r = &RECIPES[ri];
    bool full = false;
    std::vector<uint16_t> pkt{3};
    for (const auto& q : r->reqs) {
        const int amount = q.amount * 2 / 3;
        if (amount <= 0) continue;
        if (!can_take_item(player, q.item)) { full = true; continue; }
        gather_push(pkt, q.item, stack_add(player, q.item, amount));
    }
    if (pkt.size() > 1)
        send_to(player, std::string_view(reinterpret_cast<const char*>(pkt.data()), pkt.size() * sizeof(uint16_t)));
    if (full) send_inv_full(player);
}

// ===== Разбор (recycle) =====
// [29, предмет]: у верстака (у клиента кнопка «разобрать» — только там), не во время крафта. Разбираются предметы с флагом
// клиента INV_INFOS[…].recycle = 1 (ресурсы, бумага и т. п. — нет; владелец) и с рецептом. Вещь пропадает сразу
// (владелец; наш клиент сам не убирает — [11, id, 1]), [45, рецепт] — у клиента пошёл таймер: время крафта / 8, книга не
// ускоряет (клиент do_recycle, владелец). Конец — [46, рецепт]: клиент сам кладёт по 80 % каждого ингредиента, вниз
// (замер: мост 15 → 12, печь 40 + 40 → 32 + 32, рейдитовая стена 1 аметистовая стена + 5 рейдита → 0 + 4, рейдитовый
// экстрактор 90 + 180 → 72 + 144), — по очереди, и ингредиент, которого нет и под который нет места, пропадает (как клиент).
// Отменил [31] или умер — ни вещи, ни ресурсов (владелец). Очков за разбор нет (за крафт — только за готовый)
constexpr int RECYCLE_SPEEDUP = 8;

bool item_recyclable(int item) {
    switch (item) {
        case INV::WOOD_ARROW: case INV::STONE_ARROW: case INV::GOLD_ARROW: case INV::DIAMOND_ARROW:
        case INV::AMETHYST_ARROW: case INV::REIDITE_ARROW: case INV::FIRE: case INV::BED: case INV::WORKBENCH:
        case INV::SWORD: case INV::PICK: case INV::PICK_GOLD: case INV::PICK_DIAMOND: case INV::SWORD_WOOD:
        case INV::SWORD_GOLD: case INV::SWORD_DIAMOND: case INV::PICK_WOOD: case INV::WALL: case INV::SPIKE:
        case INV::BIG_FIRE: case INV::BANDAGE: case INV::STONE_WALL: case INV::GOLD_WALL: case INV::DIAMOND_WALL:
        case INV::WOOD_DOOR: case INV::CHEST: case INV::STONE_SPIKE: case INV::GOLD_SPIKE: case INV::DIAMOND_SPIKE:
        case INV::STONE_DOOR: case INV::GOLD_DOOR: case INV::DIAMOND_DOOR: case INV::EARMUFFS: case INV::COAT:
        case INV::WOOD_SPEAR: case INV::SPEAR: case INV::GOLD_SPEAR: case INV::DIAMOND_SPEAR: case INV::CRAB_SPEAR:
        case INV::FURNACE: case INV::EXPLORER_HAT: case INV::PIRATE_HAT: case INV::FLOWER_HAT: case INV::FUR_HAT:
        case INV::WOOD_HELMET: case INV::STONE_HELMET: case INV::GOLD_HELMET: case INV::DIAMOND_HELMET:
        case INV::BOOK: case INV::BAG: case INV::SWORD_AMETHYST: case INV::PICK_AMETHYST: case INV::AMETHYST_SPEAR:
        case INV::HAMMER: case INV::HAMMER_GOLD: case INV::HAMMER_DIAMOND: case INV::HAMMER_AMETHYST:
        case INV::HAMMER_REIDITE: case INV::AMETHYST_WALL: case INV::AMETHYST_SPIKE: case INV::AMETHYST_DOOR:
        case INV::CAP_SCARF: case INV::LOCK: case INV::RESURRECTION: case INV::LOCKPICK: case INV::TOTEM:
        case INV::AMETHYST_HELMET: case INV::SUPER_HAMMER: case INV::BRIDGE: case INV::WOOD_TOWER: case INV::SHOVEL:
        case INV::WINDMILL: case INV::SUPER_DIVING_SUIT: case INV::DIVING_MASK: case INV::PLOT: case INV::SHOVEL_GOLD:
        case INV::SHOVEL_DIAMOND: case INV::SHOVEL_AMETHYST: case INV::SPANNER: case INV::MACHETE:
        case INV::BREAD_OVEN: case INV::WOOD_SHIELD: case INV::STONE_SHIELD: case INV::GOLD_SHIELD:
        case INV::DIAMOND_SHIELD: case INV::AMETHYST_SHIELD: case INV::REIDITE_SHIELD: case INV::WOOD_BOW:
        case INV::STONE_BOW: case INV::GOLD_BOW: case INV::DIAMOND_BOW: case INV::AMETHYST_BOW: case INV::REIDITE_BOW:
        case INV::HOOD: case INV::PEASANT: case INV::BUCKET_EMPTY: case INV::WELL: case INV::SIGN: case INV::ROOF:
        case INV::CROWN_CRAB: case INV::TURBAN1: case INV::TURBAN2: case INV::PILOT_HELMET:
        case INV::EXTRACTOR_MACHINE_STONE: case INV::EXTRACTOR_MACHINE_GOLD: case INV::EXTRACTOR_MACHINE_DIAMOND:
        case INV::EXTRACTOR_MACHINE_AMETHYST: case INV::EXTRACTOR_MACHINE_REIDITE: case INV::PITCHFORK:
        case INV::WOOD_DOOR_SPIKE: case INV::STONE_DOOR_SPIKE: case INV::GOLD_DOOR_SPIKE:
        case INV::DIAMOND_DOOR_SPIKE: case INV::AMETHYST_DOOR_SPIKE: case INV::DIAMOND_PROTECTION:
        case INV::AMETHYST_PROTECTION: case INV::REIDITE_PROTECTION: case INV::REIDITE_SWORD: case INV::REIDITE_SPEAR:
        case INV::REIDITE_HELMET: case INV::EMERALD_SWORD: case INV::EMERALD_SPEAR: case INV::EMERALD_HELMET:
        case INV::WOOD_AXE: case INV::STONE_AXE: case INV::GOLD_AXE: case INV::DIAMOND_AXE:
        case INV::AMETHYST_AXE: case INV::REIDITE_AXE:
        case INV::REIDITE_DOOR_SPIKE: case INV::REIDITE_DOOR: case INV::REIDITE_SPIKE: case INV::REIDITE_WALL:
        case INV::PICK_REIDITE: case INV::BOAT: case INV::SLED: case INV::SADDLE:
        case INV::SHOVEL_REIDITE: case INV::HAMMER_EMERALD:   // с рецептом; аквамариновые — нет (из 1 изумруда 80 % — 0)
            return true;
        default:
            return false;
    }
}

void start_recycle(PlayerData* player, int item, uint64_t now) {
    // Рюкзак не разбирается (владелец; клиент флагом разрешает, но в оригинале нельзя)
    if (item == INV::BAG) return;
    if (player->crafting || item < 0 || item >= INV_COUNT || !item_recyclable(item)) return;
    if (player->inventory[item] == 0 || !near_workbench(player)) return;
    const int index = find_recipe_for_item(item);   // рецепт этого режима (sea farm — свой)
    if (index < 0) return;
    // Sea farm, «не крафтится» (шляпа с цветком в рецепте): разбор дал бы 0 (80 % от 1 шляпы), а вещь бы пропала — не разбираем
    for (const auto& q : RECIPES[index].reqs) if (q.item == INV::FLOWER_HAT) return;
    player->inventory[item] -= 1;
    unequip_if_gone(player, item);
    player->last_recycle = item;   // авто-разбор повторяет последний
    const uint8_t dec[3] = {11, static_cast<uint8_t>(item), 1};
    send_to(player, std::string_view(reinterpret_cast<const char*>(dec), sizeof(dec)));
    const float seconds = (RECIPES[index].time > 0.0f) ? (1.0f / RECIPES[index].time) / RECYCLE_SPEEDUP : 0.0f;
    player->crafting = 2;   // 2 — разбор
    player->craft_recipe = index;
    player->craft_end_time = now + static_cast<uint64_t>(seconds * 1000.0f);
    const uint8_t pkt[2] = {45, static_cast<uint8_t>(RECIPES[index].craft_id)};   // recycle_ok
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), 2));
}

void finish_recycle(PlayerData* player) {
    const CraftRecipe& r = RECIPES[player->craft_recipe];
    player->crafting = 0;
    player->craft_recipe = -1;
    // Разбирать можно и при полном инвентаре (владелец, 2026-11-21): предмет был один — его слот освободился ещё на старте
    // разбора, ресурс встаёт туда; не влезло — ресурс пропадает, и если пропал хоть один — «инвентарь полон» [10]
    bool lost = false;
    for (const auto& req : r.reqs) {
        const int amount = req.amount * 4 / 5;   // 80 %, вниз
        if (amount <= 0) continue;
        if (!can_take_item(player, req.item)) { lost = true; continue; }
        stack_add(player, req.item, amount);
    }
    const uint8_t pkt[2] = {46, static_cast<uint8_t>(r.craft_id)};   // recycle_stop: клиент сам кладёт ресурсы
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), 2));
    if (lost) send_inv_full(player);
}

void finish_craft(PlayerData* player) {
    if (player->crafting == 2) { finish_recycle(player); return; }
    const int result = RECIPES[player->craft_recipe].result_id;
    player->score += craft_score(RECIPES[player->craft_recipe]);
    if (RECIPES[player->craft_recipe].req_well) use_well_charge(player);
    player->crafting = 0;
    player->craft_recipe = -1;

    if (result == INV::BAG) { player->inventory[INV::BAG] = 1; player->unit_dirty = true; }
    else stack_add(player, result, 1);

    // build_stop: клиент сам добавит предмет (или расширит инвентарь, если это сумка)
    const uint8_t pkt[2] = {8, static_cast<uint8_t>(result)};
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), 2));
}

// Клиент отменил крафт [31]. Ингредиенты не возвращаются: клиент их тоже не возвращает.
void cancel_craft(PlayerData* player) {
    if (!player->crafting) return;
    player->crafting = 0;
    player->craft_recipe = -1;
    const uint8_t pkt = 2;   // cancel_craft
    send_to(player, std::string_view(reinterpret_cast<const char*>(&pkt), 1));
}

// Поле info юнита-игрока: предмет в руке (младшие 7 бит) + шлем * 128 + 0x4000, если есть сумка.
// Так его разбирает клиент в Item.update: clothe = floor(info / 128), right = остаток.
inline uint16_t player_unit_info(const PlayerData* player) {
    const int shown = player->hand_lag_ticks > 0 ? player->hand_lag_item : player->equipped_tool;   // выкинул — тик спустя
    const uint16_t right = player->ghost ? 2 : (static_cast<uint16_t>(shown) & 0x7F);   // 2 — WORLD.GHOST
    const uint16_t clothe = (!player->ghost && player->helmet > 0) ? (static_cast<uint16_t>(player->helmet) & 0x7F) : 0;
    return static_cast<uint16_t>(right | (clothe << 7) | (player->inventory[INV::BAG] > 0 ? 0x4000 : 0));
}

// Что из инвентаря надевается на голову (как в select_inv клиента)
bool is_head_item(int id) {
    switch (id) {
        case INV::CROWN_GREEN: case INV::CROWN_ORANGE: case INV::CROWN_BLUE:
        case INV::WOOD_HELMET: case INV::STONE_HELMET: case INV::GOLD_HELMET: case INV::DIAMOND_HELMET:
        case INV::AMETHYST_HELMET: case INV::REIDITE_HELMET: case INV::EMERALD_HELMET: case INV::AQUAMARINE_HELMET:
        case INV::DIAMOND_PROTECTION: case INV::AMETHYST_PROTECTION: case INV::REIDITE_PROTECTION:
        case INV::DRAGON_HELMET: case INV::LAVA_HELMET: case INV::WITCH: case INV::CROWN_CRAB:
        case INV::SUPER_DIVING_SUIT:
        case INV::EARMUFFS: case INV::HOOD: case INV::PEASANT: case INV::WINTER_PEASANT: case INV::COAT:
        case INV::CAP_SCARF: case INV::FUR_HAT: case INV::PILOT_HELMET: case INV::TURBAN1: case INV::TURBAN2:
        case INV::CHRISTMAS_HAT: case INV::ELF_HAT: case INV::WINTER_HOOD: case INV::EXPLORER_HAT:
        case INV::PIRATE_HAT: case INV::DIVING_MASK:
            return true;
        default:
            return false;
    }
}

// Что берётся в руку
bool is_hand_item(int id) {
    switch (id) {
        case INV::HAND:
        case INV::SWORD: case INV::SWORD_WOOD: case INV::SWORD_GOLD: case INV::SWORD_DIAMOND: case INV::SWORD_AMETHYST:
        case INV::REIDITE_SWORD: case INV::PIRATE_SWORD: case INV::DRAGON_SWORD: case INV::LAVA_SWORD:
        case INV::EMERALD_SWORD: case INV::EMERALD_SPEAR: case INV::AQUAMARINE_SWORD: case INV::AQUAMARINE_SPEAR:
        case INV::WOOD_AXE: case INV::STONE_AXE: case INV::GOLD_AXE: case INV::DIAMOND_AXE:
        case INV::AMETHYST_AXE: case INV::REIDITE_AXE:
        case INV::WOOD_BOW: case INV::STONE_BOW: case INV::GOLD_BOW: case INV::DIAMOND_BOW: case INV::AMETHYST_BOW:
        case INV::REIDITE_BOW: case INV::DRAGON_BOW: case INV::WAND1: case INV::WAND2:
        case INV::WOOD_SPEAR: case INV::SPEAR: case INV::GOLD_SPEAR: case INV::DIAMOND_SPEAR: case INV::AMETHYST_SPEAR:
        case INV::DRAGON_SPEAR: case INV::LAVA_SPEAR: case INV::REIDITE_SPEAR: case INV::CRAB_SPEAR:
        case INV::PICK: case INV::PICK_WOOD: case INV::PICK_GOLD: case INV::PICK_DIAMOND: case INV::PICK_AMETHYST:
        case INV::PICK_REIDITE: case INV::PICK_EMERALD: case INV::PICK_AQUAMARINE:
        case INV::HAMMER: case INV::HAMMER_GOLD: case INV::HAMMER_DIAMOND: case INV::HAMMER_AMETHYST:
        case INV::HAMMER_REIDITE: case INV::HAMMER_EMERALD: case INV::SUPER_HAMMER:
        case INV::BOOK: case INV::SHOVEL: case INV::SHOVEL_GOLD: case INV::SHOVEL_DIAMOND: case INV::SHOVEL_AMETHYST:
        case INV::SHOVEL_REIDITE: case INV::SHOVEL_EMERALD:
        case INV::SPANNER: case INV::MACHETE: case INV::PITCHFORK: case INV::PITCHFORK2: case INV::SADDLE:
        case INV::WATERING_CAN_FULL:
        case INV::WOOD_SHIELD: case INV::STONE_SHIELD: case INV::GOLD_SHIELD: case INV::DIAMOND_SHIELD:
        case INV::AMETHYST_SHIELD: case INV::REIDITE_SHIELD: case INV::EMERALD_SHIELD:
            return true;
        default:
            return false;
    }
}

// Задержки (редактор, TIMERS: weapon_delay 10 с, helmet_delay 5 с; владелец). Взял оружие (is_combat_weapon — тот же список,
// что у клиента с таймером на кнопке) — 10 с его не убрать: ни рукой, ни другим предметом, ни в сундук (chest_put). Выкинуть
// можно — скорость сразу как без оружия, но до конца отсчёта в руку ничего не взять (ни книгу, ни мачете — владелец). Книга,
// мачете, кирки и прочие инструменты задержки не дают. Шлем (is_timed_helmet — список клиента с
// таймером: шлемы, защиты, короны, шлем краба, костюм ныряльщика; тканевые шапки и маска — без задержки) — так же 5 с, но и
// выкинуть, и положить в сундук можно; после этого до конца отсчёта никакую шапку не надеть (владелец)
constexpr uint64_t WEAPON_SWITCH_MS = 10000;
constexpr uint64_t HELMET_SWITCH_MS = 5000;

bool is_timed_helmet(int id) {
    switch (id) {
        case INV::CROWN_GREEN: case INV::CROWN_ORANGE: case INV::CROWN_BLUE:
        case INV::WOOD_HELMET: case INV::STONE_HELMET: case INV::GOLD_HELMET: case INV::DIAMOND_HELMET:
        case INV::AMETHYST_HELMET: case INV::REIDITE_HELMET: case INV::EMERALD_HELMET: case INV::AQUAMARINE_HELMET:
        case INV::DIAMOND_PROTECTION: case INV::AMETHYST_PROTECTION: case INV::REIDITE_PROTECTION:
        case INV::DRAGON_HELMET: case INV::LAVA_HELMET: case INV::WITCH: case INV::CROWN_CRAB:
        case INV::SUPER_DIVING_SUIT:
            return true;
        default:
            return false;
    }
}

// struct StaticObject {
//     float x, y;
//     float radius;
//     uint16_t type;
// };
// bool check_hit(PlayerData* attacker, float target_x, float target_y, float target_hitbox_radius, WeaponStats weapon) {
bool check_hit(PlayerData* attacker, float target_x, float target_y, float target_hitbox_radius, ItemStats weapon) {
    // Декодируем основной угол взгляда игрока
    float angle_rad = (attacker->angle / 255.0f) * PI_2;

    float attack_cx = attacker->px + std::cos(angle_rad) * weapon.offset;
    float attack_cy = attacker->py + std::sin(angle_rad) * weapon.offset;

    float dx = attack_cx - target_x;
    float dy = attack_cy - target_y;
    float dist_sq = dx * dx + dy * dy;

    float min_dist = weapon.radius + target_hitbox_radius;
    // float min_dist = weapon.radius + obj.hit_radius; // Боевой хитбокс
    return dist_sq <= (min_dist * min_dist);
}

// void try_craft(PlayerData* player, CRAFT::ID request_craft_id) { // просто заготовка раскоменчу позже
    
//     // В будущем тут лучше использовать std::unordered_map для поиска,
//     // но если ID рецептов идут строго по порядку 0, 1, 2..., 
//     // то можно просто брать по индексу массива!
//     const CraftRecipe& recipe = RECIPES[request_craft_id];

//     // 1. Проверяем наличие нужных станков рядом (Верстак, Печь и т.д.)
//     if (recipe.req_workbench == 1 && !player->is_near_workbench) {
//         return; // Отмена крафта (нет верстака)
//     }

//     // 2. Проверяем, хватает ли ресурсов в инвентаре
//     for (const auto& req : recipe.reqs) {
//         if (player->inventory[req.item] < req.amount) {
//             return; // Отмена крафта (не хватает ресурсов!)
//         }
//     }

//     // 3. Если всё ок - забираем ресурсы
//     for (const auto& req : recipe.reqs) {
//         player->inventory[req.item] -= req.amount;
//     }

//     // Запускаем таймер крафта... (используя recipe.time)
// }

// std::vector<StaticObject> map_grid[WORLD_CHUNKS_W][WORLD_CHUNKS_H];

// // Глобальный кэш карты для мгновенной сборки Handshake
// std::string cached_map_json_string = "[]";


std::vector<StaticObject> map_grid[WORLD_MAX_W][WORLD_MAX_H];

// --- ДОБАВЛЕННЫЕ СТРУКТУРЫ ДЛЯ БИОМОВ И РЕК ---
struct BiomeRect {
    int type; // 1=WINTER, 2=DESERT, 3=LAVA, 4=FOREST, 5=DRAGON
    float x1, y1, x2, y2;
    int v; // <--- ДОБАВИТЬ ЭТО (Маска пляжей)
};

// std::vector<BiomeRect> biomes;
// bool water_grid[WORLD_CHUNKS_W][WORLD_CHUNKS_H] = {false};
std::vector<BiomeRect> biomes;
// bool water_grid[WORLD_CHUNKS_W][WORLD_CHUNKS_H] = {false};
uint8_t water_grid[WORLD_MAX_W][WORLD_MAX_H] = {0}; // 0=Земля, 1=Стоячая вода, 2=Течение
bool sand_grid[WORLD_MAX_W][WORLD_MAX_H] = {false}; // <--- Добавили песок/острова
uint8_t bridge_grid[WORLD_MAX_W][WORLD_MAX_H] = {0};   // 1 = на клетке стоит мост
// ----------------------------------------------

// Глобальный кэш карты для мгновенной сборки Handshake
std::string cached_map_json_string = "[]";
// Карта для клиента — handshake [23] (load_map): записи биомов, ресурсов, рек и островов, без [3, "world", …] (клиент читает
// биомы до первой не-биомной записи). Клиент строит по ней мир вместо своей ___MAP___ (map.js), как у оригинала: тот шлёт
// карту в [23] и в normal, и в vampire (debug/original_handshake_server_response.json, vampire_mode_handshake_answer.html).
// Forest — "0": клиент в LEGACY [23] не смотрит, карту строит сам по зерну
std::string client_map_json = "0";

void apply_island_sand(int type, int cx, int cy) {
    // Лямбда для безопасной записи песка в сетку
    auto set_sand = [](int x, int y) {
        if (x >= 0 && x < WORLD_CHUNKS_W && y >= 0 && y < WORLD_CHUNKS_H) {
            sand_grid[x][y] = true;
        }
    };

    // Базовый песчаный блок для всех типов островов (4x3)
    for (int k = 0; k < 4; k++) {     // Смещение по X (до 3)
        for (int l = 0; l < 3; l++) { // Смещение по Y (до 2)
            set_sand(cx - k, cy - l);
            set_sand(cx - k, cy + l);
            set_sand(cx + k, cy + l);
            set_sand(cx + k, cy - l);
        }
    }

    // Дополнительные выступы песка в зависимости от типа острова
    if (type == 0) {
        for (int k = 0; k < 2; k++) {
            set_sand(cx - 4, cy - k); set_sand(cx - 4, cy + k);
            set_sand(cx + 4, cy - k); set_sand(cx + 4, cy + k);
        }
        for (int k = 0; k < 3; k++) {
            set_sand(cx - k, cy - 3); set_sand(cx - k, cy + 3);
            set_sand(cx + k, cy - 3); set_sand(cx + k, cy + 3);
        }
        set_sand(cx - 4, cy - 2); set_sand(cx - 3, cy - 3);
        set_sand(cx + 4, cy + 2); set_sand(cx + 3, cy + 3);
    } 
    else if (type == 1) {
        for (int k = 0; k < 3; k++) {
            set_sand(cx - 4, cy - k); set_sand(cx - 4, cy + k);
            set_sand(cx + 4, cy - k); set_sand(cx + 4, cy + k);
        }
        for (int k = 0; k < 4; k++) {
            set_sand(cx - k, cy - 3); set_sand(cx - k, cy + 3);
            set_sand(cx + k, cy - 3); set_sand(cx + k, cy + 3);
        }
    } 
    else if (type == 2) {
        for (int k = 0; k < 2; k++) {
            set_sand(cx - 4, cy - k); set_sand(cx - 4, cy + k);
            set_sand(cx + 4, cy - k); set_sand(cx + 4, cy + k);
        }
        for (int k = 0; k < 3; k++) {
            set_sand(cx - k, cy - 3); set_sand(cx - k, cy + 3);
            set_sand(cx + k, cy - 3); set_sand(cx + k, cy + 3);
        }
    }
}

// Функция расчета радиуса (полный порт с твоего JS-фронтенда)
// Функция расчета радиуса (полный порт с твоего JS-фронтенда)
Radii get_object_radii(const std::string& type, int subtype) {
    if (type == "t") { // Летние деревья
        if (subtype == 0 || subtype == 1) return {100.0f, 90.0f};
        if (subtype == 2 || subtype == 3) return {75.0f, 70.0f};
        if (subtype == 4 || subtype == 5) return {60.0f, 55.0f};
    }
    else if (type == "plm") { // Пальмы
        if (subtype == 0) return {35.0f, 55.0f};
        if (subtype == 1) return {55.0f, 75.0f};
        if (subtype == 2) return {75.0f, 90.0f};
    }
    else if (type == "b") { // Большие деревья
        if (subtype == 0 || subtype == 1) return {95.0f, 90.0f};
        if (subtype == 2 || subtype == 3) return {75.0f, 70.0f};
    }
    else if (type == "s" || type == "sw") { // Камни
        if (subtype == 0) return {100.0f, 90.0f};
        if (subtype == 1) return {85.0f, 80.0f};
        if (subtype == 2) return {55.0f, 50.0f};
    }
    else if (type == "g" || type == "gw") { // Золото
        if (subtype == 0) return {90.0f, 85.0f};
        if (subtype == 1) return {70.0f, 65.0f};
        if (subtype == 2) return {60.0f, 55.0f};
    }
    else if (type == "f") { // Ёлки в зиме (БЫЛИ ПРОПУЩЕНЫ)
        if (subtype == 0) return {140.0f, 135.0f};
        if (subtype == 1) return {115.0f, 110.0f};
        if (subtype == 2) return {95.0f, 90.0f};
    }
    else if (type == "d" || type == "dw") { // Алмазы
        if (subtype == 0) return {85.0f, 80.0f};
        if (subtype == 1) return {75.0f, 70.0f};
        if (subtype == 2) return {60.0f, 55.0f};
    }
    else if (type == "a") { // Аметисты
        if (subtype == 0) return {85.0f, 80.0f};
        if (subtype == 1) return {75.0f, 70.0f};
        if (subtype == 2) return {60.0f, 55.0f};   // скрипт владельца; постановка к нему тоже даёт коллизию 60
    }
    else if (type == "cs") { // Пещерный камень
        if (subtype == 0) return {100.0f, 90.0f};
        if (subtype == 1) return {85.0f, 75.0f};
        if (subtype == 2) return {93.0f, 80.0f};
        if (subtype == 3) return {85.0f, 75.0f};
    }
    else if (type == "re") { // Рейдиты
        if (subtype == 0) return {65.0f, 55.0f};
        if (subtype == 1) return {80.0f, 75.0f};
        if (subtype == 2) return {90.0f, 95.0f};
    }
    else if (type == "m") { // Эмеральды
        if (subtype == 0) return {85.0f, 55.0f};
        if (subtype == 1) return {75.0f, 75.0f};
        if (subtype == 2) return {60.0f, 95.0f};
    }
    else if (type == "p") return {75.0f, 70.0f}; // Куст
    else if (type == "c") return {55.0f, 75.0f}; // Кактус

    return {0.0f, 0.0f};
}

// id юнитов pid 0 (ягоды, потом мобы). Клиент считает uid = pid * 1000 + id, поэтому id < 1000.
constexpr uint16_t MAX_NATURE_UNIT_ID = 1000;
uint16_t next_nature_unit_id = 1;
// Клетка карты куста по id его юнита ягод (fruit_id; load_map): ягоды после удара показываются тиком позже (HURT_FRUIT,
// apply_pending_hurts) — куст тогда ищется в своей клетке. { -1, -1 } — нет такого
std::array<std::pair<int16_t, int16_t>, MAX_NATURE_UNIT_ID> fruit_cell = [] {
    std::array<std::pair<int16_t, int16_t>, MAX_NATURE_UNIT_ID> a{};
    a.fill({-1, -1});
    return a;
}();

// ===== Озёра лавы ("la"): стоишь ближе радиуса к центру — жжёт =====
struct LavaPool { float x, y, r; };
std::vector<LavaPool> lava_pools;

constexpr uint64_t LAVA_FIRST = 500;       // столько простоять в лаве до первого ожога
constexpr uint64_t LAVA_EVERY = 500;       // дальше ожог раз в 500 мс
constexpr float    LAVA_DAMAGE = 40.0f;    // из 200

// Радиус урона по типу озера (замеры с оригинала)
constexpr float lava_radius(int subtype) {
    switch (subtype) {
        case 0: return 183.0f;
        case 1: return 92.0f;
        case 2: return 62.0f;
        case 3: return 165.0f;
        case 4: return 97.0f;
        case 5: return 52.0f;
        default: return 52.0f;
    }
}

// Стоит ли игрок в лаве: ближе радиуса к центру любого озера, не на мосту, не летит
// Точка ближе радиуса к центру озера лавы (стройка: без моста на озере нельзя, см. build)
bool point_in_lava_pool(float x, float y) {
    for (const auto& l : lava_pools) {
        const double dx = x - l.x, dy = y - l.y;
        if (dx * dx + dy * dy <= static_cast<double>(l.r) * l.r) return true;
    }
    return false;
}

bool in_lava_pool(const PlayerData* p) {
    if (p->flying) return false;
    for (const auto& l : lava_pools) {
        const double dx = p->px - l.x, dy = p->py - l.y;
        if (dx * dx + dy * dy <= static_cast<double>(l.r) * l.r) return true;
    }
    return false;
}

// false — файла нет: сервер не запускается (main). Было: предупреждение и пустой мир — у сервера ни одной коллизии, а клиенту в
// [23] уходил 0, и он строил свою карту normal (владелец, 2026-11-25: sea farm без maps/seafarm.json на VPS — «визуально normal»)
bool load_map(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file.is_open()) {
        std::cerr << LOG_WARN << "Failed to open map file: " << filepath << std::endl;
        return false;
    }

    // Сохраняем сырую строку для хэндшейка, чтобы не тратить CPU на сериализацию
    std::stringstream buffer;
    buffer << file.rdbuf();
    cached_map_json_string = buffer.str();

    // Парсим для серверной физики
    json map_data = json::parse(cached_map_json_string);

    // Сначала размер, зерно и острова: [3, "world", w, h, зерно, острова] (карты Forest — tools/gen_forest_map.js).
    // Нет записи — как у normal (230 × 310, 35751, 6)
    bool has_world = false;
    for (const auto& item : map_data) {
        if (item.size() < 6 || !item[0].is_number_integer() || item[0].get<int>() != 3 || !item[1].is_string()
            || item[1].get<std::string>() != "world") continue;
        const int w = item[2].get<int>(), h = item[3].get<int>();
        if (w < 1 || w > WORLD_MAX_W || h < 1 || h > WORLD_MAX_H) {
            std::cerr << LOG_WARN << "Map size " << w << " x " << h << " > " << WORLD_MAX_W << " x " << WORLD_MAX_H
                      << " (WORLD_MAX_*), using " << WORLD_CHUNKS_W << " x " << WORLD_CHUNKS_H << std::endl;
        } else {
            WORLD_CHUNKS_W = w;
            WORLD_CHUNKS_H = h;
        }
        map_seed = item[4].get<int>();
        map_islands = item[5].get<int>();
        has_world = true;
    }
    // Forest: клиент строит карту сам по зерну и размеру из handshake — без них у него была бы другая карта
    if (forest_mode() && !has_world)
        std::cerr << LOG_WARN << "Forest mode: map " << filepath << " has no [3, \"world\", ...] — client map will differ "
                     "(make it with tools/gen_forest_map.js)" << std::endl;
    std::cout << LOG_INFO << "World " << WORLD_CHUNKS_W << " x " << WORLD_CHUNKS_H << ", seed " << map_seed
              << ", islands " << map_islands << std::endl;
    if (!forest_mode() && map_data.is_array()) {
        json client_map = json::array();
        for (const auto& item : map_data)
            if (!(item.is_array() && !item.empty() && item[0].is_number_integer() && item[0].get<int>() == 3))
                client_map.push_back(item);
        // клиент берёт карту, если первая запись длиннее 3 (custom_map[0].length > 3): биом или, у sea farm, остров;
        // иначе — свою ___MAP___ (map.js)
        if (!client_map.empty() && client_map[0].is_array() && client_map[0].size() > 3)
            client_map_json = client_map.dump(-1, ' ', false, json::error_handler_t::replace);
        else
            std::cerr << LOG_WARN << "Map " << filepath << ": first entry is too short — client gets [23] = 0 (its own map.js)"
                      << std::endl;
    }

    int loaded_objects = 0;
    for (const auto& item : map_data) {
        if (item.empty() || !item[0].is_number_integer()) continue;

        int category = item[0].get<int>();

        // 0 = Зоны биомов (WINTER, FOREST, DESERT и т.д.)
        // 0 = Зоны биомов (WINTER, FOREST, DESERT и т.д.)
        if (category == 0 && item.size() >= 6) {
            std::string type_str = item[1].get<std::string>();
            int type = 0;
            if (type_str == "WINTER") type = 1;
            else if (type_str == "DESERT") type = 2;
            else if (type_str == "LAVA") type = 3;
            else if (type_str == "FOREST") type = 4;
            else if (type_str == "DRAGON") type = 5;
            
            float x1 = item[2].get<int>() * 100.0f;
            float y1 = item[3].get<int>() * 100.0f;
            float w  = item[4].get<int>() * 100.0f;
            float h  = item[5].get<int>() * 100.0f;
            
            // Читаем маску пляжей (по дефолту 15 = со всех сторон)
            int v = 15; 
            if (item.size() >= 7) {
                v = item[6].get<int>();
            }
            
            // Сохраняем чистые координаты и маску
            biomes.push_back({type, x1, y1, x1 + w, y1 + h, v});
        }
        // 1 = Статика (Деревья/Камни) или Реки
        else if (category == 1) {
            std::string type = item[1].get<std::string>();

            // Если это река ("r") - сохраняем в сетку воды
            if (type == "r" && item.size() >= 4) {
                int grid_x = item[2].get<int>(); 
                int grid_y = item[3].get<int>();
                
                int current = 0; // По умолчанию стоячая вода
                if (item.size() >= 5) {
                    current = item[4].get<int>(); // Читаем 5-й элемент (флаг течения)
                }

                if (grid_x >= 0 && grid_x < WORLD_CHUNKS_W && grid_y >= 0 && grid_y < WORLD_CHUNKS_H) {
                    // Если current == 1, ставим 2 (течение). Иначе 1 (стоячая вода)
                    water_grid[grid_x][grid_y] = (current == 1) ? 2 : 1;
                }
            }
            // Озеро лавы: [1, "la", тип, x, y] — без коллизии, только урон
            else if (type == "la" && item.size() >= 5) {
                const int subtype = item[2].get<int>();
                const float lx = item[3].get<int>() * 100.0f + 50.0f;
                const float ly = item[4].get<int>() * 100.0f + 50.0f;
                lava_pools.push_back({lx, ly, lava_radius(subtype)});
            }
            // Иначе это обычный объект с радиусом (дерево, камень)
            else if (item.size() >= 5) {
                int subtype = item[2].get<int>();
                int grid_x = item[3].get<int>(); 
                int grid_y = item[4].get<int>();

                float px = grid_x * 100.0f + 50.0f;
                float py = grid_y * 100.0f + 50.0f;
                
                Radii r = get_object_radii(type, subtype);
                if (r.col > 0.0f || r.hit > 0.0f) {
                    
                    // --- ИДЕАЛЬНАЯ КОНВЕРТАЦИЯ СТРОКИ В ПАРАМЕТРЫ ---
                    int16_t res = get_resource_resistance(type);
                    ResourceStats stats = get_resource_stats(type, subtype);
                    
                    // Вычисляем точный ID объекта для клиента
                    uint16_t client_id = get_client_object_id(type, subtype);

                    int cx = static_cast<int>(px / CHUNK_SIZE);
                    int cy = static_cast<int>(py / CHUNK_SIZE);

                    if (cx >= 0 && cx < WORLD_CHUNKS_W && cy >= 0 && cy < WORLD_CHUNKS_H) {
                        // Сохраняем client_id прямо в obj.type!
                        map_grid[cx][cy].push_back({
                            px, py, r.col, r.hit, 
                            client_id, // <--- БЫЛ 0, ТЕПЕРЬ client_id
                            false, 0, 
                            stats.max_res, stats.max_res, 
                            res, stats.drop_item
                        });
                        loaded_objects++;
                    }
                }
            }
        }
        // 2 = ОСТРОВА [2, "isl", type, x, y, 0]
        else if (category == 2 && item.size() >= 5) {
            std::string type_str = item[1].get<std::string>();
            
            if (type_str == "isl") {
                int island_type = item[2].get<int>();
                int grid_x = item[3].get<int>(); // X в чанках
                int grid_y = item[4].get<int>(); // Y в чанках
                
                // Генерируем песок на сервере, чтобы игрок мог по нему бегать
                apply_island_sand(island_type, grid_x, grid_y);
            }
        }
    }
    std::cout << LOG_INFO << "Map loaded: " << filepath << " | Collision objects: " << loaded_objects << std::endl;

    // Ягоды над кустами "p" — отдельные юниты FRUIT (pid 0), info = сколько ягод
    int fruits = 0;
    for (int gx = 0; gx < WORLD_CHUNKS_W; gx++)
        for (int gy = 0; gy < WORLD_CHUNKS_H; gy++)
            for (auto& obj : map_grid[gx][gy])
                if (!obj.is_building && obj.drop_item == INV::PLANT) {
                    if (next_nature_unit_id >= MAX_NATURE_UNIT_ID) { obj.fruit_id = 0; continue; }
                    obj.fruit_id = next_nature_unit_id++;
                    fruit_cell[obj.fruit_id] = {static_cast<int16_t>(gx), static_cast<int16_t>(gy)};
                    fruits++;
                }
    std::cout << LOG_INFO << "Berry bushes: " << fruits << " (FRUIT units)" << std::endl;
    return true;
}

// void init_map_stub() {
//     for (int i = 80; i < 85; i++) {
//         map_grid[i][81].push_back({i * 100.0f + 50.0f, 8150.0f, 45.0f, 4}); 
//     }
// }

// Передаем координаты по ссылке (&), чтобы функция могла их изменить
void resolve_collisions(float& px, float& py, float radius, bool flying) {
    if (flying) return;

    int cx = static_cast<int>(px / CHUNK_SIZE);
    int cy = static_cast<int>(py / CHUNK_SIZE);

    for (int i = 1; i >= -1; i--) {
        for (int j = 1; j >= -1; j--) {
            int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;

            const auto& cell = map_grid[nx][ny];
            for (int k = static_cast<int>(cell.size()) - 1; k >= 0; k--) {
                const auto& obj = cell[k];
                if (obj.col_radius <= 0.0f) continue;

                float min_d = obj.col_radius + radius;
                float dx = px - obj.x;
                float dy = py - obj.y;
                float d2 = dx * dx + dy * dy;

                if (d2 < min_d * min_d) {
                    float d = std::sqrt(d2);
                    if (d > 0.0001f) {
                        float overlap = min_d - d;
                        px += (dx / d) * overlap;
                        py += (dy / d) * overlap;
                    } else {
                        px -= min_d; // точное совпадение: строго влево
                    }
                }
            }
        }
    }
}
// true, если тело игрока перекрывает хоть один объект (в double, как в оригинале)
bool body_overlaps(double px, double py) {
    const int SCAN = static_cast<int>(std::ceil((MAX_COL_RADIUS + PLAYER_RADIUS) / CHUNK_SIZE));
    int cx = static_cast<int>(px / CHUNK_SIZE), cy = static_cast<int>(py / CHUNK_SIZE);
    for (int i = -SCAN; i <= SCAN; i++)
        for (int j = -SCAN; j <= SCAN; j++) {
            int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            for (const auto& o : map_grid[nx][ny]) {
                if (o.col_radius <= 0.0f) continue;
                double R = (double)o.col_radius + PLAYER_RADIUS;
                double dx = px - o.x, dy = py - o.y;
                if (dx * dx + dy * dy < R * R) return true;
            }
        }
    return false;
}
// true, если центр игрока внутри коллизии объекта (без радиуса игрока): сесть на него летящий маунт не может OLD

// Летящий маунт не может сесть, если в его клетке 100x100 (клетка точки игрока) стоит
// юнит с коллизией (природа, постройка) или крыша. Радиус не важен, соседние клетки не мешают
bool over_object(double px, double py) {
    const int cx = static_cast<int>(px / CHUNK_SIZE), cy = static_cast<int>(py / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return false;
    for (const auto& o : map_grid[cx][cy]) {
        if (o.col_radius > 0.0f) return true;                      // природа и постройки с коллизией
        if (o.is_building && o.type == ITEM_ROOF) return true;     // крыша
    }
    return false;
}
// Скорость, с которой маунт реально едет и которую видит клиент:
// во время замаха −40; летящий над объектом сесть на него не может и держится на 181
// float mount_move_speed(const PlayerData* p, uint64_t now) {
//     float s = p->speed + p->river_mod;
//     if (now < p->next_attack_time) s = std::max(s - 40.0f, 0.0f);
//     if (p->flying && s <= 180.0f && over_object(p->px, p->py)) s = 181.0f;
//     return s;
// }

// ===== Маунты: значения из таблицы редактора оригинала =====
// Потолок по биомам + "разгон в секунду" / "замедление в секунду" -> значения за шаг (сверено с логами оригинала):
//   разгон за шаг               = floor(разгон/с * 0.06)      лава 7, синий 6, самолёт 3, ястреб 4, кабан 15, лодка 9
//   пакет угла на земле         = летающие ceil(замедление/с * 0.06): лава 14, самолёт 8, ястреб 11
//                                 наземные ceil(замедление/с / 16):   кабан 19, петух 16, лодка 25
//   шаг без клавиш, летающие    = ceil(замедление/с / 16) + 3  лава 17, синий 18, самолёт 11, ястреб 15
//   шаг без клавиш, наземные    = 49 + ceil(замедление/с / 16) кабан 68, лодка 74 (выше 240 первый шаг -51)
//   в воздухе без клавиш        = 2
// Считаю целыми числами: 100 * 0.06f во float даёт 5.9999 -> floor 5 вместо 6.
// Морковка шага: куда тело придёт за шаг (50 px вперёд + дуга вдоль объекта + выталкивание)
struct MotionGoal { double x, y; bool slid, overlapping; };
struct MountStats {
    float top         = 260.0f;
    float accel_step  = 15.0f;
    float decel_angle = 18.0f;
    float decel_land  = 68.0f;
    float decel_air   = 2.0f;
    bool  flyer       = false;   // летающий: штрафы поворота из разгона; наземный: разворот до 70, поворот -49
    float glide_from  = 1e9f;    // наземный выше этой скорости без клавиш тормозит "как в воздухе": шаг -51
    float glide_angle = 1e9f;    // наземный от этой скорости пакет угла без клавиш -2, ниже — decel_angle (-19)
};

inline MountStats get_mount_stats(const PlayerData* p) {
    // столбцы как в редакторе: обычный, вода, зима, лава, пустыня
    int usual = 260, water = 90, winter = 200, lava = 200, desert = 200;
    int acc = 250, dec = 300;
    bool fly = false;
    switch (p->vehicle) {
        case INV::MOUNT_BOAR:   usual = 260; water = 90;  winter = 200; lava = 200; desert = 200; acc = 250; dec = 300; break;
        case INV::BABY_MAMMOTH: usual = 260; water = 90;  winter = 230; lava = 230; desert = 230; acc = 250; dec = 300; break;
        case INV::CRAB_BOSS:    usual = 230; water = 190; winter = 140; lava = 90;  desert = 90;  acc = 250; dec = 300; break;
        case INV::GOLDEN_HEN:   usual = 280; water = 160; winter = 220; lava = 260; desert = 260; acc = 300; dec = 250; break;
        case INV::BABY_DRAGON:  usual = 260; water = 260; winter = 280; lava = 260; desert = 260; acc = 100; dec = 240; fly = true; break;
        case INV::BABY_LAVA:    usual = 280; water = 280; winter = 260; lava = 280; desert = 280; acc = 120; dec = 220; fly = true; break;
        case INV::HAWK:         usual = 250; water = 250; winter = 250; lava = 250; desert = 220; acc = 80;  dec = 180; fly = true; break;
        case INV::VULTURE:      usual = 250; water = 250; winter = 220; lava = 250; desert = 280; acc = 80;  dec = 180; fly = true; break;
        case INV::PARROT:       usual = 280; water = 280; winter = 220; lava = 220; desert = 220; acc = 80;  dec = 180; fly = true; break;
        case INV::PLANE:        usual = 240; water = 240; winter = 240; lava = 90;  desert = 90;  acc = 60;  dec = 120; fly = true; break;
        case INV::NIMBUS:
            fly = true;   // замер: облако и без шляпы ведьмы летающее (редактор пишет «never flies» — неверно)
            if (p->helmet == INV::WITCH) { usual = water = winter = lava = desert = 260; acc = 180; dec = 180; }   // метла
            else                         { usual = water = winter = lava = desert = 90;  acc = 30;  dec = 30;  }
            break;
        case INV::BOAT:
            water = (p->helmet == INV::PIRATE_HAT) ? 240 : 220;   // шапка пирата: потолок 240, разгон тот же
            // Sea farm: без шапки 240 (замер владельца, 2026-11-24, me_1795536012906; в конфиге 2024 — 220), в шапке пирата
            // 275 (владелец, 2026-11-25). Разгон — как в normal (владелец: у оригинала медленнее — дебаф, не делаем)
            if (seafarm_mode()) water = (p->helmet == INV::PIRATE_HAT) ? 275 : 240;
            usual = winter = lava = desert = 30;                   // на суше стоит на 30 (проверено)
            acc = 150; dec = 400;
            break;
        case INV::SLED:
            winter = 230;
            usual = water = lava = desert = 30;    // замер: лето и вода 30 (movement_debug «сани в лете», me_logger «сани: в
                                                   // воде»), шаг ~22 px за ~730 мс. Лава, пустыня — так же, не замерено (TODO)
                                                   // Съехал со снега — не режется, гаснет (vehicle_off_track). Разгон +12 (me_logger)
            acc = 200; dec = 400;
            break;
        default: break;
    }

    int top = usual;
    if (p->in_water)       top = water;
    else if (p->in_winter) top = winter;
    else if (p->in_lava)   top = lava;
    else if (p->in_desert) top = desert;

    // шапка пилота: разгон x2.5 у летающих, кроме метлы (лава 18, синий 15, ястреб 12, самолёт 9)
    if (p->helmet == INV::PILOT_HELMET && fly && p->vehicle != INV::NIMBUS)
        acc = acc * 5 / 2;

    MountStats s;
    s.flyer       = fly;
    s.top         = static_cast<float>(top);
    s.accel_step  = static_cast<float>(acc * 6 / 100);          // floor(acc * 0.06)
    s.decel_angle = fly ? static_cast<float>((dec * 6 + 99) / 100)   // летающие: ceil(dec * 0.06): лава 14, ястреб 11
                        : static_cast<float>((dec + 15) / 16);       // наземные: ceil(dec / 16): кабан 19, петух 16, лодка 25
    s.decel_land  = fly ? static_cast<float>((dec + 15) / 16 + 3)   // ceil(dec / 16) + 3
                        : static_cast<float>(49 + (dec + 15) / 16); // наземные: 49 + ceil(dec / 16)
    s.decel_air   = 2.0f;
    // Кабан: 232+ -> шаг -51, 225 и ниже -> -68. Петух: 229 -> -51, 228 -> -65. Общий порог: выше 228.
    // Мамонт (оригинал, me_logger): 255 / 240 -> -51, 225 и ниже -> -68 (порог между 225 и 240 — сходится). Краб: 230 -> 179.
    // Лодка с 240 тормозит обычно.
    // Похоже на «шаг = трение 49, потом -2, если осталось >= 180, иначе -19»; пакет угла — только вторая часть.
    // Мамонт (me_logger, оригинал): угол без клавиш 209 -> 207, 210 -> 208, а 157 -> 139, 141 -> 122, 75 -> 56. Порог
    // между 157 и 209; 180 — по этой модели (петух 229 - 49 = 180 -> -51). Краб: угол на 179 -> 160 (-19) — сходится.
    if (p->vehicle == INV::MOUNT_BOAR || p->vehicle == INV::BABY_MAMMOTH || p->vehicle == INV::CRAB_BOSS || p->vehicle == INV::GOLDEN_HEN) {
        s.glide_from  = 228.0f;
        s.glide_angle = 180.0f;
    }
    return s;
}

// Атака зажата или ещё идёт замах (550 мс) — на маунте −40, пока не отпустил кнопку и удар не кончился.
// Движение замедляется сразу. Цифра в пакете — по состоянию на старте шага (клик посреди шага виден со
// следующего), поэтому при зажатой кнопке она стоит ровно. Оригинал вычитает в px/мс и отбрасывает дробь:
// (0.179 - 0.04) * 1000 = 138.99… -> 138
float mount_move_speed(const PlayerData* p, uint64_t now, bool for_client = false) {
    float s = p->speed + p->river_mod;
    const bool slowed = for_client ? p->slowed_at_step : (p->is_attacking || now < p->next_attack_time);
    if (slowed) {
        s = std::max(s - 40.0f, 0.0f);
        if (for_client) s = static_cast<float>(std::max(std::floor((static_cast<double>(p->speed + p->river_mod) / 1000.0 - 0.04) * 1000.0), 0.0));
    }
    if (p->flying && s <= 180.0f && over_object(p->px, p->py)) s = 181.0f;
    return s;
}
// Добавляем параметр forced_by_river
// void update_speed(PlayerData* player, bool forced_by_river) {
// Функция принимает все флаги состояния, чтобы корректно считать инерцию и торможение
void update_speed(PlayerData* player, bool forced_by_river, bool is_inputting, bool is_hitting_wall) {
    float target_speed = 240.0f; 
    bool has_weapon = is_combat_weapon(player->equipped_tool) || player->weapon_slow_bug;

    // ==========================================
    // 1. БАЗОВАЯ СКОРОСТЬ (БИОМ + ОРУЖИЕ)
    // ==========================================
    if (player->in_water) {
        target_speed = has_weapon ? 100.0f : 150.0f; 
        if (has_diving_gear(player)) target_speed = has_weapon ? 130.0f : 180.0f; 
    } 
    else if (player->in_winter || player->in_desert || player->in_lava) {
        target_speed = has_weapon ? 160.0f : 200.0f; 
    } 
    else {
        target_speed = has_weapon ? 180.0f : 240.0f;
    }
    // Вампир ночью пешком +50 (замер: лето и остров 290, с оружием 229, атака −30 — 260 / 200; зима, пустыня, лава 250; вода
    // 200, с оружием 150; днём — как человек). В костюме / маске ныряльщика — так же +50 (замер: в маске 229 ≈ 230). Призрак-
    // вампир — тоже +50 (владелец). Маунты — без прибавки (владелец)
    if (player->vehicle == VEHICLE_NONE && vampire_night(player, get_time_ms())) target_speed += VAMPIRE_NIGHT_SPEED;

    // ==========================================
    // 2. МАУНТЫ (Жестко переопределяют базу)
    // ==========================================
    if (player->vehicle != VEHICLE_NONE) {
        if (player->vehicle == VEHICLE_BABY_LAVA_DRAGON) target_speed = 280.0f; 
        else if (player->vehicle == VEHICLE_BABY_DRAGON) target_speed = 260.0f;
        else if (player->vehicle == VEHICLE_BOAR) {
            if (player->in_water) target_speed = 90.0f;
            else if (player->in_winter || player->in_desert || player->in_lava) target_speed = 200.0f;
            else target_speed = 260.0f;
        }
        if (has_weapon) target_speed -= 15.0f; 
    }

    // ==========================================
    // 3. СРЕЗ СКОРОСТИ ОБ СТЕНУ И ШТРАФ АТАКИ
    // ==========================================
    // if (is_hitting_wall) {
    //     target_speed = (player->vehicle != VEHICLE_NONE) ? 30.0f : 100.0f; 
    // }
    if (is_hitting_wall && player->vehicle == VEHICLE_NONE) {
        target_speed = 100.0f; 
    }

    uint64_t now = get_time_ms();
    // if (now < player->next_attack_time) { 
    //     target_speed -= (player->vehicle != VEHICLE_NONE) ? 40.0f : 30.0f; 
    // }
    // if (now < player->next_attack_time && player->vehicle == VEHICLE_NONE) target_speed -= 30.0f;
        // кнопка атаки зажата или ещё идёт замах — медленнее (оригинал держит это на каждом пакете)
    if ((player->is_attacking || now < player->next_attack_time) && player->vehicle == VEHICLE_NONE) target_speed -= 30.0f;

    // ==========================================
    // 4. ТЕЧЕНИЕ РЕКИ
    // ==========================================
    if (player->in_current) {
        if (forced_by_river || player->input_y > 0) target_speed += 30.0f;
        else if (player->input_y <= 0 && (player->input_x != 0 || player->input_y != 0)) target_speed -= 20.0f;
    }

    if (target_speed < 0.0f) target_speed = 0.0f;

    // ==========================================
    // 5. ИНЕРЦИЯ МАУНТОВ (Разгон и Дрифт)
    // ==========================================
    if (player->vehicle != VEHICLE_NONE) {
        // Если добавил в PlayerData переменную vehicle_min_speed, пиши player->vehicle_min_speed. 
        // Пока ставлю хардкод 30.0f для совместимости.
        // float min_speed = 30.0f; 
        float base_min_speed = VEHICLE_MIN_SPEED;
        float min_speed = base_min_speed;

        // if (player->in_current) {
        //     bool against_current = (is_inputting && player->input_y < 0) || (!is_inputting && player->last_ny < 0.0f);
        //     if (against_current) {
        //         min_speed = std::max(0.0f, base_min_speed - 20.0f); // 10 при базе 30, 80 при базе 100
        //     } else {
        //         min_speed = base_min_speed + 30.0f; // 60 при базе 30, 130 при базе 100
        //     }
        // }
        if (player->in_current) {
            if (is_inputting) {
                // На кнопках: вниз +30 (база 60), в остальные стороны -20 (база 10)
                min_speed = (player->input_y > 0) ? (base_min_speed + 30.0f) : std::max(0.0f, base_min_speed - 20.0f);
            } else {
                // По инерции (кнопки отпущены):
                // Если летим против течения — даем скорости честно упасть в 0 для разворота!
                // Если плывем по течению или вбок — держим минимум 60 реки.
                min_speed = (player->last_ny < 0.0f) ? 0.0f : (base_min_speed + 30.0f);
            }
        }

        if (is_hitting_wall) {
            // Экстренное торможение об стену или при резком развороте
            // player->speed -= 25.0f;
            player->speed = std::max(player->speed - 25.0f, min_speed);
        }
        else if (is_inputting) {
            // Разгон (+7) и торможение в снегу/воде (-17)
            if (player->speed < target_speed) {
                player->speed = std::min(player->speed + 7.0f, target_speed);
            } 
            else if (player->speed > target_speed) {
                float dec = (player->speed > 180.0f) ? 2.0f : 17.0f;
                player->speed = std::max(player->speed - dec, target_speed);
            }
        } 
        else if (forced_by_river && player->in_current) {
            player->speed = base_min_speed + 30.0f;
        }
        else {
            // ОСТАНОВКА (Отпустили кнопку) -> Плавный дрифт
            float dec = (player->speed > 180.0f) ? 2.0f : 17.0f;
            player->speed = std::max(player->speed - dec, min_speed);
        }
        
        // Лимит снизу, чтобы не уехать в минус
        player->speed = std::max(player->speed, min_speed); 
    } else {
        // ПЕШЕХОД: скорость меняется мгновенно (нет инерции)
        player->speed = target_speed;
    }
    // ВЫЧИСЛЯЕМ ФЛАГ ПОЛЕТА РОВНО 1 РАЗ:
    player->flying = (is_flying_vehicle(player->vehicle) && player->speed > 180.0f) ? 1 : 0;
}

// --- ДОСЛОВНЫЙ ПОРТ ФИЗИКИ ИЗ JS КЛИЕНТА ---
bool is_in_biome(float px, float py, const BiomeRect& b) {
    float bx1 = b.x1 + 30.0f;
    float by1 = b.y1 + 250.0f;
    float bx2 = b.x2 + 80.0f;
    float by2 = b.y2 - 200.0f;
    return (px >= bx1 && px <= bx2 && py >= by1 && py <= by2);
}

bool is_in_sand(float px, float py, const BiomeRect& b) {
    // 1=TOP, 2=BOTTOM, 4=LEFT, 8=RIGHT
    float bx1 = b.x1 + 30.0f  + (((b.v & 4) == 0) ? 150.0f : 0.0f);
    float by1 = b.y1 + 250.0f + (((b.v & 1) == 0) ? 150.0f : 0.0f);
    float bx2 = b.x2 + 80.0f  + (((b.v & 8) == 0) ? -200.0f : 0.0f);
    float by2 = b.y2 - 200.0f + (((b.v & 2) == 0) ? -200.0f : 0.0f);

    bool is_sand = false;
    if ((b.v & 4) > 0 && (px - bx1) > 0 && (px - bx1) < 320.0f) is_sand = true;
    if ((b.v & 1) > 0 && (py - by1) > 0 && (py - by1) < 320.0f) is_sand = true;
    if ((b.v & 8) > 0 && (bx2 - px) > 0 && (bx2 - px) < 320.0f) is_sand = true;
    if ((b.v & 2) > 0 && (by2 - py) > 0 && (by2 - py) < 320.0f) is_sand = true;

    if (px >= bx1 && px <= bx2 && py >= by1 && py <= by2) {
        return is_sand;
    }
    return false;
}

// Не море: клетка внутри прямоугольника биома. Как в generate_world клиента — x2 и y2 включительно
// (for x = x1/100; x <= x2/100), поэтому клетка справа и клетка снизу от биома тоже не море.
inline bool in_biome_tiles(float x, float y, const BiomeRect& b) {
    const int tx = static_cast<int>(x / 100.0f), ty = static_cast<int>(y / 100.0f);
    return tx >= static_cast<int>(b.x1 / 100.0f) && tx <= static_cast<int>(b.x2 / 100.0f)
        && ty >= static_cast<int>(b.y1 / 100.0f) && ty <= static_cast<int>(b.y2 / 100.0f);
}

// (bx, by) — где считать биом. В шаге — морковка, в простое — тело.
// ===== Хроно-квесты (редактор: Quests — 13 квестов Starve.io; вики «Chrono Quests», debug/starve_wiki_quests.html;
// владелец, 2026-11-20) =====
// Все 13 — с рождения, у каждого свой срок; клиент считает таймер от handshake [16] (сколько игрок прожил). Квест с целью:
// цель до срока — выполнен [42, id], срок вышел — провален [43, id]. «Выжить», «Мирный», «После 1 дня в зиме»: срок
// вышел — выполнен, нарушил правило — провал сразу. Награда — [27, id] от клиента: не призраку, не во время крафта и
// разбора; не влезает — «инвентарь полон», кнопка остаётся (владелец); забрал — [44, id] (за 11 и 12 клиент сам +1 слот).
// Умер — квесты новой жизни заново, незабранное пропадает. Перезаход — handshake [16] прожито, [17] состояния.
// «Одному» (alone — все, кроме «5 сундуков» и «Мирного»; владелец, вики): провал, если ПОЛУЧИЛ предмет из сундука или
// экстрактора (и своего), из чужого ящика (выкинутого или смерти; ящики мобов — можно, и чужих убитых), из сундука с
// сокровищами, или взял кит. Не получил (инвентарь полон) — не провал. Воровство (капюшон) — когда будет. Команды на
// квесты не влияют
struct QuestDef { uint64_t time; bool by_time; bool alone; int item; int bag; uint32_t score; };
const QuestDef QUEST_DEFS[QUEST_COUNT] = {
    {2880000, false, true,  INV::DRAGON_ORB,     0, 7500},    // 0 сердце дракона в пещере, 6 дней
    {1440000, false, true,  INV::DRAGON_CUBE,    0, 7500},    // 1 аметист, 3
    {1440000, true,  true,  INV::GEMME_GREEN,    0, 7500},    // 2 выжить, не теряя жизни, 3 (скрин оригинала; было 4)
    {1440000, false, false, INV::GEMME_ORANGE,   0, 3000},    // 3 5 сундуков с сокровищами, 3
    {2880000, true,  false, INV::GEMME_BLUE,     0, 3000},    // 4 мирный, 6
    {2400000, false, true,  INV::SPECIAL_FUR,    0, 3000},    // 5 100 хлеба в зиме, 5
    {1920000, true,  true,  INV::SPECIAL_FUR_2,  0, 3000},    // 6 после 1 дня — в зиме, 4 (скрин оригинала; было 5)
    {4800000, false, true,  INV::LAVA_ORB,       0, 10000},   // 7 лавовый дракон в лаве, 10
    {2880000, false, true,  INV::LAVA_CUBE,      0, 7500},    // 8 рейдит, 6
    {3840000, false, true,  INV::PITCHFORK_PART, 0, 6000},    // 9 100 хлеба в пустыне, 8 (скрин оригинала; было 7)
    {2880000, false, true,  INV::PILOT_GLASSES,  0, 7500},    // 10 изумруд, 6
    {3840000, false, true,  -1,                  1, 10000},   // 11 червь, 8: +1 слот рюкзака
    {3360000, false, true,  -1,                  1, 10000},   // 12 исследователь, 7: +1 слот рюкзака
    // 13, 14 — новые у оригинала (скрины владельца, 2026-11-21): срок 6 дней у обоих; лава — золотые вилы, как у пустыни.
    // Очки за награду в оригинале не знаем — взяты как у пустыни и у червя / исследователя (владелец: «пусть так»)
    {2880000, false, true,  INV::PITCHFORK_PART, 0, 6000},    // 13 100 хлеба в лаве, 6
    {2880000, false, true,  -1,                  1, 10000},   // 14 100 000 очков одному, 6 (владелец): +1 слот рюкзака
    {479520000, false, false, -1,                2, 0},       // 15 50 000 очков — только sea farm (ниже)
};
// Forest (владелец, 2026-11-22): только два квеста — «Выжить, не теряя жизни» за 4 дня и «100 000 очков одному» за 5;
// остальные в Forest закрыты с рождения (состояние 1, клиенту не шлём; клиент их строки прячет). Награды и очки — как в normal.
// Sea farm (handshake оригинала [38], владелец 2026-11-25): четыре — «Выжить» и «5 сундуков» за 4 дня (награды как в normal),
// «50 000 очков» — 2 слота (владелец: было 17, стало 19), «100 000 очков» — сок червя (на изумрудную машину), оба — 999 дней
// (у оригинала 479 520 000 мс), без очков за награду; ни у одного нет «одному» (флаги 0)
constexpr uint64_t QUEST_SEAFARM_LONG = 479520000;   // 999 дней
inline bool quest_in_mode(int q) {
    if (forest_mode())  return q == Q_SURVIVE || q == Q_SCORE;
    if (seafarm_mode()) return q == Q_SURVIVE || q == Q_LUCK || q == Q_SCORE || q == Q_SCORE50;
    return q != Q_SCORE50;
}
inline uint64_t quest_time(int q) {
    if (forest_mode() && q == Q_SURVIVE) return 1920000;   // 4 дня
    if (forest_mode() && q == Q_SCORE)   return 2400000;   // 5 дней
    if (seafarm_mode() && (q == Q_SURVIVE || q == Q_LUCK)) return 1920000;   // 4 дня
    if (seafarm_mode() && q == Q_SCORE)  return QUEST_SEAFARM_LONG;
    return QUEST_DEFS[q].time;
}
// «Одному»: в sea farm — ни у одного квеста
inline bool quest_alone(int q) { return QUEST_DEFS[q].alone && !seafarm_mode(); }
// Награда: в sea farm у «100 000 очков» — сок червя, без слота и очков
inline QuestDef quest_reward(int q) {
    QuestDef d = QUEST_DEFS[q];
    if (seafarm_mode() && q == Q_SCORE) { d.item = INV::SANDWORM_JUICE; d.bag = 0; d.score = 0; }
    return d;
}
constexpr uint16_t QUEST_FARM_GOAL = 100;      // пшеницы, муки, хлеба
constexpr uint32_t QUEST_SCORE_GOAL = 100000;  // «Reach 100,000 score alone»
constexpr uint32_t QUEST_SCORE50_GOAL = 50000; // sea farm: «Reach 50 000 points»
// Фермеры: [0] зима, [1] пустыня, [2] лава — квест и «в его биоме ли игрок»
constexpr int QUEST_FARMERS = 3;
inline int farmer_quest(int k) { return k == 0 ? Q_FARMER : (k == 1 ? Q_FARMER_DESERT : Q_FARMER_LAVA); }
inline bool farmer_here(const PlayerData* p, int k) { return k == 0 ? p->in_winter : (k == 1 ? p->in_desert : p->in_lava); }
constexpr uint16_t QUEST_LUCK_GOAL = 5;        // сундуков с сокровищами
constexpr uint32_t QUEST_EXPLORE_MS = 480000;  // по дню в каждом биоме, можно в несколько заходов (владелец)

inline uint8_t quest_client_state(uint8_t s) { return s == 0 ? 1 : (s == 1 ? 0 : s); }   // клиент: 1 идёт, 0 провален

void quest_send(PlayerData* p, uint8_t code, int q) {
    const uint8_t pkt[2] = {code, static_cast<uint8_t>(q)};
    send_to(p, std::string_view(reinterpret_cast<const char*>(pkt), 2));
}

void quest_done(PlayerData* p, int q) {
    if (q < 0 || q >= QUEST_COUNT || p->quest[q] != 0) return;
    p->quest[q] = 2;
    quest_send(p, 42, q);   // succeed_quest
}

void quest_fail(PlayerData* p, int q) {
    if (q < 0 || q >= QUEST_COUNT || p->quest[q] != 0) return;
    p->quest[q] = 1;
    quest_send(p, 43, q);   // fail_quest
}

void quest_fail_alone(PlayerData* p) {
    for (int q = 0; q < QUEST_COUNT; q++) if (quest_alone(q)) quest_fail(p, q);
}

// «Мирный»: убить нельзя этих (ранить можно; владелец)
constexpr bool quest_peaceful_mob(uint16_t type) {
    switch (type) {
        case ITEM_VULTURE: case ITEM_HAWK: case ITEM_BOAR: case ITEM_RABBIT: case ITEM_PENGUIN: case ITEM_GOLDEN_CHICKEN:
        case ITEM_BABY_DRAGON: case ITEM_BABY_LAVA: case ITEM_BABY_MAMMOTH: case ITEM_CRAB: case ITEM_CRAB_BOSS:
        case ITEM_GOLDEN_HEN:
            return true;
        default:
            return false;
    }
}

// «Мирный»: поставил шип или дверь с шипами — провал (колючий куст — можно; владелец)
constexpr bool quest_spike_type(int type) {
    switch (type) {
        case ITEM_SPIKE: case ITEM_STONE_SPIKE: case ITEM_GOLD_SPIKE: case ITEM_DIAMOND_SPIKE: case ITEM_AMETHYST_SPIKE:
        case ITEM_REIDITE_SPIKE:
        case ITEM_WOOD_DOOR_SPIKE: case ITEM_STONE_DOOR_SPIKE: case ITEM_GOLD_DOOR_SPIKE: case ITEM_DIAMOND_DOOR_SPIKE:
        case ITEM_AMETHYST_DOOR_SPIKE: case ITEM_REIDITE_DOOR_SPIKE:
            return true;
        default:
            return false;
    }
}

// Игрок убил моба (оружием или снарядом): «Мирный», «5 сундуков» — сундук считается до выдачи предмета (владелец)
void quest_mob_killed(PlayerData* p, uint16_t type) {
    if (quest_peaceful_mob(type)) quest_fail(p, Q_PEACE);
    if (type == ITEM_TREASURE_CHEST && p->quest[Q_LUCK] == 0 && ++p->quest_chests >= QUEST_LUCK_GOAL) quest_done(p, Q_LUCK);
}

// Фермеры (владелец): what 0 — пшеница в свою мельницу, 1 — мука из своей мельницы, 2 — хлеб из своей хлебной печи.
// Только после входа в биом квеста и в нём (выйти — провал, update_quests). Чужие мельницы и печи не считаются
void quest_farm(PlayerData* p, int what, int n) {
    for (int k = 0; k < QUEST_FARMERS; k++) {
        const int q = farmer_quest(k);
        if (p->quest[q] != 0 || !p->farm_in[k] || !farmer_here(p, k)) continue;
        uint16_t* c = what == 0 ? p->farm_wheat : (what == 1 ? p->farm_flour : p->farm_bread);
        c[k] = static_cast<uint16_t>(std::min(65535, c[k] + n));
        if (p->farm_wheat[k] >= QUEST_FARM_GOAL && p->farm_flour[k] >= QUEST_FARM_GOAL && p->farm_bread[k] >= QUEST_FARM_GOAL)
            quest_done(p, q);
    }
}

// Биом исследователя (номера как в [67] клиента): 0 лес (и острова, и пляж — вики), 1 зима (и пещера), 2 лава,
// 3 пустыня; -1 — океан, не считается (вики). Лес главнее, как в update_biomes
int quest_biome(const PlayerData* p) {
    const float x = static_cast<float>(p->px), y = static_cast<float>(p->py);
    bool f = false, d = false, w = false, l = false;
    for (const auto& b : biomes) {
        if (is_in_biome(x, y, b)) {
            if (b.type == 4) f = true;
            else if (b.type == 2) d = true;
            else if (b.type == 1 || b.type == 5) w = true;
            else if (b.type == 3) l = true;
        } else if (b.type == 4 && is_in_sand(x, y, b)) f = true;
    }
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    if (cx >= 0 && cx < WORLD_CHUNKS_W && cy >= 0 && cy < WORLD_CHUNKS_H && sand_grid[cx][cy]) f = true;   // остров
    if (f) return 0;
    if (d) return 3;
    if (w) return 1;
    if (l) return 2;
    return -1;
}

// Каждый кадр, у живого игрока: сроки, «Выжить», сердце / сок в своём биоме, изумруд, зима после 1 дня, фермеры (не
// выходить), исследователь
void update_quests(PlayerData* p, uint64_t now) {
    const uint64_t age = now - p->born_time;
    const uint64_t dt = p->quest_tick ? std::min<uint64_t>(now - p->quest_tick, 1000) : 0;
    p->quest_tick = now;
    for (int q = 0; q < QUEST_COUNT; q++)
        if (p->quest[q] == 0 && age >= quest_time(q)) {
            if (QUEST_DEFS[q].by_time) quest_done(p, q);
            else quest_fail(p, q);
        }
    // «Выжить»: любая потеря жизни (мобы, полоски, огонь, игроки…); удар на 0 — нет (владелец)
    if (p->quest[Q_SURVIVE] == 0 && p->health < MAX_HEALTH - 0.001f) quest_fail(p, Q_SURVIVE);
    // Сердце дракона / лавовое сердце / сок червя: появилось в инвентаре, пока ты в своём биоме, — выполнен, вне его —
    // провал (редактор: have … elsewhere fail; вики: сок — подобрать в пустыне, дракон — в пещере или в зиме)
    auto have_in = [&](int q, int item, bool here) {
        if (p->quest[q] != 0 || p->inventory[item] == 0) return;
        if (here) quest_done(p, q);
        else quest_fail(p, q);
    };
    have_in(Q_DRAGON, INV::DRAGON_HEART, p->in_winter);
    have_in(Q_LAVA, INV::LAVA_HEART, p->in_lava);
    have_in(Q_SANDWORM, INV::SANDWORM_JUICE, p->in_desert);
    // Изумруд — любым путём, и со слома своей изумрудной машины (владелец: в оригинале так фармят очки пилота)
    if (p->quest[Q_EMERALD] == 0 && p->inventory[INV::EMERALD] > 0) quest_done(p, Q_EMERALD);
    // После 1 дня (8 мин от рождения) — только в зиме до конца срока
    if (p->quest[Q_HOOD] == 0 && age >= DAY_LENGTH && !p->in_winter) quest_fail(p, Q_HOOD);
    // Фермеры: зашёл в биом — выходить нельзя («without come back»)
    for (int k = 0; k < QUEST_FARMERS; k++) {
        const int q = farmer_quest(k);
        if (p->quest[q] != 0) continue;
        if (farmer_here(p, k)) p->farm_in[k] = true;
        else if (p->farm_in[k]) quest_fail(p, q);
    }
    // 100 000 очков одному (провал «одному» — quest_fail_alone, как у остальных)
    if (p->quest[Q_SCORE] == 0 && p->score >= QUEST_SCORE_GOAL) quest_done(p, Q_SCORE);
    if (p->quest[Q_SCORE50] == 0 && p->score >= QUEST_SCORE50_GOAL) quest_done(p, Q_SCORE50);   // sea farm
    // Исследователь: время в каждом биоме суммируется; набрал день — [67, биом] (иконка зелёная), все 4 — выполнен
    if (p->quest[Q_EXPLORER] == 0 && dt > 0) {
        const int bi = quest_biome(p);
        if (bi >= 0 && !(p->explore_done & (1 << bi))) {
            p->explore_ms[bi] += static_cast<uint32_t>(dt);
            if (p->explore_ms[bi] >= QUEST_EXPLORE_MS) {
                p->explore_done |= static_cast<uint8_t>(1 << bi);
                quest_send(p, 67, bi);   // explorer_quest
                if (p->explore_done == 0xF) quest_done(p, Q_EXPLORER);
            }
        }
    }
}

// [27, id] — забрать награду
void quest_claim(PlayerData* p, int q) {
    if (q < 0 || q >= QUEST_COUNT || p->quest[q] != 2) return;
    if (p->ghost || p->crafting) return;   // призраку, во время крафта и разбора — нельзя (владелец)
    const QuestDef d = quest_reward(q);   // sea farm — свои награды
    if (d.item >= 0) {
        if (!can_take_item(p, d.item)) { send_inv_full(p); return; }   // кнопка остаётся (владелец)
        give_item(p, d.item, 1);
    }
    if (d.bag > 0) add_inventory_bonus(p, d.bag);   // клиент сам на [44]: +1 слот за 11, 12, 14, в sea farm +2 за 15, 0 за 14
    p->score += d.score;   // очки — при получении награды (владелец, 2026-11-21)
    p->quest[q] = 3;
    quest_send(p, 44, q);   // claimed
}

// Состояния для handshake [17] (перезаход)
std::string quest_states_json(const PlayerData* p) {
    std::string s = "[";
    for (int q = 0; q < QUEST_COUNT; q++) {
        if (q) s += ",";
        s += std::to_string(quest_client_state(p->quest[q]));
    }
    return s + "]";
}

void update_biomes(PlayerData* player, float bx, float by) {
    player->in_winter = false;
    player->in_desert = false;
    player->in_water = false;
    player->in_lava = false;
    player->in_current = false;

    bool in_any_biome = false;
    bool in_sand_biome = false;

    bool b_forest = false, b_desert = false, b_winter = false, b_lava = false;
    for (const auto& b : biomes) {
        if (is_in_biome(bx, by, b)) {
            in_any_biome = true;
            if (b.type == 4) b_forest = true;
            if (b.type == 2) b_desert = true;
            // if (b.type == 1) b_winter = true;
            if (b.type == 1 || b.type == 5) b_winter = true;   // пещера дракона = зима
            if (b.type == 3) b_lava = true;
        }
        if (b.type == 4 && is_in_sand(bx, by, b)) in_sand_biome = true;
    }
    // Эффекты биома: лето > пустыня > зима > лава (порядок, обратный копанию)
    if (!b_forest) {
        if (b_desert)      player->in_desert = true;
        else if (b_winter) player->in_winter = true;
        else if (b_lava)   player->in_lava = true;
    }

    int cx = static_cast<int>(bx / CHUNK_SIZE);
    int cy = static_cast<int>(by / CHUNK_SIZE);
    bool on_sand_tile = false;

    if (cx >= 0 && cx < WORLD_CHUNKS_W && cy >= 0 && cy < WORLD_CHUNKS_H) {
        uint8_t w_type = water_grid[cx][cy];
        // Река подхватывает только если НЕ летим
        if (w_type == 2 && !player->flying) player->in_current = true;

        // Если летим над рекой — вода нас тоже не касается
        if (w_type > 0 && !(w_type == 2 && player->flying)) {
            // Движение вниз считается активным, если last_ny > 0 ЛИБО если кнопки отпущены (река несет строго вниз!)
            bool moving_down = (player->last_ny > 0.0f) || (player->input_x == 0 && player->input_y == 0);
            bool touching_shore = (w_type == 2 && moving_down && cy + 1 < WORLD_CHUNKS_H &&
                                   water_grid[cx][cy + 1] != 2 && (by + PLAYER_RADIUS >= (cy + 1) * 100.0f));
            if (!touching_shore) {
                player->in_water = true;
            }
        }

        on_sand_tile = sand_grid[cx][cy];
    }

    // Если мы не в биоме и не на песке, мы в океане за картой
    if (!in_any_biome && !in_sand_biome && !on_sand_tile) {
        player->in_water = true;
    }

    // Для питья: на воде ли игрок. Мост не мешает — запоминаем до того, как мост снимет in_water
    player->over_water = player->in_water;
    // Мост: вода под ним не замедляет и не несёт течением. Скорость — как на суше того биома,
    // где стоит мост: океан и мокрая кромка у берега -> биома нет -> 240, озеро в пустыне -> 200
    if (cx >= 0 && cx < WORLD_CHUNKS_W && cy >= 0 && cy < WORLD_CHUNKS_H && bridge_grid[cx][cy]) {
        player->in_water = false;
        player->in_current = false;
    }
}
// ===== Почтовый ящик кадра + камера игрока =====
// Всё, что случилось за кадр, копится здесь. В конце кадра каждому игроку уходит своё:
// только то, что попало в его камеру, одним пакетом каждого вида.
constexpr uint32_t MAX_UNITS = 1000;                  // handshake[7]: uid = pid * MAX_UNITS + id
constexpr float VIEW_W = 3840.0f, VIEW_H = 2160.0f;   // камера у всех одна, от экрана не зависит

struct View { float x1, y1, x2, y2; };

// Центр камеры: угол экрана из [1, x, y] + половина экрана. Камеры ещё не было — вокруг игрока
// View view_of(const PlayerData* p) {
//     float cx = p->tx, cy = p->ty;
//     if (p->cam_valid) {
//         cx = p->cam_x + p->screen_w * 0.5f;
//         cy = p->cam_y + p->screen_h * 0.5f;
//     }
//     return {cx - VIEW_W * 0.5f, cy - VIEW_H * 0.5f, cx + VIEW_W * 0.5f, cy + VIEW_H * 0.5f};
// }

// Камера: от угла из [1, x, y] на 3840×2160, сдвинута на 100 влево-вверх. Клиент шлёт камеру только при
// смене клетки 100 px, поэтому сервер видит её с опозданием до 99 px (у левого края: последний пакет 89,
// камера уже 2 — та же клетка, пакета нет, игрок на x=1 выпадал). Пока [1, x, y] не пришёл — вокруг игрока
constexpr float VIEW_LAG = 100.0f;
View view_of(const PlayerData* p) {
    if (p->cam_valid)
        return {p->cam_x - VIEW_LAG, p->cam_y - VIEW_LAG,
                p->cam_x - VIEW_LAG + VIEW_W, p->cam_y - VIEW_LAG + VIEW_H};
    const float cx = static_cast<float>(p->tx), cy = static_cast<float>(p->ty);
    return {cx - VIEW_W * 0.5f, cy - VIEW_H * 0.5f, cx + VIEW_W * 0.5f, cy + VIEW_H * 0.5f};
}

// Насколько далеко от игрока камера может показывать юниты (спектатор скриптов: клиент шлёт [1, x, y] вдали от себя).
// Замер владельца на оригинале, 2026-11-22: вправо — игрок на клетке 88 (x 8820) стену на x 13528 видит, на 87 (8770) — нет;
// вниз — на клетке 255 (y 25551) стену на y 28850 видит, на 254 (25495) — нет. Граница — по клетке игрока: 47 клеток по x,
// 33 по y. Камера (view_of) должна целиком лежать в этих клетках вокруг клетки игрока — так обе границы сходятся. Влево и
// вверх не мерили — так же (TODO: сверить).
// [1, x, y] за рамкой сервер пропускает — остаётся прежняя камера, и потом она не пересчитывается (как у оригинала, владелец:
// увёл камеру дальше — «квадрат камеры висит» на последнем месте, катайся сколько хочешь; ушёл телом, а камера стоит — видно,
// что там, пока клиент не пришлёт камеру ближе к игроку). Обычной камере не мешает: вокруг игрока она самое большее
// +3740 / +2060 от него (камера 3840 × 2160 от угла экрана)
constexpr int CAM_REACH_X = 47, CAM_REACH_Y = 33;   // клеток по 100 от клетки игрока
bool camera_allowed(const PlayerData* p, float cam_x, float cam_y) {
    const int cx = static_cast<int>(std::floor(p->tx / CHUNK_SIZE));
    const int cy = static_cast<int>(std::floor(p->ty / CHUNK_SIZE));
    const float x1 = static_cast<float>((cx - CAM_REACH_X) * CHUNK_SIZE), x2 = static_cast<float>((cx + CAM_REACH_X + 1) * CHUNK_SIZE);
    const float y1 = static_cast<float>((cy - CAM_REACH_Y) * CHUNK_SIZE), y2 = static_cast<float>((cy + CAM_REACH_Y + 1) * CHUNK_SIZE);
    const float vx = cam_x - VIEW_LAG, vy = cam_y - VIEW_LAG;   // как в view_of
    return vx >= x1 && vx + VIEW_W <= x2 && vy >= y1 && vy + VIEW_H <= y2;
}

inline bool in_view(const View& v, float x, float y) {
    return x >= v.x1 && x < v.x2 && y >= v.y1 && y < v.y2;
}

inline uint32_t unit_uid(const UnitData& u) { return static_cast<uint32_t>(u.pid) * MAX_UNITS + u.id; }
// Ястреб и гриф: в info / extra — где птица сейчас (make_mob_unit). Улетает за край экрана — цель вне камеры, но сама ещё
// в ней: шлём, клиент доведёт полёт за край (владелец: у оригинала улетают, у нас исчезали на взлёте — DELETE по цели).
// Уберётся на следующем решении птицы (цель вне камеры) или при сдвиге камеры
inline bool bird_in_view(const View& v, const UnitData& u) {
    if (u.pid != 0 || (u.type != ITEM_HAWK && u.type != ITEM_VULTURE)) return false;
    return in_view(v, static_cast<float>(u.info), static_cast<float>(u.extra));
}

// Юнит только для удаления: клиент читает из него pid, action и id
inline UnitData delete_unit_data(uint32_t uid) {
    UnitData u;
    u.pid = static_cast<uint8_t>(uid / MAX_UNITS);
    u.id = static_cast<uint16_t>(uid % MAX_UNITS);
    u.action = 1;   // STATE.DELETE
    return u;
}

struct NatureHit { uint16_t i, j, angle_sound, id; };   // [7]: клетка, (угол & 0xFE) | звук, id ресурса
struct UnitHit   { uint32_t uid; uint8_t b[4]; };        // [13]: id u16, pid, угол | звук

struct Outbox {
    std::vector<UnitData>  units;    // игроки, постройки, ягоды, мобы
    std::vector<NatureHit> nature;   // удары по природе
    std::vector<UnitHit>   builds;   // удары по постройкам и мобам
} outbox;

inline void queue_unit(const UnitData& u) { outbox.units.push_back(u); }

// Снаряды (стрелы и заклинания посохов) — юниты игрока: pid стрелка, id из его пула (как постройки). Код — после perform_attack
struct Spell {
    uint8_t  pid = 0;
    uint16_t id = 0;
    uint8_t  kind = 0;          // клиент: 0 посох смерти (красный), 1 посох жизни (зелёный), 2…8 стрелы деревянная … драконья
    uint8_t  angle = 0;         // угол стрелка, байт
    bool     fly = false;       // поверху (стрелок летит или на башне): клиент рисует над игроками (extra & 1)
    bool     tower = false;     // стрелок на башне
    bool     air = false;       // стрелок летит
    float    sx = 0, sy = 0;    // откуда
    float    dx = 0, dy = 0;    // куда (единичный)
    float    range = 0;         // докуда (дальность, у края карты — до края)
    float    done = 0;          // где был на прошлом общем тике (там и проверяется попадание — update_spells)
    uint64_t t0 = 0;
    int      players = 0, mobs = 0, buildings = 0;   // урон
    bool     heal = false;      // посох жизни: лечит, а не ранит
};
std::unordered_map<uint32_t, Spell> spells;   // uid (pid · MAX_UNITS + id) → снаряд

// Снаряд: в info / extra — где он сейчас (без младших бит). Летит за край камеры — конец пути вне её, а сам ещё в ней: шлём
inline bool spell_in_view(const View& v, const UnitData& u) {
    if (u.pid == 0 || u.type != ITEM_SPELL) return false;
    return in_view(v, static_cast<float>(u.info & ~0xF), static_cast<float>(u.extra & ~1));
}

inline void append_unit(std::vector<uint8_t>& pkt, const UnitData& u) {
    if (pkt.empty()) { pkt.push_back(0); pkt.push_back(0); }
    const uint8_t* b = reinterpret_cast<const uint8_t*>(&u);
    pkt.insert(pkt.end(), b, b + sizeof(UnitData));
}

inline void append_u16(std::vector<uint8_t>& pkt, uint16_t v) {
    pkt.push_back(v & 0xFF);
    pkt.push_back(v >> 8);
}

// Раз в кадр, в самом конце: каждому игроку — его часть накопленного
void flush_outbox() {
    if (outbox.units.empty() && outbox.nature.empty() && outbox.builds.empty()) return;

    std::vector<uint8_t> units_pkt, nature_pkt, builds_pkt;
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* p = &players[i];
        if (!p->alive || !p->ws) continue;
        const View v = view_of(p);
        units_pkt.clear(); nature_pkt.clear(); builds_pkt.clear();

        for (const UnitData& u : outbox.units) {
            const uint32_t uid = unit_uid(u);
            if (u.action & 1) {                                   // удалён: только тем, у кого был
                if (p->known.erase(uid)) append_unit(units_pkt, u);
                continue;
            }
            if (in_view(v, u.x, u.y) || bird_in_view(v, u) || spell_in_view(v, u)) {   // в камере: новый или обновление
                p->known.insert(uid);
                append_unit(units_pkt, u);
            } else if (p->known.erase(uid)) {                     // ушёл из камеры
                append_unit(units_pkt, delete_unit_data(uid));
            }
        }

        for (const NatureHit& h : outbox.nature) {
            if (!in_view(v, h.i * 100.0f + 50.0f, h.j * 100.0f + 50.0f)) continue;
            if (nature_pkt.empty()) append_u16(nature_pkt, 7);
            append_u16(nature_pkt, h.i);
            append_u16(nature_pkt, h.j);
            append_u16(nature_pkt, h.angle_sound);
            append_u16(nature_pkt, h.id);
        }

        for (const UnitHit& h : outbox.builds) {
            if (!p->known.count(h.uid)) continue;                 // юнита у клиента нет — трясти нечего
            if (builds_pkt.empty()) { builds_pkt.push_back(13); builds_pkt.push_back(0); }
            builds_pkt.insert(builds_pkt.end(), h.b, h.b + 4);
        }

        auto send = [&](const std::vector<uint8_t>& pkt) {
            if (!pkt.empty()) p->ws->send(std::string_view(reinterpret_cast<const char*>(pkt.data()), pkt.size()), uWS::OpCode::BINARY);
        };
        send(units_pkt);
        send(nature_pkt);
        send(builds_pkt);
    }
    outbox.units.clear();
    outbox.nature.clear();
    outbox.builds.clear();
}

// Куда трясётся объект от удара: от того, кто бьёт, к объекту (владелец: в оригинале постройку и природу откатывает
// от игрока, куда бы он ни смотрел; у нас был угол игрока — тряслось туда, куда он смотрит). Байт угла для [7] / [13]:
// клиент берёт (байт >> 1) / 127 · 2π, младший бит — звук
inline uint8_t hit_push_angle(float from_x, float from_y, float to_x, float to_y) {
    float a = std::atan2(to_y - from_y, to_x - from_x);
    if (a < 0.0f) a += PI_2;
    return static_cast<uint8_t>((static_cast<int>(std::lround(a / PI_2 * 127.0f)) % 127) << 1);
}

// Угол — как в [13] у построек: (угол & 0xFE) | звук. Клиент (hitten) берёт (u16 >> 1) / 127 · 2π, то есть ждёт
// 0…127; со старым «угол << 1» направление удваивалось — природа тряслась от игрока только при ударе вправо, при
// ударе вверх или вниз — вбок, влево — к игроку (владелец: «когда как»)
void broadcast_hit_animation(int cx, int cy, uint16_t object_type_id, uint8_t attack_angle) {
    outbox.nature.push_back({static_cast<uint16_t>(cx), static_cast<uint16_t>(cy),
                             static_cast<uint16_t>((attack_angle & 0xFE) | 1),
                             object_type_id});
}

// ==============================================================================
// ПОСТРОЙКИ
// Постройка живёт в двух местах: в map_grid (коллизия и удары, как у природы)
// и в реестре buildings (юнит для клиентов, владелец, таймер горения).
// ==============================================================================
// constexpr uint32_t MAX_UNITS = 1000;          // handshake[7]: uid = pid * MAX_UNITS + id
constexpr uint64_t BUILD_DELAY = 1000;        // build_delay
constexpr float BUILD_DISTANCE = 120.0f;      // как превью на клиенте
// Радиусы станций для кнопок крафта (замеры с оригинала)
constexpr float WORKBENCH_CRAFT_RADIUS = 200.0f;
constexpr float FIRE_CRAFT_RADIUS = 200.0f;        // костёр, большой костёр, печь
constexpr float WELL_CRAFT_RADIUS = 200.0f;
constexpr uint64_t FIRE_BURN_MS = 120000;     // time_life_fire
constexpr uint64_t BIG_FIRE_BURN_MS = 360000; // time_life_big_fire

struct Building {
    uint32_t uid = 0;
    uint8_t pid = 0;
    uint16_t id = 0;
    uint16_t type = 0;     // ITEMS клиента
    float x = 0, y = 0;
    uint8_t angle = 0;
    int cx = 0, cy = 0;
    uint64_t expire = 0;   // 0 = стоит, пока не сломают
    uint16_t info = 0;     // уходит клиенту в поле info юнита (у двери бит 1 = открыта)
    uint16_t action = 0;   // поле action юнита: у сундука — предмет, (id + 1) · 2
    int16_t  item = -1;    // из какого предмета (INV) поставлена — ресурсы при сломе
    uint32_t fuel = 0;     // печь: поленьев внутри, без предела u16 (клиенту в info — младшие 16 бит, furnace_set)
};
std::unordered_map<uint32_t, Building> buildings;

// ===== Растения (посаженные семечки): постройки игрока =====
// info: 10 — растёт; выросло — число плодов; | 0x10 — засохло (плоды остаются). До роста засохнуть нельзя,
// поэтому 26 и 16 до роста не уходят (у ягод и помидора 26 ломает отрисовку: fruits[10]).
struct PlantStats { uint32_t born, grown, water, life; uint8_t max_fruits; int drop; };

// мс, docs/editor/config_default.json (born_*, grown_*, water_*, time_life_*). water — не на PLOT
PlantStats get_plant_stats_normal(int type);

// Sea farm: «Crops grow speed is buffed by 25%» (приветствие оригинала; владелец, 2026-11-25). Рост (born) × 0.8 — как в конфиге
// sea farm 2024 (debug/sea_farm_config_07_06_2024.json; не мерили). Новый плод (grown) × 0.625 — замер оригинала без одежды
// крестьянина (владелец, 2026-11-30): ягода 23–25 с, скорее 25 (40 → 25), пшеница 10 (16 → 10) — у обеих ровно 5/8; в конфиге
// 2024 было × 0.75. Засыхание и жизнь — как в normal; алоэ не ускорено (конфиг 2024). Арбуза в том конфиге нет — ускорен, как
// остальные (владелец, 2026-11-25: оставить)
PlantStats get_plant_stats(int type) {
    PlantStats s = get_plant_stats_normal(type);
    if (seafarm_mode() && s.life > 0 && type != ITEM_ALOE_VERA_SEED) {
        s.born  = static_cast<uint32_t>(s.born * 4 / 5);
        s.grown = static_cast<uint32_t>(s.grown * 5 / 8);
    }
    return s;
}

PlantStats get_plant_stats_normal(int type) {
    switch (type) {
        case ITEM_SEED:            return {120000, 40000,  200000, 3840000, 3, INV::PLANT};
        case ITEM_WHEAT_SEED:      return {120000, 16000,  200000, 3840000, 1, INV::WILD_WHEAT};
        case ITEM_PUMPKIN_SEED:    return {160000, 50000,  250000, 3840000, 1, INV::PUMPKIN};
        case ITEM_GARLIC_SEED:     return {240000, 120000, 200000, 3840000, 1, INV::GARLIC};
        case ITEM_CARROT_SEED:     return {240000, 30000,  200000, 3840000, 1, INV::CARROT};
        case ITEM_TOMATO_SEED:     return {240000, 30000,  200000, 3840000, 3, INV::TOMATO};
        case ITEM_WATERMELON_SEED: return {240000, 180000, 200000, 2880000, 1, INV::WATERMELON};
        case ITEM_THORNBUSH_SEED:  return {240000, 15000,  240000, 3840000, 1, INV::THORNBUSH};
        case ITEM_ALOE_VERA_SEED:  return {240000, 200000, 200000, 3840000, 1, INV::ALOE_VERA};
        default:                   return {};
    }
}
inline bool is_plant_type(int type) { return get_plant_stats(type).life > 0; }

constexpr uint64_t PLOT_WATER_MULT = 3;               // замер: на PLOT засыхает в 3 раза реже
constexpr float PEASANT_PLANT_SPEED = 1.25f;          // замер оригинала (владелец, 2026-11-30): sea farm, ягода 25 → 20 с — время ÷ 1.25
constexpr float WINTER_PEASANT_PLANT_SPEED = 1.5f;    // по памяти; владелец (2026-11-21): пойдёт

struct Plant {
    uint64_t born_at = 0;      // когда вырастет (info 10 → 0)
    uint64_t next_fruit = 0;   // когда следующий плод
    uint64_t dry_at = 0;       // когда засохнет без полива: от роста ростка, с одеждой и без одинаково (владелец, 2026-11-21: в одежде крестьянина плоды идут чаще — до засухи их больше)
    uint64_t die_at = 0;       // когда умрёт (от посадки)
    float speed = 1.0f;        // одежда крестьянина на момент посадки: ускоряет born и grown
    bool on_plot = false;
    bool grown = false;
    bool dry = false;
    uint8_t fruits = 0;
};
std::unordered_map<uint32_t, Plant> plants;   // uid постройки -> растение
std::unordered_map<uint32_t, uint64_t> extractor_next;   // uid экстрактора -> когда следующий ресурс (0 = стоит)
std::unordered_map<uint32_t, uint64_t> machine_next;     // uid мельницы / хлебной печи -> когда следующий продукт (0 = стоит)
struct EmeraldMachine { uint32_t owner = 0; double per_sec = 0.0; double frac = 0.0; };
std::unordered_map<uint32_t, EmeraldMachine> emerald_machines;   // uid изумрудной машины -> владелец и очки (ниже)
uint32_t emerald_machine_rate(const struct PlayerData* p);       // ниже, у призрака

inline uint16_t plant_info(const Plant& p) {
    return p.grown ? static_cast<uint16_t>(p.fruits | (p.dry ? 0x10 : 0)) : 10;
}
inline uint64_t plant_water_ms(const PlantStats& s, const Plant& p) {
    return static_cast<uint64_t>(s.water) * (p.on_plot ? PLOT_WATER_MULT : 1);
}

// Какие предметы инвентаря ставятся и чем становятся. Пока только станции крафта.
int building_type_for_item(int item) {
    switch (item) {
        // Станции
        case INV::WORKBENCH: return ITEM_WORKBENCH;
        case INV::FIRE:      return ITEM_FIRE;
        case INV::BIG_FIRE:  return ITEM_BIG_FIRE;
        case INV::FURNACE:   return ITEM_FURNACE;
        case INV::WELL:      return ITEM_WELL;

        // Стены
        case INV::WALL:          return ITEM_WALL;
        case INV::STONE_WALL:    return ITEM_STONE_WALL;
        case INV::GOLD_WALL:     return ITEM_GOLD_WALL;
        case INV::DIAMOND_WALL:  return ITEM_DIAMOND_WALL;
        case INV::AMETHYST_WALL: return ITEM_AMETHYST_WALL;
        case INV::REIDITE_WALL:  return ITEM_REIDITE_WALL;

        // Двери (пока не открываются)
        case INV::WOOD_DOOR:     return ITEM_WOOD_DOOR;
        case INV::STONE_DOOR:    return ITEM_STONE_DOOR;
        case INV::GOLD_DOOR:     return ITEM_GOLD_DOOR;
        case INV::DIAMOND_DOOR:  return ITEM_DIAMOND_DOOR;
        case INV::AMETHYST_DOOR: return ITEM_AMETHYST_DOOR;
        case INV::REIDITE_DOOR:  return ITEM_REIDITE_DOOR;

        // Шипы (пока не ранят)
        case INV::SPIKE:          return ITEM_SPIKE;
        case INV::STONE_SPIKE:    return ITEM_STONE_SPIKE;
        case INV::GOLD_SPIKE:     return ITEM_GOLD_SPIKE;
        case INV::DIAMOND_SPIKE:  return ITEM_DIAMOND_SPIKE;
        case INV::AMETHYST_SPIKE: return ITEM_AMETHYST_SPIKE;
        case INV::REIDITE_SPIKE:  return ITEM_REIDITE_SPIKE;

        // Двери с шипами
        case INV::WOOD_DOOR_SPIKE:     return ITEM_WOOD_DOOR_SPIKE;
        case INV::STONE_DOOR_SPIKE:    return ITEM_STONE_DOOR_SPIKE;
        case INV::GOLD_DOOR_SPIKE:     return ITEM_GOLD_DOOR_SPIKE;
        case INV::DIAMOND_DOOR_SPIKE:  return ITEM_DIAMOND_DOOR_SPIKE;
        case INV::AMETHYST_DOOR_SPIKE: return ITEM_AMETHYST_DOOR_SPIKE;
        case INV::REIDITE_DOOR_SPIKE:  return ITEM_REIDITE_DOOR_SPIKE;

        // База (пока просто стоят: без своей логики)
        case INV::CHEST:           return ITEM_CHEST;
        case INV::TOTEM:           return ITEM_TOTEM;
        case INV::BED:             return ITEM_BED;
        case INV::SIGN:            return ITEM_SIGN;
        case INV::WOOD_TOWER:      return ITEM_WOOD_TOWER;
        case INV::RESURRECTION:    return ITEM_RESURRECTION;
        case INV::EMERALD_MACHINE: return ITEM_EMERALD_MACHINE;
        case INV::WINDMILL:        return ITEM_WINDMILL;
        case INV::BREAD_OVEN:      return ITEM_BREAD_OVEN;
        case INV::GARLAND:         return ITEM_GARLAND;
        case INV::ROOF:            return ITEM_ROOF;
        case INV::BRIDGE:          return ITEM_BRIDGE;
        case INV::EXTRACTOR_MACHINE_STONE:    return ITEM_EXTRACTOR_MACHINE_STONE;
        case INV::EXTRACTOR_MACHINE_GOLD:     return ITEM_EXTRACTOR_MACHINE_GOLD;
        case INV::EXTRACTOR_MACHINE_DIAMOND:  return ITEM_EXTRACTOR_MACHINE_DIAMOND;
        case INV::EXTRACTOR_MACHINE_AMETHYST: return ITEM_EXTRACTOR_MACHINE_AMETHYST;
        case INV::EXTRACTOR_MACHINE_REIDITE:  return ITEM_EXTRACTOR_MACHINE_REIDITE;

        case INV::PLOT:            return ITEM_PLOT;

        // Семена
        case INV::SEED:            return ITEM_SEED;
        case INV::WHEAT_SEED:      return ITEM_WHEAT_SEED;
        case INV::PUMPKIN_SEED:    return ITEM_PUMPKIN_SEED;
        case INV::GARLIC_SEED:     return ITEM_GARLIC_SEED;
        case INV::CARROT_SEED:     return ITEM_CARROT_SEED;
        case INV::TOMATO_SEED:     return ITEM_TOMATO_SEED;
        case INV::WATERMELON_SEED: return ITEM_WATERMELON_SEED;
        case INV::THORNBUSH_SEED:  return ITEM_THORNBUSH_SEED;
        case INV::ALOE_VERA_SEED:  return ITEM_ALOE_VERA_SEED;

        default: return -1;
    }
}

// Ставится только по сетке, что бы ни прислал клиент: INV_INFOS[...].grid == 1 на клиенте
struct Building;
bool refresh_building_life(Building& b, const StaticObject& obj);

bool building_grid_only(int type) {
    return type == ITEM_BRIDGE || type == ITEM_ROOF || type == ITEM_PLOT || type == ITEM_WOOD_TOWER;
}

// Радиус, которым постройка «занимает место» при постановке.
// Твёрдые — своей коллизией. Грядка, башня и кровать коллизии не имеют, но ставить на них нельзя:
// они занимают хитбокс − 10. Остальные без коллизии (костры и т.п.) — хитбоксом.
constexpr float TOMATO_PLACE_RADIUS = 35.0f;   // место при постановке; хитбокс удара 55. TODO: сверить с оригиналом
constexpr int   GARLAND_PER_CELL = 5;           // гирлянд на одну клетку с крышей (замер)

float placement_radius(int type) {
    if (type == ITEM_TOMATO_SEED) return TOMATO_PLACE_RADIUS;
    const Radii r = get_unit_radii(type);
    if (r.col > 0.0f) return r.col;
    if (type == ITEM_PLOT || type == ITEM_WOOD_TOWER || type == ITEM_BED) return r.hit - 10.0f;
    return r.hit;
}

// Постройка к постройке (замер владельца в оригинале: ставил руками вплотную к целям от sb,
// debug/units_1794697310508.txt, units_1794698785798.txt). Новая встаёт не ближе «ставлю» (новой) + «стоит» (стоящей)
// от центра стоящей — радиусы у одной постройки разные: стена 45 / 45 (стена к стене 90), шип 55 / 30 (шип к стене 100,
// стена к шипу 75, шип к шипу 85), шип к костру 55, к сундуку 60, к хлебной печи 90 — сходится. Точность ±1.5 px
// (координаты у клиента целые, это ближайшие удачные — верхняя граница). Каменная и рейдитовая стены, рейдитовый шип,
// дверь с шипами как цели — так же, как деревянные; золото / алмаз / аметист не мерили — как остальные.
float build_radius_existing(int type) {
    switch (type) {
        case ITEM_WALL: case ITEM_STONE_WALL: case ITEM_GOLD_WALL: case ITEM_DIAMOND_WALL: case ITEM_AMETHYST_WALL: case ITEM_REIDITE_WALL:
        case ITEM_WOOD_DOOR: case ITEM_STONE_DOOR: case ITEM_GOLD_DOOR: case ITEM_DIAMOND_DOOR: case ITEM_AMETHYST_DOOR: case ITEM_REIDITE_DOOR:
        case ITEM_WORKBENCH: case ITEM_FURNACE: case ITEM_WELL: case ITEM_BED: case ITEM_WOOD_TOWER: case ITEM_TOTEM: case ITEM_PLOT:
        case ITEM_WINDMILL:
        case ITEM_EXTRACTOR_MACHINE_STONE: case ITEM_EXTRACTOR_MACHINE_GOLD: case ITEM_EXTRACTOR_MACHINE_DIAMOND:
        case ITEM_EXTRACTOR_MACHINE_AMETHYST: case ITEM_EXTRACTOR_MACHINE_REIDITE:
            return 45.0f;                       // стена к ним 89.3–91.4
        case ITEM_SPIKE: case ITEM_STONE_SPIKE: case ITEM_GOLD_SPIKE: case ITEM_DIAMOND_SPIKE: case ITEM_AMETHYST_SPIKE: case ITEM_REIDITE_SPIKE:
        case ITEM_WOOD_DOOR_SPIKE: case ITEM_STONE_DOOR_SPIKE: case ITEM_GOLD_DOOR_SPIKE: case ITEM_DIAMOND_DOOR_SPIKE:
        case ITEM_AMETHYST_DOOR_SPIKE: case ITEM_REIDITE_DOOR_SPIKE:
            return 30.0f;                       // стена 75.2–75.6, шип 84.4–86.3
        case ITEM_BREAD_OVEN: case ITEM_RESURRECTION: case ITEM_EMERALD_MACHINE:
            return 35.0f;                       // стена 80.1–81.2, шип 89.8–90.9
        case ITEM_CHEST:
            return 5.0f;                        // стена 51.4, шип 60.4. TODO: сверить с оригиналом (2 пробы)
        case ITEM_FIRE: case ITEM_BIG_FIRE: case ITEM_SIGN:
            return 0.0f;                        // стена 46.4–48.4, шип 54.6–56.1: мешает только центр
        case ITEM_ROOF: case ITEM_BRIDGE: case ITEM_GARLAND:
            return 0.0f;                        // пол: на них ставится всё (стена 2.0 / 3.6)
        default:
            if (is_plant_type(type)) return 0.0f;   // семечки: стена 44.9–48.8, шип 55.5–56.1
            return placement_radius(type);     // TODO: сверить с оригиналом
    }
}
float build_radius_new(int type) {
    // Замер: новая вплотную к стене-цели (стоит 45), ближайшие удачные, debug/units_1794702317276.txt,
    // units_1794703202587.txt, units_1794703277946.txt, units_1794705089530.txt, units_1794705587267.txt.
    // Одинаковые постройки друг к другу и к другим целям — сходится.
    switch (type) {
        case ITEM_WALL: case ITEM_STONE_WALL: case ITEM_GOLD_WALL: case ITEM_DIAMOND_WALL: case ITEM_AMETHYST_WALL: case ITEM_REIDITE_WALL:
            return 45.0f;                       // деревянная и рейдитовая: к стене 89.3–91.4, рейдитовая к рейдитовой 90.4
        case ITEM_SPIKE: case ITEM_STONE_SPIKE: case ITEM_GOLD_SPIKE: case ITEM_DIAMOND_SPIKE: case ITEM_AMETHYST_SPIKE: case ITEM_REIDITE_SPIKE:
            return 55.0f;                       // деревянный, аметистовый, рейдитовый: к стене 100–103, к шипу 85.2–87.3, к костру 56
        case ITEM_WOOD_DOOR: case ITEM_STONE_DOOR: case ITEM_GOLD_DOOR: case ITEM_DIAMOND_DOOR: case ITEM_AMETHYST_DOOR: case ITEM_REIDITE_DOOR:
            return 50.0f;                       // деревянная: к стене 94.6–98.0; остальные так же (владелец, 2026-11-21)
        case ITEM_WOOD_DOOR_SPIKE: case ITEM_STONE_DOOR_SPIKE: case ITEM_GOLD_DOOR_SPIKE: case ITEM_DIAMOND_DOOR_SPIKE:
        case ITEM_AMETHYST_DOOR_SPIKE: case ITEM_REIDITE_DOOR_SPIKE:
            return 56.0f;                       // деревянная: к стене 101.0–102.3; остальные так же (владелец, 2026-11-21)
        case ITEM_PLOT:
            return 40.0f;                       // по сетке: к стене 86.1–88.1 встала, 68.8 — нет; к сундуку (стоял раньше)
                                                // 45.3–88.4, 4 грядки вокруг сундука на углу клеток (units_1794708427429.txt);
                                                // к алмазу d1 (коллизия 75) в соседнюю клетку встала, к руде с коллизией 85 —
                                                // только по диагонали. Значит 31–40. TODO: сверить с оригиналом
        case ITEM_CHEST:
            return 54.0f;                       // к стене 99.2–104.1
        case ITEM_FIRE:
            return 66.0f;                       // к стене 111.8–113.2, к игроку 86.0 (отказ 82.7)
        case ITEM_BIG_FIRE:
            return 80.0f;                       // к стене 125.0–129.0
        case ITEM_WORKBENCH:
            return 65.0f;                       // к стене 110.0–111.9
        case ITEM_FURNACE:
            return 60.0f;                       // к стене 105.7–108.2
        case ITEM_WELL:
            return 65.0f;                       // к стене 111.1–112.3, к колодцу 109.6 (стоит 45)
        case ITEM_SIGN:
            return 60.0f;                       // к стене 104.6–106.1, к табличке 60.0–64.1
        case ITEM_TOTEM:
            return 53.0f;                       // к стене 98.3 (1 проба, сходится — владелец, 2026-11-21)
        case ITEM_WINDMILL:
            return 90.0f;                       // к стене 135.0–138.4, к мельнице 139.1
        case ITEM_BREAD_OVEN:
            return 91.0f;                       // к стене 136.1–138.4, к хлебной печи 126.0 (стоит 35)
        case ITEM_EXTRACTOR_MACHINE_STONE: case ITEM_EXTRACTOR_MACHINE_GOLD: case ITEM_EXTRACTOR_MACHINE_DIAMOND:
        case ITEM_EXTRACTOR_MACHINE_AMETHYST: case ITEM_EXTRACTOR_MACHINE_REIDITE:
            return 50.0f;                       // рейдитовый: к стене 95.3–97.1, к экстрактору 96.3. TODO: остальные
        case ITEM_EMERALD_MACHINE:
            return 81.0f;                       // к стене 126.2–128.7, к изумрудной машине 117.2 (стоит 35)
        case ITEM_RESURRECTION:
            return 91.0f;                       // изумрудная машина + 10 (владелец: иначе слишком сильно; в оригинале 141 — к стене 186.2–188.0)
        case ITEM_BED:
            return 71.0f;                       // к стене 116.2–117.1, к кровати 117.0 (стоит 45)
        default:
            if (is_plant_type(type)) return 80.0f;   // все семечки (арбуз не мерили): к стене 124.4–126.8, друг к другу 80.1–81.8
            return placement_radius(type);     // остальное (мост, крыша, башня, гирлянда) ставится без этой проверки
    }
}

constexpr float NATURE_OVERLAP = 15.0f;   // постройка заходит «ставлю»-радиусом в коллизию дерева/камня на 15 (замер)
// Постройка к игроку: не ближе «ставлю» новой + 20 (замер, debug/build_1794721998925.txt, игрок стоит в (3750, 3150);
// первая постройка каждого типа — повторы логгер терял): встала / отказ — стена 66.1 / 63.2, шип 75.1 / 72.2,
// сундук 76.7 / 73.3, костёр 86.0 / 82.7 и 87.5 / 83.8, семечко 100.3 и 102.0 / 99.2. Коллизия постройки тут ни при чём:
// костёр и семечко без коллизии, а держатся дальше всех
constexpr float PLAYER_BUILD_RADIUS = 20.0f;
// Бегущий — по цели шага (куда идёт, её же шлём клиенту), не ближе «ставлю» + 0: замер (debug/build_1794728108100.txt,
// стену / шип ставили перед бегущим, у владельца подлагивало — берём медиану): цель при появлении стены — медиана 45.4
// (квартили 36–50, 63 штуки), шипа — 54.9 (46–59, 30 штук), т. е. ровно «ставлю» 45 / 55, на 20 глубже, чем к стоящему.
// Потом его выталкивает на край коллизии (шип ~60, стена ~70–74). TODO: сверить с оригиналом (путь до появления)
constexpr float MOVING_PLAYER_BUILD_RADIUS = 0.0f;
// Дикие пшеница и алоэ — не ближе «ставлю» + своё (замер владельца, свободно): пшеница (13300, 18700) — стена встала на 7.3,
// ближе нет, прямо на неё нельзя; шип — не ближе 15.8. Алоэ (12500, 18500) — стена 44.9, шип 57.3 (коллизия алоэ 45
// для стройки не считается, как у природы). TODO: сверить с оригиналом (у алоэ — ближе ли)
constexpr float WHEAT_BUILD_OFFSET = -40.0f;
constexpr float ALOE_BUILD_OFFSET  = -1.0f;
// Сундук с сокровищами — не ближе «ставлю» − 40, как дикая пшеница (владелец, 2026-11-29, оригинал: к сундуку (10700, 19300)
// встал костёр в 27.8, к (10500, 23100) — стена в 6.7; обычный сундук почти целиком заходит, но в центр — нет). Стена 6.7 и
// костёр 27.8 дают поправку не больше −38.2, «сундуку — заметно дальше 5–10» — больше −44; −40 у пшеницы замерено (стена 7.3).
// Стена 5, шип 15, сундук 14, костёр 26, семечко 40. Пробовали «ставлю» + 0, 8 и 25 у всех — не сходится с замером.
// Пол (мост, крыша, башня) и гирлянда — можно, как на моба. TODO: сверить границы с оригиналом (замерены только «встала»)
constexpr float TREASURE_BUILD_OFFSET = -40.0f;
// Постройка к мобу — не ближе «ставлю» + своё у моба к тому месту, где он сейчас, и стоя, и в прыжке (по телу посреди
// прыжка, не по цели — в отличие от бегущего игрока). Замер стеной (сам стоял, моб стоит; отказ / встала):
//   кролик 33.4 / 34.5 (debug/build_1794743990433.txt; 33.4 и 34.5 — в прыжке, по телу)       → −11
//   волк 59.6 / 61.8 (build_1794742065040.txt, _1794742118374.txt)                               → +15
//   зимний дракончик 58.2 / 61.3 (build_1794743806270.txt, _1794743862773.txt)                   → +15
//   дракон 92.2 / 94.8 (build_1794743590573.txt), большой мамонт 94.1 / 95.3 (build_1794743339997.txt) → +49.5
// В прыжке у всех — по телу: волк — отказ при теле 45.6 и цели 63.4, дракон — при теле 31.8 и цели 120.
// Остальные НЕ МЕРИЛИ — на глазок по размеру (решение владельца: механика редкая, стену в моба почти никто не ставит):
// мелкие — как кролик, средние — как волк, большие — как мамонт. Мелкие — хитбокс до 25, большие — от 85 (дракон).
inline float mob_build_offset(uint16_t type) {
    switch (type) {
        // мелкие: −11 (кролик — замер; пингвин, золотая курица — не мерили)
        case ITEM_RABBIT: case ITEM_PENGUIN: case ITEM_GOLDEN_CHICKEN:
            return -11.0f;
        // большие: +49.5 (дракон, большой мамонт — замер; лавовый дракон, кракен, червь — не мерили)
        case ITEM_DRAGON: case ITEM_MAMMOTH:
        case ITEM_LAVA_DRAGON: case ITEM_KRAKEN: case ITEM_SAND_WORM:
            return 49.5f;
        // средние: +15 (волк, зимний дракончик — замер; паук, лиса, медведь, пиранья, пламя, краб, большой краб, кабан,
        // маленький мамонт, золотая несушка, лавовый дракончик, ястреб, гриф и всё прочее — не мерили)
        default:
            return 15.0f;
    }
}
// По сетке — шире: центр клетки не ближе 150 к игроку, у любой постройки. Замер грядками (игрок в (3533, 2529),
// (7019, 2514), (9294, 2548), заполнил всё вокруг): не встали до 146.7, встали от 152.5; с игроком в центре клетки
// соседние 100 и 141 заняты, через одну (200) — свободно (стена, шип, сундук). Свой персонаж не мешает (владелец)
constexpr float GRID_PLAYER_RADIUS = 150.0f;

// «Пол»: мост и крыша не мешают ставить другое на ту же клетку
bool building_is_floor(int type) {
    return type == ITEM_BRIDGE || type == ITEM_ROOF;
}

// Ставится куда угодно, без учёта коллизий (хоть на другие постройки), но только одна такая на клетку.
// Башня — тоже так, но в отличие от моста и крыши сама мешает ставить на неё другое (хитбокс − 10).
bool building_places_freely(int type) {
    return type == ITEM_BRIDGE || type == ITEM_ROOF || type == ITEM_WOOD_TOWER;
}

// Есть ли мост на клетке точки
// bool bridge_at(float x, float y) {
//     const int tx = static_cast<int>(x / 100.0f), ty = static_cast<int>(y / 100.0f);
//     for (const auto& [uid, b] : buildings) {
//         if (b.type == ITEM_BRIDGE && static_cast<int>(b.x / 100.0f) == tx && static_cast<int>(b.y / 100.0f) == ty) return true;
//     }
//     return false;
// }
// Есть ли мост на клетке точки
bool bridge_at(float x, float y) {
    const int tx = static_cast<int>(x / 100.0f), ty = static_cast<int>(y / 100.0f);
    if (tx < 0 || tx >= WORLD_CHUNKS_W || ty < 0 || ty >= WORLD_CHUNKS_H) return false;
    return bridge_grid[tx][ty] != 0;
}

UnitData make_building_unit(const Building& b) {
    UnitData unit;
    unit.pid = b.pid;
    unit.angle = b.angle;
    unit.action = b.action;
    // Печь горит — action = 2: клиент рисует её зажжённой, с отсветом и пятном на земле только при action == 2
    // (draw_furnace, draw_furnace_halo / _ground). Пакет уходит на каждое изменение info (положил, сгорело полено)
    if (b.type == ITEM_FURNACE) unit.action = (b.fuel > 0) ? 2 : 0;
    unit.type = b.type;
    unit.x = static_cast<uint16_t>(b.x);
    unit.y = static_cast<uint16_t>(b.y);
    unit.id = b.id;
    unit.info = b.info;
    unit.speed = 0;
    unit.extra = 0;
    return unit;
}

// Новая постройка: [24] — сразу, а юнит — на ближайшем общем тике (оригинал, debug/door_1795208385720.txt, 6 деревянных стен
// из 6: ответ 5 Б через 80–99 мс после клика — пинг, стена — пакетом юнитов ещё через 27–56 мс, на тике; клик → стена 116–154,
// медиана 129). До тика её юнит никому не уходит (и в refresh_view), потом — целиком, с тем, что успело поменяться (тотем)
struct PendingNewBuilding { uint32_t uid; uint64_t due; };   // due — номер общего тика (g_tick)
std::vector<PendingNewBuilding> pending_new_buildings;
std::unordered_set<uint32_t> building_show_later;

void broadcast_building(const Building& b, bool removed) {
    if (!removed && building_show_later.count(b.uid)) return;   // поставлена в этом тике — покажется на своём
    UnitData unit = make_building_unit(b);
    if (removed) unit.action = 1;   // STATE.DELETE
    queue_unit(unit);
}

// Ягоды на кусте "p": юнит FRUIT (100) на месте куста, info = сколько ягод (0..5)
UnitData make_fruit_unit(const StaticObject& obj) {
    UnitData unit;
    unit.pid = 0;
    unit.angle = 0;
    unit.action = 0;
    unit.type = ITEM_FRUIT;
    unit.x = static_cast<uint16_t>(obj.x);
    unit.y = static_cast<uint16_t>(obj.y);
    unit.id = obj.fruit_id;
    unit.info = static_cast<uint16_t>(std::max<int>(0, obj.health));
    unit.speed = 0;
    unit.extra = 0;
    return unit;
}

void broadcast_fruit(const StaticObject& obj) {
    if (!obj.fruit_id) return;
    queue_unit(make_fruit_unit(obj));
}

void team_totem_removed(const struct Building& b);          // команды — ниже
void team_create(struct PlayerData* leader, uint32_t totem_uid);

// Постройка уже убрана из map_grid: убрать из реестра и сказать клиентам
// Сломали ударом: у сервера постройки нет сразу (коллизия, лут), а DELETE клиентам — тиком после твоего ATTACK
// (delete_due = g_tick + HIT_EFFECT_TICKS). Оригинал, debug/door_1795215626069.txt (деревянные стены, 5 из 5): тряска и
// лут [3] — до ATTACK, стена пропадает следующим пакетом юнитов после него (через 55–76 мс), перед ним — 7 Б (что это — TODO,
// похоже на счётчик построек [71]). id до DELETE не выдаётся (dying_building_uids)
struct PendingBuildingDelete { UnitData del; uint32_t uid; uint64_t due; };
std::vector<PendingBuildingDelete> pending_building_deletes;
std::unordered_set<uint32_t> dying_building_uids;

void apply_pending_building_deletes() {
    if (pending_building_deletes.empty()) return;
    std::vector<PendingBuildingDelete> later;
    for (const PendingBuildingDelete& d : pending_building_deletes) {
        if (d.due > g_tick) { later.push_back(d); continue; }
        queue_unit(d.del);
        dying_building_uids.erase(d.uid);
    }
    pending_building_deletes.swap(later);
}

// delete_due — номер общего тика, на котором клиентам уйдёт DELETE (0 — сразу)
void forget_building(uint32_t uid, uint64_t delete_due = 0) {
    auto it = buildings.find(uid);
    if (it == buildings.end()) return;
    if (it->second.type == ITEM_BRIDGE) bridge_grid[it->second.cx][it->second.cy] = 0;
    plants.erase(uid);
    extractor_next.erase(uid);
    machine_next.erase(uid);
    emerald_machines.erase(uid);
    team_totem_removed(it->second);
    if (delete_due) {
        UnitData del = make_building_unit(it->second);
        del.action = 1;   // STATE.DELETE
        pending_building_deletes.push_back({del, uid, delete_due});
        dying_building_uids.insert(uid);
    } else {
        broadcast_building(it->second, true);
    }
    building_show_later.erase(uid);
    buildings.erase(it);
}

// Счётчик построек [71]: сколько у игрока построек и летящих снарядов так, как их видит клиент — новая считается с тика,
// когда её показали (building_show_later), сломанная ударом — до своего DELETE (dying_building_uids)
void count_units(uint16_t counts[PLAYER_SLOTS]) {
    for (int i = 0; i < PLAYER_SLOTS; i++) counts[i] = 0;
    auto add = [&](uint32_t uid) { const uint32_t pid = uid / MAX_UNITS; if (pid < PLAYER_SLOTS) counts[pid]++; };
    for (const auto& [uid, b] : buildings) if (!building_show_later.count(uid)) add(uid);
    for (uint32_t uid : dying_building_uids) add(uid);
    for (const auto& [uid, s] : spells) add(uid);
}

void send_unit_count(PlayerData* p, uint16_t n) {
    p->units_sent = n;
    const uint16_t pkt[2] = {71, n};
    send_to(p, std::string_view(reinterpret_cast<const char*>(pkt), sizeof(pkt)));
}

// Убрать постройку целиком (догорел костёр и т.п.)
void remove_building(uint32_t uid) {
    auto it = buildings.find(uid);
    if (it == buildings.end()) return;
    auto& cell = map_grid[it->second.cx][it->second.cy];
    for (auto o = cell.begin(); o != cell.end(); ++o) {
        if (o->is_building && o->uid == uid) { cell.erase(o); break; }
    }
    forget_building(uid);
}

// Удар по постройке: анимация у клиентов, пакет hitten_other [13, 0, id u16, pid, угол | звук]

// Удар по постройке: [13, 0] один раз, дальше по 4 Б на постройку: id u16, pid, угол | звук
// Удар по постройке: запись [13] — уйдёт тем, у кого эта постройка есть
void broadcast_building_hit(uint32_t uid, uint8_t attack_angle) {
    auto it = buildings.find(uid);
    if (it == buildings.end()) return;
    const uint16_t id = it->second.id;
    outbox.builds.push_back({uid, {static_cast<uint8_t>(id & 0xFF), static_cast<uint8_t>(id >> 8),
                                   it->second.pid, static_cast<uint8_t>((attack_angle & 0xFE) | 1)}});
}

int free_unit_id(uint8_t pid) {
    for (uint32_t id = 1; id < MAX_UNITS; id++) {
        const uint32_t uid = pid * MAX_UNITS + id;
        if (!buildings.count(uid) && !spells.count(uid) && !dying_building_uids.count(uid))   // и снаряды; сломанная ждёт DELETE
            return static_cast<int>(id);
    }
    return -1;
}

// Есть ли рядом постройка одного из типов
bool building_near(const PlayerData* player, std::initializer_list<int> types, float radius) {
    for (const auto& [uid, b] : buildings) {
        bool match = false;
        for (int t : types) if (b.type == t) { match = true; break; }
        if (!match) continue;
        const float dx = b.x - player->px, dy = b.y - player->py;
        if (dx * dx + dy * dy <= radius * radius) return true;
    }
    return false;
}

// Вода для крафта: игрок прямо сейчас стоит телом в воде (центр тела, без упреждения движения).
// Та же логика, что в update_biomes: река/озеро по клеткам, всё вне биомов и пляжей — океан.
bool near_water(const PlayerData* player) {
    if (player->flying) return false;
    const float x = player->px, y = player->py;
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return true;
    if (water_grid[cx][cy] > 0) return true;
    if (sand_grid[cx][cy]) return false;
    for (const auto& b : biomes) {
        if (is_in_biome(x, y, b)) return false;
        if (b.type == 4 && is_in_sand(x, y, b)) return false;
    }
    return true;
}

// Можно ли тут строить: земля, а не вода. Землёй считается весь прямоугольник биома
// (и края у пляжей, где вода накатывает поверх), острова и песок. Реки и озёра — вода.
// На мосту строить можно — bridge_at в проверке постройки.
bool build_point_on_land(float x, float y) {
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return false;
    if (water_grid[cx][cy] > 0) return false;
    if (sand_grid[cx][cy]) return true;
    // for (const auto& b : biomes) {
    //     if (x >= b.x1 && x <= b.x2 && y >= b.y1 && y <= b.y2) return true;
    //     if (b.type == 4 && is_in_sand(x, y, b)) return true;
    // }
    for (const auto& b : biomes) {
        if (in_biome_tiles(x, y, b)) return true;   // как в generate_world: клетка справа и снизу тоже не море
        if (b.type == 4 && is_in_sand(x, y, b)) return true;
    }
    return false;
}

bool near_workbench(const PlayerData* player) { return building_near(player, {ITEM_WORKBENCH}, WORKBENCH_CRAFT_RADIUS); }
// Огонь для крафта: костры, печь, пока в ней есть дерево, и лавовое озеро под ногами — и на мосту (владелец)
bool near_fire(const PlayerData* player) {
    if (in_lava_pool(player)) return true;
    for (const auto& [uid, b] : buildings) {
        if (b.type != ITEM_FIRE && b.type != ITEM_BIG_FIRE && !(b.type == ITEM_FURNACE && b.fuel > 0)) continue;
        const float dx = b.x - player->px, dy = b.y - player->py;
        if (dx * dx + dy * dy <= FIRE_CRAFT_RADIUS * FIRE_CRAFT_RADIUS) return true;
    }
    return false;
}
// Колодец для крафта — только с наполнениями (см. well_give)
bool near_well(const PlayerData* player) {
    for (const auto& [uid, b] : buildings) {
        if (b.type != ITEM_WELL || b.info == 0) continue;
        const float dx = b.x - player->px, dy = b.y - player->py;
        if (dx * dx + dy * dy <= WELL_CRAFT_RADIUS * WELL_CRAFT_RADIUS) return true;
    }
    return false;
}

// Флаги станций для кнопок крафта: [12] верстак, [19] огонь, [36] вода, [47] колодец. force — отправить все.
void update_station_flags(PlayerData* player, bool force) {
    struct Flag { bool& last; bool now; uint8_t packet; };
    Flag flags[] = {
        {player->st_workbench, near_workbench(player), 12},
        {player->st_fire,      near_fire(player),      19},
        {player->st_water,     near_water(player),     36},
        {player->st_well,      near_well(player),      47},
    };
    for (auto& f : flags) {
        if (!force && f.last == f.now) continue;
        f.last = f.now;
        const uint8_t pkt[2] = {f.packet, static_cast<uint8_t>(f.now ? 1 : 0)};
        send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), 2));
    }
}

bool build_blocked_by_mob(int type, float x, float y, bool grid, uint64_t now);   // ниже, после mobs

// Клиент ставит постройку: [10, предмет, угол 0-255, режим 0 = свободно / 1 = по сетке]
void try_build(PlayerData* player, int item, int angle, int mode, uint64_t now) {
    if (player->flying) return;   // в полёте (fly = 1) строить нельзя
    // Тотем (владелец): в команде — нельзя (и лидеру, пока стоит старый); после выхода, кика или распада — 30 с нельзя,
    // как и вступить; распалась — всей команде, и лидеру тоже
    if (item == INV::TOTEM && (player->team >= 0 || now < player->team_wait_until)) return;
    // Изумрудная машина: одна на игрока, не из океана (биом — где стоит игрок)
    uint32_t emerald_rate = 0;
    if (item == INV::EMERALD_MACHINE) {
        for (const auto& [euid, em] : emerald_machines) if (em.owner == player->id) return;
        emerald_rate = emerald_machine_rate(player);
        if (emerald_rate == 0) return;
    }
    if (player->crafting || now < player->next_build_time) return;
    if (!has_item(player, item)) return;
    const int type = building_type_for_item(item);
    if (type < 0) return;
    // Семечко: плывущий (не на мосту) сажает только на PLOT (см. ниже). Отказ — тишина (владелец: у оригинала при отказе
    // стройки ничего не приходит, при успехе — accept_build [24])
    const bool seed = is_plant_type(type);
    // Гирлянда всегда ставится свободно: 120 перед игроком, угол игрока — даже если клиент прислал mode = 1 (замер)
    if (type == ITEM_GARLAND) mode = 0;

    // Точка постройки: 120 перед игроком, в режиме сетки — центр клетки (как превью клиента)
    const float a = (static_cast<uint8_t>(angle) / 255.0f) * PI_2;
    float x = player->px + std::cos(a) * BUILD_DISTANCE;
    float y = player->py + std::sin(a) * BUILD_DISTANCE;
    if (mode == 1 || building_grid_only(type)) {
        x = std::floor(x / 100.0f) * 100.0f + 50.0f;
        y = std::floor(y / 100.0f) * 100.0f + 50.0f;
    }
    if (x < 1.0f || y < 1.0f || x >= CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f || y >= CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f) return;
    // Крайние клетки карты — только мосты и крыши (владелец: стены, шипы и прочее у края нельзя)
    {
        const int ecx = static_cast<int>(x / CHUNK_SIZE), ecy = static_cast<int>(y / CHUNK_SIZE);
        const bool edge = ecx == 0 || ecy == 0 || ecx == WORLD_CHUNKS_W - 1 || ecy == WORLD_CHUNKS_H - 1;
        if (edge && type != ITEM_BRIDGE && type != ITEM_ROOF) return;
    }

    // // Мост — только на воду. Всё остальное — на землю или на мост.
    // const bool on_land = build_point_on_land(x, y);
    // if (type == ITEM_BRIDGE) {
    //     if (on_land) return;
    // } else if (!on_land && !bridge_at(x, y)) {
    //     return;
    // }
    
    // Мост — куда угодно (суша, вода), одна штука на клетку: это проверяет блок "пол" ниже.
    // Всё остальное — на землю или на мост.
    // if (type != ITEM_BRIDGE && !build_point_on_land(x, y) && !bridge_at(x, y)) return;

    // Семечко (замер): точка в клетке с грядкой — на грядку, в её центр, одна посадка на грядку.
    // Без грядки — только на сушу, не с моста и не вплавь (на грядку можно и с моста, и вплавь)
    bool on_plot = false;
    if (seed) {
        const int tx = static_cast<int>(x / CHUNK_SIZE), ty = static_cast<int>(y / CHUNK_SIZE);
        bool planted = false, tower = false;
        for (const auto& o : map_grid[tx][ty]) {
            if (o.is_building && o.type == ITEM_PLOT) on_plot = true;
            if (o.is_building && o.type == ITEM_WOOD_TOWER) tower = true;   // владелец: башня на грядке — семечко не садится
            // Занята только посадкой на грядку: семечко, посаженное до грядки, на неё не переезжает и не мешает
            if (o.is_building && is_plant_type(o.type)) {
                auto pit = plants.find(o.uid);
                if (pit != plants.end() && pit->second.on_plot) planted = true;
            }
        }
        if (on_plot && planted) return;   // на грядке уже растёт
        if (on_plot && tower) return;
        if (on_plot) {
            x = tx * 100.0f + 50.0f;
            y = ty * 100.0f + 50.0f;
        } else {
            if (player->in_water) return;
            if (bridge_at(static_cast<float>(player->px), static_cast<float>(player->py))) return;
            if (!build_point_on_land(x, y)) return;
        }
    }
    // Гирлянда (замер): только на клетку с крышей, до 5 на клетку. Ставится всегда свободно (см. mode = 0 выше)
    const bool garland = (type == ITEM_GARLAND);
    if (garland) {
        const int tx = static_cast<int>(x / CHUNK_SIZE), ty = static_cast<int>(y / CHUNK_SIZE);
        bool roof = false;
        int count = 0;
        for (const auto& o : map_grid[tx][ty]) {
            if (!o.is_building) continue;
            if (o.type == ITEM_ROOF) roof = true;
            if (o.type == ITEM_GARLAND) count++;
        }
        if (!roof || count >= GARLAND_PER_CELL) return;
    }

    // Озеро лавы (владелец): без моста на нём строить нельзя ничего (и сажать); можно мост, крышу, башню и гирлянду на
    // крыше. Озеро — точка постройки ближе радиуса озера к центру (тот же, что жжёт игрока). Замер (оригинал, la 3 в
    // (19150, 2050), радиус 165): 8 стен вплотную вокруг — 165.0, 165.0, 164.8, 164.8 (с отброшенной дробью — до 165.5 /
    // 166.2), остальные 166–168. Отказ — тишина: у оригинала при отказе ничего не приходит, при успехе — accept_build (владелец)
    if (!garland && !building_places_freely(type) && point_in_lava_pool(x, y) && !bridge_at(x, y)) return;

    // Мост, крыша, башня — куда угодно (вода, природа, суша), одна такая на клетку: это проверяет блок "пол" ниже.
    // Гирлянда — на крыше, где бы та ни стояла. Всё остальное — на землю или на мост.
    if (!seed && !garland && !building_places_freely(type) && !build_point_on_land(x, y) && !bridge_at(x, y)) return;

    const Radii r = get_unit_radii(type);
    const float own = placement_radius(type);
    const bool floor_type = building_places_freely(type);

    // Мост, крыша, башня: одна такая на клетку, коллизии не проверяются
    if (floor_type) {
        const int tx = static_cast<int>(x / 100.0f), ty = static_cast<int>(y / 100.0f);
        for (const auto& [uid, b] : buildings) {
            if (b.type == type && static_cast<int>(b.x / 100.0f) == tx && static_cast<int>(b.y / 100.0f) == ty) return;
        }
    }

    // Не на другой объект и не на постройку
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    const int scan = static_cast<int>(std::ceil((std::max(own, build_radius_new(type)) + MAX_COL_RADIUS) / CHUNK_SIZE));
    for (int i = -scan; i <= scan; i++) {
        for (int j = -scan; j <= scan; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            for (const auto& o : map_grid[nx][ny]) {
                if (floor_type || on_plot || garland) break;             // пол проверен выше; на грядке место своё
                // Гирлянда висит на крыше и ставить другое не мешает. TODO: сверить с оригиналом
                if (o.is_building && o.type == ITEM_GARLAND) continue;
                if (seed && o.is_building && o.type == ITEM_PLOT) continue;   // замер: семечку грядка мешает только своей клеткой
                if (type == ITEM_PLOT && o.is_building && is_plant_type(o.type)) continue;   // замер: грядка встаёт и на семечко
                if (o.is_building && building_is_floor(o.type)) continue;   // на мосту и под крышей строить можно
                if (!o.is_building && o.type == ITEM_ALOE_VERA_MOB) continue;   // дикое алоэ — в build_blocked_by_mob
                // Постройки: «ставлю» новой + «стоит» стоящей (build_radius_*). Природа: «ставлю» новой + коллизия объекта − 15
                // (замер, debug/units_1794708085119.txt: стена, шип, семечко, сундук у всех деревьев, камней, руд, кустов,
                // пальм, кактуса — d − «ставлю» = коллизия − 15 с точностью 1–2 px)
                const float other = o.is_building ? build_radius_existing(o.type) : o.col_radius;
                const float mine  = build_radius_new(type);
                if (o.is_building ? (mine + other <= 0.0f) : (other <= 0.0f)) continue;
                const float allowed = o.is_building ? 0.0f : NATURE_OVERLAP;
                const float dx = o.x - x, dy = o.y - y, min_d = mine + other - allowed;
                if (dx * dx + dy * dy < min_d * min_d) return;
            }
        }
    }
    // Не на игрока: «ставлю» новой + PLAYER_BUILD_RADIUS — у всех, и без коллизии (костёр, табличка, семечко: замер).
    // Свой персонаж не мешает (владелец). Мост, крыша и башня — ставятся и на игроков, гирлянда висит на крыше.
    // Семечко на грядку — TODO: сверить с оригиналом
    if (!floor_type && !garland) {
        const float min_d = build_radius_new(type) + PLAYER_BUILD_RADIUS;
        for (int i = 1; i < PLAYER_SLOTS; i++) {
            if (!players[i].alive || &players[i] == player) continue;
            // Бежит (идёт шаг и цель не совпала с телом) — по цели шага, без запаса 20. Стоит, упёрся — по телу, + 20
            if (players[i].is_moving && !players[i].standing) {
                const float mdx = players[i].tx - x, mdy = players[i].ty - y;
                const float mr = build_radius_new(type) + MOVING_PLAYER_BUILD_RADIUS;
                if (mdx * mdx + mdy * mdy < mr * mr) return;
                continue;
            }
            const float dx = players[i].px - x, dy = players[i].py - y;
            if (dx * dx + dy * dy < min_d * min_d) return;
        }
    }
    // По сетке: центр клетки не ближе GRID_PLAYER_RADIUS к другому игроку (замер грядками, стеной, шипом, сундуком).
    // Строящий не в счёт: он в 120 от точки, центр клетки бывает и ближе 150. Костёр, семечко по сетке — TODO
    if (!floor_type && !garland && !on_plot && (mode == 1 || building_grid_only(type))) {
        for (int i = 1; i < PLAYER_SLOTS; i++) {
            if (!players[i].alive || &players[i] == player) continue;
            const float dx = players[i].px - x, dy = players[i].py - y;
            if (dx * dx + dy * dy < GRID_PLAYER_RADIUS * GRID_PLAYER_RADIUS) return;
        }
    }
    // На моба — как на игрока, и на спрятанного червя (владелец); мост, крыша, башня, гирлянда — можно
    if (!floor_type && !garland &&
        build_blocked_by_mob(type, x, y, !on_plot && (mode == 1 || building_grid_only(type)), now)) return;

    const int id = free_unit_id(static_cast<uint8_t>(player->id));
    if (id < 0) return;

    Building b;
    b.item = static_cast<int16_t>(item);
    b.pid = static_cast<uint8_t>(player->id);
    b.id = static_cast<uint16_t>(id);
    b.uid = b.pid * MAX_UNITS + b.id;
    b.type = static_cast<uint16_t>(type);
    b.x = x; b.y = y;
    // По сетке (mode = 1, постройка только по сетке, семечко на грядке) — угол 0, как превью клиента
    // (draw_ui_crafting: угол игрока только при grid === 0 && mode === 0). Свободно — угол игрока, кровать — с шагом 90°
    if (mode == 1 || building_grid_only(type) || on_plot) b.angle = 0;
    else if (type == ITEM_BED) b.angle = static_cast<uint8_t>(((static_cast<uint8_t>(angle) + 32) / 64 * 64) & 0xFF);
    else b.angle = static_cast<uint8_t>(angle);
    b.cx = cx; b.cy = cy;
    if (type == ITEM_FIRE) b.expire = now + FIRE_BURN_MS;
    if (type == ITEM_BIG_FIRE) b.expire = now + BIG_FIRE_BURN_MS;
    buildings[b.uid] = b;
    if (type == ITEM_BRIDGE) bridge_grid[cx][cy] = 1;

    StaticObject obj{};
    obj.x = x; obj.y = y;
    obj.col_radius = r.col;
    obj.hit_radius = r.hit;
    obj.type = static_cast<uint16_t>(type);
    obj.is_building = true;
    obj.owner_pid = b.pid;
    obj.health = get_building_max_hp(type);
    obj.max_health = obj.health;
    obj.uid = b.uid;
    refresh_building_life(buildings[b.uid], obj);   // полная жизнь: info = 100 (у двери 200 — закрыта)
    b.info = buildings[b.uid].info;
    if (seed) {
        const PlantStats s = get_plant_stats(type);
        Plant p;
        p.on_plot = on_plot;
        if (player->helmet == INV::PEASANT)             p.speed = PEASANT_PLANT_SPEED;
        else if (player->helmet == INV::WINTER_PEASANT) p.speed = WINTER_PEASANT_PLANT_SPEED;
        p.born_at = now + static_cast<uint64_t>(s.born / p.speed);
        p.die_at  = now + s.life;   // TODO: сверить с оригиналом — меняют ли PLOT и одежда время жизни
        plants[b.uid] = p;
        b.info = buildings[b.uid].info = plant_info(p);
    }
    map_grid[cx][cy].push_back(obj);

    player->inventory[item] -= 1;
    unequip_if_gone(player, item);
    player->next_build_time = now + BUILD_DELAY;

    // accept_build: клиент сам спишет предмет. Сразу; юнит постройки — на ближайшем общем тике (show_new_buildings)
    const uint8_t pkt[2] = {24, static_cast<uint8_t>(item)};
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), 2));
    building_show_later.insert(b.uid);
    pending_new_buildings.push_back({b.uid, g_tick + 1});
    if (type == ITEM_TOTEM) team_create(player, b.uid);   // info тотема = 1 (лидер)
    if (quest_spike_type(type)) quest_fail(player, Q_PEACE);   // «Мирный»: шипы ставить нельзя
    if (type == ITEM_EMERALD_MACHINE) emerald_machines[b.uid] = {player->id, emerald_rate / 3600.0, 0.0};
}

// Общий тик: поставленные с прошлого тика постройки — всем (см. PendingNewBuilding). Сломали до тика — не шлём
void show_new_buildings() {
    if (pending_new_buildings.empty()) return;
    std::vector<PendingNewBuilding> later;
    for (const PendingNewBuilding& n : pending_new_buildings) {
        if (n.due > g_tick) { later.push_back(n); continue; }
        building_show_later.erase(n.uid);
        auto it = buildings.find(n.uid);
        if (it != buildings.end()) broadcast_building(it->second, false);
    }
    pending_new_buildings.swap(later);
}

// Догоревшие костры
void expire_buildings(uint64_t now) {
    std::vector<uint32_t> gone;
    for (const auto& [uid, b] : buildings) if (b.expire && now >= b.expire) gone.push_back(uid);
    for (uint32_t uid : gone) remove_building(uid);
}

// Коллизия посадки, пока на ней плоды (замер). Ягоды и пшеница — без коллизии всегда.
// Помидор — буквально info & 1 (баг оригинала): 1 и 3 плода — есть; 0, 2 и росток 10 — нет; засохший — так же
float plant_fruit_collision(int type) {
    switch (type) {
        case ITEM_GARLIC_SEED:     return 23.0f;
        case ITEM_THORNBUSH_SEED:  return 40.0f;
        case ITEM_TOMATO_SEED:     return 40.0f;
        case ITEM_CARROT_SEED:     return 10.0f;
        case ITEM_WATERMELON_SEED: return 40.0f;
        case ITEM_ALOE_VERA_SEED:  return 23.0f;
        case ITEM_PUMPKIN_SEED:    return 40.0f;
        default:                   return 0.0f;   // ягоды, пшеница
    }
}

void refresh_plant_collision(const Building& b, const Plant& p) {
    const bool on = (b.type == ITEM_TOMATO_SEED) ? (b.info & 1) != 0 : (p.grown && p.fruits > 0);
    const float col = on ? plant_fruit_collision(b.type) : 0.0f;
    for (auto& o : map_grid[b.cx][b.cy]) {
        if (o.is_building && o.uid == b.uid) { o.col_radius = col; break; }
    }
}

// Растения: рост (10 → 0), новые плоды, засыхание, смерть. Новый info уходит тем, у кого юнит в камере.
// Засохшее и полное не плодоносит: отсчёт следующего плода стоит, после полива / сбора — полный grown (замер)
void update_plants(uint64_t now) {
    std::vector<uint32_t> dead;
    for (auto& [uid, p] : plants) {
        if (now >= p.die_at) { dead.push_back(uid); continue; }
        auto bit = buildings.find(uid);
        if (bit == buildings.end()) continue;
        const PlantStats s = get_plant_stats(bit->second.type);
        const uint64_t grown_ms = static_cast<uint64_t>(s.grown / p.speed);

        if (!p.grown) {
            if (now < p.born_at) continue;
            p.grown = true;
            p.next_fruit = p.born_at + grown_ms;
            p.dry_at = p.born_at + plant_water_ms(s, p);
        }
        if (p.dry || p.fruits >= s.max_fruits) p.next_fruit = now + grown_ms;
        else if (now >= p.next_fruit) { p.fruits++; p.next_fruit += grown_ms; }
        // Sea farm: не засыхают — поливать не нужно (владелец, 2026-11-25; todo: «семена не засыхают»); умирают, как в normal
        if (!p.dry && !seafarm_mode() && now >= p.dry_at) p.dry = true;

        const uint16_t info = plant_info(p);
        if (info != bit->second.info) {
            bit->second.info = info;
            refresh_plant_collision(bit->second, p);
            broadcast_building(bit->second, false);
        }
    }
    for (uint32_t uid : dead) remove_building(uid);   // forget_building уберёт и из plants
}

// Удар по растению: полной лейкой — полив, иначе сбор одного плода (можно и с засохшего).
// Плод — один на удар; предметов: вилы 2, золотые вилы 3, всё остальное 1 (замер). Одним [3].
// Лейка не тратится — всегда полная (замер)
// false — ничего не изменилось. inventory_full / harvested — для алертов удара
bool hit_plant(PlayerData* player, uint32_t uid, uint64_t now, bool& inventory_full, bool& harvested) {
    auto pit = plants.find(uid);
    auto bit = buildings.find(uid);
    if (pit == plants.end() || bit == buildings.end()) return false;
    Plant& p = pit->second;
    const PlantStats s = get_plant_stats(bit->second.type);

    if (player->equipped_tool == INV::WATERING_CAN_FULL) {
        if (!p.grown) return false;                 // до роста засохнуть нельзя, поливать нечего
        p.dry = false;
        p.dry_at = now + plant_water_ms(s, p);
    } else {
        if (p.fruits == 0) return false;
        const int n = (player->equipped_tool == INV::PITCHFORK2) ? 3 : (player->equipped_tool == INV::PITCHFORK) ? 2 : 1;
        if (!can_take_item(player, s.drop)) { inventory_full = true; return false; }
        give_item(player, s.drop, n);
        player->score += (player->equipped_tool == INV::PITCHFORK) ? SCORE_HARVEST_PITCHFORK : SCORE_HARVEST;
        p.fruits--;
        harvested = true;
    }
    const uint16_t info = plant_info(p);
    if (info == bit->second.info) return false;
    bit->second.info = info;
    refresh_plant_collision(bit->second, p);
    return true;
}

// ===== Экстракторы (камень, золото, алмаз, аметист, рейдит) =====
// info: & 0xFF — дерево внутри (до 255), >> 8 — добытое, ждёт, пока заберут (до 255).
// 2 дерева → 1 ресурс за 10 с (редактор; время — скрипт игрока: ceil(дерево / 2) × 10 с); последнее одно полено —
// тоже ресурс за 10 с (замер). Работает, пока дерево > 0 и добытое < 255 — так же клиент крутит бур.
// Угля нет (extractor_coal_boost не делаем). Класть и забирать может любой (замер).
constexpr uint64_t EXTRACTOR_WORK_MS = 10000;
constexpr int EXTRACTOR_WOOD_PER_ITEM = 2;

int extractor_mineral(int type) {
    switch (type) {
        case ITEM_EXTRACTOR_MACHINE_STONE:    return INV::STONE;
        case ITEM_EXTRACTOR_MACHINE_GOLD:     return INV::GOLD;
        case ITEM_EXTRACTOR_MACHINE_DIAMOND:  return INV::DIAMOND;
        case ITEM_EXTRACTOR_MACHINE_AMETHYST: return INV::AMETHYST;
        case ITEM_EXTRACTOR_MACHINE_REIDITE:  return INV::REIDITE;
        default:                              return -1;
    }
}

inline bool extractor_can_work(uint16_t info) { return (info & 0xFF) > 0 && (info >> 8) < 255; }

// Экстрактор pid/iid рядом с игроком: игрок на клетке экстрактора или на одной из 8 вокруг (замер)
Building* find_extractor(const PlayerData* player, int pid, int iid) {
    if (pid < 0 || pid >= PLAYER_SLOTS || iid <= 0 || iid >= static_cast<int>(MAX_UNITS)) return nullptr;
    auto it = buildings.find(static_cast<uint32_t>(pid) * MAX_UNITS + static_cast<uint32_t>(iid));
    if (it == buildings.end() || extractor_mineral(it->second.type) < 0) return nullptr;
    const int ptx = static_cast<int>(player->px / CHUNK_SIZE), pty = static_cast<int>(player->py / CHUNK_SIZE);
    const int dx = ptx - it->second.cx, dy = pty - it->second.cy;
    if (dx < -1 || dx > 1 || dy < -1 || dy > 1) return nullptr;
    return &it->second;
}

// После изменения содержимого: запустить отсчёт, если встал и может работать, или остановить
// После простоя первый ресурс через полные 10 с (замер)
void extractor_refresh(const Building& b, uint64_t now) {
    uint64_t& next = extractor_next[b.uid];
    if (!extractor_can_work(b.info)) next = 0;
    else if (next == 0) next = now + EXTRACTOR_WORK_MS;
}

// [38, n, pid, iid, type]: положить n дерева (клиент шлёт 1, с shift — 10, скрипты — до 255 за раз).
// Дерева меньше n — кладём сколько есть, внутри не больше 255 (замер). Клиент сам не списывает — шлём
// decrease_item [11, WOOD, n], следом юнит экстрактора с новым info (замер)
void extractor_give_wood(PlayerData* player, int n, int pid, int iid, uint64_t now) {
    Building* b = find_extractor(player, pid, iid);
    if (!b || n <= 0) return;
    const int wood = b->info & 0xFF;
    const int amount = std::min({n, static_cast<int>(player->inventory[INV::WOOD]), 255 - wood});
    if (amount <= 0) return;
    player->inventory[INV::WOOD] -= static_cast<uint32_t>(amount);
    unequip_if_gone(player, INV::WOOD);
    const uint8_t pkt[3] = {11, static_cast<uint8_t>(INV::WOOD), static_cast<uint8_t>(amount)};
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), sizeof(pkt)));
    b->info = static_cast<uint16_t>((b->info & 0xFF00) | (wood + amount));
    extractor_refresh(*b, now);
    broadcast_building(*b, false);
}

// [37, pid, iid, type]: забрать всё добытое одним [3]. Нет места — [10], остаётся внутри
void extractor_take(PlayerData* player, int pid, int iid, uint64_t now) {
    if (player->flying) return;   // в полёте брать нельзя (владелец)
    Building* b = find_extractor(player, pid, iid);
    if (!b) return;
    const int got = b->info >> 8;
    if (got == 0) return;
    const int item = extractor_mineral(b->type);
    if (!can_take_item(player, item)) { send_inv_full(player); return; }
    give_item(player, item, got);
    quest_fail_alone(player);   // из экстрактора (и своего) — провал квестов «одному»
    b->info &= 0xFF;
    extractor_refresh(*b, now);
    broadcast_building(*b, false);
}

// Раз в 100 мс: кому пора — +1 ресурс, −2 дерева (последнее одно — −1)
void update_extractors(uint64_t now) {
    for (auto& [uid, next] : extractor_next) {
        if (next == 0 || now < next) continue;
        auto it = buildings.find(uid);
        if (it == buildings.end()) { next = 0; continue; }
        Building& b = it->second;
        const int wood = b.info & 0xFF, got = b.info >> 8;
        const int burn = std::min(wood, EXTRACTOR_WOOD_PER_ITEM);
        b.info = static_cast<uint16_t>(((got + 1) << 8) | (wood - burn));
        next = extractor_can_work(b.info) ? next + EXTRACTOR_WORK_MS : 0;
        broadcast_building(b, false);
    }
}

// ===== Взаимодействие с постройками: сундук, мельница, хлебная печь, колодец =====
// Дотянуться: игрок на клетке постройки или одной из 8 вокруг (замер владельца скриптом, без проверки расстояния у клиента:
// экстрактор, печь, мельница, хлебная печь, сундук — у всех так; колодец и тотем не мерили — так же, TODO). Клиент сам
// показывает кнопки только ближе 100 (WORLD.DIST_*). Списание у клиента — decrease_item [11, id, n] (замер: экстрактор,
// сундук, печь «200 10»); у мельницы, хлебной печи, колодца, замка — так же, TODO
Building* find_building_near(const PlayerData* player, int pid, int iid, std::initializer_list<int> types) {
    if (pid < 0 || pid >= PLAYER_SLOTS || iid <= 0 || iid >= static_cast<int>(MAX_UNITS)) return nullptr;
    auto it = buildings.find(static_cast<uint32_t>(pid) * MAX_UNITS + static_cast<uint32_t>(iid));
    if (it == buildings.end()) return nullptr;
    bool match = false;
    for (int t : types) if (it->second.type == t) { match = true; break; }
    if (!match) return nullptr;
    const int ptx = static_cast<int>(player->px / CHUNK_SIZE), pty = static_cast<int>(player->py / CHUNK_SIZE);
    const int dx = ptx - it->second.cx, dy = pty - it->second.cy;
    if (dx < -1 || dx > 1 || dy < -1 || dy > 1) return nullptr;
    return &it->second;
}

// Свои или из одной команды (тотем)
inline bool allies(uint32_t a, uint32_t b) {
    if (a == b) return true;
    if (a == 0 || b == 0 || a >= PLAYER_SLOTS || b >= PLAYER_SLOTS) return false;
    return players[a].team >= 0 && players[a].team == players[b].team;
}

inline void send_decrease_item(PlayerData* player, int item, int n) {
    const uint8_t pkt[3] = {11, static_cast<uint8_t>(item), static_cast<uint8_t>(std::min(n, 255))};
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), sizeof(pkt)));
}

// Забрать у игрока до n штук предмета: сколько реально снято
int take_from_player(PlayerData* player, int item, int n) {
    const int amount = std::min(n, static_cast<int>(player->inventory[item]));
    if (amount <= 0) return 0;
    player->inventory[item] -= static_cast<uint32_t>(amount);
    unequip_if_gone(player, item);
    // decrease_item несёт n в одном байте: больше 255 — несколькими пакетами
    for (int left = amount; left > 0; left -= 255) send_decrease_item(player, item, std::min(left, 255));
    return amount;
}

// --- Сундук ---
// Клиент (world.js, draw.js): предмет — в action юнита, (id + 1) · 2 (пустой — 0); количество — info & 0x1FFF; замок —
// info & 0x2000. В сундуке один предмет. Положить [8, id, n, pid, iid]: больше, чем есть, — сколько есть; [11, id, n]
// (замер: 295 1, 295 10), следом юнит с новым info (замер: 1 → 2 → 12). Без предела 255 (сознательное отличие), но не
// больше 8000 (владелец). Забрать [9, pid, iid] — всё одним [3] (замер: [3, 199, 79]), нет места —
// [10]. Закрыть [16, iid] — только свой, тратит замок; открыть [15, pid, iid] — тратит отмычку. Закрытый — класть и брать
// только владелец и его команда (клиент так же прячет содержимое). TODO: сверить с оригиналом — что выпадает из сломанного
constexpr int CHEST_MAX = 8000;   // владелец: не больше 8000 одного предмета (клиент показал бы до 8191 — 13 бит)
constexpr uint16_t CHEST_LOCK = 0x2000;
inline int chest_item(const Building& b) { return b.action >= 2 ? b.action / 2 - 1 : -1; }
inline int chest_amount(const Building& b) { return b.info & 0x1FFF; }

void chest_put(PlayerData* player, int item, int n, int pid, int iid) {
    Building* b = find_building_near(player, pid, iid, {ITEM_CHEST});
    if (!b || n <= 0 || item < 0 || item >= INV_COUNT || item == INV::HAND || item == INV::BAG) return;
    if ((b->info & CHEST_LOCK) && !allies(player->id, b->pid)) return;
    const int inside = chest_item(*b);
    if (inside >= 0 && inside != item && chest_amount(*b) > 0) return;   // в сундуке другой предмет
    // Оружие в руке, пока идёт задержка (WEAPON_SWITCH_MS), в сундук не положить (владелец; выкинуть можно)
    if (item == player->equipped_tool && is_combat_weapon(static_cast<uint16_t>(item)) && get_time_ms() < player->weapon_until) return;
    if (mount_locked(player, item)) n = std::min(n, static_cast<int>(player->inventory[item]) - 1);   // последний маунт — нет
    if (n <= 0) return;
    const int got = take_from_player(player, item, std::min(n, CHEST_MAX - chest_amount(*b)));
    if (got <= 0) return;
    b->action = static_cast<uint16_t>((item + 1) * 2);
    b->info = static_cast<uint16_t>((b->info & CHEST_LOCK) | (chest_amount(*b) + got));
    broadcast_building(*b, false);
}

// В полёте (владелец): класть можно (сундук, экстрактор, печь, хлебная печь, колодец), брать, замки, вступать — нельзя
void chest_take(PlayerData* player, int pid, int iid) {
    if (player->flying) return;
    Building* b = find_building_near(player, pid, iid, {ITEM_CHEST});
    if (!b) return;
    if ((b->info & CHEST_LOCK) && !allies(player->id, b->pid)) return;
    const int item = chest_item(*b), amount = chest_amount(*b);
    if (item < 0 || amount <= 0) return;
    if (!can_take_item(player, item)) { send_inv_full(player); return; }
    const int got = std::min(amount, stack_room(player, item));
    if (got <= 0) return;
    give_item(player, item, got);
    quest_fail_alone(player);   // из сундука (и своего) — провал квестов «одному»
    const int left = amount - got;
    b->info = static_cast<uint16_t>((b->info & CHEST_LOCK) | left);
    if (left == 0) b->action = 0;
    broadcast_building(*b, false);
}

// [16, iid]: закрыть свой сундук замком
void chest_lock(PlayerData* player, int iid) {
    if (player->flying) return;
    Building* b = find_building_near(player, static_cast<int>(player->id), iid, {ITEM_CHEST});
    if (!b || (b->info & CHEST_LOCK) || player->inventory[INV::LOCK] == 0) return;
    take_from_player(player, INV::LOCK, 1);
    b->info |= CHEST_LOCK;
    broadcast_building(*b, false);
}

// [15, pid, iid]: вскрыть закрытый сундук отмычкой
void chest_unlock(PlayerData* player, int pid, int iid) {
    if (player->flying) return;
    Building* b = find_building_near(player, pid, iid, {ITEM_CHEST});
    if (!b || !(b->info & CHEST_LOCK) || player->inventory[INV::LOCKPICK] == 0) return;
    take_from_player(player, INV::LOCKPICK, 1);
    b->info &= static_cast<uint16_t>(~CHEST_LOCK);
    broadcast_building(*b, false);
}

// --- Мельница ---
// info: & 0xFF — пшеница, >> 8 — мука, каждое до 255 (скрипт владельца: 8 муки = 2048, +1 пшеница = 2049, смолола — 2304).
// 1 пшеница → 1 мука за 5 с; мука 255 — стоит, пока не заберут (владелец). Положить [22, n, pid, iid] (пшеница —
// WILD_WHEAT), забрать [23, pid, iid] — всю муку одним [3]. Класть и брать — любой: и враг, и тиммейт, и сам (владелец, 2026-11-21)
constexpr uint64_t WINDMILL_WORK_MS = 5000;
// --- Хлебная печь ---
// info: & 31 — дерево, >> 5 & 31 — мука, >> 10 & 31 — хлеб, каждое до 31 (скрипт владельца: 31 дерево и 3 хлеба = 3103,
// +2 муки = 3167). 1 дерево + 1 мука → 1 хлеб за 10 с; хлеб 31 или нет дерева / муки — стоит (владелец).
// Дерево [25, n, pid, iid], мука [24, n, pid, iid], забрать хлеб [26, pid, iid]
constexpr uint64_t BREAD_OVEN_WORK_MS = 10000;
// --- Печь (каменная, Furnace) ---
// Только дерево: info — сколько поленьев внутри; 1 полено горит 5 с. Пока есть дерево — греет (как костёр, без пламени:
// внутри коллизии урона нет) и считается огнём для крафта; пусто — нет (владелец). Положить [12, n, pid, iid]: клиент шлёт
// 1, с shift — 10, скрипты — сколько угодно. Владелец клал больше 65000 — у клиента после 65535 снова с 1 (u16 в info), а
// печь горит дальше: у оригинала сервер считает больше. У нас так же — счётчик fuel (до INV_STACK_MAX), клиенту в info —
// младшие 16 бит (на 65536 поленьях клиент покажет 0, а печь горит: action 2 — по fuel). Назад не забрать. Флаг огня [19] у клиента
// приходит, когда печь загорелась / погасла (замер: положил 1 — [19, 1], через 5 с [19, 0]; у нас — update_station_flags)
// Греет как костёр: холод биома у неё тоже не действует (владелец)
constexpr uint64_t FURNACE_BURN_MS = 5000;
inline void furnace_set(Building& b, uint32_t fuel) {
    b.fuel = fuel;
    b.info = static_cast<uint16_t>(fuel & 0xFFFF);   // клиент — u16: после 65535 снова с нуля, как у оригинала
}

bool machine_can_work(const Building& b) {
    if (b.type == ITEM_WINDMILL) return (b.info & 0xFF) > 0 && (b.info >> 8) < 255;
    if (b.type == ITEM_BREAD_OVEN) return (b.info & 31) > 0 && ((b.info >> 5) & 31) > 0 && ((b.info >> 10) & 31) < 31;
    if (b.type == ITEM_FURNACE) return b.fuel > 0;
    return false;
}
uint64_t machine_work_ms(const Building& b) {
    if (b.type == ITEM_WINDMILL) return WINDMILL_WORK_MS;
    if (b.type == ITEM_FURNACE)  return FURNACE_BURN_MS;
    return BREAD_OVEN_WORK_MS;
}

// После простоя первый продукт через полное время (как экстрактор; TODO: сверить с оригиналом)
void machine_refresh(const Building& b, uint64_t now) {
    uint64_t& next = machine_next[b.uid];
    if (!machine_can_work(b)) next = 0;
    else if (next == 0) next = now + machine_work_ms(b);
}

void windmill_give(PlayerData* player, int n, int pid, int iid, uint64_t now) {
    Building* b = find_building_near(player, pid, iid, {ITEM_WINDMILL});
    if (!b || n <= 0) return;
    const int wheat = b->info & 0xFF;
    const int got = take_from_player(player, INV::WILD_WHEAT, std::min(n, 255 - wheat));
    if (got <= 0) return;
    if (b->pid == player->id) quest_farm(player, 0, got);   // фермеры: пшеница в свою мельницу
    b->info = static_cast<uint16_t>((b->info & 0xFF00) | (wheat + got));
    machine_refresh(*b, now);
    broadcast_building(*b, false);
}

void windmill_take(PlayerData* player, int pid, int iid, uint64_t now) {
    if (player->flying) return;
    Building* b = find_building_near(player, pid, iid, {ITEM_WINDMILL});
    if (!b) return;
    const int flour = b->info >> 8;
    if (flour == 0) return;
    if (!can_take_item(player, INV::FLOUR)) { send_inv_full(player); return; }
    give_item(player, INV::FLOUR, flour);
    if (b->pid == player->id) quest_farm(player, 1, flour);   // фермеры: мука из своей мельницы
    b->info &= 0xFF;
    machine_refresh(*b, now);
    broadcast_building(*b, false);
}

// what: 0 — дерево, 1 — мука
void bread_oven_give(PlayerData* player, int what, int n, int pid, int iid, uint64_t now) {
    Building* b = find_building_near(player, pid, iid, {ITEM_BREAD_OVEN});
    if (!b || n <= 0) return;
    const int shift = what == 0 ? 0 : 5;
    const int have = (b->info >> shift) & 31;
    const int got = take_from_player(player, what == 0 ? INV::WOOD : INV::FLOUR, std::min(n, 31 - have));
    if (got <= 0) return;
    b->info = static_cast<uint16_t>((b->info & ~(31 << shift)) | ((have + got) << shift));
    machine_refresh(*b, now);
    broadcast_building(*b, false);
}

void bread_oven_take(PlayerData* player, int pid, int iid, uint64_t now) {
    if (player->flying) return;
    Building* b = find_building_near(player, pid, iid, {ITEM_BREAD_OVEN});
    if (!b) return;
    const int bread = (b->info >> 10) & 31;
    if (bread == 0) return;
    if (!can_take_item(player, INV::BREAD)) { send_inv_full(player); return; }
    give_item(player, INV::BREAD, bread);
    if (b->pid == player->id) quest_farm(player, 2, bread);   // фермеры: хлеб из своей печи
    b->info &= static_cast<uint16_t>(~(31 << 10));
    machine_refresh(*b, now);
    broadcast_building(*b, false);
}

// [12, n, pid, iid]: дерево в печь
void furnace_give(PlayerData* player, int n, int pid, int iid, uint64_t now) {
    Building* b = find_building_near(player, pid, iid, {ITEM_FURNACE});
    if (!b || n <= 0) return;
    const int got = take_from_player(player, INV::WOOD, std::min(n, INV_STACK_MAX - static_cast<int>(b->fuel)));
    if (got <= 0) return;
    furnace_set(*b, b->fuel + static_cast<uint32_t>(got));
    machine_refresh(*b, now);
    broadcast_building(*b, false);
}

// Раз в 100 мс: мельница −1 пшеница +1 мука, хлебная печь −1 дерево −1 мука +1 хлеб, печь −1 полено
void update_machines(uint64_t now) {
    for (auto& [uid, next] : machine_next) {
        if (next == 0 || now < next) continue;
        auto it = buildings.find(uid);
        if (it == buildings.end()) { next = 0; continue; }
        Building& b = it->second;
        if (!machine_can_work(b)) { next = 0; continue; }
        if (b.type == ITEM_WINDMILL) {
            b.info = static_cast<uint16_t>((((b.info >> 8) + 1) << 8) | ((b.info & 0xFF) - 1));
        } else if (b.type == ITEM_FURNACE) {
            furnace_set(b, b.fuel - 1);   // сгорело полено
        } else {
            const int wood = b.info & 31, flour = (b.info >> 5) & 31, bread = (b.info >> 10) & 31;
            b.info = static_cast<uint16_t>((wood - 1) | ((flour - 1) << 5) | ((bread + 1) << 10));
        }
        next = machine_can_work(b) ? next + machine_work_ms(b) : 0;
        broadcast_building(b, false);
    }
}

// --- Табличка ---
// [33, iid, символ]: своя табличка без символа (клиент даёт кнопку только тогда: draw_sign_button) — символ 0..3
// (CLIENT.SYMBOL_MAX = 4), в info — символ + 1 (клиент рисует SYMBOLS[info − 1], 0 — пусто). Поменять нельзя
constexpr int SIGN_SYMBOLS = 4;
void sign_set(PlayerData* player, int iid, int symbol) {
    Building* b = find_building_near(player, static_cast<int>(player->id), iid, {ITEM_SIGN});
    if (!b || b->info != 0 || symbol < 0 || symbol >= SIGN_SYMBOLS) return;
    b->info = static_cast<uint16_t>(symbol + 1);
    broadcast_building(*b, false);
}

// --- Колодец ---
// [30, pid, iid]: полное ведро пропадает, в колодце +12 наполнений (владелец; info — сколько осталось, скрипт владельца).
// Крафт у колодца (бутылка, e : 1) тратит одно наполнение; пустой колодец для крафта не считается.
// TODO: сверить с оригиналом — предел наполнений, тратит ли каждый крафт по одному, кто может наливать
constexpr int WELL_FILL = 12;
void well_give(PlayerData* player, int pid, int iid) {
    Building* b = find_building_near(player, pid, iid, {ITEM_WELL});
    if (!b || player->inventory[INV::BUCKET_FULL] == 0) return;
    take_from_player(player, INV::BUCKET_FULL, 1);
    b->info = static_cast<uint16_t>(std::min(65535, b->info + WELL_FILL));
    broadcast_building(*b, false);
}

// Крафт у колодца закончился: −1 наполнение у ближайшего непустого
void use_well_charge(const PlayerData* player) {
    Building* best = nullptr;
    float best_d = WELL_CRAFT_RADIUS * WELL_CRAFT_RADIUS;
    for (auto& [uid, b] : buildings) {
        if (b.type != ITEM_WELL || b.info == 0) continue;
        const float dx = b.x - player->px, dy = b.y - player->py;
        const float d = dx * dx + dy * dy;
        if (d <= best_d) { best_d = d; best = &b; }
    }
    if (!best) return;
    best->info--;
    broadcast_building(*best, false);
}

// ===== Команды (тотем) =====
// Тотем ставит лидер (клиент на accept_build тотема сам делает user.team = [id]). Вступить [18, pid, iid] — у тотема
// (клетка тотема или 8 вокруг — владелец; клиент показывает кнопку ближе 100), если не в команде, она открыта и в ней
// меньше 8 (лидер + 7 — владелец). Вступившему [31, лидер, …, он] (клиент кладёт в user.team, лидер первым), остальным
// [33, id]. Выйти [19] — не лидер; выгнать [20, iid тотема, id] — лидер; [32, id] — всем в команде и ему самому.
// Закрыть / открыть [35, iid тотема] — лидер (клиент сам переключает кнопку). info тотема — число игроков + 16, если закрыта
// (скрипт владельца; клиент: ≥ 8 — полная или закрытая). Тотем сломан или лидер умер (постройки умершего сносятся) — [34]
// всем, команды нет. Умер участник — [32, id] остальным. Тиммейты (владелец): шипы друг друга не колют (ни удар, ни
// касание), двери друг друга открывают — неважно, когда поставлены; закрытые сундуки друг друга видят и берут (клиент: in_team).
// Удар по тиммейту — 30 % урона (редактор, владелец). Вышел, выгнали, команда распалась — 30 с не вступить (владелец).
// Тотем: в команде не поставить; после выхода, кика, распада — 30 с ни поставить, ни вступить (владелец)
constexpr int TEAM_MAX = 8;
constexpr uint64_t TEAM_REJOIN_MS = 30000;   // владелец: после выхода 30 с (у клиента — user.totem.wait)
struct Team { uint32_t totem_uid = 0; std::vector<uint32_t> members; bool locked = false; };   // members[0] — лидер
std::unordered_map<uint32_t, Team> teams;   // лидер -> команда; у игрока PlayerData::team = лидер (-1 — нет)

void team_minimap_send(const Team& t);

void team_send(const Team& t, std::string_view data, uint32_t except = 0) {
    for (uint32_t m : t.members) if (m != except && players[m].alive) send_to(&players[m], data);
}

void team_refresh_totem(const Team& t) {
    auto it = buildings.find(t.totem_uid);
    if (it == buildings.end()) return;
    const uint16_t info = static_cast<uint16_t>(t.members.size() | (t.locked ? 16u : 0u));
    if (it->second.info == info) return;
    it->second.info = info;
    broadcast_building(it->second, false);
}

void team_create(PlayerData* leader, uint32_t totem_uid) {
    Team t;
    t.totem_uid = totem_uid;
    t.members.push_back(leader->id);
    teams[leader->id] = t;
    leader->team = static_cast<int>(leader->id);
    team_refresh_totem(teams[leader->id]);
}

void team_destroy(uint32_t leader) {
    auto it = teams.find(leader);
    if (it == teams.end()) return;
    const char pkt[1] = {34};
    team_send(it->second, std::string_view(pkt, 1));
    const uint64_t now = get_time_ms();
    for (uint32_t m : it->second.members) { players[m].team = -1; players[m].team_wait_until = now + TEAM_REJOIN_MS; }
    teams.erase(it);
}

// Убрать участника (не лидера): [32, id] всем в команде и ему (если tell_him)
void team_remove(Team& t, uint32_t id, bool tell_him) {
    auto pos = std::find(t.members.begin(), t.members.end(), id);
    if (pos == t.members.end() || pos == t.members.begin()) return;
    const char pkt[2] = {32, static_cast<char>(id)};
    team_send(t, std::string_view(pkt, 2), tell_him ? 0 : id);
    t.members.erase(pos);
    players[id].team = -1;
    players[id].team_wait_until = get_time_ms() + TEAM_REJOIN_MS;
    team_minimap_send(t);
    team_refresh_totem(t);
}

void team_join(PlayerData* p, int pid, int iid) {
    if (p->flying) return;   // вступить — только сев у тотема (владелец); лидер в полёте выгоняет и закрывает, выйти можно всегда
    if (p->team >= 0 || get_time_ms() < p->team_wait_until) return;
    Building* b = find_building_near(p, pid, iid, {ITEM_TOTEM});
    if (!b) return;
    auto it = teams.find(b->pid);
    if (it == teams.end() || it->second.totem_uid != b->uid) return;
    Team& t = it->second;
    if (t.locked || static_cast<int>(t.members.size()) >= TEAM_MAX) return;
    const char add[2] = {33, static_cast<char>(p->id)};
    team_send(t, std::string_view(add, 2));
    t.members.push_back(p->id);
    p->team = static_cast<int>(b->pid);
    std::string pkt(1, static_cast<char>(31));
    for (uint32_t m : t.members) pkt.push_back(static_cast<char>(m));
    send_to(p, pkt);
    team_minimap_send(t);
    team_refresh_totem(t);
}

void team_leave(PlayerData* p) {
    if (p->team < 0 || p->team == static_cast<int>(p->id)) return;   // лидер не выходит — только сносит тотем
    auto it = teams.find(static_cast<uint32_t>(p->team));
    if (it == teams.end()) { p->team = -1; return; }
    team_remove(it->second, p->id, true);
}

// Выгнать и закрыть — лидер у своего тотема: клетка тотема или 8 вокруг, как вступить (владелец). Выйти — откуда угодно
// (клиент показывает кнопку «выйти» везде)
bool at_own_totem(PlayerData* leader, int iid, const Team& t) {
    Building* b = find_building_near(leader, static_cast<int>(leader->id), iid, {ITEM_TOTEM});
    return b && b->uid == t.totem_uid;
}

void team_kick(PlayerData* leader, int iid, int id) {
    auto it = teams.find(leader->id);
    if (it == teams.end() || id <= 0 || id >= PLAYER_SLOTS || static_cast<uint32_t>(id) == leader->id) return;
    if (!at_own_totem(leader, iid, it->second)) return;
    team_remove(it->second, static_cast<uint32_t>(id), true);
}

void team_lock(PlayerData* leader, int iid) {
    auto it = teams.find(leader->id);
    if (it == teams.end() || !at_own_totem(leader, iid, it->second)) return;
    it->second.locked = !it->second.locked;
    team_refresh_totem(it->second);
}

// Тотем снесён — команды нет
void team_totem_removed(const Building& b) {
    if (b.type != ITEM_TOTEM) return;
    auto it = teams.find(b.pid);
    if (it != teams.end() && it->second.totem_uid == b.uid) team_destroy(b.pid);
}

// Умер: участник уходит из команды (у лидера команду сносит тотем вместе с остальными его постройками)
void team_on_death(PlayerData* p) {
    if (p->team < 0) return;
    if (p->team != static_cast<int>(p->id)) {
        auto it = teams.find(static_cast<uint32_t>(p->team));
        if (it != teams.end()) team_remove(it->second, p->id, false);
    }
    p->team = -1;
}

// Миникарта: позиции команды [26, x, y, x, y, …] по байту, байт = координата · 250 / размер мира (клиент: x = b · world.w / 250,
// красные точки). Одну точку ближе 250 к себе клиент выкидывает сам — себя шлём вместе со всеми. Раз в 10 с (владелец: в
// оригинале раз в 10–30 с, точно не помнит — делаем 10) и сразу при смене состава. Ушедшему ничего не шлём: у него
// старые точки так и висят, как в оригинале (владелец; клиент их сам не стирает)
constexpr uint64_t TEAM_MINIMAP_EVERY = 10000;

void team_minimap_send(const Team& t) {
    std::string pkt(1, static_cast<char>(26));
    for (uint32_t m : t.members) {
        const PlayerData& p = players[m];
        if (!p.alive) continue;
        const double wx = static_cast<double>(WORLD_CHUNKS_W) * CHUNK_SIZE, wy = static_cast<double>(WORLD_CHUNKS_H) * CHUNK_SIZE;
        pkt.push_back(static_cast<char>(std::clamp(static_cast<int>(p.px * 250.0 / wx), 0, 249)));
        pkt.push_back(static_cast<char>(std::clamp(static_cast<int>(p.py * 250.0 / wy), 0, 249)));
    }
    team_send(t, pkt);
}

void update_team_minimaps(uint64_t now) {
    static uint64_t next = 0;
    if (now < next) return;
    next = now + TEAM_MINIMAP_EVERY;
    for (const auto& [leader, t] : teams) if (t.members.size() > 1) team_minimap_send(t);
}

void credit_kill(PlayerData* victim);
void god_refill(PlayerData* player);
void send_gauges(PlayerData* player);
// ===== Призрак (владелец) =====
// Умер, а в инвентаре сердце зимнего дракона (пропадают все; лавовое не делает призраком и не пропадает) или надета синяя
// корона (остаётся) — призрак на 60 с: [28, 60] (клиент сам чистит свой список вещей), в руке предмет 2 (клиент:
// WORLD.GHOST — так рисуют призрака), маунт снят, шлем снят, полоски 100 % и урона нет, коллизии нет. Только ходит: не бьёт,
// не крафтит, не разбирает, не выкидывает, не берёт в руку, не трогает постройки и маркет, не берёт квесты (пакеты
// отбрасываются, ghost_packet_allowed). Мобы его видят только по «шуму» от удара до смерти (10 с, как шапка исследователя).
// Убийца получает 15 % и килл сразу (воскреснет или нет). Воскрешение [17, pid, iid] — у любого камня воскрешения ближе 100
// (камень остаётся): очки ÷ 2 (в оригинале ÷ 3 — владелец вернул старый баланс), полоски 100 %, в руке и на голове пусто, [29].
// Баг оригинала — ОСТАВЛЯЕМ: умер с оружием в руке — и призраком, и после воскрешения идёт как с оружием, пока не возьмёт
// что-то в руку (weapon_slow_bug). Не успел за 60 с — окончательная смерть (ящик, постройки, банк, выход из команды).
// Команда: призрак остаётся в ней (и лидер — лидером).
constexpr uint64_t GHOST_MS = 60000;
constexpr float RESURRECT_REACH = 100.0f;   // владелец: как кнопка у клиента (WORLD.DIST_RESURRECTION)
constexpr uint16_t GHOST_HAND = 2;          // клиент: WORLD.GHOST

// Что пропадает, когда становишься призраком (владелец; кирки, обычные вилы, молоты, кроме супер-молота, — остаются)
bool ghost_lost_item(int item) {
    switch (item) {
        case INV::SWORD_WOOD: case INV::SWORD: case INV::SWORD_GOLD: case INV::SWORD_DIAMOND: case INV::SWORD_AMETHYST:
        case INV::REIDITE_SWORD: case INV::DRAGON_SWORD: case INV::LAVA_SWORD: case INV::EMERALD_SWORD: case INV::PIRATE_SWORD:
        case INV::AQUAMARINE_SWORD: case INV::AQUAMARINE_SPEAR:
        case INV::WOOD_SPEAR: case INV::SPEAR: case INV::GOLD_SPEAR: case INV::DIAMOND_SPEAR: case INV::AMETHYST_SPEAR:
        case INV::REIDITE_SPEAR: case INV::DRAGON_SPEAR: case INV::LAVA_SPEAR: case INV::EMERALD_SPEAR: case INV::CRAB_SPEAR:
        case INV::WOOD_BOW: case INV::STONE_BOW: case INV::GOLD_BOW: case INV::DIAMOND_BOW: case INV::AMETHYST_BOW:
        case INV::REIDITE_BOW: case INV::DRAGON_BOW:
        case INV::WOOD_AXE: case INV::STONE_AXE: case INV::GOLD_AXE: case INV::DIAMOND_AXE:
        case INV::AMETHYST_AXE: case INV::REIDITE_AXE:
        case INV::WOOD_SHIELD: case INV::STONE_SHIELD: case INV::GOLD_SHIELD: case INV::DIAMOND_SHIELD:
        case INV::AMETHYST_SHIELD: case INV::REIDITE_SHIELD: case INV::EMERALD_SHIELD:
        case INV::PITCHFORK2: case INV::SUPER_DIVING_SUIT: case INV::SUPER_HAMMER: case INV::SPANNER: case INV::MACHETE:
        case INV::DRAGON_HEART:
        case INV::GOLDEN_HEN:   // маунт несушки — как пиратская сабля (владелец, 2026-11-28); клиент чистит такой же список
            return true;
        default:
            return false;
    }
}

inline bool can_become_ghost(const PlayerData* p) {
    return p->inventory[INV::DRAGON_HEART] > 0 || p->helmet == INV::CROWN_BLUE;
}

void become_ghost(PlayerData* p, uint64_t now) {
    credit_kill(p);   // убийце — сразу, воскреснет призрак или нет
    p->killer_pid = 0;
    // Крафт и разбор идут дальше (владелец, 2026-11-21: в оригинале призрак их отменяет — у нас нет). Отменить — только ПКМ
    // ([31], призраку тоже можно) или окончательная смерть
    p->weapon_slow_bug = is_combat_weapon(p->equipped_tool);
    for (int it = 0; it < INV_COUNT; it++) if (ghost_lost_item(it)) p->inventory[it] = 0;
    p->equipped_tool = INV::HAND;
    p->helmet = -1;
    p->vehicle = VEHICLE_NONE;
    p->flying = 0;
    p->speed = p->human_base_speed;
    p->is_attacking = false;
    p->ghost = 1;
    p->ghost_until = now + GHOST_MS;
    god_refill(p);
    const uint8_t pkt[2] = {28, static_cast<uint8_t>(GHOST_MS / 1000)};   // ghost: клиент сам убирает свой список вещей
    send_to(p, std::string_view(reinterpret_cast<const char*>(pkt), 2));
    send_gauges(p);
    p->unit_dirty = true;
}

// [17, pid, iid]: у любого камня воскрешения ближе 100 (свой или чужой; камень остаётся)
void resurrect(PlayerData* p, int pid, int iid) {
    if (!p->ghost || pid < 0 || pid >= PLAYER_SLOTS || iid <= 0 || iid >= static_cast<int>(MAX_UNITS)) return;
    auto it = buildings.find(static_cast<uint32_t>(pid) * MAX_UNITS + static_cast<uint32_t>(iid));
    if (it == buildings.end() || it->second.type != ITEM_RESURRECTION) return;
    const float dx = it->second.x - static_cast<float>(p->px), dy = it->second.y - static_cast<float>(p->py);
    if (dx * dx + dy * dy > RESURRECT_REACH * RESURRECT_REACH) return;
    p->ghost = 0;
    p->score /= 2;   // владелец: ÷ 2 (в оригинале ÷ 3)
    god_refill(p);
    p->equipped_tool = INV::HAND;
    p->helmet = -1;
    p->vehicle = VEHICLE_NONE;
    const uint8_t pkt = 29;   // reborn
    send_to(p, std::string_view(reinterpret_cast<const char*>(&pkt), 1));
    send_gauges(p);
    p->unit_dirty = true;
}

// Какие пакеты призраку можно: камера, угол, фокус, пинг, отпустить атаку, воскрешение, чат
// Команда: призрак может выйти (не лидер), выгнать и закрыть / открыть свою (у тотема); вступить — нет (владелец)
inline bool ghost_packet_allowed(int p_id) {
    return p_id == 0 || p_id == 1 || p_id == 3 || p_id == 11 || p_id == 13 || p_id == 14 || p_id == 17 || p_id == 36
        || p_id == 19 || p_id == 20 || p_id == 35
        || p_id == 31    // отменить крафт, начатый до смерти (крафт у призрака идёт дальше — владелец)
        || p_id == 40;   // галочки автоматики: клиент шлёт их на handshake и при каждом переключении — иначе у перезашедшего
                         // призраком сервер держал бы старые, а клиент показывал новые (владелец, 2026-11-24). У призрака
                         // автоеда и авто-крафт всё равно не работают — только запоминаются
}

// ===== Изумрудная машина (владелец) =====
// Одна на игрока. Очки владельцу каждую секунду, пока стоит (и пока он призрак): лето 30 000 / ч, зима 60 000, лава 90 000,
// пустыня 120 000 (старый баланс; в редакторе 750 / 1000 / 1250 / 1500 в минуту). Биом — где стоял игрок, когда ставил
// (саму машину можно и на мост, и на воду); остров и пляж — как лето (владелец); в океане (вне биомов) поставить нельзя. Сломали: владелец становится призраком
// (сердце / корона) или умирает, убийство засчитывается сломавшему (и тиммейту); свою сломал — очков никому; владелец уже призрак —
// гуляет дальше, сломавшему — убийство. Умер окончательно — машина пропадает вместе с постройками.
// Очков в час по биому, где стоит игрок; 0 — океан, ставить нельзя
// Лето в Forest — 100 000 / ч (владелец, 2026-11-22: режим восстановлен по памяти, сверять не с чем)
constexpr uint32_t EMERALD_RATE_SUMMER = 30000;
constexpr uint32_t EMERALD_RATE_SUMMER_FOREST = 100000;
// Sea farm — 100 000 / ч (владелец, 2026-11-25: «просто 100 000 с машинки, бонусы убери»). У оригинала сейчас 40 000 / ч и
// ×2.5 очков за крафт и сундуки владельцу машины (текст машины в handshake sea farm) — не делаем. Биомов там нет — машина
// только на острове (в океане нельзя, как везде)
constexpr uint32_t EMERALD_RATE_SEAFARM = 100000;
uint32_t emerald_machine_rate(const PlayerData* p) {
    if (p->in_lava)   return 90000;
    if (p->in_desert) return 120000;
    if (p->in_winter) return 60000;
    const uint32_t summer = forest_mode() ? EMERALD_RATE_SUMMER_FOREST
                          : seafarm_mode() ? EMERALD_RATE_SEAFARM : EMERALD_RATE_SUMMER;
    const float x = static_cast<float>(p->px), y = static_cast<float>(p->py);
    for (const auto& b : biomes)
        if (b.type == 4 && (is_in_biome(x, y, b) || is_in_sand(x, y, b))) return summer;   // лес и его пляж
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    if (cx >= 0 && cx < WORLD_CHUNKS_W && cy >= 0 && cy < WORLD_CHUNKS_H && sand_grid[cx][cy]) return summer;   // остров
    return 0;
}

void update_emerald_machines(uint64_t now) {
    static uint64_t next = 0;
    if (now < next) return;
    next = now + 1000;
    for (auto& [uid, m] : emerald_machines) {
        PlayerData* o = &players[m.owner];
        if (!o->alive) continue;
        m.frac += m.per_sec;
        const uint32_t add = static_cast<uint32_t>(m.frac);
        o->score += add;
        m.frac -= add;
    }
}

// Машину сломали (игрок — breaker, моб — 0). Смерть владельца — отложенно (pending_death): ломают посреди обхода клеток
void emerald_machine_broken(uint32_t owner, uint32_t breaker, uint64_t now) {
    if (owner == 0 || owner >= PLAYER_SLOTS) return;
    PlayerData* o = &players[owner];
    if (!o->alive) return;
    // засчитывается любому, кто сломал, и тиммейту тоже; владелец сам себе — нет (владелец, замер в оригинале)
    const bool credit = breaker != 0 && breaker != owner && breaker < PLAYER_SLOTS;
    if (o->ghost) {
        if (credit) { o->killer_pid = breaker; o->killer_at = now; credit_kill(o); o->killer_pid = 0; }
        return;
    }
    o->killer_pid = credit ? breaker : 0;
    o->killer_at = now;
    o->pending_death = true;
}

// handshake [8] — user.team клиента: состав команды (лидер первым) или []
std::string team_json(const PlayerData* p) {
    json arr = json::array();
    if (p->team >= 0) {
        auto it = teams.find(static_cast<uint32_t>(p->team));
        if (it != teams.end()) for (uint32_t m : it->second.members) arr.push_back(m);
    }
    return arr.dump();
}

bool is_door(int type) {
    switch (type) {
        case ITEM_WOOD_DOOR: case ITEM_STONE_DOOR: case ITEM_GOLD_DOOR:
        case ITEM_DIAMOND_DOOR: case ITEM_AMETHYST_DOOR: case ITEM_REIDITE_DOOR:
        case ITEM_WOOD_DOOR_SPIKE: case ITEM_STONE_DOOR_SPIKE: case ITEM_GOLD_DOOR_SPIKE:
        case ITEM_DIAMOND_DOOR_SPIKE: case ITEM_AMETHYST_DOOR_SPIKE: case ITEM_REIDITE_DOOR_SPIKE:
            return true;
        default:
            return false;
    }
}

// Удар по двери: открыть или закрыть. Открытая дверь без коллизии, клиент рисует её открытой по info & 1.
// Закрыть нельзя, пока в проёме стоит игрок. Замер владельца: обычную дверь можно закрыть, если игрок залез в её
// коллизию не больше чем на DOOR_CLOSE_OVERLAP (коллизия − 7 + игрок); шипованную — только если не пересекаются вовсе.
// Проверка — дважды: в момент удара (door_can_toggle) и на следующем тике, когда дверь переключается (apply_pending_doors).
// Владелец: в оригинале нельзя ни закрыть дверь за собой (ударил, стоя в проёме, и вышел — только проверка на тике это
// пускала), ни забагаться вплотную (ударил снаружи и шагнул в проём — только проверка в момент удара это пускала;
// debug/door_1795140591971.txt vs …140680924.txt). TODO: сверить с оригиналом по телу — door_logger пишет цель и тело
// Было 5 (деревянная: 65 от центра). Владелец, 2026-11-21: идёшь в проём — у нас закрывается на ~2 px дальше, чем в оригинале
// (наш door_1795215258858 против оригинала …212848425, …885743, …989286), — сделали 7 (63). Стоя оригинал: 60 — нельзя,
// 65 — можно (door_1795141232437, …141303877), 63 этому не противоречит. TODO: сверить с оригиналом стоя на 61–64
constexpr float DOOR_CLOSE_OVERLAP = 7.0f;

bool door_can_toggle(const StaticObject& obj) {
    auto it = buildings.find(obj.uid);
    if (it == buildings.end()) return false;
    const Building& b = it->second;
    if (!(b.info & 1)) return true;   // закрыта — открыть можно всегда
    const float col = get_unit_radii(b.type).col;
    const bool spiked = b.type == ITEM_WOOD_DOOR_SPIKE || b.type == ITEM_STONE_DOOR_SPIKE
                     || b.type == ITEM_GOLD_DOOR_SPIKE || b.type == ITEM_DIAMOND_DOOR_SPIKE
                     || b.type == ITEM_AMETHYST_DOOR_SPIKE || b.type == ITEM_REIDITE_DOOR_SPIKE;
    const float min_d = col + PLAYER_RADIUS - (spiked ? 0.0f : DOOR_CLOSE_OVERLAP);
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        if (!players[i].alive) continue;
        const float dx = players[i].px - b.x, dy = players[i].py - b.y;
        if (dx * dx + dy * dy < min_d * min_d) return false;
    }
    return true;
}

// Поставить двери решённое в момент удара состояние (close — закрыть). false — уже такая
bool set_door(StaticObject& obj, bool close) {
    auto it = buildings.find(obj.uid);
    if (it == buildings.end()) return false;
    Building& b = it->second;
    const bool open = (b.info & 1) != 0;
    if (close == !open) return false;
    if (close) {
        b.info &= ~1;
        obj.col_radius = get_unit_radii(b.type).col;
    } else {
        b.info |= 1;
        obj.col_radius = 0.0f;
    }
    return true;
}

// Дверь. Клиенту — тиком после твоего ATTACK (оригинал, debug/door_1795120376726.txt, 29 ударов из 29: юнит двери следующим
// пакетом юнитов после пакета с ATTACK, через 48–75 мс), то есть через два тика после удара (HIT_EFFECT_TICKS). А на сервере
// второй раз проверяет и переключает (коллизию) — на тике ПОСЛЕ УДАРА (HIT_SHOW_TICKS, тем же тиком, что уходит ATTACK); юнит —
// ещё тиком позже (pending_door_shows). Так устроен весь оригинал: юниты уходят в начале тика с тем, что посчитано на прошлом.
// Владелец, 2026-11-21 (оригинал debug/door_1795212848425, …885743, …989286 против нашего …213136009): в оригинале, чтобы
// забагаться, жмёшь атаку и сразу идёшь в дверь; ударил, а пошёл тиком позже — дверь уже закрылась, не войти. С проверкой на
// тике показа (через два тика после удара) у нас было наоборот: ударить, выждать тик и идти. По телу в момент ATTACK разницы
// не видно: у нас начало шага уходит клиенту на тик раньше ATTACK, у оригинала — тем же пакетом, сдвиги гасят друг друга
struct PendingDoor { uint32_t uid; uint64_t due; bool close; };   // due — номер общего тика (g_tick)
std::vector<PendingDoor> pending_doors;
struct PendingDoorShow { uint32_t uid; uint64_t due; };          // переключили — показать клиентам на этом тике
std::vector<PendingDoorShow> pending_door_shows;

void apply_pending_doors(uint64_t now) {
    if (!pending_door_shows.empty()) {   // переключённые на прошлом тике — клиентам
        std::vector<PendingDoorShow> later_show;
        for (const PendingDoorShow& s : pending_door_shows) {
            if (s.due > g_tick) { later_show.push_back(s); continue; }
            auto bit = buildings.find(s.uid);
            if (bit != buildings.end()) broadcast_building(bit->second, false);
        }
        pending_door_shows.swap(later_show);
    }
    if (pending_doors.empty()) return;
    std::vector<PendingDoor> later;
    for (const PendingDoor& d : pending_doors) {
        if (d.due > g_tick) { later.push_back(d); continue; }   // тик не настал
        auto bit = buildings.find(d.uid);
        if (bit == buildings.end()) continue;   // дверь уже сломали
        Building& b = bit->second;
        for (StaticObject& obj : map_grid[b.cx][b.cy]) {
            if (!obj.is_building || obj.uid != d.uid) continue;
            if (d.close && !door_can_toggle(obj)) break;   // на тике в проёме кто-то есть — не закрывается
            if (set_door(obj, d.close)) pending_door_shows.push_back({d.uid, g_tick + 1});   // коллизия — сейчас, вид — тиком позже
            break;
        }
    }
    pending_doors.swap(later);
}

// У каких построек клиент рисует полоску жизни из info (draw_life / draw_life_small)
bool building_shows_life(int type) {
    switch (type) {
        case ITEM_WALL: case ITEM_STONE_WALL: case ITEM_GOLD_WALL: case ITEM_DIAMOND_WALL:
        case ITEM_AMETHYST_WALL: case ITEM_REIDITE_WALL:
        case ITEM_SPIKE: case ITEM_STONE_SPIKE: case ITEM_GOLD_SPIKE: case ITEM_DIAMOND_SPIKE:
        case ITEM_AMETHYST_SPIKE: case ITEM_REIDITE_SPIKE:
        case ITEM_ROOF: case ITEM_BRIDGE:
        case ITEM_FIRE: case ITEM_BIG_FIRE: case ITEM_BED:
        case ITEM_EMERALD_MACHINE:   // клиент: draw_life (emerald_machine.info), иначе 0 — «на один удар»
            return true;
        // верстак, грядка, башня, колодец, тотем — draw_simple_item, жизнь не рисуется
        default:
            return is_door(type);
    }
}

// Жизнь в info: проценты 0..100. У дверей — (проценты << 1) | открыта, клиент делает info >> 1.
// Возвращает true, если info поменялся.
bool refresh_building_life(Building& b, const StaticObject& obj) {
    if (!building_shows_life(b.type)) return false;
    // Вниз, как оригинал (reidite_wall_lava_drag_break.txt: 4000 HP, по 166 за удар — 95, …, 70, …, 46, …, 0;
    // с округлением было бы 96 и 71)
    int pct = (obj.max_health > 0) ? (obj.health * 100) / obj.max_health : 100;
    pct = std::clamp(pct, 0, 100);
    const uint16_t info = is_door(b.type) ? static_cast<uint16_t>((pct << 1) | (b.info & 1)) : static_cast<uint16_t>(pct);
    if (info == b.info) return false;
    b.info = info;
    return true;
}

// ==============================================================================
// КОПАНИЕ ЛОПАТОЙ
// Порядок поверхности: лава -> земля, зима -> лёд, песок -> песок, иначе земля.
// ==============================================================================
constexpr float DIG_LUCK_CROWN = 8.0f;   // оранжевая корона: шансы x8 (редактор: 1..20)

struct DigDrop { uint16_t item; float chance; bool in_sand; };   // chance в %, один бросок на удар
constexpr DigDrop DIG_DROPS[] = {
    {INV::DIAMOND, 0.1667f, false},   // в песке алмазов нет
    {INV::GOLD,    1.3718f, true},
    {INV::STONE,   3.4615f, true},
};                                    // итого 5% (в песке 4.83%)

enum DigSurface { DIG_NONE, DIG_GROUND, DIG_ICE, DIG_SAND };

// // Не море: клетка внутри прямоугольника биома. Как в generate_world клиента — x2 и y2 включительно
// // (for x = x1/100; x <= x2/100), поэтому клетка справа и клетка снизу от биома тоже не море.
// inline bool in_biome_tiles(float x, float y, const BiomeRect& b) {
//     const int tx = static_cast<int>(x / 100.0f), ty = static_cast<int>(y / 100.0f);
//     return tx >= static_cast<int>(b.x1 / 100.0f) && tx <= static_cast<int>(b.x2 / 100.0f)
//         && ty >= static_cast<int>(b.y1 / 100.0f) && ty <= static_cast<int>(b.y2 / 100.0f);
// }

// Что под точкой. Тело игрока, не точка удара.
DigSurface dig_surface_at(float x, float y) {
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return DIG_NONE;

    bool land = false, lava = false, winter = false, desert = false, beach = false;
    for (const auto& b : biomes) {
        if (is_in_biome(x, y, b)) {
            land = true;
            if (b.type == 3)                     lava = true;
            else if (b.type == 1 || b.type == 5) winter = true;   // пещера дракона = зима: лёд
            else if (b.type == 2)                desert = true;
        } else if (in_biome_tiles(x, y, b)) {
            // Берег: вода заходит на биом (30 / 200 / 300) + клетка справа/снизу — не биом, не море: земля
            land = true;
        }
        if (b.type == 4 && is_in_sand(x, y, b)) { land = true; beach = true; }   // пляж летнего биома
    }
    if (sand_grid[cx][cy]) { land = true; beach = true; }   // острова
    if (!land) return DIG_NONE;                             // океан

    // Сначала биом, потом вода: озеро/река не копается только там, где биом сам ничего не дал (лето)
    if (lava)            return DIG_GROUND;
    if (winter)          return DIG_ICE;
    if (desert || beach) return DIG_SAND;    // пустыня, пляж, остров — и на их реках/озёрах тоже
    if (water_grid[cx][cy] > 0) return DIG_NONE;   // озеро / река в лете
    return DIG_GROUND;
}
// true = что-то выкопали. Земля/лёд/песок = сила лопаты, плюс иногда 1 минерал.
bool try_dig(PlayerData* player, const ItemStats& weapon, bool& inventory_full) {
    const DigSurface surface = dig_surface_at(player->px, player->py);
    if (surface == DIG_NONE) return false;

    const int item = (surface == DIG_ICE) ? INV::ICE : (surface == DIG_SAND) ? INV::SAND : INV::GROUND;
    if (!can_take_item(player, item)) { inventory_full = true; return false; }
    give_item(player, item, weapon.tool_tier);

    static std::mt19937 rng(std::random_device{}());
    std::uniform_real_distribution<float> roll(0.0f, 100.0f);
    const float luck = (player->helmet == INV::CROWN_ORANGE) ? DIG_LUCK_CROWN : 1.0f;
    const float r = roll(rng);
    float acc = 0.0f;
    for (const auto& d : DIG_DROPS) {
        if (surface == DIG_SAND && !d.in_sand) continue;
        acc += d.chance * luck;
        if (r < acc) {
            // if (can_take_item(player, d.item)) give_item(player, d.item, 1);   // не влез — молча пропадает
            // Повезло — минерала столько же, сколько лопата копает: лопата на 4 = 4 песка + 4 алмаза
            if (can_take_item(player, d.item)) {
                give_item(player, d.item, weapon.tool_tier);
                player->score += gather_score(d.item) * static_cast<uint32_t>(weapon.tool_tier);
            }
            else inventory_full = true;   // земля влезла, минерал нет — алерт "инвентарь полон"
            break;
        }
    }
    return true;
}

// ==============================================================================
// УРОН, ЗАЩИТА, HP
// ==============================================================================
void send_gauges(PlayerData* player);   // определена ниже

// Урон оружия по игрокам и мобам с бонусом сета: драконий/лавовый шлем + оружие той же серии.
// Меч +3, копьё +2 (драконий меч 33 -> 36, копьё 24 -> 26; лавовый меч 35 -> 38, копьё 26 -> 28)
// Сеты (редактор оригинала, раздел Gear sets): шлем + то, что в руке (+ маунт) — прибавка к урону по игрокам и мобам;
// по постройкам — её треть. Драконий / лавовый шлем + своё копьё +2, свой меч +3; шлем краба + копьё краба верхом на
// королевском крабе +10. Защиты и скорости сеты оригинала не дают (0). Стрелы и заклинания — когда будет лук
int gear_set_damage(const PlayerData* p) {
    const int t = p->equipped_tool;
    if (p->helmet == INV::DRAGON_HELMET) {
        if (t == INV::DRAGON_SWORD) return 3;
        if (t == INV::DRAGON_SPEAR) return 2;
    } else if (p->helmet == INV::LAVA_HELMET) {
        if (t == INV::LAVA_SWORD) return 3;
        if (t == INV::LAVA_SPEAR) return 2;
    } else if (p->helmet == INV::CROWN_CRAB) {
        if (t == INV::CRAB_SPEAR && p->vehicle == INV::CRAB_BOSS) return 10;
    }
    return 0;
}

int weapon_damage(const PlayerData* p) {
    return get_item_stats(p->equipped_tool).damage_entity + gear_set_damage(p);
}

// Топоры по мобам — вдвое больше, чем по игрокам (редактор: *_axe_damage_pve 28 / 42 / 48 / 54 / 60 / 66). -1 — не топор
constexpr int axe_damage_pve(int tool) {
    switch (tool) {
        case INV::WOOD_AXE:     return 28;
        case INV::STONE_AXE:    return 42;
        case INV::GOLD_AXE:     return 48;
        case INV::DIAMOND_AXE:  return 54;
        case INV::AMETHYST_AXE: return 60;
        case INV::REIDITE_AXE:  return 66;
        default:                return -1;
    }
}

// Урон по мобам: у топоров свой (axe_damage_pve), у остального — тот же, что по игрокам. Сет — сверху
int weapon_damage_pve(const PlayerData* p) {
    const int axe = axe_damage_pve(p->equipped_tool);
    return (axe >= 0 ? axe : get_item_stats(p->equipped_tool).damage_entity) + gear_set_damage(p);
}

struct HelmetDefense { int players; int mobs; };

constexpr HelmetDefense get_helmet_defense(int helmet) {
    switch (helmet) {
        case INV::WOOD_HELMET:         return {1, 4};
        case INV::STONE_HELMET:        return {2, 8};
        case INV::GOLD_HELMET:         return {4, 13};
        case INV::DIAMOND_HELMET:      return {5, 19};
        case INV::AMETHYST_HELMET:     return {6, 23};
        case INV::REIDITE_HELMET:      return {7, 25};
        case INV::EMERALD_HELMET:      return {8, 27};    // владелец (в редакторе 7 / 30)
        case INV::AQUAMARINE_HELMET:   return {8, 27};    // handshake sea farm оригинала: «Player defence: 8, Animals defence: 27»
        case INV::DRAGON_HELMET:       return {9, 28};    // замер (в редакторе 8 / 27)
        case INV::LAVA_HELMET:         return {10, 30};   // замер (в редакторе 9 / 30)
        case INV::CROWN_CRAB:          return {5, 19};
        case INV::CROWN_GREEN:         return {4, 16};
        case INV::CROWN_BLUE:          return {2, 16};
        case INV::CROWN_ORANGE:        return {4, 16};
        case INV::DIVING_MASK:         return {2, 8};
        case INV::SUPER_DIVING_SUIT:   return {4, 16};
        case INV::DIAMOND_PROTECTION:  return {2, 8};
        case INV::AMETHYST_PROTECTION: return {4, 13};   // в LANG клиента написано 5
        case INV::REIDITE_PROTECTION:  return {6, 19};
        default:                       return {0, 0};    // шапки на тепло не защищают
    }
}

// Щит в руке (редактор, Armor & hats → SHIELDS): защита от игроков / от мобов; от стрел (13…33) — когда будет лук.
// Шипы, колючка, кактус, костёр, лава щитом не режутся — как и шлемом (владелец): сюда они не идут
constexpr HelmetDefense get_shield_defense(int tool) {
    switch (tool) {
        case INV::WOOD_SHIELD:     return {1, 2};
        case INV::STONE_SHIELD:    return {2, 4};
        case INV::GOLD_SHIELD:     return {3, 8};
        case INV::DIAMOND_SHIELD:  return {4, 12};
        case INV::AMETHYST_SHIELD: return {5, 16};
        case INV::REIDITE_SHIELD:  return {6, 18};
        // Изумрудный (только sea farm): от игроков 7 — текст sea farm в handshake оригинала («Defence: 7»); от мобов — в тексте
        // нет, в редакторе 12 (заглушка, как у медного и прочих) — 20, на ступень выше рейдитового (владелец, 2026-11-25: «чуть
        // лучше рейдитового» — так)
        case INV::EMERALD_SHIELD:  return {7, 20};
        default:                   return {0, 0};
    }
}

// Пробитие (penetration): сколько защиты щита от игроков оружие не замечает (щит 5, пробитие 2 — щит режет 3; пробитие 5 —
// весь урон). Только щит: на шлем пробитие не действует (владелец). Редактор: рука, мачете, мечи, копья, молоты — 0; топоры 1…6
// (деревянный … рейдитовый)
constexpr int weapon_penetration(int tool) {
    switch (tool) {
        case INV::WOOD_AXE:     return 1;
        case INV::STONE_AXE:    return 2;
        case INV::GOLD_AXE:     return 3;
        case INV::DIAMOND_AXE:  return 4;
        case INV::AMETHYST_AXE: return 5;
        case INV::REIDITE_AXE:  return 6;
        default:                return 0;
    }
}

// Сколько дойдёт до игрока после шлема и щита. from_player: бил игрок (penetration — пробитие его оружия), иначе моб
int damage_after_helmet(const PlayerData* target, int damage, bool from_player, int penetration = 0) {
    const HelmetDefense d = get_helmet_defense(target->helmet);
    const HelmetDefense s = get_shield_defense(target->equipped_tool);
    const int shield = from_player ? std::max(0, s.players - penetration) : s.mobs;
    return std::max(0, damage - (from_player ? d.players : d.mobs) - shield);
}

// ==============================================================================
// МОБЫ (значения из редактора оригинала)
// ==============================================================================
constexpr float TAME_LUCK_CROWN = 5.0f;   // оранжевая корона: шанс приручить xN (редактор: default x5, 1..20)

struct MobStats {
    uint16_t max_count = 0;       // сколько всего на карте
    int      life = 0;            // HP
    uint32_t score = 0;           // очки убившему
    float    speed = 0.0f;        // px/мс, как в редакторе (0.32 = 320 px/с)
    int      damage = 0;          // по игроку, до шлема (вычитается защита "vs mobs")
    float    attack_every = 0.0f; // секунды между укусами
    int      building_damage = 0; // урон по постройкам
    float    tame_chance = 0.0f;  // %, 0 = не приручается
    uint32_t tame_score = 0;      // очки за приручение (сверху к score)
    int      tame_item = -1;      // какой маунт (INV) получаешь, -1 = нет
};

// max, life, score, speed, damage, attack_every, building_damage, tame_chance, tame_score, tame_item
constexpr MobStats mob_stats_table(uint16_t type) {   // таблица; с поправками режима — get_mob_stats ниже
    switch (type) {
        // --- мирные ---
        case ITEM_RABBIT:         return {40,  60,   200,  0.32f,  0,  0, 0,   0,    0,     -1};
        case ITEM_PENGUIN:        return {20,  90,   200,  0.32f,  0,  0, 0,   0,    0,     -1};
        case ITEM_FIREFLY:        return {0,   1,    20,   0.42f,  0,  0, 0,   0,    0,     -1};   // только ночью, по умолчанию 0

        // --- лес / зима ---
        case ITEM_WOLF:           return {55,  300,  250,  0.23f,  40, 1, 0,   0,    0,     -1};
        case ITEM_SPIDER:         return {45,  120,  150,  0.24f,  30, 1, 0,   0,    0,     -1};
        case ITEM_FOX:            return {25,  300,  300,  0.235f, 40, 1, 0,   0,    0,     -1};
        case ITEM_BEAR:           return {15,  900,  500,  0.22f,  60, 2, 0,   0,    0,     -1};
        case ITEM_BOAR:           return {10,  600,  500,  0.3f,   50, 1, 0,   10,   500,   INV::MOUNT_BOAR};
        case ITEM_HAWK:           return {14,  300,  400,  0.3f,   30, 1, 0,   3,    2000,  INV::HAWK};
        case ITEM_BABY_MAMMOTH:   return {10,  1000, 500,  0.23f,  50, 1, 0,   1,    8000,  INV::BABY_MAMMOTH};
        case ITEM_MAMMOTH:        return {3,   3000, 3000, 0.23f,  70, 1, 150, 0,    0,     -1};

        // --- вода / пляж ---
        case ITEM_CRAB:           return {18,  240,  300,  0.32f,  35, 1, 0,   0,    0,     -1};
        case ITEM_CRAB_BOSS:      return {2,   1500, 2000, 0.35f,  80, 1, 0,   2,    3000,  INV::CRAB_BOSS};   // King crab
        case ITEM_PIRANHA:        return {80,  300,  300,  0.29f,  40, 1, 0,   0,    0,     -1};
        case ITEM_KRAKEN:         return {8,   6000, 5000, 0.24f,  80, 1, 50,  0,    0,     -1};

        // --- драконы / лава ---
        case ITEM_DRAGON:         return {6,   1500, 1500, 0.225f, 85, 1, 90,  0,    0,     -1};
        case ITEM_BABY_DRAGON:    return {8,   900,  600,  0.25f,  30, 1, 90,  1,    6000,  INV::BABY_DRAGON};
        case ITEM_LAVA_DRAGON:    return {8,   3000, 2000, 0.245f, 90, 1, 500, 0,    0,     -1};
        case ITEM_BABY_LAVA:      return {4,   1500, 900,  0.27f,  70, 1, 90,  0.2f, 20000, INV::BABY_LAVA};
        case ITEM_FLAME:          return {50,  600,  500,  0.24f,  50, 1, 50,  0,    0,     -1};

        // --- пустыня ---
        case ITEM_VULTURE:        return {20,  600,  400,  0.25f,  45, 1, 0,   3,    2000,  INV::VULTURE};
        case ITEM_SAND_WORM:      return {30,  1500, 1200, 0.25f,  50, 1, 8,   0,    0,     -1};

        // --- не двигаются ---
        // сундук с сокровищами: 400 очков (редактор score_treasure); в sea farm 600 — get_mob_stats
        case ITEM_TREASURE_CHEST: return {12,  200,  400,  0,      0,  0, 0,   0,    0,     -1};
        case ITEM_GIFT:           return {0,   50,   0,    0,      0,  0, 0,   0,    0,     -1};
        case ITEM_WHEAT_MOB:      return {50,  1,    50,   0,      0,  0, 0,   0,    0,     -1};   // Wild wheat
        case ITEM_ALOE_VERA_MOB:  return {100, 1,    100,  0,      0,  0, 0,   0,    0,     -1};   // Aloe vera

        // --- нет ITEM_* в твоём enum (новое обновление). Когда добавишь id из клиента — раскомментируй ---
        // Золотых куриц (маленькие, не приручаются) 4 — и в normal, и в Forest (владелец, 2026-11-22: в редакторе 1 — неверно)
        case ITEM_GOLDEN_CHICKEN: return {4,  200,  5000, 0.7f,  0,  0, 0, 0,    0,    -1};
        // Золотая несушка (приручается) — одна, в Forest её нет (mob_max_count)
        case ITEM_GOLDEN_HEN:     return {1,  1500, 2500, 0.5f,  50, 1, 0, 0.1f, 500,  INV::GOLDEN_HEN};
        // case ITEM_OCELOT:         return {55, 350,  250,  0.25f, 50, 1, 0, 0,    0,    -1};
        // case ITEM_CROCODILE:      return {55, 800,  250,  0.2f,  70, 1, 0, 0,    0,    -1};
        // case ITEM_PARROT:         return {14, 400,  500,  0.28f, 40, 1, 0, 3,    2000, INV::PARROT};

        default: return {};
    }
}

// Моб с поправками режима. Sea farm: кракен как в конфиге sea farm 2024 — быстрее (0.28, в normal 0.24) и слабее: жизнь 3000
// (6000), урон 60 (80) (владелец, 2026-11-25: «быстрее» и «сделай» слабее; урон по постройкам — как в normal). Пиранья там
// та же (0.29, урон 40; жизнь 301 — не берём)
inline MobStats get_mob_stats(uint16_t type) {
    MobStats s = mob_stats_table(type);
    if (seafarm_mode() && type == ITEM_KRAKEN) { s.speed = 0.28f; s.life = 3000; s.damage = 60; }
    // Sea farm: сундук с сокровищами — 600 очков (обновление оригинала «treasure chest give more score when destroyed 400 --> 600»;
    // владелец, 2026-11-25: только в sea farm, в остальных режимах 400)
    if (seafarm_mode() && type == ITEM_TREASURE_CHEST) s.score = 600;
    return s;
}

// Сколько мобов вида на карте в этом режиме: в Forest нет золотой несушки (владелец, 2026-11-22; курица и дикая пшеница — есть)
// Sea farm (владелец, 2026-11-25): только пираньи и кракены. Сколько — как в конфиге sea farm 2024 (160 и 10; карта тогда
// 250 × 250, сейчас 300 × 250 почти вся море; в normal 80 и 8; владелец, 2026-11-25: да)
inline int mob_max_count(uint16_t type) {
    if (forest_mode() && type == ITEM_GOLDEN_HEN) return 0;
    if (seafarm_mode()) {
        if (type == ITEM_PIRANHA) return 160;
        if (type == ITEM_KRAKEN)  return 10;
        if (type == ITEM_TREASURE_CHEST) return get_mob_stats(type).max_count;
        return 0;
    }
    return get_mob_stats(type).max_count;
}

// Скорость моба, px/мс (sea farm: кракен 0.28 — get_mob_stats)
inline float mob_base_speed(uint16_t type) { return get_mob_stats(type).speed; }

// HP юнитов pid 0. Ящики — не мобы, их в редакторе нет
inline int get_mob_max_hp(uint16_t type) {
    switch (type) {
        case ITEM_CRATE:    return 30;
        case ITEM_DEAD_BOX: return 300;
        default:            return get_mob_stats(type).life;
    }
}

// ==============================================================================
// ГДЕ ЖИВУТ МОБЫ (таблица "Where mobs live" редактора)
// Roams нигде не отмечен: моб остаётся в том биоме, где появился, и не переходит
// в соседний биом того же вида (два леса рядом — каждый живёт в своём).
// ==============================================================================
enum Habitat : uint16_t {
    HAB_FOREST = 1 << 0,
    HAB_WINTER = 1 << 1,
    HAB_LAVA   = 1 << 2,
    HAB_CAVE   = 1 << 3,   // биом DRAGON (type 5)
    HAB_SEA    = 1 << 4,
    HAB_BEACH  = 1 << 5,   // песок у летнего биома
    HAB_ISLAND = 1 << 6,
    HAB_DESERT = 1 << 7,
    HAB_JUNGLE = 1 << 8,   // на твоей карте джунглей нет
};

constexpr uint16_t get_mob_habitat(uint16_t type) {
    switch (type) {
        // Лес
        case ITEM_RABBIT: case ITEM_WOLF: case ITEM_SPIDER: case ITEM_BOAR: case ITEM_HAWK:
        case ITEM_FIREFLY: case ITEM_GIFT: case ITEM_WHEAT_MOB:
        case ITEM_GOLDEN_CHICKEN:
            return HAB_FOREST;
        // Золотая несушка — лето, зима, лава, пустыня (владелец, замер в оригинале; редактор — только лес). См. mob_multi_home
        case ITEM_GOLDEN_HEN:
            return HAB_FOREST | HAB_WINTER | HAB_LAVA | HAB_DESERT;
        // Зима
        case ITEM_FOX: case ITEM_BEAR: case ITEM_PENGUIN: case ITEM_BABY_MAMMOTH: case ITEM_MAMMOTH:
            return HAB_WINTER;
        // Пляж
        case ITEM_CRAB: case ITEM_CRAB_BOSS:
            return HAB_BEACH;
        // Море
        case ITEM_PIRANHA: case ITEM_KRAKEN:
            return HAB_SEA;
        // Пещера (драконий биом)
        case ITEM_DRAGON: case ITEM_BABY_DRAGON:
            return HAB_CAVE;
        // Лава
        case ITEM_LAVA_DRAGON: case ITEM_BABY_LAVA: case ITEM_FLAME:
            return HAB_LAVA;
        // Пустыня
        case ITEM_VULTURE: case ITEM_SAND_WORM: case ITEM_ALOE_VERA_MOB:
            return HAB_DESERT;
        // Остров
        case ITEM_TREASURE_CHEST:
            return HAB_ISLAND;
        // Джунгли
        // case ITEM_OCELOT: case ITEM_CROCODILE: case ITEM_PARROT:
        //     return HAB_JUNGLE;
        default:
            return 0;
    }
}

// Какие места под точкой — для спавна. Может быть несколько сразу (биомы накладываются).
// Море — как в generate_world клиента: всё, что не попало ни в одну клетку биома (x2/y2 включительно)
// и не остров. Река внутри биома морем не считается.
uint16_t habitat_at(float x, float y) {
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return 0;

    uint16_t h = 0;
    bool in_rect = false;
    for (const auto& b : biomes) {
        if (in_biome_tiles(x, y, b)) in_rect = true;
        if (is_in_biome(x, y, b)) {
            switch (b.type) {
                case 1: h |= HAB_WINTER; break;
                case 2: h |= HAB_DESERT; break;
                case 3: h |= HAB_LAVA;   break;
                case 4: h |= HAB_FOREST; break;
                case 5: h |= HAB_CAVE;   break;
            }
        }
        if (b.type == 4 && is_in_sand(x, y, b)) h |= HAB_BEACH;
    }
    if (sand_grid[cx][cy]) h |= HAB_ISLAND;
    else if (!in_rect)     h |= HAB_SEA;
    return h;
}

// Может ли моб этого типа стоять в точке
inline bool mob_can_live_at(uint16_t type, float x, float y) {
    return (get_mob_habitat(type) & habitat_at(x, y)) != 0;
}

// ==============================================================================
// ЯЩИКИ (раздел "Crates" редактора)
// Защита после появления везде 0 мс — выключена, поэтому таймера защиты пока нет.
// ==============================================================================
constexpr int CRATE_DROP_HP  = 30;    // выкинутые игроком предметы (ITEM_CRATE)
constexpr int CRATE_DEATH_HP = 300;   // смерть игрока (ITEM_DEAD_BOX)
// Ящик с моба — это ITEM_DEAD_BOX (как у умершего игрока), но со своим HP и картинкой.
// HP задавать при появлении явно: get_building_max_hp(ITEM_DEAD_BOX) отдаёт 300 — это ящик игрока.
constexpr int CRATE_MOB_HP = 36;

// Причина смерти — номер текста DIE клиента (frontend/text/english.js), уходит в [25, причина]. Владелец, 2026-11-19:
// шип — и удар по нему, и касание, и дверь с шипами — 10; тиммейт — 3, как игрок; пингвин, кролик, курица не бьют.
// Колючий куст — 21: у клиента свой текст «Your body wraps itself in thornbushes» (в todo было «10 или 32?»)
enum DieCause : uint8_t {
    DIE_UNKNOWN = 0, DIE_STARVE = 1, DIE_COLD = 2, DIE_PLAYER = 3, DIE_FIRE = 4, DIE_SPIDER = 5, DIE_WOLF = 6, DIE_FOX = 7,
    DIE_BEAR = 8, DIE_DRAGON = 9, DIE_SPIKE = 10, DIE_GHOST = 11, DIE_RAW_FOOD = 12, DIE_WATER = 13, DIE_OXYGEN = 14,
    DIE_PIRANHA = 15, DIE_KRAKEN = 16,
    DIE_SUN = 17, DIE_GARLIC_POCKET = 18, DIE_GARLIC = 19, DIE_ATE_GARLIC = 20,   // вампир: солнце, чеснок в инвентаре, рядом, съел
    DIE_THORNBUSH = 21, DIE_CRAB = 22, DIE_WARM = 23, DIE_LAVA = 24, DIE_FLAME = 25,
    DIE_LAVA_DRAGON = 26, DIE_BOAR = 27, DIE_CRAB_BOSS = 28, DIE_BABY_DRAGON = 29, DIE_BABY_LAVA = 30, DIE_HAWK = 31,
    DIE_CACTUS = 32, DIE_VULTURE = 33, DIE_SAND_WORM = 34, DIE_SANDSTORM = 35, DIE_EMERALD_MACHINE = 36,
    DIE_DEATH_STAFF = 37, DIE_BABY_MAMMOTH = 38, DIE_MAMMOTH = 39, DIE_BLIZZARD = 40
};

// Укус моба → причина смерти. Золотой несушки в текстах клиента нет — 0, «killed for no reason» (TODO: сверить с оригиналом)
constexpr uint8_t mob_die_cause(uint16_t type) {
    switch (type) {
        case ITEM_SPIDER:       return DIE_SPIDER;
        case ITEM_WOLF:         return DIE_WOLF;
        case ITEM_FOX:          return DIE_FOX;
        case ITEM_BEAR:         return DIE_BEAR;
        case ITEM_DRAGON:       return DIE_DRAGON;
        case ITEM_PIRANHA:      return DIE_PIRANHA;
        case ITEM_KRAKEN:       return DIE_KRAKEN;
        case ITEM_CRAB:         return DIE_CRAB;
        case ITEM_FLAME:        return DIE_FLAME;
        case ITEM_LAVA_DRAGON:  return DIE_LAVA_DRAGON;
        case ITEM_BOAR:         return DIE_BOAR;
        case ITEM_CRAB_BOSS:    return DIE_CRAB_BOSS;
        case ITEM_BABY_DRAGON:  return DIE_BABY_DRAGON;
        case ITEM_BABY_LAVA:    return DIE_BABY_LAVA;
        case ITEM_HAWK:         return DIE_HAWK;
        case ITEM_VULTURE:      return DIE_VULTURE;
        case ITEM_SAND_WORM:    return DIE_SAND_WORM;
        case ITEM_BABY_MAMMOTH: return DIE_BABY_MAMMOTH;
        case ITEM_MAMMOTH:      return DIE_MAMMOTH;
        default:                return DIE_UNKNOWN;
    }
}

// info ящика с моба = позиция в COSMETICS.CRATE клиента (не поле id). -1 = ящика нет.
// Порядок списка — как у оригинала (debug/window_cosmetict_original_skins.js): ящики мобов id 49…69 стоят на 80…100
// (позиция = id + 31), золотые несушка и курица (id 82, 83) — на 107, 108. Менять вместе с клиентом (flat.js)
constexpr int mob_crate_skin(uint16_t type) {
    switch (type) {
        case ITEM_RABBIT:       return 80;    // id 49
        case ITEM_WOLF:         return 81;    // id 50
        case ITEM_SPIDER:       return 82;    // id 51
        case ITEM_HAWK:         return 83;    // id 52
        case ITEM_BEAR:         return 84;    // id 53
        case ITEM_FOX:          return 85;    // id 54
        case ITEM_BABY_MAMMOTH: return 86;    // id 55
        case ITEM_MAMMOTH:      return 87;    // id 56
        case ITEM_SAND_WORM:    return 88;    // id 57
        case ITEM_VULTURE:      return 89;    // id 58
        case ITEM_KRAKEN:       return 90;    // id 59
        case ITEM_PIRANHA:      return 91;    // id 60
        case ITEM_BABY_DRAGON:  return 92;    // id 61
        case ITEM_BABY_LAVA:    return 93;    // id 62
        case ITEM_DRAGON:       return 94;    // id 63
        case ITEM_PENGUIN:      return 95;    // id 64
        case ITEM_LAVA_DRAGON:  return 96;    // id 65
        case ITEM_BOAR:         return 97;    // id 66
        case ITEM_FLAME:        return 98;    // id 67
        case ITEM_CRAB:         return 99;    // id 68
        case ITEM_CRAB_BOSS:    return 100;   // id 69
        case ITEM_GOLDEN_HEN:   return 107;   // id 82, «Box of the Golden Hen», crate83
        case ITEM_GOLDEN_CHICKEN: return 108; // id 83, «Box of the Golden Chicken», crate84
        // Светлячок — ящика нет. Сундук, подарок, пшеница, алоэ — не мобы, ящиков нет.
        // Оцелот, крокодил, попугай: картинок в клиенте нет
        default:                return -1;
    }
}

constexpr bool mob_leaves_crate(uint16_t type) { return mob_crate_skin(type) >= 0; }

// Чинилка лечит стены, шипы, двери, мосты, крыши и изумрудную машину: +70 на любом материале (debug/break.txt: дерево +7 %, камень
// +4.67, золото +3.5, аметист +2, рейдит +1.75, рейдитовый шип +2.33 % за удар). TODO: сверить с оригиналом — двери
// с шипами
bool wrench_repairs(int type) {
    switch (type) {
        case ITEM_WALL: case ITEM_STONE_WALL: case ITEM_GOLD_WALL:
        case ITEM_DIAMOND_WALL: case ITEM_AMETHYST_WALL: case ITEM_REIDITE_WALL:
        case ITEM_SPIKE: case ITEM_STONE_SPIKE: case ITEM_GOLD_SPIKE:
        case ITEM_DIAMOND_SPIKE: case ITEM_AMETHYST_SPIKE: case ITEM_REIDITE_SPIKE:
        case ITEM_WOOD_DOOR: case ITEM_STONE_DOOR: case ITEM_GOLD_DOOR:
        case ITEM_DIAMOND_DOOR: case ITEM_AMETHYST_DOOR: case ITEM_REIDITE_DOOR:
        case ITEM_BRIDGE: case ITEM_ROOF:
        case ITEM_EMERALD_MACHINE:   // владелец: чинится, как стены
            return true;
        default:
            return false;
    }
}

// Урон тому, кто УДАРИЛ шип (касание — spike_touch_damage)
int spike_hit_damage(int type) {
    switch (type) {
        case ITEM_SPIKE:               return 2;
        case ITEM_STONE_SPIKE:         return 3;
        case ITEM_GOLD_SPIKE:          return 3;
        case ITEM_DIAMOND_SPIKE:       return 4;
        case ITEM_AMETHYST_SPIKE:      return 4;
        case ITEM_REIDITE_SPIKE:       return 5;
        case ITEM_WOOD_DOOR_SPIKE:     return 1;
        case ITEM_STONE_DOOR_SPIKE:    return 2;
        case ITEM_GOLD_DOOR_SPIKE:     return 2;
        case ITEM_DIAMOND_DOOR_SPIKE:  return 3;
        case ITEM_AMETHYST_DOOR_SPIKE: return 3;
        case ITEM_REIDITE_DOOR_SPIKE:  return 4;
        default:                       return 0;
    }
}

// Шип при касании (редактор, Buildings → Spike damage, «Touch: walking into the spike»). Замер владельца, чужой
// деревянный шип (debug/mobs_csv_1794856519558, …856646036): бьёт, если центр игрока ближе 100 к центру шипа (на 97 бьёт,
// на 101 и 104 стоял по 2–3 с — нет). Таймер у каждого игрока свой, раз в ~1 с (стоя 983–1095 мс, в среднем 1035), фаза
// своя и от шипа не зависит (владелец): сработал — шип в радиусе бьёт, нет — ждём следующего. Пробежал мимо за полсекунды —
// может задеть, может нет. Несколько рядом — бьёт один, последний по порядку обхода (самый правый нижний), как при ударе.
// Шлем и щит не режут. Летящего не достаёт (коллизии нет), верхом и в лодке бьёт (владелец). Свои шипы не бьют.
// Тиммейты не колют (allies). Двери с шипами: урон — 5 / 10 / 15 / 25 / 30 / 35 (клиент оригинала и редактор), открытая не колет
// (владелец); радиус — как у шипа, не мерили
constexpr float    SPIKE_TOUCH_REACH = 100.0f;
constexpr uint64_t SPIKE_TOUCH_EVERY = 1035;
int spike_touch_damage(int type) {
    switch (type) {
        case ITEM_SPIKE:               return 10;
        case ITEM_STONE_SPIKE:         return 20;
        case ITEM_GOLD_SPIKE:          return 30;
        case ITEM_DIAMOND_SPIKE:       return 40;
        case ITEM_AMETHYST_SPIKE:      return 50;
        case ITEM_REIDITE_SPIKE:       return 60;
        case ITEM_WOOD_DOOR_SPIKE:     return 5;
        case ITEM_STONE_DOOR_SPIKE:    return 10;
        case ITEM_GOLD_DOOR_SPIKE:     return 15;
        case ITEM_DIAMOND_DOOR_SPIKE:  return 25;
        case ITEM_AMETHYST_DOOR_SPIKE: return 30;
        case ITEM_REIDITE_DOOR_SPIKE:  return 35;
        default:                       return 0;
    }
}

// Чужой шип ближе SPIKE_TOUCH_REACH: урон последнего по порядку обхода (как в perform_attack), owner — его владелец
int spike_touch_near(const PlayerData* p, uint32_t& owner) {
    owner = 0;
    if (p->flying) return 0;
    const int cx = static_cast<int>(p->px / CHUNK_SIZE), cy = static_cast<int>(p->py / CHUNK_SIZE);
    const int scan = static_cast<int>(std::ceil(SPIKE_TOUCH_REACH / CHUNK_SIZE));
    int dmg = 0;
    for (int i = -scan; i <= scan; i++)
        for (int j = -scan; j <= scan; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            for (const auto& o : map_grid[nx][ny]) {
                if (!o.is_building || allies(o.owner_pid, p->id)) continue;   // свои и тиммейтов не бьют
                if (is_door(o.type) && o.col_radius == 0.0f) continue;          // открытая дверь с шипами не колет (владелец)
                const int d = spike_touch_damage(o.type);
                if (d <= 0) continue;
                const double dx = p->px - o.x, dy = p->py - o.y;
                if (dx * dx + dy * dy >= SPIKE_TOUCH_REACH * SPIKE_TOUCH_REACH) continue;
                dmg = d;
                owner = o.owner_pid;
            }
        }
    return dmg;
}

// Ответный урон за удар (шип, кактус, колючка) — один на удар: последний задетый по порядку обхода
// (самый правый нижний) перезаписывает, остальное не суммируется; то, что не колет, не перезаписывает (замер).
// Кактус колет за каждый удар по нему любым предметом (и вилами, и чинилкой), даже пустой; рядом стоять — не колет;
// шлем не режет (замер, владелец). Когда приходит — оригинал, debug/reply_1795304782166.txt: тиком после ATTACK, как здесь
constexpr int CACTUS_HIT_DAMAGE = 40;

// Колючка (посаженная, чужая; свои и тиммейтов не колют): колет, только пока выросла и с плодом. Удар не вилами — 30, даже
// если плод не взят (инвентарь полон), и чинилкой тоже; вилами — без урона и при полном инвентаре (владелец, 2026-11-22).
// Рядом: ближе 100 к любой такой колючке — 30 через секунду и дальше раз в секунду; отсчёт у зоны всех колючек разом, как у
// костра: перебегаешь между ними — не сбрасывается (владелец). Шлем не режет. Летящего не колет (владелец)
constexpr int THORNBUSH_DAMAGE = 30;
constexpr float THORNBUSH_REACH = 100.0f;
constexpr uint64_t THORNBUSH_EVERY = 1000;

// Выросла и с плодом — колется
inline bool thornbush_armed(uint32_t uid) {
    auto it = plants.find(uid);
    return it != plants.end() && it->second.grown && it->second.fruits > 0;
}

// Рядом ли чужая колючка с плодом
bool thornbush_near(const PlayerData* p) {
    if (p->flying) return false;
    const int cx = static_cast<int>(p->px / CHUNK_SIZE), cy = static_cast<int>(p->py / CHUNK_SIZE);
    const int scan = static_cast<int>(std::ceil(THORNBUSH_REACH / CHUNK_SIZE));
    for (int i = -scan; i <= scan; i++)
        for (int j = -scan; j <= scan; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            for (const auto& o : map_grid[nx][ny]) {
                if (!o.is_building || o.type != ITEM_THORNBUSH_SEED || allies(o.owner_pid, p->id)) continue;
                const double dx = p->px - o.x, dy = p->py - o.y;
                if (dx * dx + dy * dy < THORNBUSH_REACH * THORNBUSH_REACH && thornbush_armed(o.uid)) return true;
            }
        }
    return false;
}

// Вампир рядом с чесноком (vampire): посаженный чеснок, выросший и с плодом, — любой, и свой (владелец: бьёт и того, кто
// посадил), ближе GARLIC_REACH. Семечко и чеснок без плода не бьют. Летящего — нет (владелец; в инвентаре бьёт и в полёте)
bool garlic_near(const PlayerData* p) {
    if (p->flying) return false;
    const int cx = static_cast<int>(p->px / CHUNK_SIZE), cy = static_cast<int>(p->py / CHUNK_SIZE);
    const int scan = static_cast<int>(std::ceil(GARLIC_REACH / CHUNK_SIZE));
    for (int i = -scan; i <= scan; i++)
        for (int j = -scan; j <= scan; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            for (const auto& o : map_grid[nx][ny]) {
                if (!o.is_building || o.type != ITEM_GARLIC_SEED) continue;
                const double dx = p->px - o.x, dy = p->py - o.y;
                if (dx * dx + dy * dy < GARLIC_REACH * GARLIC_REACH && thornbush_armed(o.uid)) return true;   // выросло и с плодом
            }
        }
    return false;
}

// ==============================================================================
// МОБЫ: сундуки с сокровищами и волк (юниты pid 0). Поведение — docs/notes_mobs_ai.md
// ==============================================================================
struct Mob {
    uint16_t id = 0;       // id юнита, pid 0
    uint16_t type = 0;     // ITEM_*
    float x = 0, y = 0;    // откуда прыгнул (у неподвижных — где стоит)
    float tx = 0, ty = 0;  // цель прыжка — её шлём клиенту, он сам доезжает со скоростью моба
    uint8_t angle = 0;
    int hp = 0;
    uint64_t jump_at = 0, land_at = 0;   // прыжок: начало и приземление
    uint64_t next_jump_at = 0;           // когда выбирать следующий прыжок
    float last_len = 0;                  // длина последнего прыжка (0 — стоял)
    bool still = false;                  // последнее решение: ни прыжка, ни поворота (стоит на игроке)
    uint16_t speed = 0;                  // скорость последнего прыжка, px/с (на воде меньше); 0 — по таблице
    std::unordered_map<int, uint64_t> web_at;   // паук: слот игрока -> когда паутина по нему готова (нет записи — готова)
    std::unordered_map<int, uint64_t> web_near; // паук: слот игрока -> с какого момента он непрерывно в зоне паутины
    bool retry_next = false;                    // путь к игроку упёрся — следующее решение: прыжок в сторону
    bool home_back = false;                     // краб: шаг домой упёрся — следующий шаг свободный (mob_step_home)
    uint8_t toward_left = 0;                    // упёрся: сколько ещё решений подряд смотреть на игрока (пламя 1–3)
    bool seen_valid = false;                    // упёрся: где был игрок на прошлом решении (стоит ли он)
    float seen_x = 0, seen_y = 0;
    bool calm_rolled = false;                   // для этой стоянки игрока уже решено, замрёт ли
    uint8_t calm_left = 255;                    // поворотов до замирания; MOB_NEVER_CALM — вертится, пока игрок стоит
    uint8_t slow_mode = 0;                      // вертится медленно: 0 — нет, MOB_SLOW_BEFORE_TOWARD / _AWAY (mob_stuck_slow)
    bool slow_skipped = false;                  // пропуск перед этим поворотом уже был
    float line_x = 0.0f, line_y = 0.0f;         // направление последнего прыжка не короче MOB_LINE_JUMP (см. замер на линии)
    bool grief_flip = false;                    // кракен, драконы, пламя, мамонт: бьёт постройки на каждом втором решении
    bool angry = false;                         // нейтральный (краб): злой после удара — info = 1 (см. mob_neutral)
    bool out = false;                           // червь вылез из-под земли — info = 1, по нему проходит урон (sandworm_surface)
    float rest = 0.0f;                          // червь: запас «стоит рядом с игроком», в тиках (sandworm_tick)
    uint64_t out_at = 0;                        // червь: когда вылез (первый укус — через SANDWORM_FIRST_BITE)
    uint64_t bit_at = 0;                        // червь: когда последний раз укусил (SANDWORM_BITE_HOLD)
    int anger = 0;                              // сколько ещё решений с целью до того, как подобреет
    int biome = -1;                   // домашний биом (индекс в biomes); -1 — неподвижный
};
std::unordered_map<uint16_t, Mob> mobs;                    // id -> моб

// Где моб сейчас: летит от (x, y) к (tx, ty) с начала прыжка до приземления
inline void mob_pos(const Mob& m, uint64_t now, float& px, float& py) {
    if (now >= m.land_at || m.land_at <= m.jump_at) { px = m.tx; py = m.ty; return; }
    const float t = static_cast<float>(now - m.jump_at) / static_cast<float>(m.land_at - m.jump_at);
    px = m.x + (m.tx - m.x) * t;
    py = m.y + (m.ty - m.y) * t;
}

inline bool mob_has_ai(uint16_t type);

// Постройка на моба (и на червя под землёй, владелец): «ставлю» + mob_build_offset к тому месту, где он сейчас
// (в прыжке — посреди прыжка, замер); по сетке ещё и центр клетки не ближе 150 к нему (как у игрока, не мерено).
// Дикие пшеница и алоэ, сундук с сокровищами — «ставлю» + WHEAT_BUILD_OFFSET / ALOE_BUILD_OFFSET / TREASURE_BUILD_OFFSET
// от точки, где стоят (замер)
bool build_blocked_by_mob(int type, float x, float y, bool grid, uint64_t now) {
    for (const auto& [mid, m] : mobs) {
        if (m.hp <= 0) continue;
        if (m.type == ITEM_WHEAT_MOB || m.type == ITEM_ALOE_VERA_MOB || m.type == ITEM_TREASURE_CHEST) {
            const float off = m.type == ITEM_WHEAT_MOB ? WHEAT_BUILD_OFFSET
                            : m.type == ITEM_ALOE_VERA_MOB ? ALOE_BUILD_OFFSET : TREASURE_BUILD_OFFSET;
            const float rs = build_radius_new(type) + off;
            const float sx = m.x - x, sy = m.y - y;
            if (rs > 0.0f && sx * sx + sy * sy < rs * rs) return true;
            continue;
        }
        if (!mob_has_ai(m.type)) continue;
        float mx, my;
        mob_pos(m, now, mx, my);
        const float r = build_radius_new(type) + mob_build_offset(m.type);
        const float dx = mx - x, dy = my - y, d2 = dx * dx + dy * dy;
        if (r > 0.0f && d2 < r * r) return true;
        if (grid && d2 < GRID_PLAYER_RADIUS * GRID_PLAYER_RADIUS) return true;
    }
    return false;
}

// Кто из мобов уже ходит. Остальные — когда дойдём (хитбоксы, радиусы урона пришлёт владелец)
inline bool mob_has_ai(uint16_t type) {
    return type == ITEM_WOLF || type == ITEM_SPIDER || type == ITEM_FOX || type == ITEM_BEAR
        || type == ITEM_PIRANHA || type == ITEM_KRAKEN || type == ITEM_DRAGON || type == ITEM_LAVA_DRAGON || type == ITEM_FLAME
        || type == ITEM_MAMMOTH || type == ITEM_RABBIT || type == ITEM_PENGUIN || type == ITEM_GOLDEN_CHICKEN
        || type == ITEM_CRAB || type == ITEM_CRAB_BOSS || type == ITEM_BOAR || type == ITEM_BABY_MAMMOTH
        || type == ITEM_GOLDEN_HEN || type == ITEM_BABY_DRAGON || type == ITEM_BABY_LAVA || type == ITEM_HAWK
        || type == ITEM_VULTURE || type == ITEM_SAND_WORM;
}

// Убегает от игрока, не нападает (кролик). Логи mobs_csv_1793718867418 (толпа, стою), …718955596 (гоню к краю и в
// угол), …719021513 (бью — ничего не меняется), …719152538 (шапка исследователя), …720339421 (клетка из стен):
// - видит игрока, как злой (клетка игрока в ±2 клетках, летящего не видит, шапка — только 10 с после удара);
// - прыжок ровно на MOB_FLEE_JUMP от игрока (150, |угол| < 15° — дрожит из-за лага позиции игрока в логе), потом
//   пауза погони (4 тика: 253–308); первый — после обычной паузы бродячего (решение на тике, как у злых);
// - край зоны — срез по оси, как у бродячих (d(+139, 0) вдоль края); упёрся (угол клетки, стена) — стоит, дрожит
//   на 1 px раз в 5 тиков (1 + 4), в сторону не прыгает (клетка 4×4: 10 с в углу (11900, 29400), игрок в 2 клетках)
// Упёрся (бежать от игрока некуда) — пробует выпрыгнуть: прыжок MOB_RETRY_JUMP в случайную сторону, до упора в
// препятствие, хоть дальше 150 (как попытка в сторону у злых). Золотая курица в клетке 4×4 (mobs_csv_1793730378332,
// игрок внутри): у стены — прыжки 180–200 через клетку к другой стене, в стену — 9–19 px, пауза погони. Заперта со
// всех сторон (2 стены и дверь, …729718364; кролик в трапке 2×2 …723189135, пингвин …727386147) — не сдвигается,
// смотрит туда, куда пробовала: новый случайный угол почти каждое решение (раз в 5 тиков). Кролик в углу клетки 4×4
// (…720339421) в оригинале не выпрыгивал (полз на доли пикселя — у них это не «упёрся»); владелец: выпрыгивать, как
// курица, а не замирать (на краях зоны в новой версии застывают — не делать)
// Пингвин — как кролик (mobs_csv_1793725014905 бродят: ±150, 17 тиков, 320, зона до 12680 / 28050…29699;
// …726659685 убегают: 150 от игрока в ±2 клетках; …727386147 трапка: дрожит на 1 px, решения раз в 5 тиков).
// Владелец: в новой версии на краях зоны застывают — не делать, как кролик
// Золотая курица — так же (…729331124 бродят: ±150, 17 тиков, 700, зона обычная — до 12600 / 28000…29699;
// …729508695 убегают: 150 от игрока в ±2 клетках)
inline bool mob_flees(uint16_t type) {
    return type == ITEM_RABBIT || type == ITEM_PENGUIN || type == ITEM_GOLDEN_CHICKEN;
}
constexpr float MOB_FLEE_JUMP = 150.0f;

// Большие драконы (обычный и лавовый, владелец):
// за игроком уходят из своей зоны куда угодно (бродя — никогда), вне зоны коллизия обычная (трапка держит).
// Игрок вышел из квадрата агра — сразу летят в ближайшую точку своей зоны сквозь всё. Сами через 15 с вне зоны (как
// в оригинале) — не улетают, владелец против. Логи debug/mobs_csv_1793435908866 / …6075300 / …6266399
inline bool mob_flies_home(uint16_t type) { return type == ITEM_DRAGON || type == ITEM_LAVA_DRAGON; }
// Большой мамонт за игроком из зоны тоже уходит (лог mobs_csv_1793705021724: увёл на воду за x 9410 при зоне от 10300),
// но домой не летит сквозь всё, а идёт с коллизией в обход (mob_path_home). Сам через 15 с — тоже не уходит (владелец)
// Краб — тоже (лог mobs_csv_1793743264427: увёл злых до x 8484 при зоне от 10330), домой — mob_step_home
// Кабан — лог …794051712513: вывел 47 злых влево, из-за зоны шаги как у крабов, dx 0…150 к зоне, dy ±150
// Маленький мамонт — лог …794055045104 (в редакторе can_go пуст, но за игроком уходит: 186 прыжков вне зоны, дальше x 9099)
// Зимний дракончик — лог …794073033151: вывел 50 злых влево, вне зоны dx 0…150 к зоне, dy ±150, назад 25 из 864 (стена)
// Лавовый дракончик — лог …794145280790: вывел 28 влево (до x 9162), вне зоны dx 0…150 к зоне, dy ±150, назад 7 из 323 (стена)
inline bool mob_steps_home(uint16_t type) {
    return type == ITEM_CRAB || type == ITEM_CRAB_BOSS || type == ITEM_BOAR || type == ITEM_BABY_MAMMOTH
        || type == ITEM_GOLDEN_HEN || type == ITEM_BABY_DRAGON || type == ITEM_BABY_LAVA;
}
// Ястреб (91 в оригинале; логи …794150759015 бродят, …150998521 увёл за биом, …151146979 / …151244926 респавн, …151827387
// переагр, …152807492 погоня, …152841823 стою, …153355371 злой рядом): коллизии нет вовсе (владелец) — летит сквозь стены и
// природу, в трапку не запереть, в стену «наперёд» не прыгает. За игроком уходит из зоны куда угодно; бродит и возвращается
// своей выборкой (hawk_wander), без среза по зоне
// Гриф (92 в оригинале; логи …794161452271 / …160423703 бродят, …161609940 погоня, …160112398 респавн) — тоже без коллизии
// (владелец), но в остальном обычный злой: см. mob_wander_jump, mob_tame_roll
// Червь — тоже: игнорирует коллизию и природу, ходит под мостами (владелец)
inline bool mob_no_collision(uint16_t type) { return type == ITEM_HAWK || type == ITEM_VULTURE || type == ITEM_SAND_WORM; }
inline bool mob_leaves_home(uint16_t type) {
    return mob_flies_home(type) || type == ITEM_MAMMOTH || mob_steps_home(type) || type == ITEM_HAWK || type == ITEM_VULTURE;
}
// Кого кусает и летящего: ястреб и гриф (владелец: злой кусает и стоящего, и летящего; под длинным рывком — тоже). Гонится за
// летящим только ястреб (нейтральный); гриф — нет (владелец: взлетел на драконе — отстали и улетели)
inline bool mob_bites_flying(uint16_t type) { return type == ITEM_HAWK || type == ITEM_VULTURE; }

// Морские (пиранья, кракен): живут в море и реках, на сушу, пляж и острова не выходят, видят только игрока в воде или
// летящего; коллизия у них «старая» — см. mob_trace (кракен в щели между стенами, рыба в кармане шипов)
inline bool mob_is_sea(uint16_t type) { return type == ITEM_PIRANHA || type == ITEM_KRAKEN; }

// Дикая пшеница / алоэ (владелец): стоят на месте, 1 HP, не бьют, ящика нет — убил, и предмет сразу в инвентарь
// (+ очки score_*). Что даёт; -1 — не такой моб
inline int mob_pickup_item(uint16_t type) {
    switch (type) {
        case ITEM_WHEAT_MOB:     return INV::WHEAT_SEED;
        case ITEM_ALOE_VERA_MOB: return INV::ALOE_VERA;
        default:                 return -1;
    }
}

// Паузы мобов — в ТИКАХ общего тика 61 мс (move_tick): мобы решают только на нём (прыжки разных мобов в пачках
// оригинала ложатся на сетку 61.0 мс — волки, драконы, лавовые, пламя; разности соседних 60 / 120 / 180).
// Посадку моб замечает на первом тике ПОСЛЕ решения, когда уже долетел (даже прыжок на 0–1 px или поворот на месте
// стоит 1 тик); пауза — N тиков от этого тика. Стоит на игроке (ближе MOB_CHASE_NEAR: не прыгает, не поворачивается) —
// прыжка нет, N тиков от решения. Сходится со всеми замерами:
//  - с ходу посадка между тиками: «от посадки до прыжка» = N·61 + ожидание тика (0…61, в среднем ~30):
//    погоня 4 → 244…305, медиана ~274 (замеры 270–280); волк 17 → ~1067 (пачка волков 1069, дракон 1070, медведь 1073);
//    паук 10 → ~640 (643); лиса 15 → ~945 (950); лавовый и пламя 20 → ~1250 (1253, 1255);
//  - стоит на игроке: 4 тика = 244, удар по постройкам раз в 8 = 488 (debug/break.txt: пламя, лавовый, обычный дракон,
//    кракен, червь — 486 ± 10);
//  - трапка, заагрен (повороты на месте): 1 + 4 = 5 тиков = 305 (mobs_csv_1793594656260 кракен — 32 поворота подряд
//    к игроку / от игрока, медиана 303; лавовый …594173834 и дракон …595419527 — ~300);
//  - трапка без агра (прыжки на 1 px): 1 + 17 = 18 тиков = 1098 (дракон …595461151: 1071–1100, кракен …594704113:
//    1094–1128), лавовый 1 + 20 = 21 = 1281 (…594920637: 1209–1342)
constexpr uint64_t MOB_TICK_MS = 61;
constexpr uint64_t MOB_TICK_SLACK_MS = 5;   // тик приходит с опозданием до 5 мс (диспетчер) — таймер чуть раньше тика
// Бродил: тиков после посадки. Паук — debug/mobs_csv_1793149153047.txt (медиана 643), лиса — …793248890493 (950),
// медведь — …793262410841 (1073, как волк), лавовый — …793513609004 (1253), пламя — …793518356154 (1255)
inline uint64_t mob_wander_ticks(uint16_t type) {
    switch (type) {
        case ITEM_SPIDER:      return 10;
        case ITEM_SAND_WORM:   return 9;    // червь: …794162638457 (1701 пауза, медиана 585 — у 17-тиковых 1071)
        case ITEM_FOX:         return 15;
        case ITEM_LAVA_DRAGON: return 20;
        case ITEM_FLAME:       return 20;
        default:               return 17;   // волк, медведь, драконы, кракен…
    }
}
// Первое решение после появления (момент появления не на тике) — то же в мс, с ожиданием тика
inline uint64_t mob_wander_pause(uint16_t type) { return mob_wander_ticks(type) * MOB_TICK_MS + 30; }
constexpr uint64_t MOB_CHASE_TICKS = 4;    // гнался: тиков после посадки (у всех)
std::mt19937& mob_rng();
// Гонится, а сдвинуться не может: решение раз в 5 тиков (поворот на месте = 1 + 4), по очереди к игроку / от игрока.
// Так у медведя (debug/mobs_csv_1793267240632.txt, перепроверено по каждому повороту: «к — от» по 5 тиков, ~95 % пар),
// кракена (…594656260), обоих драконов (…594173834, …595419527). Пламя смотрит на игрока несколько решений подряд
// (те же 5 тиков, угол не меняется — не видно), от игрока — одно: …517567351 — к игроку по 3 решения (15 тиков) пять
// раз подряд, …598770978 — по 1–2 (5 / 10), от игрока 1 (изредка 2). Правило не ясно — случайно 1–3.
// TODO: сверить с оригиналом — пламя (от чего зависит), волк, паук, лиса в трапке
inline uint8_t mob_toward_decisions(uint16_t type) {
    if (type != ITEM_FLAME) return 1;
    return static_cast<uint8_t>(std::uniform_int_distribution<int>(1, 3)(mob_rng()));
}
// Бродя — случайная точка в КВАДРАТЕ: сдвиг по x и по y независимо в ±150. Замер (debug/mobs_csv_1793146469712.txt,
// 45 волков, 241 прыжок): |dx| и |dy| не больше 149–150, все прыжки длиннее 175 (до 199 = 150·√2) — по диагонали
// (угол mod 90 = 36–57°), короче 100 — 37 % (в квадрате ±150 ждём 35 %), коротких до 5 px
constexpr float MOB_WANDER_JUMP = 150.0f;
// Лавовый дракон — квадрат ±200 (mobs_csv_1793513609004.txt: |dx|, |dy| до 200.0 ровно, медиана прыжка 153; у обычного
// дракона в той же зоне — до 150.0)
// Гриф — квадрат ±2000 со срезом по зоне, как у всех (dx до 1994, dy до 1650; половина целей ровно на краю зоны: 154 из 304).
// В отличие от ястреба (hawk_wander — без среза). За игроком из зоны уходит (…794162219948: до x 8325 при зоне от 10330),
// а отпустил — тот же прыжок со срезом, домой одним прыжком: из 9108 → 10330, из 9031 → 10739 (19 из 19)
inline float mob_wander_jump(uint16_t type) {
    if (type == ITEM_VULTURE) return 2000.0f;
    if (type == ITEM_SAND_WORM) return 300.0f;   // червь: |dx|, |dy| до 300 (1776 прыжков), срез по зоне
    return type == ITEM_LAVA_DRAGON ? 200.0f : MOB_WANDER_JUMP;
}
// Агр — по клеткам 100×100: клетка игрока не дальше 2 клеток от клетки моба по x и по y (квадрат 5×5 клеток).
// Поэтому граница в px зависит от того, где моб стоит в своей клетке: волк в (11970, 28483) агрился влево до 270,
// вверх до 283, вниз до ~216 — «влево-вверх дальше, чем влево-вниз». Замеры (игрок B, волк на игроке A):
// B в клетке на 2 левее — переключался всегда (254–270 px), на 3 левее — ни разу (стоял там до 37 с, хоть и в 239 px);
// вверх-влево — с 340–380 px (клетки −2, −2), вниз — клетка +2 да (+181…+206 px), +3 нет (+244…+267 px);
// игрок в ёлке/стене — уходы бродить ровно там, где волк оказывался на 3-й клетке по одной оси. TODO: справа не мерили
constexpr int   MOB_AGGRO_CELLS     = 2;
// В погоне — в центр игрока без отдельного предела (видели 379.7 px — диагональ квадрата агра). Предел — дальний угол
// квадрата агра: 2 клетки + 99 по каждой оси
constexpr float MOB_CHASE_JUMP_MAX  = 425.0f;
// Ближе к игроку моб в погоне не прыгает: стоял на 17, самый короткий прыжок — 19.8 (тест «на драконе катаюсь туда
// сюда», 27 прыжков 19.8–27), до того 20.0 / 21.0. Цель прыжка в пакете целая, а игрок стоит в дробных координатах —
// длина в логе гуляет на ±1, так что 19.8 с порогом 20 сходится
constexpr float MOB_CHASE_NEAR      = 20.0f;
// Погоня: препятствие на луче «моб → игрок» в клетке не дальше MOB_AGGRO_CELLS от клетки моба (тот же квадрат 5×5,
// что и агр) — прыжок до упора в него, даже за игрока. Замеры — волк и центр препятствия по клеткам: дерево r100
// (12250, 29550): волк в клетке на 2 левее — в дерево, на 3 — в игрока; деревянная стена (11250, 28750) — так же;
// стенка загона (центр стены ~11950) — так же; дерево t5 r60 (11950, 28150), волк под ним: в клетке на 2 ниже — в
// дерево даже с 256 px до центра, на 3 ниже — в игрока уже с 263. По «расстоянию до центра» эти тесты не сходились
// Путь к игроку упёрся сразу (стоит у стены, игрок за ней) — прыжок 150 в случайную сторону (замер: 149.2–150.9;
// короче — упёрся или срез у края биома). Направление любое: в стену — не сдвигается, только поворачивается, и через
// паузу погони пробует снова. Замер (игрок в стене): перед прыжком в сторону 1 пауза — 13 раз, 2 — 5, 3 — 3, 5 — 2,
// то есть ~половина попыток упирается; удачные — всегда «от стены»
constexpr float MOB_RETRY_JUMP      = 150.0f;
constexpr float MOB_RETRY_MIN       = 2.0f;   // прыжок в сторону короче — упор (см. mob_next_jump). TODO: сверить с оригиналом — точный порог
// Запертый: не каждое решение — поворот. Оригинал в трапке ползёт на доли пикселя (дракон после прилёта домой —
// 14 px мелкими сдвигами за 1.5 с, в углу клетки x 8099 ↔ 8100): сдвинулся хоть чуть — смотрит на игрока, попытки в
// сторону нет. Сдвинется ли — доли пикселя их коллизии, повторить нельзя — поэтому доли из логов (6 логов трапки
// дракона: mobs_csv_1793615088878, …615286893, …615968919, …619072616, …629688332, …629742202).
// mob_stuck_same — пока игрок идёт: доля решений без поворота (дракон: видимый поворот 64 % — 52 с, ~171 решение).
// Кракен (…594656260, 32 решения) и лавовый (…594173834, 14; …686001033 — 27 из ~28) — каждый поворот виден; медведь (…793267240632,
// ~300) — ~85 %. Пламя — своё (mob_toward_decisions). TODO: сверить с оригиналом — волк, паук, лиса, пиранья
// Игрок встал на место — в оригинале дракон (и лавовый) в трапке либо вертится всё время, либо после нескольких
// поворотов замирает до шага игрока, лицом к игроку или от него поровну. Стоянки ≥ 1.5 с:
// - дракон: замер в 86 из 187 (6 логов трапки mobs_csv_1793615088878 … …629742202 и 500 с в углу 2 рейдитовых стен и
//   2 дверей — …679787385, 128 стоянок); поворотов после первого решения на стоянке до замирания (…679787385):
//   0 — 8, 1 — 25, 2 — 11, 3 — 9, 4 — 6, 7 — 2;
// - лавовый: 26 из 112 (500 с в таком же углу, …686001033); 0 — 4, 1 — 10, 2 — 3, 3 — 4, 4 — 3, 5 — 2 (ещё 2 замера
//   после 14 и 26 поворотов — не берём, это пауза медленного режима).
// От того, где стоит моб (на доли пикселя лезет в постройку: дракон 8176…8201, 1985…2000, лавовый 11399…11400) и с
// какой стороны игрок, доля не зависит (у каждой точки дракона 30–65 %), одна и та же точка моба и игрока даёт то
// 26 поворотов подряд, то замирание — доли пикселя или случай, повторить нельзя. Владелец: «стоишь в одном положении —
// после пары поворотов он уже не меняет поведение». Остальные — mob_stuck_stats.
// Вертится: решения через 5 тиков к игроку / от игрока по очереди, но не всегда каждое — поворот. Пропуски кучкуются
// по стоянкам («то медленнее, то быстрее», владелец): в части стоянок (≥ 4 поворотов) пропуск почти перед каждым
// поворотом к игроку или от игрока — дракон 9 из 59 (6 к / 3 от), лавовый 15 из 76 (11 / 4); в остальных случайный
// пропуск решения: дракон 58 из 591, лавовый 95 из 730
constexpr uint8_t MOB_SLOW_BEFORE_TOWARD = 1, MOB_SLOW_BEFORE_AWAY = 2;
struct MobStuckStats {
    float calm_share;                   // доля стоянок с замиранием
    std::vector<double> calm_turns;     // веса: 0, 1, 2, … поворотов до замирания
    float slow_share;                   // доля стоянок «медленно»
    float slow_before_toward;           // из них — пропуск перед поворотом к игроку
    float skip;                         // случайный пропуск решения в остальных
};
inline const MobStuckStats* mob_stuck_stats(uint16_t type) {
    static const MobStuckStats dragon{86.0f / 187.0f, {8, 25, 11, 9, 6, 0, 0, 2}, 9.0f / 59.0f, 6.0f / 9.0f, 58.0f / 591.0f};
    static const MobStuckStats lava{26.0f / 112.0f, {4, 10, 3, 4, 3, 2}, 15.0f / 76.0f, 11.0f / 15.0f, 95.0f / 730.0f};
    // Волк (mobs_csv_1793689056094, 100 с в углу 2 деревянных стен и 2 дверей, (12000, 29200)): замер 4 из 28 стоянок
    // (после 1 и 3 поворотов), медленно 4 из 18 (2 к / 2 от), пропуск 23 из 161 — владелец: «чаще останавливается
    // немного». Паук и лиса — как волк. TODO: сверить с оригиналом — паук, лиса в трапке не замерены
    static const MobStuckStats wolf{4.0f / 28.0f, {1, 0, 3}, 4.0f / 18.0f, 0.5f, 23.0f / 161.0f};
    // Остальные на суше (медведь и др.) — как медведи в трапке (mobs_csv_1793267240632, 3 медведя, ~30 с):
    // почти всё время к / от через 5 тиков, замер 2 из ~12 стоянок, пропуск ~4 %, медленного нет. Владелец: «точнее не
    // надо, ± то же самое»
    static const MobStuckStats land{2.0f / 12.0f, {8, 25, 11, 9, 6, 0, 0, 2}, 0.0f, 0.0f, 0.04f};
    switch (type) {
        // Мамонт (mobs_csv_1793705429689, 2 мин в углу 2 рейдитовых стен и 2 дверей, (11100, 29000)) — как дракон:
        // замер в 10 из 22 стоянок после 0–3 поворотов, к / от через 5 тиков, местами пропуски по 10–15 тиков
        case ITEM_DRAGON: case ITEM_MAMMOTH: return &dragon;
        case ITEM_LAVA_DRAGON: return &lava;
        case ITEM_WOLF: case ITEM_SPIDER: case ITEM_FOX: return &wolf;
        // Кракен (…594656260: 33 поворота подряд без пропуска) и пиранья — не замирают; пламя — своё (mob_toward_decisions)
        case ITEM_KRAKEN: case ITEM_PIRANHA: case ITEM_FLAME: return nullptr;
        default:               return &land;
    }
}
inline uint8_t mob_stuck_slow(uint16_t type) {
    const MobStuckStats* s = mob_stuck_stats(type);
    if (!s) return 0;
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    if (u(mob_rng()) >= s->slow_share) return 0;
    return u(mob_rng()) < s->slow_before_toward ? MOB_SLOW_BEFORE_TOWARD : MOB_SLOW_BEFORE_AWAY;
}
inline bool mob_stuck_skip(uint16_t type) {
    const MobStuckStats* s = mob_stuck_stats(type);
    return s && std::uniform_real_distribution<float>(0.0f, 1.0f)(mob_rng()) < s->skip;
}
// Трапка у края зоны (дракон прилетел домой в стены) — те же доли. Было «в двух постройках глубже 5 px — замирает в
// 80 %» по 3 стоянкам — владелец: «всегда останавливается, нет как в оригинале, что вечно крутится» (у нас дракон
// часто внутри двух построек — закрыли дверь на нём)
constexpr uint8_t MOB_NEVER_CALM = 255;
constexpr float MOB_LINE_JUMP   = 8.0f;     // короче — дрожь на месте, прямую не задаёт (самый короткий в логах 9)
constexpr float MOB_LINE_FREEZE = 0.0523f;  // sin 3°: игрок на прямой последнего прыжка (см. mob_next_jump, замер)
inline uint8_t mob_stuck_calm(uint16_t type) {
    const MobStuckStats* s = mob_stuck_stats(type);
    if (!s) return MOB_NEVER_CALM;
    if (std::uniform_real_distribution<float>(0.0f, 1.0f)(mob_rng()) >= s->calm_share) return MOB_NEVER_CALM;
    std::discrete_distribution<int> d(s->calm_turns.begin(), s->calm_turns.end());
    return static_cast<uint8_t>(d(mob_rng()));
}
inline float mob_stuck_same(uint16_t type) {
    switch (type) {
        case ITEM_DRAGON: case ITEM_MAMMOTH: return 0.36f;   // мамонт — как дракон (мало замеров на ходу)
        case ITEM_KRAKEN: case ITEM_PIRANHA: case ITEM_LAVA_DRAGON: case ITEM_FLAME: return 0.0f;
        default:          return 0.15f;   // медведь (и пока волк, паук, лиса)
    }
}
// Граница: прыжок за границу — MOB_RETRY_JUMP в случайную сторону не дальше MOB_BORDER_SPREAD от направления на
// игрока, обрезан вдоль луча на линии в MOB_BORDER_OUT за границей зоны. Лог оригинала («Волк у границы биома»): те
// прыжки в сторону, что ушли к игроку (−45…+17°), все кончились на вертикали в 99 px за точкой среза погони — длины
// 99 / cos угла до 1 px; оттуда «прыгнул прямо на меня под ~15°». Прыжки «прочь» владелец не хочет (новая обнова)
constexpr float MOB_BORDER_SPREAD = 45.0f * PI_2 / 360.0f;   // TODO: сверить с оригиналом — видели −45…+17°
constexpr float MOB_BORDER_OUT    = 99.0f;
constexpr float MOB_COLLISION       = 25.0f;     // как у игрока: об постройки и природу; игроков проходит
constexpr uint8_t MOB_HIT_ANGLE     = 63;        // ударили — смотрит влево (89°)
constexpr uint64_t EXPLORER_NOISE_MS = 10000;    // шапка исследователя: удар — 10 с мобы агрятся

// Ящик: выкинутое (ITEM_CRATE) или ящик смерти / моба (ITEM_DEAD_BOX)
struct Crate {
    uint16_t id = 0;
    uint16_t type = 0;                         // ITEM_CRATE / ITEM_DEAD_BOX
    float x = 0, y = 0;
    uint8_t angle = 0;                         // угол игрока, когда выкинул / умер
    int hp = 0;
    uint16_t skin = 0;                         // info: позиция в COSMETICS.CRATE
    uint64_t protect_until = 0;                // до этого удары только краснят
    uint64_t expire = 0;                       // когда пропадёт
    std::vector<std::pair<int, int>> items;    // (INV, сколько)
    bool mob = false;                          // ящик моба (мачете — ×2)
    uint8_t  owner_pid = 0;                    // чей (выкинул / умер); 0 — моба. Квесты «одному»: чужой — провал
    uint64_t owner_born = 0;                   // жизнь владельца (born_time): pid мог занять новый игрок
};
std::unordered_map<uint16_t, Crate> crates;               // id -> ящик
std::vector<std::pair<int, int>> island_tiles;             // клетки песка островов
std::vector<std::pair<uint16_t, uint64_t>> mob_respawns;   // (тип, когда появиться)
bool mobs_filled = false;                                  // первый раз заполнили карту
uint64_t next_mob_check = 0;

constexpr uint64_t MOB_CHECK_EVERY = 100;   // раз в 100 мс смотрим, кого пора выпустить (пингвин — через 300 мс)

std::mt19937& mob_rng() { static std::mt19937 rng(std::random_device{}()); return rng; }

// --- Лут сундука: вес, чем больше — тем чаще. Конфиг normal и vampire оригинала (у них одинаковый; прислал владелец, 2026-11-23,
// от того, у кого был доступ к конфигам, — данные ~40 дней назад, debug/normal_mode_and_vampire_chance.txt). Порядок и веса —
// как там; проценты в файле сходятся с весами (сумма 2975 и 4675). Имена — как в конфиге (tower, crab_helmet, warm_protection —
// алиасы в find_item_by_name). Чего у нас нет — find_item_by_name отбросит (сейчас всё есть) ---
struct LootLine { const char* name; int weight; };

const LootLine CHEST_LOOT[] = {
    {"wood_spike_door",39}, {"wood_door",39}, {"wall",39}, {"spike",39}, {"sword_wood",39}, {"wood_helmet",39},
    {"wood_spear",39}, {"wood_axe",39}, {"wood_shield",39}, {"shovel",39}, {"pick_wood",39}, {"penguin_feather",39},
    {"hawk_feather",39}, {"vulture_feather",39}, {"seed",39}, {"wheat_seed",39}, {"carrot_seed",39}, {"tomato_seed",39},
    {"pumpkin_seed",39}, {"garlic_seed",39}, {"thornbush_seed",39}, {"watermelon_seed",39}, {"aloe_vera_seed",39},
    {"fur",39}, {"fur_wolf",39}, {"fur_winter",39}, {"scales",39}, {"bread_oven",39}, {"workbench",39}, {"windmill",39},
    {"big_fire",39}, {"bridge",39}, {"totem",39}, {"chest",39}, {"tower",39}, {"sign",39}, {"roof",39}, {"plot",39},
    {"explorer_hat",39}, {"bottle_empty",39}, {"bucket_empty",39}, {"watering_can",39}, {"blue_cord",39}, {"lockpick",39},
    {"bandage",39}, {"ground",39}, {"lock",39}, {"paper",39}, {"claw",39}, {"sand",39}, {"wood_bow",39}, {"cake",39},
    {"cookie",39}, {"aloe_vera",39}, {"sandwich",39},

    {"stone_spike_door",25}, {"stone_door",25}, {"stone_wall",25}, {"stone_spike",25}, {"stone_helmet",25},
    {"stone_axe",25}, {"sword",25}, {"spear",25}, {"stone_bow",25}, {"hammer",25}, {"pick",25}, {"spanner",25},
    {"machete",25}, {"earmuffs",25}, {"peasant",25}, {"hood",25}, {"furnace",25}, {"well",25}, {"extractor_stone",25},
    {"stone_shield",25},

    {"gold_spike_door",10}, {"gold_door",10}, {"gold_spike",10}, {"gold_wall",10}, {"gold_helmet",10}, {"gold_spear",10},
    {"sword_gold",10}, {"gold_axe",10}, {"gold_bow",10}, {"hammer_gold",10}, {"shovel_gold",10}, {"pick_gold",10},
    {"pirate_hat",10}, {"turban1",10}, {"book",10}, {"extractor_gold",10}, {"gold_shield",10}, {"crab_helmet",10},
    {"crab_spear",10},

    {"diamond_spike_door",5}, {"diamond_door",5}, {"diamond_wall",5}, {"diamond_spike",5}, {"diamond_helmet",5},
    {"diamond_spear",5}, {"sword_diamond",5}, {"diamond_axe",5}, {"diamond_bow",5}, {"hammer_diamond",5},
    {"shovel_diamond",5}, {"pick_diamond",5}, {"resurrection",5}, {"bed",5}, {"diving_mask",5}, {"coat",5}, {"boat",5},
    {"sled",5}, {"extractor_diamond",5}, {"diamond_shield",5}, {"saddle",5}, {"warm_protection",5},

    {"extractor_reidite",1}, {"reidite_spike_door",1}, {"reidite_door",1}, {"reidite_spike",1}, {"reidite_wall",1},
    {"hammer_reidite",1}, {"pick_reidite",1}, {"shovel_reidite",1}, {"reidite_shield",1}, {"amethyst_spike_door",1},
    {"amethyst_door",1}, {"amethyst_spike",1}, {"amethyst_wall",1}, {"amethyst_helmet",1}, {"amethyst_spear",1},
    {"sword_amethyst",1}, {"amethyst_axe",1}, {"amethyst_bow",1}, {"hammer_amethyst",1}, {"pick_amethyst",1},
    {"shovel_amethyst",1}, {"super_diving_suit",1}, {"turban2",1}, {"scarf",1}, {"super_hammer",1}, {"kraken_skin",1},
    {"extractor_amethyst",1}, {"amethyst_shield",1}, {"fur_hat",1}, {"plane",1},
};

// С оранжевой короной. Как в конфиге оригинала, кроме одного: amethyst_axe там дважды (вес 8) — баг, второй убран (владелец,
// 2026-11-23; сумма 4671 вместо 4675). amethyst_bow — 1, хотя у всей ступени 4: так и надо, лук делается намного дороже (владелец)
const LootLine CHEST_LOOT_CROWN[] = {
    {"wood_spike_door",46}, {"wood_door",46}, {"wall",46}, {"spike",46}, {"sword_wood",46}, {"wood_helmet",46},
    {"wood_spear",46}, {"wood_axe",46}, {"wood_shield",46}, {"shovel",46}, {"pick_wood",46}, {"penguin_feather",46},
    {"hawk_feather",46}, {"vulture_feather",46}, {"seed",46}, {"wheat_seed",46}, {"carrot_seed",46}, {"tomato_seed",46},
    {"pumpkin_seed",46}, {"garlic_seed",46}, {"thornbush_seed",46}, {"watermelon_seed",46}, {"aloe_vera_seed",46},
    {"fur",46}, {"fur_wolf",46}, {"fur_winter",46}, {"scales",46}, {"bread_oven",46}, {"workbench",46}, {"windmill",46},
    {"big_fire",46}, {"bridge",46}, {"totem",46}, {"chest",46}, {"tower",46}, {"sign",46}, {"roof",46}, {"plot",46},
    {"explorer_hat",46}, {"bottle_empty",46}, {"bucket_empty",46}, {"watering_can",46}, {"blue_cord",46}, {"lockpick",46},
    {"bandage",46}, {"ground",46}, {"lock",46}, {"paper",46}, {"claw",46}, {"sand",46}, {"wood_bow",46}, {"cake",46},
    {"cookie",46}, {"aloe_vera",46}, {"sandwich",46},

    {"gold_spike_door",40}, {"gold_door",40}, {"gold_wall",40}, {"gold_spike",40}, {"gold_helmet",40}, {"gold_spear",40},
    {"sword_gold",40}, {"gold_axe",40}, {"gold_bow",40}, {"stone_spike_door",40}, {"stone_door",40}, {"stone_wall",40},
    {"stone_spike",40}, {"stone_helmet",40}, {"spear",40}, {"sword",40}, {"stone_axe",40}, {"stone_bow",40},
    {"hammer_gold",40}, {"pick_gold",40}, {"shovel_gold",40}, {"hammer",40}, {"pick",40}, {"spanner",40}, {"machete",40},
    {"book",40}, {"pirate_hat",40}, {"earmuffs",40}, {"peasant",40}, {"turban1",40}, {"hood",40}, {"furnace",40},
    {"well",40}, {"extractor_stone",40}, {"extractor_gold",40}, {"stone_shield",40}, {"gold_shield",40}, {"crab_helmet",40},
    {"crab_spear",40},

    {"diamond_spike_door",20}, {"diamond_door",20}, {"diamond_wall",20}, {"diamond_spike",20}, {"diamond_spear",20},
    {"sword_diamond",20}, {"diamond_axe",20}, {"diamond_bow",20}, {"hammer_diamond",20}, {"shovel_diamond",20},
    {"pick_diamond",20}, {"diamond_helmet",20}, {"resurrection",20}, {"bed",20}, {"diving_mask",20}, {"coat",20},
    {"boat",20}, {"sled",20}, {"extractor_diamond",20}, {"diamond_shield",20}, {"saddle",20}, {"warm_protection",20},

    {"extractor_reidite",4}, {"reidite_spike_door",4}, {"reidite_door",4}, {"reidite_spike",4}, {"reidite_wall",4},
    {"hammer_reidite",4}, {"pick_reidite",4}, {"shovel_reidite",4}, {"reidite_shield",4}, {"amethyst_spike_door",4},
    {"amethyst_door",4}, {"amethyst_spike",4}, {"amethyst_wall",4}, {"amethyst_helmet",4}, {"amethyst_spear",4},
    {"sword_amethyst",4}, {"amethyst_axe",4},

    {"amethyst_bow",1},

    {"hammer_amethyst",4}, {"pick_amethyst",4}, {"shovel_amethyst",4}, {"super_diving_suit",4}, {"turban2",4}, {"scarf",4},
    {"super_hammer",4}, {"kraken_skin",4}, {"extractor_amethyst",4}, {"amethyst_shield",4},
    {"fur_hat",4}, {"plane",4},

    {"sword_pirate",2}, {"emerald_machine",2}, {"reidite_helmet",2}, {"reidite_spear",2}, {"sword_reidite",2},
    {"reidite_axe",2}, {"reidite_bow",2},

    {"dragon_orb",1}, {"dragon_cube",1}, {"lava_orb",1}, {"lava_cube",1}, {"gemme_green",1}, {"gemme_blue",1},
    {"special_fur",1}, {"special_fur_2",1}, {"pilot_glasses",1}, {"pitchfork_part",1},
};

// --- Sea farm (владелец, 2026-11-24). Конфига нет — таблица по логам владельца (docs/tools/loot_logger.js, debug/loot_1795541404580
// … loot_1795551645459: 170 сундуков без короны, 265 в короне). Без короны ступени normal сошлись (39 / 25 / 10 / 5 / 1 — выпало
// 125 / 21 / 8 / 6 / 3 при ожидаемых 122 / 24 / 8 / 6 / 2), поэтому основа — таблицы normal, и в них:
// - нет ни одного топора, лука, кроме деревянного, шлема и копья краба, мачете, лейки, семечка алоэ — за 435 сундуков ни разу (топоров
//   ждали 13, луков 8, краба 6; у оригинала в sea farm топоры и семечко алоэ не крафтятся, краб — из изумрудов). Аметистовые топор и
//   лук, рейдитовые топор и лук (в короне) убраны по тому же правилу — их и в normal почти нет, не проверить;
// - экстракторы — все пять одинаково редкие, как рейдитовый в normal (владелец: «у всех шанс одинаковый»; каменных и золотых ждали
//   6–7, не было ни одного, алмазный — 1 в короне);
// - изумруд: 7 из 170 без короны (4.1 %) — вес 117 = 3 × 39; в короне 7 из 265 (2.6 %) — 90 = 3 × 30;
// - аквамариновые меч, копьё, шлем и изумрудный меч — ни разу; владелец: «падают пару раз за многочасовую игру», аквамарин всего
//   ~0.3 % — по 3 (0.1 % каждый); в короне по 4 — тот же процент (с весом 12, как у редких ступеней короны, за 265 сундуков ждали
//   бы 3, не выпало ни одного). TODO: сверить с оригиналом — точных шансов нет;
// - пиратская сабля (нужна на изумрудный меч) — и без короны, явно чаще аквамарина (владелец): 10, как золотая ступень (0.35 %),
//   в короне 20 (0.5 %; в логах — 1 из 265 в короне). TODO: сверить с оригиналом.
// Корона — не как в normal: вещей первой ступени меньше (0.88 % на вещь против 1.2 % у каменных и золотых, у которых 40), поэтому
// первая ступень 30, а не 46; остальное — корона normal (алмазные — 0.70 % на вещь, 20 — сходится). Эффект «Lucky» оригинала (лучшая
// из двух) сдвиг не объясняет: в сессии, где он висел почти всё время, вещей первой ступени выпало больше (49 %), чем без него (40 %).
const LootLine CHEST_LOOT_SEAFARM[] = {
    {"wood_spike_door",39}, {"wood_door",39}, {"wall",39}, {"spike",39}, {"sword_wood",39}, {"wood_helmet",39},
    {"wood_spear",39}, {"wood_shield",39}, {"shovel",39}, {"pick_wood",39}, {"penguin_feather",39},
    {"hawk_feather",39}, {"vulture_feather",39}, {"seed",39}, {"wheat_seed",39}, {"carrot_seed",39}, {"tomato_seed",39},
    {"pumpkin_seed",39}, {"garlic_seed",39}, {"thornbush_seed",39}, {"watermelon_seed",39},
    {"fur",39}, {"fur_wolf",39}, {"fur_winter",39}, {"scales",39}, {"bread_oven",39}, {"workbench",39}, {"windmill",39},
    {"big_fire",39}, {"bridge",39}, {"totem",39}, {"chest",39}, {"tower",39}, {"sign",39}, {"roof",39}, {"plot",39},
    {"explorer_hat",39}, {"bottle_empty",39}, {"bucket_empty",39}, {"blue_cord",39}, {"lockpick",39},
    {"bandage",39}, {"ground",39}, {"lock",39}, {"paper",39}, {"claw",39}, {"sand",39}, {"wood_bow",39}, {"cake",39},
    {"cookie",39}, {"aloe_vera",39}, {"sandwich",39},

    {"emerald",117},

    {"stone_spike_door",25}, {"stone_door",25}, {"stone_wall",25}, {"stone_spike",25}, {"stone_helmet",25},
    {"sword",25}, {"spear",25}, {"hammer",25}, {"pick",25}, {"spanner",25},
    {"earmuffs",25}, {"peasant",25}, {"hood",25}, {"furnace",25}, {"well",25}, {"stone_shield",25},

    {"gold_spike_door",10}, {"gold_door",10}, {"gold_spike",10}, {"gold_wall",10}, {"gold_helmet",10}, {"gold_spear",10},
    {"sword_gold",10}, {"hammer_gold",10}, {"shovel_gold",10}, {"pick_gold",10},
    {"pirate_hat",10}, {"turban1",10}, {"book",10}, {"gold_shield",10},

    {"diamond_spike_door",5}, {"diamond_door",5}, {"diamond_wall",5}, {"diamond_spike",5}, {"diamond_helmet",5},
    {"diamond_spear",5}, {"sword_diamond",5}, {"hammer_diamond",5},
    {"shovel_diamond",5}, {"pick_diamond",5}, {"resurrection",5}, {"bed",5}, {"diving_mask",5}, {"coat",5}, {"boat",5},
    {"sled",5}, {"diamond_shield",5}, {"saddle",5}, {"warm_protection",5},

    {"sword_pirate",10},

    {"aquamarine_sword",3}, {"aquamarine_spear",3}, {"aquamarine_helmet",3}, {"emerald_sword",3},

    {"extractor_stone",1}, {"extractor_gold",1}, {"extractor_diamond",1}, {"extractor_amethyst",1}, {"extractor_reidite",1},
    {"reidite_spike_door",1}, {"reidite_door",1}, {"reidite_spike",1}, {"reidite_wall",1},
    {"hammer_reidite",1}, {"pick_reidite",1}, {"shovel_reidite",1}, {"reidite_shield",1}, {"amethyst_spike_door",1},
    {"amethyst_door",1}, {"amethyst_spike",1}, {"amethyst_wall",1}, {"amethyst_helmet",1}, {"amethyst_spear",1},
    {"sword_amethyst",1}, {"hammer_amethyst",1}, {"pick_amethyst",1},
    {"shovel_amethyst",1}, {"super_diving_suit",1}, {"turban2",1}, {"scarf",1}, {"super_hammer",1}, {"kraken_skin",1},
    {"amethyst_shield",1}, {"fur_hat",1}, {"plane",1},
};

const LootLine CHEST_LOOT_SEAFARM_CROWN[] = {
    {"wood_spike_door",30}, {"wood_door",30}, {"wall",30}, {"spike",30}, {"sword_wood",30}, {"wood_helmet",30},
    {"wood_spear",30}, {"wood_shield",30}, {"shovel",30}, {"pick_wood",30}, {"penguin_feather",30},
    {"hawk_feather",30}, {"vulture_feather",30}, {"seed",30}, {"wheat_seed",30}, {"carrot_seed",30}, {"tomato_seed",30},
    {"pumpkin_seed",30}, {"garlic_seed",30}, {"thornbush_seed",30}, {"watermelon_seed",30},
    {"fur",30}, {"fur_wolf",30}, {"fur_winter",30}, {"scales",30}, {"bread_oven",30}, {"workbench",30}, {"windmill",30},
    {"big_fire",30}, {"bridge",30}, {"totem",30}, {"chest",30}, {"tower",30}, {"sign",30}, {"roof",30}, {"plot",30},
    {"explorer_hat",30}, {"bottle_empty",30}, {"bucket_empty",30}, {"blue_cord",30}, {"lockpick",30},
    {"bandage",30}, {"ground",30}, {"lock",30}, {"paper",30}, {"claw",30}, {"sand",30}, {"wood_bow",30}, {"cake",30},
    {"cookie",30}, {"aloe_vera",30}, {"sandwich",30},

    {"emerald",90},

    {"gold_spike_door",40}, {"gold_door",40}, {"gold_wall",40}, {"gold_spike",40}, {"gold_helmet",40}, {"gold_spear",40},
    {"sword_gold",40}, {"stone_spike_door",40}, {"stone_door",40}, {"stone_wall",40},
    {"stone_spike",40}, {"stone_helmet",40}, {"spear",40}, {"sword",40},
    {"hammer_gold",40}, {"pick_gold",40}, {"shovel_gold",40}, {"hammer",40}, {"pick",40}, {"spanner",40},
    {"book",40}, {"pirate_hat",40}, {"earmuffs",40}, {"peasant",40}, {"turban1",40}, {"hood",40}, {"furnace",40},
    {"well",40}, {"stone_shield",40}, {"gold_shield",40},

    {"diamond_spike_door",20}, {"diamond_door",20}, {"diamond_wall",20}, {"diamond_spike",20}, {"diamond_spear",20},
    {"sword_diamond",20}, {"hammer_diamond",20}, {"shovel_diamond",20},
    {"pick_diamond",20}, {"diamond_helmet",20}, {"resurrection",20}, {"bed",20}, {"diving_mask",20}, {"coat",20},
    {"boat",20}, {"sled",20}, {"diamond_shield",20}, {"saddle",20}, {"warm_protection",20},

    {"sword_pirate",20},

    {"aquamarine_sword",4}, {"aquamarine_spear",4}, {"aquamarine_helmet",4}, {"emerald_sword",4},

    {"extractor_stone",4}, {"extractor_gold",4}, {"extractor_diamond",4}, {"extractor_amethyst",4}, {"extractor_reidite",4},
    {"reidite_spike_door",4}, {"reidite_door",4}, {"reidite_spike",4}, {"reidite_wall",4},
    {"hammer_reidite",4}, {"pick_reidite",4}, {"shovel_reidite",4}, {"reidite_shield",4}, {"amethyst_spike_door",4},
    {"amethyst_door",4}, {"amethyst_spike",4}, {"amethyst_wall",4}, {"amethyst_helmet",4}, {"amethyst_spear",4},
    {"sword_amethyst",4}, {"hammer_amethyst",4}, {"pick_amethyst",4}, {"shovel_amethyst",4}, {"super_diving_suit",4},
    {"turban2",4}, {"scarf",4}, {"super_hammer",4}, {"kraken_skin",4}, {"amethyst_shield",4},
    {"fur_hat",4}, {"plane",4},

    {"emerald_machine",2}, {"reidite_helmet",2}, {"reidite_spear",2}, {"sword_reidite",2},

    {"dragon_orb",1}, {"dragon_cube",1}, {"lava_orb",1}, {"lava_cube",1}, {"gemme_green",1}, {"gemme_blue",1},
    {"special_fur",1}, {"special_fur_2",1}, {"pilot_glasses",1}, {"pitchfork_part",1},
};

// Таблица с уже найденными id предметов (имена, которых нет в твоём клиенте, выкинуты)
struct LootTable { std::vector<std::pair<int, int>> lines; int total = 0; };   // (INV, вес)

template <size_t N>
LootTable build_loot(const LootLine (&src)[N], const char* title) {
    LootTable t;
    std::string missing;
    for (const auto& l : src) {
        const int item = find_item_by_name(l.name);
        if (item < 0) { missing += std::string(" ") + l.name; continue; }
        t.lines.push_back({item, l.weight});
        t.total += l.weight;
    }
    std::cout << LOG_INFO << title << ": " << t.lines.size() << " items, total weight " << t.total;
    if (!missing.empty()) std::cout << " (no such items:" << missing << ")";
    std::cout << std::endl;
    return t;
}

// Один общий тик — одна вещь на таблицу (владелец, 2026-11-30, оригинал: сломал два сундука одним ударом — выпало одно и то
// же дважды, по очереди — разное; «шанс как будто к времени или тику привязан»). Удар — только на общем тике, поэтому
// сундуки одного удара всегда на одном тике. С короной и без — свои таблицы, свои броски.
// TODO: сверить с оригиналом — два разных игрока ломают сундуки на одном тике (у нас тоже одна вещь; не мерили)
int roll_chest_loot(bool crown) {
    static const LootTable normal = seafarm_mode() ? build_loot(CHEST_LOOT_SEAFARM, "Chest loot (sea farm)")
                                                   : build_loot(CHEST_LOOT, "Chest loot");
    static const LootTable with_crown = seafarm_mode() ? build_loot(CHEST_LOOT_SEAFARM_CROWN, "Chest loot (sea farm, orange crown)")
                                                       : build_loot(CHEST_LOOT_CROWN, "Chest loot (orange crown)");
    static uint64_t rolled_tick[2] = {std::numeric_limits<uint64_t>::max(), std::numeric_limits<uint64_t>::max()};
    static int rolled_item[2] = {-1, -1};
    const int k = crown ? 1 : 0;
    if (rolled_tick[k] == g_tick) return rolled_item[k];
    const LootTable& t = crown ? with_crown : normal;
    int item = -1;
    if (t.total > 0) {
        int r = std::uniform_int_distribution<int>(0, t.total - 1)(mob_rng());
        for (const auto& [id, w] : t.lines) {
            if (r < w) { item = id; break; }
            r -= w;
        }
    }
    rolled_tick[k] = g_tick;
    rolled_item[k] = item;
    return item;
}

// --- Юнит моба ---
UnitData make_mob_unit(const Mob& m) {
    UnitData unit;
    unit.pid = 0;
    unit.angle = m.angle;
    unit.action = 0;
    unit.type = m.type;
    unit.x = static_cast<uint16_t>(m.tx);
    unit.y = static_cast<uint16_t>(m.ty);
    unit.id = m.id;
    unit.info = m.angry ? 1 : 0;   // у волка 0 всегда, даже в погоне (замер); 1 «злой» — у тех, кто злится от удара (краб)
    unit.extra = 0;
    // Ястреб и гриф: клиент, увидев юнит впервые, ставит его в (info, extra) и оттуда летит к цели (world.js: this.x = info,
    // this.y = extra) — поэтому оригинал шлёт в info x, где птица сейчас (в прыжке — на пути, на ударе — тоже; у ястреба
    // младший бит — злость: прыжок из 11713 — info 11712, удар через 600 мс полёта из 11422 в 11113 — 11380), в extra — y.
    // Новому оригинал шлёт 0 и 0 — птица летит из угла карты (владелец: «спавнятся с 0 0») — не повторяем, шлём всегда.
    // Было extra = 0 — гриф в пустыне появлялся на y 0 и летел минуту (владелец: «не вижу грифов»)
    if (m.type == ITEM_HAWK || m.type == ITEM_VULTURE) {
        float px, py;
        mob_pos(m, get_time_ms(), px, py);
        const int ix = static_cast<int>(px);
        unit.info = static_cast<uint16_t>(m.type == ITEM_HAWK ? ((ix & 0xFFFE) | (m.angry ? 1 : 0)) : ix);
        unit.extra = static_cast<uint16_t>(static_cast<int>(py));
    }
    if (m.type == ITEM_SAND_WORM) unit.info = m.out ? 1 : 0;   // draw_sand_worm: 1 — вылез, 0 — под землёй (след песка)
    unit.speed = m.speed ? m.speed : static_cast<uint16_t>(std::lround(mob_base_speed(m.type) * 1000.0f));
    return unit;
}

// Удар по юниту: запись в общий [13, 0] кадра — id u16, pid, угол | звук

// Удар по юниту (моб, сундук): запись [13] — уйдёт тем, у кого этот юнит есть
inline void queue_unit_hit(uint8_t pid, uint16_t id, uint8_t attack_angle) {
    outbox.builds.push_back({static_cast<uint32_t>(pid) * MAX_UNITS + id,
                             {static_cast<uint8_t>(id & 0xFF), static_cast<uint8_t>(id >> 8),
                              pid, static_cast<uint8_t>((attack_angle & 0xFE) | 1)}});
}

// id для pid 0: ягоды заняли 1..next_nature_unit_id-1, мобы и ящики берут дальше
// Смерть моба (оригинал, debug/mobdeath_1795137764132.txt — 5 волков из 5): вместе с твоим ATTACK приходит ящик (ещё не
// красный), а на следующем тике (~60 мс) — DELETE моба и ящик с HURT. ATTACK — тиком после удара, поэтому ящик — на
// HIT_SHOW_TICKS, DELETE и красный ящик — на HIT_EFFECT_TICKS (update_pending_mob_deaths). Стрелой: ящик сразу, DELETE —
// на следующем тике (у снаряда попадание — на своём тике). Моб из mobs убирается сразу. Пока DELETE не ушёл, id моба не
// отдаём новым (иначе ящик с тем же uid у клиента стал бы этим мобом, а отложенный DELETE стёр бы ящик)
constexpr int MOB_CRATE_LATER = -2;   // ящик ещё не появился (появится на crate_tick)
struct PendingMobDeath {
    UnitData del;
    uint16_t type; float x, y; uint8_t angle;   // откуда ящик
    int crate;             // id ящика; -1 — без ящика; MOB_CRATE_LATER — ещё не появился
    uint64_t crate_tick;   // когда появится ящик (g_tick)
    uint64_t due;          // когда DELETE моба и красный ящик (g_tick)
};
std::vector<PendingMobDeath> pending_mob_deaths;
std::unordered_set<uint16_t> dying_mob_ids;

int free_mob_id() {
    for (uint32_t id = next_nature_unit_id; id < MAX_NATURE_UNIT_ID; id++) {
        const uint16_t i = static_cast<uint16_t>(id);
        if (!mobs.count(i) && !crates.count(i) && !dying_mob_ids.count(i)) return static_cast<int>(id);
    }
    return -1;
}

// Все клетки песка островов — один раз после загрузки карты
void collect_island_tiles() {
    island_tiles.clear();
    for (int cx = 0; cx < WORLD_CHUNKS_W; cx++)
        for (int cy = 0; cy < WORLD_CHUNKS_H; cy++)
            if (sand_grid[cx][cy]) island_tiles.push_back({cx, cy});
    std::cout << LOG_INFO << "Island sand tiles: " << island_tiles.size() << std::endl;
}

// Можно ли поставить сундук на клетку:
//  - на этой клетке ещё нет сундука (рядом — можно, хоть 3 подряд);
//  - на ней и на 8 клетках вокруг нет построек игроков (мост, крыша и любые другие);
//  - природа не мешает: в камне, пальме, кусте — можно
bool chest_spot_free(int cx, int cy) {
    for (int i = -1; i <= 1; i++)
        for (int j = -1; j <= 1; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            if (bridge_grid[nx][ny]) return false;
            for (const auto& o : map_grid[nx][ny])
                if (o.is_building) return false;
        }
    for (const auto& [id, m] : mobs)
        if (static_cast<int>(m.x / 100.0f) == cx && static_cast<int>(m.y / 100.0f) == cy) return false;
    return true;
}

// Где моб может стоять в своём биоме. Замер (mobs_csv_1793146469712.txt, лес x 103 y 278, 23 × 21 клеток = x 10300…12600,
// y 27800…29900, 45 волков): x до 12600 ровно (x2), y от 28000 (y1 + 200), y до 29699 (4 раза, 29700 — ни разу).
// Слева не дошли (меньше 10539 не было) — оставлено как у is_in_biome. TODO: сверить с оригиналом — левая граница
// Драконий биом (type 5): пачка mobs_csv_1793437840127.txt (50 драконов, 578 прыжков, тот же тестовый биом
// 10300…12600 × 27800…29900): бродя — x до 12680 ровно (x2 + 80, упирались много раз), y до 29699; возвраты в зону —
// на x 12680 (7 раз) и на y 28050 (y1 + 250, 5 раз). Владелец: зона не шире, просто драконам в тесте разрешено
// выходить из биома (как в обычной игре). Но это срез, а не прыжки наружу: бродячие цели встают ровно на 12680.
// Лавовый дракон (mobs_csv_1793513609004.txt, тот же тестовый биом) — та же зона. Владелец: все замеры в одном биоме
// (x 103 y 278, 23 × 21), лавовый в игре живёт в лаве. Волки там же — 12600 / 28000, драконы — 12680 / 28050, поэтому
// зона — по виду моба, не по типу биома. Пламя (mobs_csv_1793518356154.txt, тот же биом) — тоже 12680 / 28050, хотя
// из зоны не улетает и домой не летит. TODO: сверить с оригиналом — левая граница; дракончики, остальные мобы лавы
struct MobBounds { float x1, y1, x2, y2; };
inline bool mob_wide_zone(uint16_t type) {
    return type == ITEM_DRAGON || type == ITEM_LAVA_DRAGON || type == ITEM_FLAME
        || type == ITEM_RABBIT    // кролик (mobs_csv_1793718621690, 984 прыжка): x до 12680, y 28050…29699
        || type == ITEM_PENGUIN   // пингвин (…725014905, 1783 прыжка) — так же
        || type == ITEM_BOAR      // кабан (…794050747273, 1016 прыжков): x 10341…12678, y 28050…29698
        || type == ITEM_BABY_MAMMOTH   // маленький мамонт (…794053273080): x 10331…12679, y 28051…29690
        || type == ITEM_GOLDEN_HEN     // несушка (…794058393178, 1386 прыжков): до x 12678; y 28050…29699; слева 10341
        || type == ITEM_BABY_DRAGON    // зимний дракончик (…794071360677, 1624 прыжка): x 10386…12677, y 28050…29692
        || type == ITEM_BABY_LAVA      // лавовый дракончик (…794142791735, 2028 прыжков): x 10330…12675, y 28051…29697
        || type == ITEM_HAWK           // ястреб (…794150759015 + 3 лога, 1097 прыжков): x 10331…12679, y 28050…29699
        || type == ITEM_VULTURE        // гриф (…794161452271, …160423703, 735 прыжков): x 10330…12680, y 28050…29700
        || type == ITEM_SAND_WORM;     // червь (…794162638457, 1776 прыжков): x 10330…12680, y 28050…29699
}
// Пляж (краб): песок у леса — полосы шириной BEACH_WIDTH вдоль сторон с пляжем (маска v), как is_in_sand. Зона —
// прямоугольник песка из is_in_sand (со всеми пляжами это и есть «широкая» зона: x2 + 80, y1 + 250), внутри неё лес —
// срез по оси на ближайшую полосу (beach_clamp). В тесте владельца (mobs_csv_1793735794508, все мобы в одном биоме,
// 806 прыжков) крабы ходили по всему биому: x до 12677, y 28050…29699 — «широкая» зона. TODO: сверить с оригиналом —
// краб на настоящем пляже (полоса, внутрь леса не заходит?)
inline bool mob_beach(uint16_t type) { return get_mob_habitat(type) == HAB_BEACH; }
constexpr float BEACH_WIDTH = 320.0f;
inline bool on_beach_strip(const BiomeRect& b, const MobBounds& r, float x, float y) {
    return ((b.v & 4) && x - r.x1 <= BEACH_WIDTH) || ((b.v & 1) && y - r.y1 <= BEACH_WIDTH)
        || ((b.v & 8) && r.x2 - x <= BEACH_WIDTH) || ((b.v & 2) && r.y2 - y <= BEACH_WIDTH);
}
inline void beach_clamp(const BiomeRect& b, const MobBounds& r, float& x, float& y) {
    if (on_beach_strip(b, r, x, y)) return;
    float best = 1e9f, nx = x, ny = y;
    auto take = [&](float cx, float cy) {
        const float d = std::fabs(cx - x) + std::fabs(cy - y);
        if (d < best) { best = d; nx = cx; ny = cy; }
    };
    if (b.v & 4) take(r.x1 + BEACH_WIDTH, y);
    if (b.v & 1) take(x, r.y1 + BEACH_WIDTH);
    if (b.v & 8) take(r.x2 - BEACH_WIDTH, y);
    if (b.v & 2) take(x, r.y2 - BEACH_WIDTH);
    x = nx; y = ny;
}

inline MobBounds mob_bounds(const BiomeRect& b, uint16_t type) {
    if (mob_beach(type))
        return {b.x1 + 30.0f + ((b.v & 4) ? 0.0f : 150.0f), b.y1 + 250.0f + ((b.v & 1) ? 0.0f : 150.0f),
                b.x2 + 80.0f - ((b.v & 8) ? 0.0f : 200.0f), b.y2 - 200.0f - ((b.v & 2) ? 0.0f : 200.0f)};
    if (mob_wide_zone(type)) return {b.x1 + 30.0f, b.y1 + 250.0f, b.x2 + 80.0f, b.y2 - 201.0f};
    return {b.x1 + 30.0f, b.y1 + 200.0f, b.x2, b.y2 - 201.0f};
}

// Золотая несушка (владелец, 2026-11-22, как в оригинале): живёт в лете, зиме, лаве и пустыне. Появляется в одном из
// четырёх с равным шансом (spawn_roaming_mob, не по площади). Бродит по родному биому и по тем своим, что с ним
// соприкасаются, — между ними нет чужого биома (на карте normal — лес и зима): mob_zone. Вне зоны (увели) родным
// становится ближайший из четырёх — где отпустили, хоть на воде, хоть в другом своём биоме, туда и идёт шагами (mob_rehome).
// Новая вкладка Mobs редактора (шансы спавна по биомам, «Roams») — настройки частных серверов, у Starve.io там 100 % — не делаем
inline bool mob_multi_home(uint16_t type) { return type == ITEM_GOLDEN_HEN; }
inline bool biome_fits(uint16_t habitat, const BiomeRect& b);

// Зона моба — индексы biomes: родной и (у несушки) её биомы, соприкасающиеся с ним зоной (mob_bounds), цепочкой
std::vector<int> mob_zone(int biome, uint16_t type) {
    std::vector<int> zone{biome};
    if (!mob_multi_home(type)) return zone;
    const uint16_t hab = get_mob_habitat(type);
    for (size_t k = 0; k < zone.size(); k++) {
        const MobBounds a = mob_bounds(biomes[zone[k]], type);
        for (int i = 0; i < static_cast<int>(biomes.size()); i++) {
            if (std::find(zone.begin(), zone.end(), i) != zone.end() || !biome_fits(hab, biomes[i])) continue;
            const MobBounds b = mob_bounds(biomes[i], type);
            if (b.x2 <= b.x1 || b.y2 <= b.y1) continue;
            if (a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2) zone.push_back(i);
        }
    }
    return zone;
}

inline bool in_one_mob_bounds(int biome, uint16_t type, float x, float y) {
    const MobBounds r = mob_bounds(biomes[biome], type);
    if (mob_beach(type) && !on_beach_strip(biomes[biome], r, x, y)) return false;
    return x >= r.x1 && x <= r.x2 && y >= r.y1 && y <= r.y2;
}

inline bool in_mob_bounds(int biome, uint16_t type, float x, float y) {
    if (biome < 0 || biome >= static_cast<int>(biomes.size())) return true;
    if (mob_multi_home(type)) {
        for (int i : mob_zone(biome, type))
            if (in_one_mob_bounds(i, type, x, y)) return true;
        return false;
    }
    return in_one_mob_bounds(biome, type, x, y);
}

// Цель за границей биома — срез по оси, как у края карты (замер)
inline void clamp_to_one_mob_bounds(int biome, uint16_t type, float& x, float& y) {
    const MobBounds r = mob_bounds(biomes[biome], type);
    x = std::clamp(x, r.x1, r.x2);
    y = std::clamp(y, r.y1, r.y2);
    if (mob_beach(type)) beach_clamp(biomes[biome], r, x, y);
}

inline void clamp_to_mob_bounds(int biome, uint16_t type, float& x, float& y) {
    if (biome < 0 || biome >= static_cast<int>(biomes.size())) return;
    if (mob_multi_home(type)) {   // зона из нескольких биомов — срез к ближайшему из них
        float bx = x, by = y, best = -1.0f;
        for (int i : mob_zone(biome, type)) {
            float cx = x, cy = y;
            clamp_to_one_mob_bounds(i, type, cx, cy);
            const float d = (cx - x) * (cx - x) + (cy - y) * (cy - y);
            if (best < 0.0f || d < best) { best = d; bx = cx; by = cy; }
        }
        x = bx; y = by;
        return;
    }
    clamp_to_one_mob_bounds(biome, type, x, y);
}

// Несушка вне своей зоны: родным становится ближайший из её биомов (в погоне — тоже, на погоню это не влияет:
// за игроком она из зоны уходит; отпустили — идёт к ближайшему от того места)
void mob_rehome(Mob& m, float x, float y) {
    if (!mob_multi_home(m.type) || in_mob_bounds(m.biome, m.type, x, y)) return;
    const uint16_t hab = get_mob_habitat(m.type);
    float best = -1.0f;
    for (int i = 0; i < static_cast<int>(biomes.size()); i++) {
        if (!biome_fits(hab, biomes[i])) continue;
        const MobBounds r = mob_bounds(biomes[i], m.type);
        if (r.x2 <= r.x1 || r.y2 <= r.y1) continue;
        const float cx = std::clamp(x, r.x1, r.x2), cy = std::clamp(y, r.y1, r.y2);
        const float d = (cx - x) * (cx - x) + (cy - y) * (cy - y);
        if (best < 0.0f || d < best) { best = d; m.biome = i; }
    }
}

// Свободна ли точка для моба: нет коллизии ближе её радиуса + 25
bool mob_spot_free(float x, float y) {
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    const int scan = static_cast<int>(std::ceil((MAX_COL_RADIUS + MOB_COLLISION) / CHUNK_SIZE));
    for (int i = -scan; i <= scan; i++)
        for (int j = -scan; j <= scan; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            for (const auto& o : map_grid[nx][ny]) {
                if (o.col_radius <= 0.0f) continue;
                const float r = o.col_radius + MOB_COLLISION, dx = o.x - x, dy = o.y - y;
                if (dx * dx + dy * dy < r * r) return false;
            }
        }
    return true;
}

// Место спавна ходячего / морского моба: в клетке (cx, cy) и ±2 вокруг нет природы с коллизией и построек игроков
// (владелец: 2 паука появились в деревьях (9479, 15439), (9596, 15447) и застряли — «2 клетки от каждой природы и
// постройки»). По карте мест хватает: пещера дракона 207 клеток, лес 4370, зима 5485, лава 4317, пустыня 6503
bool mob_area_clear(int cx, int cy) {
    for (int i = -2; i <= 2; i++)
        for (int j = -2; j <= 2; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) return false;
            if (bridge_grid[nx][ny]) return false;
            for (const auto& o : map_grid[nx][ny])
                if (o.is_building || o.col_radius > 0.0f) return false;
        }
    return true;
}

// Куда долетит прыжок из (x0, y0) в (x1, y1). Коллизия моба 25, как у игрока. Возвращает true, если упёрся.
// - Во что не влез — твёрдое: прыжок по прямой до упора, без скольжения (замер: волк упирается в стену).
// - В чём уже стоит (дверь закрыли на нём): центр впереди по ходу прыжка — летит НАЗАД по той же прямой до точки,
//   где вошёл бы в круг (t = b − √(b² − c² + r²) < 0), и всё; центр позади или сбоку — проходит насквозь, не
//   сдвигаясь вбок. Замер (debug/wolf_debug.txt, дверь 11750, 28450, 30 закрытий на волке): назад 18–58 px ровно
//   против направления на игрока, до 70 от центра двери; с центром позади — прямо к игроку сквозь дверь.
//   Откат упирается в соседние объекты, как обычный прыжок (в стены рядом с дверью не уходит).
//   Внутри двух и больше объектов сразу — стоит (только поворачивается)
// - Видит только то, чья клетка (по центру) не дальше MOB_AGGRO_CELLS от клетки моба; дальнее пролетает насквозь.
//   Замер (debug/kraken_debug.txt, 4 рыбы): прыжок 273.7 из (11288, 27506) прошёл сквозь шип (11505, 27663) — его
//   клетка на 3 правее — до упора в шип (11450, 27750) на 2-й клетке; рыба встала в 43 px от центра первого шипа
//   и из кармана между шипами больше не вышла. Так мобов и загоняют за стены
// Режимы коллизии моба:
// MT_SEA — морской (пиранья, кракен): внутри двух и больше не стоит, откат из объекта соседей не проверяет (лог:
//   кракен из закрытой двери откатился в щель между двумя стенами и прошёл их насквозь; рыба в кармане шипов);
// MT_EDGE_FREE — природа, на краю которой моб стоит (ближе 1 px снаружи), не мешает: рыба / кракен за летящим, в ~1/3
//   решений (логи рыб у деревьев: с края в дерево к летящему 34 из 119 раз; к стоящему 0 из 327; шипы 0 из 28)
constexpr uint8_t MT_SEA = 1, MT_EDGE_FREE = 2;
inline bool mob_edge_free(uint8_t mode, const StaticObject& o, float c2, float r) {
    return (mode & MT_EDGE_FREE) && !o.is_building && c2 >= r * r && std::sqrt(c2) - r < 1.0f;
}

constexpr float MOB_INSIDE_EPS = 1.0f;   // залез меньше — касание, не «внутри» (владелец: дракон в (8402, 3899) у двух стен застрял)

// Застрял внутри двух и больше камней / деревьев, и среди них нет построек: выходит в ближайшую точку, где ни во что не
// залез (природа и постройки вокруг), — туда, где вылезать меньше. Владелец: 3 дракончика в пещере встали навсегда между
// камнями, залезли на 2–9 px ((7311, 2157), (5990, 2549), (7493, 2449)). Попадают туда, пролетев насквозь камень, чья
// клетка дальше ±2 от клетки моба (см. mob_trace). Из построек правило прежнее — стоит (трапка).
// TODO: сверить с оригиналом — застревают ли там мобы в природе и как выходят
constexpr int   MOB_ESCAPE_DIRS = 64;
// Ищет до 450 px: глубже моб в кучу не залетит — прыжок в погоне до ~420 (клетки ±2), так что в радиус попадает хотя бы
// точка, откуда он прыгнул (она свободна). Нашёл ближе — выходит туда. Дальше не ищет — стоит, как раньше
constexpr float MOB_ESCAPE_MAX  = 450.0f;
bool mob_escape_nature(float x0, float y0, float& x1, float& y1) {
    const float pad = MOB_ESCAPE_MAX + MAX_COL_RADIUS + MOB_COLLISION;
    const int gx1 = std::max(0, static_cast<int>((x0 - pad) / CHUNK_SIZE));
    const int gy1 = std::max(0, static_cast<int>((y0 - pad) / CHUNK_SIZE));
    const int gx2 = std::min(WORLD_CHUNKS_W - 1, static_cast<int>((x0 + pad) / CHUNK_SIZE));
    const int gy2 = std::min(WORLD_CHUNKS_H - 1, static_cast<int>((y0 + pad) / CHUNK_SIZE));
    std::vector<const StaticObject*> objs;
    for (int gx = gx1; gx <= gx2; gx++)
        for (int gy = gy1; gy <= gy2; gy++)
            for (const auto& o : map_grid[gx][gy])
                if (o.col_radius > 0.0f) objs.push_back(&o);
    auto free_at = [&](float px, float py) {
        if (px < 1.0f || py < 1.0f || px > CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f || py > CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f) return false;
        for (const StaticObject* o : objs) {
            const float r = o->col_radius + MOB_COLLISION, dx = px - o->x, dy = py - o->y;
            if (dx * dx + dy * dy < r * r) return false;
        }
        return true;
    };
    float best = MOB_ESCAPE_MAX + 1.0f, bx = x0, by = y0;
    for (int k = 0; k < MOB_ESCAPE_DIRS; k++) {
        const float a = PI_2 * static_cast<float>(k) / MOB_ESCAPE_DIRS, ux = std::cos(a), uy = std::sin(a);
        for (float t = 1.0f; t < best; t += 1.0f)
            if (free_at(x0 + ux * t, y0 + uy * t)) { best = t; bx = x0 + ux * t; by = y0 + uy * t; break; }
    }
    if (best > MOB_ESCAPE_MAX) return false;
    x1 = bx; y1 = by;
    return true;
}

bool mob_trace(float x0, float y0, float& x1, float& y1, uint8_t mode = 0) {
    const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.5f) { x1 = x0; y1 = y0; return false; }
    const float ux = dx / len, uy = dy / len;
    const int cx = static_cast<int>(x0) / CHUNK_SIZE, cy = static_cast<int>(y0) / CHUNK_SIZE;
    const float pad = 2.0f * (MAX_COL_RADIUS + MOB_COLLISION);
    const int gx1 = std::max(0, static_cast<int>((std::min(x0, x1) - pad) / CHUNK_SIZE));
    const int gy1 = std::max(0, static_cast<int>((std::min(y0, y1) - pad) / CHUNK_SIZE));
    const int gx2 = std::min(WORLD_CHUNKS_W - 1, static_cast<int>((std::max(x0, x1) + pad) / CHUNK_SIZE));
    const int gy2 = std::min(WORLD_CHUNKS_H - 1, static_cast<int>((std::max(y0, y1) + pad) / CHUNK_SIZE));
    // c2 — квадрат расстояния в начале: в объект, в который моб залез меньше чем на MOB_INSIDE_EPS (касание после
    // отката, прилёта), «внутри» не считается — от него можно отходить и вдоль, вглубь нельзя
    struct Near { const StaticObject* o; float r; float c2; };
    std::vector<Near> near;
    bool back = false;
    float back_t = 0.0f;
    int inside = 0;
    bool inside_building = false;
    for (int gx = gx1; gx <= gx2; gx++)
        for (int gy = gy1; gy <= gy2; gy++)
            for (const auto& o : map_grid[gx][gy]) {
                if (o.col_radius <= 0.0f) continue;
                const int dcx = static_cast<int>(o.x) / CHUNK_SIZE - cx, dcy = static_cast<int>(o.y) / CHUNK_SIZE - cy;
                if (dcx < -MOB_AGGRO_CELLS || dcx > MOB_AGGRO_CELLS || dcy < -MOB_AGGRO_CELLS || dcy > MOB_AGGRO_CELLS)
                    continue;
                const float r = o.col_radius + MOB_COLLISION, ox = o.x - x0, oy = o.y - y0, c2 = ox * ox + oy * oy;
                if (mob_edge_free(mode, o, c2, r)) continue;
                if (c2 >= r * r) { near.push_back({&o, r, c2}); continue; }
                if (c2 > (r - MOB_INSIDE_EPS) * (r - MOB_INSIDE_EPS)) { near.push_back({&o, r, c2}); continue; }
                inside++;
                if (o.is_building) inside_building = true;
                // Стоит внутри. Центр позади (b ≤ 0) — дальше расстояние только растёт, объект не мешает
                const float b = ox * ux + oy * uy;
                if (b <= 0.0f) continue;
                const float t = b - std::sqrt(b * b - c2 + r * r);
                if (!back || t < back_t) { back_t = t; back = true; }
            }
    // Внутри двух и больше сразу — не сдвигается вовсе, только поворачивается (владелец: волк, зажатый двумя стенами и
    // дверью, в оригинале стоит и крутится, у нас выпрыгивал туда, где центры позади; рыба в кармане шипов — внутри
    // двух, за 70 с не вышла). Правило двери выше — для одного объекта (тест двери сошёлся по одной двери)
    // Внутри двух и больше камней / деревьев без построек — выходит (mob_escape_nature)
    if (inside >= 2 && !(mode & MT_SEA)) {
        if (!inside_building && mob_escape_nature(x0, y0, x1, y1)) return true;
        x1 = x0; y1 = y0; return true;
    }
    constexpr float STEP = 1.0f;
    if (back && (mode & MT_SEA)) {   // морской: откат по прямой, соседей не проверяет
        x1 = std::clamp(x0 + ux * back_t, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f);
        y1 = std::clamp(y0 + uy * back_t, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f);
        return true;
    }
    if (back) {
        // Откат назад тоже упирается в соседние объекты (владелец: из двери в стены рядом волк не выходит — в оригинале
        // это редкий баг, бывает и без двери; рыба в кармане шипов — такое исключение)
        const float dist = -back_t;
        const int back_steps = static_cast<int>(std::ceil(dist / STEP));
        float bx = x0, by = y0;
        bool hit = false;
        for (int s = 1; s <= back_steps && !hit; s++) {
            const float st = std::min(STEP, dist - (s - 1) * STEP);
            const float px = bx - ux * st, py = by - uy * st;
            for (const Near& n : near) {
                const float ox = px - n.o->x, oy = py - n.o->y, d2 = ox * ox + oy * oy;
                if (d2 < n.r * n.r && d2 < n.c2) { hit = true; break; }
            }
            if (!hit) { bx = px; by = py; }
        }
        x1 = std::clamp(bx, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f);
        y1 = std::clamp(by, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f);
        return true;
    }
    const int steps = static_cast<int>(std::ceil(len / STEP));
    float fx = x0, fy = y0;
    bool blocked = false;
    for (int s = 1; s <= steps && !blocked; s++) {
        const float st = std::min(STEP, len - (s - 1) * STEP);
        const float px = fx + ux * st, py = fy + uy * st;
        for (const Near& n : near) {
            const float ox = px - n.o->x, oy = py - n.o->y, d2 = ox * ox + oy * oy;
            if (d2 < n.r * n.r && d2 < n.c2) { blocked = true; break; }
        }
        if (!blocked) { fx = px; fy = py; }
    }
    if (!blocked) { fx = x1; fy = y1; }   // долетел — ровно в цель (шаги по 1 px копят ошибку float)
    x1 = std::clamp(fx, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f);
    y1 = std::clamp(fy, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f);
    return blocked;
}

// Погоня и прыжок 150 в сторону: ближайшее препятствие на луче из (x0, y0) по (ux, uy) среди тех, чья клетка (по
// центру) не дальше MOB_AGGRO_CELLS от клетки моба. В t — сколько лететь до упора (коллизия + 25). То, в чём моб уже
// стоит, здесь не считается — это mob_trace. false — нет такого
bool mob_wall_probe(float x0, float y0, float ux, float uy, float& t, uint8_t mode = 0) {
    const int cx = static_cast<int>(x0) / CHUNK_SIZE, cy = static_cast<int>(y0) / CHUNK_SIZE;
    const int gx1 = std::max(0, cx - MOB_AGGRO_CELLS - 1), gx2 = std::min(WORLD_CHUNKS_W - 1, cx + MOB_AGGRO_CELLS + 1);
    const int gy1 = std::max(0, cy - MOB_AGGRO_CELLS - 1), gy2 = std::min(WORLD_CHUNKS_H - 1, cy + MOB_AGGRO_CELLS + 1);
    bool found = false;
    for (int gx = gx1; gx <= gx2; gx++)
        for (int gy = gy1; gy <= gy2; gy++)
            for (const auto& o : map_grid[gx][gy]) {
                if (o.col_radius <= 0.0f) continue;
                const int dcx = static_cast<int>(o.x) / CHUNK_SIZE - cx, dcy = static_cast<int>(o.y) / CHUNK_SIZE - cy;
                if (dcx < -MOB_AGGRO_CELLS || dcx > MOB_AGGRO_CELLS || dcy < -MOB_AGGRO_CELLS || dcy > MOB_AGGRO_CELLS)
                    continue;
                const float ox = o.x - x0, oy = o.y - y0, c2 = ox * ox + oy * oy;
                const float r = o.col_radius + MOB_COLLISION;
                if (c2 < r * r || mob_edge_free(mode, o, c2, r)) continue;
                // Луч и круг радиуса r: t = b − √(b² − (c² − r²)), b — проекция центра на луч
                const float b = ox * ux + oy * uy, disc = b * b - (c2 - r * r);
                if (b <= 0.0f || disc < 0.0f) continue;
                const float hit = b - std::sqrt(disc);
                if (!found || hit < t) { t = hit; found = true; }
            }
    return found;
}

// Биом карты для места обитания моба (Habitat → BiomeRect::type). Пляж — песок у леса со стороной пляжа (маска v)
inline bool biome_fits(uint16_t habitat, const BiomeRect& b) {
    switch (b.type) {
        case 1: return habitat & HAB_WINTER;
        case 2: return habitat & HAB_DESERT;
        case 3: return habitat & HAB_LAVA;
        case 4: return (habitat & HAB_FOREST) || ((habitat & HAB_BEACH) && (b.v & 15));
        case 5: return habitat & HAB_CAVE;
        default: return false;
    }
}

// Вода для морского моба: клетка воды (реки, озёра) или море за биомами. В озеро без выхода к морю рыба просто не
// доплывёт — спавн только в открытом море (spawn_sea_mob). Пляж и песок островов — суша (владелец: на пляж и острова
// не заходят). Мост воду не снимает
bool mob_water_at(float x, float y) {
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return false;
    if (water_grid[cx][cy] > 0) return true;
    if (sand_grid[cx][cy]) return false;
    for (const auto& b : biomes)
        if (is_in_biome(x, y, b) || (b.type == 4 && is_in_sand(x, y, b))) return false;
    return true;
}

// Цель прыжка морского моба на суше — срез по оси к воде, как у края биома (лог рыб: игрок над пляжем в (9671, 27889),
// рыба из (9894, 27836) встала в (9715, 27889) — y игрока, x у воды). Из двух срезов (по x и по y) — тот, что ближе к
// цели. TODO: сверить с оригиналом — x после среза гуляет 9701–9719, а не ровно по краю
void sea_clamp(float sx, float sy, float& gx, float& gy) {
    if (mob_water_at(gx, gy)) return;
    float best_x = sx, best_y = sy, best_d = -1.0f;
    const auto try_axis = [&](bool along_x) {
        float x = gx, y = gy;
        const float to = along_x ? sx : sy;
        float& v = along_x ? x : y;
        const float step = (to > v) ? 1.0f : -1.0f;
        for (int i = 0; i < 1000 && std::fabs(to - v) >= 1.0f; i++) {
            v += step;
            if (mob_water_at(x, y)) {
                const float d = (x - gx) * (x - gx) + (y - gy) * (y - gy);
                if (best_d < 0.0f || d < best_d) { best_x = x; best_y = y; best_d = d; }
                return;
            }
        }
    };
    try_axis(true);
    try_axis(false);
    gx = best_x;
    gy = best_y;
}

// Морской моб: случайная свободная точка в открытом море (за биомами, не песок). В реки заплывают сами, а в озёра без
// выхода к морю не попадают (владелец) — поэтому не спавним в воде внутри биомов
// Есть ли на карте море, где морской моб вообще может появиться (точка по сотням, клетка ±2 — в пределах карты,
// mob_area_clear). В Forest (154 × 154) море — полоса в 1–2 клетки по краю: места нет, пираний и кракенов там нет —
// не тратить по 200 попыток на каждого раз в 100 мс
bool sea_spawn_possible() {
    static int cached = -1;
    if (cached < 0) {
        cached = 0;
        for (int cx = 2; cx < WORLD_CHUNKS_W - 2 && !cached; cx++)
            for (int cy = 2; cy < WORLD_CHUNKS_H - 2; cy++) {
                const uint16_t h = habitat_at(cx * 100.0f, cy * 100.0f);
                if ((h & HAB_SEA) && !(h & (HAB_BEACH | HAB_ISLAND))) { cached = 1; break; }
            }
    }
    return cached == 1;
}

bool spawn_sea_mob(uint16_t type, int id) {
    if (!sea_spawn_possible()) return false;
    for (int attempt = 0; attempt < 200; attempt++) {
        // Море — вода вне всех биомов (реки внутри биомов — нет), точка ровно по сотням, как у всех (владелец)
        const float x = std::round(std::uniform_real_distribution<float>(1.0f, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f)(mob_rng()) / CHUNK_SIZE) * CHUNK_SIZE;
        const float y = std::round(std::uniform_real_distribution<float>(1.0f, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f)(mob_rng()) / CHUNK_SIZE) * CHUNK_SIZE;
        if (x < 1.0f || y < 1.0f || x > CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f || y > CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f) continue;
        const uint16_t here = habitat_at(x, y);
        if (!(here & HAB_SEA) || (here & (HAB_BEACH | HAB_ISLAND)) || !mob_spot_free(x, y)) continue;
        if (!mob_area_clear(static_cast<int>(x / CHUNK_SIZE), static_cast<int>(y / CHUNK_SIZE))) continue;
        Mob m;
        m.id = static_cast<uint16_t>(id);
        m.type = type;
        m.x = m.tx = std::floor(x);
        m.y = m.ty = std::floor(y);
        m.angle = static_cast<uint8_t>(std::uniform_int_distribution<int>(0, 255)(mob_rng()));
        m.hp = get_mob_stats(type).life;
        m.next_jump_at = get_time_ms() + mob_wander_pause(m.type);
        mobs[m.id] = m;
        queue_unit(make_mob_unit(m));
        return true;
    }
    return false;
}

// Ходячий моб: случайная свободная точка в подходящем биоме (выбор биома — по площади).
// TODO: сверить с оригиналом — далеко ли от игроков появляется; может ли в реку внутри биома (сейчас нет)
bool spawn_roaming_mob(uint16_t type, int id) {
    const uint16_t hab = get_mob_habitat(type);
    std::vector<int> fit;
    std::vector<float> area;
    for (int i = 0; i < static_cast<int>(biomes.size()); i++) {
        if (!biome_fits(hab, biomes[i])) continue;
        const MobBounds r = mob_bounds(biomes[i], type);
        if (r.x2 <= r.x1 || r.y2 <= r.y1) continue;
        fit.push_back(i);
        area.push_back((r.x2 - r.x1) * (r.y2 - r.y1));
    }
    if (fit.empty()) return false;
    if (mob_multi_home(type)) {   // несушка: каждый вид биома — с равным шансом, внутри вида — по площади
        std::unordered_map<int, float> kind;
        for (size_t k = 0; k < fit.size(); k++) kind[biomes[fit[k]].type] += area[k];
        for (size_t k = 0; k < fit.size(); k++) area[k] /= kind[biomes[fit[k]].type];
    }
    std::discrete_distribution<int> pick_biome(area.begin(), area.end());
    for (int attempt = 0; attempt < 300; attempt++) {   // mob_area_clear — в лесу свободна ~треть клеток
        const int b = fit[pick_biome(mob_rng())];
        const MobBounds r = mob_bounds(biomes[b], type);
        float x = 0, y = 0;
        for (int k = 0; k < 100; k++) {   // пляж — только полоса песка (у нас ~4 % прямоугольника)
            x = std::uniform_real_distribution<float>(r.x1, r.x2)(mob_rng());
            y = std::uniform_real_distribution<float>(r.y1, r.y2)(mob_rng());
            if (in_mob_bounds(b, type, x, y)) break;
        }
        // Новый моб — в точке ровно по сотням (логи оригинала, «появился» по сотням: медведи, зимние дракончики, маленькие и
        // большие мамонты, пингвины, ястребы; владелец: у всех так). Случайно по сотням — 1 из 10 000
        x = std::round(x / CHUNK_SIZE) * CHUNK_SIZE;
        y = std::round(y / CHUNK_SIZE) * CHUNK_SIZE;
        if (!in_mob_bounds(b, type, x, y)) continue;
        const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
        if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) continue;
        // Ястреб — где угодно в своей зоне (коллизии нет, над водой летает; владелец: всегда в родном биоме)
        if (!mob_no_collision(type) && (water_grid[cx][cy] > 0 || !mob_spot_free(x, y) || !mob_area_clear(cx, cy))) continue;
        Mob m;
        m.id = static_cast<uint16_t>(id);
        m.type = type;
        m.x = m.tx = std::floor(x);
        m.y = m.ty = std::floor(y);
        m.angle = static_cast<uint8_t>(std::uniform_int_distribution<int>(0, 255)(mob_rng()));
        m.hp = get_mob_stats(type).life;
        m.biome = b;
        m.next_jump_at = get_time_ms() + mob_wander_pause(m.type);
        mobs[m.id] = m;
        queue_unit(make_mob_unit(m));
        return true;
    }
    return false;
}

// Коллизия неподвижного моба (алоэ 45) — объектом в map_grid, как природа: об неё упираются игроки (движение
// смотрит только map_grid), мобы, стройка. Удар по природе её пропускает (perform_attack)
StaticObject still_mob_object(const Mob& m) {
    StaticObject o{};
    o.x = m.x;
    o.y = m.y;
    o.col_radius = get_unit_radii(m.type).col;
    o.hit_radius = 0.0f;
    o.type = m.type;
    o.is_building = false;
    return o;
}

void remove_still_mob_collision(const Mob& m) {
    const int cx = static_cast<int>(m.x / CHUNK_SIZE), cy = static_cast<int>(m.y / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return;
    auto& cell = map_grid[cx][cy];
    for (auto it = cell.begin(); it != cell.end(); ++it)
        if (!it->is_building && it->type == m.type && it->x == m.x && it->y == m.y) { cell.erase(it); return; }
}

// Место дикой пшеницы / алоэ в точке (cx·100, cy·100): все клетки ±2 от (cx, cy) — свой биом, не вода, не песок
// пляжа / островов (владелец: алоэ «наседают» на берег; пшеницу видели в 3 клетках от пляжа), без природы и построек
// (ни моста; владелец: «не ближе 2 клеток», постройки — «скорее всего тоже»), другой пшеницы / алоэ в ±2 нет.
// TODO: сверить с оригиналом — от какой клетки считать ±2 (точка — угол четырёх клеток)
bool still_mob_spot_free(uint16_t type, int cx, int cy) {
    const uint16_t hab = get_mob_habitat(type);
    for (int i = -2; i <= 2; i++)
        for (int j = -2; j <= 2; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) return false;
            if (water_grid[nx][ny] > 0 || bridge_grid[nx][ny] || !map_grid[nx][ny].empty()) return false;
            const uint16_t here = habitat_at(nx * 100.0f + 50.0f, ny * 100.0f + 50.0f);
            if (!(here & hab) || (here & (HAB_BEACH | HAB_ISLAND))) return false;
        }
    // Друг от друга — тоже не ближе 2 клеток (владелец: «слишком близко спавнятся»)
    for (const auto& [id, m] : mobs) {
        if (mob_pickup_item(m.type) < 0) continue;
        const int mcx = static_cast<int>(m.x / CHUNK_SIZE), mcy = static_cast<int>(m.y / CHUNK_SIZE);
        if (std::abs(mcx - cx) <= 2 && std::abs(mcy - cy) <= 2) return false;
    }
    return true;
}

// Дикая пшеница (лес) / алоэ (пустыня): точка ровно по сотням, как у оригинала (пшеница: (8800, 23300), (7500, 23100)…),
// в любом месте своего биома (не mob_bounds — те по замерам волков), не на песке пляжа и островов (владелец), место —
// still_mob_spot_free. Стоят на месте. Угол клиент берёт случайный сам
bool spawn_still_mob(uint16_t type, int id) {
    const uint16_t hab = get_mob_habitat(type);
    std::vector<int> fit;
    std::vector<float> area;
    for (int i = 0; i < static_cast<int>(biomes.size()); i++) {
        const BiomeRect& b = biomes[i];
        if (!biome_fits(hab, b) || b.x2 <= b.x1 || b.y2 <= b.y1) continue;
        fit.push_back(i);
        area.push_back((b.x2 - b.x1) * (b.y2 - b.y1));
    }
    if (fit.empty()) return false;
    std::discrete_distribution<int> pick_biome(area.begin(), area.end());
    for (int attempt = 0; attempt < 100; attempt++) {
        const BiomeRect& b = biomes[fit[pick_biome(mob_rng())]];
        const int cx = static_cast<int>(std::uniform_real_distribution<float>(b.x1, b.x2)(mob_rng()) / CHUNK_SIZE);
        const int cy = static_cast<int>(std::uniform_real_distribution<float>(b.y1, b.y2)(mob_rng()) / CHUNK_SIZE);
        if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) continue;
        const float x = cx * 100.0f, y = cy * 100.0f;
        if (!still_mob_spot_free(type, cx, cy)) continue;
        Mob m;
        m.id = static_cast<uint16_t>(id);
        m.type = type;
        m.x = m.tx = x;
        m.y = m.ty = y;
        m.hp = get_mob_stats(type).life;
        mobs[m.id] = m;
        if (get_unit_radii(type).col > 0.0f) map_grid[cx][cy].push_back(still_mob_object(m));
        queue_unit(make_mob_unit(m));
        return true;
    }
    return false;
}

// Выпустить моба. false = места или id нет (попробуем позже)
bool spawn_mob(uint16_t type) {
    if (mob_has_ai(type) || mob_pickup_item(type) >= 0) {
        const int id = free_mob_id();
        if (id < 0) return false;
        if (mob_is_sea(type)) return spawn_sea_mob(type, id);
        return mob_has_ai(type) ? spawn_roaming_mob(type, id) : spawn_still_mob(type, id);
    }
    if (type != ITEM_TREASURE_CHEST || island_tiles.empty()) return false;
    const int id = free_mob_id();
    if (id < 0) return false;
    std::uniform_int_distribution<size_t> pick(0, island_tiles.size() - 1);
    for (int attempt = 0; attempt < 100; attempt++) {
        const auto [cx, cy] = island_tiles[pick(mob_rng())];
        if (!chest_spot_free(cx, cy)) continue;
        Mob m;
        m.id = static_cast<uint16_t>(id);
        m.type = type;
        m.x = m.tx = cx * 100.0f;   // как у оригинала: ровно по сотням (10100, 23100)
        m.y = m.ty = cy * 100.0f;
        m.angle = 0;   // у сундуков оригинала угол 0
        m.hp = get_mob_stats(type).life;
        mobs[m.id] = m;
        queue_unit(make_mob_unit(m));
        return true;
    }
    return false;
}

int drop_mob_crate(uint16_t type, float x, float y, uint8_t angle, uint64_t now);   // ниже, у ящиков

// Респавн (владелец): кракен 5 мин, лавовый дракончик 1 мин, зимний 10 с, большие драконы 2–3 мин, остальные (и пшеница,
// алоэ) — 1 с; сундуки с сокровищами — 10–60 с каждый сам по себе (kill_mob). По одному: убил пачку — появляются друг за другом через этот интервал, у каждого вида свой
// таймер. Новый — в случайном месте
inline uint64_t mob_respawn_ms(uint16_t type) {
    switch (type) {
        case ITEM_KRAKEN:                           return 300000;
        case ITEM_BABY_LAVA:                        return 60000;    // владелец: раз в 60 с
        case ITEM_DRAGON: case ITEM_LAVA_DRAGON:    return 30000;    // владелец: по одному раз в 30 с
        case ITEM_MAMMOTH: case ITEM_BABY_DRAGON:   return 10000;    // владелец: раз в 10 с
        case ITEM_BABY_MAMMOTH:                     return 20000;    // владелец: раз в 20 с
        case ITEM_CRAB_BOSS:                        return 60000;    // владелец: раз в минуту
        case ITEM_PENGUIN: case ITEM_SPIDER:
        case ITEM_BOAR: case ITEM_GOLDEN_HEN:       return 300;      // владелец: ~250–300 мс
        default:                                    return 1000;
    }
}
std::unordered_map<uint16_t, uint64_t> mob_respawn_last;   // вид -> когда назначено последнее появление

// Моб убит: убрать у всех, очки и лут убившему, ящик моба, поставить в очередь на появление
// pickup_item = false — убит стрелой / заклинанием: дикое алоэ не попадает в инвентарь, из сундука с сокровищами лута нет
// (очки за моба — да; владелец)
// from_hit = true — ударом (ящик вместе с ATTACK, тиком позже), false — снарядом (ящик сразу)
void kill_mob(PlayerData* killer, uint16_t id, uint64_t now, bool pickup_item = true, bool from_hit = true) {
    auto it = mobs.find(id);
    if (it == mobs.end()) return;
    const Mob m = it->second;
    mobs.erase(it);
    float mx, my;
    mob_pos(m, now, mx, my);

    UnitData unit = make_mob_unit(m);
    unit.action = 1;   // STATE.DELETE — тиком позже ящика (PendingMobDeath)
    dying_mob_ids.insert(m.id);
    PendingMobDeath d{unit, m.type, mx, my, m.angle, MOB_CRATE_LATER, g_tick + HIT_SHOW_TICKS, g_tick + HIT_EFFECT_TICKS};
    if (!from_hit) {   // снаряд: ящик сразу, DELETE на следующем тике
        d.crate = drop_mob_crate(m.type, mx, my, m.angle, now);
        d.due = g_tick + 1;
    }
    pending_mob_deaths.push_back(d);
    const int pickup = mob_pickup_item(m.type);
    if (pickup >= 0) remove_still_mob_collision(m);

    if (killer) {
        killer->score += get_mob_stats(m.type).score;
        quest_mob_killed(killer, m.type);   // «Мирный», «5 сундуков» — до выдачи предмета
        if (pickup >= 0 && pickup_item) {
            give_item(killer, pickup, 1);   // место проверено в hit_mobs
            killer->score += SCORE_STILL_MOB_PICKUP;
        }
        if (m.type == ITEM_TREASURE_CHEST && pickup_item) {   // стрелой — без лута, очки есть (владелец)
            // «5 сундуков» засчитан выше (quest_mob_killed) — до выдачи предмета: не влез — сундук всё равно +1
            const int item = roll_chest_loot(killer->helmet == INV::CROWN_ORANGE);
            // не влез — алерт inv_full, предмет пропал; получил — провал квестов «одному» (владелец)
            if (item >= 0 && give_item(killer, item, 1)) quest_fail_alone(killer);
        }
    }
    if (m.type == ITEM_TREASURE_CHEST) {
        // Новый сундук через 10–60 с после слома, у каждого свой срок, не очередью — во всех режимах (владелец, 2026-11-25; было
        // 1 с; у оригинала в sea farm число и темп зависят от застройки — не делаем)
        mob_respawns.push_back({m.type, now + std::uniform_int_distribution<uint64_t>(10000, 60000)(mob_rng())});
        return;
    }
    uint64_t& last = mob_respawn_last[m.type];
    last = std::max(last, now) + mob_respawn_ms(m.type);
    mob_respawns.push_back({m.type, last});
}

// Нейтральные (краб): злятся только от удара, до того бродят и игроков не видят (не кусают, не гонятся). Логи
// mobs_csv_1793735794508 (бродят: ±150, 17 тиков, 320), …736952791 (бью толпу, убегаю, взлетаю, возвращаюсь),
// …737185715 / …737252161 / …737314862 / …737446277 (жду, пока подобреет), …737799952 / …737928736 / …737998889 (трапка):
// - злой — info = 1 (клиент рисует злые клешни), ставится ударом: HURT и info = 1 в одном пакете;
// - злой гонится, как волк, но квадрат агра mob_neutral_cells (решения злых, клетка игрока от клетки краба: из
//   3-й — к игроку 395 из 402, из 4-й — 39 из 97, это лаг позиции бегущего игрока, из 5-й и дальше — ни одного) и видит
//   летящего (владелец: все, кто злится от удара, агрятся и на летящих). Летящего не кусает (владелец);
// - добреет за mob_calm_decisions решений с целью от последнего удара — любых: прыжок к игроку, стоит на нём, заперт.
//   Погоня без остановок (…746077676, 2 раза): ровно 30 прыжков злым, 31-й — уже добрый прочь (~1 с на решение, 27–30 с).
//   Трапка: 9.1–9.4 с при игроке в 106…238 px (…741794244, 8 раз; расстояние не важно), решения раз в 5 тиков — 30;
//   стоял на мне (раз в 4 тика): 7.2 с с посадки — 29; шапка исследователя на цели — вдвое: 3.7 с — 15 (надел под
//   конец — 21.7; владелец: «как будто время ускоряет»). Цели нет — счёта нет: далеко злой минуты (владелец: ~5 мин).
//   Тычок копьём — треть (10): трапка 6.2 с (20) + тычок — подобрел. Подобрел — следующее решение уже бродячее (лог:
//   info 0 сразу с прыжком прочь). За шлемом идёт — шлем не цель, не считается
// Копьё краба (в описании оригинала «Allow you to calm crabs, and heal them»; владелец зовёт «палкой», лог
// …738588197, 50 крабов): по крабу урона нет и HURT нет — вспышка лечения (action | COLD: draw_crab, бит 4), +HP и
// треть злости: подобрел на 3-м тычке — 47 крабов из 50 (3 — на 2-м: часть уже «отстояли» рядом). Лог …739147254: 23
// удара деревянным копьём (10) — 10 HP из 240, 5 тычков, потом 9 ударов до смерти: +15…16 за тычок (владелец: «5 ударов
// 80 хп подняло»). Бьёт как копьё — по всем крабам в дуге удара (до 145 px от игрока)
// Шлем краба (CROWN_CRAB, владелец; …738292396 надел в толпе, …738374228 бью, …738460148 жду): крабы и добрые, и злые
// идут за ним — прыжок ровно CRAB_FOLLOW_JUMP (149–151 в 1400 прыжках) к случайной точке у игрока (разброс угла растёт
// к игроку: в 200 px |угол| до 28°, в 100 — до 60°, т. е. ~±75 px от центра), пауза погони, тот же квадрат ±3 клетки.
// Кусать его не кусают, за игрока не считают — злой рядом с ним не добреет; увидят другого игрока — злой гонится за ним.
// Удар носящего шлем крабу урона не наносит и HURT нет (владелец: «даже красным не подсвечиваются»), но злит: info = 1
// уходит со следующим решением краба (в логе 50 крабов «озлились» за 4 с, по одному на тике). Владелец: крабы
// «пасутся» у шлема; появился другой игрок (и летящий) с любой стороны — злые сразу гонятся за ним, добрые остаются
// Большой краб (ITEM_CRAB_BOSS, 88 в оригинале; логи …761571978 бродят, …762509416 шлем, …762932490 погоня,
// …763027044 стоит на мне, …763128858 / …171819 / …251513 / …287793 — 1–4 тычка, …763352415 трапка) — всё как у
// маленького, только добреет за 40 решений: погоня — 40 прыжков злым, 41-й добрый; стоял на мне 10.1 с (раз в 4 тика);
// трапка 12.3 с дважды (раз в 5 тиков). Тычок — те же −10: 1 / 2 / 3 тычка → 31 / 21 / 11 прыжков, 4-й тычок — добрый
// Кабан (ITEM_BOAR, 87 в оригинале; логи …794049129317 / …330226 погоня, …219547 стою, …439146 / …506890 трапка, рядом
// хожу, …719835 трапка, ушёл, …050747273 бродят, …050951696 толпа) — нейтральный, как крабы: злится от удара, 30 решений
// с целью (погоня: 30 прыжков к игроку, 31-й добрый; 6 прыжков без цели в счёт не вошли; стоял на мне 7.3 с, трапка
// 9.1–9.5 с), без цели злой сколько угодно (175 с в трапке), бродит. Квадрат ±2 клетки. Шлем и копьё краба на него не
// действуют (владелец: копьём — обычный удар, злость не снимает)
// Добрый тоже видит игрока: в квадрате агра (тот же фильтр, что у цели. TODO: сверить с оригиналом — летящий, шапка
// исследователя) прыжок бродячий, но пауза погони, 4 тика вместо 17; в трапке решения раз в 5 тиков, а не в 18. Кабан:
// в ±2 — 81 короткая из 82, дальше 1225 длинных; большой краб ±2 — 133 из 133; маленький ±3 — 806 из 836, 4-я — лаг
inline bool mob_crab(uint16_t type) { return type == ITEM_CRAB || type == ITEM_CRAB_BOSS; }
// Маленький мамонт (94 в оригинале; логи …794052821910 бродят, …053273080 толпа, …053548541 погоня, …053593885 стою,
// …053712152 трапка, …055045104 вывел из зоны) — как кабан, но добреет за 20 решений: погоня — 20 прыжков, 21-й добрый;
// стоял на мне 4.9 с от посадки (раз в 4 тика); трапка 6.1–6.2 с (раз в 5 тиков)
// Золотая несушка (99 в оригинале; логи …794058393178 бродят, …058541870 толпа, …058720314 злые бродят, …058888037 вывел из
// зоны, …059078318 погоня, …059121121 стою, …059251990 / …059483324 трапка) — как кабан: 30 решений (погоня 30 прыжков,
// 31-й добрый; стояла на мне 7.3 с от посадки), ±2 клетки, домой шагами. Владелец: раньше в оригинале летела в
// ближайшую точку биома, как драконы, сейчас — нет; по логу шаги
// Зимний дракончик (89 в оригинале; логи …794071360677 бродят, …073033151 вывел из зоны, …073121024 злые бродят,
// …074769297 погоня, …074845101 стою, …074978634 / …075073033 трапка) — как кабан, но 22 решения: погоня — 22 прыжка
// злым, 23-й добрый; стоял на мне — посадка + 21 раз по 4 тика; толпа на мне 5.4–5.6 с; квадрат ±2, домой шагами
// Лавовый дракончик (90 в оригинале; логи …794142791735 бродят, …145141536 толпа, …145280790 вывел из зоны, …146120245 /
// …146196356 погоня, …146284452 стою, …146400056 / …146469575 трапка) — как зимний, но 40 решений: погоня — 40 прыжков
// злым, 41-й добрый (во второй погоне 41 — один прыжок без цели); стоял на мне 9.8 с с посадки; трапка 12.25 с
inline bool mob_neutral(uint16_t type) {
    return mob_crab(type) || type == ITEM_BOAR || type == ITEM_BABY_MAMMOTH || type == ITEM_GOLDEN_HEN
        || type == ITEM_BABY_DRAGON || type == ITEM_BABY_LAVA || type == ITEM_HAWK;
}
// Маленький краб ±3 (из 4-й клетки — лаг позиции, из 5-й ни одного); большой (к игроку из 3-й 169 из 192, из 4-й 0 из
// 13) и кабан (98 из 132, 0 из 26) — ±2
// Ястреб — ±3 (злой: к игроку из 3-й клетки 53 из 53, из 4-й 9 из 27 — лаг, из 5-й ни одного). Добрый — так же, но
// считать от точки, откуда взлетает (полёт до 2000 px): игрок стоял, в ±3 от старта — пауза 4 тика 51 из 51, дальше — 17,
// 313 из 313
inline int mob_neutral_cells(uint16_t type) { return (type == ITEM_CRAB || type == ITEM_HAWK) ? 3 : 2; }
inline int mob_calm_decisions(uint16_t type) {
    switch (type) {
        case ITEM_CRAB_BOSS: case ITEM_BABY_LAVA: return 40;
        case ITEM_BABY_MAMMOTH: return 20;
        case ITEM_BABY_DRAGON:  return 22;
        case ITEM_HAWK:         return 9;    // погоня: 9 прыжков злым, 10-й добрый (дважды); стоял на мне — 2 прыжка + 7 по 4 тика
        default:                return 30;
    }
}
constexpr int      MOB_CALM_EXPLORER    = 2;         // цель в шапке исследователя: решение идёт за два
constexpr int      CRAB_SPEAR_CALM      = 10;        // тычок копьём — минус столько решений злости (маленькому 3 тычка, большому 4)
// Лечение тычком: маленькому — владелец: с 10 HP 2 тычка → 5 ударов по 10, 5 тычков → 9: 15 < x ≤ 16
inline int crab_spear_heal(uint16_t type) {
    return type == ITEM_CRAB_BOSS ? 16    // владелец: 10 HP + 2 тычка → 5 ударов по 10 (41…50); «такой же 16»
                                  : 16;
}

// Приручение (владелец): удар седлом по доброму приручаемому (tame_item в get_mob_stats) — шанс tame_chance %
// (редактор «Taming chance»; с оранжевой короной ×TAME_LUCK_CROWN — «Taming luck»), не повезло — обычный удар, моб
// злится. Злого седлом не приручить: удар только обновляет злость. Приручил: седло −1, моб пропадает (ящика нет), маунт
// в инвентарь, очки моба + tame_score. Маунт не влез (инвентарь полон, такого маунта нет, седло не последнее) — и моб,
// и седло пропали, [10] (владелец); такой маунт уже лежит — стакается, без [10]; седло последнее — слот освободился, маунт
// встаёт туда. В оригинале одним ударом приручался только один (убрали: на двоих уходило одно седло); у нас — сколько
// повезёт, на каждого своё седло, пока они есть (решение владельца)
inline bool mob_tame_roll(const PlayerData* p, uint16_t type) {
    // Гриф всегда злой — не приручается (владелец), хоть в таблице и есть шанс 3 % и маунт
    if (type == ITEM_VULTURE) return false;
    const MobStats st = get_mob_stats(type);
    if (st.tame_item < 0 || st.tame_chance <= 0) return false;
    const float luck = p->helmet == INV::CROWN_ORANGE ? TAME_LUCK_CROWN : 1.0f;
    return std::uniform_real_distribution<float>(0.0f, 100.0f)(mob_rng()) < st.tame_chance * luck;
}

void tame_mob(PlayerData* p, uint16_t id, uint64_t now) {
    auto it = mobs.find(id);
    if (it == mobs.end() || p->inventory[INV::SADDLE] == 0) return;
    const Mob m = it->second;
    mobs.erase(it);
    UnitData unit = make_mob_unit(m);
    unit.action = 1;   // STATE.DELETE
    queue_unit(unit);

    const MobStats st = get_mob_stats(m.type);
    p->score += st.score + st.tame_score;
    // Сначала седло, потом маунт: лог оригинала (handler_logger) — обработчик с одним аргументом (162 — седло), следом
    // gather [3, 336, 1]. Это [53] delete_one_inv_ok: в клиенте оригинала (debug/original_partlydeobf_client.js) case 53
    // зовёт тот же обработчик, и «выкинуть одну» в той же сессии — он же
    p->inventory[INV::SADDLE]--;
    unequip_if_gone(p, INV::SADDLE);
    const uint8_t pkt[2] = {53, static_cast<uint8_t>(INV::SADDLE)};
    send_to(p, std::string_view(reinterpret_cast<const char*>(pkt), sizeof(pkt)));
    give_item(p, st.tame_item, 1);   // не влез — [10], маунт пропал

    uint64_t& last = mob_respawn_last[m.type];
    last = std::max(last, now) + mob_respawn_ms(m.type);
    mob_respawns.push_back({m.type, last});
}
constexpr float    CRAB_FOLLOW_JUMP     = 150.0f;
constexpr float    CRAB_FOLLOW_SPREAD   = 75.0f;     // TODO: сверить с оригиналом — квадрат или круг, сколько

// Удар игрока по мобам. Летящий сюда не доходит (return выше в perform_attack)
// Червь: запас «стоял рядом с игроком» (Mob::rest, sandworm_tick) — в тиках: стоит +1, летит −1.25 за тик (полёт тратит в
// 1.25 раза быстрее, чем стоянка копит; по доле тика в полёте), вылезает стоя с 9 тиков, потолок 40 (~2.4 с на игроке — потом ~8 прыжков погони
// наверху). Ныряет на прыжке, если запаса меньше 6 (два порога: вылез при 9 — ещё 1–2 прыжка наверху), и от удара, если
// меньше 9 — порога выхода (бьёшь червя с запасом чуть меньше 9 — нырнул и через 1–3 тика стоя снова вылез, мигает — так и у
// оригинала, …794219547719: 242875 → 242937, 243451 → 243645, 245613 → 245732, 246162 → 246228). Укусил — 3 с не ныряет
// ни на прыжке, ни от удара (там же: после укусов 254198…256256 и 261880…263982 удары по червю с запасом 0–10 не топят
// его, а через 4 с после укусов топят каждый). TODO: сверить с оригиналом — подбор по логам (см. sandworm_tick)
constexpr float    SANDWORM_REST_STAND = 1.0f;
constexpr float    SANDWORM_REST_FLY   = 1.25f;
constexpr float    SANDWORM_REST_OUT   = 9.0f;
constexpr float    SANDWORM_REST_DIVE  = 6.0f;
// Удар топит при запасе меньше 9 тиков (= SANDWORM_REST_OUT). Было 10.5 (подбор по старому счёту запаса с дрейфом) — в нашем
// «встал, вылез, иду вбок и бью» (…794259879598) 29 нырков за минуту, каждый удар при 9–10.5 топил, мигал. Удары по
// вылезшему у оригинала (запас от каждого выхода = 9, полёт по времени): меньше 9 — нырнул 11 из 11, 9–10.5 — 8 из 18,
// 10.5–13 — 7 из 21, 13–20 — 1 из 52, выше — 1 из 190 (размытие — погрешность восстановления, у нас при пороге 10.5 оно
// вверх до ~13). Симуляция сервера на логах оригинала: «бегу и бью» нырков при 9 — 19 (факт 19), при 10.5 — 27; «стою, бегу,
// убью» 14 / 16 (факт 11); круг с ударами 7 / 12 (факт 10). TODO: сверить с оригиналом — может быть и шанс в 9–13
constexpr float    SANDWORM_REST_HIT   = SANDWORM_REST_OUT;
constexpr float    SANDWORM_REST_MAX   = 40.0f;
// Кусает, только пока запас не меньше 20 тиков (mob_bites; отсчёт укуса при этом идёт). Логи оригинала (запас восстановлен
// по пути червя): первые укусы — все при 15.2+ (25 укусов), следующие — при 11+ (92, из них 89 — при 14+); в выходах без
// укусов запас, пока игрок в радиусе, — почти всегда ниже 15 (19 из 25); укусы кончаются, когда запас падает (4…12). Так и
// выходит: встал — запас растёт, укус через 1.5 с; пошёл сразу — червь прыгает следом, запас 9…13, не кусает (владелец: «не
// сделал первый укус — уходишь, и не кусает»); укусил и убегаешь — каждый прыжок погони −4…6, ещё 2–3 укуса; встал посреди
// погони — отсчёт уже прошёл, укус, как только запас дорос (у оригинала через 67…137 мс после остановки). У нас кусал при
// 8…17 на первом и 0…10 на следующих. Порог: «вожу по кругу и бью» (…794231852571) — 35 с наверху, игрок в 21–85 px, запас
// 8…17, укусов нет, укусы — при 23+; по всем логам (77 выходов) ошибок меньше всего при 20: лишних 26, пропущенных 18 (при 15 —
// 77 и 11), есть ли укусы на выходе — верно в 73 из 77. TODO: сверить с оригиналом — порог подобран по логам
constexpr float    SANDWORM_REST_BITE  = 20.0f;
constexpr uint64_t SANDWORM_BITE_HOLD  = 3000;
inline bool sandworm_may_dive(const Mob& m, uint64_t now) { return m.bit_at == 0 || now >= m.bit_at + SANDWORM_BITE_HOLD; }

// Удар по вылезшему червю — внеочередная проверка: запаса меньше SANDWORM_REST_HIT — нырнул (в любой момент, и в полёте).
// Логи оригинала: нырки не в начале прыжка — 24 из 35 в пакете с HURT. Закопанный от удара не вылезает (вылезает сам,
// стоя, по запасу): с выходом от удара совпадение хуже
void sandworm_hit(Mob& m, uint64_t now) {
    if (m.out && m.rest < SANDWORM_REST_HIT && sandworm_may_dive(m, now)) m.out = false;
}

// ===== Что видно от удара — тиком после твоего ATTACK (HIT_EFFECT_TICKS, см. g_tick: тряска — T, ATTACK — T + 1, это — T + 2).
// У оригинала твой ATTACK приходит в сообщении N, а покраснение цели и жизнь постройки — в N+1 (~60 мс, тик): игрок —
// debug/mobdeath_1795202045392.txt (все удары, и до трёх смертей), мобы — mobdeath_1795137764132.txt (волки), червь —
// …794219547719 («HURT через ~60 мс»), стена — door_1795202927288.txt (41 из 42) и door_1795206759769 (тряска → жизнь 119 мс),
// ящик — mobdeath_1795202045392 (удар #91 → HURT ящика #92). Игрок здесь же и ранится (урон, полоски жертвы), и ответный
// урон шипа / колючки / кактуса ударившему (оригинал, debug/reply_*.txt: краснеет следующим пакетом юнитов после ATTACK). Кража — сразу (у обворованного списание пришло на
// ~60 мс раньше жизни). Ящик убитого моба — вместе с ATTACK (PendingMobDeath). Стрелы и посохи — попадание на своём тике
// due — номер общего тика (g_tick); cause — причина смерти; slow — маунт жертвы тормозит (hit_slow_count). attacker 0 — никто
struct PendingPlayerHit { uint32_t attacker; uint64_t attacker_born; uint32_t victim; uint64_t victim_born; int dmg; uint64_t due;
                          uint8_t cause; bool slow; };
std::vector<PendingPlayerHit> pending_player_hits;
// HURT_FRUIT — ягоды дикого куста (id — fruit_id): оригинал, debug/door_1795767253618.txt и …767286738.txt (куст рукой, 11
// смен из 11): сбор [3] и тряска [7] — до ATTACK, ягода у куста — следующим сообщением после него (48–75 мс). Раньше уходила
// сразу, вместе со сбором, — на два тика раньше оригинала (владелец, 2026-11-27)
constexpr uint8_t HURT_MOB = 1, HURT_CRATE = 2, HURT_BUILDING = 3, HURT_FRUIT = 4;
struct PendingHurt { uint8_t kind; uint32_t id; uint16_t action; uint64_t due; };   // юнит моба / ящика / постройки / ягод; due — g_tick
std::vector<PendingHurt> pending_hurts;

void hit_mobs(PlayerData* player, const ItemStats& weapon, uint64_t now, bool& harvested) {
    const int dmg = weapon_damage_pve(player);   // топоры по мобам — вдвое
    std::vector<uint16_t> dead, tamed;
    int saddles = player->equipped_tool == INV::SADDLE ? player->inventory[INV::SADDLE] : 0;
    for (auto& [id, m] : mobs) {
        float mx, my;
        mob_pos(m, now, mx, my);
        if (!check_hit(player, mx, my, get_unit_radii(m.type).hit, weapon)) continue;
        // Седло по доброму приручаемому — может приручиться (tame_mob); на каждого прирученного своё седло
        if (saddles > 0 && !m.angry && mob_tame_roll(player, m.type)) {
            saddles--;
            tamed.push_back(id);
            continue;
        }
        // Дикая пшеница / алоэ (владелец): без урона (вилы — 0) не собрать, лейка (1) собирает; предмет не влезет
        // (полон и такого нет) — не трогается вовсе и молча, без [10]
        const int pickup = mob_pickup_item(m.type);
        if (pickup >= 0) {
            if (dmg <= 0 || !can_take_item(player, pickup)) continue;
            harvested = true;
        }
        // Нейтральный злится от удара. Краб: копьё краба лечит и успокаивает, удар в шлеме краба злит без урона и HURT
        if (mob_neutral(m.type)) {
            if (mob_crab(m.type) && player->equipped_tool == INV::CRAB_SPEAR) {
                m.hp = std::min(get_mob_stats(m.type).life, m.hp + crab_spear_heal(m.type));
                if (m.angry) {
                    m.anger -= CRAB_SPEAR_CALM;
                    if (m.anger <= 0) { m.angry = false; m.anger = 0; }
                }
                pending_hurts.push_back({HURT_MOB, id, STATE_COLD, g_tick + HIT_EFFECT_TICKS});   // draw_crab: action & COLD — вспышка лечения
                continue;
            }
            m.angry = true;
            m.anger = mob_calm_decisions(m.type);
            if (mob_crab(m.type) && player->helmet == INV::CROWN_CRAB) continue;   // info = 1 — со следующим решением
        }
        // Червь под землёй: удар засчитан (HURT уходит, клиент под землёй его не рисует), урона нет — у оригинала HURT и при
        // info 0 (…794173095452: act 34 / 66 с info 0), а убить можно только вылезшего (154 ваншота из 154 — при info 1)
        if (!(m.type == ITEM_SAND_WORM && !m.out)) m.hp -= dmg;
        if (m.type == ITEM_SAND_WORM) sandworm_hit(m, now);   // после урона: вылез от этого удара — урон не прошёл
        // Попали по мобу, который никуда не двигается (последний выбор прыжка — ноль: стоит на игроке ближе 20 или упёрся),
        // — он поворачивается ровно влево и так стоит: fox_debug.txt (лиса на игроке), wolf_debug.txt (волк в 17 px от
        // игрока — повернулся не к нему, а влево), волк упёрся у летящего, бьёт другой — тоже влево. «Смотрит 89°» = 63.
        // Угол пересчитывается по вектору движения, у стоящего он нулевой — угол нуля выходит π (влево). В прыжке и в
        // паузе погони между прыжками вектор — последний прыжок, не поворачивается (владелец: «бежит — не вертится»).
        // Промах — угол не меняется. Сундук — нет (у оригинала угол 0)
        // Только при нулевом векторе последнего решения (m.still: стоит на игроке ближе 20 — не прыгает и не
        // поворачивается). Запертый, что сам вертится к игроку / от игрока, от ударов не поворачивается — вектор у
        // поворота есть, хоть и не сдвинулся (владелец; mobs_csv_1793610747850: дракон сел на игрока — первый удар
        // до его следующего решения угол не тронул, второй, после решения «стою», — влево)
        if (m.type != ITEM_TREASURE_CHEST && m.still && now >= m.land_at) m.angle = MOB_HIT_ANGLE;
        if (m.hp <= 0) {
            dead.push_back(id);
        } else {
            // Как в оригинале: сундук приходит в units с action = HURT (2), клиент сам держит красный ~300 мс; на следующем тике
            pending_hurts.push_back({HURT_MOB, id, STATE_HURT, g_tick + HIT_EFFECT_TICKS});
        }
    }
    for (uint16_t id : dead) kill_mob(player, id, now);
    for (uint16_t id : tamed) tame_mob(player, id, now);
}

// Цель для злого моба: клетка игрока в пределах MOB_AGGRO_CELLS от клетки моба, не летит; в шапке исследователя —
// только пока «шумит» (10 с после удара). Из нескольких — самый левый, при равном x — верхний (замер). nullptr — бродит
// Морские (sea): видят только игрока над водой — и стоящего, и летящего (владелец: рыба, кракен гонят и летящего, но не
// кусают). Над сушей, пляжем, островами — не видят вовсе, даже летящего (владелец)
// Нейтральный (neutral — его вид, см. mob_neutral): квадрат mob_neutral_cells, летящего видит; краб носящего шлем краба — нет
// no_bridge — червь: игрока на мосту не видит (владелец; бродят, а я на мосту в центре — ни одного прыжка ко мне)
// no_roof — ястреб и гриф: игрока под крышей не видят (владелец)
bool under_roof(const PlayerData* p);   // ниже, у полосок
PlayerData* mob_pick_target(float mx, float my, uint64_t now, bool sea = false, uint16_t neutral = 0, bool no_bridge = false,
                            bool no_roof = false) {
    const int mcx = static_cast<int>(mx) / CHUNK_SIZE, mcy = static_cast<int>(my) / CHUNK_SIZE;
    const int cells = neutral ? mob_neutral_cells(neutral) : MOB_AGGRO_CELLS;
    PlayerData* best = nullptr;
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* p = &players[i];
        if (!p->alive) continue;
        if (sea ? !mob_water_at(static_cast<float>(p->px), static_cast<float>(p->py)) : (p->flying && !neutral)) continue;
        if (no_bridge && bridge_at(static_cast<float>(p->px), static_cast<float>(p->py))) continue;
        if (no_roof && under_roof(p)) continue;
        if (mob_crab(neutral) && p->helmet == INV::CROWN_CRAB) continue;
        // шапка исследователя и призрак: видят только по шуму от удара (10 с)
        if ((p->helmet == INV::EXPLORER_HAT || p->ghost) && now >= p->noise_until) continue;
        const int dcx = static_cast<int>(p->px) / CHUNK_SIZE - mcx, dcy = static_cast<int>(p->py) / CHUNK_SIZE - mcy;
        if (dcx < -cells || dcx > cells || dcy < -cells || dcy > cells) continue;
        if (!best || p->px < best->px || (p->px == best->px && p->py < best->py)) best = p;
    }
    return best;
}

// За кем идут крабы: носящий шлем краба в квадрате mob_neutral_cells; из нескольких — самый левый, потом
// верхний (как цель). TODO: сверить с оригиналом — идут ли за летящим
PlayerData* mob_pick_king(float mx, float my, uint16_t type) {
    const int mcx = static_cast<int>(mx) / CHUNK_SIZE, mcy = static_cast<int>(my) / CHUNK_SIZE;
    const int cells = mob_neutral_cells(type);
    PlayerData* best = nullptr;
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* p = &players[i];
        if (!p->alive || p->helmet != INV::CROWN_CRAB) continue;
        const int dcx = static_cast<int>(p->px) / CHUNK_SIZE - mcx, dcy = static_cast<int>(p->py) / CHUNK_SIZE - mcy;
        if (dcx < -cells || dcx > cells || dcy < -cells || dcy > cells) continue;
        if (!best || p->px < best->px || (p->px == best->px && p->py < best->py)) best = p;
    }
    return best;
}

// Вода под точкой: как у игрока (клетка воды или океан за биомами), мост снимает. Без кромки у берега реки
bool point_in_water(float x, float y) {
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return false;
    if (bridge_grid[cx][cy]) return false;
    if (water_grid[cx][cy] > 0) return true;
    if (sand_grid[cx][cy]) return false;
    for (const auto& b : biomes)
        if (is_in_biome(x, y, b) || (b.type == 4 && is_in_sand(x, y, b))) return false;
    return true;
}

// Скорость прыжка моба в px/с (как в пакете). На воде −0.1 px/мс, для всех, кроме пираньи, кракена, грифа, больших
// драконов (обычного и лавового) и большого мамонта (владелец; ястреба, пламя, маленького мамонта, дракончиков,
// червя, пингвина вода замедляет). Замер: волк 130, паук 139, лиса 134 (на суше 235), кабан 199, кролик 220 (вне воды
// 320), пиранья на воде 290
constexpr double MOB_WATER_SLOW = 0.1;
uint16_t mob_speed(uint16_t type, float x, float y) {
    double s = std::round(mob_base_speed(type) * 1000.0) / 1000.0;   // 0.3f → 0.3, как в таблице оригинала
    const bool water_free = (get_mob_habitat(type) & HAB_SEA) || type == ITEM_VULTURE
                         || type == ITEM_DRAGON || type == ITEM_LAVA_DRAGON || type == ITEM_MAMMOTH;
    if (!water_free && point_in_water(x, y)) s -= MOB_WATER_SLOW;
    return static_cast<uint16_t>(std::max(0.0, s * 1000.0));   // отбрасывает дробь: 199.99… → 199
}

// Кракен бьёт постройки вокруг (владелец): в начале каждого второго прыжка, даже запертый — на каждом втором
// повороте; по расстоянию, не по клеткам. Урон — grief_kraken (building_damage) 50. Радиус 150 (владелец: 9 мостов —
// кракен сместился чуть ближе, разрушил все; мост в 153 px, кракен в (10355, 13139), мост (10250, 13250) — не доставал)
// Дракон — так же, каждый второй рывок, урон grief_dragon 90; за границей своей зоны построек не бьёт (владелец).
// Радиус 150 — догадка владельца: из r (12264, 28854) ломает мост снизу слева, сверху слева — нет (если мосты в центрах
// клеток (12150, 28950) и (12150, 28750) — это 149.0 и 154.3). TODO: сверить с оригиналом
// Лавовый — так же (владелец: радиус, каждый второй рывок). Стоит на игроке у стены (reidite_wall_lava_drag_break.txt):
// удар по стене раз в ~555 мс (33 записи лога по ~16.7 мс — кадры, хоть setInterval 10) = каждое второе решение с
// паузой погони 280, как и сделано. Урон по рейдитовой стене — треть (mob_grief_damage)
// Мамонт — так же, каждый второй рывок (владелец), урон grief_mammoth 150 (break.txt: деревянная стена 1000 HP по 15 %,
// рейдитовая 4000 по 50 → ~1.3 %; стоит на игроке — раз в ~490 мс = 8 тиков). Радиус 150: из (12297, 29408) мост
// (12250, 29550) в 149.6 достаёт, стена в клетке (12450, 29450) в 158.7 — нет
// Зимний дракончик — так же, каждое второе решение, урон grief_baby_dragon 90, и злой, и добрый (break.txt: на игроке и замер в трапке 8 тиков,
// трапка вертится 10, без цели 36 и злой, и добрый). Радиус 150: стена в 147.5 достаёт, в 150.3 и 156.7 — нет
// Лавовый дракончик — так же (break.txt): на игроке 8 тиков (486), в погоне ~1500 (каждое второе решение), урон grief_baby_lava 90:
// дерево 9 %, рейдит 0.75 %, аметист 2.57 %; радиус 150 (владелец)
constexpr float KRAKEN_GRIEF_RADIUS = 150.0f;
constexpr float DRAGON_GRIEF_RADIUS = 150.0f;
// Червь (владелец): мост (10950, 29050), червь в (11203, 28847) — не бьёт, в (11197, 28847) — бьёт, ~150 (сколько до центра
// клетки моста — так и мерили у драконов). Каждое второе решение, урон grief_sand_worm 8: break.txt — стоит на мне, дерево
// раз в 488 мс по 0.8 %, рейдит 2 из 4000 (раз в ~9.7 с на процент), аметист 0.23 %, мост 1.6 %; бьёт и крыши, и под мостом
constexpr float SANDWORM_GRIEF_RADIUS = 150.0f;
constexpr float MAMMOTH_GRIEF_RADIUS = 150.0f;
constexpr float FLAME_GRIEF_RADIUS  = 100.0f;   // владелец: пламя — 100, каждый второй рывок, урон grief_flame 50
inline float mob_grief_radius(uint16_t type) {
    switch (type) {
        case ITEM_KRAKEN: return KRAKEN_GRIEF_RADIUS;
        case ITEM_DRAGON: case ITEM_LAVA_DRAGON: case ITEM_BABY_DRAGON: case ITEM_BABY_LAVA:
            return DRAGON_GRIEF_RADIUS;   // лавовый — как обычный (владелец)
        case ITEM_SAND_WORM: return SANDWORM_GRIEF_RADIUS;
        case ITEM_FLAME:  return FLAME_GRIEF_RADIUS;
        case ITEM_MAMMOTH: return MAMMOTH_GRIEF_RADIUS;
        default:          return 0.0f;   // остальные постройки не бьют (building_damage 0)
    }
}
// Рейдитовая стена получает от мобов треть, вниз (замер владельца, info стены по 1 %): лавовый 500 → 166
// (4000 HP: 95 … 0 за 24 удара, 25-й сломал), пламя 50 → 16 (каждый процент строго через раз за 2 и 3 удара = 2.5;
// при 16.67 было бы 2, 3, 2, 2 …). Рейдитовый шип — так же (debug/break.txt: лавовый 166 — 18 ударов до 0 %, 19-й
// сломал; пламя 16; песчаный червь 8 → 2, по 15 ударов на процент). Дерево, камень, золото, алмаз, аметист — полный
// урон (break.txt, пламя 50: 5 / 3.33 / 2.5 / 2 / 1.43 % за удар; червь 8 по дереву). Владелец: треть — всему
// рейдитовому (двери, дверь с шипами); экстракторы все каменные — полный
inline int mob_grief_damage(int dmg, int building_type) {
    switch (building_type) {
        case ITEM_REIDITE_WALL: case ITEM_REIDITE_SPIKE:
        case ITEM_REIDITE_DOOR: case ITEM_REIDITE_DOOR_SPIKE:
            return dmg / 3;
        default:
            return dmg;
    }
}
void mob_grief(const Mob& m, float x, float y, uint64_t now) {
    (void)now;
    const int dmg = get_mob_stats(m.type).building_damage;
    const float radius = mob_grief_radius(m.type);
    if (dmg <= 0 || radius <= 0.0f) return;
    const int cx = static_cast<int>(x / CHUNK_SIZE), cy = static_cast<int>(y / CHUNK_SIZE);
    const int scan = static_cast<int>(std::ceil(radius / CHUNK_SIZE));
    for (int i = -scan; i <= scan; i++)
        for (int j = -scan; j <= scan; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            auto& cell = map_grid[nx][ny];
            for (auto it = cell.begin(); it != cell.end(); ) {
                StaticObject& o = *it;
                const float dx = o.x - x, dy = o.y - y;
                if (!o.is_building || dx * dx + dy * dy >= radius * radius) { ++it; continue; }
                o.health = static_cast<int16_t>(std::max(0, o.health - mob_grief_damage(dmg, o.type)));
                if (o.health <= 0) {
                    const uint32_t uid = o.uid;
                    const bool emerald = (o.type == ITEM_EMERALD_MACHINE);
                    const uint32_t owner = o.owner_pid;
                    it = cell.erase(it);
                    forget_building(uid);
                    if (emerald) emerald_machine_broken(owner, 0, get_time_ms());
                    continue;
                }
                broadcast_building_hit(o.uid, hit_push_angle(x, y, o.x, o.y));   // от моба
                auto bit = buildings.find(o.uid);
                if (bit != buildings.end() && refresh_building_life(bit->second, o)) broadcast_building(bit->second, false);
                ++it;
            }
        }
}

// Бьёт постройки моб только в родном биоме (владелец): дракон — пещера, лавовый и пламя — лава, червь — пустыня,
// мамонт — зима (владелец: в лете не бьёт),
// кракен — стоя на воде. Биом — сами клетки карты, без отступов зоны: зона дракона по x доходит до x2 + 80, а в
// оригинале дракон в трапке у правого края пещеры (8498, 3899; пещера до 8400) и чуть левее постройки не бьёт —
// у нас с зоной бил. Владелец: у большого дракона теперь как в оригинале (сам залетает в трапку у края пещеры и не бьёт;
// по старым видео — так и было, хотя разработчик оригинала задумывал «бьют всегда и везде»).
// Лавовый — владельца устраивает как есть (бьёт и на границе)
inline bool mob_grief_home(const Mob& m, float x, float y) {
    if (mob_is_sea(m.type)) return mob_water_at(x, y);
    if (m.biome < 0 || m.biome >= static_cast<int>(biomes.size())) return true;
    const BiomeRect& b = biomes[m.biome];
    return x >= b.x1 && x < b.x2 && y >= b.y1 && y < b.y2;
}

// Мамонт вне зоны, игрок вышел из квадрата агра — идёт домой мелкими шагами: из клетки в клетку 100×100 (в центр
// соседней, 100 или 141 px), следующий шаг — на первом тике после посадки (MOB_PATH_TICKS). Лог обхода
// (mobs_csv_1793707307241, стена x 10250, y 28250…28450, зона от x 10300): (9876, 28328) → (9950, 28250) → (10050, 28150)
// → (10150, 28050) → (10250, 27950) → (10350, 28050), посадка → решение 32–85 мс; в зоне — снова бродит. Владелец: в
// оригинале pathfind, природу и постройки обходит заранее, коллизия не отключается; «шёл рандомно по углу в сторону
// своего биома и обходил препятствия». Сделано: расстояние в шагах до зоны по клеткам (поиск в ширину от всех
// свободных клеток зоны, 8 соседей, по диагонали — если свободны обе боковые; клетка занята, если её центр ближе
// col_radius + 25 + MOB_PATH_MARGIN к коллизии), шаг — в соседнюю клетку на шаг ближе: туда же, куда прошлый шаг, если
// можно (логи …708579527, …708632569 — прямыми отрезками: 10 шагов влево подряд, потом 4 по диагонали), иначе случайно
// из подходящих. Пути нет — шаг MOB_PATH_STEP к ближайшей точке зоны с разбросом ±MOB_BORDER_SPREAD, упрётся — mob_trace.
// Шаг в клетку зоны — следующее решение (уже бродит) через mob_wander_ticks от решения, а не от посадки (логи: 1020,
// 995 мс от шага 141 px до первого бродячего прыжка; ещё раз 1487 — TODO: сверить с оригиналом).
// (Лог …705021724 — с воды одним прыжком 891 px; владелец: «он не одним прыжком идёт, а кучей мелких».)
constexpr float    MOB_PATH_MARGIN = 50.0f;   // TODO: сверить с оригиналом (в логе стену обошёл на 3 клетки выше её края)
constexpr int      MOB_PATH_PAD    = 20;      // поиск — в прямоугольнике «моб — ближайшая точка зоны» ± столько клеток
constexpr float    MOB_PATH_STEP   = 141.0f;
constexpr uint64_t MOB_PATH_TICKS  = 0;       // пауза после шага домой, тиков после посадки
// Краб вне зоны идёт домой (лог mobs_csv_1793743264427, 49 крабов уведены влево от зоны на ~1800 px, 1154 шага):
// бродячий квадрат ±150, но по оси, где до зоны надо идти, — только к ней (dx 0…150 равномерно, dy ±150 — зона по y
// рядом), пауза бродячего, игрок в квадрате — погони (см. mob_neutral: краб дальше 3 клеток — 1073, ближе — 280; кабан
// …794051712513 дальше 2 клеток — 1073, ближе — 284; прежний вывод «пауза погони» был из-за игрока рядом); в зоне — снова бродит. Шаг назад — редко (37 из 1154) и после паузы бродячего
// (медиана 1036; владелец: «споткнулись об препятствие — один шаг назад и дальше в сторону биома»): шаг упёрся
// (mob_trace) — пауза бродячего и следующий шаг в любую сторону квадрата. По логу 32 из 37 — после шага обычной длины:
// владелец — просто так назад не идут, это шаг, укороченный деревом
void mob_step_home(Mob& m, float sx, float sy, float& gx, float& gy) {
    float zx = sx, zy = sy;
    clamp_to_mob_bounds(m.biome, m.type, zx, zy);
    const float j = mob_wander_jump(m.type);
    auto axis = [&](float need) {
        if (m.home_back || std::fabs(need) < 1.0f) return std::uniform_real_distribution<float>(-j, j)(mob_rng());
        const float d = std::uniform_real_distribution<float>(0.0f, j)(mob_rng());
        return need > 0.0f ? d : -d;
    };
    gx = sx + axis(zx - sx);
    gy = sy + axis(zy - sy);
    m.home_back = false;
}

// Ястреб бродит по всей зоне: точка в квадрате ±HAWK_WANDER_JUMP, но только внутри зоны — равномерно, без среза
// (1097 прыжков: цель от старта не зависит, у краёв зоны скопления нет, |dx| до 1991, |dy| до 1629 при зоне 2350 × 1650).
// Вне зоны по оси — только к ней (увёл за биом: 42 прыжка, dx 63…1882, в среднем 942, y — в пределах зоны)
// Пауза — как у нейтральных: 17 тиков, игрок в квадрате ±3 от точки взлёта — 4 (mob_neutral_cells)
constexpr float HAWK_WANDER_JUMP = 2000.0f;
void hawk_wander(const Mob& m, float sx, float sy, float& gx, float& gy) {
    float x1 = sx - HAWK_WANDER_JUMP, x2 = sx + HAWK_WANDER_JUMP, y1 = sy - HAWK_WANDER_JUMP, y2 = sy + HAWK_WANDER_JUMP;
    if (m.biome >= 0 && m.biome < static_cast<int>(biomes.size())) {
        const MobBounds r = mob_bounds(biomes[m.biome], m.type);
        auto axis = [](float s, float z1, float z2, float& lo, float& hi) {
            lo = s < z1 ? s : std::max(lo, z1);   // за зоной — от себя к ней
            hi = s > z2 ? s : std::min(hi, z2);
            if (hi < lo) hi = lo;
        };
        axis(sx, r.x1, r.x2, x1, x2);
        axis(sy, r.y1, r.y2, y1, y2);
    }
    gx = std::uniform_real_distribution<float>(x1, x2)(mob_rng());
    gy = std::uniform_real_distribution<float>(y1, y2)(mob_rng());
}

void mob_path_home(const Mob& m, float sx, float sy, float& gx, float& gy) {
    float hx = sx, hy = sy;
    clamp_to_mob_bounds(m.biome, m.type, hx, hy);
    const int scx = std::clamp(static_cast<int>(sx) / CHUNK_SIZE, 0, WORLD_CHUNKS_W - 1);
    const int scy = std::clamp(static_cast<int>(sy) / CHUNK_SIZE, 0, WORLD_CHUNKS_H - 1);
    const int tcx = std::clamp(static_cast<int>(hx) / CHUNK_SIZE, 0, WORLD_CHUNKS_W - 1);
    const int tcy = std::clamp(static_cast<int>(hy) / CHUNK_SIZE, 0, WORLD_CHUNKS_H - 1);
    const int x1 = std::max(0, std::min(scx, tcx) - MOB_PATH_PAD), x2 = std::min(WORLD_CHUNKS_W - 1, std::max(scx, tcx) + MOB_PATH_PAD);
    const int y1 = std::max(0, std::min(scy, tcy) - MOB_PATH_PAD), y2 = std::min(WORLD_CHUNKS_H - 1, std::max(scy, tcy) + MOB_PATH_PAD);
    const int w = x2 - x1 + 1, h = y2 - y1 + 1;
    auto idx = [&](int cx, int cy) { return (cy - y1) * w + (cx - x1); };
    auto center = [](int c) { return static_cast<float>(c * CHUNK_SIZE + CHUNK_SIZE / 2); };
    std::vector<uint8_t> busy(static_cast<size_t>(w * h), 0);
    // Занятые клетки: объекты из окна и на MAX_COL_RADIUS вокруг
    const int scan = static_cast<int>(std::ceil((MAX_COL_RADIUS + MOB_COLLISION + MOB_PATH_MARGIN) / CHUNK_SIZE));
    for (int ox = std::max(0, x1 - scan); ox <= std::min(WORLD_CHUNKS_W - 1, x2 + scan); ox++)
        for (int oy = std::max(0, y1 - scan); oy <= std::min(WORLD_CHUNKS_H - 1, y2 + scan); oy++)
            for (const auto& o : map_grid[ox][oy]) {
                if (o.col_radius <= 0.0f) continue;
                const float r = o.col_radius + MOB_COLLISION + MOB_PATH_MARGIN;
                const int rc = static_cast<int>(std::ceil(r / CHUNK_SIZE));
                const int ocx = static_cast<int>(o.x) / CHUNK_SIZE, ocy = static_cast<int>(o.y) / CHUNK_SIZE;
                for (int cx = std::max(x1, ocx - rc); cx <= std::min(x2, ocx + rc); cx++)
                    for (int cy = std::max(y1, ocy - rc); cy <= std::min(y2, ocy + rc); cy++) {
                        const float ddx = center(cx) - o.x, ddy = center(cy) - o.y;
                        if (ddx * ddx + ddy * ddy < r * r) busy[idx(cx, cy)] = 1;
                    }
            }
    busy[idx(scx, scy)] = 0;   // где стоит — туда можно
    // Расстояние в шагах до зоны от каждой клетки: поиск в ширину сразу от всех свободных клеток зоны
    auto corner_ok = [&](int cx, int cy, int dx, int dy) {   // по диагонали — если свободны обе боковые
        return !(dx && dy) || (!busy[idx(cx + dx, cy)] && !busy[idx(cx, cy + dy)]);
    };
    std::vector<int> dist(static_cast<size_t>(w * h), -1);
    std::vector<int> queue;
    queue.reserve(static_cast<size_t>(w * h));
    for (int cx = x1; cx <= x2; cx++)
        for (int cy = y1; cy <= y2; cy++)
            if (!busy[idx(cx, cy)] && in_mob_bounds(m.biome, m.type, center(cx), center(cy))) {
                dist[idx(cx, cy)] = 0;
                queue.push_back(idx(cx, cy));
            }
    const int start = idx(scx, scy);
    for (size_t q = 0; q < queue.size() && dist[start] < 0; q++) {
        const int cur = queue[q], ccx = x1 + cur % w, ccy = y1 + cur / w;
        for (int dx = -1; dx <= 1; dx++)
            for (int dy = -1; dy <= 1; dy++) {
                const int nx = ccx + dx, ny = ccy + dy;
                if ((!dx && !dy) || nx < x1 || nx > x2 || ny < y1 || ny > y2) continue;
                const int ni = idx(nx, ny);
                if (busy[ni] || dist[ni] >= 0 || !corner_ok(ccx, ccy, dx, dy)) continue;
                dist[ni] = dist[cur] + 1;
                queue.push_back(ni);
            }
    }
    if (dist[start] > 0) {
        // Шаг — в соседнюю клетку на шаг ближе к зоне; можно так же, как прошлый шаг, — туда (логи: прямыми отрезками,
        // 10 шагов влево подряд, потом 4 по диагонали), иначе случайно из подходящих
        const int pdx = (m.tx > m.x + 1.0f) - (m.tx < m.x - 1.0f), pdy = (m.ty > m.y + 1.0f) - (m.ty < m.y - 1.0f);
        std::vector<std::pair<int, int>> next;
        bool keep = false;
        for (int dx = -1; dx <= 1; dx++)
            for (int dy = -1; dy <= 1; dy++) {
                const int nx = scx + dx, ny = scy + dy;
                if ((!dx && !dy) || nx < x1 || nx > x2 || ny < y1 || ny > y2) continue;
                if (dist[idx(nx, ny)] != dist[start] - 1 || !corner_ok(scx, scy, dx, dy)) continue;
                if (dx == pdx && dy == pdy) keep = true;
                next.push_back({dx, dy});
            }
        if (!next.empty()) {
            const std::pair<int, int> d = keep ? std::make_pair(pdx, pdy)
                : next[std::uniform_int_distribution<size_t>(0, next.size() - 1)(mob_rng())];
            gx = center(scx + d.first);
            gy = center(scy + d.second);
            return;
        }
    }
    if (dist[start] == 0) { gx = hx; gy = hy; return; }   // клетка уже в зоне, сам моб чуть за краем
    // Пути нет — в сторону зоны со случайным углом
    const float a = std::atan2(hy - sy, hx - sx)
                  + std::uniform_real_distribution<float>(-MOB_BORDER_SPREAD, MOB_BORDER_SPREAD)(mob_rng());
    gx = sx + std::cos(a) * MOB_PATH_STEP;
    gy = sy + std::sin(a) * MOB_PATH_STEP;
}

// Следующий прыжок моба (приземлился и отстоял паузу). Агр проверяется здесь (замер).
// Граница биома (требование владельца): злой, игрок за границей и стоит, а моб из-за среза сдвинуться не может —
// прыгает за границу в сторону игрока (случайно в ±45°, 150, но не дальше 99 за зону), после обычной паузы погони
// срезом по оси возвращается под игрока на границу — и снова, без остановок. Игрок идёт — моб идёт вдоль границы и не выпрыгивает
// Большой дракон: в оригинале вне зоны 15 с сам улетает вглубь, даже если игрок рядом (лог: из трапки через 15.1 с,
// игрок в квадрате агра, оба раза в (12150, 29250); редактор: «go back home after 15 seconds out of it»).
// Владелец: НЕ делать — улетает только когда игрок вышел из квадрата агра
// Червь (93 в оригинале; логи …794162638457 бродят, я на мосту, …163118196 погоня, …163438165 / …163707614 / …163586249
// ваншоты, …164819655 / …164862817 убегаю, на мост): всегда злой, квадрат ±2, пауза погони 4 тика, бродит ±300 за 9 тиков.
// info & 1 — вылез (по нему проходит урон: все 40 ваншотов — при info 1), 0 — под землёй. Вылезает и ныряет — sandworm_tick.
void mob_next_jump(Mob& m, uint64_t now) {
    const float sx = m.tx, sy = m.ty;   // приземлился в цель
    const bool sea = mob_is_sea(m.type);
    const bool roams = mob_leaves_home(m.type);  // большой дракон, мамонт: за игроком уходит из зоны
    const bool flies = mob_flies_home(m.type);   // домой — сквозь всё (драконы); мамонт — в обход, mob_path_home
    mob_rehome(m, sx, sy);   // несушка вне зоны — родной ближайший из её биомов
    // В зоне — с допуском 1 px: мамонт, дошедший бродя до края зоны, вставал на тысячные за краем (накопленная ошибка
    // шагов mob_trace), считался «вне зоны», а шаг домой короче 0.5 — не прыжок: стоял на границе зимы и леса вечно
    float zx = sx, zy = sy;
    clamp_to_mob_bounds(m.biome, m.type, zx, zy);
    const bool home_zone = (zx - sx) * (zx - sx) + (zy - sy) * (zy - sy) < 1.0f;
    // Кракен, драконы, пламя, мамонт: постройки — на каждом втором решении, только в родном биоме (счёт идёт всё равно)
    // Червь — и из-под земли (владелец), от m.out не зависит
    if (mob_grief_radius(m.type) > 0.0f && (m.grief_flip = !m.grief_flip) && mob_grief_home(m, sx, sy))
        mob_grief(m, sx, sy, now);
    // Нейтральный: злой гонится, добрый бродит, но с паузой погони, если игрок в квадрате (mob_neutral). Краб: гнаться
    // не за кем, а рядом шлем краба — идёт за ним, и злой, и добрый
    PlayerData* target = nullptr;
    PlayerData* king = nullptr;
    bool seen = false;
    if (mob_neutral(m.type)) {
        if (m.angry && m.anger <= 0) m.angry = false;   // отстоял своё — это решение уже бродячее (mob_neutral)
        PlayerData* near = mob_pick_target(sx, sy, now, false, m.type, false, m.type == ITEM_HAWK);
        if (m.angry) target = near;
        else seen = near != nullptr;
        if (!target && mob_crab(m.type)) king = mob_pick_king(sx, sy, m.type);
    } else {
        target = mob_pick_target(sx, sy, now, sea, 0, m.type == ITEM_SAND_WORM, m.type == ITEM_VULTURE);
    }
    uint8_t mode = sea ? MT_SEA : 0;
    if (sea && target && target->flying && std::uniform_int_distribution<int>(0, 2)(mob_rng()) == 0) mode |= MT_EDGE_FREE;
    float gx, gy;
    bool chase = false, border = false, probed = false, home = false, standing = false, flee = false;
    if (target && mob_flees(m.type)) {
        // Убегает (кролик): ровно на MOB_FLEE_JUMP от игрока, срез по зоне и коллизия — как у бродячего; пауза погони
        chase = flee = true;
        float ax = sx - static_cast<float>(target->px), ay = sy - static_cast<float>(target->py);
        float ad = std::sqrt(ax * ax + ay * ay);
        if (ad < 0.5f) {   // игрок ровно в центре — в случайную сторону. TODO: сверить с оригиналом
            const float a = std::uniform_real_distribution<float>(0.0f, PI_2)(mob_rng());
            ax = std::cos(a); ay = std::sin(a); ad = 1.0f;
        }
        gx = sx + ax / ad * MOB_FLEE_JUMP;
        gy = sy + ay / ad * MOB_FLEE_JUMP;
    } else if (target) {
        chase = true;
        gx = static_cast<float>(target->px);
        gy = static_cast<float>(target->py);
        const float dx = gx - sx, dy = gy - sy, d = std::sqrt(dx * dx + dy * dy);
        if (d > MOB_CHASE_JUMP_MAX) { gx = sx + dx / d * MOB_CHASE_JUMP_MAX; gy = sy + dy / d * MOB_CHASE_JUMP_MAX; }
        // Граница (требование владельца, старое поведение): игрок за границей стоит, а моб из-за среза на границе
        // сдвинуться не может — прыгает в сторону игрока (±45°), не дальше 99 за границу. Дракону граница не мешает
        float cx = gx, cy = gy;
        clamp_to_mob_bounds(m.biome, m.type, cx, cy);
        const bool stuck = (cx - sx) * (cx - sx) + (cy - sy) * (cy - sy) < 1.0f;
        border = !roams && !in_mob_bounds(m.biome, m.type, gx, gy) && home_zone && stuck && !target->is_moving
              && m.type != ITEM_SAND_WORM;   // червь за границу не прыгает — стоит у края (ниже)
        if (border && d >= 0.5f) {
            const float a = std::atan2(dy, dx)
                          + std::uniform_real_distribution<float>(-MOB_BORDER_SPREAD, MOB_BORDER_SPREAD)(mob_rng());
            const float ux = std::cos(a), uy = std::sin(a);
            float len = MOB_RETRY_JUMP;
            if (m.biome >= 0 && m.biome < static_cast<int>(biomes.size())) {
                // Вдоль луча до линии в MOB_BORDER_OUT за зоной
                const MobBounds r = mob_bounds(biomes[m.biome], m.type);
                if (ux > 1e-6f)  len = std::min(len, (r.x2 + MOB_BORDER_OUT - sx) / ux);
                if (ux < -1e-6f) len = std::min(len, (r.x1 - MOB_BORDER_OUT - sx) / ux);
                if (uy > 1e-6f)  len = std::min(len, (r.y2 + MOB_BORDER_OUT - sy) / uy);
                if (uy < -1e-6f) len = std::min(len, (r.y1 - MOB_BORDER_OUT - sy) / uy);
                len = std::max(len, 0.0f);
            }
            gx = sx + ux * len;
            gy = sy + uy * len;
        }
        // На луче к игроку препятствие в квадрате 5×5 клеток вокруг моба — цель до упора в него, хоть за игроком
        float hit = 0.0f;
        if (!border && d >= 0.5f && (roams || home_zone) && !mob_no_collision(m.type) && mob_wall_probe(sx, sy, dx / d, dy / d, hit, mode)) {
            gx = sx + dx / d * hit;
            gy = sy + dy / d * hit;
            probed = true;
        }
        // Игрок ближе MOB_CHASE_NEAR — не прыгает и не поворачивается, стоит (логи: волк в 17 px от стоящего игрока
        // 16 с не двигался — 9 раз; с 20 и 21 px прыгал ровно на 20.0 / 21.0, паук — от 21.9)
        if (d < MOB_CHASE_NEAR) { gx = sx; gy = sy; border = false; probed = false; standing = true; }
    } else if (king) {
        // Идёт за шлемом краба: ровно CRAB_FOLLOW_JUMP к случайной точке у игрока (и мимо неё — у игрока перепрыгивает),
        // дальше — как убегающий: срез по зоне, коллизия, упёрся — пробует выпрыгнуть, пауза погони
        chase = flee = true;
        std::uniform_real_distribution<float> off(-CRAB_FOLLOW_SPREAD, CRAB_FOLLOW_SPREAD);
        float ax = static_cast<float>(king->px) + off(mob_rng()) - sx;
        float ay = static_cast<float>(king->py) + off(mob_rng()) - sy;
        float ad = std::sqrt(ax * ax + ay * ay);
        if (ad < 0.5f) {
            const float a = std::uniform_real_distribution<float>(0.0f, PI_2)(mob_rng());
            ax = std::cos(a); ay = std::sin(a); ad = 1.0f;
        }
        gx = sx + ax / ad * CRAB_FOLLOW_JUMP;
        gy = sy + ay / ad * CRAB_FOLLOW_JUMP;
    } else if (m.type == ITEM_HAWK) {
        hawk_wander(m, sx, sy, gx, gy);   // ястреб: и бродит, и возвращается в зону — без среза и коллизии
    } else if (roams && !home_zone && m.type != ITEM_VULTURE) {   // гриф — бродячим прыжком со срезом, ниже
        // Дракон вне зоны, игрок вышел из квадрата агра — сразу в ближайшую точку зоны (лог, 13 возвратов: решение —
        // первое после выхода игрока из квадрата; из трапки 7 раз ровно по оси, (12866, 29250) → (12680, 29250)).
        // Из-за верхней границы садился со сдвигом вдоль края −62…+94 px (5 раз), из-за правой +60 — владелец: делать
        // ровно ближайшую (сдвиг — то ли прошлый прыжок, то ли ±100, то ли невидимый прыжок). Мамонт — с коллизией в обход
        if (flies) {
            gx = sx; gy = sy;
            clamp_to_mob_bounds(m.biome, m.type, gx, gy);
        } else {
            if (mob_steps_home(m.type)) mob_step_home(m, sx, sy, gx, gy);
            else mob_path_home(m, sx, sy, gx, gy);
        }
        home = true;
    } else {
        std::uniform_real_distribution<float> off(-mob_wander_jump(m.type), mob_wander_jump(m.type));
        gx = sx + off(mob_rng());
        gy = sy + off(mob_rng());
        // Червь у края зоны (владелец, 2026-11-21): ушёл от него игрок, у края стоявший, — прыгает от воды в обратную
        // сторону под случайным углом, а не вдоль края. Точка за краем отражается внутрь по своей оси (срез ниже — на
        // случай, если и отражённая за краем)
        if (m.type == ITEM_SAND_WORM && m.biome >= 0 && m.biome < static_cast<int>(biomes.size())) {
            const MobBounds r = mob_bounds(biomes[m.biome], m.type);
            if (gx < r.x1 || gx > r.x2) gx = 2.0f * sx - gx;
            if (gy < r.y1 || gy > r.y2) gy = 2.0f * sy - gy;
        }
    }
    // Бродя, не сдвинулся — смотрит в случайную точку ДО среза по зоне (владелец: запертый у края зоны дракон в
    // оригинале вертится во все стороны; у нас после среза — только ровно влево, ровно вверх и влево-вверх)
    const float raw_x = gx - sx, raw_y = gy - sy;
    // Бродя — срез по зоне; дракон в погоне и в полёте домой — нет
    if (!border && !(roams && (chase || home)) && m.type != ITEM_HAWK) clamp_to_mob_bounds(m.biome, m.type, gx, gy);
    gx = std::clamp(gx, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f);
    gy = std::clamp(gy, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f);
    if (sea) sea_clamp(sx, sy, gx, gy);
    const bool wander = !chase && !home;
    float aim_x = (wander || flee) ? raw_x : gx - sx, aim_y = (wander || flee) ? raw_y : gy - sy;   // куда хотел — для угла, если не сдвинулся
    // Червь, игрок за краем зоны: за границу не прыгает — стоит и смотрит на игрока, решает как стоя на нём (вылезает, бьёт
    // постройки); игрок идёт вдоль края — червь вдоль него по свободной оси (срез). Владелец, старое поведение оригинала
    // (стоит на игроке ближе MOB_CHASE_NEAR — это не край: угол не трогаем, удар повернёт его влево, лог …794176445326)
    if (m.type == ITEM_SAND_WORM && chase && !standing && target && (gx - sx) * (gx - sx) + (gy - sy) * (gy - sy) < 0.25f) {
        gx = sx; gy = sy;
        standing = true;
        aim_x = static_cast<float>(target->px) - sx; aim_y = static_cast<float>(target->py) - sy;
    }
    // Цель — упор в препятствие: упёрся, даже если до него 0 (стоит вплотную — mob_trace на нуле не скажет).
    // Прыжок за границу и обратно (моб за границей) коллизию не видит — владелец: «у границы игнорирует деревья и
    // коллизию»; иначе дерево у края зоны держало волка на месте. Дракон: в погоне вне зоны коллизия обычная (трапка
    // за границей держала его десятки секунд), а домой летит сквозь всё (владелец). Мамонт и домой идёт с коллизией
    const bool outside = !home_zone && !roams;
    const bool blocked = (border || outside || (home && flies) || mob_no_collision(m.type)) ? false : (mob_trace(sx, sy, gx, gy, mode) || probed);
    const bool steps = home && mob_steps_home(m.type);   // краб идёт домой: упёрся — следующий шаг свободный
    if (steps && blocked) m.home_back = true;
    if (sea) sea_clamp(sx, sy, gx, gy);   // упор / откат на сушу (владелец: зажатые в деревьях рыбы вылезали) — срез

    // Погоня, а путь к игроку упёрся сразу — по очереди (лог «трапка», mobs_csv_1793267240632.txt: запертые медведи
    // раз в 305 мс смотрят то ровно на игрока, то ровно от него; так же кракен, оба дракона):
    // 1) упёрся к игроку — только поворачивается на игрока, больше в этом решении ничего;
    // 2) следующее решение — прыжок MOB_RETRY_JUMP в случайную сторону («пытается с разных сторон зайти»; у стены
    //    удачные уходят до ±90° от направления «от игрока»). Упёрся и он — поворачивается ровно от игрока;
    // дальше снова к игроку. Препятствие на луче в квадрате ±2 клетки — до упора в него, хоть дальше 150 (замер: волк
    // у двери прыгнул 210 до упора в ёлку t5). Не сдвинулся — следующее решение через 5 тиков (поворот на месте)
    const float bx = gx - sx, by = gy - sy;
    const bool stuck_try = chase && !flee && !border && blocked && bx * bx + by * by < 1.0f;   // убегающий упёрся — ниже, своё
    bool hold = false;   // решение есть (тики, постройки), но угол прежний
    // Замер в трапке (игрок стоит, повороты кончились, в сторону не пускает) — стоит, как на игроке: удар — влево
    // (владелец: «остановился и смотрит на меня — бью, поворачивается влево»). Пропуск поворота, пока игрок идёт
    // (mob_stuck_same) или пока вертится (mob_stuck_slow, mob_stuck_skip), — нет: удары его не поворачивают
    bool frozen = false;
    if (flee && blocked && bx * bx + by * by < 1.0f) {   // убегающий упёрся — пробует выпрыгнуть (см. mob_flees)
        const float a = std::uniform_real_distribution<float>(0.0f, PI_2)(mob_rng());
        const float rux = std::cos(a), ruy = std::sin(a);
        float rlen = MOB_RETRY_JUMP;
        mob_wall_probe(sx, sy, rux, ruy, rlen, mode);
        gx = sx + rux * rlen;
        gy = sy + ruy * rlen;
        clamp_to_mob_bounds(m.biome, m.type, gx, gy);
        gx = std::clamp(gx, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f);
        gy = std::clamp(gy, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f);
        mob_trace(sx, sy, gx, gy, mode);
        if ((gx - sx) * (gx - sx) + (gy - sy) * (gy - sy) < MOB_RETRY_MIN * MOB_RETRY_MIN) { gx = sx; gy = sy; }
        aim_x = rux; aim_y = ruy;   // не вышло — смотрит туда, куда пробовал
    }
    if (!stuck_try) m.seen_valid = false;
    if (stuck_try) {
        const float to_x = static_cast<float>(target->px) - sx, to_y = static_cast<float>(target->py) - sy;
        // Игрок стоит (то же место, что на прошлом решении) — один раз решаем: замрёт после calm_left поворотов или
        // вертится, пока стоит (см. mob_stuck_calm). Игрок идёт — доля решений без поворота (mob_stuck_same)
        const float tpx = static_cast<float>(target->px), tpy = static_cast<float>(target->py);
        const bool player_still = m.seen_valid && tpx == m.seen_x && tpy == m.seen_y;
        if (!player_still) m.calm_rolled = false;
        m.seen_valid = true; m.seen_x = tpx; m.seen_y = tpy;
        if (player_still && !m.calm_rolled) {
            m.calm_rolled = true;
            m.calm_left = mob_stuck_calm(m.type);
            m.slow_mode = m.calm_left == MOB_NEVER_CALM ? mob_stuck_slow(m.type) : 0;
            m.slow_skipped = false;
        }
        bool same;
        bool calm_now = false;
        // Игрок на прямой последнего прыжка, в любую сторону от моба — замер сразу, без поворотов, игрок волен ходить вдоль
        // прямой; сошёл с неё — снова вертится (владелец: горизонталь, вертикаль, диагональ). Логи трапок, 54 стоянки дракона и
        // зимнего дракончика: отклонение меньше 3° — замерли 9 из 11, 3–8° — 0 из 4
        const float to_len = std::sqrt(to_x * to_x + to_y * to_y);
        const bool has_line = m.line_x != 0.0f || m.line_y != 0.0f;
        if (has_line && std::fabs(m.line_x * to_y - m.line_y * to_x) < MOB_LINE_FREEZE * to_len) {
            same = calm_now = true;
        } else if (player_still) {
            if (m.calm_left == 0) {
                same = calm_now = true;           // замер — стоит так, пока игрок не сдвинется
            } else if (m.calm_left != MOB_NEVER_CALM) {
                same = false;
                m.calm_left--;
            } else {
                // Вертится: медленно — пропуск перед каждым поворотом своего вида, иначе редкий случайный пропуск
                const bool next_toward = !m.retry_next;
                const bool slow_here = (m.slow_mode == MOB_SLOW_BEFORE_TOWARD && next_toward) ||
                                       (m.slow_mode == MOB_SLOW_BEFORE_AWAY && !next_toward);
                if (slow_here && !m.slow_skipped) {
                    same = true;
                    m.slow_skipped = true;
                } else {
                    m.slow_skipped = false;
                    same = m.slow_mode == 0 && mob_stuck_skip(m.type);
                }
            }
        } else {
            same = std::uniform_real_distribution<float>(0.0f, 1.0f)(mob_rng()) < mob_stuck_same(m.type);
        }
        // Попытка прыжка MOB_RETRY_JUMP в случайную сторону; true — упор (сдвиг меньше MOB_RETRY_MIN, стоит на месте).
        // Замер (mobs_csv_1793619072616, дракон ровно в углу 4 построек — 2 рейдитовые стены, 2 двери): ~100 попыток
        // в сторону за минуту, сдвинулся 7 раз по 1 px, в остальном — ровно от игрока. У нас в углу до построек 70.7 при
        // коллизии 70 — щель 0.7 px: попытка сдвигала на 0.7 и он смотрел в случайную сторону («ебануто вертится»)
        auto side_jump = [&](float& rux, float& ruy) {
            const float a = std::uniform_real_distribution<float>(0.0f, PI_2)(mob_rng());
            rux = std::cos(a); ruy = std::sin(a);
            float rlen = MOB_RETRY_JUMP;
            mob_wall_probe(sx, sy, rux, ruy, rlen, mode);
            gx = sx + rux * rlen;
            gy = sy + ruy * rlen;
            if (!roams) clamp_to_mob_bounds(m.biome, m.type, gx, gy);   // дракон в погоне зоной не ограничен
            gx = std::clamp(gx, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f);
            gy = std::clamp(gy, 1.0f, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f);
            if (sea) sea_clamp(sx, sy, gx, gy);
            mob_trace(sx, sy, gx, gy, mode);
            if (sea) sea_clamp(sx, sy, gx, gy);
            const bool stuck = (gx - sx) * (gx - sx) + (gy - sy) * (gy - sy) < MOB_RETRY_MIN * MOB_RETRY_MIN;
            if (stuck) { gx = sx; gy = sy; }
            return stuck;
        };
        if (same) {
            // Угол прежний — но попытку в сторону всё равно делает: свободно — уходит (владелец: дракон у трапки снаружи
            // в (8402, 3899) стоял, хотя с одной стороны выход открыт — замер не пускал искать выход)
            float rux, ruy;
            if (side_jump(rux, ruy)) {
                hold = true;
                frozen = calm_now;
            } else {
                aim_x = rux * MOB_RETRY_JUMP; aim_y = ruy * MOB_RETRY_JUMP;
                m.retry_next = false;
            }
        } else if (!m.retry_next) {
            aim_x = to_x; aim_y = to_y;
            // Пламя смотрит на игрока 1–3 решения подряд, потом одно — попытка в сторону (см. mob_toward_decisions)
            if (m.toward_left == 0) m.toward_left = mob_toward_decisions(m.type);
            if (--m.toward_left == 0) m.retry_next = true;
        } else {
            m.retry_next = false;
            float rux, ruy;
            const bool stuck = side_jump(rux, ruy);
            aim_x = stuck ? -to_x : rux * MOB_RETRY_JUMP;
            aim_y = stuck ? -to_y : ruy * MOB_RETRY_JUMP;
        }
    }

    const float dx = gx - sx, dy = gy - sy, len = std::sqrt(dx * dx + dy * dy);
    // Конец прыжка на воде (не мост) — медленнее на 0.1 px/мс, кроме морских (замер: волк 130, паук 139, кабан 199;
    // по таблице 230 / 240 / 300). Считает в double, как оригинал: 0.24 − 0.1 = 0.13999… → 139
    m.speed = mob_speed(m.type, gx, gy);
    const float speed = m.speed / 1000.0f;   // px/мс
    m.x = sx; m.y = sy;
    m.tx = gx; m.ty = gy;
    m.jump_at = now;
    m.land_at = now + (speed > 0.0f ? static_cast<uint64_t>(len / speed) : 0);
    m.last_len = len;
    if (len >= MOB_LINE_JUMP) { m.line_x = dx / len; m.line_y = dy / len; }
    // Упёрся и не сдвинулся — всё равно поворачивается туда, куда хотел (замер: волк между двумя деревьями
    // ~1,7 с стоит и вертится туда-сюда раз в ~300 мс). На игроке (некуда) — угол не меняет
    const bool moved = len >= 0.5f;
    // Злой краб: решение с целью — злость на одно меньше (mob_neutral)
    if (m.angry && target)
        m.anger -= target->helmet == INV::EXPLORER_HAT ? MOB_CALM_EXPLORER : 1;
    if (moved || !chase) { m.retry_next = false; m.toward_left = 0; }
    m.still = frozen || (!hold && !(moved || aim_x * aim_x + aim_y * aim_y >= 0.25f));   // ни прыжка, ни поворота — вектор нулевой
    if (!m.still && !hold) {
        // Угол моба в пакете = направление прыжка − 90° (замер: в логе оригинала «куда 270°» → «смотрит 179°»;
        // без поправки волк, идущий вправо, смотрел вниз). Дробь отбрасывается: 179° — это 127 (127.5 вниз), с
        // округлением было бы 128 = 181°; так же «влево» после удара — 63 (89°), а не 64 (90°)
        float ang = (moved ? std::atan2(dy, dx) : std::atan2(aim_y, aim_x)) - PI_2 / 4.0f;
        if (ang < 0) ang += PI_2;
        m.angle = static_cast<uint8_t>(static_cast<int>(ang / PI_2 * 255.0f) & 0xFF);
    }
    // Паузы — в тиках (см. mob_wander_ticks): посадка — первый тик после решения, когда уже долетел (стоит на игроке —
    // без неё), и от неё пауза погони / бродячего.
    // Дракон после возврата на край зоны — пауза бродячего (лог: 1010–1100), это chase = false
    // За границей не задерживается: та же пауза погони, потом сразу обратно (лог оригинала, «Волк у границы биома»:
    // прыжок 150 → ~270 мс → следующий, раз в ~0.9 с без остановок)
    // Упёрся и не сдвинулся — поворот на месте, тот же «прыжок на 0»: 1 + 4 = 5 тиков (305). Замер в трапке — как стоит
    // на игроке, 4 тика (break.txt + mobs_csv_1794077981816: 0 поворотов, удар раз в 8 тиков, 22 решения за 5.6 с;
    // вертелся — 10 тиков). Замерено на зимнем дракончике, у остальных мобов считаем так же
    const uint64_t travel = m.land_at - now;
    const uint64_t land_ticks = (standing || frozen) ? 0 : std::max<uint64_t>(1, (travel + MOB_TICK_MS - 1) / MOB_TICK_MS);
    // Мамонт идёт домой — следующий шаг сразу на тике после посадки (mob_path_home)
    // Нейтральный идёт домой (mob_step_home) — паузы как у бродячего: 17 тиков, игрок в квадрате — 4
    uint64_t ticks = land_ticks + ((chase || seen) ? MOB_CHASE_TICKS
                                 : (home && !flies && !steps) ? MOB_PATH_TICKS : mob_wander_ticks(m.type));
    if (home && !flies && !steps && in_mob_bounds(m.biome, m.type, gx, gy))   // мамонт шагнул в зону — бродячая пауза от решения
        ticks = std::max(land_ticks, mob_wander_ticks(m.type));
    m.next_jump_at = now + ticks * MOB_TICK_MS - MOB_TICK_SLACK_MS;
    // Червь ныряет, когда прыгает, если запаса не хватит на этот тик полёта (sandworm_tick снимет полёт сразу после
    // решения) — пакет уходит вместе с прыжком, как у оригинала (info 0 в том же пакете, что новая цель)
    if (m.type == ITEM_SAND_WORM && m.out && moved && sandworm_may_dive(m, now) &&
        m.rest - SANDWORM_REST_FLY * std::min(1.0f, static_cast<float>(travel) / MOB_TICK_MS) < SANDWORM_REST_DIVE)
        m.out = false;
    queue_unit(make_mob_unit(m));
}

// Радиус укуса: центр игрока ближе — моб «рядом» (замер владельца: волк 85, паук 100). TODO: сверить с оригиналом —
// остальные мобы, пока хитбокс
inline float mob_bite_radius(uint16_t type) {
    switch (type) {
        case ITEM_WOLF:   return 85.0f;
        case ITEM_SPIDER: return 100.0f;
        case ITEM_FOX:    return 80.0f;
        case ITEM_BEAR:   return 90.0f;   // владелец: укус 90, хитбокс 55
        case ITEM_PIRANHA: return 85.0f;  // владелец: укус 85, хитбокс 55
        case ITEM_KRAKEN:  return 150.0f; // владелец: укус 150, хитбокс 85
        case ITEM_DRAGON:  return 130.0f; // владелец (скрипт: attackradius 130, хитбокс 85)
        case ITEM_LAVA_DRAGON: return 130.0f; // владелец: как у обычного
        case ITEM_FLAME:   return 75.0f;  // владелец: укус 75, хитбокс 45
        case ITEM_MAMMOTH: return 90.0f;  // владелец (скрипт: attackradius 90, хитбокс 85)
        case ITEM_CRAB:    return 85.0f;  // владелец (скрипт: attackradius 85, хитбокс 40)
        case ITEM_CRAB_BOSS: return 100.0f; // владелец (скрипт: attackradius 100, хитбокс 65)
        case ITEM_BOAR:    return 85.0f;  // владелец (скрипт: attackradius 85, хитбокс 52)
        case ITEM_BABY_MAMMOTH: return 90.0f; // владелец (скрипт: attackradius 90, хитбокс 55)
        case ITEM_GOLDEN_HEN: return 85.0f;   // владелец (скрипт: attackradius 85, хитбокс 54)
        case ITEM_BABY_DRAGON: return 85.0f;  // владелец (скрипт: attackradius 85, хитбокс 50)
        case ITEM_BABY_LAVA:   return 85.0f;  // владелец (скрипт: attackradius 85, хитбокс 50)
        case ITEM_HAWK:        return 85.0f;  // владелец (скрипт: attackradius 85, хитбокс 45)
        // Червь: скрипт владельца — attackradius 95, замер (бессмертный альт, червь на нём) — в 88–90 кусает, в 99+ нет; у
        // оригинала из 198 укусов (от цели прыжка до игрока посреди шага) ни одного дальше 84. «Бегущего не кусает» — не радиус,
        // а запас (SANDWORM_REST_BITE)
        case ITEM_SAND_WORM:   return 95.0f;
        case ITEM_VULTURE:     return 85.0f;  // владелец (скрипт: attackradius 85, хитбокс 45)
        default:        return get_unit_radii(type).hit;
    }
}

// Пламя укусом съедает половину льда, но не больше FLAME_ICE_MAX за укус (владелец: 100 → 50). Списание — decrease_item
// [11, ICE, n]: лог оригинала (docs/tools/handler_logger.js под пламенем) — на каждый укус (раз в ~1.04 с) один вызов
// decrease_item(лёд, 250), 13 раз подряд, без decrease_item2. Предел 250, а не 255, как думали. TODO: сверить с
// оригиналом — 1 лёд (сейчас не трогает); съедает ли, если шлем срезал урон до 0
constexpr int FLAME_ICE_MAX = 250;
void flame_eat_ice(PlayerData* p) {
    const int n = std::min(FLAME_ICE_MAX, static_cast<int>(p->inventory[INV::ICE]) / 2);
    if (n <= 0) return;
    p->inventory[INV::ICE] -= static_cast<uint32_t>(n);
    unequip_if_gone(p, INV::ICE);
    const uint8_t pkt[3] = {11, static_cast<uint8_t>(INV::ICE), static_cast<uint8_t>(n)};
    send_to(p, std::string_view(reinterpret_cast<const char*>(pkt), sizeof(pkt)));
}

// Укусы: один вид мобов — один укус за интервал, сколько бы их ни стояло; разные виды — каждый в свой тик.
// Первый укус — через интервал после того, как моб этого вида оказался рядом (замер владельца: «секунду
// постоял на игроке»). Шлем режет (vs mobs). Летящего не кусают (птицы — потом).
// Радиус — mob_bite_radius (волк 80). Пока рядом хоть один моб вида — отсчёт не сбрасывается (5 пираний: одна
// всегда на тебе — кусают; так же костры: бежишь по центрам разных — урон идёт)
// Червь (…794173633274, стою, червь на мне): первый укус через 1546 и 1523 мс после выхода (info 1), дальше раз в ~1040
// (1000 мс до тика: 1050, 1024, 1034, 1040, 1025, 1088). У нас был через 1000 — «бьёт слишком рано» (владелец).
// 1.5 с ровно или 25 тиков, первый укус других мобов — не мерили, не нужно (владелец, 2026-11-22)
constexpr uint64_t SANDWORM_FIRST_BITE = 1500;
// Червь кусает всех в радиусе 95, у каждого игрока свой отсчёт, — как все мобы. Два лога одного боя (…794182684764 с
// альта, стоит; …794182685657 с основы, водит червя): у альта укус через 1 с после того, как червь вошёл в радиус и не
// выходил (6359892 → 6359977, 6395812 → 6395794, 6397762 → 6397799), 1.5 с — только после выхода из-под земли. Было «кусает,
// только сидя на игроке» — неверно: 6359977 червь в 74 px от основы, ни на ком, а альта в 90 px укусил
// Укусы — на общем тике (61 мс), раз в attack_every целыми тиками вверх (1 с = 17 тиков = 1037 мс). Моб кусает и в полёте;
// расстояние — от того, где он сейчас (mob_pos), до игрока посреди шага (p->px); отсчёт — с входа в радиус, вышел — заново.
// Червь — от цели прыжка (m.tx, m.ty; 198 укусов — все не дальше 84 от цели, «дальние» стоя — до 152 от тела) и с запасом.
// Логи оригинала «проверка тайминга укуса» — волк (…794267368489, 38 укусов), паук (…794268332093, 33; …268518301, 10;
// игрок ходит, моб прыгает часто): посреди прыжка 5 и 5 укусов; подряд — ровно раз в 17 тиков (среднее 1036.7 / 1031.9 мс),
// прыжки не сбивают; первый после входа (по телу) — через 1030–1115 мс (по цели вышло бы 1150–1465). Симуляция укусов по 5
// логам (116 укусов, совпадение ±80 мс): тело + в полёте + 17 тиков — 72; было (тело, только стоя, 1000 мс) — 55; от цели +
// в полёте — 12. Не объяснено: 3 укуса волка в пакете с новым прыжком при 100–107 px от тела (радиус 85; от цели 8–21).
// TODO: сверить с оригиналом — остальные мобы (по аналогии)
// Червь укусил игрока — все вылезшие черви, у которых цель прыжка в радиусе укуса этого игрока, запоминают укус
// (SANDWORM_BITE_HOLD): укусы у нас общие на вид моба, кто именно укусил — не различаем
void sandworm_bit(const PlayerData* p, uint64_t now) {
    const float reach = mob_bite_radius(ITEM_SAND_WORM);
    for (auto& [id, m] : mobs) {
        if (m.type != ITEM_SAND_WORM || !m.out) continue;
        const float dx = static_cast<float>(p->px) - m.tx, dy = static_cast<float>(p->py) - m.ty;
        if (dx * dx + dy * dy <= reach * reach) m.bit_at = now;
    }
}

void mob_bites(uint64_t now) {
    std::array<bool, 256> near{};
    std::array<bool, 256> near_still{};
    uint64_t worm_out_at = ~uint64_t{0};   // когда вылез самый ранний из червей в радиусе (для первого укуса)
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* p = &players[i];
        if (!p->alive || p->ghost) continue;   // призрака не кусают
        const bool roofed = under_roof(p);     // ястреб и гриф под крышей не кусают (владелец), как и не видят
        near.fill(false);
        near_still.fill(false);
        worm_out_at = ~uint64_t{0};
        {
            for (const auto& [id, m] : mobs) {
                if (!mob_has_ai(m.type) || m.type >= near.size()) continue;
                if (p->flying && !mob_bites_flying(m.type)) continue;   // летящего кусает только ястреб
                // Краб: добрый не кусает, носящего шлем краба не кусает и злой
                if (mob_neutral(m.type) && (!m.angry || (mob_crab(m.type) && p->helmet == INV::CROWN_CRAB))) continue;
                // Червь кусает только вылезший и не того, кто на мосту (владелец)
                if (m.type == ITEM_SAND_WORM && (!m.out || bridge_at(static_cast<float>(p->px), static_cast<float>(p->py)))) continue;
                if (roofed && (m.type == ITEM_HAWK || m.type == ITEM_VULTURE)) continue;
                // Где моб сейчас, и в полёте (см. выше). Червь — из цели прыжка: 67 укусов из 198 — пока летит; «дальние» стоя
                // (97–152 px от тела) — все за 38–233 мс до пакета о следующем прыжке, до его цели 1–36 px
                float mx = m.tx, my = m.ty;
                if (m.type != ITEM_SAND_WORM) mob_pos(m, now, mx, my);
                const float reach = mob_bite_radius(m.type);
                const float dx = static_cast<float>(p->px) - mx, dy = static_cast<float>(p->py) - my;
                if (dx * dx + dy * dy <= reach * reach) {
                    near[m.type] = true;
                    if (m.type != ITEM_SAND_WORM || m.rest >= SANDWORM_REST_BITE) near_still[m.type] = true;   // червь — с запасом
                    if (m.type == ITEM_SAND_WORM && m.out_at < worm_out_at) worm_out_at = m.out_at;
                }
            }
        }
        for (size_t t = 0; t < near.size(); t++) {
            uint64_t& at = p->mob_bite_at[t];
            if (!near[t]) { at = 0; continue; }
            const MobStats st = get_mob_stats(static_cast<uint16_t>(t));
            // Целыми тиками вверх: 1 с = 17 тиков (волк, паук — 1036.7 / 1031.9 мс); минус запас — тик может опоздать на 5 мс
            const uint64_t ticks = static_cast<uint64_t>(std::ceil(st.attack_every * 1000.0f / MOB_TICK_MS));
            const uint64_t every = ticks ? ticks * MOB_TICK_MS - MOB_TICK_SLACK_MS : 0;
            // Червь: вошёл в радиус — через интервал, как все, но не раньше SANDWORM_FIRST_BITE после того, как вылез
            if (at == 0) {
                at = now + every;
                if (t == ITEM_SAND_WORM && worm_out_at != ~uint64_t{0}) at = std::max(at, worm_out_at + SANDWORM_FIRST_BITE);
                continue;
            }
            if (now < at || !near_still[t]) continue;
            at = now + every;
            if (t == ITEM_FLAME) flame_eat_ice(p);
            if (t == ITEM_SAND_WORM) sandworm_bit(p, now);
            const int dmg = damage_after_helmet(p, st.damage, false);
            if (dmg <= 0) continue;
            p->health -= static_cast<float>(dmg);
            p->death_cause = mob_die_cause(static_cast<uint16_t>(t));
            p->state_pulse |= STATE_HURT;
            send_gauges(p);
            // смерть ловит проверка health <= 0 в тике игрока
        }
    }
}

// Паутина паука (debug/spider_debug.txt). Держит игрока spider_web_delay = 2 с: текущий шаг доходит, новых нет
// (с зажатой D шаги встали на 2.06–2.17 с). Радиус 135 (владелец).
// Заматывает, когда игрок **непрерывно** в зоне паука (ближе 135 к тому месту, где паук сейчас — в полёте тоже)
// SPIDER_WEB_STAY и кд паука по этому игроку прошло. Вышел из зоны хоть на миг — отсчёт заново.
// Лог «прохожу через паука вверх-вниз» (spider_debug.txt): каждый заход в зону 0.55–0.75 с с выходом — 10 с без паутины,
// хотя на выборах прыжка было и 134.9, и 109; остался в зоне — паутина через ~1.1–1.25 с. Логи погони: паутина
// через 1.14–1.33 с после того, как игрок вошёл в зону (прыжок 135–143 → следующий ≤ 128 → паутина через 300–480 мс);
// пока каждый прыжок 137–150 (игрок к концу паузы выходит) — паутины нет. Радиус строго < 135.
// Кд — от прошлой паутины этого паука по этому игроку, **не постоянное**: при непрерывной зоне паутина через 5.54,
// 5.63 и 6.29 — случайное в [SPIDER_WEB_EVERY_MIN; MAX]. Тест «40 пауков стоят на мне» — раз в ~5.3 с. Выход из зоны и
// конец погони кд не сбрасывают. Игрок уже в паутине — попытка всё равно тратится (иначе 40 пауков держали бы непрерывно).
// Кд у паука своё на каждого игрока (владелец: двое в зоне — может замотать одного, потом другого через ~100 мс).
// Летящего (fly = 1, скорость > 180) не заматывает. В оригинале бывает, что замотает и на 180–192 — баг, не повторяем.
// Гнаться не обязан: в шапке исследователя паук не агрится, но постоял в зоне — замотает (владелец), как и укусы.
// Время в зоне и диапазон кд — по логам с точностью ~0.1 с, владелец: так и оставить.
constexpr float    SPIDER_WEB_RADIUS    = 135.0f;
constexpr uint64_t SPIDER_WEB_STAY      = 1200;
constexpr uint64_t SPIDER_WEB_EVERY_MIN = 5300;
constexpr uint64_t SPIDER_WEB_EVERY_MAX = 6300;
constexpr uint64_t SPIDER_WEB_HOLD      = 2000;   // spider_web_delay
void mob_webs(uint64_t now) {
    const float r2 = SPIDER_WEB_RADIUS * SPIDER_WEB_RADIUS;
    for (auto& [id, m] : mobs) {
        if (m.type != ITEM_SPIDER) continue;
        float sx, sy;
        mob_pos(m, now, sx, sy);
        for (int i = 1; i < PLAYER_SLOTS; i++) {
            PlayerData* p = &players[i];
            const float dx = static_cast<float>(p->px) - sx, dy = static_cast<float>(p->py) - sy;
            if (!p->alive || p->flying || p->ghost || dx * dx + dy * dy >= r2) { m.web_near.erase(i); continue; }
            const uint64_t since = m.web_near.try_emplace(i, now).first->second;
            if (now - since < SPIDER_WEB_STAY) continue;
            uint64_t& at = m.web_at[i];            // нет записи — 0, паутина готова
            if (now < at) continue;                // зона копится дальше — замотает, как только пройдёт кд
            at = now + std::uniform_int_distribution<uint64_t>(SPIDER_WEB_EVERY_MIN, SPIDER_WEB_EVERY_MAX)(mob_rng());
            if (now < p->web_until) continue;      // уже в паутине — попытка сгорела
            p->web_until = now + SPIDER_WEB_HOLD;
            p->state_pulse |= STATE_WEB;
        }
    }
}

// Прыжки ходячих мобов — на общем тике (move_tick, см. mob_wander_ticks); укусы и паутина — раз в 50 мс
// Червь вылезает и ныряет по счётчику, каждый тик (61 мс): летит — −SANDWORM_REST_FLY; стоит, а цель (игрок в квадрате ±2,
// не летит, не на мосту) есть — +SANDWORM_REST_STAND, не больше SANDWORM_REST_MAX; цели нет — 0. Тик, в котором червь
// часть времени летит (решение, посадка), — пополам по доле: полёт тратит по времени, а не целыми тиками. Было целыми
// (полёт 200 мс = 4 тика вместо 3.3): на коротких прыжках по кругу каждый прыжок съедал лишние ~1.5 тика, запас висел у 9–10.5
// и каждый удар топил — наш круг с ударами (…794256344230): наверху 53 %, 21 нырок, из них 18 от ударов (41 удар); у
// оригинала (…794231852571, …233787535) — 87 / 82 %, от удара 7 из 130 и 3 из 100. По логам оригинала (149 выходов):
// по времени запас на выходе — медиана 9.0, 80 % в 7–12; целыми тиками — медиана 5.8, разброс 3–9 — оригинал считает по времени. Вылезает на любом тике,
// когда стоит и счётчик дошёл до SANDWORM_REST_OUT (сел на стоящего меня — через 8–9 тиков). Ныряет — когда прыгает
// (решение с прыжком, mob_next_jump: запаса меньше SANDWORM_REST_DIVE) или его ударили (sandworm_hit: меньше
// SANDWORM_REST_HIT), но не раньше SANDWORM_BITE_HOLD после своего укуса; цели нет — сразу. Сам в полёте и стоя не меняется.
// Разбор решений о прыжке, пока наверху (635, из них 66 — нырок): лучше всего нырок предсказывает запас (AUC 0.85);
// не предсказывают — клетки до игрока (0.45–0.5), расстояние до игрока / в радиусе ли укуса (0.46), длина прыжка, время
// с выхода (0.61). «Давно не кусал» (0.73) — следствие запаса: кусает, когда стоит рядом, а стоянка и копит. Удар по
// червю — внеочередная проверка (24 нырка и 24 выхода из 72 — в пакете с HURT).
// Чистые логи оригинала с одним червём (16 червей, 148 смен): ныряет в начале прыжка 39 раз, посреди полёта 25 (из них 15
// — от удара), стоя 10 (9 — от удара); вылезает всегда стоя — через 3–4 тика после посадки (запас остался) или через 8–9.
// Третий разбор (…794219547719: держу атаку, логгер пишет каждый взмах — HURT червя через ~60 мс): удар топит при запасе
// меньше 11, а не 6, и 3 с после укуса не ныряет. Совпадение 50 % (с ударом при 6 и без укусов — 43 %); нырков 87 (у
// оригинала 79), под землёй медиана 1.0 с (1.2), короче 320 мс — 23 (24: мигание от ударов), наверху 1.5 с (1.8).
// Прежние варианты: нырок на любом тике полёта — мигал по 0.3 с (…794170227740); нырок стоя при посадке — мигал при посадке
// и через 1–5 тиков вылезал (наш …794214120718: 21 нырок, медиана 0.18 с, 17 короче 320 мс; оригинал — 17 из 68).
// TODO: сверить с оригиналом — правило подобрано; не объяснены 10 нырков посреди полёта без удара (7 — в …794184755155,
// игрок встал, запас 1–5; взмахов в том логе нет — атаку не держал)
void sandworm_tick(Mob& m, uint64_t now) {
    float x, y;
    mob_pos(m, now, x, y);
    const bool flying = now < m.land_at;
    // Доля тика (now … now + MOB_TICK_MS) в полёте: решение — с начала тика, посадка — посреди
    const float fly = flying ? std::min(1.0f, static_cast<float>(m.land_at - now) / MOB_TICK_MS) : 0.0f;
    const bool target = mob_pick_target(x, y, now, false, 0, true) != nullptr;
    bool lost = false;
    if (!flying && !target) { m.rest = 0.0f; lost = true; }
    else m.rest = std::clamp(m.rest - SANDWORM_REST_FLY * fly + (target ? SANDWORM_REST_STAND * (1.0f - fly) : 0.0f),
                             0.0f, SANDWORM_REST_MAX);
    bool out = m.out;
    if (!out && !flying && m.rest >= SANDWORM_REST_OUT) {
        out = true;
        m.out_at = now;
        // Вылез, стоя на игроке, — смотрит влево, как после удара (логи: 76 из 92 — 80…100°; не на игроке — угол прежний)
        if (m.still) m.angle = MOB_HIT_ANGLE;
    }
    else if (out && lost) out = false;   // цели нет — нырнул (запаса нет — нырнёт на прыжке, mob_next_jump)
    if (out != m.out) {
        m.out = out;
        queue_unit(make_mob_unit(m));
    }
}

void update_mob_ai(uint64_t now, bool move_tick) {
    if (move_tick) {
        for (auto& [id, m] : mobs) {
            if (mob_has_ai(m.type) && now >= m.next_jump_at) mob_next_jump(m, now);
            if (m.type == ITEM_SAND_WORM) sandworm_tick(m, now);
        }
        mob_bites(now);   // укусы — на тике, после решений (см. mob_bites)
    }
    static uint64_t next_web_check = 0;
    if (now >= next_web_check) {
        next_web_check = now + 50;
        mob_webs(now);
    }
}

// Раз в 100 мс: при старте заполнить карту, дальше выпускать по очереди появления
void update_mobs(uint64_t now) {
    if (now < next_mob_check) return;
    next_mob_check = now + MOB_CHECK_EVERY;

    if (!mobs_filled) {
        mobs_filled = true;
        for (uint16_t type : {static_cast<uint16_t>(ITEM_TREASURE_CHEST), static_cast<uint16_t>(ITEM_WOLF),
                              static_cast<uint16_t>(ITEM_SPIDER), static_cast<uint16_t>(ITEM_FOX),
                              static_cast<uint16_t>(ITEM_BEAR), static_cast<uint16_t>(ITEM_PIRANHA),
                              static_cast<uint16_t>(ITEM_KRAKEN), static_cast<uint16_t>(ITEM_DRAGON),
                              static_cast<uint16_t>(ITEM_LAVA_DRAGON), static_cast<uint16_t>(ITEM_FLAME),
                              static_cast<uint16_t>(ITEM_MAMMOTH), static_cast<uint16_t>(ITEM_RABBIT),
                              static_cast<uint16_t>(ITEM_PENGUIN), static_cast<uint16_t>(ITEM_GOLDEN_CHICKEN),
                              static_cast<uint16_t>(ITEM_CRAB), static_cast<uint16_t>(ITEM_CRAB_BOSS),
                              static_cast<uint16_t>(ITEM_BOAR), static_cast<uint16_t>(ITEM_BABY_MAMMOTH),
                              static_cast<uint16_t>(ITEM_GOLDEN_HEN), static_cast<uint16_t>(ITEM_BABY_DRAGON),
                              static_cast<uint16_t>(ITEM_BABY_LAVA), static_cast<uint16_t>(ITEM_HAWK),
                              static_cast<uint16_t>(ITEM_VULTURE), static_cast<uint16_t>(ITEM_SAND_WORM),
                              static_cast<uint16_t>(ITEM_WHEAT_MOB),
                              static_cast<uint16_t>(ITEM_ALOE_VERA_MOB)}) {
            const int need = mob_max_count(type);
            int placed = 0;
            for (int i = 0; i < need; i++) {
                if (spawn_mob(type)) placed++;
                else mob_respawns.push_back({type, now});   // места не нашлось — позже
            }
            std::cout << LOG_INFO << "Mobs type " << type << ": " << placed << "/" << need << std::endl;
        }
        return;
    }

    for (size_t i = 0; i < mob_respawns.size(); ) {
        if (now < mob_respawns[i].second) { i++; continue; }
        if (spawn_mob(mob_respawns[i].first)) {
            mob_respawns[i] = mob_respawns.back();
            mob_respawns.pop_back();
        } else {
            mob_respawns[i].second = now + 1000;   // места нет — снова через секунду (проверка раз в 100 мс)
            i++;
        }
    }
}

// ==============================================================================
// ЯЩИКИ (раздел Crates редактора)
// ==============================================================================
// Сколько живут (владелец, 2026-11-27, по оригиналу): выкинутое — 15 с, ящик убитого моба — 30 с (было 16 у обоих — редактор)
constexpr uint64_t CRATE_LIFE_MS       = 15000;    // выкинутое
constexpr uint64_t MOB_CRATE_LIFE_MS   = 30000;    // ящик убитого моба
constexpr uint64_t DEAD_BOX_LIFE_MS    = 240000;   // ящик смерти (Death crate)
constexpr uint64_t CRATE_DROP_PROTECT  = 0;        // защита после появления, мс (шаг 500, 0 = нет)
constexpr uint64_t CRATE_DEATH_PROTECT = 0;
constexpr uint64_t CRATE_MOB_PROTECT   = 0;
constexpr int      DEAD_BOX_ITEM_MAX   = 255;      // из ящика смерти каждого предмета не больше 255
constexpr uint64_t DEAD_BOX_MIN_LIFE_MS = 300000;  // No death crate before: прожил меньше — ящика смерти нет

UnitData make_crate_unit(const Crate& c) {
    UnitData unit;
    unit.pid = 0;
    unit.angle = c.angle;
    unit.action = 0;
    unit.type = c.type;
    unit.x = static_cast<uint16_t>(c.x);
    unit.y = static_cast<uint16_t>(c.y);
    unit.id = c.id;
    unit.info = c.skin;
    unit.speed = 0;
    unit.extra = 0;
    return unit;
}

// Положить ящик. Выкинутый пустым не бывает; ящик смерти падает и пустой.
// false = нет свободного id (содержимое пропадает)
bool spawn_crate(uint16_t type, float x, float y, uint8_t angle, int skin, int hp, uint64_t protect_ms,
                 uint64_t life_ms, const std::vector<std::pair<int, int>>& items, uint64_t now, bool hurt = false,
                 bool mob = false, const PlayerData* owner = nullptr) {
    if (items.empty() && type == ITEM_CRATE) return false;
    const int id = free_mob_id();
    if (id < 0) return false;
    Crate c;
    c.id = static_cast<uint16_t>(id);
    c.type = type;
    c.x = std::clamp(std::floor(x), 0.0f, 65535.0f);   // как в юните игрока: целые
    c.y = std::clamp(std::floor(y), 0.0f, 65535.0f);
    c.angle = angle;
    c.hp = hp;
    c.skin = static_cast<uint16_t>(std::max(0, skin));
    c.protect_until = now + protect_ms;
    c.expire = now + life_ms;   // защита срок не продлевает
    c.items = items;
    c.mob = mob;
    if (owner) { c.owner_pid = static_cast<uint8_t>(owner->id); c.owner_born = owner->born_time; }
    crates[c.id] = c;
    UnitData u = make_crate_unit(c);
    if (hurt) u.action = STATE_HURT;
    queue_unit(u);
    return true;
}

// Что в ящике моба — замеры владельца; совпадает с разделом Loot нового редактора (debug/starve_editor_loot_new.html, 2026-11-21)
std::vector<std::pair<int, int>> mob_drops(uint16_t type) {
    switch (type) {
        case ITEM_WOLF:   return {{INV::MEAT, 2}, {INV::FUR_WOLF, 1}};
        case ITEM_SPIDER: return {{INV::CORD, 2}};   // нитка (в клиенте «Web»), владелец: 2
        case ITEM_FOX:    return {{INV::MEAT, 2}, {INV::FUR_WINTER, 1}};   // владелец
        case ITEM_BEAR:   return {{INV::MEAT, 3}, {INV::FUR_WINTER, 2}};   // владелец
        case ITEM_PIRANHA: return {{INV::FOODFISH, 2}, {INV::SCALES, 1}};   // владелец
        case ITEM_KRAKEN:  return {{INV::KRAKEN_SKIN, 1}, {INV::FOODFISH, 5}, {INV::SCALES, 1}};   // владелец
        case ITEM_DRAGON:      return {{INV::MEAT, 5}, {INV::DRAGON_HEART, 1}};   // владелец
        case ITEM_LAVA_DRAGON: return {{INV::MEAT, 5}, {INV::LAVA_HEART, 1}};     // владелец
        case ITEM_FLAME:       return {{INV::FLAME, 1}};                          // владелец
        case ITEM_MAMMOTH:     return {{INV::MEAT, 7}, {INV::FUR_MAMMOTH, 10}};   // владелец
        case ITEM_RABBIT:      return {{INV::MEAT, 1}, {INV::FUR, 1}};            // владелец: мясо и шкура кролика
        case ITEM_PENGUIN:     return {{INV::MEAT, 1}, {INV::PENGUIN_FEATHER, 4}}; // владелец
        case ITEM_GOLDEN_CHICKEN: return {{INV::COOKED_MEAT, 1}};                 // владелец: жареное мясо
        case ITEM_GOLDEN_HEN:  return {{INV::COOKED_MEAT, 4}};                    // владелец: 4 жареного мяса
        case ITEM_CRAB:        return {{INV::CRAB_LOOT, 1}, {INV::CRAB_STICK, 1}}; // владелец: клешня и крабовая палочка
        case ITEM_CRAB_BOSS:   return {{INV::CRAB_LOOT, 4}, {INV::CRAB_STICK, 4}}; // владелец: 4 клешни и 4 палочки
        case ITEM_BOAR:        return {{INV::MEAT, 4}, {INV::FUR_BOAR, 1}};        // владелец: 4 сырого мяса и шкура кабана
        case ITEM_BABY_MAMMOTH: return {{INV::MEAT, 3}, {INV::FUR_MAMMOTH, 1}};    // владелец: 3 сырого мяса и шкура мамонта
        case ITEM_BABY_DRAGON: return {{INV::MEAT, 5}};                            // владелец: 5 сырого мяса
        case ITEM_BABY_LAVA:   return {{INV::MEAT, 5}};                            // владелец: 5 сырого мяса
        case ITEM_HAWK:        return {{INV::MEAT, 1}, {INV::HAWK_FEATHER, 4}};   // владелец: сырое мясо и 4 пера
        case ITEM_VULTURE:     return {{INV::MEAT, 2}, {INV::VULTURE_FEATHER, 4}}; // владелец: 2 сырого мяса и 4 пера
        case ITEM_SAND_WORM:   return {{INV::SANDWORM_JUICE, 1}};                 // владелец: сок червя
        default:          return {};
    }
}

// Ящик моба (ITEM_DEAD_BOX со скином моба): 36 HP, 30 с, там, где моб умер. Появляется красным (HURT), даже если
// по нему не били (замер владельца)
// Возвращает id ящика (-1 — нет). Появляется не красным: HURT — тиком позже (update_pending_mob_deaths)
int drop_mob_crate(uint16_t type, float x, float y, uint8_t angle, uint64_t now) {
    if (!mob_leaves_crate(type)) return -1;
    const int id = free_mob_id();   // этот id и займёт spawn_crate
    if (!spawn_crate(ITEM_DEAD_BOX, x, y, angle, mob_crate_skin(type), CRATE_MOB_HP, CRATE_MOB_PROTECT,
                     MOB_CRATE_LIFE_MS, mob_drops(type), now, false, true)) return -1;
    return id;
}

// Общий тик: отложенные смерти мобов — ящик (ещё не красный), потом DELETE моба и ящик с HURT (см. PendingMobDeath)
void update_pending_mob_deaths(uint64_t now) {
    if (pending_mob_deaths.empty()) return;
    std::vector<PendingMobDeath> later;
    for (PendingMobDeath& d : pending_mob_deaths) {
        if (d.crate == MOB_CRATE_LATER && d.crate_tick <= g_tick) d.crate = drop_mob_crate(d.type, d.x, d.y, d.angle, now);
        if (d.due > g_tick) { later.push_back(d); continue; }   // тик не настал
        queue_unit(d.del);
        dying_mob_ids.erase(d.del.id);
        if (d.crate >= 0) {
            auto it = crates.find(static_cast<uint16_t>(d.crate));
            if (it != crates.end()) {
                UnitData u = make_crate_unit(it->second);
                u.action = STATE_HURT;   // draw_crate краснеет по action & HURT
                queue_unit(u);
            }
        }
    }
    pending_mob_deaths.swap(later);
}

// Выкинул [6] / [28] (оригинал, debug/drop_1795126592849.txt, drop_1795126810344.txt — 18 выкидываний меча): [52] / [53]
// приходит сразу, ящик — на следующем общем тике (через 8…61 мс), а юнит с пустой рукой — ещё через тик (44…71 мс, ~60).
// У нас было всё сразу и одним пакетом. Ящики — в очереди игрока до тика (flush_pending_drops), рука — hand_lag_ticks.
// Ящик — там, где тело сейчас (px, py), а не на цели шага (владелец: у оригинала на бегу 21…39 px от цели — под телом;
// у нас был на будущей позиции). Стоя тело = цель — как раньше, «ровно под игроком»
void flush_pending_drops(PlayerData* p, uint64_t now) {
    for (const auto& items : p->pending_drops)
        spawn_crate(ITEM_CRATE, static_cast<float>(p->px), static_cast<float>(p->py), static_cast<uint8_t>(p->angle),
                    p->crate, CRATE_DROP_HP, CRATE_DROP_PROTECT, CRATE_LIFE_MS, items, now, false, false, p);
    p->pending_drops.clear();
}

// Общий тик: ящики выкинутого и смена руки на тик позже ящика
void update_pending_drops(uint64_t now) {
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData& p = players[i];
        if (!p.alive) continue;
        if (!p.pending_drops.empty()) flush_pending_drops(&p, now);
        if (p.hand_lag_ticks > 0 && --p.hand_lag_ticks == 0) p.unit_dirty = true;
    }
}

// Убрать ящик у всех
void remove_crate(uint16_t id) {
    auto it = crates.find(id);
    if (it == crates.end()) return;
    UnitData unit = make_crate_unit(it->second);
    unit.action = 1;   // STATE.DELETE
    queue_unit(unit);
    crates.erase(it);
}

// Сломали ящик ударом — у всех пропадает на следующем тике, без покраснения (оригинал, debug/mobdeath_1795202045392.txt:
// удар #131 → пропал #132, #282 → #283). Сразу его уже нет (второй раз не сломать, содержимое — сразу); id до DELETE не
// выдаётся (dying_mob_ids), иначе новый моб / ящик с тем же id получил бы чужой DELETE
struct PendingUnitDelete { UnitData del; uint64_t due; };   // due — номер общего тика (g_tick)
std::vector<PendingUnitDelete> pending_crate_deletes;

void remove_crate_later(uint16_t id, uint64_t due) {
    auto it = crates.find(id);
    if (it == crates.end()) return;
    UnitData unit = make_crate_unit(it->second);
    unit.action = 1;   // STATE.DELETE
    crates.erase(it);
    dying_mob_ids.insert(id);
    pending_crate_deletes.push_back({unit, due});
}

void apply_pending_crate_deletes(uint64_t now) {
    if (pending_crate_deletes.empty()) return;
    std::vector<PendingUnitDelete> later;
    for (const PendingUnitDelete& d : pending_crate_deletes) {
        if (d.due > g_tick) { later.push_back(d); continue; }
        queue_unit(d.del);
        dying_mob_ids.erase(d.del.id);
    }
    pending_crate_deletes.swap(later);
}

// Сломали: по порядку всё, что влезает (то, что уже есть у игрока, влезает всегда — стакается).
// Не влезло — пропало, алерт INVENTORY FULL один раз. Из ящика смерти каждого предмета не больше 255.
// Всё содержимое — одним gather [3, id, n, id, n, ...]; рюкзак клиент в gather не берёт — ему отдельно [40].
// Ящик моба, сломанный мачете (в руке на ломающем ударе), — всего вдвое (владелец: волк 2 мяса + шкура → 4 + 2)
constexpr int MACHETE_MOB_LOOT = 2;

void open_crate(PlayerData* player, uint16_t id) {
    auto it = crates.find(id);
    if (it == crates.end()) return;
    const bool dead_box = (it->second.type == ITEM_DEAD_BOX);
    const int mult = (it->second.mob && player->equipped_tool == INV::MACHETE) ? MACHETE_MOB_LOOT : 1;
    const std::vector<std::pair<int, int>> items = it->second.items;
    // Квесты «одному»: подобрал чужой ящик (выкинутый или смерти) — провал, даже если ничего не влезло или он пустой
    // (владелец, 2026-11-22: «сам факт»); ящики мобов и свой выкинутый — можно
    const bool foreign = !it->second.mob
                      && !(it->second.owner_pid == player->id && it->second.owner_born == player->born_time);
    remove_crate_later(id, g_tick + HIT_EFFECT_TICKS);   // у всех пропадёт тиком после твоего ATTACK

    bool full = false;
    std::vector<uint16_t> pkt{3};
    for (const auto& [item, n] : items) {
        const int amount = dead_box ? std::min(n * mult, DEAD_BOX_ITEM_MAX) : n;
        if (amount <= 0) continue;
        if (!can_take_item(player, item)) { full = true; continue; }
        if (item == INV::BAG) {
            give_item(player, INV::BAG, 1);   // inventory[BAG] = 1 и пакет [40], слоты +6 сразу
            continue;
        }
        gather_push(pkt, item, stack_add(player, item, amount));   // на потолке — ничего
    }
    if (pkt.size() > 1)
        send_to(player, std::string_view(reinterpret_cast<const char*>(pkt.data()), pkt.size() * sizeof(uint16_t)));
    if (full) send_inv_full(player);
    if (foreign) quest_fail_alone(player);
}

// Удар по ящикам. Летящий сюда не доходит (return выше в perform_attack).
// В защите — только красный, HP не снимается
void hit_crates(PlayerData* player, const ItemStats& weapon, uint64_t now) {
    // Ящики (выкинутые, смерти, мобов) бьются как мобы: топор — урон по мобам, вдвое (владелец, 2026-11-27: деревянный по
    // ящику 28, а не 14). У остального оружия урон по игрокам и мобам один — не меняется. Сундук с сокровищами — моб (hit_mobs)
    const int dmg = weapon_damage_pve(player);
    std::vector<uint16_t> broken;
    for (auto& [id, c] : crates) {
        if (!check_hit(player, c.x, c.y, get_unit_radii(c.type).hit, weapon)) continue;
        if (now >= c.protect_until) c.hp -= dmg;
        if (c.hp <= 0) {
            broken.push_back(id);
        } else {
            pending_hurts.push_back({HURT_CRATE, id, STATE_HURT, g_tick + HIT_EFFECT_TICKS});   // draw_crate краснеет по action & HURT
        }
    }
    for (uint16_t id : broken) open_crate(player, id);
}

// Раз в секунду: убрать те, у кого вышел срок
void update_crates(uint64_t now) {
    static uint64_t next_check = 0;
    if (now < next_check) return;
    next_check = now + 1000;
    std::vector<uint16_t> old;
    for (const auto& [id, c] : crates) if (now >= c.expire) old.push_back(id);
    for (uint16_t id : old) remove_crate(id);
}

// Общий тик: удары по игрокам прошлого тика — урон, покраснение, полоски жертвы
void apply_pending_player_hits(uint64_t now) {
    if (pending_player_hits.empty()) return;
    std::vector<PendingPlayerHit> later;
    for (const PendingPlayerHit& h : pending_player_hits) {
        if (h.due > g_tick) { later.push_back(h); continue; }   // тик не настал
        PlayerData* t = &players[h.victim];
        if (!t->alive || t->born_time != h.victim_born) continue;   // умер, слот уже другой
        t->state_pulse |= STATE_HURT;
        if (t->ghost || h.dmg <= 0) continue;   // призраку урона нет; вилы, кража — без урона
        t->health -= static_cast<float>(h.dmg);
        t->death_cause = h.cause;   // игрок (и тиммейт — владелец), шип, колючка, кактус
        if (h.slow && t->hit_slow_count < 255) t->hit_slow_count++;
        send_gauges(t);
        const PlayerData* a = &players[h.attacker];
        if (t->health <= 0.0f && h.attacker > 0 && a->alive && a->born_time == h.attacker_born) {   // 15 % и килл — credit_kill
            t->killer_pid = h.attacker;
            t->killer_at = now;
        }
        // смерть ловит проверка health <= 0 в тике жертвы (этим же кадром): [15] сразу, DELETE и ящик — тиком позже
    }
    pending_player_hits.swap(later);
}

// Общий тик: покраснение мобов и ящиков, жизнь построек от ударов прошлого тика. Несколько ударов за тик — один юнит
void apply_pending_hurts(uint64_t now) {
    if (pending_hurts.empty()) return;
    std::vector<PendingHurt> later;
    std::unordered_map<uint64_t, uint16_t> acts;
    std::vector<uint64_t> order;
    for (const PendingHurt& h : pending_hurts) {
        if (h.due > g_tick) { later.push_back(h); continue; }
        const uint64_t key = (static_cast<uint64_t>(h.kind) << 32) | h.id;
        auto it = acts.find(key);
        if (it == acts.end()) { acts[key] = h.action; order.push_back(key); }
        else it->second |= h.action;
    }
    pending_hurts.swap(later);
    for (uint64_t key : order) {
        const uint8_t kind = static_cast<uint8_t>(key >> 32);
        const uint32_t id = static_cast<uint32_t>(key & 0xFFFFFFFFu);
        if (kind == HURT_MOB) {
            auto it = mobs.find(static_cast<uint16_t>(id));
            if (it == mobs.end()) continue;   // убит (его DELETE — PendingMobDeath)
            UnitData u = make_mob_unit(it->second);
            u.action = acts[key];
            queue_unit(u);
        } else if (kind == HURT_CRATE) {
            auto it = crates.find(static_cast<uint16_t>(id));
            if (it == crates.end()) continue;
            UnitData u = make_crate_unit(it->second);
            u.action = acts[key];
            queue_unit(u);
        } else if (kind == HURT_BUILDING) {
            auto bit = buildings.find(id);
            if (bit != buildings.end()) broadcast_building(bit->second, false);
        } else if (kind == HURT_FRUIT) {   // сколько ягод сейчас (несколько ударов за тик — одним юнитом)
            if (id == 0 || id >= MAX_NATURE_UNIT_ID) continue;
            const auto [cx, cy] = fruit_cell[id];
            if (cx < 0) continue;
            for (const auto& obj : map_grid[cx][cy])
                if (!obj.is_building && obj.fruit_id == id) { broadcast_fruit(obj); break; }
        }
    }
}

constexpr float TEAM_HIT_SHARE = 0.3f;   // удар по тиммейту — 30 % урона
void shoot(PlayerData* p, uint64_t now, uint8_t angle);   // ниже, у стрел
bool try_steal(PlayerData* thief, PlayerData* victim, uint64_t now);   // капюшон — ниже, после fire_near

void perform_attack(PlayerData* player, uint64_t now) {
    player->next_attack_time = now + 550;   // замедление от замаха (скорость −30 / −40) — по времени, как было
    player->attack_ready_tick = g_tick + ATTACK_EVERY_TICKS;   // следующий удар — через 9 общих тиков (549 мс)
    // Удар «шумит» 10 с (замер владельца): в шапке исследователя злые мобы видят игрока только это время; у призрака — то же
    // (ударил перед смертью — мобы гонятся / убегают остаток 10 с). Ставим всегда: шапку могли надеть и после удара
    player->noise_until = now + EXPLORER_NOISE_MS;
    player->attack_anim_end = now + 300;
    player->attack_pulse_tick = g_tick + HIT_SHOW_TICKS;   // ATTACK — следующим пакетом юнитов после тряски (см. g_tick)

    ItemStats weapon = get_item_stats(player->equipped_tool); 

    // --- Игроки: урон оружия (с бонусом сета) минус защита шлема от игроков. Летящий бьёт только
    // летящих, стоящий — только стоящих. Цель мигает красным (HURT), её маунт тормозит (hit_slow_count) ---
    {
        const int base = weapon_damage(player);
        for (int i = 1; i < PLAYER_SLOTS; i++) {
            PlayerData* t = &players[i];
            if (t == player || !t->alive) continue;
            if ((t->flying != 0) != (player->flying != 0)) continue;
            if (!check_hit(player, static_cast<float>(t->px), static_cast<float>(t->py), PLAYER_RADIUS, weapon)) continue;

            // Попадание засчитано, даже без урона: цель краснеет (вилы с уроном 0, призрак — владелец; квест «не бить
            // игроков» проваливается и от удара по призраку — hit_player_at). Покраснение и урон — на следующем тике
            // (apply_pending_player_hits: у оригинала жертва краснеет пакетом после твоего ATTACK)
            player->hit_player_at = now;
            quest_fail(player, Q_PEACE);   // ударил игрока (и на 0, и призрака) — «Мирный» провален
            int dmg = 0;
            if (!t->ghost) {   // призраку урона нет: полоски всегда 100 %
                t->steal_since = now;        // цель «тронули»: её капюшон ждёт заново (вики: If you are attacked by a player)
                // Капюшон: голой рукой — стопка из инвентаря цели, сразу. Украл — урона нет (оригинал, handler_logger у
                // обворованного, 2 из 2: decrease_item, потом жизнь 97 и через 50 мс снова 100). Попал по игроку — и у вора
                // отсчёт заново, украл он или нет (владелец: бьёшь подряд — не своруется никогда, надо выждать); мимо — не трогает
                const bool stole = try_steal(player, t, now);
                player->steal_since = now;
                if (!stole) {
                    // человек по вампиру — 85 % урона оружия, потом шлем и щит (vampire_hit_damage)
                    const bool mixed = is_vampire(player) != is_vampire(t);   // человек и вампир (только в vampire)
                    dmg = damage_after_helmet(t, vampire_hit_damage(is_vampire(player), t, base), true,
                                              weapon_penetration(player->equipped_tool));
                    // Тиммейт — 30 % урона (редактор: «In a team the hits do 30%», владелец). После шлема и щита, дробь
                    // отбрасываем. TODO: сверить с оригиналом — порядок (до или после защиты) и округление.
                    // Vampire (владелец, 2026-11-22): человек и вампир в одной команде — ударом тотем урон не режет ни в одну
                    // сторону (замер: вампир по человеку каменным мечом — 19; человек по вампиру — только 85 % вампира), стрелой —
                    // режет. Человек по человеку — 30 % (замер: каменный меч 19 → 5), вампир по вампиру — 30 % (владелец уверен)
                    if (!mixed && allies(player->id, t->id)) dmg = static_cast<int>(dmg * TEAM_HIT_SHARE);
                }
            }
            pending_player_hits.push_back({player->id, player->born_time, t->id, t->born_time, std::max(0, dmg),
                                           g_tick + HIT_EFFECT_TICKS, DIE_PLAYER, true});
        }
    }
    // лук / посох: снаряд (и в полёте) — вылетает вместе с ATTACK (оригинал: в одном пакете), тиком позже, с углом удара
    player->shoot_pending = true;
    player->shoot_angle = player->angle;

    // В полёте (fly = 1) удар не задевает ни постройки, ни природу, ни мобов, ни людей на земле —
    // только таких же летящих игроков. Бой с игроками ставить ВЫШЕ этой строки
    if (player->flying) return;

    // ФЛАГИ СОСТОЯНИЙ ДЛЯ ИТОГА УДАРА:
    bool hit_depleted = false;       // Ударили по дереву с 0 ХП
    int spike_damage = 0;            // урон от шипа: один на удар, от самого правого нижнего задетого
    uint32_t spike_owner = 0;        // чей шип ударил в ответ (колючка и кактус — 0: убийство шипом не засчитывается)
    uint8_t spike_cause = DIE_SPIKE; // причина смерти от ответного урона: шип, колючка или кактус
    bool hit_wrong_tool = false;     // Ударили по дереву с ХП, но не хватило силы кирки
    bool harvested_anything = false; // Успешно выбили хотя бы 1 ресурс
    bool inventory_full = false;     // Ресурс есть, но класть некуда

    // --- Мобы и ящики ---
    hit_mobs(player, weapon, now, harvested_anything);
    hit_crates(player, weapon, now);

    int cx = static_cast<int>(player->px / CHUNK_SIZE);
    int cy = static_cast<int>(player->py / CHUNK_SIZE);

    // Сколько чанков вокруг смотреть: удар достаёт на offset + radius, плюс радиус самого объекта.
    // С фиксированным ±1 чанком длинное оружие (и даже кирка у края чанка) не доставало до цели.
    const int scan = static_cast<int>(std::ceil((weapon.offset + weapon.radius + MAX_COL_RADIUS) / CHUNK_SIZE));

    for (int i = -scan; i <= scan; i++) {
        for (int j = -scan; j <= scan; j++) {
            int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;

            for (auto it = map_grid[nx][ny].begin(); it != map_grid[nx][ny].end(); ) {
                StaticObject& obj = *it;
                // Коллизия дикого алоэ — не природа: его бьёт hit_mobs
                if (!obj.is_building && mob_pickup_item(obj.type) >= 0) { ++it; continue; }

                if (check_hit(player, obj.x, obj.y, obj.hit_radius, weapon)) {
                    if (obj.is_building) {
                        int damage = weapon.damage_building;
                        if (weapon.tool_type == TOOL_WRENCH) {
                            // -70 только по стенам, дверям, мостам, крышам; по остальному 0
                            damage = wrench_repairs(obj.type) ? weapon.damage_building : 0;
                        } else if (weapon.tool_type == TOOL_HAMMER) {
                            if (weapon.tool_tier <= get_building_tier(obj.type) - 2) damage = hammer_least_damage(weapon.tool_tier);
                        } else if (!non_hammer_breaks(obj.type)) {
                            // Не молот — урона нет (см. non_hammer_breaks). Тряска [13] всё равно уходит (владелец:
                            // в оригинале трясётся от любого удара, хоть рукой по рейдиту)
                            damage = 0;
                        } else {
                            // Не молот и не чинилка (у них своя таблица): по постройкам — треть урона по игрокам вместе с сетом,
                            // вниз. Замер (break.txt, деревянная стена 1000 HP): деревянный меч 12 — 4 за удар (37 ударов: 100 →
                            // 85 %); лавовое копьё 24 (конфиг редактора на сервере владельца) + сет 2 = 26 — 8 (26 ударов: 100 → 79; 8.67 дало бы 77, 9 — 76); меч 9999 по
                            // игрокам / 1 по мобам — стена с одного удара, 1 по игрокам / 9999 по мобам — урона нет (1 / 3 = 0).
                            // Редактор: «a third of 36» = 12 (лавовый меч в сете). Лейка 1 → 0 и вилы 0 — сходится с замером.
                            // Рука 5 → 1 (1 % за 10 ударов), деревянная кирка 1 → 0 (26 с ударов — ни процента), рейдитовая кирка
                            // 6 → 2 (1 % за 5 ударов) — замер, сходится. Мачете, лопаты, книга, щиты, седло — по тому же правилу
                            damage = weapon_damage(player) / 3;
                        }
                        // Шип / колючка в ответ: не суммируется, последний перезаписавший = самый правый нижний.
                        // Колючку проверяем до сбора: с полным инвентарём плод остаётся, а укол есть
                        if (!allies(obj.owner_pid, player->id)) {   // свои и тиммейтов шипы не колют (владелец)
                            // гаечным ключом по чужому шипу — без ответного урона (владелец)
                            // открытая дверь с шипами в ответ не колет (владелец)
                            const bool open_door = is_door(obj.type) && obj.col_radius == 0.0f;
                            int sd = (weapon.tool_type == TOOL_WRENCH || open_door) ? 0 : spike_hit_damage(obj.type);
                            const int tool = player->equipped_tool;
                            if (obj.type == ITEM_THORNBUSH_SEED && thornbush_armed(obj.uid)
                                && tool != INV::PITCHFORK && tool != INV::PITCHFORK2 && tool != INV::WATERING_CAN_FULL)
                                sd = THORNBUSH_DAMAGE;
                            if (sd > 0) {
                                spike_damage = sd;
                                spike_owner = (obj.type == ITEM_THORNBUSH_SEED) ? 0 : obj.owner_pid;
                                spike_cause = (obj.type == ITEM_THORNBUSH_SEED) ? DIE_THORNBUSH : DIE_SPIKE;
                            }
                        }
                        // Растение: полив или сбор плода. Урон — как по любой постройке (замер: молот и меч ломают,
                        // вилы и лейка урона не наносят). TODO: сверить с оригиналом — ранит ли рука
                        const bool plant_changed = hit_plant(player, obj.uid, now, inventory_full, harvested_anything);

                        obj.health = static_cast<int16_t>(std::min<int>(obj.health - damage, obj.max_health));

                        if (obj.health <= 0) {
                            const uint32_t uid = obj.uid;
                            // сломал чужую постройку — +10 (score_per_grind); свою и тиммейта — нет
                            if (obj.owner_pid != 0 && !allies(obj.owner_pid, player->id)) player->score += SCORE_PER_GRIND;
                            auto bit_loot = buildings.find(uid);
                            const int loot_item = (bit_loot != buildings.end()) ? bit_loot->second.item : -1;
                            it = map_grid[nx][ny].erase(it); 
                            forget_building(uid, g_tick + HIT_EFFECT_TICKS);   // DELETE клиентам — вместе с жизнью
                            give_building_loot(player, loot_item);   // 2/3 рецепта ломавшему
                            if (obj.type == ITEM_EMERALD_MACHINE) emerald_machine_broken(obj.owner_pid, player->id, now);
                            continue; 
                        } else {
                            broadcast_building_hit(obj.uid, hit_push_angle(static_cast<float>(player->px),
                                                                           static_cast<float>(player->py), obj.x, obj.y));
                            auto bit = buildings.find(obj.uid);
                            if (bit != buildings.end()) {
                                bool changed = refresh_building_life(bit->second, obj) || plant_changed;
                                // Дверь: любой удар кроме чинилки открывает/закрывает — своя и тиммейта. На сервере
                                // переключится на следующем тике, клиенту — ещё тиком позже (apply_pending_doors)
                                if (is_door(obj.type) && weapon.tool_type != TOOL_WRENCH && allies(obj.owner_pid, player->id)) {
                                    if (door_can_toggle(obj))   // решение — сейчас, переключение — на тике
                                        pending_doors.push_back({obj.uid, g_tick + HIT_SHOW_TICKS, (bit->second.info & 1) != 0});
                                }
                                // жизнь (и плоды растения) — на следующем тике (apply_pending_hurts): у оригинала стена
                                // меняется пакетом после твоего ATTACK (door_1795202927288.txt, 41 из 42)
                                if (changed) pending_hurts.push_back({HURT_BUILDING, obj.uid, 0, g_tick + HIT_EFFECT_TICKS});
                            }
                            ++it; 
                        }
                    } 
                    else { // ПРИРОДА
                        broadcast_hit_animation(nx, ny, obj.type, hit_push_angle(static_cast<float>(player->px),
                                                                                 static_cast<float>(player->py), obj.x, obj.y));
                        if (obj.drop_item == INV::CACTUS) {   // колет и пустой, по порядку обхода
                            spike_damage = CACTUS_HIT_DAMAGE;
                            spike_owner = 0;
                            spike_cause = DIE_CACTUS;
                        }

                        if (obj.health <= 0) {
                            hit_depleted = true; // Фиксируем пустоту
                        } 
                        else {
                            int yield = 0;
                            if (obj.drop_item == INV::PLANT || obj.drop_item == INV::CACTUS) {
                                yield = 1;   // куст: всегда 1 за удар, чем бы ни били (и киркой тоже)
                            }
                            else if (weapon.tool_type == TOOL_PICKAXE) {
                                yield = (weapon.tool_tier + 1) - obj.resistance;
                            }
                            else if ((weapon.tool_type == TOOL_NONE || weapon.tool_type == TOOL_MACHETE) && obj.resistance == 0) {
                                yield = 1;   // дерево без кирки берут только руки и мачете
                            }

                            if (yield > 0 && !can_take_item(player, obj.drop_item)) {
                                inventory_full = true;     // ресурс не тратим: класть некуда
                            } else if (yield > 0) {
                                int actual_given = std::min((int)obj.health, yield);
                                obj.health -= actual_given;
                                harvested_anything = true; // Фиксируем успех!
                                give_item(player, obj.drop_item, actual_given);
                                if (obj.drop_item == INV::AMETHYST) quest_done(player, Q_AMETHYST);   // добыл киркой
                                else if (obj.drop_item == INV::REIDITE) quest_done(player, Q_REIDITE);
                                player->score += gather_score(obj.drop_item) * static_cast<uint32_t>(actual_given);
                                // ягод на кусте стало меньше: клиентам — тиком после твоего ATTACK, как у оригинала (HURT_FRUIT)
                                if (obj.fruit_id) pending_hurts.push_back({HURT_FRUIT, obj.fruit_id, 0, g_tick + HIT_EFFECT_TICKS});
                                
                                if (obj.health < obj.max_health) mark_object_for_regen(&obj);
                            } else {
                                hit_wrong_tool = true; // ХП есть, но yield = 0 (слабая кирка или книга)
                            }
                        }
                        ++it;
                    }
                } else {
                    ++it;
                }
            }
        }
    }

        // Лопата копает под собой на каждом ударе. На алерты по объектам это не влияет:
    // лопатой по дереву — земля выкопалась, а сообщение "не тот инструмент" всё равно уходит.
    bool dig_full = false;
    if (weapon.tool_type == TOOL_SHOVEL) try_dig(player, weapon, dig_full);

    // --- ПРОВЕРКА И ОТПРАВКА АЛЕРТОВ (В ПРАВИЛЬНОМ ПОРЯДКЕ) ---
    if (dig_full || (inventory_full && !harvested_anything)) {
        send_inv_full(player);
    } else if (!harvested_anything) {
        uint8_t packet_id = 0;
        if (hit_depleted)        packet_id = 18;   // Empty
        else if (hit_wrong_tool) packet_id = 6;    // не тот инструмент
        if (packet_id != 0) {
            uint8_t pkt[1] = {packet_id};
            send_to(player, std::string_view(reinterpret_cast<char*>(pkt), 1));
        }
    }
    // Ответный урон — вместе с уроном по цели, тиком после ATTACK (apply_pending_player_hits). Убил чужой шип — килл и
    // 15 % владельцу шипа (credit_kill), колючка и кактус — никому (spike_owner 0)
    if (spike_damage > 0) {
        const uint64_t owner_born = (spike_owner > 0 && spike_owner < PLAYER_SLOTS) ? players[spike_owner].born_time : 0;
        pending_player_hits.push_back({spike_owner < PLAYER_SLOTS ? spike_owner : 0, owner_born, static_cast<uint32_t>(player->id),
                                       player->born_time, spike_damage, g_tick + HIT_EFFECT_TICKS, spike_cause, false});
    }
}

// ===== Стрелы и заклинания (луки, посохи) =====
// Владелец, 2026-11-20; замер оригинала — debug/arrows_1795134703601.txt, …135009217.txt (docs/tools/arrow_logger.js): лук и посох
// бьют как меч в своём радиусе с уроном ровно 0 (get_item_stats), а на удар из стрелка вылетает снаряд — юнит SPELL (у
// оригинала units[113], id подряд: 31, 32, 33 — пул игрока, как у построек). Клиент (world.js, ITEMS.SPELL): info & 0xF —
// вид, остальное info — x, откуда летит; extra без младшего бита — y, extra & 1 — поверху; x, y юнита — конец пути, клиент
// сам ведёт к нему со скоростью speed (у оригинала 600). Новому зрителю шлём вылет с того места, где снаряд сейчас.
// Лук стреляет стрелами своего тира и ниже — первая, что есть, свой тир первым (редактор: *_arrow_ammos); посохи —
// светлячком (редактор: ammo of the hurt / heal wand). Стрела: урон по игрокам 15…45, по мобам 20…1200 (редактор), по
// постройкам — как по игрокам (LANG клиента: «Building Damage»), скорость 0.6, дальность 900 (редактор). Посох жизни лечит
// 15, посох смерти ранит на 15 (владелец).
// Во что попадает (владелец): игроки, мобы, природа, стены, шипы, закрытые двери (и с шипами), колодец, кровать, камень
// воскрешения, изумрудная машина, экстракторы, сундук, печь, верстак, мельница, хлебная печь, тотем (spell_blocked_by);
// остальное — крыши, мосты, башни, семечки (и с плодами), костры, грядки, гирлянды, таблички, открытые двери — пролетает.
// Стрелок на башне — пролетает всё, кроме вражеских крыш, людей и природы. Одна цель на снаряд. Защита — шлем от игроков +
// щит от стрел (редактор: 13 / 17 / 21 / 25 / 29 / 33). Тиммейт — 30 %.
constexpr float SPELL_SPEED = 600.0f;        // px/с (редактор 0.6; у оригинала в юните 600)
constexpr float SPELL_RANGE = 900.0f;        // стрелы: редактор spell_dist_*, оригинал — конец пути в ~900 px
constexpr float WAND_RANGE = 600.0f;         // посохи: оригинал — конец пути в ~600 px (arrows_1795135009217)
constexpr float SPELL_RADIUS = 5.0f;         // владелец: ~5 px (у природы пролетает в ~5 px от края коллизии)
constexpr float SPELL_START = 0.0f;          // владелец: вылетает ровно из центра игрока (у клиента оригинала снаряд виден
                                             // ~10 px впереди — медиана по 154 выстрелам, — но бьёт и то, что стоит на тебе)
constexpr float SPELL_ROOF_RADIUS = 25.0f;   // TODO: замер — вражеская крыша с башни: стрела проходит ~четверть клетки (владелец)
constexpr int   WAND_POWER = 15;             // владелец: посох жизни лечит 15, посох смерти — 15 урона игроку
constexpr int   WAND_BUILDING_DAMAGE = 15;   // посох смерти по постройкам (владелец: деревянная стена 1000 HP −1.5 % за
                                             // попадание, каменная 1500 — −1 %)
constexpr int   WAND_MOB_DAMAGE = 50;        // посох смерти по мобам: волк (300) за 6, краб (240) за 5, рыба (300) за 6 —
                                             // от 50 до 59 (владелец). Посох жизни по мобам — 0, не лечит
constexpr uint16_t SPELL_ACTION = 64;        // у оригинала у снаряда action 64 (IDLE)

struct ArrowStats { int item; uint8_t kind; int players, mobs, buildings; };
const ArrowStats ARROWS[] = {   // по тиру: деревянная … драконья
    {INV::WOOD_ARROW,     2, 15, 20,   15},
    {INV::STONE_ARROW,    3, 20, 100,  20},
    {INV::GOLD_ARROW,     4, 25, 200,  25},
    {INV::DIAMOND_ARROW,  5, 30, 300,  30},
    {INV::AMETHYST_ARROW, 6, 35, 600,  35},
    {INV::REIDITE_ARROW,  7, 40, 900,  40},
    {INV::DRAGON_ARROW,   8, 45, 1200, 45},
};

// Сколько видов стрел берёт лук (с деревянной): деревянный 1 … драконий 7; 0 — не лук
constexpr int bow_tier(int tool) {
    switch (tool) {
        case INV::WOOD_BOW:     return 1;
        case INV::STONE_BOW:    return 2;
        case INV::GOLD_BOW:     return 3;
        case INV::DIAMOND_BOW:  return 4;
        case INV::AMETHYST_BOW: return 5;
        case INV::REIDITE_BOW:  return 6;
        case INV::DRAGON_BOW:   return 7;
        default:                return 0;
    }
}

// Щит в руке от стрел и заклинаний (редактор: shield_defense_spell)
constexpr int shield_vs_spell(int tool) {
    switch (tool) {
        case INV::WOOD_SHIELD:     return 13;
        case INV::STONE_SHIELD:    return 17;
        case INV::GOLD_SHIELD:     return 21;
        case INV::DIAMOND_SHIELD:  return 25;
        case INV::AMETHYST_SHIELD: return 29;
        case INV::REIDITE_SHIELD:  return 33;
        // Изумрудный: у оригинала в sea farm «Arrow defence: 18» против 16 у рейдитового (стрелы там новые, у нас старые) —
        // на ступень выше рейдитового по нашей шкале (владелец, 2026-11-25: так)
        case INV::EMERALD_SHIELD:  return 37;
        default:                   return 0;
    }
}

// Постройки, в которые снаряд с земли попадает (владелец); остальные пролетает
bool spell_blocked_by(int type) {
    switch (type) {
        case ITEM_WALL: case ITEM_STONE_WALL: case ITEM_GOLD_WALL: case ITEM_DIAMOND_WALL:
        case ITEM_AMETHYST_WALL: case ITEM_REIDITE_WALL:
        case ITEM_SPIKE: case ITEM_STONE_SPIKE: case ITEM_GOLD_SPIKE: case ITEM_DIAMOND_SPIKE:
        case ITEM_AMETHYST_SPIKE: case ITEM_REIDITE_SPIKE:
        case ITEM_WELL: case ITEM_BED: case ITEM_RESURRECTION: case ITEM_EMERALD_MACHINE:
        case ITEM_EXTRACTOR_MACHINE_STONE: case ITEM_EXTRACTOR_MACHINE_GOLD: case ITEM_EXTRACTOR_MACHINE_DIAMOND:
        case ITEM_EXTRACTOR_MACHINE_AMETHYST: case ITEM_EXTRACTOR_MACHINE_REIDITE:
        case ITEM_CHEST: case ITEM_FURNACE: case ITEM_WORKBENCH: case ITEM_WINDMILL: case ITEM_BREAD_OVEN: case ITEM_TOTEM:
            return true;   // колючий куст, как тыква и прочие посадки, пролетает (владелец)
        default:
            return is_door(type);   // двери — только закрытые (у открытой коллизии нет, см. spell_target_radius)
    }
}

// Стоит на башне: в клетке его тела башня, сам не летит (клиент: world.find_tower по клетке)
bool on_tower(const PlayerData* p) {
    if (p->flying) return false;
    const int cx = static_cast<int>(p->px / CHUNK_SIZE), cy = static_cast<int>(p->py / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return false;
    for (const auto& o : map_grid[cx][cy])
        if (o.is_building && o.type == ITEM_WOOD_TOWER) return true;
    return false;
}

inline float spell_now_dist(const Spell& s, uint64_t now) {
    return std::min(s.range, SPELL_SPEED * static_cast<float>(now - s.t0) / 1000.0f);
}

UnitData make_spell_unit(uint32_t uid, const Spell& s, uint64_t now) {
    const float d = spell_now_dist(s, now);
    UnitData u;
    u.pid = static_cast<uint8_t>(uid / MAX_UNITS);
    u.id = static_cast<uint16_t>(uid % MAX_UNITS);
    u.type = ITEM_SPELL;
    u.angle = static_cast<uint8_t>(s.angle - 64);   // оригинал: угол юнита = курс − 90° (24 из 24 выстрелов)
    u.action = SPELL_ACTION;
    u.x = static_cast<uint16_t>(std::clamp(s.sx + s.dx * s.range, 0.0f, 65535.0f));
    u.y = static_cast<uint16_t>(std::clamp(s.sy + s.dy * s.range, 0.0f, 65535.0f));
    const uint16_t cx = static_cast<uint16_t>(std::clamp(s.sx + s.dx * d, 0.0f, 65535.0f));
    const uint16_t cy = static_cast<uint16_t>(std::clamp(s.sy + s.dy * d, 0.0f, 65535.0f));
    u.info = static_cast<uint16_t>((cx & 0xFFF0) | (s.kind & 0xF));
    u.extra = static_cast<uint16_t>((cy & 0xFFFE) | (s.fly ? 1 : 0));
    u.speed = static_cast<uint16_t>(SPELL_SPEED);
    return u;
}

// Выстрел на ударе (perform_attack): лук — стрелой своего тира и ниже, посох — светлячком. Нет снаряда — только удар
// Списание — [11, id, 1] (оригинал, handler_logger: decrease_item(стрела, 1), с посоха — (светлячок, 1)). Шляпа ведьмы не
// нужна, только светлячки (владелец; LANG клиента устарел). Нет стрел — ничего не шлёт, только удар (handler_logger)
// angle — угол стрелка на момент удара (снаряд вылетает тиком позже, вместе с ATTACK)
void shoot(PlayerData* p, uint64_t now, uint8_t angle) {
    const int tool = p->equipped_tool;
    Spell s;
    int ammo = -1;
    const int tier = bow_tier(tool);
    if (tier > 0) {
        for (int k = tier - 1; k >= 0; k--)
            if (p->inventory[ARROWS[k].item] > 0) {
                const ArrowStats& a = ARROWS[k];
                ammo = a.item;
                s.kind = a.kind;
                s.players = a.players;
                s.mobs = a.mobs;
                s.buildings = a.buildings;
                break;
            }
    } else if (tool == INV::WAND1 || tool == INV::WAND2) {
        if (p->inventory[INV::FIREFLY] > 0) {
            ammo = INV::FIREFLY;
            s.heal = (tool == INV::WAND1);
            s.kind = s.heal ? 1 : 0;
            s.players = WAND_POWER;
            s.mobs = s.heal ? 0 : WAND_MOB_DAMAGE;
            s.buildings = s.heal ? 0 : WAND_BUILDING_DAMAGE;   // снаряд посоха смерти ломает стены (владелец)
        }
    }
    if (ammo < 0) return;
    const int id = free_unit_id(static_cast<uint8_t>(p->id));
    if (id < 0) return;

    p->inventory[ammo] -= 1;
    send_decrease_item(p, ammo, 1);

    const float a = static_cast<float>(angle) / 255.0f * PI_2;   // как клиент: байт / 255 · 2π
    s.pid = static_cast<uint8_t>(p->id);
    s.id = static_cast<uint16_t>(id);
    s.angle = angle;
    s.dx = std::cos(a);
    s.dy = std::sin(a);
    s.sx = static_cast<float>(p->px) + s.dx * SPELL_START;
    s.sy = static_cast<float>(p->py) + s.dy * SPELL_START;
    s.air = p->flying != 0;
    s.tower = on_tower(p);
    s.fly = s.air || s.tower;   // TODO: сверить — когда снаряд рисуется поверху
    s.t0 = now;
    // Дальность — до края карты, если он ближе
    const float wx = static_cast<float>(CHUNK_SIZE * WORLD_CHUNKS_W - 1), wy = static_cast<float>(CHUNK_SIZE * WORLD_CHUNKS_H - 1);
    float range = (tool == INV::WAND1 || tool == INV::WAND2) ? WAND_RANGE : SPELL_RANGE;
    if (s.dx > 1e-6f) range = std::min(range, (wx - s.sx) / s.dx);
    if (s.dx < -1e-6f) range = std::min(range, -s.sx / s.dx);
    if (s.dy > 1e-6f) range = std::min(range, (wy - s.sy) / s.dy);
    if (s.dy < -1e-6f) range = std::min(range, -s.sy / s.dy);
    s.range = std::max(0.0f, range);

    const uint32_t uid = static_cast<uint32_t>(s.pid) * MAX_UNITS + s.id;
    spells[uid] = s;
    queue_unit(make_spell_unit(uid, s, now));
}

// Радиус постройки / природы для снаряда (0 — пролетает): с коллизией — коллизия (у открытой двери её нет), без — хитбокс
float spell_target_radius(const Spell& s, const StaticObject& obj) {
    if (!obj.is_building) {
        if (s.air || mob_pickup_item(obj.type) >= 0) return 0.0f;   // летящий над природой; коллизия дикого алоэ — моб
        return obj.col_radius > 0.0f ? obj.col_radius : obj.hit_radius;
    }
    if (s.air) return 0.0f;
    if (s.tower) {
        if (obj.type != ITEM_ROOF || allies(obj.owner_pid, s.pid)) return 0.0f;
        return SPELL_ROOF_RADIUS;
    }
    if (!spell_blocked_by(obj.type)) return 0.0f;
    if (is_door(obj.type)) return obj.col_radius;   // открытая — 0, пролетает
    return obj.col_radius > 0.0f ? obj.col_radius : obj.hit_radius;
}

inline bool mob_is_bird(uint16_t type) { return type == ITEM_HAWK || type == ITEM_VULTURE; }

// Попадание в игрока: краснеет (и призрак — урона нет), посох жизни лечит, остальное — урон минус шлем и щит от стрел
void spell_hit_player(const Spell& s, PlayerData* shooter, PlayerData* t, uint64_t now) {
    if (shooter) shooter->hit_player_at = now;
    if (t->ghost) { t->state_pulse |= STATE_HURT; return; }
    if (s.heal) {
        if (t->health < MAX_HEALTH) t->state_pulse |= STATE_HEAL;
        t->health = std::min(t->health + static_cast<float>(s.players), MAX_HEALTH);
        send_gauges(t);
        return;
    }
    t->state_pulse |= STATE_HURT;
    int dmg = std::max(0, s.players - get_helmet_defense(t->helmet).players - shield_vs_spell(t->equipped_tool));
    if (allies(s.pid, t->id)) dmg = static_cast<int>(dmg * TEAM_HIT_SHARE);   // TODO: сверить — тиммейт стрелой
    if (dmg <= 0) return;
    t->health -= static_cast<float>(dmg);
    // Посох смерти — DIE[37] «Avada Kedavra» (владелец), стрела — игрок
    t->death_cause = (s.kind == 0) ? DIE_DEATH_STAFF : DIE_PLAYER;
    if (t->hit_slow_count < 255) t->hit_slow_count++;
    send_gauges(t);
    if (t->health <= 0.0f) { t->killer_pid = s.pid; t->killer_at = now; }   // 15 % очков и килл — credit_kill
}

// Попадание в моба: как удар (нейтральный злится), урон по мобам. Посох жизни — 0 урона и не лечит (владелец). Дикое алоэ
// и пшеница — умирают, очки стрелку, а предмета нет (владелец)
void spell_hit_mob(const Spell& s, PlayerData* shooter, uint16_t id, uint64_t now) {
    auto it = mobs.find(id);
    if (it == mobs.end()) return;
    Mob& m = it->second;
    if (mob_neutral(m.type)) { m.angry = true; m.anger = mob_calm_decisions(m.type); }
    m.hp -= s.mobs;
    if (m.type == ITEM_SAND_WORM) sandworm_hit(m, now);
    if (m.hp <= 0) { kill_mob(shooter, id, now, false, false); return; }
    UnitData u = make_mob_unit(m);
    u.action = STATE_HURT;
    queue_unit(u);
}

// Попадание в постройку: урон постройкам; сломал — очки стрелку и изумрудная машина, как ударом, но ресурсов (2/3 рецепта)
// за слом стрелой и посохом нет (владелец, 2026-11-25)
void spell_hit_building(const Spell& s, PlayerData* shooter, int gx, int gy, uint32_t uid, uint64_t now) {
    auto& cell = map_grid[gx][gy];
    auto it = std::find_if(cell.begin(), cell.end(), [uid](const StaticObject& o) { return o.is_building && o.uid == uid; });
    if (it == cell.end()) return;
    StaticObject& obj = *it;
    const int damage = s.buildings;
    obj.health = static_cast<int16_t>(std::min<int>(obj.health - damage, obj.max_health));
    if (obj.health <= 0) {
        const uint32_t owner = obj.owner_pid;
        const uint16_t type = obj.type;
        if (shooter && owner != 0 && !allies(owner, shooter->id)) shooter->score += SCORE_PER_GRIND;
        cell.erase(it);
        forget_building(uid);
        if (type == ITEM_EMERALD_MACHINE) emerald_machine_broken(owner, s.pid, now);
        return;
    }
    broadcast_building_hit(uid, hit_push_angle(s.sx, s.sy, obj.x, obj.y));
    auto bit = buildings.find(uid);
    if (bit != buildings.end() && refresh_building_life(bit->second, obj)) broadcast_building(bit->second, false);
}

// Общий тик (оригинал, debug/arrows_1795134703601.txt, …135009217.txt): от появления до удаления снаряда всегда целое
// число тиков (стена в 326 px — 9 тиков, дверь в ~205 — 6, игрок под крышей с башни в ~508 — 14, крыша в 526 — 15), а за
// тик он пролетает ~37 px. Сходится так: на тике снаряд стоит в точке, где был на прошлом тике, и если она внутри круга
// «радиус цели + SPELL_RADIUS» — попадание; урон и удаление уходят одним пакетом (жизнь стены — в том же сообщении). Поэтому
// у клиента он ещё ~50 px летит в цель (владелец). Конец пути — так же: точка прошлого тика дальше дальности — удалить
// (у оригинала удаление через ~2–3 тика после конца пути, у нас 1–2; не видно — клиент гасит снаряд у конца).
// Несколько целей в точке — сначала игрок, потом моб, потом постройка / природа; среди них — кто глубже (владелец: с башни
// стрела влетает во вражескую крышу и бьёт игрока под ней). Цель, внутри которой снаряд появился, не считается
void update_spells(uint64_t now, bool move_tick) {
    if (spells.empty() || !move_tick) return;
    std::vector<uint32_t> gone;
    for (auto& [uid, s] : spells) {
        const float at = s.done;               // где был на прошлом тике
        s.done = spell_now_dist(s, now);       // где сейчас — проверим на следующем
        if (at >= s.range) { gone.push_back(uid); continue; }
        const float x = s.sx + s.dx * at, y = s.sy + s.dy * at;
        PlayerData* shooter = (s.pid > 0 && s.pid < PLAYER_SLOTS && players[s.pid].alive) ? &players[s.pid] : nullptr;

        // глубина (расстояние − радиус) < 0 — внутри. Игроки и мобы попадаются всегда, даже если стоят на стрелке (владелец:
        // мобы на тебе и вплотную не убивались — моб, добежавший до точки вылета, выпадал из целей). Постройка и природа, внутри
        // которых точка вылета, — не цель (стрелок на башне, у крыши)
        auto depth = [&](float cx, float cy, float r) { return std::hypot(cx - x, cy - y) - r; };
        auto depth_static = [&](float cx, float cy, float r) {
            if (std::hypot(cx - s.sx, cy - s.sy) < r) return 1.0f;
            return depth(cx, cy, r);
        };
        int group = 9;   // 0 игрок, 1 моб, 2 постройка / природа
        float best = 0.0f;
        PlayerData* hit_player = nullptr;
        int hit_mob = -1, hit_gx = -1, hit_gy = -1;
        uint32_t hit_obj = 0;
        bool hit_building = false;
        uint16_t hit_type = 0;
        float hit_ox = 0, hit_oy = 0;
        auto better = [&](int g, float d) { return d < 0.0f && (g < group || (g == group && d < best)); };

        // Игроки: летящий снаряд — только летящих, с земли — только стоящих (TODO: сверить)
        for (int i = 1; i < PLAYER_SLOTS; i++) {
            PlayerData* t = &players[i];
            if (!t->alive || t->id == s.pid || (t->flying != 0) != s.air) continue;
            const float d = depth(static_cast<float>(t->px), static_cast<float>(t->py), PLAYER_RADIUS + SPELL_RADIUS);
            if (better(0, d)) { group = 0; best = d; hit_player = t; }
        }
        // Мобы: летящий снаряд — только птиц, сидящих и в прыжке (владелец). Червь под землёй — пролетает (владелец)
        if (group > 1)
            for (auto& [id, m] : mobs) {
                if (s.air && !mob_is_bird(m.type)) continue;
                if (m.type == ITEM_SAND_WORM && !m.out) continue;
                if (m.type == ITEM_WHEAT_MOB) continue;   // дикую пшеницу пролетает (владелец), дикое алоэ — ломает
                float mx, my;
                mob_pos(m, now, mx, my);
                const float d = depth(mx, my, get_unit_radii(m.type).hit + SPELL_RADIUS);
                if (better(1, d)) { group = 1; best = d; hit_player = nullptr; hit_mob = id; }
            }
        // Постройки и природа — клетки вокруг точки
        if (group > 2) {
            const float pad = MAX_COL_RADIUS + SPELL_RADIUS;
            const int gx1 = std::max(0, static_cast<int>((x - pad) / CHUNK_SIZE));
            const int gy1 = std::max(0, static_cast<int>((y - pad) / CHUNK_SIZE));
            const int gx2 = std::min(WORLD_CHUNKS_W - 1, static_cast<int>((x + pad) / CHUNK_SIZE));
            const int gy2 = std::min(WORLD_CHUNKS_H - 1, static_cast<int>((y + pad) / CHUNK_SIZE));
            for (int gx = gx1; gx <= gx2; gx++)
                for (int gy = gy1; gy <= gy2; gy++)
                    for (const StaticObject& obj : map_grid[gx][gy]) {
                        const float r = spell_target_radius(s, obj);
                        if (r <= 0.0f) continue;
                        const float d = depth_static(obj.x, obj.y, r + SPELL_RADIUS);
                        if (better(2, d)) {
                            group = 2; best = d;
                            hit_obj = obj.is_building ? obj.uid : 1;   // природа: просто остановиться
                            hit_building = obj.is_building;
                            hit_gx = gx; hit_gy = gy;
                            hit_type = obj.type; hit_ox = obj.x; hit_oy = obj.y;
                        }
                    }
        }

        if (group == 9) continue;
        if (hit_player) spell_hit_player(s, shooter, hit_player, now);
        else if (hit_mob >= 0) spell_hit_mob(s, shooter, static_cast<uint16_t>(hit_mob), now);
        else if (hit_building) spell_hit_building(s, shooter, hit_gx, hit_gy, hit_obj, now);
        else broadcast_hit_animation(hit_gx, hit_gy, hit_type, hit_push_angle(x, y, hit_ox, hit_oy));   // дерево, кактус
                                                                   // трясутся, ресурса и сообщения нет (владелец)
        gone.push_back(uid);
    }
    for (uint32_t uid : gone) {
        spells.erase(uid);
        queue_unit(delete_unit_data(uid));
    }
}

void broadcast_unit_update(PlayerData* player, uint16_t target_x, uint16_t target_y) {
    std::vector<uint8_t> payload;
    payload.reserve(2 + sizeof(UnitData));
    payload.push_back(0);
    payload.push_back(0);

    UnitData unit;
    unit.pid = static_cast<uint8_t>(player->id);
    unit.id = 0;
    unit.angle = player->angle;
    unit.action = player->action;
    unit.type = 0;
    unit.x = target_x;
    unit.y = target_y;
    unit.info = player_unit_info(player);
    unit.speed = static_cast<uint16_t>(player->speed);
    unit.extra = player->vehicle;

    uint8_t* b = reinterpret_cast<uint8_t*>(&unit);
    payload.insert(payload.end(), b, b + sizeof(UnitData));

    broadcast(std::string_view(reinterpret_cast<char*>(payload.data()), payload.size()));
}

// std::string build_handshake(uint32_t pid, float spawn_x, float spawn_y) {
//     std::string s_pid = std::to_string(pid);
//     std::string s_x = std::to_string(static_cast<int>(spawn_x));
//     std::string s_y = std::to_string(static_cast<int>(spawn_y));
//     std::string self_player = "[{\"i\": " + s_pid + ", \"n\": \"Starver\", \"s\": 0, \"a\": 0, \"c\": 0, \"b\": 0, \"d\": 0, \"g\": 0, \"l\": 1, \"p\": 0}]";
//     std::string json = "[3,0,1," + s_x + "," + self_player + ",0,0,1000,[]," + s_pid + "," + s_y + ",100,1,0,[],0,0,[],0,35751,230,310,6,0,\"Server C++\",[],0,0]";
//     return json;
// }
// Состояние юнита игрока так, как оно уходит в пакете юнитов
UnitData make_player_unit(const PlayerData* player, uint64_t now) {
    UnitData unit;
    unit.pid = static_cast<uint8_t>(player->id);
    unit.id = 0;
    unit.angle = player->angle;
    unit.action = player->action;
    unit.type = 0;
    unit.x = static_cast<uint16_t>(std::floor(player->tx));
    unit.y = static_cast<uint16_t>(std::floor(player->ty));
    unit.info = player_unit_info(player);
    // float shown_speed = player->speed + player->river_mod;
    // float shown_speed = (player->vehicle != VEHICLE_NONE) ? mount_move_speed(player, now)
    //                                                       : player->speed + player->river_mod;

    float shown_speed = (player->vehicle != VEHICLE_NONE) ? mount_move_speed(player, now, true)
                                                          : player->speed + player->river_mod;
    // if (player->vehicle != VEHICLE_NONE && now < player->next_attack_time) shown_speed = std::max(shown_speed - 40.0f, 1.0f);
    // if (player->vehicle != VEHICLE_NONE && now < player->next_attack_time) shown_speed = std::max(shown_speed - 40.0f, 0.0f);
    unit.speed = static_cast<uint16_t>(shown_speed);
    unit.extra = player->vehicle;
    return unit;
}

// gm: все полоски на 100 % (тепло — середина шкалы: ни холода, ни жара). Клиенту — на тике полосок, как обычно
void god_refill(PlayerData* player) {
    player->health = MAX_HEALTH;
    player->food = 100.0f;
    player->water = 100.0f;
    player->cold = 100.0f;
    player->warm = 100.0f;
    player->oxygen = 100.0f;
}

void send_gauges(PlayerData* player) {
    if (!player->ws) return;
    auto pct = [](float v) { return static_cast<uint8_t>(std::clamp(v, 0.0f, 100.0f)); };
    // [16, life, food, cold, thirst, oxygen, warm, bandage], клиент делит на 100
    uint8_t pkt[8] = {16, pct(player->health / MAX_HEALTH * 100.0f), pct(player->food), pct(player->cold),
                      pct(player->water), pct(player->oxygen), pct(player->warm), static_cast<uint8_t>(player->bandage)};
    player->ws->send(std::string_view(reinterpret_cast<char*>(pkt), sizeof(pkt)), uWS::OpCode::BINARY);
}

// Смерть — единственный способ покинуть мир. Слот освобождается, очки остаются на токене.
// Убийство шипом засчитывается владельцу шипа (владелец; в редакторе «Spike kills count», по умолчанию выключено):
// +1 килл и score_per_kill = 15 % очков жертвы (дробь отбрасываем — TODO: сверить с оригиналом). Так же — убийство оружием
// (perform_attack ставит killer_pid). Призрак (score_per_ghost_kill 10 %) — когда будет
constexpr float SCORE_PER_KILL = 0.15f;
void credit_kill(PlayerData* victim) {
    const uint32_t k = victim->killer_pid;
    if (k == 0 || k >= PLAYER_SLOTS || k == static_cast<uint32_t>(victim->id)) return;
    if (get_time_ms() - victim->killer_at > 100) return;   // убил не шип: умер позже от другого
    PlayerData* killer = &players[k];
    // Убийца сам умирает в этом же тике (убили друг друга: урон обоим ушёл одним тиком) — никому: ни килла, ни 15 %
    // (владелец, 2026-11-21; было — тому, кто позже по слоту, он ещё жив, когда считается первый). Но если он станет
    // призраком (сердце / синяя корона) — он не умер окончательно, ему засчитывается (владелец)
    if (!killer->alive || (killer->health <= 0.0f && !can_become_ghost(killer))) return;
    killer->kill++;
    killer->score += static_cast<uint32_t>(static_cast<double>(victim->score) * SCORE_PER_KILL);
}

void become_ghost(PlayerData* p, uint64_t now);
inline bool can_become_ghost(const PlayerData* p);

std::vector<uint32_t> dying_players;   // умершие: DELETE и ящик смерти — на следующем тике (finish_player_deaths)
void finish_player_death(PlayerData* player, uint64_t now);
void submit_life_result(PlayerData* p, bool death, uint64_t now);   // итог жизни в API (ниже, у heartbeat)

// allow_ghost = false — окончательная смерть (призрак не воскрес за 60 с). howdie 0 — причина последнего урона
void kill_player(PlayerData* player, uint8_t howdie = 0, bool allow_ghost = true) {
    if (!player->alive) return;
    if (howdie == DIE_UNKNOWN) howdie = player->death_cause;
    flush_pending_drops(player, get_time_ms());   // выкинул и умер до тика — ящик всё равно появляется
    if (allow_ghost && !player->ghost && can_become_ghost(player)) { become_ghost(player, get_time_ms()); return; }
    std::cout << LOG_WARN << "Player died. PID: " << player->id << std::endl;
    credit_kill(player);
    team_on_death(player);
    // Окончательная смерть (призраком стал бы — вернулись выше): итог жизни — в очередь в API (гостю — нет; Roadmap, этап 2,
    // п. 8). Только положить в очередь — сеть в своём потоке (results_loop)
    submit_life_result(player, true, get_time_ms());

    // Не складываем: если на токене уже лежат невостребованные очки, остаётся большее из двух.
    // Так несколько человек на одном токене не могут нафармить сумму.
    // Постройки умершего удаляются сразу
    {
        std::vector<uint32_t> own;
        for (const auto& [uid, b] : buildings) if (b.pid == player->id) own.push_back(uid);
        for (uint32_t uid : own) remove_building(uid);
    }

    if (!player->token.empty() && player->bank_holder) {
        const uint64_t now_bank = get_time_ms();
        TokenBank* b = token_bank_get(player->token, now_bank);
        if (!b) b = &token_bank[player->token];
        b->points = static_cast<uint32_t>(std::min<uint64_t>(0xFFFFFFFFull, static_cast<uint64_t>(b->points) + player->score));
        b->expire = now_bank + BANK_KEEP_MS;
    }

    WebSocketType* ws = player->ws;
    if (ws) {
        // killed: [25, howdie], kills u16 в байтах 2-3, банк очков u32 в байтах 4-7
        uint8_t pkt[8] = {25, howdie, 0, 0, 0, 0, 0, 0};
        const uint16_t kills = static_cast<uint16_t>(std::min<uint32_t>(player->kill, 65535));
        std::memcpy(pkt + 2, &kills, 2);
        const uint32_t bank = player->score;
        std::memcpy(pkt + 4, &bank, 4);
        ws->send(std::string_view(reinterpret_cast<char*>(pkt), sizeof(pkt)), uWS::OpCode::BINARY);
        ws->getUserData()->player = nullptr;   // чтобы .close не трогал уже свободный слот
        net_watch_socket(ws, get_time_ms());  // клиент сам закроет; не закрыл и нового handshake нет — закроем через 5 с
        player->ws = nullptr;
    }
    player->alive = false;

    // Смерть у остальных — как у оригинала (debug/mobdeath_1795202045392.txt, 3 из 3): жертва краснеет пакетом после удара,
    // следом короткое [15], а пропадает вместе с появлением ящика смерти — ещё через тик, в одном пакете. Здесь: покраснение,
    // если было (удар, от которого умер, — тот же тик), [15] — сразу; DELETE и ящик — finish_player_deaths на следующем тике.
    // Слот до тех пор занят (dying): новичок с тем же pid получил бы чужой DELETE
    if (player->state_pulse) {
        player->action |= player->state_pulse;
        player->state_pulse = 0;
        queue_unit(make_player_unit(player, get_time_ms()));
    }
    const uint8_t dead_pkt[2] = {15, static_cast<uint8_t>(player->id)};
    broadcast(std::string_view(reinterpret_cast<const char*>(dead_pkt), 2));
    player->dying = true;
    player->died_at = get_time_ms();
    dying_players.push_back(player->id);

    if (ws) ws->end(1000);
}

// Общий тик после смерти игрока: DELETE юнита (тем, у кого он есть) и ящик смерти — одним пакетом; слот свободен
void finish_player_deaths(uint64_t now) {
    if (dying_players.empty()) return;
    std::vector<uint32_t> later;
    for (uint32_t id : dying_players) {
        PlayerData* player = &players[id];
        if (!player->dying) continue;
        if (player->died_at >= now) { later.push_back(id); continue; }   // умер в этом кадре — на следующем тике
        finish_player_death(player, now);
    }
    dying_players.swap(later);
}

void finish_player_death(PlayerData* player, uint64_t now) {
    UnitData unit = make_player_unit(player, now);
    unit.action = 1;   // STATE.DELETE: flush_outbox шлёт тем, у кого юнит есть, и забывает его
    queue_unit(unit);

    // Ящик смерти ровно под игроком, с его углом, скин player->dead. Падает и пустой, но только если
    // прожил DEAD_BOX_MIN_LIFE_MS. Не выпадают: рука, рюкзак, золотая несушка (маунт). Пиратская сабля — выпадает (владелец,
    // 2026-11-28; раньше не выпадала)
    {
        const uint64_t now_kill = player->died_at;   // прожил — до смерти
        if (now_kill - player->born_time >= DEAD_BOX_MIN_LIFE_MS) {
            std::vector<std::pair<int, int>> loot;
            for (int it = 0; it < INV_COUNT; it++) {
                if (player->inventory[it] == 0) continue;
                if (it == INV::HAND || it == INV::BAG || it == INV::GOLDEN_HEN) continue;
                loot.push_back({it, player->inventory[it]});
            }
            // Вперемешку (владелец): не влезло при сборе — пропадает случайное, а не то, что игрок положил в последние слоты
            std::shuffle(loot.begin(), loot.end(), mob_rng());
            spawn_crate(ITEM_DEAD_BOX, static_cast<float>(player->tx), static_cast<float>(player->ty),
                        static_cast<uint8_t>(player->angle), player->dead, CRATE_DEATH_HP,
                        CRATE_DEATH_PROTECT, DEAD_BOX_LIFE_MS, loot, now, false, false, player);
        }
    }

    const uint32_t id = player->id;
    *player = PlayerData{};
    player->id = id;
}

// Камера игрока сдвинулась или он только зашёл: всё, что вошло в камеру, — целиком,
// всему, что вышло, — DELETE. hard = пакет [1, 0, ...]: клиент сначала стирает все свои юниты
void refresh_view(PlayerData* p, uint64_t now, bool hard) {
    if (!p->ws) return;
    const View v = view_of(p);
    std::vector<uint8_t> pkt;
    if (hard) { p->known.clear(); pkt.push_back(1); pkt.push_back(0); }

    std::unordered_set<uint32_t> seen;
    auto show = [&](uint32_t uid, const UnitData& u) {
        seen.insert(uid);
        if (p->known.insert(uid).second) append_unit(pkt, u);   // у клиента его ещё нет
    };

    // Игроки (в том числе сам игрок и те, кто не в сети)
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* q = &players[i];
        if (!q->alive || !in_view(v, q->tx, q->ty)) continue;
        show(q->id * MAX_UNITS, make_player_unit(q, now));
    }
    // Мобы (сундуки)
    for (const auto& [id, m] : mobs)
        if (in_view(v, m.tx, m.ty)) show(id, make_mob_unit(m));
        else if (m.type == ITEM_HAWK || m.type == ITEM_VULTURE) {   // птица в камере, а летит за неё — см. bird_in_view
            const UnitData u = make_mob_unit(m);
            if (bird_in_view(v, u)) show(id, u);
        }
    // Ящики
    for (const auto& [id, c] : crates)
        if (in_view(v, c.x, c.y)) show(id, make_crate_unit(c));
    // Снаряды: новому — вылет с того места, где снаряд сейчас
    for (const auto& [uid, s] : spells) {
        const UnitData u = make_spell_unit(uid, s, now);
        if (in_view(v, u.x, u.y) || spell_in_view(v, u)) show(uid, u);
    }
    // Постройки и ягоды — по клеткам камеры
    const int gx1 = std::max(0, static_cast<int>(std::floor(v.x1 / CHUNK_SIZE)));
    const int gy1 = std::max(0, static_cast<int>(std::floor(v.y1 / CHUNK_SIZE)));
    const int gx2 = std::min(WORLD_CHUNKS_W - 1, static_cast<int>(v.x2 / CHUNK_SIZE));
    const int gy2 = std::min(WORLD_CHUNKS_H - 1, static_cast<int>(v.y2 / CHUNK_SIZE));
    for (int gx = gx1; gx <= gx2; gx++)
        for (int gy = gy1; gy <= gy2; gy++)
            for (const auto& obj : map_grid[gx][gy]) {
                if (!in_view(v, obj.x, obj.y)) continue;
                if (obj.is_building) {
                    auto it = buildings.find(obj.uid);
                    if (it != buildings.end() && !building_show_later.count(obj.uid))   // новая — на своём тике
                        show(obj.uid, make_building_unit(it->second));
                } else if (obj.fruit_id) {
                    show(obj.fruit_id, make_fruit_unit(obj));
                }
            }

    // Всё, что у клиента было, но в камеру больше не попадает
    for (auto it = p->known.begin(); it != p->known.end(); ) {
        if (seen.count(*it)) { ++it; continue; }
        append_unit(pkt, delete_unit_data(*it));
        it = p->known.erase(it);
    }

    if (pkt.size() > 2 || hard)
        p->ws->send(std::string_view(reinterpret_cast<const char*>(pkt.data()), pkt.size()), uWS::OpCode::BINARY);
}

// Счёт в списке игроков клиент разворачивает через Utils.restore_number
uint32_t compress_score(uint32_t score) {
    if (score < 10000) return score;
    if (score < 1000000) return 10000 + score / 100;
    return 20000 + std::min<uint32_t>(score / 1000, 45535);
}

// ===== Лидерборд =====
// [21] (клиент: leaderboard → user.ldb.init, Uint16Array): u16[0] = 21, u16[1] — свой счёт, дальше пары (pid, счёт) — топ
// LEADERBOARD_SIZE живых по очкам (и призраки, и закрывшие вкладку — как список в handshake); счёт сжат compress_score.
// Клиент обнуляет очки всем, кого нет в пакете, и считает пакет понгом (сбрасывает таймер обрыва). Раньше на пинг [13]
// уходило [21, 0] — у клиента это пустой лидерборд. Раз в LEADERBOARD_EVERY всем в сети и в ответ на пинг.
constexpr uint64_t LEADERBOARD_EVERY = 2000;   // владелец: раз в 2 с
constexpr size_t   LEADERBOARD_SIZE = 10;      // клиент рисует 10 строк

// Пары (pid, сжатый счёт), по очкам вниз; равные — по pid (TODO: сверить с оригиналом)
std::vector<uint16_t> leaderboard_top() {
    std::vector<const PlayerData*> list;
    for (int i = 1; i < PLAYER_SLOTS; i++) if (players[i].alive) list.push_back(&players[i]);
    const size_t n = std::min(list.size(), LEADERBOARD_SIZE);
    std::partial_sort(list.begin(), list.begin() + n, list.end(), [](const PlayerData* a, const PlayerData* b) {
        return (a->score != b->score) ? a->score > b->score : a->id < b->id;
    });
    std::vector<uint16_t> top;
    top.reserve(n * 2);
    for (size_t i = 0; i < n; i++) {
        top.push_back(static_cast<uint16_t>(list[i]->id));
        top.push_back(static_cast<uint16_t>(compress_score(list[i]->score)));
    }
    return top;
}

void send_leaderboard(PlayerData* player, const std::vector<uint16_t>& top) {
    if (!player->ws) return;
    std::vector<uint16_t> pkt;
    pkt.reserve(2 + top.size());
    pkt.push_back(21);   // байты 21, 0
    pkt.push_back(static_cast<uint16_t>(compress_score(player->score)));
    pkt.insert(pkt.end(), top.begin(), top.end());
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt.data()), pkt.size() * sizeof(uint16_t)));
}

void update_leaderboard(uint64_t now) {
    static uint64_t next = 0;
    if (now < next) return;
    next = now + LEADERBOARD_EVERY;
    const std::vector<uint16_t> top = leaderboard_top();
    for (int i = 1; i < PLAYER_SLOTS; i++) if (players[i].alive && players[i].ws) send_leaderboard(&players[i], top);
}

// ===== Бури (конфиг оригинала) =====
constexpr uint64_t SAND_STORM_MIN = 60000,  SAND_STORM_MAX = 300000, SAND_CALM_MIN = 240000, SAND_CALM_MAX = 480000;
constexpr uint64_t BLIZ_STORM_MIN = 60000,  BLIZ_STORM_MAX = 240000, BLIZ_CALM_MIN = 300000, BLIZ_CALM_MAX = 600000;
constexpr uint64_t STORM_WARNING = 20000;      // от начала бури до первого урона
constexpr uint64_t STORM_AFTER = 5000;         // после конца бури бьёт ещё 5 с
constexpr float    DAMAGE_SAND = 16.0f, DAMAGE_SAND_TURBAN1 = 7.0f, DAMAGE_SAND_TURBAN2 = 2.0f, DAMAGE_BLIZZARD = 26.0f;
constexpr uint64_t SAND_EVERY = 2000, SAND_TURBAN1_EVERY = 4000, SAND_TURBAN2_EVERY = 8000, BLIZZARD_EVERY = 4000;
constexpr uint64_t BLIZZARD_FIRST = 5000;      // метель: первый удар после 5 с подряд без укрытия

struct Storm {
    uint8_t  packet;              // 68 — песчаная буря, 69 — метель
    uint64_t storm_min, storm_max, calm_min, calm_max;
    bool     on = false;          // идёт буря (с предупреждением)
    uint64_t next_change = 0;     // когда начнётся / кончится
    uint64_t damage_from = 0;     // с какого момента бьёт (после предупреждения)
    uint64_t damage_until = 0;    // до какого момента бьёт (конец бури + 5 с)
};
Storm sand_storm{68, SAND_STORM_MIN, SAND_STORM_MAX, SAND_CALM_MIN, SAND_CALM_MAX};
Storm blizzard  {69, BLIZ_STORM_MIN, BLIZ_STORM_MAX, BLIZ_CALM_MIN, BLIZ_CALM_MAX};

inline uint64_t storm_random(uint64_t lo, uint64_t hi) {
    static std::mt19937_64 rng(std::random_device{}());
    return std::uniform_int_distribution<uint64_t>(lo, hi)(rng);
}

inline bool storm_hits(const Storm& s, uint64_t now) { return now >= s.damage_from && now < s.damage_until; }

// Раз в тик: начать или закончить бурю, сказать всем
void update_storm(Storm& s, uint64_t now) {
    if (s.next_change == 0) { s.next_change = now + storm_random(s.calm_min, s.calm_max); return; }   // старт сервера: затишье
    if (now < s.next_change) return;
    s.on = !s.on;
    if (s.on) {
        const uint64_t len = storm_random(s.storm_min, s.storm_max);   // предупреждение входит в длину
        s.damage_from  = now + STORM_WARNING;
        s.damage_until = now + len + STORM_AFTER;
        s.next_change  = now + len;
    } else {
        s.next_change = now + storm_random(s.calm_min, s.calm_max);
    }
    const uint8_t pkt[2] = {s.packet, static_cast<uint8_t>(s.on ? 1 : 0)};
    broadcast(std::string_view(reinterpret_cast<const char*>(pkt), 2));
}

// Защита шапки от метели (колонка "Blizzard" в Armor & hats)
inline float hat_blizzard_protection(int helmet) {
    switch (helmet) {
        case INV::EARMUFFS: case INV::HOOD: case INV::PEASANT:                return 8.0f;
        case INV::COAT: case INV::WINTER_HOOD: case INV::WINTER_PEASANT:
        case INV::PILOT_HELMET:                                               return 12.0f;
        case INV::CAP_SCARF:                                                  return 16.0f;
        case INV::FUR_HAT:                                                    return 20.0f;
        default:                                                              return 0.0f;
    }
}

// В пещере дракона метель не бьёт (зимой для скорости и холода пещера всё равно считается)
bool in_dragon_cave(const PlayerData* p) {
    for (const auto& b : biomes)
        if (b.type == 5 && is_in_biome(static_cast<float>(p->px), static_cast<float>(p->py), b)) return true;
    return false;
}

// restored: клиент вернулся в живого персонажа ([12] = 0, инвентарь в [14]).
// Иначе новая жизнь: [12] = новый token_id для куки, [13] = очки для кита.
// Handshake [24] — приветствие (клиент: create_welcome_text — строки через \n, «#rrggbb » в начале строки — цвет). Sea farm — текст
// оригинала (debug/sea_farm_handshake_answer.js [24], скрин владельца 2026-11-25) без последней строки — ссылки на Discord оригинала
// (https://discord.gg/starveio: у нас свой сервер — своя ссылка, если владелец захочет). Остальные режимы — без приветствия
// (владелец, 2026-11-27: было «Server C++»): пустая строка — клиент окно не показывает (welcome: пусто → message undefined)
std::string welcome_json() {
    if (!seafarm_mode()) return "\"\"";
    return json(std::string(
        "#00ffff Sea farm: \n \n"
        "#0daae9 This mode has unique quest and some new item for sell in the market \n"
        "#0daae9 You can obtain emerald in treasurE chest \n"
        "#0daae9 Crops grow speed is buffed by 25% ")).dump();
}

std::string build_handshake(const PlayerData* player, bool restored) {
    std::string s_pid = std::to_string(player->id);
    const uint64_t hs_now = get_time_ms();
    const std::string s_time  = std::to_string(world_is_night(hs_now));   // [5]  world.time: 0 день, 1 ночь
    const std::string s_clock = std::to_string(world_clock(hs_now));      // [15] world.clock.hour: мс от начала суток
    std::string s_x = std::to_string(static_cast<int>(player->px));
    std::string s_y = std::to_string(static_cast<int>(player->py));

    // world.players: все, кто есть в мире (и те, кто закрыл вкладку)
    json list = json::array();
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        const PlayerData& p = players[i];
        if (!p.alive) continue;
        list.push_back({
            {"i", p.id}, {"n", p.nickname}, {"s", p.skin}, {"a", p.accessory}, {"c", p.crate},
            {"b", p.book}, {"d", p.dead}, {"g", p.bag}, {"l", p.level}, {"p", compress_score(p.score)}
        });
    }
    std::string s_players = list.dump(-1, ' ', false, json::error_handler_t::replace);

    // Новая жизнь: в магазине — банк токена (свой счёт с 0)
    const uint32_t shop_value = restored ? 0 : player->kit_bank;
    std::string s_inventory = "[]";
    if (restored) s_inventory = json(player->inventory).dump();
    // Число 0 = «персонаж восстановлен»; иначе строка с новым token_id
    std::string s_token_id = restored ? "0" : json(player->token_id).dump();
    // [16] — сколько прожил (клиент: таймеры квестов), [17] — состояния квестов при перезаходе
    const std::string s_born = restored ? std::to_string(hs_now - player->born_time) : "0";
    const std::string s_quests = restored ? quest_states_json(player) : "[]";

    // [11] = длина world.players, [12] = token_id или 0, [13] = очки для кита, [14] = инвентарь
    // std::string json = "[3,0,1," + s_x + "," + s_players + ",0,0,1000," + cached_map_json_string + "," + s_pid + "," + s_y + ","
    //     + std::to_string(PLAYER_SLOTS) + "," + s_token_id + "," + std::to_string(shop_value)
    //     + "," + s_inventory + ",0,0,[],0,35751,230,310,6,0,\"Server C++\",[],0,0]";

    // [8] — user.team клиента (команда, лидер первым). Раньше тут уходила карта целиком: клиент её отсюда не берёт
    // (карта — встроенная ___MAP___ в map.js), а user.team становился массивом из 7600 записей
    // [6] — призрак (клиент: user.ghost.enabled)
    // [1] — режим (game_mode: 0 normal, 4 forest), [2] — сколько дней уже прожил (клиент: user.day — «You survived N days» на [20] и экран
    // смерти). Было всегда 1: новичку на первом [20] писало бы «2 days», на экране смерти — день лишний
    // [19] зерно, [20] × [21] размер карты, [22] острова (Forest: по ним клиент строит карту сам), [23] карта (client_map_json:
    // normal и vampire — карта сервера, как у оригинала; Forest — 0, LEGACY [23] не смотрит)
    const std::string s_days = restored ? std::to_string((hs_now - player->born_time) / DAY_LENGTH) : "0";
    const std::string s_world = std::to_string(map_seed) + "," + std::to_string(WORLD_CHUNKS_W) + ","
        + std::to_string(WORLD_CHUNKS_H) + "," + std::to_string(map_islands);
    std::string json = "[3," + std::to_string(game_mode) + "," + s_days + "," + s_x + "," + s_players + "," + s_time + "," + (player->ghost ? "1" : "0") + ",1000," + team_json(player) + "," + s_pid + "," + s_y + ","
        + std::to_string(PLAYER_SLOTS) + "," + s_token_id + "," + std::to_string(shop_value)
        // + "," + s_inventory + "," + s_clock + ",0,[],0,35751,230,310,6,0,\"Server C++\",[],0,0]";
        + "," + s_inventory + "," + s_clock + "," + s_born + "," + s_quests + ",0," + s_world + "," + client_map_json
        + "," + welcome_json() + "," + seafarm_recipes_json() + ","
        + (sand_storm.on ? "1" : "0") + "," + (blizzard.on ? "1" : "0") + "]";
    return json;
}

// Handshake клиента:
// [nickname, width, height, version, token, token_id, reconnect, skin, accessory, bag, book, crate, dead, ...]
constexpr size_t HS_NICKNAME = 0, HS_VERSION = 3, HS_TOKEN = 4, HS_TOKEN_ID = 5, HS_RECONNECT = 6;
// Версия клиента: CLIENT.VERSION_NUMBER в frontend/network/client.js. Не та — [4] «You have an old version, you need to clear
// your cache» (старше) или [57] «Your client version is too recent for this server» (новее), игрок не создаётся, клиент не
// переподключается. Выпустил клиент с несовместимыми изменениями — поднять номер и здесь, и в клиенте (владелец, 2026-11-21:
// на случай, если у игрока в кеше остался старый). 0 — не проверять
constexpr int CLIENT_VERSION = 52;
constexpr size_t HS_SKIN = 7, HS_ACCESSORY = 8, HS_BAG = 9, HS_BOOK = 10, HS_CRATE = 11, HS_DEAD = 12;

// token_id — это текущая жизнь; один и тот же токену дважды подряд не выдаётся
std::string new_token_id(const std::string& token) {
    static std::mt19937 rng(std::random_device{}());
    // Как в оригинале: 6 символов из того же набора, что и токен клиента (коды 48..121)
    std::uniform_int_distribution<int> ch(48, 121);
    std::string id;
    do {
        id.clear();
        for (int i = 0; i < 6; i++) id += static_cast<char>(ch(rng));
    } while (!token.empty() && token_last_id[token] == id);
    if (!token.empty()) token_last_id[token] = id;
    return id;
}

std::string base64_encode(const std::string& in) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        uint32_t v = (uint8_t(in[i]) << 16) | (uint8_t(in[i + 1]) << 8) | uint8_t(in[i + 2]);
        out += T[v >> 18]; out += T[(v >> 12) & 63]; out += T[(v >> 6) & 63]; out += T[v & 63];
    }
    if (i + 1 == in.size()) {
        uint32_t v = uint8_t(in[i]) << 16;
        out += T[v >> 18]; out += T[(v >> 12) & 63]; out += "==";
    } else if (i + 2 == in.size()) {
        uint32_t v = (uint8_t(in[i]) << 16) | (uint8_t(in[i + 1]) << 8);
        out += T[v >> 18]; out += T[(v >> 12) & 63]; out += T[(v >> 6) & 63]; out += '=';
    }
    return out;
}

std::string sha256_hex(const std::string& msg) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    auto rotr = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};

    std::string data = msg;
    const uint64_t bits = static_cast<uint64_t>(msg.size()) * 8;
    data += static_cast<char>(0x80);
    while (data.size() % 64 != 56) data += '\0';
    for (int i = 7; i >= 0; i--) data += static_cast<char>((bits >> (i * 8)) & 0xFF);

    for (size_t off = 0; off < data.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = (uint32_t(uint8_t(data[off + i * 4])) << 24) | (uint32_t(uint8_t(data[off + i * 4 + 1])) << 16) |
                   (uint32_t(uint8_t(data[off + i * 4 + 2])) << 8) | uint32_t(uint8_t(data[off + i * 4 + 3]));
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
            uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    char out[65];
    for (int i = 0; i < 8; i++) snprintf(out + i * 8, 9, "%08x", h[i]);
    return std::string(out, 64);
}

// Игрок в том же виде и порядке полей, что выдаёт inspect оригинала
std::string inspect_player(const PlayerData* p) {
    auto str = [](const std::string& v) { return json(v).dump(-1, ' ', false, json::error_handler_t::replace); };
    std::string o = "{ ";
    auto num = [&](const char* key, long long v, bool last = false) {
        o += std::string("\"") + key + "\":" + std::to_string(v) + (last ? "" : ", ");
    };
    auto raw = [&](const char* key, const std::string& v) {
        o += std::string("\"") + key + "\":" + v + ", ";
    };

    num("id", p->id);
    raw("account", str(sha256_hex(p->token)));
    raw("nickname", str(base64_encode(p->nickname)));
    json own_buildings = json::array();
    for (const auto& [uid, b] : buildings) {
        if (b.pid == p->id) own_buildings.push_back({b.type, b.id, static_cast<int>(b.x), static_cast<int>(b.y)});
    }
    raw("buildings", own_buildings.dump());
    raw("inventory", json(p->inventory).dump());
    num("helmet", p->helmet);
    num("weapon", p->equipped_tool);
    num("health", static_cast<int>(p->health));
    num("mount", p->vehicle);
    num("x", static_cast<int>(p->px));
    num("y", static_cast<int>(p->py));
    num("angle", p->angle);
    num("crafting", p->crafting);
    num("bandage", p->bandage);
    num("team", p->team);
    num("bed", p->bed);
    num("level", p->level);
    num("tower", p->tower);
    num("roof", p->roof);
    num("flying", p->flying);
    num("score", p->score);
    num("attacking", p->is_attacking ? 1 : 0);
    num("day", p->day);
    raw("cosmetics", "{\"skin\":" + std::to_string(p->skin) + ",\"accessory\":" + std::to_string(p->accessory) +
                     ",\"book\":" + std::to_string(p->book) + ",\"bag\":" + std::to_string(p->bag) +
                     ",\"crate\":" + std::to_string(p->crate) + ",\"dead\":" + std::to_string(p->dead) + "}");
    num("ghost", p->ghost);
    num("fire", p->fire);
    num("lava", p->in_lava ? 1 : 0);
    num("spike", p->spike);
    num("kill", p->kill);
    num("food", static_cast<int>(p->food));
    num("cold", static_cast<int>(p->cold));
    num("warm", static_cast<int>(p->warm));
    num("oxygen", static_cast<int>(p->oxygen));
    num("water", static_cast<int>(p->water));
    raw("addr", str(sha256_hex(p->addr)));
    o += "\"data\":\"\" }";
    return o;
}

// Длины COSMETICS.* клиента — вся косметика оригинала (debug/window_cosmetict_original_skins.js), в его порядке.
// Обновлять вместе с клиентом (frontend/graphics/flat.js): позиция за длиной — клиент рисует sprite[…][позиция] и падает
// (у других игр скриптеры слали скин 999). Ящики мобов (и золотых курицы, несушки) у оригинала — обычные ящики-скины
constexpr int COSMETIC_SKINS = 306, COSMETIC_ACCESSORIES = 124, COSMETIC_BOOKS = 56,
              COSMETIC_BAGS = 82, COSMETIC_CRATES = 114;

// Позиция вне списка — первый (бесплатный) вариант. Владение проверяет API при выдаче токена захода (shop.game_profile)
inline int cosmetic_or_default(int v, int count) { return (v >= 0 && v < count) ? v : 0; }

// Бесплатная косметика (RARITY.FREE) — первые позиции списков: 4 скина, 5 аксессуаров (с «никаким»), 1 книга, 2 рюкзака,
// 2 ящика (владелец, 2026-11-27; сверено с api/cosmetics.json → order). Меняется клиент — сверить заново
constexpr int FREE_SKINS = 4, FREE_ACCESSORIES = 5, FREE_BOOKS = 1, FREE_BAGS = 2, FREE_CRATES = 2;

// Один живой персонаж на аккаунт на сервере (владелец, 2026-11-27): аккаунт уже у живого персонажа здесь (и вышедшего, но
// оставшегося в мире, и призрака) — новый заходит как гость, без отказа: аккаунта нет (итоги жизни не идут), уровень 0, только
// бесплатная косметика, без набора за хлеб. На других серверах (режим, нода) тот же аккаунт — можно
bool account_in_game(uint32_t account) {
    if (account == 0) return false;
    for (int i = 1; i < PLAYER_SLOTS; i++)
        if (players[i].alive && players[i].account == account) return true;
    return false;
}

void join_as_guest(JoinInfo& j) {
    j.account = 0;
    j.level = 0;
    j.bread_kit = false;
    j.skin = j.skin < FREE_SKINS ? j.skin : 0;
    j.accessory = j.accessory < FREE_ACCESSORIES ? j.accessory : 0;
    j.bag = j.bag < FREE_BAGS ? j.bag : 0;
    j.book = j.book < FREE_BOOKS ? j.book : 0;
    j.crate = j.crate < FREE_CRATES ? j.crate : 0;
    j.dead = j.dead < FREE_CRATES ? j.dead : 0;
}

// Текст от игрока (ник, чат): только целые символы UTF-8, без управляющих (перевод строки, табуляция, C1), не больше
// max_chars символов. Длинное или битое клиент рисовал бы как есть (create_text — холст по длине строки)
std::string clean_text(std::string_view s, size_t max_chars) {
    std::string out;
    size_t chars = 0;
    for (size_t i = 0; i < s.size() && chars < max_chars;) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const size_t len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3
                         : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        bool ok = len != 0 && i + len <= s.size();
        for (size_t k = 1; ok && k < len; k++) ok = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        if (!ok) { i++; continue; }                                                     // битый байт — мимо
        const bool control = (len == 1 && (c < 0x20 || c == 0x7F))
                          || (len == 2 && c == 0xC2 && static_cast<unsigned char>(s[i + 1]) < 0xA0);   // C1
        if (!control) { out.append(s.substr(i, len)); chars++; }
        i += len;
    }
    return out;
}

// ===== Чат: [0, "текст"] от клиента → остальным [0, pid, "текст"] (свой клиент показывает сам). Клиент рисует его над
// игроком, только если тот у него в камере. Поле чата клиента — maxlength 70.
// Антиспам: у клиента оригинала есть [14] mute — «You speak too much»; пороги — владелец (2026-11-21: так и оставить)
constexpr size_t   CHAT_MAX_CHARS = 70;
constexpr int      CHAT_BURST     = 5;        // сколько сообщений подряд можно
constexpr uint64_t CHAT_WINDOW_MS = 5000;
constexpr uint64_t CHAT_MUTE_MS   = 30000;    // на сколько затыкает
constexpr size_t   NICKNAME_MAX_CHARS = 16;   // поле ника клиента: maxlength 16

void handle_chat(PlayerData* p, std::string_view message, uint64_t now) {
    const json j = json::parse(message, nullptr, false);
    if (!j.is_array() || j.size() < 2 || !j[1].is_string()) return;
    const std::string text = clean_text(j[1].get_ref<const std::string&>(), CHAT_MAX_CHARS);
    if (text.find_first_not_of(' ') == std::string::npos) return;
    const uint8_t mute = 14;
    if (now < p->chat_muted_until) { send_to(p, std::string_view(reinterpret_cast<const char*>(&mute), 1)); return; }
    if (now - p->chat_window_from >= CHAT_WINDOW_MS) { p->chat_window_from = now; p->chat_count = 0; }
    if (++p->chat_count > CHAT_BURST) {
        p->chat_muted_until = now + CHAT_MUTE_MS;
        send_to(p, std::string_view(reinterpret_cast<const char*>(&mute), 1));
        return;
    }
    const std::string out = json({0, p->id, text}).dump(-1, ' ', false, json::error_handler_t::replace);
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* q = &players[i];
        if (q != p && q->alive && q->ws) q->ws->send(out, uWS::OpCode::TEXT);
    }
}

// Аксессуары «More than Level N»: позиции 109…120 = уровень 5, 10, … 60 (за ними — медали художника 121…123, без уровня)
constexpr int ACCESSORY_LEVEL_FIRST = 109, ACCESSORY_LEVEL_LAST = 120;

inline int accessory_required_level(int pos) {
    if (pos < ACCESSORY_LEVEL_FIRST || pos > ACCESSORY_LEVEL_LAST) return 0;
    return (pos - ACCESSORY_LEVEL_FIRST + 1) * 5;
}

// ===== Спавн игрока (владелец, 2026-11-20): как у мобов — случайная клетка летнего биома (лес, без пляжа), суша; в клетке и
// ±2 вокруг нет природы с коллизией, построек и мостов (mob_area_clear), ближе SPAWN_UNIT_CELLS клеток — ни игроков, ни
// мобов. Не нашлось — без учёта построек, мостов, игроков и мобов, только природа ±2 (владелец: чтобы карту не перекрыли
// мостами); и так нет — [51] «Server cannot find spawn location!». Точка — центр клетки. TODO: сверить с оригиналом
constexpr int SPAWN_UNIT_CELLS = 3;

bool spawn_nature_clear(int cx, int cy) {
    for (int i = -2; i <= 2; i++)
        for (int j = -2; j <= 2; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) return false;
            for (const auto& o : map_grid[nx][ny])
                if (!o.is_building && o.col_radius > 0.0f) return false;
        }
    return true;
}

bool spawn_units_clear(int cx, int cy, const PlayerData* self, uint64_t now) {
    if (!mob_area_clear(cx, cy)) return false;
    auto near = [&](float x, float y) {
        const int dx = static_cast<int>(x / CHUNK_SIZE) - cx, dy = static_cast<int>(y / CHUNK_SIZE) - cy;
        return std::abs(dx) <= SPAWN_UNIT_CELLS && std::abs(dy) <= SPAWN_UNIT_CELLS;
    };
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        const PlayerData* q = &players[i];
        if (q != self && q->alive && near(static_cast<float>(q->px), static_cast<float>(q->py))) return false;
    }
    for (const auto& [id, m] : mobs) {
        float mx = m.tx, my = m.ty;
        mob_pos(m, now, mx, my);
        if (near(mx, my)) return false;
    }
    return true;
}

// false — места нет нигде. Леса на карте нет вовсе — старая точка SPAWN_X, SPAWN_Y
bool find_player_spawn(const PlayerData* self, uint64_t now, float& out_x, float& out_y) {
    // Sea farm (владелец, 2026-11-23): леса нет, спавн — любая клетка карты, и на воде; но не в природе и не рядом с юнитами —
    // те же проверки, что и в лесу (сначала с игроками, мобами и постройками, потом только природа)
    if (seafarm_mode()) {
        if (WORLD_CHUNKS_W < 5 || WORLD_CHUNKS_H < 5) return false;
        for (int pass = 0; pass < 2; pass++)
            for (int attempt = 0; attempt < 600; attempt++) {
                const int cx = std::uniform_int_distribution<int>(2, WORLD_CHUNKS_W - 3)(mob_rng());
                const int cy = std::uniform_int_distribution<int>(2, WORLD_CHUNKS_H - 3)(mob_rng());
                if (pass == 0 ? !spawn_units_clear(cx, cy, self, now) : !spawn_nature_clear(cx, cy)) continue;
                out_x = cx * CHUNK_SIZE + CHUNK_SIZE / 2.0f;
                out_y = cy * CHUNK_SIZE + CHUNK_SIZE / 2.0f;
                return true;
            }
        return false;
    }
    std::vector<int> fit;
    std::vector<float> area;
    for (int i = 0; i < static_cast<int>(biomes.size()); i++) {
        const BiomeRect& b = biomes[i];
        if (b.type != 4 || b.x2 <= b.x1 || b.y2 <= b.y1) continue;
        fit.push_back(i);
        area.push_back((b.x2 - b.x1) * (b.y2 - b.y1));
    }
    if (fit.empty()) { out_x = SPAWN_X; out_y = SPAWN_Y; return true; }
    std::discrete_distribution<int> pick(area.begin(), area.end());
    for (int pass = 0; pass < 2; pass++)
        for (int attempt = 0; attempt < 600; attempt++) {
            const BiomeRect& b = biomes[fit[pick(mob_rng())]];
            const float rx = std::uniform_real_distribution<float>(b.x1, b.x2)(mob_rng());
            const float ry = std::uniform_real_distribution<float>(b.y1, b.y2)(mob_rng());
            const int cx = static_cast<int>(rx / CHUNK_SIZE), cy = static_cast<int>(ry / CHUNK_SIZE);
            if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) continue;
            const float x = cx * CHUNK_SIZE + CHUNK_SIZE / 2.0f, y = cy * CHUNK_SIZE + CHUNK_SIZE / 2.0f;
            if (!is_in_biome(x, y, b) || water_grid[cx][cy] > 0 || sand_grid[cx][cy] || point_in_lava_pool(x, y)) continue;
            if (pass == 0 ? !spawn_units_clear(cx, cy, self, now) : !spawn_nature_clear(cx, cy)) continue;
            out_x = x;
            out_y = y;
            return true;
        }
    return false;
}

// Первый пакет соединения. Возвращает игрока, к которому привязан сокет, или nullptr.
PlayerData* handle_handshake(WebSocketType* ws, std::string_view message) {
    json hs = json::parse(message, nullptr, false);
    if (!hs.is_array() || hs.size() <= HS_TOKEN_ID || !hs[HS_NICKNAME].is_string()) return nullptr;

    auto str_at = [&](size_t i) -> std::string {
        if (i >= hs.size()) return "";
        if (hs[i].is_string()) return hs[i].get<std::string>();
        if (hs[i].is_number_integer()) return std::to_string(hs[i].get<int64_t>());
        return "";
    };
    // Только целое, влезающее в int: дробное, строка, массив — 0; огромное — -1 (cosmetic_or_default даст 0).
    // Раньше брали любое число: get<int>() от 1e100 — неопределённое поведение
    auto int_at = [&](size_t i) -> int {
        if (i >= hs.size()) return 0;
        if (hs[i].is_number_unsigned()) {
            const uint64_t v = hs[i].get<uint64_t>();
            return v <= static_cast<uint64_t>(std::numeric_limits<int>::max()) ? static_cast<int>(v) : -1;
        }
        if (hs[i].is_number_integer()) {
            const int64_t v = hs[i].get<int64_t>();
            return (v >= std::numeric_limits<int>::min() && v <= std::numeric_limits<int>::max()) ? static_cast<int>(v) : -1;
        }
        return 0;
    };

    if (CLIENT_VERSION != 0) {
        const int version = int_at(HS_VERSION);
        if (version != CLIENT_VERSION) {
            std::cout << LOG_WARN << "Client version " << version << " != " << CLIENT_VERSION << ", handshake ignored" << std::endl;
            const uint8_t pkt = version < CLIENT_VERSION ? 4 : 57;   // old_version / new_version
            ws->send(std::string_view(reinterpret_cast<const char*>(&pkt), 1), uWS::OpCode::BINARY);
            return nullptr;
        }
    }

    const uint64_t now = get_time_ms();
    const std::string token = str_at(HS_TOKEN).substr(0, 64);

    // Живой персонаж с тем же token и тем же token_id — заходим в него
    PlayerData* player = find_player_by_token(token, str_at(HS_TOKEN_ID));
    const bool restored = (player != nullptr);

    if (restored) {
        if (player->ws) {
            // На токене уже кто-то сидит: ему steal_token, его сокет рвём, персонаж достаётся новому
            WebSocketType* old_ws = player->ws;
            const uint8_t steal = 30;
            old_ws->send(std::string_view(reinterpret_cast<const char*>(&steal), 1), uWS::OpCode::BINARY);
            std::cout << LOG_WARN << "Token taken over (steal_token sent to the old socket). PID: " << player->id << std::endl;
            old_ws->getUserData()->player = nullptr;
            detach_socket(player, now);
            old_ws->end(1000);
        }
        // Ввод не трогаем: клавиши и атака остаются такими, какими их оставил прошлый сокет
        std::cout << LOG_INFO << "Player restored. PID: " << player->id << std::endl;
    } else {
        if (int_at(HS_RECONNECT) == 1) {
            // Клиент восстанавливал связь, а персонажа уже нет (умер): fail_restore
            std::cout << LOG_WARN << "Reconnect refused (fail_restore): no alive player for this token + token_id" << std::endl;
            const uint8_t fail = 27;
            ws->send(std::string_view(reinterpret_cast<const char*>(&fail), 1), uWS::OpCode::BINARY);
            return nullptr;
        }
        player = allocate_player();
        if (!player) {
            // Мест нет и своего персонажа на сервере нет: [5] full — клиент пишет «Server is full!» и не переподключается
            std::cout << LOG_WARN << "Server is full, handshake ignored" << std::endl;
            const uint8_t full = 5;
            ws->send(std::string_view(reinterpret_cast<const char*>(&full), 1), uWS::OpCode::BINARY);
            return nullptr;
        }
        float spawn_x = SPAWN_X, spawn_y = SPAWN_Y;
        if (!find_player_spawn(player, now, spawn_x, spawn_y)) {
            // Места нет: слот обратно, клиенту [51] blocked — «Server cannot find spawn location! Spam the play button!»
            std::cout << LOG_WARN << "No spawn location, handshake ignored" << std::endl;
            const uint32_t slot_id = player->id;
            *player = PlayerData{};
            player->id = slot_id;
            const uint8_t blocked = 51;
            ws->send(std::string_view(reinterpret_cast<const char*>(&blocked), 1), uWS::OpCode::BINARY);
            return nullptr;
        }
        player->token = token;
        player->token_id = new_token_id(token);
        // Аккаунт уже у живого персонажа на этом сервере — этот заходит гостем (account_in_game; до набора за хлеб и косметики
        // ниже: они читают ws->getUserData()->join). Свой слот ещё без аккаунта — себя не находит
        if (ws->getUserData()->join.ok && account_in_game(ws->getUserData()->join.account)) {
            std::cout << LOG_INFO << "Account " << ws->getUserData()->join.account << " already plays here — joins as a guest" << std::endl;
            join_as_guest(ws->getUserData()->join);
        }
        player->inventory[INV::HAND] = 1;   // рука есть всегда, как в inspect оригинала
        // Стартовый набор (редактор «Starter kit»: fire 1, plant 2; владелец: любому заспавнившемуся — 2 ягоды и костёр).
        // Клиенту — gather сразу после handshake (ниже): инвентарь из handshake клиент берёт только при перезаходе
        if (seafarm_mode()) {
            // Sea farm — свой набор вместо костра и ягод (seafarm_starter_kit; клиенту — [40] и gather после handshake)
            player->inventory[INV::BAG] = 1;
            for (const auto& [item, n] : SEAFARM_STARTER_KIT) player->inventory[item] = n;
        } else {
            player->inventory[INV::FIRE] = 1;
            player->inventory[INV::PLANT] = 2;
        }
        // Набор за хлеб (владелец, 2026-11-27; токен захода, JoinInfo::bread_kit): пока действует — рюкзак и книга при каждом
        // появлении, во всех режимах (в sea farm рюкзак и так в наборе — добавляется книга). Квесты не проваливает, кит за очки
        // не заменяет (kit_shop не трогаем). Клиенту — [40] и книга в стартовом gather (ниже, после handshake)
        if (ws->getUserData()->join.ok && ws->getUserData()->join.bread_kit) {
            player->inventory[INV::BAG] = 1;
            player->inventory[INV::BOOK] = 1;
        }
        if (forest_mode()) {
            // Forest (владелец, 2026-11-22): ещё сок червя — на изумрудную машину (червей нет). Клиент в LEGACY кладёт его
            // себе сам (gather [0, SANDWORM_JUICE, 1] на handshake), поэтому в стартовый gather ниже не входит
            player->inventory[INV::SANDWORM_JUICE] = 1;
        }
        // Квесты не этого режима (Forest — два, sea farm — четыре, normal и vampire — без «50 000 очков» sea farm) сразу
        // закрыты, клиенту ничего не шлём (его строки спрятаны)
        for (int q = 0; q < QUEST_COUNT; q++)
            if (!quest_in_mode(q)) player->quest[q] = 1;
        // Счёт новой жизни — 0; банк токена — только для кита (заход продлевает срок банка). Держатель — если живого нет
        if (!token.empty()) {
            bool holder_alive = false;
            for (int i = 1; i < PLAYER_SLOTS; i++)
                if (&players[i] != player && players[i].alive && players[i].bank_holder && players[i].token == token) holder_alive = true;
            if (!holder_alive) {
                player->bank_holder = true;
                if (TokenBank* b = token_bank_get(token, now)) {
                    player->kit_bank = b->points;
                    b->expire = now + BANK_KEEP_MS;
                }
            }
        }
        std::string nickname = clean_text(str_at(HS_NICKNAME), NICKNAME_MAX_CHARS);
        // Без < и > (владелец: «чтобы никаких iframe не вставили в ник»): клиент вставляет ники в HTML списка команды —
        // там они экранируются (game.js), а это — на случай, если где-то ещё нет
        nickname.erase(std::remove_if(nickname.begin(), nickname.end(), [](char c) { return c == '<' || c == '>'; }),
                       nickname.end());
        if (nickname.find_first_not_of(" \t") == std::string::npos) {
            // Без ника — unnamed#N: номер растёт с каждым безымянным заходом, после 999 снова с 1 (владелец, как оригинал)
            static int unnamed_no = 0;
            unnamed_no = unnamed_no % 999 + 1;
            nickname = "unnamed#" + std::to_string(unnamed_no);
        }
        player->nickname = nickname;
        // player->skin = int_at(HS_SKIN);
        // player->accessory = int_at(HS_ACCESSORY);
        // player->bag = int_at(HS_BAG);
        // player->book = int_at(HS_BOOK);
        // player->crate = int_at(HS_CRATE);
        // player->dead = int_at(HS_DEAD);

        // Аккаунт в игре (владелец, 2026-11-27): с токеном захода — аккаунт, уровень и косметика из него (API проверил, что
        // она бесплатная или своя: shop.game_profile); без токена (нет NODE_SECRET, --no-join-token) — из handshake, уровень 1
        const JoinInfo& join = ws->getUserData()->join;
        if (join.ok) { player->account = join.account; player->level = join.level; }
        player->skin      = cosmetic_or_default(join.ok ? join.skin      : int_at(HS_SKIN),      COSMETIC_SKINS);
        player->accessory = cosmetic_or_default(join.ok ? join.accessory : int_at(HS_ACCESSORY), COSMETIC_ACCESSORIES);
        if (player->level < accessory_required_level(player->accessory)) player->accessory = 0;
        player->bag       = cosmetic_or_default(join.ok ? join.bag       : int_at(HS_BAG),       COSMETIC_BAGS);
        player->book      = cosmetic_or_default(join.ok ? join.book      : int_at(HS_BOOK),      COSMETIC_BOOKS);
        player->crate     = cosmetic_or_default(join.ok ? join.crate     : int_at(HS_CRATE),     COSMETIC_CRATES);
        player->dead      = cosmetic_or_default(join.ok ? join.dead      : int_at(HS_DEAD),      COSMETIC_CRATES);

        // Vampire (владелец, 2026-11-22; вики): днём рождаются только люди; ночью — вампир, если вампиров не больше, чем людей
        // (поровну — вампир), иначе человек. Вампир — скин VAMPIRE_SKIN (по нему клиент всё и рисует); человеку этот скин
        // не даём — клиент счёл бы его вампиром. Стартовый набор сверху обычного (костёр 1, ягоды 2): вампиру 4 крыши,
        // человеку 3 семечка чеснока — клиент кладёт их себе сам (client.js: gather [0, ROOF, 4] / [0, GARLIC_SEED, 3] на
        // handshake), поэтому в стартовый gather ниже не входят
        if (vampire_mode()) {
            int vampires = 0, humans = 0;
            for (int i = 1; i < PLAYER_SLOTS; i++) {
                const PlayerData& q = players[i];
                if (&q == player || !q.alive || q.dying) continue;
                if (q.vampire) vampires++; else humans++;
            }
            player->vampire = world_is_night(now) && vampires <= humans;
            if (player->vampire) {
                player->skin = VAMPIRE_SKIN;
                player->inventory[INV::ROOF] = 4;
            } else {
                if (player->skin == VAMPIRE_SKIN) player->skin = 0;
                player->inventory[INV::GARLIC_SEED] = 3;
            }
        }

        player->px = player->tx = spawn_x;   // find_player_spawn
        player->py = player->ty = spawn_y;
        player->last_phys_time = now;
        player->next_tick_time = now + 50;
        player->next_gauges_time = now + DELAY_GAUGES;   // первый тик через 5 с после захода — у каждого свой
        player->gauge_ticks = 0;
        player->born_time = now;     // новый игрок; при перезаходе (restored) время рождения не трогаем
        std::cout << LOG_INFO << "Player joined. PID: " << player->id << std::endl;

        // Остальным: new_player [2, id, nickname, skin, accessory, baglook, book, crate, dead, level]
        json np = {2, player->id, player->nickname, player->skin, player->accessory, player->bag,
                   player->book, player->crate, player->dead, player->level};
        broadcast(np.dump(-1, ' ', false, json::error_handler_t::replace), uWS::OpCode::TEXT);
    }

    player->ws = ws;
    player->offline_since = 0;
    player->addr = ws->getUserData()->addr;   // IP игрока, не nginx (client_ip)
    ws->getUserData()->player = player;

    // Экран клиента: в handshake [1] и [2] = screen.width + 200, screen.height + 200.
    // Нужен только чтобы найти центр экрана по углу из [1, x, y]; сама камера у всех 3840×2160
    {
        const int w = (hs.size() > 1 && hs[1].is_number_integer()) ? std::clamp(int_at(1), 0, 100000) - 200 : 1920;
        const int h = (hs.size() > 2 && hs[2].is_number_integer()) ? std::clamp(int_at(2), 0, 100000) - 200 : 1080;
        player->screen_w = std::clamp(w, 0, static_cast<int>(VIEW_W));
        player->screen_h = std::clamp(h, 0, static_cast<int>(VIEW_H));
    }
    player->cam_valid = false;   // до первого [1, x, y] — камера вокруг игрока

    // Клиент сам открыл магазин. Sea farm — китов нет (владелец, 2026-11-25): магазин не открывается, [21] отбрасывается (buy_kit)
    if (!restored && !seafarm_mode()) { player->kit_shop = true; player->kit_shop_until = now + KIT_SHOP_MS; }
    // Со сжатием (permessage-deflate, SHARED_COMPRESSOR): в handshake карта, ~150 КБ текста
    ws->send(build_handshake(player, restored), uWS::OpCode::TEXT, true);
    const bool bread_kit = !restored && ws->getUserData()->join.ok && ws->getUserData()->join.bread_kit;   // набор за хлеб
    const uint8_t bag_pkt = 40;
    if (!restored && seafarm_mode()) {
        // Sea farm: сначала рюкзак [40] (иначе у клиента 10 ячеек и половина набора не ляжет), потом набор одним gather —
        // в порядке скрина владельца (так клиент и раскладывает); набор за хлеб — ещё книга в конце
        ws->send(std::string_view(reinterpret_cast<const char*>(&bag_pkt), 1), uWS::OpCode::BINARY);
        std::vector<uint16_t> kit{3};
        for (const auto& [item, n] : SEAFARM_STARTER_KIT) { kit.push_back(static_cast<uint16_t>(item)); kit.push_back(static_cast<uint16_t>(n)); }
        if (bread_kit) { kit.push_back(static_cast<uint16_t>(INV::BOOK)); kit.push_back(1); }
        ws->send(std::string_view(reinterpret_cast<const char*>(kit.data()), kit.size() * sizeof(uint16_t)), uWS::OpCode::BINARY);
    } else if (!restored) {   // стартовый набор — одним gather, как содержимое ящика; набор за хлеб — сначала рюкзак [40], книга в gather
        if (bread_kit) ws->send(std::string_view(reinterpret_cast<const char*>(&bag_pkt), 1), uWS::OpCode::BINARY);
        std::vector<uint16_t> kit{3, static_cast<uint16_t>(INV::FIRE), 1, static_cast<uint16_t>(INV::PLANT), 2};
        if (bread_kit) { kit.push_back(static_cast<uint16_t>(INV::BOOK)); kit.push_back(1); }
        ws->send(std::string_view(reinterpret_cast<const char*>(kit.data()), kit.size() * sizeof(uint16_t)), uWS::OpCode::BINARY);
    }
    // Станции рядом (верстак, огонь, вода, колодец): клиент после handshake считает, что их нет, а сервер шлёт только
    // изменения — у перезашедшего у верстака они «не менялись», и рецепты с верстаком и разбор были недоступны, пока не
    // отойдёшь и не подойдёшь (владелец, 2026-11-21: «подойду к верстаку — не крафтит»). Шлём заново всё, что есть
    player->st_workbench = player->st_fire = player->st_water = player->st_well = false;
    update_station_flags(player, false);
    // Перезаход на свой токен: у клиента счётчик построек с нуля — сразу его [71] (владелец, 2026-11-21)
    if (restored) {
        uint16_t counts[PLAYER_SLOTS];
        count_units(counts);
        send_unit_count(player, counts[player->id]);
    }
    // Перезаход: клиент на handshake красит иконки исследователя в серые, а в [17] их нет — набранные биомы заново
    if (restored)
        for (int b = 0; b < 4; b++)
            if (player->explore_done & (1 << b)) quest_send(player, 67, b);
    refresh_view(player, now, true);   // [1, 0, ...]: клиент стирает старое, получает то, что в камере
    if (!restored) queue_unit(make_player_unit(player, now));   // новичка увидят те, у кого он в камере

    // Станции после перезахода НЕ пересылаем (как в оригинале): клиент их сбросил, а сервер
    // помнит старое состояние и пришлёт пакет только когда оно поменяется (сошёл с воды и вернулся).
    if (gauges_enabled) send_gauges(player);
    return player;
}

// Полоски тикают у всех игроков мира, в сети они или нет. false = игрок умер.
// TODO: день/ночь (сейчас всегда день), костры, кровать.
// bool update_gauges(PlayerData* player, uint64_t now) {
//     if (now < player->next_gauges_time) return true;
//     player->next_gauges_time = now + DELAY_GAUGES;

//     float damage = 0.0f;

//     player->food -= REDUCE_FOOD;
//     if (player->food <= 0.0f) { player->food = 0.0f; damage += DAMAGE_FOOD; }

//     player->water -= player->in_desert ? REDUCE_MORE_WATER : REDUCE_WATER;
//     if (player->water <= 0.0f) { player->water = 0.0f; damage += DAMAGE_WATER; }

//     if (player->in_lava)        player->cold += INCREASE_COLD_LAVA;
//     else if (player->in_desert) player->cold += INCREASE_COLD_DESERT_DAY;
//     else if (player->in_winter) player->cold -= REDUCE_COLD_WINTER_DAY;
//     else if (player->in_water)  player->cold -= REDUCE_COLD_WATER_DAY;
//     else                        player->cold -= REDUCE_COLD_DAY;
//     player->cold = std::min(player->cold, 100.0f);
//     if (player->cold <= 0.0f) { player->cold = 0.0f; damage += player->in_winter ? DAMAGE_COLD_WINTER : DAMAGE_COLD; }

//     if (player->in_water && !player->flying) player->oxygen -= REDUCE_OXYGEN;
//     else                                     player->oxygen += HEAL_OXYGEN;
//     player->oxygen = std::min(player->oxygen, 100.0f);
//     if (player->oxygen <= 0.0f) { player->oxygen = 0.0f; damage += DAMAGE_OXYGEN; }

//     if (damage > 0.0f) player->health -= damage;
//     else               player->health = std::min(player->health + GAUGE_HEAL, MAX_HEALTH);

//     send_gauges(player);
//     return player->health > 0.0f;
// }

// ===== Тепло шапок (таблица "Hats: warmth"): сколько холода прибавляет за тик =====
// day/night — лес, остальные колонки — вода, зима, лава. В жару (лава, пустыня днём) колонка лавы
// ОХЛАЖДАЕТ: тюрбан и защиты остужают, тёплые шапки греют сильнее.
// desert_day / desert_night — свои, не как у других биомов (замеры: итог за тик минус итог без шапки)
struct HatWarmth { int day, night, water_day, water_night, winter_day, winter_night, lava_day, lava_night,
                   desert_day, desert_night; };

constexpr HatWarmth get_hat_warmth(int helmet) {
    switch (helmet) {
        //                                 лес      вода     зима     лава(-грев)  пустыня
        case INV::EARMUFFS:            return {1, 10, 0, 0,   4, 10,   -4, -10,    2,  5};
        case INV::COAT:                return {2, 13, 0, 0,   8, 15,   -8, -15,    4,  7};
        case INV::CAP_SCARF:           return {2, 16, 0, 0,  16, 35,  -18, -35,    9, 15};
        case INV::FUR_HAT:             return {3, 17, 0, 0,  20, 42,  -22, -42,   11, 18};
        case INV::HOOD:                return {1, 10, 0, 0,   4, 10,   -4, -10,    2,  5};
        case INV::WINTER_HOOD:         return {2, 16, 0, 0,  14, 28,  -18, -35,    9, 15};
        case INV::PEASANT:             return {1, 10, 0, 0,   4, 10,   -4, -10,    2,  5};
        case INV::WINTER_PEASANT:      return {2, 16, 0, 0,  14, 28,  -18, -35,    9, 15};
        case INV::EXPLORER_HAT:        return {0,  3, 0, 0,   0,  3,    0,  -3,   -2, -3};
        case INV::PIRATE_HAT:          return {1, 10, 2, 15,  4, 10,   -4, -10,   -2, -3};
        case INV::PILOT_HELMET:        return {2, 16, 0, 0,  13, 28,  -18, -35,  -15, 15};
        case INV::CHRISTMAS_HAT:       return {2, 15, 0, 0,  13, 28,  -15, -30,    7, 15};
        case INV::ELF_HAT:             return {2, 14, 0, 0,  10, 20,  -10, -20,    5, 10};
        case INV::TURBAN1:             return {1, 10, 0, 0,   4, 10,    5,   5,  -10, 10};
        case INV::TURBAN2:             return {1, 10, 0, 0,   4, 10,   10,  10,  -15, 15};
        case INV::DIVING_MASK:         return {0,  0, 2, 15,  4, 10,   -4, -10,    2,  5};
        case INV::SUPER_DIVING_SUIT:   return {0,  0, 4, 20,  8, 15,   -8, -15,    4,  7};
        case INV::DIAMOND_PROTECTION:  return {-5, -5, -5, -5, -5, -5, 10, 10,     0,  0};
        case INV::AMETHYST_PROTECTION: return {-5, -5, -5, -5, -5, -5, 15, 15,     0,  0};
        case INV::REIDITE_PROTECTION:  return {-5, -5, -5, -5, -5, -5, 25, 25,     0,  0};
        default:                       return {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};   // шлемы и короны тепла не дают
    }
}

inline bool vehicle_keeps_oxygen(uint16_t v);   // ниже, у полосок

// Насколько шапка меняет тепло за тик (+ греет, − охлаждает). Порядок биомов как в biome_warmth
float hat_warmth(const PlayerData* p, bool night) {
    // Над водой на маунте, на котором кислород не тратится (дракончики, птицы), шапки не греют вовсе — ни как на суше, ни как в
    // воде (владелец, 2026-11-25: так в оригинале; маска на драконе над водой не греет). Не так: лодка (маска, костюм и пиратская
    // греют, как в воде; владелец, 2026-11-24) и королевский краб (греют как обычно — владелец: «он и так слабый»). Над водой —
    // без моста: мост — суша, там шапки греют как на суше. in_water мост снимает; над рекой в полёте in_water нет (течение
    // летящего не несёт) — реку смотрим по клетке тела
    if (vehicle_keeps_oxygen(p->vehicle) && p->vehicle != INV::BOAT && p->vehicle != INV::CRAB_BOSS) {
        bool water_below = p->in_water;
        if (!water_below && p->flying) {
            const int cx = static_cast<int>(p->px / CHUNK_SIZE), cy = static_cast<int>(p->py / CHUNK_SIZE);
            water_below = cx >= 0 && cx < WORLD_CHUNKS_W && cy >= 0 && cy < WORLD_CHUNKS_H
                       && water_grid[cx][cy] == 2 && !bridge_grid[cx][cy];
        }
        if (water_below) return 0.0f;
    }
    const HatWarmth w = get_hat_warmth(p->helmet);
    if (p->in_lava)   return -static_cast<float>(night ? w.lava_night : w.lava_day);   // в лаве + охлаждает
    if (p->in_desert) return static_cast<float>(night ? w.desert_night : w.desert_day);
    if (p->in_winter) return static_cast<float>(night ? w.winter_night : w.winter_day);
    // if (p->in_water)  return static_cast<float>(night ? w.water_night : w.water_day);
    if (p->in_water && !p->flying) return static_cast<float>(night ? w.water_night : w.water_day);   // в полёте вода не считается
    return static_cast<float>(night ? w.night : w.day);   // лес, пляж, острова
}

// Тепло биома за тик (+ греет, − охлаждает)
// float biome_warmth(const PlayerData* p, bool night) {
//         // На летающем транспорте (на земле или в воздухе): замеры с оригинала без шапки
//     if (is_flying_vehicle(p->vehicle)) {
//         if (p->in_lava)   return 25.0f;
//         if (p->in_desert) return night ? -25.0f : 15.0f;
//         if (p->in_winter) return night ? -60.0f : -27.0f;
//         if (p->in_water)  return night ? -28.0f : -2.0f;
//         return night ? -28.0f : -4.0f;                       // лес
//     }
//     if (p->in_lava)   return WARM_LAVA;
//     if (p->in_desert) return night ? WARM_DESERT_NIGHT : WARM_DESERT_DAY;
//     if (p->in_winter) return -(night ? COLD_WINTER_NIGHT : COLD_WINTER_DAY);
//     if (p->in_water)  return -(night ? COLD_WATER_NIGHT : COLD_WATER_DAY);
//     return -(night ? COLD_FOREST_NIGHT : COLD_FOREST_DAY);
// }
// Тепло биома за тик (+ греет, − охлаждает)
float biome_warmth(const PlayerData* p, bool night) {
    float v;
    if (p->in_lava)                      v = WARM_LAVA;
    else if (p->in_desert)               v = night ? WARM_DESERT_NIGHT : WARM_DESERT_DAY;
    else if (p->in_winter)               v = -(night ? COLD_WINTER_NIGHT : COLD_WINTER_DAY);
    else if (p->in_water && !p->flying)  v = -(night ? COLD_WATER_NIGHT : COLD_WATER_DAY);   // в полёте над водой — как в лесу
    else                                 v = -(night ? COLD_FOREST_NIGHT : COLD_FOREST_DAY);

    // Летающий транспорт (на земле и в воздухе): холодит ещё на 2 днём / 10 ночью, где биом охлаждает
    if (is_flying_vehicle(p->vehicle) && v < 0.0f) v -= night ? FLYER_COLD_NIGHT : FLYER_COLD_DAY;
    return v;
}

// Маска и костюм ныряльщика: на столько меньше кислорода уходит за тик (колонка "Oxygen loss")
inline float hat_oxygen_save(int helmet) {
    if (helmet == INV::DIVING_MASK)       return 14.0f;
    if (helmet == INV::SUPER_DIVING_SUIT) return 19.0f;
    return 0.0f;
}

// + греет: сначала холод до 100, остаток в жар (warm падает).  − охлаждает: сначала жар, потом холод
void add_warmth(PlayerData* p, float v) {
    if (v > 0.0f) {
        const float to_cold = std::min(v, 100.0f - p->cold);
        p->cold += to_cold;
        v -= to_cold;
        if (v > 0.0f && OVERHEATING) p->warm = std::max(0.0f, p->warm - v);
    } else if (v < 0.0f) {
        v = -v;
        const float to_warm = std::min(v, 100.0f - p->warm);
        p->warm += to_warm;
        v -= to_warm;
        p->cold = std::max(0.0f, p->cold - v);
    }
}

// Костры рядом: греет ли (ближе 200) и жжёт ли (ближе 50). Летящего ничто на земле не достаёт
struct FireNear { bool heat = false; bool flame = false; };

FireNear fire_near(const PlayerData* p) {
    FireNear f;
    if (p->flying) return f;
    // Стоит на лавовом озере (и на мосту над ним) — греет как костёр, без пламени: урон лавы — отдельно (владелец)
    if (in_lava_pool(p)) f.heat = true;
    const int cx = static_cast<int>(p->px / CHUNK_SIZE), cy = static_cast<int>(p->py / CHUNK_SIZE);
    const int scan = static_cast<int>(std::ceil(FIRE_HEAT_REACH / CHUNK_SIZE));
    for (int i = -scan; i <= scan; i++)
        for (int j = -scan; j <= scan; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            for (const auto& o : map_grid[nx][ny]) {
                if (!o.is_building) continue;
                const bool furnace = (o.type == ITEM_FURNACE);   // печь с дровами греет так же (200), но не жжёт
                if (o.type != ITEM_FIRE && o.type != ITEM_BIG_FIRE && !furnace) continue;
                if (furnace) {
                    auto bit = buildings.find(o.uid);
                    if (bit == buildings.end() || bit->second.fuel == 0) continue;
                }
                const double dx = p->px - o.x, dy = p->py - o.y, d2 = dx * dx + dy * dy;
                if (d2 < FIRE_HEAT_REACH * FIRE_HEAT_REACH)   f.heat = true;
                if (!furnace && d2 < FIRE_FLAME_REACH * FIRE_FLAME_REACH) f.flame = true;
            }
        }
    return f;
}

// ===== Капюшон: кража (вики «Hood», «Winter Hood», «Hoods» — debug/starve_wiki_hood*.html; описания клиента; владелец,
// 2026-11-20). Голой рукой (в руке ничего) по игроку — случайная стопка из его инвентаря, но не больше 255 (владелец: у него
// 1000 бутылок — украл 255, у него осталось 745). Можно, если:
// - капюшон — только ночью; зимний — и днём (последнее обновление оригинала, владелец);
// - вора не трогали (удар игрока по нему) и с надевания / прошлой кражи прошло 8 с; у зимнего ночью 4 с, днём 8;
// - вор не у огня: тепло костра, большого костра, печи с дровами, лавы — как у полосок, 200 (владелец: 200; «эффект
//   костра»). Летящего огонь не греет — в полёте воровать можно, что бы под ним ни горело (владелец);
// - на цели нет крестьянской одежды: капюшон не ворует ни у какой, зимний — только у зимней не ворует;
// - у цели не крали последние ROBBED_WAIT_MS (владелец: «10 воров разом у одного не украдут»).
// У тиммейта, у своих по тотему — можно (владелец). Не крадётся надетое (вики: «Equipped items cannot be stolen»): что в руке,
// шапка, маунт под ним; рука и рюкзак тоже. Цели — [11, предмет, n] (по 255), вору — [3, предмет, n] (оригинал, handler_logger
// у вора: gather [3, 201, 2]). Вору некуда положить (нет такого и нет слота) — кражи нет, ему [10], отсчёт не сбрасывается;
// такой уже есть — стакается и при полном инвентаре, без надписи (владелец). Украл — провал квестов «одному» (hood constraint).
// Удачная кража урона не наносит (оригинал: у обворованного жизнь 97 → 100 за 50 мс, 2 из 2). Отсчёт вора заново и от его
// попадания по игроку (украл или нет — perform_attack; владелец: «возможно»), промах (удар в пустоту) его не трогает (владелец,
// замер: отстоял 4 с, махнул мимо, сразу ударил — украл).
// Обворованный ждёт ROBBED_WAIT_MS — 8 с (владелец, 2026-11-21: так и оставить)
constexpr uint64_t STEAL_WAIT_MS = 8000, WINTER_STEAL_NIGHT_MS = 4000;
constexpr uint64_t ROBBED_WAIT_MS = 8000;
constexpr int      STEAL_MAX = 255;

// true — украл
bool try_steal(PlayerData* thief, PlayerData* victim, uint64_t now) {
    const int hood = thief->helmet;
    if (hood != INV::HOOD && hood != INV::WINTER_HOOD) return false;
    if (thief->equipped_tool != INV::HAND) return false;
    const bool night = world_is_night(now) != 0;
    if (hood == INV::HOOD && !night) return false;
    const uint64_t wait = (hood == INV::WINTER_HOOD && night) ? WINTER_STEAL_NIGHT_MS : STEAL_WAIT_MS;
    if (now - thief->steal_since < wait) return false;
    if (fire_near(thief).heat) return false;
    if (victim->helmet == INV::WINTER_PEASANT) return false;
    if (victim->helmet == INV::PEASANT && hood == INV::HOOD) return false;
    if (now < victim->robbed_until) return false;
    std::vector<int> stacks;
    for (int it = 0; it < INV_COUNT; it++) {
        if (victim->inventory[it] == 0) continue;
        if (it == INV::HAND || it == INV::BAG || it == victim->equipped_tool || it == victim->helmet) continue;
        if (victim->vehicle != VEHICLE_NONE && it == victim->vehicle) continue;   // VEHICLE_NONE = id каменного меча
        stacks.push_back(it);
    }
    if (stacks.empty()) return false;
    const int item = stacks[std::uniform_int_distribution<size_t>(0, stacks.size() - 1)(mob_rng())];
    if (!can_take_item(thief, item)) { send_inv_full(thief); return false; }
    const int n = take_from_player(victim, item, std::min<int>(STEAL_MAX, victim->inventory[item]));
    if (n <= 0) return false;
    give_item(thief, item, n);
    thief->steal_since = now;
    victim->robbed_until = now + ROBBED_WAIT_MS;
    quest_fail_alone(thief);
    return true;
}

// Под крышей: на клетке 100x100 игрока стоит крыша. Летящий над ней — не под крышей
bool under_roof(const PlayerData* p) {
    if (p->flying) return false;
    const int cx = static_cast<int>(p->px / CHUNK_SIZE), cy = static_cast<int>(p->py / CHUNK_SIZE);
    if (cx < 0 || cx >= WORLD_CHUNKS_W || cy < 0 || cy >= WORLD_CHUNKS_H) return false;
    for (const auto& o : map_grid[cx][cy])
        if (o.is_building && o.type == ITEM_ROOF) return true;
    return false;
}

// Лежит ли в кровати: ближе 35 к центру любой кровати
bool in_bed(const PlayerData* p) {
    if (p->flying) return false;
    const int cx = static_cast<int>(p->px / CHUNK_SIZE), cy = static_cast<int>(p->py / CHUNK_SIZE);
    for (int i = -1; i <= 1; i++)
        for (int j = -1; j <= 1; j++) {
            const int nx = cx + i, ny = cy + j;
            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
            for (const auto& o : map_grid[nx][ny]) {
                if (!o.is_building || o.type != ITEM_BED) continue;
                const double dx = p->px - o.x, dy = p->py - o.y;
                if (dx * dx + dy * dy < BED_REACH * BED_REACH) return true;
            }
        }
    return false;
}

// Транспорт, на котором в воде кислород не тратится даже на fly = 0:
// дракон, лавовый дракон, ястреб, королевский краб, лодка. Пить при этом можно, как обычно
inline bool vehicle_keeps_oxygen(uint16_t v) {
    return v == INV::BABY_DRAGON || v == INV::BABY_LAVA || v == INV::HAWK
        || v == INV::VULTURE || v == INV::PARROT
        || v == INV::CRAB_BOSS || v == INV::BOAT;
}

// false = игрок умер
bool update_gauges(PlayerData* player, uint64_t now) {
    // --- Пламя костра: раз в 2 с −40 жизни и +25 тепла. Вне пламени проверяем раз в 100 мс ---
    
    // --- Пламя костра: зашёл — 2 с стоишь без урона, потом −40 и +25 тепла раз в 2 с, пока стоишь.
    // Считается пламя любого костра: между двумя перекрытыми кострами отсчёт не сбрасывается ---
    if (now >= player->next_flame_check) {
        player->next_flame_check = now + 100;
        player->in_flame = fire_near(player).flame;
    }
    if (player->in_flame) {
        if (player->next_burn_time == 0) player->next_burn_time = now + FLAME_EVERY;   // 2 с до первого ожога
        if (now >= player->next_burn_time) {
            player->next_burn_time += FLAME_EVERY;
            player->health -= FIRE_FLAME_DAMAGE;
            player->death_cause = DIE_FIRE;
            player->state_pulse |= STATE_HURT;
            add_warmth(player, FLAME_WARM);
            send_gauges(player);
            if (player->health <= 0.0f) return false;
        }
    } else {
        player->next_burn_time = 0;   // вышел из пламени — отсчёт заново
    }

    // --- Колючка рядом: ближе 100 к чужой выросшей колючке с плодом — через 1 с −30, дальше раз в секунду ---
    if (now >= player->next_thorn_check) {
        player->next_thorn_check = now + 100;
        player->in_thorns = thornbush_near(player);
    }
    if (player->in_thorns) {
        if (player->next_thorn_hit == 0) player->next_thorn_hit = now + THORNBUSH_EVERY;
        if (now >= player->next_thorn_hit) {
            player->next_thorn_hit += THORNBUSH_EVERY;
            player->health -= THORNBUSH_DAMAGE;
            player->death_cause = DIE_THORNBUSH;
            player->state_pulse |= STATE_HURT;
            send_gauges(player);
            if (player->health <= 0.0f) return false;
        }
    } else {
        player->next_thorn_hit = 0;
    }

    // --- Шип при касании: свой таймер игрока раз в SPIKE_TOUCH_EVERY (фаза случайная); сработал — бьёт чужой шип ближе 100 ---
    if (player->next_spike_touch == 0)
        player->next_spike_touch = now + 1 + std::uniform_int_distribution<uint64_t>(0, SPIKE_TOUCH_EVERY - 1)(mob_rng());
    if (now >= player->next_spike_touch) {
        player->next_spike_touch += SPIKE_TOUCH_EVERY;
        if (player->next_spike_touch <= now) player->next_spike_touch = now + SPIKE_TOUCH_EVERY;
        uint32_t owner = 0;
        const int dmg = spike_touch_near(player, owner);
        if (dmg > 0) {
            player->health -= static_cast<float>(dmg);
            player->death_cause = DIE_SPIKE;   // и дверь с шипами (владелец)
            player->state_pulse |= STATE_HURT;
            send_gauges(player);
            if (player->health <= 0.0f) {
                player->killer_pid = owner;
                player->killer_at = now;
                return false;
            }
        }
    }

    // --- Вампир (vampire) ---
    if (is_vampire(player)) {
        // Чеснок рядом: свой секундный таймер вампира крутится всегда (фаза случайная), как у шипа; сработал, а рядом чеснок
        // с плодом — −20. Стоять рядом какое-то время не нужно (владелец)
        if (player->next_garlic_touch == 0)
            player->next_garlic_touch = now + 1 + std::uniform_int_distribution<uint64_t>(0, GARLIC_EVERY - 1)(mob_rng());
        if (now >= player->next_garlic_touch) {
            player->next_garlic_touch += GARLIC_EVERY;
            if (player->next_garlic_touch <= now) player->next_garlic_touch = now + GARLIC_EVERY;
            if (garlic_near(player)) {
                player->health -= DAMAGE_GARLIC;
                player->death_cause = DIE_GARLIC;
                player->state_pulse |= STATE_HURT;
                send_gauges(player);
                if (player->health <= 0.0f) return false;
            }
        }
        // Солнце (владелец, замер): днём не под крышей — удар на каждом тике полосок. Один удар на интервал тика: заряд
        // тратится ударом и снова есть на следующем тике. Вылез днём из-под крыши (телом, не морковкой) с зарядом — удар
        // сразу (вышел за 0.5 с и за 4 с до тика — по два удара). Рассвет сам по себе не бьёт — первый удар на тике
        const bool covered = under_roof(player);
        if (!covered && player->sun_covered && player->sun_charge && !world_is_night(now)) {
            player->sun_charge = false;
            player->health -= DAMAGE_SUNLIGHT;
            player->death_cause = DIE_SUN;
            player->state_pulse |= STATE_HURT;
            send_gauges(player);
            player->sun_covered = covered;
            if (player->health <= 0.0f) return false;
        }
        player->sun_covered = covered;
    }

    // --- Озеро лавы: зашёл — 500 мс без урона, потом −40 и +25 тепла раз в 500 мс, пока стоишь.
    // На мосту — не в лаве; ушёл из лавы — отсчёт заново ---
    if (in_lava_pool(player) && !bridge_at(static_cast<float>(player->px), static_cast<float>(player->py))) {
        if (player->next_lava_hit == 0) player->next_lava_hit = now + LAVA_FIRST;
        if (now >= player->next_lava_hit) {
            player->next_lava_hit += LAVA_EVERY;
            player->health -= LAVA_DAMAGE;
            player->death_cause = DIE_LAVA;
            player->state_pulse |= STATE_HURT;
            add_warmth(player, FLAME_WARM);   // +25 тепла, как в пламени
            send_gauges(player);
            if (player->health <= 0.0f) return false;
        }
    } else {
        player->next_lava_hit = 0;
    }

    // --- Бури: бьют снаружи (не под крышей), каждая со своим шагом ---
    const bool outside = !under_roof(player);

    // Песчаная буря: у каждого игрока свой цикл, он тикает всегда — и вне бури, и вне пустыни.
    // Сработал цикл, а игрок в пустыне не под крышей во время бури — удар. Сколько он там пробыл, неважно.
    // Без защиты 16 раз в 2 с, тюрбан 1 — 7 раз в 4 с, тюрбан 2 и шапка пилота — 2 раз в 8 с
    if (now >= player->next_sand_hit) {
        float dmg = DAMAGE_SAND; uint64_t every = SAND_EVERY;
        if (player->helmet == INV::TURBAN1) { dmg = DAMAGE_SAND_TURBAN1; every = SAND_TURBAN1_EVERY; }
        else if (player->helmet == INV::TURBAN2 || player->helmet == INV::PILOT_HELMET) { dmg = DAMAGE_SAND_TURBAN2; every = SAND_TURBAN2_EVERY; }
        player->next_sand_hit = now + every;
        if (storm_hits(sand_storm, now) && outside && player->in_desert) {
            player->health -= dmg;
            player->death_cause = DIE_SANDSTORM;
            player->state_pulse |= STATE_HURT;
            send_gauges(player);
            if (player->health <= 0.0f) return false;
        }
    }

    // Метель: в зиме, не в пещере дракона. 26 минус защита шапки, раз в 4 с. Пока бьёт — не лечит
    const bool bliz = storm_hits(blizzard, now) && outside && player->in_winter && !in_dragon_cave(player);
    if (bliz != player->in_blizzard) {
        player->in_blizzard = bliz;
        const uint8_t pkt[2] = {70, static_cast<uint8_t>(bliz ? 1 : 0)};
        send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), 2));
    }
    if (bliz) {
        if (player->next_blizzard_hit == 0) player->next_blizzard_hit = now + BLIZZARD_FIRST;   // 5 с без укрытия до первого удара
        if (now >= player->next_blizzard_hit) {
            player->next_blizzard_hit = now + BLIZZARD_EVERY;
            const float dmg = std::max(0.0f, DAMAGE_BLIZZARD - hat_blizzard_protection(player->helmet));
            if (dmg > 0.0f) {
                player->health -= dmg;
                player->death_cause = DIE_BLIZZARD;
                player->state_pulse |= STATE_HURT;
                send_gauges(player);
                if (player->health <= 0.0f) return false;
            }
        }
    } else {
        player->next_blizzard_hit = 0;
    }

    // --- Тик полосок: раз в 5 с ---
    if (now < player->next_gauges_time) return true;
    // += а не now +: диспетчер ловит тик с опозданием до 5 мс, через now + оно копилось бы
    // (100 тиков — уже полсекунды сдвига от момента захода)
    player->next_gauges_time += DELAY_GAUGES;
    if (player->next_gauges_time <= now) player->next_gauges_time = now + DELAY_GAUGES;   // сервер подвис — не догонять пачкой
    player->gauge_ticks++;
    const bool heal_tick = (player->gauge_ticks % 2) == 0;   // лечит только каждый 2-й тик

    const bool night = world_is_night(now) != 0;
    const FireNear fire = fire_near(player);
    const bool bed = in_bed(player);

    // 1. Запомнить полоски до тика (с тем, что игрок успел съесть/выпить между тиками)
    const bool was_food   = player->food   <= 0.0f;
    const bool was_water  = player->water  <= 0.0f;
    const bool was_cold   = player->cold   <= 0.0f;
    const bool was_oxygen = player->oxygen <= 0.0f;
    const bool was_heat   = player->warm   <= 0.0f;

    // 2. Полоски
    // Голод: в кровати −1, иначе −3 (вампир −2 — замер владельца; в кровати −1, как человек — замер)
    const bool vamp = is_vampire(player);
    player->food = std::max(0.0f, player->food - (bed ? BED_FOOD : (vamp ? VAMPIRE_REDUCE_FOOD : REDUCE_FOOD)));

    // Жажда: стоит на воде (и на мосту тоже) — пьёт +20 вместо потери; в кровати −1, в пустыне −5, иначе −2 (вампир −1, в
    // пустыне −3; в кровати −1, как человек — замер владельца). Forest — вода не тратится (владелец, 2026-11-22)
    if (player->over_water && !player->flying) player->water += DRINK_WATER;
    else if (!forest_mode()) {
        const float usual = vamp ? VAMPIRE_REDUCE_WATER : REDUCE_WATER;
        const float desert = vamp ? VAMPIRE_REDUCE_MORE_WATER : REDUCE_MORE_WATER;
        player->water -= bed ? BED_WATER : (player->in_desert ? desert : usual);
    }
    player->water = std::clamp(player->water, 0.0f, 100.0f);

    // Холод и жар: биом (у огня его холод не действует) + шапка + крыша (+1 днём / +8 ночью) + кровать (+1 / +8) + огонь.
    // Крыша и кровать прибавляются, складываются друг с другом (замер, лес без шапки: днём −2 / −1 / 0,
    // ночью −18 / −10 / −2 — открыто / под крышей / под крышей в кровати). Летящий не под крышей и не в кровати
    float biome = biome_warmth(player, night);
    if (fire.heat && biome < 0.0f) biome = 0.0f;
    float warmth = biome + hat_warmth(player, night);
    if (under_roof(player)) warmth += night ? ROOF_WARM_NIGHT : ROOF_WARM_DAY;
    if (bed)                warmth += night ? BED_WARM_NIGHT : BED_WARM_DAY;
    if (fire.heat) warmth += (player->cold < 100.0f) ? FIRE_WARM : FIRE_WARM_FULL;
    add_warmth(player, warmth);

    // Кислород: под водой −25 (маска −11, костюм −6), на суше +30.
    // На драконах, ястребе, крабе и лодке в воде не тратится (как на суше)
    if (player->in_water && !player->flying && !vehicle_keeps_oxygen(player->vehicle))
        player->oxygen -= std::max(0.0f, REDUCE_OXYGEN - hat_oxygen_save(player->helmet));
    else
        player->oxygen += HEAL_OXYGEN;
    player->oxygen = std::clamp(player->oxygen, 0.0f, 100.0f);

    // Урон: полоска была на 0 до тика И осталась на 0 после. Дошла до 0 сейчас — урон в следующем тике;
    // вышел из воды и кислород поднялся — урона нет
    // У каждой полоски своя анимация: холод — COLD (синий), голод — HUNGER, остальное — HURT
    // Причина смерти — последняя по порядку из пустых полосок (TODO: сверить с оригиналом, если на нуле несколько)
    float damage = 0.0f;
    uint8_t gauge_cause = DIE_UNKNOWN;
    if (was_food   && player->food   <= 0.0f) { damage += DAMAGE_FOOD;   player->state_pulse |= STATE_HUNGER; gauge_cause = DIE_STARVE; }
    if (was_water  && player->water  <= 0.0f) { damage += DAMAGE_WATER;  player->state_pulse |= STATE_COLD; gauge_cause = DIE_WATER; }
    if (was_cold   && player->cold   <= 0.0f) {
        damage += player->in_winter ? DAMAGE_COLD_WINTER : DAMAGE_COLD;
        player->state_pulse |= STATE_COLD;
        gauge_cause = DIE_COLD;
    }
    if (was_oxygen && player->oxygen <= 0.0f) { damage += DAMAGE_OXYGEN; player->state_pulse |= STATE_COLD; gauge_cause = DIE_OXYGEN; }
    // Жар бьёт только в лаве и в пустыне днём
    // Жар: было 200 тепла в начале тика. В лаве бьёт всегда; в пустыне — только днём и если тепло не упало.
    // Пустыня ночью — не бьёт
    if (OVERHEATING && was_heat &&
        (player->in_lava || (player->in_desert && !night && player->warm <= 0.0f))) {
        damage += DAMAGE_HEAT;
        player->state_pulse |= STATE_HURT;
        gauge_cause = DIE_WARM;
    }
    // Вампир на тике: солнце (днём не под крышей, и в пещере; заряд снова есть на каждом тике — см. выше) и чеснок в инвентаре
    // (плод, не семечко: −20, и в полёте; сразу при подборе не бьёт — только на тике; владелец). Лечению не мешают (владелец:
    // солнце бьёт каждые 5 с, а лечит каждые 10, как обычно), поэтому — не в damage, а отдельно, после лечения
    // (владелец, 2026-11-22: сначала лечение, даже если в оригинале иначе — чтобы не умирать из-за порядка; на тике лечения при
    // полной жизни солнце снимает 35, а не 30)
    float vampire_damage = 0.0f;
    uint8_t vampire_cause = DIE_UNKNOWN;
    if (vamp) {
        player->sun_charge = true;
        if (!night && !under_roof(player)) {
            player->sun_charge = false;
            vampire_damage += DAMAGE_SUNLIGHT;
            vampire_cause = DIE_SUN;
        }
        if (player->inventory[INV::GARLIC] > 0) {
            vampire_damage += DAMAGE_GARLIC;
            vampire_cause = DIE_GARLIC_POCKET;
        }
    }
    // 3. Урон или лечение. Лечение — по полоскам ПОСЛЕ изменения: попил и стало 35+ — лечит сразу.
    // Владелец (2026-11-20): еда, вода, холод ниже 35 % или жар выше 165 % (шкала 0..200: warm < 35) — не лечит; в метели
    // тоже (in_blizzard). Значок «лечение остановлено» у клиента — по тем же 35 % (draw.js). Кислород — так же
    // (вики «Player Status Bars», debug/starve_wiki_gauges.html: food, cold, water, oxygen ≥ 35 %, temperature < 165 %;
    // бинт не тратится, если какая-то полоска «under 70 units» — то же самое)
    constexpr float HEAL_MIN_GAUGE = 35.0f;
    const bool gauges_fine = player->food >= HEAL_MIN_GAUGE && player->water >= HEAL_MIN_GAUGE
                          && player->cold >= HEAL_MIN_GAUGE && player->oxygen >= HEAL_MIN_GAUGE
                          && player->warm >= HEAL_MIN_GAUGE;
    if (damage > 0.0f) {
        player->health -= damage;
        player->death_cause = gauge_cause;
    } else if (heal_tick && gauges_fine && !player->in_blizzard) {
        const bool green = (player->helmet == INV::CROWN_GREEN);
        // вампир — 25 ночью, 5 днём вместо 12 (замер владельца)
        const float base_heal = vamp ? (night ? VAMPIRE_HEAL_NIGHT : VAMPIRE_HEAL_DAY) : GAUGE_HEAL;
        float heal = green ? GREEN_CROWN_HEAL : base_heal;   // зелёная корона лечит вместо бинтов
        if (bed) heal += BED_HEAL;
        // Бинт тратится только на настоящее лечение (владелец, 2026-12-04: «бинты сами по себе используются при 100 % хп»):
        // жизнь полная — лечить нечего, ни бинта, ни зелёной вспышки. Не лечит (голод, вода < 35 %, метель) — тоже ждёт
        const bool hurt = player->health < MAX_HEALTH;
        if (hurt && !green && player->bandage > 0) { heal += BANDAGE_HEAL; player->bandage--; }
        if (hurt) player->state_pulse |= STATE_HEAL;   // зелёная вспышка, только если реально лечит
        player->health = std::min(player->health + heal, MAX_HEALTH);
    }
    if (vampire_damage > 0.0f) {   // солнце и чеснок в инвентаре — после лечения (см. выше)
        player->health -= vampire_damage;
        player->death_cause = vampire_cause;
        player->state_pulse |= STATE_HURT;
    }

    send_gauges(player);
    return player->health > 0.0f;
}

// ===== Еда (конфиг оригинала: food_*, drink_*, life_*, warm_*, *_heal_effect) =====
constexpr float DAMAGE_RAW_FOOD = 10.0f;   // сырое мясо и рыба
constexpr int   BANDAGE_TICKS = 5, ALOE_TICKS = 1;

struct FoodStats { float food = 0, drink = 0, life = 0, warm = 0; int bandage = 0; };

constexpr bool get_food_stats(int item, FoodStats& f) {
    switch (item) {
        case INV::PLANT:           f = {10, 0, 0, 0, 0}; return true;
        case INV::MEAT:            f = {15, 0, -DAMAGE_RAW_FOOD, 0, 0}; return true;
        case INV::COOKED_MEAT:     f = {35, 0, 0, 0, 0}; return true;
        case INV::FOODFISH:        f = {18, 0, -DAMAGE_RAW_FOOD, 0, 0}; return true;
        case INV::FOODFISH_COOKED: f = {35, 0, 0, 0, 0}; return true;
        case INV::COOKIE:          f = {50, 0, 0, 0, 0}; return true;
        case INV::BREAD:           f = {15, 0, 0, 0, 0}; return true;
        case INV::SANDWICH:        f = {100, 0, 0, 0, 0}; return true;
        case INV::CAKE:            f = {100, 0, 0, 0, 0}; return true;
        case INV::PUMPKIN:         f = {30, 0, 0, 0, 0}; return true;
        case INV::GARLIC:          f = {14, 0, 0, 0, 0}; return true;
        case INV::CARROT:          f = {20, 0, 0, 0, 0}; return true;
        case INV::TOMATO:          f = {16, 0, 0, 0, 0}; return true;
        case INV::WATERMELON:      f = {15, 8, 0, 0, 0}; return true;
        case INV::CACTUS:          f = {20, 10, 0, 0, 0}; return true;
        case INV::CRAB_STICK:      f = {20, 0, 0, 0, 0}; return true;
        case INV::CRAB_LOOT:       f = {10, 0, 0, 0, 0}; return true;   // клешня
        case INV::CANDY:           f = {20, 0, 0, 0, 0}; return true;
        case INV::SUGAR_CAN:       f = {100, 0, 0, 0, 0}; return true;
        case INV::BOTTLE_FULL:     f = {0, 50, 0, 0, 0}; return true;
        case INV::ICE:             f = {0, 0, 0, -10, 0}; return true;
        case INV::BANDAGE:         f = {0, 0, 0, 0, BANDAGE_TICKS}; return true;
        case INV::ALOE_VERA:       f = {0, 0, 0, 0, ALOE_TICKS}; return true;
        default:                   return false;
    }
}

inline bool is_food_item(int item) { FoodStats f; return get_food_stats(item, f); }

// Съесть / выпить / наложить бинт: всё сразу, без ожидания тика полосок
void eat_item(PlayerData* player, int item) {
    FoodStats f;
    if (!get_food_stats(item, f) || player->inventory[item] == 0) return;
    if (item == INV::BANDAGE && seafarm_mode()) f.bandage = BANDAGE_TICKS_SEAFARM;   // sea farm: бинт — 100 активаций
    if (f.bandage > 0 && player->bandage >= bandage_max()) return;   // бинтов полно — бинт и алоэ ждут
    // Вампир: сырое мясо и рыба — без урона (замер владельца; редактор: «not the zombies and the vampires»); съел чеснок —
    // умирает сразу (DIE[20] «You ate garlic as a vampire»; с сердцем дракона — призрак, как от любой смерти)
    if (is_vampire(player)) {
        if (f.life < 0.0f) f.life = 0.0f;
        if (item == INV::GARLIC) {
            player->inventory[item] -= 1;
            unequip_if_gone(player, item);
            send_decrease_item(player, item, 1);
            player->pending_death = true;
            player->pending_death_cause = DIE_ATE_GARLIC;
            return;
        }
    }

    player->food  = std::clamp(player->food  + f.food,  0.0f, 100.0f);
    player->water = std::clamp(player->water + f.drink, 0.0f, 100.0f);
    player->health = std::min(player->health + f.life, MAX_HEALTH);   // минус может убить: смерть ловит тик
    if (f.life < 0.0f) player->death_cause = DIE_RAW_FOOD;
    if (f.life < 0.0f) player->state_pulse |= STATE_HURT;   // сырое мясо / рыба
    if (f.warm != 0.0f) add_warmth(player, f.warm);                     // лёд: сначала снимает жар, потом холод
    if (f.bandage > 0) player->bandage = std::min(bandage_max(), player->bandage + f.bandage);

    // Одна штука ушла: decrease_item [11, еда, 1] — лог оригинала (handler_logger): на еду decrease_item(201, 1), его
    // case в debug/original_partlydeobf_client.js — [11]. Не [53]: тот ставит клиенту задержку стройки (build.wait)
    player->inventory[item] -= 1;
    unequip_if_gone(player, item);
    const uint8_t pkt[3] = {11, static_cast<uint8_t>(item), 1};
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), sizeof(pkt)));

    if (item == INV::BOTTLE_FULL) give_item(player, INV::BOTTLE_EMPTY, 1);   // бутылка возвращается пустой

    send_gauges(player);
}

// ===== Автоматика на сервере (владелец, 2026-11-20; новый клиент: Settings → Automation) =====
// Работает и с закрытой вкладкой. Клиент шлёт [40, флаги]: AUTO_FEED — главный выключатель серверного кормления, без него
// AUTO_EAT / AUTO_DRINK / AUTO_ICE не работают; AUTO_CRAFT / AUTO_RECYCLE — повторять крафт / разбор того же, пока можно.
// Кормление раз в AUTOFEED_EVERY: сытость ≤ 40 % — съесть одно по списку (как старая клиентская автоеда: сначала ягоды,
// потом выше), иначе вода ≤ 40 % — что даёт воду: бутылка, арбуз, кактус (AUTOFEED_DRINKS); жар 100 % (warm = 0: шкала жара перевёрнута, 100 — жара нет) — одна
// льдинка (на следующем тике полосок был бы урон), но только где жар бьёт — в лаве и в пустыне днём (владелец,
// 2026-11-21: в остальных биомах и в пустыне ночью от жара не умереть — лёд не тратить; условие как в update_gauges).
// 40 % — владелец: полоска не успевает замигать (клиент мигает < 35 %).
// Ест, пьёт и ест лёд и ВО ВРЕМЯ крафта и разбора (владелец, 2026-11-21: так в оригинале — серверная автоеда крафт
// не смотрит; руками [5] во время крафта по-прежнему нельзя)
constexpr uint8_t AUTO_FEED = 1, AUTO_EAT = 2, AUTO_DRINK = 4, AUTO_ICE = 8, AUTO_CRAFT = 16, AUTO_RECYCLE = 32;
constexpr uint64_t AUTO_CRAFT_RETRY_MS = 250;   // авто-крафт не смог начать — снова через столько (TODO: сверить с оригиналом)
constexpr uint64_t AUTOFEED_EVERY = 2000;   // старая клиентская автоеда: раз в 2 с
constexpr float AUTOFEED_BELOW = 40.0f;
const int AUTOFEED_FOODS[] = {   // порядок старой клиентской автоеды (user.auto_feed)
    INV::PLANT, INV::GARLIC, INV::CRAB_STICK, INV::PUMPKIN, INV::TOMATO, INV::CARROT, INV::WATERMELON, INV::BREAD,
    INV::COOKED_MEAT, INV::FOODFISH_COOKED, INV::COOKIE, INV::SANDWICH, INV::CAKE, INV::CRAB_LOOT,
};
// Автопитьё: всё, что даёт воду (get_food_stats: drink > 0), — бутылка 50, арбуз 8, кактус 10; порядок — владелец
const int AUTOFEED_DRINKS[] = { INV::BOTTLE_FULL, INV::WATERMELON, INV::CACTUS };

void update_autofeed(PlayerData* p, uint64_t now) {
    if (!(p->auto_flags & AUTO_FEED) || p->ghost || now < p->next_autofeed) return;   // крафт не мешает (оригинал)
    p->next_autofeed = now + AUTOFEED_EVERY;
    if ((p->auto_flags & AUTO_EAT) && p->food <= AUTOFEED_BELOW) {
        for (int item : AUTOFEED_FOODS) {
            if (item == INV::GARLIC && is_vampire(p)) continue;   // вампира чеснок убьёт (TODO: сверить, как у оригинала)
            if (p->inventory[item] > 0) { eat_item(p, item); break; }
        }
    } else if ((p->auto_flags & AUTO_DRINK) && p->water <= AUTOFEED_BELOW) {
        // Всё, что даёт воду (get_food_stats: drink > 0), по порядку: бутылка, арбуз, кактус (владелец, 2026-12-04: «любую
        // еду, которая даёт воду, сначала бутыли, потом арбузы, есть ещё кактус»). У оригинала автоматика серверная — его
        // список не виден
        for (int item : AUTOFEED_DRINKS)
            if (p->inventory[item] > 0) { eat_item(p, item); break; }
    }
    const bool heat_hurts = p->in_lava || (p->in_desert && !world_is_night(now));
    if ((p->auto_flags & AUTO_ICE) && heat_hurts && p->warm <= 0.0f && p->inventory[INV::ICE] > 0) eat_item(p, INV::ICE);
}

// Счётчик построек игрока ([71, n], Uint16Array; у нового клиента «Buildings: n / 999»). Постройки и летящие снаряды —
// из одного пула id (1…999, free_unit_id): занят весь — не ставится и стрела не вылетает. На каждом общем тике, если
// изменился, — до пакета юнитов этого тика: у оригинала 7 Б (похоже, [71]) приходят прямо перед юнитом новой и сломанной
// постройки (debug/door_1795208385720.txt — 6 из 6, door_1795215626069.txt — 5 из 5). Было — раз в 500 мс. Пропала не на
// тике (догорел костёр, сломал моб, снаряд) — счётчик на ближайшем тике
void update_unit_counts(bool move_tick) {
    if (!move_tick) return;
    uint16_t counts[PLAYER_SLOTS];
    count_units(counts);
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* p = &players[i];
        if (!p->alive || !p->ws || counts[i] == p->units_sent) continue;
        send_unit_count(p, counts[i]);
    }
}

// ===== Маркет (раздел Market редактора). Порядок = id сделки в клиенте (game.market.items) =====
// amount штук item за price штук price_item; modes — как у рецептов (0 — во всех режимах, иначе биты 1 << game_mode)
struct MarketTrade { int item, amount, price_item, price; uint32_t modes = 0; };
constexpr MarketTrade MARKET[] = {
    {INV::WOOD,            3, INV::PLANT,     1},
    {INV::STONE,           4, INV::PUMPKIN,   1},
    {INV::GOLD,            6, INV::BREAD,     1},
    {INV::DIAMOND,         1, INV::CARROT,    4},
    {INV::AMETHYST,        1, INV::TOMATO,    8},
    {INV::REIDITE,         1, INV::THORNBUSH, 16},
    {INV::PUMPKIN_SEED,    1, INV::BREAD,     10},
    {INV::CARROT_SEED,     1, INV::PUMPKIN,   16},
    {INV::TOMATO_SEED,     1, INV::CARROT,    20},
    {INV::THORNBUSH_SEED,  1, INV::TOMATO,    30},
    {INV::GARLIC_SEED,     1, INV::THORNBUSH, 40},
    {INV::WATERMELON_SEED, 1, INV::GARLIC,    60},
    // Sea farm (handshake оригинала [45]; владелец, 2026-11-25): лёд за 10 дерева. Там же уголь за 2 хлеба — угля у нас нет
    {INV::ICE,             1, INV::WOOD,      10, MODE_BIT_SEAFARM},
};

// [32, val, id]: val — сколько платить предметов цены (клиент так считает в game.market.change).
// Сделка повторяется val / price раз. За одну покупку товар <= 255 и плата <= 255, иначе отказ целиком
// (не урезание). Стопка в инвентаре не ограничена.
// Замер: не хватает платы (даже при полном инвентаре) — тишина, частичной продажи нет; платы хватает,
// а новому предмету нет места — только [10]. Иначе в одном тике одно снятие всей платы и один [3] на весь товар.
// Последняя штука цены освобождает слот под покупку.
void buy_market(PlayerData* player, int val, int id) {
    if (player->crafting) return;   // во время крафта и разбора торговать нельзя (владелец; призраку — тоже, пакет отброшен)
    if (id < 0 || id >= static_cast<int>(std::size(MARKET))) return;
    const MarketTrade& t = MARKET[id];
    if (t.modes != 0 && (t.modes & (1u << game_mode)) == 0) return;   // сделка другого режима
    const int times = val / t.price;
    if (times <= 0) return;
    const int cost = times * t.price, got = times * t.amount;
    if (got > 255) return;    // замер: 85 ягод → 255 дерева, 86 → тишина
    if (cost > 255) return;   // замер: 63 алмаза (252 моркови) → прошло, 64 (256) → тишина

    if (player->inventory[t.price_item] < cost) return;

    // Влезет ли покупка, когда цена уже уйдёт. Замер: инвентарь забит, ровно 4 моркови → алмаз встаёт на их слот
    const bool frees_slot = player->inventory[t.price_item] == cost;
    if (player->inventory[t.item] == 0
        && inventory_slots_used(player) - (frees_slot ? 1 : 0) >= inventory_slots_max(player)) {
        send_inv_full(player);
        return;
    }

    // Платим: decrease_item2 [50, id, n >> 8, n & 0xFF] (замер: оригинал на маркете зовёт decrease_item2)
    player->inventory[t.price_item] -= static_cast<uint32_t>(cost);
    unequip_if_gone(player, t.price_item);
    const uint8_t pkt[4] = {50, static_cast<uint8_t>(t.price_item),
                            static_cast<uint8_t>(cost >> 8), static_cast<uint8_t>(cost & 0xFF)};
    send_to(player, std::string_view(reinterpret_cast<const char*>(pkt), sizeof(pkt)));

    give_item(player, t.item, got);
    quest_fail_alone(player);   // купил на маркете — провал квестов «одному» (вики, владелец)
}

// ===== Heartbeat в API: список серверов (владелец, 2026-11-26) =====
// Раз в 5 с отдельный поток шлёт API онлайн этого процесса: POST <api>/node/heartbeat
// {"region":"frankfurt","mode":"normal","online":N,"max":99,"version":52}, заголовок Authorization: Bearer $NODE_SECRET, до
// релиза ещё Cookie: s2pass=$S2PASS (правило WAF Cloudflare: Атланта ходит на https://api.starve2.io через него). Нет heartbeat
// 15 с — API убирает сервер из /list. Франкфурт — --api http://127.0.0.1:3002 (та же машина, без Cloudflare), Атланта —
// --api https://api.starve2.io. Нет --region / --api / NODE_SECRET — heartbeat выключен (сервер работает и без него).
// Главный поток только кладёт онлайн в атомик раз в секунду (heartbeat_publish), сеть — целиком в потоке heartbeat_loop.
struct HeartbeatConfig {
    std::string url;      // <api>/node/heartbeat
    std::string region;   // имя ноды: frankfurt, atlanta (как в GAME_REGIONS у API)
    std::string mode;     // normal, vampire, forest, seafarm
    std::string secret;   // NODE_SECRET
    std::string s2pass;   // S2PASS — кука для WAF до релиза; пусто — без неё
};
std::atomic<int> heartbeat_online{0};
uint64_t heartbeat_published_at = 0;

void heartbeat_publish(uint64_t now) {
    if (now - heartbeat_published_at < 1000) return;
    heartbeat_published_at = now;
    heartbeat_online.store(count_online_players(), std::memory_order_relaxed);
}

// Только латиница, цифры, точка, дефис, подчёркивание — в JSON и в заголовки без экранирования
bool heartbeat_token_ok(const std::string& s, size_t max_len) {
    if (s.empty() || s.size() > max_len) return false;
    for (char c : s) if (!std::isalnum((unsigned char)c) && c != '-' && c != '_' && c != '.') return false;
    return true;
}

size_t heartbeat_discard(char*, size_t size, size_t nmemb, void*) { return size * nmemb; }

void heartbeat_loop(HeartbeatConfig cfg) {
    CURL* curl = curl_easy_init();
    if (!curl) { std::cerr << LOG_WARN << "heartbeat: curl_easy_init failed — heartbeat off" << std::endl; return; }
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, ("Authorization: Bearer " + cfg.secret).c_str());
    const std::string cookie = "s2pass=" + cfg.s2pass;
    curl_easy_setopt(curl, CURLOPT_URL, cfg.url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    if (!cfg.s2pass.empty()) curl_easy_setopt(curl, CURLOPT_COOKIE, cookie.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "starve2-node/1");   // без User-Agent Cloudflare (Browser Integrity Check) режет
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);                  // в потоке — без сигналов (таймауты DNS)
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 3000L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 4000L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, heartbeat_discard);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);

    int last_status = -1;   // в лог — только смена: заработало, перестало, другой код ответа
    for (;;) {
        const std::string body = "{\"region\":\"" + cfg.region + "\",\"mode\":\"" + cfg.mode + "\",\"online\":" +
            std::to_string(heartbeat_online.load(std::memory_order_relaxed)) + ",\"max\":" + std::to_string(PLAYER_SLOTS - 1) +
            ",\"version\":" + std::to_string(CLIENT_VERSION) + "}";
        curl_easy_setopt(curl, CURLOPT_COPYPOSTFIELDS, body.c_str());
        const CURLcode rc = curl_easy_perform(curl);
        long code = 0;
        if (rc == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
        const int status = rc == CURLE_OK ? (int)code : -2;
        if (status != last_status) {
            if (status == 200) std::cout << LOG_INFO << "heartbeat: API " << cfg.url << " — OK" << std::endl;
            else if (status == -2) std::cerr << LOG_WARN << "heartbeat: " << curl_easy_strerror(rc) << " (" << cfg.url << ")" << std::endl;
            else std::cerr << LOG_WARN << "heartbeat: API answered " << status
                           << (status == 401 ? " — NODE_SECRET differs from API" : status == 403 ? " — blocked (WAF: S2PASS?)" : "")
                           << std::endl;
            last_status = status;
        }
        std::this_thread::sleep_for(std::chrono::seconds(5));
    }
}

// ===== Итоги жизни в API (Roadmap, этап 2, п. 8) и остановка по SIGTERM (п. 9; владелец, 2026-11-27) =====
// Окончательная смерть авторизованного игрока (account из токена захода; гостям — нет) — итог жизни в очередь
// (submit_life_result: под мьютексом положить в deque, микросекунды). Сеть — целиком в своём потоке results_loop: пачками до
// RESULTS_BATCH в POST <api>/node/results, Authorization: Bearer NODE_SECRET и кука WAF (как heartbeat), таймауты 3 / 5 с.
// API лёг или медленный — очередь копится (не больше RESULTS_MAX: лишнее, самое старое, выбрасывается) и досылается с паузой
// 1 → 2 → … → 30 с. Повтор доставки не начисляет дважды: у жизни свой run (API: runs, PRIMARY KEY).
// SIGTERM / SIGINT (systemctl stop / restart): обработчик только ставит g_shutting_down; диспетчер (≤ 5 мс) зовёт
// shutdown_server: закрыть приём, итоги всех живых авторизованных (death 0 — жизнь прервана, не смерть) — в очередь,
// закрыть сокеты, ждать досылки не дольше RESULTS_STOP_MS (юнит: TimeoutStopSec=15) — и выход с кодом 0.
// Краш (SIGSEGV, OOM) так не спасти — чекпоинты обсудить отдельно, если понадобится (Roadmap)
struct LifeResult {
    std::string run;            // <регион>-<режим>-<запуск процесса, unix мс>-<номер>: у каждой жизни свой, на всех нодах разный
    uint32_t account = 0;
    int mode = 0;               // game_mode — номер WORLD.MODE_* клиента (normal 0, vampire 3, forest 4, sea farm 7)
    uint32_t score = 0, kills = 0, days = 0;
    bool death = true;          // false — сервер остановился: очки и хлеб — да, смерть в статистику — нет
};
constexpr size_t   RESULTS_MAX = 20000;      // ~120 Б каждый: если API лёг надолго, не больше ~2.5 МБ
constexpr size_t   RESULTS_BATCH = 40;       // в один POST: ~5 КБ (тело у API — до 8 КБ)
constexpr uint64_t RESULTS_STOP_MS = 8000;   // при остановке ждать досылки не дольше (юнит: TimeoutStopSec=15)
std::mutex results_mutex;
std::condition_variable results_cv;
std::deque<LifeResult> results_queue;
bool results_stopping = false;               // остановка: дослать, что есть, и закончить
bool results_done = false;                   // поток закончил (при остановке его ждёт главный)
uint64_t results_dropped = 0;                // выброшено из-за переполнения — поток пишет в лог
bool results_enabled = false;                // поток запущен (есть --api, --region, NODE_SECRET — как у heartbeat)
std::string results_run_prefix;
uint64_t results_seq = 0;
std::atomic<bool> g_shutting_down{false};    // SIGTERM / SIGINT
us_listen_socket_t* g_listen_socket = nullptr;

void on_stop_signal(int) { g_shutting_down.store(true); }   // в обработчике сигнала — только флаг

// Главный поток: итог жизни — в очередь. Гость, без API, уже отправлен — ничего
void submit_life_result(PlayerData* p, bool death, uint64_t now) {
    if (!results_enabled || p->account == 0 || p->result_sent) return;
    p->result_sent = true;
    LifeResult r;
    r.run = results_run_prefix + std::to_string(++results_seq);
    r.account = p->account;
    r.mode = game_mode;
    r.score = p->score;
    r.kills = p->kill;
    r.days = static_cast<uint32_t>((now - p->born_time) / DAY_LENGTH);
    r.death = death;
    {
        std::lock_guard<std::mutex> lock(results_mutex);
        if (results_queue.size() >= RESULTS_MAX) { results_queue.pop_front(); results_dropped++; }
        results_queue.push_back(std::move(r));
    }
    results_cv.notify_all();
}

// Поток: забрать пачку, отправить, не вышло — вернуть в начало очереди и подождать. При остановке — до пустой очереди
void results_loop(HeartbeatConfig cfg) {   // cfg.url — <api>/node/results
    CURL* curl = curl_easy_init();
    if (!curl) {
        std::cerr << LOG_WARN << "results: curl_easy_init failed — results are not sent" << std::endl;
        std::lock_guard<std::mutex> lock(results_mutex);
        results_done = true;
        results_cv.notify_all();
        return;
    }
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, ("Authorization: Bearer " + cfg.secret).c_str());
    const std::string cookie = "s2pass=" + cfg.s2pass;
    curl_easy_setopt(curl, CURLOPT_URL, cfg.url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    if (!cfg.s2pass.empty()) curl_easy_setopt(curl, CURLOPT_COOKIE, cookie.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "starve2-node/1");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 3000L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 5000L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, heartbeat_discard);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);

    uint64_t backoff_ms = 0;
    int last_status = -1;
    for (;;) {
        std::vector<LifeResult> batch;
        bool stopping = false;
        uint64_t dropped = 0;
        {
            std::unique_lock<std::mutex> lock(results_mutex);
            if (backoff_ms > 0 && !results_stopping)
                results_cv.wait_for(lock, std::chrono::milliseconds(backoff_ms), [] { return results_stopping; });
            results_cv.wait(lock, [] { return !results_queue.empty() || results_stopping; });
            stopping = results_stopping;
            if (results_queue.empty()) {   // остановка, всё дослано
                results_done = true;
                results_cv.notify_all();
                break;
            }
            while (!results_queue.empty() && batch.size() < RESULTS_BATCH) {
                batch.push_back(std::move(results_queue.front()));
                results_queue.pop_front();
            }
            dropped = results_dropped;
            results_dropped = 0;
        }
        if (dropped) std::cerr << LOG_WARN << "results: queue full — " << dropped << " oldest results dropped" << std::endl;

        json list = json::array();
        for (const LifeResult& r : batch)
            list.push_back({{"run", r.run}, {"account", r.account}, {"mode", r.mode}, {"score", r.score}, {"kills", r.kills},
                            {"days", r.days}, {"death", r.death ? 1 : 0}});
        const std::string body = json{{"results", list}}.dump();
        curl_easy_setopt(curl, CURLOPT_COPYPOSTFIELDS, body.c_str());
        const CURLcode rc = curl_easy_perform(curl);
        long code = 0;
        if (rc == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
        const int status = rc == CURLE_OK ? static_cast<int>(code) : -2;
        if (status != last_status) {
            if (status == 200) std::cout << LOG_INFO << "results: API " << cfg.url << " — OK" << std::endl;
            else if (status == -2) std::cerr << LOG_WARN << "results: " << curl_easy_strerror(rc) << " (" << cfg.url << ")" << std::endl;
            else std::cerr << LOG_WARN << "results: API answered " << status
                           << (status == 401 ? " — NODE_SECRET differs from API" : status == 403 ? " — blocked (WAF: S2PASS?)" : "")
                           << std::endl;
            last_status = status;
        }
        // 200 — принято (повторы API сам отбросит). 4xx, кроме 408 / 429, — API не примет и потом: пачку не держим
        const bool rejected = status >= 400 && status < 500 && status != 408 && status != 429;
        if (status == 200 || rejected) {
            if (rejected) std::cerr << LOG_WARN << "results: " << batch.size() << " results rejected by API (" << status << ")" << std::endl;
            backoff_ms = 0;
            continue;
        }
        // Сеть, 5xx, таймаут: пачку — обратно в начало, пауза растёт до 30 с (при остановке — 300 мс, пока ждёт главный)
        {
            std::lock_guard<std::mutex> lock(results_mutex);
            for (auto it = batch.rbegin(); it != batch.rend(); ++it) results_queue.push_front(std::move(*it));
            while (results_queue.size() > RESULTS_MAX) { results_queue.pop_front(); results_dropped++; }
        }
        backoff_ms = std::min<uint64_t>(backoff_ms ? backoff_ms * 2 : 1000, 30000);
        if (stopping) std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
}

// Главный поток, остановка: дослать очередь, ждать не дольше RESULTS_STOP_MS. Сколько не ушло
size_t results_drain() {
    std::unique_lock<std::mutex> lock(results_mutex);
    results_stopping = true;
    results_cv.notify_all();
    results_cv.wait_for(lock, std::chrono::milliseconds(RESULTS_STOP_MS), [] { return results_done; });
    return results_queue.size();
}

// SIGTERM / SIGINT (п. 9): не пускать новых, итоги живых авторизованных — в очередь, закрыть сокеты, дослать, выйти с кодом 0
void shutdown_server(uint64_t now) {
    std::cout << LOG_WARN << "Stopping (SIGTERM / SIGINT): saving results of alive players" << std::endl;
    if (g_listen_socket) { us_listen_socket_close(0, g_listen_socket); g_listen_socket = nullptr; }
    int saved = 0;
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        PlayerData* p = &players[i];
        if (!p->alive || p->account == 0 || p->result_sent) continue;
        submit_life_result(p, false, now);
        saved++;
    }
    std::vector<WebSocketType*> sockets(pending_sockets.begin(), pending_sockets.end());
    for (int i = 1; i < PLAYER_SLOTS; i++) if (players[i].ws) sockets.push_back(players[i].ws);
    for (WebSocketType* ws : sockets) ws->close();   // .close отвяжет игроков; итоги уже в очереди (result_sent)
    const size_t left = results_enabled ? results_drain() : 0;
    std::cout << LOG_WARN << "Stopped: " << saved << " alive players' results queued, " << left << " not delivered" << std::endl;
    std::cout.flush();
    std::cerr.flush();
    std::_Exit(0);   // потоки heartbeat и results — detached: без деструкторов, сразу
}

// Запустить heartbeat, если задано всё нужное; иначе — строка в лог, почему нет
void heartbeat_start(const std::string& api, const std::string& region, const std::string& mode) {
    const char* secret = std::getenv("NODE_SECRET");
    const char* s2pass = std::getenv("S2PASS");
    if (api.empty() && region.empty()) {
        std::cout << LOG_INFO << "heartbeat off (no --api / --region): server is not in the API list" << std::endl;
        return;
    }
    HeartbeatConfig cfg;
    cfg.region = region;
    cfg.mode = mode;
    cfg.secret = secret ? secret : "";
    cfg.s2pass = s2pass ? s2pass : "";
    cfg.url = api;
    while (!cfg.url.empty() && cfg.url.back() == '/') cfg.url.pop_back();
    cfg.url += "/node/heartbeat";
    const bool url_ok = api.rfind("http://", 0) == 0 || api.rfind("https://", 0) == 0;
    if (!url_ok || !heartbeat_token_ok(cfg.region, 32) || !heartbeat_token_ok(cfg.secret, 256) ||
        (!cfg.s2pass.empty() && !heartbeat_token_ok(cfg.s2pass, 256))) {
        std::cerr << LOG_WARN << "heartbeat off: need --api http(s)://…, --region <name> and NODE_SECRET in the environment "
                  << "(letters, digits, . - _; S2PASS the same)" << std::endl;
        return;
    }
    curl_global_init(CURL_GLOBAL_DEFAULT);   // до первого потока с curl
    std::thread(heartbeat_loop, cfg).detach();
    // Итоги жизни в API (results_loop) — тот же адрес, секрет и кука
    HeartbeatConfig results_cfg = cfg;
    results_cfg.url = api;
    while (!results_cfg.url.empty() && results_cfg.url.back() == '/') results_cfg.url.pop_back();
    results_cfg.url += "/node/results";
    const uint64_t started_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    results_run_prefix = cfg.region + "-" + cfg.mode + "-" + std::to_string(started_ms) + "-";
    results_enabled = true;
    std::thread(results_loop, results_cfg).detach();
    std::cout << LOG_INFO << "heartbeat: " << cfg.region << "/" << cfg.mode << " → " << cfg.url
              << (cfg.s2pass.empty() ? "" : " (with s2pass cookie)") << std::endl;
}

// Антибот и антифлуд, раз в 500 мс (из диспетчера): сокет без игрока дольше NET_HANDSHAKE_MS — закрыть по-хорошему;
// буфер исходящих больше NET_MAX_BUFFERED (клиент не читает, память растёт) — закрыть сразу. Раз в минуту — чистка таблиц
// (IP без сокетов, истёкшие токены) и отказы одной строкой в лог
void net_guard_tick(uint64_t now) {
    static uint64_t next = 0, next_minute = 0;
    if (now < next) return;
    next = now + 500;
    std::vector<std::pair<WebSocketType*, NetReject>> to_drop;
    for (auto it = pending_sockets.begin(); it != pending_sockets.end();) {
        WebSocketType* ws = *it;
        SocketData* sd = ws->getUserData();
        if (sd->player) { it = pending_sockets.erase(it); continue; }   // handshake прошёл
        if (!sd->closing) {
            if (ws->getBufferedAmount() > NET_MAX_BUFFERED) to_drop.push_back({ws, REJ_BUFFER});
            else if (now - sd->opened_at > NET_HANDSHAKE_MS) to_drop.push_back({ws, REJ_HANDSHAKE});
        }
        ++it;
    }
    for (int i = 1; i < PLAYER_SLOTS; i++) {
        WebSocketType* ws = players[i].ws;
        if (ws && !ws->getUserData()->closing && ws->getBufferedAmount() > NET_MAX_BUFFERED) to_drop.push_back({ws, REJ_BUFFER});
    }
    for (auto& [ws, why] : to_drop) net_drop(ws, why, why == REJ_BUFFER);   // .close сам уберёт из pending_sockets

    if (now < next_minute) return;
    next_minute = now + 60000;
    for (auto it = ip_guard.begin(); it != ip_guard.end();)
        it = (it->second.conns <= 0 && now - it->second.last > 60000) ? ip_guard.erase(it) : std::next(it);
    const uint64_t now_s = unix_now_s();
    for (auto it = join_nonces.begin(); it != join_nonces.end();)
        it = (it->second + JOIN_SKEW_S < now_s) ? join_nonces.erase(it) : std::next(it);
    uint64_t total = 0;
    for (uint64_t n : net_rejects) total += n;
    if (total) {
        std::cout << LOG_WARN << "net, last minute: refused — too many sockets " << net_rejects[REJ_CONNS]
                  << ", too fast " << net_rejects[REJ_RATE] << ", bad join token " << net_rejects[REJ_JOIN]
                  << "; closed — flood " << net_rejects[REJ_FLOOD] << ", no handshake " << net_rejects[REJ_HANDSHAKE]
                  << ", not reading " << net_rejects[REJ_BUFFER] << std::endl;
        net_rejects.fill(0);
    }
}

int main(int argc, char* argv[]) {
    // init_map_stub();
    std::string map_file;   // не задана — карта режима: normal и vampire maps/default.json, forest maps/forest.json
    int port = 8081;
    std::string api_url, region;   // heartbeat в API (heartbeat_start): --api http://127.0.0.1:3002 --region frankfurt
    bool no_join_token = false;    // --no-join-token: заходить без токена (тестовый процесс через localStorage.dev_ws)

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--map" && i + 1 < argc) map_file = argv[++i];
        if (arg == "--port" && i + 1 < argc) port = std::stoi(argv[++i]);
        if (arg == "--api" && i + 1 < argc) api_url = argv[++i];
        if (arg == "--region" && i + 1 < argc) region = argv[++i];
        // if (arg == "--gauges") gauges_enabled = true;
        if (arg == "--no-gauges") gauges_enabled = false;
        if (arg == "--debug-commands") DEBUG_COMMANDS = true;   // только тестовый процесс, не боевые службы
        if (arg == "--no-join-token") no_join_token = true;      // то же: боевые службы его не передают
        if (arg == "--mode" && i + 1 < argc) {
            const std::string m = argv[++i];
            if (m == "normal") game_mode = GAME_MODE_NORMAL;
            else if (m == "forest") game_mode = GAME_MODE_FOREST;
            else if (m == "vampire" || m == "vampires") game_mode = GAME_MODE_VAMPIRE;
            else if (m == "seafarm" || m == "sea_farm") game_mode = GAME_MODE_SEAFARM;
            else { std::cerr << LOG_WARN << "Unknown mode " << m << " (normal, forest, vampire, seafarm)" << std::endl; return 1; }
        }
    }
    // Vampire — та же карта, что normal (владелец, 2026-11-22); sea farm — maps/seafarm.json (из handshake оригинала)
    if (map_file.empty())
        map_file = forest_mode() ? "maps/forest.json" : seafarm_mode() ? "maps/seafarm.json" : "maps/default.json";
    std::cout << LOG_INFO << "Mode "
              << (forest_mode() ? "forest" : vampire_mode() ? "vampire" : seafarm_mode() ? "seafarm" : "normal")
              << " (" << game_mode << ")" << std::endl;
    if (DEBUG_COMMANDS) std::cout << LOG_WARN << "Debug chat commands ON (inspect, gm, give, gs, tp) — any player can use them" << std::endl;

    if (!load_map(map_file)) {   // без карты — пустой мир без коллизий, а клиент рисует свою карту normal: не запускаемся
        std::cerr << LOG_WARN << "No map — server not started. Put " << map_file << " next to the server (or --map <file>)"
                  << std::endl;
        return 1;
    }
    collect_island_tiles();   // клетки песка островов — для сундуков
    world_clock_start = get_time_ms();   // сервер стартует на рассвете
    heartbeat_start(api_url, region, forest_mode() ? "forest" : vampire_mode() ? "vampire" : seafarm_mode() ? "seafarm" : "normal");
    join_init(no_join_token);   // токены захода (антибот): нужны, если задан NODE_SECRET

    std::cout << LOG_INFO << "Starting Starve.io C++ Server on port " << port << "..." << std::endl;

    uWS::App app = uWS::App().ws<SocketData>("/*", {
        .compression = uWS::SHARED_COMPRESSOR,
        // Входящий пакет — не больше 4 КБ (самый большой — handshake, < 1 КБ): огромным фреймом память не забить, uWS сам
        // рвёт такое соединение. idleTimeout 120 с: клиент пингует раз в минуту (CLIENT.PING_DELAY) — живых не трогает,
        // мёртвые TCP не висят по 10 минут (было 16 КБ и 600 с; Roadmap, этап 2, п. 4)
        .maxPayloadLength = 4 * 1024,
        .idleTimeout = 120,
        // Карта целиком уходит в рукопожатии (сотни КБ). С дефолтным лимитом 64 КБ uWS молча выкидывал
        // всё, что шло следом, пока карта не дошла до клиента: снимок юнитов (ягоды, постройки) терялся.
        .maxBackpressure = 64 * 1024 * 1024,

        .upgrade = [](auto *res, auto *req, auto *context) {
            SocketData data;
            data.addr = client_ip(res->getRemoteAddress(), req->getHeader("x-real-ip"));   // за nginx — из X-Real-IP
            // Антибот (net_admit): сокетов с IP, частота подключений, токен захода ?t= (api/join.js). Отказ — до upgrade,
            // сокет не создаётся; клиент видит неудачное подключение и пробует ещё (до 4 раз, потом «You cannot join»)
            const int reject = net_admit(data.addr, req->getQuery(), get_time_ms(), data.join);
            if (reject >= 0) {
                net_rejects[reject]++;
                res->writeStatus(reject == REJ_JOIN ? "403 Forbidden" : "429 Too Many Requests")->end();
                return;
            }
            res->template upgrade<SocketData>(
                std::move(data), req->getHeader("sec-websocket-key"), req->getHeader("sec-websocket-protocol"),
                req->getHeader("sec-websocket-extensions"), context
            );
        },
        
        .open = [](auto *ws) {
            // Игрока ещё нет: он появится (или найдётся по токену) в handshake — ждём его не дольше NET_HANDSHAKE_MS
            SocketData* sd = ws->getUserData();
            const uint64_t now = get_time_ms();
            sd->msg_last = now;
            sd->counted = true;
            ip_guard[sd->addr].conns++;
            net_watch_socket(ws, now);
            std::cout << LOG_INFO << "Socket opened" << std::endl;
        },

        .message = [](auto *ws, std::string_view message, uWS::OpCode opCode) {
            SocketData* sd = ws->getUserData();
            if (!net_message_ok(sd, get_time_ms())) {   // флуд: больше NET_MSG_PER_SEC пакетов в секунду — сокет сразу закрываем
                if (!sd->closing) net_drop(ws, REJ_FLOOD, true);
                return;
            }
            PlayerData *player = sd->player;

            if (!player) {
                // Пока нет игрока, ждём только handshake; не тот пакет или отказ (версия, мест нет) — NET_BAD_HANDSHAKES раз, и закрываем
                const bool ok = opCode == uWS::OpCode::TEXT && !message.empty() && message[0] == '[' && handle_handshake(ws, message);
                if (ok) pending_sockets.erase(ws);
                else if (++sd->bad_handshakes >= NET_BAD_HANDSHAKES) net_drop(ws, REJ_HANDSHAKE, false);
                return;
            }

            if (opCode == uWS::OpCode::TEXT) {
                std::string msg(message);

                if (msg.length() > 2 && msg.front() == '[' && msg.back() == ']') {
                    std::string inner = msg.substr(1, msg.length() - 2);
                    std::replace(inner.begin(), inner.end(), ',', ' '); 
                    
                    int p_id = -1, arg1 = 0, arg2 = 0;
                    // sscanf вернет количество успешно прочитанных переменных
                    int parsed = sscanf(inner.c_str(), "%d %d %d", &p_id, &arg1, &arg2);
                    
                    if (parsed >= 1 && player->ghost && !ghost_packet_allowed(p_id)) return;   // призрак только ходит
                    if (parsed >= 1) {
                        if (p_id == 0) {
                            handle_chat(player, message, get_time_ms());   // чат
                        }
                        else if (p_id == 13) {
                            send_leaderboard(player, leaderboard_top());   // понг — это лидерборд (клиент так и ждёт)
                        }
                        else if (p_id == 3 && parsed >= 2) { 
                            // player->angle = arg1; // Поворот модельки (глаз)
                            // player->angle = arg1;
                            // player->angle_dirty = true;
                            // // Оригинал: тот же угол повторно скорость не трогает, срабатывает только новый
                            // if (static_cast<uint8_t>(arg1) != player->angle) player->angle_dirty = true;
                            // player->angle = arg1;

                            // Оригинал: срабатывает только угол, отличный от того, на котором скорость менялась последний раз.
                            // Когда маунт упёрся, ещё нужен перерыв >= 180 мс перед этим пакетом (любой пакет угла сбрасывает таймер).
                            const uint64_t t = get_time_ms();
                            // const bool quiet = (t - player->last_angle_packet_time) >= 180;
                            const bool quiet = (t - player->last_angle_packet_time) >= 175;
                            player->last_angle_packet_time = t;
                            player->angle = arg1;
                            const int a = player->angle;
                            if (a != player->angle_at_speed) {
                                player->angle_dirty = true;
                                if (quiet && !player->angle_quiet_ok) { player->angle_quiet_ok = true; player->angle_quiet_value = a; }
                            }
                        } 
                        // --- ВЕРНУТЬ КАМЕРУ [11] (get_focus): у клиента нет своего юнита, он шлёт это раз в 3 с.
                        // Ответ recover_focus [17, x, y] u16 — клиент ставит камеру на игрока (user.cam.change) ---
                        else if (p_id == 11) {
                            const uint16_t pkt[3] = {17, static_cast<uint16_t>(player->px), static_cast<uint16_t>(player->py)};
                            ws->send(std::string_view(reinterpret_cast<const char*>(pkt), sizeof(pkt)), uWS::OpCode::BINARY);
                        }
                        // --- КАМЕРА [1, x, y]: левый верхний угол экрана в мире, шлётся при смене клетки.
                        // Дальше рамки вокруг игрока — пропускаем, камера остаётся прежней (camera_allowed) ---
                        else if (p_id == 1 && parsed >= 3) {
                            if (!camera_allowed(player, static_cast<float>(arg1), static_cast<float>(arg2))) return;
                            player->cam_x = static_cast<float>(arg1);
                            player->cam_y = static_cast<float>(arg2);
                            player->cam_valid = true;
                            refresh_view(player, get_time_ms(), false);
                        }
                        // --- СМЕНА ОРУЖИЯ/ПРЕДМЕТА [5] ---
                        else if (p_id == 5 && parsed >= 2) {
                            // Пока идёт крафт, ничего нельзя взять в руку, надеть или съесть
                            if (player->crafting) return;

                            // Выбрать можно только то, что лежит в инвентаре (рука есть всегда)
                            if (arg1 != INV::HAND && !has_item(player, arg1)) return;
                            const uint64_t now_equip = get_time_ms();
                            // Взял оружие — 10 с в руке ничего не поменять (WEAPON_SWITCH_MS): ни убрать, ни сменить; выкинул —
                            // до конца отсчёта ничего не взять в руку, даже книгу или мачете (владелец)
                            if (is_hand_item(arg1) && now_equip < player->weapon_until) return;
                            player->weapon_slow_bug = false;   // взял что-то в руку — замедление с оружием прошло

                            if (is_vehicle_item(arg1)) {
                                if (player->vehicle == VEHICLE_NONE) {
                                    // Пешком: сесть, старт с минимальной скорости
                                    player->vehicle = static_cast<uint16_t>(arg1);
                                    player->speed = VEHICLE_MIN_SPEED;
                                    player->flying = 0;
                                    // Флаг «−40 в пакете» пешком не обновляется (только на старте шага), мог остаться от
                                    // давнего удара: первый пакет маунта уходил со скоростью 0, через тик — 30. Оригинал: сразу 30.
                                    // Сел — стоит, а на месте удар цифру не меняет: −40 появится со старта шага
                                    player->slowed_at_step = false;
                                } else if (player->vehicle == arg1) {
                                    // Тот же маунт: слезть, только когда скорость вернулась к минимальной
                                    if (player->speed > VEHICLE_MIN_SPEED + 0.01f) return;
                                    player->vehicle = VEHICLE_NONE;
                                    player->flying = 0;
                                    player->speed = player->human_base_speed;
                                } else {
                                    // Другой маунт: пересесть можно только не в полёте, скорость сбрасывается к минимальной
                                    if (player->flying) return;
                                    player->vehicle = static_cast<uint16_t>(arg1);
                                    player->speed = VEHICLE_MIN_SPEED;
                                    player->slowed_at_step = false;
                                }
                                player->unit_dirty = true;
                            } else if (is_head_item(arg1)) {
                                // Повторный выбор снимает. Шлем 5 с не снять и не сменить (HELMET_SWITCH_MS)
                                const int next = (player->helmet == arg1) ? -1 : arg1;
                                if (now_equip < player->helmet_until) return;   // выкинул шлем — до конца отсчёта никакую шапку
                                player->helmet = next;
                                if (is_timed_helmet(next)) player->helmet_until = now_equip + HELMET_SWITCH_MS;
                                if (next == INV::HOOD || next == INV::WINTER_HOOD) player->steal_since = now_equip;   // кража — через 8 / 4 с
                                player->unit_dirty = true;
                            } else if (is_hand_item(arg1)) {
                                // arg1 содержит ID предмета (например INV::PICK_WOOD)
                                if (is_combat_weapon(arg1) && arg1 != player->equipped_tool) player->weapon_until = now_equip + WEAPON_SWITCH_MS;
                                player->equipped_tool = arg1;
                                player->hand_lag_ticks = 0;   // выкинул и сразу взял другое — показываем новое

                                // Диспетчер разошлёт юнит с новым предметом в руке.
                                // Бит 8 в action трогать нельзя: это STATE.HUNGER, от него игрок мигал голодом.
                                player->unit_dirty = true;

                                std::cout << "Player " << player->id << " equipped item ID: " << arg1 << std::endl;
                            }
                            else if (is_food_item(arg1)) {
                                eat_item(player, arg1);   // съесть / выпить / бинт — сразу
                            }
                        }
                        // --- ПОСТАВИТЬ ПОСТРОЙКУ [10, предмет, угол, режим] ---
                        else if (p_id == 10 && parsed >= 3) {
                            int build_item = 0, build_angle = 0, build_mode = 0, tmp_id = 0;
                            sscanf(inner.c_str(), "%d %d %d %d", &tmp_id, &build_item, &build_angle, &build_mode);
                            player->angle = static_cast<uint8_t>(build_angle);   // как [4]: угол игрока = угол стройки, встала она или нет
                            try_build(player, build_item, build_angle, build_mode, get_time_ms());
                        }
                        // --- НАЧАТЬ КРАФТ [7, craft_id] ---
                        else if (p_id == 7 && parsed >= 2) {
                            start_craft(player, arg1, get_time_ms());
                        }
                        // --- ОТМЕНИТЬ КРАФТ [31] ---
                        // --- ВОСКРЕШЕНИЕ [17, pid, iid] ---
                        else if (p_id == 17 && parsed >= 3) {
                            resurrect(player, arg1, arg2);
                        }
                        // --- АВТОМАТИКА [40, флаги] (AUTO_*) ---
                        else if (p_id == 40 && parsed >= 2) {
                            player->auto_flags = static_cast<uint8_t>(arg1 & 0x3F);
                        }
                        // --- КВЕСТ: забрать награду [27, id] ---
                        else if (p_id == 27 && parsed >= 2) {
                            quest_claim(player, arg1);
                        }
                        // --- КИТ [21, номер] ---
                        else if (p_id == 21 && parsed >= 2) {
                            buy_kit(player, arg1);
                        }
                        // --- РАЗБОР [29, предмет] ---
                        else if (p_id == 29 && parsed >= 2) {
                            start_recycle(player, arg1, get_time_ms());
                        }
                        else if (p_id == 31) {
                            cancel_craft(player);
                        }
                        // --- ВЫКИНУТЬ ВЕСЬ ПРЕДМЕТ [6] ---
                        // --- ВЫКИНУТЬ ВЕСЬ ПРЕДМЕТ [6]: ровно под игроком ящик со всей стопкой, с углом игрока ---
                        else if (p_id == 6 && parsed >= 2) {
                            if (arg1 == INV::HAND || arg1 == INV::BAG || !has_item(player, arg1)) return;
                            if (mount_locked(player, arg1)) return;   // маунт, на котором сидишь, — только когда можно слезть
                            player->pending_drops.push_back({{arg1, player->inventory[arg1]}});   // ящик — на тике
                            player->inventory[arg1] = 0;
                            drop_from_hand(player, arg1);
                            const uint8_t pkt[2] = {52, static_cast<uint8_t>(arg1)};   // delete_inv_ok
                            ws->send(std::string_view(reinterpret_cast<const char*>(pkt), 2), uWS::OpCode::BINARY);
                        }
                        // --- ВЫКИНУТЬ ОДНУ ШТУКУ [28] ---
                        else if (p_id == 28 && parsed >= 2) {
                            if (arg1 == INV::HAND || arg1 == INV::BAG || !has_item(player, arg1)) return;
                            if (mount_locked(player, arg1) && player->inventory[arg1] <= 1) return;   // последний — тот, на котором сидишь
                            player->pending_drops.push_back({{arg1, 1}});   // ящик — на тике
                            player->inventory[arg1] -= 1;
                            drop_from_hand(player, arg1);
                            const uint8_t pkt[2] = {53, static_cast<uint8_t>(arg1)};   // delete_one_inv_ok
                            ws->send(std::string_view(reinterpret_cast<const char*>(pkt), 2), uWS::OpCode::BINARY);
                        }
                        // --- ЭКСТРАКТОР: положить дерево [38, n, pid, iid, type] / забрать [37, pid, iid, type] ---
                        else if (p_id == 38 && parsed >= 3) {
                            int tmp = 0, n = 0, pid = 0, iid = 0;
                            sscanf(inner.c_str(), "%d %d %d %d", &tmp, &n, &pid, &iid);
                            extractor_give_wood(player, n, pid, iid, get_time_ms());
                        }
                        else if (p_id == 37 && parsed >= 3) {
                            extractor_take(player, arg1, arg2, get_time_ms());
                        }
                        // --- Сундук: [8, id, n, pid, iid] положить, [9, pid, iid] забрать, [16, iid] закрыть, [15, pid, iid] вскрыть ---
                        else if (p_id == 8 && parsed >= 3) {
                            int tmp = 0, item = 0, n = 0, pid = 0, iid = 0;
                            if (sscanf(inner.c_str(), "%d %d %d %d %d", &tmp, &item, &n, &pid, &iid) == 5)
                                chest_put(player, item, n, pid, iid);
                        }
                        else if (p_id == 9 && parsed >= 3) {
                            chest_take(player, arg1, arg2);
                        }
                        else if (p_id == 16 && parsed >= 2) {
                            chest_lock(player, arg1);
                        }
                        else if (p_id == 15 && parsed >= 3) {
                            chest_unlock(player, arg1, arg2);
                        }
                        // --- Мельница: [22, n, pid, iid] пшеница, [23, pid, iid] забрать муку ---
                        else if (p_id == 22 && parsed >= 3) {
                            int tmp = 0, n = 0, pid = 0, iid = 0;
                            if (sscanf(inner.c_str(), "%d %d %d %d", &tmp, &n, &pid, &iid) == 4)
                                windmill_give(player, n, pid, iid, get_time_ms());
                        }
                        else if (p_id == 23 && parsed >= 3) {
                            windmill_take(player, arg1, arg2, get_time_ms());
                        }
                        // --- Хлебная печь: [25, n, pid, iid] дерево, [24, n, pid, iid] мука, [26, pid, iid] забрать хлеб ---
                        else if ((p_id == 24 || p_id == 25) && parsed >= 3) {
                            int tmp = 0, n = 0, pid = 0, iid = 0;
                            if (sscanf(inner.c_str(), "%d %d %d %d", &tmp, &n, &pid, &iid) == 4)
                                bread_oven_give(player, p_id == 25 ? 0 : 1, n, pid, iid, get_time_ms());
                        }
                        else if (p_id == 26 && parsed >= 3) {
                            bread_oven_take(player, arg1, arg2, get_time_ms());
                        }
                        // --- Команда: [18, pid, iid] вступить, [19] выйти, [20, iid, id] выгнать, [35, iid] закрыть / открыть ---
                        else if (p_id == 18 && parsed >= 3) {
                            team_join(player, arg1, arg2);
                        }
                        else if (p_id == 19) {
                            team_leave(player);
                        }
                        else if (p_id == 20 && parsed >= 3) {
                            team_kick(player, arg1, arg2);
                        }
                        else if (p_id == 35 && parsed >= 2) {
                            team_lock(player, arg1);
                        }
                        // --- Табличка: [33, iid, символ] ---
                        else if (p_id == 33 && parsed >= 3) {
                            sign_set(player, arg1, arg2);
                        }
                        // --- Печь: [12, n, pid, iid] — дерево ---
                        else if (p_id == 12 && parsed >= 3) {
                            int tmp = 0, n = 0, pid = 0, iid = 0;
                            if (sscanf(inner.c_str(), "%d %d %d %d", &tmp, &n, &pid, &iid) == 4)
                                furnace_give(player, n, pid, iid, get_time_ms());
                        }
                        // --- Колодец: [30, pid, iid] — вылить полное ведро ---
                        else if (p_id == 30 && parsed >= 3) {
                            well_give(player, arg1, arg2);
                        }
                        // --- МАРКЕТ [32, сколько платить, id сделки] ---
                        else if (p_id == 32 && parsed >= 3) {
                            buy_market(player, arg1, arg2);
                        }
                        // --- СТАРТ АТАКИ [4] ---
                        else if (p_id == 4 && parsed >= 2) {
                            player->angle = arg1; 
                            player->is_attacking = true;

                            uint64_t now = get_time_ms();
                            // Первый удар не сразу, а на ближайшем общем тике 62.5 мс и ПОСЛЕ движения
                            // (как в оригинале): клавиша и клик в одном тике — сначала строится цель
                            // движения, потом удар. На этом держится трюк с дверью.
                            // Во время крафта замаха нет; кнопка запоминается, удары пойдут после крафта
                            if (!player->crafting && now >= player->next_attack_time) {
                                player->attack_queued = true;
                            }
                        }
                        // --- СТОП АТАКИ [14] ---
                        else if (p_id == 14) { 
                            player->is_attacking = false;
                        }
                        // --- ТЕЛЕПОРТАЦИЯ / КОМАНДА [36] ---
                        else if (p_id == 36) {
                            size_t first_quote = inner.find('"');
                            size_t last_quote = inner.rfind('"');

                            std::string content;
                            if (first_quote != std::string::npos && last_quote != std::string::npos && last_quote > first_quote) {
                                content = inner.substr(first_quote + 1, last_quote - first_quote - 1);
                            } else {
                                size_t pos = inner.find_first_not_of("0123456789 ");
                                if (pos != std::string::npos) content = inner.substr(pos);
                            }

                            // inspect — все живые игроки сервера, как в оригинале; inspect <id> — один
                            if (DEBUG_COMMANDS && content.rfind("inspect", 0) == 0) {
                                std::string arg = content.size() > 8 ? content.substr(8) : "";
                                std::string found;
                                auto add = [&](const PlayerData* p) {
                                    if (!found.empty()) found += ", ";
                                    found += inspect_player(p);
                                };
                                if (!arg.empty()) {
                                    int target = std::atoi(arg.c_str());
                                    if (target > 0 && target < PLAYER_SLOTS && players[target].alive) add(&players[target]);
                                } else {
                                    for (int i = 1; i < PLAYER_SLOTS; i++) if (players[i].alive) add(&players[i]);
                                }
                                // commands: [5, cmd, isSucceed, answer, content]
                                json reply = {5, "inspect", found.empty() ? 0 : 1, "[" + found + "]", ""};
                                ws->send(reply.dump(-1, ' ', false, json::error_handler_t::replace), uWS::OpCode::TEXT);
                                return;
                            }

                            // gm — god mode себе: вкл / выкл (до смерти или выхода — слот сбрасывается)
                            if (DEBUG_COMMANDS && content == "gm") {
                                player->god = !player->god;
                                if (player->god) { god_refill(player); send_gauges(player); }
                                json reply = {5, "gm", 1, player->god ? "God mode on" : "God mode off", ""};
                                ws->send(reply.dump(-1, ' ', false, json::error_handler_t::replace), uWS::OpCode::TEXT);
                                return;
                            }

                            // g | give <starver id> <item name> <amount>
                            {
                                std::istringstream words(content);
                                std::string give_cmd, who, item_name, amount_text;
                                words >> give_cmd >> who >> item_name >> amount_text;
                                if (DEBUG_COMMANDS && (give_cmd == "g" || give_cmd == "give")) {
                                    auto answer = [&](int ok, const std::string& text) {
                                        json reply = {5, "give", ok, text, ""};
                                        ws->send(reply.dump(-1, ' ', false, json::error_handler_t::replace), uWS::OpCode::TEXT);
                                    };
                                    const int target = std::atoi(who.c_str());
                                    const int item = find_item_by_name(item_name);
                                    const int amount = std::atoi(amount_text.c_str());
                                    if (amount_text.empty() || amount <= 0) {
                                        answer(0, "Usage: give <starver id> <item name> <amount>");
                                    } else if (target <= 0 || target >= PLAYER_SLOTS || !players[target].alive) {
                                        answer(0, "Starver " + who + " not found");
                                    } else if (item < 0 || item == INV::HAND) {
                                        answer(0, "Item " + item_name + " not found");
                                    } else if (!give_item(&players[target], item, amount)) {
                                        answer(0, players[target].nickname + " cannot take " + INV_NAMES[item]);
                                    } else {
                                        answer(1, "You gave " + std::to_string(amount) + " " + INV_NAMES[item] + " to " + players[target].nickname);
                                    }
                                    return;
                                }
                            }

                            // gs <n> | give-score <n> — добавить себе очки
                            {
                                char score_cmd[16] = {0};
                                unsigned int amount = 0;
                                if (sscanf(content.c_str(), "%15s %u", score_cmd, &amount) == 2 &&
                                    DEBUG_COMMANDS && (strcmp(score_cmd, "gs") == 0 || strcmp(score_cmd, "give-score") == 0)) {
                                    player->score += amount;
                                    return;
                                }
                            }

                            char cmd[16] = {0};
                            float tp_x = 0.0f, tp_y = 0.0f;

                            if (sscanf(content.c_str(), "%15s %f %f", cmd, &tp_x, &tp_y) == 3) {
                                if (DEBUG_COMMANDS && strcmp(cmd, "tp") == 0) {
                                    // 1. Устанавливаем новые координаты
                                    player->px = tp_x;
                                    player->py = tp_y;
                                    player->tx = tp_x;
                                    player->ty = tp_y;
                                    player->last_sent_tx = tp_x;
                                    player->last_sent_ty = tp_y;

                                    // 2. Сбрасываем физику движения, чтобы не было докатки
                                    player->is_moving = false;
                                    player->is_coasting = false;
                                    player->is_colliding = false;   // упор до телепорта не должен тормозить первый шаг после
                                    player->step_traveled_dist = 0.0f;
                                    player->move_nx = 0.0f;
                                    player->move_ny = 0.0f;
                                    player->action &= ~32; // Снимаем флаг бега
                                    player->action |= 64;  // Выставляем флаг остановки

                                    // 3. Отправляем бинарный пакет камеры [17] (user.cam.change)
                                    uint16_t cam_packet[3] = {
                                        17,
                                        static_cast<uint16_t>(tp_x),
                                        static_cast<uint16_t>(tp_y)
                                    };
                                    ws->send(std::string_view(reinterpret_cast<char*>(cam_packet), sizeof(cam_packet)), uWS::OpCode::BINARY);

                                    // Для надежности дублируем 23 пакет
                                    cam_packet[0] = 23;
                                    ws->send(std::string_view(reinterpret_cast<char*>(cam_packet), sizeof(cam_packet)), uWS::OpCode::BINARY);

                                    // 4. Новая позиция модельки — в ящик кадра: у кого она в камере, увидят,
                                    // у кого была, а теперь нет, — получат DELETE. Самому — камера на новом месте
                                    queue_unit(make_player_unit(player, get_time_ms()));
                                    player->cam_valid = false;   // до нового [1, x, y] — вокруг игрока
                                    refresh_view(player, get_time_ms(), false);

                                    std::cout << "Player " << player->id << " teleported to: " 
                                              << tp_x << ", " << tp_y << std::endl;
                                }
                            }
                        }
                        // // --- ВЗАИМОДЕЙСТВИЕ С КОЛОДЦЕМ [30] ---
                        // else if (p_id == 30 && parsed >= 3) {
                        //     int well_pid = arg1; // Player ID владельца (кто построил)
                        //     int well_iid = arg2; // Instance ID самой постройки на сервере
                            
                        //     // 1. Защита от читеров: проверяем, есть ли вообще полное ведро
                        //     if (player->inventory[INV::BUCKET_FULL] > 0) {
                                
                        //         // 2. Ищем постройку в нашей сетке (map_grid) по её iid
                        //         StaticObject* target_well = find_building_by_id(well_iid);
                                
                        //         if (target_well != nullptr && target_well->type == BUILD::WELL) {
                                    
                        //             // 3. Проверяем дистанцию: константа DIST_WELL = 100 из твоего WORLD
                        //             float dx = player->px - target_well->x;
                        //             float dy = player->py - target_well->y;
                        //             if ((dx * dx + dy * dy) <= (100.0f * 100.0f)) { 
                                        
                        //                 // 4. Логика заливки: колодец получает воду, ведро пустеет
                        //                 target_well->water_level += 1;
                                        
                        //                 player->inventory[INV::BUCKET_FULL] -= 1;
                        //                 player->inventory[INV::BUCKET_EMPTY] += 1;
                                        
                        //                 // TODO: Отправить клиенту пакет обновления инвентаря [9, ...] 
                        //                 // и пакет обновления спрайта колодца всем вокруг
                        //             }
                        //         }
                        //     }
                        // }
                    }
                }
            // } else if (opCode == uWS::OpCode::BINARY) {
            //     if (message.length() == 2 && message[0] == 2) {
            //         uint8_t move_mask = message[1];

            //         player->input_x = 0; 
            //         player->input_y = 0;
            //         if (move_mask & 1) player->input_x = -1;
            //         if (move_mask & 2) player->input_x = 1;
            //         if (move_mask & 4) player->input_y = 1;
            //         if (move_mask & 8) player->input_y = -1;
            //     }
            // }
            } else if (opCode == uWS::OpCode::BINARY) {
                if (message.length() == 2 && message[0] == 2) {
                    uint8_t move_mask = message[1];

                    const int old_x = player->net_x, old_y = player->net_y;   // маска из прошлого пакета
                    int new_x = 0, new_y = 0;
                    if (move_mask & 1) new_x = -1;
                    if (move_mask & 2) new_x = 1;
                    if (move_mask & 4) new_y = 1;
                    if (move_mask & 8) new_y = -1;

                    // первая клавиша — по порядку пакетов, даже если оба пришли в один тик
                    const bool old_diag = (old_x != 0 && old_y != 0);
                    const bool new_diag = (new_x != 0 && new_y != 0);
                    if (new_diag && !old_diag) {
                        player->diag_vertical_first = (old_x == 0 && old_y != 0);
                    } else if (new_diag && (new_x != old_x || new_y != old_y)) {
                        player->diag_vertical_first = (new_y == old_y);
                    }
                    // без диагонали флаг не трогаем: по инерции маунт катится по последней диагонали с тем же знаком

                    player->net_x = new_x;   // в движение уйдёт на тике 62.5 мс
                    player->net_y = new_y;
                }
            }
        },

        .close = [](auto *ws, int, std::string_view) {
            SocketData* sd = ws->getUserData();
            pending_sockets.erase(ws);
            if (sd->counted) {                   // сокетов с этого IP стало меньше (ip_guard, NET_MAX_CONN_PER_IP)
                sd->counted = false;
                auto it = ip_guard.find(sd->addr);
                if (it != ip_guard.end() && it->second.conns > 0) it->second.conns--;
            }
            PlayerData *player = sd->player;
            if (!player) return;                 // handshake не было, или сокет уже отвязан
            ws->getUserData()->player = nullptr;
            detach_socket(player, get_time_ms());
            std::cout << LOG_WARN << "Player went offline, stays in the world. PID: " << player->id << std::endl;
        }
    });

    struct us_loop_t *loop = (struct us_loop_t *) uWS::Loop::get();
    struct us_timer_t *tick_timer = us_create_timer(loop, 0, 0);
    
    // Диспетчер крутится каждые 5 мс, чтобы точно ловить нужные тайминги (50, 62, 125)
    // Диспетчер крутится каждые 5 мс, чтобы точно ловить нужные тайминги (50, 62, 125)
    // Диспетчер крутится каждые 5 мс, чтобы точно ловить нужные тайминги (50, 62, 125)
    us_timer_set(tick_timer, [](struct us_timer_t *t) {
        if (g_shutting_down.load()) shutdown_server(get_time_ms());   // SIGTERM / SIGINT: досылка итогов и выход, не возвращается
        uint64_t now = get_time_ms();
        std::vector<uint8_t> payload;
        payload.reserve(2 + 8 * sizeof(UnitData));
        payload.push_back(0); 
        payload.push_back(0); 
        
        bool has_updates = false;

        // Общий тик движения, как в оригинале: 62.5 мс
        static double next_move_tick = 0.0;
        bool move_tick = false;
        if ((double)now >= next_move_tick) {
            move_tick = true;
            // next_move_tick = (next_move_tick == 0.0 || (double)now - next_move_tick > 125.0)
            //                ? (double)now + 62.5 : next_move_tick + 62.5;
            next_move_tick = (next_move_tick == 0.0 || (double)now - next_move_tick > 122.0)
                           ? (double)now + 61.0 : next_move_tick + 61.0;
        }
        if (move_tick) {
            g_tick++;                         // номер общего тика: по нему срабатывают очереди удара
            show_new_buildings();             // поставленные с прошлого тика постройки
            apply_pending_building_deletes(); // сломанные ударом постройки пропадают у клиентов (тиком после ATTACK)
            finish_player_deaths(now);        // умершие на прошлом тике: DELETE и ящик смерти
            apply_pending_player_hits(now);   // удары по игрокам (тиком после ATTACK): урон и покраснение
            apply_pending_hurts(now);         // покраснение мобов и ящиков, жизнь построек (тиком после ATTACK)
            apply_pending_crate_deletes(now); // сломанные ударом ящики пропадают (тиком после ATTACK)
            apply_pending_doors(now);   // двери: показать переключённые на прошлом тике, переключить по ударам прошлого тика
            update_pending_drops(now);  // ящики выкинутого, пустая рука — тиком позже
            update_pending_mob_deaths(now);   // убитые мобы: ящик с ATTACK, DELETE и красный ящик — тиком позже
        }

        // Бури: начало и конец — всем в сети [68, 0|1] и [69, 0|1]
        update_storm(sand_storm, now);
        update_storm(blizzard, now);
        // Рассвет / закат: всем в сети пакет [22, 0 день | 1 ночь]
        static uint8_t last_night = 0;
        const uint8_t night_now = world_is_night(now);
        if (night_now != last_night) {
            last_night = night_now;
            const uint8_t pkt[2] = {22, night_now};
            broadcast(std::string_view(reinterpret_cast<const char*>(pkt), 2));
        }
        
        // Симулируем всех игроков мира, а не соединения: закрытая вкладка ничего не останавливает
        for (int slot = 1; slot < PLAYER_SLOTS; slot++) {
            PlayerData *player = &players[slot];
            if (!player->alive) continue;

            // gm (как в оригинале): каждый тик все полоски на 100 %, урон за тик снимает, следующий тик снова 100 %
            if (player->god) god_refill(player);

            // Сломали изумрудную машину (или вампир съел чеснок) — смерть (или призрак) на своём тике
            if (player->pending_death) {
                const uint8_t cause = player->pending_death_cause ? player->pending_death_cause : DIE_EMERALD_MACHINE;
                player->pending_death = false;
                player->pending_death_cause = 0;
                kill_player(player, cause);
                if (!player->alive) continue;
            }
            // Призрак: полоски 100 %, урона нет; не воскрес за 60 с — окончательная смерть
            if (player->ghost) {
                god_refill(player);
                if (now >= player->ghost_until) { kill_player(player, DIE_GHOST, false); continue; }
            }
            // Полоски тикают у всех; умер — слот свободен (в сети игрок или нет)
            if (gauges_enabled && !player->ghost && !update_gauges(player, now) && !player->god) {
                kill_player(player);
                continue;
            }

            if (player->crafting && now >= player->craft_end_time) {
                finish_craft(player);
                // Станции — на каждом стыке крафтов: во время крафта они не шлются, а авто-крафт / авто-разбор крафтят без
                // перерыва — поставил верстак во время авто-крафта, клиент о нём не узнавал (рецепты серые, разбор нельзя)
                update_station_flags(player, false);
                player->next_auto_craft = 0;   // следующий авто-крафт — сразу, этим же кадром
            }
            // Авто-крафт / авто-разбор (владелец, 2026-11-21, как в оригинале): сервер помнит последний крафт и последний
            // разобранный предмет; пока галочка включена и игрок ничего не крафтит — запускает их снова и снова, пока хватает
            // ресурсов (разбор — пока есть предмет и рядом верстак), и с закрытой вкладкой. Включил галочку после крафта —
            // начинает сам. Не вышло — молча, следующая попытка через AUTO_CRAFT_RETRY_MS. Призрак не крафтит
            if (!player->crafting && !player->ghost && (player->auto_flags & (AUTO_CRAFT | AUTO_RECYCLE))
                && now >= player->next_auto_craft) {
                if ((player->auto_flags & AUTO_CRAFT) && player->last_craft >= 0)
                    start_craft(player, player->last_craft, now, true);
                if (!player->crafting && (player->auto_flags & AUTO_RECYCLE) && player->last_recycle >= 0)
                    start_recycle(player, player->last_recycle, now);
                if (!player->crafting) player->next_auto_craft = now + AUTO_CRAFT_RETRY_MS;
            }

            if (player->kit_shop && now >= player->kit_shop_until) close_kit_shop(player);
            update_quests(player, now);
            update_autofeed(player, now);

            // Прожил день (DAY_LENGTH от своего появления) — +500 и [20] survive: клиент пишет «You survived 1 day» /
            // «You survived N days» (считает сам, от user.day из handshake [2])
            if (player->next_day_score == 0) player->next_day_score = player->born_time + DAY_LENGTH;
            if (now >= player->next_day_score) {
                player->score += SCORE_PER_DAY;
                player->next_day_score += DAY_LENGTH;
                const uint8_t survive = 20;
                send_to(player, std::string_view(reinterpret_cast<const char*>(&survive), 1));
            }

            // Станции крафта рядом: раз в 250 мс, клиенту — только изменения.
            // Пока крафтит — ничего не шлём; после крафта придут те, что поменялись за это время.
            if (!player->crafting && now >= player->next_station_time) {
                player->next_station_time = now + 250;
                update_station_flags(player, false);
            }

            // Клавиши применяются раз в тик: всё нажатое между тиками собирается в одну маску
            // if (move_tick) {
            //     player->input_x = player->net_x;
            //     player->input_y = player->net_y;
            // }
            // Клавиши: в движении берём свежие (шаг сам читает их в свой момент),
            // а стоя ждём тик 62.5 мс, чтобы старт с места собрал маску, как в оригинале
            // тик приёма клавиш с места: 62.5 мс
            if (player->is_moving || move_tick) {
                player->input_x = player->net_x;
                player->input_y = player->net_y;
            }
            bool send_packet = false; // <--- ДОБАВИТЬ ЭТУ СТРОКУ СЮДА

            // ==========================================
            // 1. БОЕВАЯ СИСТЕМА (Крутится каждые 5 мс)
            // ==========================================
            uint8_t old_action = player->action;

            // (Удары — ниже, после системы движения: см. «1б. БОЙ»)

            // Рассылаем пакет, если рука дернулась
            if (player->action != old_action) {
                send_packet = true;
            }
            if (player->unit_dirty) {
                player->unit_dirty = false;
                send_packet = true;
            }
            // Стоит (шага нет) и повернулся — мышкой, стройкой — остальные должны это видеть (владелец: в оригинале видно,
            // как стоящий вертится и строит). Не чаще общего тика. У идущего угол и так уходит с каждым шагом
            if (move_tick && !player->is_moving && player->angle != player->angle_shown) send_packet = true;

            // ==========================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Крутится раз в 50, 62 или 125 мс)
            // ==========================================
            // ВМЕСТО `continue`, мы просто оборачиваем весь твой старый код в `if`
            // Ждем наступления индивидуального цикла игрока (50, 62 или 125 мс)
            // ==========================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Крутится раз в 50, 62 или 125 мс)
            // ==========================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Динамический TPS)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Строгая лесенка 90 градусов)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (CONST/speed + Маунты + Коллизии + 90° Лесенка)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Оригинальная дискретная модель Starve.io)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Честный вектор к TX/TY + 16 TPS + Маунты + 90° Лесенка)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Оригинал: Касательное скольжение 25px + Свободный шаг 50px)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Оригинал Starve.io: Проекция вектора 50px через коллизии)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Оригинал Starve.io: Прямой луч на подходе + Касательная при контакте)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Оригинал: Фантом 25/50px + Обратный резолв коллизий)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Оригинал Starve.io: Pushed Away + Честное выталкивание наружу)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Модель Starve.io: Arc Angle 25px + Integer Dispatch)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Мгновенный выход на 240 + Оригинальный тай-брейк)
            // ==============================================================================
            // ==============================================================================
            // 2. СИСТЕМА ДВИЖЕНИЯ (Оригинал: Равновесие апекса + Зажим морковки 2-м деревом)
            // ==============================================================================
            uint64_t dt_ms = (player->last_phys_time == 0) ? 5 : (now - player->last_phys_time);
            player->last_phys_time = now;
            float dt = dt_ms / 1000.0f;
            if (dt > 0.1f) dt = 0.1f;

            bool is_inputting = (player->input_x != 0 || player->input_y != 0);
            // bool was_walking = (player->action & 32);
            bool is_mount = (player->vehicle != VEHICLE_NONE);

            const float PUSHED_AWAY_SPEED = 100.0f; 

            // Все цифры маунта — из таблицы редактора (get_mount_stats), потолок уже с учётом биома
            const MountStats mst = get_mount_stats(player);
            float max_mount_spd = mst.top, accel_step = mst.accel_step, decel_air = mst.decel_air, decel_land = mst.decel_land, min_mount_spd = VEHICLE_MIN_SPEED;
            float decel_land_angle = mst.decel_angle;   // пакет угла на земле без клавиш: лава 14, синий 15, самолёт 8
            const bool flyer = mst.flyer;

            auto update_human_base = [&]() {
                float base = 240.0f;
                bool has_weapon = is_combat_weapon(player->equipped_tool) || player->weapon_slow_bug;   // баг оригинала
                if (player->in_water) {
                    base = has_weapon ? 100.0f : 150.0f;
                    if (has_diving_gear(player)) base = has_weapon ? 130.0f : 180.0f;
                } else if (player->in_winter || player->in_desert || player->in_lava) {
                    base = has_weapon ? 160.0f : 200.0f;
                } else {
                    base = has_weapon ? 180.0f : 240.0f;
                }
                player->human_base_speed = base;
            };

            float phys_speed_before = player->speed;
            auto  phys_fly_before   = player->flying;
            bool  phys_was_standing = player->standing;

            bool forced_by_river = false;                              // течение само несёт юнит
            bool ground_stop = false;                                  // наземный маунт погас без клавиш: стоп на конце шага
            // const float river_min_with    = min_mount_spd + 30.0f;     // 60: по течению и вбок
            // const float river_min_against = 0.0f;                      // против течения гасим до нуля

            // auto step_speed_physics = [&](bool inputting) {
            // Морковка шага в направлении (raw_wx, raw_wy). Ничего в игроке не меняет.
            // fly — летит ли в начале шага (летящий объекты не обходит)
            auto motion_goal = [&](double raw_wx, double raw_wy, bool fly) -> MotionGoal {
                // Вся геометрия в double, как в оригинале на Node.js (там все числа double)
                const double LOOK  = 50.0;
                const double ARC   = 25.0;
                const double px = player->px, py = player->py;

                const int SCAN = static_cast<int>(std::ceil((LOOK + MAX_COL_RADIUS + PLAYER_RADIUS) / CHUNK_SIZE));
                const int cx = static_cast<int>(px / CHUNK_SIZE);
                const int cy = static_cast<int>(py / CHUNK_SIZE);

                // Обход с конца: чанки по убыванию x, потом y, внутри чанка — с последнего элемента
                auto for_each_obj = [&](auto&& fn) {
                    for (int i = SCAN; i >= -SCAN; i--)
                        for (int j = SCAN; j >= -SCAN; j--) {
                            int nx = cx + i, ny = cy + j;
                            if (nx < 0 || nx >= WORLD_CHUNKS_W || ny < 0 || ny >= WORLD_CHUNKS_H) continue;
                            const auto& cell = map_grid[nx][ny];
                            for (int k = static_cast<int>(cell.size()) - 1; k >= 0; k--)
                                if (cell[k].col_radius > 0.0f) fn(cell[k]);
                        }
                };

                struct Hit { bool ok = false; double x = 0, y = 0, R = 0; };
                // 1. Сумма выталкиваний из всех объектов, где стоит тело
                double push_x = 0.0, push_y = 0.0;
                bool overlapping = false;
                if (!fly) {
                    for_each_obj([&](const auto& o) {
                        double R = (double)o.col_radius + PLAYER_RADIUS;
                        double dx = px - o.x, dy = py - o.y;
                        double d = std::hypot(dx, dy);
                        if (d >= R) return;
                        double nx = 1.0, ny = 0.0;                  // ровно в центре — вправо
                        if (d > 0.0001) { nx = dx / d; ny = dy / d; }
                        push_x += nx * (R - d);
                        push_y += ny * (R - d);
                        overlapping = true;
                    });
                }

                // Первый по чанку (x, потом y) объект, содержащий точку
                auto first_hit = [&](double x, double y, const Hit* skip) {
                    Hit h;
                    for_each_obj([&](const auto& o) {
                        if (skip && o.x == skip->x && o.y == skip->y) return;
                        if (skip) {   // вторая проверка: только чанки [cx-1..cx+2] x [cy-1..cy+2] от чанка тела
                            const int dcx = static_cast<int>(o.x / CHUNK_SIZE) - cx;
                            const int dcy = static_cast<int>(o.y / CHUNK_SIZE) - cy;
                            if (dcx < -1 || dcx > 2 || dcy < -1 || dcy > 2) return;
                        }
                        double R = (double)o.col_radius + PLAYER_RADIUS;
                        if (std::hypot(x - o.x, y - o.y) >= R) return;
                        h.ok = true; h.x = o.x; h.y = o.y; h.R = R;   // обход с конца: последний найденный = первый по порядку
                    });
                    return h;
                };

                // Ближайшее к телу пересечение прямой "тело -> (qx,qy)" с кругом h
                auto nearest_cross = [&](const Hit& h, double qx, double qy,
                                        double& ox, double& oy, double& ux, double& uy) {
                    double dx = qx - px, dy = qy - py, L = std::hypot(dx, dy);
                    if (L < 1e-6) return false;
                    double vx = dx / L, vy = dy / L;
                    double rx = px - h.x, ry = py - h.y;
                    double b = rx * vx + ry * vy;
                    double c = rx * rx + ry * ry - h.R * h.R;
                    double disc = b * b - c;
                    if (disc < 0.0) return false;
                    double s = std::sqrt(disc), t1 = -b - s, t2 = -b + s, t;
                    if (std::fabs(std::fabs(t1) - std::fabs(t2)) < 1e-6) {
                        // тело ровно в центре: точка с меньшим x, затем с меньшим y
                        double x1 = px + t1 * vx, y1 = py + t1 * vy;
                        double x2 = px + t2 * vx, y2 = py + t2 * vy;
                        t = (x1 < x2 - 1e-6 || (std::fabs(x1 - x2) <= 1e-6 && y1 < y2)) ? t1 : t2;
                    } else {
                        t = std::fabs(t1) < std::fabs(t2) ? t1 : t2;
                    }
                    ox = px + t * vx; oy = py + t * vy;
                    ux = vx; uy = vy;
                    return true;
                };

                // 2. Цель движения
                double goal_x = px + raw_wx * LOOK;
                double goal_y = py + raw_wy * LOOK;
                bool slid = false;

                if (!fly) {
                    Hit h1 = first_hit(goal_x, goal_y, nullptr);
                    double x0, y0, ux, uy;
                    if (h1.ok && nearest_cross(h1, goal_x, goal_y, x0, y0, ux, uy)) {
                        double rx = px - h1.x, ry = py - h1.y;
                        // касание: тело внутри объекта или край близко по ходу движения
                        const bool touching = std::hypot(rx, ry) < h1.R
                            || std::hypot(x0 - px, y0 - py) <= (overlapping ? 1.0 : 0.5);
                        if (touching) {
                            double cross = rx * uy - ry * ux;
                            bool diag = std::fabs(ux) > 0.1 && std::fabs(uy) > 0.1;
                            double sign;
                            if (diag) {
                                sign = (ux * uy < 0.0) ? 1.0 : -1.0;             // горизонтальная первой
                                if (player->diag_vertical_first) sign = -sign;    // вертикальная первой
                            }
                            else if (std::fabs(cross) < 0.01) sign = (uy > 0.5) ? 1.0 : -1.0;      // ровно в центр: только S даёт +
                            else                              sign = cross > 0.0 ? 1.0 : -1.0;
                            double ang = std::atan2(y0 - h1.y, x0 - h1.x)
                                       + sign * std::asin(std::min(ARC / h1.R, 1.0));
                            goal_x = h1.x + h1.R * std::cos(ang);
                            goal_y = h1.y + h1.R * std::sin(ang);
                            slid = true;
                        } else {
                            goal_x = x0; goal_y = y0;
                        }
                        // вторая и последняя проверка: упор в соседа, без дуги
                        Hit h2 = first_hit(goal_x, goal_y, &h1);
                        if (h2.ok && nearest_cross(h2, goal_x, goal_y, x0, y0, ux, uy)) {
                            goal_x = x0; goal_y = y0;
                        }
                    }
                }

                MotionGoal g;
                g.x = std::clamp(goal_x + push_x, 1.0, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0);
                g.y = std::clamp(goal_y + push_y, 1.0, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0);
                g.slid = slid;
                g.overlapping = overlapping;
                return g;
            };

            auto step_speed_physics = [&](bool inputting, bool from_angle = false) {
                phys_speed_before = player->speed;
                phys_fly_before   = player->flying;
                phys_was_standing = player->standing;

                // Биомы (вода, зима, пустыня, лава, мост) — по морковке ЭТОГО шага: жмёшь с суши в воду —
                // уже первый шаг по суше идёт со скоростью воды.
                // Течение (разворот вниз, +30/-20) — как было: по морковке прошлого шага (в простое — по телу).
                if (from_angle) {
                    // посреди шага морковка этого шага уже стоит в tx, ty — пакет угла её не двигает
                    update_biomes(player, player->tx, player->ty);
                } else {
                    const float prev_bx = (player->action & 32) ? player->tx : player->px;
                    const float prev_by = (player->action & 32) ? player->ty : player->py;
                    update_biomes(player, prev_bx, prev_by);
                    const bool current_prev = player->in_current;

                    double wx = 0.0, wy = 0.0;
                    if (inputting) {
                        const double len = std::hypot((double)player->input_x, (double)player->input_y);
                        wx = player->input_x / len; wy = player->input_y / len;
                    } else if (player->in_current && (!is_mount || player->speed <= min_mount_spd)) {
                        wx = 0.0; wy = 1.0;   // река сейчас развернёт вниз — туда же и морковка для биома
                    } else if (is_mount || player->in_current) {
                        wx = player->last_nx; wy = player->last_ny;   // скольжение маунта по инерции
                    }
                    const MotionGoal look = motion_goal(wx, wy, player->flying != 0 || player->ghost);
                    update_biomes(player, static_cast<float>(look.x), static_cast<float>(look.y));
                    player->in_current = current_prev;
                }
                update_human_base();
                player->river_mod = 0.0f;
                forced_by_river = false;

                if (!is_mount) {
                    // Человек: течение сразу разворачивает вниз, +30/-20 считает update_speed
                    if (player->in_current && !inputting) {
                        forced_by_river = true;
                        player->last_nx = 0.0f;
                        player->last_ny = 1.0f;
                    }
                    player->pushed_step = !player->flying && !player->ghost && body_overlaps(player->px, player->py);
                    if (player->pushed_step) {
                        player->speed = PUSHED_AWAY_SPEED;
                    } else {
                        update_speed(player, forced_by_river, inputting, false);
                    }
                    return;
                }

                // Маунт
                float target_cap = max_mount_spd;   // биом уже учтён в get_mount_stats
                if (is_combat_weapon(player->equipped_tool)) target_cap -= 15.0f;
                // Потолок упал (зима, оружие, сняли шляпу ведьмы) — скорость сразу режется до него, без торможения:
                // лава 280 -> 260 в зиме, -> 245 с оружием; облако 260 -> 90; мамонт в воду 260 -> 90 (me_1794679956440).
                // Кроме лодки не на воде (суша, мост — мост снимает in_water) и саней не в зиме: они гаснут постепенно,
                // с клавишей −decel_angle (400 / 16 = 25) за шаг, без клавиши обычное −74. Оригинал (me_logger): сани зима -> лето
                // 230 -> 205 -> 180 -> 155, отпустил 205 -> 131 -> 57 -> 30; лодка на мосту 219 -> 194 -> 169 -> 144 -> 119, в шапке
                // пирата 185 -> 160 -> 135 -> 110 -> 85; проплыл мост — разгоняется дальше
                const bool vehicle_off_track = (player->vehicle == INV::BOAT && !player->in_water)
                                            || (player->vehicle == INV::SLED && !player->in_winter);
                if (player->speed > target_cap && !vehicle_off_track) player->speed = target_cap;

                // В течении без клавиш, инерция уже погасла до минимума: разворот вниз, дальше несёт река
                if (player->in_current && !inputting && player->speed <= min_mount_spd) {
                    forced_by_river = true;
                    player->last_nx = 0.0f;
                    player->last_ny = 1.0f;
                }

                if (from_angle) {
                    // Пакет угла посреди шага: ещё один шаг скорости, без штрафов за поворот/разворот и упор
                    if (inputting) {
                        if (player->speed < target_cap) player->speed = std::min(player->speed + accel_step, target_cap);
                        else if (player->speed > target_cap) {
                            float dec = (flyer && (player->speed > 180.0f || player->flying)) ? decel_air : decel_land_angle;
                            player->speed = std::max(player->speed - dec, target_cap);
                        }
                    } else {
                        // в воздухе -2, на земле "угол"; наземный от glide_angle тоже -2 (кабан 236 -> 234, мамонт 209 -> 207)
                        const bool air_like = flyer ? (player->speed > 180.0f || player->flying) : (player->speed >= mst.glide_angle);
                        float dec = air_like ? decel_air : decel_land_angle;
                        player->speed = std::max(player->speed - dec, min_mount_spd);
                    }
                } else if (player->is_colliding && !player->flying) {   // взлетел на шаге упора — штрафа нет, разгон дальше
                    // упор (на земле: летящий объекты не задевает): с клавишей −25 за шаг (у дерева: лавовый дракончик
                    // 163 -> 138 -> 114 -> 89 -> 64 -> 40, me_1794853960403; зимний 132 -> 107 -> 82 -> 57 -> 32, …854164726).
                    // Без клавиши:
                    //  - летающий на земле −27.5 (120.5 -> 93 -> 65.5 -> 38, в пакете дробь отбрасывается; зимний дракончик
                    //    139 -> 111 -> 83 -> 55 -> 30 — по −28, me_1794854125244; лавовый 67 -> 39, …853924527 — шаги по −25
                    //    сразу после отпускания ещё с клавишей: оригинал узнаёт об отпускании через пинг);
                    //  - наземный −74 = трение 49 + упор 25, у всех одинаково, не своё торможение (сани у дерева:
                    //    205 -> 131 -> 57 -> 30, 230 -> 156 -> 81 -> 30, me_1794853280980, …853364879; золотая несушка —
                    //    своё −65, а у дерева 256 -> 182 -> 108 -> 34 -> 30, me_1794854257875; и порог −51 выше 228 тут нет).
                    //    С клавишей несушка тоже −25: 280 -> 255 -> 230 -> … -> 31 (me_1794854212531)
                    const float no_key = flyer ? 27.5f : 49.0f + 25.0f;
                    player->speed = std::max(player->speed - (inputting ? 25.0f : no_key), min_mount_spd);
                } else if (inputting) {
                    // Разгон за шаг зависит от смены направления (проверено на лавовом драконе, разгон 7):
                    //   та же сторона, с места, поворот после докатки без клавиш — +7;
                    //   поворот на 45/90/135° при зажатой клавише — +4;  ровно назад — +1
                    float acc = accel_step;
                    if (player->is_moving) {
                        // направление прошлого шага в виде клавиш: -1 / 0 / 1 по каждой оси
                        const int lx = (player->last_nx > 0.1f) ? 1 : ((player->last_nx < -0.1f) ? -1 : 0);
                        const int ly = (player->last_ny > 0.1f) ? 1 : ((player->last_ny < -0.1f) ? -1 : 0);
                        const int ix = player->input_x, iy = player->input_y;
                        // Разворот: тот же тип направления (обе диагонали или та же ось), но направление другое.
                        // Это назад (180°) и диагональ -> диагональ (90°): +1 и на земле, и в воздухе
                        const bool same_pattern = ((ix != 0) == (lx != 0)) && ((iy != 0) == (ly != 0));
                        const bool reversal  = same_pattern && (ix != lx || iy != ly);
                        const bool turned    = !same_pattern;   // ось <-> диагональ или ось x <-> ось y
                        // Считаются от направления прошлого шага, даже если это была докатка без клавиш.
                        if (flyer) {
                            // Летающие: штраф вычитается из разгона (лава +1 / +4, ястреб -2 / +1, в шапке +12 / +15)
                            const bool in_air = (player->speed > 180.0f || player->flying);
                            if (reversal)               acc = accel_step - 6.0f;
                            else if (turned && !in_air) acc = accel_step - 3.0f;   // в воздухе без штрафа
                        } else {
                            // Наземные (кабан, лодка): разворот — скорость до 70, поворот — минус 49 (не ниже 30),
                            // потом обычный разгон. Кабан 260 -> 85 / 226, лодка 124 -> 84, 66 -> 75
                            if (reversal)    player->speed = std::min(player->speed, 70.0f);
                            else if (turned) player->speed = std::max(player->speed - 49.0f, min_mount_spd);
                        }
                    }
                    if (player->speed < target_cap) player->speed = std::min(player->speed + acc, target_cap);
                    else if (player->speed > target_cap) {
                        float dec = (flyer && (player->speed > 180.0f || player->flying)) ? decel_air : decel_land;   // над объектом летит и тормозит как в воздухе
                        // Лодка не на воде / сани не в зиме с клавишей: −25 за шаг (decel_angle, см. выше; старый замер лодки
                        // на суше 220 -> 195 -> 171 -> 146 -> 122 — по 24–25). Без клавиши — обычное торможение ниже
                        if (vehicle_off_track) dec = decel_land_angle;
                        player->speed = std::max(player->speed - dec, target_cap);
                    }
                } else if (forced_by_river) {
                    player->speed = min_mount_spd;
                } else {
                    float dec = (flyer && (player->speed > 180.0f || player->flying)) ? decel_air : decel_land;   // над объектом летит и тормозит как в воздухе
                    // Наземный выше glide_from: шаг без клавиш только -51 (кабан 260 -> 209, 234 -> 183; с 210 и ниже уже -68)
                    if (!flyer && player->speed > mst.glide_from) dec = 49.0f + decel_air;
                    const float raw = player->speed - dec;
                    // Наземный: если уже "трение" 49 роняет ниже 30 — стоп на конце шага, иначе ещё шаг на 30.
                    // Стоп: кабан 75, лодка 76, петух 77. Едет: кабан 79, петух 81, лодка 88.
                    if (!flyer && player->speed - 49.0f < min_mount_spd) ground_stop = true;
                    player->speed = std::max(raw, min_mount_spd);
                }
                if (!from_angle) {   // пакет угла клавиши шага не запоминает
                    player->prev_in_x = inputting ? player->input_x : 0;   // клавиши этого шага — для следующего
                    player->prev_in_y = inputting ? player->input_y : 0;
                }
                player->flying = (is_flying_vehicle(player->vehicle) && player->speed > 180.0f) ? 1 : 0;

                // летел, а под ним объект — сесть нельзя: скорость не падает ниже 181, катится дальше
                if (!player->flying && phys_fly_before && over_object(player->px, player->py)) {
                    player->speed = 181.0f;
                    player->flying = 1;
                }

                // Поправка течения: по течению +30, против и вбок на клавишах -20
                if (player->in_current && !player->flying) {
                    const bool with_flow = inputting ? (player->input_y > 0)
                                                    : (forced_by_river || player->last_ny >= 0.0f);
                    player->river_mod = with_flow ? 30.0f : -20.0f;
                    if (!with_flow && player->speed <= min_mount_spd) {
                        // Минимум против течения оригинал считает в дробных px/мс: (0.03 - 0.02) * 1000 = 9.99… -> 9
                        double floor_against = std::floor((static_cast<double>(min_mount_spd) / 1000.0 - 0.02) * 1000.0);
                        if (floor_against < 0.0) floor_against = 0.0;
                        player->river_mod = static_cast<float>(floor_against) - player->speed;
                    }
                }
            };

            // Вычисление движения и морковки TO
            // hold — маунт в паутине: цель = тело, как упёрся (raw 0, 0 — направление прошлого шага не трогаем)
            auto compute_motion_target = [&](float raw_wx, float raw_wy, bool hold = false) {
            // Морковка — та же геометрия, что и для биома (motion_goal).
            // Коллизия по полёту ДО пересчёта скорости этого шага, как в оригинале
            const MotionGoal g = hold ? MotionGoal{player->px, player->py, false, false}
                                      : motion_goal(raw_wx, raw_wy, phys_fly_before != 0 || player->ghost);
            const double target_x = g.x, target_y = g.y;
            player->is_colliding = g.slid || g.overlapping;
            player->angle_min_step = false;   // новый шаг — прошлый пакет угла не в счёт

            const double prev_tx = player->tx, prev_ty = player->ty;   // цель прошлого пересчёта
            player->tx = target_x;      // БЕЗ floor: тело идёт к дробной цели
            player->ty = target_y;

            double to_dx = player->tx - player->px;
            double to_dy = player->ty - player->py;
            double total_dist = std::hypot(to_dx, to_dy);

            const bool now_standing = (total_dist < 0.5);
            // Наземный встал в препятствие без клавиши: и первый такой пересчёт скорость не трогает (оригинал: 230 стоит
            // ~300 мс, потом сразу −98), дальше — MOUNT_STUCK_DECEL по таймеру
            const bool ground_stuck_coast = is_mount && !flyer && now_standing && !is_inputting && !hold;
            if (is_mount && ((phys_was_standing && now_standing) || ground_stuck_coast)) {
                player->speed  = phys_speed_before;          // стоит второй пересчёт подряд — скорость заморожена
                player->flying = phys_fly_before;
                // Клавиша отпущена, ниже 180 — у стены гаснет раз в 300 мс. В паутине (hold) — нет: скорость стоит, пока держит
                // (оригинал, мамонт me_1794685112062: отпустил в паутине — 142 всю паутину, после неё шаг на 142, потом −68)
                if (!hold && !is_inputting && now >= player->next_fall_time) {
                    if (!flyer) {
                        // наземный: −98, пока трение 49 не роняет ниже 30; и выше 180 (см. MOUNT_STUCK_DECEL)
                        if (player->speed - 49.0f >= min_mount_spd) {
                            player->speed = std::max(player->speed - MOUNT_STUCK_DECEL, min_mount_spd);
                            player->next_fall_time = now + MOUNT_STUCK_NEXT_MS;
                        }
                    } else if (player->speed <= 180.0f) {
                        player->speed = std::max(player->speed - decel_land, min_mount_spd);   // клавиша отпущена, ниже 180
                        player->next_fall_time = now + 300;
                    }
                }
            } else {
                player->next_fall_time = now + 300;
                // Цель не сдвинулась с прошлого пересчёта (подходим к той же точке упора X0):
                // оригинал скорость не трогает, разгон/торможение будет только когда цель сменится
                const bool same_target = !now_standing && std::hypot(target_x - prev_tx, target_y - prev_ty) < 0.01;
                if (is_mount && same_target) {
                    player->speed  = phys_speed_before;
                    player->flying = phys_fly_before;
                }
            }
            player->standing = now_standing;

            if (total_dist > 0.05) {
                player->move_nx = to_dx / total_dist;
                player->move_ny = to_dy / total_dist;
            } else {
                player->move_nx = 0.0;   // стоп: цель совпала с телом
                player->move_ny = 0.0;
            }
            // по инерции маунт давит туда же, куда давили клавиши, а не туда, куда его увела дуга
            if (raw_wx != 0.0f || raw_wy != 0.0f) {
                player->last_nx = raw_wx;
                player->last_ny = raw_wy;
            }

            const float NEXT_R = 28.8f;                                // для базы 240
            const float move_spd = is_mount ? mount_move_speed(player, now) : player->speed + player->river_mod;
            float tick_px = std::max(move_spd, 1.0f) * 0.061f;   // тик оригинала ~61 мс, длина шага от скорости, с которой реально едем
            int ticks = std::max(1, (int)std::ceil((total_dist - NEXT_R) / tick_px));
            player->step_target_dist = (total_dist < 0.5) ? 0.0f
                                    : (float)std::min(total_dist, (double)(ticks * tick_px));

            // Пакет отсылается только при изменении целой части TO
            int send_tx = static_cast<int>(std::floor(player->tx));
            int send_ty = static_cast<int>(std::floor(player->ty));
            if (send_tx != static_cast<int>(std::floor(player->last_sent_tx)) ||
                send_ty != static_cast<int>(std::floor(player->last_sent_ty))) {
                send_packet = true;
                player->last_sent_tx = player->tx;
                player->last_sent_ty = player->ty;
            }
            player->next_step_time = now + 60;
            player->step_start_time = now;   // старт шага: от него считается, виден ли удар в цифре скорости
            player->slowed_at_step = player->is_attacking || now < player->next_attack_time;
            };

            // bool has_active_drive = is_inputting || (is_mount && player->speed > min_mount_spd) || player->in_current;
            if (!player->is_moving && !is_inputting && now >= player->next_biome_time) {
                update_biomes(player, player->px, player->py);
                player->next_biome_time = now + 60;
            }
            // До какой скорости маунт ещё скользит сам
            // auto slide_limit = [&]() {
            //     return player->in_current ? ((player->last_ny < 0.0f) ? river_min_against : river_min_with)
            //                             : min_mount_spd;
            // };
            auto slide_limit = [&]() { return min_mount_spd; };
            bool has_active_drive = is_inputting || (is_mount && player->speed > slide_limit()) || player->in_current;

            if (player->angle_dirty) {
                player->angle_dirty = false;
                const bool quiet_ok = player->angle_quiet_ok;
                player->angle_quiet_ok = false;
                if (is_mount && player->standing) {
                    // Упёрся: засчитывается только угол, пришедший после перерыва >= 180 мс
                    // тут оригинал ничего не шлёт; наземный без клавиши — и выше 180 (сани у дерева: пакеты были, −25 нет)
                    const bool ground_coast = !is_inputting && (!flyer || player->speed <= 180.0f);
                    if (quiet_ok && !ground_coast) {
                        // step_speed_physics(is_inputting);
                        step_speed_physics(is_inputting, true);   // упор: +7 за угол с клавишей, -2 в воздухе, без -25
                        send_packet = true;
                        player->angle_at_speed = player->angle_quiet_value;
                    }
                } else if (is_mount && player->is_moving && now >= player->next_angle_speed_time) {
                    // Посреди шага: ещё один шаг скорости сразу, TO не меняется, не чаще раза в 180 мс.
                    // Тело до конца шага едет уже с новой скоростью, клиенту уходит пакет с новой скоростью.
                    const float spd_was = player->speed;
                    const auto  fly_was = player->flying;
                    step_speed_physics(is_inputting, true);
                    player->next_angle_speed_time = now + 175;
                    player->angle_at_speed = player->angle;
                    if (player->speed != spd_was || player->flying != fly_was) send_packet = true;
                    // Тычок без клавиш: угол уронил скорость до минимума — шаг не превращается в докатку до морковки
                    // (владелец, 2026-11-24: по пикселям на маунте ставят постройки; оригинал, лодка, мышь стоит —
                    // тычки всегда встают у тела ~22 px, me_1795527041576, me_1795536012906). Лог краба оригинала
                    // (me_1794675494909: «скорость 30, цель та же» — и докатился 50 px) так не повторяем
                    if (!is_inputting && !flyer && spd_was > min_mount_spd && player->speed <= min_mount_spd)
                        player->angle_min_step = true;
                }
            }

            // Попал другой игрок (ставит PvP-код: target->hit_slow_count++). Каждый удар — отдельное событие
            // (двое бьют почти одновременно — в пилотке с клавишей 204 -> 200, по -2 за каждого).
            // Оригинал: у летающих сначала -20, но не ниже 181 (ударом с неба не сбить), потом ещё одно
            // обновление скорости, как от пакета угла. У наземных -20 нет, только обновление.
            //   лава с клавишей:              138 -> 118 -> +7  = 125 (итого -13)
            //   лава в пилотке с клавишей:    280 -> 260 -> +18 = 278 (итого -2); 200 -> 181 -> +18 = 199, дальше 199 стоит
            //   самолёт с клавишей:           120 -> 100 -> +3  = 103 (итого -17), у минимума: 36 -> 30 -> +3 = 33
            //   в пилотке на земле у стены:   50 -> 30 -> +18 = 48, дальше 48 стоит
            //   упёрся без клавиши в воздухе: 274 -> 254 -> -2  = 252 (итого -22); 186 -> 181 -> -2 = 179
            //   стоит на земле без клавиши (179) — удары ничего не меняют.
            for (; player->hit_slow_count > 0; player->hit_slow_count--) {
                const bool coast_before = player->standing && !is_inputting && player->speed <= 180.0f;
                if (is_mount && !coast_before) {
                    if (flyer) player->speed = std::max(player->speed - 20.0f, player->flying ? 181.0f : min_mount_spd);
                    const bool coast_now = player->standing && !is_inputting && player->speed <= 180.0f;
                    if (!coast_now) step_speed_physics(is_inputting, true);
                    player->flying = (is_flying_vehicle(player->vehicle) && player->speed > 180.0f) ? 1 : 0;
                    send_packet = true;
                }
            }

            // --- СИТУАЦИЯ 1: СТАРТ ШАГА ---
            if (!player->is_moving) {
                if (has_active_drive && now >= player->next_step_time && now >= player->web_until) {
                // if (has_active_drive && move_tick && now >= player->next_step_time) {   // как в оригинале: весь мир в одном тике
                    int eff_x = player->input_x, eff_y = player->input_y;
                    if (player->px <= 1.0f && eff_x < 0) eff_x = 0;
                    if (player->px >= CHUNK_SIZE * WORLD_CHUNKS_W - 1.0f && eff_x > 0) eff_x = 0;
                    if (player->py <= 1.0f && eff_y < 0) eff_y = 0;
                    if (player->py >= CHUNK_SIZE * WORLD_CHUNKS_H - 1.0f && eff_y > 0) eff_y = 0;

                    step_speed_physics(is_inputting);            // сначала скорость и разворот по течению

                    float len = std::hypot((float)eff_x, (float)eff_y);
                    float raw_wx = 0.0f, raw_wy = 0.0f;
                    if (len > 0.001f) {
                        raw_wx = eff_x / len; raw_wy = eff_y / len;
                    } else if (is_mount || forced_by_river) {
                        raw_wx = player->last_nx; raw_wy = player->last_ny;   // река уже развернула вниз, если надо
                    }

                    compute_motion_target(raw_wx, raw_wy);

                    if (!is_inputting && !is_mount && !player->in_current) {
                        player->step_target_dist = std::hypot(player->tx - player->px, player->ty - player->py);
                        player->is_coasting = true;
                    } else {
                        player->is_coasting = false;
                    }

                    player->step_traveled_dist = 0.0f;
                    player->carry_dist = 0.0f;
                    player->is_moving = true;

                    player->action |= 32;
                    player->action &= ~64;
                }
            }
            // --- СИТУАЦИЯ 2: ИГРОК В ДВИЖЕНИИ ---
            else {
                // float cur_speed = player->speed;
                // if (now < player->next_attack_time) {
                //     cur_speed = std::max(cur_speed - (is_mount ? 40.0f : 30.0f), 1.0f);
                // }
                // if (is_mount && now < player->next_attack_time) cur_speed = std::max(cur_speed - 40.0f, 1.0f);
                // float cur_speed = player->speed;
                // float cur_speed = player->speed + player->river_mod;
                float cur_speed = is_mount ? mount_move_speed(player, now) : player->speed + player->river_mod;
                // if (is_mount && now < player->next_attack_time) cur_speed = std::max(cur_speed - 40.0f, 1.0f);
                // if (is_mount && now < player->next_attack_time) cur_speed = std::max(cur_speed - 40.0f, 0.0f);

                double old_x = player->px;
                double old_y = player->py;

                float move_step = cur_speed * dt + player->carry_dist;   // + хвост, недоеханный в конце прошлого шага
                player->carry_dist = 0.0f;
                // Шаг не длиннее своей длины: лишнее в этом шаге не проезжаем, а переносим в следующий
                bool step_cut = false;
                float cut_left = 0.0f;
                if (player->step_target_dist > 0.0f &&
                    move_step >= player->step_target_dist - player->step_traveled_dist) {
                    const float rest = std::max(player->step_target_dist - player->step_traveled_dist, 0.0f);
                    cut_left = move_step - rest;
                    move_step = rest;
                    step_cut = true;
                }
                float rem = std::hypot(player->tx - player->px, player->ty - player->py);
                if (move_step >= rem || (step_cut && rem - move_step < 0.001f)) {
                    player->px = player->tx;      // дошли — стоим в цели до конца тика
                    player->py = player->ty;
                } else {
                    player->px += player->move_nx * move_step;
                    player->py += player->move_ny * move_step;
                }

                // Мягкое проецирование тела на границу
                // float check_x = player->px, check_y = player->py;
                // resolve_collisions(check_x, check_y, PLAYER_RADIUS, player->flying);
                // float pen = std::hypot(check_x - player->px, check_y - player->py);
                // if (pen > 0.01f && pen < 3.0f) {
                //     player->px = check_x;
                //     player->py = check_y;
                // }

                player->px = std::clamp(player->px, 1.0, CHUNK_SIZE * WORLD_CHUNKS_W - 1.0);
                player->py = std::clamp(player->py, 1.0, CHUNK_SIZE * WORLD_CHUNKS_H - 1.0);

                if (player->is_colliding) {
                    float act_dx = player->px - old_x, act_dy = player->py - old_y;
                    player->step_traveled_dist += std::hypot(act_dx, act_dy);
                } else {
                    player->step_traveled_dist += move_step;
                }
                if (step_cut) player->step_traveled_dist = player->step_target_dist;   // ровно конец шага

                // if (player->step_traveled_dist >= player->step_target_dist && now >= player->next_step_time) {
                bool at_target = std::hypot(player->tx - player->px, player->ty - player->py) < 0.01f;
                if ((player->step_traveled_dist >= player->step_target_dist || at_target)
                    && now >= player->next_step_time) {
                // if ((player->step_traveled_dist >= player->step_target_dist || at_target)
                //     && move_tick && now >= player->next_step_time) {
                    player->carry_dist = cut_left;   // шаг закончился в середине цикла: остаток цикла уйдёт в следующий шаг
                    const bool angle_min_step = player->angle_min_step;   // скорость до минимума уронил пакет угла
                    player->angle_min_step = false;
                    // А. Завершение докатки
                    if (player->is_coasting) {
                        player->px = player->tx;
                        player->py = player->ty;
                        player->is_coasting = false;
                        player->is_moving = false;

                        if (is_inputting && now >= player->web_until) {
                            int eff_x = player->input_x, eff_y = player->input_y;
                            float len = std::hypot((float)eff_x, (float)eff_y);
                            if (len > 0.001f) {
                                float raw_wx = eff_x / len, raw_wy = eff_y / len;

                                step_speed_physics(true);
                                compute_motion_target(raw_wx, raw_wy);

                                player->step_traveled_dist = 0.0f;
                                player->is_moving = true;
                                player->is_coasting = false;

                                player->action |= 32;
                                player->action &= ~64;
                            }
                        } else {
                            player->action |= 64;
                            player->action &= ~32;
                            send_packet = true;
                        }
                    }
                    // Б. Обычный шаг
                    else if (now < player->web_until && !is_mount) {
                        // Паутина: шаг дошёл, новый не начинается, пока держит (лог: шаги встают на ~2 с)
                        player->px = player->tx;
                        player->py = player->ty;
                        player->is_moving = false;
                        player->action |= 64;
                        player->action &= ~32;
                        send_packet = true;
                    }
                    else if (now < player->web_until) {
                        // Маунт в паутине — как упёрся в стену (лог владельца, дракон в воздухе): шаги идут, цель = тело.
                        // Первый такой шаг считает скорость как обычно (180 -> 187), дальше она заморожена; пакеты угла
                        // разгоняют, как у стены (можно взлететь). Размотало — следующий шаг от прошлого направления
                        // (187 -> 188, разворот +1).
                        const float spd_was = player->speed;
                        const auto  fly_was = player->flying;
                        step_speed_physics(is_inputting);
                        compute_motion_target(0.0f, 0.0f, true);
                        player->step_traveled_dist = 0.0f;
                        // TODO: сверить с оригиналом — пакет с новой скоростью на первом шаге (в логе 187 пришло, TO тот же)
                        if (player->speed != spd_was || player->flying != fly_was) send_packet = true;
                    }
                    else {
                        if (is_inputting) {                                   // клавиша зажата — этот блок и пропал
                            int eff_x = player->input_x, eff_y = player->input_y;
                            float len = std::hypot((float)eff_x, (float)eff_y);
                            float raw_wx = player->last_nx, raw_wy = player->last_ny;
                            if (len > 0.001f) {
                                raw_wx = eff_x / len; raw_wy = eff_y / len;
                            }

                            step_speed_physics(true);
                            compute_motion_target(raw_wx, raw_wy);
                            player->step_traveled_dist = 0.0f;
                        }
                        else {                                                // клавиши отпущены: река, скольжение маунта или стоп
                            const float spd_before = player->speed;
                            const bool pushed_before = player->pushed_step;
                            ground_stop = false;
                            step_speed_physics(false);
                            // Пешком: скорость на докатке и стопе пересчитывается (атака −30 — лог оригинала: удар пришёл уже
                            // на докатке — дальше тело ехало 159 вместо 180), кроме толчка из коллизии: 100 до конца
                            // (оригинал: вытолкнуло из двери на ~80 px — 804 / 793 мс; у нас с пересчётом на 240 — 764)
                            // Река несёт — каждый шаг новый, толчок не держим: вытолкнуло из камня / дерева — дальше снова скорость
                            // реки (владелец, 2026-11-22: оригинал так; у нас 100 держалось, пока несло, — pushed_step переносился
                            // из шага в шаг). Пока тело ещё в коллизии, step_speed_physics и так ставит 100
                            const bool keep_push = !is_mount && pushed_before && !forced_by_river;
                            if (keep_push) { player->speed = spd_before; player->pushed_step = true; }
                            const bool sliding = is_mount && spd_before > slide_limit();

                            // с 30 (уже минимум) едет до TO, как раньше; но если до 30 уронил пакет угла — стоп (angle_min_step)
                            if (ground_stop && (sliding || angle_min_step) && !forced_by_river) {
                                // Наземный маунт погас: стоит там, где кончился шаг, в пакете TO = текущая позиция
                                player->tx = player->px;
                                player->ty = player->py;
                                player->is_moving = false;
                                player->action |= 64;
                                player->action &= ~32;
                                if (!player->standing) send_packet = true;   // упёрся и погас — оригинал молчит
                            } else if (sliding || forced_by_river) {
                                compute_motion_target(player->last_nx, player->last_ny);
                                player->step_traveled_dist = 0.0f;
                            } else {
                                float rem_dist = std::hypot(player->tx - player->px, player->ty - player->py);
                                if (rem_dist > 0.5f) {
                                    player->is_coasting = true;
                                    player->step_target_dist = rem_dist;
                                    player->step_traveled_dist = 0.0f;
                                    player->move_nx = (player->tx - player->px) / rem_dist;
                                    player->move_ny = (player->ty - player->py) / rem_dist;
                                } else {
                                    player->px = player->tx;
                                    player->py = player->ty;
                                    player->is_moving = false;
                                    player->action |= 64;
                                    player->action &= ~32;
                                    // send_packet = true;
                                    if (!(is_mount && player->standing)) send_packet = true;   // маунт упёрся и погас до минимума — оригинал молчит
                                }
                            }
                        }
                    }
                }
            }   // <-- закрывает "else {" от СИТУАЦИИ 2

            // ==========================================
            // 1б. БОЙ — после движения
            // ==========================================
            // Первый удар после клика ждёт общего тика и идёт после расчёта движения в этом тике.
            // Повторные удары при зажатой кнопке — тоже на общем тике, через 9 тиков (549 мс; ATTACK_EVERY_TICKS).
            // Пока идёт крафт, игрок не бьёт. Кнопка остаётся зажатой, и после крафта удары продолжаются.
            const bool attack_ready = move_tick && g_tick >= player->attack_ready_tick;
            if (player->crafting) {
                player->attack_queued = false;
            } else if (player->attack_queued) {
                if (attack_ready) {
                    player->attack_queued = false;
                    perform_attack(player, now);
                }
            } else if (player->is_attacking && attack_ready) {
                perform_attack(player, now);
            }

            // Разбился о чужие шипы: слот освобождается, дальше по этому игроку ничего не шлём
            if (player->health <= 0.0f && (player->god || player->ghost)) god_refill(player);
            if (player->health <= 0.0f) {
                kill_player(player);
                continue;
            }

            // Управление анимацией. STATE.ATTACK — разовое событие: клиент запускает замах на каждый
            // пакет с этим битом. Если держать бит 300 мс, идущий игрок (пакет каждые ~60 мс) получал
            // по 3 замаха на один удар. Поэтому бит уходит ровно в одном пакете и сразу снимается.
            // Уходит тиком после удара (attack_pulse_tick, см. g_tick: сначала тряска, потом ATTACK), с ним — снаряд
            if (player->attack_pulse_tick && g_tick >= player->attack_pulse_tick) {
                player->attack_pulse_tick = 0;
                player->action |= 16;
                send_packet = true;
                if (player->shoot_pending) {
                    player->shoot_pending = false;
                    if (!player->ghost) shoot(player, now, player->shoot_angle);
                }
            }
            // Анимации игрока (урон, холод, голод, лечение): биты уходят в одном пакете, дальше их держит клиент
            if (player->state_pulse) {
                player->action |= player->state_pulse;
                player->state_pulse = 0;
                send_packet = true;
            }

            // Маунт: атака зажата / идёт замах — цифра в пакете −40 (у минимума 30 → 0, юнит стоит).
            // Как в оригинале: меняется на общем тике и уходит пакетом с той же целью, даже без нового шага
            // Стоит (шага нет) — цифра от удара не меняется: оригинал (me_1794679956440, краб me_1794674662685) — клик на
            // месте на 30 ничего не шлёт, −40 видно со старта шага (45 -> 4). Отпустил — флаг снимаем молча: следующий пакет
            // (поворот и т. п.) уже с 30 (краб me_1794675494909: после атаки на месте пакет угла пришёл с 30)
            if (player->vehicle != VEHICLE_NONE && move_tick) {
                const bool slowed_now = player->is_attacking || now < player->next_attack_time;
                if (slowed_now != player->slowed_at_step) {
                    if (player->is_moving) {
                        player->slowed_at_step = slowed_now;
                        send_packet = true;
                    } else if (!slowed_now) {
                        player->slowed_at_step = false;
                    }
                }
            }

            // ==========================================
            // 3. ОТПРАВКА (Срабатывает, если было движение ИЛИ изменилась анимация атаки)
            // ==========================================
            if (send_packet) {
                has_updates = true;
                queue_unit(make_player_unit(player, now));
                player->angle_shown = player->angle;
            }
            // player->action &= ~16;   // замах уже ушёл в пакете
            // player->action &= ~(16 | 2);   // замах и урон уже ушли в пакете
            player->action &= ~(16 | STATE_HURT | STATE_COLD | STATE_HUNGER | STATE_HEAL | STATE_WEB);   // разовые биты уже ушли
        }

        // if (has_updates) {
        //     broadcast(std::string_view(reinterpret_cast<char*>(payload.data()), payload.size()));
        // }
        // units игроков уходят в общем пакете кадра — в flush_outbox в конце

        // Догоревшие костры — раз в секунду
        static uint64_t next_expire_check = 0;
        if (now >= next_expire_check) {
            next_expire_check = now + 1000;
            expire_buildings(now);
        }
        // Растения — раз в 100 мс
        static uint64_t next_plant_check = 0;
        if (now >= next_plant_check) {
            next_plant_check = now + 100;
            update_plants(now);
            update_extractors(now);
            update_machines(now);
            update_team_minimaps(now);
            update_emerald_machines(now);
            update_leaderboard(now);
        }

        // ==========================================
        // 4. СИСТЕМА РЕГЕНЕРАЦИИ (Крутится раз в 3-15 сек)
        // ==========================================
        if (now >= next_regen_time) {
            // Рассчитываем таймер для следующего раза (твоя функция)
            int current_players_count = count_online_players();
            
            next_regen_time = now + get_adaptive_resource_delay(current_players_count, 100 /* условно max игроков */);
            
            // Идем по очереди С КОНЦА в начало, чтобы безопасно удалять элементы
            for (int i = regen_queue.size() - 1; i >= 0; i--) {
                RegenTask& task = regen_queue[i];
                bool found = false;
                
                // Ищем объект в чанке по координатам
                for (auto& obj : map_grid[task.cx][task.cy]) {
                    if (obj.x == task.x && obj.y == task.y) {
                        found = true;
                        
                        obj.health++; // Восстанавливаем 1 единицу ресурса
                        if (obj.fruit_id) broadcast_fruit(obj);   // выросла ягода
                        
                        // Если восстановилось до максимума
                        if (obj.health >= obj.max_health) {
                            obj.health = obj.max_health;
                            obj.in_regen_queue = false; // Снимаем флаг
                            
                            // БЫСТРОЕ УДАЛЕНИЕ ИЗ ВЕКТОРА (Меняем местами с последним и удаляем)
                            regen_queue[i] = regen_queue.back();
                            regen_queue.pop_back();
                        }
                        break; // Нашли, выходим из поиска по чанку
                    }
                }
                
                // На случай, если объект вообще удалили с карты (командами админа)
                if (!found) {
                    regen_queue[i] = regen_queue.back();
                    regen_queue.pop_back();
                }
            }
        }

        update_mobs(now);   // сундуки и волки: первое заполнение и появление новых
        update_mob_ai(now, move_tick); // прыжки мобов (на тике), укусы
        update_crates(now); // ящики: срок вышел — убрать
        update_spells(now, move_tick); // стрелы и заклинания: попадания на общем тике
        update_unit_counts(move_tick); // счётчик построек [71] — на тике, до юнитов
        heartbeat_publish(now);        // онлайн для heartbeat в API — раз в секунду в атомик (сам запрос — в своём потоке)
        net_guard_tick(now);           // антифлуд: сокеты без handshake, не читающие, чистка таблиц — раз в 500 мс

        // Всё, что набралось за кадр (игроки, постройки, ягоды, удары) — одним пакетом каждого вида
        flush_outbox();
    }, 5, 5); // Таймер крутится каждые 5 мс

    // Остановка (Roadmap, этап 2, п. 9): systemctl stop / restart — SIGTERM, Ctrl+C — SIGINT; дальше — shutdown_server
    std::signal(SIGTERM, on_stop_signal);
    std::signal(SIGINT, on_stop_signal);

    app.listen(port, [](auto *listen_socket) {
        g_listen_socket = listen_socket;   // при остановке закрываем: новых не пускаем
        if (listen_socket) std::cout << LOG_INFO << "TICKRATE ENGINE STARTED (8 TPS / Starve.io Math)!" << std::endl;
    }).run();

    return 0;
}

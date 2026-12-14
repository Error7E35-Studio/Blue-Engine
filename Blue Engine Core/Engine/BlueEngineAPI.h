// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include <stdint.h>

// Blue Engine public ABI / Blue Engine 公共 ABI
//
// 中文：本头文件同时给独立启动器和 Engine.dll 使用。所有结构的首字段
// 都是 size，使 DLL 能在访问后续字段前验证调用方版本。请只在结构尾部
// 追加字段，不要重排或删除旧字段。
// English: This header is shared by the standalone launcher and Engine.dll.
// Every ABI structure begins with size so the DLL can validate the caller's
// version before reading later fields. Extend structures only at the tail;
// never reorder or remove existing fields.

#ifdef _WIN32
#ifdef BLUE_ENGINE_EXPORTS
#define BLUE_API extern "C" __declspec(dllexport)
#else
#define BLUE_API extern "C" __declspec(dllimport)
#endif
#else
#define BLUE_API extern "C"
#endif

enum BlueRenderAPI
{
    // 数值是 ABI 的一部分，发布后不得重编号。/ Values are ABI and must never be renumbered.
    BLUE_RENDER_AUTO = 0,
    BLUE_RENDER_D3D11 = 1,
    BLUE_RENDER_D3D12 = 2,
    BLUE_RENDER_VULKAN = 3,
    BLUE_RENDER_OPENGL = 4,
    BLUE_RENDER_METAL = 5
};

struct BlueEngineConfig
{
    // 调用方必须设为 sizeof(BlueEngineConfig)。/ Caller must set sizeof(BlueEngineConfig).
    uint32_t size;

    int width;
    int height;

    const char* title;

    // 0 = 自动选择；其他值 = 强制指定后端。
    // 0 selects automatically; other values force a specific backend.
    int renderApi;
};

struct BlueCameraData
{
    uint32_t size;

    float origin[3];
    float angles[3];

    float fov;
    float nearZ;
    float farZ;

    uint64_t frameIndex;
    int valid;
};

// 与具体资源格式无关的静态世界网格接口。
// Engine 会在调用期间复制数据，调用方继续拥有原始内存。
struct BlueWorldVertex
{
    float pos[3];
    uint8_t color[4];
};

struct BlueWorldMeshData
{
    uint32_t size;

    const BlueWorldVertex* vertices;
    uint32_t vertexCount;

    const uint32_t* indices;
    uint32_t indexCount;

    float boundsMins[3];
    float boundsMaxs[3];

    uint32_t sourceFaceCount;
    uint32_t skippedFaceCount;
};

enum BlueInputButtons
{
    BLUE_INPUT_JUMP = 1u << 0,
    BLUE_INPUT_DUCK = 1u << 1,
    BLUE_INPUT_SPEED = 1u << 2,
    BLUE_INPUT_ATTACK = 1u << 3,
    BLUE_INPUT_USE = 1u << 4,
    // Explicit slow-walk request. Normal movement has neither SPEED nor WALK;
    // Source remains responsible for selecting the actual movement speed.
    // 显式静步请求。普通移动不设置 SPEED/WALK；实际限速仍由 Source 决定。
    BLUE_INPUT_WALK = 1u << 5
};

// Engine 捕获的通用输入快照。独立物理由 VPhysics-Jolt 消费；接入 Source
// 游戏逻辑时仍只能由 Bridge 翻译成 CUserCmd。
// Generic Engine input snapshot. VPhysics-Jolt consumes it in standalone mode;
// Source game integration must still translate it through Bridge into CUserCmd.
struct BlueInputSnapshot
{
    uint32_t size;
    float forwardMove;
    float sideMove;
    float upMove;
    float lookDelta[2];
    float frameDeltaSeconds;
    uint32_t buttons;
    uint64_t sequence;
    int active;
};

// 外部游戏或物理逻辑计算出的通用玩家状态。Source 路径通过 Bridge 回写，
// 独立路径由 VPhysics-Jolt 通过 Engine 提供的回调回写。
// Generic player state computed by game/physics logic. Source writes through
// Bridge; standalone VPhysics-Jolt publishes through Engine-owned callbacks.
struct BluePlayerStateData
{
    uint32_t size;
    float origin[3];
    float velocity[3];
    float viewAngles[3];
    float fov;
    float nearZ;
    float farZ;
    uint64_t simulationTick;
    uint32_t flags;
    int valid;
};

// 由外部游戏模块驱动玩家时，关闭独立玩家步进，保留世界查询与刚体服务。
// External game authority disables standalone player stepping, preserving world/rigid services.
BLUE_API bool BlueEngine_SetExternalPlayerAuthority(uint32_t enabled);

// 地图桥接层解析出的通用出生点，Engine 不关心其原始实体类名。
struct BluePlayerSpawnData
{
    uint32_t size;
    float origin[3];
    float angles[3];
    int valid;
};

// LOD 公共查询结构保持 POD，桥接层和未来 ECS 无需依赖 C++ 容器。
// LOD query structures remain POD so Bridge and future ECS code avoid C++ ABI.
enum { BLUE_LOD_MAX_LEVELS = 8 };

struct BlueLODLevel
{
    float minimumProjectedPixels;
    uint32_t meshSlot;
};

struct BlueLODProfile
{
    uint32_t size;
    BlueLODLevel levels[BLUE_LOD_MAX_LEVELS];
    uint32_t levelCount;
    float cullBelowProjectedPixels;
    float hysteresisRatio;
};

struct BlueLODQuery
{
    uint32_t size;
    uint64_t objectId;
    float cameraPosition[3];
    float objectCenter[3];
    float objectRadius;
    float verticalFovDegrees;
    uint32_t viewportHeight;
};

struct BlueLODResult
{
    uint32_t size;
    uint32_t levelIndex;
    uint32_t meshSlot;
    float distance;
    float projectedDiameterPixels;
    int visible;
    int changed;
};

BLUE_API bool BlueEngine_Init(const BlueEngineConfig* config);
// Call on the host thread before external simulation. Repeated calls before
// Tick are idempotent; Tick also prepares input for legacy/standalone callers.
BLUE_API void BlueEngine_BeginFrame();
BLUE_API void BlueEngine_Tick();
BLUE_API void BlueEngine_RunStandalone();
BLUE_API void BlueEngine_Shutdown();
BLUE_API bool BlueEngine_IsRunning();
// 请求下一帧退出，调用方的菜单回调可以先正常返回。
// Request exit on the next frame, allowing active UI callbacks to return normally.
BLUE_API void BlueEngine_RequestQuit();

BLUE_API void BlueEngine_SetCamera(const BlueCameraData* camera);
BLUE_API bool BlueEngine_GetInputSnapshot(BlueInputSnapshot* snapshot);
BLUE_API void BlueEngine_SetPlayerState(const BluePlayerStateData* state);
BLUE_API void BlueEngine_SetPlayerSpawn(const BluePlayerSpawnData* spawn);

// 由 Engine 调用 VPhysics-Jolt.dll 烘焙当前地图的碰撞世界。调用期间会复制
// 所需数据，返回后调用方仍拥有 mesh/spawn 内存。该函数可能较慢，Launcher
// 可以在工作线程调用，同时主线程继续 BlueEngine_Tick 派发窗口消息。
// Engine calls VPhysics-Jolt.dll to cook the current collision world. Required
// data is copied during the call and remains caller-owned. Cooking may be slow;
// Launcher may call this on a worker while the main thread pumps Engine ticks.
BLUE_API bool BlueEngine_InitializePhysicsWorld(
    const BlueWorldMeshData* mesh,
    const BluePlayerSpawnData* spawn);

BLUE_API bool BlueEngine_SetWorldMesh(const BlueWorldMeshData* mesh);
BLUE_API void BlueEngine_ClearWorldMesh();

BLUE_API bool BlueEngine_ConfigureLOD(uint64_t objectId, const BlueLODProfile* profile);
BLUE_API bool BlueEngine_SelectLOD(const BlueLODQuery* query, BlueLODResult* result);
BLUE_API void BlueEngine_RemoveLOD(uint64_t objectId);

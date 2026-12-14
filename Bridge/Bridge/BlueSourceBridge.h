// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BridgeExport.h"
#include <stdint.h>

namespace BlueSourceBridge
{
    // Bridge boundary / 桥接边界：公开数据只使用定长整数、浮点数和内联数组。
    // Public packets deliberately avoid STL, GLFW, tier0 and compiler-specific
    // class ABI, keeping Source and the standalone Engine independently built.
    // 这里故意不暴露 STL、GLFW、tier0 或编译器特定类 ABI，使 Source 与独立
    // Engine 可以分别编译、分别演进。

    // Bridge-local button mask translated at both ends; it is not Source IN_*
    // or an Engine key-code enum. / 桥内按键掩码，不是 Source IN_* 或 Engine 键码。
    enum MovementButtons : uint32_t
    {
        MoveJump = 1u << 0,
        MoveDuck = 1u << 1,
        MoveSpeed = 1u << 2,
        MoveAttack = 1u << 3,
        MoveUse = 1u << 4,
        // Slow-walk is kept distinct from sprint so Source can apply its
        // authoritative walk/normal/sprint rules. / 静步与冲刺必须是独立位，
        // 这样 Source 才能执行权威的静步/普通/冲刺三档规则。
        MoveWalk = 1u << 5
    };

    // One Engine-captured input sample exported by value to Source. Source owns
    // CUserCmd construction, prediction, collision and final movement authority.
    // Engine 捕获的一份输入快照，以值拷贝方式交给 Source；CUserCmd 构造、
    // 预测、碰撞与最终移动权威始终属于 Source。sequence 用于避免鼠标增量
    // 在同一渲染帧生成的多个 CUserCmd 中重复消费。
    struct MovementInput
    {
        float forwardMove = 0.0f;
        float sideMove = 0.0f;
        float upMove = 0.0f;
        float lookPitchDelta = 0.0f;
        float lookYawDelta = 0.0f;
        float frameDeltaSeconds = 0.0f;
        uint32_t buttons = 0;
        uint64_t sequence = 0;
        bool active = false;
    };

    // Source-authoritative result returned after movement/prediction/collision.
    // This packet owns its values and never retains a Source player pointer.
    // Source 完成移动/预测/碰撞后回传的权威结果；数据包自持值，不保留
    // 任何 Source 玩家对象指针。valid=false 时不向 Engine 提交。
    struct PlayerState
    {
        float origin[3] = { 0, 0, 0 };
        float velocity[3] = { 0, 0, 0 };
        float viewAngles[3] = { 0, 0, 0 };
        float fov = 90.0f;
        uint64_t simulationTick = 0;
        uint32_t flags = 0;
        bool valid = false;
        float nearZ = 0.1f, farZ = 16384.f;
    };

    // Idempotently load Engine.dll, resolve its narrow C ABI, and initialize it.
    // 幂等地加载 Engine.dll、解析窄 C ABI 并初始化。
    BLUE_BRIDGE_API bool Init();
    // Shutdown Engine before unloading the DLL and invalidating export pointers.
    // 先关闭 Engine，再卸载 DLL 并使导出指针失效。
    BLUE_BRIDGE_API void Shutdown();
    // Bridge initialization state only; this is not an Engine liveness probe.
    // 只返回 Bridge 初始化状态，不代替 Engine 存活检查。
    BLUE_BRIDGE_API bool IsInitialized();

    // Accept a BSP path resolved by the Source-side content system. BSP knowledge
    // ends at this bridge: Engine receives only a generic mesh and spawn packet.
    // 接收 Source 侧内容系统解析的 BSP 路径。BSP 知识在此边界终止；Engine
    // 只收到通用网格与出生点数据，不感知 Source/BSP。
    BLUE_BRIDGE_API bool SetMapFromSource(const char* absoluteBspPath);

    // Consume the bootstrap-selected logical map name. The launcher transports
    // it through a process environment slot because Main and client.dll own
    // separate static Bridge instances. Source still observes it only via this
    // Bridge API. / 消费启动器选定的逻辑地图名。Main 与 client.dll 各自拥有
    // 独立静态 Bridge 实例，因此用进程环境槽传输；Source 仍只经此 Bridge API 读取。
    BLUE_BRIDGE_API bool ConsumeStartupMap(char* output, uint32_t capacity);

    // Pull Engine-captured input for Source CUserCmd logic. output is caller-owned
    // and is written only after a valid active snapshot is obtained.
    // 拉取 Engine 捕获的输入供 Source CUserCmd 逻辑使用。output 归调用者所有，
    // 只在取得有效且 active 的快照后写入。
    BLUE_BRIDGE_API bool PullMovementInput(MovementInput* output);

    // 主线程按实际模拟 tick 暂存原始像素；由 SDK 的 ScaleMouse/ApplyMouse 消费一次。
    // Stage raw pixels per simulation tick; the SDK consumes them once through ScaleMouse/ApplyMouse.
    BLUE_BRIDGE_API void StageMouseDelta(float x, float y);
    BLUE_BRIDGE_API bool ConsumeMouseDelta(float* x, float* y);


    // Sole return path for Source-authoritative player state; one Engine tick is
    // issued after submission. / Source 权威玩家状态的唯一回程，提交后 Tick 一次。
    BLUE_BRIDGE_API void PushPlayerStateAndTick(const PlayerState& state);
    // Compatibility helper that synthesizes PlayerState when an integration only
    // has camera data. / 仅有相机数据时合成 PlayerState 的兼容辅助入口。
    BLUE_BRIDGE_API void PushCameraAndTick(
        float ox, float oy, float oz,
        float pitch, float yaw, float roll,
        float fov);

    // Legacy source-compatible spelling; it creates no second data path.
    // 保留旧调用名的源码兼容入口，不引入第二条数据通道。
    BLUE_BRIDGE_API void SetFromSourceView(
        float ox, float oy, float oz,
        float pitch, float yaw, float roll,
        float fov);
}

// cbase.h 必须首先包含，符合游戏 DLL 的编译环境。
// Keep cbase.h first for the game DLL build environment.
#include "cbase.h"
#include "baseanimating.h"

#include "../../../../Bridge/Bridge/BlueSourceEntityPose.h"

// 仅由服务端模拟线程在游戏初始化完成后调用。
// Call on the server simulation thread after game initialization.
extern "C" __declspec(dllexport)
BlueSourcePoseResult __cdecl BlueSourceServer_ReadEntityPose(
    int entityIndex,
    uint32_t serialNumber,
    BlueSourceEntityPose* output)
{
    if (!output ||
        output->size != sizeof(BlueSourceEntityPose) ||
        serialNumber > 0xFFFFu)
    {
        return BlueSourcePoseResult::InvalidArgument;
    }

    if (!engine || !gpGlobals || gpGlobals->maxEntities <= 0)
        return BlueSourcePoseResult::NotReady;

    if (entityIndex < 0 || entityIndex >= gpGlobals->maxEntities)
        return BlueSourcePoseResult::InvalidArgument;

    edict_t* edict = engine->PEntityOfEntIndex(entityIndex);

    if (!edict || edict->IsFree())
        return BlueSourcePoseResult::EntityUnavailable;

    const uint32_t currentSerial =
        static_cast<unsigned short>(
            edict->m_NetworkSerialNumber);

    if (currentSerial != serialNumber)
        return BlueSourcePoseResult::SerialMismatch;

    IServerUnknown* unknown = edict->GetUnknown();

    if (!unknown)
        return BlueSourcePoseResult::EntityUnavailable;

    CBaseEntity* entity = unknown->GetBaseEntity();

    if (!entity)
        return BlueSourcePoseResult::EntityUnavailable;

    // 由游戏代码读取自身类型，不让 Bridge 访问私有布局。
    // Read game-owned types inside the game DLL.
    const Vector origin = entity->GetAbsOrigin();
    const QAngle angles = entity->GetAbsAngles();

    float scale = 1.0f;

    if (CBaseAnimating* animated = entity->GetBaseAnimating())
        scale = animated->GetModelScale();

    BlueSourceEntityPose pose{};
    pose.size = static_cast<uint32_t>(sizeof(pose));
    pose.entityIndex = static_cast<uint32_t>(entityIndex);
    pose.serialNumber = currentSerial;

    pose.origin[0] = origin.x;
    pose.origin[1] = origin.y;
    pose.origin[2] = origin.z;

    pose.angles[0] = angles.x;
    pose.angles[1] = angles.y;
    pose.angles[2] = angles.z;

    pose.modelScale = scale;

    *output = pose;
    return BlueSourcePoseResult::Ok;
}
// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
#include "BlueEngineAPI.h"
#include "BlueEntityAPI.h"

// 通用刚体边界；SDK/Jolt 类型和内存所有权不跨 DLL。
// Generic rigid-body boundary: no SDK/Jolt types or ownership cross DLLs.
using BlueRigidEnvironment = void *;

// 独立的烘焙形状查询扩展；不改变已有刚体函数表的 ABI。
// Independent cooked-shape query extension; keep the existing rigid-body table ABI unchanged.
struct BlueShapeTraceQuery
{
    uint32_t size;
    uint64_t shape;
    float start[3], delta[3], halfExtents[3];
    float position[3], rotation[4];
};
struct BlueShapeTraceHit
{
    uint32_t size, hit, startInside, allInside;
    float fraction, exitFraction, normal[3], point[3];
};
struct BlueRigidShape;
struct BlueShapeTraceAPI
{
    uint32_t size, version;
    BlueEntityResult(__cdecl *Create)(const BlueRigidShape *, uint64_t *);
    BlueEntityResult(__cdecl *Destroy)(uint64_t);
    BlueEntityResult(__cdecl *Cast)(const BlueShapeTraceQuery *, BlueShapeTraceHit *);
};
using BlueShapeTraceGetAPIFn = const BlueShapeTraceAPI *(__cdecl *)(uint32_t, uint32_t);
enum BlueRigidShapeKind : uint32_t
{
    BlueRigidWorld = 0,
    BlueRigidBox = 1,
    BlueRigidSphere = 2,
    BlueRigidHull = 3,
    BlueRigidMesh = 4,
    BlueRigidCompound = 5
};
enum BlueRigidFlags : uint32_t
{
    BlueRigidStatic = 1,
    BlueRigidKinematic = 2,
    BlueRigidGravity = 4,
    BlueRigidCollision = 8,
    BlueRigidMotion = 16,
    BlueRigidSensor = 32
};
enum BlueRigidUpdate : uint32_t
{
    BlueRigidPose = 1,
    BlueRigidVelocity = 2,
    BlueRigidProperties = 4,
    BlueRigidOptions = 8,
    BlueRigidWake = 16,
    BlueRigidSleep = 32,
    BlueRigidInertia = 64
};
struct BlueRigidShape
{
    uint32_t size, kind;
    float mins[3], maxs[3], radius;
    const float *vertices;
    uint32_t vertexCount;
    const uint32_t *indices;
    uint32_t indexCount;
    const BlueRigidShape *children;
    uint32_t childCount;
};
struct BlueRigidBodyState
{
    uint32_t size, flags, active, contents;
    float position[3], rotation[4], velocity[3], angularVelocity[3];
    float mass, inertia[3], center[3], linearDamping, angularDamping, friction, restitution;
};
struct BlueRigidContact
{
    uint64_t first, second;
    float position[3], normal[3], relativeVelocity[3];
    uint64_t token;
    float normalForce, energy, friction;
};
using BlueRigidCollisionFilter = uint32_t(__cdecl *)(void *, uint64_t, uint64_t);
struct BlueVehicleWheel
{
    float position[3], radius, mass, friction, springLength, stiffness, damping, steering, brake, torque;
};
struct BlueVehicleDefinition
{
    uint32_t size, wheelCount, gearCount;
    BlueVehicleWheel wheels[8];
    float horsepower, maxRPM, shiftUpRPM, shiftDownRPM, axleRatio, gears[6];
};
struct BlueVehicleState
{
    uint32_t size, contacts;
    int32_t gear;
    float rpm, speed, steering;
};
struct BlueVehicleWheelState
{
    uint32_t size, contact;
    float position[3], rotation[4], contactPoint[3], steering;
};
struct BlueRigidBodyAPI
{
    uint32_t size, version;
    // Engine 入口接受 nullptr 网格，表示当前已烘焙地图的真实碰撞网格。
    // Engine accepts a null mesh to select the current map's real collision geometry.
    BlueEntityResult(__cdecl *Create)(const BlueWorldMeshData *, BlueRigidEnvironment *);
    BlueEntityResult(__cdecl *Destroy)(BlueRigidEnvironment);
    BlueEntityResult(__cdecl *Gravity)(BlueRigidEnvironment, const float *);
    BlueEntityResult(__cdecl *Step)(BlueRigidEnvironment, float);
    BlueEntityResult(__cdecl *CreateBody)(BlueRigidEnvironment, const BlueRigidShape *,
                                          const BlueRigidBodyState *, uint64_t *);
    BlueEntityResult(__cdecl *DestroyBody)(BlueRigidEnvironment, uint64_t);
    BlueEntityResult(__cdecl *ReadBody)(BlueRigidEnvironment, uint64_t, BlueRigidBodyState *);
    BlueEntityResult(__cdecl *WriteBody)(BlueRigidEnvironment, uint64_t, uint32_t,
                                         const BlueRigidBodyState *);
    BlueEntityResult(__cdecl *Impulse)(BlueRigidEnvironment, uint64_t, const float *, const float *,
                                       const float *);
    BlueEntityResult(__cdecl *Contacts)(BlueRigidEnvironment, BlueRigidContact *, uint32_t, uint32_t *);
    BlueEntityResult(__cdecl *Filter)(BlueRigidEnvironment, BlueRigidCollisionFilter, void *);
    // 对实际浸没体积施加浮力；平面使用 dot(normal,point)=distance。
    // Apply buoyancy to the actual submerged shape, with dot(normal,point)=distance.
    BlueEntityResult(__cdecl *Buoyancy)(BlueRigidEnvironment, uint64_t, const float *, const float *, float,
                                        float, float);
    BlueEntityResult(__cdecl *Move)(BlueRigidEnvironment, uint64_t, const BlueRigidBodyState *, float);
    BlueEntityResult(__cdecl *VehicleCreate)(BlueRigidEnvironment, uint64_t, const BlueVehicleDefinition *,
                                             uint64_t *);
    BlueEntityResult(__cdecl *VehicleDestroy)(BlueRigidEnvironment, uint64_t);
    BlueEntityResult(__cdecl *VehicleInput)(BlueRigidEnvironment, uint64_t, float, float, float, float);
    BlueEntityResult(__cdecl *VehicleRead)(BlueRigidEnvironment, uint64_t, BlueVehicleState *);
    BlueEntityResult(__cdecl *VehicleWheel)(BlueRigidEnvironment, uint64_t, uint32_t,
                                            BlueVehicleWheelState *);
    BlueEntityResult(__cdecl *VehicleTuneWheel)(BlueRigidEnvironment, uint64_t, uint32_t, float, float);
    // 0 清除切向缓存冲量，1 使此接触失效并重新检测。
    // 0 clears cached tangential impulse; 1 invalidates the contact for detection.
    BlueEntityResult(__cdecl *ContactEdit)(BlueRigidEnvironment, uint64_t, uint32_t);
};
using BlueRigidBodyGetAPIFn = const BlueRigidBodyAPI *(__cdecl *)(uint32_t, uint32_t);

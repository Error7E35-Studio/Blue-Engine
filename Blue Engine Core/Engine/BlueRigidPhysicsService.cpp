// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BlueRigidBodyAPI.h"
#include "BlueRigidContactQueryAPI.h"
#include "BlueRigidJointAPI.h"
#include "BlueShapeSweepAPI.h"
#include "BlueRigidPhysicsInternal.h"
#include <mutex>
#include <stdexcept>
#include <vector>
#include <windows.h>
namespace
{
std::mutex cacheMutex;
std::vector<BlueWorldVertex> vertices;
std::vector<uint32_t> indices;
const BlueRigidBodyAPI *Native()
{
    const auto module = GetModuleHandleW(L"VPhysics-Jolt.dll");
    const auto query =
        module ? reinterpret_cast<BlueRigidBodyGetAPIFn>(GetProcAddress(module, "VPhysicsJolt_GetRigidAPI"))
               : nullptr;
    return query ? query(1, sizeof(BlueRigidBodyAPI)) : nullptr;
}
BlueEntityResult __cdecl Create(const BlueWorldMeshData *provided, BlueRigidEnvironment *output)
{
    const auto *api = Native();
    if (!api)
        return BlueEntityResult::NotReady;
    if (provided)
        return api->Create(provided, output);
    std::lock_guard<std::mutex> lock(cacheMutex);
    if (vertices.empty() || indices.empty())
        return BlueEntityResult::NotReady;
    BlueWorldMeshData mesh{};
    mesh.size = sizeof(mesh);
    mesh.vertices = vertices.data();
    mesh.vertexCount = uint32_t(vertices.size());
    mesh.indices = indices.data();
    mesh.indexCount = uint32_t(indices.size());
    // 物理模块返回前复制/烘焙形状，指针不会在 DLL 间转移所有权。
    // Physics copies/cooks before returning; borrowed pointers never transfer ownership.
    return api->Create(&mesh, output);
}
} // namespace
bool BlueRigidInstallWorld(const BlueWorldMeshData *mesh)
{
    if (!mesh || mesh->size != sizeof(*mesh) || !mesh->vertices || !mesh->indices)
        return false;
    try
    {
        std::vector<BlueWorldVertex> nextVertices(mesh->vertices, mesh->vertices + mesh->vertexCount);
        std::vector<uint32_t> nextIndices(mesh->indices, mesh->indices + mesh->indexCount);
        std::lock_guard<std::mutex> lock(cacheMutex);
        vertices.swap(nextVertices);
        indices.swap(nextIndices);
        return true;
    }
    catch (...)
    {
        return false;
    }
}
void BlueRigidClearWorld()
{
    std::lock_guard<std::mutex> lock(cacheMutex);
    vertices.clear();
    indices.clear();
}
extern "C" __declspec(dllexport)
const BlueRigidBodyAPI *__cdecl BlueEngine_GetRigidBodyAPI(uint32_t version, uint32_t size)
{
    if (version != 1 || size != sizeof(BlueRigidBodyAPI))
        return nullptr;
    const auto *native = Native();
    if (!native)
        return nullptr;
    static const BlueRigidBodyAPI api = [&] {
        auto copy = *native;
        copy.Create = Create;
        return copy;
    }();
    return &api;
}
extern "C" __declspec(dllexport)
const BlueRigidContactQueryAPI *__cdecl BlueEngine_GetRigidContactQueryAPI(uint32_t version, uint32_t size)
{
    const auto module = GetModuleHandleW(L"VPhysics-Jolt.dll");
    const auto query = module ? reinterpret_cast<BlueRigidContactQueryGetAPIFn>(
        GetProcAddress(module, "VPhysicsJolt_GetContactQueryAPI")) : nullptr;
    return query ? query(version, size) : nullptr;
}
// 保持 Jolt 对象及碰撞算法在物理 DLL，Engine 只发布自身通用接口。
// Keep Jolt objects/algorithms in the physics DLL; Engine exposes its own generic interface.
extern "C" __declspec(dllexport)
const BlueShapeTraceAPI *__cdecl BlueEngine_GetShapeTraceAPI(uint32_t version, uint32_t size)
{
    const auto module = GetModuleHandleW(L"VPhysics-Jolt.dll");
    const auto query = module ? reinterpret_cast<BlueShapeTraceGetAPIFn>(
        GetProcAddress(module, "VPhysicsJolt_GetShapeTraceAPI")) : nullptr;
    return query ? query(version, size) : nullptr;
}

extern "C" __declspec(dllexport)
const BlueRigidJointAPI *__cdecl BlueEngine_GetRigidJointAPI(uint32_t version, uint32_t size)
{
    const auto module = GetModuleHandleW(L"VPhysics-Jolt.dll");
    const auto query = module ? reinterpret_cast<BlueRigidJointGetAPIFn>(
        GetProcAddress(module, "VPhysicsJolt_GetJointAPI")) : nullptr;
    return query ? query(version, size) : nullptr;
}
extern "C" __declspec(dllexport)
const BlueShapeSupportAPI *__cdecl BlueEngine_GetShapeSupportAPI(uint32_t version,uint32_t size){
    const auto module=GetModuleHandleW(L"VPhysics-Jolt.dll");
    const auto query=module?reinterpret_cast<BlueShapeSupportGetAPIFn>(GetProcAddress(module,"VPhysicsJolt_GetShapeSupportAPI")):nullptr;
    return query?query(version,size):nullptr;
}

extern "C" __declspec(dllexport)
const BlueShapeSweepAPI *__cdecl BlueEngine_GetShapeSweepAPI(uint32_t version,uint32_t size){
    const auto module=GetModuleHandleW(L"VPhysics-Jolt.dll");
    const auto query=module?reinterpret_cast<BlueShapeSweepGetAPIFn>(GetProcAddress(module,"VPhysicsJolt_GetShapeSweepAPI")):nullptr;
    return query?query(version,size):nullptr;
}

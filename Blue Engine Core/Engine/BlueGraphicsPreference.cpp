// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BlueGraphicsPreferenceAPI.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>
namespace {
using R = BlueEntityResult;
R __cdecl Read(const wchar_t* rawPath, uint32_t* backend)
{
    if (!rawPath || !*rawPath || !backend) return R::InvalidArgument;
    try
    {
        const std::filesystem::path path(rawPath);
        std::ifstream file(path);
        if (!file) return std::filesystem::exists(path) ? R::InternalError : R::NotReady;
        std::string magic;
        uint32_t value = 0;
        if (!(file >> magic >> value) || magic != "BlueGraphics1" || (value != 11 && value != 12 && value != 20 && value != 30))
            return R::InvalidArgument;
        *backend = value;
        return R::Ok;
    }
    catch (...) { return R::InternalError; }
}
R __cdecl Write(const wchar_t* rawPath, uint32_t backend)
{
    if (!rawPath || !*rawPath || (backend != 11 && backend != 12 && backend != 20 && backend != 30)) return R::InvalidArgument;
    try
    {
        const std::filesystem::path path(rawPath);
        std::filesystem::create_directories(path.parent_path());
        auto temporary = path;
        temporary += L".tmp";
        std::ofstream file(temporary, std::ios::trunc);
        file << "BlueGraphics1 " << backend << '\n';
        file.close();
        if (file.fail() || !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return R::InternalError;
        return R::Ok;
    }
    catch (...) { return R::InternalError; }
}
const BlueGraphicsPreferenceAPI api{sizeof(api), 1, Read, Write};
}
extern "C" __declspec(dllexport)
const BlueGraphicsPreferenceAPI* __cdecl BlueEngine_GetGraphicsPreferenceAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}

// Preserve Engine.dll's existing hybrid-GPU preference exports after moving
// bgfx's implementation into MaterialSystem_bgfx.dll.
extern "C" {
__declspec(dllexport) uint32_t NvOptimusEnablement = 1;
__declspec(dllexport) uint32_t AmdPowerXpressRequestHighPerformance = 1;
}

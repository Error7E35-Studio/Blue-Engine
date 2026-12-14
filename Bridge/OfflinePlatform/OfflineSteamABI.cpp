// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Legacy DLL import compatibility only. No Steam runtime, identity, authentication,
// callbacks, networking or client discovery is provided by this offline adapter.
#include <cstdint>
#define ABI extern "C" __declspec(dllexport)
ABI unsigned BlueOfflinePlatform_ABIVersion() { return 1; }
ABI bool SteamAPI_InitSafe() { return false; }
ABI bool SteamAPI_Init() { return false; }
ABI bool SteamAPI_IsSteamRunning() { return false; }
ABI void SteamAPI_Shutdown() {}
ABI int SteamAPI_GetHSteamUser() { return 0; }
ABI int SteamAPI_GetHSteamPipe() { return 0; }
ABI int SteamGameServer_GetHSteamUser() { return 0; }
ABI int SteamGameServer_GetHSteamPipe() { return 0; }
ABI void* SteamInternal_CreateInterface(const char*) { return nullptr; }
ABI void* SteamInternal_FindOrCreateUserInterface(int, const char*) { return nullptr; }
ABI void* SteamInternal_FindOrCreateGameServerInterface(int, const char*) { return nullptr; }
ABI void* SteamInternal_ContextInit(void* data) {
    // The published accessor ABI is {initializer, generation, interface/context}.
    // Static contexts are zero-initialized. No online interface is created.
    if (!data) return nullptr;
    auto slots = static_cast<void**>(data);
    slots[2] = nullptr;
    return slots + 2;
}
ABI void SteamAPI_RegisterCallback(void*, int) {}
ABI void SteamAPI_UnregisterCallback(void*) {}
ABI void SteamAPI_RegisterCallResult(void*, std::uint64_t) {}
ABI void SteamAPI_UnregisterCallResult(void*, std::uint64_t) {}
ABI void SteamAPI_SetTryCatchCallbacks(bool) {}
ABI void SteamAPI_RunCallbacks() {}
ABI void SteamGameServer_RunCallbacks() {}
ABI void SteamAPI_WriteMiniDump(unsigned, void*, unsigned) {}
#include <windows.h>
#include <cstring>
#include <cstdio>
namespace {
HANDLE WINAPI LocalMenuMutex(LPSECURITY_ATTRIBUTES attributes, BOOL owner, LPCSTR name) {
    if (name && (!std::strcmp(name, "ValvePlatformUIMutex") || !std::strcmp(name, "ValvePlatformWaitMutex"))) {
        char localName[128]{};
        std::snprintf(localName, sizeof(localName), "BlueEngine.LocalMenu.%lu.%s", GetCurrentProcessId(), name);
        return CreateMutexA(attributes, owner, localName);
    }
    return CreateMutexA(attributes, owner, name);
}
}
ABI bool BlueOfflinePlatform_ConfigureLegacyUI(void* image) {
    if (!image) return false;
    auto base = static_cast<unsigned char*>(image);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) return false;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;
    const auto bytes = nt->OptionalHeader.SizeOfImage;
    const auto directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!directory.VirtualAddress || directory.VirtualAddress >= bytes || directory.Size > bytes-directory.VirtualAddress) return false;
    auto imports = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress);
    for (unsigned i=0; (i+1)*sizeof(*imports)<=directory.Size && imports[i].Name; ++i) {
        if (!imports[i].OriginalFirstThunk || !imports[i].FirstThunk) continue;
        const auto names = imports[i].OriginalFirstThunk, addresses = imports[i].FirstThunk;
        for (unsigned n=0; names + (std::uint64_t(n)+1)*sizeof(IMAGE_THUNK_DATA64)<=bytes && addresses + (std::uint64_t(n)+1)*sizeof(IMAGE_THUNK_DATA64)<=bytes; ++n) {
            auto thunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(base+names)+n;
            if (!thunk->u1.AddressOfData) break;
            if (IMAGE_SNAP_BY_ORDINAL64(thunk->u1.Ordinal)) continue;
            const auto rva = thunk->u1.AddressOfData;
            if (rva+sizeof(IMAGE_IMPORT_BY_NAME)>bytes) return false;
            auto symbol = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base+rva);
            const auto length = bytes-rva-2;
            if (!std::memchr(symbol->Name, 0, length)) return false;
            if (std::strcmp(reinterpret_cast<const char*>(symbol->Name), "CreateMutexA")) continue;
            auto address = reinterpret_cast<IMAGE_THUNK_DATA64*>(base+addresses)+n;
            DWORD protect=0;
            if (!VirtualProtect(&address->u1.Function,sizeof(address->u1.Function),PAGE_READWRITE,&protect)) return false;
            InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&address->u1.Function),reinterpret_cast<void*>(&LocalMenuMutex));
            DWORD ignored=0;
            return VirtualProtect(&address->u1.Function,sizeof(address->u1.Function),protect,&ignored)!=FALSE;
        }
    }
    return false;
}

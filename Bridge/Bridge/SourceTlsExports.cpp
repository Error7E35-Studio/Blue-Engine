// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "BridgeExport.h"
#include "BlueTier0Binding.h"
#include "../../Blue Engine Core/tier0/BlueTlsAPI.h"

#include <cstdint>

namespace
{
    const BlueTlsAPI& TlsAPI()
    {
        static const BlueTlsAPI* api = []() -> const BlueTlsAPI*
            {
                HMODULE module = nullptr;

                if (!GetModuleHandleExW(0, L"tier0.dll", &module))
                {
                    BlueTier0Binding::Fail(
                        "Blue tier0.dll is not loaded for TLS services.");
                }

                const auto query = reinterpret_cast<BlueTlsGetAPIFn>(
                    GetProcAddress(module, "BlueTls_GetAPI"));

                if (!query)
                {
                    BlueTier0Binding::Fail(
                        "Loaded tier0.dll does not export BlueTls_GetAPI.");
                }

                const BlueTlsAPI* result = query(
                    1u,
                    static_cast<uint32_t>(sizeof(BlueTlsAPI)));

                if (!result ||
                    result->version != 1u ||
                    result->size != sizeof(BlueTlsAPI) ||
                    !result->Allocate ||
                    !result->Release ||
                    !result->Read ||
                    !result->Write)
                {
                    BlueTier0Binding::Fail(
                        "Blue TLS API is incompatible.");
                }

                // 保留模块引用，保证对象析构时仍可释放 TLS 槽位。
                // Retain the module reference so destructors can release TLS slots.
                return result;
            }();

        return *api;
    }
}

// Windows/MSVC 的 Source ABI 适配声明。
// Windows/MSVC Source ABI adapter declaration.
//
// 布局与当前 SDK 一致：无虚表，仅一个 uint32_t 成员。
// Matches the current SDK layout: no vtable, one uint32_t member.
//
// 此声明仅留在本适配文件，不加入 Blue 的公共头文件。
// Keep this declaration local to the adapter, outside Blue public headers.
class BLUE_BRIDGE_API CThreadLocalBase
{
public:
    CThreadLocalBase();
    ~CThreadLocalBase();

    void* Get() const;
    void Set(void* value);

private:
    uint32_t m_index;
};

static_assert(
    sizeof(CThreadLocalBase) == sizeof(uint32_t),
    "Source TLS object layout mismatch.");

static_assert(
    alignof(CThreadLocalBase) == alignof(uint32_t),
    "Source TLS object alignment mismatch.");

CThreadLocalBase::CThreadLocalBase()
    : m_index(UINT32_MAX)
{
    if (!TlsAPI().Allocate(&m_index))
    {
        BlueTier0Binding::Fail(
            "Unable to allocate a Blue TLS slot for Source.");
    }
}

CThreadLocalBase::~CThreadLocalBase()
{
    // 调用方必须先停止所有仍在访问此对象的线程。
    // The caller must stop all threads accessing this object first.
    if (m_index != UINT32_MAX)
    {
        if (!TlsAPI().Release(m_index))
        {
            BlueTier0Binding::Fail(
                "Unable to release a Blue TLS slot for Source.");
        }

        m_index = UINT32_MAX;
    }
}

void* CThreadLocalBase::Get() const
{
    void* value = nullptr;

    if (!TlsAPI().Read(m_index, &value))
    {
        BlueTier0Binding::Fail(
            "Unable to read a Blue TLS slot for Source.");
    }

    return value;
}

void CThreadLocalBase::Set(void* value)
{
    if (!TlsAPI().Write(m_index, value))
    {
        BlueTier0Binding::Fail(
            "Unable to write a Blue TLS slot for Source.");
    }
}
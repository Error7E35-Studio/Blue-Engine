// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#ifdef _UNICODE
#undef _UNICODE
#endif

#ifdef UNICODE
#undef UNICODE
#endif

#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif

#if defined(_M_X64)
#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif
#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif
#endif

#include "BridgeExport.h"
#include "BlueTier0Binding.h"

#include <mutex>
#include <vector>

#include "ivoiceserver.h"

extern "C" BLUE_BRIDGE_API uint32_t __cdecl
BlueBridge_RegisterSourceTestInterface(
    const char* version,
    void* object);

void BlueBridge_UnregisterSourceTestInterface(
    const char* version,
    void* object);

namespace
{
    class VoiceRouting final : public IVoiceServer
    {
    public:
        bool Configure(int maxClients)
        {
            // 当前策略实现支持至多 256 个客户端。
            // The routing policy supports up to 256 clients.
            if (maxClients < 1 || maxClients > 256)
                return false;

            std::lock_guard<std::mutex> lock(m_mutex);

            if (m_maxClients != 0)
                return m_maxClients == maxClients;

            try
            {
                const size_t count =
                    static_cast<size_t>(maxClients) * maxClients;

                std::vector<unsigned char> listening(count, 0);
                std::vector<unsigned char> proximity(count, 0);

                m_listening.swap(listening);
                m_proximity.swap(proximity);
                m_maxClients = maxClients;

                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        bool GetClientListening(int receiver, int sender) override
        {
            std::lock_guard<std::mutex> lock(m_mutex);

            if (!Valid(receiver, sender))
                return false;

            return m_listening[Index(receiver, sender)] != 0;
        }

        bool SetClientListening(
            int receiver,
            int sender,
            bool listen) override
        {
            std::lock_guard<std::mutex> lock(m_mutex);

            if (!Valid(receiver, sender))
                return false;

            m_listening[Index(receiver, sender)] = listen ? 1 : 0;
            return true;
        }

        bool SetClientProximity(
            int receiver,
            int sender,
            bool useProximity) override
        {
            std::lock_guard<std::mutex> lock(m_mutex);

            if (!Valid(receiver, sender))
                return false;

            m_proximity[Index(receiver, sender)] =
                useProximity ? 1 : 0;

            return true;
        }

        // 后续声音/网络适配器读取路由策略。
        // Read policy for later audio/network delivery integration.
        bool ReadPolicy(
            int receiver,
            int sender,
            bool& listen,
            bool& proximity)
        {
            listen = false;
            proximity = false;

            std::lock_guard<std::mutex> lock(m_mutex);

            if (!Valid(receiver, sender))
                return false;

            const size_t index = Index(receiver, sender);

            listen = m_listening[index] != 0;
            proximity = m_proximity[index] != 0;

            return true;
        }

        // 玩家槽位重用前必须清除原玩家的收发关系。
        // Clear both directions before reusing a client slot.
        void ClearClient(int client)
        {
            std::lock_guard<std::mutex> lock(m_mutex);

            if (client < 0 || client >= m_maxClients)
                return;

            for (int other = 0; other < m_maxClients; ++other)
            {
                m_listening[Index(client, other)] = 0;
                m_listening[Index(other, client)] = 0;

                m_proximity[Index(client, other)] = 0;
                m_proximity[Index(other, client)] = 0;
            }
        }

        void Reset()
        {
            std::lock_guard<std::mutex> lock(m_mutex);

            m_listening.clear();
            m_proximity.clear();
            m_maxClients = 0;
        }

    private:
        bool Valid(int receiver, int sender) const noexcept
        {
            return receiver >= 0 &&
                sender >= 0 &&
                receiver < m_maxClients &&
                sender < m_maxClients;
        }

        size_t Index(int receiver, int sender) const noexcept
        {
            return static_cast<size_t>(receiver) *
                static_cast<size_t>(m_maxClients) +
                static_cast<size_t>(sender);
        }

        std::mutex m_mutex;
        std::vector<unsigned char> m_listening;
        std::vector<unsigned char> m_proximity;

        int m_maxClients = 0;
    };

    VoiceRouting g_voice;
    bool g_registered = false;
}

// 生命周期操作由宿主线程串行调用。
// Serialize lifecycle operations on the host thread.
bool BlueBridge_InitializeVoiceProvider(int maxClients)
{
    if (g_registered)
        return g_voice.Configure(maxClients);

    if (!g_voice.Configure(maxClients))
        return false;

    if (BlueBridge_RegisterSourceTestInterface(
        INTERFACEVERSION_VOICESERVER,
        &g_voice) != 1u)
    {
        g_voice.Reset();
        return false;
    }

    g_registered = true;

    BlueTier0Binding::Get().WriteText(
        BlueTier0LogLevel::Info,
        "SourceVoice",
        "VoiceServer002 routing policy initialized and registered.");

    return true;
}

void BlueBridge_ShutdownVoiceProvider()
{
    if (g_registered)
    {
        BlueBridge_UnregisterSourceTestInterface(
            INTERFACEVERSION_VOICESERVER,
            &g_voice);

        g_registered = false;
    }

    g_voice.Reset();
}

// SDK 的语音索引是“玩家实体索引 - 1”，从 0 开始。
// Voice client indices are player entity indices minus one.
void BlueBridge_ClearVoiceClient(int clientIndex)
{
    g_voice.ClearClient(clientIndex);
}

bool BlueBridge_ReadVoicePolicy(
    int receiver,
    int sender,
    bool* listen,
    bool* proximity)
{
    if (!listen || !proximity)
        return false;

    return g_voice.ReadPolicy(
        receiver, sender, *listen, *proximity);
}
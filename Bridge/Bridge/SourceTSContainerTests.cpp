// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source SDK 使用窄字符 ABI。
// Use the Source SDK's narrow-character ABI.
#ifdef _UNICODE
#undef _UNICODE
#endif

#ifdef UNICODE
#undef UNICODE
#endif

#if !defined(_MSC_VER) || !defined(_M_X64) || defined(_DEBUG)
#error Build this file with MSVC-compatible Release x64.
#endif

#ifndef COMPILER_MSVC
#define COMPILER_MSVC 1
#endif

#ifndef COMPILER_MSVC64
#define COMPILER_MSVC64 1
#endif

#ifndef PLATFORM_64BITS
#define PLATFORM_64BITS 1
#endif

#include "BridgeExport.h"
#include "BlueTier0Binding.h"

#include <atomic>
#include <thread>
#include <vector>

// 先加载标准库，再加载 SDK 中可能定义宏的头文件。
// Include the standard library before SDK macro definitions.
#pragma push_macro("TIER0_DLL_EXPORT")

#ifndef TIER0_DLL_EXPORT
#define TIER0_DLL_EXPORT
#endif

#include "tier0/platform.h"

// 不批量导出 SDK 线程类。
// Do not export all SDK thread classes.
#undef PLATFORM_CLASS
#define PLATFORM_CLASS

#include "tier0/tslist.h"

#pragma pop_macro("TIER0_DLL_EXPORT")

namespace
{
    // 即便线程创建中途抛出异常，也必须等待已创建线程结束。
// Join already-created threads even if later creation throws.
    struct JoinThreads
    {
        std::vector<std::thread>& threads;

        ~JoinThreads()
        {
            for (std::thread& thread : threads)
            {
                if (thread.joinable())
                    thread.join();
            }
        }
    };

    bool ValidArguments(int count, int repetitions)
    {
        // 限制诊断命令的资源消耗；超出范围明确返回失败。
        // Bound diagnostic resource usage and reject excessive requests.
        return count >= 0 &&
            count <= 1000000 &&
            repetitions > 0 &&
            repetitions <= 100 &&
            static_cast<long long>(count) * repetitions <= 10000000;
    }

    template <typename Container>
    bool RunContainerTests(
        int count,
        int repetitions,
        bool fifo)
    {
        if (!ValidArguments(count, repetitions))
            return false;

        for (int pass = 0; pass < repetitions; ++pass)
        {
            Container container;
            int value = -1;

            if (container.PopItem(&value))
                return false;

            // 单线程验证 FIFO/LIFO 顺序和空状态。
            // Verify FIFO/LIFO ordering and empty state.
            for (int i = 0; i < count; ++i)
                container.PushItem(i);

            for (int i = 0; i < count; ++i)
            {
                if (!container.PopItem(&value))
                    return false;

                const int expected = fifo ? i : count - 1 - i;
                if (value != expected)
                    return false;
            }

            if (container.PopItem(&value))
                return false;

            // 多生产者并发插入，每个值必须恰好出现一次。
            // Concurrent producers must insert each value exactly once.
            std::atomic<bool> producerFailed{ false };
            std::vector<std::thread> producers;
            producers.reserve(4);

            {
                JoinThreads join{ producers };

                for (int worker = 0; worker < 4; ++worker)
                {
                    producers.emplace_back([&, worker]()
                        {
                            try
                            {
                                for (int i = worker; i < count; i += 4)
                                    container.PushItem(i);
                            }
                            catch (...)
                            {
                                producerFailed.store(
                                    true, std::memory_order_relaxed);
                            }
                        });
                }
            }

            if (producerFailed.load(std::memory_order_relaxed))
                return false;

            std::vector<unsigned char> seen(
                static_cast<size_t>(count), 0);

            for (int i = 0; i < count; ++i)
            {
                if (!container.PopItem(&value))
                    return false;

                if (value < 0 || value >= count)
                    return false;

                unsigned char& visited =
                    seen[static_cast<size_t>(value)];

                if (visited)
                    return false;

                visited = 1;
            }

            if (container.PopItem(&value))
                return false;
        }

        return true;
    }

    void Report(const char* name, bool passed)
    {
        BlueTier0Binding::Get().WriteText(
            passed
            ? BlueTier0LogLevel::Info
            : BlueTier0LogLevel::Warning,
            name,
            passed
            ? "Container ordering and concurrent-producer tests passed."
            : "Container tests failed or arguments were rejected.");
    }
}

extern "C" BLUE_BRIDGE_API
bool __cdecl RunTSListTests(int count, int repetitions)
{
    bool passed = false;

    try
    {
        passed = RunContainerTests<CTSList<int>>(
            count, repetitions, false);
    }
    catch (...)
    {
        passed = false;
    }

    Report("RunTSListTests", passed);
    return passed;
}

extern "C" BLUE_BRIDGE_API
bool __cdecl RunTSQueueTests(int count, int repetitions)
{
    bool passed = false;

    try
    {
        passed = RunContainerTests<CTSQueue<int>>(
            count, repetitions, true);
    }
    catch (...)
    {
        passed = false;
    }

    Report("RunTSQueueTests", passed);
    return passed;
}
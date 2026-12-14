// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <thread>
#include <vector>

// DX12 调试信息采集器。
// 独立线程采集验证消息和设备移除信息，不执行任何绘制命令。
// DX12 diagnostic collector.
// A separate thread records validation and device-removal information.
class Dx12Diagnostics
{
public:
    Dx12Diagnostics() = default;

    ~Dx12Diagnostics()
    {
        Stop();
    }

    Dx12Diagnostics(const Dx12Diagnostics&) = delete;
    Dx12Diagnostics& operator=(const Dx12Diagnostics&) = delete;

    bool Start(
        ID3D12Device* device,
        const std::filesystem::path& logPath)
    {
        Stop();

        if (!device)
            return false;

        std::error_code directoryError;
        std::filesystem::create_directories(
            logPath.parent_path(), directoryError);

        if (directoryError)
            return false;

        m_log.open(logPath, std::ios::out | std::ios::trunc);

        if (!m_log.is_open())
            return false;

        // 每次输出立即刷新，尽量保留进程异常退出前的信息。
        // Flush each insertion to preserve messages before abnormal termination.
        m_log << std::unitbuf;

        // 持有设备引用，直到诊断线程停止。
        // Retain the device until the diagnostic thread has stopped.
        m_device = device;
        m_device.As(&m_queue);

        m_log << "[DX12] Diagnostic session started\n";

        if (m_queue)
        {
            // bgfx 可能安装过滤器，隐藏 EXECUTION 类别错误。
            // 诊断期间移除顶部过滤器中的规则，读取完整消息。
            // Remove active filter rules that may hide execution errors.
            m_queue->ClearStorageFilter();
            m_queue->ClearRetrievalFilter();

            // 避免调试器先停在断点，影响日志线程采集。
            // Keep validation messages available without debugger breaks.
            m_queue->SetBreakOnSeverity(
                D3D12_MESSAGE_SEVERITY_CORRUPTION, FALSE);
            m_queue->SetBreakOnSeverity(
                D3D12_MESSAGE_SEVERITY_ERROR, FALSE);

            m_log << "[DX12] InfoQueue available\n";
        }
        else
        {
            m_log << "[DX12] InfoQueue unavailable\n";
        }

        m_stop.store(false);

        try
        {
            m_thread = std::thread([this]()
                {
                    try
                    {
                        Run();
                    }
                    catch (const std::exception& e)
                    {
                        m_log << "[DX12] Diagnostic exception: "
                            << e.what() << '\n';
                    }
                });
        }
        catch (...)
        {
            Stop();
            return false;
        }

        return true;
    }

    void Stop()
    {
        m_stop.store(true);

        if (m_thread.joinable())
            m_thread.join();

        m_queue.Reset();
        m_device.Reset();

        if (m_log.is_open())
        {
            m_log << "[DX12] Diagnostic session stopped\n";
            m_log.close();
        }
    }

private:
    void Run()
    {
        while (!m_stop.load())
        {
            ReadMessages();

            const HRESULT reason = m_device->GetDeviceRemovedReason();

            if (FAILED(reason))
            {
                m_log << "[DX12] DeviceRemovedReason=0x"
                    << std::hex
                    << static_cast<unsigned long>(reason)
                    << std::dec << '\n';

                ReadMessages();
                ReadDred();
                return;
            }

            std::this_thread::sleep_for(
                std::chrono::milliseconds(10));
        }

        ReadMessages();
    }

    void ReadMessages()
    {
        if (!m_queue)
            return;

        const UINT64 count =
            m_queue->GetNumStoredMessagesAllowedByRetrievalFilter();

        // 限制单次处理量，避免错误消息洪水阻塞设备状态检查。
        // Bound each batch so message floods cannot starve device checks.
        const UINT64 limit = count < 256 ? count : 256;

        for (UINT64 index = 0; index < limit; ++index)
        {
            SIZE_T byteCount = 0;

            if (FAILED(m_queue->GetMessage(
                index, nullptr, &byteCount)))
            {
                continue;
            }

            if (byteCount < sizeof(D3D12_MESSAGE) ||
                byteCount > 1024 * 1024)
            {
                continue;
            }

            std::vector<unsigned char> storage(byteCount);
            auto* message =
                reinterpret_cast<D3D12_MESSAGE*>(storage.data());

            if (FAILED(m_queue->GetMessage(
                index, message, &byteCount)))
            {
                continue;
            }

            m_log << "[D3D12] severity="
                << static_cast<unsigned>(message->Severity)
                << " id="
                << static_cast<unsigned>(message->ID)
                << '\n';

            if (message->pDescription &&
                message->DescriptionByteLength > 0)
            {
                SIZE_T length = message->DescriptionByteLength;

                if (message->pDescription[length - 1] == '\0')
                    --length;

                m_log.write(
                    message->pDescription,
                    static_cast<std::streamsize>(length));

                m_log << '\n';
            }
        }

        if (count > limit)
        {
            m_log << "[DX12] Message batch truncated: "
                << count << " messages\n";
        }

        if (count != 0)
            m_queue->ClearStoredMessages();
    }

    void ReadDred()
    {
        Microsoft::WRL::ComPtr<
            ID3D12DeviceRemovedExtendedData> dred;

        const HRESULT query = m_device.As(&dred);

        if (FAILED(query))
        {
            m_log << "[DRED] Interface unavailable: 0x"
                << std::hex
                << static_cast<unsigned long>(query)
                << std::dec << '\n';
            return;
        }

        D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT breadcrumbs{};
        const HRESULT breadcrumbResult =
            dred->GetAutoBreadcrumbsOutput(&breadcrumbs);

        m_log << "[DRED] Breadcrumb query=0x"
            << std::hex
            << static_cast<unsigned long>(breadcrumbResult)
            << std::dec << '\n';

        if (SUCCEEDED(breadcrumbResult))
        {
            const auto* node = breadcrumbs.pHeadAutoBreadcrumbNode;

            if (!node)
                m_log << "[DRED] No breadcrumb nodes\n";

            // 设置节点上限，避免损坏的链表无限遍历。
            // Bound traversal of diagnostic nodes.
            for (unsigned index = 0;
                node && index < 128;
                ++index, node = node->pNext)
            {
                UINT completed = node->pLastBreadcrumbValue
                    ? *node->pLastBreadcrumbValue
                    : 0;

                if (completed > node->BreadcrumbCount)
                    completed = node->BreadcrumbCount;

                m_log << "[DRED] CommandList="
                    << (node->pCommandListDebugNameA
                        ? node->pCommandListDebugNameA
                        : "(unnamed)")
                    << " completed=" << completed
                    << "/" << node->BreadcrumbCount
                    << '\n';

                if (!node->pCommandHistory)
                    continue;

                // 记录完成位置附近的命令编号。
                // 这些记录用于缩小范围，不能单独证明哪条命令有错。
                // Record operations around the completion marker.
                // Breadcrumb position alone does not prove the faulty command.
                const UINT begin = completed > 4 ? completed - 4 : 0;
                const UINT remaining = node->BreadcrumbCount - completed;
                const UINT end = completed +
                    (remaining < 4 ? remaining : 4);

                for (UINT command = begin; command < end; ++command)
                {
                    m_log << "  operation[" << command << "]="
                        << static_cast<unsigned>(
                            node->pCommandHistory[command])
                        << (command < completed
                            ? " completed\n"
                            : " pending\n");
                }
            }
        }

        D3D12_DRED_PAGE_FAULT_OUTPUT pageFault{};
        const HRESULT pageResult =
            dred->GetPageFaultAllocationOutput(&pageFault);

        m_log << "[DRED] PageFault query=0x"
            << std::hex
            << static_cast<unsigned long>(pageResult);

        if (SUCCEEDED(pageResult))
            m_log << " address=0x" << pageFault.PageFaultVA;

        m_log << std::dec << '\n';
    }

private:
    Microsoft::WRL::ComPtr<ID3D12Device> m_device;
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> m_queue;

    std::ofstream m_log;
    std::atomic<bool> m_stop{ true };
    std::thread m_thread;
};
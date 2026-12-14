// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

#include <cstdint>

struct BlueCpuSnapshot
{
    char vendor[16];
    char brand[64];

    uint32_t logicalProcessors;
    uint32_t physicalCores;

    uint32_t signature;
    uint32_t basicEcx;
    uint32_t basicEdx;
    uint32_t extendedEcx;
    uint32_t extendedEdx;

    uint32_t avxUsable;
};

struct BlueCpuFrequencySnapshot
{
    double timestampSeconds;
    float gigahertz;
    float percentage;
    float lowestPercentage;
};

struct BlueCpuInfoAPI
{
    uint32_t size;
    uint32_t version;

    uint32_t(__cdecl* QueryCpu)(BlueCpuSnapshot* output);

    // 读取 Windows 报告的频率；内部最多每秒查询一次。
    // Read OS-reported frequency, querying at most once per second.
    uint32_t(__cdecl* QueryFrequency)(
        BlueCpuFrequencySnapshot* output);
};

using BlueCpuInfoGetAPIFn =
const BlueCpuInfoAPI* (__cdecl*)(uint32_t, uint32_t);
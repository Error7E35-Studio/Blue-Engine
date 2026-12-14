// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#include "IArchitectureFactory.h"

#include <cstdio>
#include <cstring>

namespace
{
    constexpr size_t ElementCount = 19;

    bool Verify(const Blue::Architecture::ISIMD& simd)
    {
        alignas(64) float left[ElementCount]{};
        alignas(64) float right[ElementCount]{};
        alignas(64) float addend[ElementCount]{};
        alignas(64) float result[ElementCount]{};

        for (size_t index = 0; index < ElementCount; ++index)
        {
            left[index] = static_cast<float>(index + 1);
            right[index] = 2.0f;
            addend[index] = 1.0f;
        }

        simd.AddFloat32(result, left, right, ElementCount);
        for (size_t index = 0; index < ElementCount; ++index)
            if (result[index] != left[index] + right[index]) return false;

        simd.MultiplyFloat32(result, left, right, ElementCount);
        for (size_t index = 0; index < ElementCount; ++index)
            if (result[index] != left[index] * right[index]) return false;

        simd.FusedMultiplyAddFloat32(
            result, left, right, addend, ElementCount);
        for (size_t index = 0; index < ElementCount; ++index)
            if (result[index] != left[index] * right[index] + addend[index])
                return false;

        return true;
    }
}

int main(int argc, char** argv)
{
    if (BlueArchitecture_GetInterfaceVersion() !=
        Blue::Architecture::InterfaceVersion)
    {
        std::fputs("IArchitecture ABI version mismatch\n", stderr);
        return 1;
    }

    if (!Blue::Architecture::Initialize())
    {
        std::fputs("IArchitecture initialization failed\n", stderr);
        return 2;
    }

    const Blue::Architecture::ISIMD* simd =
        Blue::Architecture::GetDefaultSIMD();
    if (!simd)
    {
        std::fputs("No SIMD backend was published\n", stderr);
        return 3;
    }

    if (argc > 1 && std::strcmp(argv[1], simd->GetName()) != 0)
    {
        std::fprintf(stderr, "Expected backend '%s', selected '%s'\n",
            argv[1], simd->GetName());
        return 4;
    }

    if (!Verify(*simd))
    {
        std::fprintf(stderr, "%s failed the 19-element SIMD test\n",
            simd->GetName());
        return 5;
    }

    std::printf("SIMD backend: %s, Float32 lanes: %u\n",
        simd->GetName(), simd->GetFloat32LaneCount());
    Blue::Architecture::Shutdown();
    return 0;
}

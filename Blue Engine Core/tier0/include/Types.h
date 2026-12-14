// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once


#include <cstddef>
#include <cstdint>

namespace Blue
{
    // 固定位宽别名用于序列化、桥接 ABI 和平台无关数据结构。
    // Fixed-width aliases are used by serialization, bridge ABIs, and portable data.
    using int8 = int8_t;
    using int16 = int16_t;
    using int32 = int32_t;
    using int64 = int64_t;
    using uint8 = uint8_t;
    using uint16 = uint16_t;
    using uint32 = uint32_t;
    using uint64 = uint64_t;
    using usize = size_t;

    // 二进制容量换算。函数为 constexpr，可安全用于数组大小等编译期表达式。
    // Binary-size conversion helpers. constexpr keeps them usable in compile-time
    // expressions such as buffer capacities.
    constexpr uint64 KiB(uint64 value) { return value * 1024ULL; }
    constexpr uint64 MiB(uint64 value) { return KiB(value) * 1024ULL; }
    constexpr uint64 GiB(uint64 value) { return MiB(value) * 1024ULL; }

    // 供互斥量、句柄等拥有唯一所有权的类型私有继承。
    // Base for uniquely owned resources such as mutexes and native handles.
    // 析构受保护且非虚；该类型只作为实现辅助基类，不应经其指针删除派生类。
    // Its destructor is protected and non-virtual: this is an implementation helper,
    // never a polymorphic deletion interface.
    class NonCopyable
    {
    protected:
        constexpr NonCopyable() = default;
        ~NonCopyable() = default;
        NonCopyable(const NonCopyable&) = delete;
        NonCopyable& operator=(const NonCopyable&) = delete;
    };
}

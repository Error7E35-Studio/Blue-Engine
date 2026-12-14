// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 内容桥接会写入 Launcher 的字符串和容器；两端必须使用同一分配器。
// Content adapters populate host containers, so both modules use the same allocator.
#include "../tier0/BlueSharedNew.inl"

// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once
// Internal fixed storage: no logger callbacks, allocations or blocking locks at a fault.
namespace BlueCrashLog {
void Record(const char* text);
void Freeze();
const char* Frozen();
}

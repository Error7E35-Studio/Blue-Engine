// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once


#include "Platform.h"

namespace Blue::Debug
{
    // 断言的统一出口：负责日志、调试器通知以及 fatal 情况的终止策略。
    // Central assertion sink responsible for logging, debugger notification, and
    // termination policy when fatal is true. Input strings are borrowed, not owned.
    BLUE_TIER0_API void ReportAssertion(const char* expression, const char* message,
        const char* file, int line, const char* function, bool fatal);
}

#if defined(NDEBUG)
// Release 中 ASSERT 不求值；有副作用且必须执行的检查应使用 BLUE_VERIFY。
// ASSERT is not evaluated in Release; use BLUE_VERIFY for checks with required side effects.
#define BLUE_ASSERT(expression) ((void)0)
#define BLUE_ASSERT_MSG(expression, message) ((void)0)
#else
#define BLUE_ASSERT(expression) ((expression) ? (void)0 : ::Blue::Debug::ReportAssertion(#expression, nullptr, __FILE__, __LINE__, __FUNCTION__, false))
#define BLUE_ASSERT_MSG(expression, message) ((expression) ? (void)0 : ::Blue::Debug::ReportAssertion(#expression, message, __FILE__, __LINE__, __FUNCTION__, false))
#endif

// VERIFY 在所有配置中求值并返回布尔结果；UNREACHABLE 总是按致命断言报告。
// VERIFY evaluates in every configuration and returns bool; UNREACHABLE always reports fatal.
#define BLUE_VERIFY(expression) ((expression) ? true : (::Blue::Debug::ReportAssertion(#expression, nullptr, __FILE__, __LINE__, __FUNCTION__, false), false))
#define BLUE_UNREACHABLE(message) ::Blue::Debug::ReportAssertion("unreachable", message, __FILE__, __LINE__, __FUNCTION__, true)

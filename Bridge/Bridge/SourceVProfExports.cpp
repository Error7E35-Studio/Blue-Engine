// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Source 的 VProf 接口使用窄字符 ABI。
// 必须在包含任何头文件之前关闭本编译单元的 Unicode 宏。
// Source VProf uses the narrow-character ABI.
// Disable Unicode macros before including any headers in this translation unit.
#ifdef _UNICODE
#undef _UNICODE
#endif

#ifdef UNICODE
#undef UNICODE
#endif
#if !defined(_MSC_VER) || !defined(_M_X64)
#error This VProf adapter requires Windows x64 with MSVC compatibility.
#endif

// 当前适配器面向 Windows x64 Release。
// Unicode 字符集不影响此处 SDK 明确声明的 const char* 接口。
// This adapter targets Windows x64 Release.
// Unicode does not change the SDK's explicit const char* interfaces.
#if defined(_X360)
#error This VProf adapter does not support Xbox 360.
#endif

#if defined(_DEBUG)
#error Build this VProf adapter with the Release x64 configuration.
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

#include <algorithm>
#include <cstring>
#include <mutex>
#include <new>
#include <cstdio>
#include <vector>

// 先读取基础接口，不把线程类整体重新导出。
// Read foundational interfaces before enabling VProf class exports.
// 这些 Source 兼容入口由当前 Bridge DLL 提供。
// 声明为导出，避免将 Bridge 自己的实现声明为 dllimport。
// These Source-compatible entry points are provided by this Bridge DLL.
#pragma push_macro("TIER0_DLL_EXPORT")
#ifndef TIER0_DLL_EXPORT
#define TIER0_DLL_EXPORT
#endif

#include "tier0/platform.h"

#pragma pop_macro("TIER0_DLL_EXPORT")

// platform.h 已确定 PLATFORM_INTERFACE 为导出声明。
// 保留函数和时钟变量的导出声明，但不在此处批量导出线程类。
// Keep function/data exports without exporting all SDK thread classes here.
#undef PLATFORM_CLASS
#define PLATFORM_CLASS

#include "tier0/basetypes.h"
#include "tier0/dbg.h"
#include "tier0/threadtools.h"

// 只让随后读取的 VProf 类和全局对象使用导出声明。
// Export the subsequently included VProf classes and globals.
#undef DBG_CLASS
#undef DBG_INTERFACE
#define DBG_CLASS __declspec(dllexport)
#define DBG_INTERFACE extern "C" __declspec(dllexport)

// 当前没有 RAD Telemetry 后端。
// RAD Telemetry capture is not available in this build.
#ifdef RAD_TELEMETRY_ENABLED
#error Build this adapter without RAD_TELEMETRY_ENABLED.
#endif

#include "tier0/vprof.h"
#include <type_traits>

// 确认与 Source DLL 的窄字符接口一致。
// Verify compatibility with the Source DLL's narrow-character interface.
static_assert(
    std::is_same<tchar, char>::value,
    "Source VProf requires tchar to be char."
    );

namespace
{
    void RequireProfile(bool condition, const char* message)
    {
        if (!condition)
            BlueTier0Binding::Fail(message);
    }

    char* CopyProfileName(const char* source)
    {
        if (!source)
            source = "";

        const size_t bytes = std::strlen(source) + 1;
        char* result = new char[bytes];
        std::memcpy(result, source, bytes);
        return result;
    }

    std::mutex& CounterMutex()
    {
        static std::mutex mutex;
        return mutex;
    }
}

// -----------------------------------------------------------------------------
// 硬件缓存计数器状态。
// Hardware cache-counter state.
//
// 当前只实现 CPU 周期计时，不支持旧 Pentium 4 PME 驱动。
// Cycle timing is implemented; the legacy P4 PME driver is unavailable.
// -----------------------------------------------------------------------------

CL2Cache::CL2Cache()
    : m_nID(-1),
    m_pL2CacheEvent(nullptr),
    m_i64Start(0),
    m_i64End(0),
    m_iL2CacheMissCount(0)
{
}

CL2Cache::~CL2Cache()
{
}

void CL2Cache::Start()
{
    BlueTier0Binding::Fail(
        "Legacy hardware L2-cache profiling is unavailable.");
}

void CL2Cache::End()
{
    BlueTier0Binding::Fail(
        "Legacy hardware L2-cache profiling is unavailable.");
}

// -----------------------------------------------------------------------------
// 节点计时和层级。
// Node timing and hierarchy.
// -----------------------------------------------------------------------------

int CVProfNode::s_iCurrentUniqueNodeID = 0;

CVProfNode::~CVProfNode()
{
    delete m_pChild;
    delete m_pSibling;

    // 子节点名称由 GetSubNode 分配，根节点名称为静态字符串。
    // Child names are owned; the root name is a static string.
    if (m_pParent)
        delete[] const_cast<char*>(m_pszName);
}

CVProfNode* CVProfNode::GetSubNode(
    const tchar* name,
    int detailLevel,
    const tchar* budgetGroup,
    int budgetFlags)
{
    if (!name)
        name = "";

    for (CVProfNode* node = m_pChild;
        node;
        node = node->m_pSibling)
    {
        if (std::strcmp(node->m_pszName, name) == 0)
            return node;
    }

    char* ownedName = CopyProfileName(name);
    CVProfNode* created = nullptr;

    try
    {
        created = new CVProfNode(
            ownedName,
            detailLevel,
            this,
            budgetGroup ? budgetGroup : "Unaccounted",
            budgetFlags);
    }
    catch (...)
    {
        delete[] ownedName;
        throw;
    }

    created->m_pSibling = m_pChild;
    m_pChild = created;
    return created;
}

CVProfNode* CVProfNode::GetSubNode(
    const tchar* name,
    int detailLevel,
    const tchar* budgetGroup)
{
    return GetSubNode(
        name, detailLevel, budgetGroup, BUDGETFLAG_OTHER);
}

void CVProfNode::EnterScope()
{
    RequireProfile(
        !g_VProfCurrentProfile.UsePME(),
        "Hardware PME profiling is not implemented.");

    ++m_nCurFrameCalls;

    if (m_nRecursions++ == 0)
        m_Timer.Start();
}

bool CVProfNode::ExitScope()
{
    RequireProfile(
        m_nRecursions > 0,
        "VProf scope exit has no matching scope entry.");

    --m_nRecursions;

    if (m_nRecursions == 0)
    {
        m_Timer.End();
        m_CurFrameTime += m_Timer.GetDuration();
        return true;
    }

    return false;
}

void CVProfNode::MarkFrame()
{
    m_nPrevFrameCalls = m_nCurFrameCalls;
    m_PrevFrameTime = m_CurFrameTime;

    m_nTotalCalls += m_nCurFrameCalls;
    m_TotalTime += m_CurFrameTime;

    if (m_PeakTime.IsLessThan(m_CurFrameTime))
        m_PeakTime = m_CurFrameTime;

    m_iPrevL2CacheMiss = m_iCurL2CacheMiss;
    m_iTotalL2CacheMiss += m_iCurL2CacheMiss;

    m_nCurFrameCalls = 0;
    m_CurFrameTime.Init();
    m_iCurL2CacheMiss = 0;

    for (CVProfNode* node = m_pChild;
        node;
        node = node->m_pSibling)
    {
        node->MarkFrame();
    }
}

void CVProfNode::Reset()
{
    m_nCurFrameCalls = 0;
    m_nPrevFrameCalls = 0;
    m_nTotalCalls = 0;

    m_CurFrameTime.Init();
    m_PrevFrameTime.Init();
    m_TotalTime.Init();
    m_PeakTime.Init();

    m_iPrevL2CacheMiss = 0;
    m_iCurL2CacheMiss = 0;
    m_iTotalL2CacheMiss = 0;

    if (m_nRecursions > 0)
        m_Timer.Start();

    for (CVProfNode* node = m_pChild;
        node;
        node = node->m_pSibling)
    {
        node->Reset();
    }
}

void CVProfNode::ResetPeak()
{
    m_PeakTime.Init();

    for (CVProfNode* node = m_pChild;
        node;
        node = node->m_pSibling)
    {
        node->ResetPeak();
    }
}

void CVProfNode::Pause()
{
    if (m_nRecursions > 0)
    {
        m_Timer.End();
        m_CurFrameTime += m_Timer.GetDuration();
    }

    for (CVProfNode* node = m_pChild;
        node;
        node = node->m_pSibling)
    {
        node->Pause();
    }
}

void CVProfNode::Resume()
{
    if (m_nRecursions > 0)
        m_Timer.Start();

    for (CVProfNode* node = m_pChild;
        node;
        node = node->m_pSibling)
    {
        node->Resume();
    }
}

void CVProfNode::SetCurFrameTime(unsigned long milliseconds)
{
    m_CurFrameTime.Init(static_cast<double>(milliseconds));
}

// -----------------------------------------------------------------------------
// Profile 对象。
// Profile object.
//
// EnterScope / ExitScope 使用 SDK 头文件中的真实内联实现。
// EnterScope / ExitScope use the SDK's inline implementations.
// 不要在这里再次定义这两个函数。
// Do not redefine those two methods here.
// -----------------------------------------------------------------------------

CVProfile::CVProfile()
    : m_bVTuneGroupEnabled(false),
    m_nVTuneGroupID(0),
    m_GroupIDStack{},
    m_GroupIDStackDepth(1),
    m_enabled(0),
    m_fAtRoot(true),
    m_pCurNode(&m_Root),
    m_Root("Root", 0, nullptr, "Unaccounted", 0),
    m_nFrames(0),
    m_ProfileDetailLevel(0),
    m_pausedEnabledDepth(0),
    m_pBudgetGroups(nullptr),
    m_nBudgetGroupNamesAllocated(0),
    m_nBudgetGroupNames(0),
    m_pNumBudgetGroupsChangedCallBack(nullptr),
    m_bPMEInit(false),
    m_bPMEEnabled(false),
    m_Counters{},
    m_CounterGroups{},
    m_CounterNames{},
    m_NumCounters(0),
    m_TargetThreadId(0),
    m_pOutputStream(nullptr)
{
    AddBudgetGroupName("Unaccounted", BUDGETFLAG_OTHER);
}

CVProfile::~CVProfile()
{
    Term();
}

void CVProfile::Term()
{
    // 调用前必须停止使用此 profiler。
    // Call only after all users have stopped using this profiler.
    m_enabled = 0;
    m_pausedEnabledDepth = 0;
    m_fAtRoot = true;
    m_pCurNode = &m_Root;

    delete m_Root.m_pChild;
    m_Root.m_pChild = nullptr;

    for (int index = 0; index < m_NumCounters; ++index)
    {
        delete[] m_CounterNames[index];
        m_CounterNames[index] = nullptr;
        m_Counters[index] = 0;
    }

    m_NumCounters = 0;

    for (int index = 0; index < m_nBudgetGroupNames; ++index)
        delete[] m_pBudgetGroups[index].m_pName;

    delete[] m_pBudgetGroups;
    m_pBudgetGroups = nullptr;
    m_nBudgetGroupNames = 0;
    m_nBudgetGroupNamesAllocated = 0;
}

int CVProfile::FindBudgetGroupName(const tchar* name)
{
    if (!name)
        name = "Unaccounted";

    for (int index = 0; index < m_nBudgetGroupNames; ++index)
    {
        if (std::strcmp(m_pBudgetGroups[index].m_pName, name) == 0)
            return index;
    }

    return -1;
}

int CVProfile::AddBudgetGroupName(
    const tchar* name,
    int flags)
{
    if (m_nBudgetGroupNames == m_nBudgetGroupNamesAllocated)
    {
        const int capacity =
            m_nBudgetGroupNamesAllocated
            ? m_nBudgetGroupNamesAllocated * 2
            : 16;

        auto* replacement = new CBudgetGroup[capacity]{};

        for (int index = 0; index < m_nBudgetGroupNames; ++index)
            replacement[index] = m_pBudgetGroups[index];

        delete[] m_pBudgetGroups;
        m_pBudgetGroups = replacement;
        m_nBudgetGroupNamesAllocated = capacity;
    }

    const int index = m_nBudgetGroupNames;

    m_pBudgetGroups[index].m_pName =
        CopyProfileName(name ? name : "Unaccounted");

    m_pBudgetGroups[index].m_BudgetFlags = flags;
    ++m_nBudgetGroupNames;

    if (m_pNumBudgetGroupsChangedCallBack)
        m_pNumBudgetGroupsChangedCallBack();

    return index;
}

int CVProfile::BudgetGroupNameToBudgetGroupID(
    const tchar* name)
{
    return BudgetGroupNameToBudgetGroupID(name, 0);
}

int CVProfile::BudgetGroupNameToBudgetGroupID(
    const tchar* name,
    int flags)
{
    int index = FindBudgetGroupName(name);

    if (index < 0)
        return AddBudgetGroupName(name, flags);

    m_pBudgetGroups[index].m_BudgetFlags |= flags;
    return index;
}

int CVProfile::GetNumBudgetGroups()
{
    return m_nBudgetGroupNames;
}

void CVProfile::RegisterNumBudgetGroupsChangedCallBack(
    void (*callback)())
{
    m_pNumBudgetGroupsChangedCallBack = callback;
}

void CVProfile::HideBudgetGroup(int index, bool hide)
{
    RequireProfile(
        index >= 0 && index < m_nBudgetGroupNames,
        "Invalid VProf budget group.");

    if (hide)
        m_pBudgetGroups[index].m_BudgetFlags |= BUDGETFLAG_HIDDEN;
    else
        m_pBudgetGroups[index].m_BudgetFlags &= ~BUDGETFLAG_HIDDEN;
}

void CVProfile::GetBudgetGroupColor(
    int index, int& red, int& green, int& blue, int& alpha)
{
    RequireProfile(
        index >= 0 && index < m_nBudgetGroupNames,
        "Invalid VProf budget group color index.");

    // 稳定的展示颜色，不依赖随机数状态。
    // Stable display colors independent of random-number state.
    const unsigned hash =
        static_cast<unsigned>(index + 1) * 2654435761u;

    red = 64 + static_cast<int>(hash & 127u);
    green = 64 + static_cast<int>((hash >> 8) & 127u);
    blue = 64 + static_cast<int>((hash >> 16) & 127u);
    alpha = 255;
}

int* CVProfile::FindOrCreateCounter(
    const tchar* name,
    CounterGroup_t group)
{
    RequireProfile(name != nullptr, "Null VProf counter name.");

    std::lock_guard<std::mutex> lock(CounterMutex());

    for (int index = 0; index < m_NumCounters; ++index)
    {
        if (std::strcmp(m_CounterNames[index], name) == 0)
        {
            RequireProfile(
                static_cast<CounterGroup_t>(m_CounterGroups[index]) == group,
                "A VProf counter was registered with conflicting groups.");

            return &m_Counters[index];
        }
    }

    RequireProfile(
        m_NumCounters < MAXCOUNTERS,
        "VProf counter capacity exceeded.");

    const int index = m_NumCounters;
    m_CounterNames[index] = CopyProfileName(name);
    m_CounterGroups[index] = static_cast<char>(group);
    m_Counters[index] = 0;
    ++m_NumCounters;

    // 地址位于 SDK 原始数组中，后续创建计数器不会使地址失效。
    // SDK array addresses remain stable as more counters are registered.
    return &m_Counters[index];
}

void CVProfile::ResetCounters(CounterGroup_t group)
{
    std::lock_guard<std::mutex> lock(CounterMutex());

    for (int index = 0; index < m_NumCounters; ++index)
    {
        if (static_cast<CounterGroup_t>(m_CounterGroups[index]) == group)
            m_Counters[index] = 0;
    }
}

int CVProfile::GetNumCounters() const
{
    return m_NumCounters;
}

const tchar* CVProfile::GetCounterName(int index) const
{
    RequireProfile(
        index >= 0 && index < m_NumCounters,
        "Invalid VProf counter index.");

    return m_CounterNames[index];
}

int CVProfile::GetCounterValue(int index) const
{
    RequireProfile(
        index >= 0 && index < m_NumCounters,
        "Invalid VProf counter index.");

    return m_Counters[index];
}

const tchar* CVProfile::GetCounterNameAndValue(
    int index, int& value) const
{
    value = GetCounterValue(index);
    return GetCounterName(index);
}

CounterGroup_t CVProfile::GetCounterGroup(int index) const
{
    RequireProfile(
        index >= 0 && index < m_NumCounters,
        "Invalid VProf counter index.");

    return static_cast<CounterGroup_t>(m_CounterGroups[index]);
}

CVProfNode* CVProfile::FindNode(
    CVProfNode* node, const tchar* name)
{
    if (!node || !name)
        return nullptr;

    if (std::strcmp(node->GetName(), name) == 0)
        return node;

    for (CVProfNode* child = node->GetChild();
        child;
        child = child->GetSibling())
    {
        if (CVProfNode* found = FindNode(child, name))
            return found;
    }

    return nullptr;
}

void CVProfile::FreeNodes_R(CVProfNode* node)
{
    delete node;
}

void CVProfile::SetOutputStream(StreamOut_t stream)
{
    m_pOutputStream = stream;
}

// SDK 内联 VTune 分组操作需要此入口。
// Required by SDK inline VTune group operations.
// 返回 false，明确表示没有连接 VTune。
// False explicitly reports that VTune is unavailable.
extern "C" BLUE_BRIDGE_API bool vtune(bool)
{
    return false;
}

// SDK 声明已经确定这些变量使用 C 链接。
// The SDK declarations establish C linkage for these globals.
CVProfile g_VProfCurrentProfile;
bool g_VProfSignalSpike = false;

// 在 Bridge 初始化阶段登记线程，不在全局构造期间查询服务。
// Register the thread during Bridge initialization.
void BlueBridge_InitializeVProf()
{
    g_VProfCurrentProfile.SetTargetThreadId(
        static_cast<ThreadId_t>(
            BlueTier0Binding::Get().ThreadId()));
}
// 输出已采样的性能数据，支持预算组过滤、层级和排序列表。
// Report sampled profiling data with budget filtering, hierarchy and sorting.
void CVProfile::OutputReport(
    int type,
    const tchar* startName,
    int budgetGroupID)
{
    // 节点树由采样线程维护，报告也必须在该线程读取。
    // Read the profiling tree on its owning thread.
    if (!InTargetThread())
    {
        BlueTier0Binding::Get().WriteText(
            BlueTier0LogLevel::Warning,
            "CVProfile::OutputReport",
            "VProf report requested from a non-target thread.");
        return;
    }

    // 暂停计时，避免把格式化和日志输出计入采样。
    // Exclude report formatting and output from profiling time.
    const bool wasEnabled = m_enabled != 0;
    if (wasEnabled)
        Pause();

    struct ResumeGuard
    {
        CVProfile* profile;
        bool resume;

        ~ResumeGuard()
        {
            if (resume)
                profile->Resume();
        }
    } guard{ this, wasEnabled };

    auto emit = [this](const char* text)
        {
            if (m_pOutputStream)
            {
                m_pOutputStream("%s\n", text);
            }
            else
            {
                BlueTier0Binding::Get().WriteText(
                    BlueTier0LogLevel::Info,
                    "VProf",
                    text);
            }
        };

    CVProfNode* start = &m_Root;
    if (startName && *startName)
        start = FindNode(&m_Root, startName);

    if (!start)
    {
        emit("VProf: requested start node was not found.");
        return;
    }

    struct Row
    {
        CVProfNode* node;
        int depth;
        int calls;
        double total;
        double self;
        double peak;
    };

    std::vector<Row> rows;

    // 保留节点身份，同名但位于不同调用路径的节点分别显示。
    // Keep distinct call paths separate even when node names match.
    auto collect = [&](auto&& visit, CVProfNode* node, int depth) -> void
        {
            if (budgetGroupID < 0 ||
                node->GetBudgetGroupID() == budgetGroupID)
            {
                rows.push_back({
                    node,
                    depth,
                    node->GetTotalCalls(),
                    node->GetTotalTime(),
                   (std::max)(0.0, node->GetTotalTimeLessChildren()),
                    node->GetPeakTime()
                    });
            }

            for (CVProfNode* child = node->GetChild();
                child;
                child = child->GetSibling())
            {
                visit(visit, child, depth + 1);
            }
        };

    collect(collect, start, 0);

    const double frames =
        m_nFrames > 0 ? static_cast<double>(m_nFrames) : 1.0;

    char line[2048];

    emit("---------- Blue VProf report ----------");

    if (type & VPRT_SUMMARY)
    {
        std::snprintf(
            line, sizeof(line),
            "Completed frames: %d | selected subtree: %s | "
            "subtree total: %.3f ms | subtree peak: %.3f ms",
            m_nFrames,
            start->GetName(),
            start->GetTotalTime(),
            start->GetPeakTime());
        emit(line);

        if (budgetGroupID >= 0)
        {
            std::snprintf(
                line, sizeof(line),
                "Row filter: budget group %d "
                "(subtree summary above is unfiltered)",
                budgetGroupID);
            emit(line);
        }
    }

    if (m_nFrames == 0)
        emit("No completed frames; per-frame values use a divisor of 1.");

    auto printRow = [&](const Row& row, bool hierarchy, bool compact)
        {
            const int indent = hierarchy ? (std::min)(row.depth, 24) * 2 : 0;
            const double average =
                row.calls > 0 ? row.total / row.calls : 0.0;

            if (compact)
            {
                std::snprintf(
                    line, sizeof(line),
                    "%*s%s | calls=%d | %.4f ms/frame",
                    indent, "", row.node->GetName(),
                    row.calls, row.total / frames);
            }
            else
            {
                std::snprintf(
                    line, sizeof(line),
                    "%*s%s | group=%d | calls=%d | "
                    "total=%.4f ms | self=%.4f ms | "
                    "avg/call=%.4f ms | peak/frame=%.4f ms",
                    indent, "", row.node->GetName(),
                    row.node->GetBudgetGroupID(),
                    row.calls, row.total, row.self, average, row.peak);
            }

            emit(line);
        };

    if (type & (VPRT_HIERARCHY |
        VPRT_HIERARCHY_TIME_PER_FRAME_AND_COUNT_ONLY))
    {
        emit("Hierarchy:");
        const bool compact =
            (type & VPRT_HIERARCHY_TIME_PER_FRAME_AND_COUNT_ONLY) != 0;

        for (const Row& row : rows)
            printRow(row, true, compact);
    }

    struct SortMode
    {
        int flag;
        const char* title;
    };

    const SortMode modes[] = {
        { VPRT_LIST_BY_TIME, "Sorted by inclusive time:" },
        { VPRT_LIST_BY_TIME_LESS_CHILDREN, "Sorted by self time:" },
        { VPRT_LIST_BY_AVG_TIME, "Sorted by inclusive time per call:" },
        { VPRT_LIST_BY_AVG_TIME_LESS_CHILDREN,
          "Sorted by self time per call:" },
        { VPRT_LIST_BY_PEAK_TIME, "Sorted by peak frame time:" },
        { VPRT_LIST_BY_PEAK_OVER_AVERAGE,
          "Sorted by peak / average frame time:" }
    };

    for (const SortMode& mode : modes)
    {
        if (!(type & mode.flag))
            continue;

        auto score = [&](const Row& row) -> double
            {
                switch (mode.flag)
                {
                case VPRT_LIST_BY_TIME:
                    return row.total;

                case VPRT_LIST_BY_TIME_LESS_CHILDREN:
                    return row.self;

                case VPRT_LIST_BY_AVG_TIME:
                    return row.calls > 0 ? row.total / row.calls : 0.0;

                case VPRT_LIST_BY_AVG_TIME_LESS_CHILDREN:
                    return row.calls > 0 ? row.self / row.calls : 0.0;

                case VPRT_LIST_BY_PEAK_TIME:
                    return row.peak;

                case VPRT_LIST_BY_PEAK_OVER_AVERAGE:
                    return row.total > 0.0
                        ? row.peak / (row.total / frames)
                        : 0.0;

                default:
                    return 0.0;
                }
            };

        std::vector<Row> sorted = rows;

        std::stable_sort(
            sorted.begin(), sorted.end(),
            [&](const Row& left, const Row& right)
            {
                return score(left) > score(right);
            });

        emit(mode.title);

        size_t count = sorted.size();
        if (type & VPRT_LIST_TOP_ITEMS_ONLY)
        {
            count = (std::min)(count, size_t{ 25 });
        }
        for (size_t i = 0; i < count; ++i)
            printRow(sorted[i], false, false);
    }

    emit("---------- End VProf report ----------");
}
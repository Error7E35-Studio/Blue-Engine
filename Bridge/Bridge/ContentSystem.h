// Copyright (c) 2026 Error7E35 Studio (Blue Engine contributions).
// See the repository LICENSE.txt for Blue Engine licensing terms.

#pragma once

// Blue Engine content bridge / Blue Engine 内容桥接层
//
// 中文：独立 Engine.dll 不直接理解 Valve 的 gameinfo.txt、SearchPaths 或 VPK。
// 本类型位于 Bridge 项目中，负责发现游戏目录、解析 Source 1 的内容搜索路径，
// 并把松散文件与 VPK 包统一成一个只读逻辑文件系统。这样 Source 兼容代码不会
// 渗入引擎核心，双方只通过稳定的桥接接口交换普通字节和通用数据结构。
//
// English: The independent Engine.dll deliberately does not understand Valve's
// gameinfo.txt, SearchPaths, or VPK format. This Bridge-side type discovers the
// game directory, parses Source 1 search paths, and presents loose files and VPK
// packages as one read-only logical file system. Source compatibility therefore
// stays outside the engine core and crosses the bridge only as bytes/plain data.

#include "BridgeExport.h"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class VpkReader;
class SourcePakReader;

class BLUE_BRIDGE_API ContentSystem
{
  public:
    // 保存一次成功发现的绝对路径，便于启动日志明确说明内容来自哪里。
    // Stores absolute paths from a successful discovery for diagnostics.
    struct Discovery
    {
        std::filesystem::path executablePath;
        std::filesystem::path gameDirectory;
        std::filesystem::path gameInfoPath;
        bool usedGameArgument = false;
    };

    // 显式传入 -game 时只检查参数指定的目录；未传入时才按 exe 同名目录发现。
    // With explicit -game, inspect only that argument. Otherwise discover the
    // directory whose name exactly matches the executable stem.
    bool Initialize(int argc, wchar_t *argv[], std::string &error);

    // 从完整 BSP 数据中挂载地图内嵌资源；mapName 用于标识资源来源。
    // 成功后替换当前地图挂载；失败时保留原有地图挂载。
    // Mounts embedded resources from a complete BSP buffer. mapName identifies
    // the resource source. Replaces the current map mount only on success.
    bool MountMapPak(const void *bspBytes, std::size_t bspByteCount, const std::string &mapName,
                     std::string &error);

    // 卸载当前地图的内嵌资源。
    // Unmounts the current map's embedded resources.
    void UnmountMapPak();

    // 返回当前地图内嵌资源包中的文件数量；未挂载时返回零。
    // Returns the embedded file count, or zero when no map is mounted.
    std::size_t MapPakFileCount() const noexcept;

    // 按 gameinfo.txt 中的 SearchPaths 顺序读取逻辑路径；排在前面的挂载点优先。
    // Reads a logical path in gameinfo SearchPaths order; earlier mounts win.
    bool ReadFile(const std::string &logicalPath, std::vector<std::uint8_t> &output, std::string &source,
                  std::string &error) const;

    // 按相同挂载优先级取得时间。包内资源使用实际承载文件的修改时间。
    // Archive members use the physical payload archive timestamp; failure preserves output.
    bool GetFileTimestamp(const std::string &logicalPath, uint64_t &output, std::string &error) const;
    bool ResolveLooseRead(const std::string &logicalPath, std::string &physicalPath) const;

    // 合并松散目录与 VPK 中的直接文件列表，并对重复逻辑路径去重。
    // Merges direct file listings from loose directories and VPKs, deduplicated.
    std::vector<std::string> ListFiles(const std::string &directory, const std::string &extension) const;

    const Discovery &GetDiscovery() const noexcept
    {
        return m_discovery;
    }

    const std::string &GetGameName() const noexcept
    {
        return m_gameName;
    }

    std::size_t MountCount() const noexcept
    {
        return m_mounts.size();
    }

  public:
    struct Mount
    {
        enum class Kind
        {
            Directory,
            Vpk
        } kind = Kind::Directory;
        std::filesystem::path path;
        std::shared_ptr<VpkReader> vpk;
        std::string pathIDs = "GAME";
    };

    // 路径 ID 只影响当前视图，不更改其它内容消费者。
    // Path-ID views share archive readers without mutating other consumers.
    const std::vector<Mount> &SearchMounts() const
    {
        return m_mounts;
    }
    ContentSystem SelectPaths(const char *pathID, bool packs = true, bool loose = true) const;
    bool AddMount(const std::filesystem::path &, const std::string &pathIDs, bool head);
    bool RemoveMount(const std::filesystem::path &, const char *pathID);
    void RemoveMounts(const char *pathID);
    void CopyMapMount(const ContentSystem &source)
    {
        m_mapPak = source.m_mapPak;
        m_mapPakName = source.m_mapPakName;
    }

  private:
    std::string m_mountPathIDs = "GAME";
    bool Discover(int argc, wchar_t *argv[], std::string &error);
    bool ParseAndMountGameInfo(std::string &error);
    void MountSearchPath(const std::string &rawPath);
    void MountDirectoryWithPackages(const std::filesystem::path &directory);
    void MountVpk(const std::filesystem::path &path);

    static std::string NormalizeLogicalPath(std::string path);
    static std::string PathToUtf8(const std::filesystem::path &path);

    Discovery m_discovery;
    std::string m_gameName;
    std::vector<Mount> m_mounts;

    // 地图资源独立于普通 SearchPaths，读取时优先查询。
    // 接入说明：此优先级还需要由 ContentSystem.cpp 的 ReadFile 实现。
    // Map resources are stored separately from ordinary SearchPaths.
    // Integration note: ReadFile in ContentSystem.cpp must implement priority.
    std::shared_ptr<SourcePakReader> m_mapPak;

    // 当前地图名称，用于生成资源来源信息。
    // Current map name used for resource-source diagnostics.
    std::string m_mapPakName;
};

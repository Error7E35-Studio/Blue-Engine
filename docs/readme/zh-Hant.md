# Blue Engine · 繁體中文

Blue Engine 由 Error7E35 Studio 開發，是一個基於 Source 引擎的實驗性改造專案：**保持現有 Source 遊戲程式碼（`client.dll` / `server.dll`）的介面語意不變，在其下方替換掉引擎、渲染、物理與執行階段**。

**架構邊界** — `betest.exe` → `launcher.dll` → `Engine.dll` 三級啟動；`Bridge.dll` 將 Source SDK 介面轉換為原生 Blue API，遊戲 DLL 大致可原樣執行。
**引擎層** — 自有 ECS 執行階段與 tier0、bgfx 渲染（DX11 / DX12 / OpenGL / Vulkan）、Jolt 物理（經由 VPhysics-Jolt）、具 NUMA 感知的 job 執行階段。
**狀態** — 目前為 Developer Beta 3（開發中），僅供開發與測試。儲存庫不含遊戲素材或預編譯遊戲內容；建置需要自備 Source SDK Base 2013 Multiplayer 執行階段與 Half-Life 2 資源。

**Developer Beta 3 · 32300**

## Windows x64 本機組裝

請從自己有權使用的 Steam 安裝準備 Source SDK Base 2013 Multiplayer（App ID `243750`）與 Half-Life 2。SDK 版本與位元架構須符合 Blue Engine 的建置版本。

1. 開啟 Source SDK Base 2013 Multiplayer 的本機安裝資料夾，將 `bin` 中所需的執行階段檔案複製到 Blue Engine 的 `Windows\bin`。保留目錄結構，略過已存在的檔案，以保留 Blue Engine 模組。若 SDK 使用 `bin\x64`，請核對啟動器的 DLL 搜尋路徑，並分開 x86 與 x64 DLL。
2. 從同一個 SDK 安裝根目錄複製整個 `platform` 資料夾到 Blue Engine 的 `Windows\platform`，與 `Windows\bin` 同層。請保留其子目錄結構。
3. 從 Half-Life 2 安裝的 `hl2` 目錄將所需的遊戲資源複製到 `Windows\betest\custom\hl2\`。每個 `*_dir.vpk` 須與所有對應的資料分卷放在同一目錄。散裝資源保留 `materials`、`models`、`sound`、`maps` 的原有結構。其他遊戲的地圖請從對應安裝取得。
4. 啟動 Steam，從 `Windows` 目錄執行 `betest.exe`。若找不到 DLL，請核對其位元架構及搜尋路徑。OpenAL 等額外相依元件應從支援的建置版本或正式發行管道取得。

從 Steam 複製的檔案僅供本機組裝。對外發佈 Blue Engine 時，請使用未加入這些檔案的套件。組裝後的啟動尚未驗證。

## 從原始碼建置

在 Windows 使用 Visual Studio 2022 開啟 `everything.sln`，選擇 `Release | x64`。BPC 是獨立的 Qt 專案產生工具。Apple Silicon 的 CMake 預設組態涵蓋可攜式引擎核心。圖形執行環境的支援範圍請見主 README。

## 授權

Blue Engine 自有程式碼採用限制商業用途的原始碼可用授權。Source SDK、Bridge 受 Valve 條款約束的部分，以及其他第三方元件，均遵循各自的授權。以授權條款原文為準。

[主 README](../../README.md) · [BPC 文件](../../tools/bpc/README.md) · [專案授權](../../LICENSE.txt) · [授權範圍](../../LICENSING.md) · [第三方聲明](../../THIRD_PARTY_NOTICES.md)

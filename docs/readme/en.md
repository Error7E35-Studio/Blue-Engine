# Blue Engine · English

Blue Engine is an experimental modernization of Source Engine by Error7E35 Studio: it **keeps the interface semantics of existing Source game DLLs (`client.dll` / `server.dll`) unchanged while replacing the engine, renderer, physics and runtime beneath them**.

**Architecture** — `betest.exe` → `launcher.dll` → `Engine.dll`, with `Bridge.dll` translating Source SDK interfaces to native Blue APIs so the game DLLs can run largely unmodified.
**Engine layer** — native ECS runtime and tier0, bgfx rendering (DX11 / DX12 / OpenGL / Vulkan), Jolt physics via VPhysics-Jolt, NUMA-aware job runtime.
**Status** — Developer Beta 3 (in development), development and testing only. No game assets or prebuilt game content are included; building requires your own Source SDK Base 2013 Multiplayer runtime and Half-Life 2 assets.

**Developer Beta 3 · 32300**

## Local Windows x64 setup

Use Steam installations you are entitled to use for Source SDK Base 2013 Multiplayer (App ID `243750`) and Half-Life 2. Match the SDK build and architecture to your Blue Engine build.

1. Open the local installation of Source SDK Base 2013 Multiplayer. Copy the required runtime files from its `bin` into Blue Engine’s `Windows\bin`. Preserve the directory layout and skip files already present so the Blue Engine modules stay in place. If the SDK uses `bin\x64`, check the launcher’s DLL search paths and keep x86 and x64 DLLs separate.
2. Copy the entire `platform` folder from the same SDK installation root to Blue Engine’s `Windows\platform`, alongside `Windows\bin`. Preserve its subdirectory structure.
3. Copy the required game assets from the Half-Life 2 installation’s `hl2` directory into `Windows\betest\custom\hl2\`. Keep each `*_dir.vpk` beside all its matching data volumes. Preserve the directory structure of loose assets such as `materials`, `models`, `sound`, and `maps`. For maps from other games, use the corresponding installation.
4. Start Steam and run `betest.exe` from the `Windows` directory. If a DLL is missing, check its architecture and the search path. Obtain additional dependencies such as OpenAL from a supported build or official distribution.

Files copied from Steam are for local setup. Distribute Blue Engine from a package without those locally copied files. Startup after reassembly has yet to be verified.

## Build from source

On Windows, open `everything.sln` in Visual Studio 2022 and select `Release | x64`. BPC is the standalone Qt project generator. The Apple Silicon CMake presets cover the portable engine core. See the main README for graphical runtime coverage.

## Licensing

Blue Engine’s own code is source available under terms that restrict commercial use. The Source SDK, Valve-covered parts of the derivative Bridge, and other third-party components retain their respective licensing terms. The original license texts govern.

[Main README](../../README.md) · [BPC documentation](../../tools/bpc/README.md) · [Project license](../../LICENSE.txt) · [Licensing scope](../../LICENSING.md) · [Third-party notices](../../THIRD_PARTY_NOTICES.md)

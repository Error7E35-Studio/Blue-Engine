# Blue Engine bgfx source build

Right-click `bgfx Sources` and Build in VS (x64) to configure CMake,
build the dependencies and matching shaderc, then install headers/libraries
under `install/<Configuration>`. The renderer archive is `lib/shaderbgfx.lib`;
it still needs `bimg.lib` and `bx.lib`. Build this project separately before
building Engine; Engine has no project dependency on it. Engine imports
`BlueBgfx.targets` for include settings only.
Library linking is configured manually by the user; the targets file does not
add shaderbgfx.lib, bimg.lib, bx.lib or psapi.lib to Engine's linker inputs.
Only the utility project runs CMake, avoiding concurrent builds of the same tree.
Debug and Release
both use /MD and `_ITERATOR_DEBUG_LEVEL=0`, matching the existing Engine ABI.

Pinned source revisions for this integration:

- bgfx.cmake: `8cc59b3a2373af50f73dd094124474aa4b84da89`
- bx: `cac72f6cfa0893393ea12692ebfacb4495f8c826`
- bimg: `9114b47f532ce59cd0c6c9f8932df2c48888d4c1`
- bgfx: `f1ff08a7999885b288613fb495067274841d9a10`

The source checkouts are local dependencies, ignored by the parent repository.
To reproduce, clone https://github.com/bkaradzic/bgfx.cmake.git into `upstream`
and check out the revision above, then run `git submodule update --init --recursive`
inside `upstream`. This workstation uses explicit checkouts at the matching
revisions in `upstream/bx`, `upstream/bimg`, and `upstream/bgfx` instead.

Edit `upstream/bgfx/src/renderer_d3d12.cpp` for the active DX12 backend.
Do not edit the older `../bgfx-master` expecting it to be compiled.
Keep the upstream LICENSE files in each checkout.

The current local renderer modifications are preserved in `local-renderer.patch`.
After checking out the pinned bgfx revision, apply them from that checkout with
`git apply ../../local-renderer.patch`. Do not reapply to an already patched tree.

Portable CMake 3.31.6 is under `tools/cmake-3.31.6-windows-x86_64`.
Override the MSBuild `BlueBgfxCMake` property to use another CMake executable.
Generated outputs and downloaded tools are intentionally ignored.

This build integration does not deploy runtime DLLs or fix DX12 rendering by
itself. Use the matching installed shaderc when regenerating runtime shaders.

# SDK 链接库扫描

范围：本地 SDK 的 .lib/.a/.so/.dylib，包括公共库、common、第三方及构建产物。

架构来自 archive 内 COFF/ELF 对象头或共享库头，不根据目录名猜测；递归检查内嵌 archive。
源码证据为当前 SDK 源码文件与对象名的对应关系，不等同于已证明源码完整或 ARM64 可构建。

## 二进制清单

| 文件（相对 SDK） | 架构 | 类型 | 导入 DLL |
|---|---|---|---|
| src/game/client/Debug_mod_hl2mp/client.lib | AMD64 | import | client.dll |
| src/game/client/Release_mod_hl2mp/client.lib | AMD64 | import | client.dll |
| src/game/server/Release_mod_hl2mp/server.lib | AMD64 | import | server.dll |
| src/lib/common/linux64/bzip2.a | AMD64 | static-or-shared | — |
| src/lib/common/linux64/jpeglib.a | AMD64 | static-or-shared | — |
| src/lib/common/linux64/libspng.a | AMD64 | static-or-shared | — |
| src/lib/common/linux64/lzma.a | AMD64 | static-or-shared | — |
| src/lib/common/linux64/replay_common.a | AMD64 | static-or-shared | — |
| src/lib/common/x64/2015/release/bzip2.lib | AMD64 | static-or-shared | — |
| src/lib/common/x64/2015/release/jpeglib.lib | AMD64 | static-or-shared | — |
| src/lib/common/x64/2015/release/libspng.lib | AMD64 | static-or-shared | — |
| src/lib/common/x64/2015/release/lzma.lib | AMD64 | static-or-shared | — |
| src/lib/common/x64/2015/release/replay_common.lib | AMD64 | static-or-shared | — |
| src/lib/public/linux64/appframework.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/bitmap.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/choreoobjects.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/dmxloader.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/gcsdk_sdk.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/libsteam_api.so | AMD64 | static-or-shared | — |
| src/lib/public/linux64/libtier0.so | AMD64 | static-or-shared | — |
| src/lib/public/linux64/libvstdlib.so | AMD64 | static-or-shared | — |
| src/lib/public/linux64/particles.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/shaderlib.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/tier2.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/tier3.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/vpklib.a | AMD64 | static-or-shared | — |
| src/lib/public/linux64/vtf.a | AMD64 | static-or-shared | — |
| src/lib/public/x64/appframework.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/bitmap.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/choreoobjects.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/datamodel.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/dmxloader.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/fgdlib.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/gcsdk_sdk.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/joltphysics_avx2.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/joltphysics_blue.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/joltphysics_blue_debug.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/joltphysics_sse2.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/joltphysics_sse42.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/libz.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/mathlib.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/matsys_controls.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/particles.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/raytrace.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/shaderlib.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/steam_api64.lib | AMD64 | import | steam_api64.dll |
| src/lib/public/x64/tier0.lib | AMD64 | import | tier0.dll |
| src/lib/public/x64/tier1.lib | AMD64 | mixed-static-and-import | RPCRT4.dll |
| src/lib/public/x64/tier2.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/tier3.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/vgui_controls.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/vpklib.lib | AMD64 | static-or-shared | — |
| src/lib/public/x64/vstdlib.lib | AMD64 | import | vstdlib.dll |
| src/lib/public/x64/vtf.lib | AMD64 | static-or-shared | — |
| src/materialsystem/stdshaders/Debug_dx9_mod_hl2mp/game_shader_generic_example.lib | AMD64 | import | game_shader_generic_example.dll |
| src/materialsystem/stdshaders/Release_dx9_mod_hl2mp/game_shader_generic_example.lib | AMD64 | import | game_shader_generic_example.dll |
| src/thirdparty/libspng/libspng.a | x86 | static-or-shared | — |
| src/thirdparty/protobuf-2.6.1/bin/linux32/libprotobuf.a | x86 | static-or-shared | — |
| src/thirdparty/protobuf-2.6.1/bin/linux32/libprotoc.a | x86 | static-or-shared | — |
| src/thirdparty/protobuf-2.6.1/bin/linux32/libz.a | x86 | static-or-shared | — |
| src/thirdparty/protobuf-2.6.1/bin/linux64/libprotobuf.a | AMD64 | static-or-shared | — |
| src/thirdparty/protobuf-2.6.1/bin/linux64/libprotoc.a | AMD64 | static-or-shared | — |
| src/thirdparty/protobuf-2.6.1/bin/linux64/libz.a | AMD64 | static-or-shared | — |
| src/thirdparty/protobuf-2.6.1/bin/win64/2015/staticcrt/debug/libprotobuf.lib | AMD64 | static-or-shared | — |
| src/thirdparty/protobuf-2.6.1/bin/win64/2015/staticcrt/release/libprotobuf.lib | AMD64 | static-or-shared | — |
| src/utils/captioncompiler/Release/x64/captioncompiler.lib | AMD64 | import | captioncompiler.exe |
| src/utils/glview/Release/x64/glview.lib | AMD64 | import | glview.exe |
| src/utils/height2normal/Release/x64/height2normal.lib | AMD64 | import | height2normal.exe |
| src/utils/motionmapper/Release/x64/motionmapper.lib | AMD64 | import | motionmapper.exe |
| src/utils/phonemeextractor/ims_helper/talkback_dd.lib | x86 | static-or-shared | — |
| src/utils/phonemeextractor/ims_helper/talkback_ds.lib | x86 | static-or-shared | — |
| src/utils/phonemeextractor/ims_helper/talkback_rd.lib | x86 | static-or-shared | — |
| src/utils/phonemeextractor/ims_helper/talkback_rs.lib | x86 | static-or-shared | — |
| src/utils/serverplugin_sample/Release/x64/serverplugin_empty.lib | AMD64 | import | serverplugin_empty.dll |
| src/utils/tgadiff/Release/x64/tgadiff.lib | AMD64 | import | tgadiff.exe |
| src/utils/vbsp/Release/x64/vbsp.lib | AMD64 | import | vbsp.exe |
| src/utils/vice/Release/x64/vice.lib | AMD64 | import | vice.exe |
| src/utils/vmpi/ZLib.lib | x86 | static-or-shared | — |
| src/utils/vrad/Release/x64/vrad_dll.lib | AMD64 | import | vrad_dll.dll |
| src/utils/vrad_launcher/Release/x64/vrad.lib | AMD64 | import | vrad.exe |
| src/utils/vtf2tga/Release/x64/vtf2tga.lib | AMD64 | import | vtf2tga.exe |
| src/utils/vvis/Release/x64/vvis_dll.lib | AMD64 | import | vvis_dll.dll |
| src/utils/vvis_launcher/Release/x64/vvis.lib | AMD64 | import | vvis.exe |
| src/vphysics_jolt/vphysics_jolt/Release_AVX2/x64/vphysics_jolt_avx2.lib | AMD64 | import | vphysics_jolt_avx2.dll |
| src/vphysics_jolt/vphysics_jolt/Release_SSE2/x64/vphysics_jolt_sse2.lib | AMD64 | import | vphysics_jolt_sse2.dll |
| src/vphysics_jolt/vphysics_jolt/Release_SSE42/x64/vphysics_jolt_sse42.lib | AMD64 | import | vphysics_jolt_sse42.dll |
| src/vphysics_jolt/vphysics_wrapper/Release/x64/vphysics.lib | AMD64 | import | vphysics.dll |

## Windows 公共库源码证据

对象名对应只是源码线索，不保证与该二进制版本完全相同。描述符、CRT 胶水等对象可能没有独立 SDK 源文件。

| 库 | 找到同名源码的对象数 / 对象名数 | 未匹配对象（最多列 12 个） |
|---|---|---|
| appframework.lib | 1 / 5 | winapp, vguimatsysapp, debug_lib_check, appsystemgroup |
| bitmap.lib | 0 / 19 | compdcmp, s3_intrf, s3_quant, s3tc, tgawriter, tgaloader, resample, psd, imageformat, imagebyteswap, float_cube, float_bm_bilateral_filter |
| choreoobjects.lib | 5 / 6 | debug_lib_check |
| datamodel.lib | 0 / 13 | undomanager, dmserializerkeyvalues2, dmserializerkeyvalues, dmserializerbinary, dmelementframework, dmelementfactoryhelper, dmelementdictionary, dmelement, dmattribute, dependencygraph, debug_lib_check, datamodel |
| dmxloader.lib | 0 / 6 | dmxserializationdictionary, dmxloadertext, dmxloader, dmxelement, dmxattribute, debug_lib_check |
| fgdlib.lib | 5 / 5 | — |
| gcsdk_sdk.lib | 6 / 29 | workthreadpool, webapi_response, sharedobjectcache, sharedobject, protobufsharedobject, netpacketpool, netpacket, msgprotobuf, misc, messagelist, json_parser, jobtime |
| joltphysics_avx2.lib | 135 / 135 | — |
| joltphysics_blue.lib | 137 / 137 | — |
| joltphysics_blue_debug.lib | 137 / 137 | — |
| joltphysics_sse2.lib | 135 / 135 | — |
| joltphysics_sse42.lib | 135 / 135 | — |
| libz.lib | 0 / 16 | zutil, uncompr, trees, inftrees, inflate, inffast, infback, gzwrite, gzread, gzlib, gzclose, deflate |
| mathlib.lib | 22 / 22 | — |
| matsys_controls.lib | 21 / 21 | — |
| particles.lib | 0 / 11 | psheet, particles, particle_sort, debug_lib_check, builtin_particle_render_ops, builtin_particle_ops, builtin_particle_forces, builtin_particle_emitters, builtin_initializers, builtin_constraints, addbuiltin_ops |
| raytrace.lib | 3 / 3 | — |
| shaderlib.lib | 0 / 4 | shaderlib_cvar, shaderdll, debug_lib_check, baseshader |
| steam_api64.lib | 0 / 0 | — |
| tier0.lib | 0 / 0 | — |
| tier1.lib | 42 / 42 | — |
| tier2.lib | 2 / 19 | vconfig, utlstreambuffer, util_init, tier2, soundutils, riff, renderutils, p4helpers, meshutils, keyvaluesmacros, keybindings, fileutils |
| tier3.lib | 1 / 7 | tier3, studiohdrstub, scenetokenprocessor, mdlutils, debug_lib_check, choreoutils |
| vgui_controls.lib | 77 / 77 | — |
| vpklib.lib | 1 / 3 | packedstore, debug_lib_check |
| vstdlib.lib | 0 / 0 | — |
| vtf.lib | 0 / 4 | vtf, s3tc_decode, debug_lib_check, convert_x360 |

## 当前 HL2MP 项目直接引用

包含 Debug/Release 备选项；Bridge.lib 属于隔离的引擎公共库集合。

### client
- `Blue Engine Core/lib/public/Bridge.lib`
- `source-sdk-2013-master/src/lib/public/x64/appframework.lib`
- `source-sdk-2013-master/src/lib/public/x64/bitmap.lib`
- `source-sdk-2013-master/src/lib/public/x64/choreoobjects.lib`
- `source-sdk-2013-master/src/lib/public/x64/datamodel.lib`
- `source-sdk-2013-master/src/lib/public/x64/dmxloader.lib`
- `source-sdk-2013-master/src/lib/public/x64/gcsdk_sdk.lib`
- `source-sdk-2013-master/src/lib/public/x64/raytrace.lib`
- `source-sdk-2013-master/src/lib/public/x64/shaderlib.lib`
- `source-sdk-2013-master/src/lib/public/x64/vpklib.lib`
- `source-sdk-2013-master/src/thirdparty/protobuf-2.6.1/bin/win64/2015/staticcrt/release/libprotobuf.lib`
- `source-sdk-2013-master/src/thirdparty/protobuf-2.6.1/bin/win64/2015/staticcrt/debug/libprotobuf.lib`
- `source-sdk-2013-master/src/lib/public/x64/libz.lib`
- `source-sdk-2013-master/src/lib/public/x64/mathlib.lib`
- `source-sdk-2013-master/src/lib/public/x64/matsys_controls.lib`
- `source-sdk-2013-master/src/lib/public/x64/particles.lib`
- `source-sdk-2013-master/src/lib/public/x64/steam_api64.lib`
- `source-sdk-2013-master/src/lib/public/x64/tier1.lib`
- `source-sdk-2013-master/src/lib/public/x64/tier2.lib`
- `source-sdk-2013-master/src/lib/public/x64/tier3.lib`
- `source-sdk-2013-master/src/lib/public/x64/vgui_controls.lib`
- `source-sdk-2013-master/src/lib/public/x64/vstdlib.lib`
- `source-sdk-2013-master/src/lib/public/x64/vtf.lib`

### server
- `Blue Engine Core/lib/public/Bridge.lib`
- `source-sdk-2013-master/src/lib/public/x64/choreoobjects.lib`
- `source-sdk-2013-master/src/lib/public/x64/dmxloader.lib`
- `source-sdk-2013-master/src/thirdparty/protobuf-2.6.1/bin/win64/2015/staticcrt/release/libprotobuf.lib`
- `source-sdk-2013-master/src/thirdparty/protobuf-2.6.1/bin/win64/2015/staticcrt/debug/libprotobuf.lib`
- `source-sdk-2013-master/src/lib/public/x64/mathlib.lib`
- `source-sdk-2013-master/src/lib/public/x64/particles.lib`
- `source-sdk-2013-master/src/lib/public/x64/steam_api64.lib`
- `source-sdk-2013-master/src/lib/public/x64/tier1.lib`
- `source-sdk-2013-master/src/lib/public/x64/tier2.lib`
- `source-sdk-2013-master/src/lib/public/x64/tier3.lib`
- `source-sdk-2013-master/src/lib/public/x64/vstdlib.lib`


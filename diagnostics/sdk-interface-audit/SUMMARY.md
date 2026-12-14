# SDK 接口扫描结论

范围：14 组重点 SDK 库的 184 个公开头文件；全 public 目录的接口/版本字符串宏；
Client、Server、Shader 和 Bridge 工程的显式源文件；已有 Release COFF 对象；公共库链接器符号。
额外索引了定义版本宏的 143 个边界头文件（与前述 184 个文件有重叠）。

这是静态审计，不构建、不修改运行时。版本宏不是独立接口数量，库符号也不是接口方法数量。
当前记录 207 个接口/版本字符串宏、77 处工厂请求候选、40 处 Bridge 显式注册点。
条件分支未经过预处理，Xbox、VR、调试等条件代码不能直接算作当前平台的必需接口。

## 三层契约

1. **工厂获取的虚接口**：CreateInterface / CreateInterfaceFn、接口版本字符串、继承与虚表顺序。
2. **直接链接函数和具体类**：构造/析构、普通方法、导出 C 函数；不仅仅是 I 开头的类。
3. **全局对象与数据格式**：全局指针、内存分配/释放归属、线程池、KeyValues 符号表、结构体对齐和文件序列化。

ARM64 原生构建需要保持所选源码契约，不能把 MSVC AMD64 修饰名或 Windows 的对象布局直接搬到 Apple ABI。

## 当前源码的关键工厂版本

| 边界 | 当前版本 |
|---|---|
| 游戏 Client DLL | VClient017 |
| 游戏 Server DLL | ServerGameDLL012 |
| 引擎给 Client 的接口 | VEngineClient014 |
| 引擎给 Server 的接口 | VEngineServer023 |
| 文件系统 | VFileSystem022 |
| 材质系统 | VMaterialSystem082 |
| 物理 | VPhysics031 |
| Cvar | VEngineCvar004 |
| 数据模型 | VDataModelVersion001 |

主请求点：`game/client/cdll_client_int.cpp`、`game/server/gameinterface.cpp`。
当前本地接口有变更，不能直接套网上旧版 Source SDK 的版本号。

## 缺实现库中要保留的主要 API

| 模块 | 关键接口/类型/函数 | 关键行为 |
|---|---|---|
| bitmap | Bitmap_t、ImageLoader、TGALoader、TGAWriter | 像素格式转换、大小/步长、TGA 读写、缓冲区所有权 |
| vtf | IVTFTexture、CreateVTFTexture、DestroyVTFTexture | mip/face/frame/resource、序列化、压缩格式与创建/销毁配对 |
| particles | CParticleSystemMgr、CParticleCollection、IParticleSystemQuery、CParticleOperatorInstance | 配置读取、控制点、模拟、内建算子、渲染缓存、定义及实例生命周期 |
| dmxloader | CDmxElement、CDmxAttribute、SerializeDMX、UnserializeDMX、DMXAlloc | 文本/二进制 DMX、属性类型、上下文分配/释放、对象引用 |
| datamodel | IDataModel、IDmElementFramework、CDmElement、CDmAttribute | 元素句柄、属性、序列化、撤销/恢复、编辑/运算/解析阶段 |
| tier2/3 | ConnectTier2Libraries、ConnectTier3Libraries、对应 Disconnect、全局接口指针 | 工厂连接、初始化/退出顺序、引用有效期，以及材质/模型等辅助类 |
| vstdlib | IKeyValuesSystem、KeyValuesSystem、IUniformRandomStream、CUniformRandomStream、Random*、线程池 | 符号表、分配器、确定性随机序列、线程生命周期 |
| tier0 | IMemAlloc、g_pMemAlloc、日志/断言、线程/同步、时钟、命令行、VProf | 跨模块内存归属、线程 TLS、锁、诊断与计时语义 |
| appframework | IAppSystem、CAppSystemGroup 及平台应用包装 | Connect/Disconnect/QueryInterface/Init/Shutdown 生命周期 |
| vpklib | CPackedStore、CPackedStoreFileHandle、读缓存 | VPK 索引/分块、文件句柄、读取缓存和文件格式兼容 |
| shaderlib | CBaseShader、IShaderDLL、GetShaderDLL | Shader 注册、参数、贴图绑定、绘制与动态/静态状态 |
| gcsdk/Steam | CSteamID、GC 客户端/作业接口、SteamAPI_*、SteamInternal_* | ID 解析、回调、上下文与用户/服务器服务，需按实际需求拆分 |

## 已有对象中的实际符号证据

下表按现有 Release 对象的未定义符号与库导出表精确名称匹配。
是不同修饰符号数量，包含函数、全局数据、构造/析构等；不是运行时调用次数、唯一提供者证明或最终链接可达性结论。

| 库 | Client | Server | 代表需求 |
|---|---:|---:|---|
| tier0 | 63 | 70 | 内存、日志、线程/同步等基础 ABI |
| particles | 47 | 12 | 管理器初始化、配置读取、集合创建/模拟/渲染、全局管理器 |
| tier2 | 31 | 8 | Connect/Disconnect、材质/纹理引用、绘制辅助、全局指针 |
| tier3 | 21 | 9 | Connect/Disconnect、模型动画数据、全局 VGUI/模型缓存指针 |
| vstdlib | 12 | 5 | 随机流、Random*、KeyValuesSystem、线程池指针 |
| steam_api64 | 9 | 9 | 上下文、回调、用户/服务器接口获取 |
| bitmap | 4 | 0 | TGA GetInfo/Load/WriteToBuffer、GetMemRequired |
| vtf | 2 | 0 | CreateVTFTexture、DestroyVTFTexture；后续使用通过虚接口发生 |
| gcsdk_sdk | 1 | 1 | CSteamID::SetFromStringStrict |

Shader 项目的 6 个已有对象还匹配到 shaderlib 的 **34 个**符号，包括 CBaseShader 构造、BindTexture、LoadTexture、DrawElements 等。

**直接为零不代表可以删除。**已在整个静态库的对象符号中发现：

- particles → dmxloader：18 个符号候选，涉及 CDmxElement/CDmxAttribute 等。
- vtf → bitmap：18 个符号候选，涉及图像转换等。
- tier2 → datamodel：g_pDataModel、g_pDmElementFramework。

是否最终选入这些库成员，还要进行链接成员/调用可达性分析。

## Bridge 现状与 ARM64 入口

源码已有 40 处显式注册点，覆盖引擎 Client/Server、文件系统、材质、模型、声音、
Trace、静态物体、字符串表、Cvar、事件、场景缓存等；不能把它们全部当成待从零重写。
注册点存在并不证明全部方法行为完整或已支持 ARM64。

可确认的具体平台阻断包括：

- `Bridge/Bridge/SourceMemoryExports.cpp:5` 的编译器/架构限制。
- 同文件 47–48 行明确要求 Release x64、非 _MEMTEST。
- `SourceMemoryExports.cpp` 和 `SourceModuleLoader.cpp` 通过 GetModuleHandleExW / GetProcAddress 访问 Windows DLL。

建议第一阶段以 tier0/vstdlib/tier2/3 的链接契约及已有 Bridge 为基础，再处理 particles/DMX、VTF/bitmap。
datamodel、GC、VPK 和旧 Shader 路径应根据实际被选入的功能确定覆盖范围，不能仅按头文件或库体积整包照搬。

完整声明位置、版本定义、请求/注册位置、已存在对象证据和逐库修饰/反修饰符号见 `inventory.json`、`README.md`、`*-symbols.tsv`。

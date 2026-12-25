# 构建工程结构

## 入口与目录

从引擎仓库根配置工程。根 `CMakeLists.txt` 声明选项和执行顺序，各层入口维护自己的目标；子目录不单独声明 `project()`。

| 目录 | 职责 |
|---|---|
| `CMake/` | 依赖、编译策略、.NET 环境及源码/IDE 分组辅助配置 |
| `Source/Runtime/` | Core、平台服务、资源、物理、渲染、Engine 组合层和独立原生宿主 |
| `Source/Developer/` | 项目工作区、资源导入、脚本构建、迁移、打包、着色器工具及 IDE 导航 |
| `Source/Editor/` | 编辑器窗口、编辑会话、面板、场景创作服务和品牌资源 |
| `Source/Programs/` | Editor、Player 和命令行程序的 11 个入口 |
| `Managed/` | 生产框架、绑定及脚本目录生成工具 |
| `Tools/` | 构建脚本、工程检查和开发辅助工具 |
| `Tests/` | 模块测试、公开头探针、集成测试、基线、夹具及构建检查 |
| `ThirdParty/` | 固定提交的第三方子模块，内部沿用上游命名 |

切换到当前布局时，重新运行工作区根的 `GenerateEngineSolution.bat`，按用途附加 `--tests` 或 `--runtime`，再重新构建。资源 ID 和原有截图基线保持不变。

## 模块边界

[Runtime 入口](../Source/Runtime/CMakeLists.txt) 按服务建立静态库。消费方链接所需的 `Ursa::` 目标，例如 `Ursa::Core` 和 `Ursa::Vfs`。生产模块自动发现 `.cpp/.hpp/.h/.inl`。`Public` 目录提供包含根，`Private` 保存实现和模块私有头。源码内的 `#include` 使用 `<Scene/Scene.hpp>` 等相对公开根的路径。

| 模块 | 直接职责与边界 |
|---|---|
| `Core` | 数学、基础容器、内存、性能分析和日志分发。文件日志由 Vfs 的 `LogSession` 创建并注入 |
| `Vfs`、`Window`、`Rhi` | 各自只链接 Core 和专用依赖。窗口与图形设备通过 `WindowSurface` 交互，Vulkan 实现只在 Rhi 内编译 |
| `Diagnostics` | 截图通道的接口只链接 Core，存储实现私有链接 Vfs |
| `Assets` | 资源解析、序列化和着色器元数据，使用 Vfs，和 Rhi 共享 Core 的绑定描述 |
| `Physics` | 通过碰撞体、姿态和接触数据与场景交互。Jolt 只参与物理库实现 |
| `Rendering` | 读取资源、相机、光照和渲染快照，使用 Rhi、Window 和截图通道。Rendering 与 Editor 私有链接 `GuiBackend`，两者通过其 `Internal` 目录共用 ImGui 渲染器 |
| `Engine` | 场景、应用、绑定和跨模块编排。场景组件与物理状态的转换、渲染快照采集均在此完成 |
| `DotNetHost` | 私有使用宿主 SDK，链接 Engine。Player 的启动、回放及退出流程由此实现 |

`UrsaDeveloper` 私有链接宿主和导入后端。`UrsaPackaging` 和 `UrsaShaderTools` 提供可单独构建的基础工具服务。启用 Developer 时打包服务也可准备完整项目。关闭 Developer 和 Editor 后，Player 的依赖图中没有上述工具服务。`UrsaEditorCore` 暴露启动与场景创作接口，编辑器内部面板和宿主类型留在实现中。

## 模块声明与依赖检查

生产 C++ 工程使用 [ursa_module](../CMake/Modules.cmake)。每个目录由所属目标的 `DIRECTORIES` 声明递归登记，独立文件用 `SOURCES`，配置阶段产生的文件用 `GENERATED`。新增子目录超出已有声明时同步调整入口。以实际 [Developer 声明](../Source/Developer/CMakeLists.txt) 为例，`TYPE`、`LAYER`、`ALIAS`、`FOLDER`、`OUTPUT` 分别控制目标类型、分层、别名、VS 分组与配置输出。公开和私有链接、包含目录、编译定义分别使用 `PUBLIC` / `PRIVATE`、`*_INCLUDES`、`*_DEFINITIONS`。无 CMake 目标的系统库或 SDK 文件用 `SYSTEM`，显式构建顺序用 `DEPENDS`。程序通过 `HOST_RUNTIME` 启用宿主复制和调试配置。

配置结束时从实际 CMake 目标读取直接和接口链接、构建依赖及源码归属，解析别名与 Publish 条件，导出构建目录中的 `UrsaModules.tsv`。该文件由配置覆盖。[模块检查器](../Tools/CheckModules.py) 按各服务的依赖白名单阻止横向和反向依赖，覆盖显式托管桥接目标。依赖闭包检查将静态库的私有链接与接口传播分开。公开头只能使用自己的公开头和公开依赖提供的头。实现可以使用私有依赖，但无法借用依赖的私有头。检查范围为第一方原生源码的直接字面量 include，第三方和宏展开交给编译器检查。绑定快照只在 `UrsaCheckBindingsSnapshot` 下展示，实际原生绑定由 `UrsaBindingsGenerated` 生成。生成文件在 VS 中进入 Generated 筛选器。

配置时和运行 `UrsaProjectStructureCheck` 时均检查模块。修改包含关系后可直接运行结构检查。测试构建从每个库的 Public 头生成独立翻译单元，每个 HeaderChecks 对象库只链接对应的生产库，`UrsaPublicHeaderSmoke` 依赖这些检查。独立负例在 `UrsaModuleContractTests` 中使用微型 CMake 工程验证缺失和重复声明、缺失依赖、重复源码、反向边、环、测试泄漏、越权包含、私有依赖传播和重复生成。

## Editor 职责

- Developer 的 `AssetImportPipeline` 负责项目挂载、编辑工作区引导和导入，`AssetImportQueue` 负责合并请求、延迟触发、后台运行和进度快照。脚本 CLI 和 Editor 通过 `ScriptBuildService::OpenProject` 使用相同的数据库及工具路径。
- `EditorApplication` 负责窗口生命周期与帧编排。Assets、Menus、Gui、Scripts、Ide 和 Imports 实现分别承接资源操作、菜单、绘制、脚本会话、外部编辑器及导入完成通知。场景剪贴板命令由 `SceneSelectionCommands` 处理，面板可见性由 `PanelVisibility` 保存与恢复。
- Inspector 的对象属性、组件操作、对象事务和 Prefab 覆盖单独实现。Scene 将拾取投影、层级拖放与视图状态从绘制代码分离。Project Browser 将设置、搜索、剪贴板操作与缩略图缓存分开。

## CPU 测试工程与 CTest 映射

`ursa_add_cpu_tests` 将同目录、链接需求与运行条件相同的独立翻译单元组成一个 VS 工程。`FooTests.cpp` 实现 `int RunFooTests()`，成功时显式返回 0。生成的 main 只接受一个用例名 `UrsaFooTests`，缺少参数、多个参数或未知名称均返回 2。CTest 仍为每条记录启动新进程。需要独立宿主、窗口、GPU、锁、构建步骤或特殊输出协议的程序保持独立。切换后重新生成测试解决方案，旧构建目录中残留的同名 exe 不再是执行入口。

| 新构建目标 | 原构建目标名，同时也是保留的 CTest 名称 |
|---|---|
| `UrsaEngineApplicationCpuTests` | `UrsaMemoryFrameTests`、`UrsaFrameSchedulerTests`、`UrsaSceneBuildSettingsTests` |
| `UrsaEngineMaterialCpuTests` | `UrsaMaterialTests`、`UrsaShaderMaterialTests` |
| `UrsaEngineMeshCpuTests` | `UrsaMeshTests`、`UrsaMeshComponentTests` |
| `UrsaEngineRenderingCpuTests` | `UrsaRenderCommandProtocolTests`、`UrsaRenderSceneTests`、`UrsaShaderPassSelectionTests`、`UrsaGraphicsSettingsTests` |
| `UrsaEngineSceneCpuTests` | `UrsaGameObjectTests`、`UrsaLightingTests`、`UrsaPhysicsTests` |
| `UrsaEngineSerializationCpuTests` | `UrsaAnimationResourceTests`、`UrsaArchiveTests` |
| `UrsaEngineSerializationStorageCpuTests` | `UrsaSerializationBaseTests`、`UrsaCustomComponentTests` |
| `UrsaEngineShaderCpuTests` | `UrsaShaderSourceTests`、`UrsaShaderVariantTests` |
| `UrsaEngineShaderLibraryCpuTests` | `UrsaShaderSourceLibraryTests`、`UrsaShaderAssetTests` |
| `UrsaRuntimeCoreCpuTests` | `UrsaProfilerCompileTests`、`UrsaEastlAllocatorTests`、`UrsaMemoryAllocatorTests`、`UrsaTemporaryAllocatorTests`、`UrsaMemoryFactoryTests`、`UrsaStringInteropTests` |

```powershell
cmake --build Build/VS2026-Tests --config Debug --target UrsaEngineApplicationCpuTests
ctest --test-dir Build/VS2026-Tests -C Debug -R '^UrsaFrameSchedulerTests$' --no-tests=error --output-on-failure
ctest --test-dir Build/VS2026-Tests -C Debug -L fast -j 3 --no-tests=error --output-on-failure
```

## 产品边界

`URSA_BUILD_PLAYER` 默认开启，单独登记 `UrsaScriptPlayer`。它链接 `Ursa::DotNetHost`，只需运行时框架。宿主构建 `UrsaManagedHostAssemblies`，开发工具另行构建 `UrsaManagedEditorAssembly`、脚本目录和分析工具。仓库根的 `global.json` 选择已安装的稳定版 .NET 10 SDK。

`URSA_BUILD_DEVELOPER` 首次配置时跟随 `URSA_BUILD_EDITOR`，可显式开启并关闭 Editor。导入、迁移、脚本编译、项目打包和 Editor 共用开发层。现有模块相对头文件路径与 `Ursa::Editor` 命名空间保留，用户项目无需迁移资源。关闭 Developer 后 `UrsaPak` 仍提供底层打包功能。`UrsaSceneAuthor` 使用 Editor 的 `SceneDraft` 校验和保存逻辑，随 Editor 构建。

`URSA_BUILD_EDITOR` 默认开启，要求 Developer 开启。测试注册由 `URSA_BUILD_TESTS` 和目标是否存在共同决定。开发工具可以独立构建，例如从 Engine 根执行以下命令。

```powershell
cmake -S . -B Build/Developer -G "Visual Studio 18 2026" -A x64 -T v145 -DURSA_BUILD_DEVELOPER=ON -DURSA_BUILD_EDITOR=OFF -DURSA_BUILD_PLAYER=OFF -DURSA_BUILD_TESTS=OFF
cmake --build Build/Developer --config Debug --target UrsaAssetImport UrsaScriptCompile UrsaPak
```

## Visual Studio 分类

Windows 开发基线为 VS2026/v145 与 CMake 4.4.5+。统一 Engine 与 Demo 的开发请从工作区根运行 `GenerateEngineSolution.bat`，它在新的 `Engine/Build/VS2026` 中完成必要工具引导及项目配置，再打开 `UrsaEngine.slnx`。不要把 VS2022 缓存直接切换生成器。CMake 4.4.5 默认生成的 `.slnx` 与旧 `.sln` 均由结构检查识别。

生成入口采用 bat + Python 3.11+，默认使用仓库自带 Python。`--build-dir`、`--project-dir`、`--runtime` 和 `--tests` 可从 bat 直接传入；CMake 直接调用 Python 生成 SDK 工程。`UrsaProjectStructureCheck` 也使用 Python，旧 ps1 接口保留兼容转发。常规生成不要求 PowerShell；既有格式检查和可选自动化测试仍保留其脚本依赖。

引擎仓库和项目目录可以分别通过 `URSA_ENGINE_DIR`、`URSA_PROJECT_DIR` 环境变量，或 `--engine-dir`、`--project-dir` 参数传给生成入口。CMake 接收同名 PATH 缓存变量；引擎目录同时用于 `-S`，两者必须指向同一源码树。内部源码发现仍以实际 CMake 源码根为准。VS 的 Editor/Player/脚本编译工作目录使用 `URSA_ENGINE_DIR`，项目调试参数、脚本工程及打包使用 `URSA_PROJECT_DIR`。

`Managed/Framework` 分类中的 SDK 工程从原始 csproj 元数据生成，文件通过 Link 指向原始 `Engine/Managed`；`Projects/Demo` 的 Game/EditorScripts 指向 Assets。正式引擎程序集位于 `<build>/Managed/<配置>`，IDE 框架检查产物在 `<build>/Ide/Managed/Build/<工程>/<配置>`，项目 IDE 产物在 `Demo/Library/ScriptIDE/Build`。单独构建 `UrsaEditor` 不要求编译 Demo IDE 工程；单独右键构建一个 C# 项目只检查对应项目与项目引用，不发布游戏脚本。完整流程见 [统一开发工作区](UnifiedDevelopment.md)。

正式托管框架用 MSBuild `PathMap` 统一输出目录在编译器中的路径标识，避免同一源码、SDK 和配置在不同构建目录下产生不同的框架指纹。手写源码路径仍指向原文件。首次切换到本版本时，请用新工具重新准备旧工作区的松散内容和包，不需要修改项目源文件。

正式框架直接编译原始 `Managed/*.csproj`，使用 `<build>/Managed/Artifacts` 隔离中间产物，停止复制 `Managed/Source`。正式 PDB 的手写源码路径和校验和对应原始文件；绑定生成代码继续位于 `<build>/Bindings/<配置>`。

VS2026 工程通过 `DirectoryBuildPropsPath` 显式导入引擎根 `Directory.Build.props`，包括仓库外的 build root。VC CustomBuild/CustomBuildStep 的 stdout 和 stderr 使用 UTF-8 解码，保留 dotnet 的中文日志；只切换终端代码页不能更改 MSBuild 管道的默认 OEM 解码。启用 .NET 的原生宿主通过 `CMake/ManagedDebugger.props` 默认使用 CoreCLR 混合调试，保留用户的显式调试器选择。

`Programs` 放置 Editor、Player、导入、脚本编译和打包入口，默认启动 Editor，未构建 Editor 时优先启动 Player。库与辅助目标按 Runtime、Engine、Developer、Editor、Tools、Tests、Managed 和 ThirdParty 分类。项目内 filter 使用源码相对引擎仓库根的真实目录，例如 `Source/Runtime/Core/Public/Core/Memory`、`Source/Runtime/DotNetHost/Private/Scripting/DotNet` 和 `Tests/Editor/Scene`，Public 与 Private 分别对应磁盘目录。

源码登记与 filter 使用同一集合；只修改 `.filters` 不能补齐未登记的头文件。生成的 `.sln/.vcxproj/.filters` 由 CMake 管理，修改配置后重新生成。

```powershell
cmake -S . -B Build -G "Visual Studio 18 2026" -A x64 -T v145
cmake --build Build --config Debug --parallel --target UrsaEditor UrsaScriptPlayer
cmake --build Build --config Debug --target UrsaProjectStructureCheck
```

Editor 位于 `Build/Editor/Debug/UrsaEditor.exe`，Player 位于 `Build/Debug/UrsaScriptPlayer.exe`，导入工具位于 `Build/Editor/Debug/UrsaAssetImport.exe`。其他配置将 Debug 替换为相应配置名。MSVC 默认启用 `/MP`，构建入口同时使用 `--parallel` 调度多个目标。

工作区根的 `GenerateEngineSolution.bat` 会显式开启 `/MP`，覆盖旧 Build 缓存中的并行关闭设置。默认保留 Editor、Player、导入和打包工具，使用 `URSA_BUILD_TESTS=OFF` 避免整解决方案构建连带编译全部测试；`--tests` 在 `Build/VS2026-Tests` 中生成测试解决方案，`--runtime` 在 `Build/VS2026-Runtime` 中配置独立 Player，跳过 Demo IDE 引导。两个参数互斥。日常与测试工程仍共用项目的 `Library/ScriptIDE`，切换活动工作区时请从对应入口重新生成关联。直接运行 CMake 的测试默认值保持原样。

在 VS 中右键所需的 Editor、Player 或工具目标并选择 **Build**，会构建该目标及其依赖；**Build Solution** 会构建当前配置勾选的全部目标。命令行可使用上面的 `--target` 选择一个或多个目标。Debug 和 Release 使用各自的编译产物，切换配置后的首次构建仍需要编译对应依赖。

Tracy 的版本和 Git 提交号只传给 `Source/Runtime/Core/Private/Core/Profiler.cpp`。提交后重新生成解决方案时，提交号变化只使该文件重新编译，再更新受影响的库和链接产物。

## 测试与准备步骤

`Tests/CMakeLists.txt` 调度各层测试，每个模块就近登记独立测试入口、链接、定义和 fixture。共享辅助头文件与实现由 `UrsaTestFixtures` 持有，测试通过链接获得 include 路径，生产目标不会继承测试辅助代码。

测试通过 `LABELS` 标记实际目录，原有测试名称保持可用于 `-R` 过滤。编译测试不会执行资源导入；只有读取导入内容的测试依赖 `UrsaTestContent`，项目集成测试依赖 `UrsaTestSample` 及其所需脚本/打包准备步骤。纯 CPU 测试不附加资源 fixture。

```powershell
../GenerateEngineSolution.bat --tests
cmake --build Build/VS2026-Tests --config Debug --parallel 4 --target ALL_BUILD -- /nodeReuse:false /restore
ctest --test-dir Build/VS2026-Tests -C Debug -j 3 --no-tests=error --output-on-failure
# 按模块复测
ctest --test-dir Build/VS2026-Tests -C Debug --output-on-failure -L "Tests/Runtime/Core"
ctest --test-dir Build/VS2026-Tests -C Debug --output-on-failure -L "Tests/Editor/Scene"
ctest --test-dir Build/VS2026-Tests -C Debug --output-on-failure -R "UrsaProject(Structure|Discovery)Tests"
```

完整解决方案构建时使用 `/restore` 还原 IDE 中的全部 SDK 工程，包括只在测试工作区出现的工程。

托管测试直接编译 `Tests/Managed` 下的原始 csproj，引用原始框架和 Docs/Examples；中间产物位于 `<build>/Tests/Managed/Artifacts`，可运行测试位于 `<build>/Tests/Managed/<配置>`。生产程序集仍位于 `<build>/Managed/<配置>`，测试夹具通过独立 `UrsaManagedTestAssemblies` 目标复制 DLL/PDB 到该目录的 `TestScripts`。关闭 `URSA_BUILD_TESTS` 时不构建测试程序集、不添加 CTest 准备步骤。`UrsaManagedSourceSymbolsTests` 校验正式 DLL/PDB 身份、原始源码路径及校验和。

```powershell
cmake -S . -B Build/Production -DURSA_BUILD_TESTS=OFF
cmake --build Build/Production --config Release --parallel --target UrsaEditor UrsaScriptPlayer
```

VS 结构检查会核对目标文件夹、头文件/源文件登记、filter 路径、重复编译与测试关闭状态。增删检查在 Build 内的隔离源码副本中运行，不修改实际模块文件。

## 第三方路径迁移

依赖父目录使用 `ThirdParty`。`.gitmodules` 的 `path` 和 gitlink 已迁移，子模块逻辑名称可以保留旧名称；它们用于 Git 元数据身份，不是源码目录路径。

```powershell
git submodule update --init --recursive
git submodule status
```

从旧版本切换后重新运行 CMake，旧生成工程中的 `third_party` 路径已失效。本次保留 11 个子模块的固定提交及声明远端；第三方上游源码和依赖版本未更新。旧独立 Git 元数据备份在迁移工作区的 Build 内，不纳入源码提交。测试和子模块对比基线位于 `Tests/Build/ProjectBaseline.json`。

托管构建目录改变后，新程序集的内容指纹可能变化。已有项目的 Player 内容需由当前构建的导入工具重新准备；Player 的旧内容检查仍然有效，普通程序构建不会代替导入。

```powershell
Build/Editor/Debug/UrsaAssetImport.exe --project ../Demo --configuration Debug
Build/Debug/UrsaScriptPlayer.exe --project ../Demo --scene Snake/Snake.ursascene
```

## 历史迁移验收（2026-10-11，VS2022）

2026-10-11，Windows x64 / VS 2022，使用全新的 `Build/Structure` 验证完整 Editor、.NET 和 Tracy 配置：

- Debug/Release 均完成全量及最终增量构建，成功构建日志中无编译警告。
- 保留原有 113 个测试名称，新增 3 个工程结构用例。Debug/Release 各通过完整的 115 项测试，以及随后注册的错误 filter 检测用例，合计覆盖 116 项。
- VS 检查通过：109 个登记的第一方工程、354 个 C++ 文件项，分类和 filter 与磁盘一致。隔离用例验证默认完整构建会检测文件增删，错误 filter 会被拒绝。
- `Build/StructureNoTests` 验证测试 OFF、Tracy OFF 的 Editor/Player 构建；无测试目标、测试程序集或导入内容。`Build/StructureNative` 验证 Editor/.NET/Tracy 均关闭的原生构建与代表性 CPU 测试。
- 实际 Demo 的通用 Debug/Release Editor 正常打开并关闭；编辑器窗口测试完成三次 Run/Pause/Resume/Stop，最小化期间 GUI 帧数为 0。显式刷新当前构建的托管内容后，Debug Snake、材质展示和 Release Snake Player 均正常退出。
- C++ 格式检查通过，两个 benchmark 正常执行，11 个第一层子模块初始化检查及固定提交对比通过，Demo 源码状态保持干净。

测试运行目录统一使用引擎 Build 根，测试配置入口显式创建隔离 Temp，资源 fixtures 按实际需求配置。验收全量构建重试时使用 `--parallel 2` 控制同时编译的项目数；默认多核策略保持有效。原始日志保存在此次工作区的 Build 内，不纳入源码提交。

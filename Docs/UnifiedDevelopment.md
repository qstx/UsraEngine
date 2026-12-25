# VS2026 统一开发工作区

## 环境与生成

需要 VS2026（18.x）的 Desktop development with C++、v145、CMake 4.4.5+、.NET 10 SDK/运行时、Python 3.11+，以及引擎已有的 Vulkan SDK 和第三方子模块。bat 默认使用仓库自带的 `Engine/Tools/Python/3.11.17/python.exe`，无需另装 Python；没有自带解释器时使用 PATH 中的 `python`。可用环境变量 `URSA_PYTHON` 指定解释器的完整路径（值不含额外引号或参数）。

从包含 Engine 与 Demo 的工作区根运行：

```bat
rem 日常统一工作区（默认 Build/VS2026）：
GenerateEngineSolution.bat
rem 独立测试工作区（默认 Build/VS2026-Tests）：
GenerateEngineSolution.bat --tests
rem 仅 Runtime/Player 工作区（默认 Build/VS2026-Runtime）：
GenerateEngineSolution.bat --runtime
```

日常入口生成 `Engine/Build/VS2026/UrsaEngine.slnx`。解决方案同时包含 Runtime/Engine/Developer/Editor C++、Managed 下的引擎 C# 框架，以及 Projects/Demo 下的 Ursa.Game 与 Ursa.EditorScripts。`--tests` 使用独立的 `Engine/Build/VS2026-Tests`，内容与日常工作区相同并额外包含测试工程。`--tests` 与 `--runtime` 互斥，同时传入会在检测工具链或写入任何生成物之前报错。CMake 4.4.5 默认使用 slnx，既有桥接和检查也支持 sln。

`--runtime` 直接配置 `Engine/Build/VS2026-Runtime`，并显式传入 `-DURSA_BUILD_EDITOR=OFF`、`-DURSA_BUILD_DEVELOPER=OFF`、`-DURSA_BUILD_PLAYER=ON`、`-DURSA_BUILD_TESTS=OFF` 和 `-DURSA_WORKSPACE_BOOTSTRAP=OFF`。它不先构建 UrsaScriptCompile、不生成 Demo IDE 工程，也不改写 `Demo/Library/ScriptIDE`。Runtime 不要求项目目录。提供 `--project-dir` 或 `URSA_PROJECT_DIR` 时会传入 `-DURSA_PROJECT_DIR`，供 Player 在 VS 中以项目参数调试。未提供时仍传入空的 `-DURSA_PROJECT_DIR=`，清掉复用缓存中的旧项目。配置完成后运行 `Tools/CheckProjectStructure.py` 校验 Player 解决方案。日常和测试入口则显式传入 `-DURSA_BUILD_EDITOR=ON`、`-DURSA_BUILD_DEVELOPER=ON`、`-DURSA_BUILD_PLAYER=ON`，并由 `--tests` 决定 `-DURSA_BUILD_TESTS` 为 OFF 或 ON。

日常和测试入口首次生成会先配置并构建 Debug 的 UrsaScriptCompile，再复用资产数据库生成项目工程，准备 Debug/Release/Publish 的框架 IDE 绑定，最后完成 CMake 解决方案和关联发布。这个过程不编译 Demo 游戏脚本，不导入资源；错误的游戏脚本也能在生成的 IDE 中修复。旧 `Engine/Build` 中的 VS2022 缓存会保留，生成器不会自动删除或复用它。

统一工作区生成 Debug、Release、Publish 三种配置。Debug/Release 开启基础 Tracy，Publish 编译期剔除；Deep Profiling 单独控制，详见 [构建配置](BuildConfigurations.md)。

指定其他引擎仓库、项目或构建根仍可使用同一个 bat（路径有空格时加引号）：

```bat
GenerateEngineSolution.bat --build-dir "G:\Work\Ursa Build" --project-dir "G:\Work\My Game" --tests
GenerateEngineSolution.bat --runtime --project-dir "G:\Work\My Game"
GenerateEngineSolution.bat --engine-dir "G:\Work\Engine" --project-dir "G:\Work\My Game"
GenerateEngineSolution.bat --help
rem 也可直接调用 Python：
Engine\Tools\Python\3.11.17\python.exe Engine\Tools\GenerateSolution.py --tests
Engine\Tools\Python\3.11.17\python.exe Engine\Tools\GenerateSolution.py --runtime --build-dir "G:\Work\Runtime Build"
```

显式 `--build-dir` 对日常、测试和 Runtime 都覆盖对应默认目录。

也可以在调用前设置变量：

```bat
set "URSA_ENGINE_DIR=G:\Work\Engine"
set "URSA_PROJECT_DIR=G:\Work\My Game"
GenerateEngineSolution.bat --tests
```

`URSA_ENGINE_DIR` 表示引擎仓库目录。顶层 `GenerateEngineSolution.bat` 显式向下传递引擎和项目目录，优先级为命令行参数、同名环境变量、该 BAT 所在工作区下的 `Engine` 和 `Demo`。因此从其他工作目录调用，或只更换引擎路径时，默认项目仍是当前工作区的 Demo。Python 再将引擎目录同时传给 CMake `-S` 和 `-DURSA_ENGINE_DIR`。选定项目时把它传给 `-DURSA_PROJECT_DIR`。

直接调用 `Engine/Tools/GenerateSolution.bat` 或 Python 时，日常和测试入口未指定项目仍使用所选引擎旁的 Demo。Runtime 入口没有默认项目，只有显式 `--project-dir` 或 `URSA_PROJECT_DIR` 才把非空项目传给 CMake，未指定时传 `-DURSA_PROJECT_DIR=` 以清空缓存。工作区根的 BAT 仅为日常和测试入口指定工作区内的 Demo 作为默认项目。各入口的默认构建目录均随选定引擎变化：日常为 `<engine>/Build/VS2026`，`--tests` 为 `<engine>/Build/VS2026-Tests`，`--runtime` 为 `<engine>/Build/VS2026-Runtime`。VS 中 Editor、Player 和脚本编译工具的工作目录使用该引擎仓库路径。

完成日常或测试入口的首次工作区引导后，也可直接重新配置：

```bat
cmake -S "%URSA_ENGINE_DIR%" -B "%URSA_ENGINE_DIR%\Build\VS2026" ^
  -DURSA_ENGINE_DIR="%URSA_ENGINE_DIR%" -DURSA_PROJECT_DIR="%URSA_PROJECT_DIR%"
```

CMake 将两个缓存变量规范化为绝对路径，检查引擎变量与 `-S` 指向同一源码树、项目包含 Assets 目录。切换引擎仓库时使用对应的新构建目录。

VS 自定义构建任务按 UTF-8 解码 dotnet 的标准输出和错误输出，中文还原、构建及诊断信息可以直接保留。CMake 显式导入引擎的 `Directory.Build.props`，因此仓库外的构建目录也适用。更新配置后重新运行 bat，已打开的 VS 接受工程重新加载即可；无需更改 Windows 的系统区域设置。若暂时使用旧工程，可在 cmd 中先执行 `set "DOTNET_CLI_UI_LANGUAGE=en"` 再运行 bat，临时使用英文 dotnet 日志。

日常和测试入口准备 IDE 框架绑定时，从 Engine 根目录执行 `dotnet build`，让 `Engine/global.json` 选择仓库固定的 .NET 10 SDK。即使机器还安装了 .NET 11，生成流程仍使用该文件选定的 SDK。

bat 只负责选择解释器与转发参数；阶段调度、工具链检测、C# XML/JSON 生成和结构检查由 Python 标准库实现。`Engine/Tools/GenerateSolution.bat` 提供同样参数。第一方测试、Tracy MCP 发布和格式检查也使用 Python，不再要求安装 PowerShell。VS 自动化验收继续调用已有的 C# 控制器，因此仍需要 VS2026 与 .NET 10。

不绑定游戏项目时可直接配置 Engine；托管框架和宿主固定提供。日常或测试入口生成绑定项目的完整统一工作区前，应先完成工具引导。Runtime 入口可在不提供项目目录时直接配置 Player。

## 编辑与刷新

解决方案中的 C++、引擎 C# 和项目脚本均指向原始源码。C# 框架工程保留原始 csproj 的编译设置与依赖，Demo 通过 ProjectReference 引用 Runtime/Rendering/Bindings，EditorScripts 另外引用 Game 与 Editor。Game 不引用 Editor 专属 API。

新增、删除或跨 Editor 目录移动脚本后，运行中的 Editor 会按既有资产刷新流程同步工程；Editor 关闭时重新运行生成入口即可。没有变化时不改写工程文件。删除项目 Library 后，生成入口或当前构建的 Editor 可从引擎工作区描述恢复关联；失效关联会提示重新生成，不静默打开旧工作区。

在 Ursa Editor 的 Edit > External Tools 中选择 VS2026 并保存。双击脚本、点击带行列位置的编译诊断或 Open C# Project 会定位到同一个统一解决方案。已有的用户 IDE 偏好不会被覆盖；若之前选的是 VS2022，需要自行改选 VS2026。未关联项目和其他编辑器继续使用独立脚本工作区。

## 构建与运行

```powershell
cmake --build Engine/Build/VS2026 --config Debug --parallel 3 --target UrsaEditor UrsaScriptPlayer
cmake --build Engine/Build/VS2026-Tests --config Debug --parallel 3 --target UrsaScriptPlayer
cmake --build Engine/Build/VS2026-Tests --config Debug --parallel 4 --target ALL_BUILD -- /nodeReuse:false /restore
cmake --build Engine/Build/VS2026-Runtime --config Debug --parallel 3 --target UrsaScriptPlayer
# 仅检查 Demo IDE 工程及其 C# 项目引用：
dotnet build Demo/Library/ScriptIDE/Projects/Editor/Ursa.EditorScripts.csproj -c Debug
```

VS 的 Debug/Release/Publish 映射到相应原生 x64 与托管 Any CPU 配置。引擎 CMake 目标生成正式框架；IDE 项目有独立输出，不覆盖正式框架或项目发布：

| 内容 | 位置 |
|---|---|
| 日常统一解决方案 | Engine/Build/VS2026/UrsaEngine.slnx |
| 测试统一解决方案 | Engine/Build/VS2026-Tests/UrsaEngine.slnx |
| Runtime 解决方案 | Engine/Build/VS2026-Runtime/UrsaEngine.slnx |
| 引擎托管 IDE 工程 | 构建目录/Ide/Managed |
| IDE 框架输出与绑定 | 构建目录/Ide/Managed/Build/工程/配置 |
| 正式引擎框架 | 构建目录/Managed/配置 |
| 正式框架中间产物 | 构建目录/Managed/Artifacts |
| 正式脚本目录工具 | 构建目录/Managed/Tools/配置 |
| Demo IDE 工程/检查产物 | Demo/Library/ScriptIDE |
| Demo 正式脚本产物和清单 | Demo/Library/ScriptBuild |

表中的构建目录是上述日常、测试或 Runtime 的默认目录，也可以由显式 `--build-dir` 指定。

`Demo/Library/ScriptIDE` 是 Demo 项目自身的共享 IDE 生成物，不随 VS 构建目录分开。日常和 `--tests` 即使使用 `Build/VS2026` 与 `Build/VS2026-Tests`，也都会刷新这同一份工程以及其中的 `UnifiedWorkspace.json` 关联，后运行的日常或测试入口决定 Editor 和外部工具当前指向哪个统一解决方案。`--runtime` 不进入这条生成流程，因此不会改写或替换已有 Demo IDE 工程与关联，也不提供 Demo 的脚本 IDE 工程。若要让 Demo 重新指向某个统一工作区，重新运行对应的日常或测试入口。需要同时保留互不影响的 Demo IDE 生成物时，应使用独立的项目副本。

日常和测试统一工作区中的 IDE Build 用于编译检查。运行游戏或 Editor 扩展前，仍需通过 Editor 正式脚本构建与内容校验。Runtime 工作区用于构建和调试 Player，不生成 Demo IDE 工程。修改引擎托管 API 或原生绑定后，先构建正式引擎目标并重启宿主，再重新编译项目脚本；单独构建 IDE C# 工程不会替换已加载的框架。

正式构建和 IDE 均编译 `Engine/Managed` 的原始源码，各自隔离输出；正式构建不再复制 `Managed/Source`。正式 PDB 的手写源码路径和校验和对应解决方案中的文件。旧构建树遗留的源码暂存目录已不被使用，可在停止相关程序后清理；`Bindings` 和 artifacts/obj 下的自动生成 `.g.cs`、AssemblyInfo 等仍是正常构建产物。

## 调试

使用 `--runtime` 时，以 Player 可执行目标为启动项。生成时通过 `--project-dir` 或 `URSA_PROJECT_DIR` 选定项目后，CMake 会把这个目录传给 Player 的 VS 调试参数。未提供项目时传入空值，Player 不预设项目参数。Runtime 不生成 Demo IDE 工程，因此调试项目脚本前仍需由日常或测试工作区完成正式脚本构建。

以 UrsaEditor 为启动目标，选择 Debug/x64 并按 F5。启用 .NET 的原生宿主默认使用 **混合（.NET Core）**（`NativeWithManagedCore`）；用户显式设置的调试器类型仍会保留。若已有本机设置使用“仅本机”，到项目属性 > 配置属性 > 调试 > 调试器类型改为混合（.NET Core）。附加到已有 Editor PID 时，同时选择 Native 与 Managed (.NET Core/.NET)。C++ 使用当前配置原生 PDB，游戏和 Editor 扩展使用正式 Debug 构建的 Portable PDB。符号窗口中的模块应使用正式程序集对应的符号。

等待 Editor 的编辑环境和托管渲染加载完成后，在解决方案 `Managed/Framework/Ursa.Rendering` 的原始 `RenderPipeline.cs` 中给 `RenderInternal` 设置断点，首次 Play 前即可命中。游戏 Update 等 Play 回调仍需进入 Play；渲染断点不需要以 Play 激活。原生宿主的“自动”调试器选择不能保证从冷启动启用 CoreCLR 混合调试。修改框架后应重建正式目标并重启 Editor，符号来自正式构建而非 IDE 检查输出。

Run 中修改脚本保持现有版本；Stop 后等待正式编译及编辑环境重载完成。External Tools 的 `Editor script session` 标识当前编辑会话，磁盘 DLL 更新本身不代表该会话已切换。框架修改需要重建正式目标并重启宿主。

VS2026 已验证保持 Native 与 Managed 同时附加完成 Stop/重载。外部修改源码时，重新载入已保存的文件并核对当前符号，必要时重新绑定断点；未保存缓冲区应先自行处理。打开的 C# 文件及断点位置应属于 Game、EditorScripts 或相应框架 csproj。桥接等待项目加载后从工程成员打开文件，避免将未加载的源码当作杂项文件。

自动化 IDE 验收会记录本次启动的 VS 和测试宿主进程，在成功、失败或超时后关闭它们，并清理本次新增的断点。复用已有 VS 时，保留该实例和原有断点。

可选的冷启动验收使用独立解决方案副本，以真实 F5 启动 Editor，等托管运行时就绪后才添加 RenderInternal 断点，记录首次 Play 前的源码、csproj、调用栈与局部变量。先完成 Debug Editor 构建，再从工作区根运行：

```powershell
Engine/Tools/RunPython.bat Engine/Tests/Editor/Scripting/RunPrePlayRenderDebugAcceptance.py `
  --build-directory Engine/Build/VS2026 `
  --visual-studio-install-directory "E:/Microsoft Visual Studio/18/Professional"
```

clang-format 继续要求版本 19，可通过 `Tools/Format.py --clang-format-path <clang-format19.exe> --check` 指定；VS2026 随附的其他版本不能代替此格式约束。

本机工具链、回归和真实 IDE 证据见 [VS2026 统一开发验收](VS2026UnifiedDevelopmentAcceptance.md)。

# Runtime 玩法基础 · M1 首批

## 试用第三人称移动

将 [ThirdPersonMovement.cs](Examples/ThirdPersonMovement.cs) 放入项目的 `Assets/Scripts/`，挂到直立的角色或立方体上。给另一个根对象添加 CameraComponent，拖到脚本的 FollowCamera 字段。按 W、S 前进后退，A、D 横移，左右方向键控制偏航。相机在 LateUpdate 对准角色上方 1 个单位的位置。

在 Game 画面内单击右键锁定光标，水平移动鼠标控制偏航，按 Esc 释放。默认每像素旋转 0.2°，方向键每秒旋转 120°。斜向和直行速度均为每秒 5 个单位。示例直接写入世界坐标，可穿过障碍。B02 将位移交给角色控制器。

## Player 玩法回放

使用 `--hidden --frames 61 --replay Replay.json` 启动。Player 在回放期间从窗口事件维护按住状态，初始聚焦，按键和鼠标按钮保持到松开。Focus 事件可模拟失焦和恢复，跨失焦仍按住的键需要松开再按。回放输入继续经过 GUI 消费和固定步调度。回放按固定步长推进，默认 60 FPS。用有限正数 `framesPerSecond` 指定频率。按帧截图和差异矩形见[视觉回归](RuntimeGuiValidation.md#固定步长与视觉回归)。场景切换的激活帧仍清空时间增量。

```json
{
  "format": "UrsaFrameReplay",
  "version": 1,
  "framesPerSecond": 60,
  "steps": [
    {"frame": 1, "events": [{"type": "KeyDown", "key": 6}]},
    {"frame": 31, "events": [{"type": "Focus", "focused": false}]},
    {"frame": 41, "events": [{"type": "Focus", "focused": true}]},
    {"frame": 61, "events": [{"type": "KeyUp", "key": 6}]}
  ]
}
```

ReplayResult.json 标注注入输入并记录指定帧的脚本字段。实际窗口切换、系统光标锁定及浮动窗口仍需单独验证。

## 键鼠输入与光标

在 Update 开头读取一次 `Input.Current`。它返回只读值快照，访问其中的按键、鼠标和轴无需再次跨语言调用。单项查询也可以直接用 `Input.GetKeyDown` 等静态方法，每次会重新读取快照。

```csharp
InputSnapshot input = Input.Current;
if (!input.IsFocused) return;
float forward = input.GetAxisRaw(InputAxis.Vertical);
bool attack = input.GetMouseButtonDown(MouseButton.Left);
Vector2 aim = input.MouseDelta;
```

- Horizontal 使用 A、D，Vertical 使用 S、W。相反方向同时按下得到 0。MouseX、MouseY 是本帧像素位移，ScrollWheel 是滚轮纵向增量。鼠标位移无需再乘 DeltaTime。
- 在可见的 Game 输出中，MousePosition 以游戏画面左下角为原点，向右、向上为正，单位为目标像素。OnGUI 事件仍使用左上角原点。锁定时位置报告画面中心，位移继续跟踪鼠标。
- GetMouseButton、GetMouseButtonDown、GetMouseButtonUp 分别查询按住、按下和释放。左、中、右键使用 MouseButton 枚举。两次轮询之间完成的点击可以在同帧同时出现按下和释放。一次采样内的多次按下合并为一个布尔值。
- GUI 先处理事件。消费的按键、点击和滚轮不传给玩法。失焦或 Editor Pause 会释放游戏锁定的光标，恢复时重新采样位置，已按住的按键和鼠标键须松开再按。需要重新捕获时再次单击右键。
- [帧调度器](../Source/Runtime/Engine/Private/Application/SceneFrameRunner.cpp) 只向同帧的首个 FixedUpdate 提供瞬时输入。Update、LateUpdate 分别能读到完整快照。只在一个阶段触发攻击。若物理需要响应点击，在 Update 记录请求，下一次 FixedUpdate 处理并清空，避免无固定步的帧漏掉点击。

新版绑定以 GetInput 替换原生 GetKey。同步重新构建引擎、Player、Editor 和脚本程序集，无需转换场景或 Prefab。

### 窗口复查

在独立 Player 和 Editor Play 分别测试按住 W 后切出再切回、右键锁定后移动和 Esc 释放、点击 OnGUI 按钮、暂停时滚轮操作及恢复。检查没有补发移动、攻击或镜头跳变。Editor 另需复查缩放和独立浮动 Game 窗口中的坐标，以及 Stop 后桌面光标可用。

## 数学与空间

[C++ GameObject](../Source/Runtime/Engine/Private/Scene/GameObject.cpp) 是变换状态的唯一来源。世界矩阵与世界旋转分别按需缓存。修改局部 TRS 或提交换父级时，当前节点和后代的缓存失效。世界旋转通过组合单位四元数计算，不从可能带剪切的矩阵提取。读取 LocalToWorldMatrix、读取或写入 Rotation 各调用一次原生绑定。若同一帧需转换多个点，可先取出矩阵，再用 MultiplyPoint3x4 批量计算。矩阵值是取值当时的快照。

这批变更新增 Runtime 绑定，需配套构建原生宿主和托管程序集。场景及 Prefab 继续只保存局部 TRS。

调用次数回归见 [RuntimeSceneTests](../Tests/Managed/Ursa.ManagedHost.ProtocolTests/RuntimeSceneTests.cs)。以一个父节点、一个子节点为例，旧实现读取子节点世界矩阵或世界旋转各需两次 GetLocalTransform 和两次 GetParent。现在每次读取仅调用一次绑定。测试统计的是模拟绑定入口调用次数，帧耗时仍需在真实场景采样。

- X 向右，Y 向上，玩法前向为 +Z。角轴和 Euler 使用度，Euler 顺序为 Z、X、Y。Mathf 三角函数使用弧度。四元数相乘时先应用右侧旋转。比较旋转效果可用 Quaternion.Angle 或比较旋转后的轴。
- 向量长度不超过 `1e-5` 时 Normalized 返回零。向量的 `==` 允许微小误差，Equals 和哈希按分量精确比较。Lerp 限制插值参数到 [0, 1]，LerpUnclamped 可外推。
- 矩阵按列存储，使用列向量。`Matrix4x4.TRS(p, q, s)` 等价于 `T * R * S`。TransformPoint 包含平移、旋转和缩放，TransformVector 忽略平移，TransformDirection 仅组合层级旋转。父节点非均匀缩放时，这三者不可互换。
- Parent 赋值沿用 GameObject 的规则，保留局部 TRS。仿射矩阵行列式绝对值不超过 `1e-6` 时与原生 InverseAffine 一样拒绝求逆。TryInverse 返回 false，Inverse 和逆向点、向量转换抛出 InvalidOperationException。方向转换无需矩阵求逆。
- Transform.LookAt 让 +Z 朝向目标。原生相机以局部 −Z 观察场景，应使用 CameraComponent.LookAt 和 ViewDirection。相机父节点存在非均匀缩放时，先将视线转换到父节点空间。相机及其祖先应使用可逆变换。
- Ray 自动归一化方向。Bounds 沿用 Mesh 的 Minimum、Maximum 和 Empty。射线从盒内出发时交距为 0，零方向射线和空盒均不命中。此处仅做几何计算。查询场景碰撞体请使用 [Physics.Raycast](RuntimePhysics.md#physicsraycast)，它会跳过包含起点的形状。

## 场景对象身份与查询

GameObject.Tag 沿用原生标签，默认值为 `Untagged`，长度 1 到 256 个 UTF-8 字节，禁止内嵌 NUL。CompareTag 区分大小写。GameObject.Find 和 FindWithTag 在当前运行场景中按名称或标签精确查找激活的对象，找不到返回 null。Find 不解析层级路径。名称或标签重复时只返回一个匹配结果，业务逻辑不应依赖顺序。查询在 C++ 中扫描场景对象槽位，跳过待创建和待销毁对象。建议在初始化时查找并缓存引用。

同一原生对象可以有多个 C# 包装实例。GameObject、Transform 和绑定后的 Component 使用 `GetInstanceID()` 返回的 InstanceId 比较，适用于字典和集合。ID 区分原生会话、类型、槽位、代数和 Transform 视图。Behaviour 查询仍返回注册的脚本实例。未绑定组件按 CLR 引用比较，绑定后再加入集合。

销毁或移除后包装对象仍保留身份，不会等于 null。读取 Name、Enabled 等原生状态时会由宿主拒绝失效句柄。请勿把 InstanceId 持久化到场景或存档。场景序列化继续使用持久 ID，资源继续使用 GUID 和 localFileId。

GameObject 和 Component 都提供 TryGetComponent、GetComponent(s)InChildren 和 GetComponent(s)InParent。调用节点总是参与搜索。子树按深度优先遍历，父链由近到远，同节点按组件顺序返回。默认过滤其余未激活节点，传 true 可包含它们。高频使用的组件建议在初始化时缓存。

## 运行时实例化 Prefab

把已导入 Prefab 的资源引用赋给脚本字段。独立 .ursaprefab 的 GUID 来自同名 .meta 文件，localFileId 为 0。以下方法生成一个场景根对象，并在两秒后销毁它。

```csharp
public AssetReference projectilePrefab;

public GameObject Fire(Vector3 position)
{
    var projectile = GameObject.Instantiate(projectilePrefab);
    projectile.Transform.Position = position;
    projectile.Destroy(2f);
    return projectile;
}
```

调用在游戏线程同步完成。实例保留模板的名称、层级、初始变换和激活状态。每次调用都会生成独立的对象与组件身份，子树内的引用指向本次实例，外部网格等资源由当前资源会话共享。销毁一份实例不影响其他实例。

引擎先绑定脚本，再恢复字段。在运行帧中生成激活对象时，Awake 可读取本次实例的子对象及其脚本字段。此时上面示例的 Position 赋值尚未发生。若 Awake 依赖生成位置，可先停用模板根对象，在脚本里设置位置后再激活实例。

空引用抛出 ArgumentException。资源缺失、资源类型错误或脚本绑定失败时会报告错误，失败的实例不会保留在场景中。调用每次都解析资源并克隆子树，高频生成时应先测量耗时。更新后请一起重建引擎、托管运行库、Editor、Player 和项目脚本，再用 UrsaAssetImport 准备项目资源。

复测使用 `UrsaManagedPrefabTests` 检查脚本字段和外部网格共享，使用 `UrsaPrefabTests` 和 `UrsaMeshResourceTests` 检查原生引用重映射与资源隔离。启用测试后，构建 UrsaDotNetHostTests、UrsaPrefabTests 和 UrsaMeshResourceTests，在构建目录执行以下命令。

```powershell
ctest -C Debug -R '^Ursa(ManagedPrefab|Prefab|MeshResource)Tests$' --output-on-failure
```

## 创建基础几何体

```csharp
var projectile = GameObject.CreatePrimitive(PrimitiveType.Sphere);
projectile.Transform.Position = new Vector3(0, 1, 3);
projectile.Destroy(2f);
```

支持 Cube、Sphere、Capsule、Cylinder、Plane 和 Quad，详见[尺寸与共享规则](Mesh.md#内置几何体)。要让对象参与模拟，请显式添加[刚体和碰撞体](RuntimePhysics.md)。更新后重建原生和托管目标，使用包含新网格及其 .meta 文件的 Engine/Assets 重新运行 UrsaAssetImport。使用本地引擎资源副本时也要同步这些文件。

## 延迟销毁

用 `projectile.Destroy(2f)` 让投射物在两秒模拟时间后销毁。计时从请求所在帧的模拟时刻开始，按后续帧的 DeltaTime 累加。暂停和额外的 GUI 事件不计时。正延迟只用于运行场景内的对象，负数、NaN 和无穷大抛出 ArgumentOutOfRangeException。

同一对象重复请求时取最早期限。等待期间对象仍可查询和更新，停用对象也会到期。到期帧执行完 Update 后销毁整个子树，此后不再执行 LateUpdate。`Destroy()` 和 `Destroy(0)` 走普通销毁流程，可以提前结束计时。切换场景会清掉旧场景的计时。

本次更新改变了原生绑定签名。请一起重建 Engine、Editor、Player、托管运行库和项目脚本。[场景测试](../Tests/Engine/Scene/SceneTests.cpp) 覆盖父子销毁、计时重排和槽位复用，[宿主测试](../Tests/Integration/DotNetHost/Gui.cpp) 覆盖暂停、额外 GUI 回调和脚本销毁顺序。

## 验证范围

在 Engine 目录执行以下命令。无需打开窗口，生成的绑定和测试产物位于 Build 下。

```powershell
$out = Join-Path $PWD.ProviderPath 'Build/M1Runtime'
dotnet build Tests/Managed/Ursa.ManagedHost.ProtocolTests/Ursa.ManagedHost.ProtocolTests.csproj --artifacts-path "$out/Artifacts" --output "$out/Tests" "-p:UrsaBindingsGeneratedDir=$out/Bindings" --configuration Debug -m:1 -warnaserror
if ($LASTEXITCODE -eq 0) { dotnet "$out/Tests/Ursa.ManagedHost.ProtocolTests.dll" }
```

[数学测试](../Tests/Managed/Ursa.ManagedHost.ProtocolTests/RuntimeMathTests.cs) 使用固定输入和已知结果，三维坐标容差为 `1e-4`。[托管场景测试](../Tests/Managed/Ursa.ManagedHost.ProtocolTests/RuntimeSceneTests.cs) 使用模拟原生绑定，覆盖对象身份、父子变换、组件与标签查询和脚本按键驱动。[GameObjectTests](../Tests/Engine/Scene/GameObjectTests.cpp) 验证祖先变更、换父级和销毁后的缓存行为。[ManagedSceneApiTests](../Tests/Engine/Scripting/ManagedSceneApiTests.cpp) 通过实际生成的原生入口检查矩阵布局、旋转写回、UTF-8 标签和层级激活过滤。

可见窗口仍需复查同一场景的移动、镜头方向、父子变换、移除与重进 Play。Unity 2022.3.60f1 同输入数值对照待执行。

原生回归在启用测试和 Editor 的 CMake 构建目录执行。快照测试创建默认材质，场景绑定测试需要图形设备，CTest 会为两者准备隔离的运行时资源。

```powershell
cmake --build . --config Debug --target UrsaMeshAssetEditorTests UrsaEngineSceneCpuTests UrsaSceneGraphTests UrsaManagedHandleTests UrsaBindingSnapshotTests UrsaManagedSceneApiTests UrsaEngineApplicationCpuTests UrsaGuiFrameTests UrsaPlaySessionTests UrsaEditorPlayToolbarTests UrsaImGuiBridgeTests UrsaDotNetHostTests
ctest -C Debug -R '^Ursa(MeshAssetEditor|GameObject|SceneGraph|ManagedHandle|BindingSnapshot|ManagedSceneApi|FrameScheduler|GuiFrame|PlaySession|EditorPlayToolbar|ImGuiBridge|ManagedGui|ManagedProtocol)Tests$' --output-on-failure
```

2026-12-24 在 Windows x64、VS 2026 Debug、Tracy 关闭的环境下，以上 13 项测试均通过。[网格测试](../Tests/Editor/Assets/MeshAssetEditorTests.cpp) 使用已导入的默认材质，检查网格共享、对象独立性、尺寸、法线与三角形绕序。数学阶段 `d7c64b7` 和场景阶段 `7797645` 的托管代码也分别独立构建并通过协议测试。输入阶段 `13b92a9` 的绑定快照覆盖 5 个模块、369 个方法、130 种传输类型。

[GuiFrameTests](../Tests/Engine/Gui/GuiFrameTests.cpp) 验证快速点击、键盘轻按、UI 消费、离开 Game、失焦、暂停及固定补步。[宿主集成测试](../Tests/Integration/DotNetHost/Gui.cpp) 在真实 .NET 脚本中确认按钮消费的点击不会传给玩法。下一次画面内点击在 Update 和首个 FixedUpdate 各可见一次，补步不重复，240 像素高的画面中输入 Y=180 转换为 60，滚轮增量为 2。[原生场景绑定测试](../Tests/Engine/Scripting/ManagedSceneApiTests.cpp) 使用隐藏窗口验证锁定状态读取、脚本释放及失焦拒绝锁定。

[EditorPlayToolbarTests](../Tests/Editor/Application/EditorPlayToolbarTests.cpp) 覆盖启动 Play、等待 C# 工程同步、慢扫描结束后的空闲期和恢复自动刷新。提交 `1e255d3` 将两秒轮询间隔从扫描完成时起算，并在启动 Play 或脚本作业待处理时推迟下一次轮询。

首次在网络盘上执行 UrsaTestContentPrepare 超过 600 秒。复测将 Engine/Assets 完整复制到本机临时构建目录，使用 UrsaAssetImport 的 `--engine` 选项指向副本，按 [PrepareTestContent.cmake](../Tests/Fixtures/PrepareTestContent.cmake) 的参数导入测试项目并编译测试着色器。确认资源就绪后，CTest 使用 `-FS "^UrsaTestContent$"` 跳过重复准备。未修改默认超时或跳过测试用例。

### 第三人称示例的 Player 和 Editor Play 验证

2026-12-24 使用 Engine `13b92a9`、Windows x64 Debug 和 Vulkan，在临时项目运行 7 帧。第 6 帧的回放断言通过，Update 计数为 6，相机世界坐标与 `(0, 3, -5)` 的距离小于 0.001。回放记录包含 ThirdPersonMovement 的 FollowCamera 引用，场景加载无错误。隐藏窗口的 IsFocused 为 false，未注入移动输入。

A04 在同一临时项目中加入六种基础几何体后重新导入并复测独立 Player。第 6 帧记录到 primitives 为 6，表示六个对象的名称、共享网格和默认材质均符合预期。expired 为 true，表示延迟销毁的 M1 Sphere 已无法查到。相机跟随和 Update 次数仍通过。下面的复测脚本包含这些断言。A04 未重新执行 Editor Play。

A05 复用了示例的 Snake/Board.ursaprefab。Awake 连续创建两份实例，检查两棵子树有各自的根和首个子节点，再销毁第一份。独立 Player 第 6 帧的 independent 和 isolated 均为 true，保留的实例仍有 257 个直接子对象。A05 未重跑 Editor Play。

复测时把 [SampleAssets](../Tests/Fixtures/SampleAssets) 复制到一个空测试项目的 Assets，加入 [ThirdPersonMovement.cs](Examples/ThirdPersonMovement.cs)。仅在副本中修改 MaterialShowcaseBehaviour，保留原脚本的类型和材质引用字段，用下面的代码替换 Awake 和 Update。

```csharp
public int updates;
public bool tracked;
public bool focused;
public int primitives;
public bool expired;
public bool independent;
public bool isolated;

public override void Awake()
{
    foreach (var type in System.Enum.GetValues<PrimitiveType>())
    {
        var shape = GameObject.CreatePrimitive(type);
        if (shape.Name == type.ToString() &&
            shape.GetComponent<MeshFilterComponent>()?.SharedMesh != null &&
            shape.GetComponent<MeshRendererComponent>()?.SharedMaterial != null)
            primitives++;
        shape.Name = "M1 " + type;
        shape.Destroy(0.001f);
    }
    var board = new AssetReference("75727361-0000-0000-0300-000000000001");
    var first = GameObject.Instantiate(board);
    var second = GameObject.Instantiate(board);
    independent = first != second && first.GetChildren().Length == 257 &&
        second.GetChildren().Length == 257 && first.GetChildren()[0] != second.GetChildren()[0];
    first.Name = "A05 First";
    second.Name = "A05 Second";
    first.Destroy();
    var actor = GameObject.CreatePrimitive();
    actor.Name = "M1 Actor";
    var move = actor.AddComponent<Ursa.Examples.ThirdPersonMovement>();
    move.FollowCamera = GameObject.Find("Showcase Camera")!.GetComponent<CameraComponent>();
}

public override void Update()
{
    updates++;
    expired = GameObject.Find("M1 Sphere") == null;
    isolated = GameObject.Find("A05 First") == null && GameObject.Find("A05 Second")?.GetChildren().Length == 257;
    focused = Input.Current.IsFocused;
    var camera = GameObject.Find("Showcase Camera")!;
    tracked = Vector3.Distance(camera.Transform.Position, new Vector3(0, 3, -5)) < 0.001f;
}
```

在测试项目根目录创建 `probe.json`。

```json
{
  "format": "UrsaFrameReplay",
  "version": 1,
  "steps": [
    {
      "frame": 6,
      "expect": {
        "behaviours": {
          "MaterialShowcaseBehaviour, Ursa.Game": {
            "tracked": true, "updates": 6, "primitives": 6, "expired": true,
            "independent": true, "isolated": true
          }
        }
      }
    }
  ]
}
```

将 `$project` 设为测试项目绝对路径，`$engine` 设为引擎 Assets 目录。使用同一次构建的三个可执行文件。

```powershell
UrsaAssetImport --project $project --engine $engine --configuration Debug
UrsaScriptPlayer --project $project --engine $engine --scene MaterialShowcase.ursascene --hidden --frames 7 --replay "$project/probe.json"
UrsaEditor --project $project --scene MaterialShowcase.ursascene --view Game --play --hidden --frames 8
```

检查 Player 输出的 `ReplayResult.json`。Editor 用例检查进入 Play 和退出过程中是否有脚本错误，未使用 Player 的回放断言。

Editor 首次从网络盘加载引擎资源，进入 Play 超过 60 秒，最后报告编辑态渲染服务不可用。将临时构建中的 `URSA_ENGINE_ASSET_SOURCE_DIR` 指向同一套本机资产，修复前仍可复现。提交 `1e255d3` 后沿用本机资产和原超时设置，同一项目进入 Play、运行 8 帧并正常退出。未在修复后重新计时网络盘启动，也未验证可见窗口下的鼠标交互。

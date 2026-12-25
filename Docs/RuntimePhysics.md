# 3D 物理与角色控制 · B01、B02

## 在游戏里验证落地

在场景中保留一个能看到原点的相机，将以下脚本挂在激活的空对象上。运行后球从 Y=2 下落，停在地板上。可用 `ball.Transform.Position.Y` 和 `body.LinearVelocity.Y` 检查落地状态。

```csharp
using Ursa;

public sealed class DropProbe : Behaviour
{
    private GameObject ball = null!;
    private RigidbodyComponent body = null!;

    public override void Awake()
    {
        var floor = GameObject.CreatePrimitive();
        floor.Transform.Position = new Vector3(0, -0.5f, 0);
        floor.Transform.LocalScale = new Vector3(8, 1, 8);
        floor.AddComponent<BoxColliderComponent>();

        ball = GameObject.CreatePrimitive(PrimitiveType.Sphere);
        ball.Transform.Position = new Vector3(0, 2, 0);
        ball.AddComponent<SphereColliderComponent>();
        body = ball.AddComponent<RigidbodyComponent>();
    }
}
```

## 组件和坐标

在 Editor 的 Physics 类别或游戏脚本中添加组件。当前每个对象最多有一个刚体和一个碰撞体。几何体创建只生成渲染组件，需要显式添加碰撞体。

| 组件 | 属性 | 约定 |
|---|---|---|
| RigidbodyComponent | Mass、UseGravity、LinearVelocity | 默认质量 1 kg，启用重力。线速度为世界空间 m/s。只有同一对象也有碰撞体时才参与模拟 |
| BoxColliderComponent | Size | 局部完整尺寸，默认 (1, 1, 1)，各轴分别乘以世界缩放 |
| SphereColliderComponent | Radius | 局部半径默认为 0.5，乘以世界缩放的最大轴长度 |

碰撞体以对象原点为中心。只有碰撞体的对象是静态物体。刚体停用时暂停该对象的碰撞和运动。停用碰撞体、停用祖先或销毁对象后，下次求解不再使用原物体。碰撞体尺寸和质量必须为有限正数。零缩放的物体不参与求解。动态对象有父节点时，引擎将求解结果转换回局部变换，建议避免不可逆的父变换和层级剪切。

场景与 Prefab 保存尺寸、质量、重力开关、IsTrigger 和启用状态。线速度属于运行状态，新实例速度从零开始。向刚体写入初速度可在实例化后执行。要在同一个物理步响应操作，在 FixedUpdate 中赋值。

## LayerMask

`GameObject.Layer` 是 0 到 31 的层号。查询使用 32 位掩码，位 n 对应第 n 层。下例选中默认层和第 31 层。

```csharp
LayerMask targets = LayerMask.GetMask(0, 31);
LayerMask ground = LayerMask.FromLayer(0);
bool selected = targets.Contains(ball.Layer);
```

掩码可与 C# 的 `int` 互转，第 31 位对应符号位。空集为 `LayerMask.None`，全集为 `LayerMask.All`。`Physics.DefaultRaycastLayers` 默认排除第 2 层（`Physics.IgnoreRaycastLayer`），显式传入 `Physics.AllLayers` 可包含它。构造时越界层号抛出异常，Contains 对越界层号返回 false。当前按层号选择，项目层名由编辑器管理。掩码不改变刚体间的碰撞规则。

## Physics.Raycast

在前面的 `Awake` 中设置 `ball.Layer = 31;`，地板保持第 0 层。添加以下方法，在球下落时从上方穿过球查询地面。

```csharp
public bool TryFindGround(out RaycastHit hit)
{
    var ray = new Ray(new Vector3(0, 4, 0), Vector3.Down);
    return Physics.Raycast(ray, out hit, maxDistance: 4, layerMask: LayerMask.FromLayer(0));
}
```

命中地板时，`hit.Distance` 为 4，`hit.Point` 在原点，`hit.Normal` 向上，`hit.Collider` 是 BoxColliderComponent，`hit.Rigidbody` 为空。可用 `hit.GameObject` 和 `hit.Transform` 访问命中对象。去掉层过滤时，射线先命中球，返回 SphereColliderComponent 和对应的刚体。

- 可传 `Ray` 或两个世界空间向量 `origin, direction`。两种调用均可省略 `out hit`，只取布尔值。方向自动归一化。最大距离以世界单位计，默认正无穷，包含终点。
- 按层过滤后返回最近的正向入射点。射线从碰撞体内出发会跳过该形状，继续查找其他物体。方向长度不超过 0.00001、向量非有限、距离非正或 NaN、掩码为空时均返回 false。未命中时输出默认值，所有对象引用为空。
- 在游戏脚本中调用。可在 Awake 添加碰撞体后立即查询。查询同步当前场景的变换、层、形状及启用状态，不执行固定步。停用对象、祖先、碰撞体或刚体会排除该形状。命中数据记录查询时的结果，销毁对象后请重新查询。

## 碰撞回调

在带碰撞体的对象上挂载脚本。至少一方需要启用刚体。下面的脚本记录与地板的接触，地板名为 Floor。

```csharp
using Ursa;

public sealed class Landing : Behaviour
{
    public bool Grounded { get; private set; }

    public override void OnCollisionEnter(Collision collision)
    {
        if (collision.GameObject?.Name == "Floor" && collision.Normal.Y > 0.7f)
            Grounded = true;
    }

    public override void OnCollisionStay(Collision collision)
    {
        if (collision.GameObject?.Name == "Floor")
            Grounded = collision.Normal.Y > 0.7f;
    }

    public override void OnCollisionExit(Collision collision)
    {
        if (collision.GameObject == null || collision.GameObject.Name == "Floor")
            Grounded = false;
    }
}
```

示例假设仅有一块地板。多支撑面需要按接触对象分别跟踪。每个固定步先执行 FixedUpdate、模拟和位姿回写，再向双方已启动且激活的脚本派发事件。首次接触为 Enter，后续每个持续接触的固定步为 Stay，分离后为一次 Exit。单帧补多个固定步时可以收到多次 Stay，暂停或射线查询不会派发事件。

- `Collision.Collider`、`Rigidbody`、`GameObject`、`Transform` 指向对方。静态物体的刚体为空。Point 是一对接触点的世界空间中点，Normal 从对方指向接收方，RelativeVelocity 是求解前接收方减对方的世界线速度。
- 禁用碰撞体、刚体或对象时，仍参与模拟的一方在下次固定步收到 Exit。对方已销毁时引用为空，数值使用上次接触样本。替换场景会清空接触记录，不向新场景发送旧事件。
- 同一步内先派发旧接触的 Exit，再按碰撞体槽位顺序派发 Enter 或 Stay。脚本可以在回调中查询场景或销毁对象。已销毁或禁用的接收方不会继续收到回调。

## 触发回调

盒体、球体均可将 `IsTrigger` 设为 true，默认 false。任意一方开启时，这一对物体只派发触发事件，重叠不会产生接触冲量。至少一方要有启用的刚体。射线仍可命中触发器，需要忽略时可使用单独的层。

```csharp
using Ursa;

public sealed class Checkpoint : Behaviour
{
    public override void Awake()
    {
        var gate = GameObject.AddComponent<BoxColliderComponent>();
        gate.Size = new Vector3(4, 2, 1);
        gate.IsTrigger = true;
    }

    public override void OnTriggerEnter(ColliderComponent other)
    {
        if (other.GameObject.Tag == "Player") GameObject.Name = "Entered";
    }

    public override void OnTriggerStay(ColliderComponent other)
    {
        if (other.GameObject.Tag == "Player") GameObject.Name = "Inside";
    }

    public override void OnTriggerExit(ColliderComponent? other)
    {
        if (other == null || other.GameObject.Tag == "Player") GameObject.Name = "Exited";
    }
}
```

触发事件采用碰撞回调的时序和生命周期规则。参数为对方碰撞体，对方已被销毁时 OnTriggerExit 参数为空。重叠中改变 IsTrigger，若交互类型发生变化，下个固定步先退出旧类型，再进入新类型。当前使用离散检测，跨越整个触发区域的高速物体可能漏检。

## 角色控制

在空对象上添加 CharacterControllerComponent。对象原点位于脚底，胶囊始终沿世界 Y 轴直立，尺寸使用世界单位，与显示模型的缩放无关。建议将显示模型作为子对象放在合适的高度。

```csharp
using Ursa;

public sealed class Walk : Behaviour
{
    private CharacterControllerComponent controller = null!;
    private float vertical;

    public override void Awake()
    {
        controller = GameObject.AddComponent<CharacterControllerComponent>();
        var settings = controller.Settings;
        settings.StepOffset = 0.3f;
        settings.SlopeLimit = 45;
        controller.Settings = settings;
    }

    public override void FixedUpdate()
    {
        float dt = Time.FixedDeltaTime;
        vertical = controller.IsGrounded ? -0.5f : vertical - 9.81f * dt;
        var flags = controller.Move(new Vector3(3, vertical, 2) * dt);
        if ((flags & CollisionFlags.Above) != 0) vertical = 0;
    }
}
```

`Move` 立即应用一次世界空间位移，不自动积分重力或推进场景时间。返回值是可组合的 Sides、Above、Below 标志，IsGrounded 表示上次移动结束时是否有可行走的支撑面。未移动前为 false。修改设置会清空接地状态。接地前后可用不同的竖直速度控制下落、跳跃或贴地。

| Settings 字段 | 默认值 | 范围 |
|---|---|---|
| Height | 1.8 | 胶囊总高度，大于直径 |
| Radius | 0.4 | 半径，大于零 |
| StepOffset | 0.3 | 0 到 Height，0 关闭自动跨阶和向下贴地 |
| SlopeLimit | 45 | 可行走坡角，单位为度，至少 1 且小于 90 |

设置按整体校验并保存到场景与 Prefab。移动时使用 Jolt CharacterVirtual 查询当前世界，跳过自身碰撞体和触发器，沿障碍滑动。控制器与刚体互斥。虚拟胶囊仅用于移动检测，不会推开刚体，也不会自动成为射线或接触事件的目标。可在同一对象上单独添加盒体或球体作为受击区域。尚未支持移动平台跟随、多个虚拟角色间的阻挡。

## 调度和实现范围

[Scene::FixedUpdate](../Source/Runtime/Engine/Private/Scene/Scene.cpp) 在每个固定步执行脚本回调，提交场景结构修改，再调用 [PhysicsWorld](../Source/Runtime/Engine/Private/Scene/PhysicsWorld.cpp)。物理世界同步变换、形状和刚体参数，按固定步长求解，按父节点优先的顺序回写位置和旋转，同时更新线速度。默认步长 1/60 秒，重力 (0, -9.81, 0)。暂停不会推进模拟。清空或替换场景会释放原物理世界。

当前后端为 Jolt 5.3.0，固定在子模块提交 `0373ec0`。每个场景按需创建一个单线程物理世界，最多 16384 个物体。当前未启用休眠，每个固定步或射线查询会扫描组件并同步碰撞体。射线使用 Jolt 的场景查询，按游戏层过滤候选物体。高频批量查询尚未优化。复合形状仍待实现。尚未进行大规模场景性能测试。

## 构建与复测

首次拉取在工作区根目录执行 `git submodule update --init --recursive`。迁移后请使用新构建目录，重新生成工程，重建 Editor、Player 和托管脚本，并用同一构建的 UrsaAssetImport 准备游戏项目。射线和接触事件更新了 Runtime、ManagedHost 绑定及传输类型。请同时重建原生宿主和托管程序集，遇到绑定布局不一致时使用干净的构建目录。当前版本的 BoxCollider 和 SphereCollider 序列化数据必须包含布尔字段 `isTrigger`。如有外部旧场景或 Prefab，在重新导入前为其碰撞体补齐该字段，实体碰撞填 false。

在启用测试和 Editor 的构建目录运行以下命令。

```powershell
cmake --build . --config Debug --target UrsaEngineSceneCpuTests UrsaDotNetHostTests UrsaBindingSnapshotTests
ctest -C Debug -R '^Ursa(Physics|ManagedPhysics|ManagedProtocol|BindingSnapshot)Tests$' --output-on-failure
```

- [原生测试](../Tests/Engine/Scene/PhysicsTests.cpp) 对比 30 与 120 FPS 下的自由落体，验证球体、盒体落地、暂停、禁用与重启、半径变更、缩放、父子变换、槽位复用、场景替换和 Prefab 克隆。射线用例覆盖最近命中、层过滤、最大距离端点、内部起点、旋转盒体的世界法线及即时变更。
- [真实 .NET 宿主测试](../Tests/Integration/DotNetHost/Physics.cpp) 使用 [PhysicsProbe](../Tests/Managed/Ursa.SessionFixtures/PhysicsProbe.cs) 检查脚本创建组件、参数读写、FixedUpdate 写速度、同帧 Update 读位姿以及落地高度。另检查 Awake 和 Update 查询、命中对象与组件身份、静态物体空刚体以及未命中清空输出。碰撞测试检查双向法线、固定步事件顺序、禁用、槽位复用、回调内射线和销毁，以及 C# 在地板销毁后收到退出事件。触发用例覆盖无阻挡穿越、双向回调、模式切换、禁用、场景替换和 Prefab 配置。
- 角色测试以 60 Hz 的固定步执行 60 次 (3/60, -0.01, 2/60) 位移，在 X=2 放置宽 0.2 的墙。分别以 30 和 120 FPS 驱动，最终 X 约为 1.5、Z 约为 2，两个终点距离小于 0.0001。另验证 0.2 与 0.75 高的台阶、25° 与 65° 坡面、头顶碰撞、父级变换、失去支撑、场景替换和 Prefab 参数。
- 独立 Player 复测可沿用 [MaterialShowcase 临时项目](RuntimeGameplay.md#第三人称示例的-player-和-editor-play-验证)，保留材质引用字段，改用上面的落地逻辑。Update 记录是否曾有 Y 速度低于 -0.3，以及当前球心与 Y=0.5 的距离是否小于 0.03 且竖直速率小于 0.05。运行 121 帧，第 120 帧回放断言两项均为真。射线复测时将球放在第 31 层，另断言 Awake 从 Y=4 向下命中球体时距离为 1.5、刚体为该球的刚体，并在第 120 帧确认仅选第 0 层时命中地板，距离为 4、命中点 Y 为 0、法线朝上。距离和坐标误差小于 0.0001。
- 回调复测让脚本对象自身作为球体。在 Y=1.3 处创建尺寸 (4, 0.1, 4) 的静态盒体，设为触发器并放到第 2 层。分别统计六种回调。第 120 帧应先后记录触发 Enter 一次、Stay 至少一次、Exit 一次，再记录地板碰撞 Enter 一次、Stay 多次、Exit 零次。球体应保持落地。

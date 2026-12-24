# 3D 物理 · B01 第一阶段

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

场景与 Prefab 保存尺寸、质量、重力开关和启用状态。线速度属于运行状态，新实例速度从零开始。向刚体写入初速度可在实例化后执行。要在同一个物理步响应操作，在 FixedUpdate 中赋值。

## LayerMask

`GameObject.Layer` 是 0 到 31 的层号。查询使用 32 位掩码，位 n 对应第 n 层。下例选中默认层和第 31 层。

```csharp
LayerMask targets = LayerMask.GetMask(0, 31);
LayerMask ground = LayerMask.FromLayer(0);
bool selected = targets.Contains(ball.Layer);
```

掩码可与 C# 的 `int` 互转，第 31 位对应符号位。空集为 `LayerMask.None`，全集为 `LayerMask.All`。`Physics.DefaultRaycastLayers` 默认排除第 2 层（`Physics.IgnoreRaycastLayer`），显式传入 `Physics.AllLayers` 可包含它。构造时越界层号抛出异常，Contains 对越界层号返回 false。当前按层号选择，项目层名由编辑器管理。掩码不改变刚体间的碰撞规则。

## 调度和实现范围

[Scene::FixedUpdate](../Engine/Scene/Scene.cpp) 在每个固定步执行脚本回调，提交场景结构修改，再调用 [PhysicsWorld](../Engine/Scene/PhysicsWorld.cpp)。物理世界同步变换、形状和刚体参数，按固定步长求解，按父节点优先的顺序回写位置和旋转，同时更新线速度。默认步长 1/60 秒，重力 (0, -9.81, 0)。暂停不会推进模拟。清空或替换场景会释放原物理世界。

当前后端为 Jolt 5.3.0，固定在子模块提交 `0373ec0`。每个场景按需创建一个单线程物理世界，最多 16384 个物体。当前未启用休眠，每步扫描组件。射线、触发器、碰撞事件、复合形状和角色控制仍待实现。尚未进行大规模场景性能测试。

## 构建与复测

首次拉取在工作区根目录执行 `git submodule update --init --recursive`。迁移后请使用新构建目录，重新生成工程，重建 Editor、Player 和托管脚本，并用同一构建的 UrsaAssetImport 准备游戏项目。仅新增组件类型，无需重写既有场景。

在启用测试和 Editor 的构建目录运行以下命令。

```powershell
cmake --build . --config Debug --target UrsaPhysicsTests UrsaDotNetHostTests
ctest -C Debug -R '^Ursa(Physics|ManagedPhysics|ManagedProtocol)Tests$' --output-on-failure
```

- [原生测试](../Tests/Engine/Scene/PhysicsTests.cpp) 对比 30 与 120 FPS 下的自由落体，验证球体、盒体落地、暂停、禁用与重启、半径变更、缩放、父子变换、槽位复用、场景替换和 Prefab 克隆。
- [真实 .NET 宿主测试](../Tests/Integration/DotNetHost/Physics.cpp) 使用 [PhysicsProbe](../Tests/Managed/Ursa.SessionFixtures/PhysicsProbe.cs) 检查脚本创建组件、参数读写、FixedUpdate 写速度、同帧 Update 读位姿以及落地高度。
- 独立 Player 复测可沿用 [MaterialShowcase 临时项目](RuntimeGameplay.md#第三人称示例的-player-和-editor-play-验证)，保留材质引用字段，改用上面的落地逻辑。Update 记录是否曾有 Y 速度低于 -0.3，以及当前球心与 Y=0.5 的距离是否小于 0.03 且竖直速率小于 0.05。运行 121 帧，第 120 帧回放断言两项均为真。

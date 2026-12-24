# 场景行为生命周期与一帧调度

## 对象与组件启用状态

GameObject 的 `activeSelf` 表示对象自身是否活动；`activeInHierarchy` 会同时检查全部祖先。通过 `GameObject::SetActive` 设置自身状态，使用 `ActiveSelf()` 和 `ActiveInHierarchy()` 查询。组件的 `SetEnabled`/`IsEnabled` 独立控制该组件。

行为只有在所属 GameObject 层级活动且组件启用时，才会收到更新。停用祖先会停止整个子树的行为和呈现；重新启用会恢复行为。

## 生命周期事件

原生 `Component` 和托管 `Behaviour` 共用以下事件顺序：

1. 场景对象、组件字段和跨对象/资源引用恢复完成。
2. 活动层级中的组件依次执行 `Awake`；即使组件自身禁用也会执行。处于非活动层级的对象等到首次变为活动时执行。
3. 有效启用的组件执行 `OnEnable`。
4. 全部初始活动对象完成 `Awake` 和 `OnEnable` 后，启用的行为执行一次 `Start`。
5. 各帧执行 `FixedUpdate`、`Update`、`LateUpdate`。

组件或任一祖先停用时，已启用行为执行 `OnDisable`；重新启用会再次执行 `OnEnable`，不会重复执行 `Awake` 或 `Start`。实际销毁时先执行需要的 `OnDisable`，再对曾活动过的行为调用一次 `OnDestroy`。底层资源清理由原生 `OnRemove` 路径完成，即使对象从未活动或游戏回调失败也会执行。

原生帧驱动在 `Scene::BeginFrame(deltaSeconds)` 传入本帧模拟时间增量，额外 GUI 周期使用零增量。`Scene::DestroyGameObject(object, delaySeconds)` 的正延迟请求在到期帧 Update 结束后、LateUpdate 开始前处理。子树按子节点优先清理，提前销毁和场景卸载会撤销相应计时。

继承 Component 并覆盖对应事件即可实现原生行为：

```cpp
class MoveComponent final : public Ursa::Component
{
public:
	Ursa::Result<void> Start(const Ursa::FrameContext& context) override;

	Ursa::Result<void> Update(const Ursa::FrameContext& context) override;
};
```

## 帧顺序

Engine Application 和 Editor Run 使用同一个 SceneFrameRunner：

```text
窗口事件与输入
      |
      v
FixedUpdate → 物理求解与变换回写 → 接触回调 → 固定步协程 (0..N 次，固定步长)
      |
      v
Update -> 到期销毁 -> 帧协程 -> LateUpdate -> 结构变更与生命周期同步 -> 世界变换/呈现收集 -> 渲染
```

每个渲染帧只采样一次输入。同帧多次 `FixedUpdate` 都能读到按住状态，只有首步能读到按下沿、释放沿、鼠标位移与滚轮。`Update` 与 `LateUpdate` 均能读取本帧完整的[玩法输入快照](RuntimeGameplay.md)，重复读取不消耗输入。无固定步时瞬时输入不会转交下一帧。

脚本在每个 FixedUpdate 中写入的线速度用于本次[物理模拟](RuntimePhysics.md)。同一渲染帧内后续固定步与 Update 可读取模拟结果。

`FixedUpdate` 的 `deltaSeconds` 和 `fixedElapsedSeconds` 使用固定模拟时钟。`Update` 与 `LateUpdate` 的 `deltaSeconds` 使用本帧缩放后的时间。[协程](RuntimeTime.md#协程)按等待类型在帧或固定步恢复。[Time.TimeScale](RuntimeTime.md) 为零时固定步停止，Update 和 LateUpdate 仍可读取非缩放时间。单帧固定步数受配置上限约束，剩余过量积压会被丢弃。

窗口最小化时暂停场景行为和渲染，恢复时清除固定步长积压。场景外的 GameObject、Prefab 独立预览和编辑场景不会执行游戏生命周期。运行中结构修改在安全边界提交；新活动对象先完成初始化，再参与后续可执行阶段。

## 验证

`UrsaSceneGraphTests` 检查生命周期与启用转换，`UrsaFrameSchedulerTests` 检查一帧内阶段、固定时间和输入沿，`UrsaApplicationSceneTests` 与 `UrsaPlaySessionTests` 检查 Player 和 Editor Run 使用一致调度。

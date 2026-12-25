# Runtime 时间控制 · A07

## 游戏内暂停

```csharp
using Ursa;

public sealed class PauseGame : Behaviour
{
    private float previous = 1;

    public void Toggle()
    {
        if (Time.TimeScale == 0)
        {
            Time.TimeScale = previous;
            return;
        }
        previous = Time.TimeScale;
        Time.TimeScale = 0;
    }
}
```

从 Update 的按键沿或菜单按钮调用 Toggle。倍率默认为 1，只接受非负有限数。写入后可以立即读回，新倍率在下一帧调度时生效。同一帧已排定的固定步和帧时间不变。场景清空或替换后倍率恢复为 1。

| 属性 | Update 与 LateUpdate | FixedUpdate 与物理回调 |
|---|---|---|
| Time.DeltaTime | 原始帧间隔乘倍率，最多 0.25 秒 | 单次固定步长 |
| Time.ElapsedTime | 累计缩放后的帧时间 | 当前固定模拟时刻 |
| Time.FixedDeltaTime、FixedElapsedTime | 固定步长及已执行的固定模拟时间 | 相同 |
| Time.UnscaledDeltaTime | 未乘倍率、未截断的帧间隔 | 固定步长除以调度倍率 |
| Time.UnscaledTime | 帧起点采样的累计非缩放时间 | 同一渲染帧内共享该采样值 |
| Time.FrameCount | 模拟帧序号 | 同一渲染帧内共享该序号 |

倍率为零时，输入、Update、LateUpdate 和 OnGUI 继续执行，DeltaTime 为零。FixedUpdate、物理、缩放计时和延迟销毁停止。恢复后保留暂停前未满一步的余量，暂停时长不补算。按帧直接修改 Transform 的脚本仍会运行，移动速度应乘 DeltaTime。编辑器工具栏暂停只处理 GUI，不推进任一游戏时钟。最小化期间宿主不派发游戏帧，非缩放时间也不计入挂起时长。

## 协程

```csharp
using System.Collections;
using Ursa;

public sealed class Weapon : Behaviour
{
    private Coroutine? cooldown;

    public bool TryFire()
    {
        if (Time.TimeScale == 0 || cooldown?.IsRunning == true) return false;
        cooldown = StartCoroutine(Cooldown());
        return true;
    }

    private IEnumerator Cooldown()
    {
        yield return new WaitForSeconds(0.3f);
    }
}
```

调用 TryFire 成功后生成投射物。StartCoroutine 在当前线程立即执行到第一次挂起，返回的 Coroutine.IsRunning 表示任务是否仍在运行。等待从挂起后的下一次相应调度开始计算。

| yield return 的值 | 恢复条件 |
|---|---|
| null | 下一模拟帧，全部 Update 和到期销毁之后、LateUpdate 之前 |
| new WaitForSeconds(t) | 后续帧的缩放时间累计达到 t，暂停时正时长等待冻结 |
| new WaitForSecondsRealtime(t) | 后续帧的非缩放时间累计达到 t，游戏内暂停仍计时 |
| new WaitForFixedUpdate() | 下一固定步的物理回写与接触事件结束后，同一渲染帧可有多个固定步 |
| new WaitUntil(predicate) 或 new WaitWhile(predicate) | 后续帧在 Update 结束后检查，分别在条件成立或不成立时恢复 |
| IEnumerator | 立即进入子迭代器，结束后继续父迭代器 |
| Coroutine | 后续帧检查句柄，任务完成或取消后继续 |

等待时长必须有限且非负。零秒也要挂起一次。StopCoroutine 接受句柄或正在运行的迭代器实例，StopAllCoroutines 取消当前脚本的全部任务。取消会释放嵌套迭代器并执行 finally。任务在自身内部停止时，当前 MoveNext 返回后再释放。首次执行异常传回调用方，后续恢复异常记录日志并终止该任务。

单独禁用 Behaviour 不会中止协程。恢复阶段发现 GameObject 在层级中失活会取消任务，重新激活后不会自动重启。移除脚本、销毁对象、替换场景或释放脚本会话都会清理协程。协程状态只存在于运行时。

## 构建与验证

TimeState 和 Runtime 绑定已更新。同步重建 Editor、Player、原生宿主和托管程序集，再用同一构建重新导入脚本。已有场景无需修改。

```powershell
cmake --build . --config Debug --target UrsaEngineApplicationCpuTests UrsaManagedSceneApiTests UrsaDotNetHostTests UrsaBindingSnapshotTests
ctest -C Debug -R '^Ursa(FrameScheduler|ManagedTime|ManagedSceneApi|ManagedProtocol|BindingSnapshot)Tests$' --output-on-failure
```

[原生帧测试](../Tests/Engine/Application/FrameSchedulerTests.cpp) 覆盖非法倍率、部分固定步、暂停、双倍速、长帧、编辑器暂停与重置。[真实 .NET 宿主](../Tests/Integration/DotNetHost/Time.cpp) 驱动 [TimeProbe](../Tests/Managed/Ursa.SessionFixtures/TimeProbe.cs)，以 0.02 秒固定步运行，暂停一秒后依次恢复半速和正常速度。验证刚体位置、延迟销毁及两种时钟。[CoroutineProbe](../Tests/Managed/Ursa.SessionFixtures/CoroutineProbe.cs) 还覆盖暂停与恢复、同帧两次固定步、父子任务、条件、自取消、失活、销毁和场景替换。

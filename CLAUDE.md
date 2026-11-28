## 需求处理流程（默认行为，优先级最高）

用户提出需求变更后，**不要直接编辑代码**。默认按下列链路推进，逐步执行，需要用户
判断的地方停下来等待，得到答复后继续：

| # | 环节 | 用户参与 |
|---|---|---|
| 1 | `grill-with-docs` | **必须**。追问式访谈，把需求磨清；结论沉淀到 `CONTEXT.md` 与 `docs/adr/` |
| 2 | `to-spec` | 确认测试接缝（seam）。其余为综合归纳，不再访谈 |
| 3 | `to-tickets` | **必须**。以编号清单呈现工单与阻塞边，问粒度与依赖是否正确，迭代到用户批准后才发布到 GitHub Issues |
| 4 | `implement` | 一次一张工单。内部驱动 `tdd`（一红一绿），收尾跑 `code-review` 双轴审查 diff，然后提交 |

这些技能标了 `disable-model-invocation`，无法通过 Skill 工具调用。**改为读取
`~/.claude/skills/<name>/SKILL.md` 并逐条执行其 Process**，效果等同。`tdd` 与
`code-review` 可正常调用。

**上下文卫生**：第 1–3 步必须在同一个不中断的上下文窗口内完成，中途不要 compact，
让 grilling、spec、工单建立在同一份思考之上。第 4 步每张工单开一个全新上下文——
在开始每张工单前提示用户 `/clear`。若第 1–3 步逼近 smart zone（约 120k token），
不要带着退化的状态硬撑，改用 `handoff` 换新线程。

**跳过与例外**：

- 用户明说「直接改」「不用走流程」——照办，不要坚持。
- 纯提问、纯查询、纯排查（走 `diagnosing-bugs`）不属于需求变更，不触发本流程。
- 改动确实很小（一两行、无设计决策）时，指出 `to-spec` 与拆工单可能是过度开销，
  给出建议并等用户定夺；用户不表态则按完整链路走。
- 外部提交的 bug 报告与功能请求先走 `triage`；`to-tickets` 产出的工单已是
  agent-ready，**不要**再 triage 一遍。

## Agent skills

### 问题跟踪

问题通过本仓库的 GitHub Issues 跟踪。参见 `docs/agents/issue-tracker.md`。

### Triage 标签

Triage 使用五个规范标签。参见 `docs/agents/triage-labels.md`。

### 领域文档

领域文档采用单上下文布局。参见 `docs/agents/domain.md`。

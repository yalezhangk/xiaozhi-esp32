# C 相平均局放预警 v15

数据版本：`rma-demo-20261224-v15-pd-warning`。保留 `normal`、`thermal` 场景 ID 和原有二进制字段、scale 与单位；默认 `thermal` 的业务含义改为 C 相平均局放黄色预警。

- 平均局放预警阈值 200 pC。A/B/C 基准为 65/78/310 pC，动态范围为 55～75/68～88/300～350 pC。
- `mean_24h_pc` 沿用平均局放字段；历史由 96 个 15 分钟幅值样本计算滚动均值、峰值。C 相在历史末两周渐升，最后完整一天稳定在异常水平。三相峰值为 75/88/350 pC；实时平均局放波动不超过该峰值。
- 当前仅 `C.mean_24h_pc` 触发 warning：活动预警 1、活动告警 0；温度、温升、气压、环境、机构、电气和保护均正常。原有测温、温升和其他检测逻辑保留；原两条测温事件作为已恢复历史保留。局放类型代码保持正常，不额外推断绝缘故障。
- 默认场景健康指数沿用 97、`health.status=normal`，`operating_status` 与其一致；首页健康环与中央“健康”保持绿色，语音先报“整体运行状态健康，健康指数97”，再单独说明 C 相局放预警。局放栏保持黄色“预警”，右下“告警”显示黄色合计数 1。
- `get_overview.active_alarm_count` 只计告警，新增 `active_warning_count`、`operating_status`。兼容字段 `active_alarms` 仍包含活动预警与告警，必须读取每条 `severity`。`get_pd` 新增平均局放阈值和各相平均局放状态。活动事件值与本轮快照同步，已恢复事件值保留历史证据。
- 局放历史和报告默认选取 C 相 `mean_24h_pc`，局放查询后的历史追问继承该平均值指标；显式指定的相别和指标优先。

## 写入 TF 卡

交付压缩包：`dist/RMA_TF_v15_pd_warning.zip`，内含完整 `rma_demo/versions/rma-demo-20261224-v15-pd-warning/` 和指向该版本的 `rma_demo/CURRENT`。解压到 TF 卡根目录并合并 `rma_demo`；保留旧版本目录，待版本目录复制完成后再替换 `CURRENT`。不要格式化或删除卡内其他文件。

也可使用校验工具安装。下方 `E:` 只是占位盘符，必须替换成实际 TF 卡盘符；仓库根目录、项目 `.venv` 下执行：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/package_tools.py install --source dist/rma_pd_warning_v15/rma_demo_tf/rma_demo/versions/rma-demo-20261224-v15-pd-warning --rma-root E:\rma_demo
& ./.venv/Scripts/python.exe tools/rma_demo/package_tools.py select --rma-root E:\rma_demo --version rma-demo-20261224-v15-pd-warning --web dist/rma_pd_warning_v15/rma_demo_web/versions/rma-demo-20261224-v15-pd-warning --web-pending
```

`install` 不覆盖已有同名版本。`select` 校验本地同源 TF/Web 数据后切换 `CURRENT`；`--web-pending` 表示未发布网页。本次未改 `ecs_web/`、未发布网页。

## 提示词与验证边界

本地中英文回复规则位于 `docs/rma_demo/xiaozhi_ai_prompt.md`，需同步到云端智能体。仓库文件更新不等于云端提示词已更新。运行值、阈值、预警与告警数量必须来自本轮工具结果。

本次验证包括数据生成与完整性/历史/统计/事件校验、63 项 RMA 主机测试、Python/JS 快照一致性、本地 RMA 页面检查及中英文生产 LVGL 主机渲染。主机渲染器和查询探针构建不属于 ESP32 固件构建。

按用户要求未编译 ESP32 固件、未烧录、未执行 monitor、未操作实卡。板上固件应使用本次源码构建，卡内应选择 v15；LCD、实际发声和云端回复由后续实机验证确认。数据均为模拟值。

## 2026-12-25 整体健康口径修正

以上验证边界为 v15 初始交付记录。本次将 `get_overview.data.operating_status` 改为整柜 `health.status`，局部活动事件的数量、等级、读数和阈值保留；同步更新 MCP 工具说明与本地提示词。默认场景整体为 `normal`（播报“健康”）、健康指数 97，同时有 1 项 C 相局放预警。TF v15 数据包无需重装。

已先用回归测试复现旧结果 `warning`，再重编译生产 C++ 数据层探针，64 项 RMA 主机测试全部通过。测试覆盖中英文、多快照、两个场景，以及非正常整柜健康状态不被固定为 normal。快照 4 返回整体 normal、指数 97，C 相局放预警 333.4 pC、阈值 200 pC。中英文生产 LVGL 首页渲染通过，中文中央为绿色“健康”，局放仍为黄色“预警”，右下“告警”为黄色 1。

已使用本地 ESP-IDF v6.1.0、项目 `.venv` 构建 `atk-dnesp32s3`，保留 `zh-CN` 和 `wn9_nihaobaiying_tts2`，生成 `build/xiaozhi.bin` 与 `build/merged-binary.bin`。本次未烧录、未操作实卡、未替换云端提示词；需将更新后的 `xiaozhi_ai_prompt.md` 同步到云端智能体，并在烧录后重新连接语音会话加载新工具说明。实际语音、LCD 和云端回复仍待实机验证。

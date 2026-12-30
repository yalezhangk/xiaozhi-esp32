# 告警处理建议查询的 UI 修复

## 现象与证据

询问“这个告警我该怎么办”后，`get_alarms` 返回成功，但告警页显示数量 1、空测点、`--/--` 和 `--` 等级，下半区为“无操作事件”。

生产数据层主机探针重放 `get_alarms(section=maintenance,status=active,tick=5)` 后，可在生产 LVGL 320×240 渲染器复现同样的占位符。原实现将 `maintenance.jsonl` 中的一条已完成历史巡检记录放入 `data.events`，随后按告警事件绘制。该记录没有告警测点、数值、阈值和等级。

v15/v17 的 `maintenance.jsonl`、`alarm.jsonl`、`assets/i18n.json` 字节一致；基线仅 `dataset_version` 不同。维护文件大小为 229 字节，与用户日志中的 `io_bytes=229` 一致。日志未包含工具完整参数，因此不能直接确认实机传入的 `section`；重放路径的返回结构和 UI 症状与现场一致。

## 修复行为

- `section=maintenance` 的 `data.events` 改为告警证据及其原有 `recommendation`、`possible_cause`。省略 `status` 时默认只取活动事件；显式状态、模块、事件 ID 和分页继续生效。
- 历史巡检记录保留在 `data.maintenance_records.events`，独立保留 `next_cursor`，不作为告警计数或告警行。
- 补齐整柜 `health`；当查询呈现告警列表时，附上最近两条 `operation_events`，避免把未查询误显示为无操作事件。
- 更新板端 MCP 工具说明，明确告警证据与历史巡检记录的字段位置。未新增或更新小智 AI prompt。

不修改局放值、阈值、预警等级、监测方案配置或 TF 数据包，v17 无需重装。本次需要将包含修复的固件烧录后才会在板上生效；重新连接语音会话可加载新的工具说明。

## 验证

73 项 RMA 主机测试全部通过，包括新增的建议查询、正常/预警两场景、中英文、指定事件、过滤、分页及生产 LVGL 可见文字断言。新查询渲染 C 相平均局放及黄色预警；正常场景不把历史巡检记录计作告警。

```powershell
& ./.venv/Scripts/python.exe -m unittest discover -s tests/rma_demo -v
```

重放文件位于本地 `.tmp/rma_alarm_advice/`：

- `maintenance-before.json`/`.bmp`：旧查询结果及异常显示。
- `maintenance-after-zh-CN.json`/`.png`：修复后的中文结果。
- `maintenance-after-en.json`/`.png`：修复后的英文结果。

旧结果夹具通过同一生产渲染器仍报 `FAIL: unexpected visible text: --`，新查询结果的中英文渲染均通过。快照 5 为 C 相平均局放 334.1 pC、阈值 200 pC，原等级保持 warning。

主机渲染不代表实机 LCD、实际语音或云端知识库回复已验证。本次未连接串口、未烧录、未操作 TF 实卡。

固件构建已通过：本地 `C:/esp/v6.1/esp-idf` 的版本文件为 6/1/0，项目 `.venv` 为 Python 3.12.10。使用统一入口构建 `alientek/atk-dnesp32s3`、`zh-CN`、`wn9_nihaobaiying_tts2`，生成 `build/xiaozhi.bin` 与 `build/merged-binary.bin`；应用分区余量约 22%。源码项目版本 2.5.3 不代表已经核实板上固件版本。

```powershell
. ./tools/rma_demo/enter_build_env.ps1
& ./.venv/Scripts/python.exe scripts/build.py alientek/atk-dnesp32s3 --name atk-dnesp32s3 --language zh-CN --wake-word wn9_nihaobaiying_tts2
```

中英文 `section=maintenance,status=all,limit=5` 查询均成功，响应分别为 5090/5204 字节，未超过数据层 6144 字节上限。`git diff --check` 通过，小智 AI prompt 无差异。

# RMA BMM_RM 演示数据契约

当前断路器业务以附件 `BMM_RM_Modbus点表.md` 的 BMM_RM Sheet 为字段依据。这里的值均为本地模拟值，不是 Modbus 实测；地址按原点表记录，零基地址、字序和 Slave ID 均未确认。

## 当前版本

- 数据包：`rma-demo-20261218-v9-bmm-rm`；算法标识：`demo-model-5-bmm-rm`。
- `config/schema.json` 中 `breaker_state` 为每日 23:45 状态和次数快照；完整动作在 `events/breaker.jsonl`。TF 和 Web 各自按版本目录存储，旧版本不删除。
- 固件只接受新算法标识和本次生成的 schema SHA-256。卡上 `CURRENT` 若仍指向 BM100 版本，完整数据查询会报错并使用缺卡回退，不会把旧历史解释为 BMM_RM。安装新包并切换 `CURRENT` 前应确认 TF 卡盘符与目标板。
- 完整分、合闸角位移及线圈、电机电流数组存于 TF 包 `media/`；LCD 只读取基线内每条曲线 32 点预览，避免将大数组装入 MCP 结果。

## 点表映射

`tools/rma_demo/bmm_rm.py` 中 `STATUS_POINTS`、`REGISTER_FIELDS`、`CURVES` 保留功能码、类型、起始地址、每段长度及原始单位。角位移为分闸 330 点、合闸 300 点、间隔 250 μs，原始整数除以 10 得 °；速度、时间、开距、过冲、反弹、总行程也只除以 10 一次，单位分别为 °/ms、ms、°。电流曲线及其摘要保留 mA。分闸/合闸线圈 750 点的间隔分别为 228/456 μs；储能电机 750 点为 9408 μs。

`device_type_code=1`（RM AirSeT V）、`rated_motor_voltage_code=3`（DC110V）及合闸时间演示告警线 55 ms 都是集中定义的**未确认演示配置**。点表未提供厂家正常范围、告警阈值或电寿命算法。现场型号、电操电压和告警标准须另行确认。

## 界面与查询

九页顺序保留；原 `breaker_life` 页改名为 `breaker_coils`，展示储能、动作次数、分合闸线圈电流曲线及三种峰值。机械页显示分合闸时间、角位移曲线、开距、总行程、过冲和反弹。`get_breaker` 使用 `mechanical`、`coils`、`status`、`waveform_summary`、`events`；`get_history` 使用 `breaker_state`。寿命百分比和剩余次数不再作为当前业务返回。

`ecs_web/` 仍含 PIX/BM100 的 `breaker_life` 和“剩余电寿命”展示；按本次约束未改动，不能把该旧站点当作新 BMM_RM 界面的验收依据。

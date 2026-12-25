# RM AirSeT 演示数据契约（schema 1）

> 历史契约（BM100 阶段）；当前测温以 `RMA_CABLE_THERMAL_V11.md`、生成包内 schema 为准，断路器以 `BMM_RM_IMPLEMENTATION.md` 为准。

## 当前交付说明

当前生成配置为 `rma-demo-20261218-v4`。设备编号 `RM AirSet-AH01`、柜型 `RM AirSet`、序列号 `DEMO-RMA-AH01`，历史 BIN 标记 `RMABIN1\0`。此包与旧标记的数据包不兼容；旧版本目录保留。`ecs_web/` 本次保持原样，网页入口尚未适配。

本契约实现四份需求文档的阶段 1，不替代阶段 0 实机门槛。运行数据、算法、事件、图谱及结论均为 DEMO；无真实控制能力。`device_info.json` 中柜型为 RM AirSet，工频耐受电压为 42 kV，短时耐受电流为 25 kA，短时持续时间为 3 s，防护等级为 IP4X。铭牌字段仅保留 `value`，不写入 `source`、`approval_status` 或值为 `PENDING` 的字段；其他铭牌值仍按现有演示配置保留，批准资料列表为空。

## 固定输入与可复现命令

输入为 `tools/rma_demo/demo_config.json`。当前版本 `rma-demo-20261218-v4`，种子 `20261208`，算法 `demo-model-4`。包内历史窗口为北京时间 `[2026-06-11 00:00:00, 2026-12-11 00:00:00)`，183 个日历日，17,568 个 15 分钟时刻/场景。运行时历史与事件工具响应的时间戳按设备时钟映射到当前整 15 分钟，24h 横轴与告警时间使用同一偏移。六个月按每月 11 日划分，不能替换成固定 180 天。

仓库根目录 PowerShell：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/generate_data.py
```

该命令生成并全量校验 TF/Web 包及备用数据。只使用已有项目虚拟环境和 Pydantic 2；不连接串口、卡或服务器。运行时依赖见 `tools/rma_demo/requirements.txt`。目标版本目录存在时拒绝覆盖，失败的半包不能激活。复现时使用新目录，例如 `--output .tmp/rma-reproduction`；修改数据时使用新 `dataset_version`。

仅在准备新固件基线时，显式刷新编入固件的最小备用头文件：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/generate_data.py --output .tmp/rma-firmware-input --firmware-header main/boards/alientek/atk-dnesp32s3/rma_generated/rma_fallback.h
```

兼容数据包更新不需要执行 `--firmware-header`，也不需要重新编译/烧录；固件原有备用快照会保留其原数据版本。生成头文件禁止手工修改。

## 文件布局与存储职责

```text
dist/
  rma_demo_tf/rma_demo/versions/<version>/
    manifest.json
    config/{settings,device_info,inventory,scenarios,schema}.json
    assets/{i18n,terms}.json
    golden_vectors.json
    scenarios/<scene>/
      baseline.json
      history/<module>-YYYY-MM.bin
      aggregates/<module>-{daily,weekly,monthly}.json
      events/{breaker,life,protection,switch,alarm,maintenance,communication}.jsonl
      media_index.json
      reports/report_summary.json
  rma_demo_web/versions/<version>/
    # TF 包全部共享文件，加上：
    media/<waveform_or_prpd_id>.json
    manifest.json
  rma_demo_firmware/{fallback.json,rma_fallback.h}
  rma_demo_size_report.json
```

模块包括 `thermal`、`environment`、`electrical`、`pd` 和 `breaker_life`。前四者每 15 分钟一条，寿命每日 23:45 一条，事件使用实际动作粒度。TF/Web 使用相同历史、配置、快照和报告摘要字节，仅 manifest 的 package/文件表和 Web 完整媒体不同。TF 无完整波形及 PRPD 数组。历史分月可直接定位固定记录，不要求全量读入板端内存。

聚合选用 JSON，便于审查字段统计、计数和峰值时间；原始完整历史仍为定长 BIN。架构文档中聚合 BIN 是建议布局，本实现不依赖 C++ 结构体布局。JSON 配置、BIN 历史、JSONL 事件均有明确契约。

Flash 仅编入正常场景备用 JSON：基础 DEMO 铭牌、12 点温度、基础位置、健康及 `history_available=false`。`status=fallback`、`source=FLASH_FALLBACK` 与真实读取成功状态分离。当前代码已实现版本校验、查询及失败时采用该快照，并完成主机测试；新源码不再读取 `rma_demo/phase0/t08.json`。板上旧固件不会自动获得这些能力，仍需授权烧录和实机验收。

## manifest 与来源

`manifest.json` 使用 `Manifest` Pydantic 模型校验，包括 schema/dataset/generator/algorithm 版本、设备、时区、UTC 起止、采样间隔、各场景采样数、完整场景白名单、包类型及 `demo=true`。`files` 为相对 POSIX 路径映射，每项含 SHA-256、小写十六进制哈希、实际字节数和行数。BIN 的 rows 是记录数，JSONL 是事件行数，小型 JSON 视为一个文档。manifest 不自哈希；交付时另行记录其哈希作为信任锚。

`source_sha256` 为排序后的配置 JSON、`contract.py`、`generate_data.py`、`validate_dataset.py`、`snapshot.mjs`、`rma_snapshot.h` 按顺序拼接后的 SHA-256。TF/Web 必须相同。文件哈希检测意外损坏，不提供签名认证。相同输入和源码生成相同业务文件、manifest 和报告摘要；文件系统 mtime 不作为业务数据。

拒绝缺文件、未列入清单的额外文件、错误大小/哈希、不兼容 schema、非法路径及逃逸包根目录的符号链接。只有完整生成、全量校验通过的数据包才可交付；离线选择工具校验完整性，不能代替生成器的业务语义测试。

## BIN 字节布局

文件头为 32 字节，Python 格式 `<8sHHIqII`，所有多字节值均 little-endian，无填充。

| 偏移 | 类型 | 含义 |
|---|---|---|
| 0 | char[8] | magic：`RMABIN1\0` |
| 8 | uint16 | schema：1 |
| 10 | uint16 | 字段数 |
| 12 | uint32 | 记录长度，字段数 × 4 |
| 16 | int64 | 第一条记录 UTC epoch 秒 |
| 24 | uint32 | 间隔，900 或寿命 86400 秒 |
| 28 | uint32 | 记录数 |

记录为顺序排列的有符号 int32。字段顺序、物理单位、整数缩放、DEMO 来源、量程见包内 `config/schema.json`；该文件与生成器中的受支持 schema 必须完全一致。物理值 = 存储整数 / scale。例如 685/10 = 68.5°C，1850/10 = 185pC，91283/1000 = 91.283% 剩余电寿命。值 `-2147483648` 单独表示缺失，零是有效零值，不使用 NaN 或本机浮点布局。

寻址：`record_index=(t-start)/step`，仅接受窗口内对齐采样点；字节偏移 `32 + record_index * record_bytes`。不得将时间窗外、非对齐时间、缺失数据或解析失败默认为零。

| 模块 | 字段顺序概要 | 记录字节 |
|---|---|---:|
| thermal | T01…T12；每点依次 temperature、ambient、rise、expected、threshold、deviation、rate、current、load、online | 480 |
| environment | ambient、humidity、dew_point、dew_margin、risk、online、battery | 28 |
| electrical | 三相电流、三组线电压、频率、P/Q/S/PF、两类电能、负载、不平衡、online、自检、保护活动 | 72 |
| pd | A/B/C 各 amplitude、noise、repetition、24h_peak、type | 60 |
| breaker_life | 剩余百分比、额定/满容量剩余次数、机械操作次数、短路开断次数、最近开断电流 | 24 |

offline 与异常不是同一个概念。`online=0` 表示通信离线，对应测量应标为缺失；阈值越限不能自动解释为离线。当前六个演示场景都保持通信在线，离线及坏卡场景由后续运行时测试注入。凝露风险枚举 0/1/2 为正常/关注/高风险；局放类型 0/1 为背景/合成类内部放电，不宣称真实识别。

## 统计与模拟模型

聚合按北京时间自然日、ISO 周（周一开始，跨年用 ISO week-year）、自然月分桶，首尾周裁剪到历史窗口。统计保存整数 `count/sum/min/max/min_at/max_at`。缺失值不计 count/sum/min/max；全缺失时 count=0、sum=0、极值及时间为 null。平均值从 `sum/count/scale` 得到，长周期合并使用 sum 与有效 count，不能平均每日均值。并列极值保存最早出现时间。寿命日记录代表所在日，聚合窗口按该日零点边界，不平移到翌日。

模型是 DEMO 数学模型，不是产品标准、实际诊断阈值或 POI-MV 算法：

- 当前负载：每日正弦项 + 固定种子/日期的小扰动；三相电流按 1250A 模拟额定值及 0.99/1.01/1.00 因子计算。12 点与对应相电流共享数据。
- 预期温度的 0.1°C 整数值 = ambient + 70 + floor(load² × (20 + group_index) / 100000)。动态阈值 = expected + 120；实际温升 = temperature − ambient；预期偏差 = temperature − expected。速率由相邻 15 分钟温度差 ×4 得到 K/h。首样本速率为 0。
- 高湿采用末 14 天渐升项。露点采用 Magnus 公式，a=17.62，b=243.12°C：γ=ln(RH/100)+aT/(b+T)，Td=bγ/(a−γ)。风险以湿度及环境温度到露点差估算，缺少表面温度，不断言真实凝露。
- 电气模型：12kV、50Hz、PF=0.94，S=√3×U×平均I，P=S×PF，Q=S×√(1−PF²)。初始电能为 100000kWh / 40000kvarh，每条样本加入本 15 分钟消耗。累计值不下降；三相不平衡为演示中的约 1%。
- 温升场景末 14 天只给 T08 加渐升项；局放场景只给 B 相加渐升项；环境场景提高湿度；机械异常在最后一月第 25 日合闸事件后保留 78ms 异常合闸时间（正常 48ms）。combined 同时包含这些异常，并有一次历史保护动作及恢复。
- 每个分段月第 5、25 日各安排一组 10:00 分闸、10:15 合闸。初始机械操作数 1200、短路开断数 2、剩余电寿命 91.307%，窗口前最近一次开断电流初始设为 0A（模拟空载开断）。普通开断消耗 0.002 个百分点，合闸和每日采样不消耗电寿命。12 次分闸后当前基线剩余 91.283%。剩余次数按剩余预算对应 10000 次额定电流/30 次满容量的演示上限向下取整，不代表确切可用年限或正式寿命算法。
- 活动告警阈值：T08 > 动态阈值；RH≥85%；合闸时间>65ms；B 相局放>100pC；保护活动=1。告警事件保留首次发生、最近证据、恢复时间、模块/点位、数值/scale/阈值、原因及只读核查建议。跨模块相关性不能表述为已证实因果关系。
- 首页健康指数沿用 normal=98、默认场景=97，status=normal，绿色展示。保留 normal 和 thermal 场景 ID；thermal 自 v15 起为 C 相平均局放黄色预警，活动预警 1、活动告警 0，当前三相电缆头温度及温升正常。平均局放阈值为 200 pC，数据仍使用原 mean_24h_pc 字段（scale=10）；A/B/C 基准分别为 65/78/310 pC，动态范围分别为 55～75/68～88/300～350 pC。保留测温、温升及其他检测能力和已恢复事件。该健康指数是展示值，不代表实时诊断结果。

`get_overview.data.operating_status` 表示整柜健康状态，与 `health.status` 一致；`normal` 在中文 UI 和语音中表达为“健康”，英文为“healthy”。局部事件通过 `active_warning_count`、`active_alarm_count` 和 `active_alarms[].severity` 单独表达，不覆盖整柜状态。默认 v15 场景返回健康指数 97、整体 `normal`，同时保留 1 项 C 相局放 `warning`、0 项 `alarm`。首页右下“告警”显示两类活动事件合计 1，保持黄色；工具中的两类数量仍分开返回。

所有公式都在 `generate_data.py` 中实现并验证；真实产品技术参数需另行批准。

## 事件、报告及媒体

JSONL 每行一个 UTF-8 JSON Event：`id/timestamp/scene_id/kind/demo/data`；按时间排序，ID 在场景内唯一。life/switch/protection 通过 `breaker_event_id` 关联动作，保护事件的故障电流与对应开断一致；life 只关联开断，保留消耗，日快照可据此重建累计状态。维护记录的 alarm_ids 必须存在，当前仅含未关联告警的模拟常规巡检。

每个场景 6 份月度摘要、1 份半年摘要；异常场景另有末 14 天专项摘要。摘要包括五类业务的原始数据统计、动作机械量统计、健康统计、事件引用、建议、窗口及固定生成时刻。两个语言读取同一摘要事实；中英文文本通过共享字典和测点清单映射。完整 HTML/PDF 报告、报告界面和 CSV 导出属于阶段 4，本轮不生成假链接。

波形/PRPD 为独立的 Web JSON。动作波形含线圈、电机、行程通道，分别声明单位、起始时间和采样间隔；线圈/行程按 ms，电机覆盖约 8 秒。事件引用 waveform_id，媒体反向引用 event_ids。PRPD 含相位°、幅值pC、计数及合成类型；TF 只保留 ID/摘要/Web 相对路径，不保存完整数组。

## 确定性快照与跨语言规则

基线为固定历史最后一个采样时刻，`snapshot_id=0`。合法 tick 为整数 `[0,max_tick]`，每 tick 30 秒。快照 `as_of = baseline.as_of + tick×30`，它是模拟时间，不能冒充当前实时时钟。

point 是 1…12；tick=0 时 delta=0，否则：

```text
delta = (tick * 7 + point * 13 + seed) % 17 - 8
```

delta 单位为 0.1°C，仅同时调整 temperature/rise/deviation，幅度≤0.8°C/K。环境温度、湿度也分别按 tick 在基线值附近最多变化 ±0.8°C 和 ±0.8 个百分点；露点与露点裕度同步调整，保持 `ambient_c - dew_point_c = dew_margin_k`。其他业务量、告警和健康沿用固定场景基线。rate 继续表示历史最后两个 15 分钟样本的变化率，不是 30 秒抖动导数。历史文件不随 tick 改写。缺失字段保持缺失。

局放 `amplitude_pc` 是最后一个 15 分钟历史采样点的当前幅值，不是平均值或最大值；`mean_24h_pc` 和 `peak_24h_pc` 分别为截至该点过去 96 个有效 15 分钟历史采样的均值和最大值。tick>0 时，A/B/C 当前幅值分别按确定性公式在基线附近最多变化 ±0.8 pC，背景噪声最多变化 ±0.3 pC，重复率按 `100 + amplitude_raw // 4` 更新；24 小时历史均值、峰值与类型枚举不变。当前幅值始终低于历史峰值，历史 BIN、聚合、报告和 PRPD 图谱不随 30 秒快照改写。

golden_vectors 含 2 场景 × tick(0,1,42,max_tick) × 两语言，共 16 条。Python 与 JS 比较完整快照；C++ 主机测试同时核对测温、环境和局放的动态字段与固定的 24 小时局放统计。构建及主机测试不等于实机测试。

语言只允许 `zh-CN/en`，切换仅改变 language，不改变数据标识和事实。MCP 语言缺失时的继承逻辑属于阶段 2，本数据算法对非法语言直接拒绝。固件固定入口为 `http://106.15.190.13:8080/nameplate/rma/`；网页目录本次未修改，入口可用性待验证。

## 复验

```powershell
. ./tools/rma_demo/enter_build_env.ps1
& ./.venv/Scripts/python.exe tools/rma_demo/validate_dataset.py --tf dist/rma_demo_tf/rma_demo/versions/rma-demo-20261218-v4 --web dist/rma_demo_web/versions/rma-demo-20261218-v4
& ./.venv/Scripts/python.exe -m unittest discover -s tests/rma_demo -v
& ./.venv/Scripts/python.exe tools/rma_demo/check_cpp_vectors.py dist/rma_demo_tf/rma_demo/versions/rma-demo-20261218-v4
node tests/rma_demo/check_snapshots.mjs dist/rma_demo_tf/rma_demo/versions/rma-demo-20261218-v4
& ./.venv/Scripts/python.exe tools/rma_demo/check_firmware.py --app build/xiaozhi.bin --fallback dist/rma_demo_firmware/fallback.json --output .tmp/rma-firmware-resource-check.json
```

主机测试使用仓库 `.tmp` 临时目录，含完整重新生成、manifest 逐字节可复现、两个版本独立安装/切换/回滚、坏包拒绝及原目录其他文件保留。实际 TF 操作见 `TF_PACKAGE_GUIDE.md`；硬件、音频、云端、LCD、ECS、FAT 断电恢复均须在对应阶段另行实测。

# Smart PIX DEMO — 技术架构与数据契约

> 历史架构稿（BM100 阶段）；当前三相电缆测温见 `RMA_CABLE_THERMAL_V11.md`，断路器实现见 `BMM_RM_IMPLEMENTATION.md`。

> 历史档案：本文保留原 PIX 演示阶段的需求或验收事实，仅供追溯；当前 RMA 实现以源码、`DATA_CONTRACT.md` 和 `xiaozhi_ai_prompt.md` 为准。

对应 PRD R01–R32。以下文件名、接口、数据编码为建议实现设计，不代表现有源码已实现。Codex 需先检查本地 commit、目录和 API 后适配。

## 1. 部署边界

```
小智云端（中英文ASR / 逐轮语言判断与LLM / MCP调度 / 双语TTS）
     ⇅ 原有小智协议、网络连接
ESP32-S3（Flash：固件/MCP/分析/9页LVGL/二维码/最小备用快照）
     ⇅ PSRAM有界缓存 ⇄ 32GB TF卡（5类业务、6场景、半年完整历史）
     └── LCD QR → 手机浏览器 → ECS/Nginx/HTTPS 静态站
Windows Python 生成器 → 版本化数据源 → TF数据包 + Web完整数据/报告
```

无需 MySQL、Redis、FastAPI 或额外 Python MCP 运行服务。开发电脑仅构建时使用。公网网站和小智在线语音仍依赖网络；TF卡正常时本地业务及完整历史查询不依赖云端；TF故障则降级至最小备用快照。网站无用户登录、无真实客户数据、无设备控制。

## 2. 本地源码与工程结构

基于用户当前已成功编译、烧录的小智自定义开发分支，不擅自升级上游源码或切换分支。首先执行 `git status --short`、`git branch --show-current`、`git rev-parse HEAD`、`git describe --tags --always`、`idf.py --version`；核查 sdkconfig、partition table、dependencies.lock、真实 board 目录、LCD 初始化点、MCP 注册时序、UI 锁、按键映射、资源路径、TF卡驱动/挂载、SPI或SDMMC总线与GPIO/DMA资源。核查实际板型目录（例如 `boards/alientek/atk-dnesp32s3`），以本地源码为准。若 UI 初始化由 Application 调用，业务 UI 须在其完成后创建；不要在板型构造阶段假设 UI 已完成。不得再次初始化 LVGL。

建议逻辑布局（按现有工程规范调整）：

```
<repo>/
  main/pix_demo/                 # 业务代码，显式加入 CMake；或放当前板型目录
    pix_demo.{h,cc}             # 初始化、编排、生命周期
    rma_data.{h,cc}             # 查询接口和数据读取
    pix_storage.{h,cc}          # TF挂载、版本校验、分块读取及故障降级
    pix_generated/              # 仅数据契约/最小备用快照，禁止手工编辑
    pix_history.{h,cc}          # 聚合及趋势
    pix_analysis.{h,cc}         # 模拟健康、告警与证据
    pix_scenario.{h,cc}         # 场景、快照、重置
    rma_mcp.{h,cc}              # 工具注册、参数校验及结果
    pix_language.{h,cc}         # 逐轮语言状态、LCD自动/手动模式及同步
    rma_ui.{h,cc}               # 页面路由、UI 状态
    pix_pages/                  # 9个一级页面及详情
    pix_qr.{h,cc}               # URL 与 QR 生成
    pix_i18n/                   # 中英文资源
    pix_offline/                # 离线状态及TF故障降级（无预置音频）
  tools/rma_demo/               # Python 可重复生成和校验
    demo_config.json
    generate_data.py
    generate_reports.py
    build_web.py
    validate_dataset.py
    build_tf_package.py         # TF数据包与校验清单
  dist/pix_demo_tf/              # TF部署产物，不链接进固件
  pix_demo_web/                 # 网站源码/静态产物按实际约定拆分
  docs/rma_demo/                # PRD、架构、数据、验收及操作文档
    RMA_AGENT_PROMPT.md         # 可复现智能体角色与语言规则
  tests/rma_demo/               # 数据、契约、固件、网页、集成测试
```

建议不要把所有业务堆在 lcd_display.cc、application.cc 或板型初始化文件。只在必要的现有初始化、状态机、构建和按键入口做最小集成。确保新增文件被实际编译，而不是仅创建目录。

## 3. 数据模型与生成流程

统一生成器使用固定种子、版本、明确演示时间基准（含时区）、中英文业务术语与文本资源、设备 ID、场景 ID、采样间隔、算法版本和模式。生成规范化的完整数据集，验证后再导出板端数据和静态站数据；报告从同一数据源生成。输出 `manifest.json`：schema_version、dataset_version、generator_version、device_id、timezone、history_start/end、sampling_seconds、scene_ids、文件哈希及行数。相同配置和种子产生相同业务数据（PDF 文件时间等元数据可单独处理）。

逻辑数据集：

| 数据集 | 粒度 | 主要字段 |
|---|---|---|
| device_info / inventory / points | 静态 | 铭牌、设备型号、测点ID、分组、相别、单位、来源、模拟标识 |
| thermal_history | 15分钟 | 12点实际温度、温升、预期、动态阈值、有效性 |
| environment_history | 15分钟 | 温湿度、露点、风险 |
| electrical_history | 15分钟 | 三相电流电压、功率、电能、负载及不平衡 |
| pd_history | 15分钟 | 分相局放量、噪声、重复率、峰值 |
| breaker_events | 动作 | 事件ID、动作、时间、机械指标、波形ID |
| breaker_waveforms | 样本（仅ECS） | event_id、通道、时间轴、幅值、采样元数据；TF仅索引/摘要 |
| life_history | 开断/每日快照 | 开断电流、次数、剩余电寿命及剩余次数 |
| pd_prpd_samples | 样本（仅ECS） | phase、相位、幅值、计数、图谱ID；TF仅索引/摘要 |
| switch_events | 状态/事件 | 断路器、手车、接地开关、基础联锁、变化时间；无TS110专项 |
| protection_events | 事件 | 保护类型、故障电流、时间、关联动作ID |
| communication_status | 快照/事件 | 设备在线、更新时间、质量标志 |
| alarm_events | 事件 | 阈值、证据、级别、状态、恢复时间、建议ID |
| maintenance_records | 事件 | 巡检与维护、关联告警ID |
| reports | 月/半年/专项 | 时间窗口、场景、版本、指标摘要、文件路径 |

数据层必须区分：数值缺失与零、传感器离线与设备异常、实际温升与预期偏差、机械寿命与电寿命、测量值与模拟诊断。时间戳统一采用 UTC epoch 或明确 ISO 时间，展示用配置时区。累计电能和操作计数应非递减（重置/更换显式记录），寿命随开断变化，保护事件与断路器动作可关联。告警与当前测量证据一致；正常场景不应沿用异常场景活动告警。

TF卡保存6种场景的当前基线、六个月完整15分钟连续历史、日/周/月聚合、事件及波形/图谱索引和报告摘要。ECS保留相同历史及完整波形、PRPD、报告。Flash只保留最小正常场景备用快照，不含全量历史。日聚合保存 min/max/sum或mean/count，长周期平均按有效样本计数加权；按需保留事件极值及时间。查询时返回实际粒度、窗口、有效数量，不能伪造缺失原始数据。

历史采用TF卡只读固定记录BIN；JSON用于配置和小型摘要，JSONL用于事件。时间可用规则索引，事件仍保留时间戳。可使用Float32或经过量程/精度验证的定点整数（如0.1°C），禁止直接依赖C++结构体填充或本机字节序。避免全量JSON及半年数据加载到堆；6场景允许独立文件或共享基线加差量，须保持语义一致。生成器输出各文件和固件资源实际字节数；分别记录app/OTA slot、TF包、内部heap及PSRAM峰值/最低余量。不得因空间不足擅自删功能或改分区。

## 3.1 存储分工与容量约束

| 介质 | 数据职责 | 约束 |
|---|---|---|
| Flash（标称16MB） | Bootloader、现有分区/OTA/NVS、小智及PIX代码、核心启动资源、最小正常备用快照 | 保留现有分区；按实际单个app slot核算，不把TF容量当OTA空间 |
| PSRAM（标称8MB） | 当前快照、分块读取、统计、MCP/JSON及适用LVGL缓存 | 易失、有界；不可全量装载数据，不替代内部SRAM/DMA约束 |
| 内部SRAM | 实时任务、必须的DMA及系统/音频缓冲 | 依据SDK能力和实测分配 |
| TF卡（32GB，用户已确认读写） | 五类业务、全部6场景、半年原始历史/聚合、事件、配置、报告摘要、可选外置资源 | 推荐FAT32；保留原卡其他内容，禁止自动格式化 |
| ECS | 同版本完整历史及静态站、完整波形/PRPD、HTML/PDF、技术资料、CSV导出 | 无额外业务后端，无持续实时同步 |

容量示例：184天×96采样/天×80字段×4字节×6场景=33,914,880字节（约32.34MiB）；仅为数值载荷估算，不含元数据、索引及事件。实际字段、日期、卡可用空间及读速需由生成器和设备测量。TF卡解决历史容量问题，不扩大Flash应用分区或运行内存。

## 3.2 TF数据包、文件契约与访问

以下路径为拟定；真实挂载点以本地驱动为准。`CURRENT`指向已校验的活动版本；数据文件放版本目录，便于保留旧版和回滚。无需运行数据库。

```text
/sdcard/pix_demo/
  CURRENT                        # 活动版本标识
  versions/<dataset_version>/
    manifest.json                 # schema/version/scene/time/文件哈希与行数
    config/                       # device_info、inventory、points、settings JSON
    scenarios/<scene_id>/
      baseline.json               # 当前基线、确定性快照参数
      history/                    # thermal、thermal_rise、environment、electrical、pd、breaker_life BIN（寿命每日快照）
      aggregates/                 # daily/weekly/monthly BIN
      events/                     # breaker、life、protection、switch、alarm、maintenance JSONL
      reports/report_summary.json
      media_index.json            # ECS波形/PRPD的ID与摘要，不含完整原始数组
    assets/                       # 双语业务文本、可选外置字体/图片
  logs/                           # 有界运行日志（可禁用）
```

- BIN契约：明确magic、schema版本、字节序（建议little-endian）、字段顺序/单位/缩放、记录长度、起始时间/间隔/记录数、缺失标志；文件头与manifest交叉验证。固定时间索引定位记录，必要时以月或指标拆分；事件有时间戳及稳定ID，按需建立有界索引。不得因解析失败返回0冒充实测。
- 挂载：核查当前板型SD驱动、实际SPI/SDMMC及片选、LCD共享总线、DMA、锁与生命周期；复用已存在的挂载机制，不重复初始化。优先只读打开业务数据，禁止mount失败自动格式化。32GB TF卡已确认读写可用；当前小智固件的并发集成能力仍需实测。
- 查询：缓存当前快照；按指标/场景/时间窗定位读取；分块统计或使用预聚合，返回真实原始采样和返回粒度、有效计数、最大/最小/平均及峰值。MCP不返回整段半年数组；LCD绘制有限点数（例如100–200，按有效绘图区调整），保留峰值。任务队列有界、超时和取消，避免持有显示锁等待I/O；验证语音、LCD和TF并发。
- 更新：Python生成同版本TF包、Web包及报告；先校验包完整性及兼容性，复制至新版本目录，不覆盖当前版本或用户其他文件。优先关机后取卡更新；开机验证后选择新版本，保留旧版，失败回退。活动版本切换应避免半写入文件被使用；断电后重新检查版本目录与标识，不能假定FAT文件系统具备事务原子性。正式切换前确认ECS相同版本可访问；旧二维码对应版本应保留。兼容包更新不重新编译/烧录；schema不兼容需明确升级或回退。
- 故障：卡未插、挂载/读取失败、文件缺失或schema/hash错误，明确区分存储故障与设备告警；小智仍可启动，Flash最小备用数据提供基础铭牌、12点当前温度和正常场景状态，标注备用及历史不可用。完整MCP查询返回明确错误，不编造曲线或生成声称对应不存在数据的二维码。恢复卡后安全重启或显式重载验证，不能在并发读取中拔卡；不要求热插拔。
- 日志：历史文件不随动态tick重写；默认不频繁写卡，日志限量/轮转，写入失败不影响核心业务。TF包独立备份在开发电脑，现场可准备同版本备用卡。

## 4. 确定性场景与快照同步（R11/R12/R29）

建议每30秒推进一个离散 tick（可配置），固定历史不随 tick 重写。由同一场景基线及确定性整数运算产生动态快照，C++ 和 JS 采用相同规格（整数位宽、取模、舍入、范围限制、缺失值）。可以预生成有限快照序列或使用可复现函数；不要分别调用 Python random、C++ rand、JS Math.random 期望一致。

二维码格式（示例，真实域名待配置）：`https://<approved-host>/pix-demo/?v=demo-01&s=thermal&k=42&lang=en#thermal`。

- `v` 数据版本、`s` 场景、`k` 快照索引；`lang` 为网页默认语言（zh-CN 或 en）；必要时增加设备ID、测点/时间范围等短参数。语言与数据标识、场景、快照独立，切换语言不改变业务数据。
- 固定总入口指向默认展示数据；当前状态/业务二维码包含当前快照。二维码生成时原子捕获该快照；在 QR 页面显示期间保留对应显示值和快照标识，避免自动刷新造成扫码错位。再次显示/刷新二维码才捕获新快照。
- 同一次 MCP 查询捕获不可变快照，计算结果、UI 与语音共享该快照。LCD 如随后动态更新，应明确时间；对话结果可追溯到查询时刻。
- 网页验证版本、场景和语言白名单，快照索引范围、业务参数合法性；无效/过期版本显示明确提示，不默默替换为另一场景。保留发布对应版本数据。
- 手机显示“扫码时快照”，不承诺后续持续同步；历史报告标明固定窗口，不能假装记录扫码时的新瞬时值。
- 生成 golden test vectors：全部6场景×多个 tick，Python/C++/JS 输出逐字段对照；单位、舍入、快照时间及健康/告警一致。

## 5. 板端 MCP 工具契约（建议初始设计）

通过当前小智源码的 MCP 注册 API 实现。在云端发现工具前完成注册；优先少量语义清晰的工具，实测工具数量/结果限制及双语工具选择效果。以下11个业务工具（另有1个模拟场景管理工具）为拟定接口，可调整命名或合并而保留功能：

| 工具 | 参数（示例） | 输出及 UI |
|---|---|---|
| self.pix.get_overview | language | 当前状态/健康/告警摘要，首页 |
| self.pix.get_asset | section=nameplate/solution, language | 铭牌/数字化配置，档案或介绍 |
| self.pix.get_thermal | point_id/group/all, mode, language | 测温/动态温升 |
| self.pix.get_environment | language | 温湿度与风险 |
| self.pix.get_breaker | section=mechanical/life/status/waveform_summary, event_id, language | 机械、电寿命、基础位置、波形摘要及扫码入口 |
| self.pix.get_pd | phase, section, language | 局放、图谱摘要及扫码入口 |
| self.pix.get_protection | section, event_id, language | 电气及保护事件 |
| self.pix.get_history | metric, points, period, aggregation, language | 聚合统计、趋势和曲线 |
| self.pix.get_alarms | status, module, alarm_id, language | 告警证据和建议、详情 |
| self.pix.get_report | period/type/module, language | 报告摘要，报告业务二维码 |
| self.pix.show_page | page, language, optional context | 页面/二维码/语言切换 |

另注册 `self.pix.set_demo_scene`（scene、action/reset、language 等明确管理参数，仅模拟；仅允许normal、thermal、humid、breaker、pd、combined）。不注册TS110专项工具。按实际 API 和限制可与 show_page 分组。支持跨模块问答由 overview、历史及各模块工具组合，必要时增加统一分析工具，不让模型直接编造证据。工具数量最终以板端资源和云端发现测试为依据。

所有工具统一返回 language（本轮确定的回复语言）、schema、device_id、scene_id、dataset_version、snapshot_id、as_of、demo=true、status/error、单位、统计时间窗口和精度、结构化值及证据。示意：

```json
{"schema_version":1,"device_id":"PIX-AH01","dataset_version":"demo-01","scene_id":"thermal","snapshot_id":42,"language":"en","demo":true,"status":"ok","data":{"point_id":"T08","location_zh":"断路器下触臂","location_en":"Circuit breaker lower contact arm","phase":"B","temperature_c":68.5,"ambient_c":25.0,"rise_k":43.5,"expected_c":48.0,"threshold_c":60.0},"ui":{"page":"thermal_detail","point_id":"T08","language":"en"}}
```

数值为示例。历史工具默认返回统计/趋势/少量展示点，不把半年完整数组、图谱或 PDF 传给 LLM。UI 读取同一快照和查询对象；错误返回明确原因（未知测点、无数据、粒度不足、暂不可用），不返回虚构数值。检查输入白名单、长度及范围；不接收任意 URL/命令/真实控制操作。

### 5.1 双语 MCP 数据契约

工具名称、参数键、数值字段、枚举、单位、测点ID均保持语言无关。工具描述包含清晰中英文业务词汇及必要示例；自然语言位置、相别映射到稳定业务ID。中英文不开发两套工具，也不存储两份数值数据。

`language` 是 PIX 自定义参数，统一内部标识 `zh-CN` / `en`，不是假定小智协议已内置的字段。依据本地注册接口显式声明参数或使用经验证的公共参数机制；验证当前云端能正确传递。参数缺失或不合法时按可信语言事件、最近明确语言和默认中文处理，绝不因缺少语言字段中断正确的数据查询。

英文查询示例：

```json
{"point_id":"T08","mode":"current","language":"en"}
```

同一快照的中文请求只改变语言字段。MCP返回必要的本地化文本或双语字符串ID及稳定的错误码；LLM以本轮确定语言表达，不将中文或英文枚举作为数值事实。完整波形、PRPD、PDF只提供摘要、资源ID和二维码入口。验证工具数量、schema、描述长度及JSON大小。

## 6. 中英文自动语音交互架构（P0）

### 6.1 语音链路与云端策略

复用ESP32现有麦克风采集、音频编码、网络传输、解码及播放链路。小智云端ASR识别用户语音，LLM根据本轮语音转写判断回复语言、理解意图并调用板端MCP，随后生成对应语言文本并由TTS合成实际音频。板端无需本地语言识别模型、TTS模型或预置离线音频。

优先单个小智智能体、同一个自然可理解的双语音色。阶段0首先以当前已运行固件验证真实ASR、LLM和TTS逐轮中英文切换。检查控制台实际提供的语言模式、模型、角色配置及音色，不能假定某个选项存在。若失败，按以下顺序处理：

- ASR英文转写错误：检查噪声、语言识别模式及ASR能力。
- 转写正确而回复语言错误：检查LLM提示词、会话及语言策略。
- 回复文本正确而音频错误或不可理解：检查TTS及音色双语能力，优先验证同一音色；如确需其他音色策略，须仍满足无需人工切换的P0要求。
- 工具未调用或语言未传递：检查工具发现、描述、参数及模型能力。
- 现有云端仍无法满足时，评估兼容的自建小智服务端或其他语音服务，提交实测证据、影响和方案，经用户授权才能实施。不得用两个手动切换的智能体代替P0能力。

### 6.2 本轮语言决策

优先级：用户明确指定回复语言 > 本轮语音转写中明确的主要语言 > 最近一次明确的对话语言 > 默认中文。混合表达不因产品型号、单位或孤立英文词而错误切换；无法确定的短句、数字及代词结合业务上下文，必要时澄清。语言策略不改变业务上下文。

### 6.3 板端语言管理及同步

`pix_language` 维护本轮回复语言、最近一次明确语言、LCD当前语言、LCD自动跟随/手动指定模式、当前请求标识及二维码语言。初始LCD中文，默认自动跟随确定的回复语言；手动指定LCD不改变语音回复策略，支持恢复自动模式。

可靠语言来源依次考虑：实际协议可用且经过验证的云端语言元数据；PIX MCP `language` 参数；普通对话的可靠转写/回复事件或专用语言同步工具。普通对话不必调用业务工具，但必须验证可用的LCD语言同步通路。显式指定回复语言时，不得仅依用户语音文字猜测界面语言；如需专用同步工具，可优先复用 `self.pix.show_page` 的语言操作（保留当前页面）。没有可验证的字段或事件时不得虚构协议；语言事件不明确则保留最近可靠状态，提交阻塞及解决方案。

UI事件携带会话/请求标识、场景、快照和语言，拒绝过期事件。语言切换与业务上下文分离，保留设备、测点、模块、时间范围、页面及快照；场景变更、明确重置或新主题按业务规则清理不再适用的上下文。语言变化不应造成重新计算或更换数值数据。

### 6.4 智能体角色提示词

将实际可用的完整提示词保存为 `docs/rma_demo/RMA_AGENT_PROMPT.md`，并记录可复现ASR、LLM、TTS及音色配置（不记录密钥）。以下为核心约束：

```text
You are the first-person AI assistant of a Schneider Electric Smart PIX medium-voltage switchgear demonstration unit.
你是施耐德电气 Smart PIX 中压开关柜的第一人称智能助手。
Detect the primary language of the user's latest utterance. Respond in Mandarin Chinese when the user speaks Chinese; respond in natural English when the user speaks English. Switch automatically on every turn without asking the user to switch settings or agents. Follow an explicitly requested response language. For ambiguous short utterances, retain the most recent clear language or clarify if needed.
Preserve equipment, measurement point, scene and time range context across language changes. Product names and engineering units alone do not determine the response language. Pass the selected response language to PIX MCP tools and synchronize the LCD through the verified language mechanism.
使用第一人称。查询运行数据、历史、告警、健康指数或报告时必须调用对应MCP工具；不可编造数值、趋势、评分或诊断。区分模拟异常、可能原因和真实技术标准。完整波形/PRPD通过扫码查看。只允许模拟场景管理和UI操作，不提供真实设备控制或保护定值修改。数据不可用时明确说明。语言自然、专业、简洁，适合现场交流。
All operating data and diagnostic results are simulated for demonstration purposes.
```

角色提示词只约束LLM行为，不能使不支持语言的ASR/TTS自动获得该能力。实机检查Schneider Electric、PIX、EvoPacT HVX、TH110-Y、CL110-Y、BM100、PD100等名称，以及°C、K、kV、A、ms、pC、百分比、数字、小数、时间及日期的可理解性。仅英文文字正确不算音频通过。

## 7. UI 架构与并发

页面层（9个一级页面：首页、12点测温含动态温升、环境、断路器含电寿命、局放、保护及电气、独立历史趋势、告警及健康、电子铭牌/二维码）与数据、MCP 解耦。MCP 回调只做有限查询及提交 UI event，不直接在任意线程操作 LVGL；通过本地版本支持的应用调度/LVGL UI 线程或已验证锁机制，按正确生命周期更新控件。不能持有显示锁执行网络、TF文件I/O、数据重计算或音频操作。TF读取由独立工作任务或经验证的有界异步调度完成；切换场景时用请求代号丢弃过时结果。避免重复创建对象、timer 泄漏、跨线程悬挂指针、UI 阻塞语音。

业务页状态与语音状态正交：CONNECTING/LISTENING/SPEAKING/IDLE 只更新状态提示，业务页保持；首次启动完成后进入首页，网络异常保留本地业务可用。保留配网、激活、升级等必要系统界面优先级，不用全屏业务覆盖阻止设置。多轮上下文由云端与明确结构化参数配合；板端保存有界业务上下文（测点、时间窗、场景、页面），在场景重置、明确新主题时清理。中英文资源通过稳定字符串ID（如 PAGE_BREAKER、BREAKER_OPENING_TIME、STORAGE_UNAVAILABLE）集中管理，覆盖九个一级页面、详情、告警、错误及历史图表；验证中文字符、英文文本宽度、关键字段、字号、换行及单位，基础字体保留在Flash，扩展字体/图片外置须验证当前LVGL文件及字体加载能力，使用实际批准品牌素材；二维码需要高对比、安静区、足够模块像素及真实设备扫码验证。

## 8. Web、报告及部署

静态响应式 HTML/CSS/JS（图表库如 ECharts 可本地打包），不依赖外部 CDN 才能加载核心页面。按场景、指标、月份拆分数据文件并按需请求，避免一次加载全部数据。CSV 导出包含时间、单位、场景、版本、测点；CSV 安全转义。报告采用 HTML+PDF，并标注 DEMO、生成日期、统计周期、版本、场景；提供中文、英文或完整双语内容。网页使用统一语言字典及共享数值；根据二维码lang参数进入对应语言，并支持手动切换而保留场景、业务、时间窗口和快照。PDF 与网页报告的数值从同一统计模块生成。

ECS Nginx 静态站使用独立目录及 HTTPS；预先检查域名、证书、企业公开展示授权。数据版本化目录不可变，发布后保留可回滚版本，入口更新前做链接与文件检查。禁止将真实客户信息、内部文档、密钥或生产凭据放入公开静态资源。实际服务器变更需明确授权，不擅自改现有 Nginx 服务。

## 9. 工程验证条件

本地 commit/SDK/API、Flash分区/内存预算、实际按键及原有音频链路、TF挂载与SPI/SDMMC并发、外置字体加载、TF读取性能及故障恢复、云端工具发现、逐轮ASR/LLM/TTS双语音频及跨语言上下文、LCD可靠语言同步及音色、合法公开域名及批准产品资料。这些是技术验证条件，不视为已通过，不擅自替换成其他架构；如阻塞已确认验收目标，提交证据与修复或范围调整建议。

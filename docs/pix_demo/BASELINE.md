# Smart PIX 阶段0工程与核心验证记录

日期：2026-12-07，Asia/Shanghai。依据本目录 PRD、ARCHITECTURE、IMPLEMENTATION、ACCEPTANCE 四份正式文档，只执行阶段0。本文中的状态以证据为准，不把源码实现、编译成功或用户既有硬件经验等同于新固件实机验收。

**最新状态（2026-12-07）：用户确认英文和 TF 卡验证已通过。** 原工程基线和含 TF 挂载的原型均已构建成功。英文和 TF 卡的最新结论来自用户反馈，早先测试的串口证据按原结果保留。阶段0的 T08→MCP→双语 LCD 纵向链路仍缺逐项证据，详见第 10 节。

## 1. 当前工程与保护措施

| 项目 | 真实结果 |
|---|---|
| 路径 | `C:\job_docs\xiaozhi_ai\xiaozhi-esp32` |
| 分支 | `codex/pix_esp_demo`，未切换 |
| HEAD / describe | `930b42346380fa4a5b848f37b988cea43d678193` / `930b423` |
| 开始时状态 | 仅 `?? docs/pix_demo/`，未覆盖四份正式文档 |
| 项目版本 | `2.5.3`，来自根 `CMakeLists.txt` |
| SDK | 现有 `C:/esp/v6.1/esp-idf`，`idf.py --version` 实际返回 `ESP-IDF v6.1`；tag `v6.1`，commit `fff9895c82d744c7237be8847347bdd1b07c6643`，branch 输出为空（detached） |
| Python | 仅调用项目 `.venv/Scripts/python.exe`，3.12.10；已有 Pydantic 2.14.2、pyserial |
| 编译器 | 现有 `xtensa-esp-elf` GCC 15.2.0，`esp-15.2.0_20251204`；CMake 4.0.3，Ninja 1.12.1 |
| 芯片 / 板型 | `esp32s3` / `CONFIG_BOARD_TYPE_ATK_DNESP32S3=y`，`main/boards/alientek/atk-dnesp32s3/` |
| LVGL / port | `dependencies.lock`：LVGL 9.5.0，`esp_lvgl_port` 2.9.0，IDF 6.1.0 |
| 语言 / 字体 | 当前固件系统语言 `CONFIG_LANGUAGE_ZH_CN=y`，板型字体 `font_noto_sans_basic_20_4`；这不等于云端语音只支持中文，也不证明所有PIX中文字形已覆盖 |
| 串口 | 最初枚举 COM3/4/5/6/11；用户确认 COM11，115200只读采集成功；不沿用旧COM12 |

没有更新上游、安装SDK/依赖、改分区、手工改sdkconfig/锁文件、写卡、擦Flash、烧录、云端正式配置变更、服务器部署或push。只读串口预先将DTR/RTS置False，不发送命令或复位序列；采集窗口未见重启日志，但没有断言所有串口硬件均绝无打开瞬态。

构建前曾保存已有产物与原工程重建结果。二者区别明确：已有产物不证明与板上固件完全一致，未读取Flash核对。仓库清理时已删除这些构建副本及日志。

## 2. 源码集成路径

- `main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc`：I2C→SPI→LCD→BOOT按键→摄像头；唯一 `DECLARE_BOARD(atk_dnesp32s3)`。BOOT单击保留启动配网/语音切换；未加未经验证的按键组合或触摸能力。
- LCD：ST7789，320×240，`SPI2_HOST`，20MHz，DMA自动，队列深度7，单次最大传输153600字节。CLK=12、MOSI=11、CS=21、DC=40；`config.h`虽声明MISO=13，现有SPI初始化实际为 `GPIO_NUM_NC`，不可直接断言已能共享SPI读卡。
- ES8388：I2C SDA=41/SCL=42；音频MCLK=3、WS=9、BCLK=46、DIN=14、DOUT=10，采样配置24kHz。摄像头还占用GPIO4–7、15–18、38/39、45/47/48；XL9555承担部分复位/输出，不能猜测TF片选及使能位。
- `Application::Initialize()` 先 `display->SetupUI()`，再启动音频并添加通用MCP，最后启动网络。原型在当前板型显示子类 `SetupUI()` 调用父类后创建后台读取任务和注册工具，不重复初始化LVGL。
- `McpServer::AddCommonTools()` 暂存并恢复先前自定义工具；发现前完成注册。`DoToolCall()` 通过 `Application::Schedule()` 在主任务执行回调；因此原型回调不等待TF I/O，只复制有界缓存、返回结果及持显示锁更新页面。工具列表源码有8000字节分页上限；真实云端工具总量限制及发现尚待验证。
- 原协议 `stt.text` 对应日志 `>>`，`tts.sentence_start.text` 对应 `<<`，原音频仍由现有协议/AudioService解码播放。已检查的应用事件没有可直接采用的已验证逐轮语言字段。不能把固件locale或ASR文字粗判当作可信回复语言。
- 原型只用 `language=zh-CN/en` MCP参数更新显示语言，缺失或不合法保留最近有效值，初始中文。普通对话使用同一个工具的 `sync_language` 操作，不取业务值；这是待云端验证的同步候选，尚不宣称可靠自动同步。
- 保留原状态机和重连机制，不改共享Protocol契约；业务页不因TTS stop清除，非空系统提示隐藏原型页，配网/激活/OTA优先。LCD、原音频、摄像头及重连的回归仍需实机。

## 3. 真实基线构建与资源

可复现命令（仓库根目录，PowerShell）：

```powershell
. ./tools/pix_demo/enter_build_env.ps1
& ./.venv/Scripts/python.exe C:/esp/v6.1/esp-idf/tools/idf.py --version
& ./.venv/Scripts/python.exe C:/esp/v6.1/esp-idf/tools/idf.py build
& ./.venv/Scripts/python.exe C:/esp/v6.1/esp-idf/tools/idf.py size size-components size-files
```

环境脚本仅使用本机现有路径，限定当前进程，临时目录为仓库 `.tmp`，PATH首项为项目虚拟环境。保留既有Git注入配置并追加SDK目录的进程级safe.directory。初次直接激活未成功：先遇到错误工具根目录/constraints路径，随后EIM安装布局与activate的工具探测不一致。无安装或升级，按既有工具路径建立当前进程环境。第一次构建遇到默认TEMP不可写，保留 `baseline-attempt-temp-denied.log`；设置项目内临时目录后重建成功，退出码0，见 `baseline-build.log`。

| 资源 | 基线实测/配置 | 解释 |
|---|---:|---|
| Flash | 配置16MiB | N16R8来自正式文档/用户；没有通过下载模式探测物理容量 |
| ota_0 | offset `0x20000`，size `0x3f0000` = 4,128,768 B | 现有分区 |
| ota_1 | offset `0x410000`，size `0x3f0000` | 现有分区，最小OTA槽同上 |
| assets | offset `0x800000`，size 8,388,608 B | 不可挪作OTA余量 |
| app binary | `0x29ca30` = 2,738,736 B | 构建日志及文件长度 |
| 最小OTA槽余量 | `0x1535d0` = 1,390,032 B，约33.67% | 工具四舍五入显示34% |
| assets binary | 1,775,705 B | 剩余6,612,903 B，约78.83%；不能当作app余量 |
| bootloader | `0x4160` = 16,736 B | 构建检查通过 |
| 链接DIRAM | used145,098 B / total341,760 B，remain196,662 B | 静态链接布局，不是运行时free heap |
| Flash Code / Data | 1,860,444 / 758,456 B | size JSON；map总计与bin对齐开销不同 |
| PSRAM配置 | Octal、80MHz，malloc集成 | 标称8MiB；本轮没有实际容量及最低余量证据 |
| 内部内存配置 | alwaysinternal1024 B，reserve102400 B | 不等于保证始终可用 |
| 当前板上内部heap | free143291 B；语音期间139455/139479 B；历史最低33468 B | COM11已有固件的真实采样；不是原型测量，不是24小时压力结果 |
| TF阶段0样本 | 251 B JSON | 仅一个T08固定快照；不是阶段1半年/六场景数据包 |

基线 app SHA256：`BF09F9A1D126843C18AF1F935E40C1E769E66A4169C5B7343300E07ED34AABC0`。
完整产物见 `baseline-sha256.csv`，分区源见 `partitions/v2/16m.csv`；NVS、OTA及其他原分区未改。初始sdkconfig SHA256 `9D5C70E72DECAC9B6AC8FC1A2A3F0D5EA0F03A9890C652F1D93AB91954C0F10E`，锁文件 `4FFAF29FE5C6180332B0EA59C09390E908DFBD7FA1485536AF7DC042558E7C6D`，构建后相同。

`baseline-size.log`保存三种size输出，部分子进程表格边框有编码乱码；`baseline-size.json`为直接运行 `-m esp_idf_size --format json2 <map>` 的可读结构化结果。现有工具不接受format=json，首次失败保留为 `size-format-first-attempt.log`。

恢复准备：baseline目录保留app、bootloader、partition-table、ota_data_initial、assets、flasher_args及flash_args，偏移与原构建一致。若日后需要恢复，先取得烧录授权并决定是否保留现有NVS/OTA状态，核验哈希及板型；不要把完整flash_args当作仅app升级操作。本轮没有执行任何恢复/烧录命令，也没有取得当前板上全部Flash的备份。

## 4. TF卡范围调整与原型边界

用户在本轮明确说明：“这张TF卡连接在板载卡槽中，且读写可用，关于验证TF卡的跳过”。因此卡硬件读写能力记录为**用户已确认，本轮实测跳过**，不反复要求重新验卡。

当前选中板型没有SDMMC/SDSPI挂载调用，没有TF GPIO/片选定义；`tools/tf-card-check/`只有空目录，不能作为已验证驱动证据。实际文件系统、容量/空闲量、卡型号、当前固件挂载点、总线模式及并发性能未知。板载可读写不自动证明此分支已挂载。读写延迟、LCD/音频并发、缺卡及坏文件的板端测试均未执行；跳过不等于PASS。

原型固定从 `/sdcard/pix_demo/phase0/t08.json` **只读**，这是明确约定的待接入VFS路径，不声称已挂载。未猜测GPIO、未加可能冲突的总线初始化、未格式化、未自动写入或覆盖卡文件。若该路径没有挂载，会返回 `STORAGE_OR_FILE_UNAVAILABLE`，不返回68.5冒充读到的数据。需要在获得可靠接线/现有驱动后补上板型挂载适配，才能真正走通TF链路。

样本为阶段0授权测试数据：`fixtures/t08.json`，DEMO/thermal/T08/B，固定 `phase0-01`、`phase0-fixed`、时间2026-12-07T00:00:00Z，温度68.5°C、环境25°C、实际温升43.5K。不是真实采集，也不是正常场景备用快照。本轮没有编译任何示例数值进固件；完整12点Flash备用快照属于后续实现。

后台任务优先级1、栈6144 B，单次文件≤2048 B，通知合并，无无界请求队列；首次加载及显式reload读取，平时current返回不可变缓存。无轮询写卡。读取/解析在显示锁外，记录read_us、内部/PSRAM free/min及任务栈余量。reload先使旧缓存失效，读失败不保留旧数值冒充新结果；同一固定快照语言切换不改变数值。任务/锁分配失败有错误状态。暂不支持热拔插、版本包hash校验、半年分块统计或时延保证。

## 5. P0实际云端测试

| 配置/证据 | 记录 |
|---|---|
| 当前角色 | 串口回复“我是百应”，仍为用户原角色；没有应用PIX提示词 |
| LLM | 用户确认 `qwen3.6（快速响应）`，未自行查到后台配置截图 |
| ASR / TTS / voice | 用户在小智后台没有看到，未知；不得虚构型号、语言模式或音色 |
| 智能体/会话ID | 未获取，不写入凭据；同一设备连续采集窗口，未执行切智能体/重启，但没有session_id级审计证据 |
| 输入输出 | 用户真实对设备说话，COM11只读记录转写及回复文本；用户确认英文问题实际听到中文 |
| 原始音频文件 | 本轮未取得外录，不能评估英文发音、专业术语或TTS英文能力 |

关键语音复测记录（原始日志已清理）：

```text
I (5412498) Application: >> What can you help me with.
I (5413418) Application: << 我可以帮你查询天气、播放音乐、讲笑话，
```

此前同一采集窗口记录中文“请介绍一下你自己。”及中文回复“我是百应，你的智能助手…”。55秒窗口只捕获上述部分轮次；不把未捕获的Hello、切回中文、技术术语、显式英文指令等十句全部标为执行。

**阶段0英文自动回复用例：FAIL。** 该英文句子的ASR转写可读且语义正确；LLM回复文本为中文，用户确认扬声器也是中文。故已观测的首个阻塞在回复语言策略/LLM输出环节，不能认定ASR全面通过，也不能认定TTS不支持英文。转写至首段回复日志相差920ms，仅为两个文本事件间隔，不是麦克风到扬声器端到端响应时间。

跨语言多轮业务上下文：NOT RUN，没有捕获带同一业务实体/时间范围的三轮跨语言对话；现有原型只支持T08当前值，最高点、同组三相及半年趋势均未实现，不用虚构数据演示L11。T08共用MCP、language传递、普通对话LCD同步、页面保持和对应语言音频：BLOCKED，原型未获烧录授权且尚无TF挂载适配；当前原固件不会凭本地构建获得新工具。

整改候选及复测脚本见 `PIX_AGENT_PROMPT.md`：先在单智能体上验证逐轮语言规则，文本正确后继续验证真实英文TTS及音色；仍失败才评估协议兼容的备用云端，并另行授权配置/部署。当前仅准备文档，未改线上配置，不以手动切智能体、英文文本或预置音频替代P0。

## 6. 最小原型操作与测试状态

新增 `pix_phase0.{h,cc}` 由现有板型CMake glob收集；新增文件后必须执行 `idf.py reconfigure build`。第一次未reconfigure出现vtable链接失败，保留 `prototype-attempt-glob.log`；不能把创建源码当作已参与编译。

统一工具示例（待实机发现验证）：

```json
{"name":"self.pix.get_thermal","arguments":{"point_id":"T08","action":"current","language":"zh-CN"}}
{"name":"self.pix.get_thermal","arguments":{"point_id":"T08","action":"current","language":"en"}}
{"name":"self.pix.get_thermal","arguments":{"action":"sync_language","language":"en"}}
```

返回统一device/scene/version/snapshot/language/demo/status/source；成功含as_of、temperature_c、ambient_c、rise_k；失败明确错误而无测量数值。`reload`为异步请求，返回pending后再current；`hide`关闭页。source明确标为缓存fixture。只有单个业务页，不是9页交付；语言同步不控制云端TTS。

```powershell
. ./tools/pix_demo/enter_build_env.ps1
& ./.venv/Scripts/python.exe tools/pix_demo/phase0_probe.py validate docs/pix_demo/fixtures/t08.json
& ./.venv/Scripts/python.exe tools/pix_demo/phase0_probe.py capture --port COM11 --seconds 55 --output .tmp/new-voice-evidence.log
```

capture拒绝覆盖已有输出文件，采集白名单日志，过滤常见凭据字段，不记录音频；每次仍需人工标注真实输入、实际听音及是否切换设置。

| 检查 | 状态 | 证据及限制 |
|---|---|---|
| 原工程基线build | PASS | baseline-build.log，退出0 |
| 原型最终build/size | PASS | prototype-build.log，最终源码编译/链接退出0；prototype-size.json及下节 |
| 既有全量host tests | FAIL | 147 tests，errors=12，skipped=28，host-tests.log |
| CI选择专项环境修正复测 | PASS | 将Git Bash置于PATH前，15 tests / OK，ci-tests-git-bash.log |
| 主机失败归因 | 未全部关闭 | 初次6个workflow子测试使用Windows系统bash失败；5个test_build用例临时目录清理出现WinError32/5；Ogg用例找不到host `c++`；28个跳过含host C++依赖。不能宣称全套通过；未为此修改无关测试源码 |
| 样本Pydantic校验 | PASS | fixture-validation.log，仅主机契约校验，不是板端JSON运行测试 |
| 样本反例校验 | PASS | fixture-negative-tests.log：缺值、错误版本、越界、NaN及>2048B共5种拒绝；仅测试主机校验器 |
| 新C++文件格式 | PASS | clang-format --dry-run -Werror，format-check.log；旧板型文件只作接入点修改，不整文件重排 |
| 卡硬件读写 | 本轮跳过 | 用户已确认，未新增板端证据 |
| 挂载/读取/并发/故障恢复 | NOT RUN | 挂载集成缺少可靠接线依据；按用户要求跳过TF验证 |
| 英文ASR→回复语言 | FAIL（阶段0用例） | 英文转写→中文文本及实际中文声音 |
| 英文实际TTS能力 | NOT RUN | 尚无英文回复文本后的音频证据 |
| 跨语言上下文、MCP发现、LCD保持 | BLOCKED / NOT RUN | 原型未烧录，当前数据范围不足以执行完整L11 |
| 63项正式验收、24h/30轮 | NOT RUN | 本轮不是完整项目验收；T01也仅完成构建/资源子项，其他条件未全满足 |

## 7. 风险、收口任务与阶段1准备

1. **P0阻塞**：当前单智能体没有遵循英文输入默认英文回复。先按提示词候选授权复测，再获取实际ASR/TTS/voice配置；没有真实英文音频及跨语言上下文证据前，不进入大规模业务/UI扩展。
2. **挂载阻塞**：当前选中板型缺挂载代码及可靠接线来源。保留读卡VFS适配边界；用户跳过验卡不表示允许猜引脚、改LCD总线或格式化。后续补集成后才有真正TF→MCP→LCD纵向结果。
3. **内部内存风险**：当前固件历史最低内部堆约32.68KiB，原型还要增加6KiB任务栈、解析及UI；峰值/碎片/DMA余量必须新固件实测，不能只看8MiB PSRAM。未要求修改分区或削减正式功能。
4. **字体及显示风险**：基础中文字体、英文长度、系统提示遮挡、原音频/摄像头并发及UI时延仍需实机；普通无工具对话依赖LLM调用语言同步工具，可靠性未证实。
5. **阶段0收口顺序**：保留现有运行固件→授权配置复测语言规则及真实音频→可靠TF挂载适配→另行授权烧录原型→查询同一T08快照的中英文数值/语音/LCD→跨语言指代及错误路径→记录PSRAM/内部heap/并发→补验收结论。
6. **阶段1待办（本轮未执行）**：统一生成器配置/固定种子/六个月准确起止/时区→12点×6场景五类数据及事件→明确BIN/JSON/JSONL契约→manifest/schema/hash/完整性→日周月有效计数加权聚合→TF/Web同版本导出及统计测试→12点正常场景Flash备用快照→容量与跨语言golden vectors→独立包更新/回滚说明。完整波形/PRPD仅Web，不加入TF/Flash；保留全部正式需求。

本轮文件修改：板型入口2行接入；新增板型原型2文件；新增本记录、提示词候选、251B样本、环境及探测工具、构建/串口/测试/资源证据。四份正式文档保持原文；源码仍在当前分支，未提交/push。最终产物及资源增量见下一节。

## 8. 最终原型构建产物与增量

最终 `idf.py build` 退出0；完整重新配置构建日志已清理。最终编译包含 `pix_phase0.cc.obj`，不是仅有头文件或未被收集的源文件。

| 项目 | 基线 | 最终原型 | 增量/限制 |
|---|---:|---:|---|
| app bin | 2,738,736 B | 2,744,640 B (`0x29e140`) | +5,904 B |
| OTA槽剩余 | 1,390,032 B | 1,384,128 B (`0x151ec0`) | 约33.52%，构建工具显示34% |
| Flash Code | 1,860,444 B | 1,864,820 B | +4,376 B |
| Flash Data | 758,456 B | 759,992 B | +1,536 B |
| DIRAM静态used | 145,098 B | 145,098 B | 动态创建的任务栈、对象、JSON及LVGL不体现在该增量中 |
| assets | 1,775,705 B | 1,775,705 B | 未增加PIX历史或预置音频 |
| 原型内部heap/PSRAM峰值 | 无 | NOT RUN | 未烧录，不能用旧固件COM11数字替代 |

原型 app SHA256：`D1B304F50221709CD801B47C1EB66BDCBD27E9A968E347A7B4D4DCF1251BECB3`。
当时曾保存 app/ELF/map、bootloader、partition-table、OTA 初始数据、assets 及烧录参数，`prototype-sha256.csv` 曾逐文件记录长度及 SHA-256；这些旧构建副本与日志已在仓库清理时删除。

最终再次核对sdkconfig、dependencies.lock、分区源SHA256，与前述基线相同；新C++文件clang-format检查及跟踪文件 `git diff --check` 通过。所有构建日志中的“to flash”仅为IDF自动打印的建议命令，**未执行烧录**。

阶段0结论仍为**未通过实机门槛**：本地工程及最小原型已可构建，英文自动回复存在已验证失败，TF挂载适配和原型实机纵向链路仍未完成；不将这些未完成项转记为阶段1已实现功能。

## 9. 提示词调整后的复测与 TF 挂载接入

2026-12-07，用户在小智后台加入逐轮中英文切换提示词后，使用现有运行固件通过 COM11 复测。第 5 节保留调整前的原始结果。本轮用“蓝色海豚”代号测试中文→英文→中文，分别记录转写、回复文本、扬声器实际语言和代号是否继承。COM11 的 `<<` 是回复文本，实际听音另行确认。

正点原子的同板型 SD 卡例程给出 TF 片选 GPIO2、SCK GPIO12、MOSI GPIO11、MISO GPIO13。ST7789 的独立片选为 GPIO21。固件仍只初始化一次 `SPI2_HOST`，在 LCD 开始通信前将两个片选置空闲并尝试挂载 TF 至 `/sdcard`。挂载失败记录错误并继续初始化 LCD。后续打开样本仍使用 `rb`，挂载配置禁止自动格式化。一次启动尝试挂载，取放卡后重新上电。参考[正点原子 SD 卡例程](https://www.cnblogs.com/zdyz/p/19072967)和 [ESP-IDF 共享 SPI 总线指南](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/peripherals/sdspi_share.html)。

实机复测使用卡内独立文件 `pix_demo/phase0/t08.json`，与仓库 `fixtures/t08.json` 内容一致。原型启动日志应出现 `TF mounted at /sdcard` 及 `fixture=ok`。同一会话分别问“断路器下触臂 B 相温度是多少？”和“What is the temperature of the lower circuit breaker contact on phase B?”，核对两轮日志均有 `T08 current` 且 `result=ok`，语言分别为 `zh-CN` 和 `en`，LCD 与扬声器均反映同一快照的 68.5°C，实际温升 43.5 K。语音结束后观察业务页是否保留。

挂载版 `idf.py build` 退出 0，app 为 2,795,520 B，比上版增加 50,880 B，最小 OTA 槽余 1,333,248 B（约 32.29%）。sdkconfig、依赖锁文件和分区表哈希与基线一致。旧固件、ELF、map、哈希清单及构建日志副本已在仓库清理时删除。已编译的挂载路径不代表实机已读到样本。实机挂载、MCP 发现、LCD 及音频并发留待烧录授权及样本文件就位。

语音复测记录已清理。中文说出代号后，英文追问被转写为 `What was the cold name? I just give you.`，其中 `code` 误识为 `cold`。设备仍理解意图，中文答出“蓝色海豚”，这轮普通对话的上下文继承成立，自动英文回复文本这轮失败。随后中文明确说“英文回答我”，设备给出英文主体回复 `You just gave me the name "蓝色海豚".`，显式英文指令的文本路径已观察到。后续窗口捕捉到两句英文回复文本，但没有对应输入转写，无法归类为自动或显式切换。实际英文听音结果待用户反馈，跨语言业务上下文仍待实机。

## 10. 用户确认的复测结果

2026-12-07，用户反馈“已确认通过英文和TF卡验证”。按用户确认记录以下两项；第 5、9 节保留各自采样时的现象及结论。

| 检查 | 最新结果 | 证据范围 |
|---|---|---|
| 英文语音播报 | PASS（用户确认） | 用户确认实机英文验证通过。前次日志中英文问句后回复中文的轮次仍保留。此次反馈未附逐轮转写、回复音频或同会话自动切换记录。 |
| TF 卡验证 | PASS（用户确认） | 用户确认 TF 卡验证通过。此次反馈未附固件版本、挂载日志、样本读取结果或性能数据。 |
| T08→MCP→双语 LCD 与音频 | 待记录 | 尚缺同一快照的工具调用、页面及对应语言播报记录，无法据此确认阶段0的完整纵向验收。 |

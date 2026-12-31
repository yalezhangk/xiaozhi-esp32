# RMA Hi, 百应本地唤醒

本说明取代早期 RMA 文档中的正常运行唤醒词及构建命令。早期构建结果和串口日志仍保留原记录，不代表新固件已通过实机验收。

## 识别与显示

- 固定 ESP-IDF 6.1.0、ESP-SR 2.4.7，未升级依赖。
- 当前依赖没有兼容的 Hi, 百应专用 WakeNet 模型，使用 ESP32-S3 支持的中文量化 MultiNet5 `mn5q8_cn`。相比本地 `mn6_cn` 的约 3.69 MB 模型文件，本模型约 2.20 MB，且无需额外 `fst` 资源；实际运行内存与 CPU 须上板测量。
- 中英文实际识别都使用同一条中文拼音命令 `hai bai ying`（英文 Hi + 中文“百应”），阈值 60%，检测窗口 3000 ms。0.60 是待现场校准的初始值，不能据编译结果保证噪声识别率或误唤醒率。
- `--wake-word hi_baiying` 设置 `CONFIG_USE_CUSTOM_WAKE_WORD=y`、`CONFIG_SR_MN_CN_MULTINET5_RECOGNITION_QUANT8=y`、`CONFIG_CUSTOM_WAKE_WORD="hai bai ying"`、`CONFIG_CUSTOM_WAKE_WORD_THRESHOLD=60`。本板未指定 `--wake-word` 时也默认使用此配置。
- `CONFIG_CUSTOM_WAKE_WORD_DISPLAY` 在中文构建中为 `Hi, 百应`，英文构建中为 `Hi, Baiying`；它只用于提示及命中事件文本，不参与识别。开机提示复用现有 `WAKE_WORD_HINT` 国际化模板；RMA 待机提示随原有运行时语言切换，模型不会因此重载。
- `scripts/build.py` 从全新 `sdkconfig` 生成配置；`scripts/build_default_assets.py` 从最终配置打包 `srmodels.bin` 及 `index.json.multinet_model`，正常产物不包含旧 WakeNet。显式自定义模式下，固件命令、语言和阈值优先于 assets 元数据；缺少 MultiNet 资源则报告错误，不自动启用旧 WakeNet。

## 原交互机制

继续使用 `AfeAudioEngine` 的 AFE 单声道输出、`CustomWakeWord::FeedMono()`、`AudioService` 回调及 `Application` 状态机。MultiNet 命中后走原来的 `AbortSpeaking`、解码队列清理、云端取消和重新聆听流程；未改权限识别、本地 OGG 期间的检测开关或多轮对话策略。

ATK 当前 codec 没有播放参考通道（`input_reference=false`），原有 AEC 能力及条件保持现状，不能将本次改动宣称为新增或验证了回声消除。播报声音干扰、视频流并发下的识别和稳定性都需要实测。

## 编译、烧录与监控

在仓库根目录 PowerShell 的同一终端执行：

```powershell
. ./tools/rma_demo/enter_build_env.ps1
& ./.venv/Scripts/python.exe --version
Get-Content (Join-Path $env:IDF_PATH 'tools/cmake/version.cmake') | Select-Object -First 3
& ./.venv/Scripts/python.exe scripts/build.py alientek/atk-dnesp32s3 --name atk-dnesp32s3 --language zh-CN --wake-word hi_baiying
# 英文构建：将上行 --language 改为 en-US，--wake-word 不变。

# 用户自行烧录；COM15 仅为本次枚举到的非蓝牙串口，仍须确认它连接的是目标板。
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM15 flash
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM15 monitor
```

构建覆盖 `build/` 中上一个语言版本。`idf.py flash` 按当前 `build/flash_args` 烧录，包括 `generated_assets.bin`，不能只烧录 app。无需改云端提示词或更新 TF 演示数据。不要擦除 Flash 或格式化 TF。

## 串口与人工验收

启动应出现 `Model ... mn5q8_cn`、`Wake command 1: hai bai ying`、`MultiNet ready: model=mn5q8_cn language=cn threshold=0.60 duration=3000ms`。命令添加、模型创建或命令激活失败会报告错误。`MultiNet heap: internal=...->... PSRAM=...->...` 用于对比模型初始化前后内存，再结合原有 AFE 和系统 heap 日志观察并发余量。

1. 中英文构建分别检查冷启动、待机、会话结束、语言切换后的文案、LCD 字体及边界；所有新提示对应相同发音。
2. 断网确认本地检测仍命中（联网、权限和云端会话是后续流程）；安静和现场噪声环境分别记录距离、音量、次数、漏唤醒和误唤醒，不把旧词作为注册命令。
3. 中文、英文云端播报期间说新词，核对 `Custom wake word detected` 概率、`Application: Wake word detected` 状态及 abort 日志；听到播报停止后可立即继续说话，检查连续多轮。
4. 摄像头视频、权限时间轴、本地 OGG 播报策略保持原样；连续运行观察内部 RAM、PSRAM 最低余量、音频卡顿、分配失败、看门狗及重启。CPU 与实际资源峰值需设备测量，构建产物大小不能代替。

## 快速回退

```powershell
& ./.venv/Scripts/python.exe scripts/build.py alientek/atk-dnesp32s3 --name atk-dnesp32s3 --language zh-CN --wake-word wn9_nihaobaiying_tts2
# 之后仍用 idf.py flash 完整更新应用及 assets；英文回退改为 --language en-US。
```

此参数关闭自定义检测，重新打包原 WakeNet，待机提示同步恢复原词。回退不会同时启用两套识别器。重新构建 `--wake-word hi_baiying` 即恢复新方案。

## 本次编译与验证记录

工作目录 `C:/job_docs/xiaozhi_ai/xiaozhi-esp32-rma`，分支 `codex/rma_airset_demo`，基于 `cfc84f9` 的工作区修改。使用项目 `.venv` Python 3.12.10、ESP-IDF 6.1.0、ESP-SR 2.4.7；`dependencies.lock` 未修改。没有烧录、开启串口或读取板上实际固件版本。

| 产物 | zh-CN（最终 build） | en-US（已保存） |
| --- | ---: | ---: |
| `xiaozhi.bin` | 3,211,264 B | 3,217,120 B |
| `generated_assets.bin` | 3,688,749 B | 3,688,750 B |
| `merged-binary.bin` | 12,077,357 B | 12,077,358 B |

两个语言版本均编译、合并成功。中文最终产物位于 `build/`；英文产物及完整烧录配套文件保存于 `.tmp/rma_hi_baiying/en-US/`。不要将两种语言的应用与资源交叉组合。

两个资源包都通过 mmap 格式及校验和检查，`srmodels.bin` 均为 2,203,819 B，仅含 `mn5q8_cn`；`index.json` 均为中文识别、3000 ms、0.60、单命令 `hai bai ying`，仅 display 文本不同。中文应用分区为 4,128,768 B，剩余 917,504 B（22%）；资源分区为 8,388,608 B，剩余 4,699,859 B。`idf.py size` 报告中文静态 DIRAM 占用 145,475 B / 341,760 B（42.57%），这不包含模型运行时动态分配，不能据此推算空闲堆或 PSRAM 峰值。

- RMA 主机回归 73 项通过；新增识别初始化/命令激活/检测回调与错误路径、资源打包及回退定向回归 17 项通过。
- 通用 `scripts/tests` 完整运行 150 项，存在 10 项环境错误（5 项 Windows 当前工作目录占用导致临时目录清理失败，5 项临时 Git 仓库初始化失败），24 项因主机编译器或 cJSON/mbedTLS 等开发环境不齐跳过。没有将完整测试报告为全通过。
- 生产 LVGL 320×240 中英文待机页主机渲染完成并检查，未见乱码、截断或溢出；不能代替真实 LCD 验证。
- `git diff --check` 通过。构建日志为 `.tmp/rma_hi_baiying_zh_build.log`、`.tmp/rma_hi_baiying_en_build.log`；资源验证日志为 `.tmp/rma_hi_baiying_zh_assets_check.log`、`.tmp/rma_hi_baiying_en_assets_check.log`；测试日志为 `.tmp/rma_hi_baiying_rma_tests.log`、`.tmp/rma_hi_baiying_targeted_tests.log`、`.tmp/rma_hi_baiying_script_tests.log`。

实际修改文件：

- `scripts/build.py`：新增新词参数、本板默认值、兼容目标检查及双语提示配置。
- `main/audio/wake_words/custom_wake_word.cc`：显式配置优先、初始化和命令激活检查、识别 ID 校验、停检清理及模型/命令/内存日志。
- `main/audio/engines/afe_audio_engine.cc`：新模式缺少 MultiNet 资源时报错，避免误回退旧模型。
- `main/boards/alientek/atk-dnesp32s3/rma_ui.cc`：新词双语待机文案，保留原布局及旧模型回退提示。
- `scripts/tests/test_build.py`、`scripts/tests/test_build_default_assets.py`、`scripts/tests/test_custom_wake_word.py`：默认值、资源配置、旧方案回退及实际识别方法的主机测试。
- `README.md`、`docs/rma_demo/RMA_PERMISSION_FLOW.md`、`docs/rma_demo/RMA_DEMO_NEW_UI_ADAPTATION.md`、本文：更新当前使用说明，保留历史证据。

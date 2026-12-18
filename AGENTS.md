# AGENTS.md

## 适用范围与工作方式

- 本文件适用于整个仓库。所有面向用户的回答使用简体中文；代码、命令、路径和配置键名保留原文。
- 动手前先查看当前分支、`git status --short`、目标板、串口和实际固件版本。保留已有未提交修改，只改与任务直接相关的文件。
- 先确认需求和成功标准；有多种合理解释或关键事实不明时说明假设并询问。采用满足需求的最小改动，不做顺手重构。
- 仓库根目录若存在 `.codegraph/`，理解或定位代码时先使用 CodeGraph；配置、文档和未索引文件可直接读取。不要自行建立或升级索引。

## 项目与架构

本仓库是 ESP-IDF C/C++ 语音助手固件，支持多个芯片、板型、显示和网络实现；一次构建只选择一个板型实现。当前 RMA 演示板为 `main/boards/alientek/atk-dnesp32s3/`，其 `config.json` 的 `target` 为 `esp32s3`，`build.name` 为 `atk-dnesp32s3`。

- `main/application.*`、`main/device_state_machine.*`：主流程和设备状态转换。
- `main/boards/common/`、`main/boards/**/`：通用板接口与各板硬件实现。
- `main/audio/`、`main/protocols/`、`main/display/`：音频、传输与显示。
- `main/mcp_server.*`：通用设备侧 MCP 工具。
- `main/Kconfig.projbuild`、`main/CMakeLists.txt`、`main/boards/**/config.json`：板型与功能选择链。
- `scripts/build.py`：板型构建入口；`tools/rma_demo/` 与 `tests/rma_demo/`：RMA 数据工具及主机测试。

新增实现前先读相邻实现，把板型行为放在对应板目录，不把具体板类或板级 `config.h` 引入核心代码。

## 固定开发环境

本地开发、构建和烧录固定使用 **ESP-IDF v6.1.0**。本机 SDK 路径为 `C:/esp/v6.1/esp-idf`；`tools/cmake/version.cmake` 中的 `IDF_VERSION_MAJOR/MINOR/PATCH` 应分别为 `6/1/0`。`idf.py --version` 可能只显示 `ESP-IDF v6.1`，不能单靠它确认补丁版本。若 SDK 路径或版本不符，先停止构建和烧录并说明差异，不静默换用其他 SDK。

所有本仓库 Python 命令使用项目 `.venv`（Python 3.10+）。现有本地 `.venv` 为 Python 3.12。不要用系统 `python`、`python3` 或 `/usr/bin/python` 运行项目脚本。若 `.venv` 不存在，先提示创建；Windows 首次创建可使用 `py -3 -m venv .venv`，此命令仅用于引导创建虚拟环境。

在仓库根目录使用 **PowerShell**，并在同一终端执行后续命令：

```powershell
# 仅当 SDK 和工具安装在脚本指定的本机路径时使用
. ./tools/rma_demo/enter_build_env.ps1
& ./.venv/Scripts/python.exe --version
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') --version
Get-Content (Join-Path $env:IDF_PATH 'tools/cmake/version.cmake') | Select-Object -First 3
```

`enter_build_env.ps1` 设置 `IDF_PATH=C:/esp/v6.1/esp-idf`、`IDF_TOOLS_PATH=C:/Espressif/tools`、`IDF_PYTHON_ENV_PATH=<仓库>/.venv` 和本地工具 `PATH`。安装位置不同则按实际 SDK 导出环境，仍须验证为 v6.1.0，并用本项目 `.venv` 调用 SDK 的 `tools/idf.py`。不能把 CI 的 `espressif/idf:release-v6.1` 浮动镜像或 `scripts/build.py` 的离线列举默认版本当作本地 v6.1.0 校验。

## 构建、烧录和监视

先从 `main/boards/<板型>/config.json` 或列表确认准确的板目录、`build.name` 与 `target`。RMA 当前命令如下；其他板型替换为对应值：

```powershell
& ./.venv/Scripts/python.exe scripts/build.py --list-boards
& ./.venv/Scripts/python.exe scripts/build.py alientek/atk-dnesp32s3 --name atk-dnesp32s3 --language zh-CN --wake-word wn9_nihaobaiying_tts2
```

`--language zh-CN` 不会自动选“你好百应”；省略 `--wake-word` 时，中文默认选择 `nihaoxiaozhi`。`scripts/build.py --help` 可查看其他参数。统一构建入口负责选择目标、配置、编译并生成 `build/merged-binary.bin`；单独执行 `idf.py build` 不会重新生成该合并镜像。`build/xiaozhi.bin` 是应用固件。构建会改动本地生成的 `sdkconfig` 和 `build/`，切换板型、芯片或 SDK 后必须重新构建并核对产物。

烧录前确认实际串口、目标设备、板型和当前构建产物一致。下面的 `COM11` 只是本机 RMA 示例，必须替换成当前枚举的端口：

```powershell
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM11 flash
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM11 monitor
# 需要连续烧录和监视时：
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM11 flash monitor
```

`flash` 按当前 `build/flash_args` 烧录所需的 bootloader、分区表、应用和资源。除非任务明确要求，不执行 `erase-flash`、格式化 TF 卡或覆盖卡内演示数据。构建成功不等于板上功能、实际语音或 LCD 已通过验证；串口文本也不能证明扬声器实际发音。

## 代码约束

- 一个固件构建只导出一个 `DECLARE_BOARD(...)`。硬件引脚不同就新增独立板型或变体，不改旧板引脚；板型标识关系到 OTA 兼容性。新增板型按 `docs/custom-board.md` 更新 `config.json`、`scripts/build.py` 所依赖的配置、Kconfig、CMake 和板文档。
- 核心层依赖 `Board` 接口；相机、屏幕、背光、LED、电池等能力均可能缺失。状态通过 `Application::SetDeviceState()` 和状态机修改；跨任务回调通过 `Application::Schedule()` 或事件位进入应用流程。
- 主循环和音频任务不能阻塞；避免无界队列及音频路径上的反复大块分配。共享消息语义放在 `Protocol`，改动后检查 WebSocket 与 MQTT/UDP。校验网络输入并遵守 `cJSON` 所有权；修改 NVS 键时考虑迁移。
- 目标专属功能用 Kconfig 和组件规则保护，不假设所有板都有 PSRAM 或 S3/P4 资源。
- 不手工编辑生成或供应商输出：`build/`、`releases/`、`managed_components/`、`components/`、`sdkconfig*`、`main/assets/lang_config.h` 和生成的 mmap 头文件。
- Python 新代码使用完整类型标注、PEP 8、`logging`；需要数据模型校验时使用 Pydantic。只在补充上下文、转换语义或清理资源时捕获异常，不吞异常，重新抛出时保留异常链。修改既有脚本时保持局部风格，不为满足新规范重排无关代码。
- 只格式化本次修改的 C/C++ 文件，使用仓库 `.clang-format`。

## 验证与交付

- 文档改动：检查命令与当前脚本、板配置及 SDK 版本一致，执行 `git diff --check`。
- Python 构建工具改动：使用 `.venv` 执行 `& ./.venv/Scripts/python.exe -m unittest discover -s scripts/tests -v`。
- RMA 数据或界面工具改动：按范围执行 `& ./.venv/Scripts/python.exe -m unittest discover -s tests/rma_demo -v`，必要时运行对应主机渲染工具。
- 板级改动：构建受影响的变体并在硬件上做针对性检查。核心、音频、协议、显示、Kconfig 或 CMake 改动：运行相关主机测试并构建有代表性的芯片和网络路径；协议改动覆盖两种传输，音频改动覆盖采集、播放、唤醒/中断及重连。
- 报告实际执行的检查、未执行的硬件验证及原因。RMA 生成数据与实测数据、源码与板上版本、串口文本与真实发声必须明确区分。

权威细节参见 `README.md`、`docs/custom-board.md`、`main/audio/README.md`、`docs/code_style.md`、`docs/websocket.md`、`docs/mqtt-udp.md`、`docs/mcp-protocol.md` 和 `.github/workflows/build.yml`。这些文件中的通用最低版本或浮动分支说明，不改变本地任务固定使用 v6.1.0 的要求。

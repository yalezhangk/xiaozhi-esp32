# Schneider SE 中压 PIX 柜型 AI 智能语音助手

本仓库基于 [XiaoZhi ESP32](https://github.com/78/xiaozhi-esp32) 开源语音助手固件，当前分支的未提交改动主要用于 Schneider Electric（SE）中压 PIX 柜型的 AI 智能语音助手演示。

设备以 ESP32-S3 为主控，将语音交互、柜内运行数据、MCP 工具和 320×240 LCD 界面连接成一条完整链路：用户通过语音询问柜体状态，云端 AI 负责理解问题并选择设备侧 MCP 工具，设备从 TF 卡数据包或 Flash 备用数据中读取结果，同时在 LCD 和语音回复中呈现。

> 当前代码和文档仍处于开发、联调和验收阶段。PIX 数据包中的历史数据和场景数据用于演示与软件测试，不应直接视为客户现场的真实测量数据。烧录成功或主机测试通过，也不等同于整机、音频、LCD、TF 卡和云端语音链路已经完成现场验收。

## 项目能力概览

- 基于 XiaoZhi 的唤醒词、录音、ASR、LLM、TTS 和 WebSocket/MQTT 通信链路。
- 面向 PIX 中压柜型的设备侧 MCP 工具，包括：
  - 运行总览、电子铭牌和配置
  - 测温、环境温湿度及风险
  - 断路器状态、机械事件和电寿命
  - 局部放电（PD）及保护/电气信息
  - 历史趋势、告警和二维码/数字档案入口
- 从 TF 卡读取版本化 PIX 数据包，校验 `CURRENT`、`manifest.json` 和数据版本；TF 数据不可用时使用固件内置的有限 Flash 备用数据。
- 通过 LCD 显示首页、测温、环境、断路器、寿命、保护、局放、告警和电子档案等页面，并支持中英文界面模型。
- 通过 MCP 查询结果驱动 LCD 页面切换；语音查询和 LCD 展示使用同一份查询结果，避免语音与屏幕数据不一致。
- 保留 XiaoZhi 的通用联网、唤醒词、音频播放、OTA 和设备状态管理能力。

## 当前目标硬件

当前 PIX 柜型实现位于 `main/boards/alientek/atk-dnesp32s3/`，目标板配置为：

- 板型：`alientek/atk-dnesp32s3`
- 芯片：ESP32-S3
- 显示：ST7789，320×240
- 音频编解码器：ES8388
- 存储：通过 SPI 连接 TF 卡，挂载点为 `/sdcard`
- 摄像头：OV5640 DVP（以当前板型 `config.json` 为准）
- 调试串口：以下示例使用 `COM11`，实际端口以 Windows 设备管理器或系统枚举结果为准

PIX 板端源码主要包括：

```text
main/boards/alientek/atk-dnesp32s3/
├── pix_data.*             # PIX 数据查询与 Flash 备用数据
├── pix_storage.*          # TF 卡、CURRENT、manifest 和版本校验
├── pix_mcp.*              # PIX 设备侧 MCP 工具及查询调度
├── pix_ui.*               # LCD 页面绘制
├── pix_ui_model.*         # 页面、语言和查询结果模型
├── pix_language.*         # 中英文显示文本
├── pix_phase0.*           # 板型初始化、TF 挂载、LCD 与 PIX UI 生命周期
├── permission_audio/       # 本地权限展示语音，随固件嵌入
└── pix_generated/         # 由工具生成的 schema/备用数据头文件
```

## 开发环境

- ESP-IDF 最低版本：`v6.0.1`
- 推荐使用 ESP-IDF `release/v6.1` 分支
- 本机 PIX 联调环境固定使用 `C:/esp/v6.1/esp-idf` 的 ESP-IDF `v6.1.0`，构建前以 `tools/cmake/version.cmake` 核对补丁版本。
- 不支持 ESP-IDF 5.x
- Windows、Linux 均可开发；Windows 下请特别确认 USB 串口驱动、Python 虚拟环境和 ESP-IDF 环境变量。

项目中的 Python 工具统一使用项目虚拟环境，不使用系统 Python。若虚拟环境不存在：

```powershell
py -3 -m venv .venv
& .\.venv\Scripts\python.exe -m pip install -r tools\pix_demo\requirements.txt
```

在仓库根目录打开 PowerShell。本项目提供的环境脚本使用本机的 `C:/esp/v6.1/esp-idf` 和 `C:/Espressif/tools`；如果安装位置不同，先按 ESP-IDF 官方方式导出环境，不要运行此脚本。在已导出环境的同一个终端检查版本并执行下文命令：

```powershell
. ./tools/pix_demo/enter_build_env.ps1
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') --version
```

安装位置不同时，省略上述代码块的第一行，使用已经导出的 `IDF_PATH` 执行第二行。

## 编译 PIX 固件

推荐使用仓库的统一构建入口。它会根据板型配置选择芯片目标、写入板型配置、准备 `sdkconfig`，然后调用 ESP-IDF 完成构建和合并固件：

```powershell
& .\.venv\Scripts\python.exe scripts\build.py alientek/atk-dnesp32s3 --name atk-dnesp32s3 --language zh-CN --wake-word wn9_nihaobaiying_tts2
```

PIX 演示使用“你好百应”唤醒词。`--language zh-CN` 只设置固件语言；省略 `--wake-word` 时，构建脚本会为中文默认选择“你好小智”。

常用选项：

```powershell
# 查看所有板型和变体
& .\.venv\Scripts\python.exe scripts\build.py --list-boards

# 编译英文固件
& .\.venv\Scripts\python.exe scripts\build.py alientek/atk-dnesp32s3 --name atk-dnesp32s3 --language en-US --wake-word wn9_nihaobaiying_tts2

# 查看构建脚本帮助
& .\.venv\Scripts\python.exe scripts\build.py --help
```

构建完成后，`build/xiaozhi.bin` 是应用固件，`build/merged-binary.bin` 是统一构建脚本生成的合并镜像。单独运行 `idf.py build` 不会重新生成合并镜像。下文的 `idf.py flash` 使用 `build/flash_args` 烧录应用固件、bootloader、分区表和资源等所需文件。构建脚本会修改本地 `sdkconfig` 和构建目录；切换板型、芯片或 ESP-IDF 版本后，应重新构建，不要把旧构建目录当作当前目标板的产物。

如果只修改了 PIX C++ 代码，仍建议使用上面的完整入口构建，因为 PIX 源文件、板型选择、字体/资源和分区配置由 `main/CMakeLists.txt` 共同决定。

## 烧录固件

1. 将 PIX 直接接到电脑 USB 口，确认实际串口，例如 `COM11`。换口后请重新确认串口号。
   PIX 与 RMA 同接一个 USB 集线器时，现场曾在首次唤醒期间出现两板同时重启、两个 CH340 同时重新枚举。遇到黑屏时，先将 PIX 单独直连，保留原固件复测首次唤醒，检查 15 秒预览、首页、语音和 BOOT 翻页。
2. 确保已经完成一次成功编译。
3. 在上文已导出 ESP-IDF 环境的同一个 PowerShell 终端执行：

```powershell
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM11 flash
```

也可以烧录后直接进入串口监视：

```powershell
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM11 flash monitor
```

如果端口不是 `COM11`，将命令中的端口替换为实际端口。烧录前确认设备、板型和 `build.name` 一致；不要在未确认目标设备的情况下执行擦除 Flash、格式化 TF 卡或覆盖卡内数据。除非明确需要，不要使用 `erase-flash`。

## 查看和保存串口日志

直接查看实时日志：

```powershell
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM11 monitor
```

退出 monitor 通常使用 `Ctrl+]`。如需保留日志，可在 PowerShell 中保存输出：

```powershell
New-Item -ItemType Directory -Force .tmp | Out-Null
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p COM11 monitor 2>&1 | Tee-Object -FilePath .tmp\pix-COM11.log
```

启动和 PIX 联调时重点关注以下日志标签或关键词：

- `PixPhase0`：LCD、TF 卡挂载及 PIX 页面生命周期
- `PixData`：数据包校验、MCP 查询、耗时、内存和栈余量
- `PixUI`：当前页面、语言、语音会话和页面定时器
- `PIX_PERMISSION`、`PIX_CAMERA_PREVIEW`、`PIX_PERMISSION_AUDIO`：权限展示计时、摄像头帧率/退出、两段本地语音
- `MCP`：设备侧工具注册、参数校验和 JSON-RPC 错误
- `Application`：联网、激活、语音会话、TTS 和设备状态
- `TF mounted at /sdcard`：TF 卡挂载成功
- `Package ready`：版本化数据包校验成功并可使用
- `fallback`：TF 数据不可用，当前查询使用 Flash 备用数据
- `request=... tool=... elapsed_ms=...`：PIX 查询工具、耗时和资源统计

## 首次唤醒权限展示

待唤醒时说“你好，百应”会先进入 15 秒本地权限展示。沿用当前 PIX UI 的 24 像素顶栏。第 0 秒播放 `permission_checking.ogg`，第 7 秒切换固定结果并播放 `permission_unregistered.ogg`，第 15 秒停止预览、释放图像缓冲区并进入 PIX 首页，随后启动正常语音会话。预览只在本机采集和显示，不写 TF/Flash，也不上传照片。会话中用唤醒词打断回复仍沿用原有路径，不会再次进入该页面。

**这是预设交互效果，不执行人脸识别、身份认证或真实权限判定；不得用于设备操作授权、安全闭锁或访问控制。** 摄像头不可用时页面显示故障状态，仍按 15 秒进入首页，且不播报“已识别”的第二段语音。

当前 OV5640 配置为 `800×600`、YUV422、标称 `10 FPS`；本地预览等比例取样为 `208×156` RGB565，并以最多每 100 ms 一帧刷新。实际帧率、色彩和是否能稳定采集以实机日志及 LCD 观察为准。两段原始 OGG 为 Opus、48 kHz、单声道，时长约 5.69 秒、4.52 秒，作为板型专属资源嵌入固件，不依赖 Windows 路径或 TF 卡。固件大小及分区余量须在下一次构建后确认。

实机验收：先观察待唤醒页；唤醒后用手在摄像头前移动，确认画面随之变化，记录第 0、7、15 秒的屏幕与扬声器行为；进首页后直接提问并测试 MCP 页面跳转、30 秒返回首页、连续对话、回复时唤醒打断、语音拍照；结束会话后再次唤醒。重复至少 20 轮，比较每轮 `PIX_PERMISSION` 的 Heap/PSRAM 和 `PIX_CAMERA_PREVIEW` 的退出、帧率日志，并检查无任务与内存持续增长。断网和遮挡/断开摄像头各复测一次，记录实际画面及语音，不以串口文本代替扬声器验收。

## PIX TF 数据包

PIX 完整历史和场景数据不直接编译进固件，而是以版本化数据包放在 TF 卡：

```text
/sdcard/pix_demo/
├── CURRENT
└── versions/
    └── <dataset_version>/
        ├── manifest.json
        ├── config.json
        └── ...
```

数据生成、校验、复制、切换和回滚说明见：

- [PIX 数据契约](docs/pix_demo/DATA_CONTRACT.md)
- [TF 数据包交付与回滚](docs/pix_demo/TF_PACKAGE_GUIDE.md)

典型的本地主机数据生成和测试命令如下：

```powershell
# 生成到新的临时目录，避免覆盖已有包
& .\.venv\Scripts\python.exe tools\pix_demo\generate_data.py --output .tmp\pix-reproduction

# 运行 PIX 主机测试
& .\.venv\Scripts\python.exe -m unittest discover -s tests\pix_demo -v
```

实际 TF 卡操作必须先备份卡内内容，并确认目标盘符；工具不会替代人工确认，也不应把未经验证的盘符直接作为写入目标。生成的 `pix_generated` 头文件属于工具输出，不要手工编辑。

## 板上基本操作

当前板型使用 BOOT 按键进行基础控制：

- 单击：启动阶段进入配网；正常运行时切换语音状态
- 双击：向后浏览 PIX 页面
- 三击：向前浏览 PIX 页面
- 长按：返回首页
- 四击/五击：进入当前 PIX 演示场景控制逻辑

按键行为由 `main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc` 注册，实际演示前应结合当前固件和硬件版本复测。

## 测试与验证

主机侧 PIX 测试：

```powershell
& .\.venv\Scripts\python.exe -m unittest discover -s tests\pix_demo -v
```

涉及数据包时，还应按照 [DATA_CONTRACT.md](docs/pix_demo/DATA_CONTRACT.md) 执行数据完整性、manifest、C++ 向量和固件备用数据检查。

代码格式检查使用仓库的 `.clang-format`，只格式化本次修改的 C/C++ 文件：

```powershell
clang-format --dry-run -Werror <touched-files>
```

主机测试或固件构建通过，只能证明对应的软件范围；以下内容仍需连接真实设备验证：TF 卡实际读卡、LCD 页面、扬声器语言、云端模型工具选择、断网恢复、按键行为和长时间运行稳定性。

## 相关文档

- [PIX 产品需求](docs/pix_demo/PIX_DEMO_PRD.md)
- [PIX 技术架构](docs/pix_demo/PIX_DEMO_ARCHITECTURE.md)
- [PIX 新 UI 设计](docs/pix_demo/PIX_DEMO_NEW_UI.md)
- [PIX UI 与当前板型适配](docs/pix_demo/PIX_DEMO_NEW_UI_ADAPTATION.md)
- [PIX 验收用例](docs/pix_demo/PIX_DEMO_ACCEPTANCE.md)
- [自定义板型指南](docs/custom-board.md)
- [MCP 协议](docs/mcp-protocol.md)
- [WebSocket 协议](docs/websocket.md)
- [MQTT + UDP 协议](docs/mqtt-udp.md)

## 目录结构

```text
main/                         # XiaoZhi 核心、音频、协议和设备状态机
main/boards/                  # 板型实现；PIX 当前位于 alientek/atk-dnesp32s3
scripts/build.py              # 统一板型构建入口
tools/pix_demo/               # PIX 数据生成、校验和打包工具
tests/pix_demo/               # PIX 主机测试和渲染测试
docs/pix_demo/                # PIX 需求、架构、数据和验收文档
```

## 许可证

本项目沿用 XiaoZhi ESP32 的 MIT License。PIX 柜型相关代码、数据和文档仍处于内部开发与演示阶段，发布或用于现场项目时请同时核对硬件、数据来源、云端配置和验收结论。

# RMA 本地权限展示

## 来源与范围

复用来源是 `C:/job_docs/xiaozhi_ai/xiaozhi-esp32` 的 **当前工作区文件**，包含未提交的 `pix_phase0.*`、`pix_ui.*`、`application.cc`、`display.h`、`esp_video.*`、板级配置和未跟踪的 `permission_audio/` 接入方式。检查时 PIX 分支为 `codex/pix_esp_demo`，RMA 为 `codex/rma_airset_demo`，两者暂存区均无差异；RMA 原有 `.gitignore` 修改保留。PIX 只读，未提交或推送代码。

仅移植权限流程与必要公共接口，没有整份覆盖 RMA UI，也没有移植 PIX 业务 Runtime 或 MCP 修改。RMA 品牌、电子铭牌、三个测温点、气压页面与历史、TF 契约、业务问答和导航保持原有实现。未移植 PIX 拍照 JPEG 缓冲区调整及无关诊断日志。

**真实能力：摄像头实时取帧并在本机 LCD 显示。固定结果“该用户未注册”是交互演示，不执行人脸识别、注册库检索、身份认证或真实权限判断。** 预览不存入 TF/Flash，不上传照片；不能用于柜体操作授权或闭锁。

用户已确认 RMA 摄像头为 **OV5640**。板级配置同步 PIX 的 24 MHz XCLK、DVP YUV422 800×600/10 FPS；没有禁用初始化。`EspVideo(video_config, false)` 中的 `false` 只关闭旧拍照路径自动覆盖 LCD，权限页通过 `CapturePreviewFrame()` 单独显示，**不禁用摄像头**。默认参数仍为 `true`，兼容其他板型。

## 行为与退出

- 空闲态识别“Hi, 百应”（英文提示 `Hi, Baiying`）：进入本地权限页，不立即开启云端会话。会话中唤醒打断沿用原有语音路径。当前识别配置见 [唤醒词说明](RMA_HI_BAIYING_WAKE_WORD.md)；下文历史日志及旧构建结论保留当时配置。
- 第 0 秒起：播放第一段，预览任务按 100 ms 周期取真实帧；沿用 PIX 的 224×168 RGB565、方向、缩放和颜色转换。
- 第一段全部入队、资源入队任务退出且播放完全排空后：立即显示固定结果，摄像头可用时开始第二段，正常约在第 6.54 秒。不再等待第 7 秒。
- 第二段全部入队、资源入队任务退出且播放完全排空后：立即停止预览，不额外预留展示时间。两段包时长合计 11.10 秒，实际时点还包含任务调度与音频启动开销；播放延迟时仍完整播完，不按固定总时限截断或跳过第二段。
- 等预览任务、资源入队任务及音频输出退出，再解除 LVGL 图像引用、释放帧缓冲，进入 RMA `Page::Overview`，恢复正常会话。清理期间继续保留权限页，避免旧音频混入新会话；100 ms 周期检查和任务退出可能带来少量额外耗时，没有人为等待。
- 摄像头初始化/取帧失败时显示不可用提示，第一段播完即退出，不开始声称“已识别”的第二段；若第二段已开始，则等播放完成再退出。连续 25 次取帧失败触发降级。音频任务分配或创建失败时跳过失败段，避免卡在权限页。
- 定时器回调通过 `Application::Schedule()` 进入主流程，并校验 generation；预览和音频任务退出回调含 generation 与存活标记。析构停止定时器并等待所拥有的任务退出。
- 页面期间保护 `SetStatus`、状态栏、主题字体、`Draw`、`Render`、通知和导航；应用层阻断云端音频、消息、延迟监听与已经排队的 TTS/UI 回调。`permission_home_pending_` 保持首页，首次恢复 listening 不显示待机页。正常新提问后恢复原有业务展示。

## 语音资源映射

原件位于 `output/tts/`，未修改、未重新生成、未转换。固件采用该目录两份 OGG 的逐字节副本，放在 `main/boards/alientek/atk-dnesp32s3/permission_audio/`，由本板专属的 `COMMON_SOUNDS` 嵌入。MP3 保留为原始资料，不参与固件播放。

| 原始文件 | 阶段 | 链接资源符号 | Ogg 时长 | PlaySound 包时长 |
| --- | --- | --- | --- | --- |
| `output/tts/permission_checking.ogg` | 第 0 秒权限识别中 | `_binary_permission_checking_ogg_start/end` | 6.5105 s | 109 × 60 ms = 6.54 s |
| `output/tts/permission_unregistered.ogg` | 第一段播完后未注册结果 | `_binary_permission_unregistered_ogg_start/end` | 4.5185 s | 76 × 60 ms = 4.56 s |

原始文案由用户在本次实施中提供（仓库原先没有生成文案清单）：

1. 你好，我是中压 RM AirSet 语音运维助手，正在进行权限识别。
2. 已识别，该用户未注册，即将跳转首页！

`ffprobe` 核验：OGG 容器、Opus、单声道，Opus 时间基准/报告采样率 48 kHz；`OpusHead` 原始输入采样率为 16 kHz。固件解复用器使用受支持的 16 kHz 解码配置，并按输出设备需要重采样。两份 MP3 为 24 kHz 单声道，时长分别 6.504 s 和 4.512 s。

Ogg 时长经过 pre-skip/end-trim，而现有 `PlaySound` 逐包提交完整 Opus 包，因此两段完整播放的包总时长分别为 6.54 秒和 4.56 秒。流程直接根据资源入队任务退出及实际播放排空切换阶段，不再设置第 7 秒结果、第 15 秒退出或第二段最晚启动时点。音频资源本身未修改。

播放完成以 `AudioService::IsPlaybackIdle()` 为准，覆盖解码队列、播放队列、`decode_in_flight_` 和 `output_in_flight_`。`first_audio_queued_`/`second_audio_queued_` 只表示所有资源包已提交，不代表已经发声完毕。

资源 SHA-256（副本与原件一致）：

- `permission_checking.ogg`：`1a4849f70b4dc0a6a87685c5ba0432ad8ce1d13115377eb463ed58c9ec2be93e`
- `permission_unregistered.ogg`：`36a74cbe894f390d9f815f055f1e76543c09e6a2bfffc4a67ff8879eeadd3e38`

## 构建与手动烧录

在 RMA 根目录、同一 PowerShell 终端执行。已核验 SDK `tools/cmake/version.cmake` 为 6/1/0，项目 `.venv` 为 Python 3.12.10。环境脚本使用 RMA 自己的 `.venv`、`.tmp`；CMake 工程与构建目录均指向 RMA。

```powershell
Set-Location C:\job_docs\xiaozhi_ai\xiaozhi-esp32-rma
. ./tools/rma_demo/enter_build_env.ps1
Get-Content (Join-Path $env:IDF_PATH 'tools/cmake/version.cmake') | Select-Object -First 3
& ./.venv/Scripts/python.exe --version
& ./.venv/Scripts/python.exe scripts/build.py alientek/atk-dnesp32s3 --name atk-dnesp32s3 --language zh-CN --wake-word hi_baiying
```

产物：`build/xiaozhi.bin`（应用）、`build/merged-binary.bin`（合并镜像）。`idf.py flash` 按当前构建的 `flash_args` 写入各分区，无须手动选择旧镜像。

枚举见 COM12、COM15 两个 CH340，尚未确认与 RMA 的对应关系或取得板上固件版本；不要沿用历史端口。未自动烧录、复位设备、擦除 Flash、格式化或覆盖 TF 卡。

```powershell
# 将占位符替换为设备管理器中确认属于 RMA 的端口后执行
$rmaPort = '<RMA_COM_PORT>'
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p $rmaPort flash
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p $rmaPort monitor
# 或连续执行：
& ./.venv/Scripts/python.exe (Join-Path $env:IDF_PATH 'tools/idf.py') -p $rmaPort flash monitor
```

## 软件验证与硬件验收

```powershell
& ./.venv/Scripts/python.exe -m unittest discover -s tests/rma_demo -v
& ./tools/rma_demo/build_ui_render.ps1
git diff --check
```

新增 `test_permission_flow.py` 直接提取并编译生产代码的权限方法与状态字段，以假时钟、音频和任务完成事件验证重复触发、6.54 秒衔接、11.10 秒播完退出、末尾输出等待、清理同步、首页保持、延迟播放仍完整播报、无摄像头、音频任务启动失败及失效 generation。完成判定使用生产 `IsPlaybackDrainedLocked()`，覆盖两个队列与两个 in-flight 标记。音频测试用实际 C++ `OggDemuxer` 分块读取两份真实 RMA OGG，核验完整解复用、60 ms 包和包总时长，并核验嵌入副本与原件一致。

LCD 主机渲染新增 `permission`、`permission-result`、`permission-unavailable`、`permission-home` 入口，检查图像替换和隐藏后的释放，以及退出后的像素与原 RMA 首页完全一致。`.tmp/rma_ui_previews/` 中的权限预览是 **主机合成色块测试图**，不能当作真实摄像头取帧证据。

本次实际结果：

首次移植时的验证记录：

- `unittest discover -s tests/rma_demo -v`：62 项通过；Python 测试排版调整后，新增两项再次通过。
- 主机渲染器编译成功；`render_ui.ps1` 的 50 张原有页面渲染通过，4 个权限页入口与图像生命周期检查通过；退出后首页像素一致。
- ESP-IDF 6.1.0 的 `atk-dnesp32s3` / `esp32s3` 构建及 `merge-bin` 成功，保留 `wn9_nihaobaiying_tts2`。`build/config/sdkconfig.json` 核验 OV5640 启用、OV2640 关闭、RMA 工程/构建路径正确。
- `build/xiaozhi.bin` 为 3,194,592 字节；`build/merged-binary.bin` 为 10,164,313 字节。逐字节确认两份原始 OGG 均包含在当前应用镜像中。
- `git diff --check` 通过。构建日志 `.tmp/rma_permission_build.log`，测试日志 `.tmp/rma_permission_tests.log`，页面回归日志 `.tmp/rma_permission_ui_regression.log`。
- SDK 配置阶段仍有供应商 Kconfig 提示及未设置 `ESP_ROM_ELF_DIR` 的 GDB 符号生成警告；未阻止编译或合并镜像，未修改供应商文件。
- 只构建当前 RMA 变体；未做其他芯片/板型构建及 WebSocket、MQTT 的网络实机回归。尚未取得 RMA 板上固件版本，也没有完成板上、LCD 或扬声器验收。

2026-12-24 播报时序调整验证：

- 回归测试先复现旧逻辑在第一段播完后仍等待第 7 秒；改动后权限专项两项及完整 RMA 62 项测试通过，日志 `.tmp/rma_permission_timing_tests.log`。
- ESP-IDF v6.1.0 的 `atk-dnesp32s3` / `esp32s3` 构建及合并镜像成功，保留 `wn9_nihaobaiying_tts2` 和 OV5640 配置。应用镜像 3,194,432 字节，合并镜像 10,164,313 字节，日志 `.tmp/rma_permission_timing_build.log`。
- `git diff --check` 通过。SDK 仍提示 `ESP_ROM_ELF_DIR` 未定义，不影响本次应用及合并镜像生成；未修改 SDK 或供应商文件。
- 本次未烧录，未确认板上固件版本，未进行实际摄像头画面、扬声器完整发声及首页切换计时验收。

尚待用户手动烧录后逐项验收，主机渲染/串口日志不能替代 LCD 和扬声器：

1. 启动看到 RMA 待机页，“Hi, 百应”进入权限识别页。
2. 摄像头前移动手掌，确认真实画面实时变化，方向、颜色和裁切正确，无旧页面抢占。
3. 听到两段实际声音，第一段为 RM AirSet 文案；第二段与未注册结果页同步，完整且顺序正确。
4. 两段完整播完后立即退出预览并进入 RMA 首页，包时长合计约 11.10 秒，允许实际任务调度、音频启动和资源清理开销；没有固定展示等待，首页不立即被 idle/listening/待机或旧异步结果覆盖。
5. 直接提问三个测温点、气压及历史、告警与铭牌，验证 MCP、TF、页面与真实语音问答；验证会话中唤醒打断。
6. 流程中重复唤醒/按键不重入、不重叠播报；结束会话后再次唤醒可重新演示。连续至少 20 轮确认无残留音频、任务或内存持续增长。
7. 断电后断开摄像头再启动，确认不可用提示、跳过第二段、仍进入首页并恢复问答；不要带电拔插摄像头。
8. 断网/重连时重复检查本地流程可退出、首页保持、正常会话可恢复；记录真实结果。

日志标签：`RMA_PERMISSION`、`RMA_CAMERA_PREVIEW`、`RMA_PERMISSION_AUDIO`。它们只能辅助确认阶段和资源退出，不能证明画面或发声。

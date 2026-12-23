# RMA 本地权限展示

## 来源与范围

复用来源是 `C:/job_docs/xiaozhi_ai/xiaozhi-esp32` 的 **当前工作区文件**，包含未提交的 `pix_phase0.*`、`pix_ui.*`、`application.cc`、`display.h`、`esp_video.*`、板级配置和未跟踪的 `permission_audio/` 接入方式。检查时 PIX 分支为 `codex/pix_esp_demo`，RMA 为 `codex/rma_airset_demo`，两者暂存区均无差异；RMA 原有 `.gitignore` 修改保留。PIX 只读，未提交或推送代码。

仅移植权限流程与必要公共接口，没有整份覆盖 RMA UI，也没有移植 PIX 业务 Runtime 或 MCP 修改。RMA 品牌、电子铭牌、三个测温点、气压页面与历史、TF 契约、业务问答和导航保持原有实现。未移植 PIX 拍照 JPEG 缓冲区调整及无关诊断日志。

**真实能力：摄像头实时取帧并在本机 LCD 显示。固定结果“该用户未注册”是交互演示，不执行人脸识别、注册库检索、身份认证或真实权限判断。** 预览不存入 TF/Flash，不上传照片；不能用于柜体操作授权或闭锁。

用户已确认 RMA 摄像头为 **OV5640**。板级配置同步 PIX 的 24 MHz XCLK、DVP YUV422 800×600/10 FPS；没有禁用初始化。`EspVideo(video_config, false)` 中的 `false` 只关闭旧拍照路径自动覆盖 LCD，权限页通过 `CapturePreviewFrame()` 单独显示，**不禁用摄像头**。默认参数仍为 `true`，兼容其他板型。

## 行为与退出

- 空闲态识别“你好，百应”：进入本地权限页，不立即开启云端会话。会话中唤醒打断沿用原有语音路径。
- 第 0 秒起：播放第一段，预览任务按 100 ms 周期取真实帧；沿用 PIX 的 224×168 RGB565、方向、缩放和颜色转换。
- 第 7 秒：显示固定结果。摄像头可用、第一段全部入队且播放完全排空后，播放第二段。
- 第 15 秒：停止预览、终止未完成的播放。保留 PIX 的固定总时限与迟到音频跳过策略：若第二段已不可能在时限前播完，则不开始第二段。正常两段音频均可完整播放。
- 等预览任务、资源入队任务及音频输出退出，再解除 LVGL 图像引用、释放帧缓冲，进入 RMA `Page::Overview`，恢复正常会话。清理期间继续保留权限页，避免旧音频混入新会话；实际首页时点可能略晚于 15 秒。
- 摄像头初始化/取帧失败时显示不可用提示，仍进入首页，不播放声称“已识别”的第二段。连续 25 次取帧失败触发降级。
- 定时器回调通过 `Application::Schedule()` 进入主流程，并校验 generation；预览和音频任务退出回调含 generation 与存活标记。析构停止定时器并等待所拥有的任务退出。
- 页面期间保护 `SetStatus`、状态栏、主题字体、`Draw`、`Render`、通知和导航；应用层阻断云端音频、消息、延迟监听与已经排队的 TTS/UI 回调。`permission_home_pending_` 保持首页，首次恢复 listening 不显示待机页。正常新提问后恢复原有业务展示。

## 语音资源映射

原件位于 `output/tts/`，未修改、未重新生成、未转换。固件采用该目录两份 OGG 的逐字节副本，放在 `main/boards/alientek/atk-dnesp32s3/permission_audio/`，由本板专属的 `COMMON_SOUNDS` 嵌入。MP3 保留为原始资料，不参与固件播放。

| 原始文件 | 阶段 | 链接资源符号 | Ogg 时长 | PlaySound 包时长 |
| --- | --- | --- | --- | --- |
| `output/tts/permission_checking.ogg` | 第 0 秒权限识别中 | `_binary_permission_checking_ogg_start/end` | 6.5105 s | 109 × 60 ms = 6.54 s |
| `output/tts/permission_unregistered.ogg` | 第 7 秒未注册结果 | `_binary_permission_unregistered_ogg_start/end` | 4.5185 s | 76 × 60 ms = 4.56 s |

原始文案由用户在本次实施中提供（仓库原先没有生成文案清单）：

1. 你好，我是中压 RM AirSet 语音运维助手，正在进行权限识别。
2. 已识别，该用户未注册，即将跳转首页！

`ffprobe` 核验：OGG 容器、Opus、单声道，Opus 时间基准/报告采样率 48 kHz；`OpusHead` 原始输入采样率为 16 kHz。固件解复用器使用受支持的 16 kHz 解码配置，并按输出设备需要重采样。两份 MP3 为 24 kHz 单声道，时长分别 6.504 s 和 4.512 s。

Ogg 时长经过 pre-skip/end-trim，而现有 `PlaySound` 逐包提交完整 Opus 包，故阶段判断使用实测包总时长，第二段 `kSecondClipDurationUs=4560000`，没有照抄 PIX 的 4518500。第一段 6.54 < 7 秒；第二段 7 + 4.56 = 11.56 < 15 秒，正常时序没有完整播报与总时限冲突。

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
& ./.venv/Scripts/python.exe scripts/build.py alientek/atk-dnesp32s3 --name atk-dnesp32s3 --language zh-CN --wake-word wn9_nihaobaiying_tts2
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

新增 `test_permission_flow.py` 直接提取并编译生产代码的权限方法与状态字段，以假时钟、音频和任务完成事件验证重复触发、阶段切换、清理同步、首页保持、迟到第二段跳过、无摄像头及失效 generation。完成判定使用生产 `IsPlaybackDrainedLocked()`，覆盖两个队列与两个 in-flight 标记。音频测试用实际 C++ `OggDemuxer` 分块读取两份真实 RMA OGG，核验完整解复用、60 ms 包和包总时长，并核验嵌入副本与原件一致。

LCD 主机渲染新增 `permission`、`permission-result`、`permission-unavailable`、`permission-home` 入口，检查图像替换和隐藏后的释放，以及退出后的像素与原 RMA 首页完全一致。`.tmp/rma_ui_previews/` 中的权限预览是 **主机合成色块测试图**，不能当作真实摄像头取帧证据。

本次实际结果：

- `unittest discover -s tests/rma_demo -v`：62 项通过；Python 测试排版调整后，新增两项再次通过。
- 主机渲染器编译成功；`render_ui.ps1` 的 50 张原有页面渲染通过，4 个权限页入口与图像生命周期检查通过；退出后首页像素一致。
- ESP-IDF 6.1.0 的 `atk-dnesp32s3` / `esp32s3` 构建及 `merge-bin` 成功，保留 `wn9_nihaobaiying_tts2`。`build/config/sdkconfig.json` 核验 OV5640 启用、OV2640 关闭、RMA 工程/构建路径正确。
- `build/xiaozhi.bin` 为 3,194,592 字节；`build/merged-binary.bin` 为 10,164,313 字节。逐字节确认两份原始 OGG 均包含在当前应用镜像中。
- `git diff --check` 通过。构建日志 `.tmp/rma_permission_build.log`，测试日志 `.tmp/rma_permission_tests.log`，页面回归日志 `.tmp/rma_permission_ui_regression.log`。
- SDK 配置阶段仍有供应商 Kconfig 提示及未设置 `ESP_ROM_ELF_DIR` 的 GDB 符号生成警告；未阻止编译或合并镜像，未修改供应商文件。
- 只构建当前 RMA 变体；未做其他芯片/板型构建及 WebSocket、MQTT 的网络实机回归。尚未取得 RMA 板上固件版本，也没有完成板上、LCD 或扬声器验收。

尚待用户手动烧录后逐项验收，主机渲染/串口日志不能替代 LCD 和扬声器：

1. 启动看到 RMA 待机页，“你好，百应”进入权限识别页。
2. 摄像头前移动手掌，确认真实画面实时变化，方向、颜色和裁切正确，无旧页面抢占。
3. 听到两段实际声音，第一段为 RM AirSet 文案；第二段与未注册结果页同步，完整且顺序正确。
4. 约第 15 秒进入 RMA 首页，预览退出，首页不立即被 idle/listening/待机或旧异步结果覆盖。
5. 直接提问三个测温点、气压及历史、告警与铭牌，验证 MCP、TF、页面与真实语音问答；验证会话中唤醒打断。
6. 流程中重复唤醒/按键不重入、不重叠播报；结束会话后再次唤醒可重新演示。连续至少 20 轮确认无残留音频、任务或内存持续增长。
7. 断电后断开摄像头再启动，确认不可用提示、跳过第二段、仍进入首页并恢复问答；不要带电拔插摄像头。
8. 断网/重连时重复检查本地流程可退出、首页保持、正常会话可恢复；记录真实结果。

日志标签：`RMA_PERMISSION`、`RMA_CAMERA_PREVIEW`、`RMA_PERMISSION_AUDIO`。它们只能辅助确认阶段和资源退出，不能证明画面或发声。

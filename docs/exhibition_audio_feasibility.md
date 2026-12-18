# 正点原子 DNESP32S3 V1.4 销售大会音频增强可行性审计

> 历史档案：本文记录原 PIX 分支的审计事实；分支名称、提交和当时状态保持原样，不代表当前 RMA 固件。

> **后续复核（2026-12-15）：**用户补充了 `ATK_DNESP32S3_V1.4.pdf`。第 3 页显示原生 USB Type-C 的 D−/D+ 经 R32/R31（22 Ω）接 IO19/IO20，CC1/CC2 经 R28/R29（4.7 kΩ）接地，VBUS 接 `VUSB`；右侧 USB 串口的 VBUS 也接 `VUSB`，数据接 CH340C。F1（1000 mA）位于 `VUSB` 与板上 `VCC5` 之间，不是原生口专用的 Host 供电开关。CC 下拉是 USB-C 受电设备接法，不能凭固件把它变为规范的 USB-C 供电 Host。电脑端 DJI 接收器识别为 UAC1；COM11 板上 UAC Host 固件成功启动，但接收器插入原生口后无枚举事件、绿灯仍闪烁。该 PDF 文件名写 V1.4，三页图框内部却均写 `Version: V1.0`、`Date: 2024/2/28`，实板版本和布线仍需核对。以下正文保留最初只读审计时的证据状态。

审计日期：2026-12-15。范围：只读硬件、源码和公开资料审计；未改固件、未烧录、未在实机上做电气测量。本文的“已确认”仅指列出的证据确实支持该事实；“待验证”不得作为采购或接线依据。

## 1. 决策摘要

**先试 PHONE → 有线 AUX 有源音响；输入优先做 USB UAC 1.0 近讲无线麦克风的最小实验，实际交付方案须等 V1.4 USB 供电电路和接收器枚举通过后确定。** 若 USB Host 供电或兼容性失败，转向带模拟输出的无线接收器，但先确认 ES8388 空余输入在 V1.4 板上可接入；若不能无焊接接入，则测试外置 I2S ADC。大会现场不建议以蓝牙音响作为首选：额外的无线链路、缓冲和播放延迟会增加打断及回声控制难度。这是技术排序，不是已经完成的兼容性验证。

现有板级代码把 `input_reference` 留在默认 `false`，AFE 仅有麦克风 `M`，没有有效的播放参考 `R`；`NS`、`AGC` 明确关闭。当前有“播报时再次唤醒”的状态路径，但不能据此承诺外置音箱下稳定全双工打断。见 [板级实例](../main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc#L257)、[AFE 配置](../main/audio/engines/afe_audio_engine.cc#L115)、[播报打断](../main/application.cc#L934)。

## 2. 证据等级、版本和照片

|事项|结论|等级与证据|
|---|---|---|
|仓库|`codex/pix_esp_demo`，审计时 HEAD `4f998c6`；已有未提交 PIX 改动，本报告未触碰|已确认：`git branch --show-current`、`git rev-parse --short HEAD`、`git status --short`|
|SDK|本机构建路径为 `C:/esp/v6.1/esp-idf`；实际命令行 `idf.py --version` 未运行，精确补丁版本待核对|已确认路径：`build/project_description.json`；待验证运行版本|
|板型|`CONFIG_BOARD_TYPE_ATK_DNESP32S3=y`，目标 `esp32s3`，单变体 `atk-dnesp32s3`|已确认：[sdkconfig](../sdkconfig#L1013)、[板型配置](../main/boards/alientek/atk-dnesp32s3/config.json)、[板级代码](../main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc#L257)|
|依赖|`esp-sr 2.4.7`、`esp_codec_dev 1.6.2`；当前未列 `usb_host_uac` 或 `usb_stream` 依赖|已确认：[依赖声明](../main/idf_component.yml#L42)、[锁文件](../dependencies.lock#L226)|
|照片|实物可见 ATK-MWS3S、屏、MIC、扬声器、PHONE、TF、电源开关；标注图布局相近|观察：用户照片。**照片没有显示 PCB 背面和 V1.4 版本丝印，不能确认逐网电路**|

[正点原子官方板卡页](https://www.openedv.com/docs/boards/esp32/ATK-DNESP32S3.html)指向资料盘；[官方公开仓库](https://github.com/openedv/ATK-DNESP32S3-Board)列出 ES8388、MIC、扬声器、耳机座、USB 串口、USB SLAVE、TF、16 MB Flash 与 8 MB PSRAM，但[公开原理图目录](https://github.com/openedv/ATK-DNESP32S3-Board/tree/master/1_docs/1_sch)当前只有 **V1.2** PDF。未获得可核对的 **V1.4** 原理图/PCB/BOM，不能给 V1.4 元件编号、页码或断言 V1.2 电路未变。官方资料盘可能含 V1.4，但本次未能读取。标注图的“USB SLAVE”与官方资源名称一致，不能推出该口具备 Host VBUS 供电。

## 3. 板级硬件与引脚占用

当前固件的引脚分配来自 [config.h](../main/boards/alientek/atk-dnesp32s3/config.h)，仅代表固件使用，不能证明其他排针在 V1.4 上电气空闲。

|资源|当前固件连接|影响|
|---|---|---|
|ES8388|I2S0：MCLK 3、WS 9、BCLK 46、DIN 14、DOUT 10；I2C0：SDA 41、SCL 42|I2S0 已双工占用，控制总线还挂 XL9555；不得直接抢占|
|LCD/TF|SPI2：SCLK 12、MOSI 11、MISO 13；LCD CS 21、DC 40；TF CS 2|LCD 与 TF 共享 SPI2；[初始化代码](../main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc#L99)与 [挂载](../main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc#L110)|
|相机|4–7、15–18、38–39、45、47–48；XL9555 控制复位/掉电|即使演示不拍照，当前板构造仍初始化相机：[代码](../main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc#L190)|
|USB 原生|ESP32-S3 D−/D+ 通常为 19/20|芯片能力已确认；V1.4 的具体端口连线待原理图/连续性测试：[乐鑫设计指南](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html)|
|PSRAM|当前 `CONFIG_SPIRAM=y`、Octal、80 MHz；CPU 240 MHz|运行时余量需测；GPIO35–37 在 OPI PSRAM 下不能当作可用扩展脚：[官方板卡说明](https://github.com/openedv/ATK-DNESP32S3-Board#231-hardware)、[sdkconfig](../sdkconfig#L2129)|

外置 I2S 麦克风/ADC 理论上可用另一 I2S 控制器与经核实的排针，但需逐项核对 V1.4 接线、3.3 V 电平、MCLK/BCLK/WS、DMA 与 LCD/TF/相机冲突。不能仅凭芯片有 I2S 外设就判定本板可无焊接扩展。

## 4. ES8388 输入/输出电路审计

[正点原子仓库的 ES8388 数据手册](https://github.com/openedv/ATK-DNESP32S3-Board/blob/master/1_docs/2_datasheet/ES8388_datasheet.pdf)列有 `LIN1/RIN1/LIN2/RIN2` 模拟输入及两组模拟输出；这说明**芯片**有多路输入，不说明 **V1.4 板**预留外部 LINE_IN。当前 [ES8388 驱动](../main/audio/codecs/es8388_audio_codec.cc#L41)以 IN/OUT 共用 codec 创建，默认单声道、输入增益 24；板级构造未传 `input_reference`，故值为 `false`。[输入开启](../main/audio/codecs/es8388_audio_codec.cc#L144)只设置采样参数和增益，**没有外部输入选择 API 或板载 MIC/LINE_IN 切换逻辑**。因此“软件切换即可使用空余 LINE_IN”尚无依据。

待 V1.4 原理图逐网确认：MIC 偏置及其到 LIN/RIN 哪一路；另一路是否已被接地/保留；是否有连接器、焊盘或测试点；输入耦合电容、ESD、允许电平和阻抗。外部无线接收器的 line/headphone 输出不可直接接到有 MIC 偏置的节点，须先核对共地、直流隔离、幅度和单/双声道映射。**PHONE 是输出口，不能用作 MIC 输入。**

输出方面，[官方资源表](https://github.com/openedv/ATK-DNESP32S3-Board#232-onboard-resources)只称耳机座可接耳机；PHONE→普通高阻 AUX 有源音响在电气上合理，仍需实测极性、TRS 引脚、空载/接入音量、削顶和噪声。当前 [输出驱动](../main/audio/codecs/es8388_audio_codec.cc#L173)打开 16-bit/24 kHz 单声道输出，并将 HP 与 SPK 四个模拟音量寄存器 `46–49` 设为 0 dB，再由 `esp_codec_dev_set_out_vol` 调音量。`pa_pin` 被板级传为 `GPIO_NUM_NC`，代码无独立板载扬声器使能 GPIO。插 PHONE 后是否机械断开扬声器、是否有独立功放和软件可控静音，均需 V1.4 原理图和实机验证。若有地环路嗡声，才评估音频隔离器；先不要假定必需。

## 5. 两个 USB 接口

|项目|USB 转串口|USB SLAVE|
|---|---|---|
|公开用途|官方列为调试、下载|官方列为 USB SLAVE/JTAG、调试/下载：[资源表](https://github.com/openedv/ATK-DNESP32S3-Board#232-onboard-resources)|
|数据路径|推断经 USB-UART 桥到 UART0，**桥型号和 V1.4 线路待核对**|推断连 ESP32-S3 原生 D−/D+，**是否直连及 PHY 选择待核对**|
|Host|不能由 USB-UART 桥当作 Host|芯片有 Full-Speed USB OTG Host 能力：[乐鑫 USB Host 文档](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32s3/api-reference/peripherals/usb_host.html)；接口上的 VBUS、保护、供电方向尚未确认|
|调试影响|作为后续串口日志/烧录备用路径，需实机确认|切到 Host 后不能同时把同一原生 PHY 作为 USB-Serial-JTAG；当前 console 首选 UART0、次选 USB-Serial-JTAG：[sdkconfig](../sdkconfig#L2207)|

USB Host 协议栈支持 Full/Low Speed 和等时传输，不等于 USB SLAVE 口能输出合规 5 V。V1.4 需核对 USB 插座的 D+/D−、VBUS、保险丝/限流/电源开关、供电路径及两 USB 同插时反灌风险。不得直接用简单 Y 线把外部 5 V 回灌到板上。OTG 转接器仅解决连接器角色/引脚，不会自动提供安全的 VBUS；自供电 Hub 是否可用取决于 Host Hub 支持及它是否向上游反灌。当前 `CONFIG_USB_HOST_HUBS_SUPPORTED` 为关闭，不能把 Hub 作为无修改的现成方案：[sdkconfig](../sdkconfig#L4958)、[Host 文档](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32s3/api-reference/peripherals/usb_host.html)。若最终必须改 PCB 才能获得安全 VBUS，优先评估别的音频输入方案。

## 6. 当前音频软件链路

`Board::GetAudioCodec()` → ES8388 的 I2S0 双工通道和 I2C 控制 → `AudioService::Initialize/Start()` → `audio_input` 任务每 10 ms 从 `AudioCodec::InputData()` 读 24 kHz/16-bit/单声道 PCM → `esp_ae_rate_cvt` 转 16 kHz → `AfeAudioEngine::Feed` → AFE 的唤醒/VAD/语音处理 → 60 ms PCM 帧进编码队列 → Opus 16 kHz 编码 → `Protocol::SendAudio` → 服务器识别/AI/MCP。返回 TTS Opus：`Protocol::OnIncomingAudio` → 解码队列 → Opus 解码/必要时重采样到 24 kHz → 播放队列 → `AudioCodec::OutputData()` → ES8388/I2S0 → 板载扬声器或 PHONE。关键位置：[板级选择](../main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc#L257)、[DMA](../main/audio/codecs/es8388_audio_codec.cc#L85)、[服务初始化](../main/audio/audio_service.cc#L48)、[输入](../main/audio/audio_service.cc#L195)、[Opus](../main/audio/audio_service.cc#L381)、[输出](../main/audio/audio_service.cc#L326)、[协议绑定](../main/application.cc#L579)。WebSocket/MQTT 共享 `Protocol` 语义，本阶段无需改协议；未来若改 PCM 接入点，应分别回归两种传输。

I2S 槽为 16-bit stereo 配置，应用对外取单声道；DMA 为 6 个 descriptor × 240 frame：[codec 配置](../main/audio/codecs/es8388_audio_codec.cc#L85)、[宏](../main/audio/audio_codec.h#L15)。启用音频处理时输入任务固定 core 0、优先级 8、栈 6144；输出优先级 4、栈 4096；Opus 优先级 2、栈 24576；AFE 处理优先级 3 且栈在 PSRAM：[任务配置](../main/audio/audio_service.cc#L125)、[AFE 任务](../main/audio/engines/afe_audio_engine.cc#L212)。编码队列上限 2 帧，满时丢最旧；解码/发送队列也有界：[队列定义](../main/audio/audio_service.h#L42)、[丢帧逻辑](../main/audio/audio_service.cc#L569)。

唤醒模型由模型分区加载，可能走 WakeNet 或定制 MultiNet；当前本机 `CONFIG_USE_AFE_WAKE_WORD=y`、`CONFIG_USE_AUDIO_PROCESSOR=y`、未启用 server AEC：[模型选择](../main/audio/engines/afe_audio_engine.cc#L73)、[sdkconfig](../sdkconfig#L1149)。AFE `ns_init=false`、`agc_init=false`、VAD 开启；`aec_init` 依赖 `codec_->input_reference()`，本板为 false：[AFE 配置](../main/audio/engines/afe_audio_engine.cc#L115)。`CONFIG_USE_DEVICE_AEC` 也未选中；即使以后选中，代码明确要求有效播放参考：[提示](../main/audio/engines/afe_audio_engine.cc#L310)。现有播报中检测唤醒的状态分支见 [application.cc](../main/application.cc#L934)，只说明有控制路径，不证明吵闹展台下的误唤醒率或抗自身播报能力。

## 7. UAC 软件可行性与资源预算

乐鑫 [USB Host Library](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32s3/api-reference/peripherals/usb_host.html)提供枚举和等时传输，但要另接类驱动；当前项目已有 `espressif/usb` 组件作为其他板型依赖，**当前板未实现 UAC 输入**。[乐鑫 `usb_host_uac` 1.5.1](https://components.espressif.com/components/espressif/usb_host_uac?language=en)明确支持 UAC **1.0**，不是所有“USB 无线麦克风”；[usb_stream 示例](https://components.espressif.com/components/espressif/usb_stream/examples/usb_stream_mic_spk)可作替代评估。候选接收器需先在电脑读取 USB 描述符：UAC 版本、全速枚举、等时 IN 端点、16-bit PCM、单声道 16/24/48 kHz、每帧包长与电流。UAC2、专有 USB HID/厂商协议或只提供手机数字音频的接收器不能默认兼容。

理想接入点是板级音频输入适配到现有 `AudioCodec::Read` 契约，保留 ES8388 输出；源切换必须停止旧采集、清空/重置采样转换和 AFE 缓冲、处理断连，再启动新源。若 USB 只出 48 kHz，需转为当前 AFE 的 16 kHz；24 kHz 输入也由现有重采样器转换。Host 驱动回调不能直接阻塞 10 ms 输入任务，应使用有界 PCM 缓冲并记录溢出。ES8388 I2S 输出可与 USB Host 并行是架构上可行，Wi-Fi/LCD/TF/相机共负载的实际稳定性仍未测。

资源预算先按量级估算：单声道 16 kHz × 16-bit 为 32 kB/s，48 kHz 为 96 kB/s；100 ms PCM 缓冲分别约 3.2/9.6 kB，另有 USB 等时 DMA、描述符、任务栈和驱动开销。DMA 需内部可 DMA 内存，不能把 8 MB PSRAM 当作等价资源。实验中记录 `heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA)`、最大连续块、PSRAM、各任务栈余量、CPU 占用、丢帧与 USB 断连恢复；未测前不能给“余量充足”结论。当前 `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=102400` 仅为配置，并非空闲内存实测：[sdkconfig](../sdkconfig#L2174)。

## 8. 方案对比与模式

|输入方案|接线/新增硬件|开发、资源与延迟|降噪、AEC、打断|结论/回退|
|---|---|---|---|---|
|A USB UAC1 无线近讲|接收器、可能需合规 Host VBUS；无焊接取决于 V1.4|中高；Host/UAC、等时 DMA、重采样、重连；设备缓冲未知|近讲优于板载远场；无线延迟使 AEC 更难；保留唤醒需实测|**首选实验**；失败回板载 MIC|
|B ES8388 外部模拟输入|接收器模拟输出；是否有无焊接接点未知|中；需输入选择/电平适配；板上 codec 资源最省|近讲较好；同一时钟域有利于同步，但仍无已证实播放参考|V1.4 电路可接入后才可选|
|C 外置 I2S ADC|ADC、接收器、排针线；可能需焊接|高；第二 I2S/GPIO/DMA/时钟与驱动|近讲较好；跨采样时钟须处理漂移|A/B 失败时评估|
|D 有线近讲/延长 MIC|近讲有线麦克风；与板载 MIC 节点匹配及焊接未知|低到中；有线延迟低|拾音改善直接；无线自由度不足；回声仍需测|最快现场应急实验|
|E 独立无线音频桥|桥接模块或 MCU、供电/接口|最高；增加协议与故障点|取决于模块；延迟/时钟更复杂|仅前四者失败后考虑|

|输出方案|硬件/软件/焊接|延迟、回声与现场稳定|成本与回退|
|---|---|---|---|
|PHONE → AUX 有源音响|常规音频线与有源箱；理论上无需固件改动或焊接，但需 PHONE 引脚和音量实测|最短、最可控；箱体摆位仍可能串入 MIC|一条线与有源箱，现场可退回板载扬声器；**首选**|
|PHONE → 蓝牙发射器 → MOMAX BS6|发射器及配对；是否支持 AUX 输入和持续运行须核对|编码/缓冲/无线增加可变延迟，AEC 与打断风险高；现场干扰与重连待测|已有 BS6 可作备选，不预先指定发射器|
|其他有线输出|如隔离器/DI 或专用音频模块，仅在噪声或电平问题实测后增加|可处理地环路或长线，新增器件也增加故障点|后备；先用短线验证|

“讲解模式”应只采外置近讲 MIC、播外置箱；“自由交互模式”采板载 MIC、仍可播外置箱。技术上可在板级输入适配层和隐藏维护配置切换，不改九页业务 UI/MCP；切换须明确停止/重建采集与 AFE，不建议在语音帧中途热切。外置接收器断连时切回板载 MIC，并有维护提示与日志；自动切回可能让台下语音突然进入，正式展场应可选择“暂停采集待人工恢复”。该设计尚未实现。

## 9. 推荐采购技术条件（非定型）

1. **无线近讲候选类别**：头戴/耳挂定向话筒 + 专用接收器，优先能在电脑上枚举为 UAC1 全速、16-bit PCM 单声道 16/24/48 kHz 的接收器；要求公开描述符、电流、抗断连资料和实测样机。任何具体型号均未验证，不作采购确定。
2. **模拟候选类别**：具备明确平衡/非平衡 line 输出及可调电平的无线领夹/头戴接收器；仅在 V1.4 ES8388 输入接点已证实后考虑。若是仅 3.5 mm 耳机电平，须衰减并验证噪声/削顶。
3. **有源音响候选类别**：AUX line 输入、独立电源、可调音量、现场所需声压、可固定线缆；不预设品牌/价格。MOMAX 1-Vibe Go BS6 的 AUX 输入和蓝牙延迟未取得可靠资料，不能据现有照片或名称断言。
4. 所有候选以单套借测或可退货样机开始；成本记录按“接收器/麦克风、线材/供电、音箱、备件、开发时间”分项，当前无可靠报价，不编造金额。

## 10. 必做最小实验与放行门槛

1. **硬件资料门槛**：取得实物正反面清晰版本丝印及 V1.4 原理图/PCB/BOM；标出 ES8388、MIC、PHONE、功放、两 USB 的 D+/D−/VBUS、保险丝/电源开关及页码和元件号。若资料与实板不一致，优先按实板连续性/电压测量修正。当前没有这些页码与元件号。
2. **零固件输出实验**：现有固件播放 TTS，PHONE 接高阻 AUX 有源箱，分别插/拔观察板载扬声器是否静音；测短线正常音量、失真、底噪、插拔瞬态与双 USB 供电状态。保存视频/串口日志。
3. **USB 电气实验**：断电测接口与 GPIO19/20 连通性；受控上电测 SLAVE VBUS 电压、空载及负载方向，检查两口同插反灌。未经确认的口不得插无线接收器或外供 5 V。记录 USB-UART 调试是否仍工作。
4. **UAC 独立 PoC**：隔离的测试构建（不改业务分支固件）先枚举有线标准 UAC1 MIC，再同类无线接收器；记录描述符、采样率、端点、设备电流、断连重连及 30 分钟连续 PCM 丢包。需确认最初固件/分区备份和回退烧录路径；本阶段不烧录。
5. **音频集成 PoC**：保持 ES8388 播放，外置 MIC 单独输入；验证“你好，百应”、多轮、播报中唤醒、失联恢复，同时 Wi-Fi、九页 UI、TF 查询运行。测最小内部 DMA 内存和任务栈，不以单次编译通过放行。

## 11. 预计变更范围与分阶段实施

仅在 PoC 放行并另行授权正式开发后：板级 [atk_dnesp32s3.cc](../main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc) 选择输入源；[audio_codec.h](../main/audio/audio_codec.h) 或新板级适配器承载有界 PCM 输入；[audio_service.cc](../main/audio/audio_service.cc) 做源切换/重采样状态清理；[afe_audio_engine.cc](../main/audio/engines/afe_audio_engine.cc) 评估有效参考、NS/AGC；[idf_component.yml](../main/idf_component.yml)、[CMakeLists.txt](../main/CMakeLists.txt) 加 UAC 依赖；必要时 [Kconfig.projbuild](../main/Kconfig.projbuild) 增隐藏维护选项。若只用 PHONE→AUX，可能**无需代码变更**。板型身份、LCD、TF、MCP 和业务数据不应为音频方案改变。

阶段 0：获取 V1.4 资料和电气确认；阶段 1：PHONE→AUX 与 UAC 独立 PoC；阶段 2：接入输入源、单源/多轮测试；阶段 3：打断/AEC/失联与回退；阶段 4：BOX 与大会模拟联调。每阶段先留可回退固件与配置，未过门槛不推进采购定型。

## 12. BOX 接口与展场测试

外壳预留 LCD 可视窗、板载 MIC 拾音孔（自由交互备用）、板载扬声器出音孔（备用）、PHONE 与锁紧/防拉脱空间、USB 供电口、独立串口调试口、外置接收器连接空间、散热开孔及天线净空。USB Host 供电拓扑未确认前，接收器口只保留结构空间，不规定供电线束。音频线与电源线分开走线，箱体固定方式须允许现场快速切换备用输入/输出。

模拟展场至少覆盖：安静/多人交谈/邻展台扩音三档背景，讲解员在柜旁不同距离和朝向，围观者插话；连续 30 分钟以上多轮问答、Wi-Fi 抖动/断线、TF 查询和页面切换并发；接收器断电/重连、音箱断电、两 USB 插拔、重启后的模式恢复。记录唤醒成功/误唤醒、识别错误、首字延迟、TTS 音量/清晰度、播报中打断、丢帧、内部 DMA 空闲/最大块、任务栈水位和温升。预先与使用方确定可接受阈值；当前无现场噪声测量，不能给达标承诺。

## 13. 风险、待核实信息与需要的实机协助

|风险/未知|影响|下一步|
|---|---|---|
|V1.4 与公开 V1.2 原理图差异|LINE_IN、PHONE 静音、VBUS 结论都可能变化|提供 V1.4 原理图、PCB/BOM 或清晰正反面照片；标识板号|
|USB SLAVE 缺安全 Host VBUS/反灌|接收器不工作或损坏|电路图+万用表测量，必要时独立受保护 5 V 方案评审|
|无线接收器非 UAC1/仅高速/UAC2|官方驱动不兼容|电脑读取 USB 描述符与样机 PoC|
|外置音响声学回授、无有效 AEC|自我唤醒/打断失败|优先近讲、音箱摆位和音量限制；参考通道方案需另证|
|PSRAM 看似充足而内部 DMA 紧张|USB 等时掉包、UI/TF 卡顿|并发压力下测内部 DMA 最大块、CPU 与丢帧|
|PHONE 插拔/地环路|杂音或板载扬声器未静音|现有固件实测，必要时隔离与物理静音方案|

请协助提供：① V1.4 原理图/PCB/BOM 或官方资料盘对应文件；② 板正反面清晰近照，尤其版本丝印、PHONE、两 USB 与音频芯片区域；③ 允许用现有固件做 PHONE→AUX 插拔实验的结果；④ 后续候选无线接收器在电脑上的 USB 描述符、供电需求或模拟输出规格；⑤ BOX 预期尺寸、音箱摆位和大会网络/噪声条件。本报告的首选路径在这些证据补齐前只作为 PoC 优先级，不是采购清单。

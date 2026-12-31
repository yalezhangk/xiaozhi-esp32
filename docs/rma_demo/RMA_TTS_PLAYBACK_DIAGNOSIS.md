# RMA AirSeT 语音偶发中断排查记录

用户报告过两种现象：整段无声，或播报中途断声后串口仍有新文案、UI 仍显示“回答中”。以下时间按电脑本地串口接收时间记录。

**截至第五轮**：前三轮 29 次均经现场确认完整。第四、第五轮各确认一次中途断声，两次都在下一次云端收包时发现下行 UDP 序号缺口。第四轮另有一次疑似末句截断。整段无声尚未复现。详见[第四、第五轮 UDP 分析](#第四第五轮-udp-分析)。

## 第一轮 · 2026-12-31 14:13:33 至 14:18:33

- COM15（CH340），115200，ATK-DNESP32S3 / ESP32-S3。只读监听，没有重启、改固件或烧录。
- 本地分支 `codex/rma_airset_demo`，提交 `e6bb595`，本地构建标记 `2.5.3`，ESP-IDF 6.1.0。未采到启动版本，不能确认板上固件与源码一致。串口中的 `rma-demo-20261230-v17-monitoring-categories` 是演示数据版本。
- 用户事后确认 6 次均完整播报，作为正常对照。表内结束时间为退出 speaking 的时间，不能据此推算扬声器最后一帧。

| 进入 speaking | 问题摘要 | 退出 speaking | 现场听感 |
| --- | --- | --- | --- |
| 14:14:28.102 | 你都能干什么 | 14:14:49.294 | 完整 |
| 14:14:55.163 | 断路器运行情况 | 14:15:28.993 | 完整 |
| 14:15:36.420 | 追问告警原因 | 14:16:13.231 | 完整 |
| 14:16:21.821 | 局放详情和 7 天趋势 | 14:16:53.525 | 完整 |
| 14:17:06.229 | 6 个月趋势 | 14:17:33.299 | 完整 |
| 14:17:51.228 | 排查局放预警 | 采集结束时仍在回答 | 完整，由用户补充确认 |

第六次到 14:18:09.398 才出现第一句正文，中间有多个工具调用。约 18 秒是等待正文的时间，不能计作中途断声。

四次 `Encode queue is full, dropping oldest frame` 分别在 14:15:29.534、14:16:13.649、14:16:56.708、14:17:39.918 出现，累计计数为 12、14、15、16。均在退出云端回答、自动打开铭牌期间。[上行编码队列](../../main/audio/audio_service.cc#L585) 丢弃麦克风旧帧，告警限频，不能据此认定下行丢帧。未见回答中误唤醒、Abort speaking、UDP 序号异常、解码或音频写入报错。

## 代码疑点和证据边界

1. [MQTT 文案](../../main/protocols/mqtt_protocol.cc#L116) 与 [UDP 音频](../../main/protocols/mqtt_protocol.cc#L302) 分开到达。[sentence_start](../../main/application.cc#L681) 打印文案，[UI](../../main/boards/alientek/atk-dnesp32s3/rma_ui.cc#L321) 显示设备状态，两者都不代表音频已播放。UDP 跳号要等后续包到达才可能被记录。
2. [下行回调](../../main/application.cc#L584) 仅在 speaking、未被唤醒打断且权限流程未运行时接收。调用方未检查入队结果。[队列上限](../../main/audio/audio_service.h#L40) 按 60 ms 计算为 20 包（约 1.2 秒），另有 2 个播放任务槽。[入队函数](../../main/audio/audio_service.cc#L609) 默认不等待，队满返回 false，无丢包日志。存在静默丢包可能，尚无队满证据，单次丢包不足以解释持续无声。
3. [进入 speaking](../../main/application.cc#L1126) 会重置解码器并清队列，需结合状态时间判断是否影响开头。[自动监听](../../main/application.cc#L1111) 会等待播放排空。[业务超时](../../main/boards/alientek/atk-dnesp32s3/rma_phase0.cc#L449) 在 speaking 或播放未空时继续等待。
4. [播放任务](../../main/audio/audio_service.cc#L351) 调用 [ES8388 写入](../../main/audio/codecs/es8388_audio_codec.cc#L224)。现有日志无法逐帧核实接收、入队、解码、写入和实际出声。

## 第二轮 · 2026-12-31 14:25:06 开始

COM15 于 14:25:15.362 采到 `Ota: Current version: 2.5.3`，确认本轮板上版本号与本地构建标记相同，不能据此确认二进制相同。现场更正确认以下三次均播报完整，未复现断声。

| 问题摘要 | 进入 speaking | 首句正文 | 退出 speaking | 随后铭牌本地音排空 |
| --- | --- | --- | --- | --- |
| 柜子目前运行怎么样 | 14:25:50.412 | 14:25:56.532 | 14:26:37.474 | 14:26:42.210 |
| 你刚才说的告警是什么 | 14:26:46.576 | 14:26:47.355 | 14:27:00.860 | 未触发 |
| 那个告警是怎么回事 | 14:27:05.982 | 14:27:17.035 | 14:27:50.627 | 14:27:55.535 |

第一、三次结束后分别在 14:26:38.020 和 14:27:51.343 出现上行编码队列满告警。两次都在打开铭牌之后、本地提示进入 speaking 之前。未见对应的下行异常。排空只代表软件队列和在途任务已结束。

补充代码核对：[decode_count](../../main/audio/audio_service.cc#L456) 在判断解码成功及代次匹配的分支外增加，[playback_count](../../main/audio/audio_service.cc#L355) 在 OutputData 返回后增加，均不能直接用作成功帧数。[IsPermissionFlowActive](../../main/boards/alientek/atk-dnesp32s3/rma_phase0.h#L30) 还包括本地铭牌音播放期，上表两次铭牌音均未与后续云端回答重叠。

监听至 14:32:06，共 12 次云端回答均采到 speaking → listening。第 4 至 11 次（机械特性、剩余电寿命、监测方案、异常数据、告警页面、手机查看、气压、局放）用户确认均完整。第 12 次温度查询在 14:32:00.127 退出 speaking，用户随后补充确认也播报完整。前两轮合计 18 次均经现场确认完整。

<details>
<summary>第二轮关键串口原文（逐句时间、状态与上行告警）</summary>

以下为筛选片段，保留语音识别原文。工具调用行不代表有对应播音，回答中的演示数据和设备配置描述不作为现场安装或测量依据。

```text
2026-12-31 14:25:50,406 I (44988) Application: >> 这个柜子目前运行怎么样？
2026-12-31 14:25:50,412 I (44988) StateMachine: State: listening -> speaking
2026-12-31 14:25:54,219 I (48798) Application: << % self.rma.get_overview...
2026-12-31 14:25:55,449 I (50028) Application: << % self.rma.get_result...
2026-12-31 14:25:56,532 I (51108) Application: << 柜子整体运行健康，健康指数九十七。
2026-12-31 14:25:59,378 I (53958) Application: << 断路器合闸、已储能，手车在工作位置，联锁正常。
2026-12-31 14:26:03,275 I (57858) Application: << 当前没有活动告警，
2026-12-31 14:26:04,595 I (59178) Application: << 但有一个局部放电预警：
2026-12-31 14:26:06,220 I (60788) Application: << C相二十四小时平均局放三百三十一点三皮库，超过预警阈值二百皮库，建议持续关注该相局放趋势并安排进一步检测。
2026-12-31 14:26:14,682 I (69248) Application: << 其他方面：三相电流正常，A相六百一十五安、B相六百二十七点五安、C相六百二十一点二安，电压约十二千伏，频率五十赫兹。
2026-12-31 14:26:24,882 I (79458) Application: << 最高温度在B相电缆头，三十六点五摄氏度，温升十二点六开尔文，都在正常范围。
2026-12-31 14:26:30,939 I (85518) Application: << 环境温度二十三点二摄氏度，湿度百分之五十四点七，无凝露风险。
2026-12-31 14:26:35,675 I (90258) Application: << 气压正常一点四零二巴。
2026-12-31 14:26:37,474 I (92058) StateMachine: State: speaking -> listening
2026-12-31 14:26:37,623 I (92198) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:26:38,020 W (92598) AudioService: Encode queue is full, dropping oldest frame (dropped 1 so far)
2026-12-31 14:26:38,228 I (92808) StateMachine: State: listening -> speaking
2026-12-31 14:26:42,210 I (96788) RmaUI: Nameplate local guide drained
2026-12-31 14:26:42,215 I (96788) StateMachine: State: speaking -> listening
2026-12-31 14:26:46,570 I (101148) Application: >> 你刚才说的告警是什么？
2026-12-31 14:26:46,576 I (101158) StateMachine: State: listening -> speaking
2026-12-31 14:26:47,355 I (101938) Application: << 刚才说的是C相局部放电黄色预警，不是红色告警。
2026-12-31 14:26:51,143 I (105718) Application: << C相二十四小时平均局放三百三十一点三皮库，
2026-12-31 14:26:54,262 I (108838) Application: << 超过了预警阈值二百皮库，所以系统提示需要关注。
2026-12-31 14:26:57,741 I (112318) Application: << 目前柜子整体还是健康的，没有活动告警。
2026-12-31 14:27:00,860 I (115438) StateMachine: State: speaking -> listening
2026-12-31 14:27:05,976 I (120558) Application: >> 那个告警是怎么回事？
2026-12-31 14:27:05,982 I (120558) StateMachine: State: listening -> speaking
2026-12-31 14:27:07,154 I (121738) Application: << % self.rma.get_alarms...
2026-12-31 14:27:08,705 I (123288) Application: << % self.rma.get_result...
2026-12-31 14:27:10,012 I (124588) Application: << % search_knowledge...
2026-12-31 14:27:17,035 I (131608) Application: << 这个预警是C相平均局放超过阈值引起的，
2026-12-31 14:27:19,852 I (134428) Application: << 当前值三百三十三点四皮库，预警阈值二百皮库。
2026-12-31 14:27:23,213 I (137788) Application: << 可能的原因有：绝缘材料老化或受损、
2026-12-31 14:27:26,032 I (140608) Application: << 柜内湿度升高或凝露、
2026-12-31 14:27:27,539 I (142108) Application: << 负载或温度变化导致绝缘材料受热软化、手车操作或检修后引入的绝缘缺陷、电缆外部损坏等。
2026-12-31 14:27:34,481 I (149058) Application: << 建议先查看局放趋势，看是持续上升还是偶发异常，再对比一下局放值和负载电流、温度、湿度的变化有没有关联。
2026-12-31 14:27:42,566 I (157138) Application: << 如果局放值持续上升，要提高监测频次并安排带电检测复核，确认异常后由授权人员按现场规程安排停电检查。
2026-12-31 14:27:50,627 I (165208) StateMachine: State: speaking -> listening
2026-12-31 14:27:50,918 I (165498) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:27:51,343 W (165888) AudioService: Encode queue is full, dropping oldest frame (dropped 2 so far)
2026-12-31 14:27:51,552 I (166128) StateMachine: State: listening -> speaking
2026-12-31 14:27:55,535 I (170108) RmaUI: Nameplate local guide drained
2026-12-31 14:27:55,539 I (170108) StateMachine: State: speaking -> listening
2026-12-31 14:28:47,147 I (221728) Application: >> 机械特性运行怎么样？
2026-12-31 14:28:47,153 I (221728) StateMachine: State: listening -> speaking
2026-12-31 14:28:49,187 I (223768) Application: << % self.rma.get_breaker...
2026-12-31 14:28:50,288 I (224868) Application: << % self.rma.get_result...
2026-12-31 14:28:51,001 I (225578) Application: << 机械特性正常。
2026-12-31 14:28:52,323 I (226898) Application: << 分闸时间三十四毫秒，合闸时间四十一毫秒，
2026-12-31 14:28:55,383 I (229958) Application: << 分闸速度每毫秒一点三度，合闸速度每毫秒一点二度。
2026-12-31 14:28:58,814 I (233388) Application: << 开距四十二度，总行程四十四度，过冲一点八度，反弹零点五度。
2026-12-31 14:29:03,603 I (238178) Application: << 这些参数都在正常范围内。
2026-12-31 14:29:05,829 I (240408) StateMachine: State: speaking -> listening
2026-12-31 14:29:11,877 I (246458) Application: >> 剩余电寿命呢。
2026-12-31 14:29:11,892 I (246458) StateMachine: State: listening -> speaking
2026-12-31 14:29:12,777 I (247368) Application: << % self.rma.get_breaker...
2026-12-31 14:29:13,744 I (248318) Application: << % self.rma.get_result...
2026-12-31 14:29:15,043 I (249628) Application: << % self.rma.get_asset...
2026-12-31 14:29:16,021 I (250598) Application: << % self.rma.get_result...
2026-12-31 14:29:17,613 I (252188) Application: << 已操作六百一十二次，机械寿命额定一万次，还剩九千三百八十八次。
2026-12-31 14:29:22,420 I (256998) Application: << 电寿命方面，短路开断额定三十次，目前数据里没有显示已用次数。
2026-12-31 14:29:26,987 I (261568) StateMachine: State: speaking -> listening
2026-12-31 14:29:32,855 I (267428) Application: >> 这个柜子都配了哪些方案？
2026-12-31 14:29:32,868 I (267438) StateMachine: State: listening -> speaking
2026-12-31 14:29:34,180 I (268758) Application: << 这个柜子配置了六个监测方案：测温监测、
2026-12-31 14:29:37,170 I (271738) Application: << 环境监测、气压监测、断路器机械线圈及储能、局部放电、保护及电气。
2026-12-31 14:29:42,990 I (277568) Application: << 这些方案都在线运行中。
2026-12-31 14:29:44,970 I (279548) StateMachine: State: speaking -> listening
2026-12-31 14:29:50,339 I (284918) Application: >> 有异常的数据吗？
2026-12-31 14:29:50,353 I (284918) StateMachine: State: listening -> speaking
2026-12-31 14:29:51,363 I (285938) Application: << 目前有一个异常数据：C相局部放电预警，
2026-12-31 14:29:54,208 I (288788) Application: << 二十四小时平均局放三百三十一点三皮库，超过预警阈值二百皮库。
2026-12-31 14:29:58,891 I (293468) Application: << 其他测温、环境、气压、机械特性、电气参数都在正常范围内。
2026-12-31 14:30:03,585 I (298168) StateMachine: State: speaking -> listening
2026-12-31 14:30:08,174 I (302748) Application: >> 打开高警页面，我看一下。
2026-12-31 14:30:08,187 I (302758) StateMachine: State: listening -> speaking
2026-12-31 14:30:09,275 I (303858) Application: << % self.rma.show_page...
2026-12-31 14:30:10,396 I (304978) Application: << % self.rma.get_result...
2026-12-31 14:30:11,675 I (306258) Application: << % self.rma.get_alarms...
2026-12-31 14:30:13,249 I (307828) Application: << % self.rma.get_result...
2026-12-31 14:30:14,507 I (309078) Application: << 告警页面已打开，显示C相局部放电黄色预警，
2026-12-31 14:30:18,066 I (312638) Application: << 当前值三百三十七点六皮库，超过预警阈值二百皮库。
2026-12-31 14:30:21,735 I (316308) StateMachine: State: speaking -> listening
2026-12-31 14:30:29,951 I (324528) Application: >> 我的手机查看数据吗？
2026-12-31 14:30:29,966 I (324538) StateMachine: State: listening -> speaking
2026-12-31 14:30:31,528 I (326108) Application: << % self.rma.get_asset...
2026-12-31 14:30:33,316 I (327898) Application: << % self.rma.get_result...
2026-12-31 14:30:34,661 I (329238) Application: << 可以的，屏幕上已经显示电子铭牌和二维码了，
2026-12-31 14:30:38,243 I (332818) Application: << 用手机扫一下页面上的二维码就可以在手机端查看数据。
2026-12-31 14:30:41,721 I (336298) StateMachine: State: speaking -> listening
2026-12-31 14:30:50,703 I (345278) Application: >> 我看一下企压数据。
2026-12-31 14:30:50,718 I (345288) StateMachine: State: listening -> speaking
2026-12-31 14:30:51,857 I (346438) Application: << % self.rma.show_page...
2026-12-31 14:30:52,974 I (347548) Application: << % self.rma.get_result...
2026-12-31 14:30:53,856 I (348438) Application: << % self.rma.get_gas_pressure_status...
2026-12-31 14:30:55,830 I (350408) Application: << % self.rma.get_result...
2026-12-31 14:30:56,638 I (351218) Application: << 气压监测页面已打开。
2026-12-31 14:30:58,280 I (352858) Application: << 气体温度二十七点二二摄氏度，
2026-12-31 14:31:00,334 I (354908) Application: << 气压一点四二四巴，P20补偿压力一点三九巴，
2026-12-31 14:31:03,508 I (358078) Application: << 气体密度一点六五千克每立方米，气压正常。
2026-12-31 14:31:06,624 I (361198) StateMachine: State: speaking -> listening
2026-12-31 14:31:09,623 I (364208) Application: >> 局放呢。
2026-12-31 14:31:09,638 I (364208) StateMachine: State: listening -> speaking
2026-12-31 14:31:11,427 I (366008) Application: << % self.rma.get_pd...
2026-12-31 14:31:13,364 I (367948) Application: << % self.rma.get_result...
2026-12-31 14:31:14,147 I (368728) Application: << 局放页面已打开。
2026-12-31 14:31:15,460 I (370038) Application: << A相幅值六十五皮库，二十四小时平均六十五点三皮库，正常。
2026-12-31 14:31:20,350 I (374918) Application: << B相幅值七十七点六皮库，二十四小时平均七十九点六皮库，正常。
2026-12-31 14:31:25,119 I (379698) Application: << C相幅值三百零九点二皮库，
2026-12-31 14:31:27,103 I (381678) Application: << 二十四小时平均三百三十九皮库，超过预警阈值二百皮库，黄色预警。
2026-12-31 14:31:32,073 I (386648) StateMachine: State: speaking -> listening
2026-12-31 14:31:40,532 I (395108) Application: >> 温度数据怎么样？
2026-12-31 14:31:40,545 I (395118) StateMachine: State: listening -> speaking
2026-12-31 14:31:42,131 I (396708) Application: << % self.rma.get_thermal...
2026-12-31 14:31:43,705 I (398278) Application: << % self.rma.get_result...
2026-12-31 14:31:44,389 I (398968) Application: << 测温页面已打开。
2026-12-31 14:31:45,851 I (400428) Application: << A相电缆头三十六点二摄氏度，温升十二点三开尔文。
2026-12-31 14:31:49,392 I (403968) Application: << B相电缆头三十六点四摄氏度，温升十二点五开尔文，是最高温点。
2026-12-31 14:31:53,951 I (408528) Application: << C相电缆头三十五点九摄氏度，温升十二开尔文。
2026-12-31 14:31:57,432 I (412008) Application: << 三相温度都正常，没有超过阈值。
2026-12-31 14:32:00,127 I (414708) StateMachine: State: speaking -> listening
```

</details>

## 第三轮 · 2026-12-31 14:34:58 至 14:41:58

COM15 只读监听。14:35:37 的上一段会话结束语不计入问答。14:35:50 唤醒后共 11 次问答，每次均采到 speaking → listening。4 次本地铭牌提示单独统计。

用户事后确认第三轮 11 次均完整播报，前三轮共 29 次均未出现语音中断。

14:39:32 机械特性查询，末句文案在 14:39:44.402 出现，14:39:47.997 返回监听。用户确认听到末尾“反弹零点五度”。14:39:55 追问后助手给出的“播报完了”不能作为播放完成依据。

14:36:46.688、14:37:39.338、14:39:22.538、14:41:46.542 四次上行编码告警均在业务页超时后、铭牌本地提示进入 speaking 前。未见回答中误唤醒、主动打断、UDP 序号异常、解码或音频写入报错。

<details>
<summary>第三轮关键串口原文（含上一段会话结束语，保留识别原文与演示文案）</summary>

```text
2026-12-31 14:35:36,485 I (631068) StateMachine: State: listening -> speaking
2026-12-31 14:35:37,210 I (631788) Application: << 好的，那先这样，有需要再叫我。
2026-12-31 14:35:39,788 I (634368) StateMachine: State: speaking -> listening
2026-12-31 14:35:39,813 I (634378) StateMachine: State: listening -> idle
2026-12-31 14:35:50,740 I (645308) Application: Wake word detected: 你好百应 (state: 3)
2026-12-31 14:36:02,520 I (657088) StateMachine: State: idle -> connecting
2026-12-31 14:36:02,940 I (657508) StateMachine: State: connecting -> listening
2026-12-31 14:36:12,043 I (666628) Application: >> 这个柜子目前运行的怎么样？
2026-12-31 14:36:12,097 I (666678) StateMachine: State: listening -> speaking
2026-12-31 14:36:14,030 I (668608) Application: << % self.rma.get_overview...
2026-12-31 14:36:16,260 I (670838) Application: << % self.rma.get_result...
2026-12-31 14:36:17,369 I (671938) Application: << 柜子整体运行健康，健康指数九十七。
2026-12-31 14:36:20,212 I (674788) Application: << 断路器合闸、储能正常，手车在工作位置。
2026-12-31 14:36:23,456 I (678028) Application: << 没有活动告警，
2026-12-31 14:36:24,644 I (679218) Application: << 但有一个局部放电预警：C相二十四小时平均局放三百四十六皮库，
2026-12-31 14:36:29,259 I (683828) Application: << 超过预警阈值二百皮库，建议持续关注该相局放趋势并安排进一步检测。
2026-12-31 14:36:34,186 I (688748) Application: << 最高温度在B相电缆头，三十五点九摄氏度，温升十二开尔文，环境温度二十三点五摄氏度，湿度百分之五十四，无凝露风险。
2026-12-31 14:36:43,181 I (697758) Application: << 气压正常，P20压力一点四零二巴。
2026-12-31 14:36:46,114 I (700688) StateMachine: State: speaking -> listening
2026-12-31 14:36:46,264 I (700838) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:36:46,688 W (701258) AudioService: Encode queue is full, dropping oldest frame (dropped 9 so far)
2026-12-31 14:36:46,893 I (701468) StateMachine: State: listening -> speaking
2026-12-31 14:36:50,874 I (705448) RmaUI: Nameplate local guide drained
2026-12-31 14:36:50,878 I (705448) StateMachine: State: speaking -> listening
2026-12-31 14:36:59,075 I (713648) Application: >> 刚才说的告警是怎么回事？
2026-12-31 14:36:59,081 I (713658) StateMachine: State: listening -> speaking
2026-12-31 14:37:00,171 I (714748) Application: << % self.rma.get_alarms...
2026-12-31 14:37:01,592 I (716168) Application: << % self.rma.get_result...
2026-12-31 14:37:02,663 I (717238) Application: << % search_knowledge...
2026-12-31 14:37:08,408 I (722978) Application: << 刚才说的是C相局部放电黄色预警，不是红色告警。
2026-12-31 14:37:12,182 I (726758) Application: << 当前C相二十四小时平均局放三百四十六点七皮库，
2026-12-31 14:37:15,727 I (730298) Application: << 超过预警阈值二百皮库。
2026-12-31 14:37:17,648 I (732218) Application: << 可能原因包括绝缘材料劣化、温湿度影响、负载温度变化、
2026-12-31 14:37:21,426 I (735998) Application: << 机械运动或外部损伤等。
2026-12-31 14:37:23,350 I (737918) Application: << 建议先查看局放趋势是持续上升还是偶发，关联温湿度和负载记录综合分析，排除传感器故障和干扰。
2026-12-31 14:37:30,615 I (745178) Application: << 如果确认持续上升，应提高监测频次并安排带电检测复核，确认后由授权人员按厂家规定安排绝缘状态评估与停电检查。
2026-12-31 14:37:38,763 I (753338) StateMachine: State: speaking -> listening
2026-12-31 14:37:38,909 I (753478) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:37:39,338 W (753908) AudioService: Encode queue is full, dropping oldest frame (dropped 11 so far)
2026-12-31 14:37:39,542 I (754118) StateMachine: State: listening -> speaking
2026-12-31 14:37:43,524 I (758098) RmaUI: Nameplate local guide drained
2026-12-31 14:37:43,528 I (758098) StateMachine: State: speaking -> listening
2026-12-31 14:37:47,866 I (762438) Application: >> 返回上一页。
2026-12-31 14:37:47,871 I (762448) StateMachine: State: listening -> speaking
2026-12-31 14:37:49,060 I (763638) Application: << % self.rma.show_page...
2026-12-31 14:37:49,631 I (764208) Application: << 已返回上一页。
2026-12-31 14:37:50,904 I (765478) StateMachine: State: speaking -> listening
2026-12-31 14:37:58,391 I (772958) Application: >> 返回告警页，你没有返回。刚才。
2026-12-31 14:37:58,395 I (772968) StateMachine: State: listening -> speaking
2026-12-31 14:37:59,177 I (773748) Application: << % self.rma.show_page...
2026-12-31 14:38:00,690 I (775268) Application: << % self.rma.get_result...
2026-12-31 14:38:03,048 I (777618) Application: << % self.rma.get_alarms...
2026-12-31 14:38:04,242 I (778818) Application: << % self.rma.get_result...
2026-12-31 14:38:04,890 I (779468) Application: << 已打开告警页。
2026-12-31 14:38:06,247 I (780818) Application: << 当前有一个活动预警：C相局部放电，
2026-12-31 14:38:08,984 I (783558) Application: << 平均局放三百四十八点一皮库，
2026-12-31 14:38:11,151 I (785728) Application: << 超过预警阈值二百皮库，
2026-12-31 14:38:12,955 I (787528) Application: << 建议持续关注该相局放变化趋势并安排进一步检测。
2026-12-31 14:38:16,420 I (790998) StateMachine: State: speaking -> listening
2026-12-31 14:38:23,218 I (797798) Application: >> 测温怎么样？
2026-12-31 14:38:23,234 I (797798) StateMachine: State: listening -> speaking
2026-12-31 14:38:24,898 I (799468) Application: << % self.rma.get_thermal...
2026-12-31 14:38:26,214 I (800788) Application: << % self.rma.get_result...
2026-12-31 14:38:26,905 I (801478) Application: << 测温正常。
2026-12-31 14:38:28,106 I (802678) Application: << A相电缆头三十五点一摄氏度，温升十一点二开尔文；
2026-12-31 14:38:31,587 I (806158) Application: << B相电缆头三十五点三摄氏度，温升十一点四开尔文；
2026-12-31 14:38:35,128 I (809698) Application: << C相电缆头三十六点五摄氏度，温升十二点六开尔文。
2026-12-31 14:38:38,737 I (813298) Application: << 三相都在阈值四十七点八摄氏度以内，温升阈值二十三点九开尔文以内，环境温度二十三点九摄氏度。
2026-12-31 14:38:45,203 I (819778) StateMachine: State: speaking -> listening
2026-12-31 14:38:50,811 I (825388) Application: >> 断路器数据呢？
2026-12-31 14:38:50,828 I (825398) StateMachine: State: listening -> speaking
2026-12-31 14:38:51,678 I (826248) Application: << % self.rma.get_breaker...
2026-12-31 14:38:53,449 I (828038) Application: << % self.rma.get_result...
2026-12-31 14:38:54,747 I (829318) Application: << 断路器合闸，储能正常，手车在工作位置，接地开关分闸，联锁正常。
2026-12-31 14:38:59,749 I (834318) Application: << 分闸次数六百一十二次，
2026-12-31 14:39:01,426 I (835998) Application: << 合闸次数六百一十二次，储能次数六百一十二次。
2026-12-31 14:39:05,257 I (839838) Application: << 分闸时间三十四毫秒，合闸时间四十一毫秒，
2026-12-31 14:39:08,399 I (842958) Application: << 分闸速度一点三度每毫秒，合闸速度一点二度每毫秒，开距四十二度，总行程四十四度，过冲一点八度，反弹零点五度。
2026-12-31 14:39:16,609 I (851178) Application: << 分闸线圈平均一点六八安，合闸线圈平均一点八五安，电机平均一点二五安。
2026-12-31 14:39:22,006 I (856578) StateMachine: State: speaking -> listening
2026-12-31 14:39:22,155 I (856728) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:39:22,538 W (857108) AudioService: Encode queue is full, dropping oldest frame (dropped 13 so far)
2026-12-31 14:39:22,795 I (857368) StateMachine: State: listening -> speaking
2026-12-31 14:39:26,777 I (861348) RmaUI: Nameplate local guide drained
2026-12-31 14:39:26,782 I (861348) StateMachine: State: speaking -> listening
2026-12-31 14:39:32,108 I (866678) Application: >> 机械特性怎么样？
2026-12-31 14:39:32,113 I (866688) StateMachine: State: listening -> speaking
2026-12-31 14:39:33,592 I (868168) Application: << % self.rma.get_breaker...
2026-12-31 14:39:34,814 I (869388) Application: << % self.rma.get_result...
2026-12-31 14:39:35,521 I (870098) Application: << 机械特性正常。
2026-12-31 14:39:36,861 I (871428) Application: << 分闸时间三十四毫秒，合闸时间四十一毫秒，
2026-12-31 14:39:39,895 I (874468) Application: << 分闸速度一点三度每毫秒，
2026-12-31 14:39:41,699 I (876268) Application: << 合闸速度一点二度每毫秒，开距四十二度，
2026-12-31 14:39:44,402 I (878968) Application: << 总行程四十四度，过冲一点八度，反弹零点五度。
2026-12-31 14:39:47,997 I (882568) StateMachine: State: speaking -> listening
2026-12-31 14:39:55,016 I (889588) Application: >> 你刚才有播报完吗？
2026-12-31 14:39:55,028 I (889598) StateMachine: State: listening -> speaking
2026-12-31 14:39:55,448 I (890018) Application: << 播报完了。
2026-12-31 14:39:56,557 I (891128) Application: << 机械特性数据都报给你了：分闸时间三十四毫秒，
2026-12-31 14:39:59,673 I (894238) Application: << 合闸时间四十一毫秒，分闸速度一点三度每毫秒，
2026-12-31 14:40:02,794 I (897368) Application: << 合闸速度一点二度每毫秒，开距四十二度，
2026-12-31 14:40:05,451 I (900018) Application: << 总行程四十四度，过冲一点八度，反弹零点五度。
2026-12-31 14:40:08,912 I (903488) StateMachine: State: speaking -> listening
2026-12-31 14:40:18,127 I (912698) Application: >> 现在有保护动作吗？
2026-12-31 14:40:18,141 I (912708) StateMachine: State: listening -> speaking
2026-12-31 14:40:19,122 I (913698) Application: << % self.rma.get_protection...
2026-12-31 14:40:21,347 I (915928) Application: << % self.rma.get_result...
2026-12-31 14:40:22,076 I (916648) Application: << 现在没有保护动作。
2026-12-31 14:40:23,538 I (918108) Application: << 保护激活状态为零，
2026-12-31 14:40:24,860 I (919428) Application: << 当前电气参数正常：A相电流六百一十五安，
2026-12-31 14:40:27,743 I (922318) Application: << B相电流六百二十七点五安，
2026-12-31 14:40:29,673 I (924228) Application: << C相电流六百二十一点二安，线电压十二千伏左右，频率五十赫兹，有功功率一万二千一百三十七点四千瓦，功率因数零点九四，负载百分之四十九点七。
2026-12-31 14:40:39,617 I (934198) StateMachine: State: speaking -> listening
2026-12-31 14:40:44,257 I (938828) Application: >> 举放呢？
2026-12-31 14:40:44,271 I (938838) StateMachine: State: listening -> speaking
2026-12-31 14:40:45,562 I (940138) Application: << % self.rma.get_pd...
2026-12-31 14:40:46,862 I (941438) Application: << % self.rma.get_result...
2026-12-31 14:40:49,074 I (943648) Application: << 局放数据：A相幅值六十四点七皮库，
2026-12-31 14:40:51,631 I (946198) Application: << 二十四小时平均五十八点五皮库，状态正常；
2026-12-31 14:40:54,930 I (949498) Application: << B相幅值七十七点三皮库，二十四小时平均七十二点八皮库，状态正常；
2026-12-31 14:41:00,083 I (954658) Application: << C相幅值三百一十点六皮库，
2026-12-31 14:41:02,066 I (956638) Application: << 二十四小时平均三百零二点二皮库，超过预警阈值二百皮库，状态黄色预警。
2026-12-31 14:41:07,343 I (961918) StateMachine: State: speaking -> listening
2026-12-31 14:41:15,192 I (969758) Application: >> 环境温度数据正常不正常？
2026-12-31 14:41:15,205 I (969768) StateMachine: State: listening -> speaking
2026-12-31 14:41:16,143 I (970718) Application: << % self.rma.get_environment...
2026-12-31 14:41:17,258 I (971828) Application: << % self.rma.get_result...
2026-12-31 14:41:17,942 I (972518) Application: << 环境温度正常。
2026-12-31 14:41:19,382 I (973958) Application: << 环境温度二十三点四摄氏度，
2026-12-31 14:41:21,192 I (975758) Application: << 湿度百分之五十四点八，露点十三点八摄氏度，
2026-12-31 14:41:24,429 I (978998) Application: << 露点余量九点六开尔文，凝露风险为零，电池电量百分之九十四点一。
2026-12-31 14:41:29,345 I (983918) StateMachine: State: speaking -> listening
2026-12-31 14:41:46,225 I (1000798) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:41:46,542 W (1001108) AudioService: Encode queue is full, dropping oldest frame (dropped 14 so far)
2026-12-31 14:41:46,865 I (1001438) StateMachine: State: listening -> speaking
2026-12-31 14:41:50,845 I (1005418) RmaUI: Nameplate local guide drained
2026-12-31 14:41:50,849 I (1005418) StateMachine: State: speaking -> listening
```

</details>

## 第四轮 · 2026-12-31 14:49:28 开始（首次复现）

**现场听感**：第三问“需要”触发 C 相局放、7 天历史和知识库查询。用户听到“近七天趋势”后本次回答余下部分全程无声，现场 UI 仍显示“回答中”。随后自动打开铭牌时，本地提示音有声。

| 电脑时间 | 串口证据 |
| --- | --- |
| 14:51:06.126 | 进入 speaking。14:51:23.305 首句正文，前约 17 秒是工具查询等待。 |
| 14:51:33.237 | “近七天趋势是持续上升的，”对应用户报告的最后听到位置。句首日志不能精确标记实际断声时刻。 |
| 14:51:35.406 至 14:51:56.939 | 继续收到 4 条正文，涉及趋势数值、可能原因、建议和追问。 |
| 14:51:59.513 | speaking → listening，距上述句首约 26.28 秒。中间未见唤醒、主动打断或解码报错。 |
| 14:52:00.450 至 14:52:05.073 | 业务页超时后出现上行编码队列告警，随后本地铭牌音播放并排空。 |
| 14:53:07.524 | 同一会话结束语期间，`MQTT: Received audio packet with wrong sequence: 945, expected: 526`。14:53:11.439 才关闭音频通道。 |

**定位依据**：[UDP 收包回调](../../main/protocols/mqtt_protocol.cc#L302) 在 [检查序号](../../main/protocols/mqtt_protocol.cc#L334) 后更新 remote_sequence_，再[交给应用](../../main/protocols/mqtt_protocol.cc#L363)。因此日志标签虽为 MQTT，跳号发生在下行 UDP 音频接收端。上次接受序号 525，随后见到 945，缺口为 526 至 944，共 419 个序号。只有再收到包才会报跳号，告警出现时间晚于断声。应用解码队列满或扬声器静音本身无法造成这个序号缺口。

按一包一帧和[默认帧长 60 ms](../../main/protocols/protocol.h#L80) 估算，419 × 60 ms = 25.14 秒，与剩余回答时长吻合。[服务端握手可覆盖帧长](../../main/protocols/mqtt_protocol.cc#L433)，本轮未直接记录协商值。证据强烈支持本次断声源于下行音频流缺失，不能证明服务端实际发出了所有包，也不能区分服务端、网络路径、板端网络栈或套接字收包问题。整段无声仍需另行复现。

截至 14:56:28，共采到 10 次提问（两次唤醒后分别 3 次、7 次），另有一次会话结束语。第二次唤醒后未见新的跳号告警，最后一问于 14:56:27.475 退出 speaking。未将无报错的问答自动算作听感完整。后续若做诊断，优先对齐同一会话的服务端发送序号、板端 UDP 到包时间和序号、套接字丢包计数；断声后继续保留同一通道的下一次下行记录。

<details>
<summary>第四轮关键串口原文（保留识别原文及演示文案）</summary>

```text
2026-12-31 14:49:51,576 I (1486138) Application: Wake word detected: 你好百应 (state: 3)
2026-12-31 14:50:03,363 I (1497928) StateMachine: State: idle -> connecting
2026-12-31 14:50:03,754 I (1498318) StateMachine: State: connecting -> listening
2026-12-31 14:50:08,738 I (1503308) Application: >> 现在柜子运行正常吗？
2026-12-31 14:50:08,778 I (1503348) StateMachine: State: listening -> speaking
2026-12-31 14:50:10,278 I (1504848) Application: << % self.rma.get_overview...
2026-12-31 14:50:11,773 I (1506338) Application: << % self.rma.get_result...
2026-12-31 14:50:12,946 I (1507508) Application: << 柜子整体运行健康，健康指数九十七。
2026-12-31 14:50:15,801 I (1510368) Application: << 不过有一个局部预警，
2026-12-31 14:50:17,243 I (1511808) Application: << C相局放二十四小时平均值三百一十五点五皮库，
2026-12-31 14:50:20,363 I (1514928) Application: << 超过预警阈值二百皮库。
2026-12-31 14:50:22,288 I (1516858) Application: << 其他方面都正常，没有活动告警。
2026-12-31 14:50:24,623 I (1519188) StateMachine: State: speaking -> listening
2026-12-31 14:50:40,513 I (1535078) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:50:40,791 W (1535358) AudioService: Encode queue is full, dropping oldest frame (dropped 19 so far)
2026-12-31 14:50:41,145 I (1535708) StateMachine: State: listening -> speaking
2026-12-31 14:50:45,123 I (1539688) RmaUI: Nameplate local guide drained
2026-12-31 14:50:45,127 I (1539688) StateMachine: State: speaking -> listening
2026-12-31 14:50:52,830 I (1547398) Application: >> 就这不会。
2026-12-31 14:50:52,835 I (1547398) StateMachine: State: listening -> speaking
2026-12-31 14:50:54,309 I (1548878) Application: << C相局放确实超过预警了，
2026-12-31 14:50:55,973 I (1550538) Application: << 建议持续关注这个相位的局放趋势，并安排进一步检测。
2026-12-31 14:50:59,686 I (1554248) Application: << 需要我帮你查一下C相局放的详细情况或者历史趋势吗？
2026-12-31 14:51:03,161 I (1557728) StateMachine: State: speaking -> listening
2026-12-31 14:51:06,123 I (1560688) Application: >> 需要。
2026-12-31 14:51:06,126 I (1560698) StateMachine: State: listening -> speaking
2026-12-31 14:51:09,124 I (1563688) Application: << % self.rma.get_pd...
2026-12-31 14:51:10,496 I (1565068) Application: << % self.rma.get_result...
2026-12-31 14:51:12,962 I (1567528) Application: << % self.rma.get_history...
2026-12-31 14:51:14,233 I (1568798) Application: << % self.rma.get_result...
2026-12-31 14:51:15,374 I (1569938) Application: << % search_knowledge...
2026-12-31 14:51:23,305 I (1577868) Application: << C相局放当前幅值三百一十皮库，
2026-12-31 14:51:25,555 I (1580118) Application: << 二十四小时平均值三百一十六点九皮库，
2026-12-31 14:51:28,268 I (1582828) Application: << 峰值三百五十皮库，重复频率八十七点五赫兹，超过预警阈值二百皮库。
2026-12-31 14:51:33,237 I (1587808) Application: << 近七天趋势是持续上升的，
2026-12-31 14:51:35,406 I (1589968) Application: << 从一百九十九点八皮库逐步升到三百一十皮库，平均二百五十八点九皮库。
2026-12-31 14:51:40,388 I (1594948) Application: << 知识库提示的可能原因包括绝缘材料劣化、环境湿度或凝露、负载温度变化、机械运动或外部损伤，以及接触不良导致的过热关联影响。
2026-12-31 14:51:49,691 I (1604248) Application: << 建议先关联温湿度、负载电流和测温数据，排除干扰，再检查加热器除湿装置运行状态和C相触头连接情况。
2026-12-31 14:51:56,939 I (1611508) Application: << 需要我帮你查一下温湿度或者测温数据吗？
2026-12-31 14:51:59,513 I (1614078) StateMachine: State: speaking -> listening
2026-12-31 14:52:00,450 I (1615018) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:52:00,829 W (1615398) AudioService: Encode queue is full, dropping oldest frame (dropped 21 so far)
2026-12-31 14:52:01,092 I (1615658) StateMachine: State: listening -> speaking
2026-12-31 14:52:05,073 I (1619638) RmaUI: Nameplate local guide drained
2026-12-31 14:52:05,077 I (1619638) StateMachine: State: speaking -> listening
2026-12-31 14:53:06,530 I (1681098) StateMachine: State: listening -> speaking
2026-12-31 14:53:07,313 I (1681878) Application: << 好的，那先这样，有需要随时叫我。
2026-12-31 14:53:07,524 W (1682088) MQTT: Received audio packet with wrong sequence: 945, expected: 526
2026-12-31 14:53:10,106 I (1684678) Application: << 拜拜！
2026-12-31 14:53:11,428 I (1685998) StateMachine: State: speaking -> listening
2026-12-31 14:53:11,439 I (1685998) MQTT: Closing audio channel, send_goodbye: 0
2026-12-31 14:53:11,453 I (1686008) StateMachine: State: listening -> idle
2026-12-31 14:53:14,027 I (1688588) Application: Wake word detected: 你好百应 (state: 3)
2026-12-31 14:53:25,821 I (1700378) StateMachine: State: idle -> connecting
2026-12-31 14:53:26,208 I (1700768) StateMachine: State: connecting -> listening
2026-12-31 14:53:29,562 I (1704128) Application: >> 局放怎么样？
2026-12-31 14:53:29,608 I (1704178) StateMachine: State: listening -> speaking
2026-12-31 14:53:32,338 I (1706908) Application: << % self.rma.get_pd...
2026-12-31 14:53:33,936 I (1708498) Application: << % self.rma.get_result...
2026-12-31 14:53:35,341 I (1709908) Application: << A相二十四小时平均局放五十五点九皮库，正常；
2026-12-31 14:53:38,972 I (1713538) Application: << B相七十点二皮库，正常；
2026-12-31 14:53:41,274 I (1715838) Application: << C相三百一十九点七皮库，已超过预警阈值二百皮库，处于预警状态。
2026-12-31 14:53:45,892 I (1720458) Application: << 建议持续关注C相局放趋势并安排进一步检测。
2026-12-31 14:53:49,248 I (1723818) StateMachine: State: speaking -> listening
2026-12-31 14:53:54,697 I (1729268) Application: >> 测温呢。
2026-12-31 14:53:54,712 I (1729268) StateMachine: State: listening -> speaking
2026-12-31 14:53:56,140 I (1730708) Application: << % self.rma.get_thermal...
2026-12-31 14:53:57,346 I (1731908) Application: << % self.rma.get_result...
2026-12-31 14:53:58,739 I (1733298) Application: << A相电缆头温度三十四点七摄氏度，温升十点八开尔文；
2026-12-31 14:54:02,500 I (1737068) Application: << B相三十六点六摄氏度，温升十二点七开尔文；
2026-12-31 14:54:05,860 I (1740428) Application: << C相三十六点一摄氏度，温升十二点二开尔文。
2026-12-31 14:54:09,209 I (1743778) Application: << 三相测温都正常。
2026-12-31 14:54:10,716 I (1745278) StateMachine: State: speaking -> listening
2026-12-31 14:54:15,596 I (1750168) Application: >> 机械特性呢。
2026-12-31 14:54:15,613 I (1750168) StateMachine: State: listening -> speaking
2026-12-31 14:54:18,537 I (1753108) Application: << % self.rma.get_breaker...
2026-12-31 14:54:19,815 I (1754378) Application: << % self.rma.get_result...
2026-12-31 14:54:20,857 I (1755418) Application: << 合闸时间四十一毫秒，合闸速度一点二度每毫秒；
2026-12-31 14:54:24,175 I (1758738) Application: << 分闸时间三十四毫秒，分闸速度一点三度每毫秒；
2026-12-31 14:54:27,426 I (1761998) Application: << 开距四十二度，总行程四十四度；
2026-12-31 14:54:30,172 I (1764738) Application: << 过冲一点八度，反弹零点五度。
2026-12-31 14:54:32,571 I (1767138) Application: << 机械特性正常。
2026-12-31 14:54:33,950 I (1768518) StateMachine: State: speaking -> listening
2026-12-31 14:54:46,075 I (1780638) Application: >> 机械寿命怎么样？
2026-12-31 14:54:46,075 I (1780648) StateMachine: State: listening -> speaking
2026-12-31 14:54:47,345 I (1781918) Application: << % self.rma.get_breaker...
2026-12-31 14:54:48,706 I (1783268) Application: << % self.rma.get_result...
2026-12-31 14:54:49,811 I (1784378) Application: << 断路器已合闸，储能正常。
2026-12-31 14:54:51,720 I (1786288) Application: << 合闸次数六百一十二次，
2026-12-31 14:54:53,395 I (1787958) Application: << 分闸次数六百一十二次，储能电机动作六百一十二次。
2026-12-31 14:54:57,175 I (1791738) Application: << 机械寿命使用情况正常。
2026-12-31 14:54:58,972 I (1793538) StateMachine: State: speaking -> listening
2026-12-31 14:55:06,203 I (1800768) Application: >> 气体压力呢。
2026-12-31 14:55:06,217 I (1800778) StateMachine: State: listening -> speaking
2026-12-31 14:55:07,761 I (1802338) Application: << % self.rma.get_gas_pressure_status...
2026-12-31 14:55:09,111 I (1803688) Application: << % self.rma.get_result...
2026-12-31 14:55:10,540 I (1805108) Application: << 气体压力一点四二六巴，
2026-12-31 14:55:12,198 I (1806768) Application: << P20补偿压力一点三九巴，
2026-12-31 14:55:14,243 I (1808808) Application: << 气体温度二十七点六四摄氏度，
2026-12-31 14:55:16,211 I (1810788) Application: << 气体密度一点六五千克每立方米，气压正常。
2026-12-31 14:55:19,577 I (1814138) StateMachine: State: speaking -> listening
2026-12-31 14:55:28,765 I (1823328) Application: >> 返回首页。
2026-12-31 14:55:28,779 I (1823338) StateMachine: State: listening -> speaking
2026-12-31 14:55:29,677 I (1824248) Application: << % self.rma.show_page...
2026-12-31 14:55:32,276 I (1826848) Application: << % self.rma.get_result...
2026-12-31 14:55:33,662 I (1828228) Application: << % self.rma.get_overview...
2026-12-31 14:55:35,546 I (1830108) Application: << % self.rma.get_result...
2026-12-31 14:55:36,642 I (1831208) Application: << 已返回首页。
2026-12-31 14:55:38,197 I (1832758) Application: << 设备整体健康，健康指数九十七，有一个C相局放预警。
2026-12-31 14:55:42,379 I (1836948) StateMachine: State: speaking -> listening
2026-12-31 14:55:49,176 I (1843748) Application: >> 这个预警是怎么回事？
2026-12-31 14:55:49,189 I (1843748) StateMachine: State: listening -> speaking
2026-12-31 14:55:50,946 I (1845508) Application: << % self.rma.get_alarms...
2026-12-31 14:55:53,569 I (1848138) Application: << % self.rma.get_result...
2026-12-31 14:55:56,089 I (1850658) Application: << % search_knowledge...
2026-12-31 14:56:02,564 I (1857128) Application: << 这个预警是C相二十四小时平均局放值达到三百二十三点二皮库，
2026-12-31 14:56:06,840 I (1861408) Application: << 超过了预警阈值二百皮库。
2026-12-31 14:56:08,947 I (1863508) Application: << 可能原因包括绝缘劣化、温湿度及凝露影响、
2026-12-31 14:56:12,301 I (1866858) Application: << 负载或温度升高导致绝缘材料软化、机械运动或操作影响等。
2026-12-31 14:56:16,870 I (1871418) Application: << 建议持续关注C相局放变化趋势，查看局放与温湿度、负载的相关性，排除干扰，安排带电检测复核，必要时按厂家规定安排绝缘状态评估与停电检查。
2026-12-31 14:56:27,475 I (1882048) StateMachine: State: speaking -> listening
2026-12-31 14:56:27,502 I (1882058) RmaUI: Business page expired; open RMA nameplate
2026-12-31 14:56:27,954 W (1882518) AudioService: Encode queue is full, dropping oldest frame (dropped 22 so far)
2026-12-31 14:56:28,162 I (1882728) StateMachine: State: listening -> speaking
```

</details>

### 第四轮第 10 问补记（疑似末句截断）

用户事后反馈“安排带电检测”之后似乎中断。14:56:16.870 的最后一条文案在该词后仍有“复核，必要时按厂家规定安排绝缘状态评估与停电检查。”该时间是整句日志时间，无法精确推算停声时刻。14:56:27.475 退出 speaking，14:56:27.954 为上行编码队列告警，14:56:28.162 进入本地铭牌提示。原监听随即结束。

14:57:18 至 14:57:34、14:57:42 至 14:58:04 补听未捕获后续云端音频序号或跳号告警。采集不连续，不能排除漏记。第 3 问的 419 个序号缺口属于前一会话，不能用于证明本次原因。第四轮记为 1 次确认中断、1 次疑似截断。

## 第五轮 · 2026-12-31 15:00:31 至 15:10:31

COM15 连续只读监听，共 14 次提问。第 10 问现场确认断声 1 次。第 13 问用户确认主动唤醒打断，排除出故障统计。其他问答未逐次确认听感。

| 问次 | 问题摘要 | 当次 search_knowledge | 进入 speaking 到首句正文 | 首句到退出 speaking | 合计 |
| --- | --- | --- | ---: | ---: | ---: |
| 2 | 预警是怎么回事 | 有 | 13.50 s | 31.39 s | 44.88 s |
| 4 | 结合当前数据分析预警 | 有 | 19.78 s | 59.30 s | 79.08 s |
| 10 | 作为运维人员该怎么办 | 未见 | 1.17 s | 47.38 s | 48.55 s |

时间按状态和文案日志计算，不代表实际发声时长。第 2、4 问后的收包均未见跳号。第 10 问说明即使当轮未重新检索知识库也会复现。尚无证据表明存在固定的回答时长阈值。

**第 10 问时间线**

- 15:07:20.519 第六点文案出现，用户听到“减少在该柜”后中断。15:07:27.119 仍有一条正文。15:07:33.711 退出 speaking，期间未见唤醒或 Abort speaking。
- 15:07:34.145 出现上行编码队列告警，晚于回答结束。用户确认最先重新听到的是本地铭牌提示，15:07:38.365 软件报告排空。
- 15:07:56.868 同一会话问“现在柜子运行怎么样”，15:08:01.070 首句正文，15:08:01.272 报 `Received audio packet with wrong sequence: 3550, expected: 3372`。缺口 3372–3549 共 178 个序号。按默认每包 60 ms 估算约 10.68 秒，和第六点中途到回答结束的时间相符。具体帧长及断声时刻未直接测得。
- 与第四轮第 3 问一致，连续两轮观察到云端语音中断、本地提示有声、下一次下行音频跳号。优先查服务端发送与板端 UDP 接收之间的缺口。没有两端逐包对照，无法认定具体丢失位置。

另记：15:04:38.160 文案“已返回上一页”后 15:04:38.187 仍记录 page=passport，留作独立导航问题线索，不计入语音故障。

<details>
<summary>第五轮关键串口原文（含用户主动打断对照，保留识别原文与演示文案）</summary>

```text
2026-12-31 15:01:00,203 I (2154758) Application: Wake word detected: 你好百应 (state: 3)
2026-12-31 15:01:11,891 I (2166448) StateMachine: State: idle -> connecting
2026-12-31 15:01:12,287 I (2166848) StateMachine: State: connecting -> listening
2026-12-31 15:01:16,808 I (2171368) Application: >> 这个柜子有高警吗？
2026-12-31 15:01:16,852 I (2171418) StateMachine: State: listening -> speaking
2026-12-31 15:01:20,185 I (2174748) Application: << % self.rma.get_overview...
2026-12-31 15:01:21,572 I (2176138) Application: << % self.rma.get_result...
2026-12-31 15:01:23,474 I (2178038) Application: << 目前没有红色告警，但有一个黄色预警，
2026-12-31 15:01:26,167 I (2180728) Application: << 是C相局部放电平均值超过预警阈值了，
2026-12-31 15:01:29,045 I (2183608) Application: << 数值是三百三十点九皮库，阈值是二百皮库。
2026-12-31 15:01:32,531 I (2187088) Application: << 整柜运行状态是健康的，健康指数九十七。
2026-12-31 15:01:35,702 I (2190268) StateMachine: State: speaking -> listening
2026-12-31 15:01:41,979 I (2196538) Application: >> 那个预警是怎么回事？
2026-12-31 15:01:41,992 I (2196548) StateMachine: State: listening -> speaking
2026-12-31 15:01:44,743 I (2199308) Application: << % self.rma.get_alarms...
2026-12-31 15:01:45,941 I (2200508) Application: << % self.rma.get_result...
2026-12-31 15:01:48,710 I (2203278) Application: << % search_knowledge...
2026-12-31 15:01:55,488 I (2210058) Application: << 这个预警是C相平均局部放电超过预警阈值了，
2026-12-31 15:01:58,712 I (2213278) Application: << 当前值三百三十一点六皮库，阈值二百皮库。
2026-12-31 15:02:01,649 I (2216208) Application: << 可能的原因包括绝缘材料劣化、
2026-12-31 15:02:04,052 I (2218608) Application: << 环境湿度高或凝露、负载温度变化、
2026-12-31 15:02:06,694 I (2221248) Application: << 机械运动或外部损伤，以及传感器故障或干扰。
2026-12-31 15:02:10,060 I (2224618) Application: << 建议持续关注C相局放变化趋势，查看局放与负载、温度、湿度的相关性，排除传感器异常或外部干扰。
2026-12-31 15:02:17,674 I (2232228) Application: << 如果趋势持续上升，要提高监测频次并安排带电检测复核；
2026-12-31 15:02:21,811 I (2236368) Application: << 确认异常后，由授权人员按现场规程安排绝缘状态评估与停电检查。
2026-12-31 15:02:26,876 I (2241448) StateMachine: State: speaking -> listening
2026-12-31 15:02:26,994 I (2241548) RmaUI: Business page expired; open RMA nameplate
2026-12-31 15:02:27,422 W (2241988) AudioService: Encode queue is full, dropping oldest frame (dropped 24 so far)
2026-12-31 15:02:27,630 I (2242188) StateMachine: State: listening -> speaking
2026-12-31 15:02:31,608 I (2246168) RmaUI: Nameplate local guide drained
2026-12-31 15:02:31,613 I (2246168) StateMachine: State: speaking -> listening
2026-12-31 15:02:42,238 I (2256798) Application: >> 你刚才说那个知识库是什么？
2026-12-31 15:02:42,242 I (2256798) StateMachine: State: listening -> speaking
2026-12-31 15:02:43,709 I (2258268) Application: << 知识库是云端提供的中压开关柜异常诊断与运维知识库，
2026-12-31 15:02:47,705 I (2262268) Application: << 里面收录了各种故障现象的可能原因和检测建议。
2026-12-31 15:02:51,005 I (2265558) Application: << 我刚才就是用它来查C相局部放电预警的相关知识的。
2026-12-31 15:02:54,361 I (2268928) StateMachine: State: speaking -> listening
2026-12-31 15:03:07,168 I (2281728) Application: >> 那你再查一下，结合现在的数据，这个异常预警是到底是怎么回事。
2026-12-31 15:03:07,173 I (2281728) StateMachine: State: listening -> speaking
2026-12-31 15:03:08,977 I (2283538) Application: << % self.rma.get_environment...
2026-12-31 15:03:10,382 I (2284948) Application: << % self.rma.get_result...
2026-12-31 15:03:15,023 I (2289588) Application: << % self.rma.get_history...
2026-12-31 15:03:16,455 I (2291018) Application: << % self.rma.get_result...
2026-12-31 15:03:18,610 I (2293178) Application: << % search_knowledge...
2026-12-31 15:03:26,955 I (2301508) Application: << 结合当前数据分析，这个C相局部放电预警的情况是这样的：
2026-12-31 15:03:30,944 I (2305518) Application: << 已确认的现象：
2026-12-31 15:03:32,345 I (2306898) Application: << C相平均局放值三百三十一点六皮库，超过预警阈值二百皮库。
2026-12-31 15:03:36,808 I (2311378) Application: << 过去七天局放值从一百九十九点八皮库持续上升到三百一十皮库，
2026-12-31 15:03:41,373 I (2315938) Application: << 呈明显上升趋势。
2026-12-31 15:03:43,065 I (2317618) Application: << 环境温度二十三点三摄氏度，湿度百分之五十五点六，露点十三点九摄氏度，凝露风险为零。
2026-12-31 15:03:49,476 I (2324038) Application: << 当前负载百分之四十九点七，C相电流六百二十一点二安。
2026-12-31 15:03:53,492 I (2328058) Application: << 可能原因分析：
2026-12-31 15:03:54,942 I (2329498) Application: << 从趋势看，局放值持续上升，可能与负载电流或温度变化有关。
2026-12-31 15:03:59,738 I (2334298) Application: << 聚合物绝缘材料受热软化后，对局部放电的抵抗力会降低。
2026-12-31 15:04:03,639 I (2338198) Application: << 目前环境湿度不高、无凝露风险，环境因素影响较小。
2026-12-31 15:04:07,472 I (2342038) Application: << 建议：
2026-12-31 15:04:08,621 I (2343178) Application: << 一.  持续关注C相局放变化趋势，对比局放与负载、温度曲线的相关性。
2026-12-31 15:04:13,895 I (2348458) Application: << 二.  提高监测频次，安排带电检测复核。
2026-12-31 15:04:17,138 I (2351688) Application: << 三.  如果趋势继续上升，由授权人员按现场规程安排绝缘状态评估与停电检查。
2026-12-31 15:04:23,193 I (2357758) Application: << 四.  减少在该柜体前的近距离停留。
2026-12-31 15:04:26,251 I (2360808) StateMachine: State: speaking -> listening
2026-12-31 15:04:26,409 I (2360968) RmaUI: Business page expired; open RMA nameplate
2026-12-31 15:04:26,840 W (2361398) AudioService: Encode queue is full, dropping oldest frame (dropped 26 so far)
2026-12-31 15:04:27,046 I (2361608) StateMachine: State: listening -> speaking
2026-12-31 15:04:31,028 I (2365588) RmaUI: Nameplate local guide drained
2026-12-31 15:04:31,032 I (2365588) StateMachine: State: speaking -> listening
2026-12-31 15:04:35,869 I (2370428) Application: >> 返回上一页。
2026-12-31 15:04:35,873 I (2370438) StateMachine: State: listening -> speaking
2026-12-31 15:04:37,493 I (2372058) Application: << % self.rma.show_page...
2026-12-31 15:04:37,514 I (2372078) RmaUI: page=passport language=zh-CN loading=0
2026-12-31 15:04:37,542 I (2372098) RmaUI: page=passport language=zh-CN loading=0
2026-12-31 15:04:38,160 I (2372728) Application: << 已返回上一页。
2026-12-31 15:04:38,187 I (2372748) RmaUI: page=passport language=zh-CN loading=0
2026-12-31 15:04:39,422 I (2373988) StateMachine: State: speaking -> listening
2026-12-31 15:04:44,296 I (2378858) Application: >> 上一页你没有返回。
2026-12-31 15:04:44,302 I (2378858) StateMachine: State: listening -> speaking
2026-12-31 15:04:46,753 I (2381318) Application: << % self.rma.show_page...
2026-12-31 15:04:49,619 I (2384178) Application: << % self.rma.get_result...
2026-12-31 15:04:52,876 I (2387438) Application: << % self.rma.show_page...
2026-12-31 15:04:54,756 I (2389318) Application: << % self.rma.get_result...
2026-12-31 15:04:56,304 I (2390858) Application: << 已返回首页，整柜运行状态健康，
2026-12-31 15:04:58,634 I (2393188) Application: << 健康指数九十七，有一个C相局部放电预警。
2026-12-31 15:05:01,750 I (2396308) StateMachine: State: speaking -> listening
2026-12-31 15:05:10,952 I (2405508) Application: >> 有气压数据吗？
2026-12-31 15:05:10,965 I (2405518) StateMachine: State: listening -> speaking
2026-12-31 15:05:12,764 I (2407328) Application: << % self.rma.get_gas_pressure_status...
2026-12-31 15:05:14,309 I (2408868) Application: << % self.rma.get_result...
2026-12-31 15:05:15,659 I (2410218) Application: << 有的，气体温度二十九点零四摄氏度，
2026-12-31 15:05:18,342 I (2412898) Application: << 气压一点四五一巴绝对值，
2026-12-31 15:05:20,203 I (2414758) Application: << P20补偿压力一点四零八巴绝对值，
2026-12-31 15:05:22,662 I (2417218) Application: << 气体密度一点六七公斤每立方米，气压状态正常。
2026-12-31 15:05:25,962 I (2420518) StateMachine: State: speaking -> listening
2026-12-31 15:05:31,369 I (2425928) Application: >> 徐放呢？
2026-12-31 15:05:31,384 I (2425938) StateMachine: State: listening -> speaking
2026-12-31 15:05:32,263 I (2426828) Application: << % self.rma.get_pd...
2026-12-31 15:05:33,394 I (2427958) Application: << % self.rma.get_result...
2026-12-31 15:05:34,041 I (2428598) Application: << 局放数据如下：
2026-12-31 15:05:35,435 I (2429988) Application: << A相：幅值六十五皮库，平均七十二点七皮库，峰值七十五皮库，正常。
2026-12-31 15:05:41,131 I (2435688) Application: << B相：幅值七十七点六皮库，平均八十七皮库，峰值八十八皮库，正常。
2026-12-31 15:05:46,947 I (2441508) Application: << C相：幅值三百零九点二皮库，
2026-12-31 15:05:49,361 I (2443918) Application: << 平均三百三十六点五皮库，峰值三百五十皮库，预警。
2026-12-31 15:05:53,370 I (2447928) Application: << 预警阈值是二百皮库，C相超过预警了。
2026-12-31 15:05:56,427 I (2450988) StateMachine: State: speaking -> listening
2026-12-31 15:06:02,674 I (2457228) RmaUI: Business page expired; open RMA nameplate
2026-12-31 15:06:03,070 W (2457628) AudioService: Encode queue is full, dropping oldest frame (dropped 28 so far)
2026-12-31 15:06:03,310 I (2457868) StateMachine: State: listening -> speaking
2026-12-31 15:06:07,292 I (2461848) RmaUI: Nameplate local guide drained
2026-12-31 15:06:07,292 I (2461848) StateMachine: State: speaking -> listening
2026-12-31 15:06:13,086 I (2467638) Application: >> C项的区放历史趋是6个月的，我看一下。
2026-12-31 15:06:13,090 I (2467648) StateMachine: State: listening -> speaking
2026-12-31 15:06:15,208 I (2469768) Application: << % self.rma.get_history...
2026-12-31 15:06:16,506 I (2471068) Application: << % self.rma.get_result...
2026-12-31 15:06:18,130 I (2472688) Application: << C相局放六个月历史趋势如下：
2026-12-31 15:06:20,322 I (2474888) Application: << 前五个月基本稳定在九十皮库左右，最低九十皮库。
2026-12-31 15:06:24,171 I (2478728) Application: << 从最近一个月开始上升，
2026-12-31 15:06:25,847 I (2480408) Application: << 从一百二十五点二皮库快速上升到三百一十皮库，
2026-12-31 15:06:29,311 I (2483888) Application: << 整体呈明显上升趋势。
2026-12-31 15:06:31,123 I (2485688) StateMachine: State: speaking -> listening
2026-12-31 15:06:45,144 I (2499708) Application: >> 作为运维人员，遇到这个情况，我该怎么办？
2026-12-31 15:06:45,157 I (2499708) StateMachine: State: listening -> speaking
2026-12-31 15:06:46,328 I (2500888) Application: << 作为运维人员，建议你这样做：
2026-12-31 15:06:48,838 I (2503388) Application: << 一.  持续监测：提高C相局放的监测频次，密切关注变化趋势。
2026-12-31 15:06:53,757 I (2508308) Application: << 二.  带电检测复核：安排带电检测设备到现场复核局放情况，
2026-12-31 15:06:58,487 I (2513048) Application: << 确认测量准确性。
2026-12-31 15:07:00,045 I (2514608) Application: << 三.  趋势关联分析：对比局放值与负载电流、温度、湿度的变化曲线，确认是否存在正相关性。
2026-12-31 15:07:07,185 I (2521748) Application: << 四.  绝缘状态评估：如果趋势继续上升，按厂家规定安排绝缘状态评估。
2026-12-31 15:07:12,556 I (2527108) Application: << 五.  停电检查：由授权人员按现场规程执行，重点检查C相绝缘件、电缆终端及触头装配情况。
2026-12-31 15:07:20,519 I (2535068) Application: << 六.  安全防护：减少在该柜体前的近距离停留，所有检修工作必须由授权人员执行。
2026-12-31 15:07:27,119 I (2541668) Application: << 现在局放值还在预警阶段，不是告警，但持续上升趋势需要重视，建议尽快安排带电检测复核。
2026-12-31 15:07:33,711 I (2548268) StateMachine: State: speaking -> listening
2026-12-31 15:07:33,731 I (2548288) RmaUI: Business page expired; open RMA nameplate
2026-12-31 15:07:34,145 W (2548698) AudioService: Encode queue is full, dropping oldest frame (dropped 30 so far)
2026-12-31 15:07:34,382 I (2548938) StateMachine: State: listening -> speaking
2026-12-31 15:07:38,365 I (2552918) RmaUI: Nameplate local guide drained
2026-12-31 15:07:38,369 I (2552918) StateMachine: State: speaking -> listening
2026-12-31 15:07:56,868 I (2571428) Application: >> 现在柜子运行怎么样？
2026-12-31 15:07:56,875 I (2571428) StateMachine: State: listening -> speaking
2026-12-31 15:07:58,496 I (2573058) Application: << % self.rma.get_overview...
2026-12-31 15:07:59,738 I (2574298) Application: << % self.rma.get_result...
2026-12-31 15:08:01,070 I (2575628) Application: << 柜子整体运行健康，健康指数九十七。
2026-12-31 15:08:01,272 W (2575828) MQTT: Received audio packet with wrong sequence: 3550, expected: 3372
2026-12-31 15:08:03,921 I (2578478) Application: << 断路器合闸、接地开关分闸、手车在服务位置、联锁正常。
2026-12-31 15:08:08,540 I (2583098) Application: << 没有红色告警，有一个C相局部放电黄色预警。
2026-12-31 15:08:11,905 I (2586458) Application: << 最高温度三十五点八摄氏度，
2026-12-31 15:08:13,939 I (2588488) Application: << 环境温度二十四点四摄氏度，湿度百分之五十五点三，无凝露风险。
2026-12-31 15:08:18,554 I (2593118) Application: << 气压正常，负载百分之四十九点七。
2026-12-31 15:08:21,440 I (2595998) StateMachine: State: speaking -> listening
2026-12-31 15:08:28,731 I (2603288) RmaUI: Business page expired; open RMA nameplate
2026-12-31 15:08:29,123 W (2603658) AudioService: Encode queue is full, dropping oldest frame (dropped 32 so far)
2026-12-31 15:08:29,364 I (2603918) StateMachine: State: listening -> speaking
2026-12-31 15:08:33,347 I (2607898) RmaUI: Nameplate local guide drained
2026-12-31 15:08:33,351 I (2607898) StateMachine: State: speaking -> listening
2026-12-31 15:08:56,654 I (2631208) Application: >> 返回局放页。
2026-12-31 15:08:56,658 I (2631218) StateMachine: State: listening -> speaking
2026-12-31 15:08:58,488 I (2633048) Application: << % self.rma.show_page...
2026-12-31 15:09:00,127 I (2634688) Application: << % self.rma.get_result...
2026-12-31 15:09:01,355 I (2635908) Application: << 已打开局放页面。
2026-12-31 15:09:02,914 I (2637478) Application: << A相平均五十七点五皮库，
2026-12-31 15:09:04,822 I (2639378) Application: << B相平均七十一点八皮库，
2026-12-31 15:09:06,684 I (2641238) Application: << C相平均三百四十一点四皮库，预警阈值二百皮库，C相超过预警。
2026-12-31 15:09:11,241 I (2645798) StateMachine: State: speaking -> listening
2026-12-31 15:09:22,880 I (2657438) Application: >> 其他数据正常吗？
2026-12-31 15:09:22,894 I (2657448) StateMachine: State: listening -> speaking
2026-12-31 15:09:23,321 I (2657888) Application: << 其他数据都正常。
2026-12-31 15:09:24,738 I (2659288) Application: << A相和B相局放值都在正常范围内，气压、温度、
2026-12-31 15:09:28,483 I (2663038) Application: << 湿度、电气参数、断路器状态都没有异常。
2026-12-31 15:09:30,777 I (2665328) Application: Wake word detected: 你好百应 (state: 6)
2026-12-31 15:09:30,778 I (2665338) Application: Abort speaking
2026-12-31 15:09:30,784 I (2665338) StateMachine: State: speaking -> listening
2026-12-31 15:09:35,165 I (2669728) Application: >> 我说的是气压数据。
2026-12-31 15:09:35,181 I (2669728) StateMachine: State: listening -> speaking
2026-12-31 15:09:37,227 I (2671788) Application: << 气压数据正常，一点四四七巴绝对值，
2026-12-31 15:09:39,848 I (2674408) Application: << P20补偿压力一点四零二巴绝对值，
2026-12-31 15:09:42,241 I (2676798) Application: << 气体密度一点六七公斤每立方米，气压状态正常。
2026-12-31 15:09:45,609 I (2680168) StateMachine: State: speaking -> listening
2026-12-31 15:10:05,166 I (2699728) RmaUI: Business page expired; open RMA nameplate
2026-12-31 15:10:05,587 W (2700138) AudioService: Encode queue is full, dropping oldest frame (dropped 34 so far)
2026-12-31 15:10:05,811 I (2700368) StateMachine: State: listening -> speaking
2026-12-31 15:10:09,793 I (2704348) RmaUI: Nameplate local guide drained
2026-12-31 15:10:09,793 I (2704348) StateMachine: State: speaking -> listening
```

</details>

## 第四、第五轮 UDP 分析

两次断声都发生在云端回答中途。后续文字仍到达，直到自动打开铭牌才重新听到本地提示音。随后同一会话收到新的云端音频包，才报告序号跳变。**目前能定位到板端接收的下行音频序列存在长缺口，尚不能判定缺口产生在服务端、网络路径还是板端网络栈。** 第四轮第 10 问没有连续采到后续收包，第五轮第 13 问是用户主动打断，均不纳入以下计算。

### 两次缺口与现场听感的对照

| 观测或推算项 | 第四轮第 3 问 | 第五轮第 10 问 |
| --- | ---: | ---: |
| 最后听到的位置 | 近七天趋势 | 减少在该柜 |
| 进入 speaking | 14:51:06.126 | 15:06:45.157 |
| 首句正文 | 14:51:23.305 | 15:06:46.328 |
| 断声所在句的文案时间 | 14:51:33.237 | 15:07:20.519 |
| 退出 speaking | 14:51:59.513 | 15:07:33.711 |
| 回答状态总时长 | 53.387 秒 | 48.554 秒 |
| 首句正文至退出 speaking | 36.208 秒 | 47.383 秒 |
| 跳号告警时间 | 14:53:07.524 | 15:08:01.272 |
| 期望序号 → 实收序号 | 526 → 945 | 3372 → 3550 |
| 缺口（实收减期望） | 419 个序号 | 178 个序号 |
| 按 60 ms/包估算缺失时长 | 25.140 秒 | 10.680 秒 |
| 从退出时间倒推缺口起点 | 14:51:34.373 | 15:07:23.031 |
| 距进入 speaking | 28.247 秒 | 37.874 秒 |
| 距首句正文 | 11.068 秒 | 36.703 秒 |

倒推假设缺口连续覆盖本次回答尾部，每包一帧，且没有跨问答额外跳号。两次起点均落在用户指出的那句文案出现后、下一句出现前。这与听感相符，但文案时间、设备状态时间都不是扬声器实测时间。

**帧长交叉核对**：从各自会话第一问累计到故障问，逐问相加“首句正文至退出 speaking”的时间，排除工具等待、问答间隔和本地铭牌音。假设下行从序号 1 开始，以下一批实收序号减 1 估算累计包数（含缺口）。第四轮为 56.737 秒 ÷ 944 ≈ 60.10 ms/包，第五轮为 213.337 秒 ÷ 3549 ≈ 60.11 ms/包。两者支持采用默认 60 ms 估算，但不能替代握手实测，也不能证明服务端逐包发出。

### 为什么文字正常，跳号却到下一次才报告

1. [MQTT 消息处理](../../main/protocols/mqtt_protocol.cc#L116)和 [UDP 音频回调](../../main/protocols/mqtt_protocol.cc#L302)分开运行。文案到达仍会刷新协议活动时间，UI 根据 speaking 状态显示“回答中”。[协议超时](../../main/protocols/protocol.cc#L108)使用共用的 120 秒阈值，不能独立识别音频断流。
2. 当前构建使用 EspUdp。[接收循环](../../managed_components/78__esp-ml307/src/esp/esp_udp.cc#L112)按 [1000 ms](../../managed_components/78__esp-ml307/src/esp/esp_udp.h#L13) 轮询，遇到 EAGAIN 或 EWOULDBLOCK 直接继续。长时间没有数据可以不报错。只有下一包到来，才有新序号可比较。两次告警时间都不能当作断声起点。
3. [序号检查及更新](../../main/protocols/mqtt_protocol.cc#L333)先于应用层回调。解码队列满、播放队列被清空或扬声器静音，单独都无法解释接收序号跳变。现有逻辑遇到前向跳号会记录告警并继续处理新包，没有补回缺失语音。两次上行编码队列告警都晚于退出 speaking。

### 可能原因及反证

| 排查方向 | 支持线索 | 仍需验证 |
| --- | --- | --- |
| 服务端停发、跳号或转发中断 | 文案继续、音频序列有缺口，两条通道可独立工作 | 缺少服务端逐包发送记录，不能把序号差直接当作公网丢包数 |
| 长时间单向通信期间 UDP 映射或转发状态变化 | 默认自动监听模式下，[进入回答](../../main/application.cc#L1126)关闭常规语音处理，正常麦克风上行随之停止。代码有 MQTT 保活，未发现独立 UDP 心跳。两次均在恢复聆听后的下一批下行发现跳号 | 未记录最后一次实际上行、路由器映射或云端端点。第五轮有持续 79.078 秒、后续无跳号的回答，不能推定固定 30 秒超时 |
| ESP32 接收任务阻塞、调度延迟或缓冲不足 | UDP 接收任务优先级低，lwIP 邮箱满时可以直接丢弃新包 | 单次短暂积压难以解释连续约 11 或 25 秒的缺口。缺少任务运行间隔、内存分配失败和邮箱丢弃计数 |
| 知识库、页面定时器或误唤醒 | 长回答可能包含工具等待，业务页也有 30 秒定时器 | 第五轮第 10 问没有新的知识库调用。两次均在退出回答后才切铭牌，断声期间没有主动打断日志。没有证据表明这些动作是两次断声的共同触发条件 |

NAT 仅为候选机制。[RFC 4787 第 4.3 节](https://www.rfc-editor.org/rfc/rfc4787.html#section-4.3)允许设备对入站流量采用不同刷新策略，通常要求映射超时不短于两分钟，另有特定端口例外。现场网络行为尚未测量。

**板端接收能力**：本地构建配置中 Wi-Fi 静态/动态接收缓冲分别为 3/6，RX BA 窗口为 3，TCP/IP 邮箱为 16，UDP 接收邮箱为 6，未启用 LWIP_STATS 和 SO_RCVBUF。[udp_receive](../../managed_components/78__esp-ml307/src/esp/esp_udp.cc#L60) 优先级 1，低于 [Opus 编解码 2、音频播放 4、采集 8](../../main/audio/audio_service.cc#L127)。6 包约对应 360 ms 音频内容，实际填满时间取决于到包速度。ESP-IDF 6.1.0 的 `components/lwip/lwip/src/api/api_msg.c` 中，`recv_udp()` 分配 netbuf 失败或向邮箱投递失败都会释放数据。此处与应用的 20 包解码队列是两个不同环节。以上为本机源码与构建配置，未核对板上二进制哈希。

### 怎样进一步区分原因

1. 先不改固件。用同一块板、相同长问题在当前 Wi-Fi、手机热点和独立宽带交替复测。记录每组次数、回答时长、断声次数、跳号范围，保留相近时长的正常对照。换网后一次正常不足以锁定原因。
2. 断声后保持同一会话，再问一句短问题，连续监听到下一次下行或明确关闭通道。记录实际恢复的是本地提示还是云端回答。新会话会重置序号，不能跨会话计算缺口。
3. 如可获取服务端与接入点记录，按同一会话、时间和序号核对。先确认服务端是否发出缺口内的包，再查接入点是否收到并转发。若接入点可见而板端缺失，继续检查无线链路、板端驱动、lwIP 和接收任务。仅凭串口无法区分这些位置。
4. 若后续授权诊断固件，优先按秒汇总最后上行和下行时间、收发包数、首末序号、接收超时及任务最长调度间隔、lwIP 分配或投递失败、解码入队失败、队列峰值和输出写入结果。先采基线，再单独验证保活或缓存调整，避免同时改变多个变量。

## 后续复现记录方法

现场记录问题、最后听到的词、是否恢复及恢复位置。按时间对齐串口正文、状态、唤醒、UDP 序号、解码和写入错误，区分工具等待、本地铭牌提示和云端回答。如复现且日志仍无异常，后续可考虑按秒统计下行收包、入队失败、队列深度、解码成功、输出写入耗时和返回值。本轮未增加埋点。

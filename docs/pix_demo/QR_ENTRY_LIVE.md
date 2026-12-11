# 档案二维码入口烧录记录

日期：2026-12-09。用户指定入口 `http://106.15.190.13:8080/nameplate/pix/`，并明确授权烧录当前固件。该网页当日返回 HTTP 200，但页面是中文静态档案首页，不解析场景、版本、快照和语言参数；板端二维码仅编码原始入口，LCD 明示暂无数据联动。

- 固件：`build/xiaozhi.bin`，3,129,120 B，SHA-256 `07426D1A7442DF696D2AFC72CAA831C8CBAB96BB0AB9E3B0698CB831E517406E`。当前板型 ESP-IDF v6.1 构建通过。
- 设备：COM11，ESP32-S3 rev0.2，8 MB PSRAM，16 MB Flash。读回设备分区表确认 `ota_0` 为 `0x20000`、`0x3f0000`；`otadata` 序号 1、状态 2，指向活动槽 `ota_0`。
- 写前备份：完整 `ota_0` 读回至本地 `.tmp/pix-qr-flash-20261209/ota_0-before.bin`，4,128,768 B，SHA-256 `73E0E58993D2D9D2BBDEEC0B089008DD0C4A10882D6C0BA4AD3B54462906FB7A`。分区表与 `otadata` 备份在同一目录。
- 烧录：仅向 `0x20000` 写入应用镜像；esptool 报告 `Hash of data verified`，随后硬件复位。未写 NVS、`otadata`、分区表、assets 或 TF 卡。
- 启动：串口记录 `.tmp/pix-qr-flash-20261209/boot-after.log` 覆盖约 115 秒。TF 挂载成功、网络取得 IP；74.478 秒完成 `pix-demo-20261208-v1` 验包并报告 `Package ready`；74.608 秒首页查询完成，状态 `ok`、场景 `thermal`、快照 0。采集窗口未见 panic 或 backtrace。
- 主机验证：板端数据 21 项、UI 模型 9 项通过；50 张生产 LVGL 320×240 双语预览生成，二维码预览显示入口。未用主机预览替代实物屏幕与手机扫码验收。

待现场确认：LCD 档案页二维码实际可见且可由手机扫描，浏览器打开上述原始入口。动态场景及快照网页、HTTPS、完整手机端档案仍按后续阶段验收。

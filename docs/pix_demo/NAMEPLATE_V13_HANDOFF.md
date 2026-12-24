# PIX v13 铭牌交付

制造商为 `Schneider Electric`；删除序列号 `serial_number` 和外形尺寸
`dimensions_mm` 的字段、值和页面显示。其他铭牌参数保持不变。

## 文件

- 应用固件：`build/xiaozhi.bin`。
- 合并固件：`build/merged-binary.bin`，对应 `atk-dnesp32s3`、`esp32s3`、
  `zh-CN`、唤醒词 `wn9_nihaobaiying_tts2`。
- TF 数据目录：`dist/pix_demo_tf/pix_demo/versions/pix-demo-20261224-v13/`。
- 配套 Web 数据目录：`dist/pix_demo_web/versions/pix-demo-20261224-v13/`。

## 用户更新

1. 使用本次构建固件烧录 PIX。Flash 备用铭牌需要新固件才能更新。
2. 将完整 TF v13 目录复制到卡上的 `pix_demo/versions/` 下，保持目录名和所有文件完整，
   包括 `manifest.json`；无需格式化卡或删除旧版本。
3. 将卡上的 `pix_demo/CURRENT` 内容改为 `pix-demo-20261224-v13`，单独一行。
4. 重启检查数据版本与铭牌；在 TF 数据正常和 TF 数据不可用的 Flash 备用模式下，
   制造商都应为 `Schneider Electric`，查询结果都不应含序列号、外形尺寸。

扫码网站还需部署配套 Web 数据和 `ecs_web/app.mjs` 才能同步显示；本次未部署网站。
本次未连接实物验证，实际烧录、TF 复制和 LCD/语音验收由用户进行。

## 本次验证

- ESP-IDF v6.1.0 统一构建通过，应用固件及合并固件均已生成。
- TF/Web 数据包全量生成校验通过，51 项主机测试通过。
- `check_firmware.py` 确认完整的 1057 字节新版备用 JSON 已编入应用固件。
- Web 脚本语法检查和 `git diff --check` 通过。
- 应用固件 SHA-256：`d79d0446fbf16de7dcdc866b800b4c84676abc7dfba1d757c8028353dccc6e4f`。

# PIX v9 ECS 扫码网页：本地开发提示词

你在 `C:\job_docs\xiaozhi_ai\xiaozhi-esp32` 工作。用户将自行部署 ECS，因此请仅在项目的 `ecs_web/` 内开发、修改、测试和产出交付文件；不要登录、上传或改动 ECS，也不要修改固件和 TF 数据包。

目标入口保持 `/nameplate/pix/`。阅读本目录的 `PROMPT.md` 和 `DATA_CONTRACT.md`，以 `existing-index.html` 为线上页面视觉参考，直接使用 `web/versions/pix-demo-20261211-v9/` 及 `tools/rma_demo/snapshot.mjs`。原 v9 数据包不可改。无参默认 `thermal,k=0,zh-CN`，健康指数 98 与 T08 B 相断路器下触臂 61.0 °C、温升 37.1 K、动态阈值 48.3 °C、活动告警须并列出现。`normal,k=0` 为健康 98、T08 36.0 °C、无活动告警。支持明确报错的版本/场景/tick/语言/测点参数校验。

交付手机适配的首页、电子铭牌、运行监测、历史趋势、告警与诊断、报告摘要及媒体、维护记录、产品资料。所有事实从对应版本和场景读取；缺失资料显示“暂未提供”，不虚构 PDF、客户实测或现场实时采集。展示当前快照时间和历史统计来源。工程数据保持原始 provenance；观众界面不主动加 DEMO 标签。

完成后运行快照 golden vector 校验和本地页面测试，交付 `ecs_web/` 内的源码、测试、说明、仅含上线文件的压缩包及部署/回退指引。用户在 ECS 上自行部署与扫码验收。

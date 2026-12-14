# PIX v9 扫码网页交付

本目录包含本地开发成果和原始交接材料。手机网页入口为 `index.html`，使用相对路径，部署到 `/nameplate/pix/` 即可。无需数据库或构建步骤。

## 本地查看

在本目录运行 `node tests/dev-server.mjs`，打开 `http://127.0.0.1:8081/`。直接以 `file://` 打开无法使用 `fetch` 读取数据包。

## 文件

- `index.html`、`styles.css`、`home.css`、`app.mjs`、`data.mjs`、`home-assets.mjs`：网页源码。主页采用用户指定的 `Downloads/index.html` 样式，数值来自 v9 数据包。
- `assets/pix-cabinet.webp`：从用户指定主页提取的 PIX 柜体图片。
- `web/versions/pix-demo-20261211-v9/`：原样保留的 v9 数据包。
- `tools/pix_demo/snapshot.mjs`：确定性快照算法。
- `PROMPT.md`、`LOCAL_DEVELOPMENT_PROMPT.md`、`DATA_CONTRACT.md`、`existing-index.html`：开发交接资料；不要放进公网站点根目录。
- `pix_demo_ecs_handoff_v9.zip`：原始交接包，不含本次网页代码。
- `pix_v9_site_deploy.zip`：仅含网页上线所需文件；制作后核对压缩包清单。

## 页面数据映射

| 页面 | 数据文件 |
| --- | --- |
| 概览、监测 | `config/settings.json`、`config/schema.json`、`config/inventory.json`、场景 `baseline.json`；`snapshot.mjs` 计算所选 tick |
| 铭牌 | `config/device_info.json` |
| 历史 | 场景 `aggregates/thermal-{daily,weekly,monthly}.json` |
| 告警 | 场景 `events/alarm.jsonl`，与当前快照 `active_alarm_ids` 交集 |
| 报告 | 场景 `reports/report_summary.json`；`media_index.json` 指向 `media/` |
| 维护 | 场景 `events/maintenance.jsonl` |
| 产品资料 | `config/device_info.json` 的 `approved_documents`；当前为空 |

所有时间按 Asia/Shanghai 展示。历史统计来自 15 分钟采样，当前快照 tick 的 30 秒变化不会写入历史。

## ECS 手工部署与回退

先在 ECS 核对 Nginx/其他 Web 服务的实际站点目录和 `/nameplate/pix/` 映射。备份当前目录。在同级新建暂存目录，解压 `pix_v9_site_deploy.zip`，确认 `index.html` 与 `web/versions/.../manifest.json` 位于暂存目录根部。检查静态 MIME、权限与浏览器访问，再按服务器现有方式切换目录。回退时将映射切回备份目录。不要将本目录的交接资料、测试文件或原始交接 zip 整体复制到公网目录。

上线后核对固定二维码 URL、手机端、两场景、`k=2`、中英切换、非法参数、报告媒体链接。当前本地验证不能代替 ECS 和手机扫码验收。

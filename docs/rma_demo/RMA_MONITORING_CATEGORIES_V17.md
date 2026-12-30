# 监测方案类别清单 v17

数据版本：`rma-demo-20261230-v17-monitoring-categories`，取代 v16 配置清单。

## 返回字段与回答依据

按用户确认，六类方案的 `selection_status` 统一设为 `CONFIRMED`。删除 v16 新增的 `installation_status`、`installed_model`；同时从方案清单移除 `suggested_model`，让 `get_asset(section=solution)` 的模块数据只提供方案类别，不提供具体传感器或装置型号。不新增或更新小智 AI prompt。

测温模块示例：

```json
{
  "id": "thermal",
  "zh-CN": "测温监测",
  "en": "Temperature monitoring",
  "selection_status": "CONFIRMED",
  "online": true,
  "source": "DEMO"
}
```

六类名称：测温监测、环境监测、气压监测、断路器机械及线圈与储能、局部放电、保护及电气。配置介绍预期按这些类别概括，不逐项报装置型号。型号字段已从本轮方案清单数据中移除，最终语言措辞仍需实机验证。

“测温及动态温升”改为“测温监测”，不再在方案清单里宣称动态温升配置。原有温升值、预期温度、负载相关阈值及历史计算保持原样；本次不删除底层算法。`CONFIRMED` 表示用户确认本数据包的方案配置，不代表新增了现场硬件验证；数据仍保留来源标记。

## 生成与交付

仓库根目录 PowerShell，使用项目 `.venv`：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/generate_data.py --output dist
```

同名版本存在时，使用新的 `--output` 目录复现，生成器不覆盖已有版本。

- TF：`dist/rma_demo_tf/rma_demo/versions/rma-demo-20261230-v17-monitoring-categories/`
- Web：`dist/rma_demo_web/versions/rma-demo-20261230-v17-monitoring-categories/`
- TF 压缩包：`dist/RMA_TF_v17_monitoring_categories.zip`，内含版本目录及对应 `rma_demo/CURRENT`。

安装到实际 TF 卡时，先完整复制新版本目录，再替换 `CURRENT`，保留旧版本及其他文件。仅生成包不代表已经更新实卡。`rma_web/app.mjs` 的本地版本入口同步为 v17；固定二维码 URL 保留。

本次不修改固件 C++，二进制 schema 与算法标识不变，兼容固件读取新 TF 清单即可，无需为本次数据变更重新烧录。未更新云端 prompt、未发布网页、未操作实卡、未验证实机 LCD 和实际语音。

## 已执行验证

- 先用修改后的回归测试复现旧数据仍为 `UNVERIFIED`，再修复生成器并生成 v17。
- 生成器完成 TF/Web 完整性、历史、统计、事件、报告和快照校验；70 项 RMA 主机测试全部通过。
- 两个场景、中英文方案查询均返回六类、`CONFIRMED` 状态，并且没有型号及两个安装字段；测温名称为“测温监测”/“Temperature monitoring”。
- 16 组 Python/JS 完整快照一致，JS 语法及 `git diff --check` 通过；小智 AI prompt 无差异。
- 生产数据层主机探针确认方案响应不含具体型号和“动态温升”名称；压缩包清单与已验证数据一致，`CURRENT` 指向 v17。

TF 压缩包 SHA-256：`06F55A4B23999D6DE0E8B97DE4553CEB7560B7C3746787A512D7D4CBCCB7EAD2`。

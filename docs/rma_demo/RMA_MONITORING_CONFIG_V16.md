# 监测方案清单修正 v16

> 历史交付记录。当前清单以 `RMA_MONITORING_CATEGORIES_V17.md` 为准：只返回方案类别，移除型号及新增安装字段，`selection_status=CONFIRMED`，测温方案名称改为“测温监测”。

数据版本：`rma-demo-20261230-v16-monitoring-config`。

## 修正内容

`get_asset(section=solution)` 读取的 `config/inventory.json` 补齐气压模块，完整清单为测温及动态温升、环境监测、气压监测、断路器机械及线圈与储能、局部放电、保护及电气。气压方案参考型号为 ZMJ60R；通信事件的模块清单同步补齐 `gas`。

型号字段采用以下口径，不将方案能力当作实柜安装证明：

| 字段 | 含义 | 当前数据 |
| --- | --- | --- |
| `suggested_model` | 方案参考型号，保留原有字段名 | TH110-Y、CL110-Y、ZMJ60R、BMM_RM、PD100、P3 |
| `selection_status` | 选型核实状态 | `UNVERIFIED` |
| `installation_status` | 实柜安装核实状态 | `UNVERIFIED` |
| `installed_model` | 已核实的实际安装型号 | `null` |

`online=true` 是数据包中的演示在线状态，不证明实柜安装或现场接入。现有三相测温、C 相平均局放预警、健康指数、历史和铭牌数据逻辑保留；二进制 schema 和算法标识不变。

## 本地生成与交付

仓库根目录 PowerShell，使用项目 `.venv`：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/generate_data.py --output dist
```

生成器拒绝覆盖同名版本；复现时改用新的 `--output` 目录。

- TF：`dist/rma_demo_tf/rma_demo/versions/rma-demo-20261230-v16-monitoring-config/`
- Web：`dist/rma_demo_web/versions/rma-demo-20261230-v16-monitoring-config/`
- TF 压缩包：`dist/RMA_TF_v16_monitoring_config.zip`，内含 `rma_demo/versions/<版本>/` 及对应 `CURRENT`。

压缩包解压到 TF 卡根目录并合并 `rma_demo`；先复制完整版本目录，再替换 `CURRENT`，保留旧版本。使用工具安装时，替换以下示例中的实际卡盘符；本次未操作实卡：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/package_tools.py install --source dist/rma_demo_tf/rma_demo/versions/rma-demo-20261230-v16-monitoring-config --rma-root E:\rma_demo
& ./.venv/Scripts/python.exe tools/rma_demo/package_tools.py select --rma-root E:\rma_demo --version rma-demo-20261230-v16-monitoring-config --web dist/rma_demo_web/versions/rma-demo-20261230-v16-monitoring-config --web-pending
```

`--web-pending` 表示未发布网页。`rma_web/app.mjs` 的本地版本入口已同步；固定二维码 URL 保留。

## 生效条件与验证边界

按用户要求，不新增或更新小智 AI prompt；本轮此前新增的两条规则已撤回，也不需要同步这些规则到云端。数据包自身提供六类方案、参考型号及安装核实状态。

询问监测方案时，`get_asset(section=solution)` 读取当前 TF 包中的清单。旧包仍只有五类，需更新 TF 数据并选择 v16 才能返回六类方案。新增状态字段只表达安装信息尚未核实，不代表实际检测过设备；具体措辞仍取决于云端模型，数据层测试不能保证其回答方式。

本次仅更新数据生成源、本地版本入口、交付说明及测试，未修改固件 C++，不需要为本次配置清单变更重新构建或烧录。兼容固件通过 TF 读取新清单；Flash 备用快照仍保留原版本且不提供完整方案清单。实际语音、LCD 和云端回复需在更新 TF 后验证。

## 已执行验证

- 先以新增测试复现旧清单只有五类，再修复生成器并生成 v16。
- 生成器完成 TF/Web 完整性、历史、统计、事件、报告及快照校验。
- 重建生产 C++ 数据层主机探针，70 项 RMA 主机测试全部通过；包含两个场景、中英文的六类方案及安装状态回归测试。
- 16 组 Python/JS 完整快照一致，`node --check rma_web/app.mjs` 与 `git diff --check` 通过。
- 压缩包已检查 `CURRENT` 与六类清单，并用主机探针读取其中同源数据，返回 `status=ok`。

压缩包 SHA-256：`4C61CF56C4186D0B353BF6556E5D184A90D621FC9D0A1776315C8CE93564ABC8`。

本次未操作实卡、未烧录、未发布 Web、未更新云端智能体，未验证实机 LCD 和扬声器。

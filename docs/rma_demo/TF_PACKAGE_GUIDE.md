# RM AirSeT 版本化数据包交付、更新及回滚

当前待写入版本为 `rma-demo-20261218-v3`，生成包位于 `.tmp/rma-stage1-v3/rma_demo_tf/rma_demo/versions/rma-demo-20261218-v3`。本阶段只更改数据包目录和版本标识，设备编号、铭牌、模拟值及网页入口仍沿用 PIX。卡上已有的 v1/v2 属于另一套 RMA 数据，必须保留。

本阶段固件读取 `/sdcard/rma_demo`。已生成并校验新 TF/Web 包；烧录、板上读取及 ECS 同版本发布仍需单独验证。

## 交付前校验

在仓库根目录使用项目虚拟环境生成包，并运行 `DATA_CONTRACT.md` 的全量校验命令。保留整个版本目录、manifest 的外部 SHA-256、生成器源码、配置和测试记录。不编辑版本目录内的文件；任何修改都应生成新版本。

包兼容性由 `schema_version=1` 及受支持字段顺序决定，不只看 dataset_version。数据版本可以更新而固件的 Flash 备用快照保持旧版本；备用输出始终自报版本和 fallback 状态，不冒充新版本完整数据。

## 安全复制

实机操作前先确认板型、当前固件、TF 挂载和卡内容；关机后取卡，确认真实盘符和空闲空间。本固件板型已实现的 VFS 挂载路径为 `/sdcard`。本次在 Windows 上核对的卡盘符为 `E:\`，其 `rma_demo/CURRENT` 原指向 `rma-demo-20261217-v2`。

用 `package_tools.py install` 把已校验版本复制到 `rma_demo` 根目录。该工具不格式化、不挂载、不清理，不覆盖已有版本，也不生成 CURRENT：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/package_tools.py install --source .tmp/rma-stage1-v3/rma_demo_tf/rma_demo/versions/rma-demo-20261218-v3 --rma-root E:\rma_demo
```

保留卡内其他版本与文件。复制后再次校验 manifest，安全弹出，断电状态装卡。

## 选择活动版本与回滚

阶段 2 固件具备 schema 1 读取能力后，先确认 ECS 同版本已部署且可访问，再启用数据版本。`select` 必须提供同版本本地 Web 包并显式给出 `--ecs-confirmed`；此参数表示操作者已人工确认，工具不联系服务器、不验证实际公网部署。

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/package_tools.py select --rma-root E:\rma_demo --version rma-demo-20261218-v3 --web .tmp/rma-stage1-v3/rma_demo_web/versions/rma-demo-20261218-v3 --ecs-confirmed
```

工具验证两个包的配置、来源和共享文件哈希后，用独立 `CURRENT.pending` 写入 UTF-8/ASCII 版本号及换行，再替换 `CURRENT`。已有 pending 会拒绝继续，防止忽略一次中断操作。保留旧版后，对旧版本执行相同 select 命令即为回滚；Web 需保留旧版本，旧二维码才能继续使用。

文件替换不等于 FAT 断电事务保证。若复制/切换期间断电：不启用不完整目录，先重新校验；备份 CURRENT/pending，确认其中版本号及对应完整包，必要时移走中断的 pending 后重新选择旧的已校验版本。不要盲目删除目录、自动格式化或把损坏数据填零。新固件启动时必须再次验证版本及兼容性；该板端行为、断电和实卡回滚验证属于后续阶段。

Flash 最小备用快照已随固件链接；缺卡时选择备用、完整查询返回错误以及恢复卡后的重载机制已在阶段 2 源码实现并通过主机测试，仍待实机验收，不能用本地主机复制测试代替。

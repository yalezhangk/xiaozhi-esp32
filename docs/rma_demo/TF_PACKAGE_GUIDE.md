# RM AirSeT 版本化数据包交付、更新及回滚

当前待写入版本为 `rma-demo-20261218-v9-bmm-rm`，生成包位于 `dist/rma_demo_tf/rma_demo/versions/rma-demo-20261218-v9-bmm-rm`。断路器数据已按 BMM_RM 重建；旧 BM100 包保留在卡上，但新固件拒绝按 BMM_RM 解读旧版本。

本阶段固件读取 `/sdcard/rma_demo`。已生成并校验新 TF/Web 包；烧录、板上读取及 ECS 同版本发布仍需单独验证。

## 交付前校验

在仓库根目录使用项目虚拟环境生成包，并运行 `DATA_CONTRACT.md` 的全量校验命令。保留整个版本目录、manifest 的外部 SHA-256、生成器源码、配置和测试记录。不编辑版本目录内的文件；任何修改都应生成新版本。

包兼容性由受支持的 schema 哈希与 `demo-model-5-bmm-rm` 算法标识共同决定，不只看 dataset_version。备用输出始终自报版本和 fallback 状态，不冒充新版本完整数据。

## 安全复制

实机操作前先确认板型、当前固件、TF 挂载和卡内容；关机后取卡，确认真实盘符和空闲空间。本固件板型已实现的 VFS 挂载路径为 `/sdcard`。本次未检测到 TF 卡盘符；下文 `E:\` 只是命令示例，切换前须重新读取 `rma_demo/CURRENT`，避免使用过期记录。

用 `package_tools.py install` 把已校验版本复制到 `rma_demo` 根目录。该工具不格式化、不挂载、不清理，不覆盖已有版本，也不生成 CURRENT。下例盘符仅为占位，先确认实际盘符：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/package_tools.py install --source dist/rma_demo_tf/rma_demo/versions/rma-demo-20261218-v9-bmm-rm --rma-root E:\rma_demo
```

保留卡内其他版本与文件。复制后再次校验 manifest，安全弹出，断电状态装卡。

## 选择活动版本与回滚

本次用户要求先启用 TF 版本、网页稍后处理。`select` 仍校验同源本地 Web 包，用 `--web-pending` 明确记录网页未上线；二维码指向 `/nameplate/rma/`，目前不能据此宣称页面可访问。网页上线并验证后，常规选择可改用 `--ecs-confirmed`。

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/package_tools.py select --rma-root E:\rma_demo --version rma-demo-20261218-v9-bmm-rm --web dist/rma_demo_web/versions/rma-demo-20261218-v9-bmm-rm --web-pending
```

工具验证两个包的配置、来源和共享文件哈希后，用独立 `CURRENT.pending` 写入 UTF-8/ASCII 版本号及换行，再替换 `CURRENT`。已有 pending 会拒绝继续，防止忽略一次中断操作。保留旧版后，对旧版本执行相同 select 命令即为回滚；Web 需保留旧版本，旧二维码才能继续使用。

文件替换不等于 FAT 断电事务保证。若复制/切换期间断电：不启用不完整目录，先重新校验；备份 CURRENT/pending，确认其中版本号及对应完整包，必要时移走中断的 pending 后重新选择旧的已校验版本。不要盲目删除目录、自动格式化或把损坏数据填零。新固件启动时必须再次验证版本及兼容性；该板端行为、断电和实卡回滚验证属于后续阶段。

Flash 最小备用快照已随固件链接；缺卡时选择备用、完整查询返回错误以及恢复卡后的重载机制已在阶段 2 源码实现并通过主机测试，仍待实机验收，不能用本地主机复制测试代替。

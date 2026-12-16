# PIX 版本化数据包交付、更新及回滚

当前待写入版本为 `pix-demo-20261215-v10`，由 v9 的两场景数值生成，仅更新模块方案、统一铭牌及固定网页入口。本地包位于 `dist/pix_demo_tf/pix_demo/versions/pix-demo-20261215-v10`，对应固件备用快照已生成；实卡尚未复制或切换。2026-12-15 检查固定入口时，线上网页仍引用 `pix-demo-20261211-v9`，因此启用新版本前还需发布对应的 v10 Web 包并再次核对。不能仅凭 `--ecs-confirmed` 参数推断线上已更新。

已在电脑临时目录验证复制/切换/回滚，同源 C++ 的 schema 1 CURRENT 读取及失败回退已实现并通过主机测试；没有写入真实 TF 卡、烧录或发布 ECS。若板上仍是旧固件，它只读取 `/sdcard/pix_demo/phase0/t08.json`，不会自动获得新能力。实际使用须先完成授权烧录和实机验收。

## 交付前校验

在仓库根目录使用项目虚拟环境生成包，并运行 `DATA_CONTRACT.md` 的全量校验命令。保留整个版本目录、manifest 的外部 SHA-256、生成器源码、配置和测试记录。不编辑版本目录内的文件；任何修改都应生成新版本。

包兼容性由 `schema_version=1` 及受支持字段顺序决定，不只看 dataset_version。数据版本可以更新而固件的 Flash 备用快照保持旧版本；备用输出始终自报版本和 fallback 状态，不冒充新版本完整数据。

## 安全复制

实机操作前先确认板型、当前固件、TF 挂载和卡内容；关机后取卡，备份原卡内容，确认真实盘符和空闲空间。本固件板型已实现的 VFS 挂载路径为 `/sdcard`，电脑端盘符不能据此推断，本轮未枚举或访问卡盘符。

用 `package_tools.py install` 把已校验版本复制到用户明确指定的 `pix_demo` 根目录。该工具不格式化、不挂载、不清理，不覆盖已有版本，也不生成 CURRENT。以下是**本地主机演练**，不是实卡操作：

```powershell
& ./.venv/Scripts/python.exe tools/pix_demo/package_tools.py install --source dist/pix_demo_tf/pix_demo/versions/pix-demo-20261215-v10 --pix-root .tmp/pix-card/pix_demo
```

实卡交付时，将 `--pix-root` 换成核实后的实际卡中 `pix_demo` 目录；不要把命令直接指向未经确认的盘符。保留 `phase0/`、卡内其他文件及至少一个已验证旧版本，准备同版本备用卡。复制后再次校验 manifest，安全弹出，断电状态装卡。

## 选择活动版本与回滚

阶段 2 固件具备 schema 1 读取能力后，先确认 ECS 同版本已部署且可访问，再启用数据版本。`select` 必须提供同版本本地 Web 包并显式给出 `--ecs-confirmed`；此参数表示操作者已人工确认，工具不联系服务器、不验证实际公网部署。

```powershell
& ./.venv/Scripts/python.exe tools/pix_demo/package_tools.py select --pix-root .tmp/pix-card/pix_demo --version pix-demo-20261215-v10 --web dist/pix_demo_web/versions/pix-demo-20261215-v10 --ecs-confirmed
```

工具验证两个包的配置、来源和共享文件哈希后，用独立 `CURRENT.pending` 写入 UTF-8/ASCII 版本号及换行，再替换 `CURRENT`。已有 pending 会拒绝继续，防止忽略一次中断操作。保留旧版后，对旧版本执行相同 select 命令即为回滚；Web 需保留旧版本，旧二维码才能继续使用。

文件替换不等于 FAT 断电事务保证。若复制/切换期间断电：不启用不完整目录，先重新校验；备份 CURRENT/pending，确认其中版本号及对应完整包，必要时移走中断的 pending 后重新选择旧的已校验版本。不要盲目删除目录、自动格式化或把损坏数据填零。新固件启动时必须再次验证版本及兼容性；该板端行为、断电和实卡回滚验证属于后续阶段。

Flash 最小备用快照已随固件链接；缺卡时选择备用、完整查询返回错误以及恢复卡后的重载机制已在阶段 2 源码实现并通过主机测试，仍待实机验收，不能用本地主机复制测试代替。

# RM AirSeT 断路器柜电子铭牌

数据版本：`rma-demo-20261224-v14-nameplate`。参数依据用户提供的铭牌图片及后续确认；运行数据仍为演示生成值。v14 按用户更正将制造年月改为 `2026-01`，仅精确到月，不补造日期。

| 参数 | 值 |
| --- | --- |
| 型号 | RM AirSeT 断路器柜 |
| 英文描述 | Gas-Insulated Ring Main Unit |
| 制造年月 | 2026-01 |
| 额定电压 Ur | 12 kV |
| 额定电流 Ir | 630 A |
| 额定频率 | 50 Hz |
| 额定工频耐受电压（50Hz/1min） | 42/48 kV |
| 额定雷电冲击峰值耐受电压（1.2/50μs） | 75/85 kV |
| 短时短路开断电流 | 20 kA |
| 主开关和接地开关峰值关合电流 | 50 kA |
| 额定短时耐受电流 | 20 kA / 4 s |
| 额定峰值耐受电流 | 50 kA |
| 气体年泄漏率 | <=0.025% |
| 内部电弧等级 A-FLR | 20 kA / 1 s |
| 机械寿命 | 10000 次 |
| 额定电缆充电开断电流 | 25 A |
| 额定短路开断次数 | 30 次 |
| 制造商 | 施耐德电气 |
| 投运日期 | 2026-06-01 |
| 防护等级 | IP4X |

按用户确认删除 `serial_number`（出厂编号）和 `dimensions_mm`（外形尺寸）字段。设备内部标识 `RM AirSet-AH01` 仍用于查询和数据包关联。

`42/48`、`75/85` 保留原始双值，不推断各分项含义。短时耐受和内部电弧参数分别存储电流与持续时间，单位见上表。

数据源为 `tools/rma_demo/generate_data.py` 的 `device_info()`；TF、Web 的 `config/device_info.json` 及固件备用头文件由生成器同步生成。LCD 铭牌摘要读取同一组参数，完整参数在手机网页中展示。历史运行电流等模拟模型未在本次铭牌修订中重新标定。

生成和校验（目标版本目录必须尚不存在）：

```powershell
& ./.venv/Scripts/python.exe tools/rma_demo/generate_data.py --firmware-header main/boards/alientek/atk-dnesp32s3/rma_generated/rma_fallback.h
& ./.venv/Scripts/python.exe -m unittest discover -s tests/rma_demo -v
```

生成目录为 `dist/rma_demo_tf/rma_demo/versions/rma-demo-20261224-v14-nameplate`、`dist/rma_demo_web/versions/rma-demo-20261224-v14-nameplate`。生成包和本地构建不代表 TF 已安装、固件已烧录或网页已发布。

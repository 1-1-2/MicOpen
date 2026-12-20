# WinRT Wi-Fi Direct GC 诊断探针

这是“手机建组（GO）、Windows 作为客户端（GC）”方向的**诊断工具**，不是已接入产品的功能。用于验证 Windows WinRT 的 Wi-Fi Direct 系统配对能否对 Android 手机 GO 走标准 WPS（PBC / PIN），而不是使用 `WlanConnect` 的普通 WPA2-PSK profile。

## 安全边界

- **WinRT Wi-Fi Direct 没有公开的物理网卡选择 API。** 系统可能使用它枚举到的第一张 Wi-Fi 网卡。若本机同时有承载上网的 WLAN1 和用于直连的 WLAN2，必须先确认 WFD 服务绑定到 WLAN2，不能盲目配对。
- 探针默认拒绝执行 `list`/`pair`，必须显式传 `--allow-wfd`；它只操作选中的 AEP，不改 WLAN profile、不调用 WLAN1 配置命令。
- 只有传 `--unpair` 才会对选中的 AEP 执行一次 `UnpairAsync`，等待 3 秒并刷新对象。
- PIN 和口令不写入文件；`DisplayPin` 只显示在当前控制台。
- 不要在产品验收或正式界面中直接启用本工具；若实验成功，需要另立规格和产品集成评审。

## 依赖与运行

需要 Python 3.12 和 Python/WinRT 投影包：

```powershell
python -m pip install -r requirements.txt
python wps_probe.py self-test
```

`self-test` 只打印 selector 和配对方法，不打开 Wi-Fi Direct 发现，不进行配对。

先做只读枚举（**仅在确认 WFD 使用 WLAN2 后**）：

```powershell
python wps_probe.py list --allow-wfd --seconds 10
```

E1 实验（PBC-only）：

```powershell
python wps_probe.py pair --allow-wfd --name "<手机 AEP 名称>" --method pbc --seconds 10 --with-publisher --accept-delay 30
```

`--with-publisher` 会先启动非自主 GO 广告（legacy 关闭）再枚举 AEP；部分 Windows/WFD 状态只有先初始化该广告才会开始 AEP 发现。`--accept-delay 30` 在 Windows 收到 `ConfirmOnly` 后等待 30 秒再 `Accept`，给手机系统“连接邀请”留出确认时间，避免立即接受抢跑。无人值守测试不要默认用 `--auto-confirm`。

成功拿到 endpoint 后可加 `--hold-seconds 60`，保持 `WiFiDirectDevice` 句柄 60 秒并周期打印 `HOLD status=... endpoints=...`，用于验证持续连接和数据面；不加该参数时探针退出会释放连接。**产品集成必须由保持存活的连接对象持有该句柄。**

E2 实验（仅 E1 失败后）：

```powershell
python wps_probe.py pair --allow-wfd --name "<手机 AEP 名称>" --method providepin --seconds 10
python wps_probe.py pair --allow-wfd --name "<手机 AEP 名称>" --method displaypin --seconds 10
```

配对参数：`GroupOwnerIntent=1`、`PreferredPairingProcedure=Invitation`、只放一个配置方法。默认在 Windows 的 `ConfirmOnly`/`DisplayPin` 回调里等待用户按 Enter，而不是立即接受；`--auto-confirm` 仅用于 E1b 的时序对照。

成功会依次打印：`PairAsync status=Paired`（或 `AlreadyPaired`）、`FromIdAsync result=device`、`ConnectionStatus=Connected`、`Endpoint local=... remote=...`。这只证明配对和端点，不代表音频数据面已经验收。

# 无线直连（Wi-Fi Direct）说明

[← 连接指南](TRANSPORTS.md) · [故障排查](TROUBLESHOOTING.md)

本项目的无线直连主路径是 **手机建组、电脑加入**：手机充当 Wi-Fi Direct 组主（Group Owner，GO），Windows 电脑作为客户端（Group Client，GC）加入这个直连组，然后沿用与其他方式相同的 TCP 控制与音频会话。全程不创建普通 SoftAP、不输入 IP 地址。

## 架构角色

| 层 | Windows | Android |
|---|---|---|
| Wi-Fi Direct 角色 | 客户端（GC），加入手机组 | 组主（GO），创建并维护组 |
| 入口模块 | `miclink-direct.dll`（C++/WinRT `WiFiDirectDevice` API），随主程序加载 | Android `WifiP2pManager` / 前台服务 |
| 地址来源 | 加入成功后从系统端点对 `GetConnectionEndpointPairs` 读取本机与对端 IPv4 | 从组接口读取本机实际 IPv4，等待地址就绪 |
| 音频与控制 | 主动连接手机控制端口（默认 `8125`）的 TCP 客户端，接收 UDP 音频 | TCP 控制服务端、Opus 编码并通过 UDP 发送音频 |

`miclink-direct.dll` 只负责直连设备搜索、系统配对/连接、端点与生命周期，不包含音频依赖。缺少该 DLL 时 Wi-Fi、USB 和蓝牙不受影响；无线直连必须让 `miclink-direct.dll` 与 `womic.exe` 同目录（不能混用旧 ABI 版本，升级时整包替换）。

## 准备与频段选择

1. **电脑无线网卡**：加入 Wi-Fi Direct 组需要一块支持 Wi-Fi Direct 的无线网卡。电脑同时开着多张无线网卡时（例如内置 Intel 网卡 + USB 无线网卡），建议用支持 2.4GHz 直连的网卡加入。
2. **2.4GHz 频段**：手机优先请求在 **2.4GHz** 建组。手机「等待电脑」页会显示真实建组频段；如果系统回退到手机当前 Wi-Fi 所在频段且为 5GHz，页面会提示网卡频段匹配注意事项（电脑端通常仍可用 2.4GHz 网卡加入直连，因为 Wi-Fi Direct 组频率与 STA 频率由系统协商）。
3. **手机权限**：Android 13 及以上需要「附近的 Wi-Fi 设备」权限；部分旧系统还需要定位权限及定位开关才能搜到直连设备。
4. **周期发现策略**：手机在等待连接阶段保持可发现；电脑连上并开始推流后，手机会停止组主周期发现，避免周期性离信道扫描打断音频；连接断开后恢复必要发现。

## 连接方式一：WPS 免口令配对（推荐）

1. 手机选择「无线直连」，点「开始采集」，停留在「等待电脑」页面。
2. 电脑 `womic.exe` 顶部选「无线直连」，点 **「WPS 配对（免口令）」**。
3. 在「选择直连手机」窗口中点选手机名称（或选中后点确认按钮）。窗口底部状态文字会实时提示当前阶段。
4. 手机弹出连接/信任邀请时，点 **「连接」** 确认。两端确认完成后自动完成配对、建立直连链路和音频握手。

Windows 端实现要点：

- 使用 WinRT `WiFiDirectConnectionParameters`（首选 `Invitation` 流程、`PushButton` 配置方式、`GroupOwnerIntent` 设置）发起自定义配对。
- `ConfirmOnly` 回调在配对事件线程立即提交 `Accept()`，无需固定长睡眠；收到其它 PIN 类配对请求时窗口会给出对应输入或提示。
- 已存在有效配对记录时，先复用现有凭据重连（带有限时间内的重试）；失败后再走解除旧配对并重新配对的流程。
- 成功配对建立直连会话前会停止本机 Wi-Fi Direct 广播（publisher），避免本机广播与手机组主在配对过程中角色竞争；创建旧配对清理时保留必要的系统条件。

> [!NOTE]
> 手机端出现的「连接邀请 — 是否信任 …」系统对话框，有时是电脑系统直连配对缓存或较早的邀请触发的。**配对期间请核对当前正在进行的这次配对再点「连接」**；如果反复出现非本次发起的邀请弹窗，取消多余弹窗、重新搜索后重试通常更顺畅。

## 连接方式二：使用组名与口令加入（备用）

当系统 WPS 配对或旧配对记录状态异常时，口令加入不依赖系统配对记录：

1. 手机「等待电脑」页面保持显示，读取手机显示的组名（SSID）和口令（passphrase）。
2. 电脑顶部选「无线直连」，展开 **「使用组名与口令加入（备用）」**。
3. 填入「手机组名」与「口令」，在 **「用哪块无线网卡加入」** 中选择电脑的无线网卡，点击加入。
4. Windows 会把这组凭据作为 Wi-Fi 配置文件连接手机组，获得 IPv4 地址后自动进入音频握手。程序只回滚自己创建的临时直连配置，不清空系统其他 Wi-Fi 配置，也不重置无线网卡。

## 常见系统边界

- **电脑建组、手机加入**（反方向）受 Windows 系统配对与热点限制影响，不作为日常主推路径；界面与 CLI 以“手机建组、电脑加入”为主。
- **Windows 配对事务繁忙或状态残留**：系统配对服务偶尔会报告“已有配对操作正在进行”或本地权限拒绝（详见 [故障排查指南](TROUBLESHOOTING.md#无线直连配对类)）。这类拒绝常发生在本机预检查阶段，手机根本没收到邀请；稍后重试或重启本机无线服务/客户端可恢复。
- **网卡选择**：WPS 由 Windows 选择直连接口；口令加入由你在界面上显式选择加入网卡。若机器插着 USB 无线网卡且其驱动不支持系统 WPS/EAP-WPS，WPS 可能因接口选择失败，改用手动口令加入指定网卡通常更可控。
- 直连实现仅使用公开 API，不使用 Wi-Fi Direct Services 弃用接口或隐藏系统设置组件。

## 参考

- [Android Wi-Fi Direct 开发文档](https://developer.android.com/develop/connectivity/wifi/wifi-direct)
- [WinRT WiFiDirectConnectionParameters](https://learn.microsoft.com/en-us/uwp/api/windows.devices.wifidirect.wifidirectconnectionparameters)
- [WiFiDirectPairingProcedure 枚举](https://learn.microsoft.com/en-us/uwp/api/windows.devices.wifidirect.wifidirectpairingprocedure)

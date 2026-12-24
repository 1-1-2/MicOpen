<div align="center">

# 🎙️ MicLink Open

**Turn an Android phone into a wireless microphone for a Windows PC.**

**English** · [简体中文](README.md)

</div>

MicLink Open is an independently maintained pair of open-source clients: the Android app captures audio and encodes it with Opus, and the Windows client receives, decodes and feeds a **WO Mic virtual microphone** on the PC. This project is not affiliated with WO Mic; the virtual audio driver is maintained and licensed separately by its vendor.

```text
Android phone (MicLink capture app)
  ├─ Wi-Fi / phone hotspot (LAN IP)
  ├─ Wi-Fi Direct (phone creates group, PC joins; WPS push-button pairing)
  ├─ Bluetooth (system-paired RFCOMM)
  └─ USB cable (ADB forwarding)
        ▼
Windows PC (womic.exe)
  ├─ Opus decode / jitter buffer -> WO Mic virtual microphone
  └─ Local monitor sidetone (off by default, independent device/volume/DSP)
```

## What it does and does not do

- **Four transport methods**: Wi-Fi (including phone hotspot), Wi-Fi Direct, Bluetooth, and USB sharing one control/session model.
- **Passwordless Wi-Fi Direct (WPS)**: pair via WPS push-button confirmation, or join manually with the SSID and passphrase shown on the phone.
- **Observable audio path**: local gain and local mute, level meter and packet statistics, an independent local-monitor sidetone, copyable Windows diagnostics and Android runtime logs.
- **Boundaries**: USB and Bluetooth use MicLink's own stream framing, so pair this project's two clients together. PC-as-Group-Owner (phone joins PC) is limited by Windows pairing behavior and is not the primary path. SpeexDSP AEC in the monitor is experimental and room-dependent.

## 🚀 Three steps to start

### 1. Install a compatible WO Mic driver on Windows

This client feeds WO Mic's virtual audio driver; the verified baseline is the 2022 driver (`2.1.0.0`). **This source repository does not bundle third-party commercial driver binaries**, so obtain and install the driver in either way:

- **Option A — Use the official installer (recommended for most users)**
  Download the official Windows client installer from the [WO Mic website](https://wolicheng.com/womic/) and run its setup wizard to install the virtual microphone driver (reboot if the wizard asks). After that, just run `womic.exe`.
- **Option B — Supply driver files yourself from a directory**
  If you already obtained matching 2022 driver triplets (`.inf` + `.sys` + `.cat`; x64 uses `womic_1.*`, x86 uses `womic.*`, ARM64 uses `womic_2.*`), place them in a **`driver/` subfolder next to the client executables** (or any folder you choose). Then run from an elevated terminal:

  ```text
  womic-drvinst.exe /driver-pack "<driver-dir>" /install
  ```

  Or let the main client invoke it with one UAC prompt:

  ```text
  womic.exe --driver-pack "<driver-dir>" --install-driver
  ```

  If you have a pre-built installer that already embeds a driver pack, run `womic-drvinst.exe /install` as administrator (or double-click and choose menu item `1`). A clean build from this repository creates an **empty-pack** installer by default; in that case pass your own folder with `/driver-pack`.

### 2. Install the Android app

Requires **Android 8.0 (API 26) or newer**. Install the APK, open MicLink and grant microphone permission (and nearby-Wi-Fi / Bluetooth permissions when prompted for those transports).

### 3. Connect (phone starts waiting first, then PC connects)

| Method | Android | Windows |
|---|---|---|
| 📶 **Wi-Fi / phone hotspot** | Put both devices on the same LAN (or join the phone hotspot). Choose **Wi-Fi**, tap **Start capture**, and note the shown IP and port (default `8125`). | Select **Wi-Fi**, enter IP and port, click **Connect**. |
| 📡 **Wi-Fi Direct — WPS (recommended)** | Choose **Wi-Fi Direct** and start capture. The phone forms a group and shows the waiting screen. | Select **无线直连** (**Wi-Fi Direct**) and click **WPS 配对（免口令）** (**WPS pairing, no password**), pick your phone in the list, and confirm **连接 / Connect** on the phone. |
| 📡 **Wi-Fi Direct — manual passphrase** | Keep the waiting screen open and read SSID/passphrase/band info. | Under **无线直连**, expand **使用组名与口令加入（备用）** (**join with SSID and passphrase**), enter SSID, passphrase and a suitable Wi-Fi adapter, then join. |
| 🔵 **Bluetooth** | Pair with the PC in Android system settings first, choose **Bluetooth** in the app and start. | Select **Bluetooth**, pick the paired phone and connect. |
| 🔌 **USB** | Enable USB debugging, authorize this PC, choose **USB** in the app and start. | Have Google Platform-Tools `adb.exe` on `PATH` or beside `womic.exe`, select **USB** and connect. |

> **Tip:** A 2.4 GHz Wi-Fi adapter on the PC is the most reliable radio for Wi-Fi Direct. The phone displays its actual group band and matching hints, and stops periodic Group-Owner discovery once the PC connects to reduce channel-hopping audio glitches.

Once connected, select **WO Mic** as the input device in your meeting or recording software.

## 🎚️ Everyday behavior

- **Local mute and gain:** PC local mute silences both the virtual microphone and local monitor output (the meter still shows the phone's incoming signal). Local gain applies to both paths.
- **Buffer modes:** `26 / 60 / 120 ms` with **120 ms** default. Incoming bursts are absorbed by a user-space jitter queue and written smoothly to the driver with backpressure accounting (`WriteFile`), avoiding truncated frames and crackles.
- **Local monitor:** Off by default. Choose the output device, monitor volume and optional Ring Out notch suppression or experimental SpeexDSP AEC in the Monitor Lab. Processing applies only to the sidetone copy and never writes back to the virtual microphone. Monitor audio is fed independently of whether any app is reading the virtual microphone, while still respecting local mute and gain.
- **Troubleshooting:** See [Troubleshooting guide (中文)](docs/TROUBLESHOOTING.md) and [Windows client README](client/README.md).

## 📦 Repository layout

| Path | Purpose |
|---|---|
| `android/` | Android capture app (Kotlin/Compose, JNI Opus, unit tests and integration helpers) |
| `client/` | Windows receiver (native C/C++, decoder, UI, monitor and driver management) |
| `client/direct/` | Windows Wi-Fi Direct adapter DLL (C++/WinRT) |
| `client/monitor/` | Monitor DSP modules, host tests and licensing notes |
| `client/tools/` | Build, driver packaging, PE checks and offline architecture tests |
| `docs/` | Usage, build, troubleshooting, protocol and development documents |
| `site/` | Project webpage and UI illustrations (screenshot IPs/device names are demo data) |
| `.github/` | CI workflows and build/test automation |

## 🛠️ Build from source

- **Android:** JDK 17, Android SDK `37.0`, NDK and CMake `3.22.1`. Run `bash .github/scripts/fetch-opus.sh`, then in `android/` run `./gradlew :core:test :app:testDebugUnitTest :app:assembleDebug :app:assembleRelease` (`gradlew.bat` on Windows).
- **Windows x64:** Use MinGW-w64 POSIX cross-compilation on Linux/WSL2 (`bash client/tools/build_opus.sh && bash client/build.sh && bash client/monitor/build.sh`), or portable Zig verification on Windows (`client/tools/verify_architecture.ps1`). Build the Wi-Fi Direct DLL on Windows with Visual Studio C++ (`client/direct/build.ps1`).

Details on toolchains, embedded driver packs and signing variables are in [BUILD.md](docs/BUILD.md).

> [!IMPORTANT]
> **Windows SmartScreen:** Unsigned open-source executables may trigger Windows reputation warnings. Verify download sources and SHA-256 checksums, review or build from source if needed, and do not disable Windows security protections.

## 🤝 Licenses and acknowledgements

MicLink Open's original code is licensed under the [MIT License](LICENSE). Third-party components retain their own licenses. **The monitor combination containing Ring Out is distributed under GPL-3.0-or-later**; see [TEST-LICENSE.md](client/monitor/TEST-LICENSE.md) and [NOTICE.md](NOTICE.md) when redistributing Windows packages. WO Mic drivers remain proprietary software owned by Wolicheng Tech; supporting user-supplied driver folders does not grant redistribution rights.

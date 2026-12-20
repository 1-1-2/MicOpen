#!/usr/bin/env python3
"""Diagnostic WinRT Wi-Fi Direct GC probe (phone GO -> Windows GC).

Requires the Python WinRT projection packages listed in requirements.txt.
This is a diagnostic only: it never changes WLAN profiles, WLAN1, or system
pairing state unless --unpair is explicitly passed for the selected AEP.
WinRT Wi-Fi Direct has no public adapter-selection API; --allow-wfd is
required so the operator acknowledges that WLAN1 must not be selected.
"""
from __future__ import annotations

import argparse
import asyncio
import ctypes
import sys
import threading
import time

from winrt.windows.devices import enumeration as de
from winrt.windows.devices import wifidirect as wd

AEP_PROPERTIES = [
    "System.Devices.Aep.CanPair",
    "System.Devices.Aep.IsPaired",
    "System.Devices.Aep.IsPresent",
]


def _prop(info: de.DeviceInformation, key: str):
    try:
        return info.properties.get(key)
    except Exception:
        return None


def _text(info: de.DeviceInformation, key: str) -> str:
    value = _prop(info, key)
    return "" if value is None else str(value)


def check_wfd_capability() -> None:
    """Nearby's constructor opens and closes a WFD handle before AEP discovery."""
    try:
        from ctypes import wintypes

        wlanapi = ctypes.WinDLL("wlanapi.dll")
        wlanapi.WFDOpenHandle.argtypes = [
            wintypes.DWORD,
            ctypes.POINTER(wintypes.DWORD),
            ctypes.POINTER(ctypes.c_void_p),
        ]
        wlanapi.WFDOpenHandle.restype = wintypes.DWORD
        wlanapi.WFDCloseHandle.argtypes = [ctypes.c_void_p]
        wlanapi.WFDCloseHandle.restype = wintypes.DWORD
        handle = ctypes.c_void_p()
        negotiated = wintypes.DWORD(0)
        result = wlanapi.WFDOpenHandle(1, ctypes.byref(negotiated), ctypes.byref(handle))
        print(
            "WFDOpenHandle result=%s negotiated=%s handle=%s"
            % (result, negotiated.value, bool(handle.value)),
            flush=True,
        )
        if result == 0:
            print("WFD handle kept open for the duration of discovery", flush=True)
    except Exception as exc:
        print("WFD capability check failed: %s" % exc, flush=True)


def print_device(info: de.DeviceInformation) -> None:
    print(
        "  Name=%s | Id=%s | IsPaired=%s | CanPair=%s | IsPresent=%s | Address=%s"
        % (
            info.name,
            info.id,
            _text(info, "System.Devices.Aep.IsPaired"),
            _text(info, "System.Devices.Aep.CanPair"),
            _text(info, "System.Devices.Aep.IsPresent"),
            _text(info, "System.Devices.Aep.DeviceAddress"),
        ),
        flush=True,
    )


async def start_publisher():
    """Initialize WFD like the previous Windows probe did (advertise before discover).

    This is non-autonomous and legacy is off.  It is kept alive only while the
    caller needs it; the WPS pairing path remains the Windows GC.
    """
    publisher = wd.WiFiDirectAdvertisementPublisher()
    publisher.advertisement.is_autonomous_group_owner_enabled = False
    publisher.advertisement.legacy_settings.is_enabled = False
    publisher.advertisement.listen_state_discoverability = (
        wd.WiFiDirectAdvertisementListenStateDiscoverability.NORMAL
    )
    status_events: list[tuple[str, str]] = []

    def on_status_changed(_sender, event_args):
        status_events.append((str(event_args.status), str(event_args.error)))
        print(
            "WFD publisher status changed status=%s error=%s"
            % (event_args.status, event_args.error),
            flush=True,
        )

    publisher.add_status_changed(on_status_changed)
    publisher.start()
    deadline = time.monotonic() + 5.0
    while publisher.status != wd.WiFiDirectAdvertisementPublisherStatus.STARTED:
        if publisher.status == wd.WiFiDirectAdvertisementPublisherStatus.ABORTED:
            detail = status_events[-1] if status_events else ("unknown", "unknown")
            try:
                publisher.stop()
            except Exception:
                pass
            raise RuntimeError(
                "WiFiDirectAdvertisementPublisher aborted status=%s error=%s" % detail
            )
        if time.monotonic() >= deadline:
            raise RuntimeError("WiFiDirectAdvertisementPublisher start timeout")
        await asyncio.sleep(0.1)
    print("WFD publisher started (non-autonomous GO, legacy off)", flush=True)
    return publisher


async def discover(seconds: int, with_publisher: bool = False) -> list[de.DeviceInformation]:
    devices: dict[str, de.DeviceInformation] = {}
    lock = threading.Lock()
    check_wfd_capability()
    publisher = await start_publisher() if with_publisher else None
    selector = wd.WiFiDirectDevice.get_device_selector(
        wd.WiFiDirectDeviceSelectorType.ASSOCIATION_ENDPOINT
    )
    watcher = de.DeviceInformation.create_watcher(selector, AEP_PROPERTIES)

    def on_added(_sender, info):
        with lock:
            devices[info.id] = info

    def on_updated(_sender, update):
        with lock:
            existing = devices.get(update.id)
            if existing is not None:
                existing.update(update)

    def on_removed(_sender, update):
        with lock:
            devices.pop(update.id, None)

    def on_enumeration_completed(_sender, _args):
        print("EnumerationCompleted status=%s count=%d" % (watcher.status, len(devices)), flush=True)

    def on_stopped(_sender, _args):
        print("DeviceWatcher stopped status=%s count=%d" % (watcher.status, len(devices)), flush=True)

    try:
        watcher.add_added(on_added)
        watcher.add_updated(on_updated)
        watcher.add_removed(on_removed)
        watcher.add_enumeration_completed(on_enumeration_completed)
        watcher.add_stopped(on_stopped)
        watcher.start()
        print("AEP watcher started for %ds... status=%s" % (seconds, watcher.status), flush=True)
        await asyncio.sleep(seconds)
        print("Before stop status=%s count=%d" % (watcher.status, len(devices)), flush=True)
        watcher.stop()
        await asyncio.sleep(0.5)
        print("After stop status=%s count=%d" % (watcher.status, len(devices)), flush=True)
    finally:
        if publisher is not None:
            publisher.stop()
            print("WFD publisher stopped", flush=True)
    with lock:
        return list(devices.values())


async def find_all(with_publisher: bool = False) -> int:
    check_wfd_capability()
    publisher = await start_publisher() if with_publisher else None
    selector = wd.WiFiDirectDevice.get_device_selector(
        wd.WiFiDirectDeviceSelectorType.ASSOCIATION_ENDPOINT
    )
    try:
        devices = await de.DeviceInformation.find_all_async(selector, AEP_PROPERTIES)
    finally:
        if publisher is not None:
            publisher.stop()
            print("WFD publisher stopped", flush=True)
    items = list(devices)
    print("FindAllAsync returned %d AEP(s):" % len(items), flush=True)
    for info in sorted(items, key=lambda d: d.name.lower()):
        print_device(info)
    return 0


def self_test() -> int:
    selector = wd.WiFiDirectDevice.get_device_selector(
        wd.WiFiDirectDeviceSelectorType.ASSOCIATION_ENDPOINT
    )
    params = wd.WiFiDirectConnectionParameters()
    params.group_owner_intent = 1
    params.preferred_pairing_procedure = wd.WiFiDirectPairingProcedure.INVITATION
    params.preference_ordered_configuration_methods.append(
        wd.WiFiDirectConfigurationMethod.PUSH_BUTTON
    )
    print("selector=" + selector)
    print("gc_intent=1 procedure=Invitation")
    for method in (
        wd.WiFiDirectConfigurationMethod.PUSH_BUTTON,
        wd.WiFiDirectConfigurationMethod.PROVIDE_PIN,
        wd.WiFiDirectConfigurationMethod.DISPLAY_PIN,
    ):
        print(
            "%s kinds=%s"
            % (method, wd.WiFiDirectConnectionParameters.get_device_pairing_kinds(method))
        )
    print("SELF-TEST OK (no WFD discovery or pairing performed)")
    return 0


def _read_pin_masked() -> str:
    try:
        import msvcrt

        chars: list[str] = []
        while True:
            ch = msvcrt.getwch()
            if ch in ("\r", "\n"):
                print()
                break
            if ch == "\b":
                if chars:
                    chars.pop()
                continue
            if ch.isprintable():
                chars.append(ch)
        return "".join(chars)
    except Exception:
        return input()


async def _pair_device(args) -> int:
    if not args.method:
        print("--method is required (pbc|providepin|displaypin)")
        return 1
    if not args.name and not args.id:
        print("--name or --id is required")
        return 1
    if args.method == "pbc":
        method = wd.WiFiDirectConfigurationMethod.PUSH_BUTTON
    elif args.method == "providepin":
        method = wd.WiFiDirectConfigurationMethod.PROVIDE_PIN
    elif args.method == "displaypin":
        method = wd.WiFiDirectConfigurationMethod.DISPLAY_PIN
    else:
        print("Unsupported --method: " + args.method)
        return 1

    print(
        "SAFETY: WinRT WFD has no adapter-selection API; confirm the WFD service is bound to WLAN2 and WLAN1 is not used."
    )
    devices = await discover(args.seconds)
    target = None
    if args.id:
        target = next((d for d in devices if d.id.lower() == args.id.lower()), None)
    else:
        matches = [d for d in devices if d.name.lower() == args.name.lower()]
        if len(matches) > 1:
            print("More than one AEP has that name; pass --id:")
            for info in matches:
                print_device(info)
            return 3
        if len(matches) == 1:
            target = matches[0]

    if target is None:
        print("Target AEP not found. Nearby AEPs:")
        for info in sorted(devices, key=lambda d: d.name.lower()):
            print_device(info)
        return 3

    print("Selected:")
    print_device(target)
    print("Pairing.IsPaired=%s" % target.pairing.is_paired)

    is_paired = _prop(target, "System.Devices.Aep.IsPaired") is True or target.pairing.is_paired
    if is_paired:
        if not args.unpair:
            print(
                "Target AEP is already paired. Pass --unpair to clear only this AEP before retrying."
            )
            return 3
        print("UnpairAsync for selected AEP only...")
        unpair = await target.pairing.unpair_async()
        print("UnpairAsync status=%s" % unpair.status)
        await asyncio.sleep(3)
        target = await de.DeviceInformation.create_from_id_async(
            target.id, AEP_PROPERTIES, de.DeviceInformationKind.ASSOCIATION_ENDPOINT
        )
        print("Refreshed selected AEP:")
        print_device(target)

    params = wd.WiFiDirectConnectionParameters()
    params.group_owner_intent = 1
    params.preferred_pairing_procedure = wd.WiFiDirectPairingProcedure.INVITATION
    params.preference_ordered_configuration_methods.append(method)
    kinds = wd.WiFiDirectConnectionParameters.get_device_pairing_kinds(method)
    print(
        "Pairing parameters: intent=%s procedure=%s method=%s kinds=%s"
        % (
            params.group_owner_intent,
            params.preferred_pairing_procedure,
            method,
            kinds,
        )
    )

    def on_pairing_requested(_sender, event_args):
        kind = event_args.pairing_kind
        print("PairingRequested kind=%s" % kind, flush=True)
        deferral = event_args.get_deferral()
        try:
            if kind == de.DevicePairingKinds.CONFIRM_ONLY:
                if not args.auto_confirm:
                    if args.accept_delay > 0:
                        print(
                            "Waiting %.1fs before Accept on the Windows side..."
                            % args.accept_delay,
                            flush=True,
                        )
                        time.sleep(args.accept_delay)
                    else:
                        print(
                            "Press Enter to Accept on the Windows side, then accept on the phone if prompted...",
                            flush=True,
                        )
                        input()
                event_args.accept()
            elif kind == de.DevicePairingKinds.DISPLAY_PIN:
                print(
                    "PIN shown by Windows (enter it on the phone): %s" % event_args.pin,
                    flush=True,
                )
                if not args.auto_confirm:
                    print("Press Enter after the phone accepts the PIN...", flush=True)
                    input()
                event_args.accept()
            elif kind == de.DevicePairingKinds.PROVIDE_PIN:
                print("Enter the PIN shown on the phone: ", end="", flush=True)
                event_args.accept_with_pin(_read_pin_masked())
            else:
                print("Unhandled pairing kind: %s" % kind, flush=True)
                event_args.accept()
        except Exception as exc:  # keep the diagnostic output honest
            print("PairingRequested error: %s" % exc, flush=True)
        finally:
            deferral.complete()

    custom = target.pairing.custom
    token = custom.add_pairing_requested(on_pairing_requested)
    started = time.monotonic()
    try:
        result = await custom.pair_async(
            kinds, de.DevicePairingProtectionLevel.DEFAULT, params
        )
    finally:
        custom.remove_pairing_requested(token)
    elapsed_ms = int((time.monotonic() - started) * 1000)
    print("PairAsync status=%s elapsedMs=%d" % (result.status, elapsed_ms))
    if result.status not in (
        de.DevicePairingResultStatus.PAIRED,
        de.DevicePairingResultStatus.ALREADY_PAIRED,
    ):
        return 4

    open_started = time.monotonic()
    device = await wd.WiFiDirectDevice.from_id_async(target.id)
    open_ms = int((time.monotonic() - open_started) * 1000)
    print(
        "FromIdAsync result=%s elapsedMs=%d"
        % ("null" if device is None else "device", open_ms)
    )
    if device is None:
        return 5
    print("ConnectionStatus=%s" % device.connection_status)
    for _ in range(20):
        endpoints = list(device.get_connection_endpoint_pairs())
        if endpoints:
            print("ConnectionStatus=%s" % device.connection_status)
            for endpoint in endpoints:
                print(
                    "Endpoint local=%s remote=%s"
                    % (
                        endpoint.local_host_name.display_name,
                        endpoint.remote_host_name.display_name,
                    )
                )
            print("DONE: paired and endpoint available.")
            if args.hold_seconds > 0:
                print(
                    "Holding WFD device handle for %.1fs..."
                    % args.hold_seconds,
                    flush=True,
                )
                hold_deadline = time.monotonic() + args.hold_seconds
                while time.monotonic() < hold_deadline:
                    await asyncio.sleep(2.0)
                    endpoints = list(device.get_connection_endpoint_pairs())
                    print(
                        "HOLD status=%s endpoints=%d"
                        % (device.connection_status, len(endpoints)),
                        flush=True,
                    )
                print("WFD hold finished; releasing device handle", flush=True)
            return 0
        await asyncio.sleep(0.5)
    print("Pair succeeded but no endpoint pair appeared within 10s.")
    return 6


async def pair_device(args) -> int:
    if not args.with_publisher:
        return await _pair_device(args)
    publisher = await start_publisher()
    try:
        return await _pair_device(args)
    finally:
        try:
            publisher.stop()
        except Exception as exc:
            print("WFD publisher stop error: %s" % exc, flush=True)
        print("WFD publisher stopped", flush=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="WinRT Wi-Fi Direct GC diagnostic (phone GO -> Windows GC)"
    )
    parser.add_argument(
        "mode", choices=["self-test", "list", "find", "pair"], help="operation to run"
    )
    parser.add_argument("--name", help="exact AEP name (case-insensitive)")
    parser.add_argument("--id", help="exact AEP id")
    parser.add_argument(
        "--method", choices=["pbc", "providepin", "displaypin"], help="one WPS method"
    )
    parser.add_argument(
        "--seconds", type=int, default=10, help="AEP discovery time (default 10)"
    )
    parser.add_argument(
        "--unpair",
        action="store_true",
        help="unpair only the selected AEP, wait 3s, then refresh",
    )
    parser.add_argument(
        "--auto-confirm",
        action="store_true",
        help="do not wait for Enter on ConfirmOnly/DisplayPin",
    )
    parser.add_argument(
        "--accept-delay",
        type=float,
        default=0.0,
        help="seconds to wait before Accept on ConfirmOnly (instead of Enter)",
    )
    parser.add_argument(
        "--hold-seconds",
        type=float,
        default=0.0,
        help="keep the WiFiDirectDevice handle after a successful endpoint (default 0)",
    )
    parser.add_argument(
        "--allow-wfd",
        action="store_true",
        help="acknowledge WLAN1 safety note and allow WFD discovery/pairing",
    )
    parser.add_argument(
        "--with-publisher",
        action="store_true",
        help="start a non-autonomous WFD advertisement before discovery (old probe init)",
    )
    args = parser.parse_args(argv)

    if args.mode == "self-test":
        return self_test()
    if not args.allow_wfd:
        print(
            "REFUSED: WinRT Wi-Fi Direct has no public adapter-selection API. "
            "WLAN1 (Intel AC 8265) is also WFD-capable; review the safety note and pass --allow-wfd only after confirming WLAN2 is selected."
        )
        return 2
    if args.mode == "list":
        if args.seconds <= 0:
            print("--seconds must be positive")
            return 1
        devices = asyncio.run(discover(args.seconds, args.with_publisher))
        print("Found %d AEP(s):" % len(devices))
        for info in sorted(devices, key=lambda d: d.name.lower()):
            print_device(info)
        return 0
    if args.mode == "find":
        return asyncio.run(find_all(args.with_publisher))
    if args.seconds <= 0:
        print("--seconds must be positive")
        return 1
    return asyncio.run(pair_device(args))


if __name__ == "__main__":
    raise SystemExit(main())

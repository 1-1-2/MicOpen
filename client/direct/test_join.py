"""Hardware-independent native tests for the Windows second-NIC join path.

Loads test_join.dll (built by build_join.ps1 from join_test.c + ../src/join.c).
It exercises the pure policy helpers (interface pick, WPA2-PSK profile XML,
default-route metric policy, firewall rule scope, directed rollback plan), the
WLAN API injection seam (join success/failure/cancel, owned-profile rollback,
repeat join) and the injected IPv4/route/metric/firewall seam.  It never opens
a WLAN handle, a socket or a radio, so no physical link success is inferred
from it.

pairing_tested=false is a property of this path: the join path does not go
through WinRT system pairing at all.
"""
import ctypes
import pathlib
import sys

if len(sys.argv) > 1:
    path = pathlib.Path(sys.argv[1]).resolve()
else:
    path = (pathlib.Path(__file__).resolve().parent.parent / "build" / "test_join.dll").resolve()
dll = ctypes.CDLL(str(path))

for name in ("ml_join_test_abi", "ml_join_test_pick", "ml_join_test_profile",
             "ml_join_test_route", "ml_join_test_firewall", "ml_join_test_rollback",
             "ml_join_test_wlan_set_profile_args",
             "ml_join_test_rollback_owned_profile",
             "ml_join_test_interface_info",
             "ml_join_test_join_success",
             "ml_join_test_join_failure_rollback",
             "ml_join_test_metric_rollback",
             "ml_join_test_cancel_rollback",
             "ml_join_test_firewall_injected"):
    getattr(dll, name).restype = ctypes.c_int

assert dll.ml_join_test_abi() == 1, "join module ABI must be 1 (independent from MIC_DIRECT_ABI 3)"

assert dll.ml_join_test_pick() == 255, \
    "explicit NIC pick must exclude every default-route/internet NIC and non-wireless NICs"
print("PASS join NIC pick refuses the internet/default-route NIC; explicit selection only; override is opt-in")

assert dll.ml_join_test_profile() == 511, \
    "profile must be WPA2PSK+AES, manual, autoSwitch=false, nonBroadcast optional, invalid lengths rejected"
print("PASS join profile XML is WPA2PSK+AES/manual/autoSwitch=false and rejects short passphrases")

assert dll.ml_join_test_route() == 31, \
    "default route must stay on the internet gateway; P2P metric raised only when it would hijack"
print("PASS join route policy keeps the internet default route preferred and raises the P2P metric only on hijack risk")

assert dll.ml_join_test_firewall() == 31, \
    "firewall rule must be MicLink-Direct-* and scoped to a private/group subnet only"
print("PASS join firewall rule is prefixed MicLink-Direct- and rejects any/public scopes")

assert dll.ml_join_test_rollback() == 15, \
    "rollback must only undo this attempt's changes, in order, and never touch the internet NIC"
print("PASS join rollback plan is directed and ordered (disconnect, delete profile, delete firewall, restore metric)")

assert dll.ml_join_test_wlan_set_profile_args() == 14335, \
    "mic_join_connect must create its own profile (bOverwrite=FALSE, unique name), pReserved=NULL, pdwReasonCode!=NULL, correct XML"
print("PASS join mic_join_connect -> WlanSetProfile contract: bOverwrite=FALSE, owned unique profile name, correct WPA2PSK XML")

assert dll.ml_join_test_rollback_owned_profile() == 255, \
    "rollback must delete only the owned profile name and repeated joins must get fresh names"
print("PASS join rollback deletes only the owned profile name; repeated failures get fresh profile names")

assert dll.ml_join_test_interface_info() == 63, \
    "injected IPv4/prefix/gateway info, normalised subnet CIDR and pick reasons must work without a radio"
print("PASS join interface info/subnet CIDR/pick reason from the injected system seam")

assert dll.ml_join_test_join_success() == 255, \
    "injected WLAN/system seams must complete a WPA2-PSK join, keep the profile while active, and roll it back on stop"
print("PASS injected WLAN API: successful join obtains P2P IPv4 and rollback removes only the owned profile")

assert dll.ml_join_test_join_failure_rollback() == 255, \
    "failed associations must roll back the owned profile and a retry must succeed with a fresh profile"
print("PASS injected WLAN API: failed join rolls back only its owned profile; retry succeeds")

assert dll.ml_join_test_metric_rollback() == 255, \
    "selected-NIC metric is raised only on default-route hijack risk and restored on rollback"
print("PASS injected route/metric seam: selected NIC metric raised on hijack risk and restored only for this attempt")

assert dll.ml_join_test_cancel_rollback() == 255, \
    "joins must observe cancellation during the IPv4 wait, roll back, and a pre-cancelled join must not touch WLAN"
print("PASS injected WLAN API: cancellation during IPv4 wait returns cancelled and rolls back; pre-cancel is side-effect free")

assert dll.ml_join_test_firewall_injected() == 511, \
    "firewall add must refuse an existing rule, bind the rule name to this attempt, and rollback delete only that rule"
print("PASS injected firewall seam: existing rule is not overwritten; rollback deletes only this attempt's scoped UDP rule")

print("join native tests: PASS (pairing_tested=false, hardware-independent=true, no radio/socket used)")

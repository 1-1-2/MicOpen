"""Hardware-independent native tests for the Windows second-NIC join path.

Loads test_join.dll (built by build_join.ps1 from join_test.c + ../src/join.c).
It exercises the pure policy helpers (interface pick, WPA2-PSK profile XML,
default-route metric policy, firewall rule scope, directed rollback plan) and
the WLAN API injection-seam contract of mic_join_connect (what is passed to
WlanSetProfile).  It never opens a WLAN handle, a socket or a radio, so no
physical link success is inferred from it.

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
             "ml_join_test_wlan_set_profile_args"):
    getattr(dll, name).restype = ctypes.c_int

assert dll.ml_join_test_abi() == 1, "join module ABI must be 1 (independent from MIC_DIRECT_ABI 3)"

assert dll.ml_join_test_pick() == 63, \
    "explicit NIC pick must exclude the internet/default-route NIC (override only when asked)"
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

assert dll.ml_join_test_wlan_set_profile_args() == 2047, \
    "mic_join_connect must call WlanSetProfile(h,&g,0,xml,NULL,TRUE,NULL,&reason): bOverwrite=TRUE, pReserved=NULL, pdwReasonCode!=NULL, correct XML"
print("PASS join mic_join_connect -> WlanSetProfile contract: bOverwrite=TRUE, pReserved=NULL, pdwReasonCode non-NULL, WPA2PSK profile XML")

print("join native tests: PASS (pairing_tested=false, hardware-independent=true, no radio/socket used)")

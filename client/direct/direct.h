#pragma once
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MIC_DIRECT_ABI 3
typedef struct {
    unsigned background, surface, text, muted, accent;
    int dark;
} MicDirectTheme;
/* Listener and its close run on the same transport STA worker. */
typedef void *(__cdecl *MicDirectListen)(volatile LONG *, HWND, const MicDirectTheme *,
    char *, int, char *, int, char *, int);
typedef void (__cdecl *MicDirectClose)(void *);
/* Optional ABI 3 extension. Callback may run on WinRT event threads; no PIN data.
 * Host must copy the message and marshal UI updates to its own window thread. */
typedef void (__cdecl *MicDirectLog)(const char *, int);
typedef void (__cdecl *MicDirectSetLogger)(MicDirectLog);
/* Optional ABI 3 extension: phone-GO WPS PBC pairing, Windows GC.
 * Shows its own AEP selector + phone-confirmation UI and keeps the
 * WiFiDirectDevice handle alive until the returned session is closed. */
typedef void *(__cdecl *MicDirectWpsOpen)(volatile LONG *, HWND, const MicDirectTheme *,
    char *, int, char *, int, char *, int);
typedef void (__cdecl *MicDirectWpsClose)(void *);
#ifdef __cplusplus
}
#endif

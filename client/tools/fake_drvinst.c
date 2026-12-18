/* fake_drvinst.c — test-only stand-in for womic-drvinst.exe.
 *
 * Nothing here touches a driver or the system: it only sleeps and exits with
 * the requested code so the real drvbridge job lifecycle (process creation,
 * RUNNING, real exit code, reset/retry) can be exercised without UAC or a
 * driver install. Selected through the existing MICLINK_DRVINST override. */
#include <windows.h>
#include <stdlib.h>

int main(void)
{
    char buf[32];
    DWORD n;
    DWORD ms = 60;
    int code = 0;

    n = GetEnvironmentVariableA("FAKE_DRVINST_SLEEP_MS", buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) ms = (DWORD)atoi(buf);
    n = GetEnvironmentVariableA("FAKE_DRVINST_EXIT", buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) code = atoi(buf);
    Sleep(ms);
    return code;
}

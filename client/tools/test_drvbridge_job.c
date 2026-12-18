/* test_drvbridge_job.c — real-process lifecycle of the async driver installer.
 *
 * Uses the existing MICLINK_DRVINST override so no real installer, UAC prompt,
 * driver or system setting is touched. The fake installer is only a sleeping
 * process with a chosen exit code. */
#include "../src/drvbridge.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>

static int g_checks;
static int g_failures;

static void check(int ok, const char *what)
{
    g_checks++;
    if (!ok) g_failures++;
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
}

static int wait_job(DrvJobStatus *out, int *saw_running, int timeout_ms)
{
    int elapsed = 0;
    for (;;) {
        if (drvbridge_job_snapshot(out)) {
            if (out->state == DRVJOB_RUNNING) *saw_running = 1;
            if (out->state == DRVJOB_DONE || out->state == DRVJOB_FAILED) return 1;
        }
        if (elapsed >= timeout_ms) return 0;
        Sleep(5);
        elapsed += 5;
    }
}

int main(int argc, char **argv)
{
    wchar_t path[MAX_PATH];
    DrvJobStatus st;
    int saw_running = 0;

    if (argc < 2) {
        fprintf(stderr, "usage: test_drvbridge_job <fake_drvinst.exe>\n");
        return 2;
    }
    if (!MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, path, MAX_PATH)) {
        fprintf(stderr, "bad fake installer path\n");
        return 2;
    }
    SetEnvironmentVariableW(L"MICLINK_DRVINST", path);

    /* First run: the fake installs "nothing", sleeps, and exits with code 7.
     * The real exit code must come back, and the slot must reject overlap. */
    SetEnvironmentVariableA("FAKE_DRVINST_SLEEP_MS", "180");
    SetEnvironmentVariableA("FAKE_DRVINST_EXIT", "7");
    check(drvbridge_job_start(DRVOP_INSTALL, NULL) == 1,
          "job starts the real installer process through the override");
    check(drvbridge_job_snapshot(&st) && st.state == DRVJOB_STARTING,
          "immediately after start the job is STARTING");
    check(drvbridge_job_start(DRVOP_INSTALL, NULL) == 0
          && drvbridge_last_error()[0] != 0,
          "a second job is rejected while one is active");

    check(wait_job(&st, &saw_running, 5000), "job reaches a final state");
    check(saw_running, "job passes through RUNNING while the installer process exists");
    check(st.state == DRVJOB_DONE && st.exit_code == 7,
          "real process exit code 7 is reported as DONE/7");
    drvbridge_job_reset();
    check(!drvbridge_job_snapshot(&st), "reset makes the job slot idle again");

    /* Retry: after reset a new job can start and its own exit code is reported. */
    SetEnvironmentVariableA("FAKE_DRVINST_SLEEP_MS", "10");
    SetEnvironmentVariableA("FAKE_DRVINST_EXIT", "0");
    saw_running = 0;
    check(drvbridge_job_start(DRVOP_INSTALL, NULL) == 1, "retry starts a fresh job");
    check(wait_job(&st, &saw_running, 5000), "retry job reaches a final state");
    check(st.state == DRVJOB_DONE && st.exit_code == 0,
          "retry reports the new real exit code 0");
    drvbridge_job_reset();
    check(!drvbridge_job_snapshot(&st), "retry slot returns to idle");

    printf("%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}

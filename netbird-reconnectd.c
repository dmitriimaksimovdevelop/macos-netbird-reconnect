#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/IOPMLib.h>

#include <spawn.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>

extern char **environ;
static io_connect_t root_port = MACH_PORT_NULL;

static const char *NETBIRD = "netbird";
static const int   SLEEP_BEFORE_UP_SEC = 5;

static void log_msg(const char *fmt, ...) {
    time_t now = time(NULL);
    struct tm tm; localtime_r(&now, &tm);
    char ts[32]; strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);

    fprintf(stderr, "[%s] ", ts);
    va_list ap; va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
}

static void sleep_seconds(int sec) {
    struct timespec ts = { .tv_sec = sec, .tv_nsec = 0 };
    nanosleep(&ts, NULL);
}

static int spawn_and_wait(const char *bin, char *const argv[], char *const envp[]) {
    pid_t pid;
    int rc = posix_spawnp(&pid, bin, NULL, NULL, argv, envp ? envp : environ);
    if (rc != 0) {
        log_msg("posix_spawn failed: rc=%d (%s) for %s", rc, strerror(rc), bin);
        return rc;
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        int e = errno;
        log_msg("waitpid failed: %s", strerror(e));
        return e;
    }

    if (WIFEXITED(status)) {
        int code = WEXITSTATUS(status);
        log_msg("cmd '%s' exited code=%d", bin, code);
        return code;
    } else if (WIFSIGNALED(status)) {
        int sig = WTERMSIG(status);
        log_msg("cmd '%s' killed by signal=%d", bin, sig);
        return 128 + sig;
    }
    log_msg("cmd '%s' terminated abnormally", bin);
    return 128;
}

static int nb_down(void) {
    log_msg("--- NB DOWN ---");
    char *argv[] = { (char*)NETBIRD, (char*)"down", NULL };
    int rc = spawn_and_wait(NETBIRD, argv, NULL);
    log_msg("down rc=%d", rc);
    return rc;
}

static int nb_up_lazy(void) {
    log_msg("--- NB UP (lazy) ---");
    char *argv[] = { (char*)NETBIRD, (char*)"up", (char*)"--enable-lazy-connection", NULL };
    setenv("NB_ENABLE_EXPERIMENTAL_LAZY_CONN", "true", 1);
    int rc = spawn_and_wait(NETBIRD, argv, NULL);
    unsetenv("NB_ENABLE_EXPERIMENTAL_LAZY_CONN");
    log_msg("up rc=%d", rc);
    return rc;
}

static void nb_status_log(void) {
    log_msg("--- NB STATUS ---");
    char *argv[] = { (char*)NETBIRD, (char*)"status", NULL };
    (void)spawn_and_wait(NETBIRD, argv, NULL);
}

static void do_reconnect(void) {
    log_msg("wake detected → reconnect sequence start");
    log_msg("using NETBIRD command: %s (PATH lookup via posix_spawnp)", NETBIRD);

    (void)nb_down();
    log_msg("sleep %ds before up", SLEEP_BEFORE_UP_SEC);
    sleep_seconds(SLEEP_BEFORE_UP_SEC);

    int rc = nb_up_lazy();
    if (rc != 0) {
        log_msg("up failed (rc=%d), retry in 5s…", rc);
        sleep_seconds(5);
        (void)nb_up_lazy();
    }
    nb_status_log();
    log_msg("reconnect sequence done");
}

static void sleep_callback(void *refCon, io_service_t service, natural_t messageType, void *messageArgument) {
    switch (messageType) {
        case kIOMessageCanSystemSleep:
            IOAllowPowerChange(root_port, (long)messageArgument);
            break;
        case kIOMessageSystemWillSleep:
            IOAllowPowerChange(root_port, (long)messageArgument);
            break;
        case kIOMessageSystemHasPoweredOn:
            do_reconnect();
            break;
        default:
            break;
    }
}

int main(void) {
    const char *p = getenv("PATH");
    if (!p || (!strstr(p, "/opt/homebrew/bin") && !strstr(p, "/usr/local/bin"))) {
        setenv("PATH", "/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin", 1);
        log_msg("PATH was empty/limited, set sane default for launchd context");
    }
    log_msg("netbird-reconnectd starting (pid=%d), PATH=%s", getpid(), getenv("PATH"));

    IONotificationPortRef notifyPortRef = NULL;
    io_object_t notifierObject = 0;

    root_port = IORegisterForSystemPower(NULL, &notifyPortRef, sleep_callback, &notifierObject);
    if (!root_port) {
        log_msg("IORegisterForSystemPower failed");
        return 1;
    }

    CFRunLoopSourceRef src = IONotificationPortGetRunLoopSource(notifyPortRef);
    CFRunLoopAddSource(CFRunLoopGetCurrent(), src, kCFRunLoopDefaultMode);

    do_reconnect();

    CFRunLoopRun();
    return 0;
}

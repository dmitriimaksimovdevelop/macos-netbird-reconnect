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

extern char **environ;
static io_connect_t root_port = MACH_PORT_NULL;

static const char *LOG_PATH   = "/tmp/netbird-reconnectd.log";
static const char *NETBIRD    = "/usr/local/bin/netbird";
static const int   SLEEP_BEFORE_UP_SEC = 5;

static void log_msg(const char *fmt, ...) {
    FILE *f = fopen(LOG_PATH, "a");
    if (!f) return;
    time_t now = time(NULL);
    struct tm tm; localtime_r(&now, &tm);
    char ts[32]; strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);
    fprintf(f, "[%s] ", ts);
    va_list ap; va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fprintf(f, "\n");
    fclose(f);
}

static void sleep_seconds(int sec) {
    struct timespec ts = { .tv_sec = sec, .tv_nsec = 0 };
    nanosleep(&ts, NULL);
}

static int spawn_and_wait(const char *bin, char *const argv[], char *const envp[]) {
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);

    int fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        posix_spawn_file_actions_adddup2(&fa, fd, STDOUT_FILENO);
        posix_spawn_file_actions_adddup2(&fa, fd, STDERR_FILENO);
        posix_spawn_file_actions_addclose(&fa, fd);
    }

    pid_t pid;
    int rc = posix_spawn(&pid, bin, (fd >= 0 ? &fa : NULL), NULL, argv, envp ? envp : environ);

    if (fd >= 0) close(fd);
    posix_spawn_file_actions_destroy(&fa);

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
    char *envp[] = { (char*)"NB_ENABLE_EXPERIMENTAL_LAZY_CONN=true", NULL };
    int rc = spawn_and_wait(NETBIRD, argv, envp);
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
    {
        int ok = access(NETBIRD, X_OK);
        if (ok != 0) {
            log_msg("WARNING: netbird not found or not executable at '%s'", NETBIRD);
        } else {
            log_msg("using NETBIRD path: %s", NETBIRD);
        }
    }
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
    { FILE *f = fopen(LOG_PATH, "a"); if (f) fclose(f); }
    log_msg("netbird-reconnectd starting (pid=%d)", getpid());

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


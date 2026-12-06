#include <errno.h>
#include <libgen.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static void strip_eol(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) {
        s[--n] = '\0';
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    char exec_path[2048] = {0};
    uint32_t sz = sizeof(exec_path);
    if (_NSGetExecutablePath(exec_path, &sz) != 0) {
        return 1;
    }
    char canon[2048];
    const char *src = realpath(exec_path, canon) ? canon : exec_path;
    char dir_buf[2048];
    snprintf(dir_buf, sizeof(dir_buf), "%s", src);
    char *exe_dir = dirname(dir_buf);

    char eboot_path[2300];
    snprintf(eboot_path, sizeof(eboot_path), "%s/eboot", exe_dir);

    char dispatch_file[256];
    snprintf(dispatch_file, sizeof(dispatch_file), "/tmp/ps4_dispatch_%ld.txt", (long)getpid());
    unlink(dispatch_file);
    setenv("PS4_DISPATCH_FILE", dispatch_file, 1);

    char *child_argv[] = {eboot_path, NULL};
    pid_t pid = 0;
    int err = posix_spawn(&pid, eboot_path, NULL, NULL, child_argv, environ);
    if (err != 0) {
        fprintf(stderr, "[launcher] posix_spawn(%s) failed: %s\n", eboot_path, strerror(err));
        return 1;
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) break;
    }

    if (WIFEXITED(status) && WEXITSTATUS(status) == 42) {
        char target_bin[2300] = {0};
        char game_dir[2300] = {0};
        FILE *f = fopen(dispatch_file, "r");
        if (f) {
            if (fgets(target_bin, sizeof(target_bin), f)) strip_eol(target_bin);
            if (fgets(game_dir, sizeof(game_dir), f)) strip_eol(game_dir);
            fclose(f);
        }
        unlink(dispatch_file);
        unsetenv("PS4_DISPATCH_FILE");

        if (target_bin[0] != '\0' && access(target_bin, X_OK) == 0) {
            if (game_dir[0] != '\0') {
                setenv("PS4_APP_DIR", game_dir, 1);
            }
            setenv("PS4_SKIP_STARTUP_DIALOG", "1", 1);
            char *next_argv[] = {target_bin, NULL};
            execv(target_bin, next_argv);
            fprintf(stderr, "[launcher] execv(%s) failed: %s\n", target_bin, strerror(errno));
            return 1;
        }
    }

    unlink(dispatch_file);
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return 0;
}

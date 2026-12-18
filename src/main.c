#define _POSIX_C_SOURCE 200809L

#include "config.h"
#include "kite.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void print_help(const char *program)
{
    printf(
        "Usage: %s [OPTION]...\n"
        "\n"
        "A small client-side Wayland desktop shell.\n"
        "\n"
        "  --config PATH     load this Lua config file\n"
        "  --check-config    validate the config and exit\n"
        "  --settings        open the native settings panel\n"
        "  --reload          ask a running shell to reload its config\n"
        "  --version         print the version and exit\n"
        "  --help            show this help and exit\n",
        program
    );
}

static bool pidfile_path(char *buffer, size_t buffer_size)
{
    const char *runtime_dir = getenv("XDG_RUNTIME_DIR");

    if (runtime_dir == NULL || runtime_dir[0] == '\0') {
        return false;
    }
    snprintf(buffer, buffer_size, "%s/kite-shell.pid", runtime_dir);
    return true;
}

static bool reload_running_shell(void)
{
    char path[4096];
    char text[32];
    FILE *file;
    long pid;
    char *end = NULL;

    if (!pidfile_path(path, sizeof(path))) {
        fprintf(stderr, "kite-shell: XDG_RUNTIME_DIR is not set\n");
        return false;
    }
    file = fopen(path, "r");
    if (file == NULL) {
        fprintf(stderr, "kite-shell: no running shell found\n");
        return false;
    }
    if (fgets(text, sizeof(text), file) == NULL) {
        fclose(file);
        fprintf(stderr, "kite-shell: invalid pid file\n");
        return false;
    }
    fclose(file);
    errno = 0;
    pid = strtol(text, &end, 10);
    if (errno != 0 || end == text || pid <= 0 || pid > 2147483647L) {
        fprintf(stderr, "kite-shell: invalid pid file\n");
        return false;
    }
    if (kill((pid_t)pid, SIGHUP) != 0) {
        fprintf(stderr, "kite-shell: cannot reload: %s\n", strerror(errno));
        return false;
    }
    return true;
}

static int check_config(const char *config_path)
{
    KiteConfig *config = NULL;
    char error[512];

    if (config_path != NULL) {
        if (!kite_config_load(config_path, &config, error, sizeof(error))) {
            fprintf(stderr, "kite-shell: %s\n", error);
            return 1;
        }
    } else if (!kite_config_load_default(
            &config,
            error,
            sizeof(error))) {
        fprintf(stderr, "kite-shell: %s\n", error);
        return 1;
    }
    printf("kite-shell: config is valid (%zu bars)\n", config->bar_count);
    kite_config_free(config);
    return 0;
}

int main(int argc, char **argv)
{
    KiteAppOptions options = {0};
    const char *config_path = NULL;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--version") == 0) {
            printf("kite-shell %s\n", KITE_VERSION);
            return 0;
        }
        if (strcmp(argv[i], "--settings") == 0) {
            options.settings_only = true;
            continue;
        }
        if (strcmp(argv[i], "--reload") == 0) {
            return reload_running_shell() ? 0 : 1;
        }
        if (strcmp(argv[i], "--check-config") == 0) {
            return check_config(config_path);
        }
        if (strcmp(argv[i], "--config") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "kite-shell: --config requires a path\n");
                return 1;
            }
            config_path = argv[++i];
            continue;
        }
        fprintf(stderr, "kite-shell: unknown option: %s\n", argv[i]);
        return 1;
    }
    options.config_path = config_path;
    return kite_app_run(&options);
}

#define _POSIX_C_SOURCE 200809L

#include "runtime.h"

#include "ext-workspace-v1-client-protocol.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static bool module_status_command(
    const KiteCommand *command,
    char *status,
    size_t status_size
)
{
    int pipefd[2];
    pid_t pid;
    ssize_t count;
    char *end;

    if (command == NULL || command->argc == 0
        || command->argv == NULL || command->argv[0] == NULL) {
        return false;
    }
    if (pipe(pipefd) != 0) {
        return false;
    }
    pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    }
    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        execvp(
            command->argv[0],
            (char *const *)command->argv
        );
        _exit(127);
    }
    close(pipefd[1]);
    count = read(pipefd[0], status, status_size - 1);
    close(pipefd[0]);
    waitpid(pid, NULL, 0);
    if (count <= 0) {
        status[0] = '\0';
        return false;
    }
    status[(size_t)count] = '\0';
    end = status + strlen(status);
    while (end > status && (end[-1] == '\n' || end[-1] == '\r')) {
        *--end = '\0';
    }
    return true;
}

static void module_clock(
    const KiteModuleConfig *module,
    KiteModuleRuntime *runtime
)
{
    time_t now = time(NULL);
    struct tm local;

    if (localtime_r(&now, &local) == NULL) {
        snprintf(runtime->status, sizeof(runtime->status), "--:--");
        return;
    }
    strftime(
        runtime->status,
        sizeof(runtime->status),
        module->format != NULL ? module->format : "%H:%M",
        &local
    );
}

static void module_status(
    KiteApp *app,
    const KiteModuleConfig *module,
    KiteModuleRuntime *runtime
)
{
    char output[1024];
    char *cursor;
    int count = 0;

    runtime->status[0] = '\0';
    switch (module->type) {
        case KITE_MODULE_WORKSPACES:
            for (size_t i = 0; i < app->workspace_count; i++) {
                if (app->workspaces[i].active) {
                    snprintf(
                        runtime->status,
                        sizeof(runtime->status),
                        "%.127s",
                        app->workspaces[i].name != NULL
                            ? app->workspaces[i].name
                            : "WORKSPACE"
                    );
                    break;
                }
            }
            if (runtime->status[0] == '\0') {
                snprintf(runtime->status, sizeof(runtime->status), "NONE");
            }
            break;
        case KITE_MODULE_LAUNCHER:
            snprintf(runtime->status, sizeof(runtime->status), "RUN");
            break;
        case KITE_MODULE_TASKBAR:
            snprintf(
                runtime->status,
                sizeof(runtime->status),
                "%zu",
                app->toplevel_count
            );
            break;
        case KITE_MODULE_CLOCK:
            module_clock(module, runtime);
            break;
        case KITE_MODULE_INTERNET:
            if (module_status_command(
                    &module->command,
                    output,
                    sizeof(output))) {
                snprintf(
                    runtime->status,
                    sizeof(runtime->status),
                    "%.127s",
                    output
                );
            } else {
                snprintf(runtime->status, sizeof(runtime->status), "OFFLINE");
            }
            break;
        case KITE_MODULE_BLUETOOTH:
            if (module_status_command(
                    &module->command,
                    output,
                    sizeof(output))) {
                if (strstr(output, "Powered: yes") != NULL) {
                    snprintf(runtime->status, sizeof(runtime->status), "ON");
                } else {
                    snprintf(runtime->status, sizeof(runtime->status), "OFF");
                }
            } else {
                snprintf(runtime->status, sizeof(runtime->status), "NO BT");
            }
            break;
        case KITE_MODULE_CLIPBOARD:
            if (module_status_command(
                    &module->command,
                    output,
                    sizeof(output))) {
                cursor = output;
                while (*cursor != '\0') {
                    if (*cursor == '\n') {
                        count++;
                    }
                    cursor++;
                }
                snprintf(runtime->status, sizeof(runtime->status), "%d", count);
            } else {
                snprintf(runtime->status, sizeof(runtime->status), "EMPTY");
            }
            break;
        case KITE_MODULE_VOLUME:
            if (module_status_command(
                    &module->command,
                    output,
                    sizeof(output))) {
                cursor = strpbrk(output, "0123456789");
                if (cursor != NULL) {
                    snprintf(runtime->status, sizeof(runtime->status), "%s%%", cursor);
                } else {
                    snprintf(runtime->status, sizeof(runtime->status), "VOL");
                }
            } else {
                snprintf(runtime->status, sizeof(runtime->status), "MUTE");
            }
            break;
        case KITE_MODULE_WALLPAPER:
            snprintf(runtime->status, sizeof(runtime->status), "NEXT");
            break;
        case KITE_MODULE_POWER:
            snprintf(runtime->status, sizeof(runtime->status), "PWR");
            break;
        case KITE_MODULE_NOTIFICATIONS:
            snprintf(
                runtime->status,
                sizeof(runtime->status),
                "%d",
                kite_dbus_notification_count(app->dbus)
            );
            break;
        default:
            break;
    }
}

void kite_modules_init_output(KiteOutput *output)
{
    if (output == NULL || output->bar == NULL) {
        return;
    }
    output->modules = calloc(
        output->bar->module_count,
        sizeof(*output->modules)
    );
    if (output->modules == NULL && output->bar->module_count != 0) {
        fprintf(stderr, "kite: cannot allocate module state\n");
    }
}

void kite_modules_update_output(KiteOutput *output)
{
    size_t i;
    time_t now = time(NULL);

    if (output == NULL || output->bar == NULL
        || output->modules == NULL) {
        return;
    }
    for (i = 0; i < output->bar->module_count; i++) {
        if (now - output->modules[i].last_update
            < output->bar->modules[i].interval) {
            continue;
        }
        module_status(
            output->app,
            &output->bar->modules[i],
            &output->modules[i]
        );
        output->modules[i].last_update = now;
    }
}

void kite_modules_destroy_output(KiteOutput *output)
{
    free(output->modules);
    output->modules = NULL;
}

size_t kite_modules_hit(KiteOutput *output, double y)
{
    int module_height;

    if (output == NULL || output->bar == NULL
        || output->bar->module_count == 0) {
        return SIZE_MAX;
    }
    module_height = (output->height - 16)
        / (int)output->bar->module_count;
    if (module_height <= 0) {
        return SIZE_MAX;
    }
    if (y < 8.0 || y >= 8.0 + module_height * output->bar->module_count) {
        return SIZE_MAX;
    }
    return (size_t)((y - 8.0) / module_height);
}

bool kite_modules_handle_click(
    KiteOutput *output,
    size_t module_index,
    double y
)
{
    KiteModuleConfig *module;

    if (output == NULL || output->bar == NULL
        || module_index >= output->bar->module_count) {
        return false;
    }
    module = &output->bar->modules[module_index];
    if (!kite_config_run_module_action(output->app->config, module)) {
        return false;
    }
    if (module->type == KITE_MODULE_WORKSPACES) {
        for (size_t i = 0; i < output->app->workspace_count; i++) {
            if (output->app->workspaces[i].active
                && i + 1 < output->app->workspace_count) {
                ext_workspace_handle_v1_activate(
                    output->app->workspaces[i + 1].handle
                );
                return true;
            }
        }
        if (output->app->workspace_count != 0) {
            ext_workspace_handle_v1_activate(
                output->app->workspaces[0].handle
            );
            return true;
        }
    }
    if (module->type == KITE_MODULE_TASKBAR
        && output->app->toplevel_count != 0) {
        int module_height =
            (output->height - 16) / (int)output->bar->module_count;
        double module_y =
            8.0 + (double)module_index * (double)module_height;
        size_t app_index =
            (size_t)((y - module_y - 7.0) / 39.0);
        size_t seen = 0;
        size_t i;

        if (app_index < output->app->toplevel_count) {
            for (i = 0; i < output->app->toplevel_count; i++) {
                const char *app_id =
                    output->app->toplevels[i].app_id;
                size_t previous;

                if (app_id == NULL) {
                    continue;
                }
                for (previous = 0; previous < i; previous++) {
                    const char *candidate =
                        output->app->toplevels[previous].app_id;

                    if (candidate != NULL
                        && strcmp(candidate, app_id) == 0) {
                        break;
                    }
                }
                if (previous != i) {
                    continue;
                }
                if (seen == app_index) {
                    return kite_action_focus_app(app_id);
                }
                seen++;
            }
        }
    }
    return kite_action_module(module);
}

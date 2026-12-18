#define _POSIX_C_SOURCE 200809L

#include "kite.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

bool kite_action_run(const char *const argv[])
{
    pid_t pid;

    if (argv == NULL || argv[0] == NULL || argv[0][0] == '\0') {
        return false;
    }
    pid = fork();
    if (pid < 0) {
        fprintf(stderr, "kite: cannot fork: %s\n", strerror(errno));
        return false;
    }
    if (pid == 0) {
        setsid();
        execvp(argv[0], (char *const *)argv);
        fprintf(stderr, "kite: cannot execute %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    return true;
}

bool kite_action_power(KitePowerAction action)
{
    const char *argv[4];
    const char *user;

    switch (action) {
        case KITE_POWER_SHUTDOWN:
            argv[0] = "systemctl";
            argv[1] = "poweroff";
            argv[2] = NULL;
            break;
        case KITE_POWER_RESTART:
            argv[0] = "systemctl";
            argv[1] = "reboot";
            argv[2] = NULL;
            break;
        case KITE_POWER_LOGOUT:
            user = getenv("USER");
            if (user == NULL || user[0] == '\0') {
                return false;
            }
            argv[0] = "loginctl";
            argv[1] = "terminate-user";
            argv[2] = user;
            argv[3] = NULL;
            break;
        default:
            return false;
    }
    return kite_action_run(argv);
}

bool kite_action_open_settings(void)
{
    const char *argv[] = {"kite-shell", "--settings", NULL};

    return kite_action_run(argv);
}

bool kite_action_module(const KiteModuleConfig *module)
{
    static const char *network_editor[] = {
        "nm-connection-editor",
        NULL,
    };
    static const char *volume_control[] = {
        "pavucontrol",
        NULL,
    };

    if (module == NULL) {
        return false;
    }

    switch (module->type) {
        case KITE_MODULE_LAUNCHER:
        case KITE_MODULE_WALLPAPER:
            return kite_action_run(
                (const char *const *)module->command.argv
            );
        case KITE_MODULE_CLIPBOARD:
            if (module->action != NULL) {
                const char *argv[2] = {module->action, NULL};

                return kite_action_run(argv);
            }
            return kite_action_run(
                (const char *const *)module->command.argv
            );
        case KITE_MODULE_INTERNET:
            return kite_action_run(network_editor);
        case KITE_MODULE_VOLUME:
            return kite_action_run(volume_control);
        case KITE_MODULE_POWER:
            return kite_action_run(
                (const char *const *)module->command.argv
            );
        case KITE_MODULE_BLUETOOTH:
            return kite_action_run((const char *const []) {
                "blueman-manager",
                NULL,
            });
        case KITE_MODULE_WORKSPACES:
        case KITE_MODULE_TASKBAR:
        case KITE_MODULE_CLOCK:
            return false;
        case KITE_MODULE_NOTIFICATIONS:
            return kite_action_run((const char *const []) {
                "swaync-client",
                "-t",
                NULL,
            });
        default:
            return false;
    }
}

bool kite_action_focus_app(const char *app_id)
{
    const char *argv[5];

    if (app_id == NULL || app_id[0] == '\0') {
        return false;
    }
    argv[0] = "wlrctl";
    argv[1] = "toplevel";
    argv[2] = "focus";
    argv[3] = app_id;
    argv[4] = NULL;
    return kite_action_run(argv);
}

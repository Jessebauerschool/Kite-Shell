#define _POSIX_C_SOURCE 200809L

#include "runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/poll.h>
#include <sys/stat.h>
#include <unistd.h>

static KiteApp *signal_app;

static void signal_handler(int signal_number)
{
    if (signal_app == NULL) {
        return;
    }
    if (signal_number == SIGHUP) {
        signal_app->reload_requested = true;
    } else {
        signal_app->exit_requested = true;
    }
}

static bool app_pidfile_write(void)
{
    char path[4096];
    const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
    char text[32];
    FILE *file;

    if (runtime_dir == NULL || runtime_dir[0] == '\0') {
        return false;
    }
    snprintf(path, sizeof(path), "%s/kite-shell.pid", runtime_dir);
    snprintf(text, sizeof(text), "%ld\n", (long)getpid());
    file = fopen(path, "w");
    if (file == NULL) {
        return false;
    }
    if (fputs(text, file) == EOF || fclose(file) != 0) {
        return false;
    }
    return true;
}

static void app_pidfile_remove(void)
{
    char path[4096];
    const char *runtime_dir = getenv("XDG_RUNTIME_DIR");

    if (runtime_dir == NULL || runtime_dir[0] == '\0') {
        return;
    }
    snprintf(path, sizeof(path), "%s/kite-shell.pid", runtime_dir);
    unlink(path);
}

bool kite_app_reload_config(KiteApp *app)
{
    KiteConfig *replacement = NULL;
    char error[512];

    if (app->config_path != NULL) {
        if (!kite_config_load(
                app->config_path,
                &replacement,
                error,
                sizeof(error))) {
            fprintf(stderr, "kite: config reload rejected: %s\n", error);
            return false;
        }
    } else if (!kite_config_load_default(
            &replacement,
            error,
            sizeof(error))) {
        fprintf(stderr, "kite: config reload rejected: %s\n", error);
        return false;
    }
    kite_config_free(app->config);
    app->config = replacement;
    kite_wayland_reload(app);
    return true;
}

static void app_inotify_add(KiteApp *app)
{
    char path[4096];
    char directory[4096];
    char *slash;
    int watch;

    if (app->config_path != NULL) {
        snprintf(path, sizeof(path), "%s", app->config_path);
    } else {
        kite_config_resolve_path(path, sizeof(path));
    }
    snprintf(directory, sizeof(directory), "%s", path);
    slash = strrchr(directory, '/');
    if (slash != NULL) {
        *slash = '\0';
    }
    app->inotify_fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (app->inotify_fd < 0) {
        return;
    }
    watch = inotify_add_watch(
        app->inotify_fd,
        directory,
        IN_CLOSE_WRITE | IN_MOVED_TO
    );
    if (watch < 0) {
        close(app->inotify_fd);
        app->inotify_fd = -1;
    }
}

static bool app_inotify_pending(KiteApp *app)
{
    char buffer[4096];
    ssize_t count;

    if (app->inotify_fd < 0) {
        return false;
    }
    count = read(app->inotify_fd, buffer, sizeof(buffer));
    return count > 0;
}

static int app_run_loop(KiteApp *app)
{
    struct pollfd pollfds[3];
    int poll_count;
    int inotify_index = -1;
    int dbus_index = -1;
    int result;

    app->running = true;
    while (app->running && !app->exit_requested) {
        if (app->reload_requested) {
            app->reload_requested = false;
            kite_app_reload_config(app);
        }
        if (app_inotify_pending(app)) {
            kite_app_reload_config(app);
        }
        for (size_t i = 0; i < app->output_count; i++) {
            kite_wayland_render_output(&app->outputs[i]);
        }
        pollfds[0].fd = wl_display_get_fd(app->display);
        pollfds[0].events = POLLIN;
        pollfds[0].revents = 0;
        poll_count = 1;
        if (app->inotify_fd >= 0) {
            inotify_index = poll_count;
            pollfds[1].fd = app->inotify_fd;
            pollfds[1].events = POLLIN;
            pollfds[1].revents = 0;
            poll_count = 2;
        }
        if (kite_dbus_fd(app->dbus) >= 0) {
            dbus_index = poll_count;
            pollfds[poll_count].fd = kite_dbus_fd(app->dbus);
            pollfds[poll_count].events = POLLIN;
            pollfds[poll_count].revents = 0;
            poll_count++;
        }
        result = poll(pollfds, (nfds_t)poll_count, 100);
        if (result < 0 && errno != EINTR) {
            fprintf(stderr, "kite: poll failed: %s\n", strerror(errno));
            break;
        }
        if (pollfds[0].revents != 0) {
            if (!kite_wayland_dispatch(app)) {
                break;
            }
        }
        if (inotify_index >= 0
            && pollfds[inotify_index].revents != 0) {
            app_inotify_pending(app);
            kite_app_reload_config(app);
        }
        if (dbus_index >= 0
            && pollfds[dbus_index].revents != 0) {
            kite_dbus_dispatch(app->dbus);
        }
        if (wl_display_flush(app->display) < 0 && errno != EAGAIN) {
            break;
        }
    }
    return app->exit_requested ? 0 : 1;
}

int kite_app_run(const KiteAppOptions *options)
{
    KiteApp app = {0};
    char error[512];
    struct sigaction action = {0};
    int result;

    if (options == NULL) {
        return 1;
    }
    app.inotify_fd = -1;
    app.settings_only = options->settings_only;
    if (options->config_path != NULL) {
        app.config_path = strdup(options->config_path);
        if (app.config_path == NULL) {
            return 1;
        }
    }
    if (app.config_path != NULL) {
        if (!kite_config_load(
                app.config_path,
                &app.config,
                error,
                sizeof(error))) {
            fprintf(stderr, "kite: %s\n", error);
            free(app.config_path);
            return 1;
        }
    } else if (!kite_config_load_default(
            &app.config,
            error,
            sizeof(error))) {
        fprintf(stderr, "kite: %s\n", error);
        return 1;
    }
    signal_app = &app;
    action.sa_handler = signal_handler;
    sigemptyset(&action.sa_mask);
    sigaction(SIGHUP, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    if (!kite_wayland_init(&app)) {
        kite_config_free(app.config);
        free(app.config_path);
        return 1;
    }
    if (app.settings_only && !kite_settings_create(&app)) {
        kite_wayland_destroy(&app);
        kite_config_free(app.config);
        free(app.config_path);
        return 1;
    }
    app_pidfile_write();
    app_inotify_add(&app);
    kite_dbus_create(&app);
    result = app_run_loop(&app);
    if (app.inotify_fd >= 0) {
        close(app.inotify_fd);
    }
    app_pidfile_remove();
    kite_dbus_destroy(&app);
    kite_settings_destroy(&app);
    kite_wayland_destroy(&app);
    kite_config_free(app.config);
    free(app.config_path);
    signal_app = NULL;
    return result;
}

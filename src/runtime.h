#ifndef KITE_RUNTIME_H
#define KITE_RUNTIME_H

#include "kite.h"

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include <cairo.h>
#include <pango/pangocairo.h>
#include <wayland-client.h>

struct ext_foreign_toplevel_list_v1;
struct ext_foreign_toplevel_handle_v1;
struct ext_workspace_manager_v1;
struct ext_workspace_handle_v1;
struct xdg_wm_base;
struct KiteSettings;
struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;

typedef struct KiteSurfaceBuffer {
    struct wl_buffer *buffer;
    cairo_surface_t *cairo_surface;
    cairo_t *cairo;
    uint32_t *pixels;
    int width;
    int height;
    int stride;
    int fd;
    void *data;
    size_t size;
} KiteSurfaceBuffer;

typedef struct KiteModuleRuntime {
    char status[128];
    time_t last_update;
    bool active;
    int count;
} KiteModuleRuntime;

typedef struct KiteOutput {
    struct KiteApp *app;
    struct wl_output *output;
    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer_surface;
    struct wl_callback *frame_callback;
    KiteSurfaceBuffer *buffer;
    KiteBarConfig *bar;
    KiteModuleRuntime *modules;
    char *name;
    uint32_t global_name;
    int width;
    int height;
    int scale;
    bool configured;
    bool frame_pending;
    bool done;
} KiteOutput;

typedef struct KiteWorkspace {
    struct ext_workspace_handle_v1 *handle;
    struct KiteApp *app;
    char *name;
    bool active;
    bool urgent;
} KiteWorkspace;

typedef struct KiteToplevel {
    struct ext_foreign_toplevel_handle_v1 *handle;
    struct KiteApp *app;
    char *title;
    char *app_id;
    char *identifier;
} KiteToplevel;

typedef struct KiteApp {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct xdg_wm_base *xdg_wm_base;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct ext_workspace_manager_v1 *workspace_manager;
    struct ext_foreign_toplevel_list_v1 *toplevel_manager;
    KiteWorkspace *workspaces;
    size_t workspace_count;
    KiteToplevel *toplevels;
    size_t toplevel_count;
    KiteConfig *config;
    KiteOutput *outputs;
    size_t output_count;
    struct KiteSettings *settings;
    struct KiteDbus *dbus;
    char *config_path;
    int inotify_fd;
    bool running;
    bool reload_requested;
    bool exit_requested;
    bool settings_only;
    bool pointer_entered;
    bool pointer_settings;
    double pointer_x;
    double pointer_y;
    KiteOutput *pointer_output;
} KiteApp;

bool kite_wayland_init(KiteApp *app);
void kite_wayland_destroy(KiteApp *app);
bool kite_wayland_dispatch(KiteApp *app);
void kite_wayland_reload(KiteApp *app);
void kite_wayland_render_output(KiteOutput *output);
void kite_wayland_set_pointer_output(
    KiteApp *app,
    KiteOutput *output,
    double x,
    double y
);
void kite_wayland_pointer_button(
    KiteApp *app,
    uint32_t button,
    uint32_t state
);

bool kite_app_reload_config(KiteApp *app);

KiteSurfaceBuffer *kite_render_buffer_create(
    struct wl_shm *shm,
    int width,
    int height
);
void kite_render_buffer_attach(
    KiteSurfaceBuffer *buffer,
    struct wl_surface *surface
);

void kite_render_output(KiteOutput *output);
void kite_render_buffer_destroy(KiteSurfaceBuffer *buffer);

void kite_modules_init_output(KiteOutput *output);
void kite_modules_update_output(KiteOutput *output);
void kite_modules_destroy_output(KiteOutput *output);
bool kite_modules_handle_click(
    KiteOutput *output,
    size_t module_index,
    double y
);
size_t kite_modules_hit(KiteOutput *output, double y);

bool kite_settings_create(KiteApp *app);
void kite_settings_destroy(KiteApp *app);
bool kite_settings_surface_matches(
    const struct KiteSettings *settings,
    struct wl_surface *surface
);
void kite_settings_pointer_button(
    struct KiteSettings *settings,
    double x,
    double y
);

bool kite_dbus_create(KiteApp *app);
void kite_dbus_destroy(KiteApp *app);
int kite_dbus_fd(const struct KiteDbus *dbus);
void kite_dbus_dispatch(struct KiteDbus *dbus);
int kite_dbus_notification_count(const struct KiteDbus *dbus);

#endif

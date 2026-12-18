#define _POSIX_C_SOURCE 200809L

#include "runtime.h"

#include "ext-foreign-toplevel-list-v1-client-protocol.h"
#include "ext-workspace-v1-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#include <errno.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void xdg_wm_base_ping(
    void *data,
    struct xdg_wm_base *wm_base,
    uint32_t serial
)
{
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener xdg_wm_base_listener = {
    .ping = xdg_wm_base_ping,
};

static void workspace_handle_id(
    void *data,
    struct ext_workspace_handle_v1 *handle,
    const char *id
)
{
    (void)data;
    (void)handle;
    (void)id;
}

static void workspace_handle_name(
    void *data,
    struct ext_workspace_handle_v1 *handle,
    const char *name
)
{
    KiteWorkspace *workspace = data;

    (void)handle;
    free(workspace->name);
    workspace->name = strdup(name);
}

static void workspace_handle_coordinates(
    void *data,
    struct ext_workspace_handle_v1 *handle,
    struct wl_array *coordinates
)
{
    (void)data;
    (void)handle;
    (void)coordinates;
}

static void workspace_handle_state(
    void *data,
    struct ext_workspace_handle_v1 *handle,
    uint32_t state
)
{
    KiteWorkspace *workspace = data;

    (void)handle;
    workspace->active =
        (state & EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE) != 0;
    workspace->urgent =
        (state & EXT_WORKSPACE_HANDLE_V1_STATE_URGENT) != 0;
}

static void workspace_handle_capabilities(
    void *data,
    struct ext_workspace_handle_v1 *handle,
    uint32_t capabilities
)
{
    (void)data;
    (void)handle;
    (void)capabilities;
}

static void workspace_handle_removed(
    void *data,
    struct ext_workspace_handle_v1 *handle
)
{
    KiteWorkspace *workspace = data;
    KiteApp *app = workspace->app;
    size_t i;

    for (i = 0; i < app->workspace_count; i++) {
        if (&app->workspaces[i] == workspace) {
            ext_workspace_handle_v1_destroy(handle);
            free(workspace->name);
            memmove(
                workspace,
                workspace + 1,
                (app->workspace_count - i - 1) * sizeof(*workspace)
            );
            app->workspace_count--;
            break;
        }
    }
}

static const struct ext_workspace_handle_v1_listener
workspace_handle_listener = {
    .id = workspace_handle_id,
    .name = workspace_handle_name,
    .coordinates = workspace_handle_coordinates,
    .state = workspace_handle_state,
    .capabilities = workspace_handle_capabilities,
    .removed = workspace_handle_removed,
};

static void workspace_manager_group(
    void *data,
    struct ext_workspace_manager_v1 *manager,
    struct ext_workspace_group_handle_v1 *group
)
{
    (void)data;
    (void)manager;
    (void)group;
}

static void workspace_manager_workspace(
    void *data,
    struct ext_workspace_manager_v1 *manager,
    struct ext_workspace_handle_v1 *handle
)
{
    KiteApp *app = data;
    KiteWorkspace *workspaces;
    KiteWorkspace *workspace;

    (void)manager;
    workspaces = realloc(
        app->workspaces,
        (app->workspace_count + 1) * sizeof(*workspaces)
    );
    if (workspaces == NULL) {
        return;
    }
    app->workspaces = workspaces;
    workspace = &app->workspaces[app->workspace_count++];
    memset(workspace, 0, sizeof(*workspace));
    workspace->app = app;
    workspace->handle = handle;
    ext_workspace_handle_v1_add_listener(
        handle,
        &workspace_handle_listener,
        workspace
    );
}

static void workspace_manager_done(
    void *data,
    struct ext_workspace_manager_v1 *manager
)
{
    (void)data;
    (void)manager;
}

static void workspace_manager_finished(
    void *data,
    struct ext_workspace_manager_v1 *manager
)
{
    KiteApp *app = data;

    (void)manager;
    app->workspace_manager = NULL;
}

static const struct ext_workspace_manager_v1_listener
workspace_manager_listener = {
    .workspace_group = workspace_manager_group,
    .workspace = workspace_manager_workspace,
    .done = workspace_manager_done,
    .finished = workspace_manager_finished,
};

static void toplevel_handle_closed(
    void *data,
    struct ext_foreign_toplevel_handle_v1 *handle
)
{
    KiteToplevel *toplevel = data;
    KiteApp *app = toplevel->app;
    size_t i;

    for (i = 0; i < app->toplevel_count; i++) {
        if (&app->toplevels[i] == toplevel) {
            ext_foreign_toplevel_handle_v1_destroy(handle);
            free(toplevel->title);
            free(toplevel->app_id);
            free(toplevel->identifier);
            memmove(
                toplevel,
                toplevel + 1,
                (app->toplevel_count - i - 1) * sizeof(*toplevel)
            );
            app->toplevel_count--;
            break;
        }
    }
}

static void toplevel_handle_done(
    void *data,
    struct ext_foreign_toplevel_handle_v1 *handle
)
{
    (void)data;
    (void)handle;
}

static void toplevel_handle_title(
    void *data,
    struct ext_foreign_toplevel_handle_v1 *handle,
    const char *title
)
{
    KiteToplevel *toplevel = data;

    (void)handle;
    free(toplevel->title);
    toplevel->title = strdup(title);
}

static void toplevel_handle_app_id(
    void *data,
    struct ext_foreign_toplevel_handle_v1 *handle,
    const char *app_id
)
{
    KiteToplevel *toplevel = data;

    (void)handle;
    free(toplevel->app_id);
    toplevel->app_id = strdup(app_id);
}

static void toplevel_handle_identifier(
    void *data,
    struct ext_foreign_toplevel_handle_v1 *handle,
    const char *identifier
)
{
    KiteToplevel *toplevel = data;

    (void)handle;
    free(toplevel->identifier);
    toplevel->identifier = strdup(identifier);
}

static const struct ext_foreign_toplevel_handle_v1_listener
toplevel_handle_listener = {
    .closed = toplevel_handle_closed,
    .done = toplevel_handle_done,
    .title = toplevel_handle_title,
    .app_id = toplevel_handle_app_id,
    .identifier = toplevel_handle_identifier,
};

static void toplevel_manager_toplevel(
    void *data,
    struct ext_foreign_toplevel_list_v1 *manager,
    struct ext_foreign_toplevel_handle_v1 *handle
)
{
    KiteApp *app = data;
    KiteToplevel *toplevels;
    KiteToplevel *toplevel;

    (void)manager;
    toplevels = realloc(
        app->toplevels,
        (app->toplevel_count + 1) * sizeof(*toplevels)
    );
    if (toplevels == NULL) {
        return;
    }
    app->toplevels = toplevels;
    toplevel = &app->toplevels[app->toplevel_count++];
    memset(toplevel, 0, sizeof(*toplevel));
    toplevel->app = app;
    toplevel->handle = handle;
    ext_foreign_toplevel_handle_v1_add_listener(
        handle,
        &toplevel_handle_listener,
        toplevel
    );
}

static void toplevel_manager_finished(
    void *data,
    struct ext_foreign_toplevel_list_v1 *manager
)
{
    KiteApp *app = data;

    (void)manager;
    app->toplevel_manager = NULL;
}

static const struct ext_foreign_toplevel_list_v1_listener
toplevel_manager_listener = {
    .toplevel = toplevel_manager_toplevel,
    .finished = toplevel_manager_finished,
};

static void output_destroy(KiteOutput *output)
{
    if (output == NULL) {
        return;
    }
    kite_modules_destroy_output(output);
    if (output->frame_callback != NULL) {
        wl_callback_destroy(output->frame_callback);
    }
    if (output->layer_surface != NULL) {
        zwlr_layer_surface_v1_destroy(output->layer_surface);
    }
    if (output->surface != NULL) {
        wl_surface_destroy(output->surface);
    }
    if (output->output != NULL) {
        wl_output_destroy(output->output);
    }
    kite_render_buffer_destroy(output->buffer);
    free(output->buffer);
    free(output->name);
    memset(output, 0, sizeof(*output));
}

static KiteBarConfig *output_select_bar(KiteApp *app, KiteOutput *output)
{
    size_t i;

    for (i = 0; i < app->config->bar_count; i++) {
        KiteBarConfig *bar = &app->config->bars[i];

        if (bar->screen == NULL
            || output->name == NULL
            || strcmp(bar->screen, output->name) == 0) {
            return bar;
        }
    }
    return NULL;
}

static void layer_surface_configure(
    void *data,
    struct zwlr_layer_surface_v1 *surface,
    uint32_t serial,
    uint32_t width,
    uint32_t height
)
{
    KiteOutput *output = data;

    (void)surface;
    if (width == 0) {
        width = (uint32_t)output->width;
    }
    if (height == 0) {
        height = (uint32_t)output->height;
    }
    output->width = (int)width;
    output->height = (int)height;
    output->configured = true;
    zwlr_layer_surface_v1_ack_configure(output->layer_surface, serial);
    kite_render_output(output);
}

static void layer_surface_closed(
    void *data,
    struct zwlr_layer_surface_v1 *surface
)
{
    KiteOutput *output = data;

    (void)surface;
    output->configured = false;
}

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
    .configure = layer_surface_configure,
    .closed = layer_surface_closed,
};

static void output_create_surface(KiteOutput *output)
{
    KiteApp *app = output->app;
    uint32_t anchor;
    int size;

    if (app->layer_shell == NULL || output->output == NULL
        || output->width <= 0 || output->height <= 0) {
        return;
    }
    output->bar = output_select_bar(app, output);
    if (output->bar == NULL) {
        return;
    }
    output->surface = wl_compositor_create_surface(app->compositor);
    if (output->surface == NULL) {
        fprintf(stderr, "kite: cannot create output surface\n");
        return;
    }
    wl_surface_set_user_data(output->surface, output);
    output->layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        app->layer_shell,
        output->surface,
        output->output,
        ZWLR_LAYER_SHELL_V1_LAYER_TOP,
        "kite-shell"
    );
    if (output->layer_surface == NULL) {
        fprintf(stderr, "kite: cannot create layer surface\n");
        return;
    }
    zwlr_layer_surface_v1_add_listener(
        output->layer_surface,
        &layer_surface_listener,
        output
    );
    size = output->bar->thickness;
    switch (output->bar->edge) {
        case KITE_EDGE_TOP:
            anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP;
            zwlr_layer_surface_v1_set_size(
                output->layer_surface,
                (uint32_t)output->width,
                (uint32_t)size
            );
            break;
        case KITE_EDGE_BOTTOM:
            anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
            zwlr_layer_surface_v1_set_size(
                output->layer_surface,
                (uint32_t)output->width,
                (uint32_t)size
            );
            break;
        case KITE_EDGE_LEFT:
            anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
            zwlr_layer_surface_v1_set_size(
                output->layer_surface,
                (uint32_t)size,
                (uint32_t)output->height
            );
            break;
        case KITE_EDGE_RIGHT:
        default:
            anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
            zwlr_layer_surface_v1_set_size(
                output->layer_surface,
                (uint32_t)size,
                (uint32_t)output->height
            );
            break;
    }
    zwlr_layer_surface_v1_set_anchor(output->layer_surface, anchor);
    zwlr_layer_surface_v1_set_exclusive_zone(
        output->layer_surface,
        output->bar->exclusive ? size : 0
    );
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        output->layer_surface,
        ZWLR_LAYER_SHELL_V1_KEYBOARD_INTERACTIVITY_NONE
    );
    wl_surface_set_buffer_scale(output->surface, output->scale);
    wl_surface_commit(output->surface);
    kite_modules_init_output(output);
}

static void output_geometry(
    void *data,
    struct wl_output *output,
    int32_t x,
    int32_t y,
    int32_t physical_width,
    int32_t physical_height,
    int32_t subpixel,
    const char *make,
    const char *model,
    int32_t transform
)
{
    (void)data;
    (void)output;
    (void)x;
    (void)y;
    (void)physical_width;
    (void)physical_height;
    (void)subpixel;
    (void)make;
    (void)model;
    (void)transform;
}

static void output_mode(
    void *data,
    struct wl_output *output,
    uint32_t flags,
    int32_t width,
    int32_t height,
    int32_t refresh
)
{
    KiteOutput *result = data;

    (void)output;
    (void)refresh;
    if ((flags & WL_OUTPUT_MODE_CURRENT) != 0) {
        result->width = width;
        result->height = height;
    }
}

static void output_done(void *data, struct wl_output *output)
{
    KiteOutput *result = data;

    (void)output;
    result->done = true;
    if (result->surface == NULL) {
        output_create_surface(result);
    }
}

static void output_scale(
    void *data,
    struct wl_output *output,
    int32_t factor
)
{
    KiteOutput *result = data;

    (void)output;
    result->scale = factor;
}

static void output_name(
    void *data,
    struct wl_output *output,
    const char *name
)
{
    KiteOutput *result = data;

    (void)output;
    free(result->name);
    result->name = strdup(name);
}

static void output_description(
    void *data,
    struct wl_output *output,
    const char *description
)
{
    (void)data;
    (void)output;
    (void)description;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};

static KiteOutput *output_add(KiteApp *app, uint32_t global_name)
{
    KiteOutput *outputs;
    KiteOutput *output;

    outputs = realloc(
        app->outputs,
        (app->output_count + 1) * sizeof(*outputs)
    );
    if (outputs == NULL) {
        return NULL;
    }
    app->outputs = outputs;
    output = &app->outputs[app->output_count++];
    memset(output, 0, sizeof(*output));
    output->app = app;
    output->global_name = global_name;
    output->scale = 1;
    output->output = wl_registry_bind(
        app->registry,
        global_name,
        &wl_output_interface,
        4
    );
    if (output->output == NULL) {
        app->output_count--;
        return NULL;
    }
    wl_output_add_listener(output->output, &output_listener, output);
    return output;
}

static void pointer_enter(
    void *data,
    struct wl_pointer *pointer,
    uint32_t serial,
    struct wl_surface *surface,
    wl_fixed_t sx,
    wl_fixed_t sy
)
{
    KiteApp *app = data;

    (void)pointer;
    (void)serial;
    app->pointer_entered = true;
    app->pointer_output = surface != NULL
        ? wl_surface_get_user_data(surface)
        : NULL;
    app->pointer_settings = kite_settings_surface_matches(
        app->settings,
        surface
    );
    app->pointer_x = wl_fixed_to_double(sx);
    app->pointer_y = wl_fixed_to_double(sy);
}

static void pointer_leave(
    void *data,
    struct wl_pointer *pointer,
    uint32_t serial,
    struct wl_surface *surface
)
{
    KiteApp *app = data;

    (void)pointer;
    (void)serial;
    (void)surface;
    app->pointer_entered = false;
    app->pointer_output = NULL;
    app->pointer_settings = false;
}

static void pointer_motion(
    void *data,
    struct wl_pointer *pointer,
    uint32_t time,
    wl_fixed_t sx,
    wl_fixed_t sy
)
{
    KiteApp *app = data;

    (void)pointer;
    (void)time;
    app->pointer_x = wl_fixed_to_double(sx);
    app->pointer_y = wl_fixed_to_double(sy);
}

static void pointer_button(
    void *data,
    struct wl_pointer *pointer,
    uint32_t serial,
    uint32_t time,
    uint32_t button,
    uint32_t state
)
{
    KiteApp *app = data;

    (void)pointer;
    (void)serial;
    (void)time;
    if (button == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_PRESSED) {
        kite_wayland_pointer_button(app, button, state);
    }
}

static void pointer_axis(
    void *data,
    struct wl_pointer *pointer,
    uint32_t time,
    uint32_t axis,
    wl_fixed_t value
)
{
    (void)data;
    (void)pointer;
    (void)time;
    (void)axis;
    (void)value;
}

static void pointer_frame(void *data, struct wl_pointer *pointer)
{
    (void)data;
    (void)pointer;
}

static void pointer_axis_source(
    void *data,
    struct wl_pointer *pointer,
    uint32_t axis_source
)
{
    (void)data;
    (void)pointer;
    (void)axis_source;
}

static void pointer_axis_stop(
    void *data,
    struct wl_pointer *pointer,
    uint32_t time,
    uint32_t axis
)
{
    (void)data;
    (void)pointer;
    (void)time;
    (void)axis;
}

static void pointer_axis_discrete(
    void *data,
    struct wl_pointer *pointer,
    uint32_t axis,
    int32_t discrete
)
{
    (void)data;
    (void)pointer;
    (void)axis;
    (void)discrete;
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
    .frame = pointer_frame,
    .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop,
    .axis_discrete = pointer_axis_discrete,
};

static void seat_capabilities(
    void *data,
    struct wl_seat *seat,
    uint32_t capabilities
)
{
    KiteApp *app = data;

    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) != 0
        && app->pointer == NULL) {
        app->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(app->pointer, &pointer_listener, app);
    }
}

static void seat_name(
    void *data,
    struct wl_seat *seat,
    const char *name
)
{
    (void)data;
    (void)seat;
    (void)name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities,
    .name = seat_name,
};

static void registry_global(
    void *data,
    struct wl_registry *registry,
    uint32_t name,
    const char *interface,
    uint32_t version
)
{
    KiteApp *app = data;

    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        app->compositor = wl_registry_bind(
            registry,
            name,
            &wl_compositor_interface,
            version < 4 ? version : 4
        );
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        app->shm = wl_registry_bind(
            registry,
            name,
            &wl_shm_interface,
            version < 1 ? version : 1
        );
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        app->seat = wl_registry_bind(
            registry,
            name,
            &wl_seat_interface,
            version < 5 ? version : 5
        );
        wl_seat_add_listener(app->seat, &seat_listener, app);
    } else if (strcmp(interface, wl_output_interface.name) == 0) {
        output_add(app, name);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        app->xdg_wm_base = wl_registry_bind(
            registry,
            name,
            &xdg_wm_base_interface,
            version < 1 ? version : 1
        );
        xdg_wm_base_add_listener(
            app->xdg_wm_base,
            &xdg_wm_base_listener,
            app
        );
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        app->layer_shell = wl_registry_bind(
            registry,
            name,
            &zwlr_layer_shell_v1_interface,
            version < 1 ? version : 1
        );
    } else if (strcmp(interface, ext_workspace_manager_v1_interface.name) == 0) {
        app->workspace_manager = wl_registry_bind(
            registry,
            name,
            &ext_workspace_manager_v1_interface,
            version < 1 ? version : 1
        );
        ext_workspace_manager_v1_add_listener(
            app->workspace_manager,
            &workspace_manager_listener,
            app
        );
    } else if (strcmp(interface,
                       ext_foreign_toplevel_list_v1_interface.name) == 0) {
        app->toplevel_manager = wl_registry_bind(
            registry,
            name,
            &ext_foreign_toplevel_list_v1_interface,
            version < 1 ? version : 1
        );
        ext_foreign_toplevel_list_v1_add_listener(
            app->toplevel_manager,
            &toplevel_manager_listener,
            app
        );
    }
}

static void registry_global_remove(
    void *data,
    struct wl_registry *registry,
    uint32_t name
)
{
    KiteApp *app = data;
    size_t i;

    (void)registry;
    for (i = 0; i < app->output_count; i++) {
        if (app->outputs[i].global_name == name) {
            output_destroy(&app->outputs[i]);
            if (i + 1 < app->output_count) {
                memmove(
                    &app->outputs[i],
                    &app->outputs[i + 1],
                    (app->output_count - i - 1) * sizeof(app->outputs[i])
                );
            }
            app->output_count--;
            break;
        }
    }
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

bool kite_wayland_init(KiteApp *app)
{
    app->display = wl_display_connect(NULL);
    if (app->display == NULL) {
        fprintf(stderr, "kite: cannot connect to Wayland display\n");
        return false;
    }
    app->registry = wl_display_get_registry(app->display);
    if (app->registry == NULL) {
        fprintf(stderr, "kite: cannot get Wayland registry\n");
        return false;
    }
    wl_registry_add_listener(app->registry, &registry_listener, app);
    wl_display_roundtrip(app->display);
    if (app->compositor == NULL || app->shm == NULL) {
        fprintf(stderr, "kite: compositor lacks wl_compositor or wl_shm\n");
        return false;
    }
    if (app->layer_shell == NULL && !app->settings_only) {
        fprintf(stderr, "kite: compositor lacks zwlr_layer_shell_v1\n");
        return false;
    }
    wl_display_roundtrip(app->display);
    return true;
}

bool kite_wayland_dispatch(KiteApp *app)
{
    int result;

    result = wl_display_dispatch(app->display);
    if (result < 0) {
        fprintf(stderr, "kite: Wayland display failed: %s\n", strerror(errno));
        return false;
    }
    return true;
}

void kite_wayland_reload(KiteApp *app)
{
    size_t i;
    size_t count;
    uint32_t *names;

    count = app->output_count;
    names = calloc(count, sizeof(*names));
    if (names == NULL && app->output_count != 0) {
        return;
    }

    for (i = 0; i < count; i++) {
        names[i] = app->outputs[i].global_name;
    }
    for (i = 0; i < count; i++) {
        output_destroy(&app->outputs[i]);
    }
    app->output_count = 0;
    free(app->outputs);
    app->outputs = NULL;
    for (i = 0; i < count; i++) {
        output_add(app, names[i]);
    }
    free(names);
    wl_display_roundtrip(app->display);
}

void kite_wayland_render_output(KiteOutput *output)
{
    if (output != NULL) {
        kite_render_output(output);
    }
}

void kite_wayland_destroy(KiteApp *app)
{
    size_t i;

    for (i = 0; i < app->output_count; i++) {
        output_destroy(&app->outputs[i]);
    }
    free(app->outputs);
    app->outputs = NULL;
    app->output_count = 0;
    if (app->pointer != NULL) {
        wl_pointer_destroy(app->pointer);
    }
    if (app->seat != NULL) {
        wl_seat_destroy(app->seat);
    }
    if (app->workspace_manager != NULL) {
        ext_workspace_manager_v1_destroy(app->workspace_manager);
    }
    if (app->toplevel_manager != NULL) {
        ext_foreign_toplevel_list_v1_destroy(app->toplevel_manager);
    }
    for (i = 0; i < app->workspace_count; i++) {
        free(app->workspaces[i].name);
        if (app->workspaces[i].handle != NULL) {
            ext_workspace_handle_v1_destroy(app->workspaces[i].handle);
        }
    }
    free(app->workspaces);
    app->workspaces = NULL;
    app->workspace_count = 0;
    for (i = 0; i < app->toplevel_count; i++) {
        free(app->toplevels[i].title);
        free(app->toplevels[i].app_id);
        free(app->toplevels[i].identifier);
        if (app->toplevels[i].handle != NULL) {
            ext_foreign_toplevel_handle_v1_destroy(
                app->toplevels[i].handle
            );
        }
    }
    free(app->toplevels);
    app->toplevels = NULL;
    app->toplevel_count = 0;
    if (app->layer_shell != NULL) {
        zwlr_layer_shell_v1_destroy(app->layer_shell);
    }
    if (app->xdg_wm_base != NULL) {
        xdg_wm_base_destroy(app->xdg_wm_base);
    }
    if (app->registry != NULL) {
        wl_registry_destroy(app->registry);
    }
    if (app->display != NULL) {
        wl_display_disconnect(app->display);
    }
}

void kite_wayland_set_pointer_output(
    KiteApp *app,
    KiteOutput *output,
    double x,
    double y
)
{
    app->pointer_output = output;
    app->pointer_x = x;
    app->pointer_y = y;
}

void kite_wayland_pointer_button(
    KiteApp *app,
    uint32_t button,
    uint32_t state
)
{
    size_t module_index;

    (void)button;
    if (state != WL_POINTER_BUTTON_STATE_PRESSED
        || (app->pointer_output == NULL && !app->pointer_settings)) {
        return;
    }
    if (app->pointer_settings) {
        kite_settings_pointer_button(
            app->settings,
            app->pointer_x,
            app->pointer_y
        );
        return;
    }
    module_index = kite_modules_hit(
        app->pointer_output,
        app->pointer_y
    );
    if (module_index != SIZE_MAX) {
        kite_modules_handle_click(
            app->pointer_output,
            module_index,
            app->pointer_y
        );
    }
}

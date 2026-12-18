#define _POSIX_C_SOURCE 200809L

#include "runtime.h"

#include "xdg-shell-client-protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct KiteSettings {
    KiteApp *app;
    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *xdg_toplevel;
    KiteSurfaceBuffer *buffer;
    int width;
    int height;
    uint32_t serial;
    size_t bar_index;
    bool configured;
    bool closed;
} KiteSettings;

static void settings_draw_text(
    cairo_t *cairo,
    const char *text,
    double x,
    double y,
    double r,
    double g,
    double b
)
{
    PangoLayout *layout;
    PangoFontDescription *font;

    if (text == NULL) {
        return;
    }
    layout = pango_cairo_create_layout(cairo);
    font = pango_font_description_from_string("Sans 13");
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, text, -1);
    cairo_move_to(cairo, x, y);
    cairo_set_source_rgb(cairo, r, g, b);
    pango_cairo_show_layout(cairo, layout);
    pango_font_description_free(font);
    g_object_unref(layout);
}

static void settings_render(KiteSettings *settings)
{
    KiteSurfaceBuffer *buffer;
    cairo_t *cairo;
    char text[128];
    const KiteTheme *theme;
    size_t i;

    if (!settings->configured || settings->width <= 0
        || settings->height <= 0) {
        return;
    }
    if (settings->buffer == NULL
        || settings->buffer->width != settings->width
        || settings->buffer->height != settings->height) {
        kite_render_buffer_destroy(settings->buffer);
        free(settings->buffer);
        settings->buffer = kite_render_buffer_create(
            settings->app->shm,
            settings->width,
            settings->height
        );
        if (settings->buffer == NULL) {
            fprintf(stderr, "kite: cannot create settings buffer\n");
            return;
        }
    }
    buffer = settings->buffer;
    cairo = buffer->cairo;
    theme = &settings->app->config->theme;
    cairo_set_source_rgba(
        cairo,
        theme->background.r,
        theme->background.g,
        theme->background.b,
        0.96
    );
    cairo_paint(cairo);
    cairo_set_source_rgba(cairo, 1.0, 1.0, 1.0, 0.10);
    cairo_rectangle(cairo, 0, 0, settings->width, 48);
    cairo_fill(cairo);
    settings_draw_text(cairo, "Kite Shell Settings", 24, 14, 1.0, 1.0, 1.0);

    cairo_set_source_rgba(cairo, 0.25, 0.55, 0.95, 0.85);
    cairo_rectangle(cairo, 24, 64, 120, 36);
    cairo_fill(cairo);
    settings_draw_text(cairo, "Add bar", 50, 74, 1.0, 1.0, 1.0);
    cairo_rectangle(cairo, 156, 64, 120, 36);
    cairo_fill(cairo);
    settings_draw_text(cairo, "Delete bar", 176, 74, 1.0, 1.0, 1.0);
    cairo_rectangle(cairo, 288, 64, 120, 36);
    cairo_fill(cairo);
    settings_draw_text(cairo, "Save", 331, 74, 1.0, 1.0, 1.0);

    if (settings->app->config->bar_count != 0
        && settings->bar_index < settings->app->config->bar_count) {
        KiteBarConfig *bar =
            &settings->app->config->bars[settings->bar_index];

        snprintf(
            text,
            sizeof(text),
            "Edge: %s",
            kite_edge_name(bar->edge)
        );
        settings_draw_text(cairo, text, 24, 124, 1.0, 1.0, 1.0);
        snprintf(
            text,
            sizeof(text),
            "Thickness: %d px",
            bar->thickness
        );
        settings_draw_text(cairo, text, 24, 166, 1.0, 1.0, 1.0);
        settings_draw_text(
            cairo,
            "Click edge to cycle; click thickness to adjust",
            24,
            204,
            0.72,
            0.76,
            0.82
        );
    }
    for (i = 0; i < settings->app->config->bar_count; i++) {
        KiteBarConfig *bar = &settings->app->config->bars[i];

        cairo_set_source_rgba(
            cairo,
            i == settings->bar_index ? 0.31 : 0.18,
            i == settings->bar_index ? 0.68 : 0.22,
            i == settings->bar_index ? 1.0 : 0.28,
            0.75
        );
        cairo_rectangle(cairo, 24, 252 + (double)i * 44, 320, 34);
        cairo_fill(cairo);
        settings_draw_text(
            cairo,
            bar->name != NULL ? bar->name : "Unnamed",
            38,
            260 + (double)i * 44,
            1.0,
            1.0,
            1.0
        );
    }
    cairo_surface_flush(buffer->cairo_surface);
    kite_render_buffer_attach(buffer, settings->surface);
    wl_surface_commit(settings->surface);
}

static void settings_surface_configure(
    void *data,
    struct xdg_surface *xdg_surface,
    uint32_t serial
)
{
    KiteSettings *settings = data;

    (void)xdg_surface;
    settings->serial = serial;
    settings->configured = true;
    xdg_surface_ack_configure(settings->xdg_surface, serial);
    settings_render(settings);
}

static const struct xdg_surface_listener settings_surface_listener = {
    .configure = settings_surface_configure,
};

static void settings_toplevel_configure(
    void *data,
    struct xdg_toplevel *toplevel,
    int32_t width,
    int32_t height,
    struct wl_array *states
)
{
    KiteSettings *settings = data;

    (void)toplevel;
    (void)states;
    settings->width = width > 0 ? width : 720;
    settings->height = height > 0 ? height : 480;
}

static void settings_toplevel_close(
    void *data,
    struct xdg_toplevel *toplevel
)
{
    KiteSettings *settings = data;

    (void)toplevel;
    settings->closed = true;
    settings->app->exit_requested = true;
}

static const struct xdg_toplevel_listener settings_toplevel_listener = {
    .configure = settings_toplevel_configure,
    .close = settings_toplevel_close,
};

static bool settings_save(KiteSettings *settings)
{
    char path[4096];
    char error[512];

    if (settings->app->config_path != NULL) {
        snprintf(path, sizeof(path), "%s", settings->app->config_path);
    } else {
        kite_config_resolve_path(path, sizeof(path));
    }
    if (!kite_config_write(
            path,
            settings->app->config,
            error,
            sizeof(error))) {
        fprintf(stderr, "kite: cannot save settings: %s\n", error);
        return false;
    }
    return kite_app_reload_config(settings->app);
}

bool kite_settings_create(KiteApp *app)
{
    KiteSettings *settings;

    if (app == NULL || app->xdg_wm_base == NULL) {
        return false;
    }
    settings = calloc(1, sizeof(*settings));
    if (settings == NULL) {
        return false;
    }
    settings->app = app;
    settings->width = 720;
    settings->height = 480;
    settings->surface = wl_compositor_create_surface(app->compositor);
    settings->xdg_surface = xdg_wm_base_get_xdg_surface(
        app->xdg_wm_base,
        settings->surface
    );
    if (settings->surface == NULL || settings->xdg_surface == NULL) {
        free(settings);
        return false;
    }
    wl_surface_set_user_data(settings->surface, settings);
    xdg_surface_add_listener(
        settings->xdg_surface,
        &settings_surface_listener,
        settings
    );
    settings->xdg_toplevel = xdg_surface_get_toplevel(settings->xdg_surface);
    xdg_toplevel_add_listener(
        settings->xdg_toplevel,
        &settings_toplevel_listener,
        settings
    );
    xdg_toplevel_set_title(settings->xdg_toplevel, "Kite Shell Settings");
    xdg_toplevel_set_app_id(settings->xdg_toplevel, "kite-shell-settings");
    wl_surface_commit(settings->surface);
    app->settings = settings;
    return true;
}

void kite_settings_destroy(KiteApp *app)
{
    KiteSettings *settings;

    if (app == NULL || app->settings == NULL) {
        return;
    }
    settings = app->settings;
    kite_render_buffer_destroy(settings->buffer);
    free(settings->buffer);
    if (settings->xdg_toplevel != NULL) {
        xdg_toplevel_destroy(settings->xdg_toplevel);
    }
    if (settings->xdg_surface != NULL) {
        xdg_surface_destroy(settings->xdg_surface);
    }
    if (settings->surface != NULL) {
        wl_surface_destroy(settings->surface);
    }
    free(settings);
    app->settings = NULL;
}

bool kite_settings_surface_matches(
    const struct KiteSettings *settings,
    struct wl_surface *surface
)
{
    const KiteSettings *typed = settings;

    return typed != NULL && typed->surface == surface;
}

void kite_settings_pointer_button(
    struct KiteSettings *settings,
    double x,
    double y
)
{
    KiteSettings *typed = settings;
    KiteBarConfig *bar;
    char name[64];

    if (typed == NULL || typed->app->config->bar_count == 0) {
        return;
    }
    bar = &typed->app->config->bars[typed->bar_index];
    if (y >= 64 && y <= 100) {
        if (x >= 24 && x <= 144) {
            snprintf(
                name,
                sizeof(name),
                "bar-%zu",
                typed->app->config->bar_count + 1
            );
            kite_config_add_bar(typed->app->config, name);
            typed->bar_index = typed->app->config->bar_count - 1;
        } else if (x >= 156 && x <= 276) {
            kite_config_delete_bar(
                typed->app->config,
                typed->bar_index
            );
            if (typed->bar_index >= typed->app->config->bar_count) {
                typed->bar_index = typed->app->config->bar_count - 1;
            }
        } else if (x >= 288 && x <= 408) {
            settings_save(typed);
        }
        settings_render(typed);
        return;
    }
    if (y >= 120 && y <= 150) {
        kite_config_set_bar_edge(
            typed->app->config,
            typed->bar_index,
            (bar->edge + 1) % 4
        );
    } else if (y >= 160 && y <= 190) {
        kite_config_set_bar_thickness(
            typed->app->config,
            typed->bar_index,
            bar->thickness + (x < 200 ? -8 : 8)
        );
    } else if (y >= 252) {
        size_t index = (size_t)((y - 252) / 44);

        if (index < typed->app->config->bar_count) {
            typed->bar_index = index;
        }
    }
    settings_render(typed);
}

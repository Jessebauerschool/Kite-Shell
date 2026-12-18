#define _GNU_SOURCE

#include "runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void buffer_release(
    void *data,
    struct wl_buffer *buffer
)
{
    (void)data;
    (void)buffer;
}

static const struct wl_buffer_listener buffer_listener = {
    .release = buffer_release,
};

static void frame_done(
    void *data,
    struct wl_callback *callback,
    uint32_t time
)
{
    KiteOutput *output = data;

    (void)time;
    if (output->frame_callback == callback) {
        output->frame_callback = NULL;
    }
    wl_callback_destroy(callback);
    output->frame_pending = false;
}

static const struct wl_callback_listener frame_listener = {
    .done = frame_done,
};

KiteSurfaceBuffer *kite_render_buffer_create(
    struct wl_shm *shm,
    int width,
    int height
)
{
    KiteSurfaceBuffer *buffer;
    struct wl_shm_pool *pool;
    int stride;
    size_t size;

    buffer = calloc(1, sizeof(*buffer));
    if (buffer == NULL) {
        return NULL;
    }
    stride = width * 4;
    size = (size_t)stride * (size_t)height;
    buffer->fd = memfd_create("kite-shell-buffer", MFD_CLOEXEC);
    if (buffer->fd < 0) {
        free(buffer);
        return NULL;
    }
    if (ftruncate(buffer->fd, (off_t)size) != 0) {
        close(buffer->fd);
        free(buffer);
        return NULL;
    }
    buffer->data = mmap(
        NULL,
        size,
        PROT_READ | PROT_WRITE,
        MAP_SHARED,
        buffer->fd,
        0
    );
    if (buffer->data == MAP_FAILED) {
        close(buffer->fd);
        free(buffer);
        return NULL;
    }
    buffer->pixels = buffer->data;
    buffer->width = width;
    buffer->height = height;
    buffer->stride = stride;
    buffer->size = size;
    pool = wl_shm_create_pool(shm, buffer->fd, (int)size);
    if (pool == NULL) {
        munmap(buffer->data, size);
        close(buffer->fd);
        free(buffer);
        return NULL;
    }
    buffer->buffer = wl_shm_pool_create_buffer(
        pool,
        0,
        width,
        height,
        stride,
        WL_SHM_FORMAT_ARGB8888
    );
    wl_shm_pool_destroy(pool);
    if (buffer->buffer == NULL) {
        munmap(buffer->data, size);
        close(buffer->fd);
        free(buffer);
        return NULL;
    }
    wl_buffer_add_listener(buffer->buffer, &buffer_listener, buffer);
    buffer->cairo_surface = cairo_image_surface_create_for_data(
        buffer->data,
        CAIRO_FORMAT_ARGB32,
        width,
        height,
        stride
    );
    if (cairo_surface_status(buffer->cairo_surface) != CAIRO_STATUS_SUCCESS) {
        wl_buffer_destroy(buffer->buffer);
        munmap(buffer->data, size);
        close(buffer->fd);
        free(buffer);
        return NULL;
    }
    buffer->cairo = cairo_create(buffer->cairo_surface);
    return buffer;
}

void kite_render_buffer_attach(
    KiteSurfaceBuffer *buffer,
    struct wl_surface *surface
)
{
    wl_surface_attach(surface, buffer->buffer, 0, 0);
    wl_surface_damage_buffer(
        surface,
        0,
        0,
        buffer->width,
        buffer->height
    );
}

static void round_rect(
    cairo_t *cairo,
    double x,
    double y,
    double width,
    double height,
    double radius
)
{
    cairo_new_sub_path(cairo);
    cairo_arc(cairo, x + width - radius, y + radius, radius, -M_PI_2, 0);
    cairo_arc(cairo, x + width - radius, y + height - radius, radius, 0, M_PI_2);
    cairo_arc(cairo, x + radius, y + height - radius, radius, M_PI_2, M_PI);
    cairo_arc(cairo, x + radius, y + radius, radius, M_PI, 3 * M_PI_2);
    cairo_close_path(cairo);
}

static void draw_text(
    cairo_t *cairo,
    const char *text,
    double x,
    double y,
    double r,
    double g,
    double b,
    double a,
    int size
)
{
    PangoLayout *layout;
    PangoFontDescription *font;

    if (text == NULL || text[0] == '\0') {
        return;
    }

    layout = pango_cairo_create_layout(cairo);
    font = pango_font_description_from_string("Sans");
    pango_font_description_set_size(font, size * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, text, -1);
    cairo_move_to(cairo, x, y);
    cairo_set_source_rgba(cairo, r, g, b, a);
    pango_cairo_show_layout(cairo, layout);
    pango_font_description_free(font);
    g_object_unref(layout);
}

static void draw_taskbar(
    cairo_t *cairo,
    const KiteOutput *output,
    double x,
    double y,
    double width,
    double height
)
{
    const KiteTheme *theme = &output->app->config->theme;
    size_t i;
    size_t group;
    size_t count;
    double item_y = y + 7;
    double item_height = 34;
    const char *workspace_name = "workspace";

    for (i = 0; i < output->app->workspace_count; i++) {
        if (output->app->workspaces[i].active) {
            workspace_name = output->app->workspaces[i].name != NULL
                ? output->app->workspaces[i].name
                : "workspace";
            break;
        }
    }

    for (i = 0; i < output->app->toplevel_count; i++) {
        const KiteToplevel *toplevel = &output->app->toplevels[i];
        const char *app_id = toplevel->app_id != NULL
            ? toplevel->app_id
            : "app";

        count = 0;
        for (group = 0; group < i; group++) {
            const char *previous = output->app->toplevels[group].app_id;

            if (previous != NULL && strcmp(previous, app_id) == 0) {
                break;
            }
        }
        if (group != i) {
            continue;
        }
        for (group = i; group < output->app->toplevel_count; group++) {
            const char *candidate =
                output->app->toplevels[group].app_id;

            if (candidate != NULL && strcmp(candidate, app_id) == 0) {
                count++;
            }
        }
        if (item_y + item_height > y + height) {
            break;
        }
        round_rect(cairo, x + 6, item_y, width - 12, item_height, 10);
        cairo_set_source_rgba(
            cairo,
            theme->background.r,
            theme->background.g,
            theme->background.b,
            0.92
        );
        cairo_fill(cairo);
        cairo_set_source_rgba(
            cairo,
            theme->highlight.r,
            theme->highlight.g,
            theme->highlight.b,
            theme->highlight.a * 0.45
        );
        cairo_set_line_width(cairo, 1);
        round_rect(cairo, x + 6, item_y, width - 12, item_height, 10);
        cairo_stroke(cairo);

        {
            char initial[2] = {app_id[0], '\0'};

            draw_text(
                cairo,
                initial,
                x + 14,
                item_y + 8,
                theme->foreground.r,
                theme->foreground.g,
                theme->foreground.b,
                theme->foreground.a,
                12
            );
            draw_text(
                cairo,
                workspace_name,
                x + 28,
                item_y + 10,
                theme->muted.r,
                theme->muted.g,
                theme->muted.b,
                theme->muted.a,
                8
            );
        }
        for (group = 0; group < count && group < 4; group++) {
            cairo_set_source_rgba(
                cairo,
                theme->accent.r,
                theme->accent.g,
                theme->accent.b,
                theme->accent.a
            );
            cairo_arc(
                cairo,
                x + width - 16 - (double)group * 7,
                item_y + item_height - 8,
                2,
                0,
                2 * M_PI
            );
            cairo_fill(cairo);
        }
        item_y += item_height + 5;
    }
}

static void draw_module(
    cairo_t *cairo,
    const KiteOutput *output,
    const KiteModuleConfig *module,
    const KiteModuleRuntime *runtime,
    int index,
    int module_height,
    int width
)
{
    const KiteTheme *theme = &output->app->config->theme;
    double y = 8.0 + (double)index * (double)module_height;
    double h = (double)module_height - 4.0;
    double inset = 8.0;

    round_rect(cairo, inset, y, (double)width - 2 * inset, h, 14);
    cairo_set_source_rgba(
        cairo,
        theme->background.r,
        theme->background.g,
        theme->background.b,
        theme->background.a
    );
    cairo_fill(cairo);
    round_rect(cairo, inset + 1, y + 1, (double)width - 2 * inset - 2, h - 2, 13);
    cairo_set_source_rgba(
        cairo,
        theme->highlight.r,
        theme->highlight.g,
        theme->highlight.b,
        theme->highlight.a * 0.35
    );
    cairo_set_line_width(cairo, 1);
    cairo_stroke(cairo);

    if (runtime->active) {
        cairo_set_source_rgba(
            cairo,
            theme->accent.r,
            theme->accent.g,
            theme->accent.b,
            theme->accent.a
        );
        cairo_rectangle(cairo, 4, y + 10, 3, h - 20);
        cairo_fill(cairo);
    }
    draw_text(
        cairo,
        module->label != NULL ? module->label : kite_module_type_name(module->type),
        12,
        y + 9,
        theme->foreground.r,
        theme->foreground.g,
        theme->foreground.b,
        theme->foreground.a,
        9
    );
    if (module->type == KITE_MODULE_TASKBAR) {
        draw_taskbar(cairo, output, 0, y, (double)width, h);
        return;
    }
    draw_text(
        cairo,
        runtime->status,
        12,
        y + 29,
        theme->muted.r,
        theme->muted.g,
        theme->muted.b,
        theme->muted.a,
        10
    );
}

void kite_render_output(KiteOutput *output)
{
    KiteSurfaceBuffer *buffer;
    cairo_t *cairo;
    int width;
    int height;
    int module_height;
    size_t i;

    if (output == NULL || output->surface == NULL
        || output->bar == NULL || !output->configured
        || output->frame_pending) {
        return;
    }
    kite_modules_update_output(output);
    width = output->bar->edge == KITE_EDGE_TOP
        || output->bar->edge == KITE_EDGE_BOTTOM
        ? output->width
        : output->bar->thickness;
    height = output->bar->edge == KITE_EDGE_TOP
        || output->bar->edge == KITE_EDGE_BOTTOM
        ? output->bar->thickness
        : output->height;
    if (output->buffer == NULL
        || output->buffer->width != width
        || output->buffer->height != height) {
        kite_render_buffer_destroy(output->buffer);
        free(output->buffer);
        output->buffer = NULL;
        output->buffer = kite_render_buffer_create(
            output->app->shm,
            width,
            height
        );
        if (output->buffer == NULL) {
            fprintf(stderr, "kite: cannot create render buffer\n");
            return;
        }
    }
    buffer = output->buffer;
    cairo = buffer->cairo;
    cairo_set_operator(cairo, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cairo);
    cairo_set_operator(cairo, CAIRO_OPERATOR_OVER);
    cairo_set_source_rgba(
        cairo,
        output->app->config->theme.background.r,
        output->app->config->theme.background.g,
        output->app->config->theme.background.b,
        output->app->config->theme.background.a * 0.72
    );
    cairo_paint(cairo);

    module_height = output->bar->module_count == 0
        ? 0
        : (height - 16) / (int)output->bar->module_count;
    for (i = 0; i < output->bar->module_count; i++) {
        draw_module(
            cairo,
            output,
            &output->bar->modules[i],
            &output->modules[i],
            (int)i,
            module_height,
            width
        );
    }
    cairo_surface_flush(buffer->cairo_surface);
    kite_render_buffer_attach(buffer, output->surface);
    output->frame_callback = wl_surface_frame(output->surface);
    wl_callback_add_listener(
        output->frame_callback,
        &frame_listener,
        output
    );
    output->frame_pending = true;
    wl_surface_commit(output->surface);
}

void kite_render_buffer_destroy(KiteSurfaceBuffer *buffer)
{
    if (buffer == NULL) {
        return;
    }
    if (buffer->cairo != NULL) {
        cairo_destroy(buffer->cairo);
    }
    if (buffer->cairo_surface != NULL) {
        cairo_surface_destroy(buffer->cairo_surface);
    }
    if (buffer->buffer != NULL) {
        wl_buffer_destroy(buffer->buffer);
    }
    if (buffer->data != MAP_FAILED && buffer->data != NULL) {
        munmap(buffer->data, buffer->size);
    }
    if (buffer->fd >= 0) {
        close(buffer->fd);
    }
}

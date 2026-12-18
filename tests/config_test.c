#define _POSIX_C_SOURCE 200809L

#include "kite.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int write_config(const char *path)
{
    static const char text[] =
        "return {\n"
        "  theme = { radius = 18 },\n"
        "  bars = {\n"
        "    {\n"
        "      name = \"test\",\n"
        "      edge = \"left\",\n"
        "      thickness = 72,\n"
        "      exclusive = true,\n"
        "      modules = {\n"
        "        { type = \"launcher\", command = { \"rofi\", \"-show\", \"drun\" } },\n"
        "        { type = \"clock\", format = \"%H:%M\" },\n"
        "      },\n"
        "    },\n"
        "  },\n"
        "}\n";
    FILE *file = fopen(path, "w");

    if (file == NULL) {
        return 1;
    }
    if (fwrite(text, sizeof(text) - 1, 1, file) != 1) {
        fclose(file);
        return 1;
    }
    return fclose(file) == 0 ? 0 : 1;
}

static int test_load_and_write(void)
{
    char source[] = "/tmp/kite-config-source-XXXXXX";
    char output[] = "/tmp/kite-config-output-XXXXXX";
    char error[512];
    KiteConfig *config = NULL;
    KiteConfig *saved = NULL;
    int source_fd;
    int output_fd;

    source_fd = mkstemp(source);
    output_fd = mkstemp(output);
    if (source_fd < 0 || output_fd < 0) {
        return 1;
    }
    close(source_fd);
    close(output_fd);
    if (write_config(source) != 0
        || !kite_config_load(source, &config, error, sizeof(error))) {
        fprintf(stderr, "load failed: %s\n", error);
        return 1;
    }
    if (config->bar_count != 1
        || config->bars[0].edge != KITE_EDGE_LEFT
        || config->bars[0].thickness != 72
        || config->bars[0].module_count != 2
        || config->bars[0].modules[0].command.argc != 3
        || strcmp(config->bars[0].modules[0].command.argv[0], "rofi") != 0) {
        fprintf(stderr, "parsed values differ\n");
        return 1;
    }
    if (!kite_config_add_bar(config, "second")
        || config->bar_count != 2
        || !kite_config_set_bar_edge(
            config,
            1,
            KITE_EDGE_BOTTOM
        )
        || !kite_config_set_bar_thickness(config, 1, 80)
        || config->bars[1].edge != KITE_EDGE_BOTTOM
        || config->bars[1].thickness != 80
        || !kite_config_delete_bar(config, 1)
        || config->bar_count != 1) {
        fprintf(stderr, "bar editing failed\n");
        return 1;
    }
    if (!kite_config_set_theme_radius(config, 30)
        || config->theme.radius != 30
        || !kite_config_cycle_theme(config)
        || config->theme.accent.r != 0.53) {
        fprintf(stderr, "theme editing failed\n");
        return 1;
    }
    if (!kite_config_add_module(
            config,
            0,
            KITE_MODULE_CLOCK
        )
        || config->bars[0].module_count != 3
        || !kite_config_set_module_interval(config, 0, 2, 5)
        || config->bars[0].modules[2].interval != 5
        || !kite_config_set_module_type(
            config,
            0,
            2,
            KITE_MODULE_NOTIFICATIONS
        )
        || config->bars[0].modules[2].type
            != KITE_MODULE_NOTIFICATIONS
        || !kite_config_move_module(config, 0, 2, -1)
        || config->bars[0].modules[1].type
            != KITE_MODULE_NOTIFICATIONS
        || !kite_config_delete_module(config, 0, 1)
        || config->bars[0].module_count != 2) {
        fprintf(stderr, "module editing failed\n");
        return 1;
    }
    if (!kite_config_write(output, config, error, sizeof(error))) {
        fprintf(stderr, "write failed: %s\n", error);
        return 1;
    }
    if (!kite_config_load(output, &saved, error, sizeof(error))) {
        fprintf(stderr, "saved load failed: %s\n", error);
        return 1;
    }
    if (saved->bars[0].module_count != 2
        || saved->bars[0].modules[1].format == NULL
        || strcmp(saved->bars[0].modules[1].format, "%H:%M") != 0) {
        fprintf(stderr, "saved values differ\n");
        return 1;
    }
    kite_config_free(saved);
    kite_config_free(config);
    unlink(source);
    unlink(output);
    return 0;
}

static int test_invalid_config(void)
{
    char path[] = "/tmp/kite-config-invalid-XXXXXX";
    char error[512];
    KiteConfig *config = NULL;
    int fd;
    FILE *file;

    fd = mkstemp(path);
    if (fd < 0) {
        return 1;
    }
    file = fdopen(fd, "w");
    if (file == NULL) {
        close(fd);
        return 1;
    }
    fputs("return { bars = { { modules = { { type = \"unknown\" } } } } }\n",
          file);
    fclose(file);
    if (kite_config_load(path, &config, error, sizeof(error))) {
        fprintf(stderr, "invalid config was accepted\n");
        return 1;
    }
    if (config != NULL || error[0] == '\0') {
        fprintf(stderr, "invalid config error is missing\n");
        return 1;
    }
    unlink(path);
    return 0;
}

int main(void)
{
    if (test_load_and_write() != 0 || test_invalid_config() != 0) {
        return 1;
    }
    puts("config tests passed");
    return 0;
}

#ifndef KITE_H
#define KITE_H

#include <stdbool.h>
#include <stddef.h>

struct lua_State;

typedef enum KiteEdge {
    KITE_EDGE_TOP,
    KITE_EDGE_RIGHT,
    KITE_EDGE_BOTTOM,
    KITE_EDGE_LEFT,
} KiteEdge;

typedef enum KiteModuleType {
    KITE_MODULE_WORKSPACES,
    KITE_MODULE_LAUNCHER,
    KITE_MODULE_TASKBAR,
    KITE_MODULE_CLOCK,
    KITE_MODULE_INTERNET,
    KITE_MODULE_BLUETOOTH,
    KITE_MODULE_CLIPBOARD,
    KITE_MODULE_VOLUME,
    KITE_MODULE_WALLPAPER,
    KITE_MODULE_POWER,
    KITE_MODULE_NOTIFICATIONS,
    KITE_MODULE_COUNT,
} KiteModuleType;

typedef enum KitePowerAction {
    KITE_POWER_SHUTDOWN,
    KITE_POWER_RESTART,
    KITE_POWER_LOGOUT,
} KitePowerAction;

typedef struct KiteCommand {
    char **argv;
    size_t argc;
} KiteCommand;

typedef struct KiteModuleConfig {
    KiteModuleType type;
    char *label;
    char *format;
    char *action;
    int interval;
    KiteCommand command;
    int lua_action_ref;
} KiteModuleConfig;

typedef struct KiteBarConfig {
    char *name;
    char *screen;
    KiteEdge edge;
    int thickness;
    bool exclusive;
    KiteModuleConfig *modules;
    size_t module_count;
} KiteBarConfig;

typedef struct KiteColor {
    double r;
    double g;
    double b;
    double a;
} KiteColor;

typedef struct KiteTheme {
    KiteColor background;
    KiteColor highlight;
    KiteColor foreground;
    KiteColor muted;
    KiteColor accent;
    int radius;
} KiteTheme;

typedef struct KiteConfig {
    struct lua_State *lua;
    int lua_config_ref;
    char *path;
    KiteTheme theme;
    KiteBarConfig *bars;
    size_t bar_count;
    char error[512];
} KiteConfig;

typedef struct KiteAppOptions {
    const char *config_path;
    bool settings_only;
} KiteAppOptions;

bool kite_config_load(
    const char *path,
    KiteConfig **config,
    char *error,
    size_t error_size
);
bool kite_config_load_default(
    KiteConfig **config,
    char *error,
    size_t error_size
);
bool kite_config_clone(
    const KiteConfig *source,
    KiteConfig **clone,
    char *error,
    size_t error_size
);
bool kite_config_write(
    const char *path,
    const KiteConfig *config,
    char *error,
    size_t error_size
);
bool kite_config_add_bar(
    KiteConfig *config,
    const char *name
);
bool kite_config_delete_bar(
    KiteConfig *config,
    size_t index
);
bool kite_config_set_bar_edge(
    KiteConfig *config,
    size_t index,
    KiteEdge edge
);
bool kite_config_set_bar_thickness(
    KiteConfig *config,
    size_t index,
    int thickness
);
bool kite_config_add_module(
    KiteConfig *config,
    size_t bar_index,
    KiteModuleType type
);
bool kite_config_delete_module(
    KiteConfig *config,
    size_t bar_index,
    size_t module_index
);
bool kite_config_move_module(
    KiteConfig *config,
    size_t bar_index,
    size_t module_index,
    int direction
);
bool kite_config_set_module_type(
    KiteConfig *config,
    size_t bar_index,
    size_t module_index,
    KiteModuleType type
);
bool kite_config_set_module_interval(
    KiteConfig *config,
    size_t bar_index,
    size_t module_index,
    int interval
);
bool kite_config_set_theme_radius(
    KiteConfig *config,
    int radius
);
bool kite_config_cycle_theme(KiteConfig *config);
bool kite_config_run_module_action(
    const KiteConfig *config,
    const KiteModuleConfig *module
);
void kite_config_free(KiteConfig *config);
const char *kite_config_resolve_path(
    char *buffer,
    size_t buffer_size
);

const char *kite_module_type_name(KiteModuleType type);
bool kite_module_type_from_string(
    const char *name,
    KiteModuleType *type
);
KiteEdge kite_edge_from_string(const char *name);
const char *kite_edge_name(KiteEdge edge);

bool kite_action_run(const char *const argv[]);
bool kite_action_power(KitePowerAction action);
bool kite_action_open_settings(void);
bool kite_action_module(const KiteModuleConfig *module);
bool kite_action_focus_app(const char *app_id);

int kite_app_run(const KiteAppOptions *options);

#endif

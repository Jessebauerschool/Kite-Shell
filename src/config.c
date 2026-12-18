#define _POSIX_C_SOURCE 200809L

#include "kite.h"
#include "config.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

static void config_set_error(
    char *error,
    size_t error_size,
    const char *format,
    ...
);

static void config_free_command(KiteCommand *command)
{
    size_t i;

    if (command->argv == NULL) {
        return;
    }
    for (i = 0; i < command->argc; i++) {
        free(command->argv[i]);
    }
    free(command->argv);
    command->argv = NULL;
    command->argc = 0;
}

static void config_free_module(KiteModuleConfig *module)
{
    free(module->label);
    free(module->format);
    free(module->action);
    config_free_command(&module->command);
    module->label = NULL;
    module->format = NULL;
    module->action = NULL;
}

static void config_free_bar(KiteBarConfig *bar)
{
    size_t i;

    free(bar->name);
    free(bar->screen);
    for (i = 0; i < bar->module_count; i++) {
        config_free_module(&bar->modules[i]);
    }
    free(bar->modules);
    bar->name = NULL;
    bar->screen = NULL;
    bar->modules = NULL;
    bar->module_count = 0;
}

static bool config_copy_string(char **destination, const char *source)
{
    char *copy;

    if (source == NULL) {
        *destination = NULL;
        return true;
    }
    copy = strdup(source);
    if (copy == NULL) {
        return false;
    }
    *destination = copy;
    return true;
}

static bool config_copy_command(
    KiteCommand *destination,
    const KiteCommand *source
)
{
    size_t i;

    destination->argv = calloc(source->argc + 1, sizeof(*destination->argv));
    if (destination->argv == NULL) {
        return false;
    }
    destination->argc = source->argc;
    for (i = 0; i < source->argc; i++) {
        destination->argv[i] = strdup(source->argv[i]);
        if (destination->argv[i] == NULL) {
            config_free_command(destination);
            return false;
        }
    }
    destination->argv[source->argc] = NULL;
    return true;
}

static bool config_clone_module(
    KiteModuleConfig *destination,
    const KiteModuleConfig *source
)
{
    memset(destination, 0, sizeof(*destination));
    destination->type = source->type;
    destination->interval = source->interval;
    destination->lua_action_ref = LUA_NOREF;
    if (!config_copy_string(&destination->label, source->label)
        || !config_copy_string(&destination->format, source->format)
        || !config_copy_string(&destination->action, source->action)
        || !config_copy_command(&destination->command, &source->command)) {
        config_free_module(destination);
        return false;
    }
    return true;
}

static bool config_clone_bar(
    KiteBarConfig *destination,
    const KiteBarConfig *source
)
{
    size_t i;

    memset(destination, 0, sizeof(*destination));
    destination->edge = source->edge;
    destination->thickness = source->thickness;
    destination->exclusive = source->exclusive;
    if (!config_copy_string(&destination->name, source->name)
        || !config_copy_string(&destination->screen, source->screen)) {
        config_free_bar(destination);
        return false;
    }
    destination->modules = calloc(
        source->module_count,
        sizeof(*destination->modules)
    );
    if (destination->modules == NULL && source->module_count != 0) {
        config_free_bar(destination);
        return false;
    }
    destination->module_count = source->module_count;
    for (i = 0; i < source->module_count; i++) {
        if (!config_clone_module(
                &destination->modules[i],
                &source->modules[i])) {
            config_free_bar(destination);
            return false;
        }
    }
    return true;
}

static bool config_parse_string(
    lua_State *lua,
    int table_index,
    const char *key,
    char **value,
    char *error,
    size_t error_size
)
{
    const char *string;

    lua_getfield(lua, table_index, key);
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        *value = NULL;
        return true;
    }
    if (!lua_isstring(lua, -1)) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "%s must be a string", key);
        return false;
    }
    string = lua_tostring(lua, -1);
    *value = strdup(string);
    lua_pop(lua, 1);
    if (*value == NULL) {
        config_set_error(error, error_size, "out of memory");
        return false;
    }
    return true;
}

static bool config_parse_integer(
    lua_State *lua,
    int table_index,
    const char *key,
    int *value,
    int minimum,
    int maximum,
    char *error,
    size_t error_size
)
{
    lua_Integer integer;

    lua_getfield(lua, table_index, key);
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        return true;
    }
    if (!lua_isinteger(lua, -1)) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "%s must be an integer", key);
        return false;
    }
    integer = lua_tointeger(lua, -1);
    lua_pop(lua, 1);
    if (integer < minimum || integer > maximum) {
        config_set_error(
            error,
            error_size,
            "%s must be from %d to %d",
            key,
            minimum,
            maximum
        );
        return false;
    }
    *value = (int)integer;
    return true;
}

static bool config_parse_boolean(
    lua_State *lua,
    int table_index,
    const char *key,
    bool *value,
    char *error,
    size_t error_size
)
{
    lua_getfield(lua, table_index, key);
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        return true;
    }
    if (!lua_isboolean(lua, -1)) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "%s must be a boolean", key);
        return false;
    }
    *value = lua_toboolean(lua, -1);
    lua_pop(lua, 1);
    return true;
}

static bool config_parse_color(
    lua_State *lua,
    int table_index,
    const char *key,
    KiteColor *color,
    char *error,
    size_t error_size
)
{
    double values[4] = {0.0, 0.0, 0.0, 1.0};
    size_t i;

    lua_getfield(lua, table_index, key);
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        return true;
    }
    if (!lua_istable(lua, -1)) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "%s must be a color table", key);
        return false;
    }
    for (i = 0; i < 4; i++) {
        lua_rawgeti(lua, -1, (lua_Integer)i + 1);
        if (!lua_isnumber(lua, -1)) {
            lua_pop(lua, 2);
            config_set_error(
                error,
                error_size,
                "%s must contain four numbers",
                key
            );
            return false;
        }
        values[i] = lua_tonumber(lua, -1);
        lua_pop(lua, 1);
        if (values[i] < 0.0 || values[i] > 1.0) {
            lua_pop(lua, 1);
            config_set_error(
                error,
                error_size,
                "%s values must be from 0 to 1",
                key
            );
            return false;
        }
    }
    lua_pop(lua, 1);
    color->r = values[0];
    color->g = values[1];
    color->b = values[2];
    color->a = values[3];
    return true;
}

static bool config_parse_theme(
    lua_State *lua,
    int config_index,
    KiteTheme *theme,
    char *error,
    size_t error_size
)
{
    theme->background = (KiteColor){0.12, 0.14, 0.18, 0.72};
    theme->highlight = (KiteColor){1.0, 1.0, 1.0, 0.20};
    theme->foreground = (KiteColor){0.95, 0.97, 1.0, 1.0};
    theme->muted = (KiteColor){0.68, 0.72, 0.78, 1.0};
    theme->accent = (KiteColor){0.31, 0.68, 1.0, 1.0};
    theme->radius = 22;

    lua_getfield(lua, config_index, "theme");
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        return true;
    }
    if (!lua_istable(lua, -1)) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "theme must be a table");
        return false;
    }
    if (!config_parse_color(
            lua, -1, "background", &theme->background, error, error_size)
        || !config_parse_color(
            lua, -1, "highlight", &theme->highlight, error, error_size)
        || !config_parse_color(
            lua, -1, "foreground", &theme->foreground, error, error_size)
        || !config_parse_color(
            lua, -1, "muted", &theme->muted, error, error_size)
        || !config_parse_color(
            lua, -1, "accent", &theme->accent, error, error_size)
        || !config_parse_integer(
            lua,
            -1,
            "radius",
            &theme->radius,
            0,
            128,
            error,
            error_size)) {
        lua_pop(lua, 1);
        return false;
    }
    lua_pop(lua, 1);
    return true;
}

static bool config_parse_command(
    lua_State *lua,
    int table_index,
    KiteCommand *command,
    char *error,
    size_t error_size
)
{
    lua_Integer count;
    lua_Integer i;

    command->argv = NULL;
    command->argc = 0;
    lua_getfield(lua, table_index, "command");
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        return true;
    }
    if (!lua_istable(lua, -1)) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "command must be an argv table");
        return false;
    }
    count = lua_rawlen(lua, -1);
    if (count <= 0 || count > 64) {
        lua_pop(lua, 1);
        config_set_error(
            error,
            error_size,
            "command must contain from 1 to 64 arguments"
        );
        return false;
    }
    command->argv = calloc((size_t)count + 1, sizeof(*command->argv));
    if (command->argv == NULL) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "out of memory");
        return false;
    }
    command->argc = (size_t)count;
    for (i = 1; i <= count; i++) {
        lua_rawgeti(lua, -1, i);
        if (!lua_isstring(lua, -1)) {
            lua_pop(lua, 2);
            config_free_command(command);
            config_set_error(
                error,
                error_size,
                "command arguments must be strings"
            );
            return false;
        }
        command->argv[(size_t)i - 1] = strdup(lua_tostring(lua, -1));
        lua_pop(lua, 1);
        if (command->argv[(size_t)i - 1] == NULL) {
            lua_pop(lua, 1);
            config_free_command(command);
            config_set_error(error, error_size, "out of memory");
            return false;
        }
    }
    command->argv[(size_t)count] = NULL;
    lua_pop(lua, 1);
    return true;
}

static bool config_parse_module(
    lua_State *lua,
    int module_index,
    KiteModuleConfig *module,
    char *error,
    size_t error_size
)
{
    char *type_name = NULL;
    KiteModuleType type;

    memset(module, 0, sizeof(*module));
    module->lua_action_ref = LUA_NOREF;
    module->interval = 1;
    if (!config_parse_string(
            lua, module_index, "type", &type_name, error, error_size)
        || type_name == NULL
        || !kite_module_type_from_string(type_name, &type)) {
        free(type_name);
        if (error[0] == '\0') {
            config_set_error(error, error_size, "module type is required");
        }
        return false;
    }
    free(type_name);
    module->type = type;
    if (!config_parse_string(
            lua, module_index, "label", &module->label, error, error_size)
        || !config_parse_string(
            lua, module_index, "format", &module->format, error, error_size)
        || !config_parse_string(
            lua, module_index, "action", &module->action, error, error_size)
        || !config_parse_integer(
            lua,
            module_index,
            "interval",
            &module->interval,
            1,
            3600,
            error,
            error_size)
        || !config_parse_command(
            lua,
            module_index,
            &module->command,
            error,
            error_size)) {
        config_free_module(module);
        return false;
    }
    lua_getfield(lua, module_index, "on_click");
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
    } else if (lua_isfunction(lua, -1)) {
        module->lua_action_ref = luaL_ref(lua, LUA_REGISTRYINDEX);
    } else {
        lua_pop(lua, 1);
        config_free_module(module);
        config_set_error(
            error,
            error_size,
            "on_click must be a function"
        );
        return false;
    }
    return true;
}

static bool config_parse_bar(
    lua_State *lua,
    int bar_index,
    KiteBarConfig *bar,
    char *error,
    size_t error_size
)
{
    char *edge_name = NULL;
    lua_Integer module_count;
    lua_Integer i;

    memset(bar, 0, sizeof(*bar));
    bar->edge = KITE_EDGE_RIGHT;
    bar->thickness = 64;
    bar->exclusive = true;
    if (!config_parse_string(
            lua, bar_index, "name", &bar->name, error, error_size)
        || !config_parse_string(
            lua, bar_index, "screen", &bar->screen, error, error_size)
        || !config_parse_string(
            lua, bar_index, "edge", &edge_name, error, error_size)
        || !config_parse_integer(
            lua,
            bar_index,
            "thickness",
            &bar->thickness,
            32,
            512,
            error,
            error_size)
        || !config_parse_boolean(
            lua,
            bar_index,
            "exclusive",
            &bar->exclusive,
            error,
            error_size)) {
        free(edge_name);
        config_free_bar(bar);
        return false;
    }
    if (edge_name != NULL) {
        bar->edge = kite_edge_from_string(edge_name);
        free(edge_name);
    }
    lua_getfield(lua, bar_index, "modules");
    if (!lua_istable(lua, -1)) {
        lua_pop(lua, 1);
        config_free_bar(bar);
        config_set_error(error, error_size, "bar modules must be a table");
        return false;
    }
    module_count = lua_rawlen(lua, -1);
    if (module_count > 64) {
        lua_pop(lua, 1);
        config_free_bar(bar);
        config_set_error(
            error,
            error_size,
            "a bar cannot have more than 64 modules"
        );
        return false;
    }
    bar->modules = calloc((size_t)module_count, sizeof(*bar->modules));
    if (bar->modules == NULL && module_count != 0) {
        lua_pop(lua, 1);
        config_free_bar(bar);
        config_set_error(error, error_size, "out of memory");
        return false;
    }
    bar->module_count = (size_t)module_count;
    for (i = 1; i <= module_count; i++) {
        lua_rawgeti(lua, -1, i);
        if (!lua_istable(lua, -1)) {
            lua_pop(lua, 2);
            config_free_bar(bar);
            config_set_error(
                error,
                error_size,
                "module %lld must be a table",
                (long long)i
            );
            return false;
        }
        if (!config_parse_module(
                lua,
                -1,
                &bar->modules[(size_t)i - 1],
                error,
                error_size)) {
            lua_pop(lua, 2);
            config_free_bar(bar);
            return false;
        }
        lua_pop(lua, 1);
    }
    lua_pop(lua, 1);
    return true;
}

static bool config_parse_bars(
    lua_State *lua,
    int config_index,
    KiteConfig *config,
    char *error,
    size_t error_size
)
{
    lua_Integer bar_count;
    lua_Integer i;

    lua_getfield(lua, config_index, "bars");
    if (!lua_istable(lua, -1)) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "bars must be a table");
        return false;
    }
    bar_count = lua_rawlen(lua, -1);
    if (bar_count <= 0 || bar_count > 16) {
        lua_pop(lua, 1);
        config_set_error(
            error,
            error_size,
            "bars must contain from 1 to 16 entries"
        );
        return false;
    }
    config->bars = calloc((size_t)bar_count, sizeof(*config->bars));
    if (config->bars == NULL) {
        lua_pop(lua, 1);
        config_set_error(error, error_size, "out of memory");
        return false;
    }
    config->bar_count = (size_t)bar_count;
    for (i = 1; i <= bar_count; i++) {
        lua_rawgeti(lua, -1, i);
        if (!lua_istable(lua, -1)) {
            lua_pop(lua, 2);
            config_set_error(
                error,
                error_size,
                "bar %lld must be a table",
                (long long)i
            );
            return false;
        }
        if (!config_parse_bar(
                lua,
                -1,
                &config->bars[(size_t)i - 1],
                error,
                error_size)) {
            lua_pop(lua, 2);
            return false;
        }
        lua_pop(lua, 1);
    }
    lua_pop(lua, 1);
    return true;
}

static int config_lua_read_only_new_index(lua_State *lua)
{
    return luaL_error(lua, "kite.shell.state is read-only");
}

static void config_install_state(lua_State *lua)
{
    lua_newtable(lua);
    lua_pushstring(lua, KITE_VERSION);
    lua_setfield(lua, -2, "version");
    lua_newtable(lua);
    lua_setfield(lua, -2, "outputs");
    lua_newtable(lua);
    lua_setfield(lua, -2, "workspaces");
    lua_newtable(lua);
    lua_setfield(lua, -2, "toplevels");

    lua_newtable(lua);
    lua_pushcfunction(lua, config_lua_read_only_new_index);
    lua_setfield(lua, -2, "__newindex");
    lua_setmetatable(lua, -2);
}

static bool config_parse_argv(
    lua_State *lua,
    int table_index,
    char ***argv,
    size_t *argc
)
{
    lua_Integer count;
    lua_Integer i;

    count = lua_rawlen(lua, table_index);
    if (count <= 0 || count > 64) {
        return false;
    }
    *argv = calloc((size_t)count + 1, sizeof(**argv));
    if (*argv == NULL) {
        return false;
    }
    *argc = (size_t)count;
    for (i = 1; i <= count; i++) {
        lua_rawgeti(lua, table_index, i);
        if (!lua_isstring(lua, -1)) {
            lua_pop(lua, 1);
            return false;
        }
        (*argv)[(size_t)i - 1] = strdup(lua_tostring(lua, -1));
        lua_pop(lua, 1);
        if ((*argv)[(size_t)i - 1] == NULL) {
            return false;
        }
    }
    (*argv)[(size_t)count] = NULL;
    return true;
}

static int config_lua_action(lua_State *lua)
{
    const char *name = luaL_checkstring(lua, 1);
    char **argv = NULL;
    size_t argc = 0;
    bool result = false;

    if (strcmp(name, "run") == 0) {
        luaL_checktype(lua, 2, LUA_TTABLE);
        if (config_parse_argv(lua, 2, &argv, &argc)) {
            result = kite_action_run((const char *const *)argv);
        }
        while (argc != 0) {
            free(argv[--argc]);
        }
        free(argv);
    } else if (strcmp(name, "poweroff") == 0) {
        result = kite_action_power(KITE_POWER_SHUTDOWN);
    } else if (strcmp(name, "reboot") == 0) {
        result = kite_action_power(KITE_POWER_RESTART);
    } else if (strcmp(name, "logout") == 0) {
        result = kite_action_power(KITE_POWER_LOGOUT);
    } else if (strcmp(name, "settings") == 0) {
        result = kite_action_open_settings();
    } else {
        return luaL_error(lua, "unknown kite.action: %s", name);
    }
    lua_pushboolean(lua, result);
    return 1;
}

static void config_install_api(lua_State *lua)
{
    lua_newtable(lua);
    lua_pushcfunction(lua, config_lua_action);
    lua_setfield(lua, -2, "action");

    lua_newtable(lua);
    lua_pushstring(lua, "shell");
    lua_setfield(lua, -2, "name");
    config_install_state(lua);
    lua_setfield(lua, -2, "state");
    lua_setfield(lua, -2, "shell");
    lua_setglobal(lua, "kite");
}

static bool config_parse(
    lua_State *lua,
    KiteConfig *config,
    char *error,
    size_t error_size
)
{
    if (!lua_istable(lua, -1)) {
        config_set_error(error, error_size, "config must return a table");
        return false;
    }
    if (!config_parse_theme(
            lua, -1, &config->theme, error, error_size)
        || !config_parse_bars(
            lua,
            -1,
            config,
            error,
            error_size)) {
        return false;
    }
    config->lua_config_ref = luaL_ref(lua, LUA_REGISTRYINDEX);
    return true;
}

static bool config_load_file(
    const char *path,
    KiteConfig *config,
    char *error,
    size_t error_size
)
{
    lua_State *lua;
    int status;

    lua = luaL_newstate();
    if (lua == NULL) {
        config_set_error(error, error_size, "cannot create Lua state");
        return false;
    }
    luaL_openlibs(lua);
    config_install_api(lua);
    status = luaL_loadfile(lua, path);
    if (status != LUA_OK) {
        config_set_error(
            error,
            error_size,
            "cannot load %s: %s",
            path,
            lua_tostring(lua, -1)
        );
        lua_close(lua);
        return false;
    }
    status = lua_pcall(lua, 0, 1, 0);
    if (status != LUA_OK) {
        config_set_error(
            error,
            error_size,
            "cannot execute %s: %s",
            path,
            lua_tostring(lua, -1)
        );
        lua_close(lua);
        return false;
    }
    config->lua = lua;
    config->path = strdup(path);
    if (config->path == NULL) {
        config_set_error(error, error_size, "out of memory");
        lua_close(lua);
        config->lua = NULL;
        return false;
    }
    if (!config_parse(lua, config, error, error_size)) {
        lua_close(lua);
        config->lua = NULL;
        return false;
    }
    return true;
}

static bool config_make_dirs(const char *path)
{
    char *copy;
    char *cursor;

    copy = strdup(path);
    if (copy == NULL) {
        return false;
    }
    cursor = copy + 1;
    while (*cursor != '\0') {
        if (*cursor == '/') {
            *cursor = '\0';
            if (mkdir(copy, 0700) != 0 && errno != EEXIST) {
                free(copy);
                return false;
            }
            *cursor = '/';
        }
        cursor++;
    }
    free(copy);
    return true;
}

static bool config_write_string(FILE *file, const char *string)
{
    const unsigned char *cursor = (const unsigned char *)string;

    if (fputc('"', file) == EOF) {
        return false;
    }
    while (*cursor != '\0') {
        switch (*cursor) {
            case '"':
            case '\\':
                if (fputc('\\', file) == EOF
                    || fputc(*cursor, file) == EOF) {
                    return false;
                }
                break;
            case '\n':
                if (fputs("\\n", file) == EOF) {
                    return false;
                }
                break;
            case '\r':
                if (fputs("\\r", file) == EOF) {
                    return false;
                }
                break;
            default:
                if (*cursor < 0x20 || fputc(*cursor, file) == EOF) {
                    return false;
                }
                break;
        }
        cursor++;
    }
    return fputc('"', file) != EOF;
}

static bool config_write_color(FILE *file, const KiteColor *color)
{
    return fprintf(
        file,
        "{ %.6f, %.6f, %.6f, %.6f }",
        color->r,
        color->g,
        color->b,
        color->a
    ) >= 0;
}

static bool config_write_command(FILE *file, const KiteCommand *command)
{
    size_t i;

    if (fputs("{ ", file) == EOF) {
        return false;
    }
    for (i = 0; i < command->argc; i++) {
        if (i != 0 && fputs(", ", file) == EOF) {
            return false;
        }
        if (!config_write_string(file, command->argv[i])) {
            return false;
        }
    }
    return fputs(" }", file) != EOF;
}

static bool config_write_module(FILE *file, const KiteModuleConfig *module)
{
    if (fputs("{ type = ", file) == EOF
        || !config_write_string(file, kite_module_type_name(module->type))
        || (module->label != NULL
            && (fputs(", label = ", file) == EOF
                || !config_write_string(file, module->label)))
        || (module->format != NULL
            && (fputs(", format = ", file) == EOF
                || !config_write_string(file, module->format)))
        || (module->action != NULL
            && (fputs(", action = ", file) == EOF
                || !config_write_string(file, module->action)))
        || (module->interval != 1
            && fprintf(file, ", interval = %d", module->interval) < 0)
        || (module->command.argc != 0
            && (fputs(", command = ", file) == EOF
                || !config_write_command(file, &module->command)))
        || fputs(" }", file) == EOF) {
        return false;
    }
    return true;
}

static bool config_write_bar(FILE *file, const KiteBarConfig *bar)
{
    size_t i;

    if (fputs("{ ", file) == EOF
        || (bar->name != NULL
            && (fputs("name = ", file) == EOF
                || !config_write_string(file, bar->name)
                || fputs(", ", file) == EOF))
        || (bar->screen != NULL
            && (fputs("screen = ", file) == EOF
                || !config_write_string(file, bar->screen)
                || fputs(", ", file) == EOF))
        || fprintf(
            file,
            "edge = %s, thickness = %d, exclusive = %s, modules = { ",
            kite_edge_name(bar->edge),
            bar->thickness,
            bar->exclusive ? "true" : "false") < 0) {
        return false;
    }
    for (i = 0; i < bar->module_count; i++) {
        if (i != 0 && fputs(", ", file) == EOF) {
            return false;
        }
        if (!config_write_module(file, &bar->modules[i])) {
            return false;
        }
    }
    return fputs(" } }", file) != EOF;
}

static bool config_write_file(FILE *file, const KiteConfig *config)
{
    size_t i;

    if (fputs("return {\n  theme = {\n", file) == EOF
        || fputs("    background = ", file) == EOF
        || !config_write_color(file, &config->theme.background)
        || fputs(",\n    highlight = ", file) == EOF
        || !config_write_color(file, &config->theme.highlight)
        || fputs(",\n    foreground = ", file) == EOF
        || !config_write_color(file, &config->theme.foreground)
        || fputs(",\n    muted = ", file) == EOF
        || !config_write_color(file, &config->theme.muted)
        || fputs(",\n    accent = ", file) == EOF
        || !config_write_color(file, &config->theme.accent)
        || fprintf(file, ",\n    radius = %d,\n", config->theme.radius) < 0
        || fputs("  },\n  bars = {\n", file) == EOF) {
        return false;
    }
    for (i = 0; i < config->bar_count; i++) {
        if (fputs("    ", file) == EOF
            || !config_write_bar(file, &config->bars[i])
            || fputs(",\n", file) == EOF) {
            return false;
        }
    }
    return fputs("  },\n}\n", file) != EOF;
}

static void config_set_error(
    char *error,
    size_t error_size,
    const char *format,
    ...
)
{
    va_list args;

    if (error == NULL || error_size == 0) {
        return;
    }
    va_start(args, format);
    vsnprintf(error, error_size, format, args);
    va_end(args);
}

const char *kite_config_resolve_path(char *buffer, size_t buffer_size)
{
    const char *config_home = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");

    if (config_home != NULL) {
        snprintf(
            buffer,
            buffer_size,
            "%s/kite-shell/init.lua",
            config_home
        );
    } else if (home != NULL) {
        snprintf(
            buffer,
            buffer_size,
            "%s/.config/kite-shell/init.lua",
            home
        );
    } else {
        snprintf(buffer, buffer_size, "init.lua");
    }
    return buffer;
}

bool kite_config_load(
    const char *path,
    KiteConfig **config,
    char *error,
    size_t error_size
)
{
    KiteConfig *loaded;

    if (error != NULL && error_size != 0) {
        error[0] = '\0';
    }
    if (path == NULL || config == NULL) {
        config_set_error(error, error_size, "invalid config path");
        return false;
    }
    loaded = calloc(1, sizeof(*loaded));
    if (loaded == NULL) {
        config_set_error(error, error_size, "out of memory");
        return false;
    }
    loaded->lua_config_ref = LUA_NOREF;
    if (!config_load_file(path, loaded, error, error_size)) {
        kite_config_free(loaded);
        return false;
    }
    *config = loaded;
    return true;
}

bool kite_config_load_default(
    KiteConfig **config,
    char *error,
    size_t error_size
)
{
    char user_path[4096];
    char source_path[4096];
    char installed_path[4096];
    bool result;

    kite_config_resolve_path(user_path, sizeof(user_path));
    result = kite_config_load(user_path, config, error, error_size);
    if (result) {
        return true;
    }
    snprintf(
        source_path,
        sizeof(source_path),
        "%s/init.lua",
        KITE_SOURCE_DATADIR
    );
    result = kite_config_load(source_path, config, error, error_size);
    if (result) {
        return true;
    }
    snprintf(
        installed_path,
        sizeof(installed_path),
        "%s/init.lua",
        KITE_DATADIR
    );
    return kite_config_load(installed_path, config, error, error_size);
}

bool kite_config_clone(
    const KiteConfig *source,
    KiteConfig **clone,
    char *error,
    size_t error_size
)
{
    KiteConfig *copy;
    size_t i;

    if (error != NULL && error_size != 0) {
        error[0] = '\0';
    }
    if (source == NULL || clone == NULL) {
        config_set_error(error, error_size, "invalid config");
        return false;
    }
    copy = calloc(1, sizeof(*copy));
    if (copy == NULL) {
        config_set_error(error, error_size, "out of memory");
        return false;
    }
    copy->lua_config_ref = LUA_NOREF;
    copy->theme = source->theme;
    if (!config_copy_string(&copy->path, source->path)) {
        kite_config_free(copy);
        config_set_error(error, error_size, "out of memory");
        return false;
    }
    copy->bars = calloc(source->bar_count, sizeof(*copy->bars));
    if (copy->bars == NULL && source->bar_count != 0) {
        kite_config_free(copy);
        config_set_error(error, error_size, "out of memory");
        return false;
    }
    copy->bar_count = source->bar_count;
    for (i = 0; i < source->bar_count; i++) {
        if (!config_clone_bar(&copy->bars[i], &source->bars[i])) {
            kite_config_free(copy);
            config_set_error(error, error_size, "out of memory");
            return false;
        }
    }
    *clone = copy;
    return true;
}

bool kite_config_write(
    const char *path,
    const KiteConfig *config,
    char *error,
    size_t error_size
)
{
    char temporary[4096];
    FILE *file;
    int fd;
    bool result;

    if (error != NULL && error_size != 0) {
        error[0] = '\0';
    }
    if (path == NULL || config == NULL) {
        config_set_error(error, error_size, "invalid config");
        return false;
    }
    if (!config_make_dirs(path)) {
        config_set_error(error, error_size, "cannot create config directory");
        return false;
    }
    snprintf(temporary, sizeof(temporary), "%s.tmp.XXXXXX", path);
    fd = mkstemp(temporary);
    if (fd < 0) {
        config_set_error(
            error,
            error_size,
            "cannot create temporary config: %s",
            strerror(errno)
        );
        return false;
    }
    file = fdopen(fd, "w");
    if (file == NULL) {
        close(fd);
        unlink(temporary);
        config_set_error(error, error_size, "cannot open temporary config");
        return false;
    }
    result = config_write_file(file, config);
    if (result && fflush(file) == 0) {
        result = fsync(fd) == 0;
    } else {
        result = false;
    }
    if (fclose(file) != 0) {
        result = false;
    }
    if (!result || rename(temporary, path) != 0) {
        unlink(temporary);
        config_set_error(
            error,
            error_size,
            "cannot save config: %s",
            strerror(errno)
        );
        return false;
    }
    return true;
}

bool kite_config_add_bar(KiteConfig *config, const char *name)
{
    KiteBarConfig *bars;
    KiteBarConfig *bar;

    if (config == NULL || name == NULL || config->bar_count >= 16) {
        return false;
    }
    bars = realloc(
        config->bars,
        (config->bar_count + 1) * sizeof(*bars)
    );
    if (bars == NULL) {
        return false;
    }
    config->bars = bars;
    bar = &config->bars[config->bar_count++];
    memset(bar, 0, sizeof(*bar));
    bar->name = strdup(name);
    if (bar->name == NULL) {
        config->bar_count--;
        return false;
    }
    bar->edge = KITE_EDGE_RIGHT;
    bar->thickness = 64;
    bar->exclusive = true;
    return true;
}

bool kite_config_delete_bar(KiteConfig *config, size_t index)
{
    if (config == NULL || index >= config->bar_count
        || config->bar_count <= 1) {
        return false;
    }
    config_free_bar(&config->bars[index]);
    if (index + 1 < config->bar_count) {
        memmove(
            &config->bars[index],
            &config->bars[index + 1],
            (config->bar_count - index - 1) * sizeof(config->bars[index])
        );
    }
    config->bar_count--;
    return true;
}

bool kite_config_set_bar_edge(
    KiteConfig *config,
    size_t index,
    KiteEdge edge
)
{
    if (config == NULL || index >= config->bar_count
        || edge < KITE_EDGE_TOP || edge > KITE_EDGE_LEFT) {
        return false;
    }
    config->bars[index].edge = edge;
    return true;
}

bool kite_config_set_bar_thickness(
    KiteConfig *config,
    size_t index,
    int thickness
)
{
    if (config == NULL || index >= config->bar_count
        || thickness < 32 || thickness > 512) {
        return false;
    }
    config->bars[index].thickness = thickness;
    return true;
}

bool kite_config_add_module(
    KiteConfig *config,
    size_t bar_index,
    KiteModuleType type
)
{
    KiteBarConfig *bar;
    KiteModuleConfig *modules;
    KiteModuleConfig *module;

    if (config == NULL || bar_index >= config->bar_count
        || type < 0 || type >= KITE_MODULE_COUNT) {
        return false;
    }
    bar = &config->bars[bar_index];
    if (bar->module_count >= 64) {
        return false;
    }
    modules = realloc(
        bar->modules,
        (bar->module_count + 1) * sizeof(*modules)
    );
    if (modules == NULL) {
        return false;
    }
    bar->modules = modules;
    module = &bar->modules[bar->module_count++];
    memset(module, 0, sizeof(*module));
    module->type = type;
    module->interval = 1;
    module->lua_action_ref = LUA_NOREF;
    module->label = strdup(kite_module_type_name(type));
    if (module->label == NULL) {
        bar->module_count--;
        return false;
    }
    return true;
}

bool kite_config_delete_module(
    KiteConfig *config,
    size_t bar_index,
    size_t module_index
)
{
    KiteBarConfig *bar;

    if (config == NULL || bar_index >= config->bar_count) {
        return false;
    }
    bar = &config->bars[bar_index];
    if (module_index >= bar->module_count) {
        return false;
    }
    config_free_module(&bar->modules[module_index]);
    if (module_index + 1 < bar->module_count) {
        memmove(
            &bar->modules[module_index],
            &bar->modules[module_index + 1],
            (bar->module_count - module_index - 1)
                * sizeof(bar->modules[module_index])
        );
    }
    bar->module_count--;
    return true;
}

bool kite_config_move_module(
    KiteConfig *config,
    size_t bar_index,
    size_t module_index,
    int direction
)
{
    KiteBarConfig *bar;
    KiteModuleConfig module;
    size_t target;

    if (config == NULL || bar_index >= config->bar_count
        || (direction != -1 && direction != 1)) {
        return false;
    }
    bar = &config->bars[bar_index];
    if (module_index >= bar->module_count) {
        return false;
    }
    if ((direction < 0 && module_index == 0)
        || (direction > 0 && module_index + 1 >= bar->module_count)) {
        return false;
    }
    target = direction < 0 ? module_index - 1 : module_index + 1;
    module = bar->modules[module_index];
    bar->modules[module_index] = bar->modules[target];
    bar->modules[target] = module;
    return true;
}

bool kite_config_set_module_type(
    KiteConfig *config,
    size_t bar_index,
    size_t module_index,
    KiteModuleType type
)
{
    KiteModuleConfig *module;

    if (config == NULL || bar_index >= config->bar_count
        || module_index >= config->bars[bar_index].module_count
        || type < 0 || type >= KITE_MODULE_COUNT) {
        return false;
    }
    module = &config->bars[bar_index].modules[module_index];
    module->type = type;
    return true;
}

bool kite_config_set_module_interval(
    KiteConfig *config,
    size_t bar_index,
    size_t module_index,
    int interval
)
{
    KiteModuleConfig *module;

    if (config == NULL || bar_index >= config->bar_count
        || module_index >= config->bars[bar_index].module_count
        || interval < 1 || interval > 3600) {
        return false;
    }
    module = &config->bars[bar_index].modules[module_index];
    module->interval = interval;
    return true;
}

bool kite_config_set_theme_radius(KiteConfig *config, int radius)
{
    if (config == NULL || radius < 0 || radius > 128) {
        return false;
    }
    config->theme.radius = radius;
    return true;
}

bool kite_config_cycle_theme(KiteConfig *config)
{
    static const KiteColor accents[] = {
        {0.31, 0.68, 1.0, 1.0},
        {0.53, 0.36, 1.0, 1.0},
        {0.20, 0.82, 0.60, 1.0},
        {1.0, 0.48, 0.34, 1.0},
    };
    size_t i;

    if (config == NULL) {
        return false;
    }
    for (i = 0; i < 4; i++) {
        if (config->theme.accent.r == accents[i].r
            && config->theme.accent.g == accents[i].g
            && config->theme.accent.b == accents[i].b) {
            config->theme.accent = accents[(i + 1) % 4];
            return true;
        }
    }
    config->theme.accent = accents[0];
    return true;
}

bool kite_config_run_module_action(
    const KiteConfig *config,
    const KiteModuleConfig *module
)
{
    lua_State *lua;
    int status;

    if (config == NULL || module == NULL || config->lua == NULL
        || module->lua_action_ref == LUA_NOREF) {
        return true;
    }
    lua = config->lua;
    lua_rawgeti(lua, LUA_REGISTRYINDEX, module->lua_action_ref);
    if (!lua_isfunction(lua, -1)) {
        lua_pop(lua, 1);
        return false;
    }
    status = lua_pcall(lua, 0, 0, 0);
    if (status != LUA_OK) {
        fprintf(stderr, "kite: on_click error: %s\n", lua_tostring(lua, -1));
        lua_pop(lua, 1);
        return false;
    }
    return true;
}

void kite_config_free(KiteConfig *config)
{
    size_t i;

    if (config == NULL) {
        return;
    }
    if (config->lua != NULL) {
        lua_close(config->lua);
    }
    for (i = 0; i < config->bar_count; i++) {
        config_free_bar(&config->bars[i]);
    }
    free(config->bars);
    free(config->path);
    free(config);
}

const char *kite_module_type_name(KiteModuleType type)
{
    static const char *names[KITE_MODULE_COUNT] = {
        "workspaces",
        "launcher",
        "taskbar",
        "clock",
        "internet",
        "bluetooth",
        "clipboard",
        "volume",
        "wallpaper",
        "power",
        "notifications",
    };

    if (type < 0 || type >= KITE_MODULE_COUNT) {
        return "unknown";
    }
    return names[type];
}

bool kite_module_type_from_string(
    const char *name,
    KiteModuleType *type
)
{
    KiteModuleType i;

    for (i = 0; i < KITE_MODULE_COUNT; i++) {
        if (strcmp(name, kite_module_type_name(i)) == 0) {
            *type = i;
            return true;
        }
    }
    return false;
}

KiteEdge kite_edge_from_string(const char *name)
{
    if (strcmp(name, "top") == 0) {
        return KITE_EDGE_TOP;
    }
    if (strcmp(name, "bottom") == 0) {
        return KITE_EDGE_BOTTOM;
    }
    if (strcmp(name, "left") == 0) {
        return KITE_EDGE_LEFT;
    }
    return KITE_EDGE_RIGHT;
}

const char *kite_edge_name(KiteEdge edge)
{
    switch (edge) {
        case KITE_EDGE_TOP:
            return "\"top\"";
        case KITE_EDGE_BOTTOM:
            return "\"bottom\"";
        case KITE_EDGE_LEFT:
            return "\"left\"";
        case KITE_EDGE_RIGHT:
        default:
            return "\"right\"";
    }
}

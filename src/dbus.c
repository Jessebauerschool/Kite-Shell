#include "runtime.h"

#include <dbus/dbus.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct KiteDbus {
    DBusConnection *connection;
    int notification_count;
} KiteDbus;

static DBusHandlerResult dbus_filter(
    DBusConnection *connection,
    DBusMessage *message,
    void *data
)
{
    KiteDbus *dbus = data;
    DBusMessage *reply;
    dbus_uint32_t id;

    if (!dbus_message_is_method_call(
            message,
            "org.freedesktop.Notifications",
            "Notify")) {
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    dbus->notification_count++;
    id = (dbus_uint32_t)dbus->notification_count;
    reply = dbus_message_new_method_return(message);
    if (reply == NULL) {
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    if (!dbus_message_append_args(
            reply,
            DBUS_TYPE_UINT32,
            &id,
            DBUS_TYPE_INVALID)) {
        dbus_message_unref(reply);
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    dbus_connection_send(connection, reply, NULL);
    dbus_connection_flush(connection);
    dbus_message_unref(reply);
    return DBUS_HANDLER_RESULT_HANDLED;
}

bool kite_dbus_create(KiteApp *app)
{
    KiteDbus *dbus;
    DBusError error;
    int result;

    if (app == NULL) {
        return false;
    }
    dbus = calloc(1, sizeof(*dbus));
    if (dbus == NULL) {
        return false;
    }
    dbus_error_init(&error);
    dbus->connection = dbus_bus_get(DBUS_BUS_SESSION, &error);
    if (dbus_error_is_set(&error) || dbus->connection == NULL) {
        fprintf(stderr, "kite: notifications unavailable: %s\n", error.message);
        dbus_error_free(&error);
        free(dbus);
        return false;
    }
    dbus_connection_set_exit_on_disconnect(dbus->connection, false);
    result = dbus_bus_request_name(
        dbus->connection,
        "org.freedesktop.Notifications",
        DBUS_NAME_FLAG_REPLACE_EXISTING,
        &error
    );
    if (dbus_error_is_set(&error)
        || (result != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER
            && result != DBUS_REQUEST_NAME_REPLY_ALREADY_OWNER)) {
        fprintf(stderr, "kite: cannot own notification bus name: %s\n",
                dbus_error_is_set(&error) ? error.message : "busy");
        dbus_error_free(&error);
        dbus_connection_unref(dbus->connection);
        free(dbus);
        return false;
    }
    dbus_error_free(&error);
    if (!dbus_connection_add_filter(
            dbus->connection,
            dbus_filter,
            dbus,
            NULL)) {
        dbus_connection_unref(dbus->connection);
        free(dbus);
        return false;
    }
    app->dbus = dbus;
    return true;
}

void kite_dbus_destroy(KiteApp *app)
{
    KiteDbus *dbus;

    if (app == NULL || app->dbus == NULL) {
        return;
    }
    dbus = app->dbus;
    dbus_connection_remove_filter(dbus->connection, dbus_filter, dbus);
    dbus_connection_unref(dbus->connection);
    free(dbus);
    app->dbus = NULL;
}

int kite_dbus_fd(const struct KiteDbus *dbus)
{
    const KiteDbus *typed = dbus;
    int fd = -1;

    if (typed == NULL || typed->connection == NULL) {
        return -1;
    }
    if (!dbus_connection_get_unix_fd(typed->connection, &fd)) {
        return -1;
    }
    return fd;
}

void kite_dbus_dispatch(struct KiteDbus *dbus)
{
    KiteDbus *typed = dbus;

    if (typed == NULL || typed->connection == NULL) {
        return;
    }
    while (dbus_connection_read_write_dispatch(
            typed->connection,
            0)) {
    }
}

int kite_dbus_notification_count(const struct KiteDbus *dbus)
{
    const KiteDbus *typed = dbus;

    return typed != NULL ? typed->notification_count : 0;
}

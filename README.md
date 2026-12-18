# Kite Shell

Kite Shell is a small, client-side Wayland desktop shell written in C. It
runs on an existing Wayland compositor; it is not a compositor.

## Features

- 64 px, screen-height bar on the right by default
- Liquid-glass rendering with Cairo/Pango
- Lua 5.4 configuration with validated reloads
- Native settings panel for bar creation and editing
- Workspaces and grouped taskbar through standard/ext protocol fallbacks
- Launcher, clock, network, Bluetooth, clipboard, volume, wallpaper,
  power, session, and notification modules
- Compact C runtime with no browser or GUI toolkit

## Dependencies

Build dependencies:

- Meson and Ninja
- Wayland client and protocol files
- Cairo and Pango
- Lua 5.4
- D-Bus 1
- xkbcommon

Runtime dependencies:

- A Wayland compositor with `zwlr_layer_shell_v1`
- Rofi for the default launcher
- Optional commands such as `nmcli`, `bluetoothctl`, `cliphist`, `pactl`,
  `swww`, `nm-connection-editor`, and `pavucontrol`

## Build

```sh
meson setup build --buildtype=release
meson compile -C build
meson test -C build
```

Install:

```sh
meson install -C build
```

## Run

Start Kite Shell from a Wayland session:

```sh
kite-shell
```

The shell loads `~/.config/kite-shell/init.lua`. If that file is absent it
loads the installed `init.lua`.

Useful commands:

```sh
kite-shell --check-config
kite-shell --config /path/to/init.lua
kite-shell --settings
kite-shell --reload
kite-shell --version
```

Kite Shell watches the config directory and reloads valid Lua config
automatically. Invalid config is rejected and the last valid runtime config
remains active.

## Lua configuration

The config file must return a table with `theme` and `bars`.

```lua
return {
  theme = {
    background = { 0.12, 0.14, 0.18, 0.72 },
    foreground = { 0.95, 0.97, 1.0, 1.0 },
    accent = { 0.31, 0.68, 1.0, 1.0 },
    radius = 22,
  },
  bars = {
    {
      name = "default",
      edge = "right",
      thickness = 64,
      exclusive = true,
      modules = {
        { type = "workspaces" },
        { type = "launcher",
          command = { "rofi", "-show", "drun" } },
        { type = "taskbar" },
        { type = "clock", format = "%H:%M" },
      },
    },
  },
}
```

Commands are argv arrays. Kite Shell never invokes a shell for command
execution.

Supported module types:

- `workspaces`
- `launcher`
- `taskbar`
- `clock`
- `internet`
- `bluetooth`
- `clipboard`
- `volume`
- `wallpaper`
- `power`
- `notifications`

The controlled Lua API is available as `kite.action`:

```lua
kite.action("run", { "rofi", "-show", "drun" })
kite.action("poweroff")
kite.action("reboot")
kite.action("logout")
kite.action("settings")
```

`kite.shell.state` is read-only and reports shell version/state placeholders.

## Settings

`kite-shell --settings` opens a native XDG-toplevel panel. It can add/delete
bars, cycle a bar edge, adjust thickness, add/remove/reorder modules, change
module type and interval, adjust theme radius/accent, and save an atomically
replaced Lua config. Saving triggers a validated runtime reload.

## Memory

The release build is designed for a 10-30 MB resident-memory target. Measure
the running process in a headless Wayland session:

```sh
/usr/bin/time -v kite-shell
```

The `Maximum resident set size` field is the reproducible memory figure.
Optional font, image, D-Bus, and compositor dependencies may affect the
result.

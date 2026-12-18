-- Kite Shell default configuration.
-- Commands are argv arrays; Kite Shell never invokes a shell for them.

return {
  theme = {
    background = { 0.12, 0.14, 0.18, 0.72 },
    highlight = { 1.0, 1.0, 1.0, 0.20 },
    foreground = { 0.95, 0.97, 1.0, 1.0 },
    muted = { 0.68, 0.72, 0.78, 1.0 },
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
        { type = "workspaces", label = "Workspaces" },
        { type = "launcher", label = "Launcher",
          command = { "rofi", "-show", "drun" } },
        { type = "taskbar", label = "Taskbar" },
        { type = "clock", label = "Clock", format = "%H:%M" },
        { type = "internet", label = "Internet",
          command = { "nmcli", "-t", "-f", "TYPE,STATE", "device" } },
        { type = "bluetooth", label = "Bluetooth",
          command = { "bluetoothctl", "show" } },
        { type = "clipboard", label = "Clipboard",
          action = "cliphist-rofi",
          command = { "cliphist", "list" } },
        { type = "volume", label = "Volume",
          command = { "pactl", "get-sink-volume", "@DEFAULT_SINK@" } },
        { type = "wallpaper", label = "Wallpaper",
          command = { "swww", "img", "--resize", "fill" } },
        { type = "power", label = "Power",
          command = { "wlogout" } },
        { type = "notifications", label = "Notifications" },
      },
    },
  },
}

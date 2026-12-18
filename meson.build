project(
  'kite-shell',
  'c',
  version: '0.1.0',
  license: 'LGPL-2.1-or-later',
  default_options: [
    'c_std=c11',
    'warning_level=3',
    'werror=true',
  ],
)

cc = meson.get_compiler('c')
wayland_scanner = find_program('wayland-scanner')

wayland_client_dep = dependency('wayland-client')
wayland_protocols_dep = dependency('wayland-protocols')
xkbcommon_dep = dependency('xkbcommon')
cairo_dep = dependency('cairo')
pango_dep = dependency('pangocairo')
lua_dep = dependency('lua5.4')
dbus_dep = dependency('dbus-1')
math_dep = cc.find_library('m')

dependencies = [
  wayland_client_dep,
  xkbcommon_dep,
  cairo_dep,
  pango_dep,
  lua_dep,
  dbus_dep,
  math_dep,
]

wayland_protocols_dir = wayland_protocols_dep.get_variable(
  pkgconfig: 'pkgdatadir',
)

protocol_xmls = [
  [
    join_paths(wayland_protocols_dir, 'stable', 'xdg-shell', 'xdg-shell.xml'),
    'xdg-shell',
  ],
  [
    join_paths(
      wayland_protocols_dir,
      'staging',
      'ext-workspace',
      'ext-workspace-v1.xml',
    ),
    'ext-workspace-v1',
  ],
  [
    join_paths(
      wayland_protocols_dir,
      'staging',
      'ext-foreign-toplevel-list',
      'ext-foreign-toplevel-list-v1.xml',
    ),
    'ext-foreign-toplevel-list-v1',
  ],
  [
    'protocol/wlr-layer-shell-unstable-v1.xml',
    'wlr-layer-shell-unstable-v1',
  ],
]

protocol_sources = []
foreach protocol : protocol_xmls
  protocol_name = protocol[1]
  client_header = custom_target(
    protocol_name + '-client-header',
    input: protocol[0],
    output: protocol_name + '-client-protocol.h',
    command: [
      wayland_scanner,
      'client-header',
      '@INPUT@',
      '@OUTPUT@',
    ],
  )
  private_code = custom_target(
    protocol_name + '-private-code',
    input: protocol[0],
    output: protocol_name + '-protocol.c',
    command: [
      wayland_scanner,
      'private-code',
      '@INPUT@',
      '@OUTPUT@',
    ],
  )
  protocol_sources += [client_header, private_code]
endforeach

configuration = configuration_data()
configuration.set_quoted('KITE_VERSION', meson.project_version())
configuration.set_quoted(
  'KITE_DATADIR',
  join_paths(get_option('prefix'), get_option('datadir'), 'kite-shell'),
)
configuration.set_quoted(
  'KITE_SOURCE_DATADIR',
  join_paths(meson.project_source_root(), 'data'),
)
configure_file(
  output: 'config.h',
  configuration: configuration,
)

include_dirs = include_directories('.', 'src')

src_files = [
  'src/config.c',
  'src/actions.c',
  'src/app.c',
  'src/config.c',
  'src/actions.c',
  'src/wayland.c',
  'src/render.c',
  'src/modules.c',
  'src/dbus.c',
  'src/settings.c',
  'src/app.c',
  'src/main.c',
]

kite_shell = executable(
  'kite-shell',
  [src_files, protocol_sources],
  dependencies: dependencies,
  include_directories: include_dirs,
  install: true,
)

install_data(
  'data/init.lua',
  install_dir: join_paths(get_option('datadir'), 'kite-shell'),
)

test(
  'kite-shell-version',
  kite_shell,
  args: ['--version'],
)

config_test = executable(
  'config-test',
  ['tests/config_test.c', 'src/config.c', 'src/actions.c'],
  dependencies: dependencies,
  include_directories: include_dirs,
)

test(
  'config',
  config_test,
)

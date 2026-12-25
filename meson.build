project(
	'poopwm',
	'c',
	version: '0.1.0-dev',
	license: 'AGPL-3.0-only',
	meson_version: '>=1.4',
	default_options: [
		'c_std=c11',
		'warning_level=3',
		'werror=true',
		'b_pie=true',
	],
)

cc = meson.get_compiler('c')
if cc.get_id() != 'clang'
	error(
		'PoopWM only builds with Clang, found ' + cc.get_id() + '. Use tools/dev, or set CC=clang.',
	)
endif
if cc.get_linker_id() != 'ld.lld'
	error(
		'PoopWM only links with LLD, found ' + cc.get_linker_id() + '. Use tools/dev, or set CC_LD=lld.',
	)
endif

add_project_arguments(
	# Language: strict C11, POSIX from feature macros only.
	'-pedantic-errors',
	'-D_POSIX_C_SOURCE=200809L',
	'-DWLR_USE_UNSTABLE',
	# Warnings on top of -Wall -Wextra -Wpedantic -Werror.
	'-Wconversion',
	'-Wshadow',
	'-Wstrict-prototypes',
	'-Wmissing-prototypes',
	'-Wvla',
	'-Wundef',
	'-Wimplicit-fallthrough',
	'-Wconditional-uninitialized',
	# Code generation and hardening.
	'-fvisibility=hidden',
	'-fstack-protector-strong',
	'-ffunction-sections',
	'-fdata-sections',
	language: 'c',
)
add_project_link_arguments('-Wl,-z,relro,-z,now', language: 'c')

# Fortify needs optimization and conflicts with the sanitizers' own checks.
if get_option('optimization') not in ['0', 'plain'] and get_option('b_sanitize') in ['none', []]
	add_project_arguments('-U_FORTIFY_SOURCE', '-D_FORTIFY_SOURCE=3', language: 'c')
endif

if get_option('buildtype') == 'release'
	# With LTO, code is optimized while linking. Meson passes the level only when
	# compiling, so LLD would fall back to -O2.
	add_project_link_arguments('-O3', '-Wl,--gc-sections', language: 'c')
	# Identical code folding cannot link Clang's own runtime libraries, which
	# profiling and the sanitizers pull in.
	if get_option('b_pgo') != 'generate' and get_option('b_sanitize') in ['none', []]
		add_project_link_arguments('-Wl,--icf=safe', language: 'c')
	endif
endif

wlroots_options = ['c_std=c11', 'default_library=static', 'examples=false', 'tests=false']
if 'memory' in get_option('b_sanitize')
	# MemorySanitizer takes memory that other libraries write for uninitialized, so
	# they must be built with it too. That is practical for the few that the headless
	# backend uses (see tools/building.py), but not for GPU drivers.
	wlroots_options += [
		'allocators=',
		'backends=',
		'icc-profile=disabled',
		'libliftoff=disabled',
		'renderers=',
		'session=disabled',
		'xcb-errors=disabled',
		'xwayland=disabled',
	]
endif
# subproject(), not dependency(): a system copy must never be picked up silently.
wlroots_dep = subproject('wlroots', default_options: wlroots_options).get_variable('wlroots').as_system()

mimalloc_dep = []
if get_option('mimalloc')
	mimalloc_dep = subproject('mimalloc').get_variable('mimalloc_dep')
endif

# sd-bus, from systemd, elogind or basu. It needs none of them running.
sd_bus_args = []
if 'memory' in get_option('b_sanitize')
	# The one that can be built with the sanitizer, see tools/building.py.
	sd_bus_dep = dependency(
		'basu',
		required: get_option('dbus'),
		default_options: ['default_library=static', 'audit=disabled', 'libcap=disabled'],
	)
	sd_bus_args += '-DPOOP_SD_BUS_BUNDLED'
else
	sd_bus_dep = dependency('libsystemd', 'libelogind', 'basu', required: get_option('dbus'))
	if sd_bus_dep.found()
		sd_bus_args += '-DPOOP_SD_BUS_FROM_' + sd_bus_dep.name().to_upper()
	endif
endif
# Its headers are not strict C11.
sd_bus_dep = sd_bus_dep.as_system()

cmocka_dep = dependency('cmocka', version: '>=2.0').as_system()

# For the headers of Wayland protocols.
protocol_dir = dependency('wayland-protocols').get_variable('pkgdatadir')
scanner = find_program(
	dependency('wayland-scanner', native: true).get_variable('wayland_scanner'),
	native: true,
)

poopwm_inc = include_directories('include')

subdir('src')
subdir('tests')

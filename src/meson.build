# Pure logic. It gets no Wayland or wlroots dependency, so it cannot use them.
core_dep = declare_dependency(
	link_with: static_library(
		'poopwm-core',
		'core/error.c',
		'core/host.c',
		'core/options.c',
		'core/restart.c',
		'core/session_env.c',
		'core/sync.c',
		include_directories: poopwm_inc,
	),
	include_directories: poopwm_inc,
)

if not have_platform
	subdir_done()
endif

# Everything that touches Wayland or wlroots.
platform_dep = declare_dependency(
	link_with: static_library(
		'poopwm-platform',
		'platform/listen_socket.c',
		'platform/ready.c',
		'platform/server.c',
		'platform/session.c',
		'platform/spawn.c',
		host_machine.system() == 'linux' ? 'platform/realtime_linux.c' : 'platform/realtime_none.c',
		include_directories: poopwm_inc,
		dependencies: [core_dep, wlroots_dep],
	),
	dependencies: [core_dep, wlroots_dep],
)

# The version, and the commit it was built from.
version_dep = declare_dependency(
	compile_args: '-DPOOP_VERSION="' + meson.project_version() + '"',
	sources: vcs_tag(
		command: ['git', 'rev-parse', '--short', 'HEAD'],
		fallback: 'unknown commit',
		input: 'version.h.in',
		output: 'version.h',
	),
)

poopwm_exe = executable(
	'poopwm',
	'main.c',
	dependencies: [platform_dep, mimalloc_dep, version_dep],
	install: true,
)

session_c_args = ['-DPOOP_COMPOSITOR="' + get_option('prefix') / get_option('bindir') / 'poopwm"']
if get_option('b_pgo') == 'use'
	# The profile is of poopwm. Its main() would be taken for ours.
	session_c_args += '-fno-profile-use'
endif

session_exe = executable(
	'poopwm-session',
	'session.c',
	c_args: session_c_args,
	dependencies: [platform_dep, mimalloc_dep, version_dep],
	install: true,
)

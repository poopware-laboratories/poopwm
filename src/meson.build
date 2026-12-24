# Pure logic. It gets no Wayland or wlroots dependency, so it cannot use them.
core_dep = declare_dependency(
	link_with: static_library(
		'poopwm-core',
		'core/error.c',
		'core/host.c',
		'core/options.c',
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
		'platform/server.c',
		include_directories: poopwm_inc,
		dependencies: [core_dep, wlroots_dep],
	),
	dependencies: [core_dep, wlroots_dep],
)

poopwm_exe = executable(
	'poopwm',
	'main.c',
	dependencies: [platform_dep, mimalloc_dep],
	install: true,
)

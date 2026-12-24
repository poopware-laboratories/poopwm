# Pure logic. It gets no Wayland or wlroots dependency, so it cannot use them.
core_dep = declare_dependency(
	link_with: static_library(
		'poopwm-core',
		'core/error.c',
		'core/host.c',
		include_directories: poopwm_inc,
	),
	include_directories: poopwm_inc,
)

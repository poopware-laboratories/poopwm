test_support_inc = include_directories('support')

test_client_dep = declare_dependency(
	link_with: [
		static_library('test-client', 'support/client.c'),
		static_library(
			'test-peer',
			'support/peer.c',
			# Asking who owns a socket is not in POSIX.
			c_args: ['-U_POSIX_C_SOURCE', '-D_GNU_SOURCE'],
		),
	],
)

# Profiles describe poopwm, not its tests. Every test has a main of its own,
# which would clash with the one in the profile.
test_c_args = []
if get_option('b_pgo') == 'generate'
	test_c_args += '-fno-profile-generate'
elif get_option('b_pgo') == 'use'
	test_c_args += '-fno-profile-use'
endif

# Every test uses both.
cmocka_dep = declare_dependency(
	link_with: static_library(
		'poop-test',
		'support/poop_test.c',
		c_args: test_c_args,
		dependencies: cmocka_dep,
	),
	dependencies: cmocka_dep,
)

# No GPU and no real display: tests must run anywhere, including CI.
test_env = environment(
	{
		'WLR_BACKENDS': 'headless',
		# Every test that needs a monitor adds one itself.
		'WLR_HEADLESS_OUTPUTS': '0',
		'WLR_RENDERER': 'pixman',
	},
)

if get_option('mimalloc')
	test(
		'allocator',
		executable(
			'allocator_test',
			'unit/allocator_test.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [wlroots_dep, mimalloc_dep, cmocka_dep],
		),
		env: test_env,
		protocol: 'tap',
	)
endif

foreach name : [
	'announce',
	'autostart',
	'bus_choice',
	'check',
	'crash_record',
	'desktop_entry',
	'environment',
	'error',
	'exec_line',
	'frame',
	'hold',
	'host',
	'launch',
	'log_tail',
	'mode',
	'options',
	'proc_stat',
	'protocol',
	'pull',
	'ready_message',
	'restart',
	'service_restart',
	'session_env',
	'shared',
	'shortcut',
	'sync',
	'ticket',
	'unit_name',
	'x11_formats',
	'x11_hints',
]
	test(
		name,
		executable(
			name + '_test',
			'unit/' + name + '_test.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [core_dep, mimalloc_dep, cmocka_dep],
		),
		env: test_env,
		protocol: 'tap',
	)
endforeach

foreach name : [
	'desk',
	'drop',
	'elsewhere',
	'floating',
	'fullscreen',
	'guest',
	'layout',
	'tiles',
	'workspace',
]
	test(
		name,
		executable(
			name + '_test',
			'unit/' + name + '_test.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [core_dep, mimalloc_dep, cmocka_dep],
			link_args: ['-Wl,--wrap=calloc'],
		),
		env: test_env,
		protocol: 'tap',
	)
endforeach

# What the apps in these tests use to talk to the compositor. wlroots has the code of these
# protocols already, but only the headers for a compositor.
app_headers = []
foreach name, folder : {
	'alpha-modifier-v1': 'staging/alpha-modifier',
	'color-management-v1': 'staging/color-management',
	'color-representation-v1': 'staging/color-representation',
	'cursor-shape-v1': 'staging/cursor-shape',
	'ext-idle-notify-v1': 'staging/ext-idle-notify',
	'ext-image-capture-source-v1': 'staging/ext-image-capture-source',
	'ext-image-copy-capture-v1': 'staging/ext-image-copy-capture',
	'fractional-scale-v1': 'staging/fractional-scale',
	'idle-inhibit-unstable-v1': 'unstable/idle-inhibit',
	'presentation-time': 'stable/presentation-time',
	'primary-selection-unstable-v1': 'unstable/primary-selection',
	'security-context-v1': 'staging/security-context',
	'single-pixel-buffer-v1': 'staging/single-pixel-buffer',
	'tearing-control-v1': 'staging/tearing-control',
	'viewporter': 'stable/viewporter',
	'xdg-activation-v1': 'staging/xdg-activation',
	'xdg-dialog-v1': 'staging/xdg-dialog',
	'xdg-foreign-unstable-v1': 'unstable/xdg-foreign',
	'xdg-foreign-unstable-v2': 'unstable/xdg-foreign',
	'xdg-decoration-unstable-v1': 'unstable/xdg-decoration',
	'xdg-output-unstable-v1': 'unstable/xdg-output',
	'xdg-shell': 'stable/xdg-shell',
	'xwayland-shell-v1': 'staging/xwayland-shell',
}
	app_headers += custom_target(
		name + '-client-protocol.h',
		command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
		input: protocol_dir / folder / name + '.xml',
		output: name + '-client-protocol.h',
	)
endforeach
app_headers += [data_control_client_protocol, x11_client_protocol]
# These come with wlroots, not with wayland-protocols.
wlroots_headers = subproject('wlroots').get_variable('protocols_client_header')
app_headers += [
	wlroots_headers['virtual-keyboard-unstable-v1'],
	wlroots_headers['wlr-export-dmabuf-unstable-v1'],
	wlroots_headers['wlr-gamma-control-unstable-v1'],
	wlroots_headers['wlr-output-power-management-unstable-v1'],
	wlroots_headers['wlr-screencopy-unstable-v1'],
	wlroots_headers['wlr-virtual-pointer-unstable-v1'],
]
app_dep = declare_dependency(
	dependencies: dependency('wayland-client'),
	include_directories: include_directories('.', is_system: true),
	sources: app_headers,
)

# Fault injection: calls to these functions go to __wrap_ versions in the test.
server_faults = [
	'calloc',
	'wl_display_create',
	'wl_event_loop_add_signal',
	'wlr_backend_autocreate',
	'wlr_renderer_autocreate',
	'wlr_allocator_autocreate',
	'wlr_scene_create',
	'wlr_output_layout_create',
	'wlr_output_init_render',
	'wlr_scene_output_commit',
	'wlr_session_change_vt',
	'wlr_backend_start',
	'poop_sync_supported',
	'wlr_linux_drm_syncobj_manager_v1_create',
	'xkb_keymap_new_from_names',
]
server_fault_args = []
foreach name : server_faults
	server_fault_args += '-Wl,--wrap=' + name
endforeach

test(
	'server',
	executable(
		'server_test',
		'headless/server_test.c',
		'support/app.c',
		'support/devices.c',
		'support/exchange.c',
		'support/extras.c',
		'support/scaling.c',
		'support/screen.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep, test_client_dep, app_dep],
		link_args: server_fault_args,
	),
	env: test_env,
	protocol: 'tap',
)

test(
	'sandbox',
	executable(
		'sandbox_test',
		'headless/sandbox_test.c',
		'support/app.c',
		'support/exchange.c',
		'support/extras.c',
		'support/scaling.c',
		'support/x11.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep, app_dep],
		link_args: ['-Wl,--wrap=calloc', '-Wl,--wrap=wl_display_create'],
	),
	env: test_env,
	protocol: 'tap',
)

test(
	'input',
	executable(
		'input_test',
		'headless/input_test.c',
		'support/devices.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep],
		link_args: ['-Wl,--wrap=calloc', '-Wl,--wrap=xkb_keymap_new_from_names'],
	),
	env: test_env,
	protocol: 'tap',
)

# With the functions that a test replaces, so that they can fail.
# Only Vulkan can convert colors, and drawing with 10 bits in software takes too long.
# Mesa's lavapipe does both without a GPU.
vulkan_env = test_env
vulkan_env.set('WLR_RENDERER', 'vulkan')
vulkan_env.set('WLR_RENDERER_FORCE_SOFTWARE', '1')
vulkan_env.set('VK_LOADER_DRIVERS_SELECT', '*lvp*')
# Lavapipe keeps some memory until the process ends. If the loader unloaded it, that
# would look like a leak.
vulkan_env.set('VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING', '1')

monitor_faults = ['calloc']
# The build for the memory sanitizer has no DRM backend.
if 'memory' not in get_option('b_sanitize')
	monitor_faults += ['drmGetCap', 'wlr_output_is_drm']
endif

foreach name, replaced : {
	'activation': ['calloc', 'read', '__read_chk'],
	'app_input': ['calloc'],
	'capture': ['calloc'],
	'clipboard_manager': ['calloc'],
	'colors': [],
	'depth': [],
	'dialogs': ['calloc'],
	'drag_agent': [],
	'exchange': ['calloc'],
	'fullscreen_apps': [],
	'gamma': ['calloc'],
	'idle': ['calloc'],
	'monitor': monitor_faults,
	'mouse': [],
	'power': ['calloc'],
	'scaling': ['calloc'],
	'starts': ['calloc', 'wl_client_get_credentials'],
	'surfaces': ['calloc'],
	'virtual_input': ['calloc'],
	'windows': ['calloc'],
	'workspaces': ['calloc'],
	'x11_windows': ['calloc'],
}
	needs_vulkan = name in ['colors', 'depth']
	# That build has none.
	if needs_vulkan and 'memory' in get_option('b_sanitize')
		continue
	endif
	link_args = []
	foreach function : replaced
		link_args += '-Wl,--wrap=' + function
	endforeach
	test(
		name,
		executable(
			name + '_test',
			'headless/' + name + '_test.c',
			'support/app.c',
			'support/devices.c',
			'support/exchange.c',
			'support/extras.c',
			'support/scaling.c',
			'support/screen.c',
			'support/stage.c',
			'support/x11.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [platform_dep, mimalloc_dep, cmocka_dep, app_dep],
			link_args: link_args,
		),
		env: needs_vulkan ? vulkan_env : test_env,
		protocol: 'tap',
	)
endforeach

# Neither has it our helper for X11 apps.
if 'memory' not in get_option('b_sanitize')
	x11_env = test_env
	x11_env.set('POOPWM_X11_BINARY', x11_exe.full_path())
	# The same with one function replaced, see there.
	x11_variants = []
	foreach name, replaced : {
		'hasty': 'wl_event_source_timer_update',
		'slow': 'xcb_flush',
	}
		variant = executable(
			'poopwm-x11-' + name,
			'support/' + name + '_x11.c',
			objects: x11_exe.extract_all_objects(recursive: true),
			c_args: test_c_args,
			link_args: ['-Wl,--wrap=' + replaced],
			dependencies: [
				platform_dep,
				mimalloc_dep,
				dependency('wayland-client').as_system(),
				xcb_deps,
			],
		)
		x11_env.set('POOPWM_X11_' + name.to_upper() + '_BINARY', variant.full_path())
		x11_variants += variant
	endforeach
	foreach name : [
		'x11_clipboard',
		'x11_drags',
		'x11_drops',
		'x11_helper',
		'x11_manager',
	]
		test(
			name,
			executable(
				name + '_test',
				'headless/' + name + '_test.c',
				'support/app.c',
				'support/clips.c',
				'support/devices.c',
				'support/exchange.c',
				'support/extras.c',
				'support/helper.c',
				'support/process.c',
				'support/scaling.c',
				'support/stage.c',
				'support/x11_app.c',
				'support/x11_source.c',
				'support/x11_target.c',
				c_args: test_c_args,
				include_directories: test_support_inc,
				dependencies: [
					platform_dep,
					mimalloc_dep,
					cmocka_dep,
					test_client_dep,
					app_dep,
					xcb_deps,
				],
			),
			env: x11_env,
			depends: [x11_exe, x11_variants],
			protocol: 'tap',
		)
	endforeach
endif

# The build for the memory sanitizer has no DRM backend.
if 'memory' not in get_option('b_sanitize')
	tty_link_args = []
	foreach name : [
		'drmFreeVersion',
		'drmGetCap',
		'drmGetDeviceNameFromFd2',
		'drmGetVersion',
		'drmIsMaster',
		'drmModeFreeResources',
		'drmModeGetResources',
		'drmSetClientCap',
		'libseat_close_device',
	]
		tty_link_args += '-Wl,--wrap=' + name
	endforeach
	test(
		'tty',
		executable(
			'tty_test',
			'headless/tty_test.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [
				wlroots_dep,
				mimalloc_dep,
				cmocka_dep,
				dependency('libdrm').partial_dependency(compile_args: true, includes: true).as_system(),
			],
			link_args: tty_link_args,
		),
		env: test_env,
		protocol: 'tap',
	)
endif

foreach name : ['listen_socket', 'x11_socket']
	test(
		name,
		executable(
			name + '_test',
			'headless/' + name + '_test.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [platform_dep, mimalloc_dep, cmocka_dep, test_client_dep],
		),
		env: test_env,
		protocol: 'tap',
	)
endforeach

test(
	'probe',
	executable(
		'probe_test',
		'headless/probe_test.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep],
	),
	env: test_env,
	protocol: 'tap',
)

foreach name : ['core_dump', 'crash_files']
	test(
		name,
		executable(
			name + '_test',
			'headless/' + name + '_test.c',
			'support/process.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [platform_dep, mimalloc_dep, cmocka_dep, test_client_dep],
		),
		env: test_env,
		protocol: 'tap',
	)
endforeach

if sd_bus_dep.found()
	fake_services = executable(
		'fake-services',
		'support/fake_services.c',
		c_args: [test_c_args, sd_bus_args],
		include_directories: poopwm_inc,
		dependencies: sd_bus_dep,
	)
	bus_env = test_env
	bus_env.set('FAKE_SERVICES', fake_services.full_path())
	test(
		'bus',
		executable(
			'bus_test',
			'headless/bus_test.c',
			'support/bus.c',
			'support/process.c',
			'support/services.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [platform_dep, mimalloc_dep, cmocka_dep],
		),
		env: bus_env,
		depends: fake_services,
		protocol: 'tap',
	)
endif

if host_machine.system() == 'linux'
	test(
		'realtime',
		executable(
			'realtime_test',
			'headless/realtime_test.c',
			'support/policy.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [platform_dep, mimalloc_dep, cmocka_dep],
			link_args: '-Wl,--wrap=pthread_setschedparam',
		),
		env: test_env,
		protocol: 'tap',
	)
endif

# Black-box tests. tools/dev release runs them against the optimized binary by
# overriding POOPWM_BINARY, so they must not depend on anything else.
program_env = test_env
program_env.set('POOPWM_BINARY', poopwm_exe.full_path())
test(
	'program',
	executable(
		'program_test',
		'headless/program_test.c',
		'support/policy.c',
		'support/process.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [core_dep, cmocka_dep, test_client_dep],
	),
	env: program_env,
	depends: poopwm_exe,
	protocol: 'tap',
)

# Tests of a session mostly wait, for example until a program that ignores SIGTERM gets
# killed. So the long ones run in parts at the same time, see POOP_RUN.
fake_compositor = executable('fake-compositor', 'support/fake_compositor.c', c_args: test_c_args)
session_env = test_env
session_env.set('POOPWM_BINARY', poopwm_exe.full_path())
session_env.set('POOPWM_SESSION_BINARY', session_exe.full_path())
session_env.set('FAKE_COMPOSITOR', fake_compositor.full_path())
session_test = executable(
	'session_test',
	'headless/session_test.c',
	'support/process.c',
	'support/session.c',
	c_args: test_c_args,
	include_directories: test_support_inc,
	dependencies: [cmocka_dep, test_client_dep],
)
foreach part : range(8)
	part_env = session_env
	part_env.set('POOP_PART', '@0@/8'.format(part))
	test(
		'session @0@'.format(part),
		session_test,
		env: part_env,
		depends: [poopwm_exe, session_exe, fake_compositor],
		protocol: 'tap',
	)
endforeach

test(
	'session crash',
	executable(
		'session_crash_test',
		'headless/session_crash_test.c',
		'support/process.c',
		'support/session.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [cmocka_dep, test_client_dep],
	),
	env: session_env,
	depends: [session_exe, fake_compositor],
	protocol: 'tap',
	timeout: 60,
)

fake_service = executable('fake-service', 'support/fake_service.c', c_args: test_c_args)
supervisor_env = session_env
supervisor_env.set('FAKE_SERVICE', fake_service.full_path())
supervisor_test = executable(
	'supervisor_test',
	'headless/supervisor_test.c',
	'support/autostart.c',
	'support/process.c',
	'support/services.c',
	'support/session.c',
	c_args: test_c_args,
	include_directories: test_support_inc,
	dependencies: [cmocka_dep, test_client_dep],
)
foreach part : range(13)
	part_env = supervisor_env
	part_env.set('POOP_PART', '@0@/13'.format(part))
	test(
		'supervisor @0@'.format(part),
		supervisor_test,
		env: part_env,
		depends: [session_exe, fake_compositor, fake_service],
		protocol: 'tap',
		timeout: 90,
	)
endforeach

test(
	'launcher',
	executable(
		'launcher_test',
		'headless/launcher_test.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep],
	),
	env: test_env,
	protocol: 'tap',
)
test(
	'session launch',
	executable(
		'session_launch_test',
		'headless/session_launch_test.c',
		'support/process.c',
		'support/services.c',
		'support/session.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [cmocka_dep, test_client_dep],
	),
	env: supervisor_env,
	depends: [session_exe, fake_compositor, fake_service],
	protocol: 'tap',
	timeout: 60,
)

test(
	'x11_service',
	executable(
		'x11_service_test',
		'headless/x11_service_test.c',
		'support/process.c',
		'support/services.c',
		'support/x11_home.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep, test_client_dep],
		link_args: '-Wl,--wrap=poop_now_ms',
	),
	env: test_env,
	protocol: 'tap',
)
# As above: no libxcb for the memory sanitizer.
if 'memory' not in get_option('b_sanitize')
	session_x11_test = executable(
		'session_x11_test',
		'headless/session_x11_test.c',
		'support/process.c',
		'support/services.c',
		'support/session.c',
		'support/x11_home.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [cmocka_dep, test_client_dep, xcb_deps],
	)
	foreach part : range(4)
		part_env = supervisor_env
		part_env.set('POOP_PART', '@0@/4'.format(part))
		test(
			'session x11 @0@'.format(part),
			session_x11_test,
			env: part_env,
			depends: [session_exe, poopwm_exe, x11_exe, fake_compositor, fake_service],
			protocol: 'tap',
			timeout: 60,
		)
	endforeach
endif

if sd_bus_dep.found()
	test(
		'session bus',
		executable(
			'session_bus_test',
			'headless/session_bus_test.c',
			'support/bus.c',
			'support/process.c',
			'support/session.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [cmocka_dep, test_client_dep],
		),
		env: session_env,
		depends: [session_exe, fake_compositor],
		protocol: 'tap',
	)
	announce_env = session_env
	announce_env.set('FAKE_SERVICES', fake_services.full_path())
	announce_env.set('FAKE_SERVICE', fake_service.full_path())
	session_announcement_test = executable(
		'session_announce_test',
		'headless/session_announce_test.c',
		'support/bus.c',
		'support/desktop.c',
		'support/process.c',
		'support/services.c',
		'support/session.c',
		'support/x11_home.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [cmocka_dep, test_client_dep],
	)
	foreach part : range(8)
		part_env = announce_env
		part_env.set('POOP_PART', '@0@/8'.format(part))
		test(
			'session announcement @0@'.format(part),
			session_announcement_test,
			env: part_env,
			depends: [session_exe, fake_compositor, fake_services],
			protocol: 'tap',
			timeout: 60,
		)
	endforeach
	test(
		'session check',
		executable(
			'session_check_test',
			'headless/session_check_test.c',
			'support/bus.c',
			'support/desktop.c',
			'support/process.c',
			'support/services.c',
			'support/session.c',
			'support/x11_home.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [cmocka_dep, test_client_dep],
		),
		env: announce_env,
		depends: [session_exe, fake_compositor, fake_services],
		protocol: 'tap',
		timeout: 60,
	)
	login_test = executable(
		'session_login_test',
		'headless/session_login_test.c',
		'support/bus.c',
		'support/desktop.c',
		'support/process.c',
		'support/services.c',
		'support/session.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [cmocka_dep, test_client_dep],
	)
	foreach part : range(4)
		part_env = announce_env
		part_env.set('POOP_PART', '@0@/4'.format(part))
		test(
			'session login @0@'.format(part),
			login_test,
			env: part_env,
			depends: [session_exe, fake_compositor, fake_services],
			protocol: 'tap',
			timeout: 60,
		)
	endforeach
	test(
		'session priority',
		executable(
			'session_priority_test',
			'headless/session_priority_test.c',
			'support/bus.c',
			'support/process.c',
			'support/services.c',
			'support/session.c',
			c_args: test_c_args,
			include_directories: test_support_inc,
			dependencies: [cmocka_dep, test_client_dep],
		),
		env: announce_env,
		depends: [session_exe, fake_compositor, fake_services],
		protocol: 'tap',
		timeout: 60,
	)
	session_services_test = executable(
		'session_services_test',
		'headless/session_services_test.c',
		'support/autostart.c',
		'support/bus.c',
		'support/desktop.c',
		'support/process.c',
		'support/services.c',
		'support/session.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [cmocka_dep, test_client_dep],
	)
	foreach part : range(13)
		part_env = announce_env
		part_env.set('POOP_PART', '@0@/13'.format(part))
		test(
			'session services @0@'.format(part),
			session_services_test,
			env: part_env,
			depends: [session_exe, fake_compositor, fake_services, fake_service],
			protocol: 'tap',
			timeout: 60,
		)
	endforeach
endif

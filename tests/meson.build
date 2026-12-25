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
	'desktop_entry',
	'environment',
	'error',
	'exec_line',
	'host',
	'launch',
	'options',
	'ready_message',
	'restart',
	'service_restart',
	'session_env',
	'shared',
	'shortcut',
	'sync',
	'unit_name',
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

test(
	'layout',
	executable(
		'layout_test',
		'unit/layout_test.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [core_dep, mimalloc_dep, cmocka_dep],
		link_args: ['-Wl,--wrap=calloc'],
	),
	env: test_env,
	protocol: 'tap',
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
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep, test_client_dep],
		link_args: server_fault_args,
	),
	env: test_env,
	protocol: 'tap',
)

test(
	'input',
	executable(
		'input_test',
		'headless/input_test.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep],
		link_args: ['-Wl,--wrap=calloc', '-Wl,--wrap=xkb_keymap_new_from_names'],
	),
	env: test_env,
	protocol: 'tap',
)

test(
	'listen_socket',
	executable(
		'listen_socket_test',
		'headless/listen_socket_test.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep, test_client_dep],
	),
	env: test_env,
	protocol: 'tap',
)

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

fake_compositor = executable('fake-compositor', 'support/fake_compositor.c', c_args: test_c_args)
session_env = test_env
session_env.set('POOPWM_BINARY', poopwm_exe.full_path())
session_env.set('POOPWM_SESSION_BINARY', session_exe.full_path())
session_env.set('FAKE_COMPOSITOR', fake_compositor.full_path())
test(
	'session',
	executable(
		'session_test',
		'headless/session_test.c',
		'support/process.c',
		'support/session.c',
		c_args: test_c_args,
		include_directories: test_support_inc,
		dependencies: [cmocka_dep, test_client_dep],
	),
	env: session_env,
	depends: [poopwm_exe, session_exe, fake_compositor],
	protocol: 'tap',
)

fake_service = executable('fake-service', 'support/fake_service.c', c_args: test_c_args)
supervisor_env = session_env
supervisor_env.set('FAKE_SERVICE', fake_service.full_path())
test(
	'supervisor',
	executable(
		'supervisor_test',
		'headless/supervisor_test.c',
		'support/autostart.c',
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
	timeout: 90,
)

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
	test(
		'session announcement',
		executable(
			'session_announce_test',
			'headless/session_announce_test.c',
			'support/bus.c',
			'support/desktop.c',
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
	test(
		'session services',
		executable(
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
		),
		env: announce_env,
		depends: [session_exe, fake_compositor, fake_services, fake_service],
		protocol: 'tap',
		timeout: 60,
	)
endif

test_support_inc = include_directories('support')

# No GPU and no real display: tests must run anywhere, including CI.
test_env = environment({
	'WLR_BACKENDS': 'headless',
	'WLR_RENDERER': 'pixman',
})

if get_option('mimalloc')
	test(
		'allocator',
		executable(
			'allocator_test',
			'unit/allocator_test.c',
			include_directories: test_support_inc,
			dependencies: [wlroots_dep, mimalloc_dep, cmocka_dep],
		),
		env: test_env,
		protocol: 'tap',
	)
endif

foreach name : ['error', 'host']
	test(
		name,
		executable(
			name + '_test',
			'unit/' + name + '_test.c',
			include_directories: test_support_inc,
			dependencies: [core_dep, mimalloc_dep, cmocka_dep],
		),
		env: test_env,
		protocol: 'tap',
	)
endforeach

# Fault injection: calls to these functions go to __wrap_ versions in the test.
server_faults = [
	'calloc',
	'wl_display_create',
	'wl_event_loop_add_signal',
	'wlr_backend_autocreate',
	'wlr_renderer_autocreate',
	'wlr_allocator_autocreate',
	'wlr_scene_create',
	'wlr_backend_start',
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
		include_directories: test_support_inc,
		dependencies: [platform_dep, mimalloc_dep, cmocka_dep],
		link_args: server_fault_args,
	),
	env: test_env,
	protocol: 'tap',
)

# Black-box tests. tools/dev release runs them against the optimized binary by
# overriding POOPWM_BINARY, so they must not depend on anything else.
program_env = test_env
program_env.set('POOPWM_BINARY', poopwm_exe.full_path())
test(
	'program',
	executable(
		'program_test',
		'headless/program_test.c',
		include_directories: test_support_inc,
		dependencies: [core_dep, cmocka_dep],
	),
	env: program_env,
	depends: poopwm_exe,
	protocol: 'tap',
)

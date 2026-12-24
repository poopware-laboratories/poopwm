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

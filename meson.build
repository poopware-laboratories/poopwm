project(
	'poopwm',
	'c',
	version: '0.0.0',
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

# MemorySanitizer reports false errors unless every library is built with it, and
# the system's Wayland libraries are not. It covers core only.
have_platform = 'memory' not in get_option('b_sanitize')
if have_platform
	# subproject(), not dependency(): a system copy must never be picked up silently.
	wlroots_dep = subproject(
		'wlroots',
		default_options: [
			'c_std=c11',
			'default_library=static',
			'examples=false',
			'tests=false',
		],
	).get_variable('wlroots').as_system()
endif

mimalloc_dep = []
if get_option('mimalloc')
	mimalloc_dep = subproject('mimalloc').get_variable('mimalloc_dep')
endif

cmocka_dep = dependency('cmocka', version: '>=2.0').as_system()

poopwm_inc = include_directories('include')

subdir('src')
subdir('tests')

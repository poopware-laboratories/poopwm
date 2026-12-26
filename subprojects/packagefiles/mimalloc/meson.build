project(
	'mimalloc',
	'c',
	version: '3.7.3',
	license: 'MIT',
	default_options: ['c_std=gnu11', 'warning_level=0', 'werror=false'],
)

mimalloc_args = ['-DMI_MALLOC_OVERRIDE=1', '-w']
# Without this, mimalloc checks itself all the time, which makes it slower than glibc. Debug
# builds keep that, because it also finds mistakes in how we use it. The others get guard pages
# around mimalloc's own data, checked frees and protected free lists instead.
if get_option('optimization') != '0'
	mimalloc_args += ['-DNDEBUG', '-DMI_SECURE=2']
endif

# static.c is upstream's single-file build. Warnings are off: this is not our code.
mimalloc_lib = static_library(
	'mimalloc',
	'src/static.c',
	include_directories: 'include',
	c_args: mimalloc_args,
	pic: true,
)

# link_whole keeps the malloc and free overrides even when nothing refers to them.
mimalloc_dep = declare_dependency(
	link_whole: mimalloc_lib,
	include_directories: include_directories('include', is_system: true),
)

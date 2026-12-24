# expat has no Meson build of its own. This is just enough for wayland-scanner, which
# reads trusted files while we build.
project('expat', 'c', version: '2.8.5')

# The system may have a file of this name too, for its own build of expat.
configure_file(
	configuration: {
		'BYTEORDER': host_machine.endian() == 'little' ? 1234 : 4321,
		'XML_CONTEXT_BYTES': 1024,
		'XML_DEV_URANDOM': 1,
		'XML_DTD': 1,
		'XML_GE': 1,
		'XML_NS': 1,
	},
	output: 'expat_config.h',
)

expat_dep = declare_dependency(
	link_with: static_library(
		'expat',
		'lib/random_dev_urandom.c',
		'lib/xmlparse.c',
		'lib/xmlrole.c',
		'lib/xmltok.c',
	),
	include_directories: include_directories('lib'),
)
meson.override_dependency('expat', expat_dep)

# Pure logic. It gets no Wayland or wlroots dependency, so it cannot use them.
core_dep = declare_dependency(
	link_with: static_library(
		'poopwm-core',
		'core/announce.c',
		'core/autostart.c',
		'core/bus_choice.c',
		'core/check.c',
		'core/crash_record.c',
		'core/desk.c',
		'core/desktop_entry.c',
		'core/environment.c',
		'core/error.c',
		'core/exec_line.c',
		'core/frame.c',
		'core/host.c',
		'core/launch.c',
		'core/layout.c',
		'core/log_tail.c',
		'core/mode.c',
		'core/number.c',
		'core/options.c',
		'core/proc_stat.c',
		'core/protocol.c',
		'core/pull.c',
		'core/ready_message.c',
		'core/restart.c',
		'core/service_restart.c',
		'core/session_env.c',
		'core/shared.c',
		'core/shortcut.c',
		'core/sync.c',
		'core/ticket.c',
		'core/unit_name.c',
		'core/x11_formats.c',
		'core/x11_hints.c',
		include_directories: poopwm_inc,
	),
	include_directories: poopwm_inc,
)

# Protocols that we handle without the help of wlroots. It has the code of these already, but
# keeps the headers to itself.
protocol_headers = []
foreach name, folder : {
	'xdg-activation-v1': 'staging/xdg-activation',
	'xwayland-shell-v1': 'staging/xwayland-shell',
}
	protocol_headers += custom_target(
		name + '-protocol.h',
		command: [scanner, 'server-header', '@INPUT@', '@OUTPUT@'],
		input: protocol_dir / folder / name + '.xml',
		output: name + '-protocol.h',
	)
endforeach
# A header of wlroots includes this one, which it doesn't install either.
protocol_headers += subproject('wlroots').get_variable('protocols_server_header')['wlr-output-power-management-unstable-v1']
# Between us and our helper for X11 apps.
x11_protocol = meson.project_source_root() / 'protocols/poopwm-x11-v1.xml'
x11_protocol_code = custom_target(
	'poopwm-x11-v1-protocol.c',
	command: [scanner, '--strict', 'private-code', '@INPUT@', '@OUTPUT@'],
	input: x11_protocol,
	output: 'poopwm-x11-v1-protocol.c',
)
protocol_headers += custom_target(
	'poopwm-x11-v1-protocol.h',
	command: [scanner, '--strict', 'server-header', '@INPUT@', '@OUTPUT@'],
	input: x11_protocol,
	output: 'poopwm-x11-v1-protocol.h',
)
x11_client_protocol = custom_target(
	'poopwm-x11-v1-client-protocol.h',
	command: [scanner, '--strict', 'client-header', '@INPUT@', '@OUTPUT@'],
	input: x11_protocol,
	output: 'poopwm-x11-v1-client-protocol.h',
)
# wlroots has the code of this one already, but only the header for a compositor.
data_control_client_protocol = custom_target(
	'ext-data-control-v1-client-protocol.h',
	command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
	input: protocol_dir / 'staging/ext-data-control/ext-data-control-v1.xml',
	output: 'ext-data-control-v1-client-protocol.h',
)
protocols_dep = declare_dependency(
	include_directories: include_directories('.', is_system: true),
	sources: protocol_headers,
)

# Everything that touches Wayland or wlroots.
platform_dep = declare_dependency(
	link_with: static_library(
		'poopwm-platform',
		sd_bus_dep.found() ? 'platform/bus_sd.c' : 'platform/bus_none.c',
		x11_protocol_code,
		'platform/activation.c',
		'platform/autostart_files.c',
		'platform/capture.c',
		'platform/clock.c',
		'platform/compositor_log.c',
		'platform/core_dump.c',
		'platform/crash_files.c',
		'platform/crash_report.c',
		'platform/decorations.c',
		'platform/drag.c',
		'platform/gamma.c',
		'platform/idle.c',
		'platform/input.c',
		'platform/keyboard.c',
		'platform/launcher.c',
		'platform/listen_socket.c',
		'platform/monitor.c',
		'platform/pointer.c',
		'platform/popup.c',
		'platform/power.c',
		'platform/press.c',
		'platform/priority.c',
		'platform/probe.c',
		'platform/program_path.c',
		'platform/ready.c',
		'platform/sandbox.c',
		'platform/seat.c',
		'platform/selection.c',
		'platform/server.c',
		'platform/services.c',
		'platform/session.c',
		'platform/session_bus.c',
		'platform/spawn.c',
		'platform/starts.c',
		'platform/supervisor.c',
		'platform/surfaces.c',
		'platform/system_check.c',
		'platform/virtual_input.c',
		'platform/windows.c',
		'platform/x11_search.c',
		'platform/x11_service.c',
		'platform/x11_socket.c',
		'platform/x11_windows.c',
		'platform/xdg_windows.c',
		'platform/xwayland.c',
		host_machine.system() == 'linux' ? 'platform/realtime_linux.c' : 'platform/realtime_none.c',
		host_machine.system() == 'linux' ? 'platform/reaper_linux.c' : 'platform/reaper_none.c',
		c_args: sd_bus_args,
		include_directories: poopwm_inc,
		dependencies: [core_dep, wlroots_dep, sd_bus_dep, protocols_dep],
	),
	dependencies: [core_dep, wlroots_dep, sd_bus_dep],
)

# The version, and the commit it was built from.
version_dep = declare_dependency(
	compile_args: '-DPOOP_VERSION="' + meson.project_version() + '"',
	sources: vcs_tag(
		command: ['git', '-c', 'log.showSignature=false', 'log', '-1', '--format=+%h'],
		fallback: '',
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

# Its helper for X11 apps. The build for the memory sanitizer has no libxcb that it can look into.
if 'memory' not in get_option('b_sanitize')
	xcb_deps = []
	foreach name : ['xcb', 'xcb-composite', 'xcb-res', 'xcb-xfixes']
		xcb_deps += dependency(name).as_system()
	endforeach
	x11_exe = executable(
		'poopwm-x11',
		'x11.c',
		'x11/atoms.c',
		'x11/clipboard.c',
		'x11/drags.c',
		'x11/drops.c',
		'x11/from_x11.c',
		'x11/helper.c',
		'x11/listing.c',
		'x11/manager.c',
		'x11/names.c',
		'x11/offer.c',
		'x11/send.c',
		'x11/to_x11.c',
		'x11/traits.c',
		'x11/xdnd.c',
		data_control_client_protocol,
		x11_client_protocol,
		c_args: session_c_args,
		dependencies: [
			platform_dep,
			mimalloc_dep,
			version_dep,
			dependency('wayland-client').as_system(),
			xcb_deps,
		],
		install: true,
	)
endif

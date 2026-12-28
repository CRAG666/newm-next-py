project(
	'newm-next-py',
	'c',
	version: '0.5.0',
	license: 'MIT',
	meson_version: '>=1.3',
	default_options: ['c_std=gnu11', 'warning_level=2', 'buildtype=release'],
)

newm = dependency('newm')
python = dependency('python3-embed', version: '>=3.12')

config_dir = get_option('datadir') / 'newm-py'
install_data('config/config.py', install_dir: config_dir)

newm_py = executable(
	'start-newm',
	'src/main.c',
	dependencies: [newm, python, dependency('threads')],
	c_args: [
		'-Wno-unused-parameter',
		'-Wno-missing-field-initializers',
		'-DDEFAULT_CONFIG="@0@"'.format(get_option('prefix') / config_dir / 'config.py'),
	],
	install: true,
	install_rpath: get_option('prefix') == '/usr' ? '' : get_option('prefix') / get_option('libdir'),
)

install_data('newm-py.desktop', install_dir: get_option('datadir') / 'wayland-sessions')

test('config', find_program('tests/run.sh'), args: [newm_py, files('config/config.py', 'tests/config.py')])

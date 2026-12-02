project('libfaxtiff', 'c',
  version : '0.1',
  license : 'libtiff',
  default_options : [
    'c_std=c89',
    'warning_level=2',
    'werror=false',
  ],
)

cc = meson.get_compiler('c')

# Extra warnings that match the old Makefile
extra_warns = cc.get_supported_arguments([
  '-Wmissing-prototypes',
  '-Wstrict-prototypes',
])
add_project_arguments(extra_warns, language : 'c')

subdir('src')

pkg = import('pkgconfig')
pkg.generate(libfaxtiff_lib,
  name        : 'faxtiff',
  description : 'CCITT Group 3/4 fax codec extracted from libtiff',
  version     : meson.project_version(),
)

subdir('utils')
subdir('tests')

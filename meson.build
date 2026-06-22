project('libfaxtiff', 'c',
  version : '0.1',
  default_options : [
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
subdir('utils')
subdir('tests')

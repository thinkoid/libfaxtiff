stb_inc = include_directories('../third-party/stb')

executable('cfc',
  sources : 'cfc.c',
  include_directories : stb_inc,
  dependencies : [ccittfax_dep, cc.find_library('m')],
  c_args : [
    '-D_POSIX_C_SOURCE=200809L',
    '-Wno-unused-function',
    '-Wno-unused-parameter',
  ],
)

executable('cfd',
  sources : 'cfd.c',
  dependencies : ccittfax_dep,
  c_args : ['-D_POSIX_C_SOURCE=200809L'],
)

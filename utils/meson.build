# -*- mode: meson; -*-

stb_inc  = include_directories('../third-party/stb')
src_inc  = include_directories('../src')

executable('cfc',
  sources : 'cfc.c',
  include_directories : [stb_inc, src_inc],
  dependencies : [libfaxtiff_dep, cc.find_library('m')],
  c_args : [
    '-D_POSIX_C_SOURCE=200809L',
    '-Wno-unused-function',
    '-Wno-unused-parameter',
  ],
)

executable('cfd',
  sources : 'cfd.c',
  include_directories : src_inc,
  dependencies : libfaxtiff_dep,
  c_args : ['-D_POSIX_C_SOURCE=200809L'],
)

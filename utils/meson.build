# -*- mode: meson; -*-

src_inc  = include_directories('../src')

executable('cfc',
  sources : 'cfc.c',
  include_directories : src_inc,
  dependencies : libfaxtiff_dep,
  c_args : [
    '-D_POSIX_C_SOURCE=200809L',
    '-Wno-unused-function',
  ],
)

executable('cfd',
  sources : 'cfd.c',
  include_directories : src_inc,
  dependencies : libfaxtiff_dep,
  c_args : [
    '-D_POSIX_C_SOURCE=200809L',
    '-Wno-unused-function',
  ],
)

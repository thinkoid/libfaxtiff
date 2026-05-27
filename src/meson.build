# -*- mode: meson; -*-

src_inc = include_directories('.')
inc_lib = include_directories('../include')

faxtiff_lib = static_library('faxtiff',
  sources : [
    'cf.c',
    'fax3.c',
    'fax3sm.c',
  ],
  include_directories : [src_inc, inc_lib],
  pic : false,
)

faxtiff_dep = declare_dependency(
  link_with : faxtiff_lib,
  include_directories : [src_inc, inc_lib],
)

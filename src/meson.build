# -*- mode: meson; -*-

src_inc = include_directories('.')
inc_lib = include_directories('../include')

ccittfax_lib = static_library('ccittfax',
  sources : [
    'cf.c',
    'fax3.c',
    'fax3sm.c',
    'iface.c',
  ],
  include_directories : [src_inc, inc_lib],
  pic : false,
)

ccittfax_dep = declare_dependency(
  link_with : ccittfax_lib,
  include_directories : [src_inc, inc_lib],
)

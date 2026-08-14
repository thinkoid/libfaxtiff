# -*- mode: meson; -*-

src_inc = include_directories('.')
inc_lib = include_directories('../include')

libfaxtiff_lib = static_library('faxtiff',
  sources : [
    'cf.c',
    'fax3.c',
    'fax3sm.c',
  ],
  include_directories : [src_inc, inc_lib],
  install : true,
  pic : false,
)

install_headers('../include/libfaxtiff.h')

install_headers(
  '../include/libfaxtiff/config.h',
  '../include/libfaxtiff/defs.h',
  '../include/libfaxtiff/libfaxtiff.h',
  subdir : 'libfaxtiff',
)

libfaxtiff_dep = declare_dependency(
  link_with : libfaxtiff_lib,
  include_directories : [src_inc, inc_lib],
)

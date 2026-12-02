# -*- mode: meson; -*-

test_args = ['-Wno-unused-function']

exe = executable('test_roundtrip',
  files('test_roundtrip.c'),
  dependencies : libfaxtiff_dep,
  c_args : test_args,
)
test('test_roundtrip', exe)

# The vendored Z80 and its test suites.
#
# cpu/ is chimera-core-zxpoly's vendored tree as it stands there: the
# QuickerSpeccyP fork of UnrealSpeccyP's Z80 (commit 29df5a9) with
# zxpoly's hooks, kept in the fork's layout because the vendored code
# includes its neighbours by relative path. See README.md here and
# LOCAL_CHANGES.md for what zxpoly changed in it; this repository adds
# no change of its own.

# ---- the Z80 itself, as a static library the machine links.

z80_lib = static_library('usp_z80',
  files(
    'z80/z80.cpp',
    'z80/z80_opcodes.cpp',
    'z80/z80_op_tables.cpp',
    'devices/device.cpp',
  ),
  include_directories: include_directories('.'),
  pic: true,
)

z80_dep = declare_dependency(
  link_with: z80_lib,
  include_directories: include_directories('.'),
)

# ---- the headless test runner (native builds only): the real core, a
# flat test machine, and the suites ported from MrKWatkins'
# EmulatorTestSuites. The SingleStep corpus (106 MB) is not vendored;
# without it the singlestep suites are not registered, as in zxpoly.

if not meson.is_cross_build()
  brotli_root = 'tests/3rdparty/brotli/c'

  brotli_sources = files(
    brotli_root + '/common/constants.c',
    brotli_root + '/common/context.c',
    brotli_root + '/common/dictionary.c',
    brotli_root + '/common/platform.c',
    brotli_root + '/common/shared_dictionary.c',
    brotli_root + '/common/transform.c',
    brotli_root + '/dec/bit_reader.c',
    brotli_root + '/dec/decode.c',
    brotli_root + '/dec/huffman.c',
    brotli_root + '/dec/prefix.c',
    brotli_root + '/dec/state.c',
    brotli_root + '/dec/static_init.c',
  )

  cpu_tests = executable('z80tvg-cpu-tests',
    files(
      'tests/main.cpp',
      'tests/shim/device_shim.cpp',
      'tests/harness/z80_harness.cpp',
      'tests/harness/program_runner.cpp',
      'tests/suites/program_suites.cpp',
      'tests/suites/state.cpp',
      'tests/suites/instruction_suites.cpp',
      'tests/suites/interrupt_suite.cpp',
      'tests/suites/singlestep_suite.cpp',
      'tests/suites/zx_timing_suite.cpp',
    ) + brotli_sources,
    link_with: z80_lib,
    include_directories: include_directories('.', brotli_root + '/include'),
    c_args: ['-Wno-unused-function', '-Wno-unused-variable'],
    cpp_args: ['-Wno-unused-function', '-Wno-unused-variable', '-Wno-unused-but-set-variable'],
  )

  cpu_test_data = meson.current_source_dir() / 'tests/data/Program'

  test('cpu-interrupt',
    cpu_tests,
    args: ['--suite', 'interrupt', '--data', cpu_test_data],
    timeout: 120,
  )

  fs = import('fs')
  if fs.is_dir(meson.current_source_dir() / 'tests/data/Instruction/SingleStep/TestCases')
    test('cpu-singlestep-bus',
      cpu_tests,
      args: ['--suite', 'singlestep-bus', '--data', cpu_test_data],
      timeout: 600,
    )
  else
    warning('cpu: the SingleStep corpus is not in place; the singlestep suites will not run here.')
  endif
endif

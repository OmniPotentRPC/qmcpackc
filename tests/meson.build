data_dir = meson.current_source_dir() / 'data'
fixture = data_dir / 'heg_SJ_dmc.s001.scalar.dat'
qmcpack_stub = data_dir / 'qmcpack_stub.py'
test_scratch = meson.current_build_dir()

# Unit tests reach the internals through the static core.
foreach name, args : {'estimator': [fixture], 'deck': []}
  exe = executable(
    'test_' + name,
    'test_' + name + '.cpp',
    dependencies: [qmcpackc_core_dep],
    cpp_args: common_args,
  )
  test(name, exe, args: args, suite: ['unit'], timeout: 120)
endforeach

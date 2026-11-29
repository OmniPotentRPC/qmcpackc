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

# ABI tests link the shared library and build messages with the generated
# schema code.
test_deps = [schema_capnp_dep, math_dep]

capabilities = executable(
  'test_capabilities',
  'test_capabilities.c',
  include_directories: inc,
  dependencies: test_deps,
  c_args: common_args,
  link_with: libqmcpackc,
)
test('capabilities', capabilities, suite: ['abi'], timeout: 60)

session = executable(
  'test_session',
  'test_session.c',
  include_directories: inc,
  dependencies: test_deps,
  c_args: common_args,
  link_with: libqmcpackc,
)
test(
  'session_process',
  session,
  args: ['process', python.full_path(), qmcpack_stub, fixture, test_scratch / 'scratch-process'],
  suite: ['abi'],
  timeout: 300,
)
if embed_fake
  test(
    'session_embedded',
    session,
    args: ['embedded', python.full_path(), qmcpack_stub, fixture, test_scratch / 'scratch-embedded'],
    env: {'QMCPACKC_FAKE_FIXTURE': fixture},
    suite: ['abi'],
    timeout: 300,
  )
endif

# The helium example on both arms: the stand-in executable for the process
# arm, the test double for the embedded one.
if get_option('with_examples')
  he_dir = meson.project_source_root() / 'examples' / 'he'
  he_templates = [he_dir / 'he_system.xml', he_dir / 'he_vmc_section.xml']
  test(
    'example_session_process',
    session_energy,
    args: he_templates + [python.full_path(), qmcpack_stub, fixture, 'ok', '@RGPOT_INPUT@'],
    env: {'TMPDIR': test_scratch},
    suite: ['examples'],
    timeout: 300,
  )
  if embed_fake
    test(
      'example_session_embedded',
      session_energy,
      args: he_templates,
      env: {'QMCPACKC_FAKE_FIXTURE': fixture, 'TMPDIR': test_scratch},
      suite: ['examples'],
      timeout: 300,
    )
  endif
endif

dl_dep = cc.find_library('dl', required: false)
# A C program that loads the library, as a C host does. Under clang with the
# undefined-behaviour sanitizer the library refers to the C++ part of the
# sanitizer runtime, which lives in the executable: the C++ linker driver puts
# it there. Without sanitizers the choice of driver changes nothing.
profile_dlopen = executable(
  'test_profile_dlopen',
  'test_profile_dlopen.c',
  dependencies: [dl_dep],
  link_language: 'cpp',
)
test('profile_dlopen', profile_dlopen, args: [libqmcpackc], suite: ['abi'], timeout: 60)

test(
  'readme-abi-surface',
  python,
  args: [meson.current_source_dir() / 'test_readme_abi_surface.py'],
  suite: ['docs', 'packaging'],
)
test(
  'meson-install-contract',
  python,
  args: [meson.current_source_dir() / 'test_meson_install_contract.py'],
  suite: ['packaging'],
)
meson_prog = find_program('meson', required: false)
pkg_config_prog = find_program('pkg-config', 'pkgconf', required: false)
if meson_prog.found() and pkg_config_prog.found()
  test(
    'qmcpackc-installed-pkgconfig-consumer',
    python,
    args: [
      meson.current_source_dir() / 'test_installed_pkgconfig_consumer.py',
      '--source-dir',
      meson.project_source_root(),
      '--build-root',
      meson.current_build_dir() / 'installed-pkgconfig-consumer',
      '--install-prefix',
      meson.current_build_dir() / 'installed-pkgconfig-consumer-prefix',
      '--meson',
      meson_prog.full_path(),
      '--cc',
      cc.cmd_array().length() > 1 ? cc.cmd_array()[1] : cc.cmd_array()[0],
      '--pkg-config',
      pkg_config_prog.full_path(),
    ],
    is_parallel: false,
    timeout: 600,
    suite: ['packaging'],
  )
endif

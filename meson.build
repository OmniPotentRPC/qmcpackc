project(
  'qmcpackc',
  ['c', 'cpp'],
  version: '0.2.4',
  license: 'MIT',
  meson_version: '>=1.4.0',
  default_options: ['warning_level=2', 'c_std=c11', 'cpp_std=c++17'],
)

cc = meson.get_compiler('c')
cpp = meson.get_compiler('cpp')
python = find_program('python3')
pkgconfig = import('pkgconfig')
inc = include_directories('include')
src_inc = include_directories('src')

if host_machine.system() == 'windows'
  error('qmcpackc runs QMCPACK through POSIX processes and directories; Windows is not supported')
endif

# The schema pin is the rgconf commit named in subprojects/rgconf-schema.wrap.
schema_version = run_command(
  python,
  [
    '-c',
    'import re, sys; print("rgconf@" + re.search(r"directory = rgconf-([0-9a-f]+)", open(sys.argv[1]).read()).group(1))',
    meson.current_source_dir() / 'subprojects/rgconf-schema.wrap',
  ],
  check: true,
).stdout().strip()

common_args = [
  '-DQMCPACKC_VERSION_STRING="' + meson.project_version() + '"',
  '-DQMCPACKC_SCHEMA_VERSION="' + schema_version + '"',
]

if cc.get_id() != 'msvc'
  add_project_arguments('-Wpedantic', language: ['c', 'cpp'])
endif

math_dep = cc.find_library('m', required: false)
threads_dep = dependency('threads')

_rg_min = '>=0.24.0'
rgsafemath_dep = dependency('rgsafemath', version: _rg_min, required: false)
if not rgsafemath_dep.found()
  rgsafemath_sp = subproject(
    'rgsafemath',
    default_options: [
      'b_sanitize=none',
      'build_tests=false',
      'build_fortran=false',
      'with_highway=disabled',
      'with_par=false',
      'werror=false',
    ],
    required: true,
  )
  rgsafemath_dep = rgsafemath_sp.get_variable('rgsafemath_dep')
endif

capnp = find_program('capnp')
# b_sanitize=none: sanitizer lanes cover first-party code; the vendored
# c-capnproto runtime has known UB (left-shift negative, null memcpy).
capnp_c_project = subproject('c-capnproto', default_options: ['b_sanitize=none'])
capnp_c_dep = capnp_c_project.get_variable('capnp_c_dep')
capnpc_c = capnp_c_project.get_variable('capnpc_c')

# The vendored schema/*.capnp must stay byte-identical to the pinned rgconf
# commit. The check needs the checkout; without network it is skipped.
rgconf_schema = subproject('rgconf-schema', required: get_option('schema_sync'))
rgconf_schema_found = rgconf_schema.found()
if rgconf_schema_found
  rgconf_potential_capnp = rgconf_schema.get_variable('potential_capnp_file')
  rgconf_common_capnp = rgconf_schema.get_variable('common_capnp_file')
endif
subdir('schema')

# The embedded arm. with_qmcpack=false builds a stub of it; the process arm
# needs nothing from QMCPACK at build time.
with_qmcpack = get_option('with_qmcpack')
embed_fake = get_option('qmcpack_embed_fake')
embed_dir = get_option('qmcpack_embed_dir')
embed_deps = []
embed_rpath = ''
if embed_fake and not with_qmcpack
  error('qmcpack_embed_fake needs with_qmcpack=true')
endif
if with_qmcpack
  runner_embedded_sources = files('src/runner_embedded.cpp')
  if embed_fake
    runner_embedded_sources += files('src/embed_fake.cpp')
    embed_deps += declare_dependency(include_directories: include_directories('embed'))
  else
    if embed_dir == ''
      error('with_qmcpack=true needs qmcpack_embed_dir, the directory holding qmcpackc_embed.h and libqmcpackc_embed.so (see embed/README.md)')
    endif
    embed_deps += declare_dependency(
      dependencies: cpp.find_library('qmcpackc_embed', dirs: [embed_dir]),
      compile_args: ['-I' + embed_dir],
    )
    embed_rpath = embed_dir
  endif
else
  runner_embedded_sources = files('src/runner_embedded_stub.cpp')
endif

# Everything first-party, as one static library: the shared library links
# it whole and the unit tests link it directly to reach the internals.
qmcpackc_core = static_library(
  'qmcpackc_core',
  [
    'src/deck.cpp',
    'src/estimator.cpp',
    'src/qmcpackc.cpp',
    'src/qmcpackc_capabilities.c',
    'src/qmcpackc_params.c',
    'src/runner_process.cpp',
    'src/session.cpp',
    runner_embedded_sources,
  ],
  include_directories: [inc, src_inc],
  dependencies: [schema_capnp_dep, math_dep, threads_dep, embed_deps, rgsafemath_dep],
  c_args: common_args + ['-DRGPOT_QMCPACKC_BUILD'],
  cpp_args: common_args + ['-DRGPOT_QMCPACKC_BUILD'],
  gnu_symbol_visibility: 'hidden',
  pic: true,
  install: false,
)
qmcpackc_core_dep = declare_dependency(
  link_with: qmcpackc_core,
  include_directories: [inc, src_inc],
  dependencies: [schema_capnp_dep, math_dep, threads_dep, embed_deps, rgsafemath_dep],
)

# Export the qmcpackc_ ABI only, not the statically linked capnp runtime.
libqmcpackc_link_args = []
libqmcpackc_link_depends = []
if host_machine.system() == 'darwin'
  libqmcpackc_link_args += [
    '-Wl,-exported_symbols_list,' + meson.current_source_dir() / 'src/libqmcpackc.exports',
  ]
  libqmcpackc_link_depends += files('src/libqmcpackc.exports')
elif cc.has_link_argument('-Wl,--version-script=' + meson.current_source_dir() / 'src/libqmcpackc.map')
  libqmcpackc_link_args += [
    '-Wl,--version-script=' + meson.current_source_dir() / 'src/libqmcpackc.map',
  ]
  libqmcpackc_link_depends += files('src/libqmcpackc.map')
endif

libqmcpackc = library(
  'qmcpackc',
  link_whole: qmcpackc_core,
  dependencies: [schema_capnp_dep, math_dep, threads_dep, embed_deps, rgsafemath_dep],
  link_language: 'cpp',
  gnu_symbol_visibility: 'hidden',
  link_args: libqmcpackc_link_args,
  link_depends: libqmcpackc_link_depends,
  build_rpath: embed_rpath,
  install_rpath: embed_rpath,
  install: true,
  version: meson.project_version(),
  soversion: '1',
)

qmcpackc_dep = declare_dependency(
  link_with: libqmcpackc,
  include_directories: inc,
)

install_headers('include/qmcpackc.h', subdir: 'qmcpackc')
install_data(
  'schema/potential.capnp',
  'schema/common.capnp',
  install_dir: get_option('datadir') / 'qmcpackc' / 'schema',
)
pkgconfig.generate(
  name: 'qmcpackc',
  filebase: 'qmcpackc',
  libraries: libqmcpackc,
  subdirs: 'qmcpackc',
  version: meson.project_version(),
  description: 'Stable C ABI for running QMCPACK as an rgpot energy engine',
)

if get_option('with_examples')
  session_energy = executable(
    'session_energy',
    'examples/session_energy.c',
    include_directories: inc,
    dependencies: [schema_capnp_dep],
    c_args: common_args,
    link_with: libqmcpackc,
  )
endif

if get_option('with_tests')
  subdir('tests')
endif

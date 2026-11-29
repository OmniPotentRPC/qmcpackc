/* Every symbol of the minimum potential ABI profile, prefix qmcpackc, loads
 * from the built shared library, as rgpot's ProfileLoader resolves them;
 * internals and the vendored Cap'n Proto runtime do not.
 *
 * Usage: test_profile_dlopen LIBRARY
 */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

static const char *const k_profile[] = {
    "abi_version",
    "version",
    "last_error",
    "available",
    "finalize",
    "configure",
    "session_create_from_config",
    "session_configure",
    "session_destroy",
    "session_calculate_result",
    "calculate_result_from_config",
    "potential_result_size_for_force_input",
    "capabilities_result",
};

static const char *const k_hidden[] = {
    "capn_init_malloc",
    "capn_write_mem",
    "new_PotentialResult",
    "qmcpackc_decode_params",
    "qmcpackc_encode_result",
};

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s LIBRARY\n", argv[0]);
    return 2;
  }
  void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    fprintf(stderr, "dlopen %s: %s\n", argv[1], dlerror());
    return 1;
  }
  int failures = 0;
  const size_t n_profile = sizeof(k_profile) / sizeof(k_profile[0]);
  if (n_profile != 13) {
    fprintf(stderr, "the profile has 13 symbols, the list %zu\n", n_profile);
    ++failures;
  }
  for (size_t i = 0; i < n_profile; ++i) {
    char name[128];
    snprintf(name, sizeof(name), "qmcpackc_%s", k_profile[i]);
    if (!dlsym(lib, name)) {
      fprintf(stderr, "missing profile symbol %s\n", name);
      ++failures;
    }
  }
  for (size_t i = 0; i < sizeof(k_hidden) / sizeof(k_hidden[0]); ++i) {
    if (dlsym(lib, k_hidden[i])) {
      fprintf(stderr, "internal symbol %s is exported\n", k_hidden[i]);
      ++failures;
    }
  }

  int (*abi_version)(void) = (int (*)(void))dlsym(lib, "qmcpackc_abi_version");
  const char *(*version)(void) =
      (const char *(*)(void))dlsym(lib, "qmcpackc_version");
  if (!abi_version || abi_version() != 1) {
    fprintf(stderr, "qmcpackc_abi_version is not 1\n");
    ++failures;
  }
  if (!version || strncmp(version(), "qmcpackc/", 9) != 0) {
    fprintf(stderr, "qmcpackc_version does not start with qmcpackc/\n");
    ++failures;
  }
  dlclose(lib);
  if (failures) {
    fprintf(stderr, "profile_dlopen: %d check(s) failed\n", failures);
    return 1;
  }
  printf("profile_dlopen: ok\n");
  return 0;
}

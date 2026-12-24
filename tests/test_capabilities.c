/* qmcpackc_capabilities_result round-trips through the generated reader. */
#include "qmcpackc_test_util.h"

static int text_is(capn_text t, const char *want) {
  return t.len == (int)strlen(want) && memcmp(t.str, want, (size_t)t.len) == 0;
}

static const capn_text k_none = {0, "", NULL};

/* One byte value the message does not write behind its end. */
enum { k_guard = 0xA5, k_margin = 8 };

static int untouched(const uint8_t *bytes, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    if (bytes[i] != k_guard) {
      return 0;
    }
  }
  return 1;
}

int main(void) {
  size_t size = 0;
  CHECK(qmcpackc_capabilities_result(NULL, 0, &size) == -1);
  CHECK(size > 0 && size % 8 == 0);
  CHECK(qmcpackc_capabilities_result(NULL, 0, NULL) == -1);
  uint8_t *buf = malloc(size);
  size_t written = 0;
  CHECK(qmcpackc_capabilities_result(buf, size - 8, &written) == -1);
  CHECK(written == size);
  CHECK(qmcpackc_capabilities_result(buf, size, &written) == 0);
  CHECK(written == size);

  /* A short buffer stays as it is, and a long one keeps its tail. */
  uint8_t *wide = malloc(size + k_margin);
  memset(wide, k_guard, size + k_margin);
  written = 0;
  CHECK(qmcpackc_capabilities_result(wide, size - 8, &written) == -1);
  CHECK(written == size);
  CHECK(untouched(wide, size + k_margin));
  CHECK(qmcpackc_capabilities_result(wide, size + k_margin, &written) == 0);
  CHECK(written == size);
  CHECK(memcmp(wide, buf, size) == 0);
  CHECK(untouched(wide + size, k_margin));
  free(wide);

  CHECK(strncmp(qmcpackc_version(), "qmcpackc/", 9) == 0);
  CHECK(qmcpackc_abi_version() == QMCPACKC_ABI_VERSION);
  CHECK(qmcpackc_c_abi_version() == RGPOT_QMCPACKC_C_ABI_VERSION);
  CHECK(qmcpackc_last_error() != NULL);

  struct capn arena;
  CHECK(capn_init_mem(&arena, buf, written, 0) == 0);
  Capabilities_ptr ptr;
  ptr.p = capn_getp(capn_root(&arena), 0, 1);
  struct Capabilities caps;
  read_Capabilities(&caps, ptr);
  CHECK(text_is(caps.backendName, "qmcpackc"));
  CHECK(text_is(caps.backendVersion, qmcpackc_version()));
  CHECK(caps.buildVersion.len > 0 &&
        strstr(qmcpackc_version(), caps.buildVersion.str) != NULL);
  CHECK(caps.abiVersion == QMCPACKC_ABI_VERSION);
  CHECK((int)caps.available == qmcpackc_available());
  CHECK(text_is(caps.protocolFamily, "rgpot.potentials"));
  CHECK(caps.protocolMajor == 1);
  CHECK(caps.protocolMinor == 5);
  CHECK(text_is(caps.schemaId, "bd1f89fa17369103"));
  CHECK(caps.schemaVersion.len > 7 &&
        strncmp(caps.schemaVersion.str, "rgconf@", 7) == 0);
  /* The energy is a statistical estimate and every result has an error. */
  CHECK(caps.energyStochastic == 1);

  /* Energy only: no forces, no gradient. */
  CHECK(capn_len(caps.operations) == 1);
  CHECK(capn_get16(caps.operations, 0) == Capabilities_Operation_energy);

  capn_resolve(&caps.configKinds);
  capn_resolve(&caps.loweredCommonFields);
  CHECK(caps.configKinds.len == 1);
  CHECK(text_is(capn_get_text(caps.configKinds, 0, k_none), "qmcpack"));
  CHECK(caps.loweredCommonFields.type == CAPN_NULL ||
        caps.loweredCommonFields.len == 0);

  capn_free(&arena);
  free(buf);
  return test_finish_main("capabilities");
}

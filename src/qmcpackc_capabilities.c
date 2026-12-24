/* Cap'n Proto Capabilities discovery for the qmcpackc backend. */
#include "qmcpackc.h"

#include "potential.capnp.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef QMCPACKC_SCHEMA_VERSION
#define QMCPACKC_SCHEMA_VERSION ""
#endif
#ifndef QMCPACKC_VERSION_STRING
#define QMCPACKC_VERSION_STRING "0.0.0"
#endif

static capn_text text_of(const char *s) {
  capn_text t = {(int)strlen(s), s, NULL};
  return t;
}

int qmcpackc_capabilities_result(void *capabilities_capnp,
                                 size_t capabilities_capnp_capacity_bytes,
                                 size_t *capabilities_capnp_size_bytes) {
  /* QMCPACK is asked for the energy alone; no forces, no gradient. */
  static const uint16_t operations[] = {
      Capabilities_Operation_energy,
  };
  static const char *const config_kinds[] = {"qmcpack"};

  if (!capabilities_capnp_size_bytes)
    return -1;
  *capabilities_capnp_size_bytes = 0;

  struct capn arena;
  capn_init_malloc(&arena);
  capn_ptr root = capn_root(&arena);
  if (root.type == CAPN_NULL) {
    capn_free(&arena);
    return -1;
  }

  const size_t n_ops = sizeof(operations) / sizeof(operations[0]);
  const size_t n_kinds = sizeof(config_kinds) / sizeof(config_kinds[0]);

  Capabilities_ptr caps = new_Capabilities(root.seg);
  capn_list16 op_list = capn_new_list16(root.seg, (int)n_ops);
  capn_ptr kind_list = capn_new_ptr_list(root.seg, (int)n_kinds);
  if (caps.p.type == CAPN_NULL || op_list.p.type == CAPN_NULL ||
      kind_list.type == CAPN_NULL) {
    capn_free(&arena);
    return -1;
  }
  for (size_t i = 0; i < n_ops; ++i)
    capn_set16(op_list, (int)i, operations[i]);
  for (size_t i = 0; i < n_kinds; ++i) {
    if (capn_set_text(kind_list, (int)i, text_of(config_kinds[i])) != 0) {
      capn_free(&arena);
      return -1;
    }
  }

  const char *version = qmcpackc_version();
  struct Capabilities view;
  memset(&view, 0, sizeof(view));
  view.backendName = text_of("qmcpackc");
  view.backendVersion = text_of(version ? version : "");
  view.abiVersion = qmcpackc_abi_version();
  view.available = qmcpackc_available() ? 1 : 0;
  view.operations = op_list;
  /* loweredCommonFields stays null: the CommonMethodSpec overlay has no
   * faithful lowering into a QMCPACK deck and a set overlay is refused. */
  view.configKinds = kind_list;
  view.schemaVersion = text_of(QMCPACKC_SCHEMA_VERSION);
  view.protocolFamily = text_of("rgpot.potentials");
  view.protocolMajor = 1;
  view.protocolMinor = 5; /* const protocolMinor in schema/potential.capnp */
  view.schemaId = text_of("bd1f89fa17369103");
  view.bridgeAbiMajor = 1;
  view.bridgeAbiMinor = 0;
  view.bridgeLayout = 1;
  view.dlpackMajor = 1;
  view.dlpackMinor = 0;
  view.bridgeFeatures = 0;
  view.buildVersion = text_of(QMCPACKC_VERSION_STRING);
  view.buildRevision = text_of("");
  view.energyStochastic = 1;
  write_Capabilities(&view, caps);
  if (capn_setp(root, 0, caps.p) != 0) {
    capn_free(&arena);
    return -1;
  }

  size_t cap = 4096;
  uint8_t *scratch = (uint8_t *)malloc(cap);
  if (!scratch) {
    capn_free(&arena);
    return -1;
  }
  int written = capn_write_mem(&arena, scratch, cap, 0);
  if (written < 0) {
    cap = 1024u * 1024u;
    uint8_t *grown = (uint8_t *)realloc(scratch, cap);
    if (!grown) {
      free(scratch);
      capn_free(&arena);
      return -1;
    }
    scratch = grown;
    written = capn_write_mem(&arena, scratch, cap, 0);
  }
  capn_free(&arena);
  if (written < 0) {
    free(scratch);
    return -1;
  }
  *capabilities_capnp_size_bytes = (size_t)written;
  if (!capabilities_capnp ||
      capabilities_capnp_capacity_bytes < (size_t)written) {
    free(scratch);
    return -1;
  }
  memcpy(capabilities_capnp, scratch, (size_t)written);
  free(scratch);
  return 0;
}

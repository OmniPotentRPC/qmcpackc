/* Shared helpers for the qmcpackc C tests: Cap'n Proto message builders,
 * a result reader and a minimal check macro. Header-only; each test is one
 * translation unit. */
#pragma once

#if !defined(_GNU_SOURCE) && !defined(__APPLE__)
#define _GNU_SOURCE
#endif

#include "potential.capnp.h"
#include "qmcpackc.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__)
#define TEST_HELPER __attribute__((unused))
#else
#define TEST_HELPER
#endif

static int g_failures = 0;

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "%s:%d: CHECK failed: %s\n  last error: %s\n", __FILE__, \
              __LINE__, #cond, qmcpackc_last_error());                         \
      ++g_failures;                                                            \
    }                                                                          \
  } while (0)

#define CHECK_NEAR(a, b, tol)                                                  \
  do {                                                                         \
    const double check_a_ = (a), check_b_ = (b);                               \
    if (!(fabs(check_a_ - check_b_) <= (tol))) {                               \
      fprintf(stderr, "%s:%d: CHECK_NEAR failed: %s = %.17g, %s = %.17g\n",    \
              __FILE__, __LINE__, #a, check_a_, #b, check_b_);                 \
      ++g_failures;                                                            \
    }                                                                          \
  } while (0)

#define CHECK_REL(a, b, rel)                                                   \
  do {                                                                         \
    const double check_a_ = (a), check_b_ = (b);                               \
    if (!(fabs(check_a_ - check_b_) <= (rel)*fabs(check_b_))) {                \
      fprintf(stderr, "%s:%d: CHECK_REL failed: %s = %.17g, %s = %.17g\n",     \
              __FILE__, __LINE__, #a, check_a_, #b, check_b_);                 \
      ++g_failures;                                                            \
    }                                                                          \
  } while (0)

TEST_HELPER static int test_finish_main(const char *name) {
  if (g_failures) {
    fprintf(stderr, "%s: %d check(s) failed\n", name, g_failures);
    return 1;
  }
  printf("%s: ok\n", name);
  return 0;
}

TEST_HELPER static capn_text test_text(const char *s) {
  capn_text t = {s ? (int)strlen(s) : 0, s ? s : "", NULL};
  return t;
}

/* QmcpackParams with the schema defaults and empty texts. */
TEST_HELPER static struct QmcpackParams test_params_defaults(void) {
  struct QmcpackParams p;
  memset(&p, 0, sizeof(p));
  p.systemTemplatePath = test_text("");
  p.sectionTemplatePath = test_text("");
  p.method = test_text("dmc");
  p.energyUnit = test_text("hartree");
  p.workDir = test_text("");
  p.orbitalFileTemplate = test_text("");
  return p;
}

/* Serialise the arena into a malloc'd flat message. */
TEST_HELPER static uint8_t *test_finish(struct capn *arena, size_t *size) {
  uint8_t *buf = malloc(1 << 16);
  const int n = buf ? capn_write_mem(arena, buf, 1 << 16, 0) : -1;
  capn_free(arena);
  if (n < 0) {
    free(buf);
    *size = 0;
    return NULL;
  }
  *size = (size_t)n;
  return buf;
}

/* Fill p->command from an argument vector inside seg. */
TEST_HELPER static void test_set_command(struct QmcpackParams *p,
                                         struct capn_segment *seg,
                                         const char **command,
                                         int n_command) {
  if (n_command <= 0)
    return;
  p->command = capn_new_ptr_list(seg, n_command);
  for (int i = 0; i < n_command; ++i)
    capn_set_text(p->command, i, test_text(command[i]));
}

/* A bare QmcpackParams message. */
TEST_HELPER static uint8_t *test_encode_params(const struct QmcpackParams *p,
                                               const char **command,
                                               int n_command, size_t *size) {
  struct capn arena;
  capn_init_malloc(&arena);
  capn_ptr root = capn_root(&arena);
  struct QmcpackParams view = *p;
  test_set_command(&view, root.seg, command, n_command);
  QmcpackParams_ptr ptr = new_QmcpackParams(root.seg);
  write_QmcpackParams(&view, ptr);
  capn_setp(root, 0, ptr.p);
  return test_finish(&arena, size);
}

/* PotentialConfig holding the qmcpack arm; with_common adds an empty
 * CommonMethodSpec overlay. */
TEST_HELPER static uint8_t *test_encode_config(const struct QmcpackParams *p,
                                               const char **command,
                                               int n_command, int with_common,
                                               size_t *size) {
  struct capn arena;
  capn_init_malloc(&arena);
  capn_ptr root = capn_root(&arena);
  struct QmcpackParams params = *p;
  test_set_command(&params, root.seg, command, n_command);
  PotentialConfig_ptr cfg = new_PotentialConfig(root.seg);
  struct PotentialConfig view;
  memset(&view, 0, sizeof(view));
  view.which = PotentialConfig_qmcpack;
  view.qmcpack = new_QmcpackParams(root.seg);
  write_QmcpackParams(&params, view.qmcpack);
  view.emtRasmussenParameters = 1;
  if (with_common)
    view.common = new_CommonMethodSpec(root.seg);
  write_PotentialConfig(&view, cfg);
  capn_setp(root, 0, cfg.p);
  return test_finish(&arena, size);
}

/* PotentialConfig with no arm: a config this backend refuses. */
TEST_HELPER static uint8_t *test_encode_other_config(size_t *size) {
  struct capn arena;
  capn_init_malloc(&arena);
  capn_ptr root = capn_root(&arena);
  PotentialConfig_ptr cfg = new_PotentialConfig(root.seg);
  struct PotentialConfig view;
  memset(&view, 0, sizeof(view));
  view.which = PotentialConfig_none;
  view.emtRasmussenParameters = 1;
  write_PotentialConfig(&view, cfg);
  capn_setp(root, 0, cfg.p);
  return test_finish(&arena, size);
}

/* ForceInput for n atoms. box may be NULL. */
TEST_HELPER static uint8_t *test_encode_force_input(
    int n, const double *pos, const int *numbers, const double *box,
    const char *length_unit, const char *energy_unit, int has_key,
    long long key, size_t *size) {
  struct capn arena;
  capn_init_malloc(&arena);
  capn_ptr root = capn_root(&arena);
  struct ForceInput view;
  memset(&view, 0, sizeof(view));
  view.pos = capn_new_list64(root.seg, 3 * n);
  for (int i = 0; i < 3 * n; ++i)
    capn_set64(view.pos, i, capn_from_f64(pos[i]));
  view.atmnrs = capn_new_list32(root.seg, n);
  for (int i = 0; i < n; ++i)
    capn_set32(view.atmnrs, i, (uint32_t)numbers[i]);
  if (box) {
    view.box = capn_new_list64(root.seg, 9);
    for (int i = 0; i < 9; ++i)
      capn_set64(view.box, i, capn_from_f64(box[i]));
  }
  view.lengthUnit = test_text(length_unit);
  view.energyUnit = test_text(energy_unit);
  view.multiplicity = 1;
  view.hasOrbitalKey = has_key ? 1 : 0;
  view.orbitalKey = (int64_t)key;
  ForceInput_ptr ptr = new_ForceInput(root.seg);
  write_ForceInput(&view, ptr);
  capn_setp(root, 0, ptr.p);
  return test_finish(&arena, size);
}

/* The scalar fields of a PotentialResult message the tests read. */
typedef struct test_result {
  double energy;
  double uncertainty;
  unsigned long long samples;
  int forces_valid;
  int n_forces;
  unsigned long long force_eval_count;
} test_result;

/* 0, or -1 when the bytes are not a PotentialResult. */
TEST_HELPER static int test_read_result(const void *buf, size_t size,
                                        test_result *out) {
  struct capn arena;
  memset(out, 0, sizeof(*out));
  if (capn_init_mem(&arena, (const uint8_t *)buf, size, 0) != 0)
    return -1;
  PotentialResult_ptr ptr;
  ptr.p = capn_getp(capn_root(&arena), 0, 1);
  if (ptr.p.type != CAPN_STRUCT) {
    capn_free(&arena);
    return -1;
  }
  struct PotentialResult view;
  read_PotentialResult(&view, ptr);
  capn_resolve(&view.forces.p);
  out->energy = view.energy;
  out->uncertainty = view.energyUncertainty;
  out->samples = (unsigned long long)view.energySamples;
  out->forces_valid = view.forcesValid ? 1 : 0;
  out->n_forces = view.forces.p.type == CAPN_NULL ? 0 : view.forces.p.len;
  out->force_eval_count = (unsigned long long)view.forceEvalCount;
  capn_free(&arena);
  return 0;
}

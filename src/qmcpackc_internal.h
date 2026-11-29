/* Cap'n Proto boundary of qmcpackc: plain C value types and the functions
 * that decode and encode messages. The generated schema code is C and is
 * only included from the C translation units. Not installed. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define QMCPACKC_UNIT_CAP 32

/* Decoded QmcpackParams. Strings are owned (malloc) and never NULL. */
typedef struct qmcpackc_config {
  char **command; /* n_command owned strings */
  size_t n_command;
  char *system_template_path;
  char *section_template_path;
  char *method;
  uint32_t walkers;
  double time_step;
  double target_energy_uncertainty;
  uint32_t max_blocks;
  uint32_t equilibration_blocks;
  char *energy_unit;
  char *work_dir;
  char *orbital_file_template;
  uint32_t blocks_per_section;
  uint32_t steps_per_block;
} qmcpackc_config;

/* Decoded ForceInput: the geometry as the caller sent it. Arrays are owned. */
typedef struct qmcpackc_step {
  size_t n_atoms;
  double *pos;  /* 3 * n_atoms, in length_unit */
  int *numbers; /* n_atoms */
  double box[9];
  int has_box;
  int has_orbital_key;
  long long orbital_key;
  char length_unit[QMCPACKC_UNIT_CAP];
  char energy_unit[QMCPACKC_UNIT_CAP];
} qmcpackc_step;

void qmcpackc_config_free(qmcpackc_config *cfg);
void qmcpackc_step_free(qmcpackc_step *step);

/* Each returns 0, or -1 with a reason in err. The output is zeroed first
 * and is safe to free after a failure. */
int qmcpackc_decode_params(const void *buf, size_t len, qmcpackc_config *out,
                           char *err, size_t errlen);
int qmcpackc_decode_potential_config(const void *buf, size_t len,
                                     qmcpackc_config *out, char *err,
                                     size_t errlen);
int qmcpackc_decode_force_input(const void *buf, size_t len,
                                qmcpackc_step *out, char *err, size_t errlen);

/* A PotentialResult with energy, energyUncertainty and energySamples,
 * forcesValid = false and no forces. Returns the bytes written into out,
 * or -1 when capacity is too small. */
int qmcpackc_encode_result(double energy, double uncertainty,
                           unsigned long long samples, void *out,
                           size_t capacity);
/* Bytes qmcpackc_encode_result writes; the same for every result. */
size_t qmcpackc_result_size(void);

#ifdef __cplusplus
}
#endif

/* Energy of a helium atom with an error bar, through libqmcpackc.
 *
 *   session_energy SYSTEM_TEMPLATE SECTION_TEMPLATE [COMMAND [ARG...]]
 *
 * The two templates are examples/he/he_system.xml and
 * examples/he/he_vmc_section.xml. COMMAND and its arguments are the
 * argument vector of the process arm, with @RGPOT_INPUT@ where the input
 * file name goes, for example `qmcpack @RGPOT_INPUT@`. With no COMMAND the
 * embedded arm runs, in a build that has it.
 *
 * The program builds a QmcpackParams and a ForceInput with the generated
 * Cap'n Proto writer, creates one session and calls it three times:
 *
 *   1. one VMC section on the atom;
 *   2. the same geometry again, which adds a section and pools its blocks
 *      with the first, so the samples grow and the error bar shrinks;
 *   3. after the session is reconfigured with a target uncertainty, one
 *      call that loops sections until the pooled error is at or below it.
 *
 * Each reply prints energy, energyUncertainty, energySamples and
 * forcesValid as a reader of the PotentialResult sees them. */
#include "potential.capnp.h"
#include "qmcpackc.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static capn_text text(const char *s) {
  capn_text t = {(int)strlen(s), s, NULL};
  return t;
}

/* A PotentialConfig with the qmcpack arm. Returns the bytes written into
 * out, or -1. */
static int encode_config(const char *system_template,
                         const char *section_template, char **command,
                         int n_command, double target, uint32_t max_blocks,
                         uint8_t *out, size_t capacity) {
  struct capn arena;
  capn_init_malloc(&arena);
  capn_ptr root = capn_root(&arena);

  struct QmcpackParams p;
  memset(&p, 0, sizeof(p));
  p.systemTemplatePath = text(system_template);
  p.sectionTemplatePath = text(section_template);
  p.method = text("vmc");
  p.walkers = 32;
  p.timeStep = 0.1;
  p.blocksPerSection = 64;
  p.stepsPerBlock = 100;
  p.targetEnergyUncertainty = target;
  p.maxBlocks = max_blocks;
  p.equilibrationBlocks = 0; /* chosen from each series */
  p.energyUnit = text("hartree");
  p.workDir = text("");
  p.orbitalFileTemplate = text("");
  if (n_command > 0) {
    p.command = capn_new_ptr_list(root.seg, n_command);
    for (int i = 0; i < n_command; ++i)
      capn_set_text(p.command, i, text(command[i]));
  }

  struct PotentialConfig config;
  memset(&config, 0, sizeof(config));
  config.which = PotentialConfig_qmcpack;
  config.qmcpack = new_QmcpackParams(root.seg);
  write_QmcpackParams(&p, config.qmcpack);
  config.emtRasmussenParameters = 1; /* the schema default */
  PotentialConfig_ptr ptr = new_PotentialConfig(root.seg);
  write_PotentialConfig(&config, ptr);
  capn_setp(root, 0, ptr.p);
  const int size = capn_write_mem(&arena, out, capacity, 0);
  capn_free(&arena);
  return size;
}

/* A ForceInput for one helium atom at the origin, lengths in bohr and the
 * reply in hartree. Returns the bytes written into out, or -1. */
static int encode_helium(uint8_t *out, size_t capacity) {
  struct capn arena;
  capn_init_malloc(&arena);
  capn_ptr root = capn_root(&arena);

  struct ForceInput fi;
  memset(&fi, 0, sizeof(fi));
  fi.pos = capn_new_list64(root.seg, 3);
  for (int i = 0; i < 3; ++i)
    capn_set64(fi.pos, i, capn_from_f64(0.0));
  fi.atmnrs = capn_new_list32(root.seg, 1);
  capn_set32(fi.atmnrs, 0, 2);
  fi.lengthUnit = text("bohr");
  fi.energyUnit = text("hartree");
  fi.multiplicity = 1; /* the schema default */
  ForceInput_ptr ptr = new_ForceInput(root.seg);
  write_ForceInput(&fi, ptr);
  capn_setp(root, 0, ptr.p);
  const int size = capn_write_mem(&arena, out, capacity, 0);
  capn_free(&arena);
  return size;
}

/* One call on the session; prints what the PotentialResult holds. */
static int step(QmcpackCSession *session, const char *label,
                const uint8_t *force_input, size_t force_input_size) {
  static uint8_t reply[4096];
  size_t written = 0;
  const QmcpackCResult r = qmcpackc_session_calculate_result(
      session, force_input, force_input_size, reply, sizeof(reply), &written);
  if (!r.ok) {
    fprintf(stderr, "%s failed: %s\n", label,
            qmcpackc_session_last_error(session));
    return -1;
  }
  struct capn arena;
  if (capn_init_mem(&arena, reply, written, 0) != 0) {
    fprintf(stderr, "%s: the reply does not parse\n", label);
    return -1;
  }
  PotentialResult_ptr ptr;
  ptr.p = capn_getp(capn_root(&arena), 0, 1);
  struct PotentialResult result;
  read_PotentialResult(&result, ptr);
  QmcpackCEstimate pool;
  memset(&pool, 0, sizeof(pool));
  (void)qmcpackc_session_last_estimate(session, &pool);
  printf("%s\n", label);
  printf("  energy            = %.8f hartree\n", result.energy);
  printf("  energyUncertainty = %.3e hartree\n", result.energyUncertainty);
  printf("  energySamples     = %llu\n",
         (unsigned long long)result.energySamples);
  printf("  forcesValid       = %s\n", result.forcesValid ? "true" : "false");
  printf("  pooled: %zu sections, %zu blocks, %zu discarded, plateau %s\n",
         pool.sections, pool.blocks, pool.discarded,
         pool.plateau ? "yes" : "no");
  capn_free(&arena);
  return 0;
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr,
            "usage: %s SYSTEM_TEMPLATE SECTION_TEMPLATE [COMMAND [ARG...]]\n",
            argv[0]);
    return 2;
  }
  char **command = argv + 3;
  const int n_command = argc - 3;
  printf("%s, arm: %s\n", qmcpackc_version(),
         n_command > 0 ? "process" : "embedded");

  static uint8_t config[8192];
  static uint8_t force_input[1024];
  int config_size =
      encode_config(argv[1], argv[2], command, n_command, 0.0, 0, config,
                    sizeof(config));
  const int force_input_size = encode_helium(force_input, sizeof(force_input));
  if (config_size < 0 || force_input_size < 0) {
    fprintf(stderr, "could not encode the messages\n");
    return 1;
  }

  QmcpackCSession *session =
      qmcpackc_session_create_from_config(config, (size_t)config_size);
  if (!session) {
    fprintf(stderr, "%s\n", qmcpackc_last_error());
    return 1;
  }
  printf("run directory: %s\n", qmcpackc_session_run_directory(session));
  if (qmcpackc_session_warning(session)[0] != '\0')
    printf("warning: %s\n", qmcpackc_session_warning(session));

  int rc = 0;
  if (step(session, "call 1: one section", force_input,
           (size_t)force_input_size) != 0 ||
      step(session, "call 2: same geometry, pooled with call 1", force_input,
           (size_t)force_input_size) != 0)
    rc = 1;

  /* A target of 1 mHa, with at most 640 pooled blocks. Reconfiguring drops
   * the geometry the session holds, so this pool starts empty. */
  if (rc == 0) {
    config_size = encode_config(argv[1], argv[2], command, n_command, 1.0e-3,
                                640, config, sizeof(config));
    if (config_size < 0 ||
        qmcpackc_session_configure(session, config, (size_t)config_size) !=
            0) {
      fprintf(stderr, "reconfigure failed: %s\n", qmcpackc_last_error());
      rc = 1;
    } else if (step(session, "call 3: sections until 1e-3 hartree or 640 blocks",
                    force_input, (size_t)force_input_size) != 0) {
      rc = 1;
    }
  }

  qmcpackc_session_destroy(session);
  qmcpackc_finalize();
  if (rc == 0)
    printf("SESSION_ENERGY_OK\n");
  return rc;
}

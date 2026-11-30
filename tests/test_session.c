/* The session semantics through the public C ABI, on either arm.
 *
 * Usage: test_session ARM PYTHON STUB FIXTURE SCRATCH
 *
 * ARM is `process` (the command is PYTHON STUB FIXTURE MODE @RGPOT_INPUT@)
 * or `embedded` (an empty command; the build links the test double of the
 * embed interface). Both stand-ins write the fixture series with every
 * LocalEnergy raised by 1e-5 times the index of the section, so the pooled
 * mean is known; a section that continues walkers gets the series without
 * its first two rows, the transient. The standard errors are reference numbers computed
 * independently from the same rows (tests/data/README.md).
 */
#include "qmcpackc_test_util.h"

#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>

#define N_ROWS 32
#define SECTION_OFFSET 1.0e-5
#define HARTREE_IN_EV 27.211386245988

static const char *g_python = "";
static const char *g_stub = "";
static const char *g_fixture = "";
static const char *g_scratch = "";
static int g_embedded = 0;

static double g_energy[N_ROWS];
static double g_weight[N_ROWS];
static char g_system_path[1024];
static char g_section_path[1024];
static char g_section_fail_path[1024];
static char g_bad_system_path[1024];

static const char k_system_template[] =
    "<?xml version=\"1.0\"?>\n"
    "<simulation>\n"
    "  <project id=\"h2\" series=\"0\"/>\n"
    "  <qmcsystem>\n"
    "    <simulationcell>\n"
    "      <parameter name=\"lattice\" units=\"bohr\">\n"
    "@RGPOT_LATTICE@\n"
    "      </parameter>\n"
    "    </simulationcell>\n"
    "    <particleset name=\"ion0\" size=\"@RGPOT_NATOMS@\">\n"
    "      <!-- species @RGPOT_IONIDS@ -->\n"
    "      <attrib name=\"position\" datatype=\"posArray\">\n"
    "@RGPOT_POSITIONS@\n"
    "      </attrib>\n"
    "    </particleset>\n"
    "    <!-- orbitals @RGPOT_ORBITAL_FILE@ -->\n"
    "  </qmcsystem>\n"
    "</simulation>\n";

static const char k_section_template[] =
    "<qmc method=\"@RGPOT_METHOD@\" move=\"pbyp\">\n"
    "  <!-- rgpot-section @RGPOT_SECTION@ -->\n"
    "  <parameter name=\"blocks\">@RGPOT_BLOCKS@</parameter>\n"
    "</qmc>\n";

static const char k_section_fail_template[] =
    "<qmc method=\"@RGPOT_METHOD@\" move=\"pbyp\">\n"
    "  <!-- rgpot-section @RGPOT_SECTION@ FAKE-SECTION-FAIL -->\n"
    "  <parameter name=\"blocks\">@RGPOT_BLOCKS@</parameter>\n"
    "</qmc>\n";

static int write_text(const char *path, const char *text) {
  FILE *f = fopen(path, "wb");
  if (!f)
    return -1;
  const size_t n = strlen(text);
  const int ok = fwrite(text, 1, n, f) == n;
  return (fclose(f) == 0 && ok) ? 0 : -1;
}

/* Newly allocated contents of a file, or NULL. */
static char *read_text(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  char *buf = malloc(1 << 16);
  if (!buf) {
    fclose(f);
    return NULL;
  }
  const size_t n = fread(buf, 1, (1 << 16) - 1, f);
  buf[n] = '\0';
  fclose(f);
  return buf;
}

static int load_fixture(void) {
  FILE *f = fopen(g_fixture, "rb");
  if (!f)
    return -1;
  char line[1024];
  int rows = 0;
  while (fgets(line, sizeof(line), f)) {
    if (line[0] == '#')
      continue;
    double e = 0.0, w = 0.0;
    if (sscanf(line, "%*d %lf %*f %*f %*f %*f %lf", &e, &w) != 2)
      continue;
    if (rows < N_ROWS) {
      g_energy[rows] = e;
      g_weight[rows] = w;
    }
    ++rows;
  }
  fclose(f);
  return rows == N_ROWS ? 0 : -1;
}

/* Weighted mean of `sections` sections: the first drops discard_first
 * leading blocks, the later ones discard_rest. */
static double pooled_mean(int sections, int discard_first, int discard_rest) {
  double weight = 0.0, sum = 0.0;
  for (int s = 0; s < sections; ++s) {
    for (int i = (s == 0 ? discard_first : discard_rest); i < N_ROWS; ++i) {
      weight += g_weight[i];
      sum += g_weight[i] * (g_energy[i] + SECTION_OFFSET * s);
    }
  }
  return sum / weight;
}

static struct QmcpackParams base_params(void) {
  struct QmcpackParams p = test_params_defaults();
  p.systemTemplatePath = test_text(g_system_path);
  p.sectionTemplatePath = test_text(g_section_path);
  p.workDir = test_text(g_scratch);
  p.orbitalFileTemplate = test_text("/orbitals/image-@RGPOT_ORBITAL_KEY@.h5");
  p.equilibrationBlocks = 2;
  p.blocksPerSection = 32;
  return p;
}

/* Fill command with the argument vector of the stand-in; returns its
 * length, 0 on the embedded arm. */
static int stub_command(const char *mode, const char *command[5]) {
  command[0] = g_python;
  command[1] = g_stub;
  command[2] = g_fixture;
  command[3] = mode;
  command[4] = "@RGPOT_INPUT@";
  return g_embedded ? 0 : 5;
}

static QmcpackCSession *make_session(const struct QmcpackParams *p,
                                     const char *mode) {
  const char *command[5];
  const int n = stub_command(mode, command);
  size_t size = 0;
  uint8_t *buf = test_encode_params(p, command, n, &size);
  QmcpackCSession *session = qmcpackc_session_create(buf, size);
  free(buf);
  return session;
}

/* One call for H2 with bond length z along the third axis. */
static QmcpackCResult call(QmcpackCSession *session, double z,
                           const char *length_unit, const char *energy_unit,
                           test_result *out, size_t *written) {
  const double pos[6] = {0.0, 0.0, 0.0, 0.0, 0.0, z};
  const int numbers[2] = {1, 1};
  const double box[9] = {20.0, 0.0, 0.0, 0.0, 20.0, 0.0, 0.0, 0.0, 20.0};
  size_t fi_size = 0;
  uint8_t *fi = test_encode_force_input(2, pos, numbers, box, length_unit,
                                        energy_unit, 1, 7, &fi_size);
  const size_t need =
      qmcpackc_potential_result_size_for_force_input(fi, fi_size);
  CHECK(need > 0 && need % 8 == 0);
  uint8_t result[4096];
  memset(out, 0, sizeof(*out));
  *written = 0;
  QmcpackCResult r = qmcpackc_session_calculate_result(
      session, fi, fi_size, result, sizeof(result), written);
  if (r.ok) {
    CHECK(*written == need);
    CHECK(test_read_result(result, *written, out) == 0);
    CHECK(r.message[0] == '\0');
  } else {
    CHECK(*written == 0);
    CHECK(r.message[0] != '\0');
    CHECK(r.energy_h == 0.0);
  }
  free(fi);
  return r;
}

static int estimate_of(const QmcpackCSession *session, QmcpackCEstimate *e) {
  memset(e, 0, sizeof(*e));
  return qmcpackc_session_last_estimate(session, e);
}

/* One call, a second call on the same geometry, a changed geometry. */
static void test_pooling(void) {
  struct QmcpackParams p = base_params();
  QmcpackCSession *session = make_session(&p, "ok");
  CHECK(session != NULL);
  if (!session)
    return;
  CHECK(strstr(qmcpackc_session_run_directory(session), g_scratch) != NULL);
  QmcpackCEstimate e;
  CHECK(estimate_of(session, &e) == -1);

  test_result first, second, moved, back;
  size_t written = 0;

  QmcpackCResult r = call(session, 1.4, "bohr", "hartree", &first, &written);
  CHECK(r.ok == 1);
  const double mean_1 = pooled_mean(1, 2, 2);
  CHECK_NEAR(first.energy, mean_1, 1e-12);
  CHECK_NEAR(r.energy_h, mean_1, 1e-12);
  CHECK_REL(first.energy, -1.1103536350369216, 1e-12);
  CHECK_REL(first.uncertainty, 2.350742040928e-04, 1e-9);
  CHECK(first.samples == 30);
  CHECK(first.forces_valid == 0);
  CHECK(first.n_forces == 0);
  CHECK(first.force_eval_count == 1);
  CHECK(estimate_of(session, &e) == 0);
  CHECK(e.blocks == 30 && e.discarded == 2 && e.sections == 1);
  CHECK(e.plateau == 1 && e.plateau_level == 0 && e.plateau_blocks == 30);
  CHECK_NEAR(e.mean, mean_1, 1e-12);

  /* The deck holds the geometry in bohr and the keyed orbital file. */
  char path[2048];
  snprintf(path, sizeof(path), "%s/g0001/system.xml",
           qmcpackc_session_run_directory(session));
  char *deck = read_text(path);
  CHECK(deck != NULL);
  if (deck) {
    CHECK(strstr(deck, "\n0 0 0\n0 0 1.4\n") != NULL);
    CHECK(strstr(deck, "\n20 0 0\n0 20 0\n0 0 20\n") != NULL);
    CHECK(strstr(deck, "species H H") != NULL);
    CHECK(strstr(deck, "size=\"2\"") != NULL);
    CHECK(strstr(deck, "orbitals /orbitals/image-7.h5") != NULL);
    CHECK(strstr(deck, "@RGPOT_") == NULL);
    free(deck);
  }

  /* The same geometry: one more section, pooled with the first. */
  r = call(session, 1.4, "bohr", "hartree", &second, &written);
  CHECK(r.ok == 1);
  const double mean_2 = pooled_mean(2, 2, 2);
  CHECK_NEAR(second.energy, mean_2, 1e-12);
  CHECK(fabs(mean_2 - mean_1) > 1e-6);
  CHECK_REL(second.uncertainty, 1.911141651576e-04, 1e-9);
  CHECK(second.samples == 45);
  CHECK(second.samples > first.samples);
  CHECK(second.uncertainty <= first.uncertainty);
  CHECK(estimate_of(session, &e) == 0);
  /* The process arm starts new walkers per section and discards again;
   * the embedded arm continues them and discards once. */
  CHECK(e.blocks == 60 && e.sections == 2);
  CHECK(e.discarded == (g_embedded ? 2u : 4u));
  if (!g_embedded) {
    snprintf(path, sizeof(path), "%s/g0001/s0001/qmc.in.xml",
             qmcpackc_session_run_directory(session));
    deck = read_text(path);
    CHECK(deck != NULL);
    if (deck) {
      CHECK(strstr(deck, "rgpot-section 1 ") != NULL);
      CHECK(strstr(deck, "<qmc method=\"dmc\" move=\"pbyp\">") != NULL);
      CHECK(strstr(deck, "\"blocks\">32<") != NULL);
      CHECK(strstr(deck, "<mcwalkerset") == NULL);
      CHECK(strstr(deck, "</simulation>") != NULL);
      free(deck);
    }
  }

  /* Another geometry, in Angstrom and eV: the statistics start over. */
  r = call(session, 0.8, "angstrom", "eV", &moved, &written);
  CHECK(r.ok == 1);
  CHECK_NEAR(r.energy_h, mean_1, 1e-12);
  CHECK_REL(moved.energy, mean_1 * HARTREE_IN_EV, 1e-12);
  CHECK_REL(moved.uncertainty, 2.350742040928e-04 * HARTREE_IN_EV, 1e-9);
  CHECK(moved.samples == 30);
  CHECK(estimate_of(session, &e) == 0);
  CHECK(e.blocks == 30 && e.sections == 1);
  snprintf(path, sizeof(path), "%s/g0002/system.xml",
           qmcpackc_session_run_directory(session));
  deck = read_text(path);
  CHECK(deck != NULL);
  if (deck) {
    /* 0.8 Angstrom is 1.5117... bohr; the cell is 37.79... bohr. */
    CHECK(strstr(deck, "\n0 0 0\n0 0 1.51178") != NULL);
    CHECK(strstr(deck, "\n37.7945") != NULL);
    free(deck);
  }

  /* The first geometry again: nothing of its earlier pool is kept. */
  r = call(session, 1.4, "bohr", "hartree", &back, &written);
  CHECK(r.ok == 1);
  CHECK_NEAR(back.energy, mean_1, 1e-12);
  CHECK(back.samples == 30);

  /* A new configuration drops the geometry held. */
  {
    const char *command[5];
    const int n = stub_command("ok", command);
    size_t size = 0;
    uint8_t *buf = test_encode_config(&p, command, n, 0, &size);
    CHECK(qmcpackc_session_configure(session, buf, size) == 0);
    free(buf);
    CHECK(estimate_of(session, &e) == -1);
    r = call(session, 1.4, "bohr", "hartree", &back, &written);
    CHECK(r.ok == 1);
    CHECK(back.samples == 30);
    CHECK(qmcpackc_session_configure(session, NULL, 0) == -1);
    CHECK(qmcpackc_session_configure(NULL, NULL, 0) == -1);
  }
  qmcpackc_session_destroy(session);
}

/* With a target one call loops over sections. */
static void test_target(void) {
  struct QmcpackParams p = base_params();
  p.targetEnergyUncertainty = 1.5e-4;
  p.maxBlocks = 300;
  QmcpackCSession *session = make_session(&p, "ok");
  CHECK(session != NULL);
  if (!session)
    return;
  test_result met, again;
  size_t written = 0;
  QmcpackCEstimate e;

  /* 30, 60 and 90 blocks give 2.35e-4, 1.91e-4 and 1.55e-4; 120 blocks
   * give 1.46e-4, the first value at or below the target. */
  QmcpackCResult r = call(session, 1.4, "bohr", "hartree", &met, &written);
  CHECK(r.ok == 1);
  CHECK(estimate_of(session, &e) == 0);
  CHECK(e.sections == 4 && e.blocks == 120 && e.plateau == 1);
  CHECK(met.uncertainty <= 1.5e-4);
  CHECK_REL(met.uncertainty, 1.459071122243e-04, 1e-9);
  CHECK(met.samples == 76);
  CHECK_NEAR(met.energy, pooled_mean(4, 2, 2), 1e-12);

  /* The target holds: another call runs nothing. */
  r = call(session, 1.4, "bohr", "hartree", &again, &written);
  CHECK(r.ok == 1);
  CHECK(estimate_of(session, &e) == 0);
  CHECK(e.sections == 4 && e.blocks == 120);
  CHECK(again.energy == met.energy);
  CHECK(again.uncertainty == met.uncertainty);
  qmcpackc_session_destroy(session);

  /* A target out of reach stops at maxBlocks and still answers. */
  p.targetEnergyUncertainty = 1.0e-6;
  p.maxBlocks = 90;
  session = make_session(&p, "ok");
  CHECK(session != NULL);
  if (!session)
    return;
  r = call(session, 1.4, "bohr", "hartree", &met, &written);
  CHECK(r.ok == 1);
  CHECK(estimate_of(session, &e) == 0);
  CHECK(e.sections == 3 && e.blocks == 90);
  CHECK(met.uncertainty > 1.0e-6);
  CHECK_REL(met.uncertainty, 1.551579668877e-04, 1e-9);
  CHECK(met.samples == 67);
  CHECK_NEAR(met.energy, pooled_mean(3, 2, 2), 1e-12);
  qmcpackc_session_destroy(session);

  /* The count left open: the rule drops one block of this series. */
  p = base_params();
  p.equilibrationBlocks = 0;
  session = make_session(&p, "ok");
  CHECK(session != NULL);
  if (!session)
    return;
  r = call(session, 1.4, "bohr", "hartree", &met, &written);
  CHECK(r.ok == 1);
  CHECK(estimate_of(session, &e) == 0);
  CHECK(e.blocks == 31 && e.discarded == 1);
  CHECK_REL(met.energy, -1.1103968078553303, 1e-12);
  CHECK_REL(met.uncertainty, 2.314056799648e-04, 1e-9);
  CHECK(met.samples == 31);
  qmcpackc_session_destroy(session);
}

/* A failed run is an error result with the tail of the output. */
static void test_failure(void) {
  struct QmcpackParams p = base_params();
  if (g_embedded)
    p.sectionTemplatePath = test_text(g_section_fail_path);
  QmcpackCSession *session = make_session(&p, "fail");
  CHECK(session != NULL);
  if (!session)
    return;
  test_result out;
  size_t written = 0;
  QmcpackCEstimate e;
  QmcpackCResult r = call(session, 1.4, "bohr", "hartree", &out, &written);
  CHECK(r.ok == 0);
  CHECK(written == 0);
  const char *full = qmcpackc_session_last_error(session);
  CHECK(strstr(full, g_embedded ? "QMCPACK-FAKE-LOG-MARKER"
                                : "QMCPACK-STUB-STDERR-MARKER") != NULL);
  CHECK(strstr(full, "walker population collapsed") != NULL);
  CHECK(strcmp(full, qmcpackc_last_error()) == 0);
  CHECK(strncmp(r.message, full, strlen(r.message)) == 0);
  CHECK(estimate_of(session, &e) == -1);
  /* The failure repeats; it is never turned into an energy. */
  r = call(session, 1.4, "bohr", "hartree", &out, &written);
  CHECK(r.ok == 0);
  qmcpackc_session_destroy(session);

  if (!g_embedded) {
    /* Exit status 0 with no scalar.dat. */
    p = base_params();
    session = make_session(&p, "silent");
    CHECK(session != NULL);
    if (session) {
      r = call(session, 1.4, "bohr", "hartree", &out, &written);
      CHECK(r.ok == 0);
      CHECK(strstr(qmcpackc_session_last_error(session),
                   "wrote no scalar.dat") != NULL);
      qmcpackc_session_destroy(session);
    }
    /* A command that is not there. */
    const char *missing[2] = {"/nonexistent/qmcpackc/qmcpack",
                              "@RGPOT_INPUT@"};
    size_t size = 0;
    uint8_t *buf = test_encode_params(&p, missing, 2, &size);
    session = qmcpackc_session_create(buf, size);
    free(buf);
    CHECK(session != NULL);
    if (session) {
      r = call(session, 1.4, "bohr", "hartree", &out, &written);
      CHECK(r.ok == 0);
      CHECK(strstr(qmcpackc_session_last_error(session),
                   "is not an executable file") != NULL);
      qmcpackc_session_destroy(session);
    }
  }
}

/* The process arm reads back walkers a section checkpointed. */
static void test_walker_continuation(void) {
  if (g_embedded)
    return;
  struct QmcpackParams p = base_params();
  QmcpackCSession *session = make_session(&p, "checkpoint");
  CHECK(session != NULL);
  if (!session)
    return;
  test_result out;
  size_t written = 0;
  QmcpackCEstimate e;
  QmcpackCResult r = call(session, 1.4, "bohr", "hartree", &out, &written);
  CHECK(r.ok == 1);
  r = call(session, 1.4, "bohr", "hartree", &out, &written);
  CHECK(r.ok == 1);
  /* The stand-in writes 30 blocks for a section that continues walkers.
   * None of them is discarded: 30 + 30 blocks, 2 left out in all. */
  CHECK(estimate_of(session, &e) == 0);
  CHECK(e.blocks == 60 && e.discarded == 2 && e.sections == 2);
  CHECK(e.plateau == 1);
  CHECK_NEAR(out.energy, pooled_mean(2, 2, 2), 1e-12);
  CHECK_REL(out.uncertainty, 1.911141651576e-04, 1e-9);
  CHECK(out.samples == 45);
  char path[2048];
  snprintf(path, sizeof(path), "%s/g0001/s0001/qmc.in.xml",
           qmcpackc_session_run_directory(session));
  char *deck = read_text(path);
  CHECK(deck != NULL);
  if (deck) {
    CHECK(strstr(deck, "<mcwalkerset fileroot=\"rgpot-walkers\" "
                       "version=\"0 6\" collected=\"yes\"/>\n<qmc ") != NULL);
    free(deck);
  }
  qmcpackc_session_destroy(session);
}

/* A system template with a seed has no warning, and on the process arm a
 * section that starts new walkers runs with the seed raised by its index. */
static void test_seed(void) {
  char seeded_path[1100];
  snprintf(seeded_path, sizeof(seeded_path), "%s/system-seeded.xml",
           g_scratch);
  char text[4096];
  snprintf(text, sizeof(text),
           "<?xml version=\"1.0\"?>\n<simulation>\n"
           "  <project id=\"h2\" series=\"0\"/>\n"
           "  <random seed=\"17\"/>\n"
           "  <!-- @RGPOT_POSITIONS@ -->\n"
           "</simulation>\n");
  CHECK(write_text(seeded_path, text) == 0);

  struct QmcpackParams p = base_params();
  QmcpackCSession *plain = make_session(&p, "ok");
  CHECK(plain != NULL);
  if (plain) {
    /* The shared template has no <random> element: the session runs and
     * says that its results do not repeat. */
    CHECK(strstr(qmcpackc_session_warning(plain), "no <random seed") != NULL);
    CHECK(strstr(qmcpackc_session_warning(plain), "clock") != NULL);
    qmcpackc_session_destroy(plain);
  }
  CHECK(qmcpackc_session_warning(NULL)[0] == '\0');

  p.systemTemplatePath = test_text(seeded_path);
  const char *modes[2] = {"ok", "checkpoint"};
  for (int m = 0; m < (g_embedded ? 1 : 2); ++m) {
    QmcpackCSession *session = make_session(&p, modes[m]);
    CHECK(session != NULL);
    if (!session)
      continue;
    CHECK(qmcpackc_session_warning(session)[0] == '\0');
    test_result out;
    size_t written = 0;
    QmcpackCResult r = call(session, 1.4, "bohr", "hartree", &out, &written);
    CHECK(r.ok == 1);
    r = call(session, 1.4, "bohr", "hartree", &out, &written);
    CHECK(r.ok == 1);
    if (!g_embedded) {
      char path[2048];
      snprintf(path, sizeof(path), "%s/g0001/s0000/qmc.in.xml",
               qmcpackc_session_run_directory(session));
      char *first = read_text(path);
      snprintf(path, sizeof(path), "%s/g0001/s0001/qmc.in.xml",
               qmcpackc_session_run_directory(session));
      char *second = read_text(path);
      CHECK(first != NULL && second != NULL);
      if (first && second) {
        CHECK(strstr(first, "<random seed=\"17\"/>") != NULL);
        /* New walkers: seed + 1. Walkers read back: the generator state
         * comes with them and the seed stays. */
        CHECK(strstr(second, m == 0 ? "<random seed=\"18\"/>"
                                    : "<random seed=\"17\"/>") != NULL);
      }
      free(first);
      free(second);
    }
    qmcpackc_session_destroy(session);
  }
}

/* Arguments and configurations that are refused. */
static void test_refusals(void) {
  struct QmcpackParams p = base_params();
  const char *command[5];
  const int n = stub_command("ok", command);
  size_t size = 0;
  uint8_t *buf = NULL;

  CHECK(qmcpackc_session_create(NULL, 0) == NULL);
  CHECK(qmcpackc_last_error()[0] != '\0');
  CHECK(qmcpackc_session_create_from_config(NULL, 0) == NULL);
  qmcpackc_session_destroy(NULL);
  CHECK(qmcpackc_session_last_error(NULL)[0] == '\0');
  CHECK(qmcpackc_session_run_directory(NULL)[0] == '\0');
  CHECK(qmcpackc_potential_result_size_for_force_input(NULL, 0) == 0);

  /* A valid PotentialConfig checks and creates. */
  buf = test_encode_config(&p, command, n, 0, &size);
  CHECK(qmcpackc_configure(buf, size) == 0);
  CHECK(qmcpackc_last_error()[0] == '\0');
  QmcpackCSession *session = qmcpackc_session_create_from_config(buf, size);
  CHECK(session != NULL);
  qmcpackc_session_destroy(session);

  /* One-shot: config and step in one call. */
  {
    const double pos[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 1.4};
    const int numbers[2] = {1, 1};
    size_t fi_size = 0, written = 0;
    uint8_t *fi = test_encode_force_input(2, pos, numbers, NULL, "bohr",
                                          "hartree", 1, 7, &fi_size);
    uint8_t result[4096];
    /* The template asks for the lattice and this step has no box. */
    QmcpackCResult r = qmcpackc_calculate_result_from_config(
        buf, size, fi, fi_size, result, sizeof(result), &written);
    CHECK(r.ok == 0);
    CHECK(written == 0);
    CHECK(strstr(qmcpackc_last_error(), "the box is not set") != NULL);
    free(fi);

    const double box[9] = {20.0, 0.0, 0.0, 0.0, 20.0, 0.0, 0.0, 0.0, 20.0};
    fi = test_encode_force_input(2, pos, numbers, box, "bohr", "hartree", 1, 7,
                                 &fi_size);
    r = qmcpackc_calculate_result_from_config(buf, size, fi, fi_size, result,
                                              sizeof(result), &written);
    CHECK(r.ok == 1);
    test_result out;
    CHECK(test_read_result(result, written, &out) == 0);
    CHECK_NEAR(out.energy, pooled_mean(1, 2, 2), 1e-12);
    CHECK(out.samples == 30);

    /* A buffer that is too small: the size comes back, nothing runs. */
    session = qmcpackc_session_create_from_config(buf, size);
    CHECK(session != NULL);
    if (session) {
      QmcpackCEstimate e;
      written = 0;
      r = qmcpackc_session_calculate_result(session, fi, fi_size, result, 8,
                                            &written);
      CHECK(r.ok == 0);
      CHECK(written ==
            qmcpackc_potential_result_size_for_force_input(fi, fi_size));
      CHECK(strstr(r.message, "buffer holds 8 bytes") != NULL);
      CHECK(estimate_of(session, &e) == -1);
      r = qmcpackc_session_calculate_result(session, fi, fi_size, result,
                                            sizeof(result), NULL);
      CHECK(r.ok == 0);
      /* A step without the orbital key the template asks for. */
      free(fi);
      fi = test_encode_force_input(2, pos, numbers, box, "bohr", "hartree", 0,
                                   0, &fi_size);
      r = qmcpackc_session_calculate_result(session, fi, fi_size, result,
                                            sizeof(result), &written);
      CHECK(r.ok == 0);
      CHECK(strstr(r.message, "carries no orbital key") != NULL);
      /* Units this backend does not know. */
      free(fi);
      fi = test_encode_force_input(2, pos, numbers, box, "furlong", "hartree",
                                   1, 7, &fi_size);
      r = qmcpackc_session_calculate_result(session, fi, fi_size, result,
                                            sizeof(result), &written);
      CHECK(r.ok == 0);
      CHECK(strstr(r.message, "unknown length unit") != NULL);
      qmcpackc_session_destroy(session);
    }
    free(fi);
    /* One atom is a valid step; a truncated message is not. */
    fi = test_encode_force_input(1, pos, numbers, NULL, "bohr", "hartree", 0,
                                 0, &fi_size);
    CHECK(qmcpackc_potential_result_size_for_force_input(fi, fi_size) > 0);
    CHECK(qmcpackc_potential_result_size_for_force_input(fi, 8) == 0);
    free(fi);
  }
  free(buf);

  /* The common overlay has no lowering here. */
  buf = test_encode_config(&p, command, n, 1, &size);
  CHECK(qmcpackc_configure(buf, size) == -1);
  CHECK(strstr(qmcpackc_last_error(), "PotentialConfig.common") != NULL);
  CHECK(qmcpackc_session_create_from_config(buf, size) == NULL);
  free(buf);

  /* Another arm. */
  buf = test_encode_other_config(&size);
  CHECK(qmcpackc_configure(buf, size) == -1);
  CHECK(strstr(qmcpackc_last_error(), "is not qmcpack") != NULL);
  free(buf);

  /* Fields that do not fit. */
  struct QmcpackParams bad = base_params();
  bad.systemTemplatePath = test_text("");
  CHECK(make_session(&bad, "ok") == NULL);
  CHECK(strstr(qmcpackc_last_error(), "systemTemplatePath is not set") != NULL);
  bad = base_params();
  bad.sectionTemplatePath = test_text("/nonexistent/qmcpackc/section.xml");
  CHECK(make_session(&bad, "ok") == NULL);
  CHECK(strstr(qmcpackc_last_error(), "cannot read the section template") !=
        NULL);
  bad = base_params();
  bad.systemTemplatePath = test_text(g_bad_system_path);
  CHECK(make_session(&bad, "ok") == NULL);
  CHECK(strstr(qmcpackc_last_error(), "holds a <qmc> element") != NULL);
  bad = base_params();
  bad.targetEnergyUncertainty = 1.0e-4;
  CHECK(make_session(&bad, "ok") == NULL);
  CHECK(strstr(qmcpackc_last_error(), "maxBlocks is not") != NULL);
  bad = base_params();
  bad.maxBlocks = 8;
  CHECK(make_session(&bad, "ok") == NULL);
  CHECK(strstr(qmcpackc_last_error(), "maxBlocks is 8") != NULL);
  bad = base_params();
  bad.method = test_text("rmc");
  CHECK(make_session(&bad, "ok") == NULL);
  CHECK(strstr(qmcpackc_last_error(), "not vmc or dmc") != NULL);
  bad = base_params();
  bad.energyUnit = test_text("erg");
  CHECK(make_session(&bad, "ok") == NULL);
  CHECK(strstr(qmcpackc_last_error(), "unknown energy unit") != NULL);

  /* An empty command asks for the embedded arm. */
  if (!qmcpackc_has_embedded()) {
    buf = test_encode_params(&p, NULL, 0, &size);
    CHECK(qmcpackc_session_create(buf, size) == NULL);
    CHECK(strstr(qmcpackc_last_error(), "no embedded QMCPACK") != NULL);
    free(buf);
  }
}

/* The embedded arm holds one open system per process. */
static void test_one_embedded_system(void) {
  if (!g_embedded)
    return;
  struct QmcpackParams p = base_params();
  QmcpackCSession *holder = make_session(&p, "ok");
  QmcpackCSession *other = make_session(&p, "ok");
  CHECK(holder != NULL && other != NULL);
  if (!holder || !other)
    return;
  test_result out;
  size_t written = 0;
  QmcpackCResult r = call(holder, 1.4, "bohr", "hartree", &out, &written);
  CHECK(r.ok == 1);
  r = call(other, 1.4, "bohr", "hartree", &out, &written);
  CHECK(r.ok == 0);
  CHECK(strstr(r.message, "one system per process") != NULL);
  /* The holder is untouched and keeps pooling. */
  r = call(holder, 1.4, "bohr", "hartree", &out, &written);
  CHECK(r.ok == 1);
  CHECK(out.samples == 45);
  qmcpackc_session_destroy(holder);
  r = call(other, 1.4, "bohr", "hartree", &out, &written);
  CHECK(r.ok == 1);
  CHECK(out.samples == 30);
  qmcpackc_session_destroy(other);
}

int main(int argc, char **argv) {
  if (argc < 6) {
    fprintf(stderr, "usage: %s ARM PYTHON STUB FIXTURE SCRATCH\n", argv[0]);
    return 2;
  }
  g_embedded = strcmp(argv[1], "embedded") == 0;
  g_python = argv[2];
  g_stub = argv[3];
  g_fixture = argv[4];
  g_scratch = argv[5];
  if (mkdir(g_scratch, 0755) != 0 && errno != EEXIST) {
    fprintf(stderr, "cannot create %s\n", g_scratch);
    return 2;
  }
  if (load_fixture() != 0) {
    fprintf(stderr, "cannot read %d rows from %s\n", N_ROWS, g_fixture);
    return 2;
  }
  snprintf(g_system_path, sizeof(g_system_path), "%s/system.xml", g_scratch);
  snprintf(g_section_path, sizeof(g_section_path), "%s/section.xml",
           g_scratch);
  snprintf(g_section_fail_path, sizeof(g_section_fail_path),
           "%s/section-fail.xml", g_scratch);
  snprintf(g_bad_system_path, sizeof(g_bad_system_path),
           "%s/system-with-qmc.xml", g_scratch);
  if (write_text(g_system_path, k_system_template) != 0 ||
      write_text(g_section_path, k_section_template) != 0 ||
      write_text(g_section_fail_path, k_section_fail_template) != 0 ||
      write_text(g_bad_system_path,
                 "<simulation>@RGPOT_POSITIONS@<qmc method=\"vmc\"/>"
                 "</simulation>\n") != 0) {
    fprintf(stderr, "cannot write the templates under %s\n", g_scratch);
    return 2;
  }
  CHECK(qmcpackc_has_embedded() == 1 || !g_embedded);

  test_pooling();
  test_target();
  test_failure();
  test_walker_continuation();
  test_seed();
  test_refusals();
  test_one_embedded_system();
  qmcpackc_finalize();
  return test_finish_main(g_embedded ? "session_embedded" : "session_process");
}

/* QmcpackParams / PotentialConfig / ForceInput decoding and PotentialResult
 * encoding with the vendored c-capnproto runtime. */
#include "qmcpackc_internal.h"

#include "potential.capnp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_err(char *err, size_t errlen, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

static void set_err(char *err, size_t errlen, const char *fmt, ...) {
  if (!err || errlen == 0)
    return;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(err, errlen, fmt, ap);
  va_end(ap);
}

/* Owned copy of a Cap'n Proto text; fallback when the text is empty. */
static char *dup_text(capn_text text, const char *fallback) {
  const char *src = text.str;
  size_t n = (text.len > 0 && text.str) ? (size_t)text.len : 0;
  if (n == 0) {
    src = fallback;
    n = strlen(fallback);
  }
  char *copy = malloc(n + 1);
  if (!copy)
    return NULL;
  if (n)
    memcpy(copy, src, n);
  copy[n] = '\0';
  return copy;
}

static void copy_unit(char *out, capn_text text, const char *fallback) {
  const char *src = text.str;
  size_t n = (text.len > 0 && text.str) ? (size_t)text.len : 0;
  if (n == 0) {
    src = fallback;
    n = strlen(fallback);
  }
  if (n >= QMCPACKC_UNIT_CAP)
    n = QMCPACKC_UNIT_CAP - 1;
  memcpy(out, src, n);
  out[n] = '\0';
}

void qmcpackc_config_free(qmcpackc_config *cfg) {
  if (!cfg)
    return;
  if (cfg->command)
    for (size_t i = 0; i < cfg->n_command; ++i)
      free(cfg->command[i]);
  free(cfg->command);
  free(cfg->system_template_path);
  free(cfg->section_template_path);
  free(cfg->method);
  free(cfg->energy_unit);
  free(cfg->work_dir);
  free(cfg->orbital_file_template);
  memset(cfg, 0, sizeof(*cfg));
}

void qmcpackc_step_free(qmcpackc_step *step) {
  if (!step)
    return;
  free(step->pos);
  free(step->numbers);
  memset(step, 0, sizeof(*step));
}

/* The struct the message root points at, or a null pointer. */
static capn_ptr message_root(struct capn *arena, const void *buf, size_t len) {
  capn_ptr none;
  memset(&none, 0, sizeof(none));
  if (!buf || len == 0)
    return none;
  if (capn_init_mem(arena, (const uint8_t *)buf, len, 0) != 0)
    return none;
  capn_ptr root = capn_getp(capn_root(arena), 0, 1);
  if (root.type != CAPN_STRUCT) {
    capn_free(arena);
    return none;
  }
  return root;
}

static int decode_params_struct(QmcpackParams_ptr ptr, qmcpackc_config *out,
                                char *err, size_t errlen) {
  static const capn_text k_none = {0, "", NULL};
  struct QmcpackParams view;
  memset(&view, 0, sizeof(view));
  read_QmcpackParams(&view, ptr);

  capn_ptr command = view.command;
  capn_resolve(&command);
  size_t n_command = 0;
  if (command.type == CAPN_PTR_LIST) {
    n_command = (size_t)command.len;
  } else if (command.type != CAPN_NULL) {
    set_err(err, errlen, "QmcpackParams.command is not a list of text");
    return -1;
  }
  if (n_command > 0) {
    out->command = calloc(n_command, sizeof(*out->command));
    if (!out->command) {
      set_err(err, errlen, "out of memory");
      return -1;
    }
    out->n_command = n_command;
    for (size_t i = 0; i < n_command; ++i) {
      out->command[i] = dup_text(capn_get_text(command, (int)i, k_none), "");
      if (!out->command[i]) {
        set_err(err, errlen, "out of memory");
        return -1;
      }
    }
  }
  out->system_template_path = dup_text(view.systemTemplatePath, "");
  out->section_template_path = dup_text(view.sectionTemplatePath, "");
  out->method = dup_text(view.method, "dmc");
  out->energy_unit = dup_text(view.energyUnit, "hartree");
  out->work_dir = dup_text(view.workDir, "");
  out->orbital_file_template = dup_text(view.orbitalFileTemplate, "");
  if (!out->system_template_path || !out->section_template_path ||
      !out->method || !out->energy_unit || !out->work_dir ||
      !out->orbital_file_template) {
    set_err(err, errlen, "out of memory");
    return -1;
  }
  out->walkers = view.walkers;
  out->time_step = view.timeStep;
  out->target_energy_uncertainty = view.targetEnergyUncertainty;
  out->max_blocks = view.maxBlocks;
  out->equilibration_blocks = view.equilibrationBlocks;
  out->blocks_per_section = view.blocksPerSection;
  out->steps_per_block = view.stepsPerBlock;
  return 0;
}

int qmcpackc_decode_params(const void *buf, size_t len, qmcpackc_config *out,
                           char *err, size_t errlen) {
  memset(out, 0, sizeof(*out));
  struct capn arena;
  QmcpackParams_ptr ptr;
  ptr.p = message_root(&arena, buf, len);
  if (ptr.p.type != CAPN_STRUCT) {
    set_err(err, errlen, "the QmcpackParams message does not parse");
    return -1;
  }
  const int rc = decode_params_struct(ptr, out, err, errlen);
  capn_free(&arena);
  if (rc != 0)
    qmcpackc_config_free(out);
  return rc;
}

int qmcpackc_decode_potential_config(const void *buf, size_t len,
                                     qmcpackc_config *out, char *err,
                                     size_t errlen) {
  memset(out, 0, sizeof(*out));
  struct capn arena;
  PotentialConfig_ptr ptr;
  ptr.p = message_root(&arena, buf, len);
  if (ptr.p.type != CAPN_STRUCT) {
    set_err(err, errlen, "the PotentialConfig message does not parse");
    return -1;
  }
  struct PotentialConfig view;
  memset(&view, 0, sizeof(view));
  read_PotentialConfig(&view, ptr);
  int rc = -1;
  if (view.which != PotentialConfig_qmcpack) {
    set_err(err, errlen,
            "the PotentialConfig arm is not qmcpack, the one this backend "
            "accepts");
  } else {
    capn_ptr common = view.common.p;
    capn_resolve(&common);
    capn_ptr arm = view.qmcpack.p;
    capn_resolve(&arm);
    if (common.type == CAPN_STRUCT) {
      set_err(err, errlen,
              "PotentialConfig.common is set and qmcpackc lowers none of its "
              "fields: the method lives in the deck templates");
    } else if (arm.type != CAPN_STRUCT) {
      set_err(err, errlen, "the PotentialConfig qmcpack arm is empty");
    } else {
      QmcpackParams_ptr params;
      params.p = arm;
      rc = decode_params_struct(params, out, err, errlen);
    }
  }
  capn_free(&arena);
  if (rc != 0)
    qmcpackc_config_free(out);
  return rc;
}

int qmcpackc_decode_force_input(const void *buf, size_t len,
                                qmcpackc_step *out, char *err, size_t errlen) {
  memset(out, 0, sizeof(*out));
  struct capn arena;
  ForceInput_ptr ptr;
  ptr.p = message_root(&arena, buf, len);
  if (ptr.p.type != CAPN_STRUCT) {
    set_err(err, errlen, "the ForceInput message does not parse");
    return -1;
  }
  struct ForceInput view;
  memset(&view, 0, sizeof(view));
  read_ForceInput(&view, ptr);
  capn_resolve(&view.pos.p);
  capn_resolve(&view.atmnrs.p);
  capn_resolve(&view.box.p);

  int rc = -1;
  size_t n_pos = 0, n_atoms = 0, n_box = 0;
  int shapes_ok = 1;
  if (view.pos.p.type == CAPN_LIST && view.pos.p.datasz == 8)
    n_pos = (size_t)view.pos.p.len;
  else if (view.pos.p.type != CAPN_NULL)
    shapes_ok = 0;
  if (view.atmnrs.p.type == CAPN_LIST && view.atmnrs.p.datasz == 4)
    n_atoms = (size_t)view.atmnrs.p.len;
  else if (view.atmnrs.p.type != CAPN_NULL)
    shapes_ok = 0;
  if (view.box.p.type == CAPN_LIST && view.box.p.datasz == 8)
    n_box = (size_t)view.box.p.len;
  else if (view.box.p.type != CAPN_NULL)
    shapes_ok = 0;

  if (!shapes_ok) {
    set_err(err, errlen, "ForceInput lists have the wrong element type");
  } else if (n_atoms == 0) {
    set_err(err, errlen, "ForceInput holds no atoms");
  } else if (n_pos != 3 * n_atoms) {
    set_err(err, errlen, "ForceInput.pos holds %zu values for %zu atoms",
            n_pos, n_atoms);
  } else if (n_box != 0 && n_box != 9) {
    set_err(err, errlen, "ForceInput.box holds %zu values, not 9", n_box);
  } else {
    out->pos = malloc(n_pos * sizeof(*out->pos));
    out->numbers = malloc(n_atoms * sizeof(*out->numbers));
    if (!out->pos || !out->numbers) {
      set_err(err, errlen, "out of memory");
    } else {
      out->n_atoms = n_atoms;
      for (size_t i = 0; i < n_pos; ++i)
        out->pos[i] = capn_to_f64(capn_get64(view.pos, (int)i));
      for (size_t i = 0; i < n_atoms; ++i)
        out->numbers[i] = (int)(int32_t)capn_get32(view.atmnrs, (int)i);
      int box_set = 0;
      for (size_t i = 0; i < n_box; ++i) {
        out->box[i] = capn_to_f64(capn_get64(view.box, (int)i));
        if (out->box[i] != 0.0)
          box_set = 1;
      }
      out->has_box = box_set;
      out->has_orbital_key = view.hasOrbitalKey ? 1 : 0;
      out->orbital_key = (long long)view.orbitalKey;
      copy_unit(out->length_unit, view.lengthUnit, "angstrom");
      copy_unit(out->energy_unit, view.energyUnit, "eV");
      rc = 0;
    }
  }
  capn_free(&arena);
  if (rc != 0)
    qmcpackc_step_free(out);
  return rc;
}

int qmcpackc_encode_result(double energy, double uncertainty,
                           unsigned long long samples, void *out,
                           size_t capacity) {
  struct capn arena;
  capn_init_malloc(&arena);
  capn_ptr root = capn_root(&arena);
  if (root.type == CAPN_NULL) {
    capn_free(&arena);
    return -1;
  }
  PotentialResult_ptr result = new_PotentialResult(root.seg);
  if (result.p.type == CAPN_NULL) {
    capn_free(&arena);
    return -1;
  }
  /* Every list stays null. The generated writer stores a field as its value
   * XOR its schema default, so the fields with a non-zero default are set
   * here to the value the reader is to see. */
  struct PotentialResult view;
  memset(&view, 0, sizeof(view));
  view.energy = energy;
  view.energyUncertainty = uncertainty;
  view.energySamples = (uint64_t)samples;
  view.forcesValid = 0;
  view.forceEvalCount = 1;
  view.embedMdPropsSkipped = 1;
  write_PotentialResult(&view, result);
  if (capn_setp(root, 0, result.p) != 0) {
    capn_free(&arena);
    return -1;
  }
  uint8_t scratch[2048];
  const int written = capn_write_mem(&arena, scratch, sizeof(scratch), 0);
  capn_free(&arena);
  if (written < 0)
    return -1;
  if (!out || capacity < (size_t)written)
    return -1;
  memcpy(out, scratch, (size_t)written);
  return written;
}

size_t qmcpackc_result_size(void) {
  uint8_t scratch[2048];
  const int written = qmcpackc_encode_result(0.0, 0.0, 0, scratch,
                                             sizeof(scratch));
  return written < 0 ? 0 : (size_t)written;
}

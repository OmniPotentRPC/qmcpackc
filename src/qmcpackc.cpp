// MIT License
// Copyright (c) 2026 qmcpackc developers
//
// The C ABI of libqmcpackc: argument checks, message decoding and the
// translation of exceptions into error results. No exception leaves a
// function declared here.

#include "qmcpackc.h"

#include "deck.hpp"
#include "estimator.hpp"
#include "qmcpackc_internal.h"
#include "runner.hpp"
#include "session.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <utility>

#ifndef QMCPACKC_VERSION_STRING
#define QMCPACKC_VERSION_STRING "0.0.0"
#endif

struct QmcpackCSession {
  std::unique_ptr<qmcpackc::Session> impl;
  std::string last_error;
};

namespace {

thread_local std::string g_last_error;

void setError(const std::string &what) noexcept {
  try {
    g_last_error = what;
  } catch (...) {
  }
}

QmcpackCResult failure(QmcpackCSession *session,
                       const std::string &what) noexcept {
  setError(what);
  if (session != nullptr) {
    try {
      session->last_error = what;
    } catch (...) {
    }
  }
  QmcpackCResult result{};
  result.ok = 0;
  result.energy_h = 0.0;
  const std::size_t n = std::min(what.size(), sizeof(result.message) - 1);
  std::memcpy(result.message, what.data(), n);
  result.message[n] = '\0';
  return result;
}

QmcpackCResult failure(QmcpackCSession *session, const char *what) noexcept {
  try {
    return failure(session, std::string(what));
  } catch (...) {
    QmcpackCResult result{};
    result.ok = 0;
    result.energy_h = 0.0;
    std::strcpy(result.message, "qmcpackc: out of memory");
    return result;
  }
}

qmcpackc::Config toConfig(const qmcpackc_config &raw) {
  qmcpackc::Config config;
  for (std::size_t i = 0; i < raw.n_command; ++i) {
    config.command.emplace_back(raw.command[i]);
  }
  config.system_template_path = raw.system_template_path;
  config.section_template_path = raw.section_template_path;
  config.method = raw.method;
  config.walkers = raw.walkers;
  config.time_step = raw.time_step;
  config.target_energy_uncertainty = raw.target_energy_uncertainty;
  config.max_blocks = raw.max_blocks;
  config.equilibration_blocks = raw.equilibration_blocks;
  config.energy_unit = raw.energy_unit;
  config.work_dir = raw.work_dir;
  config.orbital_file_template = raw.orbital_file_template;
  config.blocks_per_section = raw.blocks_per_section;
  config.steps_per_block = raw.steps_per_block;
  return config;
}

/// Throws std::runtime_error with the decoder's reason.
qmcpackc::Config decodeConfig(const void *buf, std::size_t len,
                              bool potential_config) {
  qmcpackc_config raw;
  char err[512] = "";
  const int rc =
      potential_config
          ? qmcpackc_decode_potential_config(buf, len, &raw, err, sizeof(err))
          : qmcpackc_decode_params(buf, len, &raw, err, sizeof(err));
  if (rc != 0) {
    throw std::runtime_error(std::string("qmcpackc: ") + err);
  }
  try {
    qmcpackc::Config config = toConfig(raw);
    qmcpackc_config_free(&raw);
    return config;
  } catch (...) {
    qmcpackc_config_free(&raw);
    throw;
  }
}

/// Throws std::runtime_error with the decoder's reason.
qmcpackc::Step decodeStep(const void *buf, std::size_t len) {
  qmcpackc_step raw;
  char err[512] = "";
  if (qmcpackc_decode_force_input(buf, len, &raw, err, sizeof(err)) != 0) {
    throw std::runtime_error(std::string("qmcpackc: ") + err);
  }
  try {
    qmcpackc::Step step;
    step.pos.assign(raw.pos, raw.pos + 3 * raw.n_atoms);
    step.numbers.assign(raw.numbers, raw.numbers + raw.n_atoms);
    std::copy(raw.box, raw.box + 9, step.box.begin());
    step.has_box = raw.has_box != 0;
    if (raw.has_orbital_key != 0) {
      step.orbital_key = static_cast<std::int64_t>(raw.orbital_key);
    }
    step.length_unit = raw.length_unit;
    step.energy_unit = raw.energy_unit;
    qmcpackc_step_free(&raw);
    return step;
  } catch (...) {
    qmcpackc_step_free(&raw);
    throw;
  }
}

void fillEstimate(const qmcpackc::EnergyEstimate &estimate, double reported,
                  std::uint64_t samples, std::size_t discarded,
                  std::size_t sections, QmcpackCEstimate *out) {
  out->mean = estimate.mean;
  out->standard_error = reported;
  out->naive_standard_error = estimate.naive_standard_error;
  out->local_energy_variance = estimate.local_energy_variance;
  out->effective_samples = static_cast<unsigned long long>(samples);
  out->blocks = estimate.blocks;
  out->discarded = discarded;
  out->sections = sections;
  out->plateau_level = estimate.plateau_level;
  out->plateau_blocks = estimate.levels[estimate.plateau_level].blocks;
  out->plateau = estimate.plateau ? 1 : 0;
}

QmcpackCSession *createSession(const void *buf, std::size_t len,
                               bool potential_config) noexcept {
  try {
    auto session = std::make_unique<QmcpackCSession>();
    session->impl = std::make_unique<qmcpackc::Session>(
        decodeConfig(buf, len, potential_config));
    setError("");
    return session.release();
  } catch (const std::exception &e) {
    setError(e.what());
  } catch (...) {
    setError("qmcpackc: unknown failure while creating a session");
  }
  return nullptr;
}

} // namespace

extern "C" {

int qmcpackc_abi_version(void) { return QMCPACKC_ABI_VERSION; }

int qmcpackc_c_abi_version(void) { return RGPOT_QMCPACKC_C_ABI_VERSION; }

const char *qmcpackc_version(void) {
  return "qmcpackc/" QMCPACKC_VERSION_STRING;
}

int qmcpackc_has_embedded(void) {
  return qmcpackc::embeddedAvailable() ? 1 : 0;
}

int qmcpackc_available(void) {
  try {
    if (qmcpackc::embeddedAvailable()) {
      return 1;
    }
    const char *named = std::getenv("RGPOT_QMCPACK");
    const std::string name =
        (named != nullptr && named[0] != '\0') ? named : "qmcpack";
    return qmcpackc::resolveExecutable(name).empty() ? 0 : 1;
  } catch (...) {
    return 0;
  }
}

const char *qmcpackc_last_error(void) { return g_last_error.c_str(); }

void qmcpackc_finalize(void) {
  try {
    qmcpackc::embeddedFinalize();
  } catch (...) {
  }
}

int qmcpackc_configure(const void *config_capnp,
                       size_t config_capnp_size_bytes) {
  try {
    qmcpackc::Session::check(
        decodeConfig(config_capnp, config_capnp_size_bytes, true));
    setError("");
    return 0;
  } catch (const std::exception &e) {
    setError(e.what());
  } catch (...) {
    setError("qmcpackc: unknown failure while checking a configuration");
  }
  return -1;
}

QmcpackCSession *
qmcpackc_session_create_from_config(const void *config_capnp,
                                    size_t config_capnp_size_bytes) {
  return createSession(config_capnp, config_capnp_size_bytes, true);
}

QmcpackCSession *qmcpackc_session_create(const void *params_capnp,
                                         size_t params_capnp_size_bytes) {
  return createSession(params_capnp, params_capnp_size_bytes, false);
}

int qmcpackc_session_configure(QmcpackCSession *session,
                               const void *config_capnp,
                               size_t config_capnp_size_bytes) {
  if (session == nullptr || !session->impl) {
    setError("qmcpackc: the session is NULL");
    return -1;
  }
  try {
    session->impl->configure(
        decodeConfig(config_capnp, config_capnp_size_bytes, true));
    session->last_error.clear();
    setError("");
    return 0;
  } catch (const std::exception &e) {
    (void)failure(session, e.what());
  } catch (...) {
    (void)failure(session, "qmcpackc: unknown failure while configuring");
  }
  return -1;
}

void qmcpackc_session_destroy(QmcpackCSession *session) { delete session; }

size_t qmcpackc_potential_result_size_for_force_input(
    const void *force_input_capnp, size_t force_input_capnp_size_bytes) {
  try {
    (void)decodeStep(force_input_capnp, force_input_capnp_size_bytes);
    setError("");
    return qmcpackc_result_size();
  } catch (const std::exception &e) {
    setError(e.what());
  } catch (...) {
    setError("qmcpackc: unknown failure while reading a ForceInput");
  }
  return 0;
}

QmcpackCResult qmcpackc_session_calculate_result(
    QmcpackCSession *session, const void *force_input_capnp,
    size_t force_input_capnp_size_bytes, void *potential_result_capnp,
    size_t potential_result_capnp_capacity_bytes,
    size_t *potential_result_capnp_size_bytes) {
  if (session == nullptr || !session->impl) {
    return failure(nullptr, "qmcpackc: the session is NULL");
  }
  if (potential_result_capnp_size_bytes == nullptr) {
    return failure(session, "qmcpackc: the result size pointer is NULL");
  }
  *potential_result_capnp_size_bytes = 0;
  try {
    const qmcpackc::Step step =
        decodeStep(force_input_capnp, force_input_capnp_size_bytes);
    const size_t required = qmcpackc_result_size();
    if (potential_result_capnp == nullptr ||
        potential_result_capnp_capacity_bytes < required) {
      *potential_result_capnp_size_bytes = required;
      return failure(session,
                     "qmcpackc: the PotentialResult buffer holds " +
                         std::to_string(potential_result_capnp_capacity_bytes) +
                         " bytes and the result needs " +
                         std::to_string(required));
    }
    const qmcpackc::StepResult step_result = session->impl->calculate(step);
    const int written = qmcpackc_encode_result(
        step_result.energy, step_result.uncertainty,
        static_cast<unsigned long long>(step_result.samples),
        potential_result_capnp, potential_result_capnp_capacity_bytes);
    if (written < 0) {
      return failure(session,
                     "qmcpackc: the PotentialResult could not be written");
    }
    *potential_result_capnp_size_bytes = static_cast<size_t>(written);
    session->last_error.clear();
    setError("");
    QmcpackCResult result{};
    result.ok = 1;
    result.energy_h = step_result.energy_hartree;
    result.message[0] = '\0';
    return result;
  } catch (const std::exception &e) {
    *potential_result_capnp_size_bytes = 0;
    return failure(session, e.what());
  } catch (...) {
    *potential_result_capnp_size_bytes = 0;
    return failure(session, "qmcpackc: unknown failure during the run");
  }
}

QmcpackCResult qmcpackc_calculate_result_from_config(
    const void *config_capnp, size_t config_capnp_size_bytes,
    const void *force_input_capnp, size_t force_input_capnp_size_bytes,
    void *potential_result_capnp, size_t potential_result_capnp_capacity_bytes,
    size_t *potential_result_capnp_size_bytes) {
  if (potential_result_capnp_size_bytes != nullptr) {
    *potential_result_capnp_size_bytes = 0;
  }
  QmcpackCSession *session =
      createSession(config_capnp, config_capnp_size_bytes, true);
  if (session == nullptr) {
    return failure(nullptr, qmcpackc_last_error());
  }
  const QmcpackCResult result = qmcpackc_session_calculate_result(
      session, force_input_capnp, force_input_capnp_size_bytes,
      potential_result_capnp, potential_result_capnp_capacity_bytes,
      potential_result_capnp_size_bytes);
  // The thread's last error outlives the session and keeps the full text.
  delete session;
  return result;
}

const char *qmcpackc_session_last_error(const QmcpackCSession *session) {
  return session != nullptr ? session->last_error.c_str() : "";
}

const char *qmcpackc_session_warning(const QmcpackCSession *session) {
  return (session != nullptr && session->impl)
             ? session->impl->warning().c_str()
             : "";
}

const char *qmcpackc_session_run_directory(const QmcpackCSession *session) {
  return (session != nullptr && session->impl)
             ? session->impl->runDirectory().c_str()
             : "";
}

int qmcpackc_session_last_estimate(const QmcpackCSession *session,
                                   QmcpackCEstimate *out) {
  if (session == nullptr || !session->impl || out == nullptr) {
    return -1;
  }
  const auto &stats = session->impl->statistics();
  if (!stats) {
    return -1;
  }
  fillEstimate(stats->estimate, stats->reported_error, stats->samples,
               stats->discarded, stats->sections, out);
  return 0;
}

int qmcpackc_estimate_scalar(const char *text, size_t length,
                             size_t equilibration_blocks,
                             QmcpackCEstimate *out) {
  if (text == nullptr || out == nullptr) {
    setError("qmcpackc: the text or the output pointer is NULL");
    return -1;
  }
  try {
    const qmcpackc::ScalarSeries series =
        qmcpackc::parseScalarDat(std::string(text, length));
    const qmcpackc::EnergyEstimate estimate =
        qmcpackc::estimateEnergy(series, equilibration_blocks);
    const double reported = qmcpackc::reportedError(estimate);
    fillEstimate(estimate, reported,
                 qmcpackc::effectiveSamples(
                     estimate.blocks, estimate.naive_standard_error, reported),
                 estimate.equilibration, 1, out);
    setError("");
    return 0;
  } catch (const std::exception &e) {
    setError(e.what());
  } catch (...) {
    setError("qmcpackc: unknown failure while estimating");
  }
  return -1;
}

} // extern "C"

// MIT License
// Copyright (c) 2026 qmcpackc developers
#pragma once

/**
 * @file runner.hpp
 * @brief The one seam between the session and QMCPACK.
 *
 * A runner holds the system of one geometry and runs sampling sections on
 * it. Two arms implement it: the process arm starts the `qmcpack`
 * executable once per section, and the embedded arm calls a QMCPACK that is
 * linked into the process and keeps the wavefunction and the walkers in
 * memory between sections.
 */

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace qmcpackc {

/// A QMCPACK run that failed. what() names the reason and ends with the
/// tail of what QMCPACK wrote.
class RunError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

class Runner {
public:
  virtual ~Runner() = default;

  /// Take the system part of an input (project, particle sets,
  /// wavefunction, Hamiltonian; no `<qmc>` element) at
  /// @p system_deck_path. Files of the runs go under @p work_dir, an
  /// existing directory. Closes a system that is open.
  virtual void open(const std::string &system_deck_path,
                    const std::string &work_dir) = 0;

  /// Run one `<qmc>` section, given as XML text, on the open system and
  /// return the path of the scalar.dat it wrote. Throws RunError.
  virtual std::string run_section(const std::string &qmc_section_xml) = 0;

  /// Drop the open system. Safe to call with none open.
  virtual void close() = 0;

  /// True when the walkers of the last section came from the section
  /// before it instead of being created for it.
  virtual bool lastSectionContinued() const = 0;
};

/// The arm that starts @p command, an argument vector with `@RGPOT_INPUT@`
/// and `@RGPOT_WORKDIR@` placeholders, once per section.
std::unique_ptr<Runner> makeProcessRunner(std::vector<std::string> command);

/// The arm that runs QMCPACK inside this process. Throws std::runtime_error
/// in a build without it.
std::unique_ptr<Runner> makeEmbeddedRunner();

/// True when this build holds the embedded arm.
bool embeddedAvailable();

/// Stop the embedded QMCPACK runtime. A no-op in a build without it.
void embeddedFinalize();

/// Absolute path of the executable @p name: taken as it stands when it
/// holds a `/`, otherwise looked up on `PATH`. Empty when there is none.
std::string resolveExecutable(const std::string &name);

} // namespace qmcpackc

// MIT License
// Copyright (c) 2026 qmcpackc developers
#pragma once

/**
 * @file session.hpp
 * @brief One configuration, one run directory, and the blocks pooled for
 * the geometry the session holds.
 */

#include "estimator.hpp"
#include "runner.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace qmcpackc {

/// QmcpackParams as values.
struct Config {
  std::vector<std::string> command; ///< Empty selects the embedded arm.
  std::string system_template_path;
  std::string section_template_path;
  std::string method = "dmc";
  std::uint32_t walkers = 0;
  double time_step = 0.0;
  double target_energy_uncertainty = 0.0; ///< In energy_unit; 0: no target.
  std::uint32_t max_blocks = 0;           ///< 0: no limit.
  std::uint32_t equilibration_blocks = 0; ///< 0: chosen from the series.
  std::string energy_unit = "hartree";    ///< Unit of the scalar.dat.
  std::string work_dir;
  std::string orbital_file_template;
  std::uint32_t blocks_per_section = 0;
  std::uint32_t steps_per_block = 0;
};

/// ForceInput as values, in the units the caller named.
struct Step {
  std::vector<double> pos; ///< 3 per atom, in length_unit.
  std::vector<int> numbers;
  std::array<double, 9> box{};
  bool has_box = false;
  std::optional<std::int64_t> orbital_key;
  std::string length_unit = "angstrom";
  std::string energy_unit = "eV";
};

/// What one call returns. The statistics cover every block pooled for the
/// geometry, not only the blocks of this call.
struct StepResult {
  double energy_hartree = 0.0;
  double energy = 0.0;      ///< In Step::energy_unit.
  double uncertainty = 0.0; ///< One standard error, in Step::energy_unit.
  std::uint64_t samples = 0;
};

/// The pooled statistics of the geometry the session holds, in
/// Config::energy_unit.
struct PoolStatistics {
  EnergyEstimate estimate;
  double reported_error = 0.0;
  std::uint64_t samples = 0;
  std::size_t sections = 0;  ///< Sections run for the geometry.
  std::size_t discarded = 0; ///< Equilibration blocks left out of the pool.
};

/// Throws std::invalid_argument naming the first field that does not fit.
void validateConfig(const Config &config);

class Session {
public:
  /// Validates @p config, reads both templates, creates the run directory
  /// and the runner. Throws on the first failure.
  explicit Session(Config config);
  ~Session();
  Session(const Session &) = delete;
  Session &operator=(const Session &) = delete;

  /// Everything the constructor checks, with no session left behind.
  static void check(Config config) { (void)load(std::move(config)); }

  /// Replace the configuration. The geometry held and its pool are dropped.
  /// A failure leaves the session as it was.
  void configure(Config config);

  /// Energy of one geometry. A geometry equal to the one held adds
  /// sections to its pool; another geometry starts a new pool.
  StepResult calculate(const Step &step);

  const std::string &runDirectory() const { return run_dir_; }
  /// Empty, or why the results of this configuration do not repeat.
  const std::string &warning() const { return loaded_.warning; }
  const std::optional<PoolStatistics> &statistics() const { return stats_; }

private:
  struct Loaded {
    Config config;
    std::string system_template;
    std::string section_template;
    double unit_in_hartree = 1.0;
    std::string warning;
    std::unique_ptr<Runner> runner;
  };
  static Loaded load(Config config);

  bool holds(const Step &step) const;
  void dropGeometry();
  void openGeometry(const Step &step);
  void runSection();
  bool capped() const;
  bool targetMet() const;

  Loaded loaded_;
  std::string run_dir_;
  bool have_geometry_ = false;
  Step geometry_;
  std::size_t geometry_count_ = 0;
  ScalarSeries pool_;
  std::size_t sections_ = 0;
  std::size_t discarded_ = 0;
  std::optional<PoolStatistics> stats_;
};

} // namespace qmcpackc

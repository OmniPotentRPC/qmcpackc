// MIT License
// Copyright (c) 2026 qmcpackc developers
#pragma once

/**
 * @file estimator.hpp
 * @brief scalar.dat parsing, the equilibration rule, the blocking estimate
 * and the pooling of sections. Pure functions with no process handling.
 *
 * The standard error follows Flyvbjerg and Petersen, J. Chem. Phys. 91, 461
 * (1989): the series is reblocked by pairs and the error estimate of the
 * mean is read where it stops growing. The equilibration length, when the
 * caller leaves it open, is the truncation point of the marginal standard
 * error rule of White, Simulation 69, 323 (1997).
 */

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace qmcpackc {

/// The columns of a scalar.dat the estimate reads, one entry per block, in
/// the unit QMCPACK wrote.
struct ScalarSeries {
  std::vector<double> energy;    ///< LocalEnergy.
  std::vector<double> energy_sq; ///< LocalEnergy_sq.
  std::vector<double> weight;    ///< BlockWeight.
};

/// One level of the blocking transformation.
struct BlockingLevel {
  std::size_t blocks = 0;      ///< Blocks at this level.
  double standard_error = 0.0; ///< Standard error of the mean.
  double error_of_error = 0.0; ///< Uncertainty of standard_error.
};

/// The weighted mean of a series and its standard error.
struct EnergyEstimate {
  double mean = 0.0;           ///< Weighted mean of LocalEnergy.
  double standard_error = 0.0; ///< Plateau value of the blocking estimate.
  /// Standard error with every block taken as independent (level 0).
  double naive_standard_error = 0.0;
  /// Weighted mean of LocalEnergy_sq minus mean squared, formed from the
  /// variance within the blocks and the scatter of their means. Never negative.
  double local_energy_variance = 0.0;
  /// Blocks kept times (naive_standard_error / standard_error)^2, at least 1.
  std::uint64_t effective_samples = 0;
  std::size_t equilibration = 0; ///< Leading blocks discarded.
  std::size_t blocks = 0;        ///< Blocks kept.
  std::size_t plateau_level = 0; ///< Index into levels of the value reported.
  /// False when the level reported has fewer than kMinPlateauBlocks blocks:
  /// the estimate was still growing and standard_error is a lower bound.
  bool plateau = false;
  std::vector<BlockingLevel> levels; ///< Level 0 first.
};

/// Fewest blocks a series must keep after equilibration.
inline constexpr std::size_t kMinBlocks = 16;
/// Fewest blocks the plateau level must hold for EnergyEstimate::plateau.
inline constexpr std::size_t kMinPlateauBlocks = 16;

/// Parse the text of a scalar.dat. The first line that starts with `#` names
/// the columns; LocalEnergy, LocalEnergy_sq and BlockWeight are read by name
/// and the other columns are skipped. Throws std::runtime_error naming the
/// first thing that does not fit: no header, a missing column, a row with
/// another number of fields, a field that is not a finite number, a weight
/// that is not positive, or no rows.
ScalarSeries parseScalarDat(const std::string &text);

/// Leading blocks to discard, by the marginal standard error rule: the
/// truncation point d, at most half the series, that minimises the squared
/// standard error of the mean of the remaining blocks.
std::size_t equilibrationLength(const std::vector<double> &energy);

/// Weighted mean and blocking standard error of the blocks after the first
/// @p discard. Throws std::runtime_error when fewer than kMinBlocks remain
/// or the kept energies do not vary.
EnergyEstimate blockingEstimate(const ScalarSeries &series,
                                std::size_t discard);

/// blockingEstimate after discarding @p equilibration_blocks, or after
/// equilibrationLength when that count is zero.
EnergyEstimate estimateEnergy(const ScalarSeries &series,
                              std::size_t equilibration_blocks);

/// Append the blocks of @p section after its first @p discard to @p pool.
/// The pool of one geometry is the concatenation, in the order the sections
/// ran, of what each section keeps. Throws std::runtime_error when
/// @p discard leaves no block.
void appendSection(ScalarSeries &pool, const ScalarSeries &section,
                   std::size_t discard);

/// The standard error to report for @p estimate: the plateau value when
/// there is a plateau, otherwise the largest value any blocking level gave,
/// so a series that is still growing is not reported with its lower bound.
double reportedError(const EnergyEstimate &estimate);

/// Blocks times (naive / error)^2, rounded, at least 1 and at most blocks.
std::uint64_t effectiveSamples(std::size_t blocks, double naive_error,
                               double error);

} // namespace qmcpackc

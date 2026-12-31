// MIT License
// Copyright (c) 2026 qmcpackc developers

#include "estimator.hpp"

#include "rgsafemath.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <locale>
#include <locale.h>
#if defined(__APPLE__) || defined(__FreeBSD__)
#include <xlocale.h>
#endif
#include <sstream>
#include <stdexcept>

namespace qmcpackc {

namespace {

[[noreturn]] void malformed(const std::string &what) {
  throw std::runtime_error("qmcpackc: malformed scalar.dat: " + what);
}

locale_t cLocale() {
  static const locale_t loc = ::newlocale(LC_NUMERIC_MASK, "C", nullptr);
  if (loc == nullptr) {
    throw std::runtime_error("qmcpackc: could not create the C locale");
  }
  return loc;
}

std::vector<std::string> splitWords(const std::string &line) {
  std::vector<std::string> words;
  std::istringstream in(line);
  in.imbue(std::locale::classic());
  std::string word;
  while (in >> word) {
    words.push_back(word);
  }
  return words;
}

double parseReal(const std::string &token, std::size_t row, const char *name) {
  errno = 0;
  char *end = nullptr;
  const double value = ::strtod_l(token.c_str(), &end, cLocale());
  if (end == token.c_str() || *end != '\0' || !std::isfinite(value)) {
    malformed(std::string(name) + " '" + token + "' in data row " +
              std::to_string(row) + " is not a finite number");
  }
  return value;
}

} // namespace

ScalarSeries parseScalarDat(const std::string &text) {
  std::istringstream lines(text);
  std::string line;
  std::size_t energy_col = 0;
  std::size_t energy_sq_col = 0;
  std::size_t weight_col = 0;
  std::size_t columns = 0;
  bool header = false;
  ScalarSeries series;
  std::size_t row = 0;
  while (std::getline(lines, line)) {
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos) {
      continue;
    }
    if (line[first] == '#') {
      if (header) {
        continue;
      }
      const auto names = splitWords(line.substr(first + 1));
      const auto column = [&](const char *name) {
        const auto it = std::find(names.begin(), names.end(), name);
        if (it == names.end()) {
          malformed(std::string("the header names no ") + name + " column");
        }
        return static_cast<std::size_t>(it - names.begin());
      };
      energy_col = column("LocalEnergy");
      energy_sq_col = column("LocalEnergy_sq");
      weight_col = column("BlockWeight");
      columns = names.size();
      header = true;
      continue;
    }
    if (!header) {
      malformed("data before the header line");
    }
    ++row;
    const auto fields = splitWords(line);
    if (fields.size() != columns) {
      malformed("data row " + std::to_string(row) + " has " +
                std::to_string(fields.size()) + " fields, the header names " +
                std::to_string(columns));
    }
    series.energy.push_back(parseReal(fields[energy_col], row, "LocalEnergy"));
    series.energy_sq.push_back(
        parseReal(fields[energy_sq_col], row, "LocalEnergy_sq"));
    const double weight = parseReal(fields[weight_col], row, "BlockWeight");
    if (!(weight > 0.0)) {
      malformed("BlockWeight in data row " + std::to_string(row) +
                " is not positive");
    }
    series.weight.push_back(weight);
  }
  if (!header) {
    malformed("no header line");
  }
  if (series.energy.empty()) {
    malformed("no data rows");
  }
  return series;
}

std::size_t equilibrationLength(const std::vector<double> &energy) {
  const std::size_t n = energy.size();
  if (n < 2) {
    return 0;
  }
  // White (1997) MSER-1 truncation point via cancellation-free reverse Welford
  // scan in rgsafemath (avoids sum_sq - sum^2 / k cancellation on offset data).
  rgsafemath_equilibration_t eq{};
  const int32_t st =
      rgsafemath_mser_equilibration(energy.data(), n, n / 2, &eq);
  if (st != RGSAFEMATH_OK) {
    throw std::runtime_error(
        "qmcpackc: certified MSER equilibration estimator failed");
  }
  return eq.burn_in;
}

EnergyEstimate blockingEstimate(const ScalarSeries &series,
                                std::size_t discard) {
  const std::size_t total = series.energy.size();
  if (series.energy_sq.size() != total || series.weight.size() != total) {
    throw std::runtime_error("qmcpackc: the series columns differ in length");
  }
  if (discard > total || total - discard < kMinBlocks) {
    throw std::runtime_error(
        "qmcpackc: " + std::to_string(total) + " blocks with " +
        std::to_string(discard) + " discarded leave fewer than " +
        std::to_string(kMinBlocks) + " for the estimate");
  }
  const std::size_t n = total - discard;
  const double *x = series.energy.data() + discard;
  const double *w = series.weight.data() + discard;

  EnergyEstimate estimate;
  estimate.equilibration = discard;
  estimate.blocks = n;

  // Certified weighted Flyvbjerg-Petersen blocking with exact power-of-two
  // weight normalization, double-double shifted weighted means, and
  // superaccumulator scatter reductions. At most 64 halving levels exist for
  // any 64-bit block count.
  std::array<rgsafemath_blocking_level_t, 64> raw_levels{};
  std::size_t level_count = 0;
  const int32_t st = rgsafemath_flyvbjerg_petersen_weighted_blocking(
      x, w, n, raw_levels.data(), raw_levels.size(), &level_count);
  if (st != RGSAFEMATH_OK || level_count == 0) {
    throw std::runtime_error(
        "qmcpackc: certified Flyvbjerg-Petersen blocking estimator failed");
  }

  estimate.mean = raw_levels[0].mean;
  estimate.levels.reserve(level_count);
  for (std::size_t k = 0; k < level_count; ++k) {
    BlockingLevel level;
    level.blocks = raw_levels[k].n_blocks;
    level.standard_error = raw_levels[k].se;
    level.error_of_error = raw_levels[k].se_uncertainty;
    estimate.levels.push_back(level);
  }

  // The variance of the local energy is the part within the blocks plus the
  // part between them. Both are sums of squares, reduced with exact
  // reproducible summation and dot product so nothing cancels and order is
  // invariant.
  std::vector<double> var_terms(n);
  for (std::size_t i = 0; i < n; ++i) {
    const double within =
        std::max(0.0, std::fma(-x[i], x[i], series.energy_sq[discard + i]));
    const double delta = x[i] - estimate.mean;
    var_terms[i] = within + delta * delta;
  }
  const double weight = rgsafemath_repro_sum(w, n);
  const double var_num = rgsafemath_repro_dot(w, var_terms.data(), n);
  estimate.local_energy_variance = std::max(0.0, var_num / weight);

  estimate.naive_standard_error = estimate.levels.front().standard_error;
  if (!(estimate.naive_standard_error > 0.0)) {
    throw std::runtime_error(
        "qmcpackc: the kept blocks all hold the same energy, so the series "
        "has no standard error");
  }

  // The plateau is the first level that no later level exceeds by more than
  // that later level's own uncertainty.
  const std::size_t count = estimate.levels.size();
  std::size_t chosen = count - 1;
  for (std::size_t k = 0; k < count; ++k) {
    bool settled = true;
    for (std::size_t j = k + 1; j < count; ++j) {
      if (estimate.levels[j].standard_error -
              estimate.levels[j].error_of_error >
          estimate.levels[k].standard_error) {
        settled = false;
        break;
      }
    }
    if (settled) {
      chosen = k;
      break;
    }
  }
  estimate.plateau_level = chosen;
  estimate.standard_error = estimate.levels[chosen].standard_error;
  estimate.plateau = estimate.levels[chosen].blocks >= kMinPlateauBlocks;
  estimate.effective_samples =
      effectiveSamples(estimate.blocks, estimate.naive_standard_error,
                       estimate.standard_error);
  return estimate;
}

EnergyEstimate estimateEnergy(const ScalarSeries &series,
                              std::size_t equilibration_blocks) {
  const std::size_t discard = equilibration_blocks != 0
                                  ? equilibration_blocks
                                  : equilibrationLength(series.energy);
  return blockingEstimate(series, discard);
}

void appendSection(ScalarSeries &pool, const ScalarSeries &section,
                   std::size_t discard) {
  const std::size_t total = section.energy.size();
  if (section.energy_sq.size() != total || section.weight.size() != total) {
    throw std::runtime_error("qmcpackc: the series columns differ in length");
  }
  if (discard >= total) {
    throw std::runtime_error(
        "qmcpackc: a section of " + std::to_string(total) + " blocks with " +
        std::to_string(discard) + " discarded keeps none");
  }
  using diff = std::vector<double>::difference_type;
  const auto from = static_cast<diff>(discard);
  pool.energy.insert(pool.energy.end(), section.energy.begin() + from,
                     section.energy.end());
  pool.energy_sq.insert(pool.energy_sq.end(), section.energy_sq.begin() + from,
                        section.energy_sq.end());
  pool.weight.insert(pool.weight.end(), section.weight.begin() + from,
                     section.weight.end());
}

double reportedError(const EnergyEstimate &estimate) {
  if (estimate.plateau) {
    return estimate.standard_error;
  }
  double largest = estimate.standard_error;
  for (const BlockingLevel &level : estimate.levels) {
    largest = std::max(largest, level.standard_error);
  }
  return largest;
}

std::uint64_t effectiveSamples(std::size_t blocks, double naive_error,
                               double error) {
  const double ratio = naive_error / error;
  const double effective = static_cast<double>(blocks) * ratio * ratio;
  if (!(effective >= 1.0)) {
    return 1U;
  }
  return static_cast<std::uint64_t>(
      std::min(std::floor(effective + 0.5), static_cast<double>(blocks)));
}

} // namespace qmcpackc

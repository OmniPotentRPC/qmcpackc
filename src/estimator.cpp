// MIT License
// Copyright (c) 2026 qmcpackc developers

#include "estimator.hpp"

#include <algorithm>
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

/// Standard error of the weighted mean of one level, with its own
/// uncertainty.
BlockingLevel levelOf(const std::vector<double> &x,
                      const std::vector<double> &w) {
  const std::size_t n = x.size();
  double total = 0.0;
  double sum = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    total += w[i];
    sum += w[i] * x[i];
  }
  const double mean = sum / total;
  double scatter = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    const double d = w[i] * (x[i] - mean);
    scatter += d * d;
  }
  const double nd = static_cast<double>(n);
  BlockingLevel level;
  level.blocks = n;
  level.standard_error =
      std::sqrt(scatter / (total * total) * nd / (nd - 1.0));
  level.error_of_error = level.standard_error / std::sqrt(2.0 * (nd - 1.0));
  return level;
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
  // Suffix sums give the scatter of energy[d..n) for every d in one pass.
  std::vector<double> sum(n + 1, 0.0);
  std::vector<double> sum_sq(n + 1, 0.0);
  // Deviations from the last value keep the squares small.
  const double origin = energy[n - 1];
  for (std::size_t i = n; i-- > 0;) {
    const double v = energy[i] - origin;
    sum[i] = sum[i + 1] + v;
    sum_sq[i] = sum_sq[i + 1] + v * v;
  }
  std::size_t best = 0;
  double best_value = 0.0;
  const std::size_t max_d =
      (n >= kMinBlocks) ? std::min(n / 2, n - kMinBlocks) : (n / 2);
  for (std::size_t d = 0; d <= max_d; ++d) {
    const double kept = static_cast<double>(n - d);
    double scatter = sum_sq[d] - sum[d] * sum[d] / kept;
    if (scatter < 0.0)
      scatter = 0.0;
    const double value = scatter / (kept * kept);
    if (d == 0 || value < best_value) {
      best = d;
      best_value = value;
    }
  }
  return best;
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
  using diff = std::vector<double>::difference_type;
  std::vector<double> x(series.energy.begin() + static_cast<diff>(discard),
                        series.energy.end());
  std::vector<double> w(series.weight.begin() + static_cast<diff>(discard),
                        series.weight.end());

  EnergyEstimate estimate;
  estimate.equilibration = discard;
  estimate.blocks = x.size();
  double weight = 0.0;
  double sum = 0.0;
  for (std::size_t i = 0; i < x.size(); ++i) {
    weight += w[i];
    sum += w[i] * x[i];
  }
  estimate.mean = sum / weight;
  // Chan-Golub-LeVeque parallel within-block + between-block variance decomposition:
  // Var(E_L) = (1/W) sum w_i * Var_i(E_L) + (1/W) sum w_i * (e_i - mean)^2 >= 0,
  // avoiding catastrophic cancellation in sum_sq / weight - mean^2.
  double var_num = 0.0;
  for (std::size_t i = 0; i < x.size(); ++i) {
    const double within = std::max(0.0, std::fma(-x[i], x[i], series.energy_sq[discard + i]));
    const double delta = x[i] - estimate.mean;
    var_num += w[i] * (within + delta * delta);
  }
  estimate.local_energy_variance = std::max(0.0, var_num / weight);

  while (x.size() >= 2) {
    estimate.levels.push_back(levelOf(x, w));
    // Merge neighbours; an odd block at the end is dropped.
    const std::size_t half = x.size() / 2;
    for (std::size_t i = 0; i < half; ++i) {
      const double pair = w[2 * i] + w[2 * i + 1];
      x[i] = (w[2 * i] * x[2 * i] + w[2 * i + 1] * x[2 * i + 1]) / pair;
      w[i] = pair;
    }
    x.resize(half);
    w.resize(half);
  }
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

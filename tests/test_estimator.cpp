// MIT License
// Copyright (c) 2026 qmcpackc developers
//
// The scalar.dat parser, the equilibration rule, the blocking estimate and
// the pooling of sections, with no process. The statistics are checked
// against a synthetic AR(1) series whose variance and autocorrelation time
// are known in closed form, and against a series QMCPACK wrote
// (tests/data/README.md names its source and the reference numbers, which
// were computed independently from the same rows).
//
// Usage: test_estimator FIXTURE

#include "estimator.hpp"
#include "test_util.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace qmc = qmcpackc;

namespace {

std::string slurp(const std::string &path) {
  std::ifstream file(path, std::ios::binary);
  CHECK(file.good());
  std::ostringstream all;
  all << file.rdbuf();
  return all.str();
}

/// Standard normal deviates by Box-Muller over std::mt19937_64, whose output
/// the standard fixes, so the series is the same on every platform.
class Normal {
public:
  explicit Normal(std::uint64_t seed) : m_rng(seed) {}
  double operator()() {
    constexpr double two_pi = 6.283185307179586476925286766559;
    const double u = uniform();
    const double v = uniform();
    return std::sqrt(-2.0 * std::log(u)) * std::cos(two_pi * v);
  }

private:
  double uniform() {
    // In (0, 1): 53 random bits, offset by half a step.
    return (static_cast<double>(m_rng() >> 11) + 0.5) * 0x1.0p-53;
  }
  std::mt19937_64 m_rng;
};

qmc::ScalarSeries uniformWeights(std::vector<double> energy) {
  qmc::ScalarSeries series;
  series.weight.assign(energy.size(), 1.0);
  series.energy_sq.reserve(energy.size());
  for (const double e : energy) {
    series.energy_sq.push_back(e * e);
  }
  series.energy = std::move(energy);
  return series;
}

/// x[i] = offset + y[i], y[i] = phi * y[i - 1] + e[i] with unit normal e and
/// y[0] drawn from the stationary distribution.
std::vector<double> ar1(std::size_t n, double phi, double offset,
                        std::uint64_t seed) {
  Normal normal(seed);
  std::vector<double> x;
  x.reserve(n);
  double y = normal() / std::sqrt(1.0 - phi * phi);
  for (std::size_t i = 0; i < n; ++i) {
    y = phi * y + normal();
    x.push_back(offset + y);
  }
  return x;
}

// The blocking estimate recovers the error of an AR(1) mean.
void testAr1() {
  // Stationary variance 1 / (1 - phi^2); the variance of the mean of n
  // values is that times (1 + phi) / (1 - phi) / n for n far above the
  // correlation time, so the effective sample count is
  // n (1 - phi) / (1 + phi).
  constexpr std::size_t n = 65536;
  constexpr double phi = 0.9;
  constexpr double offset = 3.0;
  const double variance = 1.0 / (1.0 - phi * phi);
  const double inflation = (1.0 + phi) / (1.0 - phi);
  const double true_error =
      std::sqrt(variance * inflation / static_cast<double>(n));
  const double true_samples = static_cast<double>(n) / inflation;

  for (const std::uint64_t seed : {1U, 2U, 3U}) {
    const auto estimate =
        qmc::blockingEstimate(uniformWeights(ar1(n, phi, offset, seed)), 0);

    CHECK(estimate.blocks == n);
    CHECK(estimate.equilibration == 0);
    CHECK(estimate.plateau);
    CHECK_ABS(estimate.mean, offset, 5.0 * true_error);
    // The naive error ignores the correlation and is low by sqrt(inflation).
    CHECK_REL(estimate.naive_standard_error,
              std::sqrt(variance / static_cast<double>(n)), 0.05);
    CHECK_REL(estimate.standard_error, true_error, 0.25);
    CHECK_REL(static_cast<double>(estimate.effective_samples), true_samples,
              0.5);
    CHECK(estimate.plateau_level > 3);
    CHECK_REL(estimate.local_energy_variance, variance, 0.1);
    // Level k holds n / 2^k blocks, down to two.
    CHECK(estimate.levels.size() == 16);
    CHECK(estimate.levels.front().blocks == n);
    CHECK(estimate.levels.back().blocks == 2);
    // With a plateau the reported error is the plateau value.
    CHECK(qmc::reportedError(estimate) == estimate.standard_error);
  }
}

// Uncorrelated blocks keep the naive standard error.
void testUncorrelated() {
  constexpr std::size_t n = 4096;
  Normal normal(11);
  std::vector<double> x;
  for (std::size_t i = 0; i < n; ++i) {
    x.push_back(-7.5 + 0.2 * normal());
  }
  const auto estimate = qmc::blockingEstimate(uniformWeights(x), 0);
  const double expected = 0.2 / std::sqrt(static_cast<double>(n));
  CHECK(estimate.plateau);
  CHECK_REL(estimate.naive_standard_error, expected, 0.05);
  CHECK_REL(estimate.standard_error, expected, 0.2);
  CHECK(estimate.effective_samples > n / 2);
  CHECK(estimate.effective_samples <= n);
}

// Block weights enter the mean and the standard error.
void testWeights() {
  // Sixteen copies of the pair (1, weight 1), (3, weight 3). The weighted
  // mean is 2.5 and the weighted scatter is 72 over a total weight of 64:
  // sqrt(72 / 64^2 * 32 / 31). Every merged pair is 2.5, so level 1 has no
  // scatter and level 0 is the plateau.
  qmc::ScalarSeries series;
  for (int i = 0; i < 16; ++i) {
    series.energy.insert(series.energy.end(), {1.0, 3.0});
    series.energy_sq.insert(series.energy_sq.end(), {1.0, 9.0});
    series.weight.insert(series.weight.end(), {1.0, 3.0});
  }
  const auto estimate = qmc::blockingEstimate(series, 0);
  CHECK_ABS(estimate.mean, 2.5, 1e-14);
  CHECK_REL(estimate.standard_error, std::sqrt(72.0 / 4096.0 * 32.0 / 31.0),
            1e-12);
  CHECK(estimate.plateau_level == 0);
  CHECK(estimate.effective_samples == 32);
  CHECK_ABS(estimate.levels[1].standard_error, 0.0, 1e-14);
  // <E^2> - <E>^2 = (1 + 27) / 4 - 6.25.
  CHECK_ABS(estimate.local_energy_variance, 0.75, 1e-13);

  // A common factor on the weights changes nothing.
  qmc::ScalarSeries scaled = series;
  for (double &w : scaled.weight) {
    w *= 5120.0;
  }
  const auto same = qmc::blockingEstimate(scaled, 0);
  CHECK_REL(same.mean, estimate.mean, 1e-13);
  CHECK_REL(same.standard_error, estimate.standard_error, 1e-12);
}

// The variance of the local energy keeps its digits far from zero energy.
void testVariance() {
  // Block means 2^20 + a / 8 with a = 0, 1, 3 in turn and the variance 1 / 4
  // within every block. All squares are exact in a double. The means scatter
  // by 7 / 288. The difference of <E^2> and <E>^2, both near 2^40, has an
  // error of 1e-4.
  qmc::ScalarSeries series;
  for (int i = 0; i < 16; ++i) {
    for (const double a : {0.0, 1.0, 3.0}) {
      const double e = 1048576.0 + a / 8.0;
      series.energy.push_back(e);
      series.energy_sq.push_back(e * e + 0.25);
      series.weight.push_back(1.0);
    }
  }
  CHECK_REL(qmc::blockingEstimate(series, 0).local_energy_variance,
            0.25 + 7.0 / 288.0, 1e-12);

  // Rounding in the file may leave <E^2> of a block below the square of its
  // mean. Such a block has no variance of its own.
  qmc::ScalarSeries rounded = series;
  for (std::size_t i = 0; i < rounded.energy.size(); ++i) {
    const double e = rounded.energy[i];
    rounded.energy_sq[i] = std::nextafter(e * e, 0.0);
  }
  CHECK_REL(qmc::blockingEstimate(rounded, 0).local_energy_variance,
            7.0 / 288.0, 1e-12);
}

// A series that is still drifting reports no plateau.
void testDrift() {
  // A ramp: every level of blocking raises the estimate by sqrt(2), so the
  // level chosen is one with too few blocks to be trusted.
  std::vector<double> ramp;
  for (int i = 0; i < 64; ++i) {
    ramp.push_back(static_cast<double>(i));
  }
  const auto estimate = qmc::blockingEstimate(uniformWeights(ramp), 0);
  CHECK(!estimate.plateau);
  CHECK(estimate.levels[estimate.plateau_level].blocks <
        qmc::kMinPlateauBlocks);
  CHECK(estimate.standard_error > 2.0 * estimate.naive_standard_error);
  // Without a plateau the reported error is the largest any level gave.
  double largest = 0.0;
  for (const auto &level : estimate.levels) {
    largest = level.standard_error > largest ? level.standard_error : largest;
  }
  CHECK(qmc::reportedError(estimate) == largest);
  CHECK(qmc::reportedError(estimate) >= estimate.standard_error);
}

// Too few blocks and a constant series are refused.
void testRefusals() {
  std::vector<double> few(qmc::kMinBlocks - 1, 0.0);
  few[0] = 1.0;
  CHECK_THROWS(std::runtime_error,
               qmc::blockingEstimate(uniformWeights(few), 0),
               "leave fewer than");
  std::vector<double> enough(qmc::kMinBlocks + 4, 0.0);
  enough[0] = 1.0;
  CHECK_THROWS(std::runtime_error,
               qmc::blockingEstimate(uniformWeights(enough), 5),
               "5 discarded");
  CHECK_THROWS(std::runtime_error,
               qmc::blockingEstimate(uniformWeights(enough), 100),
               "leave fewer than");
  const std::vector<double> flat(32, -1.25);
  CHECK_THROWS(std::runtime_error,
               qmc::blockingEstimate(uniformWeights(flat), 0),
               "no standard error");
}

// The equilibration rule cuts a decaying transient.
void testEquilibration() {
  std::vector<double> transient;
  std::vector<double> stationary;
  for (int i = 0; i < 200; ++i) {
    const double noise = 0.1 * std::sin(1.7 * i);
    transient.push_back(5.0 * std::exp(-i / 5.0) + noise);
    stationary.push_back(noise);
  }
  // The transient is below the noise after about twenty blocks.
  const std::size_t cut = qmc::equilibrationLength(transient);
  CHECK(cut >= 15);
  CHECK(cut <= 30);
  CHECK(qmc::equilibrationLength(stationary) <= 5);
  const std::vector<double> none;
  const std::vector<double> one(1, 1.0);
  CHECK(qmc::equilibrationLength(none) == 0);
  CHECK(qmc::equilibrationLength(one) == 0);

  // The rule may take more blocks than a short section can spare. Its
  // transient still stays out of the pool of the geometry, and the estimate
  // asks for more blocks.
  const std::vector<double> brief(transient.begin(), transient.begin() + 20);
  const std::size_t lead = qmc::equilibrationLength(brief);
  CHECK(lead > brief.size() - qmc::kMinBlocks);
  CHECK(lead <= brief.size() / 2);
  CHECK_THROWS(std::runtime_error,
               qmc::estimateEnergy(uniformWeights(brief), 0),
               "leave fewer than");

  // An explicit count wins over the rule; zero asks for the rule.
  const auto series = uniformWeights(transient);
  CHECK(qmc::estimateEnergy(series, 0).equilibration == cut);
  CHECK(qmc::estimateEnergy(series, 50).equilibration == 50);
  CHECK(qmc::estimateEnergy(series, 50).blocks == 150);
}

// A QMCPACK DMC series gives the reference mean and error.
void testFixture(const std::string &fixture) {
  const auto series = qmc::parseScalarDat(slurp(fixture));
  CHECK(series.energy.size() == 32);
  CHECK(series.energy_sq.size() == 32);
  CHECK(series.weight.size() == 32);
  // First row of the file.
  CHECK_REL(series.energy.front(), -1.1052587586e+00, 1e-12);
  CHECK_REL(series.energy_sq.front(), 1.2445414937e+00, 1e-12);
  CHECK_REL(series.weight.front(), 8.0048e+04, 1e-12);

  CHECK(qmc::equilibrationLength(series.energy) == 1);
  const auto automatic = qmc::estimateEnergy(series, 0);
  CHECK(automatic.equilibration == 1);
  CHECK(automatic.blocks == 31);
  CHECK(automatic.plateau);
  CHECK(automatic.plateau_level == 0);
  CHECK(automatic.levels.size() == 4);
  CHECK_REL(automatic.mean, -1.1103968078553303, 1e-12);
  CHECK_REL(automatic.standard_error, 2.3140567996479366e-4, 1e-9);
  CHECK(automatic.effective_samples == 31);
  CHECK_REL(automatic.local_energy_variance, 0.022944857655328388, 1e-6);

  // Every block kept: the estimate grows to the level with eight blocks,
  // too few to call a plateau.
  const auto all = qmc::blockingEstimate(series, 0);
  CHECK(all.blocks == 32);
  CHECK_REL(all.mean, -1.110236123186675, 1e-12);
  CHECK_REL(all.naive_standard_error, 2.7573479477129416e-4, 1e-9);
  CHECK(all.plateau_level == 2);
  CHECK(all.levels[2].blocks == 8);
  CHECK_REL(all.standard_error, 3.590063115613686e-4, 1e-9);
  CHECK(all.effective_samples == 19);
  CHECK(!all.plateau);
}

// The scalar.dat parser reads columns by name.
void testParser() {
  const std::string text =
      "#   index    BlockWeight   Kinetic   LocalEnergy_sq   LocalEnergy\n"
      "         0   2.0e+00   9.0   4.0e+00   -2.0e+00\n"
      "\n"
      "         1   3.0e+00   9.0   1.0e+00   -1.0e+00\n";
  const auto series = qmc::parseScalarDat(text);
  const std::vector<double> energy{-2.0, -1.0};
  const std::vector<double> energy_sq{4.0, 1.0};
  const std::vector<double> weight{2.0, 3.0};
  CHECK(series.energy == energy);
  CHECK(series.energy_sq == energy_sq);
  CHECK(series.weight == weight);

  const auto refused = [](const std::string &bad, const char *why) {
    CHECK_THROWS(std::runtime_error, qmc::parseScalarDat(bad), why);
  };
  refused("", "no header line");
  refused("0 1 2 3\n", "data before the header");
  refused("# index LocalEnergy LocalEnergy_sq BlockWeight\n", "no data rows");
  refused("# index LocalEnergy BlockWeight\n0 1 2\n", "no LocalEnergy_sq");
  refused("# index LocalEnergy_sq BlockWeight\n0 1 2\n", "no LocalEnergy ");
  refused("# index LocalEnergy LocalEnergy_sq\n0 1 2\n", "no BlockWeight");
  refused("# index LocalEnergy LocalEnergy_sq BlockWeight\n0 1 2\n",
          "has 3 fields");
  refused("# index LocalEnergy LocalEnergy_sq BlockWeight\n0 1 x 2\n",
          "not a finite number");
  refused("# index LocalEnergy LocalEnergy_sq BlockWeight\n0 nan 1 2\n",
          "not a finite number");
  refused("# index LocalEnergy LocalEnergy_sq BlockWeight\n0 1 1 0\n",
          "not positive");
}

// Sections pool by concatenating what each keeps.
void testPooling(const std::string &fixture) {
  const auto section = qmc::parseScalarDat(slurp(fixture));

  // One section with two blocks discarded is the plain estimate.
  qmc::ScalarSeries pool;
  qmc::appendSection(pool, section, 2);
  CHECK(pool.energy.size() == 30);
  CHECK(pool.energy_sq.size() == 30);
  CHECK(pool.weight.size() == 30);
  CHECK(pool.energy.front() == section.energy[2]);
  const auto first = qmc::blockingEstimate(pool, 0);
  const auto direct = qmc::blockingEstimate(section, 2);
  CHECK(first.mean == direct.mean);
  CHECK(first.standard_error == direct.standard_error);
  CHECK_REL(first.mean, -1.1103536350369216, 1e-12);
  CHECK_REL(first.standard_error, 2.350742040928e-04, 1e-9);

  // A second section, its energies raised by 1e-5, joins after its own
  // discard. Reference numbers computed independently from the same rows.
  qmc::ScalarSeries shifted = section;
  for (double &e : shifted.energy) {
    e += 1.0e-5;
  }
  qmc::appendSection(pool, shifted, 2);
  CHECK(pool.energy.size() == 60);
  CHECK(pool.energy[30] == shifted.energy[2]);
  const auto second = qmc::blockingEstimate(pool, 0);
  CHECK(second.blocks == 60);
  CHECK(second.plateau);
  CHECK(second.plateau_level == 1);
  CHECK_REL(second.mean, -1.1103486350369216, 1e-12);
  CHECK_REL(second.standard_error, 1.911141651576e-04, 1e-9);
  CHECK_REL(second.naive_standard_error, 1.648091634745e-04, 1e-9);
  CHECK(second.effective_samples == 45);
  CHECK(second.standard_error < first.standard_error);

  // A section that continues walkers keeps every block.
  qmc::appendSection(pool, section, 0);
  CHECK(pool.energy.size() == 92);

  CHECK_THROWS(std::runtime_error, qmc::appendSection(pool, section, 32),
               "keeps none");
  CHECK_THROWS(std::runtime_error, qmc::appendSection(pool, section, 40),
               "keeps none");

  CHECK(qmc::effectiveSamples(60, 1.0, 1.0) == 60);
  CHECK(qmc::effectiveSamples(60, 1.0, 2.0) == 15);
  CHECK(qmc::effectiveSamples(60, 1.0, 100.0) == 1);
  CHECK(qmc::effectiveSamples(60, 2.0, 1.0) == 60);
}

// Large-offset transients do not cancel in MSER equilibration, and exact
// power-of-two weight rescaling preserves every blocking level bit for bit.
void testCertifiedOffsetAndScaleInvariance() {
  std::vector<double> base;
  std::vector<double> offset;
  base.reserve(128);
  offset.reserve(128);
  constexpr double shift = 1.0e9;
  for (int i = 0; i < 128; ++i) {
    const double noise = 0.05 * std::sin(1.3 * i);
    const double val = (i < 24 ? 4.0 * std::exp(-i / 4.0) : 0.0) + noise;
    base.push_back(val);
    offset.push_back(shift + val);
  }
  const std::size_t cut_base = qmc::equilibrationLength(base);
  const std::size_t cut_offset = qmc::equilibrationLength(offset);
  CHECK(cut_base >= 12 && cut_base <= 32);
  CHECK(cut_offset == cut_base);

  qmc::ScalarSeries s1 = uniformWeights(offset);
  for (std::size_t i = 0; i < s1.weight.size(); ++i) {
    s1.weight[i] = (i % 2 == 0) ? 1.5 : 3.5;
  }
  qmc::ScalarSeries s2 = s1;
  for (double &w : s2.weight) {
    w *= 1024.0;
  }
  const auto est1 = qmc::blockingEstimate(s1, cut_offset);
  const auto est2 = qmc::blockingEstimate(s2, cut_offset);
  CHECK(est1.mean == est2.mean);
  CHECK(est1.standard_error == est2.standard_error);
  CHECK(est1.levels.size() == est2.levels.size());
  for (std::size_t k = 0; k < est1.levels.size(); ++k) {
    CHECK(est1.levels[k].blocks == est2.levels[k].blocks);
    CHECK(est1.levels[k].standard_error == est2.levels[k].standard_error);
    CHECK(est1.levels[k].error_of_error == est2.levels[k].error_of_error);
  }
}

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s FIXTURE\n", argv[0]);
    return 2;
  }
  testAr1();
  testUncorrelated();
  testWeights();
  testVariance();
  testDrift();
  testRefusals();
  testEquilibration();
  testFixture(argv[1]);
  testParser();
  testPooling(argv[1]);
  testCertifiedOffsetAndScaleInvariance();
  return testing::finish("estimator");
}

// MIT License
// Copyright (c) 2026 qmcpackc developers

#include "session.hpp"

#include "deck.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

#include <unistd.h>

namespace qmcpackc {

namespace fs = std::filesystem;

namespace {

std::string lowered(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return text;
}

bool sameBits(const double *a, const double *b, std::size_t n) {
  return n == 0 || std::memcmp(a, b, n * sizeof(double)) == 0;
}

/// True unless QMCPACKC_KEEP_FILES is set to something other than 0.
bool removeRunDirectory() {
  const char *keep = std::getenv("QMCPACKC_KEEP_FILES");
  return keep == nullptr || keep[0] == '\0' || std::strcmp(keep, "0") == 0;
}

} // namespace

void validateConfig(const Config &config) {
  if (config.system_template_path.empty()) {
    throw std::invalid_argument(
        "qmcpackc: QmcpackParams.systemTemplatePath is not set");
  }
  if (config.section_template_path.empty()) {
    throw std::invalid_argument(
        "qmcpackc: QmcpackParams.sectionTemplatePath is not set");
  }
  const std::string method = lowered(config.method);
  if (method != "vmc" && method != "dmc") {
    throw std::invalid_argument("qmcpackc: QmcpackParams.method is '" +
                                config.method + "', not vmc or dmc");
  }
  if (!(config.time_step >= 0.0) || !std::isfinite(config.time_step)) {
    throw std::invalid_argument(
        "qmcpackc: QmcpackParams.timeStep is not a finite number of at "
        "least 0");
  }
  if (!(config.target_energy_uncertainty >= 0.0) ||
      !std::isfinite(config.target_energy_uncertainty)) {
    throw std::invalid_argument(
        "qmcpackc: QmcpackParams.targetEnergyUncertainty is not a finite "
        "number of at least 0");
  }
  if (config.target_energy_uncertainty > 0.0 && config.max_blocks == 0) {
    throw std::invalid_argument(
        "qmcpackc: QmcpackParams.targetEnergyUncertainty is set and "
        "maxBlocks is not; the loop over sections needs the limit");
  }
  if (config.max_blocks != 0 && config.max_blocks < kMinBlocks) {
    throw std::invalid_argument(
        "qmcpackc: QmcpackParams.maxBlocks is " +
        std::to_string(config.max_blocks) + ", below the " +
        std::to_string(kMinBlocks) + " blocks an error estimate needs");
  }
  if (!config.command.empty() && config.command.front().empty()) {
    throw std::invalid_argument(
        "qmcpackc: the first entry of QmcpackParams.command is empty");
  }
  (void)energyUnitInHartree(config.energy_unit);
}

Session::Loaded Session::load(Config config) {
  validateConfig(config);
  Loaded loaded;
  loaded.system_template =
      readFile(config.system_template_path, "the system template");
  loaded.section_template =
      readFile(config.section_template_path, "the section template");
  if (loaded.system_template.find("@RGPOT_POSITIONS@") == std::string::npos) {
    throw std::invalid_argument(
        "qmcpackc: the system template holds no @RGPOT_POSITIONS@ token");
  }
  if (holdsQmcSection(loaded.system_template)) {
    throw std::invalid_argument(
        "qmcpackc: the system template holds a <qmc> element; sampling "
        "sections belong in the section template");
  }
  if (loaded.system_template.rfind("</simulation>") == std::string::npos) {
    throw std::invalid_argument(
        "qmcpackc: the system template has no closing </simulation> tag");
  }
  if (!holdsQmcSection(loaded.section_template)) {
    throw std::invalid_argument(
        "qmcpackc: the section template holds no <qmc> element");
  }
  loaded.unit_in_hartree = energyUnitInHartree(config.energy_unit);
  loaded.warning = repeatabilityWarning(loaded.system_template);
  loaded.runner = config.command.empty() ? makeEmbeddedRunner()
                                         : makeProcessRunner(config.command);
  loaded.config = std::move(config);
  return loaded;
}

Session::Session(Config config) : loaded_(load(std::move(config))) {
  std::error_code ec;
  fs::path parent = loaded_.config.work_dir.empty()
                        ? fs::temp_directory_path(ec)
                        : fs::path(loaded_.config.work_dir);
  if (ec) {
    parent = "/tmp";
  }
  parent = fs::absolute(parent, ec);
  if (ec) {
    throw std::runtime_error("qmcpackc: cannot resolve the work directory '" +
                             loaded_.config.work_dir + "'");
  }
  fs::create_directories(parent, ec);
  const std::string pattern = (parent / "qmcpackc-XXXXXX").string();
  std::vector<char> name(pattern.begin(), pattern.end());
  name.push_back('\0');
  if (::mkdtemp(name.data()) == nullptr) {
    throw std::runtime_error("qmcpackc: cannot create a run directory under " +
                             parent.string() + ": " + std::strerror(errno));
  }
  run_dir_ = name.data();
}

Session::~Session() {
  try {
    if (loaded_.runner) {
      loaded_.runner->close();
    }
  } catch (...) {
  }
  if (!run_dir_.empty() && removeRunDirectory()) {
    std::error_code ec;
    fs::remove_all(run_dir_, ec);
  }
}

void Session::configure(Config config) {
  Loaded next = load(std::move(config));
  dropGeometry();
  loaded_ = std::move(next);
}

bool Session::holds(const Step &step) const {
  if (!have_geometry_ || step.numbers != geometry_.numbers ||
      step.pos.size() != geometry_.pos.size() ||
      step.has_box != geometry_.has_box ||
      step.length_unit != geometry_.length_unit ||
      step.orbital_key != geometry_.orbital_key) {
    return false;
  }
  if (!sameBits(step.pos.data(), geometry_.pos.data(), step.pos.size())) {
    return false;
  }
  return !step.has_box ||
         sameBits(step.box.data(), geometry_.box.data(), step.box.size());
}

void Session::dropGeometry() {
  try {
    if (loaded_.runner) {
      loaded_.runner->close();
    }
  } catch (...) {
  }
  have_geometry_ = false;
  pool_ = ScalarSeries{};
  sections_ = 0;
  discarded_ = 0;
  stats_.reset();
}

void Session::openGeometry(const Step &step) {
  const double to_bohr = lengthUnitInBohr(step.length_unit);
  std::vector<double> pos(step.pos.size());
  for (std::size_t i = 0; i < pos.size(); ++i) {
    pos[i] = step.pos[i] * to_bohr;
  }
  std::array<double, 9> box{};
  for (std::size_t i = 0; i < box.size(); ++i) {
    box[i] = step.box[i] * to_bohr;
  }
  SystemValues values;
  values.orbital_key = step.orbital_key;
  values.orbital_file_template = loaded_.config.orbital_file_template;
  const std::string deck =
      renderSystem(loaded_.system_template, values, step.numbers.size(),
                   pos.data(), step.numbers.data(),
                   step.has_box ? box.data() : nullptr);

  ++geometry_count_;
  char name[32];
  std::snprintf(name, sizeof(name), "g%04zu", geometry_count_);
  const fs::path dir = fs::path(run_dir_) / name;
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) {
    throw std::runtime_error("qmcpackc: cannot create " + dir.string() +
                             ": " + ec.message());
  }
  const fs::path deck_path = dir / "system.xml";
  {
    std::ofstream file(deck_path, std::ios::binary);
    file << deck;
    if (!file.good()) {
      throw std::runtime_error("qmcpackc: cannot write " +
                               deck_path.string());
    }
  }
  loaded_.runner->open(deck_path.string(), dir.string());
  geometry_ = step;
  have_geometry_ = true;
}

void Session::runSection() {
  const Config &config = loaded_.config;
  SectionValues values;
  values.method = config.method;
  values.walkers = config.walkers;
  values.time_step = config.time_step;
  values.target_uncertainty = config.target_energy_uncertainty;
  values.blocks = config.blocks_per_section;
  values.steps = config.steps_per_block;
  values.section = sections_;
  const std::string xml = renderSection(loaded_.section_template, values);
  const std::string path = loaded_.runner->run_section(xml);
  const ScalarSeries series =
      parseScalarDat(readFile(path, "the scalar.dat"));

  // A section that starts new walkers has a transient; one that continues
  // the walkers of the section before it does not.
  std::size_t discard = 0;
  if (!loaded_.runner->lastSectionContinued()) {
    discard = config.equilibration_blocks != 0
                  ? config.equilibration_blocks
                  : equilibrationLength(series.energy);
  }
  appendSection(pool_, series, discard);
  ++sections_;
  discarded_ += discard;

  if (pool_.energy.size() < kMinBlocks) {
    stats_.reset();
    return;
  }
  PoolStatistics stats;
  stats.estimate = blockingEstimate(pool_, 0);
  stats.reported_error = reportedError(stats.estimate);
  stats.samples =
      effectiveSamples(stats.estimate.blocks,
                       stats.estimate.naive_standard_error,
                       stats.reported_error);
  stats.sections = sections_;
  stats.discarded = discarded_;
  stats_ = std::move(stats);
}

bool Session::capped() const {
  return loaded_.config.max_blocks != 0 &&
         pool_.energy.size() >= loaded_.config.max_blocks;
}

bool Session::targetMet() const {
  return stats_ && stats_->estimate.plateau &&
         stats_->reported_error <= loaded_.config.target_energy_uncertainty;
}

StepResult Session::calculate(const Step &step) {
  if (step.numbers.empty() || step.pos.size() != 3 * step.numbers.size()) {
    throw std::invalid_argument(
        "qmcpackc: the request holds no atoms or its positions do not match "
        "its atomic numbers");
  }
  const double per_hartree = 1.0 / energyUnitInHartree(step.energy_unit);
  try {
    if (!holds(step)) {
      dropGeometry();
      openGeometry(step);
    }
    if (loaded_.config.target_energy_uncertainty > 0.0) {
      while (!targetMet() && !capped()) {
        runSection();
      }
    } else if (!capped()) {
      runSection();
    }
  } catch (...) {
    dropGeometry();
    throw;
  }
  if (!stats_) {
    throw std::runtime_error(
        "qmcpackc: " + std::to_string(pool_.energy.size()) +
        " blocks are pooled for this geometry, fewer than the " +
        std::to_string(kMinBlocks) +
        " an error estimate needs; another call on the same geometry adds a "
        "section");
  }
  StepResult result;
  result.energy_hartree = stats_->estimate.mean * loaded_.unit_in_hartree;
  result.energy = result.energy_hartree * per_hartree;
  result.uncertainty =
      stats_->reported_error * loaded_.unit_in_hartree * per_hartree;
  result.samples = stats_->samples;
  return result;
}

} // namespace qmcpackc

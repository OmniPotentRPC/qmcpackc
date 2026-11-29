// MIT License
// Copyright (c) 2026 qmcpackc developers
//
// The embedded arm of a build without QMCPACK: it reports that it is
// missing. The process arm of such a build is complete.

#include "runner.hpp"

namespace qmcpackc {

std::unique_ptr<Runner> makeEmbeddedRunner() {
  throw std::runtime_error(
      "qmcpackc: this build has no embedded QMCPACK (it is configured with "
      "-Dwith_qmcpack=true); set QmcpackParams.command to run the qmcpack "
      "executable instead");
}

bool embeddedAvailable() { return false; }

void embeddedFinalize() {}

} // namespace qmcpackc

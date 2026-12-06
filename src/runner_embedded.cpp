// MIT License
// Copyright (c) 2026 qmcpackc developers
//
// The embedded arm: QMCPACK linked into this process through the C
// interface of embed/qmcpackc_embed.h. The wavefunction and the walkers
// stay in memory between sections.
//
// QMCPACK keeps its communicator, devices and output streams in globals
// and writes its files to the current directory, so one process holds one
// open system and every call runs under one mutex with the working
// directory switched to the directory of the geometry.

#include "runner.hpp"

#include "deck.hpp"
#include "qmcpackc_embed.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>

#include <fcntl.h>
#include <unistd.h>

namespace qmcpackc {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kTailBytes = 2000;

std::mutex g_mutex;
/// The runner whose system is open inside QMCPACK; null when none is.
const void *g_owner = nullptr;
bool g_started = false;
std::string g_log_path;

/// Switches the working directory and restores it on scope exit.
class DirectoryGuard {
public:
  explicit DirectoryGuard(const std::string &dir)
      : saved_(::open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC)) {
    if (saved_ < 0) {
      throw RunError(std::string("qmcpackc: cannot open the working "
                                 "directory: ") +
                     std::strerror(errno));
    }
    if (::chdir(dir.c_str()) != 0) {
      const int saved_errno = errno;
      ::close(saved_);
      throw RunError("qmcpackc: cannot enter " + dir + ": " +
                     std::strerror(saved_errno));
    }
  }
  ~DirectoryGuard() {
    if (::fchdir(saved_) != 0) {
      // The directory the host was in is gone; nothing to restore.
    }
    ::close(saved_);
  }
  DirectoryGuard(const DirectoryGuard &) = delete;
  DirectoryGuard &operator=(const DirectoryGuard &) = delete;

private:
  int saved_;
};

std::string logTail() {
  if (g_log_path.empty()) {
    return {};
  }
  return "\n--- QMCPACK log ---\n" + fileTail(g_log_path, kTailBytes);
}

/// Start the QMCPACK runtime once per process. The caller holds g_mutex.
void startLocked() {
  if (g_started) {
    return;
  }
  std::error_code ec;
  fs::path tmp = fs::temp_directory_path(ec);
  if (ec) {
    tmp = "/tmp";
  }
  g_log_path =
      (tmp / ("qmcpackc-embed-" + std::to_string(::getpid()) + ".log"))
          .string();
  char err[1024] = "";
  if (qmcpackc_embed_start(g_log_path.c_str(), err, sizeof(err)) != 0) {
    throw RunError(std::string("qmcpackc: QMCPACK did not start: ") + err);
  }
  g_started = true;
}

class EmbeddedRunner final : public Runner {
public:
  ~EmbeddedRunner() override { release(); }

  void open(const std::string &system_deck_path,
            const std::string &work_dir) override {
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (g_owner != nullptr && g_owner != this) {
      throw RunError(
          "qmcpackc: the embedded arm holds one system per process and "
          "another session has one open");
    }
    startLocked();
    std::error_code ec;
    const fs::path deck = fs::absolute(system_deck_path, ec);
    if (ec) {
      throw RunError("qmcpackc: cannot resolve " + system_deck_path);
    }
    const DirectoryGuard guard(work_dir);
    char err[1024] = "";
    if (qmcpackc_embed_open(deck.string().c_str(), err, sizeof(err)) != 0) {
      g_owner = nullptr;
      throw RunError(std::string("qmcpackc: QMCPACK did not build the "
                                 "system: ") +
                     err + logTail());
    }
    g_owner = this;
    work_dir_ = work_dir;
    sections_ = 0;
    continued_ = false;
  }

  std::string run_section(const std::string &qmc_section_xml) override {
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (g_owner != this) {
      throw RunError("qmcpackc: a section was asked for with no open system");
    }
    const DirectoryGuard guard(work_dir_);
    const std::string resolved_xml =
        resolveWarmupSection(qmc_section_xml, sections_ == 0);
    char err[1024] = "";
    char scalar[1024] = "";
    if (qmcpackc_embed_run_section(resolved_xml.c_str(), scalar,
                                   sizeof(scalar), err, sizeof(err)) != 0) {
      throw RunError(std::string("qmcpackc: the section failed inside "
                                 "QMCPACK: ") +
                     err + logTail());
    }
    if (scalar[0] == '\0') {
      throw RunError("qmcpackc: QMCPACK named no scalar.dat for the section" +
                     logTail());
    }
    continued_ = sections_ > 0;
    ++sections_;
    const fs::path path = fs::path(scalar).is_absolute()
                              ? fs::path(scalar)
                              : fs::path(work_dir_) / scalar;
    return path.string();
  }

  void close() override { release(); }

  bool lastSectionContinued() const override { return continued_; }

private:
  void release() {
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (g_owner == this) {
      qmcpackc_embed_close();
      g_owner = nullptr;
    }
    sections_ = 0;
    continued_ = false;
  }

  std::string work_dir_;
  std::size_t sections_ = 0;
  bool continued_ = false;
};

} // namespace

std::unique_ptr<Runner> makeEmbeddedRunner() {
  return std::make_unique<EmbeddedRunner>();
}

bool embeddedAvailable() { return true; }

void embeddedFinalize() {
  const std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_started) {
    return;
  }
  qmcpackc_embed_stop();
  g_owner = nullptr;
  g_started = false;
  std::error_code ec;
  fs::remove(g_log_path, ec);
  g_log_path.clear();
}

} // namespace qmcpackc

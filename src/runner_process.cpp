// MIT License
// Copyright (c) 2026 qmcpackc developers
//
// The process arm: one run of the qmcpack executable per section, each in a
// directory of its own under the directory of the geometry.

#include "runner.hpp"

#include "deck.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <utility>

#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace qmcpackc {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kTailBytes = 2000;
const char *const kInputName = "qmc.in.xml";
/// Name the walkers of the previous section are linked under.
const char *const kWalkerRoot = "rgpot-walkers";
const char *const kScalarTail = ".scalar.dat";

struct ChildStatus {
  bool exited = false;
  int exit_code = 0;
  int signal = 0;
  std::string problem; ///< Non-empty when the child could not be run.
};

/// Run argv[0] with argv in @p cwd and wait for it. Only async-signal-safe
/// calls run between fork and exec, so a threaded host is safe.
ChildStatus runChild(const std::vector<std::string> &argv,
                     const std::string &cwd, const std::string &out_path,
                     const std::string &err_path) {
  ChildStatus status;
  std::vector<char *> args;
  args.reserve(argv.size() + 1);
  for (const std::string &arg : argv) {
    args.push_back(const_cast<char *>(arg.c_str()));
  }
  args.push_back(nullptr);

  const pid_t pid = ::fork();
  if (pid < 0) {
    status.problem = std::string("fork failed: ") + std::strerror(errno);
    return status;
  }
  if (pid == 0) {
    ::setpgid(0, 0);
    if (::chdir(cwd.c_str()) != 0) {
      ::_exit(126);
    }
    const int in = ::open("/dev/null", O_RDONLY);
    const int out =
        ::open(out_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    const int err =
        ::open(err_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (in < 0 || out < 0 || err < 0) {
      ::_exit(126);
    }
    if (::dup2(in, 0) < 0 || ::dup2(out, 1) < 0 || ::dup2(err, 2) < 0) {
      ::_exit(126);
    }
    if (in > 2) {
      ::close(in);
    }
    if (out > 2) {
      ::close(out);
    }
    if (err > 2) {
      ::close(err);
    }
    ::execv(args[0], args.data());
    ::_exit(127);
  }
  int wstatus = 0;
  for (;;) {
    const pid_t got = ::waitpid(pid, &wstatus, 0);
    if (got == pid) {
      break;
    }
    if (got < 0 && errno == EINTR) {
      continue;
    }
    status.problem = std::string("waitpid failed: ") + std::strerror(errno);
    return status;
  }
  if (WIFEXITED(wstatus)) {
    status.exited = true;
    status.exit_code = WEXITSTATUS(wstatus);
  } else if (WIFSIGNALED(wstatus)) {
    status.signal = WTERMSIG(wstatus);
  }
  return status;
}

bool endsWith(const std::string &text, const std::string &tail) {
  return text.size() >= tail.size() &&
         text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

/// Series number of `NAME.sNNN.scalar.dat`; -1 for a name without one.
int seriesOf(const std::string &name) {
  const std::string tail = kScalarTail;
  const std::string stem = name.substr(0, name.size() - tail.size());
  const auto dot = stem.rfind(".s");
  if (dot == std::string::npos) {
    return -1;
  }
  const std::string digits = stem.substr(dot + 2);
  if (digits.empty() || digits.size() > 6) {
    return -1;
  }
  int value = 0;
  for (const char c : digits) {
    if (c < '0' || c > '9') {
      return -1;
    }
    value = value * 10 + (c - '0');
  }
  return value;
}

class ProcessRunner final : public Runner {
public:
  explicit ProcessRunner(std::vector<std::string> command)
      : command_(std::move(command)) {}

  void open(const std::string &system_deck_path,
            const std::string &work_dir) override {
    close();
    system_deck_ = readFile(system_deck_path, "the system deck");
    work_dir_ = work_dir;
    open_ = true;
  }

  std::string run_section(const std::string &qmc_section_xml) override {
    if (!open_) {
      throw RunError("qmcpackc: a section was asked for with no open system");
    }
    if (command_.empty()) {
      throw RunError("qmcpackc: the process arm has an empty command");
    }
    char name[32];
    std::snprintf(name, sizeof(name), "s%04zu", sections_);
    const fs::path dir = fs::path(work_dir_) / name;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
      throw RunError("qmcpackc: cannot create " + dir.string() + ": " +
                     ec.message());
    }

    // Walkers the previous section checkpointed are read back through
    // QMCPACK's mcwalkerset element, under a fixed name in this directory.
    // On continued runs, any enclosed warmup <qmc> block is stripped so the
    // continued walker distribution enters the production <qmc> directly.
    std::string section;
    bool continued = false;
    if (!walkers_config_.empty()) {
      const std::string root = kWalkerRoot;
      fs::create_symlink(walkers_config_, dir / (root + ".config.h5"), ec);
      if (!ec && !walkers_random_.empty()) {
        fs::create_symlink(walkers_random_, dir / (root + ".random.h5"), ec);
      }
      if (ec) {
        throw RunError("qmcpackc: cannot link the walkers of the previous "
                       "section into " +
                       dir.string() + ": " + ec.message());
      }
      section = "<mcwalkerset fileroot=\"" + root +
                "\" version=\"0 6\" collected=\"yes\"/>\n" +
                resolveWarmupSection(qmc_section_xml, false);
      continued = true;
    } else {
      section = resolveWarmupSection(qmc_section_xml, true);
    }

    // A section that starts new walkers in a new process would repeat the
    // samples of the first one under the same seed, and pooling copies of
    // one series narrows the error bar falsely. Section k runs with the
    // seed of the template plus k; a section that reads the walkers back
    // also reads the generator state and keeps the seed.
    std::string input = composeInput(system_deck_, section);
    if (!continued && sections_ > 0) {
      input = withSeedOffset(input, sections_);
    }
    {
      std::ofstream file(dir / kInputName, std::ios::binary);
      file << input;
      if (!file.good()) {
        throw RunError("qmcpackc: cannot write " +
                       (dir / kInputName).string());
      }
    }

    std::vector<std::string> argv;
    argv.reserve(command_.size());
    for (const std::string &argument : command_) {
      argv.push_back(renderArgument(argument, kInputName, dir.string()));
    }
    const std::string executable = resolveExecutable(argv[0]);
    if (executable.empty()) {
      throw RunError("qmcpackc: the command '" + argv[0] +
                     "' is not an executable file and is not on PATH");
    }
    argv[0] = executable;

    const std::string out_path = (dir / "qmcpack.out").string();
    const std::string err_path = (dir / "qmcpack.err").string();
    const ChildStatus status =
        runChild(argv, dir.string(), out_path, err_path);
    const auto tails = [&]() {
      return "\n--- standard error ---\n" + fileTail(err_path, kTailBytes) +
             "\n--- standard output ---\n" + fileTail(out_path, kTailBytes);
    };
    if (!status.problem.empty()) {
      throw RunError("qmcpackc: " + status.problem);
    }
    if (!status.exited) {
      throw RunError("qmcpackc: '" + executable + "' was ended by signal " +
                     std::to_string(status.signal) + tails());
    }
    if (status.exit_code != 0) {
      throw RunError("qmcpackc: '" + executable + "' exited with status " +
                     std::to_string(status.exit_code) + tails());
    }

    // The scalar.dat of the last series the run wrote.
    int last_series = -2;
    std::vector<std::string> found;
    for (const auto &entry : fs::directory_iterator(dir, ec)) {
      const std::string file = entry.path().filename().string();
      if (!endsWith(file, kScalarTail)) {
        continue;
      }
      const int series = seriesOf(file);
      if (series > last_series) {
        last_series = series;
        found.clear();
      }
      if (series == last_series) {
        found.push_back(file);
      }
    }
    if (found.empty()) {
      throw RunError("qmcpackc: '" + executable +
                     "' exited with status 0 and wrote no scalar.dat" +
                     tails());
    }
    if (found.size() > 1) {
      throw RunError(
          "qmcpackc: the run wrote " + std::to_string(found.size()) +
          " scalar.dat files for its last series; runs with several twists "
          "or groups are not pooled");
    }

    const std::string root =
        found.front().substr(0, found.front().size() -
                                    std::strlen(kScalarTail));
    walkers_config_.clear();
    walkers_random_.clear();
    const fs::path config = dir / (root + ".config.h5");
    if (fs::exists(config, ec)) {
      walkers_config_ = config.string();
      const fs::path random = dir / (root + ".random.h5");
      if (fs::exists(random, ec)) {
        walkers_random_ = random.string();
      }
    }
    continued_ = continued;
    ++sections_;
    return (dir / found.front()).string();
  }

  void close() override {
    open_ = false;
    sections_ = 0;
    continued_ = false;
    system_deck_.clear();
    work_dir_.clear();
    walkers_config_.clear();
    walkers_random_.clear();
  }

  bool lastSectionContinued() const override { return continued_; }

private:
  std::vector<std::string> command_;
  std::string system_deck_;
  std::string work_dir_;
  std::string walkers_config_;
  std::string walkers_random_;
  std::size_t sections_ = 0;
  bool open_ = false;
  bool continued_ = false;
};

} // namespace

std::string resolveExecutable(const std::string &name) {
  if (name.empty()) {
    return {};
  }
  std::error_code ec;
  if (name.find('/') != std::string::npos) {
    if (::access(name.c_str(), X_OK) != 0 || fs::is_directory(name, ec)) {
      return {};
    }
    const fs::path absolute = fs::absolute(name, ec);
    return ec ? name : absolute.string();
  }
  const char *path = std::getenv("PATH");
  if (path == nullptr) {
    return {};
  }
  const std::string all = path;
  std::size_t from = 0;
  while (from <= all.size()) {
    const auto colon = all.find(':', from);
    const std::string dir = all.substr(
        from, colon == std::string::npos ? std::string::npos : colon - from);
    const std::string candidate = (dir.empty() ? "." : dir) + "/" + name;
    if (::access(candidate.c_str(), X_OK) == 0 &&
        !fs::is_directory(candidate, ec)) {
      const fs::path absolute = fs::absolute(candidate, ec);
      return ec ? candidate : absolute.string();
    }
    if (colon == std::string::npos) {
      break;
    }
    from = colon + 1;
  }
  return {};
}

std::unique_ptr<Runner> makeProcessRunner(std::vector<std::string> command) {
  return std::make_unique<ProcessRunner>(std::move(command));
}

} // namespace qmcpackc

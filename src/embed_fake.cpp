// MIT License
// Copyright (c) 2026 qmcpackc developers
//
// Test double of the six functions of embed/qmcpackc_embed.h, compiled in
// with -Dqmcpack_embed_fake=true so the embedded runner and the session can
// be exercised on a machine without a QMCPACK build. It is not QMCPACK and
// samples nothing.
//
// A section writes NAME.sNNN.scalar.dat into the current directory: the
// series the environment variable QMCPACKC_FAKE_FIXTURE names, with every
// LocalEnergy raised by 1e-5 times the number in the section's
// `rgpot-section N` marker, so pooled results can be checked by hand. A
// section after the first on one system continues walkers, as QMCPACK does,
// and gets the series without its first two rows, the transient. A section
// that holds FAKE-SECTION-FAIL fails after writing a marker line to
// the log, and a system input that holds FAKE-OPEN-FAIL does not open.

#include "qmcpackc_embed.h"

#include <cstdio>
#include <cstdlib>
#include <locale.h>
#if defined(__APPLE__) || defined(__FreeBSD__)
#include <xlocale.h>
#endif
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool started = false;
bool opened = false;
int sections_run = -1;
std::string log_path;
std::string title;

void put_error(char *err, size_t err_len, const std::string &what) {
  if (err != nullptr && err_len > 0) {
    std::snprintf(err, err_len, "%s", what.c_str());
  }
}

void log_line(const std::string &line) {
  if (log_path.empty()) {
    return;
  }
  std::ofstream log(log_path, std::ios::app);
  log << line << '\n';
}

bool slurp(const std::string &path, std::string &out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return false;
  }
  std::ostringstream all;
  all << in.rdbuf();
  out = all.str();
  return true;
}

/// The integer after @p marker in @p text, or @p fallback.
int number_after(const std::string &text, const std::string &marker,
                 int fallback) {
  const auto at = text.find(marker);
  if (at == std::string::npos) {
    return fallback;
  }
  return std::atoi(text.c_str() + at + marker.size());
}

locale_t cLocale() {
  static const locale_t loc = ::newlocale(LC_NUMERIC_MASK, "C", nullptr);
  return loc;
}

} // namespace

extern "C" int qmcpackc_embed_start(const char *path, char *err,
                                    size_t err_len) {
  (void)err;
  (void)err_len;
  if (started) {
    return 0;
  }
  log_path = (path != nullptr) ? path : "";
  started = true;
  log_line("qmcpackc fake embed started");
  return 0;
}

extern "C" void qmcpackc_embed_close(void) {
  opened = false;
  sections_run = -1;
  title.clear();
}

extern "C" int qmcpackc_embed_open(const char *system_deck_path, char *err,
                                   size_t err_len) {
  if (!started) {
    put_error(err, err_len, "qmcpackc_embed_open before qmcpackc_embed_start");
    return 1;
  }
  qmcpackc_embed_close();
  std::string deck;
  if (system_deck_path == nullptr || !slurp(system_deck_path, deck)) {
    put_error(err, err_len,
              std::string("cannot parse ") +
                  (system_deck_path != nullptr ? system_deck_path : "(null)"));
    return 1;
  }
  if (deck.find("FAKE-OPEN-FAIL") != std::string::npos) {
    log_line("QMCPACK-FAKE-LOG-MARKER the wavefunction could not be built");
    put_error(err, err_len, "QMCMain::execute failed on the system input");
    return 1;
  }
  title = "qmc";
  const auto project = deck.find("<project");
  if (project != std::string::npos) {
    const auto id = deck.find("id=\"", project);
    if (id != std::string::npos) {
      const auto end = deck.find('"', id + 4);
      if (end != std::string::npos) {
        title = deck.substr(id + 4, end - (id + 4));
      }
    }
  }
  log_line("opened " + std::string(system_deck_path));
  opened = true;
  sections_run = 0;
  return 0;
}

extern "C" int qmcpackc_embed_run_section(const char *qmc_xml,
                                          char *scalar_path,
                                          size_t scalar_path_len, char *err,
                                          size_t err_len) {
  if (!opened) {
    put_error(err, err_len,
              "qmcpackc_embed_run_section without an open system");
    return 1;
  }
  const std::string xml = (qmc_xml != nullptr) ? qmc_xml : "";
  if (xml.find("FAKE-SECTION-FAIL") != std::string::npos) {
    log_line("QMCPACK-FAKE-LOG-MARKER walker population collapsed");
    put_error(err, err_len, "QMCPACK did not execute the section");
    return 1;
  }
  const char *fixture = std::getenv("QMCPACKC_FAKE_FIXTURE");
  std::string text;
  if (fixture == nullptr || !slurp(fixture, text)) {
    put_error(err, err_len, "QMCPACKC_FAKE_FIXTURE names no readable file");
    return 1;
  }
  const double offset =
      1.0e-5 * number_after(xml, "rgpot-section ", sections_run);

  std::istringstream lines(text);
  std::string line;
  std::string out;
  int energy_column = -1;
  int rows_to_skip = sections_run > 0 ? 2 : 0;
  while (std::getline(lines, line)) {
    std::istringstream words(line);
    std::vector<std::string> fields;
    std::string word;
    while (words >> word) {
      fields.push_back(word);
    }
    if (fields.empty()) {
      continue;
    }
    if (fields[0] == "#") {
      for (std::size_t i = 1; i < fields.size(); ++i) {
        if (fields[i] == "LocalEnergy") {
          energy_column = static_cast<int>(i) - 1;
        }
      }
      out += line + '\n';
      continue;
    }
    if (rows_to_skip > 0) {
      --rows_to_skip;
      continue;
    }
    for (std::size_t i = 0; i < fields.size(); ++i) {
      if (static_cast<int>(i) == energy_column) {
        char number[64];
        const locale_t loc = cLocale();
        const locale_t prev = (loc != nullptr) ? ::uselocale(loc) : nullptr;
        std::snprintf(number, sizeof(number), "%.17g",
                      std::strtod(fields[i].c_str(), nullptr) + offset);
        if (loc != nullptr)
          ::uselocale(prev);
        out += number;
      } else {
        out += fields[i];
      }
      out += (i + 1 < fields.size()) ? "  " : "\n";
    }
  }
  if (energy_column < 0) {
    put_error(err, err_len, "the fixture has no LocalEnergy column");
    return 1;
  }

  char name[512];
  std::snprintf(name, sizeof(name), "%s.s%03d.scalar.dat", title.c_str(),
                sections_run);
  {
    std::ofstream file(name, std::ios::binary);
    file << out;
    if (!file.good()) {
      put_error(err, err_len, std::string("cannot write ") + name);
      return 1;
    }
  }
  log_line(std::string("section wrote ") + name);
  ++sections_run;
  if (scalar_path != nullptr && scalar_path_len > 0) {
    std::snprintf(scalar_path, scalar_path_len, "%s", name);
  }
  return 0;
}

extern "C" int qmcpackc_embed_sections_run(void) { return sections_run; }

extern "C" void qmcpackc_embed_stop(void) {
  qmcpackc_embed_close();
  started = false;
  log_path.clear();
}

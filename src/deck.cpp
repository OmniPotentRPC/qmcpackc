// MIT License
// Copyright (c) 2026 qmcpackc developers

#include "deck.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cerrno>
#include <limits>
#include <fstream>
#include <iomanip>
#include <locale>
#include <locale.h>
#if defined(__APPLE__) || defined(__FreeBSD__)
#include <xlocale.h>
#endif
#include <sstream>
#include <stdexcept>

namespace qmcpackc {

namespace {

const char *const kSymbols[] = {
    "H",  "He", "Li", "Be", "B",  "C",  "N",  "O",  "F",  "Ne", "Na", "Mg",
    "Al", "Si", "P",  "S",  "Cl", "Ar", "K",  "Ca", "Sc", "Ti", "V",  "Cr",
    "Mn", "Fe", "Co", "Ni", "Cu", "Zn", "Ga", "Ge", "As", "Se", "Br", "Kr",
    "Rb", "Sr", "Y",  "Zr", "Nb", "Mo", "Tc", "Ru", "Rh", "Pd", "Ag", "Cd",
    "In", "Sn", "Sb", "Te", "I",  "Xe", "Cs", "Ba", "La", "Ce", "Pr", "Nd",
    "Pm", "Sm", "Eu", "Gd", "Tb", "Dy", "Ho", "Er", "Tm", "Yb", "Lu", "Hf",
    "Ta", "W",  "Re", "Os", "Ir", "Pt", "Au", "Hg", "Tl", "Pb", "Bi", "Po",
    "At", "Rn", "Fr", "Ra", "Ac", "Th", "Pa", "U",  "Np", "Pu", "Am", "Cm",
    "Bk", "Cf", "Es", "Fm", "Md", "No", "Lr", "Rf", "Db", "Sg", "Bh", "Hs",
    "Mt", "Ds", "Rg", "Cn", "Nh", "Fl", "Mc", "Lv", "Ts", "Og",
};
constexpr int kSymbolCount =
    static_cast<int>(sizeof(kSymbols) / sizeof(kSymbols[0]));

locale_t cLocale() {
  static const locale_t loc = ::newlocale(LC_NUMERIC_MASK, "C", nullptr);
  if (loc == nullptr) {
    throw std::runtime_error("qmcpackc: could not create the C locale");
  }
  return loc;
}

void replaceAll(std::string &text, const std::string &token,
                const std::string &value) {
  std::size_t at = 0;
  while ((at = text.find(token, at)) != std::string::npos) {
    text.replace(at, token.size(), value);
    at += value.size();
  }
}

bool holds(const std::string &text, const char *token) {
  return text.find(token) != std::string::npos;
}

[[noreturn]] void unset(const char *which, const char *token,
                        const char *field) {
  throw std::invalid_argument(std::string("qmcpackc: the ") + which +
                              " template holds " + token + " and " + field +
                              " is not set");
}

void refuseUnknownToken(const std::string &text, const char *which) {
  const auto left = text.find("@RGPOT_");
  if (left == std::string::npos) {
    return;
  }
  const auto end = text.find('@', left + 1);
  throw std::invalid_argument(
      std::string("qmcpackc: the ") + which +
      " template holds the unknown token " +
      text.substr(left, end == std::string::npos ? 32 : end - left + 1));
}

std::string lowered(const std::string &text) {
  std::string out = text;
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

} // namespace

std::string realText(double value) {
  for (const int digits : {15, 17}) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(digits) << value;
    const std::string text = out.str();
    if (digits == 17 || ::strtod_l(text.c_str(), nullptr, cLocale()) == value) {
      return text;
    }
  }
  return {};
}

const char *elementSymbol(int z) {
  return (z < 1 || z > kSymbolCount) ? nullptr : kSymbols[z - 1];
}

std::string orbitalFile(const SystemValues &values) {
  if (values.orbital_file_template.empty()) {
    throw std::invalid_argument(
        "qmcpackc: an orbital file is asked for and orbitalFileTemplate is "
        "not set");
  }
  if (!values.orbital_key) {
    throw std::invalid_argument(
        "qmcpackc: an orbital file is asked for and the request carries no "
        "orbital key");
  }
  std::string path = values.orbital_file_template;
  replaceAll(path, "@RGPOT_ORBITAL_KEY@", std::to_string(*values.orbital_key));
  return path;
}

bool holdsQmcSection(const std::string &text) {
  std::size_t at = 0;
  while ((at = text.find("<qmc", at)) != std::string::npos) {
    const std::size_t next = at + 4;
    if (next >= text.size()) {
      return false;
    }
    const char c = text[next];
    if (c == '>' || c == '/' || c == ' ' || c == '\t' || c == '\n' ||
        c == '\r') {
      return true;
    }
    at = next;
  }
  return false;
}

namespace {

/// Where the value of the seed attribute of the first `<random>` element
/// sits in a text.
struct SeedSpan {
  std::size_t begin = 0;
  std::size_t end = 0;
};

bool isSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/// Whether `at` lies inside an XML comment `<!-- ... -->` of `text`.
bool inComment(const std::string &text, std::size_t at) {
  const std::size_t open = text.rfind("<!--", at);
  if (open == std::string::npos) {
    return false;
  }
  const std::size_t close = text.find("-->", open + 4);
  return close == std::string::npos || close + 3 > at;
}

std::optional<SeedSpan> seedSpan(const std::string &text) {
  std::size_t at = 0;
  while ((at = text.find("<random", at)) != std::string::npos) {
    const std::size_t after = at + 7;
    const bool commented = inComment(text, at);
    at = after;
    // A comment that names the element is not the element.
    if (commented) {
      continue;
    }
    if (after >= text.size() ||
        !(isSpace(text[after]) || text[after] == '/' || text[after] == '>')) {
      continue;
    }
    const std::size_t tag_end = text.find('>', after);
    if (tag_end == std::string::npos) {
      return std::nullopt;
    }
    std::size_t pos = after;
    while ((pos = text.find("seed", pos)) != std::string::npos &&
           pos < tag_end) {
      std::size_t cursor = pos + 4;
      const bool starts_word = isSpace(text[pos - 1]);
      pos = cursor;
      while (cursor < tag_end && isSpace(text[cursor])) {
        ++cursor;
      }
      if (!starts_word || cursor >= tag_end || text[cursor] != '=') {
        continue;
      }
      ++cursor;
      while (cursor < tag_end && isSpace(text[cursor])) {
        ++cursor;
      }
      if (cursor >= tag_end || (text[cursor] != '"' && text[cursor] != '\'')) {
        continue;
      }
      const char quote = text[cursor];
      const std::size_t close = text.find(quote, cursor + 1);
      if (close == std::string::npos || close > tag_end) {
        continue;
      }
      return SeedSpan{cursor + 1, close};
    }
    // The first <random> element decides.
    return std::nullopt;
  }
  return std::nullopt;
}

std::optional<long long> seedValue(const std::string &text,
                                   const SeedSpan &span) {
  const std::string value = text.substr(span.begin, span.end - span.begin);
  char *end = nullptr;
  errno = 0;
  const long long seed = std::strtoll(value.c_str(), &end, 10);
  if (value.empty() || end == value.c_str() || errno == ERANGE) {
    return std::nullopt;
  }
  while (*end != '\0' && isSpace(*end)) {
    ++end;
  }
  if (*end != '\0') {
    return std::nullopt;
  }
  return seed;
}

} // namespace

std::optional<long long> randomSeed(const std::string &text) {
  const auto span = seedSpan(text);
  return span ? seedValue(text, *span) : std::nullopt;
}

std::string repeatabilityWarning(const std::string &system_template) {
  const auto seed = randomSeed(system_template);
  if (seed && *seed >= 0) {
    return {};
  }
  return std::string("qmcpackc: the system template has ") +
         (seed ? "a negative seed in its <random> element"
               : "no <random seed=\"...\"/> element") +
         ", so QMCPACK seeds from the clock: a repeated run and a reopened "
         "system give other samples";
}

std::string withSeedOffset(const std::string &input, std::size_t offset) {
  const auto span = seedSpan(input);
  if (!span) {
    return input;
  }
  const auto seed = seedValue(input, *span);
  if (!seed || *seed < 0) {
    return input;
  }
  if (offset > static_cast<std::size_t>(std::numeric_limits<long long>::max()) ||
      *seed > std::numeric_limits<long long>::max() -
                  static_cast<long long>(offset)) {
    throw std::invalid_argument(
        "qmcpackc: the random seed plus the section offset overflows");
  }
  std::string out = input;
  out.replace(span->begin, span->end - span->begin,
              std::to_string(*seed + static_cast<long long>(offset)));
  return out;
}

std::string renderSystem(const std::string &system_template,
                         const SystemValues &values, std::size_t n_atoms,
                         const double *pos_bohr, const int *atomic_numbers,
                         const double *box_bohr) {
  if (!holds(system_template, "@RGPOT_POSITIONS@")) {
    throw std::invalid_argument(
        "qmcpackc: the system template holds no @RGPOT_POSITIONS@ token");
  }
  if (holdsQmcSection(system_template)) {
    throw std::invalid_argument(
        "qmcpackc: the system template holds a <qmc> element; sampling "
        "sections belong in the section template");
  }
  std::string deck = system_template;

  std::string positions;
  std::string ids;
  for (std::size_t i = 0; i < n_atoms; ++i) {
    const char *symbol = elementSymbol(atomic_numbers[i]);
    if (symbol == nullptr) {
      throw std::invalid_argument("qmcpackc: atomic number " +
                                  std::to_string(atomic_numbers[i]) +
                                  " has no element symbol");
    }
    if (i != 0) {
      positions += '\n';
      ids += ' ';
    }
    ids += symbol;
    positions += realText(pos_bohr[3 * i]) + ' ' +
                 realText(pos_bohr[3 * i + 1]) + ' ' +
                 realText(pos_bohr[3 * i + 2]);
  }
  // The orbital file is expanded first: its template holds the key token.
  if (holds(deck, "@RGPOT_ORBITAL_FILE@")) {
    replaceAll(deck, "@RGPOT_ORBITAL_FILE@", orbitalFile(values));
  }
  if (holds(deck, "@RGPOT_ORBITAL_KEY@")) {
    if (!values.orbital_key) {
      unset("system", "@RGPOT_ORBITAL_KEY@", "the orbital key of the request");
    }
    replaceAll(deck, "@RGPOT_ORBITAL_KEY@",
               std::to_string(*values.orbital_key));
  }
  if (holds(deck, "@RGPOT_LATTICE@")) {
    if (box_bohr == nullptr) {
      unset("system", "@RGPOT_LATTICE@", "the box");
    }
    std::string lattice;
    for (int r = 0; r < 3; ++r) {
      lattice += (r == 0 ? "" : "\n");
      lattice += realText(box_bohr[3 * r]) + ' ' +
                 realText(box_bohr[3 * r + 1]) + ' ' +
                 realText(box_bohr[3 * r + 2]);
    }
    replaceAll(deck, "@RGPOT_LATTICE@", lattice);
  }
  replaceAll(deck, "@RGPOT_NATOMS@", std::to_string(n_atoms));
  replaceAll(deck, "@RGPOT_IONIDS@", ids);
  replaceAll(deck, "@RGPOT_POSITIONS@", positions);
  refuseUnknownToken(deck, "system");
  return deck;
}

std::string renderSection(const std::string &section_template,
                          const SectionValues &values) {
  if (!holdsQmcSection(section_template)) {
    throw std::invalid_argument(
        "qmcpackc: the section template holds no <qmc> element");
  }
  std::string section = section_template;
  if (holds(section, "@RGPOT_WALKERS@")) {
    if (values.walkers == 0) {
      unset("section", "@RGPOT_WALKERS@", "walkers");
    }
    replaceAll(section, "@RGPOT_WALKERS@", std::to_string(values.walkers));
  }
  if (holds(section, "@RGPOT_TIMESTEP@")) {
    if (!(values.time_step > 0.0)) {
      unset("section", "@RGPOT_TIMESTEP@", "timeStep");
    }
    replaceAll(section, "@RGPOT_TIMESTEP@", realText(values.time_step));
  }
  if (holds(section, "@RGPOT_BLOCKS@")) {
    if (values.blocks == 0) {
      unset("section", "@RGPOT_BLOCKS@", "blocksPerSection");
    }
    replaceAll(section, "@RGPOT_BLOCKS@", std::to_string(values.blocks));
  }
  if (holds(section, "@RGPOT_STEPS@")) {
    if (values.steps == 0) {
      unset("section", "@RGPOT_STEPS@", "stepsPerBlock");
    }
    replaceAll(section, "@RGPOT_STEPS@", std::to_string(values.steps));
  }
  if (holds(section, "@RGPOT_TARGET_UNCERTAINTY@")) {
    if (!(values.target_uncertainty > 0.0)) {
      unset("section", "@RGPOT_TARGET_UNCERTAINTY@",
            "targetEnergyUncertainty");
    }
    replaceAll(section, "@RGPOT_TARGET_UNCERTAINTY@",
               realText(values.target_uncertainty));
  }
  replaceAll(section, "@RGPOT_METHOD@", values.method);
  replaceAll(section, "@RGPOT_SECTION@", std::to_string(values.section));
  // Validate optional warmup markers before checking for unknown tokens.
  (void)resolveWarmupSection(section, true);
  (void)resolveWarmupSection(section, false);
  // Temporarily remove known warmup tokens so refuseUnknownToken checks only
  // unexpected @RGPOT_...@ tokens.
  std::string probe = section;
  replaceAll(probe, "<!-- @RGPOT_WARMUP_BEGIN@ -->", "");
  replaceAll(probe, "<!-- @RGPOT_WARMUP_END@ -->", "");
  refuseUnknownToken(probe, "section");
  return section;
}

std::string resolveWarmupSection(const std::string &section_xml,
                                 bool keep_warmup) {
  static const std::string kBegin = "<!-- @RGPOT_WARMUP_BEGIN@ -->";
  static const std::string kEnd = "<!-- @RGPOT_WARMUP_END@ -->";
  std::string out = section_xml;
  std::size_t cursor = 0;
  for (;;) {
    const std::size_t b = out.find(kBegin, cursor);
    const std::size_t e = out.find(kEnd, cursor);
    if (b == std::string::npos && e == std::string::npos) {
      break;
    }
    if (b == std::string::npos || e == std::string::npos || e < b) {
      throw std::invalid_argument(
          "qmcpackc: mismatched @RGPOT_WARMUP_BEGIN@ / @RGPOT_WARMUP_END@ "
          "markers in the section template");
    }
    const std::size_t next_b = out.find(kBegin, b + kBegin.size());
    if (next_b != std::string::npos && next_b < e) {
      throw std::invalid_argument(
          "qmcpackc: nested @RGPOT_WARMUP_BEGIN@ marker in the section "
          "template");
    }
    if (keep_warmup) {
      out.erase(e, kEnd.size());
      out.erase(b, kBegin.size());
      cursor = e - kBegin.size();
    } else {
      out.erase(b, (e + kEnd.size()) - b);
      cursor = b;
    }
  }
  if (!holdsQmcSection(out)) {
    throw std::invalid_argument(
        "qmcpackc: stripping the warmup block leaves no <qmc> element in the "
        "section template");
  }
  return out;
}

std::string composeInput(const std::string &system_deck,
                         const std::string &section_xml) {
  const auto close = system_deck.rfind("</simulation>");
  if (close == std::string::npos) {
    throw std::invalid_argument(
        "qmcpackc: the system template has no closing </simulation> tag");
  }
  std::string input = system_deck.substr(0, close);
  input += section_xml;
  if (section_xml.empty() || section_xml.back() != '\n') {
    input += '\n';
  }
  input += system_deck.substr(close);
  return input;
}

std::string renderArgument(const std::string &argument,
                           const std::string &input,
                           const std::string &workdir) {
  std::string out = argument;
  replaceAll(out, "@RGPOT_INPUT@", input);
  replaceAll(out, "@RGPOT_WORKDIR@", workdir);
  return out;
}

std::string fileTail(const std::string &path, std::size_t max_bytes) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return "(" + path + " could not be read)";
  }
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  if (size <= 0) {
    return "(empty)";
  }
  const std::streamoff keep =
      size < static_cast<std::streamoff>(max_bytes)
          ? size
          : static_cast<std::streamoff>(max_bytes);
  in.seekg(size - keep, std::ios::beg);
  std::string tail(static_cast<std::size_t>(keep), '\0');
  in.read(tail.data(), keep);
  tail.resize(static_cast<std::size_t>(in.gcount()));
  if (keep < size) {
    const auto cut = tail.find('\n');
    if (cut != std::string::npos && cut + 1 < tail.size()) {
      tail.erase(0, cut + 1);
    }
  }
  while (!tail.empty() && (tail.back() == '\n' || tail.back() == '\r')) {
    tail.pop_back();
  }
  return tail.empty() ? "(empty)" : tail;
}

std::string readFile(const std::string &path, const char *what) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error(std::string("qmcpackc: cannot read ") + what +
                             " '" + path + "'");
  }
  std::ostringstream all;
  all << in.rdbuf();
  return all.str();
}

double energyUnitInHartree(const std::string &unit) {
  const std::string name = lowered(unit);
  if (name == "hartree" || name == "ha" || name == "eh") {
    return 1.0;
  }
  if (name == "ev") {
    return 1.0 / kHartreeInEv;
  }
  if (name == "ry" || name == "rydberg") {
    return 0.5;
  }
  if (name == "kj/mol") {
    return 1.0 / 2625.4996394799;
  }
  if (name == "kcal/mol") {
    return 1.0 / 627.5094740631;
  }
  throw std::invalid_argument("qmcpackc: unknown energy unit '" + unit + "'");
}

double lengthUnitInBohr(const std::string &unit) {
  const std::string name = lowered(unit);
  if (name == "bohr" || name == "a0" || name == "au") {
    return 1.0;
  }
  if (name == "angstrom" || name == "a" || name == "ang") {
    return 1.0 / kBohrInAngstrom;
  }
  if (name == "nm") {
    return 10.0 / kBohrInAngstrom;
  }
  throw std::invalid_argument("qmcpackc: unknown length unit '" + unit + "'");
}

} // namespace qmcpackc

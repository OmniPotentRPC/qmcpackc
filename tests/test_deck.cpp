// MIT License
// Copyright (c) 2026 qmcpackc developers
//
// The text handed to QMCPACK: the system part, a section, the composed
// input of the process arm, the command line and the unit names.

#include "deck.hpp"
#include "test_util.hpp"

#include <cstddef>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace qmc = qmcpackc;

namespace {

bool contains(const std::string &text, const std::string &needle) {
  return text.find(needle) != std::string::npos;
}

std::vector<double> numbersBetween(const std::string &text, const char *open,
                                   const char *close) {
  const auto from = text.find(open) + std::string(open).size();
  std::istringstream in(text.substr(from, text.find(close) - from));
  std::vector<double> out;
  double v = 0.0;
  while (in >> v) {
    out.push_back(v);
  }
  return out;
}

// The system part carries the geometry in bohr and the orbital file.
void testSystem() {
  const std::string system_template =
      "<simulation atoms=\"@RGPOT_NATOMS@\">\n"
      "<qmcsystem>\n"
      "<lattice>\n@RGPOT_LATTICE@\n</lattice>\n"
      "<ionid>@RGPOT_IONIDS@</ionid>\n"
      "<position>\n@RGPOT_POSITIONS@\n</position>\n"
      "<orbitals href=\"@RGPOT_ORBITAL_FILE@\" key=\"@RGPOT_ORBITAL_KEY@\"/>\n"
      "</qmcsystem>\n"
      "</simulation>\n";
  const double pos[6] = {0.0, 0.0, 0.0, 1.0, 2.0, -0.5};
  const int numbers[2] = {8, 1};
  const double box[9] = {10.0, 0, 0, 0, 12.0, 0, 0, 0, 14.0};
  qmc::SystemValues values;
  values.orbital_key = 7;
  values.orbital_file_template = "/orbitals/image-@RGPOT_ORBITAL_KEY@.h5";

  const std::string deck =
      qmc::renderSystem(system_template, values, 2, pos, numbers, box);
  CHECK(!contains(deck, "@RGPOT_"));
  CHECK(contains(deck, "atoms=\"2\""));
  CHECK(contains(deck, "<ionid>O H</ionid>"));
  CHECK(contains(deck, "href=\"/orbitals/image-7.h5\" key=\"7\""));
  CHECK(contains(deck, "<position>\n0 0 0\n1 2 -0.5\n</position>"));

  const auto written = numbersBetween(deck, "<position>", "</position>");
  CHECK(written.size() == 6);
  for (std::size_t k = 0; k < 6 && k < written.size(); ++k) {
    CHECK(written[k] == pos[k]);
  }
  const auto lattice = numbersBetween(deck, "<lattice>", "</lattice>");
  CHECK(lattice.size() == 9);
  if (lattice.size() == 9) {
    CHECK(lattice[0] == 10.0);
    CHECK(lattice[4] == 12.0);
    CHECK(lattice[8] == 14.0);
  }

  // A coordinate that needs seventeen digits reads back as the same double.
  const double awkward[3] = {0.1 + 0.2, 1.0 / 3.0, -2.0e-17};
  const int one[1] = {1};
  const std::string exact = qmc::renderSystem(
      "<simulation><p>@RGPOT_POSITIONS@</p></simulation>", values, 1, awkward,
      one, nullptr);
  const auto back = numbersBetween(exact, "<p>", "</p>");
  CHECK(back.size() == 3);
  for (std::size_t k = 0; k < 3 && k < back.size(); ++k) {
    CHECK(back[k] == awkward[k]);
  }

  const auto refused = [&](const std::string &text,
                           const qmc::SystemValues &v, const char *why) {
    CHECK_THROWS(std::invalid_argument,
                 qmc::renderSystem(text, v, 2, pos, numbers, box), why);
  };
  refused("<position/>", values, "no @RGPOT_POSITIONS@");
  refused("@RGPOT_POSITIONS@ @RGPOT_WALKERS@", values,
          "unknown token @RGPOT_WALKERS@");
  refused("@RGPOT_POSITIONS@ <qmc method=\"dmc\"/>", values,
          "holds a <qmc> element");
  qmc::SystemValues bare;
  refused("@RGPOT_POSITIONS@ @RGPOT_ORBITAL_KEY@", bare, "orbital key");
  refused("@RGPOT_POSITIONS@ @RGPOT_ORBITAL_FILE@", bare,
          "orbitalFileTemplate is not set");
  qmc::SystemValues keyless = values;
  keyless.orbital_key.reset();
  refused("@RGPOT_POSITIONS@ @RGPOT_ORBITAL_FILE@", keyless,
          "carries no orbital key");
  const int unknown[2] = {8, 0};
  CHECK_THROWS(
      std::invalid_argument,
      qmc::renderSystem("@RGPOT_POSITIONS@", values, 2, pos, unknown, box),
      "atomic number 0");
  CHECK_THROWS(std::invalid_argument,
               qmc::renderSystem("@RGPOT_POSITIONS@ @RGPOT_LATTICE@", values,
                                 2, pos, numbers, nullptr),
               "the box");

  CHECK(qmc::holdsQmcSection("<qmc method=\"vmc\">"));
  CHECK(qmc::holdsQmcSection("a\n<qmc>\n"));
  CHECK(qmc::holdsQmcSection("<qmc/>"));
  CHECK(!qmc::holdsQmcSection("<qmcsystem><wavefunction/></qmcsystem>"));
  CHECK(!qmc::holdsQmcSection("<qmc"));
  CHECK(std::string(qmc::elementSymbol(1)) == "H");
  CHECK(std::string(qmc::elementSymbol(118)) == "Og");
  CHECK(qmc::elementSymbol(0) == nullptr);
  CHECK(qmc::elementSymbol(119) == nullptr);
}

// A section carries the run values and its index.
// The seed of a system input, its absence, and the offset of a section.
void testSeed() {
  const std::string seeded =
      "<simulation>\n  <random seed=\"17\"/>\n</simulation>\n";
  CHECK(qmc::randomSeed(seeded) == 17);
  CHECK(qmc::repeatabilityWarning(seeded).empty());
  CHECK(qmc::randomSeed("<random parallel=\"true\" seed = '5' />") == 5);
  CHECK(qmc::randomSeed("<random\n  seed=\"0\"/>") == 0);

  // No element, no attribute, a word that only ends in seed, no number.
  CHECK(!qmc::randomSeed("<simulation/>"));
  CHECK(!qmc::randomSeed("<random/>"));
  CHECK(!qmc::randomSeed("<random reseed=\"3\"/>"));
  CHECK(!qmc::randomSeed("<random seed=\"abc\"/>"));
  CHECK(!qmc::randomSeed("<randomize seed=\"3\"/>"));
  CHECK(qmc::repeatabilityWarning("<simulation/>").find("no <random seed") !=
        std::string::npos);
  // A negative seed is QMCPACK's request for the clock.
  CHECK(qmc::randomSeed("<random seed=\"-1\"/>") == -1);
  CHECK(qmc::repeatabilityWarning("<random seed=\"-1\"/>").find("negative") !=
        std::string::npos);

  CHECK(qmc::withSeedOffset(seeded, 3) ==
        "<simulation>\n  <random seed=\"20\"/>\n</simulation>\n");
  CHECK(qmc::withSeedOffset(seeded, 0) == seeded);

  // A comment that names the element before the element itself, as the
  // helium example's header does, is not the element.
  const std::string commented =
      "<!-- a <random> element fixes the seed -->\n"
      "<simulation>\n  <random seed=\"71\"/>\n</simulation>\n";
  CHECK(qmc::randomSeed(commented) == 71);
  CHECK(qmc::repeatabilityWarning(commented).empty());
  CHECK(qmc::withSeedOffset(commented, 2) ==
        "<!-- a <random> element fixes the seed -->\n"
        "<simulation>\n  <random seed=\"73\"/>\n</simulation>\n");
  // An element commented out is not the element either.
  CHECK(!qmc::randomSeed("<!-- <random seed=\"9\"/> -->\n<simulation/>"));
  CHECK(qmc::randomSeed("<!-- <random seed=\"9\"/> --><random seed=\"4\"/>") ==
        4);
  CHECK(qmc::withSeedOffset("<simulation/>", 3) == "<simulation/>");
  CHECK(qmc::withSeedOffset("<random seed=\"-1\"/>", 3) ==
        "<random seed=\"-1\"/>");

  // A seed out of range is no seed, and an offset that leaves the range is
  // refused.
  CHECK(!qmc::randomSeed("<random seed=\"9223372036854775808\"/>"));
  const std::string largest = "<random seed=\"9223372036854775807\"/>";
  CHECK(qmc::withSeedOffset(largest, 0) == largest);
  CHECK_THROWS(std::invalid_argument, qmc::withSeedOffset(largest, 1),
               "overflows");
}

void testSection() {
  const std::string section_template =
      "<qmc method=\"@RGPOT_METHOD@\" move=\"pbyp\">\n"
      "  <!-- section @RGPOT_SECTION@ -->\n"
      "  <parameter name=\"walkers_per_rank\">@RGPOT_WALKERS@</parameter>\n"
      "  <parameter name=\"timestep\">@RGPOT_TIMESTEP@</parameter>\n"
      "  <parameter name=\"blocks\">@RGPOT_BLOCKS@</parameter>\n"
      "  <parameter name=\"steps\">@RGPOT_STEPS@</parameter>\n"
      "  <!-- target @RGPOT_TARGET_UNCERTAINTY@ -->\n"
      "</qmc>\n";
  qmc::SectionValues values;
  values.method = "dmc";
  values.walkers = 512;
  values.time_step = 0.005;
  values.target_uncertainty = 0.0002;
  values.blocks = 400;
  values.steps = 10;
  values.section = 3;
  const std::string section = qmc::renderSection(section_template, values);
  CHECK(!contains(section, "@RGPOT_"));
  CHECK(contains(section, "<qmc method=\"dmc\" move=\"pbyp\">"));
  CHECK(contains(section, "<!-- section 3 -->"));
  CHECK(contains(section, "\"walkers_per_rank\">512<"));
  CHECK(contains(section, "\"timestep\">0.005<"));
  CHECK(contains(section, "\"blocks\">400<"));
  CHECK(contains(section, "\"steps\">10<"));
  CHECK(contains(section, "<!-- target 0.0002 -->"));

  qmc::SectionValues bare;
  const auto refused = [&](const std::string &text, const char *why) {
    CHECK_THROWS(std::invalid_argument, qmc::renderSection(text, bare), why);
  };
  refused("<parameter/>", "no <qmc> element");
  refused("<qmc> @RGPOT_WALKERS@", "walkers is not set");
  refused("<qmc> @RGPOT_TIMESTEP@", "timeStep is not set");
  refused("<qmc> @RGPOT_BLOCKS@", "blocksPerSection is not set");
  refused("<qmc> @RGPOT_STEPS@", "stepsPerBlock is not set");
  refused("<qmc> @RGPOT_TARGET_UNCERTAINTY@",
          "targetEnergyUncertainty is not set");
  refused("<qmc> @RGPOT_POSITIONS@", "unknown token @RGPOT_POSITIONS@");
  CHECK(qmc::renderSection("<qmc method=\"@RGPOT_METHOD@\"/>", bare) ==
        "<qmc method=\"dmc\"/>");
}

// The process arm's input is the system part with the section before the
// closing tag.
void testCompose() {
  const std::string system = "<simulation>\n<project id=\"a\"/>\n</simulation>\n";
  CHECK(qmc::composeInput(system, "<qmc/>") ==
        "<simulation>\n<project id=\"a\"/>\n<qmc/>\n</simulation>\n");
  CHECK(qmc::composeInput(system, "<mcwalkerset/>\n<qmc/>\n") ==
        "<simulation>\n<project id=\"a\"/>\n<mcwalkerset/>\n<qmc/>\n"
        "</simulation>\n");
  CHECK_THROWS(std::invalid_argument, qmc::composeInput("<simulation>", "x"),
               "no closing </simulation>");

  CHECK(qmc::renderArgument("--in=@RGPOT_INPUT@", "deck.xml", "/run") ==
        "--in=deck.xml");
  CHECK(qmc::renderArgument("@RGPOT_WORKDIR@/log", "deck.xml", "/run") ==
        "/run/log");
  CHECK(qmc::renderArgument("-np", "deck.xml", "/run") == "-np");
}

// Unit names resolve without regard to case.
void testUnits() {
  CHECK(qmc::energyUnitInHartree("hartree") == 1.0);
  CHECK(qmc::energyUnitInHartree("Ha") == 1.0);
  CHECK_REL(1.0 / qmc::energyUnitInHartree("eV"), 27.211386245988, 1e-15);
  CHECK(qmc::energyUnitInHartree("Ry") == 0.5);
  CHECK_REL(1.0 / qmc::energyUnitInHartree("kJ/mol"), 2625.4996394799, 1e-15);
  CHECK_REL(1.0 / qmc::energyUnitInHartree("kcal/mol"), 627.5094740631,
            1e-15);
  CHECK(qmc::lengthUnitInBohr("bohr") == 1.0);
  CHECK_REL(1.0 / qmc::lengthUnitInBohr("angstrom"), 0.529177210903, 1e-15);
  CHECK_REL(1.0 / qmc::lengthUnitInBohr("A"), 0.529177210903, 1e-15);
  CHECK_REL(1.0 / qmc::lengthUnitInBohr("nm"), 0.0529177210903, 1e-14);
  CHECK_THROWS(std::invalid_argument, qmc::energyUnitInHartree("erg"),
               "unknown energy unit 'erg'");
  CHECK_THROWS(std::invalid_argument, qmc::lengthUnitInBohr("furlong"),
               "unknown length unit 'furlong'");

  CHECK(qmc::realText(0.005) == "0.005");
  CHECK(qmc::realText(1.4) == "1.4");
  CHECK(qmc::realText(-0.5) == "-0.5");
  CHECK(contains(qmc::fileTail("/nonexistent/qmcpackc/file", 100),
                 "could not be read"));
}

// Warmup blocks run on fresh starts and are stripped on walker continuation.
void testWarmupStrip() {
  const std::string tmpl =
      "<!-- @RGPOT_WARMUP_BEGIN@ -->\n"
      "<qmc method=\"vmc\" move=\"pbyp\"><parameter name=\"blocks\">10</parameter></qmc>\n"
      "<!-- @RGPOT_WARMUP_END@ -->\n"
      "<qmc method=\"@RGPOT_METHOD@\" move=\"pbyp\"><parameter name=\"blocks\">@RGPOT_BLOCKS@</parameter></qmc>\n";
  qmc::SectionValues values;
  values.method = "dmc";
  values.blocks = 40;
  const std::string rendered = qmc::renderSection(tmpl, values);
  const std::string fresh = qmc::resolveWarmupSection(rendered, true);
  CHECK(contains(fresh, "method=\"vmc\""));
  CHECK(contains(fresh, "method=\"dmc\""));
  CHECK(!contains(fresh, "@RGPOT_WARMUP"));
  const std::string cont = qmc::resolveWarmupSection(rendered, false);
  CHECK(!contains(cont, "method=\"vmc\""));
  CHECK(contains(cont, "method=\"dmc\""));
  CHECK(!contains(cont, "@RGPOT_WARMUP"));

  CHECK_THROWS(
      std::invalid_argument,
      qmc::resolveWarmupSection("<!-- @RGPOT_WARMUP_BEGIN@ --><qmc/>", false),
      "mismatched @RGPOT_WARMUP_BEGIN@");
  CHECK_THROWS(
      std::invalid_argument,
      qmc::resolveWarmupSection("<!-- @RGPOT_WARMUP_BEGIN@ --><qmc/><!-- @RGPOT_WARMUP_END@ -->", false),
      "leaves no <qmc> element");
}

} // namespace

int main() {
  testSystem();
  testSeed();
  testSection();
  testCompose();
  testUnits();
  testWarmupStrip();
  return testing::finish("deck");
}

// MIT License
// Copyright (c) 2026 qmcpackc developers
#pragma once

/**
 * @file deck.hpp
 * @brief The text handed to QMCPACK: the system part of an input for one
 * geometry, one sampling section, and the command line of the process arm.
 *
 * Pure functions on strings. Lengths are bohr, QMCPACK's unit; the caller
 * converts before rendering. Numbers are written in the C locale.
 */

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace qmcpackc {

/// CODATA 2018 values, the ones the sibling engines use.
inline constexpr double kBohrInAngstrom = 0.529177210903;
inline constexpr double kHartreeInEv = 27.211386245988;

/// What the system template can ask for besides the geometry.
struct SystemValues {
  std::optional<std::int64_t> orbital_key;
  /// Path with `@RGPOT_ORBITAL_KEY@`; empty: not set.
  std::string orbital_file_template;
};

/// What the section template can ask for.
struct SectionValues {
  std::string method = "dmc";
  std::uint32_t walkers = 0;       ///< 0: not set.
  double time_step = 0.0;          ///< 0: not set.
  double target_uncertainty = 0.0; ///< 0: not set.
  std::uint32_t blocks = 0;        ///< 0: not set.
  std::uint32_t steps = 0;         ///< 0: not set.
  std::size_t section = 0;         ///< Index of the section for the geometry.
};

/// The orbital file @p values selects: orbital_file_template with every
/// `@RGPOT_ORBITAL_KEY@` replaced by the key. Throws std::invalid_argument
/// when the template or the key is not set.
std::string orbitalFile(const SystemValues &values);

/// The system part of the input for one geometry. The template must hold
/// `@RGPOT_POSITIONS@` and no `<qmc>` element. Throws std::invalid_argument
/// for a template that breaks either rule, for a token whose value is not
/// set, for an `@RGPOT_...@` token this function does not know, and for an
/// atomic number without a symbol. @p box_bohr may be null.
std::string renderSystem(const std::string &system_template,
                         const SystemValues &values, std::size_t n_atoms,
                         const double *pos_bohr, const int *atomic_numbers,
                         const double *box_bohr);

/// One sampling section. The template must hold a `<qmc>` element. Throws
/// std::invalid_argument for a template without one, for a token whose
/// value is not set, for mismatched warmup markers and for an unknown
/// `@RGPOT_...@` token.
std::string renderSection(const std::string &section_template,
                          const SectionValues &values);

/// Resolve optional `<!-- @RGPOT_WARMUP_BEGIN@ -->` ...
/// `<!-- @RGPOT_WARMUP_END@ -->` markers inside a rendered section XML.
/// When @p keep_warmup is true (fresh walker start), the comment delimiters
/// are removed and the enclosed warmup `<qmc>` block is kept; when false
/// (continued walker checkpoint), the enclosed warmup block is stripped so
/// continued walkers enter the production `<qmc>` section directly. Throws
/// std::invalid_argument on unmatched or inverted markers or if stripping
/// leaves no `<qmc>` element.
std::string resolveWarmupSection(const std::string &section_xml,
                                 bool keep_warmup);

/// A complete input: @p section_xml placed before the closing
/// `</simulation>` of @p system_deck. Throws std::invalid_argument when the
/// system deck has no closing tag.
std::string composeInput(const std::string &system_deck,
                         const std::string &section_xml);

/// True when @p text holds a `<qmc>` element (`<qmcsystem>` is not one).
bool holdsQmcSection(const std::string &text);

/// The seed of the first `<random seed="...">` element of @p text; none
/// when there is no such element, it has no seed attribute or the value is
/// not an integer.
std::optional<long long> randomSeed(const std::string &text);

/// Why a run of @p system_template does not repeat, or empty when it does.
/// QMCPACK seeds its generators from the clock when the input has no
/// `<random>` element or the seed is negative.
std::string repeatabilityWarning(const std::string &system_template);

/// @p input with the seed of its `<random>` element raised by @p offset.
/// Text without the element, and a negative seed, come back unchanged.
std::string withSeedOffset(const std::string &input, std::size_t offset);

/// One argument of the command with `@RGPOT_INPUT@` and `@RGPOT_WORKDIR@`
/// replaced.
std::string renderArgument(const std::string &argument,
                           const std::string &input,
                           const std::string &workdir);

/// The last @p max_bytes bytes of @p path, cut at a line start where one
/// exists. A file that cannot be read gives a note saying so; this never
/// throws.
std::string fileTail(const std::string &path, std::size_t max_bytes);

/// The contents of @p path. Throws std::runtime_error naming @p what when
/// the file cannot be read.
std::string readFile(const std::string &path, const char *what);

/// Hartree per @p unit (hartree, Ha, Eh, eV, Ry, rydberg, kJ/mol,
/// kcal/mol; case does not matter). Throws std::invalid_argument for
/// another name.
double energyUnitInHartree(const std::string &unit);

/// Bohr per @p unit (bohr, a0, au, angstrom, A, Ang, nm). Throws
/// std::invalid_argument for another name.
double lengthUnitInBohr(const std::string &unit);

/// Element symbol of atomic number @p z, or null outside 1 to 118.
const char *elementSymbol(int z);

/// The shortest of 15 and 17 significant digits that reads back as @p value.
std::string realText(double value);

} // namespace qmcpackc

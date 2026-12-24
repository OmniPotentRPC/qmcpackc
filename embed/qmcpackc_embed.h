/* In-process QMCPACK for qmcpackc.
 *
 * One process holds at most one open system at a time: QMCPACK keeps its
 * communicator, device manager, timers and output streams in globals. Output
 * files are written to the current directory, as the qmcpack program does.
 * A fatal error inside QMCPACK that it reports through APP_ABORT ends the
 * process; errors it throws come back as a non-zero return with a message.
 */
#ifndef QMCPACKC_EMBED_H
#define QMCPACKC_EMBED_H

#include <stddef.h>

#if defined(__GNUC__)
#define QMCPACKC_EMBED_API __attribute__((visibility("default")))
#else
#define QMCPACKC_EMBED_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** Initialize MPI when the host has not, the communicator and the device
 * manager. Idempotent. `log_path` receives QMCPACK's log; NULL or "" keeps
 * it on standard output. Returns 0 on success. */
QMCPACKC_EMBED_API int qmcpackc_embed_start(const char* log_path, char* err, size_t err_len);

/** Build the particle sets, wavefunction and Hamiltonian of the input at
 * `system_deck_path`. The input holds no <qmc/> section. Closes a system
 * that is open. Returns 0 on success. */
QMCPACKC_EMBED_API int qmcpackc_embed_open(const char* system_deck_path, char* err, size_t err_len);

/** Run one <qmc/> section, given as XML text, on the open system. Walkers
 * continue from the previous section. `scalar_path` receives the name of the
 * scalar.dat file the section wrote. Returns 0 on success. */
QMCPACKC_EMBED_API int qmcpackc_embed_run_section(const char* qmc_xml, char* scalar_path, size_t scalar_path_len, char* err,
                               size_t err_len);

/** Number of sections run on the open system; -1 when none is open. */
QMCPACKC_EMBED_API int qmcpackc_embed_sections_run(void);

/** Destroy the open system. The communicator and devices stay. */
QMCPACKC_EMBED_API void qmcpackc_embed_close(void);

/** Close the system and release the communicator. MPI is finalized only when
 * qmcpackc_embed_start initialized it. */
QMCPACKC_EMBED_API void qmcpackc_embed_stop(void);

#ifdef __cplusplus
}
#endif
#endif

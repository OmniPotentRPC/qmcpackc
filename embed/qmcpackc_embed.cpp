// In-process QMCPACK for qmcpackc: QMCMain kept alive between <qmc/> sections.
// Mirrors the start of QMCPACK's own main program (src/QMCApp/qmcapp.cpp).
#include "qmcpackc_embed.h"

#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "Configuration.h"
#include "DeviceManager.h"
#include "Message/Communicate.h"
#include "OhmmsData/Libxml2Doc.h"
#include "Platforms/Host/OutputManager.h"
#include "QMCApp/CommandLineOptions.h"
#include "QMCApp/QMCMain.h"
#include "QMCApp/setupQMCState.h"
#include "Utilities/qmc_common.h"

#ifdef HAVE_MPI
#include <mpi.h>
#include "mpi3/environment.hpp"
#endif

namespace
{
using namespace qmcplusplus;

bool started          = false;
bool mpi_started_here = false;
bool controller_owned   = false;
bool mpi_finalized_here = false;
bool devices_ready      = false;
int sections_run      = -1;
std::unique_ptr<QMCMain> qmc;

void put_error(char* err, size_t err_len, const std::string& what)
{
  if (err && err_len > 0)
    std::snprintf(err, err_len, "%s", what.c_str());
}

/// The scalar.dat files of project `title` in the current directory.
std::set<std::string> scalar_files(const std::string& title)
{
  std::set<std::string> found;
  const std::string head = title + ".s", tail = ".scalar.dat";
  for (const auto& entry : std::filesystem::directory_iterator("."))
  {
    const std::string name = entry.path().filename().string();
    if (name.size() > head.size() + tail.size() && name.compare(0, head.size(), head) == 0 &&
        name.compare(name.size() - tail.size(), tail.size(), tail) == 0)
      found.insert(name);
  }
  return found;
}

template<typename F>
int guarded(char* err, size_t err_len, F&& body)
{
  try
  {
    body();
    return 0;
  }
  catch (const std::exception& e)
  {
    put_error(err, err_len, e.what());
  }
  catch (...)
  {
    put_error(err, err_len, "unknown exception inside QMCPACK");
  }
  return 1;
}
} // namespace

extern "C" int qmcpackc_embed_start(const char* log_path, char* err, size_t err_len)
{
  if (started)
    return 0;
  const int rc = guarded(err, err_len, [&] {
#ifdef HAVE_MPI
    if (mpi_finalized_here)
      throw std::runtime_error(
          "qmcpackc_embed_start cannot run after it finalized MPI");
    int initialized = 0;
    MPI_Initialized(&initialized);
    if (!initialized)
    {
      int provided = 0;
      const int mpi_rc =
          MPI_Init_thread(nullptr, nullptr, MPI_THREAD_FUNNELED, &provided);
      if (mpi_rc != MPI_SUCCESS)
        throw std::runtime_error("MPI_Init_thread failed");
      mpi_started_here = true;
    }
    // Communicate owns its communicator: hand it a duplicate of the world.
    boost::mpi3::communicator world(boost::mpi3::environment::get_world_instance());
    OHMMS::Controller = std::make_unique<Communicate>(std::move(world));
    controller_owned = true;
#else
    OHMMS::Controller = std::make_unique<Communicate>();
    controller_owned = true;
#endif
    CommandLineOptions options;
    setupQMCState(options, *OHMMS::Controller, qmc_common);
    if (!devices_ready)
    {
      Communicate node_comm{OHMMS::Controller->createNodeComm()};
      DeviceManager::initializeGlobalDeviceManager(node_comm.rank(), node_comm.size());
      devices_ready = true;
    }
    if (OHMMS::Controller->rank() != 0)
      outputManager.shutOff();
    else if (log_path && log_path[0] != '\0')
    {
      infoSummary.redirectToFile(log_path);
      infoLog.redirectToSameStream(infoSummary);
      infoError.redirectToSameStream(infoSummary);
    }
    started = true;
  });
  if (rc != 0 && controller_owned)
  {
    OHMMS::Controller.reset();
    controller_owned = false;
  }
  return rc;
}

extern "C" void qmcpackc_embed_close(void)
{
  qmc.reset();
  sections_run = -1;
}

extern "C" int qmcpackc_embed_open(const char* system_deck_path, char* err, size_t err_len)
{
  if (!started)
  {
    put_error(err, err_len, "qmcpackc_embed_open before qmcpackc_embed_start");
    return 1;
  }
  qmcpackc_embed_close();
  const int rc = guarded(err, err_len, [&] {
    if (system_deck_path == nullptr)
      throw std::runtime_error("system deck path is null");
    qmc = std::make_unique<QMCMain>(*OHMMS::Controller);
    if (!qmc->parse(system_deck_path))
      throw std::runtime_error(std::string("cannot parse ") + system_deck_path);
    if (!qmc->execute())
      throw std::runtime_error("QMCMain::execute failed on the system input");
    sections_run = 0;
  });
  if (rc != 0)
    qmcpackc_embed_close();
  return rc;
}

extern "C" int qmcpackc_embed_run_section(const char* qmc_xml, char* scalar_path, size_t scalar_path_len, char* err,
                                          size_t err_len)
{
  if (!qmc)
  {
    put_error(err, err_len, "qmcpackc_embed_run_section without an open system");
    return 1;
  }
  return guarded(err, err_len, [&] {
    if (qmc_xml == nullptr)
      throw std::runtime_error("the <qmc/> section is null");
    const std::string title = qmc->getTitle();
    const auto before       = scalar_files(title);
    Libxml2Document doc;
    if (!doc.parseFromString(qmc_xml))
      throw std::runtime_error("the <qmc/> section is not well-formed XML");
    if (!qmc->executeFurtherQMCSection(doc.getRoot()))
      throw std::runtime_error("QMCPACK did not execute the section");
    ++sections_run;
    std::string written;
    for (const auto& name : scalar_files(title))
      if (before.count(name) == 0)
        written = name;
    if (written.empty())
      throw std::runtime_error("the section wrote no new scalar.dat for project " + title);
    if (scalar_path && scalar_path_len > 0)
    {
      const int nw =
          std::snprintf(scalar_path, scalar_path_len, "%s", written.c_str());
      if (nw < 0 || static_cast<size_t>(nw) >= scalar_path_len)
        throw std::runtime_error("scalar path buffer is too small");
    }
  });
}

extern "C" int qmcpackc_embed_sections_run(void) { return sections_run; }

extern "C" void qmcpackc_embed_stop(void)
{
  qmcpackc_embed_close();
  if (controller_owned)
  {
    OHMMS::Controller.reset();
    controller_owned = false;
  }
#ifdef HAVE_MPI
  if (mpi_started_here)
  {
    MPI_Finalize();
    mpi_started_here = false;
    mpi_finalized_here = true;
  }
#endif
  started = false;
}

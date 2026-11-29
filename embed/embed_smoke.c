/* Opens a system input, runs the same <qmc/> section N times in one process,
 * and prints the scalar file of each. With SECTION_B, runs that section once
 * on the same system; with SYSTEM_B, then opens it and runs SECTION once.
 * Usage: embed_smoke SYSTEM.xml SECTION.xml [N [SECTION_B.xml [SYSTEM_B.xml]]] */
#include "qmcpackc_embed.h"

#include <stdio.h>
#include <stdlib.h>

static char* slurp(const char* path)
{
  FILE* f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char* buf = malloc((size_t)n + 1);
  if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n)
  {
    free(buf);
    buf = NULL;
  }
  if (buf)
    buf[n] = '\0';
  fclose(f);
  return buf;
}

int main(int argc, char** argv)
{
  if (argc < 3)
  {
    fprintf(stderr, "usage: %s SYSTEM.xml SECTION.xml [N [SECTION_B.xml [SYSTEM_B.xml]]]\n", argv[0]);
    return 2;
  }
  const int n   = argc > 3 ? atoi(argv[3]) : 2;
  char* section = slurp(argv[2]);
  char err[1024] = "", scalar[512] = "";
  if (!section)
  {
    fprintf(stderr, "cannot read %s\n", argv[2]);
    return 2;
  }
  if (qmcpackc_embed_start("embed_smoke.qmc.log", err, sizeof err) != 0 ||
      qmcpackc_embed_open(argv[1], err, sizeof err) != 0)
  {
    fprintf(stderr, "EMBED_ERROR %s\n", err);
    return 1;
  }
  for (int i = 0; i < n; ++i)
  {
    if (qmcpackc_embed_run_section(section, scalar, sizeof scalar, err, sizeof err) != 0)
    {
      fprintf(stderr, "EMBED_ERROR section %d: %s\n", i, err);
      return 1;
    }
    printf("EMBED_SECTION %d %s sections_run=%d\n", i, scalar, qmcpackc_embed_sections_run());
  }
  if (argc > 4)
  {
    char* section_b = slurp(argv[4]);
    if (!section_b || qmcpackc_embed_run_section(section_b, scalar, sizeof scalar, err, sizeof err) != 0)
    {
      fprintf(stderr, "EMBED_ERROR section B: %s\n", section_b ? err : "cannot read it");
      return 1;
    }
    printf("EMBED_SECTION_B %s sections_run=%d\n", scalar, qmcpackc_embed_sections_run());
    free(section_b);
  }
  if (argc > 5)
  {
    if (qmcpackc_embed_open(argv[5], err, sizeof err) != 0 ||
        qmcpackc_embed_run_section(section, scalar, sizeof scalar, err, sizeof err) != 0)
    {
      fprintf(stderr, "EMBED_ERROR system B: %s\n", err);
      return 1;
    }
    printf("EMBED_SYSTEM_B %s sections_run=%d\n", scalar, qmcpackc_embed_sections_run());
  }
  qmcpackc_embed_stop();
  free(section);
  printf("EMBED_SMOKE_OK\n");
  return 0;
}

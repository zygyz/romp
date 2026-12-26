#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern void probe(const char *site, int size, int rank);
#define SAMPLE(site) probe(site, omp_get_num_threads(), omp_get_thread_num())

static void recursiveTaskloop(void) {
  int done = 0;
#pragma omp parallel
#pragma omp single
  {
    // Exceed LLVM's threshold for generating tasks recursively on helpers.
#pragma omp taskloop grainsize(1) shared(done)
    for (int i = 0; i < 1024; ++i) {
      SAMPLE("taskloop");
#pragma omp atomic update
      ++done;
    }
  }
  if (done != 1024) abort();
}

static void cancelGroup(void) {
  if (!omp_get_cancellation()) abort();
#pragma omp parallel
#pragma omp single
  {
#pragma omp taskgroup
    {
      for (int i = 0; i < 8; ++i) {
#pragma omp task
        {
#pragma omp cancel taskgroup
        }
      }
    }
    SAMPLE("after-cancel");
  }
}

static void hostTeams(void) {
#pragma omp teams num_teams(2) thread_limit(1)
  {}
  SAMPLE("after-league");
#pragma omp teams num_teams(2) thread_limit(2)
  {
#pragma omp parallel num_threads(2)
    { SAMPLE("nested-team"); }
  }
  SAMPLE("after-teams");
}

static void targetNowait(void) {
  int value = 0;
#pragma omp parallel
#pragma omp single
  {
#pragma omp target nowait map(tofrom : value)
    {
      SAMPLE("target-helper");
      ++value;
    }
#pragma omp taskwait
    SAMPLE("after-target");
  }
  if (value != 1) abort();
}

int main(int argc, char **argv) {
  if (argc != 2) return 2;
  if (!strcmp(argv[1], "taskloop")) recursiveTaskloop();
  else if (!strcmp(argv[1], "cancel")) cancelGroup();
  else if (!strcmp(argv[1], "teams")) hostTeams();
  else if (!strcmp(argv[1], "target")) targetNowait();
  else return 2;
  puts("completed");
}

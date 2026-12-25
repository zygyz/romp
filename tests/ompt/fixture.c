#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Calls into the tool synchronously, like an instrumented application access.
extern void probe(const char *site, int size, int rank);
#define SAMPLE(site) probe(site, omp_get_num_threads(), omp_get_thread_num())

static void nested(void) {
  for (int round = 0; round < 32; ++round) {
    SAMPLE("before");
#pragma omp parallel
    {
      SAMPLE("outer");
#pragma omp master
      {
#pragma omp parallel num_threads(2)
        {
          SAMPLE("active");
#pragma omp parallel if(0)
          {
            SAMPLE("serialized");
#pragma omp parallel if(0)
            { SAMPLE("serialized2"); }
            SAMPLE("restored_serialized");
          }
          SAMPLE("restored_active");
        }
        SAMPLE("restored_outer");
      }
    }
    SAMPLE("after");
  }
}

static void tasks(void) {
  int value = 0;
#pragma omp parallel
  {
#pragma omp single
    {
#pragma omp task depend(out : value) shared(value)
      {
        SAMPLE("producer");
        value = 41;
      }
#pragma omp task depend(in : value) shared(value)
      {
        SAMPLE("consumer");
        if (value != 41) abort();
      }
#pragma omp taskwait
      SAMPLE("waited");
#pragma omp task if(0) shared(value)
      {
        SAMPLE("undeferred");
        ++value;
      }
      SAMPLE("resumed");
#pragma omp taskloop grainsize(4)
      for (int i = 0; i < 32; ++i) {
        SAMPLE("taskloop");
      }
    }
  }
  if (value != 42) abort();
}

static void constructs(void) {
#pragma omp parallel
  {
    SAMPLE("before_barrier");
#pragma omp barrier
#pragma omp sections
    {
#pragma omp section
      { SAMPLE("section_a"); }
#pragma omp section
      { SAMPLE("section_b"); }
    }
#pragma omp single
    { SAMPLE("single"); }
  }
}

int main(int argc, char **argv) {
  if (argc != 2) return 2;
  SAMPLE("initial");
  const char *test = argv[1];
  if (!strcmp(test, "nested")) {
    nested();
  } else if (!strcmp(test, "tasks")) {
    tasks();
  } else if (!strcmp(test, "constructs")) {
    constructs();
  } else if (!strcmp(test, "static")) {
#pragma omp parallel for schedule(static)
    for (int i = 0; i < 32; ++i) SAMPLE("static");
  } else if (!strcmp(test, "dynamic1")) {
#pragma omp parallel for schedule(dynamic, 1)
    for (int i = 0; i < 32; ++i) SAMPLE("dynamic1");
  } else if (!strcmp(test, "dynamic4")) {
#pragma omp parallel for schedule(dynamic, 4)
    for (int i = 0; i < 32; ++i) SAMPLE("dynamic4");
  } else if (!strcmp(test, "guided")) {
#pragma omp parallel for schedule(guided, 1)
    for (int i = 0; i < 32; ++i) SAMPLE("guided");
  } else if (!strcmp(test, "auto")) {
#pragma omp parallel for schedule(auto)
    for (int i = 0; i < 32; ++i) SAMPLE("auto");
  } else {
    return 2;
  }
  SAMPLE("final");
  puts("completed");
}

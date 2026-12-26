#include <omp.h>
#include <stdio.h>
#include <stdlib.h>

extern void probe(const char *site, int size, int rank);
#define SAMPLE(site) probe(site, omp_get_num_threads(), omp_get_thread_num())

int main(int argc, char **argv) {
  if (argc != 2) return 2;
  int count = atoi(argv[1]);
  if (count <= 0) return 2;
  int value = 0, finished = 0;
  SAMPLE("initial");
#pragma omp parallel
  {
#pragma omp single
    {
      // Nested children may outlive the execution of their creator.
#pragma omp task
      {
        SAMPLE("parent");
#pragma omp task
        { SAMPLE("child"); }
      }
#pragma omp task untied
      {
        SAMPLE("untied");
#pragma omp taskyield
        SAMPLE("resumed");
      }
#pragma omp task if(0) mergeable
      { SAMPLE("undeferred"); }
      omp_event_handle_t event;
#pragma omp task detach(event)
      {
        SAMPLE("detachable");
        omp_fulfill_event(event);
        SAMPLE("fulfilled");
      }
      for (int i = 0; i < 128; ++i) {
#pragma omp task depend(inout : value) shared(value)
        {
          SAMPLE("dependent");
          ++value;
        }
      }
    }
  }
  if (value != 128) abort();
#pragma omp parallel
  {
#pragma omp for
    for (int i = 0; i < count; ++i) {
#pragma omp task shared(finished)
      {
#pragma omp atomic update
        ++finished;
      }
    }
  }
  if (finished != count) abort();
  SAMPLE("final");
  puts("completed");
}

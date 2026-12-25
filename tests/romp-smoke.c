/* Two intentionally different access patterns for the native ROMP check.
 * volatile keeps the writes visible. It does not synchronize the workers. */
#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile int slots[2];

int main(int argc, char **argv) {
  if (argc != 2 || (strcmp(argv[1], "shared") && strcmp(argv[1], "disjoint"))) {
    fprintf(stderr, "Usage: %s shared|disjoint\n", argv[0]);
    return 2;
  }

  const int sharedWrite = strcmp(argv[1], "shared") == 0;
  omp_set_dynamic(0);
#pragma omp parallel num_threads(2)
  {
    if (omp_get_num_threads() != 2) {
      fputs("Smoke test requires two OpenMP threads\n", stderr);
      exit(3);
    }
    const int tid = omp_get_thread_num();
    slots[sharedWrite ? 0 : tid] = tid + 1;
  }
  printf("ROMP_SMOKE_COMPLETED %s\n", argv[1]);
  return 0;
}

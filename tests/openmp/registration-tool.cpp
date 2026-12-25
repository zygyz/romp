#include "RegistrationProbe.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace probe;
std::array<Registration, count + 1> results{};

// Pinned to the Debian LLVM 19 CPU runtime and tests/romp-smoke.c.
unsigned expectedCalls(ompt_callbacks_t event) {
  switch (event) {
    case ompt_callback_thread_begin:
    case ompt_callback_thread_end: return 2;
    case ompt_callback_parallel_begin:
    case ompt_callback_parallel_end: return 1;
    case ompt_callback_implicit_task: return 6;
    case ompt_callback_sync_region:
    case ompt_callback_sync_region_wait: return 4;
    default: return 0;
  }
}

void check(ompt_callbacks_t event, const char* name, unsigned calls) {
  const bool unsupported = event == ompt_callback_device_unload ||
                           event == ompt_callback_target_map ||
                           event == ompt_callback_target_map_emi;
  const auto expectedResult = unsupported ? Registration::Never : Registration::Always;
  if (results.at(event) != expectedResult || calls != expectedCalls(event)) {
    std::fprintf(stderr, "Unexpected %s registration or count (ROMP result %d, calls %u)\n",
                 name, static_cast<int>(results.at(event)), calls);
    std::abort();
  }
  std::printf("%d %s %s %u\n", event, name, unsupported ? "never" : "always", calls);
}

int initialize(ompt_function_lookup_t lookup, int, ompt_data_t* data) {
  assert(data && data->value == 0);
  Recorder recorder;
  ompt::registerCallbacks(lookup, handlers(), EventSink(recorder));
  assert(recorder.diagnostics.empty());
  for (unsigned id = 1; id <= count; ++id) results[id] = recorder.result(id);
  return 1;
}

void finalize(ompt_data_t*) {
#define CHECK_RESULT(name, type, id) check(name, #name, Probe<name, type>::calls.load());
  FOREACH_OMPT_EVENT(CHECK_RESULT)
#undef CHECK_RESULT
  std::puts("registration finalized");
}
} // namespace

extern "C" ompt_start_tool_result_t* ompt_start_tool(unsigned, const char*) {
  static ompt_start_tool_result_t tool{initialize, finalize, {}};
  return &tool;
}

#include "RegistrationProbe.h"

#include <cstring>

namespace {
using namespace probe;

unsigned lookups;
unsigned offset;
std::array<ompt_callback_t, count + 1> registered;

ompt_set_result_t setCallback(ompt_callbacks_t event, ompt_callback_t handler) {
  assert(handler && !registered.at(event));
  registered[event] = handler;
  // Code 6 is representable by the LLVM 19 enum but has no defined meaning.
  return static_cast<ompt_set_result_t>((event + offset) % 7);
}

ompt_interface_fn_t lookup(const char* name) {
  assert(std::strcmp(name, "ompt_set_callback") == 0);
  ++lookups;
  return reinterpret_cast<ompt_interface_fn_t>(&setCallback);
}

Recorder run(ompt_function_lookup_t lookup, const ompt::CallbackHandlers& callbacks) {
  registered.fill(nullptr);
  lookups = 0;
  Recorder recorder;
  ompt::registerCallbacks(lookup, callbacks, EventSink(recorder));
  assert(lookups == (lookup ? 1u : 0u));
  return recorder;
}

void testResults() {
  constexpr Registration outcomes[] = {
    Registration::Error, Registration::Never, Registration::Impossible,
    Registration::Sometimes, Registration::SometimesPaired, Registration::Always,
    Registration::Unknown
  };
  for (offset = 0; offset < std::size(outcomes); ++offset) {
    auto recorder = run(lookup, handlers());
#define CHECK_HANDLER(name, type, id) \
    assert((registered.at(id) == reinterpret_cast<ompt_callback_t>(&Probe<name, type>::observe)));
    FOREACH_OMPT_EVENT(CHECK_HANDLER)
#undef CHECK_HANDLER
    unsigned unknown = 0;
    for (unsigned id = 1; id <= count; ++id) {
      auto result = outcomes[(id + offset) % std::size(outcomes)];
      assert(recorder.result(id) == result);
      if (result == Registration::Unknown) ++unknown;
    }
    assert(recorder.diagnostics.size() == unknown);
    std::array<bool, count> seen{};
    for (const auto& diagnostic : recorder.diagnostics) {
      assert(diagnostic.problem == Problem::UnknownRegistration);
      assert(diagnostic.fidelity == Fidelity::Invalid && diagnostic.rawValue == 6);
      auto index = static_cast<std::size_t>(diagnostic.source.value());
      assert(!seen.at(index) && recorder.results.at(index) == Registration::Unknown);
      seen[index] = true;
    }
  }
}

void testUnavailable(ompt_function_lookup_t entry, Problem problem) {
  auto recorder = run(entry, handlers());
  for (unsigned id = 1; id <= count; ++id) {
    assert(!registered.at(id) && recorder.result(id) == Registration::NotAttempted);
  }
  assert(recorder.diagnostics.size() == 1);
  const auto& diagnostic = recorder.diagnostics.front();
  assert(diagnostic.problem == problem && !diagnostic.source);
}

void testMissingHandler() {
  auto callbacks = handlers();
  callbacks.ompt_callback_sync_region_wait = nullptr;
  auto recorder = run(lookup, callbacks);
  unsigned missing = 0;
  for (const auto& diagnostic : recorder.diagnostics) {
    if (diagnostic.problem == Problem::MissingHandler) {
      assert(diagnostic.source == Callback::SyncRegionWait);
      ++missing;
    }
  }
  assert(missing == 1);
  for (unsigned id = 1; id <= count; ++id) {
    bool skipped = id == ompt_callback_sync_region_wait;
    assert((registered[id] == nullptr) == skipped);
    assert((recorder.result(id) == Registration::NotAttempted) == skipped);
  }
}
} // namespace

int main() {
  testResults();
  testUnavailable(nullptr, Problem::MissingLookup);
  testUnavailable([](const char*) -> ompt_interface_fn_t {
    ++lookups;
    return nullptr;
  }, Problem::MissingSetCallback);
  testMissingHandler();
}

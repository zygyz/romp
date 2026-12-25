#pragma once

#include "OpenMP/Decoder/OMPT/Registration.h"

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <iterator>
#include <optional>
#include <type_traits>
#include <vector>

#ifdef NDEBUG
#error "Compile registration tests with assertions enabled"
#endif

namespace probe {
using namespace romp::openmp;

constexpr std::size_t count = static_cast<std::size_t>(Callback::Count);
static_assert(count == 37);

// Independent reference in LLVM 19 numeric ID order, starting at 1.
constexpr Callback expected[] = {
  Callback::ThreadBegin, Callback::ThreadEnd, Callback::ParallelBegin,
  Callback::ParallelEnd, Callback::TaskCreate, Callback::TaskSchedule,
  Callback::ImplicitTask, Callback::Target, Callback::TargetDataOp,
  Callback::TargetSubmit, Callback::ControlTool, Callback::DeviceInitialize,
  Callback::DeviceFinalize, Callback::DeviceLoad, Callback::DeviceUnload,
  Callback::SyncRegionWait, Callback::MutexReleased, Callback::Dependences,
  Callback::TaskDependence, Callback::Work, Callback::Masked, Callback::TargetMap,
  Callback::SyncRegion, Callback::LockInit, Callback::LockDestroy,
  Callback::MutexAcquire, Callback::MutexAcquired, Callback::NestLock,
  Callback::Flush, Callback::Cancel, Callback::Reduction, Callback::Dispatch,
  Callback::TargetEmi, Callback::TargetDataOpEmi, Callback::TargetSubmitEmi,
  Callback::TargetMapEmi, Callback::Error
};
static_assert(std::size(expected) == count);

// The test tool counts calls only. It never reads transient runtime data.
template <ompt_callbacks_t Event, typename Signature>
struct Probe;

template <ompt_callbacks_t Event, typename Result, typename... Args>
struct Probe<Event, Result (*)(Args...)> {
  inline static std::atomic<unsigned> calls{0};

  static Result observe(Args...) {
    calls.fetch_add(1, std::memory_order_relaxed);
    if constexpr (!std::is_void_v<Result>) return 0;
  }
};

inline ompt::CallbackHandlers handlers() {
  ompt::CallbackHandlers result;
#define PROBE_HANDLER(name, type, id) result.name = &Probe<name, type>::observe;
  FOREACH_OMPT_EVENT(PROBE_HANDLER)
#undef PROBE_HANDLER
  return result;
}

struct Recorder {
  using ThreadMetadata = void;
  using TaskMetadata = void;
  using ParallelMetadata = void;

  std::array<std::optional<Registration>, count> results{};
  std::vector<Diagnostic> diagnostics;

  void onCapability(const Capability& capability) {
    auto& slot = results.at(static_cast<std::size_t>(capability.callback));
    assert(!slot);
    slot = capability.result;
  }

  void onDiagnostic(const ExecutionContext<Recorder>&, const Diagnostic& diagnostic) {
    diagnostics.push_back(diagnostic);
  }

  Registration result(unsigned id) const {
    assert(id >= 1 && id <= count);
    return results.at(static_cast<std::size_t>(expected[id - 1])).value();
  }
};
} // namespace probe

#pragma once

#include "../EventSink.h"

#include <omp-tools.h>

#include <array>
#include <cstddef>

namespace romp::openmp::ompt {

// LLVM lists the actual typedef for each ID, including callbacks that share
// a signature. Keep the typed pointers until the call to ompt_set_callback.
struct CallbackHandlers {
#define ROMP_HANDLER(name, type, id) type name = nullptr;
  FOREACH_OMPT_EVENT(ROMP_HANDLER)
#undef ROMP_HANDLER
};

namespace detail {

// ROMP identities are independent of both runtime numbers and list order.
constexpr Callback callbackFor(ompt_callbacks_t event) {
  switch (event) {
    case ompt_callback_thread_begin: return Callback::ThreadBegin;
    case ompt_callback_thread_end: return Callback::ThreadEnd;
    case ompt_callback_parallel_begin: return Callback::ParallelBegin;
    case ompt_callback_parallel_end: return Callback::ParallelEnd;
    case ompt_callback_task_create: return Callback::TaskCreate;
    case ompt_callback_task_schedule: return Callback::TaskSchedule;
    case ompt_callback_implicit_task: return Callback::ImplicitTask;
    case ompt_callback_control_tool: return Callback::ControlTool;
    case ompt_callback_sync_region_wait: return Callback::SyncRegionWait;
    case ompt_callback_mutex_released: return Callback::MutexReleased;
    case ompt_callback_dependences: return Callback::Dependences;
    case ompt_callback_task_dependence: return Callback::TaskDependence;
    case ompt_callback_work: return Callback::Work;
    case ompt_callback_masked: return Callback::Masked;
    case ompt_callback_sync_region: return Callback::SyncRegion;
    case ompt_callback_lock_init: return Callback::LockInit;
    case ompt_callback_lock_destroy: return Callback::LockDestroy;
    case ompt_callback_mutex_acquire: return Callback::MutexAcquire;
    case ompt_callback_mutex_acquired: return Callback::MutexAcquired;
    case ompt_callback_nest_lock: return Callback::NestLock;
    case ompt_callback_flush: return Callback::Flush;
    case ompt_callback_cancel: return Callback::Cancel;
    case ompt_callback_reduction: return Callback::Reduction;
    case ompt_callback_dispatch: return Callback::Dispatch;
    case ompt_callback_error: return Callback::Error;
    case ompt_callback_device_initialize: return Callback::DeviceInitialize;
    case ompt_callback_device_finalize: return Callback::DeviceFinalize;
    case ompt_callback_device_load: return Callback::DeviceLoad;
    case ompt_callback_device_unload: return Callback::DeviceUnload;
    case ompt_callback_target: return Callback::Target;
    case ompt_callback_target_data_op: return Callback::TargetDataOp;
    case ompt_callback_target_submit: return Callback::TargetSubmit;
    case ompt_callback_target_map: return Callback::TargetMap;
    case ompt_callback_target_emi: return Callback::TargetEmi;
    case ompt_callback_target_data_op_emi: return Callback::TargetDataOpEmi;
    case ompt_callback_target_submit_emi: return Callback::TargetSubmitEmi;
    case ompt_callback_target_map_emi: return Callback::TargetMapEmi;
  }
  return Callback::Count;
}

constexpr bool completeMapping() {
  constexpr ompt_callbacks_t events[] = {
#define ROMP_ID(name, type, id) name,
    FOREACH_OMPT_EVENT(ROMP_ID)
#undef ROMP_ID
  };
  std::array<bool, static_cast<std::size_t>(Callback::Count)> seen{};
  for (auto event : events) {
    auto index = static_cast<std::size_t>(callbackFor(event));
    if (index >= seen.size() || seen[index]) return false;
    seen[index] = true;
  }
  for (bool present : seen) {
    if (!present) return false;
  }
  return true;
}
static_assert(completeMapping(), "Each OMPT event must have a distinct ROMP callback");

constexpr Registration registrationFor(unsigned result) {
  switch (result) {
    case ompt_set_error: return Registration::Error;
    case ompt_set_never: return Registration::Never;
    case ompt_set_impossible: return Registration::Impossible;
    case ompt_set_sometimes: return Registration::Sometimes;
    case ompt_set_sometimes_paired: return Registration::SometimesPaired;
    case ompt_set_always: return Registration::Always;
    default: return Registration::Unknown;
  }
}

} // namespace detail

// Call once from tool initialization. Report every capability independently.
// Only the consumer can decide whether the resulting coverage is sufficient.
template <typename Consumer>
void registerCallbacks(ompt_function_lookup_t lookup, const CallbackHandlers& handlers,
                       const EventSink<Consumer>& sink) {
  auto set = lookup ? reinterpret_cast<ompt_set_callback_t>(lookup("ompt_set_callback"))
                    : nullptr;
  if (!set) {
    sink.diagnostic({}, {lookup ? Problem::MissingSetCallback : Problem::MissingLookup,
                         Fidelity::Invalid});
  }

  auto registerOne = [&](ompt_callbacks_t event, auto handler) {
    const auto callback = detail::callbackFor(event);
    Registration result = Registration::NotAttempted;
    if (set && handler) {
      const unsigned raw = set(event, reinterpret_cast<ompt_callback_t>(handler));
      result = detail::registrationFor(raw);
      if (result == Registration::Unknown) {
        sink.diagnostic({}, {Problem::UnknownRegistration, Fidelity::Invalid, callback, raw});
      }
    } else if (set) {
      // Passing null would disable this callback.
      sink.diagnostic({}, {Problem::MissingHandler, Fidelity::Incomplete, callback});
    }
    sink.capability({callback, result});
  };

#define ROMP_REGISTER(name, type, id) registerOne(name, handlers.name);
  FOREACH_OMPT_EVENT(ROMP_REGISTER)
#undef ROMP_REGISTER
}

} // namespace romp::openmp::ompt

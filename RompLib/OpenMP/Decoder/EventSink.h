#pragma once

#include "Context/ExecutionContext.h"
#include "Events/Host.h"
#include "Events/Offload.h"

#include <type_traits>

namespace romp::openmp {

namespace detail {
template <typename T, typename... Types>
inline constexpr bool oneOf = (std::is_same_v<T, Types> || ...);
} // namespace detail

// Keep raw callback arguments out even when a consumer has a generic handler.
template <typename T>
inline constexpr bool isEventPayload = detail::oneOf<T,
    Thread, Parallel, ImplicitTask, TaskCreate, TaskSchedule, Dependences,
    TaskDependence, Work, Masked, Iteration, Section, Chunk, Barrier, Taskwait,
    Taskgroup, Reduction, Mutex, NestLock, Flush, Cancel, ControlTool, RuntimeError,
    DeviceInitialize, DeviceFinalize, DeviceLoad, DeviceUnload, Target,
    TargetDataOp, TargetSubmit, TargetMap>;

// The decoder binds a concrete consumer once. Each payload selects an
// onEvent overload at compile time. Calls are synchronous and may originate
// on different threads. Consumers may copy values but must not retain borrows.
template <typename Consumer>
class EventSink {
public:
  using Context = ExecutionContext<Consumer>;

  explicit EventSink(Consumer& consumer) : consumer(consumer) {}

  void capability(const Capability& capability) const {
    consumer.onCapability(capability);
  }

  template <typename Payload>
  void event(const Context& context, const EventInfo& info, const Payload& payload) const {
    static_assert(isEventPayload<Payload>, "Expected a ROMP OpenMP event payload");
    consumer.onEvent(context, info, payload);
  }

  void diagnostic(const Context& context, const Diagnostic& diagnostic) const {
    consumer.onDiagnostic(context, diagnostic);
  }

  void finalize() const {
    consumer.onFinalize();
  }

private:
  Consumer& consumer;
};

} // namespace romp::openmp

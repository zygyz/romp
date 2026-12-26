#pragma once

#include "Inquiries.h"
#include "Registration.h"
#include "../Context/ContextManager.h"

#include <stdexcept>

namespace romp::openmp::ompt {

// OMPT callbacks carry no tool instance. Bind one decoder per consumer type
// before registering callbacks and unbind after the runtime has quiesced.
template <typename Consumer>
class LifecycleCallbacks {
public:
  explicit LifecycleCallbacks(Consumer& consumer, ompt_function_lookup_t lookup = nullptr)
      : manager(consumer), inquiries(lookup) {
    if (active) throw std::logic_error("Lifecycle callbacks already bound");
    active = this;
  }

  LifecycleCallbacks(const LifecycleCallbacks&) = delete;
  LifecycleCallbacks& operator=(const LifecycleCallbacks&) = delete;

  ~LifecycleCallbacks() {
    thread = nullptr;
    active = nullptr;
  }

  void install(CallbackHandlers& handlers) const {
    handlers.ompt_callback_thread_begin = threadBegin;
    handlers.ompt_callback_thread_end = threadEnd;
    handlers.ompt_callback_parallel_begin = parallelBegin;
    handlers.ompt_callback_parallel_end = parallelEnd;
    handlers.ompt_callback_implicit_task = implicitTask;
    handlers.ompt_callback_task_create = taskCreate;
    handlers.ompt_callback_task_schedule = taskSchedule;
    handlers.ompt_callback_sync_region = synchronize<Callback::SyncRegion>;
    handlers.ompt_callback_sync_region_wait = synchronize<Callback::SyncRegionWait>;
    handlers.ompt_callback_reduction = synchronize<Callback::Reduction>;
  }

  ExecutionContext<Consumer> current() const { return manager.current(thread); }
  const LifecycleCounts& statistics() const { return manager.statistics(); }

  // For synchronous application probes only. Never replace maintained state
  // with an output from a failed or contradictory inquiry.
  Inquiry validateCurrent() const {
    auto result = inquiries.read();
    if (inquiryMismatch(result))
      manager.diagnostic(thread, {Problem::InquiryMismatch, Fidelity::Invalid});
    else if (result.task == Availability::Missing || result.parallel == Availability::Missing)
      manager.diagnostic(thread, {Problem::MissingInquiry, Fidelity::Incomplete});
    else if (result.task != Availability::Available || result.parallel != Availability::Available)
      manager.diagnostic(thread, {Problem::UnavailableInformation, Fidelity::Incomplete});
    return result;
  }

  void finalize() {
    thread = nullptr;
    manager.finalize();
  }

private:
  using Manager = ContextManager<Consumer>;
  inline static LifecycleCallbacks* active = nullptr;
  inline static thread_local typename Manager::ThreadState* thread = nullptr;
  Manager manager;
  Inquiries inquiries;

  // Application probes and callback recovery must agree on what constitutes
  // a contradiction. Only successful inquiries supply usable output fields.
  static bool inquiryMismatch(const Inquiry& result) {
    auto* frame = thread ? thread->top() : nullptr;
    auto* region = frame && frame->region->context() ? frame->region.get() : nullptr;
    if (result.task == Availability::Invalid || result.parallel == Availability::Invalid ||
        (region && result.parallel == Availability::Absent))
      return true;
    if (result.task == Availability::Available) {
      if (!frame || result.taskAssociation != frame->current || result.taskParallel != region)
        return true;
      // The root initial-task callback uses index 1, but its thread rank is 0.
      if (result.rank < 0 || unsigned(result.rank) != (region ? frame->index : 0u)) return true;
    }
    if (result.parallel == Availability::Available) {
      if (result.parallelAssociation != region || result.size <= 0) return true;
      return region ? region->team.actualSize != unsigned(result.size) : result.size != 1;
    }
    return false;
  }

  static void fail(Callback source, Problem problem = Problem::MissingContext,
                   std::optional<std::uint64_t> raw = std::nullopt) {
    active->manager.problem(thread, source, problem, raw);
  }

  static void* association(ompt_data_t* data) { return data ? data->ptr : nullptr; }

  template <Callback source>
  static void synchronize(ompt_sync_region_t kind, ompt_scope_endpoint_t raw,
                          ompt_data_t* region, ompt_data_t* task, const void* address) {
    if (raw == ompt_scope_beginend)
      return fail(source, Problem::MalformedPayload, raw);
    if (raw != ompt_scope_begin && raw != ompt_scope_end)
      return fail(source, Problem::UnknownKind, raw);
    const auto endpoint = raw == ompt_scope_begin ? Endpoint::Begin : Endpoint::End;
    constexpr auto phase = source == Callback::SyncRegionWait ? SyncPhase::Wait : SyncPhase::Region;
    auto deliver = [&](const auto& event) {
      active->manager.synchronize(thread, association(task), association(region),
                                   region != nullptr, info(source, address), event);
    };

    if (kind == ompt_sync_region_reduction) {
      if (source != Callback::Reduction) return fail(source, Problem::MalformedPayload, kind);
      return deliver(Reduction{endpoint});
    }
    if (source == Callback::Reduction) {
      if (kind < ompt_sync_region_barrier || kind > ompt_sync_region_barrier_teams)
        return fail(source, Problem::UnknownKind, kind);
      return fail(source, Problem::MalformedPayload, kind);
    }

    BarrierKind barrier;
    switch (kind) {
      case ompt_sync_region_taskwait: return deliver(Taskwait{phase, endpoint});
      case ompt_sync_region_taskgroup: return deliver(Taskgroup{phase, endpoint});
      case ompt_sync_region_barrier: barrier = BarrierKind::Generic; break;
      case ompt_sync_region_barrier_implicit: barrier = BarrierKind::Implicit; break;
      case ompt_sync_region_barrier_explicit: barrier = BarrierKind::Explicit; break;
      case ompt_sync_region_barrier_implementation: barrier = BarrierKind::Implementation; break;
      case ompt_sync_region_barrier_implicit_workshare: barrier = BarrierKind::ImplicitWorkshare; break;
      case ompt_sync_region_barrier_implicit_parallel: barrier = BarrierKind::ImplicitParallel; break;
      case ompt_sync_region_barrier_teams: barrier = BarrierKind::Teams; break;
      default: return fail(source, Problem::UnknownKind, kind);
    }
    deliver(Barrier{barrier, phase, endpoint});
  }

  static EventInfo info(Callback source, const void* address) {
    EventInfo result{source, Fidelity::Complete};
    if (address) result.codeAddress = reinterpret_cast<std::uintptr_t>(address);
    return result;
  }

  static void threadBegin(ompt_thread_t kind, ompt_data_t* data) {
    if (!data) return fail(Callback::ThreadBegin);
    ThreadKind type = ThreadKind::Unknown;
    switch (kind) {
      case ompt_thread_initial: type = ThreadKind::Initial; break;
      case ompt_thread_worker: type = ThreadKind::Worker; break;
      case ompt_thread_other: type = ThreadKind::Other; break;
      case ompt_thread_unknown: break;
      default: return fail(Callback::ThreadBegin, Problem::UnknownKind, kind);
    }
    active->manager.threadBegin(thread, data->ptr, type);
  }

  static void threadEnd(ompt_data_t* data) {
    if (!data) return fail(Callback::ThreadEnd);
    active->manager.threadEnd(thread, data->ptr);
  }

  static Parallel parallel(Endpoint endpoint, unsigned flags, EventInfo& report) {
    constexpr unsigned kinds = ompt_parallel_team | ompt_parallel_league;
    constexpr unsigned invokers = ompt_parallel_invoker_program | ompt_parallel_invoker_runtime;
    Parallel result{endpoint, ParallelKind::Unknown, Invoker::Unknown, std::nullopt};
    switch (flags & kinds) {
      case ompt_parallel_team: result.kind = ParallelKind::Team; break;
      case ompt_parallel_league: result.kind = ParallelKind::League; break;
    }
    switch (flags & invokers) {
      case ompt_parallel_invoker_program: result.invoker = Invoker::Program; break;
      case ompt_parallel_invoker_runtime: result.invoker = Invoker::Runtime; break;
    }
    if ((flags & kinds) == kinds || (flags & invokers) == invokers)
      report.fidelity = Fidelity::Invalid;
    else if (result.kind == ParallelKind::Unknown || result.invoker == Invoker::Unknown ||
             (flags & ~(kinds | invokers)))
      report.fidelity = Fidelity::Incomplete;
    if (report.fidelity != Fidelity::Complete)
      active->manager.diagnostic(thread, {Problem::MalformedPayload, report.fidelity,
                                         report.source, flags});
    return result;
  }

  static void parallelBegin(ompt_data_t* parent, const ompt_frame_t*, ompt_data_t* data,
                            unsigned requested, int flags, const void* address) {
    if (!data) return fail(Callback::ParallelBegin);
    auto report = info(Callback::ParallelBegin, address);
    auto event = parallel(Endpoint::Begin, flags, report);
    if (requested) event.requestedSize = requested;
    active->manager.parallelBegin(thread, association(parent), data->ptr, report, event);
  }

  static void parallelEnd(ompt_data_t* data, ompt_data_t* parent, int flags, const void* address) {
    if (!data) return fail(Callback::ParallelEnd);
    auto report = info(Callback::ParallelEnd, address);
    const auto event = parallel(Endpoint::End, flags, report);
    const auto enclosing = active->current();
    // LLVM 19 reports the capacity of the runtime team inside a league,
    // but only its primary enters this scope. Nested user teams report all ranks.
    const bool primaryOnly = event.kind == ParallelKind::Team && event.invoker == Invoker::Runtime &&
                             enclosing.parallel && enclosing.parallel->kind == ParallelKind::League &&
                             enclosing.task && enclosing.task->flags->kind == TaskKind::Initial;
    active->manager.parallelEnd(thread, association(parent), data->ptr, report, event, primaryOnly);
  }

  static TaskFlags taskFlags(unsigned flags) {
    TaskFlags task;
    if (flags & ompt_task_initial) task.kind = TaskKind::Initial;
    else if (flags & ompt_task_implicit) task.kind = TaskKind::Implicit;
    else if (flags & ompt_task_explicit) task.kind = TaskKind::Explicit;
    task.target = flags & ompt_task_target;
    task.taskwait = flags & ompt_task_taskwait;
    task.undeferred = flags & ompt_task_undeferred;
    task.untied = flags & ompt_task_untied;
    task.final = flags & ompt_task_final;
    task.mergeable = flags & ompt_task_mergeable;
    task.merged = flags & ompt_task_merged;
    return task;
  }

  static void implicitTask(ompt_scope_endpoint_t endpoint, ompt_data_t* region,
                           ompt_data_t* data, unsigned size, unsigned index, int flags) {
    if (!data) return fail(Callback::ImplicitTask);
    ImplicitTask event{Endpoint::Unknown, taskFlags(flags), std::nullopt, index};
    if (size) event.actualSize = size;
    if (event.flags.kind != TaskKind::Implicit && event.flags.kind != TaskKind::Initial)
      return fail(Callback::ImplicitTask, Problem::MalformedPayload, unsigned(flags));
    if (endpoint == ompt_scope_begin || endpoint == ompt_scope_beginend) {
      event.endpoint = endpoint == ompt_scope_begin ? Endpoint::Begin : Endpoint::BeginEnd;
      active->manager.implicitBegin(thread, association(region), data->ptr, event);
    } else if (endpoint == ompt_scope_end) {
      event.endpoint = Endpoint::End;
      active->manager.implicitEnd(thread, association(region), data->ptr, event);
    } else {
      fail(Callback::ImplicitTask, Problem::UnknownKind, endpoint);
    }
  }

  static void taskCreate(ompt_data_t* parent, const ompt_frame_t*, ompt_data_t* data,
                         int flags, int deps, const void* address) {
    if (!data) return fail(Callback::TaskCreate);
    auto task = taskFlags(flags);
    if (task.kind != TaskKind::Explicit && !task.taskwait && !task.target)
      return fail(Callback::TaskCreate, Problem::MalformedPayload, unsigned(flags));
    auto report = info(Callback::TaskCreate, address);
    auto* creator = association(parent);
    if (!creator && !data->ptr && thread && thread->current()) {
      // Only recover a missing creator when the inquiry corroborates the
      // maintained task. A contradictory callback argument is never replaced.
      auto snapshot = active->inquiries.read();
      if (inquiryMismatch(snapshot))
        return fail(Callback::TaskCreate, Problem::InquiryMismatch);
      if (snapshot.task != Availability::Available)
        return fail(Callback::TaskCreate, Problem::MissingContext);
      creator = snapshot.taskAssociation;
      report.fidelity = Fidelity::Recovered;
      active->manager.diagnostic(thread, {Problem::MissingContext, Fidelity::Recovered,
                                           Callback::TaskCreate});
    }
    active->manager.create(thread, creator, data->ptr, report, TaskCreate{task, deps != 0});
  }

  static void taskSchedule(ompt_data_t* prior, ompt_task_status_t raw, ompt_data_t* next) {
    TaskStatus status;
    switch (raw) {
      case ompt_task_complete: status = TaskStatus::Complete; break;
      case ompt_task_yield: status = TaskStatus::Yield; break;
      case ompt_task_cancel: status = TaskStatus::Cancel; break;
      case ompt_task_detach: status = TaskStatus::Detach; break;
      case ompt_task_early_fulfill: status = TaskStatus::EarlyFulfill; break;
      case ompt_task_late_fulfill: status = TaskStatus::LateFulfill; break;
      case ompt_task_switch: status = TaskStatus::Switch; break;
      case ompt_taskwait_complete: status = TaskStatus::TaskwaitComplete; break;
      default: return fail(Callback::TaskSchedule, Problem::UnknownKind, raw);
    }
    // A supplied but unassociated task is not evidence of a null next task.
    if (next && !next->ptr) return fail(Callback::TaskSchedule, Problem::MissingContext);
    active->manager.schedule(thread, association(prior), status, association(next));
  }
};

} // namespace romp::openmp::ompt

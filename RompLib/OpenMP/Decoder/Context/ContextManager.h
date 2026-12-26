#pragma once

#include "Identity.h"
#include "TaskStorage.h"
#include "../EventSink.h"

#include <memory>
#include <mutex>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace romp::openmp {

// Internal state for a single tool run. Each thread uses its own stack of
// implicit tasks. A frame retains the binding region even after parallel end.
template <typename Consumer>
class ContextManager {
  using Store = TaskStorage<typename Consumer::TaskMetadata>;
  using Task = typename Store::Task;
  using Team = ParallelContext<typename Consumer::ParallelMetadata>;
  using Context = ExecutionContext<Consumer>;

  struct Region {
    LifecycleCounts& counts;
    Team team;
    Store tasks;
    // A recursive taskloop can name another worker's implicit task as creator.
    // Keep its address valid for all borrowers holding this region.
    std::unordered_map<const void*, std::unique_ptr<Task>> implicitTasks;
    std::unordered_set<unsigned> participants;
    bool ended = false;
    bool uncertain = false;

    Region(LifecycleCounts& counts, ParallelId id, TaskId parent, const Parallel& event)
        : counts(counts), team{id, parent, event.requestedSize, std::nullopt,
                               event.kind, event.invoker}, tasks(counts) {
      if (id != ParallelId::Unknown) ++counts.regionsCreated;
    }

    ~Region() {
      counts.implicitReclaimed += implicitTasks.size();
      if (team.id != ParallelId::Unknown) ++counts.regionsReclaimed;
    }

    const Team* context() const { return team.id == ParallelId::Unknown ? nullptr : &team; }
  };

  struct Frame {
    std::shared_ptr<Region> region;
    // A helper can execute a target task from a different binding region.
    std::shared_ptr<Region> foreignOwner;
    Task& implicit;
    Task* current;
    unsigned index;

    Frame(std::shared_ptr<Region> owner, Task& task, unsigned rank)
        : region(std::move(owner)), implicit(task), current(&implicit), index(rank) {}

    const std::shared_ptr<Region>& taskOwner() const {
      return foreignOwner ? foreignOwner : region;
    }
  };

public:
  struct ThreadState {
    ThreadContext<typename Consumer::ThreadMetadata> context;
    std::vector<std::unique_ptr<Frame>> stack;

    ThreadState(ThreadId id, ThreadKind kind) : context{id, kind} {}

    Frame* top() const { return stack.empty() ? nullptr : stack.back().get(); }
    Task* current() const { return top() ? top()->current : nullptr; }
  };

  explicit ContextManager(Consumer& consumer)
      : sink(consumer), root(std::make_shared<Region>(counts, ParallelId::Unknown,
            TaskId::Unknown, Parallel{Endpoint::Begin, ParallelKind::Unknown,
                                      Invoker::Unknown, std::nullopt})) {}

  const LifecycleCounts& statistics() const { return counts; }

  Context current(ThreadState* thread) const {
    if (!thread) return {};
    auto* frame = thread->top();
    return {&thread->context, thread->current(), frame ? frame->region->context() : nullptr};
  }

  void diagnostic(ThreadState* thread, const Diagnostic& diagnostic) const {
    sink.diagnostic(current(thread), diagnostic);
  }

  void problem(ThreadState* thread, Callback source, Problem issue,
               std::optional<std::uint64_t> raw = std::nullopt) const {
    sink.diagnostic(current(thread), {issue, Fidelity::Invalid, source, raw});
  }

  template <typename Event>
  void synchronize(ThreadState* thread, void* task, void* parallel, bool hasParallelData,
                   EventInfo info, const Event& event) const {
    auto* frame = thread ? thread->top() : nullptr;
    if (!frame) return problem(thread, info.source, Problem::MissingContext);

    // The frame retains both the executing region and any foreign task
    // owner throughout synchronous delivery, even after parallel end.
    auto context = current(thread);
    if (task != frame->current) context.task = nullptr;
    bool conflict = task && !context.task;
    bool retained = false;
    bool allowLeague = std::is_same_v<Event, Reduction>;
    if constexpr (std::is_same_v<Event, Barrier>) {
      allowLeague = event.kind == BarrierKind::Implementation;
      const bool parallelBarrier = event.kind == BarrierKind::ImplicitParallel;
      const bool teamsBarrier = event.kind == BarrierKind::Teams;
      if (frame->current != &frame->implicit && event.kind != BarrierKind::Implementation &&
          event.kind != BarrierKind::Generic)
        conflict = true;
      if (parallelBarrier || teamsBarrier) {
        const auto required = parallelBarrier ? ParallelKind::Team : ParallelKind::League;
        if (!context.parallel || context.parallel->kind != required) conflict = true;
        // OpenMP 5.2 §19.5.2.13 requires null at parallel barrier region end
        // and permits it at either wait endpoint. LLVM clears both teams barrier ends.
        const bool end = event.endpoint == Endpoint::End;
        if (parallelBarrier && event.phase == SyncPhase::Region && end && hasParallelData)
          conflict = true;
        retained = !hasParallelData && !conflict && context.task &&
                   (end || (parallelBarrier && event.phase == SyncPhase::Wait));
      }
    }
    const auto* expected = context.parallel ? frame->region.get() : nullptr;
    if (parallel != expected && !retained) {
      context.parallel = parallel && allowLeague && context.task == &frame->implicit
                           ? enclosingLeague(*thread, parallel) : nullptr;
      if (parallel && !context.parallel) conflict = true;
    }
    if (conflict || !context.task || (expected && !context.parallel)) {
      info.fidelity = conflict ? Fidelity::Invalid : Fidelity::Incomplete;
      sink.diagnostic(context, {conflict ? Problem::ConflictingContext : Problem::MissingContext,
                                info.fidelity, info.source});
    }
    sink.event(context, info, event);
  }

  void threadBegin(ThreadState*& thread, void*& slot, ThreadKind kind) {
    if (thread || slot) return problem(thread, Callback::ThreadBegin, Problem::ConflictingContext);
    auto id = threadIds.allocate();
    if (id == ThreadId::Unknown)
      return problem(nullptr, Callback::ThreadBegin, Problem::IdentityExhausted);
    auto state = std::make_unique<ThreadState>(id, kind);
    thread = state.get();
    {
      std::lock_guard<std::mutex> guard(lock);
      threads.emplace(thread, std::move(state));
    }
    slot = thread;
    ++counts.threadsCreated;
    sink.event(current(thread), {Callback::ThreadBegin, Fidelity::Complete},
               Thread{Endpoint::Begin, kind});
  }

  void threadEnd(ThreadState*& thread, void*& slot) {
    if (!thread || slot != thread)
      return problem(thread, Callback::ThreadEnd, Problem::ConflictingContext);
    bool incomplete = thread->top() != nullptr;
    if (incomplete) problem(thread, Callback::ThreadEnd, Problem::IncompleteLifetime);
    sink.event(current(thread), {Callback::ThreadEnd, incomplete ? Fidelity::Incomplete
                                                               : Fidelity::Complete},
               Thread{Endpoint::End, thread->context.kind});
    auto* old = thread;
    slot = thread = nullptr;
    if (!incomplete) {
      std::lock_guard<std::mutex> guard(lock);
      threads.erase(old);
      ++counts.threadsReclaimed;
    }
  }

  void parallelBegin(ThreadState* thread, void* parent, void*& slot,
                     const EventInfo& info, const Parallel& event) {
    if (slot || !parent || !thread || parent != thread->current())
      return problem(thread, info.source, Problem::ConflictingContext);
    auto id = parallelIds.allocate();
    if (id == ParallelId::Unknown) return problem(thread, info.source, Problem::IdentityExhausted);
    auto region = std::make_shared<Region>(counts, id, thread->current()->id, event);
    {
      std::lock_guard<std::mutex> guard(lock);
      regions.emplace(region.get(), region);
    }
    slot = region.get();
    sink.event({&thread->context, thread->current(), &region->team}, info, event);
  }

  void parallelEnd(ThreadState* thread, void* parent, void*& slot,
                   const EventInfo& info, const Parallel& event, bool primaryOnly) {
    auto region = acquire(slot);
    if (!region || !parent || !thread || thread->current() != parent ||
        thread->current()->id != region->team.encounteringTask)
      return problem(thread, info.source, Problem::ConflictingContext);

    bool retain;
    {
      std::lock_guard<std::mutex> guard(lock);
      region->ended = true;
      const bool primary = primaryOnly && region->team.kind == ParallelKind::Team &&
                           region->team.invoker == Invoker::Runtime &&
                           region->participants.size() == 1 && region->participants.count(0);
      retain = region->uncertain || !region->team.actualSize ||
               (!primary && region->participants.size() != *region->team.actualSize) ||
               region->tasks.hasOutstanding();
      // A successful close prevents new acquisitions. Already acquired
      // references (including delayed worker frames) drain independently.
      if (!retain) regions.erase(slot);
    }
    slot = nullptr;
    if (retain) problem(thread, info.source, Problem::IncompleteLifetime);
    auto report = info;
    if (retain && report.fidelity != Fidelity::Invalid) report.fidelity = Fidelity::Incomplete;
    sink.event({&thread->context, thread->current(), &region->team}, report, event);
  }

  void implicitBegin(ThreadState* thread, void* parallel, void*& slot,
                     const ImplicitTask& event) {
    constexpr auto source = Callback::ImplicitTask;
    const bool initial = event.flags.kind == TaskKind::Initial;
    const bool atRoot = initial && !parallel;
    if (!thread || slot || (atRoot && thread->top()))
      return problem(thread, source, Problem::ConflictingContext);
    auto region = atRoot ? root : acquire(parallel);
    if (!region) return problem(thread, source, Problem::MissingContext);
    if (!atRoot && (initial != (region->team.kind == ParallelKind::League)))
      return problem(thread, source, Problem::ConflictingContext);
    auto id = taskIds.allocate();
    if (id == TaskId::Unknown) return problem(thread, source, Problem::IdentityExhausted);
    auto* task = join(*region, id, event);
    if (!task) return problem(thread, source, Problem::ConflictingContext);
    thread->stack.push_back(std::make_unique<Frame>(region, *task, event.index.value_or(0)));
    slot = thread->current();
    thread->context.currentTask = id;
    sink.event(current(thread), {source, Fidelity::Complete}, event);
    if (event.endpoint == Endpoint::BeginEnd) popImplicit(thread, slot);
  }

  void implicitEnd(ThreadState* thread, void* parallel, void*& slot, const ImplicitTask& event) {
    constexpr auto source = Callback::ImplicitTask;
    auto* frame = thread ? thread->top() : nullptr;
    if (!frame || slot != &frame->implicit || frame->current != &frame->implicit ||
        frame->implicit.flags->kind != event.flags.kind ||
        (parallel && parallel != frame->region.get()) || frame->index != event.index ||
        (event.actualSize && frame->region->context() &&
         event.actualSize != frame->region->team.actualSize))
      return problem(thread, source, Problem::ConflictingContext);
    // A null parallel argument and a zero worker size are normal at end.
    sink.event(current(thread), {source, Fidelity::Complete}, event);
    popImplicit(thread, slot);
  }

  void create(ThreadState* thread, void* creator, void*& slot,
              const EventInfo& info, const TaskCreate& event) {
    auto* frame = thread ? thread->top() : nullptr;
    if (slot || !frame || !creator)
      return problem(thread, info.source, Problem::ConflictingContext);
    auto region = frame->taskOwner();
    const Task* parent = frame->current;
    if (parent != creator) {
      // A taskloop helper creates siblings on behalf of its own creator.
      // Resolve the supplied word only against stable records in this region.
      parent = lookupCreator(*region, creator);
      if (!parent || parent->id != frame->current->creator)
        return problem(thread, info.source, Problem::ConflictingContext);
    }
    auto id = taskIds.allocate();
    if (id == TaskId::Unknown) return problem(thread, info.source, Problem::IdentityExhausted);
    auto* task = region->tasks.create(id, event.flags, frame->region->team.id, parent->id);
    slot = task;
    sink.event({&thread->context, task, frame->region->context(), parent}, info, event);
  }

  void schedule(ThreadState* thread, void* prior, TaskStatus status, void* next) {
    constexpr auto source = Callback::TaskSchedule;
    auto* frame = thread ? thread->top() : nullptr;
    const bool fulfillment = status == TaskStatus::EarlyFulfill || status == TaskStatus::LateFulfill;
    auto region = frame ? frame->taskOwner() : nullptr;
    if (fulfillment && (!region || !region->tasks.lookup(prior)))
      region = ownerOf(prior);
    if (!region || !prior) return problem(thread, source, Problem::MissingContext);
    auto transition = region->tasks.schedule(frame ? &frame->implicit : nullptr,
                                            thread ? thread->current() : nullptr,
                                            prior, status, next);
    if (!transition.prior && frame && prior == &frame->implicit && next &&
        (status == TaskStatus::Switch || status == TaskStatus::Yield)) {
      // Only a target may enter from another team. Keep the ordinary path
      // local, and never dereference an unverified runtime pointer.
      auto owner = ownerOf(next, /*targetOnly=*/true);
      if (owner && owner != region) {
        region = std::move(owner);
        transition = region->tasks.schedule(&frame->implicit, frame->current, prior, status, next);
      }
    }
    if (!transition.prior) return problem(thread, source, Problem::InvalidTransition);
    auto nextId = transition.next ? transition.next->id : TaskId::Unknown;
    if (transition.switched) {
      frame->current = transition.next;
      if (transition.next == &frame->implicit) frame->foreignOwner.reset();
      else if (region != frame->region) frame->foreignOwner = region;
      thread->context.currentTask = nextId;
    }
    sink.event({thread ? &thread->context : nullptr, transition.prior,
                (fulfillment ? region : frame->region)->context(), transition.next},
               {source, Fidelity::Complete},
               TaskSchedule{transition.prior->id, status, nextId});
  }

  // OMPT finalization runs after callbacks have stopped. Drain even when a
  // missing lifecycle event prevented normal reclamation.
  void finalize() {
    if (!threads.empty() || !regions.empty() || root->tasks.hasOutstanding())
      sink.diagnostic({}, {Problem::IncompleteLifetime, Fidelity::Incomplete});
    counts.threadsReclaimed += threads.size();
    threads.clear();
    regions.clear();
    root.reset();
    sink.finalize();
  }

private:
  // LLVM 19 can name the league during a reduction or its implementation
  // barrier on the primary of a runtime team directly inside that league.
  static const Team* enclosingLeague(const ThreadState& thread, const void* parallel) {
    const auto& frame = *thread.top();
    const auto& team = frame.region->team;
    if (team.kind != ParallelKind::Team || team.invoker != Invoker::Runtime ||
        frame.index != 0 || thread.stack.size() < 2) return nullptr;
    const auto& parent = *thread.stack[thread.stack.size() - 2];
    if (parent.region.get() != parallel || parent.region->team.kind != ParallelKind::League ||
        parent.current != &parent.implicit || parent.current->id != team.encounteringTask)
      return nullptr;
    return parent.region->context();
  }

  static void popImplicit(ThreadState* thread, void*& slot) {
    slot = nullptr;
    thread->stack.pop_back();
    thread->context.currentTask = thread->current() ? thread->current()->id : TaskId::Unknown;
  }

  // The registry protects acquisition from a runtime pointer. Never dereference
  // a pointer from a runtime word to obtain its first owning reference.
  std::shared_ptr<Region> acquire(void* key) {
    std::lock_guard<std::mutex> guard(lock);
    auto it = regions.find(key);
    return it == regions.end() || it->second->ended ? nullptr : it->second;
  }

  const Task* lookupCreator(Region& region, const void* key) {
    if (auto* task = region.tasks.lookup(key)) return task;
    std::lock_guard<std::mutex> guard(lock);
    auto it = region.implicitTasks.find(key);
    return it == region.implicitTasks.end() ? nullptr : it->second.get();
  }

  // Slow path for a fulfillment or target execution outside the owning team.
  std::shared_ptr<Region> ownerOf(void* task, bool targetOnly = false) {
    std::lock_guard<std::mutex> guard(lock);
    auto matches = [&](const Region& region) {
      auto* record = region.tasks.lookup(task);
      return record && (!targetOnly || (!region.ended && record->flags->target));
    };
    if (matches(*root)) return root;
    for (auto& entry : regions)
      if (matches(*entry.second)) return entry.second;
    return nullptr;
  }

  Task* join(Region& region, TaskId id, const ImplicitTask& event) {
    auto task = std::unique_ptr<Task>(new Task{id, event.flags, region.team.id,
                                                region.team.encounteringTask});
    std::lock_guard<std::mutex> guard(lock);
    if (region.context()) {
      auto& actual = region.team.actualSize;
      if (region.ended || !event.actualSize || !event.index || *event.index >= *event.actualSize ||
          (actual && actual != event.actualSize) || !region.participants.insert(*event.index).second) {
        region.uncertain = true;
        return nullptr;
      }
      if (!actual) actual = event.actualSize;
    }
    auto* result = task.get();
    region.implicitTasks.emplace(result, std::move(task));
    ++counts.implicitCreated;
    return result;
  }

  EventSink<Consumer> sink;
  LifecycleCounts counts;
  Identity<ThreadId> threadIds;
  Identity<ParallelId> parallelIds;
  Identity<TaskId> taskIds;
  std::mutex lock;
  std::unordered_map<void*, std::unique_ptr<ThreadState>> threads;
  std::unordered_map<void*, std::shared_ptr<Region>> regions;
  std::shared_ptr<Region> root;
};

} // namespace romp::openmp

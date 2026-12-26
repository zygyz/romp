#pragma once

#include "ExecutionContext.h"
#include "../Events/Host.h"

#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace romp::openmp {

struct LifecycleCounts {
  std::atomic<std::uint64_t> threadsCreated{0}, threadsReclaimed{0};
  std::atomic<std::uint64_t> regionsCreated{0}, regionsReclaimed{0};
  std::atomic<std::uint64_t> implicitCreated{0}, implicitReclaimed{0};
  std::atomic<std::uint64_t> tasksCreated{0}, tasksCompleted{0}, tasksCancelled{0};
  std::atomic<std::uint64_t> tasksReclaimed{0}, tasksRetained{0}, peakRetained{0};
  std::atomic<std::uint64_t> liveTasks{0}, peakLive{0};

  void created() {
    ++tasksCreated;
    increment(liveTasks, peakLive);
    increment(tasksRetained, peakRetained);
  }

private:
  static void increment(std::atomic<std::uint64_t>& count, std::atomic<std::uint64_t>& peak) {
    auto value = ++count;
    auto old = peak.load();
    while (old < value && !peak.compare_exchange_weak(old, value)) {}
  }
};

// One store per binding region. A caller holds the region alive while using
// any returned context. No task owns its region or its consumer metadata.
template <typename Metadata>
class TaskStorage {
public:
  using Task = TaskContext<Metadata>;

  explicit TaskStorage(LifecycleCounts& counts) : counts(counts) {}

  ~TaskStorage() {
    counts.tasksReclaimed += tasks.size();
    counts.tasksRetained -= tasks.size();
    counts.liveTasks -= unfinished;
  }

  Task* create(TaskId id, TaskFlags flags, ParallelId parallel, TaskId creator) {
    auto state = std::make_unique<State>(id, flags, parallel, creator);
    auto* task = &state->context;
    std::lock_guard<std::mutex> guard(lock);
    tasks.emplace(task, std::move(state));
    ++unfinished;
    if (!flags.merged) ++expectedTerminals;
    counts.created();
    return task;
  }

  bool hasOutstanding() const {
    std::lock_guard<std::mutex> guard(lock);
    return expectedTerminals != 0;
  }

  // Records are stable while the caller retains this store's region.
  const Task* lookup(const void* key) const {
    std::lock_guard<std::mutex> guard(lock);
    auto it = tasks.find(key);
    return it == tasks.end() ? nullptr : &it->second->context;
  }

  struct Transition {
    Task* prior = nullptr;
    Task* next = nullptr;
    bool switched = false;
  };

  // Validate both associations before mutating either state. In particular,
  // fulfillment can run on an unrelated thread and has no next task.
  Transition schedule(Task* implicit, Task* current, const void* from, TaskStatus status,
                      const void* to) {
    std::lock_guard<std::mutex> guard(lock);
    State* prior = find(from);
    State* next = find(to);
    Task* a = prior ? &prior->context : (from == implicit ? implicit : nullptr);
    Task* b = next ? &next->context : (to == implicit ? implicit : nullptr);
    if (!a || (to && !b) || a == b || (prior && prior->terminal())) return {};

    if (status == TaskStatus::EarlyFulfill || status == TaskStatus::LateFulfill) {
      if (to || !prior || prior->fulfilled ||
          (status == TaskStatus::LateFulfill) != (prior->phase == Phase::Detached)) return {};
      prior->fulfilled = true;
      if (status == TaskStatus::LateFulfill) finish(*prior, false);
      return {a, nullptr, false};
    }
    if (status == TaskStatus::TaskwaitComplete) {
      if (to || !prior || !a->flags->taskwait) return {};
      finish(*prior, false);
      return {a, nullptr, false};
    }
    // LLVM also reports discarded tasks with the still-running task as next.
    // Preserve that association without suspending or resuming the caller.
    if (status == TaskStatus::Cancel && prior && (!to || b == current) && a != current &&
        (prior->phase == Phase::Created || prior->phase == Phase::Suspended)) {
      finish(*prior, true);
      return {a, b, false};
    }
    if (!b || a != current || (prior && prior->phase != Phase::Running)) return {};
    if (next && next->phase != Phase::Created && next->phase != Phase::Suspended) return {};

    const bool suspend = status == TaskStatus::Switch || status == TaskStatus::Yield;
    if (suspend) {
      if (prior) prior->phase = Phase::Suspended;
    } else if (prior && status == TaskStatus::Detach && !prior->fulfilled) {
      prior->phase = Phase::Detached;
    } else if (prior && (status == TaskStatus::Complete || status == TaskStatus::Cancel)) {
      finish(*prior, status == TaskStatus::Cancel);
    } else {
      return {};
    }

    if (next) {
      // Returning to a suspended parent after completion is not a new parent edge.
      if (suspend && (next->phase == Phase::Created ||
                      (b->flags->untied && a->schedulingParent != b->id)))
        b->schedulingParent = a->id;
      next->phase = Phase::Running;
    }
    return {a, b, true};
  }

private:
  enum class Phase { Created, Running, Suspended, Detached, Completed, Cancelled };

  struct State {
    Task context;
    Phase phase = Phase::Created;
    bool fulfilled = false;

    State(TaskId id, TaskFlags flags, ParallelId parallel, TaskId creator)
        : context{id, flags, parallel, creator} {}

    bool terminal() const { return phase == Phase::Completed || phase == Phase::Cancelled; }
  };

  State* find(const void* key) {
    auto it = tasks.find(key);
    return it == tasks.end() ? nullptr : it->second.get();
  }

  void finish(State& state, bool cancel) {
    state.phase = cancel ? Phase::Cancelled : Phase::Completed;
    --unfinished;
    if (!state.context.flags->merged) --expectedTerminals;
    --counts.liveTasks;
    if (cancel) ++counts.tasksCancelled;
    else ++counts.tasksCompleted;
  }

  LifecycleCounts& counts;
  mutable std::mutex lock;
  std::unordered_map<const void*, std::unique_ptr<State>> tasks;
  std::size_t unfinished = 0;
  std::size_t expectedTerminals = 0;
};

} // namespace romp::openmp

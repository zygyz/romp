#include "RegistrationProbe.h"
#include "OpenMP/Decoder/OMPT/LifecycleCallbacks.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace {
using namespace romp::openmp;

struct Observer : probe::Recorder {
  using Context = ExecutionContext<Observer>;
  enum class Kind {
    Explicit, Workshare, Parallel, Teams, Implementation, Taskwait, Taskgroup, Reduction, Count
  };
  struct Scope {
    Kind kind;
    Callback source;
    TaskId task;
    ParallelId parallel;
  };
  struct ThreadMetadata {
    std::vector<ParallelId> regions;
    std::vector<Scope> scopes;
  };
  struct Pairs {
    std::atomic<unsigned> regions{0}, waits{0};
  };
  Pairs pairs[static_cast<unsigned>(Kind::Count)];
  std::atomic<unsigned> probes{0}, errors{0}, creates{0}, completions{0}, switches{0};
  std::atomic<unsigned> delegated{0}, discarded{0}, leagueTasks{0}, helperTargets{0};

  void onDiagnostic(const Context&, const Diagnostic& issue) {
    ++errors;
    std::fprintf(stderr, "lifecycle problem=%d callback=%d raw=%llu\n", int(issue.problem),
                 issue.source ? int(*issue.source) : -1,
                 static_cast<unsigned long long>(issue.rawValue.value_or(0)));
  }

  void onEvent(const Context& c, const EventInfo&, const Thread& event) {
    assert(c.thread && c.thread->id != ThreadId::Unknown);
    if (event.endpoint == Endpoint::Begin) {
      c.thread->metadata = new ThreadMetadata;
    } else {
      assert(c.thread->metadata->scopes.empty() && c.thread->metadata->regions.empty());
      delete c.thread->metadata;
      c.thread->metadata = nullptr;
    }
  }

  void checkSync(const Context& c, const EventInfo& info, Kind kind, Endpoint endpoint,
                 SyncPhase phase = SyncPhase::Region) {
    assert(info.fidelity == Fidelity::Complete && c.thread && c.task);
    assert(c.thread->currentTask == c.task->id);
    auto& state = *c.thread->metadata;
    const auto executing = state.regions.empty() ? ParallelId::Unknown : state.regions.back();
    if (!c.parallel) {
      assert(state.regions.empty() && c.task->parallel == ParallelId::Unknown);
    } else if (c.parallel->id != executing) {
      // The league can supply the reduction scope while the team executes it.
      assert(kind == Kind::Reduction || kind == Kind::Implementation);
      assert(c.parallel->kind == ParallelKind::League && c.task->parallel == executing);
      assert(state.regions.size() >= 2 && state.regions[state.regions.size() - 2] == c.parallel->id);
    }
    const bool wait = phase == SyncPhase::Wait;
    const auto source = kind == Kind::Reduction ? Callback::Reduction :
                        wait ? Callback::SyncRegionWait : Callback::SyncRegion;
    assert(info.source == source);
    auto& stack = state.scopes;
    auto checkTop = [&](Callback expected) {
      assert(!stack.empty());
      const auto& top = stack.back();
      assert(top.kind == kind && top.source == expected);
      assert(top.task == c.task->id && top.parallel == executing);
    };
    if (endpoint == Endpoint::Begin) {
      if (wait) checkTop(Callback::SyncRegion);
      stack.push_back({kind, source, c.task->id, executing});
    } else {
      assert(endpoint == Endpoint::End);
      checkTop(source);
      stack.pop_back();
      auto& count = pairs[static_cast<unsigned>(kind)];
      if (wait) ++count.waits;
      else ++count.regions;
    }
  }

  void onEvent(const Context& c, const EventInfo& info, const Barrier& event) {
    Kind kind;
    switch (event.kind) {
      case BarrierKind::Explicit: kind = Kind::Explicit; break;
      case BarrierKind::ImplicitWorkshare: kind = Kind::Workshare; break;
      case BarrierKind::ImplicitParallel: kind = Kind::Parallel; break;
      case BarrierKind::Teams: kind = Kind::Teams; break;
      case BarrierKind::Implementation: kind = Kind::Implementation; break;
      default: assert(false && "unexpected LLVM 19 fixture barrier"); return;
    }
    checkSync(c, info, kind, event.endpoint, event.phase);
  }

  void onEvent(const Context& c, const EventInfo& info, const Taskwait& event) {
    checkSync(c, info, Kind::Taskwait, event.endpoint, event.phase);
  }

  void onEvent(const Context& c, const EventInfo& info, const Taskgroup& event) {
    checkSync(c, info, Kind::Taskgroup, event.endpoint, event.phase);
  }

  void onEvent(const Context& c, const EventInfo& info, const Reduction& event) {
    checkSync(c, info, Kind::Reduction, event.endpoint);
  }

  void onEvent(const Context& c, const EventInfo&, const Parallel& event) {
    assert(c.parallel && c.parallel->encounteringTask == c.task->id);
    if (event.endpoint == Endpoint::End) assert(c.parallel->actualSize);
  }

  void onEvent(const Context& c, const EventInfo&, const ImplicitTask& event) {
    assert(c.thread->currentTask == c.task->id);
    if (c.parallel) {
      auto& regions = c.thread->metadata->regions;
      if (event.endpoint == Endpoint::Begin) regions.push_back(c.parallel->id);
      if (event.endpoint == Endpoint::End) {
        assert(!regions.empty() && regions.back() == c.parallel->id);
        regions.pop_back();
      }
      assert(c.task->parallel == c.parallel->id);
      assert(c.parallel->actualSize && c.task->creator == c.parallel->encounteringTask);
      assert((event.flags.kind == TaskKind::Initial) == (c.parallel->kind == ParallelKind::League));
      if (event.flags.kind == TaskKind::Initial && event.endpoint == Endpoint::Begin)
        ++leagueTasks;
    } else {
      assert(event.flags.kind == TaskKind::Initial && c.task->parallel == ParallelId::Unknown);
    }
  }

  void onEvent(const Context& c, const EventInfo&, const TaskCreate&) {
    assert(c.task->creator == c.relatedTask->id);
    assert(c.thread->currentTask != TaskId::Unknown && c.thread->currentTask != c.task->id);
    if (c.thread->currentTask != c.relatedTask->id) {
      assert(c.task->parallel == c.relatedTask->parallel);
      ++delegated;
    }
    ++creates;
  }

  void onEvent(const Context& c, const EventInfo&, const TaskSchedule& event) {
    assert(c.task->id == event.prior);
    if (c.relatedTask) {
      assert(c.relatedTask->id == event.next && c.thread->currentTask == event.next);
      if (event.priorStatus == TaskStatus::Cancel && c.task->schedulingParent == TaskId::Unknown)
        ++discarded;
      else
        ++switches;
    }
    if (event.priorStatus == TaskStatus::Complete) ++completions;
  }

  void onFinalize() {
    assert(!errors);
    constexpr const char* names[] = {"explicit", "workshare", "parallel", "teams",
                                     "implementation", "taskwait", "taskgroup", "reduction"};
    static_assert(std::size(names) == static_cast<unsigned>(Kind::Count));
    std::printf("sync");
    for (unsigned i = 0; i < std::size(names); ++i)
      std::printf(" %s=%u/%u", names[i], pairs[i].regions.load(), pairs[i].waits.load());
    std::puts("");
  }
};

using Decoder = ompt::LifecycleCallbacks<Observer>;
// The linked fixture may run C++ static destructors before OMPT finalization.
struct Tool {
  Observer observer;
  Decoder decoder;
  explicit Tool(ompt_function_lookup_t lookup) : decoder(observer, lookup) {}
};
Tool* tool;

int initialize(ompt_function_lookup_t lookup, int, ompt_data_t* data) {
  tool = new Tool(lookup);
  data->ptr = tool;
  auto& observer = tool->observer;
  auto callbacks = probe::handlers();
  tool->decoder.install(callbacks);
  ompt::registerCallbacks(lookup, callbacks, EventSink(observer));
  for (auto id : {ompt_callback_thread_begin, ompt_callback_thread_end,
                  ompt_callback_parallel_begin, ompt_callback_parallel_end,
                  ompt_callback_implicit_task, ompt_callback_task_create,
                  ompt_callback_task_schedule, ompt_callback_sync_region,
                  ompt_callback_sync_region_wait, ompt_callback_reduction})
    assert(observer.result(id) == Registration::Always);
  return 1;
}

void finalize(ompt_data_t* data) {
  std::unique_ptr<Tool> owner(static_cast<Tool*>(data->ptr));
  auto& observer = owner->observer;
  owner->decoder.finalize();
  const auto& c = owner->decoder.statistics();
  assert(c.threadsCreated && c.threadsCreated == c.threadsReclaimed);
  assert(c.regionsCreated == c.regionsReclaimed);
  assert(c.implicitCreated && c.implicitCreated == c.implicitReclaimed);
  assert(c.tasksCreated == observer.creates && c.tasksCreated == c.tasksReclaimed);
  assert(!c.tasksRetained && !c.liveTasks);
  std::printf("lifecycle probes=%u regions=%lu tasks=%u completed=%u switches=%u "
              "delegated=%u cancelled=%lu discarded=%u league=%u helpers=%u peak=%lu\n",
              observer.probes.load(), c.regionsCreated.load(), observer.creates.load(),
              observer.completions.load(), observer.switches.load(), observer.delegated.load(),
              c.tasksCancelled.load(), observer.discarded.load(), observer.leagueTasks.load(),
              observer.helperTargets.load(), c.peakRetained.load());
  data->ptr = tool = nullptr;
}
} // namespace

namespace fixture {
extern "C" void probe(const char* site, int size, int rank) {
  auto context = tool->decoder.current();
  assert(context.thread && context.task && context.thread->currentTask == context.task->id);
  auto snapshot = tool->decoder.validateCurrent();
  assert(snapshot.size == size && snapshot.rank == rank);
  if (!std::strcmp(site, "target-helper")) {
    assert(context.task->flags->target && context.parallel);
    assert(context.task->parallel != context.parallel->id);
    assert(context.task->schedulingParent != context.task->creator);
    ++tool->observer.helperTargets;
  }
  ++tool->observer.probes;
}
} // namespace fixture

extern "C" ompt_start_tool_result_t* ompt_start_tool(unsigned, const char*) {
  static ompt_start_tool_result_t tool{initialize, finalize, {}};
  return &tool;
}

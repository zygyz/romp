#include "RegistrationProbe.h"
#include "OpenMP/Decoder/OMPT/LifecycleCallbacks.h"

#include <cstdio>
#include <cstring>
#include <memory>

namespace {
using namespace romp::openmp;

struct Observer : probe::Recorder {
  using Context = ExecutionContext<Observer>;
  std::atomic<unsigned> probes{0}, errors{0}, creates{0}, completions{0}, switches{0};
  std::atomic<unsigned> delegated{0}, discarded{0}, leagueTasks{0}, helperTargets{0};

  void onDiagnostic(const Context&, const Diagnostic& issue) {
    ++errors;
    std::fprintf(stderr, "lifecycle problem=%d callback=%d raw=%llu\n", int(issue.problem),
                 issue.source ? int(*issue.source) : -1,
                 static_cast<unsigned long long>(issue.rawValue.value_or(0)));
  }

  void onEvent(const Context& c, const EventInfo&, const Thread&) {
    assert(c.thread && c.thread->id != ThreadId::Unknown);
  }

  void onEvent(const Context& c, const EventInfo&, const Parallel& event) {
    assert(c.parallel && c.parallel->encounteringTask == c.task->id);
    if (event.endpoint == Endpoint::End) assert(c.parallel->actualSize);
  }

  void onEvent(const Context& c, const EventInfo&, const ImplicitTask& event) {
    assert(c.thread->currentTask == c.task->id);
    if (c.parallel) {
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

  void onFinalize() { assert(!errors); }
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
                  ompt_callback_task_schedule})
    assert(observer.result(id) == Registration::Always);
  return 1;
}

void finalize(ompt_data_t* data) {
  std::unique_ptr<Tool> owner(static_cast<Tool*>(data->ptr));
  auto& observer = owner->observer;
  owner->decoder.finalize();
  const auto& c = owner->decoder.statistics();
  assert(c.threadsCreated && c.threadsCreated == c.threadsReclaimed);
  assert(c.regionsCreated && c.regionsCreated == c.regionsReclaimed);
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

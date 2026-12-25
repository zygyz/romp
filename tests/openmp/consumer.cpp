#include "OpenMP/Decoder/EventSink.h"

#include <cassert>
#include <type_traits>
#include <vector>

#ifdef NDEBUG
#error "Compile the standalone consumer test with assertions enabled"
#endif

namespace {
using namespace romp::openmp;

static_assert(!std::is_convertible_v<ThreadId, TaskId>);
static_assert(!std::is_convertible_v<ParallelId, TaskId>);
static_assert(!std::is_convertible_v<ThreadId, ParallelId>);
static_assert(!std::is_convertible_v<TaskId, std::uint64_t>);
static_assert(static_cast<unsigned>(Callback::Count) == 37);
static_assert(!isEventPayload<void*> && !isEventPayload<Diagnostic>);
static_assert(isEventPayload<RuntimeError> && isEventPayload<TargetMap>);

struct Recorder {
  struct ThreadMetadata { unsigned events = 0; };
  struct TaskMetadata { unsigned chunks = 0; };
  struct ParallelMetadata { unsigned barriers = 0; };
  using Context = ExecutionContext<Recorder>;

  std::vector<Registration> registrations;
  std::vector<Barrier> barriers;
  std::vector<Fidelity> fidelity;
  Dependences dependences;
  TargetMap mapping{};
  TaskMetadata taskData;
  bool diagnosed = false;
  bool finalized = false;

  void onCapability(const Capability& capability) {
    assert(capability.callback == Callback::SyncRegion);
    registrations.push_back(capability.result);
  }

  void onEvent(const Context& context, const EventInfo& info, const Barrier& barrier) {
    ++context.thread->metadata->events;
    ++context.parallel->metadata->barriers;
    assert(info.source == (barrier.phase == SyncPhase::Wait
                              ? Callback::SyncRegionWait : Callback::SyncRegion));
    barriers.push_back(barrier);
    fidelity.push_back(info.fidelity);
  }

  void onEvent(const Context& context, const EventInfo&, const TaskSchedule& schedule) {
    assert(context.task->id == schedule.prior);
    assert(context.relatedTask->id == schedule.next);
    assert(context.relatedTask->creator != context.relatedTask->schedulingParent);
    assert(context.relatedTask->schedulingParent == schedule.prior);
    context.relatedTask->metadata = &taskData;
  }

  void onEvent(const Context& context, const EventInfo&, const Chunk& chunk) {
    assert(chunk.kind == ChunkKind::Taskloop && chunk.start == 0 && chunk.iterations == 4);
    assert(context.task->metadata == &taskData);
    ++context.task->metadata->chunks;
  }

  void onEvent(const Context&, const EventInfo&, const Dependences& list) {
    dependences = list;
  }

  void onEvent(const Context&, const EventInfo& info, const TargetMap& map) {
    assert(info.source == Callback::TargetMapEmi);
    mapping = map;
  }

  void onDiagnostic(const Context& context, const Diagnostic& diagnostic) {
    assert(!context.thread && !context.task && !context.parallel);
    assert(diagnostic.problem == Problem::UnknownKind && diagnostic.rawValue == 987);
    assert(diagnostic.fidelity == Fidelity::Invalid);
    diagnosed = true;
  }

  void onFinalize() {
    assert(diagnosed);
    finalized = true;
  }
};

static_assert(!std::is_polymorphic_v<EventSink<Recorder>>);
static_assert(!std::is_assignable_v<decltype((Recorder::Context{}.task->id)), TaskId>);

void testDelivery() {
  Recorder recorder;
  EventSink sink(recorder);
  const std::vector results = {Registration::Error, Registration::Never,
                               Registration::Impossible, Registration::Sometimes,
                               Registration::SometimesPaired, Registration::Always};
  for (auto result : results) sink.capability({Callback::SyncRegion, result});
  assert(recorder.registrations == results);

  Recorder::ThreadMetadata threadData;
  Recorder::ParallelMetadata parallelData;
  ThreadContext<Recorder::ThreadMetadata> thread{ThreadId{1}, ThreadKind::Worker};
  ParallelContext<Recorder::ParallelMetadata> team{ParallelId{1}, TaskId{1}, 4, 2};
  thread.metadata = &threadData;
  team.metadata = &parallelData;
  const Recorder::Context context{&thread, nullptr, &team};
  assert(context.parallel->requestedSize == 4 && context.parallel->actualSize == 2);
  assert(context.thread->currentTask == TaskId::Unknown);

  sink.event(context, {Callback::SyncRegion, Fidelity::Complete},
             Barrier{BarrierKind::ImplicitParallel, SyncPhase::Region, Endpoint::Begin});
  assert(threadData.events == 1);
  sink.event(context, {Callback::SyncRegionWait, Fidelity::Recovered},
             Barrier{BarrierKind::ImplicitParallel, SyncPhase::Wait, Endpoint::BeginEnd});
  sink.event(context, {Callback::SyncRegion, Fidelity::Incomplete},
             Barrier{BarrierKind::ImplicitParallel, SyncPhase::Region, Endpoint::End});
  assert(threadData.events == 3 && parallelData.barriers == 3);
  assert(recorder.barriers[0].endpoint == Endpoint::Begin);
  assert(recorder.barriers[1].phase == SyncPhase::Wait);
  assert(recorder.barriers[1].endpoint == Endpoint::BeginEnd);
  assert(recorder.barriers[2].endpoint == Endpoint::End);
  assert((recorder.fidelity == std::vector{Fidelity::Complete, Fidelity::Recovered,
                                          Fidelity::Incomplete}));

  sink.diagnostic({}, {Problem::UnknownKind, Fidelity::Invalid, Callback::Dispatch, 987});
  assert(recorder.diagnosed && recorder.barriers.size() == 3);
  sink.finalize();
  assert(recorder.finalized);
}

void testOwnership() {
  Recorder recorder;
  EventSink sink(recorder);
  {
    TaskContext<Recorder::TaskMetadata> prior{TaskId{2}};
    TaskContext<Recorder::TaskMetadata> next{TaskId{3}, TaskFlags{TaskKind::Explicit},
                                             ParallelId{1}, TaskId{1}, prior.id};
    sink.event({nullptr, &prior, nullptr, &next}, {Callback::TaskSchedule, Fidelity::Complete},
               TaskSchedule{prior.id, TaskStatus::Switch, next.id});
    const Recorder::Context context{nullptr, &next};
    sink.event(context, {Callback::Dispatch, Fidelity::Complete}, Chunk{ChunkKind::Taskloop, 0, 4});
    Dependences list{{{DependenceKind::InOut, 42}}};
    sink.event(context, {Callback::Dependences, Fidelity::Complete}, list);
    list.items.front().variable = 0;
    TargetMap mapping{7, {{0x1000, 0x2000, 32}}};
    mapping.items.front().to = true;
    sink.event({}, {Callback::TargetMapEmi, Fidelity::Complete}, mapping);
    mapping.items.clear();
  }
  assert(recorder.taskData.chunks == 1);
  assert(recorder.dependences.items.at(0).variable == 42);
  assert(recorder.mapping.targetId == 7 && recorder.mapping.items.at(0).to);
  assert(recorder.mapping.items.at(0).deviceAddress == 0x2000);
}

// A second consumer can select different metadata and handle payloads generically.
struct Counter {
  using ThreadMetadata = unsigned;
  using TaskMetadata = unsigned;
  using ParallelMetadata = unsigned;

  template <typename Payload>
  void onEvent(const ExecutionContext<Counter>& context, const EventInfo&, const Payload&) {
    ++*context.thread->metadata;
  }
};

void testAlternateConsumer() {
  Counter counter;
  EventSink sink(counter);
  unsigned count = 0;
  ThreadContext<unsigned> thread{ThreadId{2}};
  thread.metadata = &count;
  const EventInfo info{Callback::SyncRegion, Fidelity::Complete};
  sink.event({&thread}, info, Taskwait{SyncPhase::Region, Endpoint::Begin});
  sink.event({&thread}, info, Taskgroup{SyncPhase::Region, Endpoint::Begin});
  assert(count == 2);
}
} // namespace

int main() {
  testDelivery();
  testOwnership();
  testAlternateConsumer();
}

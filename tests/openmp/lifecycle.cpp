#include "OpenMP/Decoder/OMPT/LifecycleCallbacks.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <future>
#include <thread>
#include <variant>
#include <vector>

#ifdef NDEBUG
#error "Lifecycle checks require assertions"
#endif

namespace {
using namespace romp::openmp;
using namespace romp::openmp::ompt;

struct Consumer {
  struct TaskMetadata { unsigned visits = 0; };
  using ThreadMetadata = void;
  using ParallelMetadata = void;
  using Context = ExecutionContext<Consumer>;

  TaskMetadata data;
  std::vector<Problem> issues;
  std::optional<Diagnostic> lastIssue;
  std::optional<Parallel> lastParallel;
  Fidelity parallelFidelity = Fidelity::Complete;
  std::promise<void>* entered = nullptr;
  std::future<void> resume;
  bool finalized = false;
  bool recovered = false;
  struct Sync {
    EventInfo info;
    ThreadId thread;
    TaskId task;
    ParallelId parallel;
    std::variant<Barrier, Taskwait, Taskgroup, Reduction> payload;
  };
  std::vector<Sync> sync;

  void onDiagnostic(const Context&, const Diagnostic& issue) {
    issues.push_back(issue.problem);
    lastIssue = issue;
  }
  void onFinalize() { finalized = true; }

  template <typename Event>
  void onEvent(const Context& c, const EventInfo& info, const Event& event) {
    if constexpr (std::is_constructible_v<decltype(Sync::payload), Event>) {
      sync.push_back({info, c.thread ? c.thread->id : ThreadId::Unknown,
                      c.task ? c.task->id : TaskId::Unknown,
                      c.parallel ? c.parallel->id : ParallelId::Unknown, event});
    }
  }

  void onEvent(const Context&, const EventInfo& info, const Parallel& event) {
    lastParallel = event;
    parallelFidelity = info.fidelity;
  }

  void onEvent(const Context& c, const EventInfo& info, const TaskCreate&) {
    assert(c.task->creator == c.relatedTask->id);
    recovered = info.fidelity == Fidelity::Recovered;
    c.task->metadata = &data;
  }

  void onEvent(const Context& c, const EventInfo&, const TaskSchedule& event) {
    if (event.priorStatus == TaskStatus::Complete && c.task->flags->target && entered) {
      assert(c.relatedTask->id == c.thread->currentTask);
      entered->set_value();
      resume.wait();
      assert(c.task->id == event.prior && c.task->parallel != c.parallel->id);
      ++c.task->metadata->visits;
    }
    if (event.priorStatus == TaskStatus::LateFulfill && entered) {
      assert(!c.thread && !c.relatedTask);
      entered->set_value();
      resume.wait();
      assert(c.task->id == event.prior && c.task->parallel == c.parallel->id);
      ++c.task->metadata->visits;
    }
  }
};

constexpr int parallelFlags = int(ompt_parallel_team | ompt_parallel_invoker_program);

struct Fixture {
  Consumer consumer;
  LifecycleCallbacks<Consumer> decoder;
  CallbackHandlers cb{};
  ompt_data_t primary{}, root{}, region{}, implicit{};

  explicit Fixture(ompt_function_lookup_t lookup = nullptr) : decoder(consumer, lookup) {
    decoder.install(cb);
    cb.ompt_callback_thread_begin(ompt_thread_initial, &primary);
    cb.ompt_callback_implicit_task(ompt_scope_begin, nullptr, &root, 1, 1, ompt_task_initial);
  }

  auto syncHandlers() const {
    return std::array{
      std::pair{Callback::SyncRegion, cb.ompt_callback_sync_region},
      std::pair{Callback::SyncRegionWait, cb.ompt_callback_sync_region_wait},
      std::pair{Callback::Reduction, cb.ompt_callback_reduction}
    };
  }

  void begin(unsigned size = 1) {
    cb.ompt_callback_parallel_begin(&root, nullptr, &region, 8, parallelFlags, nullptr);
    cb.ompt_callback_implicit_task(ompt_scope_begin, &region, &implicit, size, 0, ompt_task_implicit);
    auto context = decoder.current();
    assert(context.parallel->actualSize == size && context.parallel->requestedSize == 8);
  }

  void end() {
    unsigned size = decoder.current().parallel->actualSize.value();
    cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &implicit, size, 0, ompt_task_implicit);
    cb.ompt_callback_parallel_end(&region, &root, parallelFlags, nullptr);
    assert(!region.ptr && !implicit.ptr && decoder.current().task == root.ptr);
  }

  void finish() {
    cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &root, 0, 1, ompt_task_initial);
    cb.ompt_callback_thread_end(&primary);
    decoder.finalize();
    auto& stats = decoder.statistics();
    assert(consumer.finalized && !stats.tasksRetained && !stats.liveTasks);
    assert(stats.threadsCreated == stats.threadsReclaimed);
    assert(stats.regionsCreated == stats.regionsReclaimed);
    assert(stats.implicitCreated == stats.implicitReclaimed);
    assert(stats.tasksCreated == stats.tasksReclaimed);
  }
};

void testIdentity() {
  Identity<TaskId> ids;
  std::vector<TaskId> values(4000);
  std::vector<std::thread> threads;
  for (unsigned n = 0; n < 4; ++n) {
    threads.emplace_back([&, n] {
      for (unsigned i = n; i < values.size(); i += 4) values[i] = ids.allocate();
    });
  }
  for (auto& thread : threads) thread.join();
  std::sort(values.begin(), values.end());
  for (unsigned i = 0; i < values.size(); ++i) assert(values[i] == TaskId{i + 1});
  Identity<TaskId> last(UINT64_MAX);
  assert(last.allocate() == TaskId{UINT64_MAX});
  assert(last.allocate() == TaskId::Unknown && last.allocate() == TaskId::Unknown);
}

void testMigrationAndDelayedEnd() {
  Fixture f;
  f.begin(2);
  auto& cb = f.cb;
  assert(cb.ompt_callback_sync_region && cb.ompt_callback_sync_region_wait);
  auto& stats = f.decoder.statistics();
  ompt_data_t task{};
  auto creator = f.decoder.current().task->id;
  auto team = f.decoder.current().parallel->id;
  cb.ompt_callback_task_create(&f.implicit, nullptr, &task, ompt_task_explicit | ompt_task_untied,
                               0, nullptr);
  cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &task);
  auto id = f.decoder.current().task->id;
  cb.ompt_callback_task_schedule(&task, ompt_task_yield, &f.implicit);
  std::promise<void> completed, closed;
  std::thread worker([&] {
    ompt_data_t thread{}, workerTask{};
    cb.ompt_callback_thread_begin(ompt_thread_worker, &thread);
    cb.ompt_callback_implicit_task(ompt_scope_begin, &f.region, &workerTask, 2, 1, ompt_task_implicit);
    auto parent = f.decoder.current().task->id;
    cb.ompt_callback_task_schedule(&workerTask, ompt_task_switch, &task);
    auto current = f.decoder.current().task;
    assert(current->id == id && current->creator == creator && parent != creator);
    assert(current->schedulingParent == parent && current->flags->untied);
    ++current->metadata->visits;
    cb.ompt_callback_task_schedule(&task, ompt_task_complete, &workerTask);
    constexpr auto kind = ompt_sync_region_barrier_implicit_parallel;
    cb.ompt_callback_sync_region(kind, ompt_scope_begin, &f.region, &workerTask, nullptr);
    cb.ompt_callback_sync_region_wait(kind, ompt_scope_begin, nullptr, &workerTask, nullptr);
    completed.set_value();
    closed.get_future().wait();
    assert(f.decoder.current().parallel->id == team);
    cb.ompt_callback_sync_region_wait(kind, ompt_scope_end, nullptr, &workerTask, nullptr);
    cb.ompt_callback_sync_region(kind, ompt_scope_end, nullptr, &workerTask, nullptr);
    assert(f.consumer.sync.size() == 4);
    for (unsigned i = 0; i < 4; ++i) {
      const auto& record = f.consumer.sync[i];
      bool wait = i == 1 || i == 2;
      assert(record.info.source == (wait ? Callback::SyncRegionWait : Callback::SyncRegion));
      assert(record.info.fidelity == Fidelity::Complete && !record.info.codeAddress);
      assert(record.thread == f.decoder.current().thread->id);
      assert(record.parallel == team && record.task == parent);
      const auto& barrier = std::get<Barrier>(record.payload);
      assert(barrier.kind == BarrierKind::ImplicitParallel);
      assert(barrier.phase == (wait ? SyncPhase::Wait : SyncPhase::Region));
      assert(barrier.endpoint == (i < 2 ? Endpoint::Begin : Endpoint::End));
    }
    cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &workerTask, 0, 1, ompt_task_implicit);
    cb.ompt_callback_thread_end(&thread);
  });
  completed.get_future().wait();
  f.end();
  assert(stats.tasksCompleted == 1 && stats.tasksRetained == 1 && !stats.regionsReclaimed);
  closed.set_value();
  worker.join();
  assert(stats.tasksReclaimed == 1 && stats.regionsReclaimed == 1);
  assert(f.consumer.data.visits == 1);
  f.finish();
  assert(f.consumer.issues.empty());
}

void testDetached() {
  Fixture f;
  f.begin();
  auto& cb = f.cb;
  auto& stats = f.decoder.statistics();
  ompt_data_t early{}, late{};
  cb.ompt_callback_task_create(&f.implicit, nullptr, &early, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &early);
  cb.ompt_callback_task_schedule(&early, ompt_task_early_fulfill, nullptr);
  assert(f.decoder.current().task == early.ptr && stats.liveTasks == 1);
  cb.ompt_callback_task_schedule(&early, ompt_task_complete, &f.implicit);
  cb.ompt_callback_task_create(&f.implicit, nullptr, &late, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &late);
  cb.ompt_callback_task_schedule(&late, ompt_task_detach, &f.implicit);
  assert(stats.tasksCompleted == 1 && stats.liveTasks == 1);
  // Hold consumer delivery open while the primary releases the last frame.
  std::promise<void> entered, release;
  f.consumer.entered = &entered;
  f.consumer.resume = release.get_future();
  std::thread external([&] {
    cb.ompt_callback_task_schedule(&late, ompt_task_late_fulfill, nullptr);
  });
  entered.get_future().wait();
  f.end();
  assert(stats.tasksCompleted == 2 && stats.tasksRetained == 2 && !stats.regionsReclaimed);
  release.set_value();
  external.join();
  assert(stats.tasksReclaimed == 2 && f.consumer.data.visits == 1);
  f.finish();
  assert(f.consumer.issues.empty());
}

void testSynchronization() {
  Fixture f;
  f.begin();
  auto& records = f.consumer.sync;
  auto current = f.decoder.current();
  const std::pair<ompt_sync_region_t, BarrierKind> barriers[] = {
    {ompt_sync_region_barrier, BarrierKind::Generic},
    {ompt_sync_region_barrier_implicit, BarrierKind::Implicit},
    {ompt_sync_region_barrier_explicit, BarrierKind::Explicit},
    {ompt_sync_region_barrier_implementation, BarrierKind::Implementation},
    {ompt_sync_region_barrier_implicit_workshare, BarrierKind::ImplicitWorkshare},
    {ompt_sync_region_barrier_implicit_parallel, BarrierKind::ImplicitParallel}
  };
  for (auto raw : {ompt_scope_begin, ompt_scope_end}) {
    const auto endpoint = raw == ompt_scope_begin ? Endpoint::Begin : Endpoint::End;
    for (const auto& callback : f.syncHandlers()) {
      const auto source = callback.first;
      auto handler = callback.second;
      assert(handler);
      auto emit = [&](ompt_sync_region_t kind) -> const auto& {
        records.clear();
        const bool finalEnd = kind == ompt_sync_region_barrier_implicit_parallel &&
                              source == Callback::SyncRegion && raw == ompt_scope_end;
        handler(kind, raw, finalEnd ? nullptr : &f.region, &f.implicit, &f);
        assert(records.size() == 1);
        const auto& record = records.front();
        assert(record.info.source == source && record.info.fidelity == Fidelity::Complete);
        assert(record.info.codeAddress == reinterpret_cast<std::uintptr_t>(&f));
        assert(record.thread == current.thread->id && record.task == current.task->id);
        assert(record.parallel == current.parallel->id);
        return record.payload;
      };
      if (source == Callback::Reduction) {
        assert(std::get<Reduction>(emit(ompt_sync_region_reduction)).endpoint == endpoint);
        continue;
      }
      const auto phase = source == Callback::SyncRegion ? SyncPhase::Region : SyncPhase::Wait;
      for (auto [kind, expected] : barriers) {
        auto barrier = std::get<Barrier>(emit(kind));
        assert(barrier.kind == expected && barrier.phase == phase && barrier.endpoint == endpoint);
      }
      auto wait = std::get<Taskwait>(emit(ompt_sync_region_taskwait));
      assert(wait.phase == phase && wait.endpoint == endpoint);
      auto group = std::get<Taskgroup>(emit(ompt_sync_region_taskgroup));
      assert(group.phase == phase && group.endpoint == endpoint);
    }
  }
  f.end();
  f.finish();
  assert(f.consumer.issues.empty());
}

void testMalformedSync() {
  Fixture f;
  f.begin();
  auto& consumer = f.consumer;
  auto reject = [&](ompt_callback_sync_region_t handler, Callback source, ompt_sync_region_t kind,
                    ompt_scope_endpoint_t endpoint, Problem problem, unsigned raw) {
    auto before = consumer.issues.size();
    handler(kind, endpoint, &f.region, &f.implicit, nullptr);
    assert(consumer.sync.empty() && consumer.issues.size() == before + 1);
    const auto& issue = consumer.lastIssue.value();
    assert(issue.source == source && issue.problem == problem);
    assert(issue.fidelity == Fidelity::Invalid && issue.rawValue == raw);
  };
  for (auto [source, handler] : f.syncHandlers()) {
    const auto valid = source == Callback::Reduction ? ompt_sync_region_reduction :
                                                       ompt_sync_region_taskgroup;
    const auto wrong = source == Callback::Reduction ? ompt_sync_region_taskwait :
                                                       ompt_sync_region_reduction;
    reject(handler, source, wrong, ompt_scope_begin, Problem::MalformedPayload, wrong);
    reject(handler, source, ompt_sync_region_t(11), ompt_scope_end, Problem::UnknownKind, 11);
    reject(handler, source, valid, ompt_scope_endpoint_t(0), Problem::UnknownKind, 0);
    reject(handler, source, valid, ompt_scope_beginend, Problem::MalformedPayload, ompt_scope_beginend);
  }
  f.end();
  f.finish();
}

void testSyncAssociations() {
  Fixture f;
  auto& cb = f.cb;
  auto& consumer = f.consumer;
  std::thread unregistered([&] {
    cb.ompt_callback_reduction(ompt_sync_region_reduction, ompt_scope_begin, nullptr, nullptr, nullptr);
  });
  unregistered.join();
  assert(consumer.sync.empty() && consumer.issues == std::vector{Problem::MissingContext});
  assert(consumer.lastIssue->source == Callback::Reduction);
  assert(consumer.lastIssue->fidelity == Fidelity::Invalid);
  cb.ompt_callback_sync_region(ompt_sync_region_taskwait, ompt_scope_begin, nullptr, &f.root, nullptr);
  assert(consumer.sync.back().task == f.decoder.current().task->id);
  assert(consumer.sync.back().parallel == ParallelId::Unknown && consumer.issues.size() == 1);
  assert(consumer.sync.back().info.fidelity == Fidelity::Complete);
  f.begin();
  const auto current = f.decoder.current();
  const auto team = current.parallel->id;
  const auto id = current.task->id;
  auto check = [&](ompt_data_t* parallel, ompt_data_t* task, ParallelId expectedTeam,
                   TaskId expectedTask, Fidelity fidelity) {
    auto before = consumer.issues.size();
    consumer.sync.clear();
    cb.ompt_callback_sync_region_wait(ompt_sync_region_barrier_implicit_parallel, ompt_scope_end,
                                      parallel, task, nullptr);
    assert(consumer.sync.size() == 1 && consumer.issues.size() == before + 1);
    const auto& record = consumer.sync.front();
    assert(record.task == expectedTask && record.parallel == expectedTeam);
    assert(record.info.fidelity == fidelity && record.info.source == Callback::SyncRegionWait);
    const auto& issue = consumer.lastIssue.value();
    assert(issue.source == Callback::SyncRegionWait && issue.fidelity == fidelity);
    assert(issue.problem == (fidelity == Fidelity::Invalid ? Problem::ConflictingContext :
                                                            Problem::MissingContext));
    assert(f.decoder.current().task == current.task && f.decoder.current().parallel == current.parallel);
  };
  ompt_data_t empty{}, foreign{};
  foreign.ptr = &foreign;
  check(&empty, &f.implicit, ParallelId::Unknown, id, Fidelity::Incomplete);
  check(&foreign, &f.implicit, ParallelId::Unknown, id, Fidelity::Invalid);
  check(&f.region, &f.root, team, TaskId::Unknown, Fidelity::Invalid);
  check(&f.region, nullptr, team, TaskId::Unknown, Fidelity::Incomplete);
  check(nullptr, &foreign, ParallelId::Unknown, TaskId::Unknown, Fidelity::Invalid);
  check(nullptr, &empty, ParallelId::Unknown, TaskId::Unknown, Fidelity::Incomplete);
  cb.ompt_callback_sync_region(ompt_sync_region_barrier_implicit_parallel, ompt_scope_begin,
                               nullptr, &f.implicit, nullptr);
  assert(consumer.sync.back().info.fidelity == Fidelity::Incomplete);
  assert(consumer.sync.back().parallel == ParallelId::Unknown);
  f.end();
  f.finish();
}

void testBarrierContexts() {
  Fixture f;
  auto& cb = f.cb;
  auto& consumer = f.consumer;
  constexpr auto parallel = ompt_sync_region_barrier_implicit_parallel;
  auto invalid = [&](ompt_sync_region_t kind, ompt_scope_endpoint_t endpoint,
                     ompt_data_t* region, ompt_data_t* task) {
    auto before = consumer.issues.size();
    consumer.sync.clear();
    cb.ompt_callback_sync_region(kind, endpoint, region, task, nullptr);
    assert(consumer.issues.size() == before + 1 && consumer.sync.size() == 1);
    assert(consumer.lastIssue->problem == Problem::ConflictingContext);
    assert(consumer.lastIssue->source == Callback::SyncRegion);
    assert(consumer.lastIssue->fidelity == Fidelity::Invalid);
    assert(consumer.sync.back().info.fidelity == Fidelity::Invalid);
  };
  invalid(parallel, ompt_scope_begin, nullptr, &f.root);
  f.begin();
  invalid(ompt_sync_region_barrier_teams, ompt_scope_begin, &f.region, &f.implicit);
  invalid(parallel, ompt_scope_end, &f.region, &f.implicit);
  ompt_data_t empty{}, task{};
  invalid(parallel, ompt_scope_end, &empty, &f.implicit);
  cb.ompt_callback_task_create(&f.implicit, nullptr, &task, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &task);
  invalid(parallel, ompt_scope_begin, &f.region, &task);
  invalid(ompt_sync_region_barrier_implicit_workshare, ompt_scope_begin, &f.region, &task);
  invalid(ompt_sync_region_barrier_explicit, ompt_scope_begin, &f.region, &task);
  invalid(parallel, ompt_scope_end, nullptr, &task);
  assert(consumer.sync.back().parallel == ParallelId::Unknown);
  cb.ompt_callback_task_schedule(&task, ompt_task_complete, &f.implicit);
  f.end();
  f.finish();
}

void testRootAndMerged() {
  Fixture f;
  auto& cb = f.cb;
  ompt_data_t rootTask{}, cancelled{}, merged{}, wait{};
  cb.ompt_callback_task_create(&f.root, nullptr, &rootTask, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&f.root, ompt_task_switch, &rootTask);
  cb.ompt_callback_task_schedule(&rootTask, ompt_task_complete, &f.root);
  f.begin();
  cb.ompt_callback_task_create(&f.implicit, nullptr, &merged,
                               ompt_task_explicit | ompt_task_merged, 0, nullptr);
  cb.ompt_callback_task_create(&f.implicit, nullptr, &cancelled, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&cancelled, ompt_task_cancel, nullptr);
  cb.ompt_callback_task_create(&f.implicit, nullptr, &wait, ompt_task_taskwait, 1, nullptr);
  cb.ompt_callback_task_schedule(&wait, ompt_taskwait_complete, nullptr);
  assert(f.decoder.current().task == f.implicit.ptr);
  f.end();
  auto& stats = f.decoder.statistics();
  assert(stats.tasksRetained == 1 && stats.tasksCancelled == 1 && stats.tasksCompleted == 2);
  assert(stats.peakRetained == 4 && stats.peakLive == 2);
  f.finish();
  assert(f.consumer.issues.empty());
}

void testIncomplete() {
  Fixture f;
  auto& cb = f.cb;
  f.begin();
  ompt_data_t task{}, unknown{};
  unknown.ptr = &unknown;
  cb.ompt_callback_task_create(&f.implicit, nullptr, &task, ompt_task_explicit, 0, nullptr);
  auto saved = task.ptr;
  cb.ompt_callback_task_create(&f.implicit, nullptr, &task, ompt_task_explicit, 0, nullptr);
  assert(task.ptr == saved);
  cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &unknown);
  assert(f.decoder.current().task == f.implicit.ptr);
  assert(f.decoder.validateCurrent().task == Availability::Missing);
  f.end();
  assert(!f.decoder.statistics().regionsReclaimed);
  f.finish();
  assert((f.consumer.issues == std::vector{Problem::ConflictingContext, Problem::InvalidTransition,
          Problem::MissingInquiry, Problem::IncompleteLifetime, Problem::IncompleteLifetime}));
}

void testNestedTasks() {
  Fixture f;
  f.begin();
  auto& cb = f.cb;
  ompt_data_t parent{}, child{}, nested{}, inner{};
  cb.ompt_callback_task_create(&f.implicit, nullptr, &parent, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &parent);
  auto creator = f.decoder.current().task->id;
  cb.ompt_callback_parallel_begin(&parent, nullptr, &nested, 1, parallelFlags, nullptr);
  cb.ompt_callback_implicit_task(ompt_scope_beginend, &nested, &inner, 1, 0, ompt_task_implicit);
  assert(!inner.ptr && f.decoder.current().task->id == creator);
  cb.ompt_callback_parallel_end(&nested, &parent, parallelFlags, nullptr);
  cb.ompt_callback_task_create(&parent, nullptr, &child, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&parent, ompt_task_complete, &f.implicit);
  cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &child);
  assert(f.decoder.current().task->creator == creator);
  assert(f.decoder.current().task->schedulingParent != creator);
  cb.ompt_callback_task_schedule(&child, ompt_task_complete, &f.implicit);
  f.end();
  f.finish();
  assert(f.consumer.issues.empty());
}

void testDelegatedCreateAndDiscard() {
  Fixture f;
  f.begin();
  auto& cb = f.cb;
  auto& stats = f.decoder.statistics();
  ompt_data_t parent{}, helper{}, sibling{}, unrelated{}, rejected{};
  cb.ompt_callback_task_create(&f.implicit, nullptr, &parent, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_create(&f.implicit, nullptr, &unrelated, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &parent);
  auto creator = f.decoder.current().task->id;
  cb.ompt_callback_task_create(&parent, nullptr, &helper, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_schedule(&parent, ompt_task_switch, &helper);
  cb.ompt_callback_task_create(&unrelated, nullptr, &rejected, ompt_task_explicit, 0, nullptr);
  assert(!rejected.ptr);
  cb.ompt_callback_task_create(&parent, nullptr, &sibling, ompt_task_explicit, 0, nullptr);
  assert(sibling.ptr && f.decoder.current().task == helper.ptr);
  cb.ompt_callback_task_schedule(&sibling, ompt_task_cancel, &rejected);
  cb.ompt_callback_task_schedule(&sibling, ompt_task_cancel, &unrelated);
  assert(!stats.tasksCancelled && f.decoder.current().task == helper.ptr);
  cb.ompt_callback_task_schedule(&sibling, ompt_task_cancel, &helper);
  assert(stats.tasksCancelled == 1 && f.decoder.current().task == helper.ptr);
  cb.ompt_callback_task_schedule(&sibling, ompt_task_cancel, &helper);
  assert(stats.tasksCancelled == 1 && f.decoder.current().task->creator == creator);
  cb.ompt_callback_task_schedule(&helper, ompt_task_complete, &parent);
  cb.ompt_callback_task_schedule(&parent, ompt_task_complete, &f.implicit);
  cb.ompt_callback_task_schedule(&unrelated, ompt_task_cancel, &f.implicit);
  assert(stats.tasksCancelled == 2 && stats.tasksCompleted == 2);
  f.end();
  f.finish();
  assert((f.consumer.issues == std::vector{Problem::ConflictingContext, Problem::MissingContext,
                                          Problem::InvalidTransition, Problem::InvalidTransition}));
}

void testLeague() {
  Fixture f;
  auto& cb = f.cb;
  const int flags = ompt_parallel_league | ompt_parallel_invoker_runtime;
  ompt_data_t league{}, initial{}, nested{}, inner{};
  cb.ompt_callback_parallel_begin(&f.root, nullptr, &league, 1, flags, nullptr);
  cb.ompt_callback_implicit_task(ompt_scope_begin, &league, &initial, 1, 0, ompt_task_initial);
  auto id = f.decoder.current().parallel->id;
  assert(f.decoder.current().task->parallel == id);
  // A user team with a missing worker still fails the participant check.
  cb.ompt_callback_parallel_begin(&initial, nullptr, &nested, 2, parallelFlags, nullptr);
  cb.ompt_callback_implicit_task(ompt_scope_begin, &nested, &inner, 2, 0, ompt_task_implicit);
  cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &inner, 2, 0, ompt_task_implicit);
  cb.ompt_callback_parallel_end(&nested, &initial, parallelFlags, nullptr);
  assert(f.decoder.current().parallel->id == id && f.decoder.current().task == initial.ptr);
  auto barrier = [&](SyncPhase phase, ompt_scope_endpoint_t raw) {
    const bool wait = phase == SyncPhase::Wait;
    auto handler = wait ? cb.ompt_callback_sync_region_wait : cb.ompt_callback_sync_region;
    handler(ompt_sync_region_barrier_teams, raw, raw == ompt_scope_begin ? &league : nullptr,
            &initial, nullptr);
    const auto& record = f.consumer.sync.back();
    const auto& event = std::get<Barrier>(record.payload);
    assert(record.info.source == (wait ? Callback::SyncRegionWait : Callback::SyncRegion));
    assert(record.info.fidelity == Fidelity::Complete);
    assert(record.parallel == id && record.task == f.decoder.current().task->id);
    assert(event.kind == BarrierKind::Teams && event.phase == phase);
    assert(event.endpoint == (raw == ompt_scope_begin ? Endpoint::Begin : Endpoint::End));
  };
  barrier(SyncPhase::Region, ompt_scope_begin);
  barrier(SyncPhase::Wait, ompt_scope_begin);
  barrier(SyncPhase::Wait, ompt_scope_end);
  barrier(SyncPhase::Region, ompt_scope_end);
  cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &initial, 0, 0, ompt_task_initial);
  cb.ompt_callback_parallel_end(&league, &f.root, flags, nullptr);
  assert(!f.decoder.current().parallel && f.decoder.current().task == f.root.ptr);
  assert(f.decoder.statistics().regionsReclaimed == 1);
  f.finish();
  assert((f.consumer.issues == std::vector{Problem::IncompleteLifetime, Problem::IncompleteLifetime}));
}

void testLeagueReduction() {
  Fixture f;
  auto& cb = f.cb;
  constexpr int flags = ompt_parallel_league | ompt_parallel_invoker_runtime;
  constexpr int runtime = int(ompt_parallel_team | ompt_parallel_invoker_runtime);
  ompt_data_t league{}, initial{}, team{}, inner{}, foreign{};
  foreign.ptr = &foreign;
  cb.ompt_callback_parallel_begin(&f.root, nullptr, &league, 1, flags, nullptr);
  cb.ompt_callback_implicit_task(ompt_scope_begin, &league, &initial, 1, 0, ompt_task_initial);
  auto id = f.decoder.current().parallel->id;
  for (int invoker : {runtime, parallelFlags}) {
    cb.ompt_callback_parallel_begin(&initial, nullptr, &team, 1, invoker, nullptr);
    cb.ompt_callback_implicit_task(ompt_scope_begin, &team, &inner, 1, 0, ompt_task_implicit);
    auto current = f.decoder.current();
    auto check = [&](ompt_callback_sync_region_t handler, ompt_sync_region_t kind,
                     ompt_data_t* region, bool valid) {
      auto before = f.consumer.issues.size();
      f.consumer.sync.clear();
      handler(kind, ompt_scope_begin, region, &inner, nullptr);
      assert(f.consumer.sync.size() == 1);
      const auto& record = f.consumer.sync.front();
      assert(record.task == current.task->id && f.decoder.current().parallel == current.parallel);
      assert(record.parallel == (valid ? id : ParallelId::Unknown));
      assert(record.info.fidelity == (valid ? Fidelity::Complete : Fidelity::Invalid));
      assert(f.consumer.issues.size() == before + (valid ? 0 : 1));
      if (!valid) assert(f.consumer.lastIssue->problem == Problem::ConflictingContext);
    };
    check(cb.ompt_callback_reduction, ompt_sync_region_reduction, &league, invoker == runtime);
    check(cb.ompt_callback_sync_region, ompt_sync_region_barrier_implementation,
          &league, invoker == runtime);
    check(cb.ompt_callback_reduction, ompt_sync_region_reduction, &foreign, false);
    check(cb.ompt_callback_sync_region, ompt_sync_region_taskwait, &league, false);
    cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &inner, 1, 0, ompt_task_implicit);
    cb.ompt_callback_parallel_end(&team, &initial, invoker, nullptr);
  }
  cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &initial, 0, 0, ompt_task_initial);
  cb.ompt_callback_parallel_end(&league, &f.root, flags, nullptr);
  f.finish();
}

void testTargetHelper() {
  Fixture f;
  f.begin();
  auto& cb = f.cb;
  auto& stats = f.decoder.statistics();
  ompt_data_t target{}, ordinary{};
  cb.ompt_callback_task_create(&f.implicit, nullptr, &ordinary, ompt_task_explicit, 0, nullptr);
  cb.ompt_callback_task_create(&f.implicit, nullptr, &target, ompt_task_target | ompt_task_untied,
                               0, nullptr);
  auto binding = f.decoder.current().parallel->id;
  std::promise<void> entered, release;
  f.consumer.entered = &entered;
  f.consumer.resume = release.get_future();
  std::thread helper([&] {
    ompt_data_t thread{}, root{}, team{}, implicit{};
    cb.ompt_callback_thread_begin(ompt_thread_initial, &thread);
    cb.ompt_callback_implicit_task(ompt_scope_begin, nullptr, &root, 1, 1, ompt_task_initial);
    cb.ompt_callback_parallel_begin(&root, nullptr, &team, 1, parallelFlags, nullptr);
    cb.ompt_callback_implicit_task(ompt_scope_begin, &team, &implicit, 1, 0, ompt_task_implicit);
    auto caller = f.decoder.current().task->id;
    cb.ompt_callback_task_schedule(&implicit, ompt_task_switch, &ordinary);
    assert(f.decoder.current().task->id == caller);
    cb.ompt_callback_task_schedule(&implicit, ompt_task_switch, &target);
    auto current = f.decoder.current();
    assert(current.task == target.ptr && current.task->schedulingParent == caller);
    assert(current.task->parallel == binding && current.parallel->id != binding);
    cb.ompt_callback_sync_region(ompt_sync_region_taskwait, ompt_scope_begin, &team, &target, nullptr);
    const auto& sync = f.consumer.sync.back();
    assert(sync.task == current.task->id && sync.parallel == current.parallel->id);
    assert(sync.info.fidelity == Fidelity::Complete);
    cb.ompt_callback_sync_region(ompt_sync_region_taskwait, ompt_scope_end, &f.region, &target, nullptr);
    const auto& conflict = f.consumer.sync.back();
    assert(conflict.task == current.task->id && conflict.parallel == ParallelId::Unknown);
    assert(conflict.info.fidelity == Fidelity::Invalid);
    cb.ompt_callback_task_schedule(&target, ompt_task_complete, &implicit);
    assert(f.decoder.current().task->id == caller && stats.regionsReclaimed == 1);
    cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &implicit, 1, 0, ompt_task_implicit);
    cb.ompt_callback_parallel_end(&team, &root, parallelFlags, nullptr);
    cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &root, 0, 1, ompt_task_initial);
    cb.ompt_callback_thread_end(&thread);
  });
  entered.get_future().wait();
  cb.ompt_callback_task_schedule(&ordinary, ompt_task_cancel, &f.implicit);
  f.end();
  assert(!stats.regionsReclaimed && stats.tasksRetained == 2);
  release.set_value();
  helper.join();
  assert(stats.regionsReclaimed == 2 && f.consumer.data.visits == 1);
  f.finish();
  assert((f.consumer.issues == std::vector{Problem::InvalidTransition, Problem::ConflictingContext}));
}

void testParallelFlags() {
  auto check = [](unsigned flags, ParallelKind kind, Invoker invoker, Fidelity fidelity) {
    Fixture f;
    auto& cb = f.cb;
    auto& consumer = f.consumer;
    auto checkEvent = [&](Endpoint endpoint, Callback source) {
      assert(consumer.lastParallel && consumer.lastParallel->endpoint == endpoint);
      assert(consumer.lastParallel->kind == kind && consumer.lastParallel->invoker == invoker);
      assert(consumer.parallelFidelity == fidelity);
      if (fidelity == Fidelity::Complete) {
        assert(consumer.issues.empty());
      } else {
        assert(consumer.lastIssue && consumer.lastIssue->source == source);
        assert(consumer.lastIssue->problem == Problem::MalformedPayload);
        assert(consumer.lastIssue->rawValue == flags && consumer.lastIssue->fidelity == fidelity);
      }
    };
    cb.ompt_callback_parallel_begin(&f.root, nullptr, &f.region, 1, int(flags), nullptr);
    checkEvent(Endpoint::Begin, Callback::ParallelBegin);
    assert(consumer.lastParallel->requestedSize == 1);
    int taskKind = kind == ParallelKind::League ? ompt_task_initial : ompt_task_implicit;
    cb.ompt_callback_implicit_task(ompt_scope_beginend, &f.region, &f.implicit, 1, 0, taskKind);
    cb.ompt_callback_parallel_end(&f.region, &f.root, int(flags), nullptr);
    checkEvent(Endpoint::End, Callback::ParallelEnd);
    assert(!f.region.ptr && f.decoder.statistics().regionsReclaimed == 1);
    f.finish();
    assert(consumer.issues.size() == (fidelity == Fidelity::Complete ? 0u : 2u));
  };
  constexpr unsigned team = ompt_parallel_team | ompt_parallel_invoker_program;
  constexpr unsigned league = ompt_parallel_league | ompt_parallel_invoker_runtime;
  check(team, ParallelKind::Team, Invoker::Program, Fidelity::Complete);
  check(league, ParallelKind::League, Invoker::Runtime, Fidelity::Complete);
  check(team | ompt_parallel_league, ParallelKind::Unknown, Invoker::Program, Fidelity::Invalid);
  check(team | ompt_parallel_invoker_runtime, ParallelKind::Team, Invoker::Unknown, Fidelity::Invalid);
  check(team | league, ParallelKind::Unknown, Invoker::Unknown, Fidelity::Invalid);
  check(ompt_parallel_team, ParallelKind::Team, Invoker::Unknown, Fidelity::Incomplete);
  check(ompt_parallel_invoker_runtime, ParallelKind::Unknown, Invoker::Runtime, Fidelity::Incomplete);
  check(team | 0x100u, ParallelKind::Team, Invoker::Program, Fidelity::Incomplete);

  // Missing participants must not soften a contradictory end event.
  Fixture f;
  f.cb.ompt_callback_parallel_begin(&f.root, nullptr, &f.region, 1, parallelFlags, nullptr);
  f.cb.ompt_callback_parallel_end(&f.region, &f.root, int(team | league), nullptr);
  assert(f.consumer.parallelFidelity == Fidelity::Invalid && !f.region.ptr);
  f.finish();
  assert((f.consumer.issues == std::vector{Problem::MalformedPayload, Problem::IncompleteLifetime,
                                          Problem::IncompleteLifetime}));
}

struct QueryInputs {
  int taskResult = 2, parallelResult = 2;
  ompt_data_t *task = nullptr, *taskRegion = nullptr, *region = nullptr;
  int rank = 0, size = 1;
} query;

int fakeTask(int, int*, ompt_data_t** task, ompt_frame_t**, ompt_data_t** region, int* rank) {
  *rank = query.rank;
  *task = query.task;
  *region = query.taskRegion;
  return query.taskResult;
}

int fakeParallel(int, ompt_data_t** region, int* size) {
  *region = query.region;
  *size = query.size;
  return query.parallelResult;
}

void testQueries() {
  Fixture f([](const char* name) {
    if (!std::strcmp(name, "ompt_get_task_info"))
      return reinterpret_cast<ompt_interface_fn_t>(fakeTask);
    assert(!std::strcmp(name, "ompt_get_parallel_info"));
    return reinterpret_cast<ompt_interface_fn_t>(fakeParallel);
  });
  int queryResult = 0;
  for (auto result : {Availability::Absent, Availability::Unavailable,
                      Availability::Available, Availability::Invalid}) {
    query.taskResult = query.parallelResult = queryResult;
    auto snapshot = f.decoder.validateCurrent();
    assert(snapshot.task == result && snapshot.parallel == result);
    if (queryResult != 2) assert(snapshot.size == -1 && snapshot.rank == -1);
    assert(f.decoder.current().task == f.root.ptr);
    ++queryResult;
  }
  assert(f.consumer.issues.size() == 4 && f.consumer.issues[2] == Problem::InquiryMismatch);
  query = {};
  query.task = &f.root;
  ompt_data_t task{};
  f.cb.ompt_callback_task_create(nullptr, nullptr, &task, ompt_task_explicit, 0, nullptr);
  assert(f.consumer.recovered && task.ptr && f.consumer.issues.back() == Problem::MissingContext);
  f.cb.ompt_callback_task_schedule(&f.root, ompt_task_switch, &task);
  f.cb.ompt_callback_task_schedule(&task, ompt_task_complete, &f.root);
  f.begin();
  query.task = &f.implicit;
  query.taskRegion = query.region = &f.region;
  const auto valid = query;
  ompt_data_t wrong{}, child{};
  wrong.ptr = &wrong;
  auto reject = [&] {
    auto before = f.consumer.issues.size();
    f.decoder.validateCurrent();
    assert(f.consumer.issues.size() == before + 1);
    assert(f.consumer.issues.back() == Problem::InquiryMismatch);
    f.cb.ompt_callback_task_create(nullptr, nullptr, &child, ompt_task_explicit, 0, nullptr);
    assert(!child.ptr && f.decoder.statistics().tasksCreated == 1);
    assert(f.decoder.current().task == f.implicit.ptr && f.consumer.issues.size() == before + 2);
    const auto& issue = f.consumer.lastIssue.value();
    assert(issue.problem == Problem::InquiryMismatch && issue.fidelity == Fidelity::Invalid);
    assert(issue.source == Callback::TaskCreate);
    query = valid;
  };
  query.task = &wrong;
  reject();
  query.taskRegion = &wrong;
  reject();
  query.rank = 1;
  reject();
  query.region = &wrong;
  reject();
  query.size = 2;
  reject();
  query.parallelResult = 0;
  reject();
  query.parallelResult = 3;
  reject();
  query.taskResult = 1;
  f.cb.ompt_callback_task_create(nullptr, nullptr, &child, ompt_task_explicit, 0, nullptr);
  assert(!child.ptr && f.consumer.issues.back() == Problem::MissingContext);
  query = valid;
  f.cb.ompt_callback_task_create(nullptr, nullptr, &child, ompt_task_explicit, 0, nullptr);
  assert(child.ptr && f.consumer.recovered && f.decoder.statistics().tasksCreated == 2);
  f.cb.ompt_callback_task_schedule(&f.implicit, ompt_task_switch, &child);
  f.cb.ompt_callback_task_schedule(&child, ompt_task_complete, &f.implicit);
  // A failed optional parallel inquiry supplies no evidence against the task.
  query.parallelResult = 1;
  query.region = &wrong;
  query.size = -1;
  ompt_data_t another{};
  f.cb.ompt_callback_task_create(nullptr, nullptr, &another, ompt_task_explicit, 0, nullptr);
  assert(another.ptr && f.consumer.recovered && f.decoder.statistics().tasksCreated == 3);
  f.cb.ompt_callback_task_schedule(&another, ompt_task_cancel, &f.implicit);
  query = {};
  f.end();
  f.finish();
}
} // namespace

int main() {
  testIdentity();
  testMigrationAndDelayedEnd();
  testSynchronization();
  testMalformedSync();
  testSyncAssociations();
  testBarrierContexts();
  testDetached();
  testRootAndMerged();
  testIncomplete();
  testNestedTasks();
  testDelegatedCreateAndDiscard();
  testLeague();
  testLeagueReduction();
  testTargetHelper();
  testQueries();
  testParallelFlags();
}

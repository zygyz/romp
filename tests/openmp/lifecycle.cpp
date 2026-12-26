#include "OpenMP/Decoder/OMPT/LifecycleCallbacks.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <future>
#include <thread>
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

  void onDiagnostic(const Context&, const Diagnostic& issue) {
    issues.push_back(issue.problem);
    lastIssue = issue;
  }
  void onFinalize() { finalized = true; }

  template <typename Event>
  void onEvent(const Context&, const EventInfo&, const Event&) {}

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
    completed.set_value();
    closed.get_future().wait();
    assert(f.decoder.current().parallel->id == team);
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
  cb.ompt_callback_implicit_task(ompt_scope_end, nullptr, &initial, 0, 0, ompt_task_initial);
  cb.ompt_callback_parallel_end(&league, &f.root, flags, nullptr);
  assert(!f.decoder.current().parallel && f.decoder.current().task == f.root.ptr);
  assert(f.decoder.statistics().regionsReclaimed == 1);
  f.finish();
  assert((f.consumer.issues == std::vector{Problem::IncompleteLifetime, Problem::IncompleteLifetime}));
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
  assert((f.consumer.issues == std::vector{Problem::InvalidTransition}));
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
  testDetached();
  testRootAndMerged();
  testIncomplete();
  testNestedTasks();
  testDelegatedCreateAndDiscard();
  testLeague();
  testTargetHelper();
  testQueries();
  testParallelFlags();
}

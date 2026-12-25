#include <omp-tools.h>

#include <atomic>
#include <cinttypes>
#include <cstdio>

namespace {
using Id = uint64_t;
std::atomic<Id> nextId{1};
thread_local Id threadId, currentTask;

Id id(const ompt_data_t* data) {
  return data ? data->value : 0;
}

void assign(ompt_data_t* data) {
  if (data) data->value = nextId.fetch_add(1, std::memory_order_relaxed);
}

// Each writer owns one slot. Only the OMPT finalizer reads the buffers,
// after thread-end callbacks. No allocation, I/O or locks in event callbacks.
template <typename T, unsigned N>
struct Buffer {
  T rows[N];
  std::atomic<unsigned> used{0};

  void append(const T& row) {
    unsigned i = used.fetch_add(1, std::memory_order_relaxed);
    if (i < N) rows[i] = row;
  }

  void dump() const {
    unsigned count = used.load();
    if (count > N) std::printf("overflow %u\n", count - N);
    for (unsigned i = 0; i < count && i < N; ++i) rows[i].print();
  }
};
static_assert(std::atomic<Id>::is_always_lock_free && std::atomic<unsigned>::is_always_lock_free);

ompt_get_task_info_t getTask;
ompt_get_parallel_info_t getParallel;
ompt_get_thread_data_t getThread;
ompt_get_task_memory_t getMemory;

struct Task {
  int result = -1;
  Id task = 0, team = 0;
  int flags = 0, rank = -1;
  bool frame = false, exitFrame = false, hasParallel = false;

  void read(int level) {
    if (!getTask) return;
    ompt_data_t *t = nullptr, *p = nullptr;
    ompt_frame_t* f = nullptr;
    int type = 0, index = -1;
    result = getTask(level, &type, &t, &f, &p, &index);
    if (result != 2) return;
    task = id(t);
    team = id(p);
    hasParallel = p != nullptr;
    flags = type;
    rank = index;
    frame = f != nullptr;
    exitFrame = f && f->exit_frame.ptr;
  }

  void print() const {
    std::printf(" %d %" PRIu64 " %" PRIu64 " %d %d %d %d %d",
                result, task, team, flags, rank, frame, exitFrame, hasParallel);
  }
};

struct Parallel {
  int result = -1;
  Id team = 0;
  int size = 0;
  bool hasParallel = false;

  void read(int level) {
    if (!getParallel) return;
    ompt_data_t* p = nullptr;
    int n = 0;
    result = getParallel(level, &p, &n);
    if (result != 2) return;
    team = id(p);
    hasParallel = p != nullptr;
    size = n;
  }

  void print() const {
    std::printf(" %d %" PRIu64 " %d %d", result, team, size, hasParallel);
  }
};

struct Snapshot {
  Id thread = 0;
  Task task, parent;
  Parallel team, outer;
  int memory = -1;
  bool address = false;
  size_t bytes = 0;

  void read() {
    team.read(0);
    task.read(0);
    if (getThread) thread = id(getThread());
    parent.read(1);
    outer.read(1);
    if (!getMemory) return;
    void* base = nullptr;
    size_t size = 0;
    memory = getMemory(&base, &size, 0);
    // 0 means last block, 1 means more blocks. For size 0 the
    // address is unspecified, including for implicit tasks.
    if (memory == 0 || memory == 1) {
      bytes = size;
      address = size && base;
    }
  }

  void print() const {
    std::printf(" %" PRIu64, thread);
    task.print();
    parent.print();
    team.print();
    outer.print();
    std::printf(" %d %d %zu", memory, address, bytes);
  }
};

struct Sample {
  const char* site;  // Fixture string literals live through finalization.
  Id thread, task;
  int size, rank;
  Snapshot first, second;

  void print() const {
    std::printf("sample %s %" PRIu64 " %" PRIu64 " %d %d", site, thread, task, size, rank);
    first.print();
    second.print();
    std::putchar('\n');
  }
};
Buffer<Sample, 4096> samples;

struct Event {
  const char* name;
  Id thread, team, task;
  int kind, endpoint;
  Id a, b;
  bool hasParallel;

  void print() const {
    std::printf("event %s %" PRIu64 " %" PRIu64 " %" PRIu64 " %d %d %" PRIu64 " %" PRIu64 " %d\n",
                name, thread, team, task, kind, endpoint, a, b, hasParallel);
  }
};
Buffer<Event, 16384> events;

void record(const char* name, ompt_data_t* p, ompt_data_t* t, int kind = 0,
            int endpoint = 0, Id a = 0, Id b = 0) {
  events.append({name, threadId, id(p), id(t), kind, endpoint, a, b, p != nullptr});
}

void threadBegin(ompt_thread_t kind, ompt_data_t* data) {
  assign(data);
  threadId = id(data);
  record("thread_begin", nullptr, nullptr, kind);
}

void threadEnd(ompt_data_t*) {
  record("thread_end", nullptr, nullptr);
}

void parallelBegin(ompt_data_t* t, const ompt_frame_t*, ompt_data_t* p,
                   unsigned requested, int flags, const void*) {
  assign(p);
  record("parallel_begin", p, t, flags, 0, requested);
}

void parallelEnd(ompt_data_t* p, ompt_data_t* t, int flags, const void*) {
  currentTask = id(t);
  record("parallel_end", p, t, flags);
}

void implicit(ompt_scope_endpoint_t end, ompt_data_t* p, ompt_data_t* t,
              unsigned size, unsigned index, int flags) {
  if (end == ompt_scope_begin) {
    assign(t);
    currentTask = id(t);
  }
  record("implicit_task", p, t, flags, end, size, index);
  // Match ROMP's callback inquiry sites separately from application probes.
  if (!(flags & ompt_task_initial) && (end == ompt_scope_begin || index == 0)) {
    Task parent;
    parent.read(1);
    record("parent_query", p, t, parent.result, end, parent.task, parent.team);
  }
}

void taskCreate(ompt_data_t* parent, const ompt_frame_t*, ompt_data_t* task,
                int flags, int deps, const void*) {
  assign(task);
  record("task_create", nullptr, task, flags, 0, id(parent), deps);
}

void schedule(ompt_data_t* prior, ompt_task_status_t status, ompt_data_t* next) {
  currentTask = id(next);
  record("task_schedule", nullptr, prior, status, 0, currentTask);
}

void dependences(ompt_data_t* t, const ompt_dependence_t* deps, int count) {
  record("dependences", nullptr, t, count && deps ? deps[0].dependence_type : 0, 0, count);
  Parallel team;
  team.read(0);
  record("parallel_query", nullptr, t, team.result, 0, team.team, team.size);
}

void edge(ompt_data_t* source, ompt_data_t* sink) {
  record("task_dependence", nullptr, source, 0, 0, id(sink));
}

void work(ompt_work_t kind, ompt_scope_endpoint_t end, ompt_data_t* p,
          ompt_data_t* t, uint64_t count, const void*) {
  record("work", p, t, kind, end, count);
}

void syncRegion(ompt_sync_region_t kind, ompt_scope_endpoint_t end,
                ompt_data_t* p, ompt_data_t* t, const void*) {
  record("sync_region", p, t, kind, end);
}

void reduction(ompt_sync_region_t kind, ompt_scope_endpoint_t end,
               ompt_data_t* p, ompt_data_t* t, const void*) {
  record("reduction", p, t, kind, end);
}

void acquired(ompt_mutex_t kind, ompt_wait_id_t, const void*) {
  record("mutex_acquired", nullptr, nullptr, kind);
}

void released(ompt_mutex_t kind, ompt_wait_id_t, const void*) {
  record("mutex_released", nullptr, nullptr, kind);
}

void dispatch(ompt_data_t* p, ompt_data_t* t, ompt_dispatch_t kind, ompt_data_t instance) {
  Id start = 0, iterations = 0;
  switch (kind) {
    case ompt_dispatch_ws_loop_chunk:
    case ompt_dispatch_taskloop_chunk:
    case ompt_dispatch_distribute_chunk:
      if (auto* chunk = static_cast<const ompt_dispatch_chunk_t*>(instance.ptr)) {
        start = chunk->start;
        iterations = chunk->iterations;
      }
      break;
    case ompt_dispatch_iteration:
      start = instance.value;
      break;
    case ompt_dispatch_section:
      start = reinterpret_cast<uintptr_t>(instance.ptr);
      break;
  }
  record("dispatch", p, t, kind, 0, start, iterations);
}

int initialize(ompt_function_lookup_t lookup, int, ompt_data_t*) {
  auto set = reinterpret_cast<ompt_set_callback_t>(lookup("ompt_set_callback"));
  if (!set) return 0;
  getTask = reinterpret_cast<ompt_get_task_info_t>(lookup("ompt_get_task_info"));
  getParallel = reinterpret_cast<ompt_get_parallel_info_t>(lookup("ompt_get_parallel_info"));
  getThread = reinterpret_cast<ompt_get_thread_data_t>(lookup("ompt_get_thread_data"));
  getMemory = reinterpret_cast<ompt_get_task_memory_t>(lookup("ompt_get_task_memory"));

#define REGISTER(name, type, fn) do { \
    ompt_callback_##type##_t callback = fn; \
    auto result = set(ompt_callback_##name, reinterpret_cast<ompt_callback_t>(callback)); \
    std::printf("support " #name " %d\n", result); \
  } while (false)
  REGISTER(thread_begin, thread_begin, threadBegin);
  REGISTER(thread_end, thread_end, threadEnd);
  REGISTER(parallel_begin, parallel_begin, parallelBegin);
  REGISTER(parallel_end, parallel_end, parallelEnd);
  REGISTER(implicit_task, implicit_task, implicit);
  REGISTER(task_create, task_create, taskCreate);
  REGISTER(task_schedule, task_schedule, schedule);
  REGISTER(dependences, dependences, dependences);
  REGISTER(task_dependence, task_dependence, edge);
  REGISTER(work, work, work);
  REGISTER(dispatch, dispatch, dispatch);
  REGISTER(sync_region, sync_region, syncRegion);
  REGISTER(reduction, sync_region, reduction);
  REGISTER(mutex_acquired, mutex, acquired);
  REGISTER(mutex_released, mutex, released);
#undef REGISTER
  return 1;
}

void finalize(ompt_data_t*) {
  events.dump();
  samples.dump();
  std::puts("finalized");
}
}  // namespace

extern "C" void probe(const char* site, int size, int rank) {
  Sample sample{site, threadId, currentTask, size, rank, {}, {}};
  sample.first.read();
  sample.second.read();
  samples.append(sample);
}

extern "C" ompt_start_tool_result_t* ompt_start_tool(unsigned version, const char* runtime) {
  std::printf("runtime %u %s\n", version, runtime ? runtime : "unknown");
  static ompt_start_tool_result_t tool{initialize, finalize, {}};
  return &tool;
}

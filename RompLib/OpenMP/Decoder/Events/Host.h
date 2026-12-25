#pragma once

#include "Types.h"

#include <string>
#include <vector>

namespace romp::openmp {

// Identities and persistent attributes are available in the borrowed contexts.
struct Thread {
  Endpoint endpoint;
  ThreadKind kind;
};

struct Parallel {
  Endpoint endpoint;
  ParallelKind kind;
  Invoker invoker;
  std::optional<unsigned> requestedSize;
};

struct ImplicitTask {
  Endpoint endpoint;
  TaskFlags flags;
  std::optional<unsigned> actualSize;
  std::optional<unsigned> index;
};

struct TaskCreate {
  TaskFlags flags;
  std::optional<bool> hasDependences;
};

enum class TaskStatus {
  Unknown, Complete, Yield, Cancel, Detach, EarlyFulfill, LateFulfill, Switch,
  TaskwaitComplete
};

struct TaskSchedule {
  TaskId prior;
  TaskStatus priorStatus;
  TaskId next;
};

enum class DependenceKind {
  Unknown, In, Out, InOut, MutexInOutSet, Source, Sink, InOutSet,
  OutAllMemory, InOutAllMemory
};

struct Dependence {
  DependenceKind kind;
  std::optional<std::uint64_t> variable;
};

struct Dependences {
  std::vector<Dependence> items;
};

struct TaskDependence {
  TaskId source;
  TaskId sink;
};

enum class WorkKind {
  Unknown, Loop, LoopStatic, LoopDynamic, LoopGuided, LoopOther, Sections,
  SingleExecutor, SingleOther, Workshare, Distribute, Taskloop, Scope
};

struct Work {
  WorkKind kind;
  Endpoint endpoint;
  std::optional<std::uint64_t> count;
};

struct Masked {
  Endpoint endpoint;
};

// Distinct dispatch payloads prevent treating a section address as an
// iteration number or retaining a pointer to a transient chunk.
struct Iteration {
  std::uint64_t index;
};

struct Section {
  std::optional<std::uintptr_t> codeAddress;
};

enum class ChunkKind { WorksharingLoop, Taskloop, Distribute };

struct Chunk {
  ChunkKind kind;
  std::uint64_t start;
  std::uint64_t iterations;
};

enum class SyncPhase { Region, Wait };
enum class BarrierKind {
  Unknown, Generic, Implicit, Explicit, Implementation, ImplicitWorkshare,
  ImplicitParallel, Teams
};

struct Barrier {
  BarrierKind kind;
  SyncPhase phase;
  Endpoint endpoint;
};

struct Taskwait {
  SyncPhase phase;
  Endpoint endpoint;
};

struct Taskgroup {
  SyncPhase phase;
  Endpoint endpoint;
};

struct Reduction {
  Endpoint endpoint;
};

enum class MutexKind {
  Unknown, Lock, TestLock, NestLock, TestNestLock, Critical, Atomic, Ordered
};
enum class MutexAction { Initialize, Destroy, Acquire, Acquired, Released };

struct Mutex {
  MutexKind kind;
  MutexAction action;
  std::uint64_t waitId;
  std::optional<unsigned> hint;
  std::optional<unsigned> implementation;
};

struct NestLock {
  Endpoint endpoint;
  std::uint64_t waitId;
};

struct Flush {};

enum class CancelRegion { Unknown, Parallel, Sections, Loop, Taskgroup };
enum class CancelAction { Unknown, Activated, Detected, DiscardedTask };

struct Cancel {
  CancelRegion region;
  CancelAction action;
};

struct ControlTool {
  std::uint64_t command;
  std::uint64_t modifier;
  std::optional<std::uintptr_t> argument;
};

enum class Severity { Unknown, Warning, Fatal };

// A runtime error is an event, distinct from a decoder diagnostic.
struct RuntimeError {
  Severity severity;
  std::string message;
};

} // namespace romp::openmp

#pragma once

#include <cstdint>
#include <optional>

namespace romp::openmp {

// Nonzero IDs are stable within a run. Neither IDs nor addresses imply ordering.
enum class ThreadId : std::uint64_t { Unknown = 0 };
enum class TaskId : std::uint64_t { Unknown = 0 };
enum class ParallelId : std::uint64_t { Unknown = 0 };

// Registration identities, independent of runtime callback numbers. Several
// callbacks can describe the same construct, and one can describe many.
enum class Callback {
  ThreadBegin, ThreadEnd, ParallelBegin, ParallelEnd, TaskCreate, TaskSchedule,
  ImplicitTask, ControlTool, SyncRegionWait, MutexReleased, Dependences,
  TaskDependence, Work, Masked, SyncRegion, LockInit, LockDestroy, MutexAcquire,
  MutexAcquired, NestLock, Flush, Cancel, Reduction, Dispatch, Error,
  DeviceInitialize, DeviceFinalize, DeviceLoad, DeviceUnload,
  Target, TargetDataOp, TargetSubmit, TargetMap,
  TargetEmi, TargetDataOpEmi, TargetSubmitEmi, TargetMapEmi,
  Count
};

enum class Registration {
  Unknown, Error, Never, Impossible, Sometimes, SometimesPaired, Always, NotAttempted
};

struct Capability {
  Callback callback;
  Registration result;
};

enum class Fidelity { Complete, Recovered, Incomplete, Invalid };
enum class Endpoint { Unknown, Begin, End, BeginEnd };

// Addresses are opaque values, never borrowed runtime pointers.
struct EventInfo {
  Callback source;
  Fidelity fidelity;
  std::optional<std::uintptr_t> codeAddress = std::nullopt;
};

enum class Problem {
  UnknownKind, MalformedPayload, MissingContext, ConflictingContext,
  MissingInquiry, UnavailableInformation, InquiryMismatch, UnknownRegistration,
  MissingLookup, MissingSetCallback, MissingHandler,
  InvalidTransition, IncompleteLifetime, IdentityExhausted
};

// A problem can be reported even when no event can safely be delivered.
struct Diagnostic {
  Problem problem;
  Fidelity fidelity;
  std::optional<Callback> source = std::nullopt;
  std::optional<std::uint64_t> rawValue = std::nullopt;
};

enum class ThreadKind { Unknown, Initial, Worker, Other };
enum class TaskKind { Unknown, Initial, Implicit, Explicit };

struct TaskFlags {
  TaskKind kind = TaskKind::Unknown;
  bool target = false;
  bool taskwait = false;
  bool undeferred = false;
  bool untied = false;
  bool final = false;
  bool mergeable = false;
  bool merged = false;
};

enum class ParallelKind { Unknown, Team, League };
enum class Invoker { Unknown, Program, Runtime };

} // namespace romp::openmp

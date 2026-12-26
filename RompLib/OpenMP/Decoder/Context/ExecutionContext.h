#pragma once

#include "../Events/Types.h"

#include <atomic>

namespace romp::openmp {

// The decoder owns the contexts. Only the metadata slot is consumer-writable.
// Consumers own the pointees and synchronize shared metadata access.
template <typename Metadata>
struct ThreadContext {
  const ThreadId id;
  ThreadKind kind = ThreadKind::Unknown;
  TaskId currentTask = TaskId::Unknown;
  mutable Metadata* metadata = nullptr;
};

template <typename Metadata>
struct TaskContext {
  const TaskId id;
  std::optional<TaskFlags> flags = std::nullopt;
  ParallelId parallel = ParallelId::Unknown;
  TaskId creator = TaskId::Unknown;
  // An untied task can acquire a different scheduling parent on resumption.
  std::atomic<TaskId> schedulingParent{TaskId::Unknown};
  mutable Metadata* metadata = nullptr;
};

template <typename Metadata>
struct ParallelContext {
  const ParallelId id;
  TaskId encounteringTask = TaskId::Unknown;
  std::optional<unsigned> requestedSize = std::nullopt;
  std::optional<unsigned> actualSize = std::nullopt;
  ParallelKind kind = ParallelKind::Unknown;
  Invoker invoker = Invoker::Unknown;
  mutable Metadata* metadata = nullptr;
};

// Borrowed only during delivery. A missing association stays null. The event
// task can differ from the thread's current task, e.g. at task creation.
// For create, schedule and dependence edges the two task slots are respectively
// created/creator, prior/next and source/sink.
template <typename Consumer>
struct ExecutionContext {
  const ThreadContext<typename Consumer::ThreadMetadata>* thread = nullptr;
  const TaskContext<typename Consumer::TaskMetadata>* task = nullptr;
  const ParallelContext<typename Consumer::ParallelMetadata>* parallel = nullptr;
  const TaskContext<typename Consumer::TaskMetadata>* relatedTask = nullptr;
};

} // namespace romp::openmp

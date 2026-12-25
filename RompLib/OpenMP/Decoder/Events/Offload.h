#pragma once

#include "Types.h"

#include <cstddef>
#include <string>
#include <vector>

namespace romp::openmp {

struct DeviceInitialize {
  int device;
  std::optional<std::string> type;
  std::optional<std::string> documentation;
};

struct DeviceFinalize {
  int device;
};

struct DeviceLoad {
  int device;
  std::uint64_t moduleId;
  std::optional<std::string> filename;
  std::int64_t offset;
  std::optional<std::uintptr_t> fileAddress;
  std::size_t bytes;
  std::optional<std::uintptr_t> hostAddress;
  std::optional<std::uintptr_t> deviceAddress;
};

struct DeviceUnload {
  int device;
  std::uint64_t moduleId;
};

// Both callback families share semantic payloads. EventInfo preserves the
// source. Operations without a reported endpoint leave it disengaged.
enum class TargetKind { Unknown, Target, EnterData, ExitData, Update };

struct Target {
  TargetKind kind;
  bool nowait;
  Endpoint endpoint;
  int device;
  std::uint64_t targetId;
  TaskId targetTask;
};

enum class DataOperation {
  Unknown, Allocate, TransferToDevice, TransferFromDevice, Delete, Associate,
  Disassociate
};

struct TargetDataOp {
  std::uint64_t targetId;
  std::uint64_t hostOpId;
  std::optional<Endpoint> endpoint;
  TaskId targetTask;
  DataOperation operation;
  bool asynchronous;
  std::optional<std::uintptr_t> source;
  int sourceDevice;
  std::optional<std::uintptr_t> destination;
  int destinationDevice;
  std::size_t bytes;
};

struct TargetSubmit {
  std::uint64_t targetId;
  std::uint64_t hostOpId;
  std::optional<Endpoint> endpoint;
  unsigned requestedTeams;
};

struct Mapping {
  std::optional<std::uintptr_t> hostAddress;
  std::optional<std::uintptr_t> deviceAddress;
  std::size_t bytes;
  bool to = false;
  bool from = false;
  bool allocate = false;
  bool release = false;
  bool remove = false;
  bool implicit = false;
};

struct TargetMap {
  std::uint64_t targetId;
  std::vector<Mapping> items;
};

} // namespace romp::openmp

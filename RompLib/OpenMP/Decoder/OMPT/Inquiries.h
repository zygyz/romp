#pragma once

#include <omp-tools.h>

namespace romp::openmp::ompt {

enum class Availability { Missing, Absent, Unavailable, Available, Invalid };

struct Inquiry {
  Availability task = Availability::Missing;
  Availability parallel = Availability::Missing;
  void* taskAssociation = nullptr;
  void* taskParallel = nullptr;
  void* parallelAssociation = nullptr;
  int rank = -1;
  int size = -1;
};

class Inquiries {
public:
  explicit Inquiries(ompt_function_lookup_t lookup) {
    if (!lookup) return;
    getTask = reinterpret_cast<ompt_get_task_info_t>(lookup("ompt_get_task_info"));
    getParallel = reinterpret_cast<ompt_get_parallel_info_t>(lookup("ompt_get_parallel_info"));
  }

  Inquiry read(int level = 0) const {
    Inquiry result;
    if (getTask) {
      ompt_data_t *task = nullptr, *region = nullptr;
      ompt_frame_t* frame = nullptr;
      int flags = 0, rank = -1;
      result.task = decode(getTask(level, &flags, &task, &frame, &region, &rank));
      if (result.task == Availability::Available) {
        result.taskAssociation = task ? task->ptr : nullptr;
        result.taskParallel = region ? region->ptr : nullptr;
        result.rank = rank;
      }
    }
    if (getParallel) {
      ompt_data_t* region = nullptr;
      int size = -1;
      result.parallel = decode(getParallel(level, &region, &size));
      if (result.parallel == Availability::Available) {
        result.parallelAssociation = region ? region->ptr : nullptr;
        result.size = size;
      }
    }
    return result;
  }

private:
  static Availability decode(int result) {
    switch (result) {
      case 0: return Availability::Absent;
      case 1: return Availability::Unavailable;
      case 2: return Availability::Available;
      default: return Availability::Invalid;
    }
  }

  ompt_get_task_info_t getTask = nullptr;
  ompt_get_parallel_info_t getParallel = nullptr;
};

} // namespace romp::openmp::ompt

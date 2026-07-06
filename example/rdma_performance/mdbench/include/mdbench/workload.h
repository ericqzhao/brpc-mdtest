#pragma once

#include <vector>

#include "mdbench/types.h"

namespace mdbench {

class NamespacePlanner {
 public:
  explicit NamespacePlanner(WorkloadConfig cfg);
  std::vector<WorkerPlan> Build(std::uint32_t worker_count) const;

 private:
  WorkloadConfig cfg_;
};

}  // namespace mdbench

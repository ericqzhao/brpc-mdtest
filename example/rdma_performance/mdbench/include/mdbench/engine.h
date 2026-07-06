#pragma once

#include <memory>
#include <vector>

#include "mdbench/backend.h"
#include "mdbench/barrier.h"
#include "mdbench/phase.h"
#include "mdbench/stats.h"
#include "mdbench/types.h"
#include "mdbench/worker.h"
#include "mdbench/workload.h"

namespace mdbench {

class BenchmarkEngine {
 public:
  explicit BenchmarkEngine(BenchmarkConfig config);
  BenchmarkSummary Run();

 private:
  void Prepare();
  void StartWorkers();
  void RunPhase(const PhaseConfig& phase_cfg);
  void StopWorkers();
  void Export(const BenchmarkSummary& summary) const;

  BenchmarkConfig config_;
  std::unique_ptr<IMetadataBackend> backend_;
  DefaultPhaseExecutor phase_executor_;
  StatisticsAggregator aggregator_;
  std::unique_ptr<ReusableBarrier> barrier_;
  std::unique_ptr<NamespacePlanner> planner_;
  std::vector<WorkerPlan> worker_plans_;
  std::vector<std::unique_ptr<Worker>> workers_;
  BenchmarkSummary summary_;
};

BenchmarkConfig DefaultConfig();

}  // namespace mdbench

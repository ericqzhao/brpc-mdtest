#pragma once

#include <memory>
#include <thread>

#include "mdbench/backend.h"
#include "mdbench/barrier.h"
#include "mdbench/phase.h"
#include "mdbench/stats.h"
#include "mdbench/types.h"

namespace mdbench {

class Worker {
 public:
  Worker(WorkerRuntimeConfig runtime,
         WorkerPlan plan,
         std::unique_ptr<IBackendSession> session,
         const IPhaseExecutor* phase_executor,
         FailurePolicy failure_policy,
         ReusableBarrier* barrier);

  void Start();
  void Join();
  void SetPhase(const PhaseConfig* phase);
  WorkerPhaseMetrics LastMetrics() const;

 private:
  void ThreadMain();
  WorkerPhaseMetrics ExecutePhase(const PhaseConfig& phase);

  WorkerRuntimeConfig runtime_;
  WorkerPlan plan_;
  std::unique_ptr<IBackendSession> session_;
  const IPhaseExecutor* phase_executor_;
  FailurePolicy failure_policy_;
  ReusableBarrier* barrier_;
  const PhaseConfig* current_phase_ = nullptr;
  WorkerPhaseMetrics last_metrics_;
  std::thread thread_;
};

}  // namespace mdbench

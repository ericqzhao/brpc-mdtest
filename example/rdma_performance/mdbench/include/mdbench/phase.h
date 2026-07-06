#pragma once

#include "mdbench/types.h"

namespace mdbench {

class IPhaseExecutor {
 public:
  virtual ~IPhaseExecutor() = default;
  virtual PhasePlan BuildPlan(const PhaseConfig& phase_cfg,
                              const WorkerPlan& worker_plan,
                              const FailurePolicy& failure) const = 0;
};

class DefaultPhaseExecutor final : public IPhaseExecutor {
 public:
  PhasePlan BuildPlan(const PhaseConfig& phase_cfg,
                      const WorkerPlan& worker_plan,
                      const FailurePolicy& failure) const override;
};

MetadataOpType PhaseToOp(PhaseKind kind);

}  // namespace mdbench

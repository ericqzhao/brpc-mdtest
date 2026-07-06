#include "mdbench/phase.h"

namespace mdbench {

MetadataOpType PhaseToOp(PhaseKind kind) {
  switch (kind) {
    case PhaseKind::kPrepareDirs:
      return MetadataOpType::kMkdir;
    case PhaseKind::kCreate:
      return MetadataOpType::kCreate;
    case PhaseKind::kLookup:
      return MetadataOpType::kLookup;
    case PhaseKind::kDelete:
      return MetadataOpType::kDelete;
    case PhaseKind::kInitialization:
    default:
      return MetadataOpType::kCustom;
  }
}

PhasePlan DefaultPhaseExecutor::BuildPlan(const PhaseConfig& phase_cfg,
                                          const WorkerPlan& worker_plan,
                                          const FailurePolicy& failure) const {
  PhasePlan plan;
  plan.kind = phase_cfg.kind;
  plan.name = phase_cfg.name;
  plan.outstanding_requests = phase_cfg.outstanding_requests;
  plan.options.retry = failure.retry.max_retries;
  plan.options.ignore_already_exists = failure.ignore_already_exists;
  plan.options.ignore_not_found = failure.ignore_not_found;

  switch (phase_cfg.kind) {
    case PhaseKind::kPrepareDirs:
      for (const auto& dir : worker_plan.dirs) {
        plan.items.push_back(WorkItem{MetadataOpType::kMkdir, dir, std::nullopt});
      }
      break;
    case PhaseKind::kCreate:
      for (const auto& file : worker_plan.files) {
        plan.items.push_back(WorkItem{MetadataOpType::kCreate, file, std::nullopt});
      }
      break;
    case PhaseKind::kLookup:
      for (const auto& file : worker_plan.files) {
        plan.items.push_back(WorkItem{MetadataOpType::kLookup, file, std::nullopt});
      }
      break;
    case PhaseKind::kDelete:
      for (const auto& file : worker_plan.files) {
        plan.items.push_back(WorkItem{MetadataOpType::kDelete, file, std::nullopt});
      }
      break;
    case PhaseKind::kInitialization:
      break;
  }
  return plan;
}

}  // namespace mdbench

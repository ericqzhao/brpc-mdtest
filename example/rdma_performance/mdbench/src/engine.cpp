#include "mdbench/engine.h"

#include <chrono>
#include <stdexcept>

namespace mdbench {

namespace {

using Clock = std::chrono::steady_clock;

}  // namespace

BenchmarkEngine::BenchmarkEngine(BenchmarkConfig config) : config_(std::move(config)) {}

BenchmarkSummary BenchmarkEngine::Run() {
  Prepare();
  StartWorkers();
  for (const auto& phase : config_.phases) {
    if (phase.enabled) {
      RunPhase(phase);
    }
  }
  StopWorkers();
  Export(summary_);
  return summary_;
}

void BenchmarkEngine::Prepare() {
  backend_ = CreateBuiltinBackend(config_.backend, config_.backend_config);
  if (!backend_) {
    throw std::runtime_error("failed to create backend: " + config_.backend);
  }
  planner_ = std::make_unique<NamespacePlanner>(config_.workload);
  worker_plans_ = planner_->Build(config_.threads);
  barrier_ = std::make_unique<ReusableBarrier>(config_.threads + 1);
}

void BenchmarkEngine::StartWorkers() {
  workers_.clear();
  workers_.reserve(config_.threads);
  for (std::uint32_t i = 0; i < config_.threads; ++i) {
    WorkerRuntimeConfig runtime;
    runtime.worker_id = i;
    runtime.worker_root = worker_plans_[i].worker_root;
    workers_.push_back(std::make_unique<Worker>(
        runtime,
        worker_plans_[i],
        backend_->OpenSession(runtime),
        &phase_executor_,
        config_.failure,
        barrier_.get()));
  }
  for (auto& worker : workers_) {
    worker->Start();
  }
}

void BenchmarkEngine::RunPhase(const PhaseConfig& phase_cfg) {
  for (auto& worker : workers_) {
    worker->SetPhase(&phase_cfg);
  }
  barrier_->ArriveAndWait();
  const auto phase_begin = Clock::now();
  barrier_->ArriveAndWait();
  const auto phase_end = Clock::now();

  const double phase_elapsed =
      std::chrono::duration_cast<std::chrono::duration<double>>(phase_end - phase_begin).count();
  std::vector<WorkerPhaseMetrics> phase_workers;
  phase_workers.reserve(workers_.size());
  for (const auto& worker : workers_) {
    WorkerPhaseMetrics metrics = worker->LastMetrics();
    metrics.metrics.elapsed_sec = phase_elapsed;
    metrics.metrics.ops = phase_elapsed > 0.0 ? metrics.metrics.op_count / phase_elapsed : 0.0;
    phase_workers.push_back(metrics);
    summary_.per_worker_by_phase.push_back(metrics);
  }
  summary_.overall_by_phase.push_back(
      aggregator_.AggregatePhase(phase_cfg.name, PhaseToOp(phase_cfg.kind), phase_elapsed,
                                 phase_workers));
}

void BenchmarkEngine::StopWorkers() {
  for (auto& worker : workers_) {
    worker->SetPhase(nullptr);
  }
  barrier_->ArriveAndWait();
  barrier_->ArriveAndWait();
  for (auto& worker : workers_) {
    worker->Join();
  }
}

void BenchmarkEngine::Export(const BenchmarkSummary& summary) const {
  if (config_.output.console) {
    PrintSummary(summary);
  }
  ExportCsv(summary, config_.output.csv);
  ExportJson(summary, config_.output.json);
}

BenchmarkConfig DefaultConfig() {
  BenchmarkConfig cfg;
  cfg.backend = "memory";
  cfg.threads = 4;
  cfg.workload.root = "/tmp/mdbench";
  cfg.workload.files_per_worker = 1000;
  cfg.workload.dirs_per_worker = 16;
  cfg.output.console = true;
  cfg.phases = {
      PhaseConfig{"prepare_dirs", PhaseKind::kPrepareDirs, true, 1, 1, std::nullopt, true, {}},
      PhaseConfig{"create", PhaseKind::kCreate, true, 1, 1, std::nullopt, true, {}},
      PhaseConfig{"lookup", PhaseKind::kLookup, true, 1, 1, std::nullopt, true, {}},
      PhaseConfig{"delete", PhaseKind::kDelete, true, 1, 1, std::nullopt, true, {}},
  };
  return cfg;
}

}  // namespace mdbench

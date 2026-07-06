#include "mdbench/worker.h"

#include <chrono>

namespace mdbench {

namespace {

using Clock = std::chrono::steady_clock;

OpResult Dispatch(IBackendSession& session, const WorkItem& item, const OpOptions& options) {
  switch (item.op) {
    case MetadataOpType::kMkdir:
      return session.Mkdir(item.target, options);
    case MetadataOpType::kCreate:
      return session.Create(item.target, options);
    case MetadataOpType::kLookup: {
      LookupResult result = session.Lookup(item.target, options);
      return OpResult{result.code, result.success, result.timeout,
                      result.retry_exhausted, result.message};
    }
    case MetadataOpType::kDelete:
      return session.Delete(item.target, options);
    default:
      return OpResult{0, true, false, false, ""};
  }
}

}  // namespace

Worker::Worker(WorkerRuntimeConfig runtime,
               WorkerPlan plan,
               std::unique_ptr<IBackendSession> session,
               const IPhaseExecutor* phase_executor,
               FailurePolicy failure_policy,
               ReusableBarrier* barrier)
    : runtime_(std::move(runtime)),
      plan_(std::move(plan)),
      session_(std::move(session)),
      phase_executor_(phase_executor),
      failure_policy_(std::move(failure_policy)),
      barrier_(barrier) {}

void Worker::Start() {
  thread_ = std::thread(&Worker::ThreadMain, this);
}

void Worker::Join() {
  if (thread_.joinable()) {
    thread_.join();
  }
}

void Worker::SetPhase(const PhaseConfig* phase) {
  current_phase_ = phase;
}

WorkerPhaseMetrics Worker::LastMetrics() const {
  return last_metrics_;
}

void Worker::ThreadMain() {
  while (true) {
    barrier_->ArriveAndWait();
    if (current_phase_ == nullptr) {
      barrier_->ArriveAndWait();
      break;
    }
    last_metrics_ = ExecutePhase(*current_phase_);
    barrier_->ArriveAndWait();
  }
}

WorkerPhaseMetrics Worker::ExecutePhase(const PhaseConfig& phase) {
  const PhasePlan plan = phase_executor_->BuildPlan(phase, plan_, failure_policy_);
  LocalOpRecorder recorder;
  const auto begin = Clock::now();
  for (const auto& item : plan.items) {
    const auto start = Clock::now();
    const OpResult result = Dispatch(*session_, item, plan.options);
    const auto end = Clock::now();
    const auto latency_ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
    recorder.Record(latency_ns, result);
  }
  const auto end = Clock::now();
  const double elapsed_sec =
      std::chrono::duration_cast<std::chrono::duration<double>>(end - begin).count();

  WorkerPhaseMetrics metrics;
  metrics.worker_id = runtime_.worker_id;
  metrics.latency_samples_us = recorder.latency_us_samples;
  metrics.metrics.phase_name = phase.name;
  metrics.metrics.op_type = PhaseToOp(phase.kind);
  metrics.metrics.op_count = recorder.op_count;
  metrics.metrics.error_count = recorder.error_count;
  metrics.metrics.timeout_count = recorder.timeout_count;
  metrics.metrics.elapsed_sec = elapsed_sec;
  metrics.metrics.ops = elapsed_sec > 0.0 ? recorder.op_count / elapsed_sec : 0.0;
  metrics.metrics.avg_latency_us =
      recorder.op_count > 0
          ? static_cast<double>(recorder.total_latency_ns) / 1000.0 / recorder.op_count
          : 0.0;
  metrics.metrics.min_latency_us =
      recorder.op_count > 0 ? static_cast<double>(recorder.min_latency_ns) / 1000.0 : 0.0;
  metrics.metrics.max_latency_us =
      recorder.op_count > 0 ? static_cast<double>(recorder.max_latency_ns) / 1000.0 : 0.0;
  return metrics;
}

}  // namespace mdbench

#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "mdbench/types.h"

namespace mdbench {

struct LocalOpRecorder {
  std::uint64_t op_count = 0;
  std::uint64_t error_count = 0;
  std::uint64_t timeout_count = 0;
  std::uint64_t total_latency_ns = 0;
  std::uint64_t min_latency_ns = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t max_latency_ns = 0;
  std::vector<std::uint32_t> latency_us_samples;

  void Record(std::uint64_t latency_ns, const OpResult& result);
};

struct PhaseMetrics {
  std::string phase_name;
  MetadataOpType op_type = MetadataOpType::kCustom;
  std::uint64_t op_count = 0;
  std::uint64_t error_count = 0;
  std::uint64_t timeout_count = 0;
  double elapsed_sec = 0.0;
  double ops = 0.0;
  double avg_latency_us = 0.0;
  double min_latency_us = 0.0;
  double max_latency_us = 0.0;
  double p50_us = 0.0;
  double p90_us = 0.0;
  double p95_us = 0.0;
  double p99_us = 0.0;
  double p999_us = 0.0;
};

struct WorkerPhaseMetrics {
  std::uint32_t worker_id = 0;
  PhaseMetrics metrics;
  std::vector<std::uint32_t> latency_samples_us;
};

struct BenchmarkSummary {
  std::vector<PhaseMetrics> overall_by_phase;
  std::vector<WorkerPhaseMetrics> per_worker_by_phase;
};

class StatisticsAggregator {
 public:
  PhaseMetrics AggregatePhase(const std::string& phase_name,
                              MetadataOpType op_type,
                              double elapsed_sec,
                              const std::vector<WorkerPhaseMetrics>& workers) const;
};

void PrintSummary(const BenchmarkSummary& summary);
void ExportCsv(const BenchmarkSummary& summary, const std::string& path);
void ExportJson(const BenchmarkSummary& summary, const std::string& path);

}  // namespace mdbench

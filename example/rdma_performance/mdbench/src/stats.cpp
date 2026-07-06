#include "mdbench/stats.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>

namespace mdbench {

namespace {

double Percentile(std::vector<std::uint32_t> samples, double pct) {
  if (samples.empty()) {
    return 0.0;
  }
  std::sort(samples.begin(), samples.end());
  const double rank = pct * static_cast<double>(samples.size() - 1);
  const std::size_t idx = static_cast<std::size_t>(rank);
  return static_cast<double>(samples[idx]);
}

std::string OpToString(MetadataOpType op) {
  switch (op) {
    case MetadataOpType::kCreate:
      return "create";
    case MetadataOpType::kDelete:
      return "delete";
    case MetadataOpType::kLookup:
      return "lookup";
    case MetadataOpType::kMkdir:
      return "mkdir";
    default:
      return "custom";
  }
}

}  // namespace

void LocalOpRecorder::Record(std::uint64_t latency_ns, const OpResult& result) {
  ++op_count;
  if (!result.success) {
    ++error_count;
  }
  if (result.timeout) {
    ++timeout_count;
  }
  total_latency_ns += latency_ns;
  min_latency_ns = std::min(min_latency_ns, latency_ns);
  max_latency_ns = std::max(max_latency_ns, latency_ns);
  latency_us_samples.push_back(static_cast<std::uint32_t>(latency_ns / 1000));
}

PhaseMetrics StatisticsAggregator::AggregatePhase(
    const std::string& phase_name,
    MetadataOpType op_type,
    double elapsed_sec,
    const std::vector<WorkerPhaseMetrics>& workers) const {
  PhaseMetrics out;
  out.phase_name = phase_name;
  out.op_type = op_type;
  out.elapsed_sec = elapsed_sec;

  std::vector<std::uint32_t> all_samples;
  for (const auto& worker : workers) {
    out.op_count += worker.metrics.op_count;
    out.error_count += worker.metrics.error_count;
    out.timeout_count += worker.metrics.timeout_count;
    all_samples.insert(all_samples.end(),
                       worker.latency_samples_us.begin(),
                       worker.latency_samples_us.end());
  }

  if (out.op_count > 0) {
    std::uint64_t total_latency_us = 0;
    for (const auto sample : all_samples) {
      total_latency_us += sample;
    }
    out.avg_latency_us = static_cast<double>(total_latency_us) /
                         static_cast<double>(out.op_count);
    const auto minmax = std::minmax_element(all_samples.begin(), all_samples.end());
    out.min_latency_us = static_cast<double>(*minmax.first);
    out.max_latency_us = static_cast<double>(*minmax.second);
    out.p50_us = Percentile(all_samples, 0.50);
    out.p90_us = Percentile(all_samples, 0.90);
    out.p95_us = Percentile(all_samples, 0.95);
    out.p99_us = Percentile(all_samples, 0.99);
    out.p999_us = Percentile(all_samples, 0.999);
  }

  if (elapsed_sec > 0.0) {
    out.ops = static_cast<double>(out.op_count) / elapsed_sec;
  }
  return out;
}

void PrintSummary(const BenchmarkSummary& summary) {
  for (const auto& phase : summary.overall_by_phase) {
    std::cout << "Phase=" << phase.phase_name << " op=" << OpToString(phase.op_type)
              << " ops=" << phase.op_count << " elapsed=" << std::fixed
              << std::setprecision(6) << phase.elapsed_sec << "s"
              << " ops/s=" << std::setprecision(2) << phase.ops
              << " avg_us=" << phase.avg_latency_us
              << " p99_us=" << phase.p99_us
              << " errors=" << phase.error_count
              << " timeouts=" << phase.timeout_count << '\n';
  }
}

void ExportCsv(const BenchmarkSummary& summary, const std::string& path) {
  if (path.empty()) {
    return;
  }
  std::ofstream out(path);
  out << "phase,worker_id,op_count,elapsed_sec,ops,avg_us,min_us,max_us,p50_us,p90_us,p95_us,p99_us,p999_us,error_count,timeout_count\n";
  for (const auto& phase : summary.overall_by_phase) {
    out << phase.phase_name << ",-1," << phase.op_count << "," << phase.elapsed_sec
        << "," << phase.ops << "," << phase.avg_latency_us << ","
        << phase.min_latency_us << "," << phase.max_latency_us << ","
        << phase.p50_us << "," << phase.p90_us << "," << phase.p95_us << ","
        << phase.p99_us << "," << phase.p999_us << "," << phase.error_count
        << "," << phase.timeout_count << "\n";
  }
  for (const auto& phase : summary.per_worker_by_phase) {
    const auto& m = phase.metrics;
    out << m.phase_name << "," << phase.worker_id << "," << m.op_count << ","
        << m.elapsed_sec << "," << m.ops << "," << m.avg_latency_us << ","
        << m.min_latency_us << "," << m.max_latency_us << "," << m.p50_us << ","
        << m.p90_us << "," << m.p95_us << "," << m.p99_us << "," << m.p999_us
        << "," << m.error_count << "," << m.timeout_count << "\n";
  }
}

void ExportJson(const BenchmarkSummary& summary, const std::string& path) {
  if (path.empty()) {
    return;
  }
  std::ofstream out(path);
  out << "{\n  \"phases\": [\n";
  for (std::size_t i = 0; i < summary.overall_by_phase.size(); ++i) {
    const auto& phase = summary.overall_by_phase[i];
    out << "    {\n"
        << "      \"name\": \"" << phase.phase_name << "\",\n"
        << "      \"op_count\": " << phase.op_count << ",\n"
        << "      \"elapsed_sec\": " << phase.elapsed_sec << ",\n"
        << "      \"ops\": " << phase.ops << ",\n"
        << "      \"avg_latency_us\": " << phase.avg_latency_us << ",\n"
        << "      \"p99_us\": " << phase.p99_us << ",\n"
        << "      \"error_count\": " << phase.error_count << ",\n"
        << "      \"timeout_count\": " << phase.timeout_count << "\n"
        << "    }";
    if (i + 1 != summary.overall_by_phase.size()) {
      out << ",";
    }
    out << "\n";
  }
  out << "  ]\n}\n";
}

}  // namespace mdbench

#include "mdbench/workload.h"

#include <iomanip>
#include <sstream>

namespace mdbench {

namespace {

std::string PadNumber(std::uint32_t value, std::size_t width) {
  std::ostringstream oss;
  oss << std::setw(static_cast<int>(width)) << std::setfill('0') << value;
  return oss.str();
}

}  // namespace

NamespacePlanner::NamespacePlanner(WorkloadConfig cfg) : cfg_(std::move(cfg)) {}

std::vector<WorkerPlan> NamespacePlanner::Build(std::uint32_t worker_count) const {
  std::vector<WorkerPlan> plans;
  plans.reserve(worker_count);
  for (std::uint32_t worker_id = 0; worker_id < worker_count; ++worker_id) {
    WorkerPlan plan;
    plan.worker_id = worker_id;
    plan.worker_root = cfg_.root + "/worker-" + PadNumber(worker_id, 4);

    for (std::uint32_t dir_idx = 0; dir_idx < cfg_.dirs_per_worker; ++dir_idx) {
      const std::string dir_name = "dir-" + PadNumber(dir_idx, 4);
      plan.dirs.push_back(
          EntryId{plan.worker_root + "/" + dir_name, plan.worker_root, dir_name});
    }

    for (std::uint32_t file_idx = 0; file_idx < cfg_.files_per_worker; ++file_idx) {
      const std::uint32_t dir_idx =
          cfg_.dirs_per_worker == 0 ? 0 : file_idx % cfg_.dirs_per_worker;
      const std::string dir_name = "dir-" + PadNumber(dir_idx, 4);
      const std::string parent = plan.worker_root + "/" + dir_name;
      const std::string file_name = "file-" + PadNumber(file_idx, 8);
      plan.files.push_back(EntryId{parent + "/" + file_name, parent, file_name});
    }
    plans.push_back(std::move(plan));
  }
  return plans;
}

}  // namespace mdbench

#include <exception>
#include <iostream>
#include <string>

#include "mdbench/engine.h"

namespace {

mdbench::BenchmarkConfig ParseArgs(int argc, char** argv) {
  mdbench::BenchmarkConfig cfg = mdbench::DefaultConfig();
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--backend" && i + 1 < argc) {
      cfg.backend = argv[++i];
    } else if (arg == "--threads" && i + 1 < argc) {
      cfg.threads = static_cast<std::uint32_t>(std::stoul(argv[++i]));
    } else if (arg == "--files-per-worker" && i + 1 < argc) {
      cfg.workload.files_per_worker = static_cast<std::uint32_t>(std::stoul(argv[++i]));
    } else if (arg == "--dirs-per-worker" && i + 1 < argc) {
      cfg.workload.dirs_per_worker = static_cast<std::uint32_t>(std::stoul(argv[++i]));
    } else if (arg == "--root" && i + 1 < argc) {
      cfg.workload.root = argv[++i];
    } else if (arg == "--csv" && i + 1 < argc) {
      cfg.output.csv = argv[++i];
    } else if (arg == "--json" && i + 1 < argc) {
      cfg.output.json = argv[++i];
    }
  }
  return cfg;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    mdbench::BenchmarkEngine engine(ParseArgs(argc, argv));
    static_cast<void>(engine.Run());
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "mdbench failed: " << e.what() << '\n';
    return 1;
  }
}

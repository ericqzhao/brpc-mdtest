#include "mdbench/barrier.h"

namespace mdbench {

ReusableBarrier::ReusableBarrier(std::size_t count)
    : threshold_(count), count_(count), generation_(0) {}

void ReusableBarrier::ArriveAndWait() {
  std::unique_lock<std::mutex> lock(mu_);
  const std::size_t generation = generation_;
  if (--count_ == 0) {
    generation_++;
    count_ = threshold_;
    cv_.notify_all();
    return;
  }
  cv_.wait(lock, [&] { return generation != generation_; });
}

}  // namespace mdbench

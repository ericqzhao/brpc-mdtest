#pragma once

#include <condition_variable>
#include <cstddef>
#include <mutex>

namespace mdbench {

class ReusableBarrier {
 public:
  explicit ReusableBarrier(std::size_t count);
  void ArriveAndWait();

 private:
  std::mutex mu_;
  std::condition_variable cv_;
  std::size_t threshold_;
  std::size_t count_;
  std::size_t generation_;
};

}  // namespace mdbench

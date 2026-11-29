#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

class task_pool {
public:
  using task = std::function<void(std::size_t)>;

  explicit task_pool(std::size_t thread_count) {
    workers.reserve(thread_count);
    for (std::size_t worker = 0; worker < thread_count; ++worker) {
      workers.emplace_back([this, worker] { run(worker); });
    }
  }

  ~task_pool() {
    {
      std::lock_guard lock(mutex);
      stopping = true;
    }
    cv.notify_all();
    for (auto &worker : workers) {
      worker.join();
    }
  }

  void submit(task work) {
    {
      std::lock_guard lock(mutex);
      tasks.push_back(std::move(work));
      ++pending;
    }
    cv.notify_one();
  }

  void wait() {
    std::unique_lock lock(mutex);
    cv.wait(lock, [this] { return pending == 0; });
  }

private:
  void run(std::size_t worker) {
    while (true) {
      task work;
      {
        std::unique_lock lock(mutex);
        cv.wait(lock, [this] { return stopping || !tasks.empty(); });
        if (stopping && tasks.empty()) {
          return;
        }
        work = std::move(tasks.front());
        tasks.pop_front();
      }

      work(worker);

      {
        std::lock_guard lock(mutex);
        --pending;
        if (pending == 0) {
          cv.notify_all();
        }
      }
    }
  }

  std::deque<task> tasks;
  std::vector<std::thread> workers;
  std::mutex mutex;
  std::condition_variable cv;
  std::size_t pending = 0;
  bool stopping = false;
};

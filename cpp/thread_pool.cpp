#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <thread>
#include <type_traits>
#include <vector>

class ThreadPool {
public:
  explicit ThreadPool(
      size_t num_threads = std::thread::hardware_concurrency()) {
    if (num_threads == 0)
      num_threads = 4;
    for (size_t i = 0; i < num_threads; ++i) {
      workers.emplace_back([this](std::stop_token stoken) {
        while (true) {
          std::function<void()> task;
          {
            std::unique_lock<std::mutex> lock(mtx);
            cv.wait(lock, [this, &stoken] {
              return stoken.stop_requested() || !tasks.empty();
            });
            if (stoken.stop_requested() && tasks.empty()) {
              return;
            }
            task = std::move(tasks.front());
            tasks.pop();
          }
          task();
        }
      });
    }
  }

  ~ThreadPool() {
    for (auto &worker : workers) {
      worker.request_stop();
    }
    cv.notify_all();
  }

  template <class F, class... Args>
  auto enqueue(F &&f, Args &&...args)
      -> std::future<std::invoke_result_t<F, Args...>> {
    using ReturnType = std::invoke_result_t<F, Args...>;
    auto task = std::make_shared<std::packaged_task<ReturnType()>>(
        std::bind(std::forward<F>(f), std::forward<Args>(args)...));
    std::future<ReturnType> res = task->get_future();
    {
      std::lock_guard<std::mutex> lock(mtx);
      tasks.emplace([task]() { (*task)(); });
    }
    cv.notify_one();
    return res;
  }

  size_t size() const { return workers.size(); }

private:
  std::condition_variable cv;
  std::mutex mtx;
  std::queue<std::function<void()>> tasks;
  std::vector<std::jthread> workers;
};

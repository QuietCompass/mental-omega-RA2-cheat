#pragma once
#include <atomic>
#include <functional>

#include "base/macro.h"
__YRTR_BEGIN_THIRD_PARTY_HEADERS
#include "absl/container/inlined_vector.h"
#include "absl/synchronization/mutex.h"
__YRTR_END_THIRD_PARTY_HEADERS
#include "base/thread.h"

namespace yrtr {

using Task = std::function<void()>;

class TaskQueue {
 public:
  TaskQueue();
  void SetThreadId(ThreadId tid);
  void ExecuteOrScheduleTask(Task&& task);
  void ExecuteTasks();

 private:
  using TaskBuffer = absl::InlinedVector<Task, 10>;
  std::atomic<ThreadId> tid_;
  absl::Mutex pending_tasks_mu_;
  TaskBuffer pending_tasks_ ABSL_GUARDED_BY(pending_tasks_mu_);

  DISALLOW_COPY_AND_ASSIGN(TaskQueue);
};

}

/**************************************************************************/
/*  compat_thread_pool.cpp                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "core/object/worker_thread_pool.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

thread_local int64_t tls_caller_group_id = WorkerThreadPool::INVALID_TASK_ID;

struct GroupJob {
	void (*func)(void *, uint32_t) = nullptr;
	void *userdata = nullptr;
	int64_t gid = WorkerThreadPool::INVALID_TASK_ID;
	int elements = 0;
	int max_helpers = 0;
	std::atomic<int> next_idx{ 0 };
	std::atomic<int> active_helpers{ 0 };
	std::atomic<int> remaining{ 0 };
	std::atomic<bool> failed{ false };
	std::mutex err_mutex;
	std::exception_ptr first_error;

	void record_error(std::exception_ptr p_err) noexcept {
		if (!failed.exchange(true, std::memory_order_acq_rel)) {
			std::lock_guard<std::mutex> lock(err_mutex);
			first_error = std::move(p_err);
		}
	}

	void drain_inline(bool p_count_as_helper) noexcept {
		if (p_count_as_helper) {
			active_helpers.fetch_add(1, std::memory_order_acq_rel);
		}
		struct TlsGroupGuard {
			int64_t prev;
			~TlsGroupGuard() { tls_caller_group_id = prev; }
		} tls_guard{ tls_caller_group_id };
		tls_caller_group_id = gid;
		try {
			while (!failed.load(std::memory_order_relaxed)) {
				const int idx = next_idx.fetch_add(1, std::memory_order_relaxed);
				if (idx >= elements) {
					break;
				}
				func(userdata, static_cast<uint32_t>(idx));
				remaining.fetch_sub(1, std::memory_order_release);
			}
		} catch (...) {
			record_error(std::current_exception());
			remaining.fetch_sub(1, std::memory_order_release);
		}
		if (p_count_as_helper) {
			active_helpers.fetch_sub(1, std::memory_order_release);
		}
	}
};

int detect_thread_count() {
	const unsigned int hw = std::thread::hardware_concurrency();
	return hw > 0 ? static_cast<int>(hw) : 1;
}

#ifdef _WIN32

// Bounded helper budget layered on top of the persistent OS Win32 thread pool.
// Synchronous WaitForThreadpoolWorkCallbacks(work, TRUE) ensures zero DLL code
// runs after add_native_group_task returns, avoiding FreeLibrary/DllMain deadlocks.
class WindowsHelperBudget {
	std::atomic<int> in_use{ 0 };
	int limit = 0;

public:
	WindowsHelperBudget() : limit(std::max(0, detect_thread_count() - 1)) {}

	int acquire(int p_want) noexcept {
		if (p_want <= 0 || limit <= 0) {
			return 0;
		}
		int cur = in_use.load(std::memory_order_relaxed);
		while (cur < limit) {
			const int take = std::min(p_want, limit - cur);
			if (in_use.compare_exchange_weak(cur, cur + take, std::memory_order_acq_rel, std::memory_order_relaxed)) {
				return take;
			}
		}
		return 0;
	}

	void release(int p_count) noexcept {
		if (p_count > 0) {
			in_use.fetch_sub(p_count, std::memory_order_release);
		}
	}
};

WindowsHelperBudget &get_win_budget() {
	static WindowsHelperBudget budget;
	return budget;
}

struct WinJobContext {
	GroupJob *job = nullptr;
	std::atomic<int> unreleased{ 0 };
};

VOID CALLBACK win_tp_callback(PTP_CALLBACK_INSTANCE /*p_instance*/, PVOID p_ctx, PTP_WORK /*p_work*/) {
	WinJobContext *ctx = static_cast<WinJobContext *>(p_ctx);
	ctx->job->drain_inline(true);
	if (ctx->unreleased.fetch_sub(1, std::memory_order_acq_rel) > 0) {
		get_win_budget().release(1);
	}
}

void run_group_job(GroupJob &r_job, int p_worker_count) {
	const int extra_want = std::max(0, std::min(p_worker_count - 1, r_job.elements - 1));
	const int helpers = get_win_budget().acquire(extra_want);
	WinJobContext ctx{ &r_job, helpers };
	struct BudgetGuard {
		WinJobContext *ctx;
		~BudgetGuard() {
			const int left = ctx->unreleased.exchange(0, std::memory_order_acq_rel);
			if (left > 0) {
				get_win_budget().release(left);
			}
		}
	} budget_guard{ &ctx };

	PTP_WORK work = nullptr;
	if (helpers > 0) {
		work = CreateThreadpoolWork(win_tp_callback, &ctx, nullptr);
		if (work != nullptr) {
			for (int i = 0; i < helpers; i++) {
				SubmitThreadpoolWork(work);
			}
		}
	}
	r_job.drain_inline(false);
	if (work != nullptr) {
		// Cancel any queued-but-unstarted callbacks and wait only for active ones.
		WaitForThreadpoolWorkCallbacks(work, TRUE);
		CloseThreadpoolWork(work);
	}
}

#else

// Bounded persistent worker pool with work-stealing wait so nested calls
// (e.g. vertex occlusion splits inside batch workers) never deadlock or oversubscribe.
class PersistentPool {
	std::mutex mutex;
	std::condition_variable cv;
	std::deque<GroupJob *> active_jobs;
	std::vector<std::thread> workers;
	bool started = false;
	bool stopping = false;

	GroupJob *pick_runnable_locked(GroupJob *p_prefer) {
		if (p_prefer != nullptr && !p_prefer->failed.load(std::memory_order_relaxed) &&
				p_prefer->next_idx.load(std::memory_order_relaxed) < p_prefer->elements) {
			return p_prefer;
		}
		for (GroupJob *job : active_jobs) {
			if (job->failed.load(std::memory_order_relaxed)) {
				continue;
			}
			if (job->next_idx.load(std::memory_order_relaxed) >= job->elements) {
				continue;
			}
			if (job->active_helpers.load(std::memory_order_relaxed) < job->max_helpers) {
				return job;
			}
		}
		return nullptr;
	}

	void ensure_started_locked() {
		if (started) {
			return;
		}
		started = true;
		const int extra = std::max(0, detect_thread_count() - 1);
		workers.reserve(static_cast<size_t>(extra));
		for (int i = 0; i < extra; i++) {
			workers.emplace_back([this]() { worker_loop(); });
		}
	}

	void worker_loop() {
		while (true) {
			GroupJob *job = nullptr;
			{
				std::unique_lock<std::mutex> lock(mutex);
				cv.wait(lock, [this, &job]() {
					if (stopping) {
						return true;
					}
					job = pick_runnable_locked(nullptr);
					return job != nullptr;
				});
				if (stopping && job == nullptr) {
					return;
				}
				job->active_helpers.fetch_add(1, std::memory_order_acq_rel);
			}
			// Run one chunked slice so newly pushed high-priority inner jobs get picked up promptly.
			run_one_item(*job);
			{
				std::lock_guard<std::mutex> lock(mutex);
				job->active_helpers.fetch_sub(1, std::memory_order_release);
			}
			cv.notify_all();
		}
	}

	static void run_one_item(GroupJob &r_job) noexcept {
		struct TlsGroupGuard {
			int64_t prev;
			~TlsGroupGuard() { tls_caller_group_id = prev; }
		} tls_guard{ tls_caller_group_id };
		tls_caller_group_id = r_job.gid;
		const int idx = r_job.next_idx.fetch_add(1, std::memory_order_relaxed);
		if (idx >= r_job.elements || r_job.failed.load(std::memory_order_relaxed)) {
			return;
		}
		try {
			r_job.func(r_job.userdata, static_cast<uint32_t>(idx));
		} catch (...) {
			r_job.record_error(std::current_exception());
		}
		r_job.remaining.fetch_sub(1, std::memory_order_release);
	}

	void remove_job_locked(GroupJob *p_job) {
		for (auto it = active_jobs.begin(); it != active_jobs.end(); ++it) {
			if (*it == p_job) {
				active_jobs.erase(it);
				return;
			}
		}
	}

public:
	~PersistentPool() {
		{
			std::lock_guard<std::mutex> lock(mutex);
			stopping = true;
		}
		cv.notify_all();
		for (std::thread &th : workers) {
			if (th.joinable()) {
				th.join();
			}
		}
	}

	void run(GroupJob &r_job) {
		{
			std::lock_guard<std::mutex> lock(mutex);
			ensure_started_locked();
			// Front-insert so nested child jobs complete quickly and free outer workers.
			active_jobs.push_front(&r_job);
		}
		cv.notify_all();

		// Caller never returns until active_helpers == 0, so stack-allocated r_job cannot be destroyed while a worker touches it.
		while (true) {
			if (!r_job.failed.load(std::memory_order_relaxed) &&
					r_job.next_idx.load(std::memory_order_relaxed) < r_job.elements) {
				run_one_item(r_job);
				continue;
			}
			std::unique_lock<std::mutex> lock(mutex);
			if (r_job.active_helpers.load(std::memory_order_acquire) == 0 &&
					(r_job.failed.load(std::memory_order_relaxed) ||
							r_job.next_idx.load(std::memory_order_relaxed) >= r_job.elements)) {
				remove_job_locked(&r_job);
				break;
			}
			if (GroupJob *other = pick_runnable_locked(nullptr)) {
				other->active_helpers.fetch_add(1, std::memory_order_acq_rel);
				lock.unlock();
				run_one_item(*other);
				{
					std::lock_guard<std::mutex> relock(mutex);
					other->active_helpers.fetch_sub(1, std::memory_order_release);
				}
				cv.notify_all();
				continue;
			}
			cv.wait(lock);
		}
		cv.notify_all();
	}
};

PersistentPool &get_posix_pool() {
	static PersistentPool pool;
	return pool;
}

void run_group_job(GroupJob &r_job, int /*p_worker_count*/) {
	get_posix_pool().run(r_job);
}

#endif

} // namespace

WorkerThreadPool *WorkerThreadPool::get_singleton() {
	static WorkerThreadPool instance;
	return &instance;
}

int WorkerThreadPool::get_thread_count() const {
	return detect_thread_count();
}

WorkerThreadPool::TaskID WorkerThreadPool::get_caller_task_id() const {
	return INVALID_TASK_ID;
}

WorkerThreadPool::GroupID WorkerThreadPool::get_caller_group_id() const {
	return tls_caller_group_id;
}

WorkerThreadPool::GroupID WorkerThreadPool::add_native_group_task(
		void (*p_func)(void *, uint32_t),
		void *p_userdata,
		int p_elements,
		int p_tasks,
		bool p_high_priority,
		const String &p_description) {
	(void)p_high_priority;
	(void)p_description;
	static std::atomic<GroupID> next_gid{ 1 };
	const GroupID gid = next_gid.fetch_add(1, std::memory_order_relaxed);
	if (p_elements <= 0 || p_func == nullptr) {
		return gid;
	}
	const int hw = detect_thread_count();
	const int worker_count = std::max(1, std::min(p_elements, (p_tasks > 0) ? p_tasks : hw));
	if (worker_count == 1) {
		GroupJob job;
		job.func = p_func;
		job.userdata = p_userdata;
		job.gid = gid;
		job.elements = p_elements;
		job.remaining.store(p_elements, std::memory_order_relaxed);
		job.drain_inline(false);
		if (job.first_error) {
			std::rethrow_exception(job.first_error);
		}
		return gid;
	}

	GroupJob job;
	job.func = p_func;
	job.userdata = p_userdata;
	job.gid = gid;
	job.elements = p_elements;
	job.max_helpers = worker_count - 1;
	job.remaining.store(p_elements, std::memory_order_relaxed);
	run_group_job(job, worker_count);
	if (job.first_error) {
		std::rethrow_exception(job.first_error);
	}
	return gid;
}

void WorkerThreadPool::wait_for_group_task_completion(GroupID p_group_id) {
	(void)p_group_id;
	// add_native_group_task completes synchronously before returning.
}

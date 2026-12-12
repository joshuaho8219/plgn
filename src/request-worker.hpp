/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace msync {

/*
 * Serial, on-demand job runner for Aitum's blocking vendor requests.
 *
 * Aitum Multistream's start_output/stop_output block until the Qt UI thread
 * runs them, so they cannot be called from the UI thread. This worker:
 *   - runs jobs strictly in FIFO order (start/stop ordering is preserved);
 *   - creates its thread only when a job is posted and lets it exit as soon
 *     as the queue is empty, so no thread exists while idle;
 *   - can drop all not-yet-started jobs (cancellation);
 *   - on shutdown keeps the UI event loop serviced while it waits for the
 *     in-flight job, because that job may itself be waiting for the UI thread.
 */
class RequestWorker {
public:
	using Job = std::function<void()>;

	RequestWorker() = default;
	~RequestWorker();
	RequestWorker(const RequestWorker &) = delete;
	RequestWorker &operator=(const RequestWorker &) = delete;

	/* Returns false if the worker is shut down. */
	bool Post(Job job);

	/* Drops queued jobs that have not started yet. Returns how many. */
	size_t CancelPending();

	/* Must be called from the UI thread. Stops accepting jobs, drops pending
	 * jobs and waits (bounded) for the in-flight job to finish. */
	void Shutdown();

	bool Busy();

private:
	void Run();
	void JoinIfFinishedLocked();

	std::mutex mutex_;
	std::condition_variable idle_;
	std::deque<Job> queue_;
	std::thread thread_;
	bool running_ = false;
	bool closed_ = false;
};

} // namespace msync

/*
Multistream Sync
Copyright (C) 2026 Multistream Sync contributors
SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "request-worker.hpp"

#include <obs-module.h>
#include <plugin-support.h>

#include <QCoreApplication>
#include <QEventLoop>

#include <chrono>

namespace msync {

RequestWorker::~RequestWorker()
{
	Shutdown();
}

void RequestWorker::JoinIfFinishedLocked()
{
	/* The previous thread already set running_ = false and needs no lock to
	 * finish, so joining here is short and cannot deadlock. */
	if (!running_ && thread_.joinable())
		thread_.join();
}

bool RequestWorker::Post(Job job)
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (closed_)
		return false;
	queue_.push_back(std::move(job));
	if (!running_) {
		JoinIfFinishedLocked();
		running_ = true;
		try {
			thread_ = std::thread(&RequestWorker::Run, this);
		} catch (...) {
			running_ = false;
			queue_.clear();
			obs_log(LOG_ERROR, "%s", "could not create request thread; request dropped");
			return false;
		}
	}
	return true;
}

size_t RequestWorker::CancelPending()
{
	std::lock_guard<std::mutex> lock(mutex_);
	const size_t n = queue_.size();
	queue_.clear();
	return n;
}

bool RequestWorker::Busy()
{
	std::lock_guard<std::mutex> lock(mutex_);
	return running_;
}

void RequestWorker::Run()
{
	for (;;) {
		Job job;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			if (queue_.empty() || closed_) {
				queue_.clear();
				running_ = false;
				idle_.notify_all();
				return;
			}
			job = std::move(queue_.front());
			queue_.pop_front();
		}
		try {
			job();
		} catch (...) {
			obs_log(LOG_ERROR, "%s", "unexpected exception in request job (ignored)");
		}
	}
}

void RequestWorker::Shutdown()
{
	using namespace std::chrono;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		closed_ = true;
		queue_.clear();
	}

	/* The in-flight job may be blocked in Qt::BlockingQueuedConnection waiting
	 * for the UI thread (this thread), so keep processing events while
	 * waiting. Bounded so OBS can never hang on exit. */
	const auto deadline = steady_clock::now() + seconds(10);
	for (;;) {
		{
			std::unique_lock<std::mutex> lock(mutex_);
			if (!running_)
				break;
			idle_.wait_for(lock, milliseconds(10));
			if (!running_)
				break;
		}
		if (steady_clock::now() > deadline)
			break;
		if (QCoreApplication::instance())
			QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
	}

	std::lock_guard<std::mutex> lock(mutex_);
	if (thread_.joinable()) {
		if (running_) {
			/* Should never happen; leaking the thread is safer than a hang or
			 * a crash. It holds no locks of ours and only finishes a Qt call. */
			obs_log(LOG_ERROR, "%s", "request thread did not finish in time; detaching");
			thread_.detach();
		} else {
			thread_.join();
		}
	}
}

} // namespace msync

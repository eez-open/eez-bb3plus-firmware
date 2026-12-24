/*
 * EEZ BB3+ Application
 * Copyright (C) 2026-present, Envox d.o.o.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

/* A thread that runs jobs one after the other (job_queue.h). It is started with the first job
and runs to the end of the program, so it must never be destroyed. */

#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include <bb3/job_queue.h>

namespace eez {

class JobThread {
public:
    // Any thread. See JobQueue::add for the key.
    void add(const std::string &key, std::function<void()> job) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_isStarted) {
                m_isStarted = true;
                std::thread([this] { main(); }).detach();
            }
            m_jobs.add(key, std::move(job));
        }
        m_condition.notify_one();
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_condition;
    JobQueue m_jobs;
    bool m_isStarted = false;

    void main() {
        while (true) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_condition.wait(lock, [&] { return m_jobs.take(job); });
            }
            job();
        }
    }
};

} // namespace eez

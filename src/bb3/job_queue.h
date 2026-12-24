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

// The jobs for a thread, in the order they were added. The owner has the mutex.

#include <stddef.h>

#include <algorithm>
#include <deque>
#include <functional>
#include <string>

namespace eez {

class JobQueue {
public:
    // A job with the same key that is still in the queue is dropped; with the key
    // empty none is.
    void add(const std::string &key, std::function<void()> function) {
        if (!key.empty()) {
            auto isSame = [&](const Job &job) { return job.key == key; };
            m_jobs.erase(std::remove_if(m_jobs.begin(), m_jobs.end(), isSame), m_jobs.end());
        }
        m_jobs.push_back({ key, std::move(function) });
    }

    // The next job, false if there is none.
    bool take(std::function<void()> &function) {
        if (m_jobs.empty()) {
            return false;
        }
        function = std::move(m_jobs.front().function);
        m_jobs.pop_front();
        return true;
    }

    bool isEmpty() const {
        return m_jobs.empty();
    }
    size_t getSize() const {
        return m_jobs.size();
    }
    void clear() {
        m_jobs.clear();
    }

private:
    struct Job {
        std::string key;
        std::function<void()> function;
    };
    std::deque<Job> m_jobs;
};

} // namespace eez

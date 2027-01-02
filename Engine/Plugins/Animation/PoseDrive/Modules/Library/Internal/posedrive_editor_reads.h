// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "posedrive_document.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace AE::PoseDrive {

// One reader for the plugin. Windows exchange values with it, never widgets or
// document references. Replacing a slot invalidates both queued and running work.
class EditorReads final {
    struct Item {
        std::weak_ptr<void> owner;
        std::function<void()> run;
    };
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Item> queued;
    std::thread worker;
    bool stopping = false;

    void Run() {
        for (;;) {
            std::unique_lock lock(mutex);
            wake.wait(lock, [&] { return stopping || !queued.empty(); });
            if (stopping) return;
            auto item = std::move(queued.front());
            queued.pop_front();
            lock.unlock();
            if (!item.owner.expired()) item.run();
        }
    }

public:
    static EditorReads& Shared() {
        static EditorReads instance;
        return instance;
    }
    ~EditorReads() { Stop(); }
    void Submit(std::weak_ptr<void> owner, std::function<void()> work) {
        std::lock_guard lock(mutex);
        if (!worker.joinable()) worker = std::thread([this] { Run(); });
        std::erase_if(queued, [](const Item& item) { return item.owner.expired(); });
        queued.push_back({std::move(owner), std::move(work)});
        wake.notify_one();
    }
    // Only plugin unload joins. Closing or switching documents never waits.
    void Stop() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
            queued.clear();
        }
        wake.notify_one();
        if (worker.joinable()) worker.join();
        stopping = false;
    }
};

template<class T>
class EditorRead final {
    struct State {
        T value{};
        std::atomic<bool> ready{false};
    };
    std::shared_ptr<State> pending;
public:
    bool Pending() const { return bool(pending); }
    void Cancel() { pending.reset(); }
    template<class Work>
    void Request(Work work) {
        pending = std::make_shared<State>();
        const std::weak_ptr<State> destination = pending;
        try {
            EditorReads::Shared().Submit(destination, [destination, work = std::move(work)] {
                try {
                    auto value = work();
                    if (auto target = destination.lock()) {
                        target->value = std::move(value);
                        target->ready.store(true, std::memory_order_release);
                    }
                } catch (...) {
                    if (auto target = destination.lock()) target->ready.store(true, std::memory_order_release);
                }
            });
        } catch (...) {
            pending->ready.store(true);
        }
    }
    bool Take(T& value) {
        if (!pending || !pending->ready.load(std::memory_order_acquire)) return false;
        value = std::move(pending->value);
        pending.reset();
        return true;
    }
};

struct ClipInspection {
    std::size_t row{};
    AssetId guid{};
    std::string path;
    ClipFileState state = ClipFileState::Unreadable;
    ClipFileSummary summary{};
};

// Cell callbacks only record demand. Resolve a bounded number of paths on the
// host thread and inspect them on the reader. A filter may need the whole bank.
class VisibleClipSummaries final {
    std::vector<std::size_t> visible;
    std::vector<ClipInspection> submitted;
    EditorRead<std::vector<ClipInspection>> batch;
    std::uint64_t revision = 0;
    std::size_t cursor = 0;
    bool filtering = false;
public:
    void Want(std::size_t row) {
        if (visible.size() < 128 && std::ranges::find(visible, row) == visible.end()) visible.push_back(row);
    }
    bool Filtering() const { return filtering; }
    std::size_t Cursor() const { return cursor; }

    void Reset(const PoseDatabaseDocument& doc) {
        revision = doc.ClipGeneration();
        batch.Cancel();
        submitted.clear();
        visible.clear();
        filtering = false;
        cursor = 0;
    }

    bool Pump(PoseDatabaseDocument& doc, const DocumentIo& io, bool filter) {
        if (revision != doc.ClipGeneration()) Reset(doc);
        const auto& clips = doc.Clips();
        bool changed = false;
        std::vector<ClipInspection> results;
        if (batch.Take(results)) {
            // Thread creation or worker failure must not cause an endless
            // retry every frame. Submitted entries default to Unreadable.
            if (results.empty()) results = std::move(submitted);
            submitted.clear();
            for (const auto& item : results) {
                if (io.resolve(item.guid) != item.path) {
                    cursor = std::min(cursor, item.row);
                    continue;
                }
                changed |= doc.ApplyClipInspection(revision, item.row, item.guid, item.state, item.summary);
            }
        }
        filtering = filter && (cursor < clips.size() || batch.Pending());
        if (batch.Pending()) return changed;
        std::vector<ClipInspection> work;
        const auto add = [&](std::size_t row) {
            if (row >= clips.size() || !clips[row].metadataPending) return;
            const auto guid = clips[row].clip;
            work.push_back({row, guid, io.resolve(guid)});
        };
        if (filter) {
            while (cursor < clips.size() && work.size() < 32) add(cursor++);
        } else {
            for (auto row : visible) {
                add(row);
                if (work.size() == 32) break;
            }
        }
        visible.clear();
        if (!work.empty()) {
            submitted = work;
            batch.Request([work = std::move(work), inspect = io.inspectClip] {
                auto output = work;
                for (auto& item : output) {
                    item.state = item.path.empty() ? ClipFileState::Missing : inspect(item.path, item.summary);
                }
                return output;
            });
        }
        filtering = filter && (cursor < clips.size() || batch.Pending());
        return changed;
    }
};

} // namespace AE::PoseDrive

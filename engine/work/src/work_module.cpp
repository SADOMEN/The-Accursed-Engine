// Made by AI
#include "accursed/work/work.hpp"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "accursed/kernel/kernel.hpp"

namespace accursed {

namespace {

class WorkModule final : public Module, public Work {
public:
    explicit WorkModule(unsigned cores) : cores_(cores > 0 ? cores : std::clamp(std::thread::hardware_concurrency(), 2u, 9u) - 1) {}
    ~WorkModule() override { stop(); }

    ModuleInfo info() const override { return {"AI_accursed-work", {0, 1}, {{"work", {1, 0}}}, {}}; }

    void start(Kernel& kernel) override {
        messages_ = &kernel.messages();
        kernel.provide<Work>(*this);
    }
    void update(double) override { report(); }

    // Everything that was started still gets done, such as writing a saved game.
    void stop() noexcept override {
        {
            const std::lock_guard lock(mutex_);
            ending_ = true;
        }
        wake_.notify_all();
        for (auto& thread : threads_) thread.join();
        threads_.clear();
        finished_.clear();
        unfinished_ = 0;
        ending_ = false;
        messages_ = nullptr;
    }

    void start(std::function<void()> job, Done done) override {
        // The threads are only made for games that use them.
        while (threads_.size() < cores_) threads_.emplace_back([this] { work(); });
        ++unfinished_;
        {
            const std::lock_guard lock(mutex_);
            waiting_.push_back({std::move(job), std::move(done), ""});
        }
        wake_.notify_one();
    }

    void finish() override {
        while (unfinished_ > 0) {
            {
                std::unique_lock lock(mutex_);
                ready_.wait(lock, [this] { return !finished_.empty(); });
            }
            report();
        }
    }
    std::size_t unfinished() const override { return unfinished_; }

private:
    struct Job {
        std::function<void()> work;
        Done done;
        std::string problem;
    };

    void work() {
        for (;;) {
            Job job;
            {
                std::unique_lock lock(mutex_);
                wake_.wait(lock, [this] { return ending_ || !waiting_.empty(); });
                if (waiting_.empty()) return;
                job = std::move(waiting_.front());
                waiting_.pop_front();
            }
            try {
                job.work();
            } catch (const std::exception& error) {
                job.problem = error.what();
            } catch (...) {
                job.problem = "Something in the background went wrong";
            }
            job.work = {};
            {
                const std::lock_guard lock(mutex_);
                finished_.push_back(std::move(job));
            }
            ready_.notify_all();
        }
    }

    void report() {
        std::deque<Job> done;
        {
            const std::lock_guard lock(mutex_);
            done.swap(finished_);
        }
        for (auto& job : done) {
            --unfinished_;
            if (job.done) job.done(job.problem);
            else if (!job.problem.empty() && messages_) messages_->publish(WorkFailed{job.problem});
        }
    }

    const std::size_t cores_;
    std::vector<std::thread> threads_;
    std::mutex mutex_; // for the four below
    std::condition_variable wake_, ready_;
    std::deque<Job> waiting_, finished_;
    bool ending_ = false;
    std::size_t unfinished_ = 0; // only used by the game itself
    MessageBus* messages_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeWork(unsigned cores) { return std::make_unique<WorkModule>(cores); }

} // namespace accursed

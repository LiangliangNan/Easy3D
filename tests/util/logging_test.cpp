// SPDX-License-Identifier: GPL-3.0-or-later
#include <tests/test.h>
#include <easy3d/util/file_system.h>
#include <easy3d/util/logging.h>

#include <csignal>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace easy3d;

namespace {

class CaptureLogger : public logging::Logger {
public:
    struct Entry {
        logging::Level level;
        std::string message;
    };

    void send(logging::Level level, const std::string& message) override {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_.push_back({level, message});
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_.clear();
    }

    bool contains(logging::Level level, const std::string& part) const {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const Entry& entry : entries_) {
            if (entry.level == level && entry.message.find(part) != std::string::npos)
                return true;
        }
        return false;
    }

    std::size_t count(logging::Level level, const std::string& part) const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t total = 0;
        for (const Entry& entry : entries_) {
            if (entry.level == level && entry.message.find(part) != std::string::npos)
                ++total;
        }
        return total;
    }

private:
    mutable std::mutex mutex_;
    std::vector<Entry> entries_;
};

class ReentrantLogger : public CaptureLogger {
public:
    void send(logging::Level level, const std::string& message) override {
        if (message == "reentrant outer")
            LOG(INFO) << "nested from send";
        CaptureLogger::send(level, message);
    }
};

std::string read_file(const std::string& path) {
    std::ifstream input(path.c_str());
    std::ostringstream content;
    content << input.rdbuf();
    return content.str();
}

} // namespace

int main() {
    const std::string log_path = file_system::join_path(
            file_system::current_working_directory(), "easy3d_logging_test.log");
    const std::string backup_path = file_system::join_path(
            file_system::current_working_directory(), "easy3d_logging_test.1.log");
    file_system::delete_file(log_path);
    for (int i = 1; i <= 3; ++i) {
        file_system::delete_file(file_system::join_path(
                file_system::current_working_directory(),
                "easy3d_logging_test." + std::to_string(i) + ".log"));
    }

    try {
        test::require(!logging::is_initialized(), "logging must start uninitialized");
        test::require(logging::log_file().empty(), "logging must start without a log file");

        // Forwarding before initialize(), including trailing-newline trimming.
        {
            CaptureLogger pre;
            LOG(INFO) << "before initialize";
            test::require(pre.contains(logging::Level::Info, "before initialize"),
                          "Logger did not receive a message before initialize()");
            LOG(WARNING) << "trimmed newline\n\n";
            test::require(pre.contains(logging::Level::Warning, "trimmed newline"),
                          "Logger did not receive a warning before initialize()");
            test::require(!pre.contains(logging::Level::Warning, "trimmed newline\n"),
                          "Logger message kept trailing line breaks");
        }
        // After destruction the old logger must not be called.
        LOG(INFO) << "after logger destroyed";

        CaptureLogger logger;
        logging::initialize(false, false, false, false, log_path, 1);
        test::require(logging::is_initialized(), "initialize() did not mark logging as initialized");
        test::require(!logging::log_file().empty(), "initialize() did not create a log file");
        test::require(file_system::is_file(logging::log_file()), "log file does not exist");
        const std::string configured_log_file = logging::log_file();
        test::require(read_file(configured_log_file).find("program started") != std::string::npos,
                      "new log file is missing the startup banner");

        // Repeated initialize() keeps the first configuration and warns.
        logger.clear();
        logging::initialize(true, true, true, true, "", 9);
        test::require(logging::log_file() == configured_log_file,
                      "repeated initialize() changed the log file");
        test::require(logger.contains(logging::Level::Warning, "logging has already been initialized"),
                      "repeated initialize() did not warn through Logger");

        logger.clear();
        LOG(TRACE) << "level trace";
        LOG(DEBUG) << "level debug";
        LOG(INFO) << "level info";
        LOG(WARNING) << "level warning";
        LOG(ERROR) << "level error";
        LOG(FATAL) << "level fatal";
        VLOG(1) << "verbose enabled";
        VLOG(2) << "verbose too high";
        test::require(logger.contains(logging::Level::Trace, "level trace"), "TRACE level was not forwarded");
        test::require(logger.contains(logging::Level::Debug, "level debug"), "DEBUG level was not forwarded");
        test::require(logger.contains(logging::Level::Info, "level info"), "INFO level was not forwarded");
        test::require(logger.contains(logging::Level::Warning, "level warning"), "WARNING level was not forwarded");
        test::require(logger.contains(logging::Level::Error, "level error"), "ERROR level was not forwarded");
        test::require(logger.contains(logging::Level::Fatal, "level fatal"), "FATAL level was not forwarded");
        test::require(logger.contains(logging::Level::Verbose, "verbose enabled"),
                      "VLOG(1) was not forwarded at the configured threshold");
        test::require(!logger.contains(logging::Level::Verbose, "verbose too high"),
                      "VLOG(2) passed the configured threshold of 1");

        for (int i = 0; i < 3; ++i) { VLOG_N_TIMES(1, 1) << "verbose limited " << COUNTER; }
        test::require(logger.count(logging::Level::Verbose, "verbose limited") == 1,
                      "VLOG_N_TIMES did not limit verbose messages");
        test::require(logger.contains(logging::Level::Verbose, "verbose limited 1"),
                      "VLOG_N_TIMES did not report its counter");

        logger.clear();
        int vlog_condition_calls = 0;
        VLOG_IF((++vlog_condition_calls == 1), 2) << "verbose if disabled";
        test::require(vlog_condition_calls == 0,
                      "VLOG_IF evaluated its condition above the verbosity threshold");
        VLOG_IF((++vlog_condition_calls == 1), 1) << "verbose if enabled";
        test::require(vlog_condition_calls == 1,
                      "VLOG_IF evaluated its condition more than once");
        test::require(logger.contains(logging::Level::Verbose, "verbose if enabled"),
                      "VLOG_IF did not log within the verbosity threshold");

        logger.clear();
        LOG_IF(1 == 1, INFO) << "conditional log";
        LOG_IF(1 == 0, WARNING) << "suppressed log";
        DLOG(INFO) << "debug log";
        DLOG_IF(1 == 0, ERROR) << "suppressed debug log";
        test::require(logger.contains(logging::Level::Info, "conditional log"), "LOG_IF did not log");
        test::require(!logger.contains(logging::Level::Warning, "suppressed log"), "LOG_IF logged a false condition");
        test::require(logger.contains(logging::Level::Info, "debug log"), "DLOG did not log");
        test::require(!logger.contains(logging::Level::Error, "suppressed debug log"),
                      "DLOG_IF logged a false condition");

        logger.clear();
        for (int i = 0; i < 5; ++i) { LOG_N_TIMES(3, WARNING) << "limited " << COUNTER; }
        test::require(logger.count(logging::Level::Warning, "limited ") == 3,
                      "LOG_N_TIMES did not log exactly 3 messages");
        test::require(logger.contains(logging::Level::Warning, "limited 1"), "LOG_N_TIMES counter 1 missing");
        test::require(logger.contains(logging::Level::Warning, "limited 3"), "LOG_N_TIMES counter 3 missing");
        test::require(!logger.contains(logging::Level::Warning, "limited 4"), "LOG_N_TIMES logged a fourth message");

        logger.clear();
        for (int i = 1; i <= 5; ++i) { LOG_EVERY_N(2, WARNING) << "every " << COUNTER; }
        test::require(logger.count(logging::Level::Warning, "every ") == 2,
                      "LOG_EVERY_N did not log twice in five calls");
        test::require(logger.contains(logging::Level::Warning, "every 2"), "LOG_EVERY_N counter 2 missing");
        test::require(logger.contains(logging::Level::Warning, "every 4"), "LOG_EVERY_N counter 4 missing");
        test::require(!logger.contains(logging::Level::Warning, "every 1"), "LOG_EVERY_N logged on the first call");

        logger.clear();
        int every_n_calls = 0;
        const auto next_every_n = [&every_n_calls]() {
            ++every_n_calls;
            return 2;
        };
        for (int i = 0; i < 4; ++i)
            LOG_EVERY_N(next_every_n(), INFO) << "single n " << COUNTER;
        test::require(every_n_calls == 4, "LOG_EVERY_N evaluated n more than once");
        test::require(logger.count(logging::Level::Info, "single n ") == 2,
                      "LOG_EVERY_N did not log with a single evaluation of n");

        logger.clear();
        for (int i = 1; i <= 4; ++i) {
            const bool condition = i <= 2;
            LOG_IF_FIRST_N(2, condition, WARNING) << "first " << COUNTER;
        }
        test::require(logger.count(logging::Level::Warning, "first ") == 2,
                      "LOG_IF_FIRST_N did not log exactly 2 messages");
        test::require(logger.contains(logging::Level::Warning, "first 1"), "LOG_IF_FIRST_N counter 1 missing");
        test::require(logger.contains(logging::Level::Warning, "first 2"), "LOG_IF_FIRST_N counter 2 missing");

        logger.clear();
        for (int i = 1; i <= 5; ++i) {
            const bool condition = true;
            LOG_IF_EVERY_N(2, condition, WARNING) << "if every " << COUNTER;
        }
        LOG_IF_EVERY_N(2, false, WARNING) << "if every false";
        test::require(logger.count(logging::Level::Warning, "if every ") == 2,
                      "LOG_IF_EVERY_N did not log twice in five calls");
        test::require(logger.contains(logging::Level::Warning, "if every 2"),
                      "LOG_IF_EVERY_N counter 2 missing");
        test::require(logger.contains(logging::Level::Warning, "if every 4"),
                      "LOG_IF_EVERY_N counter 4 missing");
        test::require(!logger.contains(logging::Level::Warning, "if every false"),
                      "LOG_IF_EVERY_N logged a false condition");

        // Log lines keep the level/date/source/message layout.
        const std::string content = read_file(configured_log_file);
        bool formatted_info = false;
        bool formatted_verbose = false;
        std::istringstream lines(content);
        for (std::string line; std::getline(lines, line);) {
            char level = 0;
            int day = 0, month = 0, year = 0, hour = 0, minute = 0, second = 0, ms = 0;
            if (std::sscanf(line.c_str(), "%c %2d/%2d/%4d %2d:%2d:%2d.%3d",
                            &level, &day, &month, &year, &hour, &minute, &second, &ms) == 8) {
                if (level == 'I' && line.find("] level info") != std::string::npos)
                    formatted_info = true;
                if (level == 'V' && line.find("] verbose enabled") != std::string::npos)
                    formatted_verbose = true;
            }
        }
        test::require(formatted_info, "log file missed the INFO line format");
        test::require(formatted_verbose, "log file missed the VLOG line format");

        // Thread safety of both the sink and the forwarding path.
        logger.clear();
        const int thread_count = 6;
        const int per_thread = 40;
        std::vector<std::thread> threads;
        for (int t = 0; t < thread_count; ++t) {
            threads.emplace_back([t, per_thread] {
                for (int i = 0; i < per_thread; ++i)
                    LOG(INFO) << "worker " << t << " message " << i;
            });
        }
        for (std::thread& thread : threads)
            thread.join();
        test::require(logger.count(logging::Level::Info, "worker ") ==
                      static_cast<std::size_t>(thread_count * per_thread),
                      "worker threads lost forwarded log messages");

        // A Logger callback that logs must not deadlock or recurse into itself.
        {
            ReentrantLogger reentrant;
            LOG(INFO) << "reentrant outer";
            test::require(reentrant.contains(logging::Level::Info, "reentrant outer"),
                          "reentrant logger did not receive the outer message");
            test::require(!reentrant.contains(logging::Level::Info, "nested from send"),
                          "reentrant logger received a message logged from send()");
        }
        test::require(read_file(configured_log_file).find("nested from send") != std::string::npos,
                      "nested message from Logger::send() was not written to the log file");

        // Rotation after crossing the 1 MB file limit.
        logger.clear();
        const std::string filler(600, 'x');
        for (int i = 0; i < 2400; ++i)
            LOG(INFO) << "rotation filler " << i << ' ' << filler;
        test::require(file_system::is_file(backup_path), "rotating log backup was not created");
        test::require(file_system::is_file(configured_log_file), "rotating log file disappeared");

#ifndef _WIN32
        // The crash handler must write a report and terminate without recursion.
        const std::string crash_marker = "Application has crashed due to [SIGSEGV]";
        test::require(read_file(configured_log_file).find(crash_marker) == std::string::npos,
                      "log file unexpectedly contained the crash marker before the crash test");
        const pid_t pid = ::fork();
        test::require(pid >= 0, "fork failed for the crash test");
        if (pid == 0) {
            std::freopen("/dev/null", "w", stderr);
            std::raise(SIGSEGV);
            std::_Exit(97);
        }
        int status = 0;
        test::require(::waitpid(pid, &status, 0) == pid, "waitpid failed for the crash test");
        const bool terminated_by_sigsegv =
                (WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV) ||
                (WIFEXITED(status) && WEXITSTATUS(status) == 128 + SIGSEGV);
        test::require(terminated_by_sigsegv,
                      "crash handler did not terminate the child with SIGSEGV");
        const std::string crashed_log = read_file(configured_log_file);
        test::require(crashed_log.find(crash_marker) != std::string::npos,
                      "crash handler did not write the crash report to the log file");
        test::require(crashed_log.find("Check failure stack trace") != std::string::npos,
                      "crash handler did not write a stack trace");
#endif

        file_system::delete_file(log_path);
        for (int i = 1; i <= 3; ++i) {
            file_system::delete_file(file_system::join_path(
                    file_system::current_working_directory(),
                    "easy3d_logging_test." + std::to_string(i) + ".log"));
        }

        std::cout << "PASS: logging checks" << '\n';
        return EXIT_SUCCESS;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: logging checks: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}

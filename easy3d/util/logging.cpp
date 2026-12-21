/** \cond LICENSE
 * Copyright (C) 2015-present Liangliang Nan <liangliang.nan@gmail.com>
 * https://3d.bk.tudelft.nl/liangliang/
 *
 * This file is part of Easy3D. If it is useful in your research/work,
 * I would be grateful if you show your appreciation by citing it:
 * ------------------------------------------------------------------
 *      Liangliang Nan.
 *      Easy3D: a lightweight, easy-to-use, and efficient C++ library
 *      for processing and rendering 3D data.
 *      Journal of Open Source Software, 6(64), 3255, 2021.
 * ------------------------------------------------------------------
 *
 * Easy3D is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License Version 3
 * as published by the Free Software Foundation.
 *
 * Easy3D is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 \endcond */

#include <easy3d/util/logging.h>
#include <easy3d/util/file_system.h>

#include <spdlog/common.h>
#include <spdlog/details/log_msg.h>
#include <spdlog/formatter.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#elif defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#endif


namespace easy3d
{
    // \cond
    namespace logging
    {
        namespace {

            struct LogState {
                std::mutex mutex;
                std::shared_ptr<spdlog::logger> logger;
                bool initialized;
                bool info_to_stdout;
                bool warning_to_stdout;
                bool error_to_stdout;
                bool verbose_to_stdout;
                int verbosity_threshold;
                std::string log_file_name;

                LogState()
                        : initialized(false),
                          info_to_stdout(true),
                          warning_to_stdout(true),
                          error_to_stdout(true),
                          verbose_to_stdout(true),
                          verbosity_threshold(0) {}
            };

            LogState& state() {
                // Intentionally kept alive until process exit to avoid static-destruction
                // ordering problems when logging happens from other destructors.
                static LogState* instance = new LogState;
                return *instance;
            }

            struct CounterState {
                std::mutex mutex;
                std::map<std::string, unsigned int> hits;
            };

            CounterState& counter_state() {
                static CounterState* instance = new CounterState;
                return *instance;
            }

            std::string hit_key(const char* file, int line) {
                return std::string(file ? file : "") + ':' + std::to_string(line);
            }

            // The current Easy3D level is kept per thread because spdlog has no
            // distinct verbose level and reuses trace for verbose messages.
            thread_local Level tls_level = Level::Info;

            Level current_level() {
                return tls_level;
            }

            class LevelScope {
            public:
                explicit LevelScope(Level level) : previous_(tls_level) {
                    tls_level = level;
                }

                ~LevelScope() {
                    tls_level = previous_;
                }

            private:
                Level previous_;
            };

            char level_short_name(Level level) {
                switch (level) {
                    case Level::Trace:
                        return 'T';
                    case Level::Debug:
                        return 'D';
                    case Level::Info:
                        return 'I';
                    case Level::Warning:
                        return 'W';
                    case Level::Error:
                        return 'E';
                    case Level::Fatal:
                        return 'F';
                    case Level::Verbose:
                        return 'V';
                    default:
                        return '?';
                }
            }

            spdlog::level::level_enum to_spdlog_level(Level level) {
                switch (level) {
                    case Level::Trace:
                        return spdlog::level::trace;
                    case Level::Debug:
                        return spdlog::level::debug;
                    case Level::Info:
                        return spdlog::level::info;
                    case Level::Warning:
                        return spdlog::level::warn;
                    case Level::Error:
                        return spdlog::level::err;
                    case Level::Fatal:
                        return spdlog::level::critical;
                    case Level::Verbose:
                        return spdlog::level::trace;
                    default:
                        return spdlog::level::info;
                }
            }

            const char* source_basename(const char* file) {
                if (!file)
                    return "";
                const char* base = file;
                for (const char* p = file; *p; ++p) {
                    if (*p == '/' || *p == '\\')
                        base = p + 1;
                }
                return base;
            }

            void append_unsigned(spdlog::memory_buf_t& dest, unsigned long long value, int width) {
                char buffer[32];
                const int total = static_cast<int>(sizeof(buffer));
                int begin = total;
                do {
                    buffer[--begin] = static_cast<char>('0' + value % 10);
                    value /= 10;
                } while (value != 0);
                while (total - begin < width)
                    buffer[--begin] = '0';
                for (int i = begin; i < total; ++i)
                    dest.push_back(buffer[i]);
            }

            // Preserves EasyLogging++'s
            // "%levshort %datetime{%d/%M/%Y %h:%m:%s.%g} %fbase:%line] %msg" layout.
            class Easy3DFormatter final : public spdlog::formatter {
            public:
                void format(const spdlog::details::log_msg& msg, spdlog::memory_buf_t& dest) override {
                    const auto time = std::chrono::system_clock::to_time_t(msg.time);
                    std::tm tm_time;
#if defined(_WIN32)
                    localtime_s(&tm_time, &time);
#else
                    localtime_r(&time, &tm_time);
#endif
                    const auto epoch_ms =
                            std::chrono::duration_cast<std::chrono::milliseconds>(
                                    msg.time.time_since_epoch()).count();
                    const unsigned milliseconds =
                            static_cast<unsigned>((epoch_ms % 1000 + 1000) % 1000);

                    const std::size_t start = dest.size();
                    dest.push_back(level_short_name(current_level()));
                    dest.push_back(' ');
                    append_unsigned(dest, static_cast<unsigned>(tm_time.tm_mday), 2);
                    dest.push_back('/');
                    append_unsigned(dest, static_cast<unsigned>(tm_time.tm_mon + 1), 2);
                    dest.push_back('/');
                    append_unsigned(dest, static_cast<unsigned>(tm_time.tm_year + 1900), 4);
                    dest.push_back(' ');
                    append_unsigned(dest, static_cast<unsigned>(tm_time.tm_hour), 2);
                    dest.push_back(':');
                    append_unsigned(dest, static_cast<unsigned>(tm_time.tm_min), 2);
                    dest.push_back(':');
                    append_unsigned(dest, static_cast<unsigned>(tm_time.tm_sec), 2);
                    dest.push_back('.');
                    append_unsigned(dest, milliseconds, 3);
                    dest.push_back(' ');

                    const char* base = source_basename(msg.source.filename);
                    while (*base) {
                        dest.push_back(*base);
                        ++base;
                    }
                    dest.push_back(':');
                    append_unsigned(dest, static_cast<unsigned>(msg.source.line), 0);
                    dest.push_back(']');
                    dest.push_back(' ');

                    for (std::size_t i = 0; i < msg.payload.size(); ++i)
                        dest.push_back(msg.payload[i]);

                    msg.color_range_start = start;
                    msg.color_range_end = dest.size();
                    dest.push_back('\n');
                }

                std::unique_ptr<spdlog::formatter> clone() const override {
                    return std::unique_ptr<spdlog::formatter>(new Easy3DFormatter());
                }
            };

            std::recursive_mutex& logger_mutex() {
                static std::recursive_mutex* instance = new std::recursive_mutex;
                return *instance;
            }

            Logger*& active_logger() {
                static Logger* instance = nullptr;
                return instance;
            }

            thread_local bool in_logger_callback = false;

            struct CallbackGuard {
                CallbackGuard() {
                    in_logger_callback = true;
                }

                ~CallbackGuard() {
                    in_logger_callback = false;
                }
            };

            void dispatch_to_logger(Level level, const std::string& message) {
                if (in_logger_callback)
                    return;
                std::lock_guard<std::recursive_mutex> lock(logger_mutex());
                Logger* logger = active_logger();
                if (!logger)
                    return;
                CallbackGuard guard;
                logger->send(level, message);
            }

            class ConsoleSink final : public spdlog::sinks::sink {
            public:
                ConsoleSink(bool info, bool warning, bool error, bool verbose)
                        : info_(info),
                          warning_(warning),
                          error_(error),
                          verbose_(verbose),
                          sink_(new spdlog::sinks::stdout_color_sink_mt(spdlog::color_mode::automatic)) {}

                void log(const spdlog::details::log_msg& msg) override {
                    if (enabled(current_level()))
                        sink_->log(msg);
                }

                void flush() override {
                    sink_->flush();
                }

                void set_pattern(const std::string& pattern) override {
                    sink_->set_pattern(pattern);
                }

                void set_formatter(std::unique_ptr<spdlog::formatter> formatter) override {
                    sink_->set_formatter(std::move(formatter));
                }

            private:
                bool enabled(Level level) const {
                    switch (level) {
                        case Level::Info:
                            return info_;
                        case Level::Warning:
                            return warning_;
                        case Level::Error:
                        case Level::Fatal:
                            return error_;
                        case Level::Verbose:
                            return verbose_;
                        case Level::Trace:
                        case Level::Debug:
                        default:
                            return true;
                    }
                }

                bool info_;
                bool warning_;
                bool error_;
                bool verbose_;
                std::shared_ptr<spdlog::sinks::stdout_color_sink_mt> sink_;
            };

            class LoggerSink final : public spdlog::sinks::sink {
            public:
                void log(const spdlog::details::log_msg& msg) override {
                    std::string message;
                    if (msg.payload.size() > 0)
                        message.assign(msg.payload.data(), msg.payload.size());
                    // Keep the historical behavior: trailing line breaks are not
                    // part of the message forwarded to logging::Logger.
                    while (!message.empty() && message.back() == '\n')
                        message.pop_back();
                    dispatch_to_logger(current_level(), message);
                }

                void flush() override {}

                void set_pattern(const std::string&) override {}

                void set_formatter(std::unique_ptr<spdlog::formatter>) override {}
            };

            std::shared_ptr<spdlog::logger> make_logger(const LogState& s, const spdlog::sink_ptr& file_sink) {
                std::vector<spdlog::sink_ptr> sinks;
                sinks.push_back(std::make_shared<ConsoleSink>(
                        s.info_to_stdout, s.warning_to_stdout,
                        s.error_to_stdout, s.verbose_to_stdout));
                if (file_sink)
                    sinks.push_back(file_sink);
                sinks.push_back(std::make_shared<LoggerSink>());

                std::shared_ptr<spdlog::logger> logger =
                        std::make_shared<spdlog::logger>("Easy3D", sinks.begin(), sinks.end());
                logger->set_level(spdlog::level::trace);
                logger->set_formatter(std::unique_ptr<spdlog::formatter>(new Easy3DFormatter()));
                // Flush after each message so a crash or test can read the log immediately.
                logger->flush_on(spdlog::level::trace);
                return logger;
            }

            bool write_startup_banner(const std::string& path) {
                std::ofstream output(path.c_str(), std::ios::app);
                if (!output.is_open())
                    return false;
                output.seekp(0, std::ios::end);
                const std::streampos size = output.tellp();
                if (size > 0)
                    output << "\n\n";
                output << "======================== program started ... ========================\n";
                output.flush();
                const bool ok = output.good();
                output.close();
                return ok;
            }

            std::string default_log_file_path() {
                const std::string app_path = file_system::executable();
                std::string log_path = app_path;
#ifdef __APPLE__
                // macOS may put the executable file in an application bundle, e.g., "PolyFit.app/Contents/MacOS/PolyFit"
                std::string::size_type pos = log_path.find(".app/Contents/MacOS/");
                if (pos != std::string::npos)
                    log_path = log_path.substr(0, pos);
#endif
                log_path = file_system::parent_directory(log_path);
                return file_system::join_path(log_path, file_system::base_name(app_path) + ".log");
            }

            std::string prepare_log_file(const std::string& requested, std::string& failure_msg) {
                std::string full_path = requested;
                if (requested == "default")
                    full_path = default_log_file_path();
                if (full_path.empty())
                    return std::string();

                if (write_startup_banner(full_path))
                    return file_system::convert_to_native_style(full_path);

                if (requested != "default" && !requested.empty())
                    failure_msg = "failed to create log file: " + full_path;

                const std::string file_name = file_system::simple_name(full_path);
                const std::string fallback_paths[] = {
                        file_system::join_path(file_system::current_working_directory(), file_name),
                        file_system::join_path(file_system::home_directory(), file_name)
                };
                for (const std::string& fallback : fallback_paths) {
                    if (write_startup_banner(fallback))
                        return file_system::convert_to_native_style(fallback);
                }
                return std::string();
            }

            // Crash reporting must stay async-signal-safe: no allocation, streams,
            // mutexes, or logging callbacks in the signal handler.
            void write_fd(int fd, const char* data, std::size_t size) {
#if defined(_WIN32)
                const char* current = data;
                unsigned int remaining = static_cast<unsigned int>(size);
                while (remaining > 0) {
                    const int written = ::_write(fd, current, remaining);
                    if (written <= 0)
                        return;
                    current += written;
                    remaining -= static_cast<unsigned int>(written);
                }
#else
                while (size > 0) {
                    const ssize_t written = ::write(fd, data, size);
                    if (written > 0) {
                        data += written;
                        size -= static_cast<std::size_t>(written);
                    } else if (written < 0 && errno == EINTR) {
                        continue;
                    } else {
                        return;
                    }
                }
#endif
            }

            void write_c_string(int fd, const char* text) {
                if (!text)
                    return;
                std::size_t length = 0;
                while (text[length])
                    ++length;
                write_fd(fd, text, length);
            }

            const char* crash_reason(int sig) {
#ifdef SIGSEGV
                if (sig == SIGSEGV)
                    return "Application has crashed due to [SIGSEGV] signal\n"
                           "    Segmentation fault (invalid memory access)";
#endif
#ifdef SIGABRT
                if (sig == SIGABRT)
                    return "Application has crashed due to [SIGABRT] signal\n"
                           "    Aborted";
#endif
#ifdef SIGFPE
                if (sig == SIGFPE)
                    return "Application has crashed due to [SIGFPE] signal\n"
                           "    Arithmetic exception";
#endif
#ifdef SIGILL
                if (sig == SIGILL)
                    return "Application has crashed due to [SIGILL] signal\n"
                           "    Illegal instruction";
#endif
#ifdef SIGBUS
                if (sig == SIGBUS)
                    return "Application has crashed due to [SIGBUS] signal\n"
                           "    Bus error";
#endif
                return "Application has crashed due to unknown signal";
            }

            void write_stack_trace(int fd, void** frames, int count) {
#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
                if (count > 0) {
                    backtrace_symbols_fd(frames, count, fd);
                    return;
                }
#elif defined(_WIN32)
                if (count > 0) {
                    static const char digits[] = "0123456789abcdef";
                    for (int i = 0; i < count; ++i) {
                        char buffer[2 + sizeof(std::uintptr_t) * 2];
                        const std::uintptr_t value =
                                reinterpret_cast<std::uintptr_t>(frames[i]);
                        buffer[0] = '0';
                        buffer[1] = 'x';
                        for (std::size_t j = 0; j < sizeof(value) * 2; ++j) {
                            const unsigned shift =
                                    static_cast<unsigned>((sizeof(value) - 1 - j) * 8);
                            buffer[2 + j] = digits[(value >> shift) & 0xfu];
                        }
                        write_c_string(fd, "  ");
                        write_fd(fd, buffer, sizeof(buffer));
                        write_c_string(fd, "\n");
                    }
                    return;
                }
#else
                (void) frames;
                (void) count;
#endif
                write_c_string(fd, "  (stack trace is not available on this platform)\n");
            }

            void write_crash_message(int fd, int sig, void** frames, int frame_count) {
                write_c_string(fd, "\n");
                write_c_string(fd, crash_reason(sig));
                write_c_string(fd, "\n=================================================================================\n");
                write_c_string(fd, "Easy3D has encountered a fatal error and has to abort. ");
                const std::string& log_path = state().log_file_name;
                if (!log_path.empty()) {
                    write_c_string(fd, "The error has been recorded \nin the log file [");
                    write_fd(fd, log_path.data(), log_path.size());
                    write_c_string(fd, "].");
                }
                write_c_string(fd, "\nPlease report this issue with the complete log, a description of how to reproduce");
                write_c_string(fd, "\nthe issue, and possibly your data to Liangliang Nan (liangliang.nan@gmail.com).");
                write_c_string(fd, "\n=================================================================================\n");
                write_c_string(fd, "\n*** Check failure stack trace (most recent call first): ***\n");
                write_stack_trace(fd, frames, frame_count);
            }

            volatile std::sig_atomic_t crash_handling = 0;

            void reset_crash_handlers() {
#ifdef SIGSEGV
                std::signal(SIGSEGV, SIG_DFL);
#endif
#ifdef SIGABRT
                std::signal(SIGABRT, SIG_DFL);
#endif
#ifdef SIGFPE
                std::signal(SIGFPE, SIG_DFL);
#endif
#ifdef SIGILL
                std::signal(SIGILL, SIG_DFL);
#endif
#ifdef SIGBUS
                std::signal(SIGBUS, SIG_DFL);
#endif
            }

            void crash_handler(int sig) {
                if (crash_handling) {
                    reset_crash_handlers();
                    std::_Exit(128 + sig);
                }
                crash_handling = 1;

#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
                void* frames[64];
                const int count = backtrace(frames, 64);
#elif defined(_WIN32)
                void* frames[64];
                const int count = static_cast<int>(
                        CaptureStackBackTrace(0, 64, frames, nullptr));
#else
                void** frames = nullptr;
                const int count = 0;
#endif

                write_crash_message(2, sig, frames, count);

                const std::string& log_path = state().log_file_name;
                if (!log_path.empty()) {
#if defined(_WIN32)
                    const int fd = ::_open(
                            log_path.c_str(),
                            _O_WRONLY | _O_APPEND | _O_CREAT | _O_BINARY,
                            _S_IREAD | _S_IWRITE);
#else
                    const int fd = ::open(
                            log_path.c_str(),
                            O_WRONLY | O_APPEND | O_CREAT,
                            0666);
#endif
                    if (fd >= 0) {
                        write_crash_message(fd, sig, frames, count);
#if defined(_WIN32)
                        ::_close(fd);
#else
                        ::close(fd);
#endif
                    }
                }

                reset_crash_handlers();
                std::raise(sig);
#if defined(_WIN32)
                std::_Exit(128 + sig);
#endif
            }

            void install_crash_handler() {
#ifdef SIGSEGV
                std::signal(SIGSEGV, crash_handler);
#endif
#ifdef SIGABRT
                std::signal(SIGABRT, crash_handler);
#endif
#ifdef SIGFPE
                std::signal(SIGFPE, crash_handler);
#endif
#ifdef SIGILL
                std::signal(SIGILL, crash_handler);
#endif
#ifdef SIGBUS
                std::signal(SIGBUS, crash_handler);
#endif
            }

        } // namespace

        namespace detail {

            void write(Level level, int verbose_level, const char* file, int line,
                       const std::string& message) noexcept {
                try {
                    LogState& s = state();
                    std::shared_ptr<spdlog::logger> logger;
                    int threshold = 0;
                    {
                        std::lock_guard<std::mutex> lock(s.mutex);
                        if (!s.logger)
                            s.logger = make_logger(s, spdlog::sink_ptr());
                        logger = s.logger;
                        threshold = s.verbosity_threshold;
                    }
                    if (level == Level::Verbose && verbose_level > threshold)
                        return;

                    LevelScope scope(level);
                    const spdlog::source_loc location(file ? file : "", line, nullptr);
                    const spdlog::string_view_t payload(message.data(), message.size());
                    logger->log(location, to_spdlog_level(level), payload);
                } catch (...) {
                    std::fprintf(stderr, "Easy3D logging failed to write a message\n");
                }
            }

            unsigned int record_hit(const char* file, int line) {
                CounterState& counters = counter_state();
                std::lock_guard<std::mutex> lock(counters.mutex);
                return ++counters.hits[hit_key(file, line)];
            }

            unsigned int hit_count(const char* file, int line) {
                CounterState& counters = counter_state();
                std::lock_guard<std::mutex> lock(counters.mutex);
                const auto it = counters.hits.find(hit_key(file, line));
                return it == counters.hits.end() ? 0u : it->second;
            }

            bool is_verbose_enabled(int verbose_level) {
                LogState& s = state();
                std::lock_guard<std::mutex> lock(s.mutex);
                return verbose_level <= s.verbosity_threshold;
            }

        } // namespace detail


        void initialize(bool info_to_stdout,
                        bool warning_to_stdout,
                        bool error_to_stdout,
                        bool verbose_to_stdcout,
                        const std::string &log_file,
                        int verbosity_threshold)
        {
            LogState& s = state();
            bool already_initialized = false;
            std::string log_file_failure_msg;

            {
                std::lock_guard<std::mutex> lock(s.mutex);
                if (s.initialized) {
                    already_initialized = true;
                } else {
                    s.log_file_name = prepare_log_file(log_file, log_file_failure_msg);
                    s.info_to_stdout = info_to_stdout;
                    s.warning_to_stdout = warning_to_stdout;
                    s.error_to_stdout = error_to_stdout;
                    s.verbose_to_stdout = verbose_to_stdcout;
                    s.verbosity_threshold = verbosity_threshold;

                    spdlog::sink_ptr file_sink;
                    if (!s.log_file_name.empty()) {
                        try {
                            file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
                                    s.log_file_name, 1024 * 1024, 3); // 1 MB, 3 rotated files
                        } catch (...) {
                            if (log_file_failure_msg.empty())
                                log_file_failure_msg = "failed to create log file: " + s.log_file_name;
                            s.log_file_name.clear();
                        }
                    }

                    s.logger = make_logger(s, file_sink);
                    s.initialized = true;
                }
            }

            if (already_initialized) {
                LOG(WARNING) << "logging has already been initialized";
                return;
            }

            install_crash_handler();

            VLOG(1) << "executable path: " << file_system::executable_directory();
            VLOG(1) << "current working dir: " << file_system::current_working_directory();

            if (!log_file_failure_msg.empty())
                VLOG(1) << log_file_failure_msg;
        }


        bool is_initialized() {
            LogState& s = state();
            std::lock_guard<std::mutex> lock(s.mutex);
            return s.initialized;
        }


        std::string log_file() {
            LogState& s = state();
            std::lock_guard<std::mutex> lock(s.mutex);
            return s.log_file_name;
        }


        LogMessage::LogMessage(Level level, const char* file, int line, int verbose_level)
                : level_(level),
                  verbose_level_(verbose_level),
                  file_(file),
                  line_(line) {}

        LogMessage::~LogMessage() {
            try {
                detail::write(level_, verbose_level_, file_, line_, stream_.str());
            } catch (...) {
            }
        }


        Logger::Logger() {
            std::lock_guard<std::recursive_mutex> lock(logger_mutex());
            active_logger() = this;
        }

        Logger::~Logger() {
            // The owner and its members (mutexes, buffers) are already gone by the time
            // its base classes are destroyed, and those bases may still log.
            std::lock_guard<std::recursive_mutex> lock(logger_mutex());
            if (active_logger() == this)
                active_logger() = nullptr;
        }

    }
    // \endcond
}

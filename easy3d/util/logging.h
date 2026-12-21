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


#ifndef EASY3D_UTIL_LOGGING_H
#define EASY3D_UTIL_LOGGING_H


#include <cstddef>
#include <ios>
#include <ostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>


namespace easy3d {

    /// \brief The logging mechanism.
    /// \namespace easy3d::logging
    namespace logging {

        /// \brief Severity level of a log message.
        enum class Level {
            Trace,
            Debug,
            Info,
            Warning,
            Error,
            Fatal,
            Verbose
        };

        /**
         * \brief Initializes the logging module.
         * \param info_to_stdout Whether \c INFO messages are written to standard output.
         * \param warning_to_stdcout Whether \c WARNING messages are written to standard output.
         * \param error_to_stdcout Whether \c ERROR and \c FATAL messages are written to standard output.
         * \param verbose_to_stdcout Whether \c VLOG messages are written to standard output.
         * \param log_file Log destination: empty disables file logging; \c "default" selects an application-named
         *                 log file; any other value is treated as a path.
         * \param verbosity_threshold Maximum verbose logging level, in the range [0, 9].
         * \note Initialization is optional. Calling it more than once leaves the existing configuration unchanged.
         */
        void initialize(
                bool info_to_stdout = false,
                bool warning_to_stdcout = true,
                bool error_to_stdcout = true,
                bool verbose_to_stdcout = false,
                const std::string &log_file = "default",
                int verbosity_threshold = 9
        );

        /// \return Whether initialize() has successfully configured logging.
        bool is_initialized();

        /// \return The log file path, or an empty string if file logging is unavailable or disabled.
        std::string log_file();

        /// Base class for a logger (that can log messages to whatever)
        /// Users should subclass Logger and override send() to do whatever they want.
        /// \class Logger easy3d/util/logging.h
        class Logger {
        public:
            Logger();
            /**
             * \brief Unregisters the logger.
             * \details Messages logged after this (e.g. by an owner's base-class
             *      destructor) are no longer forwarded to it.
             */
            virtual ~Logger();
            /**
             * \brief Receives a log message.
             * \param level Severity level of the message.
             * \param msg Message text.
             */
            virtual void send(Level level, const std::string& msg) = 0;
        };

        namespace detail {
            /// \cond
            void write(Level level, int verbose_level, const char* file, int line,
                       const std::string& message) noexcept;
            unsigned int record_hit(const char* file, int line);
            unsigned int hit_count(const char* file, int line);
            bool is_verbose_enabled(int verbose_level);

            template <typename T>
            inline unsigned int positive_count(T value) {
                return value > 0 ? static_cast<unsigned int>(value) : 0u;
            }

            template <typename T>
            struct is_streamable {
                template <typename U>
                static auto test(int)
                        -> decltype(std::declval<std::ostream&>() << std::declval<const U&>(),
                                    std::true_type());
                template <typename>
                static std::false_type test(...);
                static const bool value = decltype(test<T>(0))::value;
            };

            template <typename T>
            struct is_container {
                template <typename U>
                static auto test(int)
                        -> decltype(std::declval<const U&>().begin(),
                                    std::declval<const U&>().end(), std::true_type());
                template <typename>
                static std::false_type test(...);
                static const bool value = decltype(test<T>(0))::value;
            };

            /// Formats a value for a LOG/VLOG stream. Besides values with an
            /// ostream operator, containers and pairs are formatted like the
            /// previous EasyLogging++ STL support (up to 100 container items).
            template <typename T, typename Enable = void>
            struct ValuePrinter {
                static void print(std::ostream& out, const T& value) {
                    out << value;
                }
            };

            template <typename First, typename Second>
            struct ValuePrinter<std::pair<First, Second>, void> {
                static void print(std::ostream& out, const std::pair<First, Second>& value) {
                    out << '(';
                    ValuePrinter<First>::print(out, value.first);
                    out << ", ";
                    ValuePrinter<Second>::print(out, value.second);
                    out << ')';
                }
            };

            template <typename T>
            struct ValuePrinter<T, typename std::enable_if<
                    is_container<T>::value && !is_streamable<T>::value>::type> {
                static void print(std::ostream& out, const T& value) {
                    out << '[';
                    std::size_t count = 0;
                    for (auto it = value.begin(); it != value.end(); ++it, ++count) {
                        if (count >= 100) {
                            out << "...";
                            break;
                        }
                        if (count > 0)
                            out << ", ";
                        ValuePrinter<typename T::value_type>::print(out, *it);
                    }
                    out << ']';
                }
            };
            /// \endcond
        }

        /// \cond
        /// Stream helper behind the LOG/VLOG macros. It collects the message and
        /// writes it when the full expression ends.
        class LogMessage {
        public:
            LogMessage(Level level, const char* file, int line, int verbose_level = -1);
            ~LogMessage();

            LogMessage(const LogMessage&) = delete;
            LogMessage& operator=(const LogMessage&) = delete;

            template <typename T>
            LogMessage& operator<<(const T& value) {
                detail::ValuePrinter<T>::print(stream_, value);
                return *this;
            }

            LogMessage& operator<<(std::ostream& (*manip)(std::ostream&)) {
                stream_ << manip;
                return *this;
            }

            LogMessage& operator<<(std::ios_base& (*manip)(std::ios_base&)) {
                stream_ << manip;
                return *this;
            }

        private:
            Level level_;
            int verbose_level_;
            const char* file_;
            int line_;
            std::ostringstream stream_;
        };
        /// \endcond

    }

}


// LOG(LEVEL) pastes LEVEL onto these names. This prevents macro expansion of
// the level token, e.g. the Win32 ERROR macro would become 0.
#define EASY3D_LOG_LEVEL_TRACE   easy3d::logging::Level::Trace
#define EASY3D_LOG_LEVEL_DEBUG   easy3d::logging::Level::Debug
#define EASY3D_LOG_LEVEL_INFO    easy3d::logging::Level::Info
#define EASY3D_LOG_LEVEL_WARNING easy3d::logging::Level::Warning
#define EASY3D_LOG_LEVEL_ERROR   easy3d::logging::Level::Error
#define EASY3D_LOG_LEVEL_FATAL   easy3d::logging::Level::Fatal
#define EASY3D_LOG_LEVEL_VERBOSE easy3d::logging::Level::Verbose


/// \brief Logs a message at the given level.
/// Example: LOG(INFO) << "loaded " << count << " points";
#define LOG(LEVEL) easy3d::logging::LogMessage(EASY3D_LOG_LEVEL_##LEVEL, __FILE__, __LINE__)

/// \brief Logs a debug message. In Easy3D this is always enabled, like LOG().
#define DLOG(LEVEL) LOG(LEVEL)

/// \brief Logs a message only when \p condition is true.
#define LOG_IF(condition, LEVEL) \
    for (bool _easy3d_log_guard = static_cast<bool>(condition); \
         _easy3d_log_guard; _easy3d_log_guard = false) \
        LOG(LEVEL)

/// \brief Logs a debug message only when \p condition is true.
#define DLOG_IF(condition, LEVEL) LOG_IF(condition, LEVEL)

/// \brief Logs a fatal message when a debug check condition is false.
#define DCHECK(condition) LOG_IF(!(condition), FATAL) << "Check failed: [" << #condition << "] "

/// \brief Logs a verbose message up to the configured verbosity threshold.
#define VLOG(vlevel) \
    for (int _easy3d_vlevel = (vlevel), \
             _easy3d_log_guard = easy3d::logging::detail::is_verbose_enabled(_easy3d_vlevel) ? 1 : 0; \
         _easy3d_log_guard != 0; _easy3d_log_guard = 0) \
        easy3d::logging::LogMessage(easy3d::logging::Level::Verbose, __FILE__, __LINE__, _easy3d_vlevel)

/// \brief Logs a verbose message only when \p condition is true.
/// The condition is not evaluated when the verbose level is disabled.
#define VLOG_IF(condition, vlevel) \
    for (int _easy3d_vlevel = (vlevel), \
             _easy3d_log_guard = easy3d::logging::detail::is_verbose_enabled(_easy3d_vlevel) ? 1 : 0; \
         _easy3d_log_guard != 0 && static_cast<bool>(condition); \
         _easy3d_log_guard = 0) \
        easy3d::logging::LogMessage(easy3d::logging::Level::Verbose, __FILE__, __LINE__, _easy3d_vlevel)

/// To have LOG_IF_EVERY_N
/// Example: LOG_IF_EVERY_N(5, i < 20, WARNING) << "Log if (i < 10) for every 5, i = " << i << ", " << COUNTER;
/// \attention This 'COUNTER' macro should be placed on the same line as 'LOG_IF_EVERY_N'.
#define LOG_IF_EVERY_N(n, condition, LEVEL) \
    for (bool _easy3d_log_condition = static_cast<bool>(condition); \
         _easy3d_log_condition; _easy3d_log_condition = false) \
        LOG_EVERY_N(n, LEVEL)

/// To have LOG_IF_FIRST_N
/// Example: LOG_IF_FIRST_N(5, i < 20, WARNING) << "Log if (i < 10) for first 5, i = " << i << ", " << COUNTER;
/// \attention This 'COUNTER' macro should be placed on the same line as 'LOG_IF_FIRST_N'.
#define LOG_IF_FIRST_N(n, condition, LEVEL) \
    for (bool _easy3d_log_condition = static_cast<bool>(condition); \
         _easy3d_log_condition; _easy3d_log_condition = false) \
        LOG_N_TIMES(n, LEVEL)

/// \brief Logs only the first \p n calls at this source location.
/// Example: LOG_N_TIMES(3, ERROR) << "failed creating texture" << ". " << COUNTER;
/// \attention This 'COUNTER' macro should be placed on the same line as 'LOG_N_TIMES'.
#define LOG_N_TIMES(n, LEVEL) \
    for (unsigned int _easy3d_log_count = easy3d::logging::detail::record_hit(__FILE__, __LINE__), \
             _easy3d_log_limit = easy3d::logging::detail::positive_count(n); \
         _easy3d_log_count != 0u && _easy3d_log_count <= _easy3d_log_limit; \
         _easy3d_log_count = 0u) \
        LOG(LEVEL)

/// \brief Logs every \p n-th call at this source location.
#define LOG_EVERY_N(n, LEVEL) \
    for (unsigned int _easy3d_log_count = easy3d::logging::detail::record_hit(__FILE__, __LINE__), \
             _easy3d_log_n = easy3d::logging::detail::positive_count(n), \
             _easy3d_log_guard = (_easy3d_log_n != 0u && \
                 _easy3d_log_count % _easy3d_log_n == 0u) ? 1u : 0u; \
         _easy3d_log_guard != 0u; _easy3d_log_guard = 0u) \
        LOG(LEVEL)

/// \brief Logs only the first \p n enabled calls at this source location.
#define VLOG_N_TIMES(n, vlevel) \
    for (int _easy3d_vlevel = (vlevel), \
             _easy3d_log_verbose = easy3d::logging::detail::is_verbose_enabled(_easy3d_vlevel) ? 1 : 0; \
         _easy3d_log_verbose != 0; _easy3d_log_verbose = 0) \
        for (unsigned int _easy3d_log_count = easy3d::logging::detail::record_hit(__FILE__, __LINE__), \
                 _easy3d_log_limit = easy3d::logging::detail::positive_count(n); \
             _easy3d_log_count != 0u && _easy3d_log_count <= _easy3d_log_limit; \
             _easy3d_log_count = 0u) \
            easy3d::logging::LogMessage(easy3d::logging::Level::Verbose, __FILE__, __LINE__, _easy3d_vlevel)

/// For logging the counter number
/// Example: LOG_N_TIMES(3, ERROR) << "failed creating texture" << ". " << COUNTER;
/// \attention This 'COUNTER' macro should be placed on the same line as 'LOG_N_TIMES'.
#define COUNTER easy3d::logging::detail::hit_count(__FILE__, __LINE__)


#endif  // EASY3D_UTIL_LOGGING_H

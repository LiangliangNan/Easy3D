# ToDo

## Replace EasyLogging++ with spdlog

- [x] Keep spdlog out of installed headers. Make spdlog a private dependency of `easy3d_util`. Declare the public logging API and the `LOG` stream helper in `easy3d/util/logging.h` without including any spdlog header. Do not install spdlog or fmt headers. Export no spdlog include paths or `ELPP_*` definitions.
- [x] Keep the common API and behavior stable: `logging::initialize()`, `is_initialized()`, `log_file()`, and the `LOG`, `VLOG`, `LOG_IF`, `LOG_IF_EVERY_N`, `LOG_IF_FIRST_N`, `LOG_N_TIMES`, and `COUNTER` macros. Keep the log path, line format, per-level stdout control, verbose threshold, and single attached `logging::Logger`.
- [x] Implement logging in `logging.cpp` with compiled [spdlog](https://github.com/gabime/spdlog) (bundled fmt), a thread-safe colored console sink and rotating file sink, a custom sink that forwards messages to `logging::Logger`, and an Easy3D-owned crash handler and stack trace helper.
- [x] Public API changes: change `logging::Logger::send(el::Level, const std::string&)` to `logging::Logger::send(easy3d::logging::Level, const std::string&)`. Remove the `easylogging++.h` include and `el::*` declarations from public headers. Regenerate the Python bindings for the new level enum and remove their EasyLogging++ include. Note in the release notes that callers using `el::` APIs directly must migrate.
- [x] Remove EasyLogging++ after the switch: delete `3rd_party/easyloggingpp`, its CMake target, install rule, and `ELPP_*` definitions.
- [x] Update tests: extend `tests/util/logging_test.cpp` to cover levels, filtering, macros and counters, verbose threshold, repeated `initialize()`, log file creation and rotation, thread safety, and `Logger` forwarding and unregister-on-destroy. Update Mapple and Python binding builds. Add an installed-consumer test that includes `easy3d/util/logging.h` and uses `LOG` without any spdlog include path. Run the sanitizer CI jobs.

- Use a coding agent to *proofread* the code, documentation, and comments. Perform this before every major release.

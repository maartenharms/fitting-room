#pragma once

#include "PCH.h"

#include <exception>
#include <utility>

namespace OS::WorkerGuard {
    template <class F>
    void Run(const char* a_name, F&& a_body) noexcept {
        try {
            std::forward<F>(a_body)();
        } catch (const std::exception& e) {
            spdlog::critical(
                "{}: a worker thread threw and was abandoned: {}",
                a_name, e.what() ? e.what() : "a std::exception with no message");
            if (const auto logger = spdlog::default_logger()) {
                logger->flush();
            }
        } catch (...) {
            spdlog::critical(
                "{}: a worker thread threw a non-standard exception and was abandoned",
                a_name);
            if (const auto logger = spdlog::default_logger()) {
                logger->flush();
            }
        }
    }

    template <class F>
    bool RunOnce(const char* a_name, F&& a_body) noexcept {
        try {
            std::forward<F>(a_body)();
            return true;
        } catch (const std::exception& e) {
            spdlog::error(
                "{}: one worker item threw and was skipped; the worker is still running. The "
                "exception was: {}",
                a_name, e.what() ? e.what() : "a std::exception with no message");
        } catch (...) {
            spdlog::error(
                "{}: a worker item threw a non-standard exception and was skipped",
                a_name);
        }
        return false;
    }
}  // namespace OS::WorkerGuard

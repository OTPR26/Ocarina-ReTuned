// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#if (defined(__APPLE__) || defined(__linux__)) && !defined(__ANDROID__)
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#elif defined(__ANDROID__) && __has_include(<SDL.h>) && __has_include(<jni.h>)
#include <SDL.h>
#include <jni.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace RetunedFrontend::StartupReport {
inline std::filesystem::path Directory;
inline std::filesystem::path PendingPath() { return Directory / "pending-error.txt"; }
inline std::filesystem::path PreviousPath() { return Directory / "last-error.txt"; }
inline std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    std::string text(64 * 1024, '\0');
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<size_t>(file.gcount()));
    return text;
}
inline std::string ReadLogTail(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return {};
    const auto length = file.tellg();
    if (length <= 0) return {};
    const auto size = length > 16 * 1024 ? 16 * 1024 : static_cast<size_t>(length);
    file.seekg(length - static_cast<std::streamoff>(size));
    std::string text(size, '\0');
    file.read(text.data(), static_cast<std::streamsize>(size));
    text.resize(static_cast<size_t>(file.gcount()));
    return text;
}
inline void Record(std::string_view message) noexcept {
    if (Directory.empty()) return;
    try {
        std::ofstream file(PendingPath(), std::ios::binary | std::ios::trunc);
        file << "Ocarina ReTuned error report\n\n" << message.substr(0, 60 * 1024) << '\n';
    } catch (...) {}
}
inline bool Pending() { return !Directory.empty() && !Read(PendingPath()).empty(); }
inline std::string Report() {
    if (Directory.empty()) return {};
    auto report = Read(PendingPath());
    return report.empty() ? Read(PreviousPath()) : report;
}
inline void Dismiss() {
    if (!Pending()) return;
    std::error_code error;
    std::filesystem::remove(PreviousPath(), error);
    std::filesystem::rename(PendingPath(), PreviousPath(), error);
}
#if (defined(__APPLE__) || defined(__linux__)) && !defined(__ANDROID__)
inline volatile std::sig_atomic_t SignalFile = -1;
inline void CaptureSignal(int signal) {
    constexpr char abortMessage[] = "Native runtime aborted (SIGABRT).\n";
    constexpr char accessMessage[] = "Native runtime invalid memory access (SIGSEGV/SIGBUS).\n";
    constexpr char instructionMessage[] = "Native runtime illegal instruction (SIGILL).\n";
    constexpr char arithmeticMessage[] = "Native runtime arithmetic fault (SIGFPE).\n";
    if (SignalFile >= 0) {
        switch (signal) {
        case SIGABRT: (void)::write(SignalFile, abortMessage, sizeof(abortMessage) - 1); break;
        case SIGSEGV: case SIGBUS: (void)::write(SignalFile, accessMessage, sizeof(accessMessage) - 1); break;
        case SIGILL: (void)::write(SignalFile, instructionMessage, sizeof(instructionMessage) - 1); break;
        case SIGFPE: (void)::write(SignalFile, arithmeticMessage, sizeof(arithmeticMessage) - 1); break;
        }
    }
    // Restore the default disposition so the OS can produce its crash report.
    std::signal(signal, SIG_DFL);
    ::kill(::getpid(), signal);
}
#elif defined(_WIN32)
inline HANDLE CrashFileHandle = INVALID_HANDLE_VALUE;
inline LONG WINAPI CaptureWindowsException(EXCEPTION_POINTERS* info) {
    if (CrashFileHandle != INVALID_HANDLE_VALUE && info && info->ExceptionRecord) {
        char buffer[160]{};
        const int length = std::snprintf(buffer, sizeof(buffer),
            "Native runtime unhandled Windows exception (0x%08lX).\n",
            static_cast<unsigned long>(info->ExceptionRecord->ExceptionCode));
        if (length > 0) {
            DWORD written = 0;
            WriteFile(CrashFileHandle, buffer, static_cast<DWORD>(length), &written, nullptr);
            FlushFileBuffers(CrashFileHandle);
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
inline void Initialize(const std::filesystem::path& configuration) {
    if (!Directory.empty()) return;
    Directory = configuration.parent_path();
    if (Directory.empty()) Directory = ".";
    std::error_code error;
    std::filesystem::create_directories(Directory, error);
#if (defined(__APPLE__) || defined(__linux__)) && !defined(__ANDROID__)
    const auto signalPath = Directory / "fatal-signal.txt";
    const auto signalReport = Read(signalPath);
    if (!signalReport.empty()) {
        const auto tail = ReadLogTail(Directory.parent_path() / "logs/stderr.log");
        Record(signalReport + (tail.empty() ? "" : "\nPrevious runtime log:\n" + tail));
    }
    SignalFile = ::open(signalPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (SignalFile >= 0) {
        for (int signal : {SIGABRT, SIGSEGV, SIGBUS, SIGILL, SIGFPE})
            std::signal(signal, CaptureSignal);
    }
#elif defined(_WIN32)
    const auto crashPath = Directory / "fatal-signal.txt";
    const auto crashReport = Read(crashPath);
    if (!crashReport.empty()) {
        const auto tail = ReadLogTail(Directory.parent_path() / "logs/stderr.log");
        Record(crashReport + (tail.empty() ? "" : "\nPrevious runtime log:\n" + tail));
    }
    CrashFileHandle = CreateFileW(crashPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                                  nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (CrashFileHandle != INVALID_HANDLE_VALUE) {
        SetUnhandledExceptionFilter(CaptureWindowsException);
    }
#elif defined(__SWITCH__)
    auto marker = configuration;
    marker += ".launching";
    if (std::filesystem::exists(marker, error) && !Pending())
        Record("The previous session ended during startup. See runtime-error.log on the SD card.");
#endif
}
}

namespace RetunedFrontend {
#if defined(__ANDROID__) && __has_include(<SDL.h>) && __has_include(<jni.h>)
inline bool AndroidStartupReportAction(const char* name, bool returnsNotice = false) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return false;
    auto type = env->GetObjectClass(activity);
    auto method = env->GetMethodID(type, name, returnsNotice ? "()Z" : "()V");
    bool notice = false;
    if (method) {
        if (returnsNotice) notice = env->CallBooleanMethod(activity, method);
        else env->CallVoidMethod(activity, method);
    }
    if (env->ExceptionCheck()) { env->ExceptionClear(); notice = false; }
    env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
    return notice;
}
#endif
#if !defined(__ANDROID__)
inline bool ReportRequested = false;
inline std::string ReportText;
#endif
inline void OpenStartupReport() {
#if defined(__ANDROID__) && __has_include(<SDL.h>) && __has_include(<jni.h>)
    AndroidStartupReportAction("retunedOpenStartupReport");
#elif !defined(__ANDROID__)
    ReportText = StartupReport::Report();
    ReportRequested = true;
#endif
}
}

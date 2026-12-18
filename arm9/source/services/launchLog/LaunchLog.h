#pragma once

/// @brief A short record of the launches, for finding out where a slow start spends its time: one
///        line each, newest last, in /_pico/launches.txt, plain UTF-8 text that the launcher's own reader opens. The file never grows past 4 KiB: when a
///        line would not fit, the oldest lines are dropped (down to about 2.5 KiB, so the file is
///        rewritten once in a score of launches, not at every one).
///
/// Cost: one small write on the io thread, after the launch is decided. It reads nothing but when the
/// file is trimmed (one read of at most 2.5 KiB), and it keeps a 4 KiB buffer in main RAM.
namespace LaunchLog
{
    /// @brief Appends one line (cut at 150 bytes). Call from the io thread only.
    void Append(const char* line);
}

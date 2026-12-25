#pragma once

namespace ounce {

/// hostcall.stats: how often each NVN proc ran, the NVN a game really uses, and the last 256 calls, on stderr
void ReportCallStatistics();

/// stats_after: a thread that logs what the game is doing at that time
void StartCallReport();

}  // namespace ounce

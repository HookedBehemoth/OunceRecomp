#pragma once

#include <string>

namespace ounce {

/// Where the game's files are on the PC
struct GameFiles {
    std::string image;       ///< the program (image.bin)
    std::string romFolder;   ///< empty: none
    std::string userFolder;

    /// [image.bin] [--romfs <dir>] [--user <dir>]. Without an image, as a player starts the game: all of it beside the executable,
    /// whose folder becomes the working one. False: there is no image
    bool Find(int argumentCount, char** ppArguments);
};

/// input.record's copy of the saves: save/, temp/ and cache/ of a user folder, afresh. No more than these: a player's user folder is
/// the data folder, which holds the recordings too. False: not all of them were copied. What is at `to` is deleted first; a `to` that
/// has the saves in it, or lies in them, is refused, and nothing is touched
bool CopySaves(const std::string& from, const std::string& to);
/// input.record=<dir>: the save folder as the game starts with it, to <dir>/user, which a replay starts from
void RecordSaves(const std::string& userFolder);

/// Started from its icon the game has nowhere to log to: ounce_log.txt beside it is this run's, and ounce_log.1.txt to .4.txt are the
/// ones before, the last first. A player who starts the game again after a crash still has that run's
void OpenLogFile();

}  // namespace ounce

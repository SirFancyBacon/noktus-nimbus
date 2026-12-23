#pragma once

/**
 * @file
 * A datapack kept as a ZIP archive, <name>.zip in the datapacks folder, read in place as its folder would be (docs/DOCUMENTS.md, "Packs"):
 * opened once and read at offsets (platform/data_archive.hpp). Its files are the archive's; where every one of them lies under one folder
 * (an archive made of the pack's folder) and its manifest isn't at the archive's root, that folder is its root. macOS's __MACOSX/ is
 * left out. The launcher's Mods page reads one by the same rules (launcher/packs.cpp).
 */

#include <filesystem>
#include <memory>
#include <string>

#include "platform/vfs.hpp"

namespace dc::platform {

/** The archive as a pack's files, each named as the log names them: the archive's path, a slash, the file's. Null, with why, if it can't be read. */
std::shared_ptr<const vfs::Mount> OpenPackZip(const std::filesystem::path &archive, std::string &error);

} // namespace dc::platform

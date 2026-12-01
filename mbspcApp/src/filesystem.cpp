// Sample filesystem capacity, mount status, and access mode on Debian.
// Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

#include "filesystem.h"

#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace mbspc {
namespace {

class DirectoryHandle {
public:
    explicit DirectoryHandle(const std::string& path)
        : fd(open(path.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC))
    {}

    DirectoryHandle(const DirectoryHandle&) = delete;
    DirectoryHandle& operator=(const DirectoryHandle&) = delete;

    ~DirectoryHandle()
    {
        if (fd >= 0) {
            close(fd);
        }
    }

    const int fd;
};

std::string decodeMountPath(const std::string& path)
{
    std::string decoded;
    for (std::size_t index = 0; index < path.size(); ++index) {
        if (path.compare(index, 4, "\\040") == 0) {
            decoded += ' ';
        } else if (path.compare(index, 4, "\\011") == 0) {
            decoded += '\t';
        } else if (path.compare(index, 4, "\\012") == 0) {
            decoded += '\n';
        } else if (path.compare(index, 4, "\\134") == 0) {
            decoded += '\\';
        } else {
            decoded += path[index];
            continue;
        }
        index += 3;
    }
    return decoded;
}

std::optional<bool> isMountPoint(int fd)
{
    struct statx info {};
    if (statx(fd, "", AT_EMPTY_PATH | AT_STATX_DONT_SYNC, STATX_MNT_ID, &info) != 0 ||
        !(info.stx_mask & STATX_MNT_ID)) {
        return std::nullopt;
    }

    std::error_code error;
    const auto resolved = std::filesystem::read_symlink("/proc/self/fd/" + std::to_string(fd), error);
    if (error) {
        return std::nullopt;
    }

    std::ifstream mounts("/proc/self/mountinfo");
    std::string line;
    while (std::getline(mounts, line)) {
        std::istringstream entry(line);
        std::uint64_t id;
        if (!(entry >> id) || id != info.stx_mnt_id) {
            continue;
        }

        std::string parent;
        std::string device;
        std::string root;
        std::string target;
        if (entry >> parent >> device >> root >> target) {
            return resolved.native() == decodeMountPath(target);
        }
        break;
    }
    return std::nullopt;
}

} // namespace

Filesystem::Filesystem(std::string path, bool requireMount)
    : path(std::move(path)), requireMount(requireMount)
{}

void Filesystem::sample(std::map<std::string, double>& values)
{
    const DirectoryHandle directory(path);
    if (directory.fd < 0) {
        if (errno == ENOENT || errno == ENOTDIR) {
            values["mounted"] = 0.0;
        }
        return;
    }

    // Keep mount validation and the capacity read tied to the same descriptor.
    const auto mounted = isMountPoint(directory.fd);
    if (mounted.has_value()) {
        values["mounted"] = *mounted ? 1.0 : 0.0;
    }
    if (requireMount && !mounted.value_or(false)) {
        return;
    }

    struct statvfs stats {};
    if (fstatvfs(directory.fd, &stats) != 0) {
        return;
    }

    values["readonly"] = (stats.f_flag & ST_RDONLY) ? 1.0 : 0.0;
    if (stats.f_frsize != 0 && stats.f_blocks != 0 && stats.f_bavail <= stats.f_blocks) {
        constexpr double bytesPerGibibyte = 1024.0 * 1024.0 * 1024.0;
        values["free"] = static_cast<double>(stats.f_bavail) * stats.f_frsize / bytesPerGibibyte;
        values["free_pct"] = 100.0 * static_cast<double>(stats.f_bavail) / stats.f_blocks;
    }
}

} // namespace mbspc

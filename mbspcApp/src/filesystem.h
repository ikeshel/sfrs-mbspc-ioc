// Declare the filesystem capacity and mount status collector.
// Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

#ifndef MBSPC_FILESYSTEM_H
#define MBSPC_FILESYSTEM_H

#include <map>
#include <string>

namespace mbspc {

class Filesystem {
public:
    explicit Filesystem(std::string path, bool requireMount = false);

    void sample(std::map<std::string, double>& values);

private:
    std::string path;
    bool requireMount;
};

} // namespace mbspc

#endif

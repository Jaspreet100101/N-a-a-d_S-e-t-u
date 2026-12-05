#pragma once

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace naad::setup {

// ============================================================
// Password management
// ============================================================

inline bool validPassword(const std::string& password) {
    return password.size() >= 4 &&
           password.size() <= 8 &&
           password.find_first_not_of("0123456789")
               == std::string::npos;
}

// Convert password into the existing protocol's 64-bit key.
// No changes required in link.hpp.
inline uint64_t passwordKey(const std::string& password) {
    uint64_t key = 0;

    for (unsigned char c : password) {
        key = (key << 8) | c;
    }

    return key;
}

inline std::filesystem::path passwordPath() {

    if (const char* config = std::getenv("XDG_CONFIG_HOME");
        config && *config) {

        return std::filesystem::path(config)
            / "naad-setu/password";
    }

    if (const char* home = std::getenv("HOME");
        home && *home) {

        return std::filesystem::path(home)
            / ".config/naad-setu/password";
    }

    throw std::runtime_error("HOME is unavailable");
}

inline std::string loadPassword() {

    auto path = passwordPath();

    if (!std::filesystem::exists(path)) {
        return "7993";
    }

    std::ifstream file(path);
    std::string password;

    if (!std::getline(file, password) ||
        !validPassword(password)) {

        throw std::runtime_error(
            "Invalid saved password. Use --set-password"
        );
    }

    return password;
}

inline void savePassword(const std::string& password) {

    if (!validPassword(password)) {
        throw std::runtime_error(
            "Password must contain 4 to 8 digits"
        );
    }

    auto path = passwordPath();

    std::filesystem::create_directories(
        path.parent_path()
    );

    // mkstemp creates a private file with 0600 permissions.
    // Rename replaces the old password atomically.
    auto temp = path.string() + ".XXXXXX";

    int fd = ::mkstemp(temp.data());

    if (fd < 0) {
        throw std::runtime_error(
            "Cannot create password file"
        );
    }

    auto data = password + "\n";

    bool ok = ::write(
        fd,
        data.data(),
        data.size()
    ) == static_cast<ssize_t>(data.size());

    if (::close(fd) != 0) {
        ok = false;
    }

    if (!ok || ::rename(temp.c_str(), path.c_str()) != 0) {

        ::unlink(temp.c_str());

        throw std::runtime_error(
            "Cannot save password"
        );
    }
}


// ============================================================
// Gateway discovery
// ============================================================

struct Gateway {
    std::string interface;
    uint32_t address;
};

inline std::vector<Gateway> gateways() {

    std::vector<Gateway> result;

    std::ifstream file("/proc/net/route");

    std::string line;

    // Skip header.
    std::getline(file, line);

    while (std::getline(file, line)) {

        std::istringstream row(line);

        std::string iface;

        uint32_t destination;
        uint32_t gateway;
        uint32_t flags;

        if (row >> iface
                >> std::hex
                >> destination
                >> gateway
                >> flags) {

            if (destination == 0 &&
                gateway &&
                (flags & 3) == 3) {

                result.push_back({
                    iface,
                    gateway
                });
            }
        }
    }

    return result;
}


// ============================================================
// Automatic device announcement
// ============================================================

inline void announce(const std::string& listenIp) {

    char hostname[64]{};

    if (::gethostname(
            hostname,
            sizeof(hostname) - 1
        ) != 0) {

        return;
    }

    hostname[sizeof(hostname) - 1] = '\0';

    std::string message =
        std::string("NAADSETU/1\n") + hostname;

    auto routes = gateways();

    ifaddrs* interfaces = nullptr;

    if (::getifaddrs(&interfaces) != 0) {
        return;
    }

    in_addr requested{};

    if (::inet_pton(
            AF_INET,
            listenIp.c_str(),
            &requested
        ) != 1) {

        ::freeifaddrs(interfaces);
        return;
    }

    for (auto* i = interfaces; i; i = i->ifa_next) {

        if (!i->ifa_addr ||
            i->ifa_addr->sa_family != AF_INET ||
            !(i->ifa_flags & IFF_UP) ||
            (i->ifa_flags & IFF_LOOPBACK) ||
            !(i->ifa_flags & IFF_BROADCAST)) {

            continue;
        }

        auto local =
            *reinterpret_cast<sockaddr_in*>(
                i->ifa_addr
            );

        // Respect --listen if supplied.
        if (requested.s_addr &&
            requested.s_addr != local.sin_addr.s_addr) {

            continue;
        }

        int fd = ::socket(
            AF_INET,
            SOCK_DGRAM | SOCK_CLOEXEC,
            0
        );

        if (fd < 0) {
            continue;
        }

        int enabled = 1;

        ::setsockopt(
            fd,
            SOL_SOCKET,
            SO_BROADCAST,
            &enabled,
            sizeof(enabled)
        );

        local.sin_port = 0;

        if (::bind(
                fd,
                reinterpret_cast<sockaddr*>(&local),
                sizeof(local)
            ) == 0) {

            auto send = [&](in_addr address) {

                sockaddr_in target{};

                target.sin_family = AF_INET;
                target.sin_port = htons(5001);
                target.sin_addr = address;

                ::sendto(
                    fd,
                    message.data(),
                    message.size(),
                    MSG_DONTWAIT,
                    reinterpret_cast<sockaddr*>(&target),
                    sizeof(target)
                );
            };

            // Method 1: Local subnet broadcast.
            if (i->ifa_broadaddr) {

                send(
                    reinterpret_cast<sockaddr_in*>(
                        i->ifa_broadaddr
                    )->sin_addr
                );
            }

            // Method 2: Direct announcement to the
            // gateway, normally the Android hotspot.
            for (const auto& route : routes) {

                if (route.interface != i->ifa_name ||
                    !i->ifa_netmask) {

                    continue;
                }

                auto mask =
                    reinterpret_cast<sockaddr_in*>(
                        i->ifa_netmask
                    )->sin_addr.s_addr;

                // Only announce to a directly
                // connected gateway.
                if ((route.address & mask) ==
                    (local.sin_addr.s_addr & mask)) {

                    send(in_addr{route.address});
                }
            }
        }

        ::close(fd);
    }

    ::freeifaddrs(interfaces);
}

}
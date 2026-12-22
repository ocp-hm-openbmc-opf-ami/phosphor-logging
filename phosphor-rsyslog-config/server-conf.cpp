#include "server-conf.hpp"

#include "utils.hpp"
#include "xyz/openbmc_project/Common/error.hpp"

#include <phosphor-logging/elog.hpp>
#include <phosphor-logging/lg2.hpp>

#include <fstream>
#if __has_include("../../usr/include/phosphor-logging/elog-errors.hpp")
#include "../../usr/include/phosphor-logging/elog-errors.hpp"
#else
#include <phosphor-logging/elog-errors.hpp>
#endif
#include <arpa/inet.h>
#include <netdb.h>

#include <limits>
#include <optional>
#include <regex>
#include <string>

namespace phosphor
{
namespace rsyslog_config
{

namespace utils = phosphor::rsyslog_utils;
using namespace phosphor::logging;
using namespace sdbusplus::error::xyz::openbmc_project::common;

namespace internal
{

bool isIPv6Address(const std::string& addr)
{
    struct in6_addr result;
    return inet_pton(AF_INET6, addr.c_str(), &result) == 1;
}

std::optional<
    std::tuple<std::string, uint32_t, NetworkClient::TransportProtocol>>
    parseConfig(std::istream& ss)
{
    std::string line;
    while (std::getline(ss, line))
    {
        auto firstNonSpace = line.find_first_not_of(" \t");
        if (firstNonSpace == std::string::npos || line[firstNonSpace] == '#')
        {
            continue;
        }

        std::string serverAddress;
        std::string serverPort;
        NetworkClient::TransportProtocol serverTransportProtocol =
            NetworkClient::TransportProtocol::TCP;

        //"*.* @@<address>:<port>" or
        //"*.* @@[<ipv6-address>:<port>"
        auto start = line.find('@');
        if (start == std::string::npos || start + 1 >= line.size())
        {
            return {};
        }

        // Skip "*.* @@" or "*.* @"
        if (line.at(start + 1) == '@')
        {
            serverTransportProtocol = NetworkClient::TransportProtocol::TCP;
            start += 2;
        }
        else
        {
            serverTransportProtocol = NetworkClient::TransportProtocol::UDP;
            start++;
        }

        // Check if there is "[]", and make IPv6 address from it
        auto posColonLeft = line.find('[');
        auto posColonRight = line.find(']');
        if (posColonLeft != std::string::npos ||
            posColonRight != std::string::npos)
        {
            // It contains [ or ], so it should be an IPv6 address
            if (posColonLeft == std::string::npos ||
                posColonRight == std::string::npos)
            {
                // There either '[' or ']', invalid config
                return {};
            }
            if (line.size() < posColonRight + 2 ||
                line.at(posColonRight + 1) != ':')
            {
                // There is no ':', or no more content after ':', invalid config
                return {};
            }
            serverAddress =
                line.substr(posColonLeft + 1, posColonRight - posColonLeft - 1);
            serverPort = line.substr(posColonRight + 2);
        }
        else
        {
            auto pos = line.find(':');
            if (pos == std::string::npos)
            {
                // There is no ':', invalid config
                return {};
            }
            serverAddress = line.substr(start, pos - start);
            serverPort = line.substr(pos + 1);
        }

        if (serverAddress.empty() || serverPort.empty())
        {
            return {};
        }

        try
        {
            return std::make_tuple(std::move(serverAddress),
                                   std::stoul(serverPort),
                                   serverTransportProtocol);
        }
        catch (const std::exception& ex)
        {
            lg2::error("Invalid config: {ERR}", "ERR", ex);
            return {};
        }
    }

    return {};
}

std::tuple<std::optional<uint16_t>, std::optional<bool>> parseLogrotateConfig(
    std::istream& ss)
{
    std::string line;
    bool inTargetBlock = false;
    std::optional<uint16_t> parsedSize;
    std::optional<bool> parsedRotateCount;

    std::regex sizeRegex(R"(^\s*size\s+(\d+)([kK]?)\s*$)");
    std::regex rotateRegex(R"(^\s*rotate\s+(\d+)\s*$)");

    while (std::getline(ss, line))
    {
        if (line.find("/var/log/*.log") != std::string::npos)
        {
            inTargetBlock = true;
            continue;
        }

        if (!inTargetBlock)
        {
            continue;
        }

        if (line.find('}') != std::string::npos)
        {
            inTargetBlock = false;
            continue;
        }

        std::smatch match;
        if (std::regex_match(line, match, sizeRegex) && match.size() >= 2)
        {
            try
            {
                auto sizeValue = std::stoul(match[1].str());
                if (match.size() >= 3 && !match[2].str().empty())
                {
                    sizeValue *= 1024;
                }

                if (sizeValue <= std::numeric_limits<uint16_t>::max())
                {
                    parsedSize = static_cast<uint16_t>(sizeValue);
                }
            }
            catch (const std::exception&)
            {
                // Ignore malformed value and keep current property default.
            }
        }
        else if (std::regex_match(line, match, rotateRegex) &&
                 match.size() >= 2)
        {
            try
            {
                parsedRotateCount = (std::stoul(match[1].str()) > 0);
            }
            catch (const std::exception&)
            {
                // Ignore malformed value and keep current property default.
            }
        }
    }

    return std::make_tuple(parsedSize, parsedRotateCount);
}

} // namespace internal

std::string Server::address(std::string value)
{
    using Argument = xyz::openbmc_project::common::InvalidArgument;
    std::string result{};

    try
    {
        auto serverAddress = address();
        if (serverAddress == value)
        {
            return serverAddress;
        }

        if (!value.empty() && !addressValid(value))
        {
            elog<InvalidArgument>(Argument::ARGUMENT_NAME("Address"),
                                  Argument::ARGUMENT_VALUE(value.c_str()));
        }

        writeConfig(value, port(), transportProtocol(), configFilePath.c_str());
        result = NetworkClient::address(value);
    }
    catch (const InvalidArgument& e)
    {
        throw;
    }
    catch (const InternalFailure& e)
    {
        throw;
    }
    catch (const std::exception& e)
    {
        lg2::error("Exception: {ERR}", "ERR", e);
        elog<InternalFailure>();
    }

    return result;
}

uint16_t Server::port(uint16_t value)
{
    uint16_t result{};

    try
    {
        auto serverPort = port();
        if (serverPort == value)
        {
            return serverPort;
        }

        writeConfig(address(), value, transportProtocol(),
                    configFilePath.c_str());
        result = NetworkClient::port(value);
    }
    catch (const InternalFailure& e)
    {
        throw;
    }
    catch (const std::exception& e)
    {
        lg2::error("Exception: {ERR}", "ERR", e);
        elog<InternalFailure>();
    }

    return result;
}

NetworkClient::TransportProtocol Server::transportProtocol(
    NetworkClient::TransportProtocol value)
{
    TransportProtocol result{};
    const std::string filePath = "/etc/rsyslog.conf";
    const std::string tempPath = "/etc/rsyslog.conf.tmp";
    std::ifstream inFile(filePath);
    std::ofstream outFile(tempPath);

    try
    {
        auto serverTransportProtocol = transportProtocol();
        if (serverTransportProtocol == value)
        {
            return serverTransportProtocol;
        }

        writeConfig(address(), port(), value, configFilePath.c_str());
        result = NetworkClient::transportProtocol(value);

        if (value == NetworkClient::TransportProtocol::TCP)
        {
            std::string line;
            while (std::getline(inFile, line))
            {
                std::string trimmed = line;
                trimmed.erase(0, trimmed.find_first_not_of(" \t"));

                if (trimmed == "#module(load=\"imtcp\")" ||
                    trimmed == "#module(load=\"lmnsd_ossl\")")
                {
                    auto pos = line.find('#');
                    if (pos != std::string::npos)
                    {
                        line.erase(pos, 1);
                    }
                }
                outFile << line << '\n';
                if (!outFile)
                {
                    log<level::ERR>("Error writing to temp file");
                    return result;
                }
            }

            inFile.close();
            outFile.close();

            if (std::rename(tempPath.c_str(), filePath.c_str()) != 0)
            {
                log<level::ERR>("Error replacing original file");
                std::remove(tempPath.c_str());
            }
        }
        else if (value == NetworkClient::TransportProtocol::UDP)
        {
            std::string line;
            while (std::getline(inFile, line))
            {
                std::string trimmed = line;
                trimmed.erase(0, trimmed.find_first_not_of(" \t"));

                if (trimmed == "module(load=\"imtcp\")" ||
                    trimmed == "module(load=\"lmnsd_ossl\")")
                {
                    if (trimmed[0] != '#')
                    {
                        outFile << "#" << line << "\n";
                        continue;
                    }
                }
                outFile << line << "\n";
            }

            inFile.close();
            outFile.close();

            if (std::rename(tempPath.c_str(), filePath.c_str()) != 0)
            {
                log<level::ERR>("Failed to replace original config file.");
                return result;
            }
        }
    }
    catch (const InternalFailure& e)
    {
        throw;
    }
    catch (const std::exception& e)
    {
        lg2::error("Exception: {ERR}", "ERR", e);
        elog<InternalFailure>();
    }

    return result;
}

void Server::writeConfig(
    const std::string& serverAddress, uint16_t serverPort,
    NetworkClient::TransportProtocol serverTransportProtocol,
    const char* filePath)
{
    std::fstream stream(filePath, std::fstream::out);

    if (serverPort && !serverAddress.empty())
    {
        std::string type =
            (serverTransportProtocol == NetworkClient::TransportProtocol::UDP)
                ? "@"
                : "@@";
        // write '*.* @@<remote-host>:<port>' or '*.* @<remote-host>:<port>'
        if (internal::isIPv6Address(serverAddress))
        {
            stream << "*.* " << type << "[" << serverAddress
                   << "]:" << serverPort;
        }
        else
        {
            stream << "*.* " << type << serverAddress << ":" << serverPort;
        }
    }
    else // this is a disable request
    {
        // dummy action to avoid error 2103 on startup
        stream << "*.* /dev/null";
    }

    stream << std::endl;

    restart();
}

bool Server::addressValid(const std::string& address)
{
    addrinfo hints{};
    addrinfo* res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags |= AI_CANONNAME;

    auto result = getaddrinfo(address.c_str(), nullptr, &hints, &res);
    if (result)
    {
        lg2::error("bad address: {ADDRESS}, errno={ERRNO}", "ADDRESS", address,
                   "ERRNO", result);
        return false;
    }

    freeaddrinfo(res);
    return true;
}

void Server::restore(const char* filePath)
{
    std::fstream stream(filePath, std::fstream::in);

    auto ret = internal::parseConfig(stream);
    if (ret)
    {
        NetworkClient::address(std::get<0>(*ret));
        NetworkClient::port(std::get<1>(*ret));
        NetworkClient::transportProtocol(std::get<2>(*ret));
    }

    std::fstream rotateStream("/etc/logrotate.d/logrotate.rsyslog",
                              std::fstream::in);
    auto rotateRet = internal::parseLogrotateConfig(rotateStream);
    if (std::get<0>(rotateRet))
    {
        NetworkClient::fileSize(*std::get<0>(rotateRet));
    }
    if (std::get<1>(rotateRet))
    {
        NetworkClient::rotateCount(*std::get<1>(rotateRet));
    }
}

void Server::updateSizeValue(uint16_t newSize, const char* filePath)
{
    std::ifstream inputFile(filePath);
    if (!inputFile)
    {
        log<level::ERR>("Error opening file: ");
        return;
    }

    std::string content;
    std::string line;
    bool inTargetBlock = false;

    std::regex sizeRegex(R"(\s*size\s*\d+[kK]?)");

    while (std::getline(inputFile, line))
    {
        if (line.find("/var/log/*.log") != std::string::npos)
        {
            inTargetBlock = true;
        }
        if (inTargetBlock && line.find("}") != std::string::npos)
        {
            inTargetBlock = false;
        }
        if (inTargetBlock && std::regex_search(line, sizeRegex))
        {
            // Preserve leading spaces and update size format
            std::smatch match;
            if (std::regex_search(line, match, std::regex(R"(^\s*)")))
            {
                std::string leadingSpaces = match.str(0);
                line = leadingSpaces + "size " + std::to_string(newSize);
            }
        }
        content += line + "\n";
    }
    inputFile.close();

    // Writing back to file
    std::ofstream outputFile(filePath, std::ios::trunc);
    if (!outputFile)
    {
        log<level::ERR>("Error writing to file: ");
        return;
    }

    outputFile << content;
    outputFile.close();
    restart();
}

void Server::updateRotateValue(bool rotateValue, const char* filePath)
{
    std::ifstream inputFile(filePath);
    if (!inputFile)
    {
        log<level::ERR>("Error opening file: ");
        return;
    }

    std::string content;
    std::string line;
    bool inTargetBlock = false;
    while (std::getline(inputFile, line))
    {
        if (line.find("/var/log/*.log") != std::string::npos)
        {
            inTargetBlock = true;
        }
        if (inTargetBlock && std::regex_search(line, std::regex(R"(})")))
        {
            inTargetBlock = false;
        }
        if (inTargetBlock &&
            std::regex_search(line, std::regex(R"(rotate\s+\d+)")))
        {
            line = std::string("        rotate ") + (rotateValue ? "1" : "0");
        }
        content += line + "\n";
    }
    inputFile.close();

    std::ofstream outputFile(filePath, std::ios::trunc);
    if (!outputFile)
    {
        log<level::ERR>("Error writing to file: ");
        return;
    }

    outputFile << content;
    outputFile.close();
    restart();
}

bool Server::rotateCount(bool rotateValue)
{
    uint16_t updatedValue{};

    try
    {
        auto currentValue = rotateCount();
        if (currentValue == rotateValue)
        {
            return currentValue;
        }

        updateRotateValue(rotateValue);
        updatedValue = NetworkClient::rotateCount(rotateValue);
    }
    catch (const InternalFailure& e)
    {
        throw;
    }
    catch (const std::exception& e)
    {
        log<level::ERR>(e.what());
        elog<InternalFailure>();
    }

    return updatedValue;
}

uint16_t Server::fileSize(uint16_t newSize)
{
    uint16_t updatedSize{};
    constexpr uint16_t maxFileSize = 65535;
    try
    {
        auto currentSize = fileSize();
        if (currentSize == newSize || newSize > maxFileSize)
        {
            return currentSize;
        }

        updateSizeValue(newSize);
        updatedSize = NetworkClient::fileSize(newSize);
    }
    catch (const InternalFailure& e)
    {
        throw;
    }
    catch (const std::exception& e)
    {
        log<level::ERR>(e.what());
        elog<InternalFailure>();
    }

    return updatedSize;
}

void Server::restart()
{
    utils::restart();
}

} // namespace rsyslog_config
} // namespace phosphor

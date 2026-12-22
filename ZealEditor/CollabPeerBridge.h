#pragma once
#include "../EngineRuntimeZeal/ZealConstants.h"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

struct CollabPeerSettings
{
    std::string signalingHost = "0.peerjs.com";
    int signalingPort = ZealConstants::Editor::CollabPeerSettings::DefaultSignalingPort;
    std::string signalingPath = "/";
    bool secure = true;
    std::string stunUrl = "stun:stun.l.google.com:19302";
    std::string turnUrl;
    std::string turnUsername;
    std::string turnCredential;
    bool relayOnly = false;
};

// Loopback-only HTTP + WebSocket bridge that lets a local browser tab (running PeerJS WebRTC)
// tunnel the exact same Zeal TCP collaboration stream across different networks without Node
// or router port forwarding.
class CollabPeerBridge
{
public:
    CollabPeerBridge();
    ~CollabPeerBridge();
    CollabPeerBridge(const CollabPeerBridge&) = delete;
    CollabPeerBridge& operator=(const CollabPeerBridge&) = delete;

    static std::string NewCode();
    static std::optional<std::string> NormalizeCode(const std::string& input);

    bool StartHost(std::uint16_t hostTcpPort, const std::filesystem::path& webDir,
                   const CollabPeerSettings& settings, std::string& outError);
    bool StartGuest(const std::string& sessionCode, const std::filesystem::path& webDir,
                    const CollabPeerSettings& settings, std::string& outError);
    void Stop();

    bool IsActive() const;
    bool IsHost() const;
    bool IsReady() const;
    bool HelperAlive() const;
    std::string Status() const;
    std::string LastError() const;
    std::string Code() const;
    std::string Url() const;
    std::uint16_t ClientPort() const;

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};

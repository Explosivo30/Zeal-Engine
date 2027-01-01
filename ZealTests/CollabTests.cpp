#include "CollabClient.h"
#include "CollabCommand.h"
#include "CollabServer.h"
#include "EditCommand.h"

#include <chrono>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(std::string("CollabTests failed: ") + message);
    }
}

bool WaitUntil(const std::function<void()>& step, const std::function<bool()>& done, int timeoutMs = 4000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        step();
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    step();
    return done();
}

void DrainClient(CollabClient& client, Scene& clientScene, double nowSeconds, int* snapshotCount = nullptr) {
    std::vector<CollabMessage> incoming;
    std::vector<std::string> logs;
    client.Poll(nowSeconds, incoming, logs);
    for (const CollabMessage& msg : incoming) {
        if (msg.kind == CollabMessageKind::SceneSnapshot) {
            clientScene = msg.scene;
            if (snapshotCount) {
                ++(*snapshotCount);
            }
        } else {
            ApplyCollabMessage(clientScene, msg);
        }
    }
}

void TestMultiClientIdsLocksBurstAndUndo() {
    Scene hostScene;
    hostScene.SetIdNamespace(1u);
    GameObject rootCube;
    rootCube.name = "SharedCube";
    rootCube.transform.position = {0.0f, 1.0f, 0.0f};
    const uint32_t sharedId = hostScene.Add(std::move(rootCube));

    CollabServer server;
    Require(server.Start(0, true, "HostPC"), "CollabServer binds ephemeral loopback port");
    const uint16_t port = server.Port();
    Require(port != 0, "CollabServer assigned valid port");

    Scene sceneA;
    Scene sceneB;
    CollabClient clientA;
    CollabClient clientB;
    Require(clientA.Connect("127.0.0.1", port, "AlicePC", true), "Client A connects");
    Require(clientB.Connect("127.0.0.1", port, "BobPC", true), "Client B connects");

    double clockSec = 10.0;
    auto pumpAll = [&]() {
        clockSec += 0.01;
        bool mod = false;
        std::vector<std::string> sLogs;
        server.Poll(hostScene, true, clockSec, mod, sLogs);
        DrainClient(clientA, sceneA, clockSec);
        DrainClient(clientB, sceneB, clockSec);
    };

    Require(WaitUntil(pumpAll, [&]() {
        return clientA.IsConnected() && clientB.IsConnected() &&
               clientA.LocalPeerId() != 0 && clientB.LocalPeerId() != 0 &&
               sceneA.Find(sharedId) != nullptr && sceneB.Find(sharedId) != nullptr;
    }), "Both clients connect, receive Welcome and initial SceneSnapshot");

    Require(clientA.LocalPeerId() != clientB.LocalPeerId(), "Clients receive distinct peer IDs");
    Require(clientA.ConsumeJustSynced() && clientB.ConsumeJustSynced(), "Clients report initial sync flag");

    sceneA.SetIdNamespace(clientA.LocalPeerId());
    sceneB.SetIdNamespace(clientB.LocalPeerId());

    // Concurrent object creation burst (>128 frames) verifies zero ID collisions and reliable write queue
    constexpr int kBurstCount = 75;
    std::vector<uint32_t> createdByA;
    std::vector<uint32_t> createdByB;
    for (int i = 0; i < kBurstCount; ++i) {
        GameObject objA;
        objA.name = "AliceObj_" + std::to_string(i);
        const uint32_t idA = sceneA.Add(std::move(objA));
        createdByA.push_back(idA);
        clientA.SendUpsertObject(*sceneA.Find(idA));

        GameObject objB;
        objB.name = "BobObj_" + std::to_string(i);
        const uint32_t idB = sceneB.Add(std::move(objB));
        createdByB.push_back(idB);
        clientB.SendUpsertObject(*sceneB.Find(idB));
    }

    const std::size_t expectedTotal = 1u + static_cast<std::size_t>(kBurstCount) * 2u;
    Require(WaitUntil(pumpAll, [&]() {
        return hostScene.objects.size() == expectedTotal &&
               sceneA.objects.size() == expectedTotal &&
               sceneB.objects.size() == expectedTotal;
    }, 5000), "All 150 concurrent burst objects arrive on Host and both Clients with zero drops or collisions");

    // Authoritative lock prevents Client B from moving an object locked by Client A
    clientA.SendLockRequest(sharedId);
    Require(WaitUntil(pumpAll, [&]() {
        return server.LockOwner(sharedId) == clientA.LocalPeerId() &&
               clientB.IsLockedByOther(sharedId);
    }), "Lock propagates authoritatively to server and Client B");

    SetTransformCommand unauthorizedMove{};
    unauthorizedMove.objectId = sharedId;
    unauthorizedMove.localTransform.position = {99.0f, 99.0f, 99.0f};
    ApplySetTransform(sceneB, unauthorizedMove);
    clientB.SendTransform(unauthorizedMove);

    Require(WaitUntil(pumpAll, [&]() {
        const GameObject* restored = sceneB.Find(sharedId);
        return restored != nullptr && glm::length(restored->transform.position - glm::vec3(0.0f, 1.0f, 0.0f)) < 1e-3f;
    }), "Server rejects unauthorized edit and restores authoritative object on Client B");

    // Command-based Undo/Redo on Client A syncs cleanly via deltas
    CommandHistory historyA;
    const uint32_t targetId = createdByA.front();
    GameObject* objA = sceneA.Find(targetId);
    Require(objA != nullptr, "Client A target object exists");
    const std::string beforeJson = Scene::EncodeObjectJson(*objA);
    objA->name = "RenamedByCommand";
    const std::string afterJson = Scene::EncodeObjectJson(*objA);
    historyA.PushExecuted(std::make_unique<ModifyObjectsCommand>(
        "Rename", std::vector<ModifyObjectsCommand::ObjectDelta>{{targetId, beforeJson, afterJson}}));
    clientA.SendUpsertObject(*objA);

    Require(WaitUntil(pumpAll, [&]() {
        const GameObject* onB = sceneB.Find(targetId);
        return onB != nullptr && onB->name == "RenamedByCommand";
    }), "Client A command edit replicates to Client B");

    Require(historyA.Undo(sceneA), "Client A command undo succeeds");
    clientA.SendUpsertObject(*sceneA.Find(targetId));
    Require(WaitUntil(pumpAll, [&]() {
        const GameObject* onHost = hostScene.Find(targetId);
        const GameObject* onB = sceneB.Find(targetId);
        return onHost != nullptr && onHost->name == "AliceObj_0" &&
               onB != nullptr && onB->name == "AliceObj_0";
    }), "Client A command undo replicates cleanly without overwriting other peers");

    // Explicit RequestSnapshot resyncs client on demand
    int snapCountA = 0;
    clientA.RequestSnapshot();
    Require(WaitUntil([&]() {
        clockSec += 0.01;
        bool mod = false;
        std::vector<std::string> sLogs;
        server.Poll(hostScene, true, clockSec, mod, sLogs);
        DrainClient(clientA, sceneA, clockSec, &snapCountA);
        DrainClient(clientB, sceneB, clockSec);
    }, [&]() {
        return snapCountA >= 1 && clientA.SceneRevision() == server.SceneRevision();
    }), "RequestSnapshot delivers authoritative revision to client");

    // Queue an object update between two transforms while each TCP writer is busy.
    // The later transform must still be applied after the full object update.
    GameObject updated = *sceneA.Find(targetId);
    updated.name = "ClientQueueOrder";
    updated.transform.position.x = 2.0f;
    Transform firstMove = updated.transform;
    firstMove.position.x = 1.0f;
    Transform lastMove = updated.transform;
    lastMove.position.x = 3.0f;
    clientA.SendPresence(CollabPresence{});
    clientA.SendTransform({targetId, firstMove});
    clientA.SendUpsertObject(updated);
    clientA.SendTransform({targetId, lastMove});
    Require(WaitUntil(pumpAll, [&]() {
        const GameObject* onHost = hostScene.Find(targetId);
        const GameObject* onB = sceneB.Find(targetId);
        return onHost && onB && onHost->name == updated.name && onB->name == updated.name &&
               onHost->transform.position.x == lastMove.position.x &&
               onB->transform.position.x == lastMove.position.x;
    }), "Client and server keep the later transform after the queued object update");

    updated.name = "HostQueueOrder";
    *hostScene.Find(targetId) = updated;
    hostScene.Find(targetId)->transform = lastMove;
    server.BroadcastUpsertObject(*hostScene.Find(sharedId));
    server.BroadcastTransform({targetId, firstMove});
    server.BroadcastUpsertObject(updated);
    server.BroadcastTransform({targetId, lastMove});
    Require(WaitUntil(pumpAll, [&]() {
        const GameObject* onA = sceneA.Find(targetId);
        const GameObject* onB = sceneB.Find(targetId);
        return onA && onB && onA->name == updated.name && onB->name == updated.name &&
               onA->transform.position.x == lastMove.position.x &&
               onB->transform.position.x == lastMove.position.x;
    }), "Both clients apply the later transform after the host's queued object update");

    clientA.Disconnect();
    clientB.Disconnect();
    server.Stop();
}

void TestAutoReconnectAndHeartbeat() {
    Scene hostScene;
    hostScene.SetIdNamespace(1u);
    GameObject initial;
    initial.name = "BeforeDrop";
    hostScene.Add(std::move(initial));

    CollabServer server;
    Require(server.Start(0, true, "HostPC"), "Reconnect test server starts");
    const uint16_t port = server.Port();

    Scene guestScene;
    CollabClient client;
    Require(client.Connect("127.0.0.1", port, "GuestPC", true), "Reconnect test client connects");

    double clockSec = 1.0;
    int snapshots = 0;
    auto pump = [&]() {
        clockSec += 0.02;
        bool mod = false;
        std::vector<std::string> sLogs;
        server.Poll(hostScene, true, clockSec, mod, sLogs);
        DrainClient(client, guestScene, clockSec, &snapshots);
    };

    Require(WaitUntil(pump, [&]() {
        return client.IsConnected() && snapshots >= 1 && guestScene.objects.size() == 1;
    }), "Guest receives initial snapshot");
    Require(client.ConsumeJustSynced(), "Guest consumed initial sync");

    // Simulate Host restart + offline scene edit while Guest is disconnected
    server.Stop();
    Require(WaitUntil(pump, [&]() {
        return !client.IsConnected() && client.IsReconnecting();
    }), "Guest enters auto-reconnecting state after drop");

    GameObject offlineAdded;
    offlineAdded.name = "AddedWhileDisconnected";
    hostScene.Add(std::move(offlineAdded));

    Require(server.Start(port, true, "HostPC"), "Host restarts on same port");
    snapshots = 0;
    Require(WaitUntil(pump, [&]() {
        return client.IsConnected() && snapshots >= 1 && guestScene.objects.size() == 2;
    }, 5000), "Guest auto-reconnects and receives updated SceneSnapshot");
    Require(client.ConsumeJustSynced(), "Guest signals resync so Editor resets stale Undo history");

    // Advance clock past ping interval to verify Ping/Pong heartbeat roundtrip
    clockSec += 4.0;
    Require(WaitUntil(pump, [&]() {
        return client.IsConnected() && client.LastRttMs() >= 0.0 && server.ClientCount() == 1;
    }), "Heartbeat Ping/Pong keeps session healthy");

    client.Disconnect();
    server.Stop();
}

void TestMaterialDeltaPresenceAndDeltaRecovery() {
    // 1. Enhanced CollabPresence JSON roundtrip (camUp, camFov, camAspect, camOrtho, surface normal & object-local anchor)
    {
        CollabPresence p{};
        p.peerId = 2;
        p.camPos = {1.0f, 2.5f, 3.0f};
        p.camForward = {0.0f, 0.0f, -1.0f};
        p.camUp = {0.0f, 1.0f, 0.0f};
        p.camFov = 72.5f;
        p.camAspect = 1.6f;
        p.camOrtho = true;
        p.hasPointer = true;
        p.pointerPos = {4.0f, 1.5f, 0.0f};
        p.hasPointerNormal = true;
        p.pointerNormal = {0.0f, 0.0f, 1.0f};
        p.pointerObjectId = 42;
        p.pointerLocalPos = {0.5f, 0.25f, 0.15f};
        p.pointerLocalNormal = {0.0f, 0.0f, 1.0f};
        const std::string json = PresenceToJson(p);
        const std::optional<CollabMessage> parsed = CollabMessageFromJson(json);
        Require(parsed.has_value() && parsed->kind == CollabMessageKind::Presence,
                "Enhanced Presence JSON parses cleanly");
        Require(std::abs(parsed->presence.camFov - 72.5f) < 1e-3f && parsed->presence.camOrtho,
                "Presence camFov & camOrtho roundtrip");
        Require(parsed->presence.hasPointerNormal && parsed->presence.pointerObjectId == 42 &&
                glm::length(parsed->presence.pointerLocalPos - glm::vec3(0.5f, 0.25f, 0.15f)) < 1e-4f,
                "Presence surface normal & object-local anchor roundtrip");
    }

    // 2. MaterialDelta live sync + Incremental Delta Recovery (lastSequence) without wiping Undo
    Scene hostScene;
    hostScene.SetIdNamespace(1);
    GameObject box;
    box.name = "SyncedBox";
    box.transform.position = {1.0f, 0.0f, 0.0f};
    const uint32_t boxId = hostScene.Add(std::move(box));

    CollabServer server;
    Require(server.Start(0, true, "HostPC"), "Server starts for EZCollab parity test");
    const uint16_t port = server.Port();

    Scene sceneA, sceneB;
    CollabClient clientA, clientB;
    Require(clientA.Connect("127.0.0.1", port, "PeerA", false), "PeerA connects");
    Require(clientB.Connect("127.0.0.1", port, "PeerB", false), "PeerB connects");

    double clockSec = 1.0;
    int snapsA = 0, snapsB = 0;
    std::vector<CollabClient::MaterialDeltaEvent> matEventsA, matEventsB;
    std::vector<CollabServer::MaterialDeltaEvent> matEventsHost;
    auto pump = [&]() {
        clockSec += 0.02;
        bool mod = false;
        std::vector<std::string> sLogs;
        server.Poll(hostScene, true, clockSec, mod, sLogs);
        for (auto& ev : server.DrainMaterialDeltas()) matEventsHost.push_back(std::move(ev));
        DrainClient(clientA, sceneA, clockSec, &snapsA);
        DrainClient(clientB, sceneB, clockSec, &snapsB);
        for (auto& ev : clientA.DrainMaterialDeltas()) matEventsA.push_back(std::move(ev));
        for (auto& ev : clientB.DrainMaterialDeltas()) matEventsB.push_back(std::move(ev));
    };

    Require(WaitUntil(pump, [&]() {
        return clientA.IsConnected() && clientB.IsConnected() &&
               snapsA >= 1 && snapsB >= 1 &&
               sceneA.Find(boxId) != nullptr && sceneB.Find(boxId) != nullptr;
    }), "Both peers receive initial snapshot");
    (void)clientA.ConsumeJustSynced();
    (void)clientB.ConsumeJustSynced();

    // Host broadcasts MaterialDelta -> both peers receive it
    server.BroadcastMaterialDelta("Assets/Materials/Brick.zealmat", R"({"name":"Brick","roughness":0.42})");
    Require(WaitUntil(pump, [&]() {
        return !matEventsA.empty() && !matEventsB.empty();
    }), "Both peers receive Host MaterialDelta");
    Require(matEventsA.back().materialKey == "Assets/Materials/Brick.zealmat", "PeerA got Brick MaterialDelta");

    // PeerA sends MaterialDelta -> Host and PeerB receive it
    matEventsB.clear();
    clientA.SendMaterialDelta("Assets/Materials/Metal.zealmat", R"({"name":"Metal","metallic":0.95})");
    Require(WaitUntil(pump, [&]() {
        return !matEventsHost.empty() && !matEventsB.empty();
    }), "Host and PeerB receive PeerA MaterialDelta");
    Require(matEventsHost.back().materialKey == "Assets/Materials/Metal.zealmat", "Host got Metal MaterialDelta");

    // Incremental Delta Recovery: PeerA disconnects, Host mutates scene, PeerA reconnects with lastSequence
    const uint64_t savedSeqA = clientA.LastSequence();
    Require(savedSeqA > 0, "PeerA tracked non-zero lastSequence");
    clientA.Disconnect();
    Require(WaitUntil(pump, [&]() { return server.ClientCount() == 1; }), "Server noticed PeerA disconnect");

    // Host moves box and adds a new object while PeerA is offline
    hostScene.Find(boxId)->transform.position = {9.5f, 2.0f, -1.0f};
    server.BroadcastTransform(SetTransformCommand{boxId, hostScene.Find(boxId)->transform});
    GameObject missedObj;
    missedObj.name = "MissedWhileOffline";
    const uint32_t missedId = hostScene.Add(std::move(missedObj));
    server.BroadcastUpsertObject(*hostScene.Find(missedId));

    snapsA = 0;
    clientA.SetLastSequenceForReconnect(savedSeqA);
    Require(clientA.Connect("127.0.0.1", port, "PeerA", false), "PeerA reconnects with saved sequence");
    Require(WaitUntil(pump, [&]() {
        return clientA.IsConnected() && sceneA.Find(missedId) != nullptr &&
               sceneA.Find(boxId) != nullptr &&
               std::abs(sceneA.Find(boxId)->transform.position.x - 9.5f) < 1e-3f;
    }), "PeerA recovered missed transform & new object via delta replay");
    Require(clientA.ConsumeRecoveredIncrementally(), "PeerA flagged incremental delta recovery");
    Require(snapsA == 0 && !clientA.ConsumeJustSynced(),
            "Incremental delta recovery sent ZERO full SceneSnapshots (preserving Undo history)");

    clientA.Disconnect();
    clientB.Disconnect();
    server.Stop();
}

} // namespace

void RunCollabTests() {
    TestMultiClientIdsLocksBurstAndUndo();
    TestAutoReconnectAndHeartbeat();
    TestMaterialDeltaPresenceAndDeltaRecovery();
}

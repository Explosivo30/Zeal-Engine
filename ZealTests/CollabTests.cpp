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

} // namespace

void RunCollabTests() {
    TestMultiClientIdsLocksBurstAndUndo();
    TestAutoReconnectAndHeartbeat();
}

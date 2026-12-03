#include <asio.hpp>
#include <iostream>
#include "CollabFrame.h"
#include <charconv>
#include <cstdint>
#include <deque>
#include <set>
#include <string_view>
#include "CollabCommand.h"
#include <optional>
#include <utility>
#include <memory>

int SendTransform(std::uint16_t port, const SetTransformCommand& command)
{
    // Network operations
    asio::io_context io;
    asio::ip::tcp::socket connection(io);

    // Server IP and port.
    const asio::ip::tcp::endpoint server(asio::ip::address_v4::loopback(), port);

    asio::error_code error;
    connection.connect(server, error);

    if (error)
    {
        std::cerr << "Could not connect: " << error.message() << '\n';
        return 1;
    }

    const std::string json = TransformToJson(command);
    const std::string frame = MakeCollabFrame(json);

    asio::write(connection, asio::buffer(frame), error);

    if (error)
    {
        std::cerr << "Could not send: " << error.message() << '\n';
        return 1;
    }

    std::cout << "Message sent: " << frame;

    // Wait for the server's accepted broadcast frame before closing.
    constexpr std::size_t maxReplyBytes = 64 * 1024;
    std::string replyBuffer;
    asio::read_until(connection, asio::dynamic_buffer(replyBuffer, maxReplyBytes), '\n', error);

    if (error)
    {
        std::cerr << "Could not read server reply: " << error.message() << '\n';
        return 1;
    }

    const std::optional<std::string> replyMessage = TryReadCollabFrame(replyBuffer);
    const std::optional<SetTransformCommand> accepted =
        replyMessage ? TransformFromJson(*replyMessage) : std::nullopt;

    if (!accepted)
    {
        std::cerr << "Invalid reply from server.\n";
        return 1;
    }

    std::cout << "Server accepted X=" << accepted->localTransform.position.x << '\n';

    // Graceful TCP shutdown so the server sees a clean EOF instead of a connection reset.
    asio::error_code ignored;
    connection.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
    connection.close(ignored);
    return 0;
}

class TransformReceiver;

class CollabHub
{
public:
    void Join(std::shared_ptr<TransformReceiver> session)
    {
        sessions.insert(std::move(session));
        std::cout << "Client joined. Active clients: " << sessions.size() << std::endl;
    }

    void Leave(const std::shared_ptr<TransformReceiver>& session)
    {
        if (sessions.erase(session) > 0)
        {
            std::cout << "Client left. Active clients: " << sessions.size() << std::endl;
        }
    }

    void Broadcast(const std::string& frame);

private:
    std::set<std::shared_ptr<TransformReceiver>> sessions;
};

class TransformReceiver : public std::enable_shared_from_this<TransformReceiver>
{
public:
    TransformReceiver(asio::ip::tcp::socket connection, CollabHub& hub,
        Scene& testScene, std::uint32_t cubeId)
        : connection(std::move(connection)),
        hub(hub),
        testScene(testScene),
        cubeId(cubeId)
    {
    }

    void Start()
    {
        hub.Join(shared_from_this());
        ReadNext();
    }

    void Send(std::string frame)
    {
        if (!connection.is_open()) return;

        const bool writeInProgress = !writeQueue.empty();
        writeQueue.push_back(std::move(frame));

        // Only start async_write if no other write is currently running on this socket.
        if (!writeInProgress)
        {
            WriteNext();
        }
    }

private:
    asio::ip::tcp::socket connection;
    CollabHub& hub;
    Scene& testScene;
    const std::uint32_t cubeId;
    std::string buffer;
    std::deque<std::string> writeQueue;

    void ReadNext()
    {
        constexpr std::size_t maxBufferBytes = 64 * 1024;

        // Keep this receiver alive while the read is pending.
        const std::shared_ptr<TransformReceiver> self = shared_from_this();

        asio::async_read_until(
            connection,
            asio::dynamic_buffer(buffer, maxBufferBytes),
            '\n',
            [self](const asio::error_code& error, std::size_t)
            {
                self->OnRead(error);
            });
    }

    void WriteNext()
    {
        const std::shared_ptr<TransformReceiver> self = shared_from_this();

        // writeQueue.front() stays alive in memory until Asio finishes writing it.
        asio::async_write(
            connection,
            asio::buffer(writeQueue.front()),
            [self](const asio::error_code& writeError, std::size_t)
            {
                if (writeError)
                {
                    if (writeError != asio::error::operation_aborted)
                    {
                        std::cerr << "Could not send transform to client: "
                                  << writeError.message() << '\n';
                    }
                    self->Disconnect();
                    return;
                }

                self->writeQueue.pop_front();
                if (!self->writeQueue.empty())
                {
                    self->WriteNext();
                }
            });
    }

    void Disconnect()
    {
        asio::error_code ignored;
        connection.close(ignored);
        writeQueue.clear();
        hub.Leave(shared_from_this());
    }

    void OnRead(const asio::error_code& error)
    {
        if (error == asio::error::eof && buffer.empty())
        {
            Disconnect();
            return;
        }

        if (error)
        {
            if (error != asio::error::operation_aborted)
            {
                std::cerr << "Could not read the message: "
                    << error.message() << '\n';
            }
            Disconnect();
            return;
        }

        const std::optional<std::string> message = TryReadCollabFrame(buffer);
        if (!message)
        {
            Disconnect();
            return;
        }

        const std::optional<SetTransformCommand> command =
            TransformFromJson(*message);

        if (!command)
        {
            std::cerr << "Invalid transform message.\n";
            Disconnect();
            return;
        }

        if (!ApplySetTransform(testScene, *command))
        {
            std::cerr << "Object not found: " << command->objectId << '\n';
            Disconnect();
            return;
        }

        const GameObject* cube = testScene.Find(cubeId);
        std::cout << "Cube X after the command: "
            << cube->transform.position.x << std::endl;

        const std::string acceptedFrame = MakeCollabFrame(TransformToJson(*command));
        hub.Broadcast(acceptedFrame);

        ReadNext();
    }
};

void CollabHub::Broadcast(const std::string& frame)
{
    for (const std::shared_ptr<TransformReceiver>& session : sessions)
    {
        session->Send(frame);
    }
}

void AcceptNext(asio::ip::tcp::acceptor& listener, CollabHub& hub, int& exitCode,
    Scene& testScene, std::uint32_t cubeId)
{
    listener.async_accept(
        [&listener, &hub, &exitCode, &testScene, cubeId](
            const asio::error_code& error, asio::ip::tcp::socket connection)
        {
            if (error)
            {
                std::cerr << "Could not accept the client: "
                    << error.message() << '\n';
                exitCode = 1;
                return;
            }

            const std::shared_ptr<TransformReceiver> receiver =
                std::make_shared<TransformReceiver>(
                    std::move(connection), hub, testScene, cubeId);

            receiver->Start();
            AcceptNext(listener, hub, exitCode, testScene, cubeId);
        });
}



int main(int argc, char** argv)
{
    if (argc > 1)
    {
        const std::string_view text(argv[1]);
        std::uint16_t port = 0;

        const std::from_chars_result result =
            std::from_chars(text.data(), text.data() + text.size(), port);

        if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || port == 0)
        {
            std::cerr << "Enter a port between 1 and 65535.\n";
            return 1;
        }

        SetTransformCommand command{};
        command.objectId = 1;
        command.localTransform.position.x = 5.f;

        return SendTransform(port, command);
    }

    asio::io_context io;

    const asio::ip::tcp::endpoint address(
        asio::ip::address_v4::loopback(), 0);

    asio::ip::tcp::acceptor listener(io, address);

    // Flush the port number before accept() starts waiting for a client
    std::cout << "Listening on 127.0.0.1:"
        << listener.local_endpoint().port()
        << std::endl;

    int exitCode = 0;
    CollabHub hub;
   
    Scene testScene;
    const std::uint32_t cubeId = testScene.Add(GameObject{});

    AcceptNext(listener, hub, exitCode, testScene, cubeId);

    std::cout << "Waiting for clients..." << std::endl;
    io.run();
    return exitCode;
}
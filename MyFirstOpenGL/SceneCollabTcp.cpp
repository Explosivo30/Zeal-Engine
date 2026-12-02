#include <asio.hpp>
#include <iostream>
#include "CollabFrame.h"
#include <charconv>
#include <cstdint>
#include <string_view>
#include "CollabCommand.h"
#include <optional>
#include <utility>
#include <memory>

int SendTransform(std::uint16_t port, const SetTransformCommand& command)
{
    //Network operations 
    asio::io_context io;
    asio::ip::tcp::socket connection(io);

    //the IP and port.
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

    std::cout << "Message Sent" << frame;
    return 0;
}

class TransformReceiver : public std::enable_shared_from_this<TransformReceiver>
{
public:
    TransformReceiver(asio::ip::tcp::socket connection, int& exitCode)
        : connection(std::move(connection)),
        exitCode(exitCode),
        cubeId(testScene.Add(GameObject{}))
    {
    }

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

private:
    asio::ip::tcp::socket connection;
    int& exitCode;
    Scene testScene;
    const std::uint32_t cubeId;
    std::string buffer;

    void OnRead(const asio::error_code& error)
    {
        if (error == asio::error::eof && buffer.empty())
        {
            std::cout << "Client disconnected.\n";
            return;
        }

        if (error)
        {
            std::cerr << "Could not read the message: "
                << error.message() << '\n';
            exitCode = 1;
            return;
        }

        const std::optional<std::string> message = TryReadCollabFrame(buffer);
        if (!message)
        {
            exitCode = 1;
            return;
        }

        const std::optional<SetTransformCommand> command =
            TransformFromJson(*message);

        if (!command)
        {
            std::cerr << "Invalid transform message.\n";
            exitCode = 1;
            return;
        }

        if (!ApplySetTransform(testScene, *command))
        {
            std::cerr << "Object not found: " << command->objectId << '\n';
            exitCode = 1;
            return;
        }

        const GameObject* cube = testScene.Find(cubeId);
        std::cout << "Cube X after the command: "
            << cube->transform.position.x << std::endl;

        ReadNext();
    }
};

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
    listener.async_accept(
        [&exitCode](const asio::error_code& error,
            asio::ip::tcp::socket connection)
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
                    std::move(connection), exitCode);

            receiver->ReadNext();
        });

    std::cout << "Waiting for a client " << std::endl;
    io.run();
    return exitCode;
}
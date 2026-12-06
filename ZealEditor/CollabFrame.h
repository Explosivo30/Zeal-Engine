#pragma once
#include <optional>
#include <string>

inline std::string MakeCollabFrame(std::string json)
{
	json.push_back('\n');

	return json;
}

inline std::optional<std::string> TryReadCollabFrame(std::string& buffer)
{
	const std::string::size_type end = buffer.find('\n');

	if (end == std::string::npos)
	{
		return std::nullopt;
	}
	//Copies the message without the enter erases the message and stays on buffer
	std::string message = buffer.substr(0, end);
	buffer.erase(0, end + 1); 

	return message;
}

class CollabFrame
{
};


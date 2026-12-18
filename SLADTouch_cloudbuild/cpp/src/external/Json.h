#pragma once

#include <nlohmann/json.hpp>

// Game strings are not guaranteed to be valid UTF-8; never let dump() throw.
inline std::string Dump(const nlohmann::json& a_json)
{
	return a_json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

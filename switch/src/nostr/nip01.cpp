#include "nostr/nip01.hpp"

#include <json.hpp>

namespace moviearchive::nostr {
namespace {

using Json = nlohmann::json;

std::string stringAt(const Json& array, size_t index)
{
    if (index < array.size() && array[index].is_string())
        return array[index].get<std::string>();
    return {};
}

}  // namespace

std::string buildFilterJson(const Filter& filter)
{
    Json object = Json::object();
    if (!filter.kinds.empty())
        object["kinds"] = filter.kinds;
    if (!filter.authors.empty())
        object["authors"] = filter.authors;
    if (!filter.eventIds.empty())
        object["#e"] = filter.eventIds;
    if (filter.since.has_value())
        object["since"] = *filter.since;
    if (filter.until.has_value())
        object["until"] = *filter.until;
    if (filter.limit.has_value())
        object["limit"] = *filter.limit;
    return object.dump();
}

std::string buildReq(const std::string& subId, const Filter& filter)
{
    Json message = Json::array({"REQ", subId, Json::parse(buildFilterJson(filter))});
    return message.dump();
}

std::string buildReq(const std::string& subId, const std::vector<Filter>& filters)
{
    Json message = Json::array();
    message.push_back("REQ");
    message.push_back(subId);
    for (const auto& filter : filters)
        message.push_back(Json::parse(buildFilterJson(filter)));
    return message.dump();
}

std::string buildClose(const std::string& subId)
{
    return Json::array({"CLOSE", subId}).dump();
}

NostrEvent eventFromJson(const std::string& eventJson)
{
    NostrEvent event;
    try {
        const Json j = Json::parse(eventJson);
        if (!j.is_object())
            return event;

        if (j.contains("id") && j["id"].is_string())
            event.id = j["id"].get<std::string>();
        if (j.contains("pubkey") && j["pubkey"].is_string())
            event.pubkey = j["pubkey"].get<std::string>();
        if (j.contains("sig") && j["sig"].is_string())
            event.sig = j["sig"].get<std::string>();
        if (j.contains("content") && j["content"].is_string())
            event.content = j["content"].get<std::string>();
        if (j.contains("created_at") && j["created_at"].is_number())
            event.created_at = j["created_at"].get<int64_t>();
        if (j.contains("kind") && j["kind"].is_number())
            event.kind = j["kind"].get<int>();

        if (j.contains("tags") && j["tags"].is_array()) {
            for (const auto& tag : j["tags"]) {
                if (!tag.is_array())
                    continue;
                std::vector<std::string> values;
                for (const auto& value : tag) {
                    values.push_back(value.is_string() ? value.get<std::string>() : std::string());
                }
                event.tags.push_back(std::move(values));
            }
        }
    } catch (const std::exception&) {
        return NostrEvent{};
    }
    return event;
}

Frame parseFrame(const std::string& frame)
{
    Frame result;
    Json j;
    try {
        j = Json::parse(frame);
    } catch (const std::exception&) {
        return result;
    }
    if (!j.is_array() || j.empty())
        return result;

    const std::string type = stringAt(j, 0);
    if (type == "EVENT") {
        if (j.size() >= 3 && j[2].is_object()) {
            result.type = FrameType::Event;
            result.subId = stringAt(j, 1);
            result.event = eventFromJson(j[2].dump());
        }
    } else if (type == "EOSE") {
        result.type = FrameType::EndOfStoredEvents;
        result.subId = stringAt(j, 1);
    } else if (type == "NOTICE") {
        result.type = FrameType::Notice;
        result.message = stringAt(j, 1);
    } else if (type == "CLOSED") {
        result.type = FrameType::Closed;
        result.subId = stringAt(j, 1);
        result.message = stringAt(j, 2);
    } else if (type == "OK") {
        result.type = FrameType::Ok;
        result.subId = stringAt(j, 1);
        result.message = stringAt(j, 2);
    } else if (type == "AUTH") {
        result.type = FrameType::Auth;
        result.message = stringAt(j, 1);
    } else if (type == "COUNT") {
        result.type = FrameType::Count;
        result.subId = stringAt(j, 1);
    }
    return result;
}

}  // namespace moviearchive::nostr

#include "core/data/event.hpp"

#include <algorithm>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "core/data/database.hpp"
#include "core/externalapi/twitch.hpp"

namespace bot::data {
  std::string between(const std::string &s, const std::string &after,
                      const std::string &before = "") {
    size_t start = s.find(after);
    start = start == std::string::npos ? 0 : start + after.size();

    size_t end = before.empty() ? std::string::npos : s.find(before, start);
    if (end == std::string::npos) return s.substr(start);

    return s.substr(start, end - start);
  }

  Event::Event(const DatabaseRow &row) {
    this->id = std::stoi(row.at("id"));
    this->is_massping = std::stoi(row.at("is_massping"));
    this->message = row.at("message");
    this->room_name = row.at("room_name");
    this->room_alias_id = std::stoi(row.at("room_alias_id"));
  }

  std::string Event::create_event_message(const std::string &type,
                                          const std::string &name,
                                          const RSSItem &item) {
    std::string msg = this->message, t = item.title;

    std::stringstream ss;

    // Twitch Livestreams
    if (type.starts_with("twitch.") || type.starts_with("kick.")) {
      ss << "⚡";
      size_t new_value = msg.find("{new}");

      // strips the prefix only if the title actually has it
      auto strip_prefix = [&t](const std::string &prefix) {
        return t.starts_with(prefix) ? t.substr(prefix.size()) : t;
      };

      if (new_value != std::string::npos) {
        if (type == "twitch.title" || type == "kick.title") {
          msg.replace(new_value, 5, strip_prefix("title changed to: "));
        } else if (type == "twitch.game" || type == "kick.game") {
          if (t == "stopped playing a game") {
            msg.replace(new_value, 5, "*nothing*");
          } else {
            msg.replace(new_value, 5, strip_prefix("now playing: "));
          }
        }
      }
    }
    // 7TV & BetterTTV
    else if (type.starts_with("7tv.") || type.starts_with("bttv.")) {
      if (type.starts_with("7tv.")) {
        ss << "(7TV)";
      } else if (type.starts_with("bttv.")) {
        ss << "(BTTV)";
      }

      size_t new_value = msg.find("{new}");
      if (new_value != std::string::npos) {
        std::string s = t;

        if (t.starts_with("added a new emote: ") ||
            t.starts_with("removed emote")) {
          s = between(t, ": ", " (");
        } else if (t.starts_with("renamed emote: ")) {
          s = between(t, " to ");
        }

        msg.replace(new_value, 5, s);
      }

      size_t old_value = msg.find("{old}");
      if (old_value != std::string::npos) {
        if (t.contains(" (")) {
          msg.replace(old_value, 5, between(t, " (", ")"));
        } else if (t.contains(" to ")) {
          msg.replace(old_value, 5, between(t, ": ", " to "));
        }
      }
    }
    // Other cases
    else {
      if (type.starts_with("telegram.")) {
        ss << "⌲";
      } else if (type.starts_with("twitter.")) {
        ss << "𝕏";
      } else if (type.starts_with("github.")) {
        ss << "👨🏻‍💻";
      } else {
        ss << "🛜";
      }

      size_t msg_value = msg.find("{message}");
      if (msg_value != std::string::npos) msg.replace(msg_value, 9, item.title);
    }

    // setting a link
    size_t link_value = msg.find("{link}");
    if (link_value != std::string::npos && !item.link.empty()) {
      msg.replace(link_value, 6, item.link);
    }

    // setting an author
    size_t author_value = msg.find("{author}");
    if (author_value != std::string::npos && !item.author.empty()) {
      msg.replace(author_value, 8, item.author);
    }

    ss << " ";
    ss << msg;
    if (!this->subs.empty()) ss << " · ";

    return ss.str();
  }

  std::vector<Event> get_events(const std::string &type,
                                const std::string &name) {
    std::vector<Event> events;

    DatabaseConnection conn = create_connection();
    DatabaseRows rows = conn->exec(
        "SELECT e.id, e.message, e.is_massping, r.name AS room_name, "
        "r.alias_id AS room_alias_id FROM "
        "events e "
        "INNER JOIN rooms r ON r.id = e.room_id "
        "WHERE e.event_type = $1 AND e.name = $2 AND r.parted_at IS NULL",
        {type, name});

    for (const DatabaseRow &row : rows) {
      Event event(row);

      if (event.is_massping && event.room_alias_id > 0) {
        auto &api = externalapi::twitch::HelixClient::get_instance();
        auto chatters = api.get_chatters(event.room_alias_id);
        std::for_each(
            chatters.begin(), chatters.end(),
            [&event](const auto &x) { event.subs.push_back(x.login); });
      } else {
        DatabaseRows subs = conn->exec(
            "SELECT s.name FROM senders s "
            "INNER JOIN events e ON e.id = $1 "
            "INNER JOIN event_subscriptions es ON es.event_id = e.id "
            "WHERE s.id = es.sender_id",
            {std::to_string(event.id)});

        std::for_each(subs.begin(), subs.end(), [&event](const DatabaseRow &x) {
          event.subs.push_back(x.at("name"));
        });
      }

      events.push_back(event);
    }

    return events;
  }
}

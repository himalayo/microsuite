#include "client.hpp"

namespace commands {

namespace {

using Answer = hotel_api_Answer;

char* c_str(const std::string& s) { return const_cast<char*>(s.c_str()); }
std::string str(const char* s) { return s ? s : ""; }

// A request to a module: its call's tag, and what fills it.
template <typename Fill>
hotel_api_Request rooms(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = which;
    fill(r.module.rooms.call);
    return r;
}
template <typename Fill>
hotel_api_Request users(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_users_tag;
    r.module.users.which_call = which;
    fill(r.module.users.call);
    return r;
}
template <typename Fill>
hotel_api_Request inventory(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_inventory_tag;
    r.module.inventory.which_call = which;
    fill(r.module.inventory.call);
    return r;
}
template <typename Fill>
hotel_api_Request bots_request(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_bots_tag;
    r.module.bots.which_call = which;
    fill(r.module.bots.call);
    return r;
}
template <typename Fill>
hotel_api_Request pets(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_pets_tag;
    r.module.pets.which_call = which;
    fill(r.module.pets.call);
    return r;
}

template <typename Fill>
hotel_api_Request commands_request(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_commands_tag;
    r.module.commands.which_call = which;
    fill(r.module.commands.call);
    return r;
}

template <typename Fill>
hotel_api_Request wallet(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_wallet_tag;
    r.module.wallet.which_call = which;
    fill(r.module.wallet.call);
    return r;
}
template <typename Fill>
hotel_api_Request moderation(pb_size_t which, Fill fill) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_moderation_tag;
    r.module.moderation.which_call = which;
    fill(r.module.moderation.call);
    return r;
}

bool ok(const Answer& a, pb_size_t module) { return a.status == hotel_api_Status_OK && a.which_module == module; }

User user_of(const hotel_users_User& u) {
    return {u.id, str(u.username), u.rank, u.online, u.room_id, u.club, u.can_trade, u.ignore_bots, u.ignore_pets, u.chat_color,
            str(u.rank_name), str(u.look), str(u.gender), str(u.motto)};
}

Room room_of(const hotel_rooms_Room& r) {
    return {r.id, r.owner_id, r.group_id, r.user_count, r.roller_speed, r.loaded, r.move_diagonally, r.hide_wired, r.allow_bots_walk,
            str(r.name), r.users_max, r.door_x, r.door_y, r.muted};
}

Unit unit_of(const hotel_rooms_Unit& u) {
    return {u.room_id, u.unit_id, u.x, u.y, u.head_rotation, u.body_rotation, u.z, u.sit_height, u.sitting, u.riding,
            u.can_force_posture, u.user_id, u.effect, u.can_walk, u.fast_walk, u.teleport, u.invisible};
}

}  // namespace

// ---- what the hotel answers ----

void Client::user(int32_t id, Then<User> then) {
    api_.call(users(hotel_users_Request_get_user_tag,
                    [&](auto& c) {
                        c.get_user.which_by = hotel_users_GetUser_user_id_tag;
                        c.get_user.by.user_id = id;
                    }),
              [then](const Answer& a) {
                  if (!ok(a, hotel_api_Answer_users_tag) || a.module.users.which_result != hotel_users_Answer_user_tag) return then(std::nullopt);
                  then(user_of(a.module.users.result.user));
              });
}

void Client::user_named(std::string_view name, bool online, int32_t room_id, Then<User> then) {
    const std::string n(name);
    api_.call(users(hotel_users_Request_get_user_tag,
                    [&](auto& c) {
                        c.get_user.which_by = hotel_users_GetUser_username_tag;
                        c.get_user.by.username = c_str(n);
                        c.get_user.online = online;
                        c.get_user.room_id = room_id;
                    }),
              [then](const Answer& a) {
                  if (!ok(a, hotel_api_Answer_users_tag) || a.module.users.which_result != hotel_users_Answer_user_tag) return then(std::nullopt);
                  then(user_of(a.module.users.result.user));
              });
}

void Client::has_permission(int32_t user_id, std::string_view permission, std::function<void(bool)> then) {
    const std::string p(permission);
    api_.call(users(hotel_users_Request_has_permission_tag,
                    [&](auto& c) {
                        c.has_permission.user_id = user_id;
                        c.has_permission.permission = c_str(p);
                    }),
              [then](const Answer& a) {
                  then(ok(a, hotel_api_Answer_users_tag) && a.module.users.which_result == hotel_users_Answer_allowed_tag &&
                       a.module.users.result.allowed.allowed);
              });
}

void Client::room(int32_t id, Then<Room> then) {
    api_.call(rooms(hotel_rooms_Request_get_room_tag, [&](auto& c) { c.get_room.room_id = id; }), [then](const Answer& a) {
        if (!ok(a, hotel_api_Answer_rooms_tag) || a.module.rooms.which_result != hotel_rooms_Answer_room_tag) return then(std::nullopt);
        then(room_of(a.module.rooms.result.room));
    });
}

void Client::rights(int32_t room_id, int32_t user_id, Then<Rights> then) {
    api_.call(rooms(hotel_rooms_Request_get_rights_tag,
                    [&](auto& c) {
                        c.get_rights.room_id = room_id;
                        c.get_rights.user_id = user_id;
                    }),
              [then](const Answer& a) {
                  if (!ok(a, hotel_api_Answer_rooms_tag) || a.module.rooms.which_result != hotel_rooms_Answer_rights_tag) return then(std::nullopt);
                  const hotel_rooms_Rights& r = a.module.rooms.result.rights;
                  then(Rights{r.owner, r.rights, r.group_rights});
              });
}

void Client::unit(int32_t user_id, Then<Unit> then) {
    api_.call(rooms(hotel_rooms_Request_get_unit_tag, [&](auto& c) { c.get_unit.user_id = user_id; }), [then](const Answer& a) {
        if (!ok(a, hotel_api_Answer_rooms_tag) || a.module.rooms.which_result != hotel_rooms_Answer_unit_tag) return then(std::nullopt);
        then(unit_of(a.module.rooms.result.unit));
    });
}

void Client::tile(int32_t room_id, int32_t x, int32_t y, Then<Tile> then) {
    api_.call(rooms(hotel_rooms_Request_get_tile_tag,
                    [&](auto& c) {
                        c.get_tile.room_id = room_id;
                        c.get_tile.x = x;
                        c.get_tile.y = y;
                    }),
              [then](const Answer& a) {
                  if (!ok(a, hotel_api_Answer_rooms_tag) || a.module.rooms.which_result != hotel_rooms_Answer_tile_tag) return then(std::nullopt);
                  const hotel_rooms_Tile& t = a.module.rooms.result.tile;
                  then(Tile{t.exists, TileState(t.state), t.height, t.relative_height, t.stack_height});
              });
}

void Client::items(int32_t room_id, std::function<void(const std::vector<Item>&)> then) {
    api_.call(rooms(hotel_rooms_Request_get_items_tag, [&](auto& c) { c.get_items.room_id = room_id; }), [then](const Answer& a) {
        std::vector<Item> items;
        if (ok(a, hotel_api_Answer_rooms_tag) && a.module.rooms.which_result == hotel_rooms_Answer_items_tag) {
            const hotel_rooms_Items& list = a.module.rooms.result.items;
            for (pb_size_t i = 0; i < list.items_count; i++)
                items.push_back({list.items[i].id, list.items[i].owner_id, str(list.items[i].interaction), list.items[i].wall});
        }
        then(items);
    });
}

void Client::bots(int32_t room_id, std::function<void(const std::vector<Bot>&)> then) {
    api_.call(bots_request(hotel_bots_Request_get_room_bots_tag, [&](auto& c) { c.get_room_bots.room_id = room_id; }),
              [then](const Answer& a) {
                  std::vector<Bot> bots;
                  if (ok(a, hotel_api_Answer_bots_tag) && a.module.bots.which_result == hotel_bots_Answer_bots_tag) {
                      const hotel_bots_Bots& list = a.module.bots.result.bots;
                      for (pb_size_t i = 0; i < list.bots_count; i++) bots.push_back({list.bots[i].id, str(list.bots[i].name)});
                  }
                  then(bots);
              });
}

void Client::count_online(std::function<void(int32_t)> then) {
    api_.call(users(hotel_users_Request_count_online_tag, [](auto&) {}), [then](const Answer& a) {
        then(ok(a, hotel_api_Answer_users_tag) && a.module.users.which_result == hotel_users_Answer_count_tag ? a.module.users.result.count.count : 0);
    });
}

void Client::count_rooms(std::function<void(int32_t)> then) {
    api_.call(rooms(hotel_rooms_Request_count_active_tag, [](auto&) {}), [then](const Answer& a) {
        then(ok(a, hotel_api_Answer_rooms_tag) && a.module.rooms.which_result == hotel_rooms_Answer_count_tag ? a.module.rooms.result.count.count : 0);
    });
}

namespace {

void read_values(hotel::api::Local& api, bool texts, std::vector<std::string> keys, std::function<void(const Values&)> then) {
    std::vector<char*> pointers;
    for (const std::string& k : keys) pointers.push_back(c_str(k));
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_settings_tag;
    hotel_settings_Request& s = r.module.settings;
    if (texts) {
        s.which_call = hotel_settings_Request_get_texts_tag;
        s.call.get_texts = {.keys_count = pb_size_t(pointers.size()), .keys = pointers.data()};
    } else {
        s.which_call = hotel_settings_Request_get_settings_tag;
        s.call.get_settings = {.keys_count = pb_size_t(pointers.size()), .keys = pointers.data()};
    }
    api.call(r, [then](const Answer& a) {
        std::vector<std::pair<std::string, std::string>> values;
        if (ok(a, hotel_api_Answer_settings_tag) && a.module.settings.which_result == hotel_settings_Answer_values_tag) {
            const hotel_settings_Values& v = a.module.settings.result.values;
            for (pb_size_t i = 0; i < v.values_count; i++) values.emplace_back(str(v.values[i].key), str(v.values[i].value));
        }
        then(Values{std::move(values)});
    });
}

}  // namespace

void Client::texts(std::vector<std::string> keys, std::function<void(const Values&)> then) { read_values(api_, true, std::move(keys), std::move(then)); }

void Client::settings(std::vector<std::string> keys, std::function<void(const Values&)> then) {
    read_values(api_, false, std::move(keys), std::move(then));
}

// ---- what the hotel does ----

void Client::available(int32_t user_id, std::function<void(const std::vector<Listed>&)> then) {
    api_.call(commands_request(hotel_commands_Request_available_tag, [&](auto& c) { c.available.user_id = user_id; }),
              [then](const Answer& a) {
                  std::vector<Listed> listed;
                  if (ok(a, hotel_api_Answer_commands_tag) && a.module.commands.which_result == hotel_commands_Answer_commands_tag) {
                      const hotel_commands_Commands& l = a.module.commands.result.commands;
                      for (pb_size_t i = 0; i < l.commands_count; i++) {
                          Listed c{str(l.commands[i].permission), {}};
                          for (pb_size_t k = 0; k < l.commands[i].keys_count; k++) c.keys.push_back(str(l.commands[i].keys[k]));
                          listed.push_back(std::move(c));
                      }
                  }
                  then(listed);
              });
}

void Client::register_command(std::span<const std::string_view> keys, std::string_view permission, std::string_view default_ranks,
                              std::function<void(bool)> done) {
    std::vector<std::string> k(keys.begin(), keys.end());
    std::vector<char*> ptrs;
    for (std::string& s : k) ptrs.push_back(s.data());
    const std::string p(permission), r(default_ranks);
    api_.call(commands_request(hotel_commands_Request_register_command_tag,
                               [&](auto& c) {
                                   c.register_command = {.keys_count = pb_size_t(ptrs.size()), .keys = ptrs.data(), .permission = c_str(p),
                                                         .default_ranks = c_str(r)};
                               }),
              [done](const Answer& a) {
                  if (done) done(a.status == hotel_api_Status_OK);
              });
}

void Client::outcome(uint32_t line_id, Outcome outcome, std::string_view reply) {
    const std::string t(reply);
    api_.call(commands_request(hotel_commands_Request_outcome_tag, [&](auto& c) {
        c.outcome = {.line_id = line_id,
                     .kind = outcome == Outcome::Taken ? hotel_commands_Outcome_Kind_TAKEN
                             : outcome == Outcome::Said ? hotel_commands_Outcome_Kind_SAID
                                                        : hotel_commands_Outcome_Kind_REPLY,
                     .reply = c_str(t)};
    }));
}

void Client::whisper(int32_t user_id, std::string_view text, std::optional<int32_t> bubble) {
    const std::string t(text);
    api_.call(rooms(hotel_rooms_Request_whisper_tag, [&](auto& c) {
        c.whisper = {.user_id = user_id, .text = c_str(t), .has_bubble = bubble.has_value(), .bubble = bubble.value_or(0)};
    }));
}

void Client::alert(int32_t user_id, std::string_view text) {
    const std::string t(text);
    api_.call(users(hotel_users_Request_alert_tag, [&](auto& c) { c.alert = {.user_id = user_id, .text = c_str(t)}; }));
}

void Client::show_messages(int32_t user_id, const std::vector<std::string>& messages) {
    std::vector<char*> pointers;
    for (const std::string& m : messages) pointers.push_back(c_str(m));
    api_.call(users(hotel_users_Request_show_messages_tag, [&](auto& c) {
        c.show_messages = {.user_id = user_id, .messages_count = pb_size_t(pointers.size()), .messages = pointers.data()};
    }));
}

void Client::send_perks(int32_t user_id) {
    api_.call(users(hotel_users_Request_send_perks_tag, [&](auto& c) { c.send_perks.user_id = user_id; }));
}

void Client::typing(int32_t user_id, bool typing) {
    api_.call(rooms(hotel_rooms_Request_typing_tag, [&](auto& c) { c.typing = {.user_id = user_id, .typing = typing}; }));
}

void Client::refresh_status(int32_t user_id) {
    api_.call(rooms(hotel_rooms_Request_refresh_status_tag, [&](auto& c) { c.refresh_status.user_id = user_id; }));
}

void Client::sit(int32_t user_id) { api_.call(rooms(hotel_rooms_Request_sit_tag, [&](auto& c) { c.sit.user_id = user_id; })); }
void Client::stand(int32_t user_id) { api_.call(rooms(hotel_rooms_Request_stand_tag, [&](auto& c) { c.stand.user_id = user_id; })); }
void Client::lie(int32_t user_id) { api_.call(rooms(hotel_rooms_Request_lie_tag, [&](auto& c) { c.lie.user_id = user_id; })); }

void Client::set_body_rotation(int32_t user_id, int32_t rotation) {
    api_.call(rooms(hotel_rooms_Request_set_body_rotation_tag,
                    [&](auto& c) { c.set_body_rotation = {.user_id = user_id, .rotation = rotation}; }));
}

void Client::give_effect(int32_t user_id, int32_t effect, std::optional<int64_t> seconds) {
    api_.call(rooms(hotel_rooms_Request_give_effect_tag, [&](auto& c) {
        c.give_effect = {.user_id = user_id, .effect = effect, .has_seconds = seconds.has_value(), .seconds = seconds.value_or(0)};
    }));
}

void Client::give_hand_item(int32_t user_id, int32_t item) {
    api_.call(rooms(hotel_rooms_Request_give_hand_item_tag, [&](auto& c) { c.give_hand_item = {.user_id = user_id, .item = item}; }));
}

void Client::pick_up(int32_t room_id, int32_t item_id) {
    api_.call(rooms(hotel_rooms_Request_pick_up_tag, [&](auto& c) { c.pick_up = {.room_id = room_id, .item_id = item_id}; }));
}

void Client::reload(int32_t room_id) { api_.call(rooms(hotel_rooms_Request_reload_tag, [&](auto& c) { c.reload.room_id = room_id; })); }

void Client::set_room(int32_t room_id, const RoomChange& change) {
    api_.call(rooms(hotel_rooms_Request_set_room_tag, [&](auto& c) {
        c.set_room = {.room_id = room_id,
                      .has_move_diagonally = change.move_diagonally.has_value(),
                      .move_diagonally = change.move_diagonally.value_or(false),
                      .has_hide_wired = change.hide_wired.has_value(),
                      .hide_wired = change.hide_wired.value_or(false),
                      .has_roller_speed = change.roller_speed.has_value(),
                      .roller_speed = change.roller_speed.value_or(0),
                      .has_allow_bots_walk = change.allow_bots_walk.has_value(),
                      .allow_bots_walk = change.allow_bots_walk.value_or(false),
                      .has_users_max = change.users_max.has_value(),
                      .users_max = change.users_max.value_or(0),
                      .has_muted = change.muted.has_value(),
                      .muted = change.muted.value_or(false)};
    }));
}

void Client::set_user(int32_t user_id, const UserChange& change) {
    api_.call(users(hotel_users_Request_set_user_tag, [&](auto& c) {
        c.set_user = {.user_id = user_id,
                      .has_ignore_bots = change.ignore_bots.has_value(),
                      .ignore_bots = change.ignore_bots.value_or(false),
                      .has_ignore_pets = change.ignore_pets.has_value(),
                      .ignore_pets = change.ignore_pets.value_or(false),
                      .has_can_trade = change.can_trade.has_value(),
                      .can_trade = change.can_trade.value_or(false)};
    }));
}

void Client::empty_items(int32_t user_id) {
    api_.call(inventory(hotel_inventory_Request_empty_items_tag, [&](auto& c) { c.empty_items.user_id = user_id; }));
}

void Client::show_items(int32_t to_user, int32_t of_user) {
    api_.call(inventory(hotel_inventory_Request_show_items_tag, [&](auto& c) { c.show_items = {.to_user = to_user, .of_user = of_user}; }));
}

void Client::refresh_inventory(int32_t user_id) {
    api_.call(inventory(hotel_inventory_Request_refresh_tag, [&](auto& c) { c.refresh.user_id = user_id; }));
}

void Client::notify_new_items(int32_t user_id, const std::vector<int32_t>& item_ids) {
    std::vector<int32_t> ids = item_ids;
    api_.call(inventory(hotel_inventory_Request_notify_new_tag, [&](auto& c) {
        c.notify_new = {.user_id = user_id, .item_ids_count = pb_size_t(ids.size()), .item_ids = ids.data()};
    }));
}

void Client::empty_bots(int32_t user_id) {
    api_.call(bots_request(hotel_bots_Request_empty_inventory_tag, [&](auto& c) { c.empty_inventory.user_id = user_id; }));
}

void Client::show_bots(int32_t user_id) {
    api_.call(bots_request(hotel_bots_Request_show_inventory_tag, [&](auto& c) { c.show_inventory.user_id = user_id; }));
}

void Client::empty_pets(int32_t user_id) {
    api_.call(pets(hotel_pets_Request_empty_inventory_tag, [&](auto& c) { c.empty_inventory.user_id = user_id; }));
}

void Client::show_pets(int32_t user_id) {
    api_.call(pets(hotel_pets_Request_show_inventory_tag, [&](auto& c) { c.show_inventory.user_id = user_id; }));
}

// ---- for the staff ----

void Client::online_users(int32_t min_rank, std::function<void(const std::vector<User>&)> then) {
    api_.call(users(hotel_users_Request_list_online_tag, [&](auto& c) { c.list_online.min_rank = min_rank; }), [then](const Answer& a) {
        std::vector<User> found;
        if (ok(a, hotel_api_Answer_users_tag) && a.module.users.which_result == hotel_users_Answer_users_tag) {
            const hotel_users_Users& u = a.module.users.result.users;
            for (pb_size_t i = 0; i < u.users_count; i++) found.push_back(user_of(u.users[i]));
        }
        then(found);
    });
}

void Client::describe(std::string_view name, Then<Details> then) {
    const std::string n(name);
    api_.call(users(hotel_users_Request_describe_tag,
                    [&](auto& c) {
                        c.describe.which_by = hotel_users_Describe_username_tag;
                        c.describe.by.username = c_str(n);
                    }),
              [then](const Answer& a) {
                  if (!ok(a, hotel_api_Answer_users_tag) || a.module.users.which_result != hotel_users_Answer_details_tag) return then(std::nullopt);
                  const hotel_users_Details& d = a.module.users.result.details;
                  Details out{.user = user_of(d.user), .achievement_score = d.achievement_score, .total_bans = d.total_bans,
                              .credits = d.credits, .respect_left = d.respect_left, .pet_respect_left = d.pet_respect_left,
                              .banned = d.banned, .ban_reason = str(d.ban_reason), .room_name = str(d.room_name),
                              .banned_until_s = d.banned_until_s, .created_s = d.created_s, .last_online_s = d.last_online_s,
                              .currencies = {}};
                  for (pb_size_t i = 0; i < d.currencies_count; i++) out.currencies.emplace_back(d.currencies[i].type, d.currencies[i].amount);
                  then(out);
              });
}

void Client::units(int32_t room_id, std::function<void(const std::vector<Unit>&)> then) {
    api_.call(rooms(hotel_rooms_Request_get_units_tag, [&](auto& c) { c.get_units.room_id = room_id; }), [then](const Answer& a) {
        std::vector<Unit> found;
        if (ok(a, hotel_api_Answer_rooms_tag) && a.module.rooms.which_result == hotel_rooms_Answer_units_tag) {
            const hotel_rooms_Units& u = a.module.rooms.result.units;
            for (pb_size_t i = 0; i < u.units_count; i++) found.push_back(unit_of(u.units[i]));
        }
        then(found);
    });
}

void Client::credit(int32_t user_id, std::string_view currency, int32_t amount, Then<int32_t> then) {
    const std::string cur(currency);
    api_.call(wallet(hotel_wallet_Request_credit_tag, [&](auto& c) { c.credit = {.user_id = user_id, .currency = c_str(cur), .amount = amount}; }),
              [then](const Answer& a) {
                  if (!ok(a, hotel_api_Answer_wallet_tag) || a.module.wallet.which_result != hotel_wallet_Answer_amount_tag) return then(std::nullopt);
                  then(a.module.wallet.result.amount.amount);
              });
}

void Client::give_badge(int32_t user_id, std::string_view code, Then<bool> then) {
    const std::string b(code);
    api_.call(inventory(hotel_inventory_Request_give_badge_tag, [&](auto& c) { c.give_badge = {.user_id = user_id, .code = c_str(b)}; }),
              [then](const Answer& a) {
                  if (!ok(a, hotel_api_Answer_inventory_tag) || a.module.inventory.which_result != hotel_inventory_Answer_given_tag)
                      return then(std::nullopt);
                  then(a.module.inventory.result.given.given);
              });
}

void Client::mute(int32_t user_id, int32_t seconds, std::function<void(bool)> then) {
    api_.call(moderation(hotel_moderation_Request_mute_tag, [&](auto& c) { c.mute = {.user_id = user_id, .seconds = seconds}; }),
              [then](const Answer& a) { then(a.status == hotel_api_Status_OK); });
}

void Client::unmute(int32_t user_id, Then<bool> then) {
    api_.call(moderation(hotel_moderation_Request_unmute_tag, [&](auto& c) { c.unmute.user_id = user_id; }), [then](const Answer& a) {
        if (!ok(a, hotel_api_Answer_moderation_tag) || a.module.moderation.which_result != hotel_moderation_Answer_unmuted_tag)
            return then(std::nullopt);
        then(a.module.moderation.result.unmuted.was_muted);
    });
}

void Client::alert_all(std::string_view text, std::string_view link) {
    const std::string t(text), l(link);
    api_.call(users(hotel_users_Request_alert_all_tag, [&](auto& c) { c.alert_all = {.text = c_str(t), .link = c_str(l), .plain = false}; }));
}

void Client::disconnect(int32_t user_id) {
    api_.call(users(hotel_users_Request_disconnect_tag, [&](auto& c) { c.disconnect.user_id = user_id; }));
}

void Client::set_look(int32_t user_id, std::string_view look, std::string_view gender, bool user_data) {
    const std::string l(look), g(gender);
    api_.call(users(hotel_users_Request_set_look_tag, [&](auto& c) {
        c.set_look = {.user_id = user_id, .look = c_str(l), .gender = c_str(g),
                      .told = user_data ? hotel_users_SetLook_Told_USER_DATA : hotel_users_SetLook_Told_FIGURE};
    }));
}

void Client::kick(int32_t user_id, bool told) {
    api_.call(rooms(hotel_rooms_Request_kick_tag, [&](auto& c) { c.kick = {.user_id = user_id, .not_told = !told}; }));
}

void Client::forward(int32_t user_id, int32_t room_id) {
    api_.call(rooms(hotel_rooms_Request_forward_tag, [&](auto& c) { c.forward = {.user_id = user_id, .room_id = room_id}; }));
}

void Client::room_alert(int32_t room_id, std::string_view text, bool plain) {
    const std::string t(text);
    api_.call(rooms(hotel_rooms_Request_room_alert_tag, [&](auto& c) {
        c.room_alert = {.room_id = room_id, .text = c_str(t),
                        .style = plain ? hotel_rooms_RoomAlert_Style_PLAIN : hotel_rooms_RoomAlert_Style_MODERATOR};
    }));
}

void Client::dance(int32_t user_id, int32_t dance) {
    api_.call(rooms(hotel_rooms_Request_dance_tag, [&](auto& c) { c.dance = {.user_id = user_id, .dance = dance}; }));
}

void Client::set_unit(int32_t user_id, const UnitChange& change) {
    api_.call(rooms(hotel_rooms_Request_set_unit_tag, [&](auto& c) {
        c.set_unit = {.user_id = user_id,
                      .has_can_walk = change.can_walk.has_value(), .can_walk = change.can_walk.value_or(true),
                      .has_fast_walk = change.fast_walk.has_value(), .fast_walk = change.fast_walk.value_or(false),
                      .has_teleport = change.teleport.has_value(), .teleport = change.teleport.value_or(false),
                      .has_invisible = change.invisible.has_value(), .invisible = change.invisible.value_or(false)};
    }));
}

void Client::say(int32_t user_id, std::string_view text, int32_t bubble, bool shout) {
    const std::string t(text);
    api_.call(rooms(hotel_rooms_Request_say_tag, [&](auto& c) { c.say = {.user_id = user_id, .text = c_str(t), .bubble = bubble, .shout = shout}; }));
}

void Client::walk_to(int32_t user_id, int32_t x, int32_t y) {
    api_.call(rooms(hotel_rooms_Request_walk_to_tag, [&](auto& c) { c.walk_to = {.user_id = user_id, .x = x, .y = y}; }));
}

}  // namespace commands

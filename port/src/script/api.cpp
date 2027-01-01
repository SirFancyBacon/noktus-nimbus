#include "lua.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <vector>

#include "script/api.hpp"
#include "script/attach.hpp"
#include "script/host.hpp"

namespace dc::script {

std::span<const Call> Calls() {
    static const std::vector<Call> calls = [] {
        std::vector<Call> all(RuntimeCalls().begin(), RuntimeCalls().end());
        all.insert(all.end(), GameCalls().begin(), GameCalls().end());
        all.insert(all.end(), StateCalls().begin(), StateCalls().end());
        return all;
    }();
    return calls;
}

int Fail(lua_State *thread, std::string_view message, const char *code) {
    lua_pushnil(thread);
    lua_pushlstring(thread, message.data(), message.size());
    lua_pushstring(thread, code);
    return 3;
}

bool DumpCalls(const std::filesystem::path &file) {
    nlohmann::json calls = nlohmann::json::array();
    for (const Call &call : Calls()) {
        calls.push_back({
            {"name",       std::string(call.domain) + "." + std::string(call.name)                              },
            {"summary",    call.summary                                                                         },
            {"takes",      call.takes                                                                           },
            {"returns",    call.returns                                                                         },
            {"phase",      call.phase == Phase::Any ? "any" : call.phase == Phase::Play ? "play"
                                                     : call.phase == Phase::Save   ? "save"
                                                                                   : "free"},
            {"permission", call.permission == Permission::Read ? "game.read" : "game.write"                     },
            {"since",      call.since                                                                           },
        });
    }
    nlohmann::json events = nlohmann::json::array();
    for (const EventInfo &event : Events()) {
        events.push_back({
            {"name",    event.name   },
            {"alias",   event.alias  },
            {"summary", event.summary},
            {"payload", event.payload},
            {"since",   event.since  },
        });
    }
    nlohmann::json handlers = nlohmann::json::array();
    for (const AttachHandler &handler : AttachHandlers()) {
        handlers.push_back({
            {"of",        OfWord(handler.of)                                    },
            {"name",      handler.name                                          },
            {"event",     Events()[static_cast<std::size_t>(handler.event)].name},
            {"routed_by", handler.routed_by                                     },
            {"also_by",   handler.also_by                                       },
            {"since",     handler.since                                         },
        });
    }
    nlohmann::json decisions = nlohmann::json::array();
    for (const AttachDecision &decision : AttachDecisions()) {
        decisions.push_back({
            {"of",        OfWord(decision.of)},
            {"name",      decision.name      },
            {"hook",      decision.hook      },
            {"routed_by", decision.routed_by },
            {"also_by",   decision.also_by   },
            {"since",     decision.since     },
        });
    }
    const nlohmann::json dump = {
        {"schema_version", 1           },
        {"kind",           "script_api"},
        {"calls",          calls       },
        {"events",         events      },
        {"handlers",       handlers    },
        {"decisions",      decisions   },
    };
    std::ofstream out(file, std::ios::binary);
    out << dump.dump(2) << '\n';
    return static_cast<bool>(out);
}

} // namespace dc::script

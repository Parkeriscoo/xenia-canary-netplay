/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_JSON_SOCIAL_OBJECT_JSON_H_
#define XENIA_KERNEL_JSON_SOCIAL_OBJECT_JSON_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace xe {
namespace kernel {

// Game invites and parties served by the web services /social endpoints.

enum class SocialInviteKind { Game, Party };

struct SocialInvite {
  std::string id;
  SocialInviteKind kind = SocialInviteKind::Game;
  uint64_t from_xuid = 0;
  std::string from_gamertag;
  uint32_t title_id = 0;
  uint64_t session_id = 0;
  std::string party_id;
  std::string message;
  uint32_t age_seconds = 0;
};

struct SocialPartyMember {
  uint64_t xuid = 0;
  std::string gamertag;
  uint32_t title_id = 0;
  uint64_t session_id = 0;
  bool is_leader = false;
};

struct SocialParty {
  std::string party_id;
  uint64_t leader_xuid = 0;
  std::vector<SocialPartyMember> members;

  bool operator==(const SocialParty& other) const {
    if (party_id != other.party_id || leader_xuid != other.leader_xuid ||
        members.size() != other.members.size()) {
      return false;
    }
    for (size_t i = 0; i < members.size(); i++) {
      if (members[i].xuid != other.members[i].xuid) {
        return false;
      }
    }
    return true;
  }
};

struct SocialPollResult {
  std::vector<SocialInvite> invites;
  std::optional<SocialParty> party;
};

}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_JSON_SOCIAL_OBJECT_JSON_H_

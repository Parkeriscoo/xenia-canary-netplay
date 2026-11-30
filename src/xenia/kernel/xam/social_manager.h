/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_XAM_SOCIAL_MANAGER_H_
#define XENIA_KERNEL_XAM_SOCIAL_MANAGER_H_

#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "xenia/kernel/json/social_object_json.h"

namespace xe {
namespace kernel {
namespace xam {

class UserProfile;

// Xbox Live style game invites and parties, backed by the web services
// /social endpoints. Only user index 0 is registered with the backend, so this
// tracks a single local user.
class SocialManager {
 public:
  static SocialManager& Get();

  // Called from user periodic maintenance. Fetches pending invites (and shows
  // them) and refreshes party state.
  void Poll(UserProfile* profile);

  // Send a game invite for our current session to the given online XUIDs.
  // Returns a user facing error string on failure.
  std::optional<std::string> SendGameInvites(UserProfile* profile,
                                             const std::vector<uint64_t>& to,
                                             const std::string& message = {});

  // Invite every other party member to our current session.
  std::optional<std::string> SendGameInvitesToParty(UserProfile* profile);

  // Accept a game invite: the title gets XN_LIVE_INVITE_ACCEPTED and then
  // queries XInviteGetAcceptedInfo.
  void AcceptGameInvite(UserProfile* profile, const SocialInvite& invite);

  bool InviteToParty(UserProfile* profile, const std::vector<uint64_t>& to);
  bool CreateParty(UserProfile* profile);
  bool JoinParty(UserProfile* profile, const std::string& party_id);
  bool LeaveParty(UserProfile* profile);
  bool KickFromParty(UserProfile* profile, uint64_t target_xuid);

  std::optional<SocialParty> GetParty() const;
  bool IsInParty() const { return GetParty().has_value(); }

  // Session id other players should join when invited by this profile, or 0.
  static uint64_t GetInvitableSessionId(UserProfile* profile);

 private:
  SocialManager() = default;

  void SetParty(std::optional<SocialParty> party);
  void ShowInvite(UserProfile* profile, const SocialInvite& invite);

  mutable std::mutex mutex_;
  std::optional<SocialParty> party_;
  std::set<std::string> seen_invites_;
  bool server_supported_ = true;
  bool warned_unsupported_ = false;
};

}  // namespace xam
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_XAM_SOCIAL_MANAGER_H_

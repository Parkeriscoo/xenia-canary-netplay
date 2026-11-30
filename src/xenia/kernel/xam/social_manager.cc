/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/social_manager.h"

#include "xenia/base/logging.h"
#include "xenia/emulator.h"
#include "xenia/kernel/XLiveAPI.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/xam/ui/social_ui.h"
#include "xenia/kernel/xam/user_profile.h"
#include "xenia/kernel/xnet.h"
#include "xenia/ui/imgui_host_notification.h"
#include "xenia/ui/window.h"
#include "xenia/ui/windowed_app_context.h"

namespace xe {
namespace kernel {
namespace xam {

namespace {

void Notify(const std::string& title, const std::string& description) {
  Emulator* emulator = kernel_state()->emulator();
  if (!emulator || !emulator->display_window()) {
    return;
  }

  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();

  emulator->display_window()->app_context().CallInUIThread(
      [imgui_drawer, title, description]() {
        new xe::ui::HostNotificationWindow(imgui_drawer, title, description,
                                           0);
      });
}

uint32_t GetUserIndex(UserProfile* profile) {
  return kernel_state()->xam_state()->GetUserIndexAssignedToProfileFromXUID(
      profile->xuid());
}

}  // namespace

SocialManager& SocialManager::Get() {
  static SocialManager instance;
  return instance;
}

uint64_t SocialManager::GetInvitableSessionId(UserProfile* profile) {
  if (!profile) {
    return 0;
  }

  // Prefer the session we host with invites enabled.
  if (const auto session = profile->FindValidInviteSession()) {
    return session.value()->GetSessionID();
  }

  // Otherwise any Xbox Live session we're a member of.
  for (const auto& session : profile->GetOwnedSessions()) {
    if (session->IsCreated() && session->IsXboxLiveSession() &&
        session->GetSessionID()) {
      return session->GetSessionID();
    }
  }

  return 0;
}

std::optional<SocialParty> SocialManager::GetParty() const {
  std::lock_guard lock(mutex_);
  return party_;
}

void SocialManager::SetParty(std::optional<SocialParty> party) {
  bool changed = false;

  {
    std::lock_guard lock(mutex_);
    changed = party_ != party;
    party_ = std::move(party);
  }

  if (changed) {
    kernel_state()->BroadcastNotification(kXNotificationPartyMembersChanged,
                                          0);
  }
}

void SocialManager::Poll(UserProfile* profile) {
  if (!profile || !profile->IsLiveEnabled()) {
    return;
  }

  const auto api = kernel_state()->GetXboxLiveAPI();

  if (!api->IsConnectedToServer()) {
    return;
  }

  const auto result = api->SocialPoll(profile->GetOnlineXUID());

  if (!result) {
    if (!warned_unsupported_) {
      warned_unsupported_ = true;
      XELOGW(
          "SocialManager: server doesn't support /social (invites/party). "
          "Use the updated Xenia Web Services.");
    }
    return;
  }

  warned_unsupported_ = false;

  SetParty(result->party);

  for (const auto& invite : result->invites) {
    {
      std::lock_guard lock(mutex_);
      if (!seen_invites_.insert(invite.id).second) {
        continue;
      }
    }

    XELOGI("SocialManager: {} invite from {} ({:016X})",
           invite.kind == SocialInviteKind::Party ? "Party" : "Game",
           invite.from_gamertag, invite.from_xuid);

    ShowInvite(profile, invite);
  }
}

void SocialManager::ShowInvite(UserProfile* profile,
                               const SocialInvite& invite) {
  ui::AddPendingInvite(invite);

  Emulator* emulator = kernel_state()->emulator();
  if (!emulator || !emulator->display_window()) {
    return;
  }

  xe::ui::ImGuiDrawer* imgui_drawer = emulator->imgui_drawer();

  emulator->display_window()->app_context().CallInUIThread(
      [imgui_drawer, profile, invite]() {
        new ui::InviteReceivedDialog(imgui_drawer, profile, invite);
      });
}

std::optional<std::string> SocialManager::SendGameInvites(
    UserProfile* profile, const std::vector<uint64_t>& to,
    const std::string& message) {
  if (!profile || !profile->IsLiveEnabled()) {
    return "You must be signed in to Xbox Live.";
  }

  if (to.empty()) {
    return "No players selected.";
  }

  const uint64_t session_id = GetInvitableSessionId(profile);

  if (!session_id) {
    return "You're not in a joinable online session.";
  }

  const bool sent = kernel_state()->GetXboxLiveAPI()->SocialInviteSend(
      profile->GetOnlineXUID(), to, kernel_state()->title_id(), session_id,
      message);

  if (!sent) {
    return "Server rejected the invite (does it support invites?).";
  }

  Notify("Game Invite Sent",
         to.size() == 1 ? std::string("Invite sent")
                        : fmt::format("Sent {} invites", to.size()));

  return std::nullopt;
}

std::optional<std::string> SocialManager::SendGameInvitesToParty(
    UserProfile* profile) {
  const auto party = GetParty();

  if (!party) {
    return "You're not in a party.";
  }

  std::vector<uint64_t> to;

  for (const auto& member : party->members) {
    if (member.xuid != profile->GetOnlineXUID()) {
      to.push_back(member.xuid);
    }
  }

  if (to.empty()) {
    return "No one else is in your party.";
  }

  return SendGameInvites(profile, to);
}

void SocialManager::AcceptGameInvite(UserProfile* profile,
                                     const SocialInvite& invite) {
  if (!profile) {
    return;
  }

  X_INVITE_INFO invite_info = {};

  invite_info.xuid_invitee = profile->GetOnlineXUID();
  invite_info.xuid_inviter = invite.from_xuid;
  invite_info.title_id = invite.title_id ? invite.title_id
                                         : kernel_state()->title_id();
  invite_info.from_game_invite = true;

  // XInviteGetAcceptedInfo prefers this over the inviter's presence.
  if (invite.session_id) {
    Uint64toXNKID(invite.session_id, &invite_info.host_info.sessionID);
  }

  profile->SetSelfInvite(invite_info);

  XELOGI("SocialManager: accepting game invite from {} session {:016X}",
         invite.from_gamertag, invite.session_id);

  kernel_state()->BroadcastNotification(kXNotificationLiveInviteAccepted,
                                        GetUserIndex(profile));
}

bool SocialManager::InviteToParty(UserProfile* profile,
                                  const std::vector<uint64_t>& to) {
  if (!profile || to.empty()) {
    return false;
  }

  const auto party =
      kernel_state()->GetXboxLiveAPI()->PartyInvite(profile->GetOnlineXUID(),
                                                    to);

  if (!party) {
    Notify("Party", "Failed to send party invite");
    return false;
  }

  SetParty(party);

  Notify("Party Invite Sent", to.size() == 1
                                  ? std::string("Invite sent")
                                  : fmt::format("Sent {} invites", to.size()));
  return true;
}

bool SocialManager::CreateParty(UserProfile* profile) {
  if (!profile) {
    return false;
  }

  const auto party =
      kernel_state()->GetXboxLiveAPI()->PartyCreate(profile->GetOnlineXUID());

  if (!party) {
    Notify("Party", "Failed to create party");
    return false;
  }

  SetParty(party);
  return true;
}

bool SocialManager::JoinParty(UserProfile* profile,
                              const std::string& party_id) {
  if (!profile) {
    return false;
  }

  const auto party = kernel_state()->GetXboxLiveAPI()->PartyJoin(
      profile->GetOnlineXUID(), party_id);

  if (!party) {
    Notify("Party", "That party no longer exists");
    return false;
  }

  SetParty(party);

  std::string leader = "party";
  for (const auto& member : party->members) {
    if (member.is_leader) {
      leader = member.gamertag + "'s party";
    }
  }

  Notify("Joined Party", leader);
  return true;
}

bool SocialManager::LeaveParty(UserProfile* profile) {
  if (!profile) {
    return false;
  }

  kernel_state()->GetXboxLiveAPI()->PartyLeave(profile->GetOnlineXUID());
  SetParty(std::nullopt);

  Notify("Party", "You left the party");
  return true;
}

bool SocialManager::KickFromParty(UserProfile* profile, uint64_t target_xuid) {
  if (!profile) {
    return false;
  }

  const auto party = kernel_state()->GetXboxLiveAPI()->PartyKick(
      profile->GetOnlineXUID(), target_xuid);

  if (!party) {
    return false;
  }

  SetParty(party);
  return true;
}

}  // namespace xam
}  // namespace kernel
}  // namespace xe

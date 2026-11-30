/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xam/ui/social_ui.h"

#include <atomic>
#include <mutex>
#include <thread>

#include "xenia/emulator.h"
#include "xenia/kernel/XLiveAPI.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/friends_util.h"
#include "xenia/kernel/xam/social_manager.h"

namespace xe {
namespace kernel {
namespace xam {
namespace ui {

namespace {

std::mutex pending_mutex;
std::vector<SocialInvite> pending_invites;

// Number of invite popups currently on screen, used to stack them.
std::atomic<uint32_t> active_popups = 0;

constexpr float kBtnHeight = 25.0f;

ImVec2 HalfWidthButton() {
  const float w = (ImGui::GetContentRegionAvail().x * 0.5f) -
                  (ImGui::GetStyle().ItemSpacing.x * 0.5f);
  return ImVec2(w, kBtnHeight);
}

ImVec2 FullWidthButton() {
  return ImVec2(ImGui::GetContentRegionAvail().x, kBtnHeight);
}

std::string DescribeInvite(const SocialInvite& invite) {
  const std::string from =
      invite.from_gamertag.empty() ? fmt::format("{:016X}", invite.from_xuid)
                                   : invite.from_gamertag;

  if (invite.kind == SocialInviteKind::Party) {
    return fmt::format("{} invited you to their party", from);
  }

  if (invite.title_id == kernel_state()->title_id()) {
    return fmt::format("{} invited you to play {}", from,
                       kernel_state()->emulator()->title_name());
  }

  return fmt::format("{} invited you to a game ({:08X})", from,
                     invite.title_id);
}

// Game invites for another title can't be accepted, we can't switch games.
bool CanAccept(const SocialInvite& invite) {
  if (invite.kind == SocialInviteKind::Party) {
    return true;
  }
  return invite.title_id == 0 || invite.title_id == kernel_state()->title_id();
}

template <typename F>
void RunAsync(F&& f) {
  std::thread(std::forward<F>(f)).detach();
}

}  // namespace

void AddPendingInvite(const SocialInvite& invite) {
  std::lock_guard lock(pending_mutex);

  // Newer invite of the same kind from the same person replaces the old one.
  std::erase_if(pending_invites, [&](const SocialInvite& i) {
    return i.from_xuid == invite.from_xuid && i.kind == invite.kind;
  });

  pending_invites.push_back(invite);
}

void RemovePendingInvite(const std::string& id) {
  std::lock_guard lock(pending_mutex);
  std::erase_if(pending_invites,
                [&](const SocialInvite& i) { return i.id == id; });
}

std::vector<SocialInvite> GetPendingInvites() {
  std::lock_guard lock(pending_mutex);
  return pending_invites;
}

void AcceptInvite(UserProfile* profile, const SocialInvite& invite) {
  RemovePendingInvite(invite.id);

  if (invite.kind == SocialInviteKind::Party) {
    RunAsync([profile, invite]() {
      SocialManager::Get().JoinParty(profile, invite.party_id);
    });
    return;
  }

  SocialManager::Get().AcceptGameInvite(profile, invite);
}

// ---------------------------------------------------------------------------
// InviteReceivedDialog
// ---------------------------------------------------------------------------

InviteReceivedDialog::InviteReceivedDialog(xe::ui::ImGuiDrawer* imgui_drawer,
                                           UserProfile* profile,
                                           SocialInvite invite)
    : xe::ui::ImGuiDialog(imgui_drawer),
      profile_(profile),
      invite_(std::move(invite)),
      slot_(active_popups.fetch_add(1)) {}

void InviteReceivedDialog::OnDraw(ImGuiIO& io) {
  ImGuiViewport* viewport = ImGui::GetMainViewport();

  const float width = 340.0f;
  const float margin = 12.0f;
  const ImVec2 pos(viewport->WorkPos.x + viewport->WorkSize.x - width - margin,
                   viewport->WorkPos.y + margin + slot_ * 130.0f);

  ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(width, 0), ImGuiCond_Always);
  ImGui::SetNextWindowBgAlpha(0.92f);

  const std::string window_name =
      fmt::format("{}##Invite{}",
                  invite_.kind == SocialInviteKind::Party ? "Party Invite"
                                                          : "Game Invite",
                  invite_.id);

  bool keep_open = true;
  bool close = false;

  if (ImGui::Begin(window_name.c_str(), &keep_open,
                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                       ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_AlwaysAutoResize |
                       ImGuiWindowFlags_NoFocusOnAppearing)) {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width - 20.0f);
    ImGui::TextUnformatted(DescribeInvite(invite_).c_str());

    if (!invite_.message.empty()) {
      ImGui::TextDisabled("\"%s\"", invite_.message.c_str());
    }

    if (!CanAccept(invite_)) {
      ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                         "They're playing a different game.");
    }
    ImGui::PopTextWrapPos();

    ImGui::Spacing();

    ImGui::BeginDisabled(!CanAccept(invite_));
    if (ImGui::Button("Accept", HalfWidthButton())) {
      AcceptInvite(profile_, invite_);
      close = true;
    }
    ImGui::EndDisabled();

    ImGui::SameLine();

    if (ImGui::Button("Decline", HalfWidthButton())) {
      RemovePendingInvite(invite_.id);
      close = true;
    }

    ImGui::TextDisabled("Also in Netplay > Manager > Party");
  }
  ImGui::End();

  // Closing with the X just hides it, invite stays in the Party window.
  if (!keep_open || close) {
    active_popups.fetch_sub(1);
    Close();
  }
}

// ---------------------------------------------------------------------------
// Invite picker
// ---------------------------------------------------------------------------

void xeDrawInvitePicker(xe::ui::ImGuiDrawer* imgui_drawer, UserProfile* profile,
                        InvitePickerArgs& args) {
  if (!profile) {
    return;
  }

  ImGuiViewport* viewport = ImGui::GetMainViewport();

  ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing,
                          ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSizeConstraints(ImVec2(360, 200), ImVec2(360, 560));

  if (!ImGui::BeginPopupModal("Invite Friends", &args.open,
                              ImGuiWindowFlags_NoCollapse |
                                  ImGuiWindowFlags_AlwaysAutoResize)) {
    return;
  }

  if (ImGui::IsKeyPressed(ImGuiKey::ImGuiKey_GamepadFaceRight, false)) {
    args.open = false;
    ImGui::CloseCurrentPopup();
  }

  ImGui::TextUnformatted(args.party_mode ? "Invite friends to your party"
                                         : "Invite friends to your game");

  if (!args.party_mode &&
      !SocialManager::GetInvitableSessionId(profile)) {
    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f),
                       "You're not in an online session yet.");
  }

  args.filter.Draw("##InviteSearch", ImGui::GetContentRegionAvail().x);

  ImGui::Separator();

  const auto friends =
      kernel_state()->xam_state()->presence_manager()->GetFriendsPresenceSorted(
          profile->xuid());

  ImGui::BeginChild("##InviteFriendsList", ImVec2(0, 300), true);

  uint32_t shown = 0;

  for (const auto& presence : friends) {
    const uint64_t xuid = presence.xuid.get();

    if (xuid == profile->GetOnlineXUID() || !IsValidXUID(xuid)) {
      continue;
    }

    if (!args.filter.PassFilter(presence.Gamertag)) {
      continue;
    }

    const bool online = presence.state.get() != 0;

    bool checked = args.selected.contains(xuid);

    std::string label = fmt::format("{}##Pick{:016X}", presence.Gamertag, xuid);

    if (ImGui::Checkbox(label.c_str(), &checked)) {
      if (checked) {
        args.selected.insert(xuid);
      } else {
        args.selected.erase(xuid);
      }
    }

    ImGui::SameLine();

    if (!online) {
      ImGui::TextDisabled("(offline)");
    } else if (presence.title_id.get() == kernel_state()->title_id()) {
      ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), "(same game)");
    } else {
      ImGui::TextDisabled("(online)");
    }

    shown++;
  }

  if (!shown) {
    ImGui::TextDisabled("No friends found. Add some in Netplay > Manager.");
  }

  ImGui::EndChild();

  if (!args.error.empty()) {
    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s",
                       args.error.c_str());
  }

  ImGui::BeginDisabled(args.selected.empty());
  const std::string send_label =
      fmt::format("Send Invite ({})", args.selected.size());
  if (ImGui::Button(send_label.c_str(), HalfWidthButton())) {
    std::vector<uint64_t> to(args.selected.begin(), args.selected.end());

    if (args.party_mode) {
      RunAsync([profile, to]() {
        SocialManager::Get().InviteToParty(profile, to);
      });
      args.selected.clear();
      args.open = false;
      ImGui::CloseCurrentPopup();
    } else {
      const auto error = SocialManager::Get().SendGameInvites(profile, to);

      if (error) {
        args.error = error.value();
      } else {
        args.error.clear();
        args.selected.clear();
        args.open = false;
        ImGui::CloseCurrentPopup();
      }
    }
  }
  ImGui::EndDisabled();

  ImGui::SameLine();

  if (ImGui::Button("Cancel", HalfWidthButton())) {
    args.open = false;
    ImGui::CloseCurrentPopup();
  }

  ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// Party
// ---------------------------------------------------------------------------

bool xeDrawPartyContent(xe::ui::ImGuiDrawer* imgui_drawer, UserProfile* profile,
                        PartyContentArgs& args) {
  if (!profile) {
    return false;
  }

  ImGuiViewport* viewport = ImGui::GetMainViewport();

  ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing,
                          ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSizeConstraints(ImVec2(380, 150), ImVec2(380, 600));

  if (!ImGui::BeginPopupModal("Party", &args.open,
                              ImGuiWindowFlags_NoCollapse |
                                  ImGuiWindowFlags_AlwaysAutoResize)) {
    return args.open;
  }

  if (!args.picker.open &&
      ImGui::IsKeyPressed(ImGuiKey::ImGuiKey_GamepadFaceRight, false)) {
    args.open = false;
    ImGui::CloseCurrentPopup();
  }

  const bool connected =
      kernel_state()->GetXboxLiveAPI()->IsConnectedToServer() &&
      profile->IsLiveEnabled();

  if (!connected) {
    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f),
                       "Not connected to Xbox Live.");
  }

  // Pending invites
  const auto invites = GetPendingInvites();

  if (!invites.empty()) {
    ImGui::SeparatorText("Invites");

    for (const auto& invite : invites) {
      ImGui::PushID(invite.id.c_str());
      ImGui::TextWrapped("%s", DescribeInvite(invite).c_str());

      ImGui::BeginDisabled(!CanAccept(invite));
      if (ImGui::Button("Accept", HalfWidthButton())) {
        AcceptInvite(profile, invite);

        // Game invites hand control to the game, close our UI.
        if (invite.kind == SocialInviteKind::Game) {
          args.open = false;
          ImGui::CloseCurrentPopup();
        }
      }
      ImGui::EndDisabled();

      ImGui::SameLine();

      if (ImGui::Button("Decline", HalfWidthButton())) {
        RemovePendingInvite(invite.id);
      }
      ImGui::PopID();
      ImGui::Spacing();
    }
  }

  // Party members
  const auto party = SocialManager::Get().GetParty();

  ImGui::SeparatorText(
      party ? fmt::format("Party ({}/8)", party->members.size()).c_str()
            : "Party");

  ImGui::BeginDisabled(!connected);

  if (!party) {
    ImGui::TextDisabled("You're not in a party.");
    ImGui::Spacing();

    if (ImGui::Button("Start a Party", FullWidthButton())) {
      RunAsync([profile]() { SocialManager::Get().CreateParty(profile); });
    }
  } else {
    const bool is_leader = party->leader_xuid == profile->GetOnlineXUID();

    for (const auto& member : party->members) {
      ImGui::PushID(fmt::format("{:016X}", member.xuid).c_str());

      std::string line = member.gamertag;
      if (member.is_leader) {
        line += "  [Leader]";
      }
      if (member.xuid == profile->GetOnlineXUID()) {
        line += "  (You)";
      }

      ImGui::TextUnformatted(line.c_str());

      if (member.title_id) {
        ImGui::SameLine();
        if (member.title_id == kernel_state()->title_id()) {
          ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1.0f), " %s",
                             kernel_state()->emulator()->title_name().c_str());
        } else {
          ImGui::TextDisabled(" %08X", member.title_id);
        }
      }

      if (is_leader && member.xuid != profile->GetOnlineXUID()) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                             ImGui::GetContentRegionAvail().x - 40.0f);
        if (ImGui::SmallButton("Kick")) {
          const uint64_t target = member.xuid;
          RunAsync([profile, target]() {
            SocialManager::Get().KickFromParty(profile, target);
          });
        }
      }

      ImGui::PopID();
    }

    ImGui::Spacing();

    if (ImGui::Button("Invite Party to Game", FullWidthButton())) {
      const auto error = SocialManager::Get().SendGameInvitesToParty(profile);
      args.status = error.value_or("");
    }

    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ImGui::SetTooltip("Send everyone a game invite to your current session");
    }

    if (ImGui::Button("Leave Party", FullWidthButton())) {
      RunAsync([profile]() { SocialManager::Get().LeaveParty(profile); });
    }
  }

  if (ImGui::Button("Invite Friends to Party", FullWidthButton())) {
    args.picker.open = true;
    args.picker.party_mode = true;
    args.picker.error.clear();
    ImGui::OpenPopup("Invite Friends");
  }

  ImGui::EndDisabled();

  if (!args.status.empty()) {
    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "%s",
                       args.status.c_str());
  }

  xeDrawInvitePicker(imgui_drawer, profile, args.picker);

  ImGui::EndPopup();

  return args.open;
}

PartyUI::PartyUI(xe::ui::ImGuiDrawer* imgui_drawer, UserProfile* profile)
    : XamDialog(imgui_drawer), profile_(profile) {}

void PartyUI::OnDraw(ImGuiIO& io) {
  if (!opened_) {
    opened_ = true;
    args_.open = true;
    ImGui::OpenPopup("Party");
  }

  if (!xeDrawPartyContent(imgui_drawer(), profile_, args_)) {
    Close();
  }
}

GameInviteUI::GameInviteUI(xe::ui::ImGuiDrawer* imgui_drawer,
                           UserProfile* profile,
                           std::vector<uint64_t> recipients, bool party_mode)
    : XamDialog(imgui_drawer), profile_(profile) {
  args_.party_mode = party_mode;
  args_.selected.insert(recipients.begin(), recipients.end());
}

void GameInviteUI::OnDraw(ImGuiIO& io) {
  if (!opened_) {
    opened_ = true;
    args_.open = true;
    ImGui::OpenPopup("Invite Friends");
  }

  xeDrawInvitePicker(imgui_drawer(), profile_, args_);

  if (!args_.open) {
    Close();
  }
}

}  // namespace ui
}  // namespace xam
}  // namespace kernel
}  // namespace xe

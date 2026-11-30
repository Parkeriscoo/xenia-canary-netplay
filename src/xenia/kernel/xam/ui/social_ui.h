/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_XAM_UI_SOCIAL_UI_H_
#define XENIA_KERNEL_XAM_UI_SOCIAL_UI_H_

#include <set>
#include <string>
#include <vector>

#include "xenia/kernel/json/social_object_json.h"
#include "xenia/kernel/xam/xam_ui.h"

namespace xe {
namespace kernel {
namespace xam {
namespace ui {

// Invites received this run that haven't been accepted/declined yet.
void AddPendingInvite(const SocialInvite& invite);
void RemovePendingInvite(const std::string& id);
std::vector<SocialInvite> GetPendingInvites();

// Small non-modal popup in the corner when an invite arrives.
class InviteReceivedDialog : public xe::ui::ImGuiDialog {
 public:
  InviteReceivedDialog(xe::ui::ImGuiDrawer* imgui_drawer, UserProfile* profile,
                       SocialInvite invite);

 private:
  void OnDraw(ImGuiIO& io) override;

  UserProfile* profile_;
  SocialInvite invite_;
  uint32_t slot_;
};

struct InvitePickerArgs {
  bool open = false;
  bool party_mode = false;  // false = game invite, true = party invite
  std::set<uint64_t> selected;
  ImGuiTextFilter filter;
  std::string error;
};

struct PartyContentArgs {
  bool open = false;
  InvitePickerArgs picker = {};
  std::string status;
};

// Accept an invite (game or party). Runs network work off the UI thread.
void AcceptInvite(UserProfile* profile, const SocialInvite& invite);

// Modal "Invite Friends" popup. Call OpenPopup("Invite Friends") to show it.
void xeDrawInvitePicker(xe::ui::ImGuiDrawer* imgui_drawer, UserProfile* profile,
                        InvitePickerArgs& args);

// Modal "Party" popup. Call OpenPopup("Party") to show it.
bool xeDrawPartyContent(xe::ui::ImGuiDrawer* imgui_drawer, UserProfile* profile,
                        PartyContentArgs& args);

// XamShowPartyUI
class PartyUI : public XamDialog {
 public:
  PartyUI(xe::ui::ImGuiDrawer* imgui_drawer, UserProfile* profile);

 private:
  void OnDraw(ImGuiIO& io) override;

  UserProfile* profile_;
  PartyContentArgs args_ = {};
  bool opened_ = false;
};

// XamShowGameInviteUI / XamShowPartyInviteUI
class GameInviteUI : public XamDialog {
 public:
  GameInviteUI(xe::ui::ImGuiDrawer* imgui_drawer, UserProfile* profile,
               std::vector<uint64_t> recipients, bool party_mode);

 private:
  void OnDraw(ImGuiIO& io) override;

  UserProfile* profile_;
  InvitePickerArgs args_ = {};
  bool opened_ = false;
};

}  // namespace ui
}  // namespace xam
}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_XAM_UI_SOCIAL_UI_H_

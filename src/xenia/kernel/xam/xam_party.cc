/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2025 Xenia Canary. All rights reserved.                          *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/base/logging.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/shim_utils.h"
#include "xenia/kernel/xam/social_manager.h"
#include "xenia/kernel/xam/user_profile.h"
#include "xenia/kernel/xam/xam_private.h"
#include "xenia/kernel/xnet.h"

namespace xe {
namespace kernel {
namespace xam {

namespace {

// Parties are backed by the web services /social endpoints, see
// SocialManager. Only user index 0 is registered with the backend.
template <typename T>
uint32_t FillPartyUsers(T* users, uint32_t max_users) {
  const auto party = SocialManager::Get().GetParty();

  if (!party) {
    return 0;
  }

  const auto profile =
      kernel_state()->xam_state()->GetUserProfile(static_cast<uint32_t>(0));
  const uint64_t local_xuid = profile ? profile->GetOnlineXUID() : 0;

  uint32_t count = 0;

  for (const auto& member : party->members) {
    if (count >= max_users) {
      break;
    }

    T& user = users[count];
    std::memset(&user, 0, sizeof(T));

    user.xuid = member.xuid;
    xe::string_util::copy_truncating(user.gamertag, member.gamertag,
                                     sizeof(user.gamertag));

    const bool is_local = member.xuid == local_xuid;
    uint32_t flags = 0;

    if (is_local) {
      flags |= X_PARTY_USER_ISLOCAL;
    }

    user.user_index = is_local ? 0 : 0xFF;
    user.title_id = member.title_id;

    if (member.session_id && member.title_id == kernel_state()->title_id()) {
      flags |= X_PARTY_USER_ISINGAMESESSION;
      Uint64toXNKID(member.session_id, &user.session_info.sessionID);
    }

    user.flags = flags;
    count++;
  }

  return count;
}

}  // namespace

dword_result_t XamPartyGetUserList_entry(
    dword_t caller, pointer_t<X_PARTY_USER_LIST> party_list_ptr) {
  if (!party_list_ptr) {
    return X_E_INVALIDARG;
  }

  party_list_ptr.Zero();

  // 5345085D, 45410923
  if (!SocialManager::Get().IsInParty()) {
    return X_PARTY_E_NOT_IN_PARTY;
  }

  party_list_ptr->user_count =
      FillPartyUsers(party_list_ptr->users, X_PARTY_MAX_USERS);

  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamPartyGetUserList, kNone, kImplemented);

// Invite every party member to our current multiplayer session.
dword_result_t XamPartySendGameInvites_entry(
    dword_t caller, dword_t user_index, dword_t unknown,
    pointer_t<XAM_OVERLAPPED> overlapped_ptr) {
  const uint32_t index = user_index;

  auto run = [index](uint32_t& extended_error, uint32_t& length) {
    extended_error = X_ERROR_SUCCESS;
    length = 0;

    auto profile = kernel_state()->xam_state()->GetUserProfile(
        index < XUserMaxUserCount ? index : 0);

    if (!profile) {
      return X_ERROR_FUNCTION_FAILED;
    }

    const auto error = SocialManager::Get().SendGameInvitesToParty(profile);

    if (error) {
      XELOGW("XamPartySendGameInvites: {}", error.value());
    }

    return X_ERROR_SUCCESS;
  };

  if (!overlapped_ptr) {
    uint32_t extended_error, length;
    X_RESULT result = run(extended_error, length);

    return result;
  }

  kernel_state()->CompleteOverlappedDeferredEx(run, overlapped_ptr);
  return X_ERROR_IO_PENDING;
}
DECLARE_XAM_EXPORT1(XamPartySendGameInvites, kNone, kImplemented);

dword_result_t XamPartySetCustomData_entry(
    dword_t caller, dword_t user_index,
    pointer_t<X_PARTY_CUSTOM_DATA> custom_data_ptr) {
  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamPartySetCustomData, kNone, kStub);

dword_result_t XamPartyGetBandwidth_entry(dword_t bandwidth_type,
                                          lpqword_t bandwidth_statstic) {
  *bandwidth_statstic = 0;

  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamPartyGetBandwidth, kNone, kStub);

dword_result_t XamPartyGetUserListInternal_entry(
    pointer_t<X_PARTY_USER_LIST_INTERNAL> party_list_ptr) {
  if (!party_list_ptr) {
    return X_E_INVALIDARG;
  }

  party_list_ptr.Zero();

  if (!SocialManager::Get().IsInParty()) {
    return X_PARTY_E_NOT_IN_PARTY;
  }

  party_list_ptr->user_count =
      FillPartyUsers(party_list_ptr->users, X_PARTY_MAX_USERS);

  return X_ERROR_SUCCESS;
}
DECLARE_XAM_EXPORT1(XamPartyGetUserListInternal, kNone, kImplemented);

}  // namespace xam
}  // namespace kernel
}  // namespace xe

DECLARE_XAM_EMPTY_REGISTER_EXPORTS(Party);

//
// pch.h
// The precompiled header of the C++/CX translation units. Data/ and Shared/
// compile without it (CompileAsWinRT=false, spec §12.1).
//

#pragma once

#include <collection.h>
#include <ppltasks.h>

#include <stdint.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Common\NavigationHelper.h"
#include "Common\SuspensionManager.h"

// Our types XAML names (Generated Files\XamlTypeInfo.g.cpp sees them only
// through this header).
#include "Controls\ChatItemControl.h"
#include "Controls\FlowButton.h"
#include "Controls\Loc.h"
#include "Controls\MainPageTitlePanel.h"
#include "Controls\MessageBubble.h"
#include "Controls\MessageFooter.h"
#include "Controls\Messages\LargeEmojiMessageView.h"
#include "Controls\Messages\TextMessageView.h"
#include "Controls\Messages\UnreadDividerView.h"
#include "Controls\NoiseBackground.h"
#include "Controls\SupTitle.h"
#include "Controls\UserItemControl.h"
#include "Controls\WaPageTitle.h"
#include "ViewModels\ChatItem.h"
#include "ViewModels\ContactGroups.h"
#include "ViewModels\ContactItem.h"
#include "ViewModels\MessageItem.h"
#include "ViewModels\PhoneContacts.h"

#include "App.xaml.h"

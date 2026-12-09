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
#include "Controls\Messages\AudioMessageView.h"
#include "Controls\LayerPanel.h"
#include "Controls\Messages\AlbumMessageView.h"
#include "Controls\Messages\ContactMessageView.h"
#include "Controls\Messages\DocumentMessageView.h"
#include "Controls\Messages\ImageMessageView.h"
#include "Controls\Messages\LargeEmojiMessageView.h"
#include "Controls\Messages\LocationMessageView.h"
#include "Controls\Messages\QuotedMessageView.h"
#include "Controls\Messages\RevokedMessageView.h"
#include "Controls\Messages\StickerMessageView.h"
#include "Controls\Messages\TextMessageView.h"
#include "Controls\Messages\UnreadDividerView.h"
#include "Controls\Messages\UnsupportedMessageView.h"
#include "Controls\NoiseBackground.h"
#include "Controls\QuietTransitionInfo.h"
#include "Controls\MediaCell.h"
#include "Controls\UserItemControl.h"
#include "Controls\WaInputBox.h"
#include "Controls\WaPageTitle.h"
#include "ViewModels\CallLogItem.h"
#include "ViewModels\ChatItem.h"
#include "ViewModels\ContactGroups.h"
#include "ViewModels\ContactItem.h"
#include "ViewModels\MediaItem.h"
#include "ViewModels\MessageItem.h"
#include "ViewModels\PhoneContacts.h"

#include "App.xaml.h"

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
#include "Controls\NoiseBackground.h"
#include "Controls\SupTitle.h"
#include "Controls\WaZoomBox.h"
#include "ViewModels\ChatItem.h"
#include "ViewModels\ContactItem.h"
#include "Views\TabHeader.h"

#include "App.xaml.h"

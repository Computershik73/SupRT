//
// LayerPanel.cpp
//

#include "pch.h"
#include "Controls\LayerPanel.h"

#include <algorithm>

using namespace Sup::Controls;

using namespace Windows::Foundation;

Size LayerPanel::MeasureOverride(Size available)
{
	Size desired(0, 0);
	for (unsigned i = 1; i < Children->Size; ++i)
	{
		auto child = Children->GetAt(i);
		child->Measure(available);
		desired.Width = (std::max)(desired.Width, child->DesiredSize.Width);
		desired.Height = (std::max)(desired.Height, child->DesiredSize.Height);
	}
	if (Children->Size > 0)
	{
		Children->GetAt(0)->Measure(desired);  // the shadow: never more than the rest
	}
	return desired;
}

Size LayerPanel::ArrangeOverride(Size final)
{
	for (unsigned i = 0; i < Children->Size; ++i)
	{
		Children->GetAt(i)->Arrange(Rect(0, 0, final.Width, final.Height));
	}
	return final;
}

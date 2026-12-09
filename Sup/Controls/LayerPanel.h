//
// LayerPanel.h
// The root of a layer's template (Themes/Layers.xaml): its first child, the
// shadow, takes the size of the others and never sets it. The shadow is a
// square PNG stretched by NineGrid; in a Grid under a height left open (an
// Auto row: the chat's title, its input line) Image with Stretch Fill fitted
// the PNG to the width and grew as high as it was wide - the title and the
// input line took the whole page (the phone, 2026-11-14). So the others are
// measured first and the shadow with their size; all are arranged to the
// panel's whole size (the shadow's own negative margins put it outside).
//
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Controls
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class LayerPanel sealed : Windows::UI::Xaml::Controls::Panel
		{
		public:
			LayerPanel() {}

		protected:
			virtual Windows::Foundation::Size MeasureOverride(Windows::Foundation::Size available) override;
			virtual Windows::Foundation::Size ArrangeOverride(Windows::Foundation::Size final) override;
		};
	}
}

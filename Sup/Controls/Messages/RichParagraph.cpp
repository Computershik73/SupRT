//
// RichParagraph.cpp
//

#include "pch.h"
#include "Controls\Messages\RichParagraph.h"
#include "Data\emoji.h"

#include <algorithm>

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Text;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Documents;
using namespace Windows::UI::Xaml::Media;

namespace
{
	Object^ Resource(const wchar_t *key)
	{
		return Application::Current->Resources->Lookup(ref new String(key));
	}

	String^ Part(const std::wstring &text, size_t begin, size_t end)
	{
		return ref new String(text.data() + begin, static_cast<unsigned>(end - begin));
	}

	// The runs of one span: emoji pieces in the emoji font alone, the rest
	// with the span's formats.
	void AddRuns(InlineCollection^ to, const std::wstring &text, size_t begin, size_t end, int formats)
	{
		const std::wstring span = text.substr(begin, end - begin);
		const std::vector<sup::data::TextPiece> pieces = sup::data::splitEmoji(span);
		for (size_t i = 0; i < pieces.size(); ++i)
		{
			auto run = ref new Run();
			run->Text = Part(span, pieces[i].begin, pieces[i].end);
			if (pieces[i].emoji)
			{
				run->FontFamily = safe_cast<FontFamily^>(Resource(L"WaEmojiFontFamily"));
			}
			else
			{
				if (formats & sup::data::kBold)
				{
					run->FontWeight = FontWeights::Bold;
				}
				if (formats & sup::data::kItalic)
				{
					run->FontStyle = FontStyle::Italic;
				}
				if (formats & sup::data::kMono)
				{
					run->FontFamily = ref new FontFamily(L"Courier New");
				}
				if (formats & sup::data::kStrike)
				{
					run->Foreground = safe_cast<Brush^>(Resource(L"WaMetadataBrush"));
				}
			}
			to->Append(run);
		}
	}
}

Paragraph^ Sup::Controls::RichParagraph(const sup::data::RichText &text, Size footer, double fontSize)
{
	auto paragraph = ref new Paragraph();
	for (size_t i = 0; i < text.spans.size(); ++i)
	{
		const sup::data::RichSpan &span = text.spans[i];
		Uri^ uri = nullptr;
		if (span.formats & sup::data::kLink)
		{
			try
			{
				uri = ref new Uri(ref new String(span.uri.c_str()));
			}
			catch (Exception^)
			{
				uri = nullptr;  // not a URI WinRT takes: plain text
			}
		}
		if (uri == nullptr)
		{
			AddRuns(paragraph->Inlines, text.text, span.begin, span.end, span.formats);
			continue;
		}
		auto link = ref new Hyperlink();
		link->NavigateUri = uri;
		link->Foreground = ref new SolidColorBrush(Windows::UI::Colors::White);
		auto underline = ref new Underline();
		AddRuns(underline->Inlines, text.text, span.begin, span.end, span.formats);
		link->Inlines->Append(underline);
		paragraph->Inlines->Append(link);
	}
	if (footer.Width > 0)
	{
		auto room = ref new Border();
		room->Width = footer.Width;
		room->Height = (std::min)(static_cast<double>(footer.Height), 0.7 * fontSize);
		auto container = ref new InlineUIContainer();
		container->Child = room;
		paragraph->Inlines->Append(container);
	}
	return paragraph;
}

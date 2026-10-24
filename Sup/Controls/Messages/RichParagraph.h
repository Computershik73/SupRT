//
// RichParagraph.h
// A message's text as RichTextBlock inlines (main spec §8.7, spec UI §6.2,
// §6.3, §6.8): WhatsApp's markers and links (Data/richtext) as Bold, Italic,
// a monospaced Run, a dimmed Run for ~strikethrough~ (8.1 has no
// TextDecorations) and a Hyperlink with its Underline (white, as on
// WhatsApp's bubbles); emoji (Data/emoji) as Runs of the packaged emoji font
// alone, so no character of a sequence falls back to Segoe WP (1️⃣); and at
// the end the footer's room - an InlineUIContainer as wide as the footer,
// instead of WhatsApp's FooterSpaceHolder spaces (spec UI §12.1 S4). The room
// is as high as the text's capitals (0.7 em) or the footer, whichever is
// less: on the last line it raises nothing, and when a long word pushes it
// onto a line of its own, that line is high enough for the footer laid over
// the bubble's bottom (a 1 DIP room made a 1 px line, the footer covered the
// word above it).
//
// UI thread only.
//

#pragma once

#include "Data\richtext.h"

namespace Sup
{
	namespace Controls
	{
		// footer: the footer's size, kept free at the end of the last line (width 0:
		// none); fontSize: the text's.
		Windows::UI::Xaml::Documents::Paragraph^ RichParagraph(const sup::data::RichText &text,
			Windows::Foundation::Size footer, double fontSize);
	}
}

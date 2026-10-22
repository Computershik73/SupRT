#pragma once

// The arithmetic of the big "Sup" over the pivot (Controls/SupTitle, spec
// §8.4): the size at which its letters span the pivot's width, and how much of
// it goes above the top of the screen. Of "Sup" the wizard and the Zune main
// page show the same visible strip (kTitleVisible) and the same short tail of
// the "p" below the baseline (kTitleTail of the size), so the two pages match
// to the pixel and moving from one to the other shows no jump.
//
// Plain C++11, no WinRT.

namespace sup { namespace data {

static const double kTitleVisible = 90;  // DIPs of "Sup" over the pivot
static const double kTitleTail = 0.08;   // the "p"'s tail kept, of the font size

// The size at which the tight letter bounds span `width`, from the width they
// measure at size 100; 100 when nothing was measured yet.
double titleFontSize(double width, double widthAt100);

// How far "Sup" goes above the screen: its line height plus the tail, beyond
// the visible strip; 0 when it all fits.
double titleHidden(double lineHeight, double fontSize);

// The Zune <-> Metro morph of the title (SupTitle::SetSmall): each of the two
// texts is laid out in its final place and drawn, by a RenderTransform, over
// where the other one stands. A box is a text's top-left and its cap height
// (TextLineBounds Tight: capitals' top to baseline), so the letters, not the
// line spacing, meet.
struct TitleBox
{
    double x, y, height;
};
// Scale about the top-left, then the shift: what draws a text laid out at
// `natural` over `target`. Scale 1 while `natural` has no height yet.
struct TitleWarp
{
    double scale, dx, dy;
};
TitleWarp titleWarp(const TitleBox &natural, const TitleBox &target);

}} // namespace sup::data

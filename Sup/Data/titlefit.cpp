#include "Data/titlefit.h"

namespace sup { namespace data {

double titleFontSize(double width, double widthAt100)
{
    return widthAt100 > 0 ? 100 * width / widthAt100 : 100;
}

double titleHidden(double lineHeight, double fontSize)
{
    const double hidden = lineHeight + kTitleTail * fontSize - kTitleVisible;
    return hidden > 0 ? hidden : 0;
}

}} // namespace sup::data

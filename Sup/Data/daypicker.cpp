#include "Data/daypicker.h"

namespace sup { namespace data {

CivilDate pickerDate(int64_t day)
{
    return localDate(day * 86400000LL, 0);
}

std::vector<PickerMonth> pickerMonths(const std::vector<MessageDay> &days)
{
    std::vector<PickerMonth> months;
    for (size_t i = 0; i < days.size(); ++i)
    {
        const CivilDate d = pickerDate(days[i].day);
        if (months.empty() || months.back().year != d.year || months.back().month != d.month)
        {
            PickerMonth m = { d.year, d.month, i, i };
            months.push_back(m);
        }
        months.back().end = i + 1;
    }
    return months;
}

std::vector<bool> pickerReach(const std::vector<MessageDay> &days, int windowCount, int most)
{
    std::vector<bool> reach(days.size(), false);
    int64_t newer = 0;
    for (size_t i = days.size(); i-- > 0;)
    {
        newer += days[i].count;
        reach[i] = newer - windowCount <= most;
    }
    return reach;
}

size_t pickerMonthOf(const std::vector<PickerMonth> &months, const std::vector<MessageDay> &days, int64_t day)
{
    size_t at = 0;
    for (size_t m = 0; m < months.size(); ++m)
    {
        if (days[months[m].first].day <= day)
            at = m;
    }
    return at;
}

}} // namespace sup::data

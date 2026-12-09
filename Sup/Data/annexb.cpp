#include "Data/annexb.h"

namespace sup { namespace data {

namespace {

// Where the start code at or after i begins and how long it is; size when none.
size_t findStart(const uint8_t *d, size_t size, size_t i, size_t *codeLen)
{
    for (; i + 3 <= size; ++i)
    {
        if (d[i] == 0 && d[i + 1] == 0)
        {
            if (d[i + 2] == 1)
            {
                *codeLen = 3;
                return i;
            }
            if (i + 4 <= size && d[i + 2] == 0 && d[i + 3] == 1)
            {
                *codeLen = 4;
                return i;
            }
        }
    }
    *codeLen = 0;
    return size;
}

// Exp-Golomb reader over the RBSP: emulation prevention bytes (00 00 03) skipped.
class Bits
{
public:
    Bits(const uint8_t *d, size_t n) : d_(d), n_(n), byte_(0), bit_(0), zeros_(0), ok_(true) {}

    bool ok() const { return ok_; }

    unsigned u1()
    {
        if (byte_ >= n_)
        {
            ok_ = false;
            return 0;
        }
        if (bit_ == 0 && zeros_ >= 2 && d_[byte_] == 3)
        {
            zeros_ = 0;
            if (++byte_ >= n_)
            {
                ok_ = false;
                return 0;
            }
        }
        const unsigned v = (d_[byte_] >> (7 - bit_)) & 1;
        if (++bit_ == 8)
        {
            zeros_ = d_[byte_] == 0 ? zeros_ + 1 : 0;
            bit_ = 0;
            ++byte_;
        }
        return v;
    }

    unsigned u(int n)
    {
        unsigned v = 0;
        for (int i = 0; i < n; ++i)
            v = (v << 1) | u1();
        return v;
    }

    unsigned ue()
    {
        int zeros = 0;
        while (ok_ && u1() == 0)
            if (++zeros > 31)
            {
                ok_ = false;
                return 0;
            }
        return zeros == 0 ? 0 : ((1u << zeros) - 1) + u(zeros);
    }

    int se()
    {
        const unsigned k = ue();
        return (k & 1) ? static_cast<int>((k + 1) / 2) : -static_cast<int>(k / 2);
    }

private:
    const uint8_t *d_;
    size_t n_, byte_;
    int bit_, zeros_;
    bool ok_;
};

void skipScalingList(Bits &b, int size)
{
    int last = 8, next = 8;
    for (int j = 0; j < size; ++j)
    {
        if (next != 0)
            next = (last + b.se() + 256) % 256;
        last = next == 0 ? last : next;
    }
}

const uint8_t kStart[4] = {0, 0, 0, 1};

} // namespace

std::vector<Nal> annexBNals(const uint8_t *data, size_t size)
{
    std::vector<Nal> nals;
    size_t code = 0;
    size_t at = findStart(data, size, 0, &code);
    while (at < size)
    {
        const size_t begin = at + code;
        size_t nextCode = 0;
        const size_t next = findStart(data, size, begin, &nextCode);
        size_t end = next;
        while (end > begin && data[end - 1] == 0 && next < size)
            --end;  // a 4-byte start code's leading zero, trailing_zero_8bits
        if (end > begin)
        {
            Nal n;
            n.offset = begin;
            n.size = end - begin;
            n.type = data[begin] & 0x1f;
            nals.push_back(n);
        }
        at = next;
        code = nextCode;
    }
    return nals;
}

bool isAnnexB(const uint8_t *data, size_t size)
{
    return (size >= 3 && data[0] == 0 && data[1] == 0 && data[2] == 1) ||
           (size >= 4 && data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 1);
}

bool avccToAnnexB(const uint8_t *data, size_t size, std::vector<uint8_t> &out)
{
    std::vector<uint8_t> r;
    r.reserve(size + 16);
    size_t i = 0;
    while (i + 4 <= size)
    {
        const size_t len = (static_cast<size_t>(data[i]) << 24) | (static_cast<size_t>(data[i + 1]) << 16) |
                           (static_cast<size_t>(data[i + 2]) << 8) | data[i + 3];
        i += 4;
        if (len == 0 || len > size - i)
            return false;
        r.insert(r.end(), kStart, kStart + 4);
        r.insert(r.end(), data + i, data + i + len);
        i += len;
    }
    if (i != size || r.empty())
        return false;
    out.swap(r);
    return true;
}

bool toSendableAccessUnit(const uint8_t *data, size_t size, const std::vector<uint8_t> &sequenceHeader,
                          std::vector<uint8_t> &out, bool *idr)
{
    out.clear();
    *idr = false;
    std::vector<uint8_t> au;
    if (isAnnexB(data, size))
        au.assign(data, data + size);
    else if (!avccToAnnexB(data, size, au))
        return false;
    const std::vector<Nal> nals = annexBNals(au.data(), au.size());
    bool sps = false;
    for (size_t i = 0; i < nals.size(); ++i)
    {
        *idr = *idr || nals[i].type == kNalIdr;
        sps = sps || nals[i].type == kNalSps;
    }
    if (*idr && !sps && !sequenceHeader.empty())
    {
        std::vector<uint8_t> header;
        if (isAnnexB(sequenceHeader.data(), sequenceHeader.size()))
            header = sequenceHeader;
        else
            avccToAnnexB(sequenceHeader.data(), sequenceHeader.size(), header);
        out = header;
    }
    out.insert(out.end(), au.begin(), au.end());
    return true;
}

bool spsPictureSize(const uint8_t *nal, size_t size, int *width, int *height)
{
    if (size < 4 || (nal[0] & 0x1f) != kNalSps)
        return false;
    Bits b(nal + 1, size - 1);
    const unsigned profile = b.u(8);
    b.u(16);  // constraint flags, level_idc
    b.ue();   // seq_parameter_set_id
    unsigned chroma = 1;
    bool separate = false;
    if (profile == 100 || profile == 110 || profile == 122 || profile == 244 || profile == 44 || profile == 83 ||
        profile == 86 || profile == 118 || profile == 128 || profile == 138 || profile == 139 || profile == 134 ||
        profile == 135)
    {
        chroma = b.ue();
        if (chroma == 3)
            separate = b.u1() != 0;
        b.ue();  // bit_depth_luma_minus8
        b.ue();  // bit_depth_chroma_minus8
        b.u1();  // qpprime_y_zero_transform_bypass_flag
        if (b.u1())  // seq_scaling_matrix_present_flag
            for (int i = 0; i < (chroma == 3 ? 12 : 8); ++i)
                if (b.u1())
                    skipScalingList(b, i < 6 ? 16 : 64);
    }
    b.ue();  // log2_max_frame_num_minus4
    const unsigned pocType = b.ue();
    if (pocType == 0)
        b.ue();
    else if (pocType == 1)
    {
        b.u1();
        b.se();
        b.se();
        const unsigned n = b.ue();
        for (unsigned i = 0; i < n && b.ok(); ++i)
            b.se();
    }
    b.ue();  // max_num_ref_frames
    b.u1();  // gaps_in_frame_num_value_allowed_flag
    const unsigned wMbs = b.ue() + 1;
    const unsigned hMaps = b.ue() + 1;
    const unsigned frameMbsOnly = b.u1();
    if (!frameMbsOnly)
        b.u1();  // mb_adaptive_frame_field_flag
    b.u1();      // direct_8x8_inference_flag
    unsigned cl = 0, cr = 0, ct = 0, cb = 0;
    if (b.u1())
    {
        cl = b.ue();
        cr = b.ue();
        ct = b.ue();
        cb = b.ue();
    }
    if (!b.ok())
        return false;
    const unsigned arrayType = separate ? 0 : chroma;
    const unsigned cropX = arrayType == 0 ? 1 : (chroma == 3 ? 1 : 2);
    const unsigned cropY = (arrayType == 0 ? 1 : (chroma == 1 ? 2 : 1)) * (2 - frameMbsOnly);
    const int w = static_cast<int>(wMbs * 16) - static_cast<int>(cropX * (cl + cr));
    const int h = static_cast<int>((2 - frameMbsOnly) * hMaps * 16) - static_cast<int>(cropY * (ct + cb));
    if (w <= 0 || h <= 0)
        return false;
    *width = w;
    *height = h;
    return true;
}

}} // namespace sup::data

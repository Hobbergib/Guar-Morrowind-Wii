// Guar's stand-in for OpenMW's ESM::RefId (components/esm/refid.hpp), with
// only what the script compiler and interpreter use: a record ID made from a
// string, compared without regard to case as OpenMW's StringRefId is.
#ifndef GUAR_OPENMW_ESM_REFID_H
#define GUAR_OPENMW_ESM_REFID_H

#include <string>
#include <string_view>

#include <components/misc/strings/algorithm.hpp>

namespace ESM
{
    class RefId
    {
        std::string mId;

    public:
        RefId() = default;

        static RefId stringRefId(std::string_view id)
        {
            RefId result;
            result.mId = id;
            return result;
        }

        bool empty() const { return mId.empty(); }
        const std::string& getRefIdString() const { return mId; }
        std::string toDebugString() const { return mId; }

        friend bool operator==(const RefId& a, const RefId& b) { return Misc::StringUtils::ciEqual(a.mId, b.mId); }
        friend bool operator==(const RefId& a, std::string_view b) { return Misc::StringUtils::ciEqual(a.mId, b); }
        friend bool operator<(const RefId& a, const RefId& b) { return Misc::StringUtils::ciLess(a.mId, b.mId); }
    };
}

#endif

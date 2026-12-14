/* Guar's stand-in for OpenMW's mwworld/esmstore.hpp: game settings by name
 * (the comparisons have no storms, so none is ever looked up). */
#ifndef OPENMW_MWWORLD_ESMSTORE_H
#define OPENMW_MWWORLD_ESMSTORE_H

#include <string_view>

#include <components/esm3/loadgmst.hpp>

namespace MWWorld
{
    class ESMStore
    {
    public:
        struct Settings
        {
            ESM::GameSetting mSetting;
            const ESM::GameSetting* find(std::string_view) const { return &mSetting; }
        };
        Settings mSettings;

        template <class T>
        const Settings& get() const
        {
            return mSettings;
        }
    };
}

#endif

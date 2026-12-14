/* Guar's stand-in for OpenMW's components/esm3/loadgmst.hpp: a game
 * setting's float, the only part the movement code reads (storms' wind). */
#ifndef OPENMW_ESM_GMST_H
#define OPENMW_ESM_GMST_H

namespace ESM
{
    struct GameSetting
    {
        struct Value
        {
            float mFloat = 0.f;
            float getFloat() const { return mFloat; }
        };
        Value mValue;
    };
}

#endif

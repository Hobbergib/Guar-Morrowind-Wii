/* Guar's stand-in for OpenMW's mwbase/environment.hpp: the one service the
 * movement code reaches for (the game settings, for storms). */
#ifndef OPENMW_MWBASE_ENVIRONMENT_H
#define OPENMW_MWBASE_ENVIRONMENT_H

#include "../mwworld/esmstore.hpp"

namespace MWBase
{
    class Environment
    {
    public:
        static Environment& get()
        {
            static Environment environment;
            return environment;
        }
        const MWWorld::ESMStore* getESMStore() const { return &mStore; }

    private:
        MWWorld::ESMStore mStore;
    };
}

#endif

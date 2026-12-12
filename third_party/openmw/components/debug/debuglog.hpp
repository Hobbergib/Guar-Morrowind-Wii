// Guar's stand-in for OpenMW's logging (components/debug/debuglog.hpp):
// Log(Debug::Error) << ...; each line goes to Debug::logSink, which the
// program sets (the PC tool prints it; the Wii sends it to its log).
#ifndef GUAR_OPENMW_DEBUG_DEBUGLOG_H
#define GUAR_OPENMW_DEBUG_DEBUGLOG_H

#include <sstream>
#include <string>

namespace Debug
{
    enum Level
    {
        Error = 1,
        Warning = 2,
        Info = 3,
        Verbose = 4,
        Debug = 5,
    };

    // Where finished lines go; nullptr drops them.
    inline void (*logSink)(Level level, const std::string& line) = nullptr;
}

class Log
{
    Debug::Level mLevel;
    std::ostringstream mText;

public:
    explicit Log(Debug::Level level)
        : mLevel(level)
    {
    }

    ~Log()
    {
        if (Debug::logSink)
            Debug::logSink(mLevel, mText.str());
    }

    template <class T>
    Log& operator<<(const T& value)
    {
        mText << value;
        return *this;
    }
};

#endif

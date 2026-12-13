#include "core/build_info.hpp"

namespace moviearchive {
namespace buildinfo {

const char* appVersion()
{
    // The same number as VERSION_MAJOR.MINOR_ALTER in CMakeLists.txt.
    return "0.1";
}

const char* date()
{
    return __DATE__;
}

const char* time()
{
    return __TIME__;
}

}  // namespace buildinfo
}  // namespace moviearchive

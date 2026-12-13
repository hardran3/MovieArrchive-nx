#pragma once

namespace moviearchive {

// The build stamp. It is taken from the files that are compiled with this one,
// so the first line of the log and the Settings screen always agree: the date
// and the time are the answer to "which .nro is on the card".
namespace buildinfo {

const char* appVersion();
const char* date();
const char* time();

}  // namespace buildinfo

}  // namespace moviearchive

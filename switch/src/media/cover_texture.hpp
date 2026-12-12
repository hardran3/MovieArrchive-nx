#pragma once

#include <string>

// Cover pictures for the grid.
//
// A JPEG decode on the draw thread stops the screen for 20 to 40 ms (one
// cover). A row of seven covers then costs up to half a second, and the scroll
// jumps. So a background thread reads and decodes each cover and cuts it to
// the shape of the cover box (2:3). The draw thread only makes the picture
// from that ready data, which is quick.
//
// These calls must run on the draw thread.
namespace moviearchive::covertexture {

// Texture for a cover file. 0 means "not ready yet": the first call starts the
// background work.
int get(const std::string& path);

// Takes the pictures that are ready. Call it once for each frame, before the
// covers are drawn. It also drops old pictures when too many are held.
void pump();

// Read ahead: prepares a cover that is not on screen yet. These wait behind
// the covers that are on screen, and old ones are dropped, because a fast
// scroll passes them anyway.
void prefetch(const std::string& path);

// Makes the small copy of a cover (a small JPEG next to it), if it is not
// there yet. `CoverCache` calls this as soon as it saves a new cover, so the
// grid never has to decode a big picture. Runs on the calling thread.
void ensureSmall(const std::string& path);

// Stops the decode thread and waits for it. Call this before the app closes:
// the thread uses objects of this file that are destroyed on exit, and a
// running thread there makes the app crash at the end.
void shutdown();

}  // namespace moviearchive::covertexture

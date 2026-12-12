#pragma once

#include <cmath>

#include <borealis.hpp>

namespace moviearchive {

// Axes run from -1 to 1 and 0 is the middle. Past this the stick has moved.
constexpr float kStickMoved = 0.35f;

// True on any press and on any stick movement, mapped or not. The home hints
// and the player popup both ask this, so they cannot drift apart: a button the
// screen has no action for still counts as input.
inline bool anyControllerInput()
{
    const brls::ControllerState& state = brls::Application::getControllerState();
    for (bool down : state.buttons) {
        if (down)
            return true;
    }
    for (float axis : state.axes) {
        if (std::fabs(axis) > kStickMoved)
            return true;
    }
    return false;
}

}  // namespace moviearchive

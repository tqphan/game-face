#pragma once

#include <game_face/core/result.h>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace game_face {

// A simple binding's start and stop commands as one action the UI can offer
// without command syntax, e.g. HoldKey KEY_A for keyboard.press(KEY_A) and
// keyboard.release(KEY_A). The commands are still what's saved and run.
enum class SimpleActionKind {
    None,                  // both empty
    HoldKey,               // keyboard.press(key) / keyboard.release(key)
    TapKey,                // keyboard.tap(key) / nothing
    TypeText,              // keyboard.type('text') / nothing
    HoldButton,            // mouse.press(button) / mouse.release(button)
    Click,                 // mouse.click(button) / nothing
    DoubleClick,           // mouse.click(button, 2) / nothing
    Scroll,                // mouse.scroll(dx, dy) on one axis / nothing
    HeadMouseToggle,       // headmouse.toggle() / nothing
    HeadMouseOnWhileHeld,  // headmouse.enable() / headmouse.disable()
    HeadMousePauseWhileHeld, // headmouse.hold() / headmouse.release()
    HeadMouseRecenter,     // headmouse.recenter() / nothing
    HeadMouseCalibrate,    // headmouse.calibrate() / nothing
    Custom,                // anything else; edited as commands
};

enum class ScrollDirection { Up, Down, Left, Right };

// Only the fields the kind uses mean anything; the others keep their defaults
// so switching kinds has something sensible to start from.
struct SimpleAction {
    SimpleActionKind kind = SimpleActionKind::None;
    std::string key = "KEY_SPACE";
    std::string button = "BTN_LEFT";
    ScrollDirection direction = ScrollDirection::Up;
    int amount = 1;  // scroll notches
    std::string text;

    bool operator==(const SimpleAction&) const = default;
};

// Custom unless the commands are exactly what simpleActionCommands() makes
// for some action (spacing and quote style aside).
SimpleAction describeSimpleAction(std::string_view start_command, std::string_view stop_command);

// The start and stop commands. Fails for Custom, an unknown key or button,
// fewer than 1 notch, or text containing both kinds of quote.
Result<std::pair<std::string, std::string>> simpleActionCommands(const SimpleAction& action);

std::string_view simpleActionKindName(SimpleActionKind kind);  // "holdKey", ...
Result<SimpleActionKind> simpleActionKindFromName(std::string_view name);
std::string_view scrollDirectionName(ScrollDirection direction);  // "up", ...
Result<ScrollDirection> scrollDirectionFromName(std::string_view name);

struct InputChoice {
    std::string name;   // KEY_A, BTN_LEFT
    std::string label;  // "A", "Left"
};

// Every key, letters and digits first, then the common ones, then the rest.
const std::vector<InputChoice>& keyChoices();
const std::vector<InputChoice>& mouseButtonChoices();

} // namespace game_face

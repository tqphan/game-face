#include "simple_action.h"

#include <game_face/core/head_mouse.h>

#include <input_devices_simulator/codes.h>
#include <input_devices_simulator/script.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <optional>
#include <variant>

namespace game_face {

namespace ids = input_devices_simulator;

namespace {

using Kind = SimpleActionKind;

constexpr std::array<std::pair<Kind, std::string_view>, 14> kKindNames{{
    {Kind::None, "none"},
    {Kind::HoldKey, "holdKey"},
    {Kind::TapKey, "tapKey"},
    {Kind::TypeText, "typeText"},
    {Kind::HoldButton, "holdButton"},
    {Kind::Click, "click"},
    {Kind::DoubleClick, "doubleClick"},
    {Kind::Scroll, "scroll"},
    {Kind::HeadMouseToggle, "headMouseToggle"},
    {Kind::HeadMouseOnWhileHeld, "headMouseOnWhileHeld"},
    {Kind::HeadMousePauseWhileHeld, "headMousePauseWhileHeld"},
    {Kind::HeadMouseRecenter, "headMouseRecenter"},
    {Kind::HeadMouseCalibrate, "headMouseCalibrate"},
    {Kind::Custom, "custom"},
}};

constexpr std::array<std::pair<ScrollDirection, std::string_view>, 4> kDirectionNames{{
    {ScrollDirection::Up, "up"},
    {ScrollDirection::Down, "down"},
    {ScrollDirection::Left, "left"},
    {ScrollDirection::Right, "right"},
}};

bool isBlank(std::string_view s)
{
    return std::ranges::all_of(s, [](unsigned char c) { return std::isspace(c); });
}

std::optional<HeadMouseCommand> headMouseCommand(std::string_view text)
{
    auto parsed = parseHeadMouseCommand(text);
    if (!parsed || !*parsed)
        return std::nullopt;
    return **parsed;
}

std::optional<ids::Command> inputCommand(std::string_view text)
{
    auto parsed = ids::parseCommand(text);
    if (!parsed)
        return std::nullopt;
    return *parsed;
}

// The action for start and stop commands that are both head mouse commands
// (stop may be empty), if they form one.
std::optional<SimpleAction> describeHeadMouse(HeadMouseCommand start, std::string_view stop_text)
{
    const bool no_stop = isBlank(stop_text);
    const auto stop = headMouseCommand(stop_text);
    SimpleAction action;
    if (start == HeadMouseCommand::Toggle && no_stop)
        action.kind = Kind::HeadMouseToggle;
    else if (start == HeadMouseCommand::Recenter && no_stop)
        action.kind = Kind::HeadMouseRecenter;
    else if (start == HeadMouseCommand::Calibrate && no_stop)
        action.kind = Kind::HeadMouseCalibrate;
    else if (start == HeadMouseCommand::Enable && stop == HeadMouseCommand::Disable)
        action.kind = Kind::HeadMouseOnWhileHeld;
    else if (start == HeadMouseCommand::Hold && stop == HeadMouseCommand::Release)
        action.kind = Kind::HeadMousePauseWhileHeld;
    else
        return std::nullopt;
    return action;
}

std::optional<SimpleAction> describeInput(const ids::Command& start, std::string_view stop_text)
{
    namespace cmd = ids::command;
    const bool no_stop = isBlank(stop_text);
    const auto stop = no_stop ? std::nullopt : inputCommand(stop_text);
    SimpleAction action;

    if (const auto* key = std::get_if<cmd::Key>(&start)) {
        action.key = std::string(ids::name(key->key));
        if (key->action == cmd::Key::Action::Tap && no_stop) {
            action.kind = Kind::TapKey;
            return action;
        }
        const auto* release = stop ? std::get_if<cmd::Key>(&*stop) : nullptr;
        if (key->action == cmd::Key::Action::Press && release
            && release->action == cmd::Key::Action::Release && release->key == key->key) {
            action.kind = Kind::HoldKey;
            return action;
        }
        return std::nullopt;
    }
    if (const auto* type = std::get_if<cmd::Type>(&start)) {
        if (!no_stop)
            return std::nullopt;
        action.kind = Kind::TypeText;
        action.text = type->text;
        return action;
    }
    if (const auto* button = std::get_if<cmd::MouseButton>(&start)) {
        action.button = std::string(ids::name(button->button));
        if (button->action == cmd::MouseButton::Action::Click && no_stop
            && (button->count == 1 || button->count == 2)) {
            action.kind = button->count == 1 ? Kind::Click : Kind::DoubleClick;
            return action;
        }
        const auto* release = stop ? std::get_if<cmd::MouseButton>(&*stop) : nullptr;
        if (button->action == cmd::MouseButton::Action::Press && release
            && release->action == cmd::MouseButton::Action::Release
            && release->button == button->button) {
            action.kind = Kind::HoldButton;
            return action;
        }
        return std::nullopt;
    }
    if (const auto* scroll = std::get_if<cmd::MouseScroll>(&start)) {
        // One axis only; positive dy is up, positive dx is right.
        if (!no_stop || (scroll->dx == 0) == (scroll->dy == 0))
            return std::nullopt;
        action.kind = Kind::Scroll;
        if (scroll->dy != 0) {
            action.direction = scroll->dy > 0 ? ScrollDirection::Up : ScrollDirection::Down;
            action.amount = std::abs(scroll->dy);
        } else {
            action.direction = scroll->dx > 0 ? ScrollDirection::Right : ScrollDirection::Left;
            action.amount = std::abs(scroll->dx);
        }
        return action;
    }
    return std::nullopt;
}

std::vector<InputChoice> makeKeyChoices()
{
    static constexpr std::pair<std::string_view, std::string_view> kLabels[] = {
        {"KEY_ESC", "Esc"},
        {"KEY_ENTER", "Enter"},
        {"KEY_TAB", "Tab"},
        {"KEY_BACKSPACE", "Backspace"},
        {"KEY_SPACE", "Space"},
        {"KEY_CAPSLOCK", "Caps Lock"},
        {"KEY_MINUS", "Minus ( - )"},
        {"KEY_EQUAL", "Equals ( = )"},
        {"KEY_LEFTBRACE", "Left bracket ( [ )"},
        {"KEY_RIGHTBRACE", "Right bracket ( ] )"},
        {"KEY_BACKSLASH", "Backslash ( \\ )"},
        {"KEY_SEMICOLON", "Semicolon ( ; )"},
        {"KEY_APOSTROPHE", "Apostrophe ( ' )"},
        {"KEY_GRAVE", "Backtick ( ` )"},
        {"KEY_COMMA", "Comma ( , )"},
        {"KEY_DOT", "Period ( . )"},
        {"KEY_SLASH", "Slash ( / )"},
        {"KEY_102ND", "Extra backslash (ISO keyboards)"},
        {"KEY_LEFTSHIFT", "Left Shift"},
        {"KEY_RIGHTSHIFT", "Right Shift"},
        {"KEY_LEFTCTRL", "Left Ctrl"},
        {"KEY_RIGHTCTRL", "Right Ctrl"},
        {"KEY_LEFTALT", "Left Alt / Option"},
        {"KEY_RIGHTALT", "Right Alt / Option"},
        {"KEY_LEFTMETA", "Left Windows / Command"},
        {"KEY_RIGHTMETA", "Right Windows / Command"},
        {"KEY_COMPOSE", "Menu"},
        {"KEY_INSERT", "Insert"},
        {"KEY_DELETE", "Delete"},
        {"KEY_HOME", "Home"},
        {"KEY_END", "End"},
        {"KEY_PAGEUP", "Page Up"},
        {"KEY_PAGEDOWN", "Page Down"},
        {"KEY_UP", "Up arrow"},
        {"KEY_DOWN", "Down arrow"},
        {"KEY_LEFT", "Left arrow"},
        {"KEY_RIGHT", "Right arrow"},
        {"KEY_SYSRQ", "Print Screen"},
        {"KEY_SCROLLLOCK", "Scroll Lock"},
        {"KEY_PAUSE", "Pause"},
        {"KEY_NUMLOCK", "Num Lock"},
        {"KEY_KP0", "Numpad 0"},
        {"KEY_KP1", "Numpad 1"},
        {"KEY_KP2", "Numpad 2"},
        {"KEY_KP3", "Numpad 3"},
        {"KEY_KP4", "Numpad 4"},
        {"KEY_KP5", "Numpad 5"},
        {"KEY_KP6", "Numpad 6"},
        {"KEY_KP7", "Numpad 7"},
        {"KEY_KP8", "Numpad 8"},
        {"KEY_KP9", "Numpad 9"},
        {"KEY_KPDOT", "Numpad ."},
        {"KEY_KPPLUS", "Numpad +"},
        {"KEY_KPMINUS", "Numpad -"},
        {"KEY_KPASTERISK", "Numpad *"},
        {"KEY_KPSLASH", "Numpad /"},
        {"KEY_KPENTER", "Numpad Enter"},
        {"KEY_KPEQUAL", "Numpad ="},
        {"KEY_MUTE", "Mute"},
        {"KEY_VOLUMEDOWN", "Volume down"},
        {"KEY_VOLUMEUP", "Volume up"},
        {"KEY_PLAYPAUSE", "Play / Pause"},
        {"KEY_NEXTSONG", "Next track"},
        {"KEY_PREVIOUSSONG", "Previous track"},
        {"KEY_STOPCD", "Stop media"},
    };
    static constexpr std::string_view kCommon[] = {
        "KEY_SPACE", "KEY_ENTER", "KEY_ESC", "KEY_TAB", "KEY_BACKSPACE",
        "KEY_UP", "KEY_DOWN", "KEY_LEFT", "KEY_RIGHT",
        "KEY_LEFTSHIFT", "KEY_LEFTCTRL", "KEY_LEFTALT",
        "KEY_RIGHTSHIFT", "KEY_RIGHTCTRL", "KEY_RIGHTALT",
    };

    auto label = [](std::string_view name) {
        for (const auto& [n, l] : kLabels) {
            if (n == name)
                return std::string(l);
        }
        // KEY_A -> A, KEY_F5 -> F5
        return std::string(name.substr(name.find('_') + 1));
    };
    auto isLetterOrDigit = [](std::string_view name) {
        return name.size() == 5 && std::isalnum(static_cast<unsigned char>(name[4]));
    };

    std::vector<InputChoice> choices;
    auto add = [&](std::string_view name) { choices.push_back({std::string(name), label(name)}); };
    for (auto key : ids::allKeys()) {
        if (isLetterOrDigit(ids::name(key)))
            add(ids::name(key));
    }
    for (auto name : kCommon)
        add(name);
    for (auto key : ids::allKeys()) {
        const auto name = ids::name(key);
        if (!isLetterOrDigit(name) && std::ranges::find(kCommon, name) == std::end(kCommon))
            add(name);
    }
    return choices;
}

} // namespace

SimpleAction describeSimpleAction(std::string_view start_command, std::string_view stop_command)
{
    if (isBlank(start_command) && isBlank(stop_command))
        return {};
    std::optional<SimpleAction> action;
    if (auto head_mouse = headMouseCommand(start_command))
        action = describeHeadMouse(*head_mouse, stop_command);
    else if (auto input = inputCommand(start_command))
        action = describeInput(*input, stop_command);
    if (action)
        return *action;
    SimpleAction custom;
    custom.kind = Kind::Custom;
    return custom;
}

Result<std::pair<std::string, std::string>> simpleActionCommands(const SimpleAction& a)
{
    using Pair = std::pair<std::string, std::string>;
    auto key = [&]() -> Result<std::string> {
        if (!ids::keyFromName(a.key))
            return failure("unknown key '" + a.key + "'");
        return a.key;
    };
    auto button = [&]() -> Result<std::string> {
        if (!ids::mouseButtonFromName(a.button))
            return failure("unknown mouse button '" + a.button + "'");
        return a.button;
    };

    switch (a.kind) {
    case Kind::None: return Pair{};
    case Kind::HoldKey: {
        auto k = key();
        if (!k)
            return std::unexpected(k.error());
        return Pair{"keyboard.press(" + *k + ")", "keyboard.release(" + *k + ")"};
    }
    case Kind::TapKey: {
        auto k = key();
        if (!k)
            return std::unexpected(k.error());
        return Pair{"keyboard.tap(" + *k + ")", ""};
    }
    case Kind::TypeText: {
        // There's no escaping, so the text can't contain its own quote.
        const bool single = a.text.find('\'') != std::string::npos;
        const bool dbl = a.text.find('"') != std::string::npos;
        if (single && dbl)
            return failure("the text can't contain both ' and \"");
        const char quote = single ? '"' : '\'';
        return Pair{"keyboard.type(" + std::string(1, quote) + a.text + quote + ")", ""};
    }
    case Kind::HoldButton: {
        auto b = button();
        if (!b)
            return std::unexpected(b.error());
        return Pair{"mouse.press(" + *b + ")", "mouse.release(" + *b + ")"};
    }
    case Kind::Click:
    case Kind::DoubleClick: {
        auto b = button();
        if (!b)
            return std::unexpected(b.error());
        return Pair{"mouse.click(" + *b + (a.kind == Kind::DoubleClick ? ", 2)" : ")"), ""};
    }
    case Kind::Scroll: {
        if (a.amount < 1)
            return failure("scroll at least 1 notch");
        const std::string n = std::to_string(a.amount);
        switch (a.direction) {
        case ScrollDirection::Up: return Pair{"mouse.scroll(0, " + n + ")", ""};
        case ScrollDirection::Down: return Pair{"mouse.scroll(0, -" + n + ")", ""};
        case ScrollDirection::Left: return Pair{"mouse.scroll(-" + n + ", 0)", ""};
        case ScrollDirection::Right: return Pair{"mouse.scroll(" + n + ", 0)", ""};
        }
        break;
    }
    case Kind::HeadMouseToggle: return Pair{"headmouse.toggle()", ""};
    case Kind::HeadMouseOnWhileHeld: return Pair{"headmouse.enable()", "headmouse.disable()"};
    case Kind::HeadMousePauseWhileHeld: return Pair{"headmouse.hold()", "headmouse.release()"};
    case Kind::HeadMouseRecenter: return Pair{"headmouse.recenter()", ""};
    case Kind::HeadMouseCalibrate: return Pair{"headmouse.calibrate()", ""};
    case Kind::Custom: break;
    }
    return failure("custom commands are edited directly");
}

std::string_view simpleActionKindName(SimpleActionKind kind)
{
    for (const auto& [k, name] : kKindNames) {
        if (k == kind)
            return name;
    }
    return "custom";
}

Result<SimpleActionKind> simpleActionKindFromName(std::string_view name)
{
    for (const auto& [kind, n] : kKindNames) {
        if (n == name)
            return kind;
    }
    return failure("unknown action '" + std::string(name) + "'");
}

std::string_view scrollDirectionName(ScrollDirection direction)
{
    for (const auto& [d, name] : kDirectionNames) {
        if (d == direction)
            return name;
    }
    return "up";
}

Result<ScrollDirection> scrollDirectionFromName(std::string_view name)
{
    for (const auto& [direction, n] : kDirectionNames) {
        if (n == name)
            return direction;
    }
    return failure("unknown scroll direction '" + std::string(name) + "'");
}

const std::vector<InputChoice>& keyChoices()
{
    static const std::vector<InputChoice> choices = makeKeyChoices();
    return choices;
}

const std::vector<InputChoice>& mouseButtonChoices()
{
    static const std::vector<InputChoice> choices{
        {"BTN_LEFT", "Left"},
        {"BTN_RIGHT", "Right"},
        {"BTN_MIDDLE", "Middle"},
        {"BTN_SIDE", "Back"},
        {"BTN_EXTRA", "Forward"},
    };
    return choices;
}

} // namespace game_face

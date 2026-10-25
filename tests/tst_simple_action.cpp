// The simple binding actions: commands to actions and back.

#include "simple_action.h"

#include <QTest>

#include <string>

using namespace game_face;

namespace {

using Kind = SimpleActionKind;

SimpleAction describe(const std::string& start, const std::string& stop = {})
{
    return describeSimpleAction(start, stop);
}

std::pair<std::string, std::string> commands(const SimpleAction& action)
{
    auto result = simpleActionCommands(action);
    if (!result)
        qFatal("simpleActionCommands failed: %s", result.error().message.c_str());
    return *result;
}

} // namespace

class TestSimpleAction : public QObject {
    Q_OBJECT

private slots:
    void describesCommands()
    {
        QCOMPARE(describe("").kind, Kind::None);
        QCOMPARE(describe("  ", " ").kind, Kind::None);

        auto hold = describe("keyboard.press(KEY_A)", "keyboard.release(KEY_A)");
        QCOMPARE(hold.kind, Kind::HoldKey);
        QCOMPARE(hold.key, std::string("KEY_A"));
        // Spacing doesn't matter.
        QCOMPARE(describe(" keyboard.press( KEY_A ) ", "keyboard.release(KEY_A)").kind, Kind::HoldKey);

        QCOMPARE(describe("keyboard.tap(KEY_F5)").key, std::string("KEY_F5"));
        QCOMPARE(describe("keyboard.tap(KEY_F5)").kind, Kind::TapKey);

        auto type = describe("keyboard.type(\"it's\")");
        QCOMPARE(type.kind, Kind::TypeText);
        QCOMPARE(type.text, std::string("it's"));

        auto button = describe("mouse.press(BTN_RIGHT)", "mouse.release(BTN_RIGHT)");
        QCOMPARE(button.kind, Kind::HoldButton);
        QCOMPARE(button.button, std::string("BTN_RIGHT"));
        QCOMPARE(describe("mouse.click(BTN_LEFT)").kind, Kind::Click);
        QCOMPARE(describe("mouse.click(BTN_LEFT, 1)").kind, Kind::Click);
        QCOMPARE(describe("mouse.click(BTN_MIDDLE, 2)").kind, Kind::DoubleClick);

        auto scroll = describe("mouse.scroll(0, -3)");
        QCOMPARE(scroll.kind, Kind::Scroll);
        QCOMPARE(scroll.direction, ScrollDirection::Down);
        QCOMPARE(scroll.amount, 3);
        QCOMPARE(describe("mouse.scroll(2, 0)").direction, ScrollDirection::Right);

        QCOMPARE(describe("headmouse.toggle()").kind, Kind::HeadMouseToggle);
        QCOMPARE(describe("headmouse.enable()", "headmouse.disable()").kind, Kind::HeadMouseOnWhileHeld);
        QCOMPARE(describe("headmouse.hold()", "headmouse.release()").kind, Kind::HeadMousePauseWhileHeld);
        QCOMPARE(describe("headmouse.recenter()").kind, Kind::HeadMouseRecenter);
        QCOMPARE(describe("headmouse.calibrate()").kind, Kind::HeadMouseCalibrate);
    }

    void anythingElseIsCustom()
    {
        const std::pair<const char*, const char*> cases[] = {
            {"keyboard.press(KEY_A)", "keyboard.release(KEY_B)"},  // different keys
            {"keyboard.press(KEY_A)", ""},                         // never released
            {"", "keyboard.tap(KEY_A)"},                           // only on stop
            {"keyboard.tap(KEY_A)", "keyboard.tap(KEY_B)"},
            {"mouse.press(BTN_LEFT)", "mouse.release(BTN_RIGHT)"},
            {"mouse.click(BTN_LEFT, 3)", ""},
            {"mouse.scroll(1, 1)", ""},
            {"mouse.scroll(0, 0)", ""},
            {"mouse.move(10, 0)", ""},
            {"mouse.position = (5, 5)", ""},
            {"headmouse.toggle()", "headmouse.toggle()"},
            {"headmouse.enable()", ""},
            {"headmouse.hold()", "keyboard.tap(KEY_A)"},
            {"{f14 down}", "{f14 up}"},  // the original app's syntax
            {"keyboard.press(KEY_NOPE)", "keyboard.release(KEY_NOPE)"},
        };
        for (const auto& [start, stop] : cases)
            QVERIFY2(describe(start, stop).kind == Kind::Custom, start);
    }

    void makesCommands()
    {
        using Pair = std::pair<std::string, std::string>;
        SimpleAction a;
        QCOMPARE(commands(a), Pair());

        a.kind = Kind::HoldKey;
        a.key = "KEY_LEFTSHIFT";
        QCOMPARE(commands(a), Pair("keyboard.press(KEY_LEFTSHIFT)", "keyboard.release(KEY_LEFTSHIFT)"));
        a.kind = Kind::TapKey;
        QCOMPARE(commands(a), Pair("keyboard.tap(KEY_LEFTSHIFT)", ""));

        a.kind = Kind::TypeText;
        a.text = "hello";
        QCOMPARE(commands(a), Pair("keyboard.type('hello')", ""));
        a.text = "it's";
        QCOMPARE(commands(a), Pair("keyboard.type(\"it's\")", ""));
        a.text = "it's \"quoted\"";
        QVERIFY(!simpleActionCommands(a));

        a.kind = Kind::DoubleClick;
        a.button = "BTN_EXTRA";
        QCOMPARE(commands(a), Pair("mouse.click(BTN_EXTRA, 2)", ""));

        a.kind = Kind::Scroll;
        a.direction = ScrollDirection::Left;
        a.amount = 4;
        QCOMPARE(commands(a), Pair("mouse.scroll(-4, 0)", ""));
        a.amount = 0;
        QVERIFY(!simpleActionCommands(a));

        a.kind = Kind::HeadMousePauseWhileHeld;
        QCOMPARE(commands(a), Pair("headmouse.hold()", "headmouse.release()"));

        a.kind = Kind::HoldKey;
        a.key = "KEY_NOPE";
        QVERIFY(!simpleActionCommands(a));
        a.kind = Kind::Custom;
        QVERIFY(!simpleActionCommands(a));
    }

    // Every action survives the trip through its commands.
    void roundTrips()
    {
        for (int k = 0; k <= static_cast<int>(Kind::HeadMouseCalibrate); ++k) {
            for (auto direction : {ScrollDirection::Up, ScrollDirection::Down, ScrollDirection::Left,
                                   ScrollDirection::Right}) {
                SimpleAction a;
                a.kind = static_cast<Kind>(k);
                a.key = "KEY_KP7";
                a.button = "BTN_SIDE";
                a.direction = direction;
                a.amount = 2;
                a.text = "abc";
                auto [start, stop] = commands(a);
                const SimpleAction back = describeSimpleAction(start, stop);
                QCOMPARE(back.kind, a.kind);
                // Only the fields the kind uses come back.
                if (a.kind == Kind::HoldKey || a.kind == Kind::TapKey)
                    QCOMPARE(back.key, a.key);
                if (a.kind == Kind::HoldButton || a.kind == Kind::Click || a.kind == Kind::DoubleClick)
                    QCOMPARE(back.button, a.button);
                if (a.kind == Kind::Scroll) {
                    QCOMPARE(back.direction, a.direction);
                    QCOMPARE(back.amount, a.amount);
                }
                if (a.kind == Kind::TypeText)
                    QCOMPARE(back.text, a.text);
            }
        }
    }

    void names()
    {
        for (int k = 0; k <= static_cast<int>(Kind::Custom); ++k) {
            const auto kind = static_cast<Kind>(k);
            QCOMPARE(simpleActionKindFromName(simpleActionKindName(kind)).value(), kind);
        }
        QVERIFY(!simpleActionKindFromName("holdkey"));
        QCOMPARE(scrollDirectionFromName("left").value(), ScrollDirection::Left);
        QVERIFY(!scrollDirectionFromName("sideways"));
    }

    void choices()
    {
        const auto& keys = keyChoices();
        QCOMPARE(keys.front().name, std::string("KEY_A"));
        QCOMPARE(keys.front().label, std::string("A"));
        // Letters, digits, then the common keys.
        QCOMPARE(keys[36].name, std::string("KEY_SPACE"));
        QCOMPARE(keys[36].label, std::string("Space"));
        // Each key once, and each one usable.
        for (std::size_t i = 0; i < keys.size(); ++i) {
            SimpleAction a;
            a.kind = Kind::TapKey;
            a.key = keys[i].name;
            QVERIFY2(simpleActionCommands(a).has_value(), keys[i].name.c_str());
            QVERIFY2(!keys[i].label.empty(), keys[i].name.c_str());
            for (std::size_t j = i + 1; j < keys.size(); ++j)
                QVERIFY2(keys[i].name != keys[j].name, keys[i].name.c_str());
        }
        for (const auto& button : mouseButtonChoices()) {
            SimpleAction a;
            a.kind = Kind::Click;
            a.button = button.name;
            QVERIFY2(simpleActionCommands(a).has_value(), button.name.c_str());
        }
    }
};

QTEST_APPLESS_MAIN(TestSimpleAction)

#include "tst_simple_action.moc"

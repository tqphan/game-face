#include <game_face/core/blendshapes.h>
#include <game_face/core/occlusion.h>
#include <game_face/core/signals.h>

#include <QTest>

#include <cmath>
#include <limits>

using namespace game_face;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

std::size_t bs(std::string_view name)
{
    return *blendshapeIndex(name);
}

std::size_t reg(FaceRegion r)
{
    return static_cast<std::size_t>(r);
}

RegionFlags only(std::initializer_list<FaceRegion> regions)
{
    RegionFlags f{};
    for (FaceRegion r : regions)
        f[reg(r)] = true;
    return f;
}

RegionValues all(double v)
{
    RegionValues out;
    out.fill(v);
    return out;
}

} // namespace

class TestOcclusion : public QObject {
    Q_OBJECT

private slots:
    void regionNames()
    {
        QCOMPARE(faceRegionName(FaceRegion::BrowRight), std::string_view("brow.right"));
        QCOMPARE(faceRegionName(FaceRegion::Mouth), std::string_view("mouth"));
        for (std::size_t r = 0; r < kFaceRegionCount; ++r)
            QVERIFY(faceRegionShape(static_cast<FaceRegion>(r)).outline.size() >= 10);
    }

    void blendshapeRegionsBySide()
    {
        QCOMPARE(blendshapeRegions(bs("browDownLeft")), only({FaceRegion::BrowLeft}));
        QCOMPARE(blendshapeRegions(bs("browOuterUpRight")), only({FaceRegion::BrowRight}));
        QCOMPARE(blendshapeRegions(bs("browInnerUp")), only({FaceRegion::BrowLeft, FaceRegion::BrowRight}));
        QCOMPARE(blendshapeRegions(bs("eyeBlinkLeft")), only({FaceRegion::EyeLeft}));
        QCOMPARE(blendshapeRegions(bs("eyeLookUpRight")), only({FaceRegion::EyeRight}));
        QCOMPARE(blendshapeRegions(bs("cheekSquintLeft")), only({FaceRegion::EyeLeft}));
        QCOMPARE(blendshapeRegions(bs("jawOpen")), only({FaceRegion::Mouth}));
        QCOMPARE(blendshapeRegions(bs("mouthSmileRight")), only({FaceRegion::Mouth}));
        QCOMPARE(blendshapeRegions(bs("cheekPuff")), only({FaceRegion::Mouth}));
        QCOMPARE(blendshapeRegions(bs("noseSneerLeft")), only({FaceRegion::Mouth}));
        QCOMPARE(blendshapeRegions(bs("_neutral")), RegionFlags{});
        QCOMPARE(blendshapeRegions(9999), RegionFlags{});
    }

    void everyBlendshapeButNeutralHasARegion()
    {
        for (std::size_t i = 1; i < kBlendshapeNames.size(); ++i) {
            const RegionFlags f = blendshapeRegions(i);
            QVERIFY2(std::any_of(f.begin(), f.end(), [](bool b) { return b; }),
                     std::string(kBlendshapeNames[i]).c_str());
        }
    }

    void zeroing()
    {
        SignalValues v;
        v.fill(50);
        zeroCoveredBlendshapes(v, only({FaceRegion::BrowLeft}));
        QCOMPARE(v[bs("browDownLeft")], 0.0);
        QCOMPARE(v[bs("browInnerUp")], 0.0);  // read from both brows
        QCOMPARE(v[bs("browDownRight")], 50.0);
        QCOMPARE(v[bs("jawOpen")], 50.0);
        QCOMPARE(v[bs("_neutral")], 50.0);
        // Head signals are untouched.
        for (std::size_t i = kHeadSignalOffset; i < kSignalCount; ++i)
            QCOMPARE(v[i], 50.0);

        v.fill(50);
        zeroCoveredBlendshapes(v, only({FaceRegion::Mouth}));
        QCOMPARE(v[bs("mouthSmileLeft")], 0.0);
        QCOMPARE(v[bs("jawOpen")], 0.0);
        QCOMPARE(v[bs("eyeBlinkLeft")], 50.0);

        v.fill(50);
        zeroCoveredBlendshapes(v, RegionFlags{});
        QCOMPARE(v[bs("mouthSmileLeft")], 50.0);
    }

    void gateFirstFrameIsJudged()
    {
        OcclusionGate gate;
        QVERIFY(gate.wantsJudgement(all(kNaN), 0, false));
        QVERIFY(!gate.wantsJudgement(all(kNaN), 0, true));  // one at a time
    }

    void gateTriggersOnChangeAndHeartbeat()
    {
        OcclusionGate gate;
        gate.judgementStarted(0);
        QVERIFY(!gate.wantsJudgement(all(0.9), 500, false));  // unchanged
        RegionValues changed = all(0.9);
        changed[reg(FaceRegion::Mouth)] = 0.3;
        QVERIFY(!gate.wantsJudgement(changed, 100, false));  // too soon
        QVERIFY(gate.wantsJudgement(changed, 250, false));
        QVERIFY(gate.wantsJudgement(all(0.9), 1000, false));  // heartbeat
        QVERIFY(!gate.wantsJudgement(all(kNaN), 500, false));  // unknown isn't a change
    }

    void gateHysteresis()
    {
        OcclusionGate gate;
        RegionValues s = all(0.9);
        gate.applyJudgement(s);
        QCOMPARE(gate.covered(), RegionFlags{});

        s[reg(FaceRegion::Mouth)] = 0.80;  // above the mouth's 0.78: still visible
        gate.applyJudgement(s);
        QVERIFY(!gate.covered()[reg(FaceRegion::Mouth)]);
        s[reg(FaceRegion::Mouth)] = 0.70;
        gate.applyJudgement(s);
        QVERIFY(gate.covered()[reg(FaceRegion::Mouth)]);
        s[reg(FaceRegion::Mouth)] = 0.80;  // between enter and leave: stays covered
        gate.applyJudgement(s);
        QVERIFY(gate.covered()[reg(FaceRegion::Mouth)]);
        s[reg(FaceRegion::Mouth)] = 0.90;
        gate.applyJudgement(s);
        QVERIFY(!gate.covered()[reg(FaceRegion::Mouth)]);

        s[reg(FaceRegion::BrowLeft)] = 0.1;
        gate.applyJudgement(s);
        QCOMPARE(gate.covered(), only({FaceRegion::BrowLeft}));
        s[reg(FaceRegion::BrowLeft)] = kNaN;  // no verdict: unchanged
        gate.applyJudgement(s);
        QCOMPARE(gate.covered(), only({FaceRegion::BrowLeft}));

        gate.reset();
        QCOMPARE(gate.covered(), RegionFlags{});
        QVERIFY(gate.wantsJudgement(all(0.9), 0, false));
    }
};

QTEST_GUILESS_MAIN(TestOcclusion)
#include "tst_occlusion.moc"

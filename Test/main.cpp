// main.cpp — OGS-TS C++ serializer conformance test.
// Rebuilds the standard's golden vectors from their manifest inputs
// (canonical OGS encoding) and byte-compares against
// conformance/vectors/*.hex, then checks the UE→standard frame conversion
// and the pose→body-dynamics deriver. Exit code 0 = all pass.
//
// Build & run (no engine required):
//   cmake -B build && cmake --build build && ./build/ogs_conformance <corpusDir>
// <corpusDir> defaults to ../../OGS-Telemetry-Standard/conformance
#include "OgsTelemetry/OgsTelemetryWire.h"
#include "OgsTelemetry/OgsTelemetryFrame.h"
#include <limits>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

using namespace ogs::telemetry;

static int g_fail = 0, g_pass = 0;

static void Check(const char* name, bool ok, const char* detail = "")
{
    ok ? g_pass++ : g_fail++;
    std::printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name,
                ok || !*detail ? "" : " — ", detail);
}

static std::vector<uint8_t> HexToBytes(const std::filesystem::path& p)
{
    std::ifstream f(p);
    std::stringstream ss; ss << f.rdbuf();
    std::string hex = ss.str(), out;
    for (char c : hex)
        if (c != '\n' && c != '\r' && c != ' ') out += c;
    std::vector<uint8_t> bytes;
    for (size_t i = 0; i + 1 < out.size(); i += 2)
        bytes.push_back((uint8_t)std::strtol(out.substr(i, 2).c_str(), nullptr, 16));
    return bytes;
}

static uint64_t FirstObjectData(const std::vector<uint8_t>& datagram)
{
    const size_t words = 16, objectsSlot = 2;
    auto word = [&](size_t i) {
        uint64_t v = 0;
        for (int k = 7; k >= 0; k--) v = (v << 8) | datagram.at(words + i * 8 + k);
        return v;
    };
    auto target = [&](size_t at) { return at + 1 + ((int32_t)(uint32_t)word(at) >> 2); };
    const size_t root = target(0);
    const size_t rootData = (word(0) >> 32) & 0xFFFF;
    const size_t tag = target(root + rootData + objectsSlot);
    return ((word(tag) >> 32) & 0xFFFF) ? word(tag + 1) : 0;
}

// the corpus's discovery environment (manifest inputs), not the defaults
static Environment CorpusEnvironment()
{
    Environment e;
    e.HasAtmosphere = true;
    e.AirDensity = 1.25f; e.Temperature = 20; e.Pressure = 1; e.Gravity = 9.5f;
    e.Medium = 2; // asphalt
    return e;
}

static void CheckVector(const std::filesystem::path& dir, const char* id,
                        FrameType type, const std::vector<uint8_t>& built)
{
    auto want = HexToBytes(dir / "vectors" / (std::string(id) + ".hex"));
    bool ok = built == want;
    Check((std::string("corpus: ") + id + " bytes").c_str(), ok);
    if (!ok && built.size() != want.size())
    {
        char d[64]; std::snprintf(d, sizeof d, "size %zu vs %zu",
                                  built.size(), want.size());
        Check((std::string("corpus: ") + id + " size").c_str(), false, d);
    }
}

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    fs::path corpus = argc > 1 ? argv[1]
        : fs::path("..") / ".." / "OGS-Telemetry-Standard" / "conformance";
    WireBuilder b;

    { // discovery-minimal
        ObjectDecl obj; obj.Name = "obj"; obj.RefPointName = "";
        BuildDiscovery(b, 1, 1730000000000000LL, "conformance",
                       CorpusEnvironment(), { obj });
        CheckVector(corpus, "discovery-minimal", FrameType::Discovery,
                    b.Wrap(FrameType::Discovery));
    }
    { // discovery-channels
        ObjectDecl obj; obj.Name = "demo_car"; obj.RefPointName = "";
        obj.TypeLabel = "conformance car";
        obj.Channels = {
            { "engine.rpm", "rpm", "Engine revolutions per minute", 0, 9000, true, -1,
              schema::ChannelType::Number },
            { "vehicle.speed", "m/s", "", 0, 30, true, -1, schema::ChannelType::Number },
            { "lights.headlights", "", "", 0, 0, false, -1, schema::ChannelType::Boolean },
        };
        BuildDiscovery(b, 1, 1730000000000000LL, "conformance",
                       CorpusEnvironment(), { obj });
        CheckVector(corpus, "discovery-channels", FrameType::Discovery,
                    b.Wrap(FrameType::Discovery));
    }
    { // motion-pose
        MotionObjectInput o; o.Name = "obj";
        o.Position = { 1.5f, 0.25f, -3.75f };
        o.Orientation = { 0, 0, 0, 1 };
        BuildMotion(b, 1.25, { o });
        CheckVector(corpus, "motion-pose", FrameType::Motion,
                    b.Wrap(FrameType::Motion));
    }
    { // motion-channels
        MotionObjectInput o; o.Name = "demo_car";
        o.Position = { -2, 0.5f, 3 };
        o.Orientation = { 0, 1, 0, 0 };
        o.Channels = { { 0, 3250.5 }, { 1, 8.0 }, { 2, 0, true, true } };
        BuildMotion(b, 2.5, { o });
        CheckVector(corpus, "motion-channels", FrameType::Motion,
                    b.Wrap(FrameType::Motion));
    }
    { // motion-multi
        MotionObjectInput a; a.Name = "player_car";
        a.Position = { 1, 0, 0 }; a.Orientation = { 0, 0, 0, 1 };
        MotionObjectInput c; c.Name = "wingman";
        c.Position = { -1, 0.5f, 2.5f }; c.Orientation = { 0, 1, 0, 0 };
        BuildMotion(b, 3.75, { a, c });
        CheckVector(corpus, "motion-multi", FrameType::Motion,
                    b.Wrap(FrameType::Motion));
    }
    { // motion-bodydynamics
        MotionObjectInput o; o.Name = "obj";
        o.Position = { 0.5f, 1.25f, -2.5f };
        o.Orientation = { 0, 0.5f, 0, 0.875f };
        o.HasBodyDynamics = true;
        o.SpecificForce = { 0.25f, 9.5f, -1.5f };
        o.AngularVelocity = { -0.125f, 0.375f, 0.75f };
        BuildMotion(b, 4.5, { o });
        CheckVector(corpus, "motion-bodydynamics", FrameType::Motion,
                    b.Wrap(FrameType::Motion));
    }
    { // event-impact
        EventInput e; e.Id = 7; e.Name = "body.impact";
        e.Intensity = 0.75f; e.Duration = 0.25f;
        e.Direction = { -1, 0, 0 }; e.HasDirection = true;
        BuildEventFrame(b, 0.125, { e });
        CheckVector(corpus, "event-impact", FrameType::Event,
                    b.Wrap(FrameType::Event));
    }
    { // discovery-gravity-vector
        ObjectDecl obj; obj.Name = "obj"; obj.RefPointName = "";
        obj.Type = 4; // spacecraft
        Environment env = CorpusEnvironment();
        env.Medium = 10; // vacuum
        env.SetGravity({ 3, -4, 0 }); // tilted: vector + magnitude 5 (C-12)
        Check("gravity: tilted vector declares its magnitude",
              env.HasGravityVector && env.Gravity == 5.0f);
        BuildDiscovery(b, 1, 1730000000000000LL, "conformance", env, { obj });
        CheckVector(corpus, "discovery-gravity-vector", FrameType::Discovery,
                    b.Wrap(FrameType::Discovery));
    }
    { // motion-local-gravity
        MotionObjectInput o; o.Name = "obj";
        o.Position = { 12, 0.5f, -4 }; o.Orientation = { 0, 0, 0, 1 };
        o.HasBodyDynamics = true; o.SpecificForce = { 2, 0, 0 };
        o.HasLocalGravity = true; o.LocalGravity = { -2, 0, 0 };
        BuildMotion(b, 5.25, { o });
        CheckVector(corpus, "motion-local-gravity", FrameType::Motion,
                    b.Wrap(FrameType::Motion));
    }
    { // motion-local-gravity-zero
        MotionObjectInput o; o.Name = "obj";
        o.Position = { 1, 2, 3 }; o.Orientation = { 0, 0, 0, 1 };
        o.HasLocalGravity = true; // weightless: selected zero vector
        BuildMotion(b, 6.5, { o });
        CheckVector(corpus, "motion-local-gravity-zero", FrameType::Motion,
                    b.Wrap(FrameType::Motion));
    }
    { // discovery-paged-p0 / -p1: one set in two pages of generation 3
        ObjectDecl p0; p0.Name = "demo_car"; p0.RefPointName = "";
        p0.TypeLabel = "conformance car";
        p0.Channels = { { "engine.rpm", "rpm", "", 0, 0, false, -1, schema::ChannelType::Number } };
        BuildDiscovery(b, 1, 1730000000000000LL, "conformance",
                       CorpusEnvironment(), { p0 }, 3, 0, 2);
        CheckVector(corpus, "discovery-paged-p0", FrameType::Discovery,
                    b.Wrap(FrameType::Discovery));

        ObjectDecl p1; p1.Name = "demo_car"; p1.NameOnly = true;
        p1.Channels = { { "session.track", "", "", 0, 0, false, 1, schema::ChannelType::Text },
                        { "vehicle.speed", "m/s", "", 0, 0, false, 2, schema::ChannelType::Number } };
        SessionValue track; track.Id = 1;
        track.Type = SessionValue::Kind::Text; track.Text = "Test Ring";
        p1.Values = { track };
        BuildDiscovery(b, 1, 1730000000000000LL, "conformance",
                       CorpusEnvironment(), { p1 }, 3, 1, 2);
        CheckVector(corpus, "discovery-paged-p1", FrameType::Discovery,
                    b.Wrap(FrameType::Discovery));
    }
    { // discovery-identity: sender instance for session pickers
        ObjectDecl obj; obj.Name = "obj"; obj.RefPointName = "";
        obj.Type = 2; // aircraft
        Environment noAir = CorpusEnvironment();
        noAir.HasAtmosphere = false; // a game without an atmosphere model
        BuildDiscovery(b, 1, 1730000000000000LL, "conformance",
                       noAir, { obj }, 0, 0, 0, Instance{ "Rig 2", "sim-pc", 60 });
        CheckVector(corpus, "discovery-identity", FrameType::Discovery,
                    b.Wrap(FrameType::Discovery));
    }
    { // motion-wheel: per-field optionality — torque measured, brake pressure absent
        schema::MotionFrame m;
        m.SetTimestamp(8.25);
        schema::MotionObject& mo = m.AddObjects();
        mo.SetName("obj");
        SetVec3(mo.Position(), { 2, 0.5f, 1 });
        mo.Orientation().SetW(1);
        schema::DrivePoint& dp = mo.AddDrivePoints();
        dp.SetId(0);
        schema::WheelState& w = dp.InitWheel();
        w.SetContact(schema::ContactMedium::Asphalt);
        w.Rpm().SetValue(1200); w.Slip().SetValue(0.0625f);
        w.Compression().SetValue(0.03125f); w.Torque().SetValue(850);
        b.W = wire::Encode(m);
        CheckVector(corpus, "motion-wheel", FrameType::Motion, b.Wrap(FrameType::Motion));
    }
    { // motion-kinematics: world-space velocity and acceleration
        schema::MotionFrame m;
        m.SetTimestamp(9.5);
        schema::MotionObject& mo = m.AddObjects();
        mo.SetName("obj");
        SetVec3(mo.Position(), { 1, 0.5f, -2 });
        mo.Orientation().SetW(1);
        schema::Kinematics& k = mo.InitKinematics();
        SetVec3(k.Velocity(), { 0.5f, -0.25f, 12 });
        SetVec3(k.Acceleration(), { 0.125f, 0, 2.5f });
        b.W = wire::Encode(m);
        CheckVector(corpus, "motion-kinematics", FrameType::Motion, b.Wrap(FrameType::Motion));
    }
    { // discovery-drivepoints: every descriptor variant, an untyped channel
        schema::DiscoveryFrame d;
        d.SetSchemaVersion(1);
        d.SetGameName("conformance");
        d.SetSessionStartUnixUs(1730000000000000LL);
        schema::Environment& e = d.Environment();
        e.SetGravity(9.5f);
        e.SetMedium(schema::ContactMedium::Asphalt);
        schema::Atmosphere& air = e.Atmosphere().InitKnown();
        air.SetAirDensity(1.25f); air.SetTemperature(20); air.SetPressure(1);
        schema::ObjectDescriptor& od = d.AddObjects();
        od.SetName("obj");
        od.SetType(schema::ObjectType::Vehicle);
        od.SetPrimary(true);
        schema::DrivePointDescriptor& wheel = od.AddDrivePoints();
        wheel.SetId(0); wheel.SetName("wheel_fl");
        SetVec3(wheel.Offset(), { -0.75f, -0.25f, 1.5f });
        schema::WheelSpec& ws = wheel.InitWheel();
        ws.SetRadius(0.3125f); ws.SetDriven(true); ws.SetSteered(true);
        schema::SuspensionSpec& susp = ws.InitSuspension();
        susp.Travel().SetMin(-0.0625); susp.Travel().SetMax(0.125);
        susp.SetStiffness(65000); susp.SetDamping(5000);
        schema::DrivePointDescriptor& prop = od.AddDrivePoints();
        prop.SetId(1); prop.SetName("prop");
        SetVec3(prop.Offset(), { 0, 0, 2 });
        schema::PropellerSpec& ps = prop.InitPropeller();
        ps.SetDiameter(1.875f); ps.SetBlades(3);
        schema::DrivePointDescriptor& jet = od.AddDrivePoints();
        jet.SetId(2); jet.SetName("jet");
        SetVec3(jet.Offset(), { 0, 0, -3 });
        jet.SetJet();
        schema::DrivePointDescriptor& fan = od.AddDrivePoints();
        fan.SetId(3); fan.SetName("fan");
        SetVec3(fan.Offset(), { 0, 1, 0 });
        fan.InitGeneric().SetRatedForce(1500);
        schema::ChannelDescriptor& cd = od.AddChannels();
        cd.SetId(0); cd.SetName("mod.value");
        b.W = wire::Encode(d);
        CheckVector(corpus, "discovery-drivepoints", FrameType::Discovery, b.Wrap(FrameType::Discovery));
    }
    { // motion-drivepoints: every state kind, a wheel measuring everything
        schema::MotionFrame m;
        m.SetTimestamp(10.25);
        schema::MotionObject& mo = m.AddObjects();
        mo.SetName("obj");
        SetVec3(mo.Position(), { 3, 0, 0 });
        mo.Orientation().SetW(1);
        schema::DrivePoint& wp = mo.AddDrivePoints();
        wp.SetId(0);
        schema::WheelState& w = wp.InitWheel();
        w.SetContact(schema::ContactMedium::Gravel);
        w.Rpm().SetValue(900); w.Slip().SetValue(0.125f); w.Compression().SetValue(0.0625f);
        w.SteerAngle().SetValue(0.25f); w.LoadForce().SetValue(4200);
        w.DamperVelocity().SetValue(-0.5f); w.Torque().SetValue(300);
        w.BrakePressure().SetValue(250000);
        schema::TyreState& tyre = w.InitTyre();
        tyre.SetPressure(180000); tyre.SetTemperature(85); tyre.SetWear(0.875f);
        schema::DrivePoint& pp = mo.AddDrivePoints();
        pp.SetId(1);
        schema::PropellerState& p = pp.InitPropeller();
        p.SetRpm(2400);
        schema::PropellerExtended& pe = p.InitExtended();
        pe.SetPitch(0.375f); pe.SetThrust(2000);
        schema::DrivePoint& jp = mo.AddDrivePoints();
        jp.SetId(2);
        schema::JetState& j = jp.InitJet();
        j.SetThrottle(0.75f); j.SetThrust(40000);
        schema::DrivePoint& gp = mo.AddDrivePoints();
        gp.SetId(3);
        schema::GenericState& g = gp.InitGeneric();
        g.SetEngaged(true);
        SetVec3(g.InitForce(), { 0, 750, 0 });
        b.W = wire::Encode(m);
        CheckVector(corpus, "motion-drivepoints", FrameType::Motion, b.Wrap(FrameType::Motion));
    }
    { // motion-texts: a TextValue beside a number
        schema::MotionFrame m;
        m.SetTimestamp(11.5);
        schema::MotionObject& mo = m.AddObjects();
        mo.SetName("demo_car");
        SetVec3(mo.Position(), { 1, 0, 0 });
        mo.Orientation().SetW(1);
        schema::ChannelValue& cv = mo.AddChannels();
        cv.SetId(2); cv.SetNumber(12.5f);
        schema::TextValue& tv = mo.AddTexts();
        tv.SetId(1); tv.SetText("Pit lane");
        b.W = wire::Encode(m);
        CheckVector(corpus, "motion-texts", FrameType::Motion, b.Wrap(FrameType::Motion));
    }
    { // motion-parts-p0 / -p1: one tick of generation 3 in two parts
        MotionObjectInput p0; p0.Name = "demo_car";
        p0.Position = { 4, 0.5f, -1 }; p0.Orientation = { 0, 0, 0, 1 };
        p0.Channels = { { 0, 4100.0 } };
        BuildMotion(b, 7.75, { p0 }, 3, 0, 2);
        CheckVector(corpus, "motion-parts-p0", FrameType::Motion,
                    b.Wrap(FrameType::Motion));

        MotionObjectInput p1; p1.Name = "demo_car"; p1.ChannelsOnly = true;
        p1.Channels = { { 2, 12.5 } };
        BuildMotion(b, 7.75, { p1 }, 3, 1, 2);
        CheckVector(corpus, "motion-parts-p1", FrameType::Motion,
                    b.Wrap(FrameType::Motion));
    }
    { // datagram budget: a 300-channel set pages, every page within budget
        ObjectDecl big; big.Name = "sim_car"; big.TypeLabel = "Paging test car";
        for (int i = 0; i < 300; i++)
            big.Channels.push_back({ "sim.channel" + std::to_string(i), "m/s",
                                     "Simulator channel with a realistic description",
                                     0, 0, false });
        SessionValue label; label.Type = SessionValue::Kind::Text; label.Text = "label";
        big.Values = { label };
        auto pages = PaginateDiscovery(1, 42, "paging-test", Environment{}, { big }, 4);
        bool within = true;
        for (const auto& d : pages) within = within && d.size() <= kDatagramBudget;
        Check("budget: 300-channel discovery pages", pages.size() > 10);
        Check("budget: every discovery page within 1,400 bytes", within);

        ObjectDecl small; small.Name = "obj";
        small.Channels = { { "engine.rpm", "rpm", "", 0, 0, false } };
        auto one = PaginateDiscovery(1, 42, "paging-test", Environment{}, { small }, 0);
        Check("budget: a small set stays one unpaged frame", one.size() == 1);

        auto plan = PlanMotionParts(500, "sim_car");
        size_t total = 0;
        bool partsWithin = true;
        for (size_t p = 0; p < plan.size(); p++)
        {
            total += plan[p].second;
            MotionObjectInput o; o.Name = "sim_car"; o.ChannelsOnly = p > 0;
            o.HasBodyDynamics = p == 0; o.HasLocalGravity = p == 0;
            for (size_t i = 0; i < plan[p].second; i++)
                o.Channels.push_back({ 0xFFFF, 3.4e38 });
            BuildMotion(b, 1e300, { o }, 0xFFFFFFFFu, (uint16_t)p, (uint16_t)plan.size());
            partsWithin = partsWithin && b.Wrap(FrameType::Motion).size() <= kDatagramBudget;
        }
        Check("budget: 500 values split into parts", plan.size() > 1 && total == 500);
        Check("budget: every motion part within 1,400 bytes", partsWithin);
    }
    {
        const uint64_t orientationBit = 1ull << 17, positionBit = 1ull << 18;
        ObjectDecl flagged; flagged.Name = "sim_car";
        flagged.OrientationUnmeasured = true; flagged.PositionUnmeasured = true;
        for (int channels : { 1, 300 })
        {
            flagged.Channels.assign(channels, { "sim.channel", "m/s", "A channel description", 0, 0, false });
            auto pages = PaginateDiscovery(1, 42, "paging-test", Environment{}, { flagged }, 2);
            const uint64_t data = FirstObjectData(pages.front());
            Check(channels == 1 ? "unmeasured pose: both flags in an unpaged frame"
                                : "unmeasured pose: both flags on the first of several pages",
                  (data & orientationBit) && (data & positionBit));
        }
        ObjectDecl measured; measured.Name = "sim_car";
        auto pages = PaginateDiscovery(1, 42, "paging-test", Environment{}, { measured }, 0);
        Check("unmeasured pose: flags clear by default",
              !(FirstObjectData(pages.front()) & (orientationBit | positionBit)));
    }
    { // straight-down gravity stays the scalar form
        Environment env;
        env.SetGravity({ 0, -1.62f, 0 });
        Check("gravity: straight down rides as the scalar alone",
              !env.HasGravityVector && env.Gravity == 1.62f);
    }

    // ---- UE frame conversion ----
    {
        Vec3 s = ToStandard(Vec3{ 1, 2, 3 }); // ue X-fwd Y-right Z-up
        Check("frame: permutation (x,y,z)->(y,z,x)",
              s.X == 2 && s.Y == 3 && s.Z == 1);

        Quat id = ToStandard({ 0, 0, 0, 1 });
        Check("frame: identity stays identity",
              id.X == 0 && id.Y == 0 && id.Z == 0 && (id.W == 1 || id.W == -1));

        // UE yaw about Z-up by +90°: q = (0,0,sin45,cos45); forward X -> Y.
        // Standard must rotate Z-forward toward X-right by the same sense.
        float s45 = 0.70710678118f;
        Quat yawStd = ToStandard({ 0, 0, s45, s45 });
        Vec3 fwd = Rotate(yawStd, { 0, 0, 1 }); // standard forward
        Check("frame: UE yaw maps to standard yaw (forward -> right)",
              fwd.X > 0.999f && std::abs(fwd.Y) < 1e-6f && std::abs(fwd.Z) < 1e-6f);

        float n = std::sqrt(yawStd.X * yawStd.X + yawStd.Y * yawStd.Y
                          + yawStd.Z * yawStd.Z + yawStd.W * yawStd.W);
        Check("frame: quaternion norm preserved", std::abs(n - 1) < 1e-6);
    }

    // ---- pose → body-dynamics derivation (mirrors the dotnet tests) ----
    {
        const float g = BodyDynamicsDeriver::Gravity;
        const double dt = 1.0 / 60.0;

        { // rest: gravity reaction +1 g on heave (accelerometer-style),
          // zero rates — also the value after any reset
            BodyDynamicsDeriver d;
            d.Sample(dt, { 5, 0, 5 }, { 0, 0, 0, 1 });
            Check("deriver: rest reads +1 g heave (accelerometer-style)",
                  std::abs(d.SpecificForce.Y - g) < 1e-3f &&
                  std::abs(d.SpecificForce.X) < 1e-3f &&
                  std::abs(d.SpecificForce.Z) < 1e-3f);
            Check("deriver: rest rates zero",
                  std::abs(d.AngularVelocity.X) + std::abs(d.AngularVelocity.Y)
                + std::abs(d.AngularVelocity.Z) < 1e-6f);
        }
        { // nose-up rest (stored −x quarter-turn): body forward points
          // world-up, so gravity reaction reads on +surge
            BodyDynamicsDeriver d;
            Quat q{ -0.70710678118f, 0, 0, 0.70710678118f };
            d.Sample(dt, { 0, 0, 0 }, q);
            Check("deriver: nose-up rest reads +1 g surge",
                  std::abs(d.SpecificForce.Z - g) < 1e-3f &&
                  std::abs(d.SpecificForce.Y) < 1e-3f);
        }
        { // yaw sweep (stored +y): positive C-4 yaw rate (nose-right)
            BodyDynamicsDeriver d;
            const double w = 1.5;
            for (int i = 0; i < 60; i++)
            {
                double t = i * dt;
                Quat q{ 0, (float)std::sin(w * t / 2), 0,
                        (float)std::cos(w * t / 2) };
                d.Sample(dt, { 0, 0, 0 }, q);
            }
            Check("deriver: yaw sweep -> +w on y (C-4 nose-right)",
                  std::abs(d.AngularVelocity.Y - w) < 1e-3 &&
                  std::abs(d.AngularVelocity.X) < 1e-3 &&
                  std::abs(d.AngularVelocity.Z) < 1e-3);
        }
        { // pitch sweep (stored +x tilts the nose DOWN): the C-4 pitch
          // rate equals the euler-rate, i.e. NEGATIVE the sweep rate —
          // pins the (−x, +y, −z) component map
            BodyDynamicsDeriver d;
            const double w = 0.8;
            for (int i = 0; i < 60; i++)
            {
                double t = i * dt;
                Quat q{ (float)std::sin(w * t / 2), 0, 0,
                        (float)std::cos(w * t / 2) };
                d.Sample(dt, { 0, 0, 0 }, q);
            }
            Check("deriver: pitch sweep -> −w on x (euler-rate sense)",
                  std::abs(d.AngularVelocity.X + w) < 1e-3 &&
                  std::abs(d.AngularVelocity.Y) < 1e-3);
        }
        { // roll sweep (stored +z rolls left-side-down): negative C-4 rate
            BodyDynamicsDeriver d;
            const double w = 1.1;
            for (int i = 0; i < 60; i++)
            {
                double t = i * dt;
                Quat q{ 0, 0, (float)std::sin(w * t / 2),
                        (float)std::cos(w * t / 2) };
                d.Sample(dt, { 0, 0, 0 }, q);
            }
            Check("deriver: roll sweep -> −w on z (euler-rate sense)",
                  std::abs(d.AngularVelocity.Z + w) < 1e-3);
        }
        { // engine-measured velocity beats stale position: accelerating
          // engine feed (UEVR GetVelocity path) drives surge
            BodyDynamicsDeriver d;
            double v = 0;
            for (int i = 0; i < 90; i++)
            {
                v += 2.0 * dt;
                d.Sample(dt, { 0, 0, 0 }, { 0, 0, 0, 1 }, true,
                         { 0, 0, (float)v });
            }
            Check("deriver: engine velocity drives +2 m/s² surge",
                  std::abs(d.SpecificForce.Z - 2.0f) < 0.1f &&
                  std::abs(d.SpecificForce.Y - g) < 0.1f);
        }
        { // teleport resets to static values instead of spiking; engine
          // velocity supplied throughout, so the move it cannot explain
          // is a teleport immediately (single-strike path)
            BodyDynamicsDeriver d;
            for (int i = 0; i < 30; i++)
                d.Sample(dt, { 0, 0, (float)(i * dt) }, { 0, 0, 0, 1 },
                         true, { 0, 0, 1 });
            d.Sample(dt, { 10, 0, 10 }, { 0, 0, 0, 1 }, true, { 0, 0, 1 });
            Check("deriver: teleport resets (gravity only, zero rates)",
                  std::abs(d.SpecificForce.Y - g) < 1e-3f &&
                  std::abs(d.SpecificForce.Z) < 1e-3f &&
                  std::abs(d.AngularVelocity.Y) < 1e-6f);
        }
        { // flight/space sims: 300 m/s cruise + 15 m/s^2 sustained thrust,
          // engine velocity supplied. The old fixed 2.5 m/sample cap
          // (=125 m/s) reset the estimator every tick, freezing specific
          // force at the static gravity reaction; it must not reset here.
            BodyDynamicsDeriver d;
            double v = 300.0;
            for (int i = 0; i < 120; i++) // 2 s
            {
                double t = i * dt;
                v += 15.0 * dt;
                // physical kinematics: x = v0*t + 1/2*a*t^2
                d.Sample(dt, { 0, 0, (float)(300.0 * t + 0.5 * 15.0 * t * t) },
                         { 0, 0, 0, 1 }, true, { 0, 0, (float)v });
            }
            Check("deriver: fast mover with engine velocity accelerates without reset",
                  std::abs(d.SpecificForce.Z - 15.0f) < 0.5f &&
                  std::abs(d.SpecificForce.Y - g) < 0.5f);
        }
        { // no velocity measurement: 250 m/s (4.2 m/sample) + gentle
          // thrust. One inconsistent sample is acceleration onset, not a
          // teleport — the deriver must converge on the real surge
          // instead of reset-looping.
            BodyDynamicsDeriver d;
            double v = 250.0;
            for (int i = 0; i < 150; i++) // 2.5 s: filter converges after
            {                             // the first-sample strike recovers
                double t = i * dt;
                v += 5.0 * dt;
                d.Sample(dt, { 0, 0, (float)(250.0 * t + 0.5 * 5.0 * t * t) },
                         { 0, 0, 0, 1 });
            }
            Check("deriver: fast mover without engine velocity is not a teleport",
                  std::abs(d.SpecificForce.Z - 5.0f) < 0.5f &&
                  std::abs(d.SpecificForce.Y - g) < 0.5f);
        }
        { // without velocity: a single weird sample could be acceleration
          // onset; a genuine teleport (one-time jump, then normal motion
          // inconsistent with the garbage velocity the jump derived) is
          // strike two — reset, one sample late
            BodyDynamicsDeriver d;
            float t = 0;
            for (int i = 0; i < 30; i++)
            {
                d.Sample(dt, { 0, 0, t }, { 0, 0, 0, 1 });
                t += (float)dt;
            }
            d.Sample(dt, { 0, 0, t + 50.0f }, { 0, 0, 0, 1 }); // strike 1: jump
            Check("deriver: teleport strike 1 is filtered out, not a spike or a reset",
                  std::abs(d.SpecificForce.Z) < 1.0f);
            d.Sample(dt, { 0, 0, t }, { 0, 0, 0, 1 }); // strike 2: back on the normal path
            Check("deriver: teleport without velocity resets on sustained inconsistency",
                  std::abs(d.SpecificForce.Y - g) < 1e-3f &&
                  std::abs(d.SpecificForce.Z) < 1e-3f &&
                  std::abs(d.AngularVelocity.Y) < 1e-6f);
        }
        {
            const double cases[][2] = { { 60, 50 }, { 60, 61 }, { 90, 50 }, { 144, 50 }, { 144, 60 },
                                        { 165, 60 }, { 60, 100 }, { 60, 120 }, { 45, 60 } };
            double worstOfAll = 0;
            for (const auto& c : cases)
            {
                BodyDynamicsDeriver d;
                std::vector<float> surge;
                double previous = 0;
                for (int i = 0; i < (int)(c[0] * 6); i++)
                {
                    const double t = (i + 0.1 * std::sin(i * 1.7)) / c[0];
                    const double step = std::floor(t * c[1]) / c[1];
                    d.Sample(i == 0 ? 1.0 / c[0] : t - previous, { 0, 0, (float)(30 * step) }, { 0, 0, 0, 1 });
                    previous = t;
                    if (t > 1.5) surge.push_back(std::abs(d.SpecificForce.Z));
                }
                std::sort(surge.begin(), surge.end());
                worstOfAll = (std::max)(worstOfAll, (double)surge[(size_t)(0.99 * surge.size())]);
            }
            std::printf("uneven physics steps, no velocity: nearly-worst false surge %.1f\n", worstOfAll);
            Check("deriver: uneven physics steps without velocity do not spike", worstOfAll < 100);
        }
        {
            const double cases[][3] = { { 60, 1000, 0 }, { 60, 50, 0 }, { 70, 60, 0 }, { 60, 50, 0.0004 },
                                        { 70, 60, 0.0004 }, { 144, 50, 0.0004 }, { 45, 60, 0.0004 } };
            const double speed = 7, startAt = 1.5, stopAt = 4.5;
            double worstNet = 0;
            for (const auto& c : cases)
            {
                BodyDynamicsDeriver d;
                double net = 0, previous = 0;
                for (int i = 0; i < (int)(c[0] * 6); i++)
                {
                    const double t = i / c[0] + c[2] * std::sin(i * 1.7);
                    const double step = std::floor(t * c[1]) / c[1];
                    const double travelled = speed * (std::min)((std::max)(step - startAt, 0.0), stopAt - startAt);
                    d.Sample(i == 0 ? 1.0 / c[0] : t - previous, { 0, 0, (float)travelled }, { 0, 0, 0, 1 });
                    if (i > 0) net += d.SpecificForce.Z * (t - previous);
                    previous = t;
                }
                worstNet = (std::max)(worstNet, std::abs(net));
            }
            std::printf("rest to rest, no velocity: worst net speed change %.2f m/s\n", worstNet);
            Check("deriver: rest to rest without velocity reports no net speed change", worstNet < 0.05 * speed);
        }
        {
            BodyDynamicsDeriver d;
            double x = 0, v = 40;
            float surge[180]{}, low = 0;
            for (int i = 0; i < 180; i++)
            {
                if (i >= 90 && i < 99) v -= 100 * dt;
                if (i > 0) x += v * dt;
                d.Sample(dt, { 0, 0, (float)x }, { 0, 0, 0, 1 });
                surge[i] = d.SpecificForce.Z;
                low = (std::min)(low, surge[i]);
            }
            int at = 90;
            while (at < 180 && surge[at] > low / 2) at++;
            std::printf("sudden hit, no velocity: peak %.0f of -100, half peak after %d frames\n", low, at - 90);
            Check("deriver: a sudden hit survives the position estimate", low <= -75 && at - 90 <= 4);
        }
        {
            BodyDynamicsDeriver d;
            float peak = 0;
            for (int i = 0; i < 120; i++)
            {
                const double offset = i >= 60 ? 50 : 0;
                d.Sample(dt, { 0, 0, (float)(20 * i * dt + offset) }, { 0, 0, 0, 1 });
                if (i > 20) peak = (std::max)(peak, std::abs(d.SpecificForce.Z));
            }
            Check("deriver: a single position jump without velocity causes no spike", peak < 1.0f);
        }
        { // C-12: specific force reacts to the declared gravity vector
            BodyDynamicsDeriver d;
            d.GravityVector = { -3, 0, 0 }; // sideways pull toward −x
            d.Sample(dt, { 0, 0, 0 }, { 0, 0, 0, 1 });
            Check("deriver: gravity vector sets the static reaction (+sway)",
                  std::abs(d.SpecificForce.X - 3.0f) < 1e-5f &&
                  std::abs(d.SpecificForce.Y) < 1e-5f);
            d.GravityVector = { 0, -3.71f, 0 }; // change mid-stream, no reset
            d.Sample(dt, { 0, 0, 0 }, { 0, 0, 0, 1 });
            Check("deriver: gravity change applies without reset",
                  std::abs(d.SpecificForce.Y - 3.71f) < 1e-4f &&
                  std::abs(d.SpecificForce.X) < 1e-4f);
        }
        { // the sample after a reset seeds velocity instead of differencing against zero
            for (int hasVel = 0; hasVel < 2; hasVel++)
            {
                BodyDynamicsDeriver d;
                const Vec3 v{ 0, 0, 300 }; // spacecraft at cruise
                Vec3 p{ 0, 0, 0 };
                d.Sample(dt, p, { 0, 0, 0, 1 }, hasVel != 0, v);
                bool ok = true;
                for (int i = 0; i < 5; i++)
                {
                    p.Z += v.Z * (float)dt;
                    d.Sample(dt, p, { 0, 0, 0, 1 }, hasVel != 0, v);
                    ok = ok && std::abs(d.SpecificForce.Z) < 0.5f &&
                         std::abs(d.SpecificForce.Y - g) < 0.5f;
                }
                Check(hasVel ? "deriver: moving spawn has no false surge (measured velocity)"
                             : "deriver: moving spawn has no false surge (derived velocity)", ok);
            }
        }
    }

    { // event bursts split to the datagram budget (implementation-udp.md § Event splitting)
        std::vector<EventInput> burst;
        for (uint32_t i = 1; i <= 60; i++)
        {
            EventInput e; e.Id = i; e.Name = "body.impact"; e.Intensity = 0.9f;
            e.HasDirection = true; e.Direction = { 0, 0, -1 };
            burst.push_back(e);
        }
        const auto plan = PlanEventFrames(burst, 1.0);
        bool ok = plan.size() > 1, contiguous = true;
        size_t next = 0;
        for (const auto& [start, count] : plan)
        {
            WireBuilder b;
            BuildEventFrame(b, 1.0, std::vector<EventInput>(burst.begin() + (std::ptrdiff_t)start,
                                                             burst.begin() + (std::ptrdiff_t)(start + count)));
            ok = ok && b.Wrap(FrameType::Event).size() <= kDatagramBudget;
            contiguous = contiguous && start == next;
            next += count;
        }
        Check("events: a 60-event burst splits into frames within the budget", ok);
        Check("events: the split covers every event once, in order", contiguous && next == burst.size());
        Check("events: a small burst stays one frame", PlanEventFrames({ burst[0], burst[1] }, 1.0).size() == 1);
    }

    {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();
        auto motion = [](WireBuilder& w, const MotionObjectInput& o) {
            BuildMotion(w, 1.0, { o });
            return w.Wrap(FrameType::Motion);
        };
        auto value = [](uint16_t id, double number, bool zero) {
            ChannelValueInput c; c.Id = id; c.Number = number; c.ZeroWhenUnknown = zero;
            return c;
        };

        MotionObjectInput good; good.Name = "car"; good.Position = { 1, 2, 3 };
        good.Orientation = { 0, 1, 0, 0 };
        MotionObjectInput bad = good;
        bad.Position = { nan, 2, 3 }; bad.Orientation = { inf, 0, 0, 1 };
        bad.HasBodyDynamics = true; bad.SpecificForce = { nan, 0, 0 };
        bad.HasLocalGravity = true; bad.LocalGravity = { 0, inf, 0 };
        bad.Channels = { value(0, nan, false), value(1, 1e300, false), value(2, inf, true) };
        MotionObjectInput expected = good;
        expected.Channels = { value(2, 0, true) };
        WireBuilder held, clean;
        motion(held, good);
        Check("finite: bad pose holds, bad values drop, bad force sends 0",
              motion(held, bad) == motion(clean, expected));

        EventInput dropped; dropped.Name = "a"; dropped.Intensity = nan;
        EventInput kept; kept.Name = "b"; kept.Duration = inf;
        kept.HasDirection = true; kept.Direction = { nan, 0, 0 };
        EventInput cleaned; cleaned.Name = "b";
        BuildEventFrame(held, 1.0, { dropped, kept });
        BuildEventFrame(clean, 1.0, { cleaned });
        Check("finite: events", held.W == clean.W);

        Environment env; env.HasAtmosphere = true; env.AirDensity = nan; env.Gravity = inf;
        env.HasGravityVector = true; env.GravityVector = { nan, 0, 0 };
        ObjectDecl obj; obj.Name = "car";
        ChannelDecl range; range.Name = "engine.rpm"; obj.Channels = { range };
        ObjectDecl badObj = obj;
        badObj.Channels[0].HasRange = true; badObj.Channels[0].Max = inf;
        BuildDiscovery(held, 1, 1, "g", env, { badObj });
        BuildDiscovery(clean, 1, 1, "g", Environment{}, { obj });
        Check("finite: discovery", held.W == clean.W);
        Environment before; before.SetGravity({ nan, 0, 0 });
        Check("finite: non-finite gravity is ignored", before.Gravity == Environment{}.Gravity);

        Check("finite: force and vibration names",
              IsForceOrVibration("ffb.steering.torque") && IsForceOrVibration("haptics.x.amplitude") &&
              !IsForceOrVibration("ffb.pitch.travel") && !IsForceOrVibration("engine.rpm"));

        BodyDynamicsDeriver a, d;
        for (int i = 0; i < 40; i++)
        {
            const Vec3 p{ 0, 0, 0.1f * i * i / 36.0f };
            a.Sample(1.0 / 60, p, Quat{});
            if (i == 20) d.Sample(1.0 / 60, { nan, 0, 0 }, Quat{});
            else d.Sample(1.0 / 60, p, Quat{});
        }
        Check("finite: deriver survives a bad sample",
              Finite(d.SpecificForce) && Finite(d.AngularVelocity) &&
              std::fabs(d.SpecificForce.Z - a.SpecificForce.Z) < 0.5f);
    }

    std::printf("conformance: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

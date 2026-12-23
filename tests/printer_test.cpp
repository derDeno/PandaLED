#include "printer_report.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace panda::bambu;
static void checkTimeline() {
    using namespace panda;
    Receiver rx;
    Report r;
    Timeline timeline;
    Automation engine;
    Settings cfg;
    Lighting lights;
    lights.configure(cfg);
    Frame frame;
    auto tick = [&](Time now, bool test=false) {
        engine.tick(now, cfg, timeline, lights, test);
        lights.render(now, frame, engine.blocked());
    };
    auto report = [&](Time time, std::string fields) {
        const auto before = r;
        auto body = "{\"print\":{" + fields + "}}";
        auto size = int(body.size());
        assert(rx.append(r, body.data(), size, 0, size, time) == Result::Updated);
        updateTimeline(timeline, before, r);
        tick(time);
    };
    // X1C run, compressed time. No success effect on the initial FINISH.
    report(0, R"("gcode_state":"FINISH","home_flag":0)");
    assert(lights.idle() && !engine.blocked());
    report(1000, R"("gcode_state":"PREPARE","layer_num":250,"total_layer_num":7)");
    assert(lights.on() && r.layer == -1 && lights.brightness() == 30 && frame.levels[2]);
    auto preparing = [&] {
        assert(r.phase() == Phase::Preparing && !engine.blocked());
        assert(timeline.phase.event == Event::Prepare && timeline.phase.since == 1000);
        assert(frame.pixels != Pixels{} && lights.brightness() == 30);
        assert((frame.levels == Levels{0,0,255,0,0}));
    };
    preparing();
    report(1500, R"("gcode_state":"RUNNING","stg_cur":0)");
    preparing(); // Layer has not arrived yet, but PREPARE was observed.
    report(2000, R"("layer_num":0)");
    for (int stage : {54,2,13,14,1,7,9,254}) {
        report(r.last+400, "\"stg_cur\":"+std::to_string(stage));
        preparing();
    }
    report(6000, R"("stg_cur":0,"mc_percent":48)");
    preparing();
    report(7000, R"("layer_num":1)");
    assert(r.phase() == Phase::Printing && timeline.phase.event == Event::Print);
    assert(timeline.phase.since == 7000);
    assert(engine.lock == StripLock::FirstLayer && frame.pixels == Pixels{} && frame.levels[1]);
    report(8000, R"("layer_num":2)");
    assert(engine.blocked());
    report(11000, R"("mc_percent":65)");
    assert(!engine.blocked() && frame.pixels != Pixels{} && lights.brightness() == 50);
    report(12000, R"("layer_num":7,"mc_percent":97,"mc_remaining_time":0,"stg_cur":255)");
    assert(r.phase() == Phase::Printing && timeline.phase.event == Event::Print);
    report(13000, R"("gcode_state":"FINISH","mc_percent":100)");
    assert((lights.color() == Color{0,255,0} && frame.levels[1] && !lights.buzzing()));
    report(13500, R"("gcode_state":"FINISH")");
    assert(frame.levels == Levels{});
    report(14000, R"("home_flag":8388608)");
    assert(lights.color() == profile::workLight && frame.levels[1]);
    report(15000, R"("home_flag":0,"gcode_state":"IDLE")");
    assert((lights.color() == Color{0,255,0}));
    tick(43000);
    assert(lights.on() && frame.levels == Levels{});
    tick(133000);
    assert(lights.idle());

    // Simulated first-layer inspection including an out-of-order layer change.
    report(150000, R"("gcode_state":"RUNNING","layer_num":1,"stg_cur":0,"home_flag":0)");
    report(151000, R"("stg_cur":10,"home_flag":8388608)");
    assert(r.phase() == Phase::Inspecting && engine.lock == StripLock::Inspecting);
    assert(frame.pixels == Pixels{} && frame.levels[1]);
    cfg.events.enabled = false;
    lights.boot(151000);
    tick(151100,true);
    assert(frame.pixels == Pixels{} && frame.levels[0]);
    lights.light({255,255,255,255},100);
    tick(151200,true);
    assert(frame.pixels == Pixels{});
    cfg.events.enabled = true;
    report(152000, R"("layer_num":2,"home_flag":0)");
    assert(engine.blocked() && frame.pixels == Pixels{});
    report(153000, R"("stg_cur":0)");
    assert(engine.blocked());
    report(156000, R"("layer_num":2)");
    assert(!engine.blocked() && lights.on() && frame.levels[1]);
    report(157000, R"("gcode_state":"PAUSE","stg_cur":16)");
    assert(!lights.buzzing() && frame.levels[2]);
    report(158000, R"("stg_cur":6)");
    assert(frame.levels[4] && !frame.levels[3] && frame.levels[2]);
    report(158121, R"("stg_cur":6)");
    assert(!lights.buzzing() && !frame.levels[4]);
    report(158500, R"("home_flag":8388608)");
    assert(frame.levels == Levels{} && frame.pixels == Pixels{});
    lights.stripOff();
    engine.manual(true,false);
    tick(159000);
    assert(!lights.on() && frame.levels[2] && !lights.buzzing());
    report(160000, R"("gcode_state":"RUNNING","stg_cur":0)");
    report(161000, R"("gcode_state":"FAILED","print_error":12345)");
    assert((lights.color()==Color{255,0,0} && frame.levels[0] && frame.levels[4]));
    report(162000, R"("gcode_state":"FAILED")");
    assert(!lights.buzzing());
    report(163000, R"("gcode_state":"RUNNING","layer_num":2,"home_flag":0)");
    report(164000, R"("gcode_state":"FAILED","print_error":50348044)");
    assert(lights.idle() && timeline.phase.event==Event::Cancel);
    report(200000, R"("gcode_state":"FINISH")");
    assert(lights.idle());
    // Same-size reprint without PREPARE. The first RUNNING packet still
    // contains the old layer, and heating precedes layer one.
    report(200100, R"("gcode_state":"RUNNING","layer_num":7,"total_layer_num":7,"stg_cur":0)");
    assert(r.phase() == Phase::Preparing && r.layer < 0 && !engine.blocked());
    report(200150, R"("layer_num":7)");
    assert(r.phase() == Phase::Preparing && !engine.blocked());
    report(200200, R"("layer_num":0,"stg_cur":14)");
    assert(r.phase() == Phase::Preparing && !engine.blocked() && frame.levels[2]);
    report(200300, R"("stg_cur":0)");
    assert(lights.on() && lights.brightness() == 30 && frame.pixels != Pixels{});
    report(200400, R"("layer_num":1)");
    assert(r.phase() == Phase::Printing && engine.blocked() && frame.levels[1]);
    report(200500, R"("gcode_state":"IDLE")");
    cfg.mode = Mode::RgbCct;
    lights.configure(cfg);
    engine.resetOutputs();
    report(201000, R"("gcode_state":"RUNNING","layer_num":0)");
    report(201100, R"("layer_num":3)");
    report(202000, R"("gcode_state":"FAILED")");
    assert((frame.levels==Levels{120,0,0,0,0} && !lights.buzzing()));
    timeline = {};
    timeline.lock = StripLock::AwaitStatus;
    tick(203000);
    assert(engine.blocked() && lights.idle());
    puts("PASS: X1C light rules, scan guard, door, afterglow, manual off, CW pulse, cancellation and RGB+CCT");
}

int main(int argc, char **argv) {
    using panda::Timeline;
    using panda::StripLock;
    checkTimeline();
    Receiver rx;
    Report r;
    int64_t now = 0;
    auto push = [&](std::string fields, int chunk = 2048) {
        std::string body = "{\"print\":{\"command\":\"push_status\"," + fields + "}}";
        int size = int(body.size());
        for (int i = 0; i < size; i += chunk) {
            int n = std::min(chunk, size-i);
            auto result = rx.append(r, body.data()+i, n, i, size, ++now);
            assert(result == (i+n == size ? Result::Updated : Result::Partial));
        }
    };
    push(R"("gcode_state":"IDLE","home_flag":-1066934785)", 1);
    assert(r.phase() == Phase::Idle && r.door == 0);
    push(R"("home_flag":"-1058546177")");
    assert(r.door == 1 && r.phase() == Phase::Idle);
    push(R"("gcode_state":"PREPARE","subtask_id":"123","mc_percent":0)");
    assert(r.phase() == Phase::Preparing && r.percent == 0 && r.door == 1);
    push(R"("gcode_state":"RUNNING","stg_cur":2)");
    assert(r.phase() == Phase::Preparing);
    push(R"("ams":{"unused":")" + std::string(20000, 'a') +
         R"("},"stg_cur":0,"mc_percent":"12","mc_remaining_time":80,"layer_num":2,"total_layer_num":25)");
    assert(r.phase() == Phase::Printing && r.percent == 12 && r.minutes == 80 && r.layer == 2 && r.layers == 25);
    push(R"("stg_cur":4)");
    push(R"("stg_cur":7)");
    assert(r.phase() == Phase::Printing && r.door == 1);
    push(R"("gcode_state":"PAUSE","stg_cur":16)");
    assert(r.phase() == Phase::Pause);
    push(R"("stage":{"_id":6})");
    assert(r.phase() == Phase::Attention);
    push(R"("print_error":50348044)");
    push(R"("print_error":0,"gcode_state":"FAILED")");
    assert(r.phase() == Phase::Cancelled);
    push(R"("gcode_state":"RUNNING","subtask_id":"124")");
    assert(r.phase() == Phase::Preparing && r.layer == -1 && r.minutes == -1);
    push(R"("gcode_state":"FAILED")");
    assert(r.phase() == Phase::Failed);
    push(R"("gcode_state":"RUNNING","stg_cur":"0")");
    push(R"("gcode_state":"FINISH","home_flag":null)");
    assert(r.phase() == Phase::Finished && r.door == -1);
    auto last = r.last;
    assert(rx.append(r, "{}", 2, 0, 2, ++now) == Result::Ignored && r.last == last);
    assert(!r.stale(last + staleMs - 1) && r.stale(last + staleMs));
    now += staleMs;
    push(R"("home_flag":4286578688,"mc_percent":101)");
    assert(r.phase() == Phase::Unknown && r.door == 1 && r.percent == -1);
    assert(rx.append(r, "x", 1, 0, 30000, ++now) == Result::Invalid && r.last == -1);
    assert(rx.append(r, "{", 1, 0, 3, ++now) == Result::Partial);
    assert(rx.append(r, "}", 1, 2, 3, ++now) == Result::Invalid);
    assert(rx.append(r, "{", 1, 0, 1, ++now) == Result::Invalid);
    push(R"("gcode_state":"RUNNING","stg_cur":0)");
    assert(r.phase() == Phase::Preparing && r.door == -1);
    Timeline reconnect;
    updateTimeline(reconnect, {}, r);
    assert(reconnect.lock == StripLock::AwaitStatus);
    const auto partial = r;
    push(R"("layer_num":0,"mc_percent":48)");
    updateTimeline(reconnect, partial, r);
    assert(reconnect.lock == StripLock::Free && r.phase() == Phase::Preparing);
    push(R"("layer_num":1)");
    assert(r.phase() == Phase::Printing && stripLock(r) == StripLock::FirstLayer);
    push(R"("layer_num":2,"stg_cur":54)");
    assert(r.phase() == Phase::Printing);
    push(R"("stg_cur":14,"layer_num":null)");
    assert(r.phase() == Phase::Printing);
    push(R"("gcode_state":"PAUSE","stg_cur":16)");
    assert(r.phase() == Phase::Pause);
    push(R"("gcode_state":"RUNNING","layer_num":3)");
    assert(r.phase() == Phase::Printing);
    if (argc == 2) {
        // Optional ha-bambulab MOCK-X1CMULTIAMS fixture, just the pushall object.
        std::ifstream input(argv[1]);
        std::string body{std::istreambuf_iterator<char>(input), {}};
        assert(!body.empty());
        r = {};
        int size = int(body.size());
        for (int i = 0; i < size; i += 1024) {
            int n = std::min(1024, size-i);
            assert(rx.append(r, body.data()+i, n, i, size, ++now) ==
                (i+n == size ? Result::Updated : Result::Partial));
        }
        assert(r.phase() == Phase::Finished && r.layer == 480 && r.layers == 480);
        assert(r.percent == 100 && r.minutes == 0 && r.door == 0 && r.error == 0);
        puts("PASS: X1C multi-AMS fixture");
    }
    puts("PASS: X1C partial reports, transitions, door, freshness and fragment handling");
}

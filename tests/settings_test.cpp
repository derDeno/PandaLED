#include "backup.h"
#include "sessions.h"
#include "board_identity.h"
#include "hostnames.h"
#include "console.h"
#include "strip_wire.h"
#include "captive_dns.h"
#include <cassert>
#include <cstdio>

using namespace panda;

static void checkRgbw() {
    Settings s;
    s.rgbw = true;
    s.work = {0, 0, 0, 255};
    s.comet = {0, 128, 64, 80};
    auto doc = encode(s);
    Settings loaded;
    assert(decode(doc.get(), loaded) && loaded.rgbw);
    assert(loaded.work == s.work && loaded.comet == s.comet);
    cJSON_SetNumberValue(field(doc.get(), "workWhite"), 256);
    assert(!decode(doc.get(), loaded));
    cJSON_SetNumberValue(field(doc.get(), "workWhite"), 0);
    assert(!decode(doc.get(), loaded));
    s.rgbw = false;
    assert(!decode(encode(s).get(), loaded));
    Lighting output;
    Console console;
    auto send = [&](const char *line) {
        while (*line) console.feed(*line++, output, 0);
        return console.feed('\n', output, 0) == Console::Result::Applied;
    };
    assert(!send("lightw 0 0 0 255 50"));
    output.configure(loaded);
    Frame f;
    output.boot(0);
    output.render(0, f);
    assert(f.pixels.front().w == 40);
    assert(send("lightw 0 0 0 255 100"));
    output.render(0, f);
    assert(f.pixels.front().w && !f.pixels.front().r);
    assert(send("lightw 255 255 255 255 100"));
    output.render(0, f);
    unsigned sum = 0;
    for (auto c : f.pixels) sum += c.r + c.g + c.b + c.w;
    assert(sum*20 <= (profile::stripBudgetMa - loaded.pixels)*255);
    assert(!send("lightw 0 0 0 0 10") && !send("lightw 0 0 0 256 50"));
    assert(send("light 255 255 255 5"));
    output.render(0, f);
    assert(!f.pixels[0].w);
    wire::Buffer data;
    f.pixels[0] = {128, 0, 1, 255};
    assert(wire::encode(data, &f.pixels, 1, false, false) == 12 + wire::latchBytes);
    assert(data[0] == 0xe8 && data[4] == 0x88 && data[11] == 0x8e);
    assert(wire::encode(data, &f.pixels, 1, true, true) == 16 + wire::latchBytes);
    assert(data[0] == 0x88 && data[4] == 0xc8 && data[11] == 0x8c);
    for (size_t i = 12; i < 16; ++i) assert(data[i] == 0xcc);
    for (size_t i = 16; i < 16 + wire::latchBytes; ++i) assert(data[i] == 0);
    assert(wire::encode(data, nullptr, maxPixels, false, true) == data.size());
    assert(data[0] == 0x88 && data[data.size()-wire::latchBytes-1] == 0x88);
}

static void checkBackup() {
    Settings s, restored;
    s.pixels = 120;
    s.rgbw = true;
    s.work.w = 100;
    Credentials cfg{"Werkstatt", "wifi-test-123"}, loaded{};
    for (unsigned i = 0; i < sizeof(cfg.digest); ++i) cfg.digest[i] = uint8_t(i*7);
    cfg.salt[3] = 0xff;
    auto file = backup::create(s, cfg);
    char buf[4096];
    assert(cJSON_PrintPreallocated(file.get(), buf, sizeof(buf), false));
    auto read = json(cJSON_Parse(buf));
    assert(backup::parse(read.get(), restored, loaded));
    assert(restored.pixels == 120 && restored.rgbw && restored.work == s.work);
    assert(!memcmp(&cfg, &loaded, sizeof(cfg)));
    PrinterConfig x1{"192.168.10.42", "00M123456789012", "1234abcd", true}, parsed{};
    auto v2 = backup::create(s, cfg, x1);
    assert(cJSON_PrintPreallocated(v2.get(), buf, sizeof(buf)-80, false));
    auto copy = json(cJSON_Parse(buf));
    assert(backup::parse(copy.get(), restored, loaded, &parsed));
    assert(parsed.enabled && !strcmp(parsed.code, x1.code) && !strcmp(parsed.serial, x1.serial));
    assert(!backup::parse(copy.get(), restored, loaded));
    assert(backup::parse(read.get(), restored, loaded, &parsed) && !*parsed.ip && !parsed.enabled);
    auto publicStatus = json();
    writePrinter(publicStatus.get(), x1);
    assert(!field(publicStatus.get(), "code"));
    auto device = field(copy.get(), "printer");
    cJSON_SetValuestring(field(device, "code"), "");
    assert(!backup::parse(copy.get(), restored, loaded, &parsed));
    assert(readPrinter(device, parsed, &x1) && !strcmp(parsed.code, x1.code));
    cJSON_SetValuestring(field(device, "serial"), "00M999999999999");
    assert(!readPrinter(device, parsed, &x1));
    cJSON_SetValuestring(field(device, "code"), "12345678");
    cJSON_SetValuestring(field(device, "serial"), "00M/+/report");
    assert(!readPrinter(device, parsed, &x1));
    assert(printerAddress("10.0.0.1") && printerAddress("172.31.0.1"));
    for (auto ip : {"203.0.113.1", "127.0.0.1", "172.32.0.1", "192.168.0.256", "10.0.0.01", "10.0.0.1:8883"})
        assert(!printerAddress(ip));
    assert(!backup::parse(field(read.get(), "profile"), restored, loaded));
    auto root = read.get();
    cJSON_SetNumberValue(field(root, "version"), 2);
    assert(!backup::parse(root, restored, loaded));
    cJSON_SetNumberValue(field(root, "version"), 1);
    auto wifi = field(root, "wifi");
    cJSON_SetValuestring(field(wifi, "password"), "");
    assert(backup::parse(root, restored, loaded) && !loaded.password[0]);
    cJSON_SetValuestring(field(wifi, "password"), "short");
    assert(!backup::parse(root, restored, loaded));
    cJSON_SetValuestring(field(wifi, "password"), cfg.password);
    cJSON_SetNumberValue(field(field(root, "profile"), "pixels"), 301);
    assert(!backup::parse(root, restored, loaded));
    cJSON_SetNumberValue(field(field(root, "profile"), "pixels"), 120);
    cJSON_SetValuestring(field(field(root, "admin"), "salt"), "0000000000000000000000000000000G");
    assert(!backup::parse(root, restored, loaded));
    cJSON_SetValuestring(field(field(root, "admin"), "salt"), "00");
    assert(!backup::parse(root, restored, loaded));
    cJSON_AddStringToObject(file.get(), "future", "unexpected");
    assert(!backup::parse(file.get(), restored, loaded));
    auto future = backup::create(s, cfg);
    cJSON_ReplaceItemInObject(future.get(), "printer", cJSON_CreateObject());
    assert(!backup::parse(future.get(), restored, loaded));
    assert(!validWifi("", cfg.password));
    assert(!validWifi("012345678901234567890123456789012", cfg.password));
}

static void checkBoardIdentity() {
    BoardIdentity id;
    // Five little-endian BLOCK3 registers. Only the first 17 bytes are used.
    BoardIdentity::Words words{0x355f6c70, 0x776a6732, 0x3030305f, 0x2e317c33, 0xffffff35};
    assert(id.decode(words) && id.revisionKnown);
    assert(!strcmp(id.serial, "pl_52gjw_0003"));
    words[4] = 0x36;  // Legacy generator's 1.6 fixture has another pinout.
    assert(!id.decode(words) && !id.serial[0]);
    assert(id.decode({0x7c434241, 0x00352e31}) && id.revisionKnown);
    assert(!strcmp(id.serial, "ABC"));
    assert(id.decode({}) && !id.revisionKnown && !id.serial[0]);
    assert(id.decode({0x41414141, 0, 0x7c434241, 0x00352e31}));
    assert(!id.revisionKnown && !id.serial[0]);
    assert(!id.decode({0x7c434241, 0x00002e31}));
}

static void checkHostnames() {
    Hostnames names;
    const uint8_t mac[]{0x08, 0xa6, 0xf7, 0x05, 0x37, 0xd4};
    names.init(mac);
    auto base = names.select(false);
    auto fallback = names.select(true);
    assert(!strcmp(base, "pandaled"));
    assert(!strcmp(fallback, "pandaled-0537d4"));
    assert(names.afterProbe(base, "pandaled") == base);
    assert(names.afterProbe(base, "pandaled-2") == fallback);
    assert(names.afterProbe(fallback, "pandaled-0537d4") == fallback);
    assert(!names.afterProbe(fallback, "pandaled-0537d4-2"));
}

static void checkSessions() {
    uint8_t salt[16]{1}, changed[16]{2};
    Sessions sessions{};
    Sessions::Digest phone{1}, pc{2}, third{3};
    assert(sessions.find({}) == -1 && sessions.find(phone) == -1);
    sessions.add(phone, salt);
    sessions.add(pc, salt);
    assert(sessions.matches(salt) && !sessions.matches(changed));
    Sessions restored{};
    memcpy(&restored, &sessions, sizeof(sessions));
    assert(restored.find(pc) == 0 && restored.find(phone) == 1 && restored.find(third) == -1);
    restored.remove(restored.find(pc));
    assert(restored.find(phone) == 0 && restored.find(pc) == -1);
    for (unsigned i = 0; i < Sessions::capacity; ++i)
        restored.add(Sessions::Digest{uint8_t(i + 3)}, salt);
    assert(restored.find(phone) == -1 && restored.find(third) == int(Sessions::capacity)-1);
    restored = {};
    assert(restored.find(third) == -1 && restored.find({}) == -1);
}

int main() {
    checkSessions();
    checkHostnames();
    checkBoardIdentity();
    assert(!validAdminPassword("") && !validAdminPassword("123"));
    assert(!validAdminPassword("äöü") && validAdminPassword("äöü!"));
    assert(validAdminPassword("1234") && !validWifi("Werkstatt", "1234"));
    char password[98]{};
    memset(password, 'x', 97);
    assert(!validAdminPassword(password));
    password[96] = 0;
    assert(validAdminPassword(password));
    checkBackup();
    checkRgbw();
    Settings cfg;
    auto doc = encode(cfg);
    char buf[2560]{};
    assert(cJSON_PrintPreallocated(doc.get(), buf, sizeof(buf), false));
    auto parsed = json(cJSON_Parse(buf));
    assert(decode(parsed.get(), cfg));
    assert(cfg.buzzerPin == Terminal::Cool);
    auto rules = field(parsed.get(), "events");
    auto finish = field(field(rules, "finish"), "strip");
    auto seconds = cJSON_GetArrayItem(finish, 5);
    cJSON_SetNumberValue(seconds, 0);
    assert(!decode(parsed.get(), cfg));
    cJSON_SetNumberValue(seconds, 321);
    assert(decode(parsed.get(), cfg) && cfg.events.rules[size_t(Event::Finish)].strip.seconds == 321);
    auto beep = field(field(rules, "print"), "beep");
    cJSON_SetBoolValue(beep, true);
    assert(!decode(parsed.get(), cfg));
    cJSON_SetBoolValue(beep, false);
    cJSON_SetNumberValue(cJSON_GetArrayItem(finish, 4), 149);
    assert(!decode(parsed.get(), cfg));
    cJSON_SetNumberValue(cJSON_GetArrayItem(finish, 4), 150);
    cJSON_SetNumberValue(cJSON_GetArrayItem(finish, 0), 4);
    assert(!decode(parsed.get(), cfg));
    auto lamps = field(doc.get(), "lamps");
    cJSON_SetNumberValue(cJSON_GetArrayItem(lamps, 0), 4);
    assert(!decode(doc.get(), cfg));
    cJSON_SetNumberValue(cJSON_GetArrayItem(lamps, 0), 2);
    assert(!decode(doc.get(), cfg));
    cJSON_SetNumberValue(cJSON_GetArrayItem(lamps, 1), 0);
    assert(decode(doc.get(), cfg));
    cJSON_SetNumberValue(field(doc.get(), "pixels"), 301);
    assert(!decode(doc.get(), cfg));
    cJSON_SetNumberValue(field(doc.get(), "pixels"), 6);
    cJSON_SetNumberValue(field(doc.get(), "beepMs"), 999);
    assert(!decode(doc.get(), cfg));
    cJSON_SetNumberValue(field(doc.get(), "beepMs"), 40);
    assert(decode(doc.get(), cfg));
    cJSON_AddStringToObject(doc.get(), "password", "unexpected");
    assert(!decode(doc.get(), cfg));
    Lighting lights;
    lights.configure(cfg);
    lights.act(Action::ToggleStrip);
    assert(lights.tower(0));
    assert(lights.beep(100, 1));
    Frame frame;
    lights.render(101, frame);
    assert(frame.levels[2] == 255 && frame.levels[4] == 255);
    assert(!(frame.pixels[5] == Color{}) && frame.pixels[6] == Color{});
    lights.render(140, frame);
    assert(frame.levels[4] == 0);
    cfg.analog = false;
    lights.configure(cfg);
    assert(!lights.tower(1) && !lights.beep(200, 1));
    lights.boot(200);
    lights.render(250, frame);
    assert(frame.levels == Levels{});

    // One instance, both load types. Switching must cancel a live beep,
    // discard any previous scene and honor the physical channel map.
    cfg.analog = true;
    cfg.lamps = {Terminal::Cool, Terminal::Warm, Terminal::Green};
    cfg.buzzerPin = Terminal::Blue;
    cfg.channels = {Terminal::Warm, Terminal::Cool, Terminal::Red,
                    Terminal::Blue, Terminal::Green};
    auto custom = encode(cfg);
    Settings restored;
    assert(decode(custom.get(), restored));
    assert(restored.buzzerPin == Terminal::Blue && restored.lamps == cfg.lamps);
    lights.configure(restored);
    lights.boot(0);
    lights.render(50, frame);
    assert((frame.levels == Levels{0, 0, 0, 0, 255}));
    lights.render(450, frame);
    assert((frame.levels == Levels{0, 0, 0, 255, 0}));
    assert(lights.tower(2) && lights.beep(500, 3));
    lights.render(501, frame);
    assert((frame.levels == Levels{0, 255, 255, 0, 0}));
    cfg.mode = Mode::RgbCct;
    custom = encode(cfg);
    assert(decode(custom.get(), restored) && restored.mode == Mode::RgbCct);
    lights.configure(restored);
    lights.render(502, frame);
    assert(frame.levels == Levels{} && !lights.animating());
    assert(!lights.tower(0) && !lights.beep(510, 1));
    assert(lights.pwm({1, 2, 3, 4, 5}));
    lights.render(520, frame);
    assert((frame.levels == Levels{3, 5, 4, 1, 2}));
    cfg.channels[3] = cfg.channels[4] = Terminal::Unused;
    lights.configure(cfg);
    assert(lights.pwm({1, 2, 3, 4, 5}));
    lights.render(530, frame);
    assert((frame.levels == Levels{3, 0, 0, 1, 2}));
    cfg.mode = Mode::Tower;
    cfg.lamps[2] = cfg.buzzerPin = Terminal::Unused;
    custom = encode(cfg);
    assert(decode(custom.get(), restored));
    lights.configure(restored);
    lights.render(540, frame);
    assert(frame.levels == Levels{} && !lights.pwm({1, 2, 3, 4, 5}));
    assert(!lights.tower(2) && !lights.beep(550, 1));
    lights.boot(550);
    lights.render(1400, frame);
    assert(frame.levels == Levels{});
    cJSON_SetNumberValue(field(custom.get(), "buzzerPin"), 4);
    assert(!decode(custom.get(), restored));
    cJSON_SetNumberValue(field(custom.get(), "buzzerPin"), 6);
    assert(!decode(custom.get(), restored));
    cJSON_SetNumberValue(field(custom.get(), "buzzerPin"), 0);
    cJSON_SetNumberValue(cJSON_GetArrayItem(field(custom.get(), "channels"), 1), 3);
    assert(!decode(custom.get(), restored));

    // v1 exports from either former build are still accepted.
    auto old = encode(Settings{});
    cJSON_DeleteItemFromObject(old.get(), "events");
    cJSON_SetNumberValue(field(old.get(), "version"), 3);
    assert(decode(old.get(), restored) && restored.events.enabled);
    for (auto key : {"rgbw", "workWhite", "cometWhite"}) cJSON_DeleteItemFromObject(old.get(), key);
    cJSON_SetNumberValue(field(old.get(), "version"), 2);
    assert(decode(old.get(), restored) && !restored.rgbw && !restored.work.w);
    cJSON_SetNumberValue(field(old.get(), "version"), 1);
    cJSON_DeleteItemFromObject(old.get(), "buzzerPin");
    cJSON_AddBoolToObject(old.get(), "buzzer", true);
    assert(decode(old.get(), restored) && restored.buzzerPin == Terminal::Warm);
    cJSON_SetValuestring(field(old.get(), "mode"), "rgbcct");
    assert(decode(old.get(), restored) && restored.mode == Mode::RgbCct);
    cJSON_SetValuestring(field(old.get(), "mode"), "unknown");
    assert(!decode(old.get(), restored));
    uint8_t q[60] = {0,1,1,0,0,1,0,0,0,0,0,0,3,'w','w','w',0,0,1,0,1};
    const uint8_t ip[] = {192,168,4,1};
    assert(!captive_dns::reply(q, 16, sizeof(q), ip));
    assert(!captive_dns::reply(q, 21, 21, ip));
    assert(captive_dns::reply(q, 21, sizeof(q), ip) == 37);
    assert(q[7] == 1 && !memcmp(q + 33, ip, 4));
    puts("PASS: sessions, board identity, hostnames, profiles v1-v4, event rules, RGBW, SPI encoding, mode switching, terminals, validation, timeout, DNS");
}

// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The desktop FCU's sources that need no hardware: the ping's host text and timing (against a socket on this machine), the voice
// lamp's level, the sound outputs read from pactl's JSON.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "desktop/AudioControl.hpp"
#include "desktop/Pinger.hpp"
#include "desktop/VoiceLevel.hpp"

using namespace lr::desktop;

static int failures = 0;
#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; }      \
    } while (0)

// A listening socket on 127.0.0.1; its port
static int listenLocal(int& fd) {
    fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || ::listen(fd, 8) != 0) return -1;
    socklen_t l = sizeof a;
    ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &l);
    return ntohs(a.sin_port);
}

static int waitLatency(Pinger& p, int seconds) {
    for (int i = 0; i < seconds * 20 && p.latencyMs() < 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    return p.latencyMs();
}

int main() {
    setenv("MSFS_LINUX_COMPANION_ISOLATED", "1", 1);  // never the real microphone or sound server
    // host text
    std::string h, port;
    CHECK(splitHostPort("1.1.1.1", h, port) && h == "1.1.1.1" && port == "443");
    CHECK(splitHostPort(" router.lan:80 ", h, port) && h == "router.lan" && port == "80");
    CHECK(splitHostPort("[::1]:8080", h, port) && h == "::1" && port == "8080");
    CHECK(splitHostPort("fe80::1", h, port) && h == "fe80::1" && port == "443");
    CHECK(!splitHostPort("", h, port) && !splitHostPort("host:", h, port) && !splitHostPort("host:http", h, port));
    CHECK(!splitHostPort("[::1", h, port) && !splitHostPort(":80", h, port));

    // timing: a listener answers, a closed port answers with a refusal (counted), nothing set = no value
    {
        int fd = -1;
        const int p = listenLocal(fd);
        CHECK(p > 0);
        Pinger ping;
        CHECK(ping.latencyMs() == -1);
        ping.setHost("127.0.0.1:" + std::to_string(p));
        const int ms = waitLatency(ping, 3);
        CHECK(ms >= 0 && ms < 100);
        ::close(fd);  // nothing listens there now: refused, still an answer
        int fd2 = -1;
        const int closed = listenLocal(fd2);
        ::close(fd2);
        ping.setHost("127.0.0.1:" + std::to_string(closed));
        CHECK(ping.latencyMs() == -1);  // a new host forgets the old value at once
        CHECK(waitLatency(ping, 3) >= 0);
        ping.setHost("no-such-host.invalid");
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        CHECK(ping.latencyMs() == -1);
        ping.setHost({});
    }

    // voice level
    {
        std::vector<int16_t> silence(400, 0), full(400), quiet(400);
        for (size_t i = 0; i < 400; ++i) full[i] = i % 2 ? 32767 : -32767, quiet[i] = i % 2 ? 328 : -328;  // -40 dB
        CHECK(levelDb(silence.data(), silence.size()) == -120 && levelDb(nullptr, 0) == -120);
        CHECK(levelDb(full.data(), full.size()) > -0.01);
        const double q = levelDb(quiet.data(), quiet.size());
        CHECK(q > -40.1 && q < -39.9);
        VoiceLevel v;  // a test run never opens the microphone
        CHECK(!v.update(VoiceLevel::Clock::now(), -40) && v.levelDb() == -120);
    }

    // sound outputs
    {
        const std::string sinks = R"([{"index":55,"name":"alsa_output.usb-headset","description":"USB Headset","state":"RUNNING"},
            {"index":60,"name":"alsa_output.pci-speakers","description":""},{"index":"x","name":"bad"},{"index":61}])";
        const auto outs = parseOutputs(sinks);
        CHECK(outs.size() == 2 && outs[0].index == 55 && outs[0].name == "alsa_output.usb-headset" && outs[0].description == "USB Headset");
        CHECK(outs.size() == 2 && outs[1].description == "alsa_output.pci-speakers");
        CHECK(parseOutputs("not json").empty() && parseOutputs("{}").empty());
        const std::string streams = R"([{"index":7,"sink":55},{"index":8,"sink":60},{"index":9,"sink":55},{"index":10}])";
        CHECK((streamsOnOutput(streams, 55) == std::vector<int>{7, 9}) && streamsOnOutput(streams, 61).empty());
    }

    if (failures) std::printf("%d failure(s)\n", failures);
    else std::printf("fcu_desktop: all good\n");
    return failures ? 1 : 0;
}

// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "util/Http.hpp"

#include <dlfcn.h>

#include <cstdlib>
#include <strings.h>

#include "util/Isolated.hpp"

namespace lr::http {

namespace {
// The few parts of libcurl that are used, with the numbers its headers give them.
constexpr int kOptWriteData = 10001, kOptUrl = 10002, kOptUserAgent = 10018, kOptHttpHeader = 10023, kOptHeaderData = 10029, kOptAcceptEncoding = 10102,
              kOptWriteFunction = 20011, kOptHeaderFunction = 20079, kOptTimeout = 13, kOptNoProgress = 43, kOptFollow = 52, kOptConnectTimeout = 78,
              kOptNoSignal = 99, kOptXferInfoData = 10057, kOptXferInfoFunction = 20219, kOptProtocols = 10318, kOptRedirProtocols = 10319;
constexpr int kInfoResponseCode = 0x200002;
constexpr int kErrorWrite = 23;  // CURLE_WRITE_ERROR: the body was too long

struct Curl {
    void* (*init)() = nullptr;
    int (*setopt)(void*, int, ...) = nullptr;
    int (*perform)(void*) = nullptr;
    int (*getinfo)(void*, int, ...) = nullptr;
    void (*cleanup)(void*) = nullptr;
    void* (*slistAppend)(void*, const char*) = nullptr;
    void (*slistFree)(void*) = nullptr;
};

// Stays loaded once it has been needed: unloading a TLS library from a running program is not safe.
const Curl* curlLibrary() {
    static Curl c;
    static const bool ok = [] {
        void* lib = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return false;
        c.init = reinterpret_cast<void* (*)()>(dlsym(lib, "curl_easy_init"));
        c.setopt = reinterpret_cast<int (*)(void*, int, ...)>(dlsym(lib, "curl_easy_setopt"));
        c.perform = reinterpret_cast<int (*)(void*)>(dlsym(lib, "curl_easy_perform"));
        c.getinfo = reinterpret_cast<int (*)(void*, int, ...)>(dlsym(lib, "curl_easy_getinfo"));
        c.cleanup = reinterpret_cast<void (*)(void*)>(dlsym(lib, "curl_easy_cleanup"));
        c.slistAppend = reinterpret_cast<void* (*)(void*, const char*)>(dlsym(lib, "curl_slist_append"));
        c.slistFree = reinterpret_cast<void (*)(void*)>(dlsym(lib, "curl_slist_free_all"));
        return c.init && c.setopt && c.perform && c.getinfo && c.cleanup && c.slistAppend && c.slistFree;
    }();
    return ok ? &c : nullptr;
}

struct Sink {
    std::string* body;
    size_t max;
    long* retryAfter;
};

size_t collect(char* data, size_t size, size_t count, void* user) {
    auto* sink = static_cast<Sink*>(user);
    const size_t n = size * count;
    if (sink->body->size() + n > sink->max) return 0;  // ends the transfer
    sink->body->append(data, n);
    return n;
}

size_t header(char* data, size_t size, size_t count, void* user) {
    const size_t n = size * count;
    static constexpr char kName[] = "retry-after:";
    if (n > sizeof(kName) - 1 && strncasecmp(data, kName, sizeof(kName) - 1) == 0) {
        const std::string value(data + sizeof(kName) - 1, n - (sizeof(kName) - 1));
        char* end = nullptr;
        const long seconds = std::strtol(value.c_str(), &end, 10);
        if (end != value.c_str() && seconds >= 0) *static_cast<Sink*>(user)->retryAfter = seconds;
    }
    return n;
}

int progress(void* user, long long, long long, long long, long long) {
    const auto* cancel = static_cast<const std::atomic<bool>*>(user);
    return cancel && cancel->load() ? 1 : 0;
}
}  // namespace

Response get(const Request& request) {
    Response r;
    const Curl* curl = isolatedRun() ? nullptr : curlLibrary();
    void* handle = curl ? curl->init() : nullptr;
    if (!handle) {
        r.available = false;
        return r;
    }
    void* headers = nullptr;
    for (const std::string& h : request.headers) headers = curl->slistAppend(headers, h.c_str());
    Sink sink{&r.body, request.maxBody, &r.retryAfter};
    curl->setopt(handle, kOptUrl, request.url.c_str());
    curl->setopt(handle, kOptUserAgent, "msfs-linux-companion");
    curl->setopt(handle, kOptProtocols, "https");
    curl->setopt(handle, kOptRedirProtocols, "https");
    curl->setopt(handle, kOptAcceptEncoding, "");  // whatever libcurl can unpack
    if (headers) curl->setopt(handle, kOptHttpHeader, headers);
    curl->setopt(handle, kOptWriteFunction, &collect);
    curl->setopt(handle, kOptWriteData, &sink);
    curl->setopt(handle, kOptHeaderFunction, &header);
    curl->setopt(handle, kOptHeaderData, &sink);
    curl->setopt(handle, kOptTimeout, request.timeoutSeconds);
    curl->setopt(handle, kOptConnectTimeout, request.connectSeconds);
    curl->setopt(handle, kOptNoSignal, 1L);
    curl->setopt(handle, kOptFollow, 0L);
    curl->setopt(handle, kOptNoProgress, 0L);
    curl->setopt(handle, kOptXferInfoFunction, &progress);
    curl->setopt(handle, kOptXferInfoData, request.cancel);
    r.curlError = curl->perform(handle);
    curl->getinfo(handle, kInfoResponseCode, &r.status);
    curl->cleanup(handle);
    if (headers) curl->slistFree(headers);
    if (r.curlError == kErrorWrite) r.body.clear();
    return r;
}

}  // namespace lr::http

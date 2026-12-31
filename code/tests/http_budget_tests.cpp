#include <kano_http.hpp>
#include <kano_unattended.hpp>

#include <iostream>

namespace {
using namespace kano::http;
constexpr std::size_t MiB = 1024 * 1024;

bool Expect(const Request& InRequest, Failure InExpected) {
    // Cancellation after validation exercises the complete admission path
    // without attempting to connect to a server.
    try {
        (void)Perform(InRequest);
    } catch (const Error& error) {
        return error.Reason == InExpected && error.Status == 0;
    }
    return false;
}
}

int main() {
    kano::infra::ConfigureUnattendedExecutionIfRequested();
    Request request;
    request.Endpoint = "http://127.0.0.1:8080";
    request.Method = "POST";
    request.Cancelled = [] { return true; };
    request.Body.resize(4 * MiB, 'a');
    if (!Expect(request, Failure::Cancelled)) return 1;
    request.Body += 'b';
    if (!Expect(request, Failure::InvalidRequest)) return 2;
    request.RequestBytes = 16 * MiB;
    if (!Expect(request, Failure::Cancelled)) return 3;
    request.Body.resize(request.RequestBytes);
    if (!Expect(request, Failure::Cancelled)) return 4;
    request.Body += 'c';
    if (!Expect(request, Failure::InvalidRequest)) return 5;
    request.Body.clear();
    ++request.RequestBytes;
    if (!Expect(request, Failure::InvalidRequest)) return 6;
    request.RequestBytes = 0;
    if (!Expect(request, Failure::InvalidRequest)) return 7;
    request.RequestBytes = 5 * MiB;
    request.Policy = EndpointPolicy::PrivateControl;
    if (!Expect(request, Failure::InvalidRequest)) return 8;
    request.Policy = EndpointPolicy::LoopbackHttp;
    request.Method = "GET";
    if (!Expect(request, Failure::InvalidRequest)) return 9;
    request.RequestBytes = 4 * MiB;
    if (!Expect(request, Failure::Cancelled)) return 10;
    request.Method = "POST";
    request.Body = "abc";
    request.RequestBytes = 2;
    if (!Expect(request, Failure::InvalidRequest)) return 11;
    request.RequestBytes = 3;
    if (!Expect(request, Failure::Cancelled)) return 12;
    request.RequestBytes = 16 * MiB;
    request.ResponseBytes = 64 * MiB + 1;
    if (!Expect(request, Failure::InvalidRequest)) return 13;
    std::cout << "HTTP request and response budgets verified\n";
    return 0;
}

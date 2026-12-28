// HttpServer: a small web server on this machine for the tests of a video's URL, with a folder's files, as a server
// that answers in ranges gives them, as one that doesn't, and as a stream whose length nobody says. POSIX sockets:
// built for Android.
module;

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

export module imlui.test.http_server;

import std;

export namespace imlui::test {

class HttpServer {
public:
    enum class Answers {
        Parts,   ///< in ranges, when asked for one
        Whole,   ///< always the whole file
        Endless, ///< the same, and it doesn't say how long it is
    };

    explicit HttpServer(std::filesystem::path folder);
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;
    HttpServer(HttpServer&&) = delete;
    HttpServer& operator=(HttpServer&&) = delete;

    /// Where `file` of the folder is had.
    [[nodiscard]] std::string url(std::string_view file, Answers answers) const;
    /// The requests so far.
    [[nodiscard]] int requests() const { return m_requests; }

private:
    void serve() const;
    void answer(int connection) const;

    std::filesystem::path m_folder;
    int m_socket = -1;
    int m_port = 0;
    mutable std::atomic<int> m_requests = 0;
    std::atomic<bool> m_ends = false;
    std::thread m_thread;
};

} // namespace imlui::test

module :private;

namespace imlui::test {

HttpServer::HttpServer(std::filesystem::path folder)
    : m_folder{std::move(folder)}, m_socket{::socket(AF_INET, SOCK_STREAM, 0)} {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof address;
    auto* const any = reinterpret_cast<sockaddr*>(&address);
    if (bind(m_socket, any, size) != 0 || listen(m_socket, 16) != 0 || getsockname(m_socket, any, &size) != 0)
        throw std::runtime_error{"no port for the test's server"};
    m_port = ntohs(address.sin_port);
    m_thread = std::thread{[this] { serve(); }};
}

HttpServer::~HttpServer() {
    m_ends = true;
    m_thread.join();
    close(m_socket);
}

std::string HttpServer::url(std::string_view file, Answers answers) const {
    return std::format("http://127.0.0.1:{}/{}/{}", m_port, static_cast<int>(answers), file);
}

void HttpServer::serve() const {
    while (!m_ends) {
        pollfd waits{.fd = m_socket, .events = POLLIN, .revents = 0};
        if (poll(&waits, 1, 20) <= 0) continue;
        const int connection = accept(m_socket, nullptr, nullptr);
        if (connection < 0) continue;
        // One after the other: a clip is small enough to be sent at once, so none waits for another.
        timeval longest{.tv_sec = 5, .tv_usec = 0};
        setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &longest, sizeof longest);
        setsockopt(connection, SOL_SOCKET, SO_SNDTIMEO, &longest, sizeof longest);
        answer(connection);
        close(connection);
    }
}

void HttpServer::answer(int connection) const {
    std::string request;
    while (!request.contains("\r\n\r\n")) {
        std::array<char, 4096> some{};
        const ssize_t size = recv(connection, some.data(), some.size(), 0);
        if (size <= 0) return;
        request.append(some.data(), static_cast<std::size_t>(size));
    }
    ++m_requests;
    // GET /1/plain.mp4 HTTP/1.1
    const std::size_t path = request.find('/');
    const auto answers = static_cast<Answers>(request.at(path + 1) - '0');
    const std::string name = request.substr(path + 3, request.find(' ', path) - path - 3);
    std::ifstream file{m_folder / name, std::ios::binary};
    const std::string bytes{std::istreambuf_iterator<char>{file}, {}};
    std::string head = "HTTP/1.1 200 OK\r\n";
    std::size_t from = 0;
    std::size_t end = bytes.size();
    std::ranges::transform(request, request.begin(), [](unsigned char c) { return std::tolower(c); });
    constexpr std::string_view range = "range: bytes=";
    if (const std::size_t asked = request.find(range); answers == Answers::Parts && asked != std::string::npos) {
        const char* const last = request.data() + request.size();
        const auto [after, _] = std::from_chars(request.data() + asked + range.size(), last, from);
        if (std::size_t to = 0; std::from_chars(after + 1, last, to).ec == std::errc{}) end = std::min(end, to + 1);
        if (from < end)
            head = std::format("HTTP/1.1 206 Partial Content\r\nContent-Range: bytes {}-{}/{}\r\n", from, end - 1,
                               bytes.size());
        else
            head = "HTTP/1.1 416 Range Not Satisfiable\r\n";
        from = std::min(from, end);
    }
    if (bytes.empty()) head = "HTTP/1.1 404 Not Found\r\n";
    if (answers != Answers::Endless) head += std::format("Content-Length: {}\r\n", end - from);
    if (answers == Answers::Parts) head += "Accept-Ranges: bytes\r\n";
    const std::string whole = head + "Connection: close\r\n\r\n" + bytes.substr(from, end - from);
    for (std::size_t sent = 0; sent < whole.size();) {
        const ssize_t size = send(connection, whole.data() + sent, whole.size() - sent, MSG_NOSIGNAL);
        if (size <= 0) return;
        sent += static_cast<std::size_t>(size);
    }
    shutdown(connection, SHUT_WR);
}

} // namespace imlui::test

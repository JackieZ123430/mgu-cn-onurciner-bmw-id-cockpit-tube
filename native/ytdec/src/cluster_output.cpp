#include "cluster_output.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <sys/un.h>
#include <unistd.h>

namespace ytdec {
namespace {
const char kSocket[] = "/dev/shm/cluster-render/render.sock";
const uint32_t kRef = 1;

void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
void put64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (i * 8));
}
int64_t mono_ms()
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
}  // namespace

ClusterOutput::~ClusterOutput() { disconnect(); }

void ClusterOutput::disconnect()
{
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

bool ClusterOutput::send_all(const uint8_t *data, size_t len)
{
    size_t at = 0;
    while (at < len) {
        const ssize_t n = ::send(fd_, data + at, len - at, MSG_NOSIGNAL);
        if (n > 0) { at += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        return false;
    }
    return true;
}

void ClusterOutput::drain_events()
{
    if (fd_ < 0) return;
    uint8_t buf[8192];
    for (;;) {
        const ssize_t n = recv(fd_, buf, sizeof buf, MSG_DONTWAIT);
        if (n > 0) continue;
        if (n == 0) disconnect();
        return;
    }
}

bool ClusterOutput::send_json(const std::string &json)
{
    std::vector<uint8_t> msg(5 + json.size());
    put32(msg.data(), (uint32_t)(1 + json.size()));
    msg[4] = 'J';
    memcpy(msg.data() + 5, json.data(), json.size());
    return send_all(msg.data(), msg.size());
}

bool ClusterOutput::connect_service(std::string *err)
{
    disconnect();
    fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd_ < 0) { *err = std::string("cluster-render socket: ") + strerror(errno); return false; }
    struct timeval timeout = {1, 0};
    setsockopt(fd_, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, kSocket, sizeof addr.sun_path - 1);
    if (connect(fd_, (struct sockaddr *)&addr, sizeof addr) != 0) {
        *err = std::string("cluster-render unavailable: ") + strerror(errno);
        disconnect();
        return false;
    }
    if (!send_json("{\"op\":\"hello\",\"app\":\"RideTube\",\"proto\":1}") ||
        !send_json("{\"op\":\"layer\",\"ref\":1,\"target\":\"map\",\"kind\":\"video\",\"vw\":" +
                   std::to_string(w_) + ",\"vh\":" + std::to_string(h_) +
                   ",\"fps\":16,\"contend\":1,\"stall_ms\":6000}")) {
        *err = std::string("cluster-render setup: ") + strerror(errno);
        disconnect();
        return false;
    }
    return true;
}

bool ClusterOutput::open(uint32_t w, uint32_t h, std::string *err)
{
    if (w != 1088 || h != 480) {
        *err = "cluster output requires the iDrive 7 map size 1088x480";
        return false;
    }
    w_ = w; h_ = h; active_ = true;
    atlas_.resize(frame_size());
    return connect_service(err);
}

bool ClusterOutput::send_frame(const uint8_t *atlas, std::string *err)
{
    const size_t pixels = frame_size();
    uint8_t header[19];
    put32(header, (uint32_t)(1 + 4 + 8 + 2 + pixels));
    header[4] = 'F';
    put32(header + 5, kRef);
    put16(header + 17, 0);  // no dirty rectangles: whole 4:2:0 atlas
    const auto write = [&]() {
        put64(header + 9, ++frame_id_);
        return send_all(header, sizeof header) && send_all(atlas, pixels);
    };
    if (write()) return true;

    *err = std::string("cluster-render frame: ") + strerror(errno);
    disconnect();
    // Reconnect creates a fresh layer; retry the current frame once.
    if (!connect_service(err)) return false;
    if (write()) return true;
    *err = std::string("cluster-render frame retry: ") + strerror(errno);
    disconnect();
    return false;
}

bool ClusterOutput::write_i420(const uint8_t *frame, std::string *err)
{
    if (!active_) return true;
    const int64_t now = mono_ms();
    if (last_frame_ms_ >= 0 && now - last_frame_ms_ < 62) return true;
    const size_t ysize = (size_t)w_ * h_;
    const size_t csize = ysize / 4;
    memcpy(atlas_.data(), frame, ysize);
    const uint8_t *u = frame + ysize, *v = u + csize;
    uint8_t *uv = atlas_.data() + ysize;
    const size_t cw = w_ / 2;
    for (size_t row = 0; row < h_ / 2; row++) {
        memcpy(uv + row * w_, u + row * cw, cw);
        memcpy(uv + row * w_ + cw, v + row * cw, cw);
    }
    if (fd_ < 0 && !connect_service(err)) return false;
    if (!send_frame(atlas_.data(), err)) return false;
    drain_events();
    last_frame_ms_ = now;
    return true;
}

void ClusterOutput::active(bool on)
{
    if (active_ == on) return;
    active_ = on;
    if (on) last_frame_ms_ = -1;
    if (fd_ >= 0) {
        const std::string msg = std::string("{\"op\":\"set\",\"ref\":1,\"visible\":") + (on ? "1}" : "0}");
        if (!send_json(msg)) disconnect();
    }
}

}  // namespace ytdec

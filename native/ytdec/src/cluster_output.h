#ifndef YTDEC_CLUSTER_OUTPUT_H
#define YTDEC_CLUSTER_OUTPUT_H

#include "frame_output.h"

#include <vector>

namespace ytdec {

/* cluster-render protocol v1 client for the iDrive 7 central map target. */
class ClusterOutput : public FrameOutput {
public:
    ~ClusterOutput() override;
    bool open(uint32_t w, uint32_t h, std::string *err);
    uint32_t w() const override { return w_; }
    uint32_t h() const override { return h_; }
    size_t frame_size() const override { return (size_t)w_ * h_ * 3 / 2; }
    bool write_i420(const uint8_t *frame, std::string *err) override;
    void active(bool on) override;

private:
    bool connect_service(std::string *err);
    bool send_json(const std::string &json);
    bool send_all(const uint8_t *data, size_t len);
    bool send_frame(const uint8_t *atlas, std::string *err);
    void drain_events();
    void disconnect();

    int fd_ = -1;
    uint32_t w_ = 0, h_ = 0;
    uint64_t frame_id_ = 0;
    int64_t last_frame_ms_ = -1;
    bool active_ = true;
    std::vector<uint8_t> atlas_;
};

}  // namespace ytdec

#endif

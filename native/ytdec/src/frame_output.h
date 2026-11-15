/* Where decoded I420 frames go. */
#ifndef YTDEC_FRAME_OUTPUT_H
#define YTDEC_FRAME_OUTPUT_H

#include <stddef.h>
#include <stdint.h>
#include <string>

namespace ytdec {

class FrameOutput {
public:
    virtual ~FrameOutput() {}
    virtual uint32_t w() const = 0;
    virtual uint32_t h() const = 0;
    virtual size_t frame_size() const = 0;
    virtual bool write_i420(const uint8_t *frame, std::string *err) = 0;
    virtual void active(bool on) { (void)on; }
};

}  // namespace ytdec

#endif

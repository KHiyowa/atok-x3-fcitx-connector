#ifndef ATOK_FCITX_WAYLAND_DETAIL_ANCHOR_H
#define ATOK_FCITX_WAYLAND_DETAIL_ANCHOR_H

struct wl_display;

namespace atok {

class DetailAnchorConnection {
public:
    explicit DetailAnchorConnection(wl_display *borrowed);
    ~DetailAnchorConnection();
    DetailAnchorConnection(const DetailAnchorConnection &) = delete;
    DetailAnchorConnection &operator=(const DetailAnchorConnection &) = delete;
    DetailAnchorConnection(DetailAnchorConnection &&) = delete;
    DetailAnchorConnection &operator=(DetailAnchorConnection &&) = delete;

    void setWanted(bool wanted);
    bool mapped() const;

private:
    struct Impl;
    Impl *impl_;
};

} // namespace atok

#endif

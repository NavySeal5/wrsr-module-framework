#pragma once
#include "transformer.hpp"
#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>
// Game view overlay logic on plain data. No game pointer and no window dependency.
namespace mbf::transformer {
// D3D row vectors: clip = point * view * projection.
inline Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (std::size_t r = 0; r < 4; ++r)
        for (std::size_t c = 0; c < 4; ++c)
            for (std::size_t k = 0; k < 4; ++k)
                out[r * 4 + c] += a[r * 4 + k] * b[k * 4 + c];
    return out;
}
struct Screen {
    float x{}, y{};
    bool visible{};
    float dx{}, dy{}; // Unit direction from the screen centre if the point is not visible.
};
inline Screen project(const Matrix& viewProjection, Point p, float width, float height) {
    const auto row = [&](std::size_t i) {
        const auto& m = viewProjection;
        return p.x * m[i] + p.y * m[4 + i] + p.z * m[8 + i] + m[12 + i];
    };
    const auto x = row(0), y = row(1), w = row(3);
    Screen out;
    const bool front = w > 0.001F;
    if (front) {
        out.x = (x / w + 1) * width / 2;
        out.y = (1 - y / w) * height / 2;
        out.visible = out.x >= 0 && out.x <= width && out.y >= 0 && out.y <= height;
    }
    if (!out.visible) {
        // Behind the camera, the division changes the sign. Use the clip values there.
        out.dx = front ? out.x - width / 2 : x * width;
        out.dy = front ? out.y - height / 2 : -y * height;
        const auto length = std::hypot(out.dx, out.dy);
        if (!std::isfinite(length) || length < 1e-6F)
            out.dx = 0, out.dy = 1;
        else
            out.dx /= length, out.dy /= length;
    }
    return out;
}
struct Marker {
    Point world{};
    unsigned spot{};
    bool bright{};     // Free and accepting in pick mode. The installed spot in hover mode.
    std::string label; // Shown for the pointed or the highlighted marker.
};
// The nearest marker within the radius. A bright marker has priority over a grey marker.
inline std::size_t hit(const std::vector<Marker>& markers, const std::vector<Screen>& at, float x, float y,
                       float radius) {
    std::size_t best = markers.size();
    float distance = 0;
    for (std::size_t i = 0; i < markers.size() && i < at.size(); ++i) {
        if (!at[i].visible)
            continue;
        const auto d = std::hypot(at[i].x - x, at[i].y - y);
        if (d > radius)
            continue;
        const bool better = best == markers.size() || (markers[i].bright && !markers[best].bright) ||
                            (markers[i].bright == markers[best].bright && d < distance);
        if (better)
            best = i, distance = d;
    }
    return best;
}
// Pick mode. The click is the release of a press that started after the start.
class Pick {
  public:
    static constexpr unsigned patience = 30; // Input refreshes without a drawn frame.
    void start() {
        state_ = State::wait;
        idle_ = 0;
    }
    void stop() {
        if (active())
            drain_ = true;
        state_ = State::idle;
    }
    bool active() const {
        return state_ != State::idle;
    }
    // Call once on each input refresh. Returns true if the game must not get the left button.
    bool input(bool down) {
        if (active() && ++idle_ > patience)
            stop();
        down_ = down;
        if (active())
            return true;
        // After the end, hold the button back until its release.
        const bool consume = drain_ && down;
        drain_ = drain_ && down;
        return consume;
    }
    // Call once on each drawn frame. 'current' is false if the building state changed. True is a click.
    bool frame(bool current) {
        idle_ = 0;
        if (!active())
            return false;
        if (!current) {
            stop();
            return false;
        }
        if (state_ == State::wait && !down_)
            state_ = State::armed;
        else if (state_ == State::armed && down_)
            state_ = State::pressed;
        else if (state_ == State::pressed && !down_) {
            state_ = State::armed;
            return true;
        }
        return false;
    }

  private:
    enum class State { idle, wait, armed, pressed };
    State state_{State::idle};
    unsigned idle_{};
    bool down_{}, drain_{};
};
// The panel renews the highlight on each of its frames.
struct Hover {
    static constexpr unsigned life = 5;
    unsigned left{};
    void renew() {
        left = life;
    }
    bool frame() {
        if (!left)
            return false;
        --left;
        return true;
    }
};
} // namespace mbf::transformer

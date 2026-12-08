#include "drugie/app/EventLane.hpp"

#include <algorithm>
#include <climits>

#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/AlphaRenderer.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app::lane {

using core::TimeMs;
using ui::Rect;
using ui::TextStyle;
namespace th = theme;

namespace {
constexpr float kCapsuleW = 12.f;

std::string hhmm(TimeMs t) {
    const std::string s = core::formatLocalDateTime(t);
    std::string out = s.substr(s.size() - 5);
    return out[0] == '0' ? out.substr(1) : out;  // 9:15
}
}  // namespace

void drawTimed(ui::Renderer& r, const std::vector<Span>& spans, TimeMs day, TimeMs end,
               const std::function<float(TimeMs)>& yOf, const std::function<float(TimeMs)>& yEnd, float laneLeft,
               float laneRight, const std::function<float(const Span&)>& opacity,
               const std::function<void(const Span&, const Rect&)>& hit) {
    const float lh = r.lineHeight(TextStyle::Body), capH = r.lineHeight(TextStyle::Caption);
    // Timed events: overlapping ones stand in columns stepping left from the axis.
    struct Placed {
        const Span* s;
        int col = 0, cluster = 0;
        float ys = 0.f, ye = 0.f;
    };
    std::vector<Placed> placed;
    std::vector<TimeMs> colEnd;
    std::vector<int> clusterCols;
    TimeMs clusterEnd = INT64_MIN;
    for (const Span& s : spans) {
        if (s.allDay) continue;
        if (clusterCols.empty() || s.start >= clusterEnd) {
            colEnd.clear();
            clusterCols.push_back(0);
            clusterEnd = s.end;
        } else {
            clusterEnd = std::max(clusterEnd, s.end);
        }
        int col = 0;
        while (col < static_cast<int>(colEnd.size()) && colEnd[static_cast<std::size_t>(col)] > s.start) ++col;
        if (col == static_cast<int>(colEnd.size())) colEnd.push_back(s.end);
        else colEnd[static_cast<std::size_t>(col)] = s.end;
        clusterCols.back() = std::max(clusterCols.back(), col + 1);
        const float ys = yOf(std::max(s.start, day));
        placed.push_back({&s, col, static_cast<int>(clusterCols.size()) - 1, ys,
                          std::max(yEnd(std::min(std::max(s.end, s.start), end)), ys + 8.f)});
    }
    struct Flag {
        const Placed* p;
        Rect capsule;
        float left;
    };
    std::vector<Flag> flags;
    for (const Placed& p : placed) {
        const Span& s = *p.s;
        ui::AlphaRenderer t(r, opacity(s));
        const std::string when = hhmm(s.start) + " · " + widgets::durationLabel(s.end - s.start);
        const bool alone = clusterCols[static_cast<std::size_t>(p.cluster)] == 1;
        const float innerW = laneRight - laneLeft - 20.f;
        const bool inside = alone && p.ye - p.ys >= lh + capH + 10.f && r.measureText(s.title, TextStyle::Body).x <= innerW &&
                            r.measureText(when, TextStyle::Caption).x <= innerW;
        if (inside) {  // wide, labelled inside
            const Rect cap{laneLeft, p.ys, laneRight - laneLeft, p.ye - p.ys};
            t.fillRoundedRect(cap, std::min(14.f, std::min(cap.w, cap.h) / 2.f), s.color.withAlpha(56));
            t.fillRoundedRect({cap.x + 5.f, cap.y + 5.f, 4.f, cap.h - 10.f}, 2.f, s.color);
            t.drawText(when, {cap.x + 16.f, cap.y + 5.f}, TextStyle::Caption, th::kTextMuted);
            t.drawText(s.title, {cap.x + 16.f, cap.y + 5.f + capH}, TextStyle::Body, th::kText);
            hit(s, cap);
            continue;
        }
        const float right = laneRight - static_cast<float>(p.col) * (kCapsuleW + 4.f);
        const Rect cap{right - kCapsuleW, p.ys, kCapsuleW, p.ye - p.ys};
        t.fillRoundedRect(cap, kCapsuleW / 2, s.color.withAlpha(190));
        hit(s, cap.inset(-4.f, 0.f));
        const int cols = clusterCols[static_cast<std::size_t>(p.cluster)];
        flags.push_back({&p, cap, laneRight - static_cast<float>(cols) * (kCapsuleW + 4.f) + 4.f});
    }
    // Flags: a line at the start, the time above it, the name and length below
    // (pushed down while the one above is still in the way).
    float freeY = -1e9f;
    for (const Flag& f : flags) {
        const Span& s = *f.p->s;
        ui::AlphaRenderer t(r, opacity(s));
        const float ly = std::max(f.capsule.y, freeY + capH + 2.f);
        const float textRight = f.left - 6.f;
        const ui::Color ink = th::kTextMuted;
        if (ly > f.capsule.y + 0.5f) t.drawLine({f.capsule.x, f.capsule.y}, {f.capsule.x - 6.f, ly}, 1.2f, ink);
        t.drawLine({laneLeft, ly}, {ly > f.capsule.y + 0.5f ? f.capsule.x - 6.f : f.capsule.x, ly}, 1.2f, ink);
        const std::string time = hhmm(s.start);
        t.drawText(time, {textRight - r.measureText(time, TextStyle::Caption).x, ly - capH - 1.f}, TextStyle::Caption,
                   th::kText);
        t.drawText(ui::ellipsize(r, s.title, TextStyle::Body, std::max(20.f, textRight - laneLeft)), {laneLeft, ly + 2.f},
                   TextStyle::Body, th::kText);
        const std::string dur = widgets::durationLabel(s.end - s.start);
        t.drawText(dur, {textRight - r.measureText(dur, TextStyle::Caption).x, ly + 2.f + lh}, TextStyle::Caption,
                   th::kTextMuted);
        hit(s, {laneLeft, ly - capH - 1.f, textRight - laneLeft, capH + 3.f + lh + capH});
        freeY = ly + 2.f + lh + capH;
    }
}

}  // namespace drugie::app::lane

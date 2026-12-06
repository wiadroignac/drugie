#pragma once
// A mind map (or one thought) drawn as a fractal of branches (FractalLayout).
//
//   tap a thought        open the map of branches growing from it (without the
//                        branch it came from) - a new layout, not a zoom
//   tap the centre       details: text, links and notes of the thought
//   long-press thought   actions: add branch, rename, details, delete
//   +                    add a branch to the centre

#include <vector>

#include "drugie/app/FractalLayout.hpp"
#include "drugie/app/Screen.hpp"

namespace drugie::app {

class FractalScreen final : public Screen {
public:
    FractalScreen(App& app, core::ObjectId id) : Screen(app, std::move(id)) {}

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;

private:
    int nodeAt(ui::Vec2 p) const;
    void showActions(const core::ObjectId& id, bool isCenter);

    std::vector<fractal::Node> nodes_;
    std::vector<std::pair<int, ui::Rect>> labels_;  // node index -> label rect (tappable too)
    ui::Rect back_{}, info_{}, fab_{}, notes_{};
};

}  // namespace drugie::app

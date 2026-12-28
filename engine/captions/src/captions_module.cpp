// Made by AI
#include "accursed/captions/captions.hpp"

#include <algorithm>
#include <cmath>

#include "accursed/audio/audio.hpp"
#include "accursed/input/input.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double stays = 2;             // seconds a line can still be read after its sound
constexpr std::size_t mostLines = 6;
constexpr int smallestText = 16;        // pixels
constexpr double textPart = 1.0 / 36;   // of the picture's height
constexpr const char* turns = "captions"; // the action that shows or hides them

class CaptionsModule final : public Module, public Captions {
public:
    explicit CaptionsModule(bool shown) : shown_(shown) {}

    ModuleInfo info() const override {
        return {"AI_accursed-captions", {0, 1}, {{"captions", {1, 0}}}, {{"audio", {1, 0}}, {"input", {1, 0}}, {"platform", {1, 0}}, {"rendering", {1, 8}}}};
    }

    void start(Kernel& kernel) override {
        audio_ = &kernel.get<Audio>();
        platform_ = &kernel.get<Platform>();
        rendering_ = &kernel.get<Rendering>();
        keys_ = kernel.messages().subscribe<ActionChanged>([this](const ActionChanged& change) {
            if (change.down && change.action == turns) shown_ = !shown_;
        });
        kernel.provide<Captions>(*this);
    }

    void update(double seconds) override {
        listen(seconds);
        draw();
    }

    void stop() noexcept override {
        keys_.reset();
        lines_.clear();
        drawn_.clear();
        picture_.reset();
        rendering_ = nullptr;
    }

    void show(bool shown) override { shown_ = shown; }
    bool shown() const override { return shown_; }
    void showDistances(bool shown) override { distances_ = shown; }
    const std::vector<CaptionLine>& lines() const override { return lines_; }

private:
    // Sounds with the same text share a line, which tells about the loudest one.
    void listen(double seconds) {
        for (auto& line : lines_) line.left -= seconds;
        std::vector<CaptionLine> now;
        for (const auto& heard : audio_->heard()) {
            if (heard.loudness <= 0 && !distances_) continue;
            const Sound& sound = audio_->sounds().at(heard.sound);
            const CaptionLine line{sound.text(), heard.loudness, heard.side, heard.distance, sound.volume, stays};
            const auto same = std::find_if(now.begin(), now.end(), [&](const CaptionLine& other) { return other.text == line.text; });
            if (same == now.end()) now.push_back(line);
            else if (line.loudness > same->loudness || (line.loudness == same->loudness && line.distance < same->distance)) *same = line;
        }
        // Lines keep their place, and new ones come below them.
        for (const auto& line : now) {
            const auto same = std::find_if(lines_.begin(), lines_.end(), [&](const CaptionLine& other) { return other.text == line.text; });
            if (same == lines_.end()) lines_.push_back(line);
            else *same = line;
        }
        std::erase_if(lines_, [](const CaptionLine& line) { return line.left <= 0; });
    }

    void draw() {
        const WindowSize size = platform_->windowSize();
        std::vector<CaptionLine> wanted = shown_ ? lines_ : std::vector<CaptionLine>{};
        while (wanted.size() > mostLines) {
            wanted.erase(std::min_element(wanted.begin(), wanted.end(), [](const CaptionLine& a, const CaptionLine& b) { return a.loudness < b.loudness; }));
        }
        if (wanted.empty() || size.height <= 0) {
            if (picture_) rendering_->setPicture("captions", nullptr, 0, 0);
            picture_.reset();
            drawn_.clear();
            return;
        }
        const int height = std::max(smallestText, static_cast<int>(size.height * textPart));
        // Only drawn again when it would look different.
        std::string looks = std::to_string(height) + (distances_ ? "d" : "");
        for (const auto& line : wanted) {
            looks += "|" + line.text + "," + std::to_string(std::lround(line.loudness * 100)) + "," + std::to_string(std::lround(line.side * 3));
            if (distances_) looks += "," + std::to_string(std::lround(line.distance * 10)) + "," + std::to_string(std::lround(line.volume * 10));
        }
        if (looks != drawn_) {
            picture_ = std::make_shared<const Image>(captionPicture(wanted, height, distances_));
            drawn_ = std::move(looks);
        }
        const int edge = height / 2;
        rendering_->setPicture("captions", picture_, std::max(size.width - picture_->width - edge, 0), std::max(size.height - picture_->height - edge, 0));
    }

    bool shown_, distances_ = false;
    Audio* audio_ = nullptr;
    Platform* platform_ = nullptr;
    Rendering* rendering_ = nullptr;
    std::vector<CaptionLine> lines_;
    std::string drawn_;
    std::shared_ptr<const Image> picture_;
    Subscription keys_;
};

} // namespace

std::unique_ptr<Module> makeCaptions(bool shown) { return std::make_unique<CaptionsModule>(shown); }

} // namespace accursed

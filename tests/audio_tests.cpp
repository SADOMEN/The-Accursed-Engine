// Made by AI
// Sounds: how far they reach, reading files, captions, and sounds in a game's text files.

#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>

#include "accursed/animation/animation.hpp"
#include "accursed/audio/audio.hpp"
#include "accursed/captions/captions.hpp"
#include "accursed/ai/ai.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/world_module.hpp"
#include "check.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

bool about(double a, double b) { return std::abs(a - b) < 1e-6; }

// Writes down what it is asked to play.
struct Log {
    struct One {
        bool loops = false;
        double from = 0, loudness = -1, side = 0;
    };
    std::map<PlayId, One> playing;
    int started = 0;
};
class LogOutput final : public AudioOutput {
public:
    explicit LogOutput(std::shared_ptr<Log> log) : log_(std::move(log)) {}
    void play(PlayId id, std::shared_ptr<const SoundClip>, bool loops, double from) override {
        log_->playing[id] = {loops, from};
        ++log_->started;
    }
    void place(PlayId id, double loudness, double side) override {
        log_->playing.at(id).loudness = loudness;
        log_->playing.at(id).side = side;
    }
    void stop(PlayId id) override { log_->playing.erase(id); }

private:
    std::shared_ptr<Log> log_;
};

std::shared_ptr<const SoundClip> clipOf(double seconds) {
    return std::make_shared<const SoundClip>(SoundClip{1000, std::vector<std::int16_t>(static_cast<std::size_t>(seconds * 1000), 100)});
}

struct Hall {
    Kernel kernel;
    std::shared_ptr<Log> log = std::make_shared<Log>();
    Hall() {
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        auto audio = makeAudio("log");
        dynamic_cast<Audio&>(*audio).outputs().add("log", [this] { return std::make_unique<LogOutput>(log); });
        kernel.add(std::move(audio));
        kernel.start();
        kernel.get<World>().createScene("hall", EnvironmentChoice{.environment = "3D"});
        audio_().setSounds({{.name = "bell", .volume = 10, .clip = clipOf(2)}, {.name = "ghost", .volume = 10, .seconds = 1}});
        audio_().setListener({"hall", {0, 0, 0}, {1, 0, 0}});
    }
    Audio& audio_() { return kernel.get<Audio>(); }
    Scene& scene() { return *kernel.get<World>().findScene("hall"); }
};

std::string number(std::uint32_t value, int size) {
    std::string bytes;
    for (int i = 0; i < size; ++i) bytes += static_cast<char>(value >> (8 * i) & 0xFF);
    return bytes;
}
std::string wav(int kind, int channels, int bits, const std::string& samples) {
    const std::string format = number(static_cast<std::uint32_t>(kind), 2) + number(static_cast<std::uint32_t>(channels), 2) + number(8000, 4) + number(0, 4) + number(0, 2) + number(static_cast<std::uint32_t>(bits), 2);
    const std::string parts = "fmt " + number(16, 4) + format + "LIST" + number(3, 4) + "abc" + number(0, 1) + "data" + number(static_cast<std::uint32_t>(samples.size()), 4) + samples;
    return "RIFF" + number(static_cast<std::uint32_t>(parts.size() + 4), 4) + "WAVE" + parts;
}

void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

struct Game {
    fs::path folder = ownFolder("accursed-audio-test");
    Game() { fs::remove_all(folder); }
    ~Game() {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
};

const std::string field = "environment = 3D\ngravity = 0, 0, 0\n";

} // namespace

int main() {
    test("a sound fades evenly until its volume ends", [] {
        CHECK(about(loudnessAt(0, 10), 1));
        CHECK(about(loudnessAt(5, 10), 0.5));
        CHECK(about(loudnessAt(9, 10), 0.1));
        CHECK(loudnessAt(10, 10) == 0 && loudnessAt(50, 10) == 0);
        CHECK(loudnessAt(0, 0) == 0);
        CHECK(loudnessAt(5, 20) > loudnessAt(5, 10));
    });
    test("a sound only plays inside its radius, and the volume moves the edge", [] {
        Hall hall;
        const ObjectId box = hall.scene().add({{12, 0, 0}, {}});
        const PlayId id = hall.audio_().play("bell", "hall", box, true);
        hall.kernel.update(0.1);
        CHECK(hall.audio_().heard().size() == 1 && hall.audio_().heard()[0].loudness == 0);
        CHECK(about(hall.audio_().heard()[0].distance, 12));
        CHECK(hall.log->playing.empty());
        hall.audio_().setVolume("bell", 24);
        hall.kernel.update(0.1);
        CHECK(hall.log->playing.contains(id) && hall.log->playing[id].loops);
        CHECK(about(hall.log->playing[id].loudness, 0.5) && about(hall.log->playing[id].side, 1));
        CHECK(about(hall.log->playing[id].from, 0.1)); // it went on in silence
        hall.scene().place(box, {{0, 0, 6}, {}});
        hall.kernel.update(0.1);
        CHECK(about(hall.log->playing[id].loudness, 0.75) && about(hall.log->playing[id].side, 0));
        hall.audio_().setVolume("bell", 6);
        hall.kernel.update(0.1);
        CHECK(hall.log->playing.empty());
        CHECK_FAILS(hall.audio_().setVolume("bell", -1), "from 0 to 200");
    });
    test("sounds end by themselves, with their object or with their scene", [] {
        Hall hall;
        Audio& audio = hall.audio_();
        const ObjectId box = hall.scene().add({{1, 0, 0}, {}});
        audio.play("ghost", "hall", box);
        audio.play("bell", "hall", box, true);
        audio.playAt("bell", "hall", {-3, 0, 0});
        hall.kernel.update(0.6);
        CHECK(audio.heard().size() == 3 && hall.log->playing.size() == 2); // the one without a clip makes no sound
        hall.kernel.update(0.6);
        hall.kernel.update(0.6);
        CHECK(audio.heard().size() == 2);
        hall.scene().remove(box);
        hall.kernel.update(0.1);
        CHECK(audio.heard().size() == 1 && audio.heard()[0].side < -0.9);
        audio.playAt("bell", "hall", {}, true);
        hall.kernel.update(0.05);
        hall.kernel.get<World>().removeScene("hall");
        CHECK(hall.log->playing.empty());
        hall.kernel.update(0.1);
        CHECK(audio.heard().empty());
    });
    test("mistakes with sounds are named", [] {
        Hall hall;
        CHECK_FAILS(hall.audio_().playAt("horn", "hall", {}), "no sound named 'horn'");
        CHECK_FAILS(hall.audio_().playAt("bell", "cave", {}), "no scene named 'cave'");
        CHECK_FAILS(hall.audio_().play("bell", "hall", 99), "no object 99");
        CHECK_FAILS(hall.audio_().setSounds({{.name = "a"}, {.name = "a"}}), "two sounds");
        CHECK_FAILS(hall.audio_().setLoudness(2), "from 0 to 1");
    });
    test("wav files of each kind are read, in one channel", [] {
        const SoundClip plain = readWav(wav(1, 1, 16, number(16384, 2) + number(0xC000, 2)));
        CHECK(plain.rate == 8000 && plain.samples.size() == 2);
        CHECK(std::abs(plain.samples[0] - 16384) < 3 && std::abs(plain.samples[1] + 16384) < 3);
        const SoundClip both = readWav(wav(1, 2, 16, number(16384, 2) + number(0, 2)));
        CHECK(both.samples.size() == 1 && std::abs(both.samples[0] - 8192) < 3);
        const SoundClip small_ = readWav(wav(1, 1, 8, number(192, 1) + number(128, 1)));
        CHECK(std::abs(small_.samples[0] - 16384) < 3 && small_.samples[1] == 0);
        CHECK(std::abs(readWav(wav(1, 1, 24, number(0xC00000, 3))).samples[0] + 16384) < 3);
        CHECK(std::abs(readWav(wav(3, 1, 32, number(0x3F000000, 4))).samples[0] - 16384) < 3);
        CHECK_FAILS((void)readWav("hello"), "not a .wav file");
        CHECK_FAILS((void)readWav(wav(1, 1, 16, "")), "no sound in it");
        CHECK_FAILS((void)readWav(wav(2, 1, 4, "abcd")), "16-bit PCM");
        CHECK_FAILS((void)readWav(wav(1, 1, 16, "abcd").substr(0, 30)), "too early");
    });
    test("game files say what makes which sound", [] {
        Game game;
        write(game.folder / "game.txt", "title = T\n[sound hum]\ncaption = Humming\nvolume = 12\n[sound step]\nseconds = 0.2\n[block dirt]\ndig sound = step\n");
        write(game.folder / "scenes/a.txt", field + "[object box]\nsound = beep\nsound every = 3\ntouch sound = hum\n[object p]\ncontrols = player\nstep sound = step\n[sound beep]\n");
        write(game.folder / "sounds/beep.wav", wav(1, 1, 16, std::string(8000, 'a')));
        const GameData data = loadGame(game.folder);
        CHECK(data.sounds.size() == 3);
        CHECK(data.sounds[0].text() == "Humming" && data.sounds[0].volume == 12 && !data.sounds[0].clip);
        CHECK(data.sounds[2].clip && about(data.sounds[2].length(), 0.5) && data.sounds[2].text() == "beep");
        const auto& objects = data.scenes.at("a").objects;
        CHECK(objects[0].sound == "beep" && objects[0].soundEvery == 3 && objects[0].touchSound == "hum" && objects[1].stepSound == "step");
        CHECK(objects[0].body && objects[0].body->kind == BodyKind::sensor);
        CHECK(saveTimes(game.folder).contains(game.folder / "sounds" / "beep.wav"));

        const auto fails = [&](const std::string& text, const std::string& words) {
            write(game.folder / "scenes/a.txt", field + text);
            CHECK_FAILS((void)loadGame(game.folder), words);
        };
        fails("[object box]\nsound = horn\n", "a.txt, line 4: There is no sound named 'horn'");
        fails("[object box]\nsound every = 2\n", "also needs a 'sound'");
        fails("[object box]\nstep sound = step\n", "Only a player or an NPC");
        fails("[sound hum]\n", "already a sound");
        fails("[sound x]\nvolume = 500\n", "from 0 to 200");
        fails("[sound x]\nfile = gone.wav\n", "no file named sounds/gone.wav");
        write(game.folder / "sounds/bad.wav", "nothing");
        fails("[sound bad]\n", "sounds/bad.wav: This is not a .wav file");
    });
    test("a running game plays them, and captions show them", [] {
        Game game;
        write(game.folder / "game.txt", "title = T\n[sound hum]\ncaption = Humming\nvolume = 10\n[sound step]\ncaption = Steps\nseconds = 0.2\n[sound ding]\nvolume = 20\n");
        write(game.folder / "scenes/a.txt", "environment = 3D\n[object box]\nposition = 4, 0, 0\nsound = hum\n[object far]\nposition = 90, 0, 0\nsound = step\n[object coin]\nposition = 0, 0, 2\nwhen touched = disappear\ntouch sound = ding\n[object floor]\nposition = 0, -1, 0\nsize = 50, 1, 50\nbody = still\n[object p]\ncontrols = player\nstep sound = step\n");
        Kernel kernel;
        kernel.add(makeWindowsPlatform({.width = 640, .height = 360, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makePhysics());
        kernel.add(makeRendering());
        kernel.add(makeRigging());
        kernel.add(makeAnimation());
        kernel.add(makeBlocks());
        kernel.add(makeAudio("silent"));
        kernel.add(makeInput());
        kernel.add(makeCaptions());
        kernel.add(makeAi());
        kernel.add(makeAssets());
        kernel.add(makeCommands());
        kernel.add(makeGameParts());
        kernel.add(makeProject(game.folder));
        kernel.start();
        auto& captions = kernel.get<Captions>();
        const auto line = [&](const std::string& text) -> const CaptionLine* {
            for (const auto& each : captions.lines()) {
                if (each.text == text) return &each;
            }
            return nullptr;
        };
        const auto run = [&](int steps) { for (int i = 0; i < steps; ++i) kernel.update(1.0 / 60); };
        run(5);
        CHECK(line("Humming") && std::abs(line("Humming")->loudness - 0.6) < 0.02 && line("Humming")->side > 0.9);
        CHECK(!line("Steps") && !line("ding"));
        const Image with = kernel.get<Rendering>().capture();
        kernel.messages().publish(KeyChanged{"c", true});
        CHECK(!captions.shown());
        run(2);
        const Image without = kernel.get<Rendering>().capture();
        const auto differs = [&](int left, int top, int right, int bottom) {
            int count = 0;
            for (int y = top; y < bottom; ++y) {
                for (int x = left; x < right; ++x) {
                    const auto at = static_cast<std::size_t>((y * with.width + x) * 4);
                    count += std::abs(with.pixels[at] - without.pixels[at]) > 20;
                }
            }
            return count;
        };
        CHECK(differs(400, 300, 640, 360) > 500);
        CHECK(differs(0, 0, 300, 200) == 0);
        captions.showDistances(true);
        run(2);
        CHECK(line("Steps") && line("Steps")->loudness == 0); // too far away, and shown for testing
        captions.showDistances(false);
        run(150);
        kernel.messages().publish(KeyChanged{"w", true});
        run(40);
        kernel.messages().publish(KeyChanged{"w", false});
        CHECK(line("Steps") && line("Steps")->loudness > 0.9);
        CHECK(line("ding")); // the coin is gone, and its sound goes on
        run(200);
        CHECK(!line("Steps") && !line("ding"));
    });
    test("the speakers can be used, where there are any", [] {
        try {
            const auto speakers = makeSpeakers();
            speakers->play(1, clipOf(1), true, 0.5);
            speakers->place(1, 0, -1); // without any loudness, so nobody is startled
            speakers->stop(1);
        } catch (const AudioError& error) {
            CHECK(std::string(error.what()).find("speakers") != std::string::npos || std::string(error.what()).find("starting") != std::string::npos);
        }
    });
    return failures == 0 ? 0 : 1;
}
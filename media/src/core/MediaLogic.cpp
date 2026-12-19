// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/MediaLogic.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>

namespace fluctus::media::core {

namespace {

[[nodiscard]] std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

[[nodiscard]] std::string_view lastPart(std::string_view id) {
    const auto dot = id.rfind('.');
    return dot == std::string_view::npos ? id : id.substr(dot + 1);
}

} // namespace

// -----------------------------------------------------------------------------
// Sources
// -----------------------------------------------------------------------------

int bestSource(std::span<const SourceState> sources) {
    if (sources.empty()) {
        return -1;
    }
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if (sources[i].pinned) {
            return static_cast<int>(i);
        }
    }
    int best = -1;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if (!sources[i].playing) {
            continue;
        }
        if (best < 0 || sources[i].playingSince > sources[static_cast<std::size_t>(best)].playingSince) {
            best = static_cast<int>(i);
        }
    }
    if (best >= 0) {
        return best;
    }
    best = 0;
    for (std::size_t i = 1; i < sources.size(); ++i) {
        if (sources[i].lastActive > sources[static_cast<std::size_t>(best)].lastActive) {
            best = static_cast<int>(i);
        }
    }
    return best;
}

ViewKind viewKind(Mode mode, int sourceCount, int playingCount) {
    if (sourceCount <= 0) {
        return ViewKind::Empty;
    }
    switch (mode) {
    case Mode::Best:
        return ViewKind::Card;
    case Mode::List:
        return ViewKind::List;
    case Mode::Auto:
        break;
    }
    if (playingCount == 1 || sourceCount == 1) {
        return ViewKind::Card;
    }
    return ViewKind::List;
}

std::string sourceKey(std::string_view desktopEntry, std::string_view playerName) {
    return lower(desktopEntry.empty() ? playerName : desktopEntry);
}

bool isKdeConnect(std::string_view busName) {
    constexpr std::string_view prefix = "org.mpris.MediaPlayer2.kdeconnect";
    return busName.starts_with(prefix);
}

bool isBrowserIntegration(std::string_view busName) {
    constexpr std::string_view prefix = "org.mpris.MediaPlayer2.plasma-browser-integration";
    return busName.starts_with(prefix);
}

bool isBrowser(std::string_view key, std::string_view busName) {
    static constexpr std::array<std::string_view, 21> names{
        "firefox", "firefox-esr", "chromium", "chrome", "google-chrome", "brave", "brave-browser",
        "browser", "vivaldi", "vivaldi-stable", "microsoft-edge", "msedge", "librewolf", "zen",
        "zen-browser", "floorp", "waterfox", "epiphany", "falkon", "opera", "plasma-browser-integration",
    };
    const auto known = [](std::string_view name) {
        return std::ranges::find(names, name) != names.end();
    };
    if (known(lower(lastPart(key)))) {
        return true;
    }
    // org.mpris.MediaPlayer2.<player>[.instance…]
    constexpr std::string_view prefix = "org.mpris.MediaPlayer2.";
    if (!busName.starts_with(prefix)) {
        return false;
    }
    std::string_view player = busName.substr(prefix.size());
    player = player.substr(0, player.find('.'));
    return known(lower(player));
}

// -----------------------------------------------------------------------------
// Blocks
// -----------------------------------------------------------------------------

namespace {

constexpr std::array<std::string_view, 10> kCardBlocks{
    "cover", "title", "artist", "album", "scrubber", "times", "controls", "volume", "source", "chips",
};
constexpr std::array<std::string_view, 8> kRowBlocks{
    "cover", "badge", "title", "subtitle", "volume", "prev", "playpause", "next",
};
constexpr std::array<std::string_view, 6> kStripBlocks{
    "cover", "title", "artist", "prev", "playpause", "next",
};

struct Preset {
    std::string_view name;
    std::string_view spec;
};

// parseBlocks appends blocks a spec leaves out, hidden, at the end; a hidden block named here
// keeps its place for when it is turned on. The first preset of each set is its default, and
// the defaults in main.xml are these specs normalised. Volume is never on by default.
constexpr std::array<Preset, 3> kCardPresets{{
    {.name = "full", .spec = "cover,title,artist,album,scrubber,times,controls,-volume,source,chips"},
    {.name = "compact", .spec = "cover,title,artist,scrubber,controls,-volume"},
    {.name = "text", .spec = "title,artist,album,scrubber,times,controls,-volume,source,chips"},
}};
constexpr std::array<Preset, 3> kRowPresets{{
    {.name = "full", .spec = "cover,badge,title,subtitle,-volume,prev,playpause,next"},
    {.name = "compact", .spec = "cover,title,playpause"},
    {.name = "text", .spec = "title,subtitle,playpause"},
}};
constexpr std::array<Preset, 3> kStripPresets{{
    {.name = "compact", .spec = "cover,title,prev,playpause,next"},
    {.name = "full", .spec = "cover,title,artist,prev,playpause,next"},
    {.name = "text", .spec = "title,artist,playpause"},
}};

[[nodiscard]] std::span<const Preset> presetsFor(BlockSet set) {
    switch (set) {
    case BlockSet::Row:
        return kRowPresets;
    case BlockSet::Strip:
        return kStripPresets;
    case BlockSet::Card:
        break;
    }
    return kCardPresets;
}

} // namespace

std::span<const std::string_view> knownBlocks(BlockSet set) {
    switch (set) {
    case BlockSet::Row:
        return kRowBlocks;
    case BlockSet::Strip:
        return kStripBlocks;
    case BlockSet::Card:
        break;
    }
    return kCardBlocks;
}

std::vector<Block> parseBlocks(std::string_view spec, BlockSet set) {
    const auto known = knownBlocks(set);
    std::vector<Block> blocks;
    blocks.reserve(known.size());
    const auto listed = [&blocks](std::string_view id) {
        return std::ranges::any_of(blocks, [id](const Block &b) { return b.id == id; });
    };

    std::size_t start = 0;
    while (start <= spec.size()) {
        const auto comma = spec.find(',', start);
        std::string_view token = spec.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
        while (!token.empty() && std::isspace(static_cast<unsigned char>(token.front())) != 0) {
            token.remove_prefix(1);
        }
        while (!token.empty() && std::isspace(static_cast<unsigned char>(token.back())) != 0) {
            token.remove_suffix(1);
        }
        const bool hidden = token.starts_with('-');
        if (hidden) {
            token.remove_prefix(1);
        }
        if (!token.empty() && std::ranges::find(known, token) != known.end() && !listed(token)) {
            blocks.push_back({.id = std::string(token), .visible = !hidden});
        }
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
    for (const auto id : known) {
        if (!listed(id)) {
            blocks.push_back({.id = std::string(id), .visible = false});
        }
    }
    return blocks;
}

std::string formatBlocks(std::span<const Block> blocks) {
    std::string out;
    for (const auto &block : blocks) {
        if (!out.empty()) {
            out += ',';
        }
        if (!block.visible) {
            out += '-';
        }
        out += block.id;
    }
    return out;
}

std::string presetBlocks(BlockSet set, std::string_view preset) {
    const auto presets = presetsFor(set);
    const auto found = std::ranges::find(presets, preset, &Preset::name);
    const std::string_view spec = found != presets.end() ? found->spec : presets.front().spec;
    return formatBlocks(parseBlocks(spec, set));
}

std::string matchingPreset(BlockSet set, std::string_view spec) {
    const auto blocks = parseBlocks(spec, set);
    for (const auto &preset : presetsFor(set)) {
        if (parseBlocks(preset.spec, set) == blocks) {
            return std::string(preset.name);
        }
    }
    return {};
}

// -----------------------------------------------------------------------------
// Card fitting
// -----------------------------------------------------------------------------

namespace {

constexpr std::array<std::string_view, 6> kDropOrder{"chips", "album", "source", "times", "volume", "artist"};
constexpr double kDropCost = 12.0;
constexpr double kBarAspect = 2.6;
constexpr double kBarMaxHeight = 170.0;
constexpr double kTinyEdge = 150.0;
constexpr double kSideCoverShare = 0.42;
constexpr double kSideMinText = 120.0;

struct Attempt {
    CardFit fit;
    bool valid{true};
};

[[nodiscard]] double textHeight(const std::vector<FitBlock> &blocks, double spacing) {
    double total = 0;
    for (const auto &block : blocks) {
        total += block.height;
    }
    if (blocks.size() > 1) {
        total += spacing * static_cast<double>(blocks.size() - 1);
    }
    return total;
}

/// Drops the next block in drop order; false when nothing is left to drop.
bool dropNext(std::vector<FitBlock> &blocks, std::vector<std::string> &dropped) {
    for (const auto id : kDropOrder) {
        const auto it = std::ranges::find(blocks, id, &FitBlock::id);
        if (it != blocks.end()) {
            dropped.push_back(it->id);
            blocks.erase(it);
            return true;
        }
    }
    return false;
}

[[nodiscard]] Attempt fitColumn(double innerW, double innerH, std::vector<FitBlock> blocks, bool cover, const FitMetrics &m) {
    Attempt attempt;
    attempt.fit.shape = CardShape::Column;
    while (true) {
        const double text = textHeight(blocks, m.spacing);
        if (cover) {
            const double gap = blocks.empty() ? 0.0 : m.spacing;
            attempt.fit.coverSize = std::min(innerW, innerH - text - gap);
            if (attempt.fit.coverSize >= m.minCover) {
                break;
            }
        } else if (text <= innerH) {
            break;
        }
        if (!dropNext(blocks, attempt.fit.dropped)) {
            break;
        }
    }
    if (attempt.fit.coverSize < m.minCover) {
        attempt.fit.coverSize = 0;
    }
    return attempt;
}

[[nodiscard]] Attempt fitSide(double innerW, double innerH, std::vector<FitBlock> blocks, const FitMetrics &m) {
    Attempt attempt;
    attempt.fit.shape = CardShape::Side;
    attempt.fit.coverSize = std::min(innerH, innerW * kSideCoverShare);
    if (attempt.fit.coverSize < m.minCover || innerW - attempt.fit.coverSize - m.spacing < kSideMinText) {
        attempt.valid = false;
        return attempt;
    }
    while (textHeight(blocks, m.spacing) > innerH && dropNext(blocks, attempt.fit.dropped)) {
    }
    return attempt;
}

[[nodiscard]] double score(const Attempt &attempt) {
    if (!attempt.valid) {
        return -std::numeric_limits<double>::infinity();
    }
    return attempt.fit.coverSize - kDropCost * static_cast<double>(attempt.fit.dropped.size());
}

} // namespace

std::span<const std::string_view> dropOrder() {
    return kDropOrder;
}

CardFit fitCard(
    double width,
    double height,
    std::span<const FitBlock> blocks,
    bool coverEnabled,
    CardLayout layout,
    const FitMetrics &metrics
) {
    const double innerW = std::max(0.0, width - metrics.padding * 2);
    const double innerH = std::max(0.0, height - metrics.padding * 2);
    const std::vector<FitBlock> all(blocks.begin(), blocks.end());

    const auto onlyKeep = [&all](CardFit &fit, std::initializer_list<std::string_view> keep) {
        for (const auto &block : all) {
            if (std::ranges::find(keep, block.id) == keep.end()) {
                fit.dropped.push_back(block.id);
            }
        }
    };

    if (layout == CardLayout::Auto && height > 0 && width / height >= kBarAspect && height < kBarMaxHeight) {
        CardFit fit{.shape = CardShape::Bar, .coverSize = coverEnabled ? innerH : 0.0, .dropped = {}};
        onlyKeep(fit, {"title", "artist", "scrubber", "controls"});
        return fit;
    }
    if (std::min(width, height) < kTinyEdge) {
        CardFit fit{.shape = CardShape::Tiny, .coverSize = coverEnabled ? std::min(innerW, innerH) : 0.0, .dropped = {}};
        onlyKeep(fit, {"controls"});
        return fit;
    }

    const Attempt column = fitColumn(innerW, innerH, all, coverEnabled, metrics);
    if (!coverEnabled || layout == CardLayout::Column) {
        return column.fit;
    }
    const Attempt side = fitSide(innerW, innerH, all, metrics);
    if (layout == CardLayout::Side) {
        return side.valid ? side.fit : column.fit;
    }
    const double columnScore = score(column);
    const double sideScore = score(side);
    if (sideScore > columnScore || (sideScore == columnScore && width > height)) {
        return side.fit;
    }
    return column.fit;
}

// -----------------------------------------------------------------------------
// Cover colour
// -----------------------------------------------------------------------------

std::optional<Rgb> dominantColor(std::span<const Rgb> pixels) {
    if (pixels.empty()) {
        return std::nullopt;
    }
    constexpr std::size_t kBuckets = 12;
    struct Bucket {
        double r{0};
        double g{0};
        double b{0};
        double weight{0};
    };
    std::array<Bucket, kBuckets> buckets{};
    double sumR = 0;
    double sumG = 0;
    double sumB = 0;

    for (const auto &px : pixels) {
        sumR += px.r;
        sumG += px.g;
        sumB += px.b;
        const double r = px.r / 255.0;
        const double g = px.g / 255.0;
        const double b = px.b / 255.0;
        const double max = std::max({r, g, b});
        const double min = std::min({r, g, b});
        const double delta = max - min;
        const double saturation = max > 0 ? delta / max : 0.0;
        if (max < 0.2 || saturation < 0.25) {
            continue; // near black, grey or white: no colour to tint with
        }
        double hue = 0;
        if (max == r) {
            hue = std::fmod((g - b) / delta, 6.0);
        } else if (max == g) {
            hue = ((b - r) / delta) + 2.0;
        } else {
            hue = ((r - g) / delta) + 4.0;
        }
        if (hue < 0) {
            hue += 6.0;
        }
        const auto index = std::min(kBuckets - 1, static_cast<std::size_t>(hue / 6.0 * kBuckets));
        const double weight = saturation * saturation * max;
        auto &bucket = buckets.at(index);
        bucket.r += px.r * weight;
        bucket.g += px.g * weight;
        bucket.b += px.b * weight;
        bucket.weight += weight;
    }

    const auto toByte = [](double v) { return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L)); };
    const auto *best = std::ranges::max_element(buckets, {}, &Bucket::weight);
    // Vivid pixels must make up a few percent of the cover before they set its colour.
    if (best->weight >= static_cast<double>(pixels.size()) * 0.03) {
        return Rgb{.r = toByte(best->r / best->weight), .g = toByte(best->g / best->weight), .b = toByte(best->b / best->weight)};
    }
    const auto count = static_cast<double>(pixels.size());
    return Rgb{.r = toByte(sumR / count), .g = toByte(sumG / count), .b = toByte(sumB / count)};
}

} // namespace fluctus::media::core

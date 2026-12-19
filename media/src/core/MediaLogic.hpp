// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Fluctus Media's decisions, free of Qt and Plasma so they can be unit tested: which source is
// "best", whether the widget shows a card or a list, the user's block lists, how a card fits its
// size, the cover's dominant colour, and how a player is named for exclusions.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fluctus::media::core {

// -----------------------------------------------------------------------------
// Sources
// -----------------------------------------------------------------------------

enum class Mode : std::uint8_t { Auto, Best, List };
enum class ViewKind : std::uint8_t { Empty, Card, List };

struct SourceState {
    bool playing{false};
    /// When the source last started playing (any monotonic clock); 0 = never seen playing.
    std::int64_t playingSince{0};
    /// When the source last played, was controlled or appeared.
    std::int64_t lastActive{0};
    bool pinned{false};
};

/// The source to feature: a pinned one, else the one that most recently started playing, else
/// the one used last. -1 when `sources` is empty.
[[nodiscard]] int bestSource(std::span<const SourceState> sources);

/// Auto shows a card while at most one source plays (paused ones become chips), and a list
/// when two or more play or several sit idle. Best is always a card, List always a list.
[[nodiscard]] ViewKind viewKind(Mode mode, int sourceCount, int playingCount);

/// How a player is remembered for exclusions: its desktop entry, else its MPRIS player name,
/// lower-cased.
[[nodiscard]] std::string sourceKey(std::string_view desktopEntry, std::string_view playerName);
/// A phone or computer that KDE Connect mirrors (`org.mpris.MediaPlayer2.kdeconnect…`).
[[nodiscard]] bool isKdeConnect(std::string_view busName);
/// Plasma Browser Integration's player, which mirrors a browser tab the browser may also export itself.
[[nodiscard]] bool isBrowserIntegration(std::string_view busName);
/// A web browser, judged by its source key or bus name.
[[nodiscard]] bool isBrowser(std::string_view key, std::string_view busName);

// -----------------------------------------------------------------------------
// Blocks: the parts of a card, a list row or the panel strip, in the user's order
// -----------------------------------------------------------------------------

enum class BlockSet : std::uint8_t { Card, Row, Strip };

struct Block {
    std::string id;
    bool visible{true};
    friend bool operator==(const Block &, const Block &) = default;
};

/// Every block a set knows, in its default order.
[[nodiscard]] std::span<const std::string_view> knownBlocks(BlockSet set);
/// Reads "cover,title,-album" ('-' = hidden): unknown and repeated ids are dropped and blocks
/// the spec leaves out are appended hidden, so the result always lists every known block once.
[[nodiscard]] std::vector<Block> parseBlocks(std::string_view spec, BlockSet set);
[[nodiscard]] std::string formatBlocks(std::span<const Block> blocks);
/// "full", "compact" or "text"; an unknown name gives the default ("full").
[[nodiscard]] std::string presetBlocks(BlockSet set, std::string_view preset);
/// The preset `spec` equals once normalised, or "" for a custom list.
[[nodiscard]] std::string matchingPreset(BlockSet set, std::string_view spec);

// -----------------------------------------------------------------------------
// Card fitting
// -----------------------------------------------------------------------------

enum class CardLayout : std::uint8_t { Auto, Column, Side };
/// Column: cover above the text. Side: cover left, text right. Bar: a wide, short strip.
/// Tiny: cover and play/pause only.
enum class CardShape : std::uint8_t { Column, Side, Bar, Tiny };

struct FitBlock {
    std::string id;
    double height{0};
};

struct FitMetrics {
    double padding{16};
    double spacing{8};
    /// A cover smaller than this is left out rather than shown as a postage stamp.
    double minCover{56};
};

struct CardFit {
    CardShape shape{CardShape::Column};
    /// Edge of the square cover; 0 = no cover.
    double coverSize{0};
    /// Text blocks left out to make room, in the order they were dropped.
    std::vector<std::string> dropped;
};

/// The order text blocks give way when space runs out. Title, scrubber and controls never do.
[[nodiscard]] std::span<const std::string_view> dropOrder();

/// Lays out a card of `width` x `height`. `blocks` are the visible text blocks (everything but
/// the cover) with their measured heights. Auto tries both layouts and keeps the one with the
/// larger cover, each dropped block costing a little, and turns into a bar or a tiny card when
/// the size calls for it.
[[nodiscard]] CardFit fitCard(
    double width,
    double height,
    std::span<const FitBlock> blocks,
    bool coverEnabled,
    CardLayout layout,
    const FitMetrics &metrics
);

// -----------------------------------------------------------------------------
// Cover colour
// -----------------------------------------------------------------------------

struct Rgb {
    std::uint8_t r{0};
    std::uint8_t g{0};
    std::uint8_t b{0};
    friend bool operator==(const Rgb &, const Rgb &) = default;
};

/// The cover's most prominent vivid colour, or its average when it has none (a greyscale
/// cover tints grey). Empty for no pixels.
[[nodiscard]] std::optional<Rgb> dominantColor(std::span<const Rgb> pixels);

} // namespace fluctus::media::core

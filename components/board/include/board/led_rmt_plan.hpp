// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstddef>
#include <cstdint>

namespace stackchan::board {

// 18 WS2812s, 24 bits each, plus the encoder's reset symbol. One RMT
// symbol is one bit.
inline constexpr std::uint32_t kNekomimiLedCount = 18;
inline constexpr std::uint32_t kWs2812BitsPerLed = 24;
inline constexpr std::uint32_t kNekomimiFrameSymbols = kNekomimiLedCount * kWs2812BitsPerLed + 16;
// ESP-IDF DMA mode splits mem_block_symbols across two ping-pong nodes and
// clocks each node at that full size. Spare entries are zero-duration
// symbols. A 512-symbol block puts 256 real bits in the first node (about
// 10 LEDs, the left ear) and cuts the rest. A 1024-symbol block fits the
// whole frame in the first node and then pads it with zeros, so the strip
// never latches and both ears stay dark. That is what b78d027 did.
inline constexpr std::uint32_t kNekomimiPingPongNodes = 2;
// Non-DMA. The encoder writes real symbols and stops at EOF, with no pad.
// 64 is the led_strip default and is above the ESP32-S3 48-word minimum.
inline constexpr std::uint32_t kNekomimiRmtSymbols = 64;

struct NekomimiRmtPlan {
    std::uint32_t symbols;
    bool dma;
    // True when this plan clocks every LED, including the second ear.
    bool transmits_right_ear;
};

// True only when the first DMA node is exactly one frame. Shorter cuts the
// second ear off. Longer zero-pads the frame and the strip stays dark.
inline constexpr bool rmt_dma_node_holds_clean_frame(std::uint32_t symbols) noexcept {
    if (symbols < kNekomimiPingPongNodes) {
        return false;
    }
    const std::uint32_t per_node = symbols / kNekomimiPingPongNodes;
    return per_node >= kNekomimiFrameSymbols && per_node <= kNekomimiFrameSymbols + 8;
}

// `largest_dma_bytes` is unused. DMA is not a valid way to send this frame
// on ESP-IDF 5.5: the node size cannot match the frame without padding.
inline constexpr NekomimiRmtPlan plan_nekomimi_rmt(std::size_t largest_dma_bytes) noexcept {
    (void)largest_dma_bytes;
    return NekomimiRmtPlan{kNekomimiRmtSymbols, false, true};
}

} // namespace stackchan::board

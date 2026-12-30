#pragma once
/**
 * @file keikoupp/config.hpp
 * @brief ビルドモード設定と共通設定型。
 *
 * 本ライブラリは例外を送出しない設計（frozenchars と同様）。
 * `-fno-exceptions` でもそのままビルドできる。
 *
 * 例: clang++ --target=wasm32-wasip1 --sysroot=/opt/wasi-sdk/share/wasi-sysroot
 *       -fno-exceptions -I include -c src.cpp -o src.o
 */

#include <cstddef>
#include <limits>

namespace keikoupp {

/**
 * @brief 時間の扱い方。サンプルが等間隔か実時間を持つか。
 */
// NOLINTNEXTLINE(readability-identifier-naming) — design doc が定めた公開 API 名 (TimeMode::fixed/realtime)
enum class TimeMode { fixed, realtime };

/**
 * @brief analyzer のコンパイル時固定パラメータ。非型テンプレート用作業。
 */
struct Config {
    double alpha;            ///< EMA 平滑化係数 (0 < alpha <= 1)
    double spike_k;          ///< スパイク検知 CUSUM の感度 k (ノイズ SD 倍)
    double spike_h;          ///< スパイク検知 CUSUM の閾値 h
    double shift_k;          ///< 水準シフト検知 CUSUM の感度 k
    double shift_h;          ///< 水準シフト検知 CUSUM の閾値 h
    std::size_t window;      ///< 回帰窓幅 (点数)
    std::size_t spike_confirm; ///< spike 発火までに要求する連続超過点数
};

namespace detail {

/// @brief double 値が有限（NaN・±Inf でない）かコンパイル時に判定する。
/// @param x 判定対象の値。
/// @return 有限なら true。
constexpr bool finite_d(const double x) noexcept {
    constexpr double max = std::numeric_limits<double>::max();
    return x >= -max && x <= max;  // NaN / ±Inf は比較が false になる
}

/// @brief Config が analyzer の前提条件を満たすかコンパイル時に検証する。
/// @param c 検証対象の設定。
/// @return すべてのフィールドが有限かつ定義域内なら true。
consteval bool valid_config(const Config c) noexcept {
    return finite_d(c.alpha) && c.alpha > 0.0 && c.alpha <= 1.0
        && finite_d(c.spike_k) && c.spike_k >= 0.0
        && finite_d(c.spike_h) && c.spike_h >= 0.0
        && finite_d(c.shift_k) && c.shift_k >= 0.0
        && finite_d(c.shift_h) && c.shift_h >= 0.0
        && c.window >= 2
        && c.spike_confirm > 0;
}

}  // namespace detail

}

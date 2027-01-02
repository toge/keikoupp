#pragma once

// WASI minimal対応: 例外・動的確保を避けるため <algorithm> / <array> / <cmath> /
// <functional> は使わない (std::function は動的確保を伴う)。wasip1 でも hosted ヘッダは
// 利用可能だが、本ライブラリは最小構成でビルドできるよう自前実装を維持する。
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

#include "config.hpp"
#include "event.hpp"

namespace keikoupp {

namespace detail {

/// @brief double の絶対値 (<cmath> を避け WASI minimal でもビルドできるよう自前実装)。
constexpr double fabs_d(double x) noexcept { return x < 0.0 ? -x : x; }

/// @brief double の max (<algorithm> を避け WASI minimal でもビルドできるよう自前実装)。
constexpr double max_d(double a, double b) noexcept { return a < b ? b : a; }

/// @brief NaN 判定 (std::isnan 代替。IEEE 754 では NaN だけが x != x)。
/// @note IEEE 754 準拠が前提。`-ffast-math` / `-ffinite-math-only` では畳み込まれる。
constexpr bool isnan_d(double x) noexcept { return x != x; }

/// @brief 有限値判定 (std::isfinite 代替。NaN / ±Inf では x - x が NaN になる)。
/// @note IEEE 754 準拠が前提。`-ffast-math` / `-ffinite-math-only` では畳み込まれる。
constexpr bool isfinite_d(double x) noexcept { return x - x == 0.0; }

/// @brief std::array の最小代替 (WASI minimal でも動的確保なしで動作するよう自前実装)。
template <typename T, std::size_t N>
struct array {
    T buf_[N]{};
    constexpr T& operator[](std::size_t i) noexcept { return buf_[i]; }
    constexpr T const& operator[](std::size_t i) const noexcept { return buf_[i]; }
};

/// @brief std::conditional_t の最小代替 (<type_traits> を避けるため自前実装)。
template <bool B, typename TrueT, typename FalseT>
struct select_type {
    using type = FalseT;
};
template <typename TrueT, typename FalseT>
struct select_type<true, TrueT, FalseT> {
    using type = TrueT;
};

/// @brief 昇順配列 buf[begin..end) の lower_bound を分岐レスで求める。
/// @return v 以上の最初の位置 (なければ end)。
inline std::size_t lower_bound(const double* const buf, const std::size_t begin,
                               const std::size_t end, const double v) noexcept {
    if (begin >= end) return begin;
    std::size_t base = begin;
    std::size_t len = end - begin;
    while (len > 1) {
        const std::size_t half = len >> 1;
        base += (buf[base + half] < v) ? half : 0;
        len -= half;
    }
    return base + (buf[base] < v);
}

/// @brief 昇順配列 buf[0..n-1] の upper median からの絶対偏差の upper median を返す。
/// @details 絶対偏差は中央値を境に左右 2 本の単調非減少列に分解できるため、
///          2 列の k 番目要素を二分探索で O(log n) に求める。動的確保なし。
inline double abs_dev_median_sorted(const double* const buf, const std::size_t n) noexcept {
    if (n == 0) return std::numeric_limits<double>::quiet_NaN();
    const std::size_t mid = n / 2;
    const double med = buf[mid];
    const std::size_t left_len = mid + 1;
    const std::size_t right_len = n - 1 - mid;
    const std::size_t need = mid + 1;  // 0-indexed upper median までの要素数
    std::size_t lo = (need > right_len) ? (need - right_len) : 0;
    std::size_t hi = (need < left_len) ? need : left_len;
    while (lo < hi) {
        const std::size_t i = (lo + hi + 1) / 2;
        const std::size_t j = need - i;
        // A(i-1) = med - buf[mid + 1 - i], B(j) = buf[mid + 1 + j] - med
        const double a_left = med - buf[mid + 1 - i];
        if (j < right_len && a_left > buf[mid + 1 + j] - med) {
            hi = i - 1;
        } else {
            lo = i;
        }
    }
    const std::size_t i = lo;
    const std::size_t j = need - i;
    if (j == 0) return med - buf[mid + 1 - i];
    const double a_left = med - buf[mid + 1 - i];
    const double b_left = buf[mid + j] - med;
    return a_left > b_left ? a_left : b_left;
}

}  // namespace detail

/// @brief コールバック未指定時に使う、何もしないイベントハンドラ。
struct noop_event_callback {
    void operator()(event, double, double) const noexcept {}
};

/// @brief 固定長リングバッファ。満杯時の push_back は最古要素を上書きする。
/// @details インデックス計算の剰余は分岐で代替する。N は定数のため `% N` は
///          magic mul に展開されるが、分岐の方が 1.7-10% 速い。
template <typename T, std::size_t N>
struct ring_buffer {
    detail::array<T, N> buf_{};
    std::size_t head_ = 0;
    std::size_t size_ = 0;

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    [[nodiscard]] T& front() noexcept { return buf_[head_]; }
    [[nodiscard]] T const& front() const noexcept { return buf_[head_]; }
    [[nodiscard]] T& at(std::size_t i) noexcept {
        std::size_t idx = head_ + i;
        if (idx >= N) idx -= N;
        return buf_[idx];
    }
    [[nodiscard]] T const& at(std::size_t i) const noexcept {
        std::size_t idx = head_ + i;
        if (idx >= N) idx -= N;
        return buf_[idx];
    }

    void push_back(T const& v) noexcept {
        if (size_ == N) {
            buf_[head_] = v;
            if (++head_ >= N) head_ -= N;
        } else {
            std::size_t idx = head_ + size_;
            if (idx >= N) idx -= N;
            buf_[idx] = v;
            ++size_;
        }
    }
    void pop_front() noexcept {
        if (size_ == 0) return;
        --size_;
        if (++head_ >= N) head_ -= N;
    }
};

/// @brief スライディング窓の中央値。ソート済み配列+二分探索+memmove で O(W) だが
/// W<=120 典型で RB-tree (multiset) の確保/ポインタ追跡より 18% 速く、キャッシュ効率も高い。
/// @details 旧 sliding_median (multiset 2分割) は確保コストが高く、W=1000 でも 5% 遅い。
template <std::size_t N>
struct sorted_median {
    detail::array<double, N> buf_{};
    std::size_t sz_ = 0;

    [[nodiscard]] std::size_t size() const noexcept { return sz_; }

    [[nodiscard]] std::size_t lower_bound(const std::size_t begin, const std::size_t end,
                                          const double v) const noexcept {
        return detail::lower_bound(buf_.buf_, begin, end, v);
    }

    void insert(const double v) noexcept {
        if (sz_ >= N || detail::isnan_d(v)) return;
        const std::size_t pos = lower_bound(0, sz_, v);
        if (sz_ > pos) std::memmove(&buf_[pos + 1], &buf_[pos], (sz_ - pos) * sizeof(double));
        buf_[pos] = v;
        ++sz_;
    }

    void erase(const double v) noexcept {
        const std::size_t pos = lower_bound(0, sz_, v);
        if (pos >= sz_ || buf_[pos] != v) return;
        if (pos + 1 < sz_) std::memmove(&buf_[pos], &buf_[pos + 1], (sz_ - pos - 1) * sizeof(double));
        --sz_;
    }

    void replace(const double old_v, const double new_v) noexcept {
        if (sz_ == 0 || detail::isnan_d(new_v) || old_v == new_v) return;
        const std::size_t old_pos = lower_bound(0, sz_, old_v);
        if (old_pos >= sz_ || buf_[old_pos] != old_v) return;
        if (new_v > old_v) {
            const std::size_t ins = lower_bound(old_pos + 1, sz_, new_v);
            if (ins > old_pos + 1) {
                std::memmove(&buf_[old_pos], &buf_[old_pos + 1], (ins - old_pos - 1) * sizeof(double));
            }
            buf_[ins - 1] = new_v;
        } else {
            const std::size_t ins = lower_bound(0, old_pos, new_v);
            if (ins < old_pos) {
                std::memmove(&buf_[ins + 1], &buf_[ins], (old_pos - ins) * sizeof(double));
            }
            buf_[ins] = new_v;
        }
    }

    [[nodiscard]] double median() const noexcept {
        if (sz_ == 0) return std::numeric_limits<double>::quiet_NaN();
        return buf_[sz_ / 2];
    }
};

/**
 * @brief 変化点検出の解析器本体。
 *
 * EMA による平滑、MAD 正規化した spike / shift 用 CUSUM 検知、窓回帰傾きからの
 * トレンド分類、イベントコールバック通知を一つにまとめた構造体。
 * 時系列の投入は TimeMode::fixed なら push(double v) (連番を x 軸とする)、
 * TimeMode::realtime なら push(double t, double v) (実時刻を x 軸とする)。
 *
 * @tparam M 時系列の時間モード (TimeMode)。
 * @tparam C コンパイル時固定パラメータ (Config)。
 * @tparam Callback イベントハンドラの型 (シグネチャ void(event, double, double))。
 *          WASI minimal対応のため型消去 (std::function・動的確保) はせず、
 *          テンプレート引数で型を固定する。既定は何もしない noop_event_callback。
 */
template <TimeMode M, Config C, typename Callback = noop_event_callback>
    requires (detail::valid_config(C))
struct analyzer {
    /// @brief トレンド分類。
    enum class trend { rising, flat, falling, unknown };

private:
    using trend_t = trend;  ///< trend() と同名のため内部利用専用の別名

public:

    /**
     * @brief コールバックを渡して構築 (推奨)。
     * @param f 呼び出し先。引数は (イベント種別, その時点の ema, 直近の値)。
     */
    explicit analyzer(Callback f) : cb_(std::move(f)) {}

    /**
     * @brief 既定構築。ema は未初期化 (NaN)、CUSUM は 0 から開始。
     * @note Callback が既定構築できない場合 (キャプチャ付きラムダ等) は使用不可。
     */
    analyzer() = default;

    /**
     * @brief 固定サンプルモード用: サンプル番号を x 軸として値を 1 点投入する。
     * @param v 観測値。
     * @note TimeMode::realtime では宣言されない (誤用はコンパイル時拒否)。
     */
    void push(const double v) requires (M == TimeMode::fixed) {
        if (!detail::isfinite_d(v)) return;
        if (!push_impl(static_cast<double>(n_), v)) return;
        ++n_;
    }

    /**
     * @brief 実時間モード用: 観測時刻と値を 1 点投入する。
     * @param t 観測時刻 (単調非減少であること)。
     * @param v 観測値。
     * @note TimeMode::fixed では宣言されない (誤用はコンパイル時拒否)。
     */
    void push(const double t, const double v) requires (M == TimeMode::realtime) {
        if (!detail::isfinite_d(t) || !detail::isfinite_d(v)) return;
        if (!push_impl(t, v)) return;
        ++n_;
    }

    /**
     * @brief 現在の EMA 値。1 点も投入していない場合は NaN。
     */
    [[nodiscard]] double ema() const noexcept { return ema_; }

    /**
     * @brief スパイク CUSUM が閾値を超えたままになっているか (検出進行中)。
     */
    [[nodiscard]] bool spike() const noexcept { return s_spike_ > C.spike_h; }

    /**
     * @brief 現在の傾向分類。
     * @details 窓が満ちる前、または傾きが未算出 (NaN) のうちは unknown。
     *          slope に窓内の平均サンプル間隔を掛けて 1 サンプルあたりの変化量に
     *          揃え、MAD との粗い比較で rising / flat / falling を分岐する。
     *          これにより realtime モードでも時間軸の単位に依存しない。
     * @note realtime モードでは時刻が単調非減少で投入されることを前提とする。
     */
    [[nodiscard]] trend trend() const noexcept {
        const std::size_t n = pts_.size();
        if (n < C.window || n < 2) return trend_t::unknown;
        const double s = slope();
        if (detail::isnan_d(s)) return trend_t::unknown;
        double per_step = s;
        if constexpr (M == TimeMode::realtime) {
            const double span = detail::fabs_d(pts_.at(n - 1).first - pts_.at(0).first);
            per_step = s * (span / static_cast<double>(C.window - 1));
        }
        if (per_step > mad_) return trend_t::rising;
        if (per_step < -mad_) return trend_t::falling;
        return trend_t::flat;
    }

    /**
     * @brief 回帰直線の傾き (窓未満・退化時は NaN)。
     * @details 窓を基準点でシフトした部分総和を O(1) 差分更新し、定期的・
     *          必要時に窓から再計算する。fixed は等間隔 x の分母が定数なので
     *          分子のみを管理する。桁落ちや丸め誤差蓄積が疑われる場合は
     *          窓内の点からの直接計算にフォールバックする。
     */
    [[nodiscard]] double slope() const noexcept {
        const std::size_t n = pts_.size();
        if (n < C.window || n < 2) return nan_;
        if constexpr (M == TimeMode::fixed) {
            if (!detail::isfinite_d(sxy_)) return slope_direct_fixed();
            return sxy_ / fixed_sxx_;
        } else {
            if (!extra_.slope_cache_ready_) {
                const auto terms = eval_realtime_terms();
                if (terms.nan) return nan_;
                if (!terms.ok) return slope_direct_realtime();
                return terms.num / terms.denom;
            }
            if (extra_.slope_cache_nan_) return nan_;
            if (!extra_.slope_cache_ok_) return slope_direct_realtime();
            return extra_.slope_cache_num_ / extra_.slope_cache_denom_;
        }
    }

    /**
     * @brief 固定サンプルモード用: 次サンプルの予測値 = ema + slope * 1。
     * @note TimeMode::realtime では宣言されない (誤用はコンパイル時拒否)。
     */
    [[nodiscard]] double next() const noexcept requires (M == TimeMode::fixed) {
        return ema_ + slope();
    }

    /**
     * @brief 実時間モード用: 時刻 t における予測値 = ema + slope * (t - t_last)。
     * @note TimeMode::fixed では宣言されない (誤用はコンパイル時拒否)。
     */
    [[nodiscard]] double forecast(double t) const noexcept requires (M == TimeMode::realtime) {
        return ema_ + slope() * (t - last_t_);
    }

    /**
     * @brief イベント検知コールバックを差し替える。
     * @param f 呼び出し先。引数は (イベント種別, その時点の ema, 直近の値)。
     * @note 型はテンプレート引数 Callback と同一である必要がある
     *          (WASI minimal対応のため型消去を行わない)。
     */
    void on_event(Callback f) {
        cb_ = std::move(f);
    }

private:
    static constexpr double nan_ = std::numeric_limits<double>::quiet_NaN();
    static constexpr double fixed_sxx_ = static_cast<double>(C.window)
        * (static_cast<double>(C.window) * static_cast<double>(C.window) - 1.0) / 12.0;
    static constexpr std::size_t rebase_interval_ = C.window > 64 ? C.window : 64;
    using pts_value_t = typename detail::select_type<
        M == TimeMode::fixed, double, std::pair<double, double>>::type;
    struct no_extra_state {};
    struct realtime_extra_state {
        double x_base_ = 0.0;  ///< 回帰部分総和の基準 x
        double sx_ = 0.0;      ///< 基準点からの x 差分和
        double sxx_ = 0.0;     ///< 基準点からの x 差分二乗和
        double reg_scale_x_ = 0.0;  ///< x 差分の絶対值和 (極端値検出用)
        double peak_scale_x_ = 0.0;  ///< x 差分絶対值和のピーク (多段スケール低下検出用)
        bool slope_cache_ready_ = false;
        bool slope_cache_nan_ = false;
        bool slope_cache_ok_ = false;
        double slope_cache_num_ = 0.0;
        double slope_cache_denom_ = 1.0;
    };
    using extra_state_t = typename detail::select_type<
        M == TimeMode::fixed, no_extra_state, realtime_extra_state>::type;

    double ema_ = nan_;                 ///< 指数移動平均 (第 1 点でシード)
    double last_v_ = nan_;              ///< 直近の値
    double last_t_ = 0.0;               ///< 直近の x 座標 (realtime は時刻)
    std::size_t n_ = 0;                 ///< 投入回数 (fixed の x 座標用)

    double s_spike_ = 0.0;              ///< spike 検知用 CUSUM
    std::size_t spike_above_ = 0;       ///< spike 閾値の連続超過回数
    double su_ = 0.0;                   ///< shift 検知用 CUSUM (上方向)
    double sd_ = 0.0;                   ///< shift 検知用 CUSUM (下方向)

    ring_buffer<pts_value_t, C.window> pts_;  ///< 回帰窓 (fixed: y のみ, realtime: (x, y))
    ring_buffer<double, C.window> res_;       ///< 残差 (v - ema) の窓
    sorted_median<C.window> res_med_;         ///< 残差のスライディングメディアン

    extra_state_t extra_{};  ///< realtime 専用の回帰 x 状態・slope キャッシュ
    double y_base_ = 0.0;  ///< 回帰部分総和の基準 y
    double sy_ = 0.0;      ///< 基準点からの y 差分和
    double syy_ = 0.0;     ///< 基準点からの y 差分二乗和
    double sxy_ = 0.0;     ///< realtime: dx*dy 和, fixed: 中心化 x 重み付き y 和
    double reg_scale_y_ = 0.0;  ///< y 差分の絶対值和 (極端値検出用)
    double peak_scale_y_ = 0.0;  ///< y 差分絶対值和のピーク (多段スケール低下検出用)
    std::size_t since_rebase_ = 0;  ///< 回帰部分総和の最終再計算からの push 数
    double mad_ = 0.0;                ///< MAD ノイズ尺度 (下限済み)

    trend_t last_trend_ = trend_t::unknown;  ///< 直前の傾向分類 (変化検知用)
    Callback cb_{};  ///< イベントコールバック (テンプレート引数で型固定)

    /**
     * @brief push 共通処理。x は固定モードでは連番、実時間モードでは時刻。
     * @details EMA 更新 → 残差・MAD 更新 → spike / shift CUSUM 検知 → 回帰窓
     *          更新 → 傾向変化検知、の順で処理し、検知したイベントは即座に
     *          コールバックへ通知する。
     * @return 残差が有限なら true。有限値同士の減算がオーバーフローした場合は
     *         状態を変更せず false を返す。
     */
    bool push_impl(const double x, const double v) {
        const double prev = ema_;
        const bool first = detail::isnan_d(prev);
        const double d = first ? 0.0 : v - prev;
        if (!detail::isfinite_d(d)) return false;  // 有限値同士の減算オーバーフロー対策

        if (first) {
            ema_ = v;  // 第 1 点でシード
        } else {
            ema_ = C.alpha * v + (1.0 - C.alpha) * prev;
        }
        last_v_ = v;
        last_t_ = x;

        // 残差 (v - ema) の更新と MAD ノイズ尺度の更新
        add_residual(d);
        mad_ = detail::max_d(1e-12, residual_mad());  // 0 除算回避の下限

        const double ds = d / mad_;  // MAD 正規化

        // spike 検知: S = max(0, S + (|d| - k)) | S > h の連続超過で発火し S を 0 に
        s_spike_ = detail::max_d(0.0, s_spike_ + detail::fabs_d(ds) - C.spike_k);
        if (s_spike_ > C.spike_h) {
            if (++spike_above_ >= C.spike_confirm) {
                fire(event::spike);
                s_spike_ = 0.0;
                spike_above_ = 0;
            }
        } else {
            spike_above_ = 0;
        }

        // shift 検知: 上下方向を別々の CUSUM で持ち、超過で発火 & リセット
        su_ = detail::max_d(0.0, su_ + ds - C.shift_k);
        if (su_ > C.shift_h) {
            fire(event::shift_up);
            su_ = 0.0;
        }
        sd_ = detail::max_d(0.0, sd_ - ds - C.shift_k);
        if (sd_ > C.shift_h) {
            fire(event::shift_down);
            sd_ = 0.0;
        }

        // 回帰窓と O(1) 差分部分総和を更新
        update_regression(x, v);

        // 傾向分類が rising / falling に変わったらトレンドイベント
        const trend_t t = trend();
        if (t != last_trend_) {
            last_trend_ = t;
            if (t == trend_t::rising) {
                fire(event::trend_up);
            } else if (t == trend_t::falling) {
                fire(event::trend_down);
            }
        }
        return true;
    }

    struct realtime_slope_terms {
        double denom = 0.0;
        double num = 0.0;
        bool ok = false;
        bool nan = false;
    };

    /**
     * @brief realtime の部分総和から傾きの分子・分母を評価する。
     * @details 桁落ちや退化を検出した場合は ok=false / nan=true を返す。
     */
    [[nodiscard]] realtime_slope_terms eval_realtime_terms() const noexcept {
        realtime_slope_terms out{};
        if (extra_.sxx_ == 0.0 && extra_.sx_ == 0.0) {
            out.nan = true;
            return out;
        }
        if (!detail::isfinite_d(extra_.sx_) || !detail::isfinite_d(sy_)
            || !detail::isfinite_d(extra_.sxx_) || !detail::isfinite_d(sxy_)) {
            return out;
        }
        const double dn = static_cast<double>(C.window);
        const double denom = extra_.sxx_ - extra_.sx_ * (extra_.sx_ / dn);
        if (!(denom > 0.0) || denom <= extra_.sxx_ * 1e-6) return out;
        const double sy_mean = sy_ / dn;
        const double term = extra_.sx_ * sy_mean;
        const double num = sxy_ - term;
        const double mag = detail::max_d(detail::fabs_d(sxy_), detail::fabs_d(term));
        if (!detail::isfinite_d(num)
            || (mag > 0.0 && detail::fabs_d(num) <= mag * 1e-6)) {
            return out;
        }
        out.denom = denom;
        out.num = num;
        out.ok = true;
        return out;
    }

    /**
     * @brief 回帰窓へ点を追加し、基準点シフト済みの部分総和を O(1) で更新する。
     * @details 窓満杯時は最古点を押し出し、極端な値や桁落ちの疑いがある場合と
     *          `rebase_interval_` ごとに窓から再計算する。
     */
    void update_regression(const double x, const double v) noexcept {
        if constexpr (M == TimeMode::fixed) {
            if (pts_.size() < C.window) {
                if (pts_.empty()) y_base_ = v;
                pts_.push_back(v);
                const std::size_t j = pts_.size() - 1;
                const double mean_x = 0.5 * static_cast<double>(C.window - 1);
                const double dy = v - y_base_;
                sy_ += dy;
                syy_ += dy * dy;
                sxy_ += (static_cast<double>(j) - mean_x) * dy;
                reg_scale_y_ += detail::fabs_d(dy);
                if (peak_scale_y_ < reg_scale_y_) peak_scale_y_ = reg_scale_y_;
                ++since_rebase_;
                return;
            }
            const double old_y = pts_.front();
            const double old_dy = old_y - y_base_;
            const double new_dy = v - y_base_;
            const double old_abs = detail::fabs_d(old_dy);
            const double new_abs = detail::fabs_d(new_dy);
            const double scale_before = reg_scale_y_;
            sxy_ = sxy_ - sy_
                + 0.5 * static_cast<double>(C.window + 1) * old_dy
                + 0.5 * static_cast<double>(C.window - 1) * new_dy;
            sy_ = sy_ - old_dy + new_dy;
            syy_ += new_dy * new_dy - old_dy * old_dy;
            reg_scale_y_ = reg_scale_y_ - old_abs + new_abs;
            if (reg_scale_y_ > peak_scale_y_) peak_scale_y_ = reg_scale_y_;
            pts_.push_back(v);
            ++since_rebase_;
            const double max_term = detail::max_d(old_abs, new_abs);
            const double min_scale = scale_before < detail::fabs_d(reg_scale_y_)
                ? scale_before : detail::fabs_d(reg_scale_y_);
            const bool extreme = max_term > 1e4 * min_scale;
            const bool scale_drop = reg_scale_y_ < 0.0
                || peak_scale_y_ > 1e4 * reg_scale_y_;
            const bool base_offset = detail::isfinite_d(syy_) && sy_ != 0.0 && syy_ > 0.0
                && (syy_ - sy_ * (sy_ / static_cast<double>(C.window))) <= syy_ * 1e-8;
            if (!detail::isfinite_d(sxy_) || !detail::isfinite_d(sy_)
                || !detail::isfinite_d(reg_scale_y_)
                || !detail::isfinite_d(peak_scale_y_) || syy_ < 0.0
                || extreme || scale_drop || base_offset
                || since_rebase_ >= rebase_interval_) {
                rebase_regression();
            }
        } else {
            if (pts_.size() < C.window) {
                if (pts_.empty()) {
                    extra_.x_base_ = x;
                    y_base_ = v;
                }
                pts_.push_back({x, v});
                const double dx = x - extra_.x_base_;
                const double dy = v - y_base_;
                extra_.sx_ += dx;
                sy_ += dy;
                extra_.sxx_ += dx * dx;
                syy_ += dy * dy;
                sxy_ += dx * dy;
                extra_.reg_scale_x_ += detail::fabs_d(dx);
                reg_scale_y_ += detail::fabs_d(dy);
                if (extra_.peak_scale_x_ < extra_.reg_scale_x_) extra_.peak_scale_x_ = extra_.reg_scale_x_;
                if (peak_scale_y_ < reg_scale_y_) peak_scale_y_ = reg_scale_y_;
                extra_.slope_cache_ready_ = false;
                ++since_rebase_;
                return;
            }
            const auto old = pts_.front();
            const double old_dx = old.first - extra_.x_base_;
            const double old_dy = old.second - y_base_;
            const double new_dx = x - extra_.x_base_;
            const double new_dy = v - y_base_;
            const double old_abs_x = detail::fabs_d(old_dx);
            const double new_abs_x = detail::fabs_d(new_dx);
            const double old_abs_y = detail::fabs_d(old_dy);
            const double new_abs_y = detail::fabs_d(new_dy);
            const double scale_x_before = extra_.reg_scale_x_;
            const double scale_y_before = reg_scale_y_;
            extra_.sx_ += new_dx - old_dx;
            sy_ += new_dy - old_dy;
            extra_.sxx_ += new_dx * new_dx - old_dx * old_dx;
            syy_ += new_dy * new_dy - old_dy * old_dy;
            sxy_ += new_dx * new_dy - old_dx * old_dy;
            extra_.reg_scale_x_ = extra_.reg_scale_x_ - old_abs_x + new_abs_x;
            reg_scale_y_ = reg_scale_y_ - old_abs_y + new_abs_y;
            if (extra_.reg_scale_x_ > extra_.peak_scale_x_) extra_.peak_scale_x_ = extra_.reg_scale_x_;
            if (reg_scale_y_ > peak_scale_y_) peak_scale_y_ = reg_scale_y_;
            pts_.push_back({x, v});
            ++since_rebase_;
            const double dn = static_cast<double>(C.window);
            const auto terms = eval_realtime_terms();
            bool force_rebase = !detail::isfinite_d(extra_.sx_) || !detail::isfinite_d(sy_)
                || !detail::isfinite_d(extra_.sxx_) || !detail::isfinite_d(sxy_)
                || !detail::isfinite_d(extra_.reg_scale_x_) || !detail::isfinite_d(reg_scale_y_)
                || !detail::isfinite_d(extra_.peak_scale_x_) || !detail::isfinite_d(peak_scale_y_)
                || extra_.sxx_ < 0.0 || syy_ < 0.0 || (extra_.sxx_ == 0.0 && extra_.sx_ != 0.0);
            if (!force_rebase && !terms.ok && !terms.nan) force_rebase = true;
            const bool scale_drop = extra_.reg_scale_x_ < 0.0 || reg_scale_y_ < 0.0
                || extra_.peak_scale_x_ > 1e4 * extra_.reg_scale_x_
                || peak_scale_y_ > 1e4 * reg_scale_y_;
            if (detail::isfinite_d(syy_) && sy_ != 0.0 && syy_ > 0.0
                && (syy_ - sy_ * (sy_ / dn)) <= syy_ * 1e-8) {
                force_rebase = true;
            }
            const double min_scale_x = scale_x_before < detail::fabs_d(extra_.reg_scale_x_)
                ? scale_x_before : detail::fabs_d(extra_.reg_scale_x_);
            const double min_scale_y = scale_y_before < detail::fabs_d(reg_scale_y_)
                ? scale_y_before : detail::fabs_d(reg_scale_y_);
            const double max_dx = detail::max_d(old_abs_x, new_abs_x);
            const double max_dy = detail::max_d(old_abs_y, new_abs_y);
            const bool extreme = max_dx > 1e4 * min_scale_x
                || max_dy > 1e4 * min_scale_y;
            const bool did_rebase = force_rebase || extreme || scale_drop
                || since_rebase_ >= rebase_interval_;
            if (did_rebase) rebase_regression();
            const auto cached = did_rebase ? eval_realtime_terms() : terms;
            extra_.slope_cache_nan_ = cached.nan;
            extra_.slope_cache_ok_ = cached.ok;
            extra_.slope_cache_num_ = cached.num;
            extra_.slope_cache_denom_ = cached.denom;
            extra_.slope_cache_ready_ = true;
        }
    }

    /**
     * @brief 回帰部分総和を窓内の点から再計算し、基準点を窓の平均値に合わせる。
     */
    void rebase_regression() noexcept {
        since_rebase_ = 0;
        const std::size_t n = pts_.size();
        if (n == 0) return;
        const std::size_t head = pts_.head_;
        const double dn = static_cast<double>(n);
        if constexpr (M == TimeMode::fixed) {
            const double* const data = pts_.buf_.buf_;
            auto visit = [&](auto&& f) noexcept {
                if (n == C.window) {
                    for (std::size_t i = head; i < C.window; ++i) f(data[i]);
                    for (std::size_t i = 0; i < head; ++i) f(data[i]);
                } else {
                    for (std::size_t i = 0; i < n; ++i) f(data[i]);
                }
            };
            const double y_ref = data[head];
            double sum_y = 0.0;
            visit([&](const double y) noexcept { sum_y += y - y_ref; });
            y_base_ = y_ref + sum_y / dn;
            sy_ = 0.0;
            syy_ = 0.0;
            sxy_ = 0.0;
            reg_scale_y_ = 0.0;
            const double mean_x = 0.5 * static_cast<double>(C.window - 1);
            std::size_t j = 0;
            visit([&](const double y) noexcept {
                const double dy = y - y_base_;
                sy_ += dy;
                syy_ += dy * dy;
                sxy_ += (static_cast<double>(j) - mean_x) * dy;
                reg_scale_y_ += detail::fabs_d(dy);
                ++j;
            });
            peak_scale_y_ = reg_scale_y_;
        } else {
            const auto* const data = pts_.buf_.buf_;
            auto visit = [&](auto&& f) noexcept {
                if (n == C.window) {
                    for (std::size_t i = head; i < C.window; ++i) f(data[i]);
                    for (std::size_t i = 0; i < head; ++i) f(data[i]);
                } else {
                    for (std::size_t i = 0; i < n; ++i) f(data[i]);
                }
            };
            const double x_ref = data[head].first;
            const double y_ref = data[head].second;
            double sum_x = 0.0;
            double sum_y = 0.0;
            visit([&](const std::pair<double, double>& p) noexcept {
                sum_x += p.first - x_ref;
                sum_y += p.second - y_ref;
            });
            extra_.x_base_ = x_ref + sum_x / dn;
            y_base_ = y_ref + sum_y / dn;
            extra_.sx_ = 0.0;
            sy_ = 0.0;
            extra_.sxx_ = 0.0;
            syy_ = 0.0;
            sxy_ = 0.0;
            extra_.reg_scale_x_ = 0.0;
            reg_scale_y_ = 0.0;
            visit([&](const std::pair<double, double>& p) noexcept {
                const double dx = p.first - extra_.x_base_;
                const double dy = p.second - y_base_;
                extra_.sx_ += dx;
                sy_ += dy;
                extra_.sxx_ += dx * dx;
                syy_ += dy * dy;
                sxy_ += dx * dy;
                extra_.reg_scale_x_ += detail::fabs_d(dx);
                reg_scale_y_ += detail::fabs_d(dy);
            });
            extra_.peak_scale_x_ = extra_.reg_scale_x_;
            peak_scale_y_ = reg_scale_y_;
            extra_.slope_cache_ready_ = false;
        }
    }

    /**
     * @brief fixed モードの傾きを窓内の y から直接計算する (フォールバック用)。
     */
    double slope_direct_fixed() const noexcept {
        const std::size_t n = pts_.size();
        const double dn = static_cast<double>(n);
        const double mean_x = 0.5 * static_cast<double>(C.window - 1);
        const double y0 = pts_.at(0);
        double my = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            my += pts_.at(i) - y0;
        }
        my /= dn;
        double sxy = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            sxy += (static_cast<double>(i) - mean_x) * ((pts_.at(i) - y0) - my);
        }
        return sxy / fixed_sxx_;
    }

    /**
     * @brief realtime モードの傾きを窓内の点から直接計算する (フォールバック用)。
     */
    double slope_direct_realtime() const noexcept {
        const std::size_t n = pts_.size();
        if (n < C.window || n < 2) return nan_;
        const double dn = static_cast<double>(n);
        const double x0 = pts_.at(0).first;
        const double y0 = pts_.at(0).second;
        double mx = 0.0;
        double my = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            mx += pts_.at(i).first - x0;
            my += pts_.at(i).second - y0;
        }
        mx /= dn;
        my /= dn;
        double sxx = 0.0;
        double sxy = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double dx = (pts_.at(i).first - x0) - mx;
            const double dy = (pts_.at(i).second - y0) - my;
            sxx += dx * dx;
            sxy += dx * dy;
        }
        if (!(sxx > 0.0)) return nan_;
        return sxy / sxx;
    }

    /**
     * @brief 残差窓から MAD = 1.4826 * median(|r - median(r)|) を求める。
     * @details 内側 median はソート済み配列から O(1)、外側 median は中央値を境に
     *          左右 2 本の単調非減少列へ分解して二分探索するため O(log W)。
     *          動的確保なし。旧実装と同じ upper median を返す。
     */
    double residual_mad() const noexcept {
        const std::size_t n = res_med_.size();
        if (n == 0) return 0.0;
        return 1.4826 * detail::abs_dev_median_sorted(res_med_.buf_.buf_, n);
    }

    /**
     * @brief 残差 1 点を窓とメディアン構造の両方へ追加する。
     */
    void add_residual(const double d) noexcept {
        if (res_.size() == C.window) {
            const double old = res_.front();
            res_.push_back(d);
            res_med_.replace(old, d);
            return;
        }
        res_.push_back(d);
        res_med_.insert(d);
    }

    /**
     * @brief (イベント, ema, 直近値) をコールバックへ通知 (既定は noop)。
     */
    void fire(const event e) {
        cb_(e, ema_, last_v_);
    }
};

}  // namespace keikoupp
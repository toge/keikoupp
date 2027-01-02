#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include <keikoupp/analyzer.hpp>

using keikoupp::TimeMode;
using Catch::Approx;

// 使用する Config
constexpr auto CFG = keikoupp::Config{0.2, 3.0, 10.0, 0.0, 3.0, 20, 3};
// イベント経路テスト用: 対象以外の検知器を無効化 (k を大きくして飽和させない)
constexpr auto SPIKE_CFG = keikoupp::Config{0.2, 2.0, 8.0, 99.0, 99.0, 20, 3};
constexpr auto SHIFT_CFG = keikoupp::Config{0.2, 10.0, 50.0, 2.0, 6.0, 20, 3};
constexpr auto TREND_CFG = keikoupp::Config{0.2, 20.0, 100.0, 20.0, 200.0, 20, 3};

// 決定的 LCG ノイズ (シード変更で期待値が変わるため固定)
static uint32_t lcg_state = 12345u;
static double lcg01() {
    lcg_state = lcg_state * 1103515245u + 12345u;
    return static_cast<double>(lcg_state >> 8) / 16777216.0;
}

// ±2 交互ノイズ (median が d=±2 に張り付く決定論的パターン)
static std::vector<double> alt_noise(const int n) {
    std::vector<double> v;
    for (int i = 0; i < n; ++i) v.push_back(10.0 + 2.0 * (i % 2 ? 1.0 : -1.0));
    return v;
}

template <keikoupp::Config C>
static std::vector<keikoupp::event> run_series(const std::vector<double>& seq) {
    std::vector<keikoupp::event> evs;
    auto cb = [&](keikoupp::event e, double, double) { evs.push_back(e); };
    keikoupp::analyzer<TimeMode::fixed, C, decltype(cb)> a{cb};
    for (double v : seq) a.push(v);
    return evs;
}

static size_t count(const std::vector<keikoupp::event>& evs, const keikoupp::event want) noexcept {
    return static_cast<size_t>(std::count(evs.begin(), evs.end(), want));
}

TEST_CASE("EMA converges on constant series") {
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    for (int i = 0; i < 100; ++i) a.push(10.0);
    REQUIRE(a.ema() == Approx(10.0).margin(1e-9));
}

TEST_CASE("slope is zero on constant series, trend flat") {
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    for (int i = 0; i < 100; ++i) a.push(10.0);
    REQUIRE(a.slope() == Approx(0.0).margin(1e-9));
    REQUIRE(a.trend() == keikoupp::analyzer<TimeMode::fixed, CFG>::trend::flat);
}

TEST_CASE("trend is unknown and slope NaN before window fills") {
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    for (int i = 0; i < 5; ++i) a.push(10.0);
    REQUIRE(a.trend() == keikoupp::analyzer<TimeMode::fixed, CFG>::trend::unknown);
    REQUIRE(std::isnan(a.slope()));
}

TEST_CASE("spike does not fire on a single isolated outlier") {
    // ノイズ中に +40 (20σ) を 1 点だけ挿入: 連続超過が spike_confirm=3 に届かない
    auto seq = alt_noise(40);
    seq.push_back(50.0);
    auto tail = alt_noise(25);
    seq.insert(seq.end(), tail.begin(), tail.end());
    REQUIRE(count(run_series<SPIKE_CFG>(seq), keikoupp::event::spike) == 0);
}

TEST_CASE("pure noise emits no events") {
    REQUIRE(run_series<SPIKE_CFG>(alt_noise(300)).empty());
}

TEST_CASE("spike fires on sustained outlier and re-arms after reset") {
    // 50/10 交互の持続外れを 2 回 (間は通常ノイズ) → 各ストレッチで 1 回ずつ発火
    std::vector<double> seq = alt_noise(40);
    for (int i = 0; i < 10; ++i) seq.push_back(i % 2 ? 50.0 : 10.0);
    for (double v : alt_noise(20)) seq.push_back(v);
    for (int i = 0; i < 10; ++i) seq.push_back(i % 2 ? 50.0 : 10.0);
    for (double v : alt_noise(20)) seq.push_back(v);
    // 発火ごとに CUSUM と連続カウンタが 0 に戻るため、2 ストレッチで 2 回独立に発火
    REQUIRE(count(run_series<SPIKE_CFG>(seq), keikoupp::event::spike) == 2);
}

TEST_CASE("shift fires up on level rise and down on level fall") {
    std::vector<double> seq;
    for (int i = 0; i < 40; ++i) seq.push_back(10.0 + 4.0 * lcg01());       // ノイズ ±2
    for (int i = 0; i < 30; ++i) seq.push_back(33.0 + 4.0 * lcg01());       // 水準 +25
    for (int i = 0; i < 20; ++i) seq.push_back(10.0 + 4.0 * lcg01());       // 復帰
    for (int i = 0; i < 30; ++i) seq.push_back(-27.0 + 4.0 * lcg01());      // 水準 -35
    auto evs = run_series<SHIFT_CFG>(seq);
    REQUIRE(count(evs, keikoupp::event::shift_up) > 0);
    REQUIRE(count(evs, keikoupp::event::shift_down) > 0);
    REQUIRE(count(evs, keikoupp::event::spike) == 0);  // spike 側は無効化
}

TEST_CASE("trend fires only when classification changes") {
    // 定常 → +1.2/サンプル上昇 → 定常 → -1.2/サンプル下降: 変化時のみ計 2 回
    lcg_state = 7;  // 期待値を固定するためシードを明示
    std::vector<double> seq;
    for (int i = 0; i < 50; ++i) seq.push_back(10.0 + (lcg01() - 0.5));
    for (int i = 0; i < 40; ++i) seq.push_back(9.5 + 1.2 * (i + 1) + lcg01());
    for (int i = 0; i < 50; ++i) seq.push_back(58.0 + (lcg01() - 0.5));
    for (int i = 0; i < 40; ++i) seq.push_back(57.5 - 1.2 * (i + 1) + lcg01());
    auto evs = run_series<TREND_CFG>(seq);
    REQUIRE(count(evs, keikoupp::event::trend_up) == 1);
    REQUIRE(count(evs, keikoupp::event::trend_down) == 1);
    REQUIRE(evs.size() == 2);  // 分類変化時のみ発火 (フラット維持中は追加発火なし)
}

TEST_CASE("non-finite input is ignored without corrupting state") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<keikoupp::event> evs_a;
    std::vector<keikoupp::event> evs_ref;
    auto cb_a = [&](keikoupp::event e, double, double) { evs_a.push_back(e); };
    auto cb_ref = [&](keikoupp::event e, double, double) { evs_ref.push_back(e); };
    keikoupp::analyzer<TimeMode::fixed, CFG, decltype(cb_a)> a{cb_a};
    keikoupp::analyzer<TimeMode::fixed, CFG, decltype(cb_ref)> ref{cb_ref};
    for (int i = 0; i < 40; ++i) {
        const double v = 10.0 + 2.0 * (i % 2 ? 1.0 : -1.0);
        a.push(v);
        ref.push(v);
    }
    const std::size_t events_before = evs_a.size();
    for (int i = 0; i < 30; ++i) {
        a.push(nan);
        a.push(inf);
        a.push(-inf);
    }
    REQUIRE(evs_a.size() == events_before);
    REQUIRE(a.ema() == ref.ema());
    REQUIRE(a.slope() == ref.slope());
    REQUIRE(static_cast<int>(a.trend()) == static_cast<int>(ref.trend()));
    REQUIRE(a.spike() == ref.spike());
    for (int i = 0; i < 40; ++i) {
        const double v = 10.0 + 2.0 * (i % 2 ? 1.0 : -1.0);
        a.push(v);
        ref.push(v);
        REQUIRE(a.ema() == ref.ema());
        REQUIRE(a.slope() == ref.slope());
        REQUIRE(static_cast<int>(a.trend()) == static_cast<int>(ref.trend()));
        REQUIRE(a.spike() == ref.spike());
    }
    REQUIRE(evs_a == evs_ref);
}

TEST_CASE("finite input whose residual overflows is ignored") {
    std::vector<keikoupp::event> evs;
    auto cb = [&](keikoupp::event e, double, double) { evs.push_back(e); };
    keikoupp::analyzer<TimeMode::fixed, CFG, decltype(cb)> a{cb};
    keikoupp::analyzer<TimeMode::fixed, CFG, decltype(cb)> ref{cb};
    a.push(1e308);
    ref.push(1e308);
    const std::size_t events_before = evs.size();
    a.push(-1e308);  // 1e308 - (-1e308) は +Inf になるため無視
    REQUIRE(evs.size() == events_before);
    REQUIRE(a.ema() == ref.ema());
    a.push(1e308);
    ref.push(1e308);
    REQUIRE(a.ema() == ref.ema());
    REQUIRE(a.slope() != a.slope());
    REQUIRE(ref.slope() != ref.slope());
    REQUIRE(a.spike() == ref.spike());
}

TEST_CASE("non-finite timestamps and values are ignored in realtime mode") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    for (int i = 0; i < 40; ++i) a.push(static_cast<double>(i), 10.0 + i);
    a.push(nan, 1.0);
    a.push(inf, 1.0);
    a.push(40.0, nan);
    a.push(41.0, inf);
    REQUIRE(a.slope() == Approx(1.0).margin(1e-9));
    REQUIRE(a.forecast(50.0) == Approx(a.ema() + 11.0).margin(1e-9));
    REQUIRE(!std::isnan(a.ema()));
}

TEST_CASE("detail containers guard empty pop and overflow insert") {
    keikoupp::ring_buffer<int, 2> rb;
    rb.pop_front();
    REQUIRE(rb.empty());
    keikoupp::sorted_median<2> sm;
    sm.insert(1.0);
    sm.insert(2.0);
    sm.insert(3.0);
    REQUIRE(sm.size() == 2);
    keikoupp::sorted_median<2> sm_nan;
    sm_nan.insert(std::numeric_limits<double>::quiet_NaN());
    REQUIRE(sm_nan.size() == 0);
}

TEST_CASE("sorted_median lower_bound, insert, erase and replace") {
    keikoupp::sorted_median<16> sm;
    std::vector<double> ref;
    auto check = [&]() {
        REQUIRE(sm.size() == ref.size());
        for (std::size_t i = 0; i < ref.size(); ++i) {
            REQUIRE(sm.buf_.buf_[i] == ref[i]);
        }
    };
    for (const double v : {5.0, 1.0, 7.0, 5.0, 3.0}) {
        sm.insert(v);
        ref.push_back(v);
        std::sort(ref.begin(), ref.end());
        check();
    }
    REQUIRE(sm.lower_bound(0, sm.size(), 0.0) == 0);
    REQUIRE(sm.lower_bound(0, sm.size(), 3.0) == 1);
    REQUIRE(sm.lower_bound(0, sm.size(), 4.0) == 2);
    REQUIRE(sm.lower_bound(0, sm.size(), 5.0) == 2);
    REQUIRE(sm.lower_bound(0, sm.size(), 9.0) == 5);
    REQUIRE(sm.lower_bound(3, 1, 1.0) == 3);

    auto ref_replace = [&](const double old_v, const double new_v) {
        if (std::isnan(new_v) || old_v == new_v) return;
        const auto it = std::find(ref.begin(), ref.end(), old_v);
        if (it == ref.end()) return;
        ref.erase(it);
        ref.push_back(new_v);
        std::sort(ref.begin(), ref.end());
    };
    for (const auto [old_v, new_v] : std::vector<std::pair<double, double>>{
             {5.0, 6.0}, {1.0, -1.0}, {7.0, 4.0}, {3.0, 3.0}, {99.0, 0.0}, {0.0, 2.0}}) {
        sm.replace(old_v, new_v);
        ref_replace(old_v, new_v);
        check();
    }
    sm.replace(5.0, std::numeric_limits<double>::quiet_NaN());
    check();

    for (const double v : {5.0, 9.0, -1.0}) {
        sm.erase(v);
        const auto it = std::find(ref.begin(), ref.end(), v);
        if (it != ref.end()) ref.erase(it);
        check();
    }
}

TEST_CASE("abs_dev_median_sorted matches brute-force upper median") {
    for (std::size_t n = 1; n <= 40; ++n) {
        std::vector<double> sorted;
        for (std::size_t i = 0; i < n; ++i) {
            sorted.push_back(static_cast<double>((i * 7) % 13 - 6 + (i * 3) % 5));
        }
        std::sort(sorted.begin(), sorted.end());
        const double med = sorted[n / 2];
        std::vector<double> dev;
        for (const double x : sorted) dev.push_back(std::fabs(x - med));
        std::sort(dev.begin(), dev.end());
        REQUIRE(keikoupp::detail::abs_dev_median_sorted(sorted.data(), n) == dev[n / 2]);
    }
}

TEST_CASE("realtime mode: push(t, v) EMA, slope, forecast") {
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    for (int i = 0; i < 30; ++i) a.push(2.0 * i, 10.0);
    REQUIRE(a.ema() == Approx(10.0).margin(1e-9));
    REQUIRE(a.slope() == Approx(0.0).margin(1e-9));
    REQUIRE(a.forecast(20.0) == Approx(10.0).margin(1e-9));
}

TEST_CASE("ema is NaN before first push") {
    keikoupp::analyzer<TimeMode::fixed, CFG> fa;
    REQUIRE(std::isnan(fa.ema()));
    keikoupp::analyzer<TimeMode::realtime, CFG> ra;
    REQUIRE(std::isnan(ra.ema()));
    fa.push(5.0);
    REQUIRE(!std::isnan(fa.ema()));
    ra.push(0.0, 5.0);
    REQUIRE(!std::isnan(ra.ema()));
}

TEST_CASE("next predicts ema plus slope") {
    // 定常系列: slope 0 → next == ema
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    for (int i = 0; i < 100; ++i) a.push(10.0);
    REQUIRE(a.next() == Approx(10.0).margin(1e-9));
    REQUIRE(a.next() == Approx(a.ema() + a.slope()).margin(1e-12));
    // 傾き 1 のランプ: slope≈1 → next - ema ≈ 1
    keikoupp::analyzer<TimeMode::fixed, CFG> b;
    for (int i = 0; i < 100; ++i) b.push(static_cast<double>(i));
    REQUIRE(b.slope() == Approx(1.0).margin(0.05));
    REQUIRE(b.next() - b.ema() == Approx(1.0).margin(0.05));
}

TEST_CASE("spike getter reflects detection progress") {
    keikoupp::analyzer<TimeMode::fixed, SPIKE_CFG> a;
    REQUIRE(!a.spike());
    for (double v : alt_noise(40)) {
        a.push(v);
        REQUIRE(!a.spike());
    }
    bool seen = false;
    for (int i = 0; i < 10; ++i) {
        a.push(i % 2 ? 50.0 : 10.0);
        if (a.spike()) seen = true;
    }
    REQUIRE(seen);
    for (double v : alt_noise(20)) a.push(v);
    REQUIRE(!a.spike());
}

TEST_CASE("callback receives current ema and last value") {
    struct rec { double ema; double v; };
    std::vector<rec> calls;
    auto cb = [&](keikoupp::event e, double ema, double v) {
        if (e == keikoupp::event::spike) calls.push_back({ema, v});
    };
    keikoupp::analyzer<TimeMode::fixed, SPIKE_CFG, decltype(cb)> a{cb};
    for (double v : alt_noise(40)) a.push(v);
    for (int i = 0; i < 10; ++i) a.push(i % 2 ? 50.0 : 10.0);
    for (double v : alt_noise(20)) a.push(v);
    REQUIRE(!calls.empty());
    for (auto [ema, v] : calls) {
        REQUIRE(std::isfinite(ema));
        REQUIRE(ema >= 8.0);
        REQUIRE(ema <= 52.0);
        REQUIRE((v == 50.0 || v == 10.0));
    }
}

// モード誤用のコンパイル時拒否の静的検証用コンセプト
// (非テンプレート文脈の requires-expr は ill-formed 式で診断されるため、
//  テンプレート化して置換失敗として扱わせる)
template <typename A>
concept has_fixed_push = requires(A& a) { a.push(1.0); };
template <typename A>
concept has_realtime_push = requires(A& a) { a.push(1.0, 2.0); };
template <typename A>
concept has_next = requires(A& a) { a.next(); };
template <typename A>
concept has_forecast = requires(A& a) { a.forecast(1.0); };

template <keikoupp::Config C>
concept has_analyzer = requires { typename keikoupp::analyzer<TimeMode::fixed, C>; };

TEST_CASE("invalid Config is rejected by analyzer constraint") {
    STATIC_REQUIRE(has_analyzer<CFG>);
    STATIC_REQUIRE(!has_analyzer<keikoupp::Config{0.0, 1.0, 4.0, 0.5, 3.0, 20, 3}>);
    STATIC_REQUIRE(!has_analyzer<keikoupp::Config{0.1, 1.0, 4.0, 0.5, 3.0, 0, 3}>);
    STATIC_REQUIRE(!has_analyzer<keikoupp::Config{0.1, 1.0, 4.0, 0.5, 3.0, 20, 0}>);
}

TEST_CASE("wrong-mode member calls are rejected at compile time") {
    using fixed_an = keikoupp::analyzer<TimeMode::fixed, CFG>;
    using rt_an = keikoupp::analyzer<TimeMode::realtime, CFG>;
    // 正しいモードの呼び出しは有効
    static_assert(has_fixed_push<fixed_an>);
    static_assert(has_next<fixed_an>);
    static_assert(has_realtime_push<rt_an>);
    static_assert(has_forecast<rt_an>);
    // 誤ったモードの呼び出しは ill-formed (コンパイル時に排除)
    static_assert(!has_realtime_push<fixed_an>);
    static_assert(!has_forecast<fixed_an>);
    static_assert(!has_fixed_push<rt_an>);
    static_assert(!has_next<rt_an>);
    SUCCEED();
}

TEST_CASE("ring_buffer const front returns oldest element") {
    keikoupp::ring_buffer<int, 3> rb;
    rb.push_back(1);
    rb.push_back(2);
    rb.push_back(3);
    rb.push_back(4);
    REQUIRE(rb.front() == 2);
    const auto& crb = rb;
    REQUIRE(crb.size() == 3);
    REQUIRE(crb.front() == 2);
    REQUIRE(crb.at(0) == 2);
    REQUIRE(crb.at(2) == 4);
}

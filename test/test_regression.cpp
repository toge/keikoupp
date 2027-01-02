#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>

#include <keikoupp/analyzer.hpp>

using keikoupp::TimeMode;
using Catch::Approx;

// 計画書どおりの CFG (ノイズ無し定常系 → MAD は 1e-12 下限。単調増加では
// 残差がほぼ一定で MAD が小さく、slope だけが大きくなるためトレンド分離は成立する)
constexpr auto CFG = keikoupp::Config{0.2, 0.05, 1.0, 0.05, 1.0, 40, 2};

TEST_CASE("monotonic increase gives rising trend and slope 1") {
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    for (int i = 0; i < 100; ++i) a.push(static_cast<double>(i));
    REQUIRE(a.slope() == Approx(1.0).margin(0.05));
    REQUIRE(a.trend() == keikoupp::analyzer<TimeMode::fixed, CFG>::trend::rising);
}

TEST_CASE("monotonic decrease gives falling trend and slope -1") {
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    for (int i = 0; i < 100; ++i) a.push(static_cast<double>(100 - i));
    REQUIRE(a.slope() == Approx(-1.0).margin(0.05));
    REQUIRE(a.trend() == keikoupp::analyzer<TimeMode::fixed, CFG>::trend::falling);
}

TEST_CASE("constant series stays flat") {
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    for (int i = 0; i < 100; ++i) a.push(10.0);
    REQUIRE(a.slope() == Approx(0.0).margin(1e-9));
    REQUIRE(a.trend() == keikoupp::analyzer<TimeMode::fixed, CFG>::trend::flat);
}

TEST_CASE("trend is unknown before window fills") {
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    a.push(1.0);
    a.push(2.0);
    REQUIRE(a.trend() == keikoupp::analyzer<TimeMode::fixed, CFG>::trend::unknown);
}

TEST_CASE("fixed and realtime agree for unit-spaced input") {
    keikoupp::analyzer<TimeMode::fixed, CFG> fa;
    keikoupp::analyzer<TimeMode::realtime, CFG> ra;
    for (int i = 0; i < 100; ++i) {
        fa.push(static_cast<double>(i));
        ra.push(static_cast<double>(i), static_cast<double>(i));  // Δt=1 で実時刻=点数
    }
    REQUIRE(ra.slope() == Approx(fa.slope()).margin(0.05));
}

TEST_CASE("slope is accurate with large absolute timestamps") {
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    constexpr double t0 = 1'700'000'000.0;
    for (int i = 0; i < 100; ++i) {
        a.push(t0 + 60.0 * i, 1000.0 - 2.0 * i);
    }
    REQUIRE(a.slope() == Approx(-2.0 / 60.0).margin(1e-9));
}

TEST_CASE("slope does not drift over long streams") {
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    for (int i = 0; i < 100000; ++i) {
        a.push(1'700'000'000.0 + 60.0 * i, 5.0 * i);
    }
    REQUIRE(a.slope() == Approx(5.0 / 60.0).margin(1e-9));
}

TEST_CASE("incremental slope matches direct regression over sliding windows") {
    constexpr std::size_t W = CFG.window;
    std::array<double, W> fixed_x{}, real_x{}, yv{};
    auto direct_slope = [&](const std::array<double, W>& x) {
        double mx = 0.0;
        double my = 0.0;
        for (std::size_t i = 0; i < W; ++i) {
            mx += x[i];
            my += yv[i];
        }
        mx /= static_cast<double>(W);
        my /= static_cast<double>(W);
        double sxx = 0.0;
        double sxy = 0.0;
        for (std::size_t i = 0; i < W; ++i) {
            const double dx = x[i] - mx;
            const double dy = yv[i] - my;
            sxx += dx * dx;
            sxy += dx * dy;
        }
        return sxy / sxx;
    };
    keikoupp::analyzer<TimeMode::fixed, CFG> fixed;
    keikoupp::analyzer<TimeMode::realtime, CFG> realtime;
    constexpr double t0 = 1'700'000'000.0;
    for (int i = 0; i < 200; ++i) {
        const double v = 1e6 + 0.5 * i + 0.1 * ((i * 37) % 7 - 3);
        const double t = t0 + 60.0 * i + 7.0 * (i % 3);
        fixed.push(v);
        realtime.push(t, v);
        const std::size_t slot = static_cast<std::size_t>(i) % W;
        fixed_x[slot] = static_cast<double>(i);
        real_x[slot] = t;
        yv[slot] = v;
        if (i >= static_cast<int>(W) - 1) {
            REQUIRE(fixed.slope() == Approx(direct_slope(fixed_x)).margin(1e-9));
            REQUIRE(realtime.slope() == Approx(direct_slope(real_x)).margin(1e-9));
        }
    }
}

TEST_CASE("slope handles large y offset, timestamp jump, and degenerate x") {
    {
        keikoupp::analyzer<TimeMode::fixed, CFG> a;
        for (int i = 0; i < 100; ++i) a.push(1e12 + 1e-4 * i);
        REQUIRE(a.slope() == Approx(1e-4).margin(1e-6));
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        a.push(0.0, 100.0);
        for (int i = 1; i < 100; ++i) {
            a.push(1'700'000'000.0 + 1.0 * i, 1000.0 - 2.0 * i);
        }
        REQUIRE(a.slope() == Approx(-2.0).margin(1e-9));
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        for (int i = 0; i < 5; ++i) a.push(static_cast<double>(i), static_cast<double>(i));
        for (int i = 0; i < 50; ++i) a.push(10.2, static_cast<double>(i));
        REQUIRE(a.slope() != a.slope());  // NaN
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        for (int i = 0; i < 100; ++i) {
            a.push(60.0 * i, 1e12 + 1e-4 * i);
        }
        REQUIRE(a.slope() == Approx(1e-4 / 60.0).margin(1e-8));
    }
}

TEST_CASE("slope recovers after a spike at the oldest point leaves the window") {
    {
        keikoupp::analyzer<TimeMode::fixed, CFG> a;
        a.push(1e20);
        for (int i = 1; i <= 62; ++i) {
            a.push(static_cast<double>(i));
            if (i >= 40) REQUIRE(a.slope() == Approx(1.0).margin(1e-9));
        }
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        a.push(0.0, 1e20);
        for (int i = 1; i <= 62; ++i) {
            a.push(60.0 * i, static_cast<double>(i));
            if (i >= 40) REQUIRE(a.slope() == Approx(1.0 / 60.0).margin(1e-9));
        }
    }
    {
        constexpr auto W100 = keikoupp::Config{0.2, 0.05, 1.0, 0.05, 1.0, 100, 2};
        keikoupp::analyzer<TimeMode::fixed, W100> a;
        a.push(0.0);
        for (int i = 1; i <= 120; ++i) {
            a.push(i == 1 ? 1e20 : static_cast<double>(i));
            if (i >= 101) REQUIRE(a.slope() == Approx(1.0).margin(1e-9));
        }
    }
}

TEST_CASE("slope stays scale-invariant for small signals and moderate spikes") {
    {
        keikoupp::analyzer<TimeMode::fixed, CFG> a;
        for (int i = 0; i <= 80; ++i) {
            a.push(i == 40 ? 1e3 : 1e-15 * i);
        }
        REQUIRE(a.slope() == Approx(1e-15).margin(1e-24));
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        for (int i = 0; i <= 80; ++i) {
            a.push(60.0 * i, i == 40 ? 1e3 : 1e-15 * i);
        }
        REQUIRE(a.slope() == Approx(1e-15 / 60.0).margin(1e-26));
    }
}

TEST_CASE("slope recovers after graduated decaying spikes leave the window") {
    {
        keikoupp::analyzer<TimeMode::fixed, CFG> a;
        for (int i = 0; i <= 95; ++i) {
            double v = static_cast<double>(i);
            if (i == 40) v = 1e20;
            if (i == 41) v = 1e17;
            if (i == 42) v = 1e14;
            if (i == 43) v = 1e11;
            if (i == 44) v = 1e8;
            if (i == 45) v = 1e5;
            a.push(v);
            if (i >= 85) REQUIRE(a.slope() == Approx(1.0).margin(1e-9));
        }
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        for (int i = 0; i <= 95; ++i) {
            double v = static_cast<double>(i);
            if (i == 40) v = 1e20;
            if (i == 41) v = 1e17;
            if (i == 42) v = 1e14;
            if (i == 43) v = 1e11;
            if (i == 44) v = 1e8;
            if (i == 45) v = 1e5;
            a.push(60.0 * i, v);
            if (i >= 85) REQUIRE(a.slope() == Approx(1.0 / 60.0).margin(1e-9));
        }
    }
    {
        keikoupp::analyzer<TimeMode::fixed, CFG> a;
        for (int i = 0; i <= 105; ++i) {
            double v = static_cast<double>(i);
            if (i >= 40 && i < 58) v = 1e20 * std::pow(0.1, i - 40);
            a.push(v);
            if (i >= 97) REQUIRE(a.slope() == Approx(1.0).margin(1e-9));
        }
    }
}

TEST_CASE("realtime slope stays accurate for symmetric stationary patterns") {
    constexpr std::size_t W = 40;
    std::array<double, W> xw{}, yw{};
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    const double pattern[4] = {8.0, 12.0, 12.0, 8.0};
    for (int i = 0; i < 200; ++i) {
        const double t = 60.0 * i;
        const double v = pattern[i % 4];
        a.push(t, v);
        xw[static_cast<std::size_t>(i) % W] = t;
        yw[static_cast<std::size_t>(i) % W] = v;
        if (i >= static_cast<int>(W) - 1) {
            double mx = 0.0;
            double my = 0.0;
            for (std::size_t k = 0; k < W; ++k) {
                mx += xw[k];
                my += yw[k];
            }
            mx /= static_cast<double>(W);
            my /= static_cast<double>(W);
            double sxx = 0.0;
            double sxy = 0.0;
            for (std::size_t k = 0; k < W; ++k) {
                const double dx = xw[k] - mx;
                const double dy = yw[k] - my;
                sxx += dx * dx;
                sxy += dx * dy;
            }
            REQUIRE(a.slope() == Approx(sxy / sxx).margin(1e-9));
        }
    }
}

TEST_CASE("slope handles huge finite values without syy overflow rebase loop") {
    {
        keikoupp::analyzer<TimeMode::fixed, CFG> a;
        for (int i = 0; i <= 100; ++i) {
            a.push(1e200 * (1.0 + 1e-3 * i));
        }
        REQUIRE(a.slope() == Approx(1e197).epsilon(1e-9));
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        for (int i = 0; i <= 100; ++i) {
            a.push(60.0 * i, 1e200 * (1.0 + 1e-3 * i));
        }
        REQUIRE(a.slope() == Approx(1e197 / 60.0).epsilon(1e-9));
    }
}

TEST_CASE("slope handles tiny values without underflow-triggered rebase") {
    {
        keikoupp::analyzer<TimeMode::fixed, CFG> a;
        for (int i = 0; i <= 100; ++i) a.push(1e-200 * i);
        REQUIRE(a.slope() == Approx(1e-200).margin(1e-214));
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        for (int i = 0; i <= 100; ++i) a.push(60.0 * i, 1e-200 * i);
        REQUIRE(a.slope() == Approx(1e-200 / 60.0).margin(1e-216));
    }
}

TEST_CASE("realtime slope handles nanosecond timestamps with y spike") {
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    for (int i = 0; i <= 80; ++i) {
        a.push(1e9 * i, i == 40 ? 1e15 : 1e-3 * i);
    }
    REQUIRE(a.slope() == Approx(1e-12).margin(1e-21));
}

TEST_CASE("slope recovers after a y level jump leaves the window") {
    {
        keikoupp::analyzer<TimeMode::fixed, CFG> a;
        a.push(0.0);
        for (int i = 1; i <= 50; ++i) {
            a.push(1e12 + 1e-4 * i);
            if (i >= 40) REQUIRE(a.slope() == Approx(1e-4).margin(1e-6));
        }
    }
    {
        keikoupp::analyzer<TimeMode::realtime, CFG> a;
        a.push(0.0, 0.0);
        for (int i = 1; i <= 50; ++i) {
            a.push(60.0 * i, 1e12 + 1e-4 * i);
            if (i >= 40) REQUIRE(a.slope() == Approx(1e-4 / 60.0).margin(1e-8));
        }
    }
}

TEST_CASE("realtime slope recovers after an x offset jump leaves the window") {
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    a.push(0.0, 0.0);
    for (int i = 1; i <= 50; ++i) {
        a.push(5e8 + 100.0 * i, 100.0 * i);
        if (i >= 40) REQUIRE(a.slope() == Approx(1.0).margin(1e-9));
    }
}

TEST_CASE("realtime slope recovers immediately after a huge spike leaves the window") {
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    for (int i = 0; i < 100; ++i) a.push(60.0 * i, static_cast<double>(i));
    a.push(100.0 * 60.0, 1e16);
    for (int i = 0; i < 60; ++i) {
        a.push(60.0 * (101 + i), static_cast<double>(101 + i));
    }
    REQUIRE(a.slope() == Approx(1.0 / 60.0).margin(1e-9));
}

TEST_CASE("slope recovers immediately after a huge spike leaves the window") {
    keikoupp::analyzer<TimeMode::fixed, CFG> a;
    for (int i = 0; i < 100; ++i) a.push(static_cast<double>(i));
    a.push(1e16);
    for (int i = 0; i < 60; ++i) a.push(static_cast<double>(101 + i));
    REQUIRE(a.slope() == Approx(1.0).margin(1e-9));
}

TEST_CASE("forecast extrapolates and interpolates along the fitted line") {
    // 計画書の 2 点のみ版では回帰窓 (window=40) が満ちず slope が NaN になるため、
    // 同じ直線 (t, 5t) を 40 点投入して窓を満たす構成に変更した。
    // 直線 v = 5t なので forecast(5) ≈ 5.0 が期待される。
    keikoupp::analyzer<TimeMode::realtime, CFG> a;
    for (int i = 0; i < 40; ++i) a.push(static_cast<double>(i), 5.0 * i);
    REQUIRE(a.slope() == Approx(5.0).margin(0.05));
    REQUIRE(a.forecast(5.0) == Approx(5.0).margin(0.5));
}

TEST_CASE("realtime trend classification is invariant to time unit") {
    constexpr auto CFG = keikoupp::Config{0.2, 20.0, 100.0, 20.0, 200.0, 20, 3};
    keikoupp::analyzer<TimeMode::realtime, CFG> up_sec, up_ms;
    keikoupp::analyzer<TimeMode::realtime, CFG> down_sec, down_ms;
    keikoupp::analyzer<TimeMode::realtime, CFG> flat_sec, flat_ms;
    for (int i = 0; i < 60; ++i) {
        const double noise = 0.01 * (i % 2 ? 1.0 : -1.0);
        const double t = static_cast<double>(i);
        const double v_up = 10.0 + 0.05 * i + noise;
        const double v_down = 10.0 - 0.05 * i + noise;
        const double v_flat = 10.0 + noise;
        up_sec.push(t, v_up);
        up_ms.push(t * 1000.0, v_up);
        down_sec.push(t, v_down);
        down_ms.push(t * 1000.0, v_down);
        flat_sec.push(t, v_flat);
        flat_ms.push(t * 1000.0, v_flat);
    }
    REQUIRE(up_sec.trend() == up_ms.trend());
    REQUIRE(up_sec.trend() == decltype(up_sec)::trend::rising);
    REQUIRE(down_sec.trend() == down_ms.trend());
    REQUIRE(down_sec.trend() == decltype(down_sec)::trend::falling);
    REQUIRE(flat_sec.trend() == flat_ms.trend());
    REQUIRE(flat_sec.trend() == decltype(flat_sec)::trend::flat);

    // 不等間隔サンプリングでも、時間単位を変えずに同じ傾向になる
    keikoupp::analyzer<TimeMode::realtime, CFG> irr_sec, irr_ms;
    double t = 0.0;
    for (int i = 0; i < 60; ++i) {
        const double v = 10.0 + 0.05 * i + 0.01 * (i % 2 ? 1.0 : -1.0);
        irr_sec.push(t, v);
        irr_ms.push(t * 1000.0, v);
        t += (i % 2 ? 1.0 : 3.0);
    }
    REQUIRE(irr_sec.trend() == irr_ms.trend());
    REQUIRE(irr_sec.trend() == decltype(irr_sec)::trend::rising);
}

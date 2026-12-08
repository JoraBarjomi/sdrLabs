#include "gui.h"

#include <GL/glew.h>
#include <SDL2/SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl2.h"
#include "imgui.h"
#include "implot.h"

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kFullScale = 32768.0f;
constexpr int kWfRows = 64;
constexpr int kWfCols = 128;

enum class WinType : int { Hann = 0, Hamming = 1, Blackman = 2, Rect = 3 };
enum class ThemeId : int { Graphite = 0, LabLight = 1, Phosphor = 2 };

enum PlotId : int {
  kPlotRxSpec = 0,
  kPlotWaterfall,
  kPlotRxConst,
  kPlotRxScope,
  kPlotEyeI,
  kPlotEyeQ,
  kPlotAmpPhase,
  kPlotInstFreq,
  kPlotHistAdc,
  kPlotAutocorr,
  kPlotXcorrTx,
  kPlotTrend,
  kPlotTxConst,
  kPlotTxScope,
  kPlotTxSpec,
  kPlotCount
};

struct PlotMeta {
  const char* name;
  const char* category;
  bool default_on;
};

constexpr std::array<PlotMeta, kPlotCount> kPlotMeta = {{
    {"RX: Спектр (FFT)", "RX", true},
    {"RX: Waterfall", "RX", true},
    {"RX: Созвездие I/Q", "RX", true},
    {"RX: Осциллограф I/Q", "RX", true},
    {"DSP: Глазковая (I)", "DSP", false},
    {"DSP: Глазковая (Q)", "DSP", false},
    {"DSP: Огибающая и фаза", "DSP", false},
    {"DSP: Мгновенная частота", "DSP", false},
    {"DSP: Гистограмма АЦП", "DSP", false},
    {"DSP: Автокорреляция |R(t)|", "DSP", false},
    {"DSP: Корреляция с TX", "DSP", false},
    {"Монитор: Мощность и EVM", "Монитор", false},
    {"TX: Созвездие (эталон)", "TX", false},
    {"TX: Сигнал после фильтра", "TX", false},
    {"TX: Спектр (эталон)", "TX", false},
}};

struct Palette {
  ImVec4 ch1;     // I / основной канал
  ImVec4 ch2;     // Q / второй канал
  ImVec4 ch3;     // огибающая / TX / доп.
  ImVec4 avg;     // усреднение
  ImVec4 peak;    // peak hold / маркер
  ImVec4 alert;   // клиппинг / ошибки
  ImVec4 ok;      // онлайн-статус
  ImVec4 muted;   // вторичный текст
  ImVec4 hdr_bg;  // полоса заголовка графика
  ImVec4 clear;   // фон OpenGL
};

Palette apply_theme(ThemeId theme) {
  Palette p{};
  ImGuiStyle& st = ImGui::GetStyle();
  st.WindowRounding = 0.0f;
  st.ChildRounding = 0.0f;
  st.FrameRounding = 2.0f;
  st.GrabRounding = 2.0f;
  st.TabRounding = 2.0f;
  st.ScrollbarRounding = 0.0f;
  st.PopupRounding = 2.0f;
  st.WindowBorderSize = 1.0f;
  st.ChildBorderSize = 1.0f;
  st.FrameBorderSize = 1.0f;
  st.WindowPadding = ImVec2(6, 6);
  st.FramePadding = ImVec2(6, 3);
  st.ItemSpacing = ImVec2(6, 4);
  st.ScrollbarSize = 12.0f;

  ImVec4* c = st.Colors;

  if (theme == ThemeId::LabLight) {
    ImGui::StyleColorsLight();
    ImPlot::StyleColorsLight();

    c[ImGuiCol_WindowBg] = ImVec4(0.92f, 0.92f, 0.91f, 1.0f);
    c[ImGuiCol_ChildBg] = ImVec4(0.95f, 0.95f, 0.94f, 1.0f);
    c[ImGuiCol_MenuBarBg] = ImVec4(0.87f, 0.87f, 0.86f, 1.0f);
    c[ImGuiCol_Border] = ImVec4(0.72f, 0.72f, 0.70f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(0.99f, 0.99f, 0.99f, 1.0f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.93f, 0.94f, 0.96f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.86f, 0.89f, 0.94f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.86f, 0.86f, 0.85f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.79f, 0.81f, 0.84f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.70f, 0.74f, 0.80f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.84f, 0.85f, 0.86f, 1.0f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.77f, 0.80f, 0.84f, 1.0f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.68f, 0.74f, 0.82f, 1.0f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.18f, 0.42f, 0.68f, 1.0f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.12f, 0.34f, 0.60f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(0.12f, 0.40f, 0.68f, 1.0f);
    c[ImGuiCol_Tab] = ImVec4(0.85f, 0.85f, 0.84f, 1.0f);
    c[ImGuiCol_TabHovered] = ImVec4(0.78f, 0.80f, 0.83f, 1.0f);
#if IMGUI_VERSION_NUM >= 19090
    c[ImGuiCol_TabSelected] = ImVec4(0.96f, 0.96f, 0.95f, 1.0f);
#else
    c[ImGuiCol_TabActive] = ImVec4(0.96f, 0.96f, 0.95f, 1.0f);
#endif
    c[ImGuiCol_Text] = ImVec4(0.12f, 0.12f, 0.12f, 1.0f);

    ImPlotStyle& ps = ImPlot::GetStyle();
    ps.PlotPadding = ImVec2(6, 6);
    ps.Colors[ImPlotCol_FrameBg] = ImVec4(0.95f, 0.95f, 0.94f, 1.0f);
    ps.Colors[ImPlotCol_PlotBg] = ImVec4(1.00f, 1.00f, 1.00f, 1.0f);
    ps.Colors[ImPlotCol_PlotBorder] = ImVec4(0.68f, 0.68f, 0.66f, 1.0f);
    ps.Colors[ImPlotCol_AxisGrid] = ImVec4(0.72f, 0.72f, 0.72f, 0.45f);

    p.ch1 = ImVec4(0.08f, 0.36f, 0.68f, 1.0f);
    p.ch2 = ImVec4(0.80f, 0.40f, 0.06f, 1.0f);
    p.ch3 = ImVec4(0.12f, 0.54f, 0.28f, 1.0f);
    p.avg = ImVec4(0.32f, 0.32f, 0.32f, 1.0f);
    p.peak = ImVec4(0.76f, 0.18f, 0.18f, 1.0f);
    p.alert = ImVec4(0.78f, 0.12f, 0.12f, 1.0f);
    p.ok = ImVec4(0.10f, 0.52f, 0.24f, 1.0f);
    p.muted = ImVec4(0.42f, 0.42f, 0.42f, 1.0f);
    p.hdr_bg = ImVec4(0.86f, 0.86f, 0.85f, 1.0f);
    p.clear = ImVec4(0.92f, 0.92f, 0.91f, 1.0f);
  } else if (theme == ThemeId::Phosphor) {
    ImGui::StyleColorsDark();
    ImPlot::StyleColorsDark();

    c[ImGuiCol_WindowBg] = ImVec4(0.04f, 0.05f, 0.04f, 1.0f);
    c[ImGuiCol_ChildBg] = ImVec4(0.06f, 0.08f, 0.06f, 1.0f);
    c[ImGuiCol_MenuBarBg] = ImVec4(0.07f, 0.09f, 0.07f, 1.0f);
    c[ImGuiCol_Border] = ImVec4(0.16f, 0.28f, 0.16f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(0.09f, 0.13f, 0.09f, 1.0f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.13f, 0.20f, 0.13f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.16f, 0.26f, 0.16f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.10f, 0.16f, 0.10f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.15f, 0.26f, 0.15f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.20f, 0.34f, 0.20f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.11f, 0.18f, 0.11f, 1.0f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.15f, 0.26f, 0.15f, 1.0f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.20f, 0.34f, 0.20f, 1.0f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.32f, 0.82f, 0.36f, 1.0f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.46f, 0.94f, 0.50f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(0.38f, 0.90f, 0.42f, 1.0f);
    c[ImGuiCol_Tab] = ImVec4(0.08f, 0.12f, 0.08f, 1.0f);
    c[ImGuiCol_TabHovered] = ImVec4(0.14f, 0.24f, 0.14f, 1.0f);
#if IMGUI_VERSION_NUM >= 19090
    c[ImGuiCol_TabSelected] = ImVec4(0.14f, 0.26f, 0.14f, 1.0f);
#else
    c[ImGuiCol_TabActive] = ImVec4(0.14f, 0.26f, 0.14f, 1.0f);
#endif
    c[ImGuiCol_Text] = ImVec4(0.78f, 0.92f, 0.78f, 1.0f);

    ImPlotStyle& ps = ImPlot::GetStyle();
    ps.PlotPadding = ImVec2(6, 6);
    ps.Colors[ImPlotCol_FrameBg] = ImVec4(0.05f, 0.07f, 0.05f, 1.0f);
    ps.Colors[ImPlotCol_PlotBg] = ImVec4(0.02f, 0.04f, 0.02f, 1.0f);
    ps.Colors[ImPlotCol_PlotBorder] = ImVec4(0.18f, 0.32f, 0.18f, 1.0f);
    ps.Colors[ImPlotCol_AxisGrid] = ImVec4(0.22f, 0.44f, 0.22f, 0.28f);

    p.ch1 = ImVec4(0.30f, 0.92f, 0.36f, 1.0f);
    p.ch2 = ImVec4(0.92f, 0.74f, 0.22f, 1.0f);
    p.ch3 = ImVec4(0.46f, 0.84f, 0.72f, 1.0f);
    p.avg = ImVec4(0.72f, 0.88f, 0.72f, 1.0f);
    p.peak = ImVec4(0.95f, 0.46f, 0.24f, 1.0f);
    p.alert = ImVec4(0.96f, 0.32f, 0.28f, 1.0f);
    p.ok = ImVec4(0.32f, 0.90f, 0.38f, 1.0f);
    p.muted = ImVec4(0.44f, 0.62f, 0.44f, 1.0f);
    p.hdr_bg = ImVec4(0.08f, 0.12f, 0.08f, 1.0f);
    p.clear = ImVec4(0.04f, 0.05f, 0.04f, 1.0f);
  } else {
    // Графит (нейтральный матовый интерфейс осциллографа)
    ImGui::StyleColorsDark();
    ImPlot::StyleColorsDark();

    c[ImGuiCol_WindowBg] = ImVec4(0.085f, 0.085f, 0.088f, 1.0f);
    c[ImGuiCol_ChildBg] = ImVec4(0.110f, 0.110f, 0.114f, 1.0f);
    c[ImGuiCol_MenuBarBg] = ImVec4(0.125f, 0.125f, 0.130f, 1.0f);
    c[ImGuiCol_PopupBg] = ImVec4(0.115f, 0.115f, 0.120f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.220f, 0.220f, 0.228f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(0.155f, 0.155f, 0.160f, 1.0f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.205f, 0.205f, 0.212f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.250f, 0.250f, 0.260f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.175f, 0.175f, 0.182f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.240f, 0.240f, 0.248f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.300f, 0.300f, 0.310f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.185f, 0.185f, 0.192f, 1.0f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.250f, 0.250f, 0.260f, 1.0f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.310f, 0.310f, 0.320f, 1.0f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.84f, 0.56f, 0.18f, 1.0f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.94f, 0.66f, 0.24f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(0.88f, 0.62f, 0.22f, 1.0f);
    c[ImGuiCol_Tab] = ImVec4(0.140f, 0.140f, 0.145f, 1.0f);
    c[ImGuiCol_TabHovered] = ImVec4(0.225f, 0.225f, 0.232f, 1.0f);
#if IMGUI_VERSION_NUM >= 19090
    c[ImGuiCol_TabSelected] = ImVec4(0.220f, 0.220f, 0.230f, 1.0f);
#else
    c[ImGuiCol_TabActive] = ImVec4(0.220f, 0.220f, 0.230f, 1.0f);
#endif
    c[ImGuiCol_Separator] = ImVec4(0.24f, 0.24f, 0.25f, 1.0f);
    c[ImGuiCol_Text] = ImVec4(0.88f, 0.88f, 0.88f, 1.0f);

    ImPlotStyle& ps = ImPlot::GetStyle();
    ps.PlotPadding = ImVec2(6, 6);
    ps.Colors[ImPlotCol_FrameBg] = ImVec4(0.105f, 0.105f, 0.110f, 1.0f);
    ps.Colors[ImPlotCol_PlotBg] = ImVec4(0.068f, 0.068f, 0.072f, 1.0f);
    ps.Colors[ImPlotCol_PlotBorder] = ImVec4(0.24f, 0.24f, 0.25f, 1.0f);
    ps.Colors[ImPlotCol_AxisGrid] = ImVec4(0.45f, 0.45f, 0.46f, 0.24f);
    ps.Colors[ImPlotCol_LegendBg] = ImVec4(0.10f, 0.10f, 0.105f, 0.90f);
    ps.Colors[ImPlotCol_LegendBorder] = ImVec4(0.26f, 0.26f, 0.27f, 1.0f);

    // Цвета лучей в духе Tektronix / Keysight
    p.ch1 = ImVec4(0.92f, 0.74f, 0.24f, 1.0f);   // CH1 жёлтый
    p.ch2 = ImVec4(0.32f, 0.68f, 0.88f, 1.0f);   // CH2 стальной голубой
    p.ch3 = ImVec4(0.34f, 0.76f, 0.44f, 1.0f);   // CH3 зелёный
    p.avg = ImVec4(0.76f, 0.76f, 0.78f, 1.0f);   // средний светло-серый
    p.peak = ImVec4(0.86f, 0.36f, 0.28f, 1.0f);  // peak терракотовый
    p.alert = ImVec4(0.90f, 0.28f, 0.24f, 1.0f);
    p.ok = ImVec4(0.34f, 0.78f, 0.44f, 1.0f);
    p.muted = ImVec4(0.56f, 0.56f, 0.58f, 1.0f);
    p.hdr_bg = ImVec4(0.145f, 0.145f, 0.150f, 1.0f);
    p.clear = ImVec4(0.085f, 0.085f, 0.088f, 1.0f);
  }

  return p;
}

ImPlotSpec line_spec(const ImVec4& col, float weight = 1.4f) {
  ImPlotSpec s;
  s.LineColor = col;
  s.LineWeight = weight;
  return s;
}

ImPlotSpec fill_spec(const ImVec4& col, float alpha = 0.45f) {
  ImPlotSpec s;
  s.FillColor = col;
  s.FillAlpha = alpha;
  return s;
}

ImPlotSpec marker_spec(ImPlotMarker marker, float size, const ImVec4& col) {
  ImPlotSpec s;
  s.Marker = marker;
  s.MarkerSize = size;
  s.MarkerLineColor = col;
  s.MarkerFillColor = col;
  return s;
}

// ==================== DSP ====================

void fft(std::vector<std::complex<float>>& a, bool inverse = false) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; i++) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  const float dir = inverse ? 2.0f : -2.0f;
  for (size_t len = 2; len <= n; len <<= 1) {
    const float ang = dir * kPi / static_cast<float>(len);
    const std::complex<float> wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      std::complex<float> w(1.0f, 0.0f);
      for (size_t k = 0; k < len / 2; k++) {
        const std::complex<float> u = a[i + k];
        const std::complex<float> v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= wl;
      }
    }
  }
  if (inverse && n > 0) {
    const float inv_n = 1.0f / static_cast<float>(n);
    for (auto& x : a) x *= inv_n;
  }
}

float window_val(WinType type, size_t k, size_t m) {
  if (m <= 1 || type == WinType::Rect) return 1.0f;
  const float x =
      2.0f * kPi * static_cast<float>(k) / static_cast<float>(m - 1);
  switch (type) {
    case WinType::Hann:
      return 0.5f - 0.5f * std::cos(x);
    case WinType::Hamming:
      return 0.54f - 0.46f * std::cos(x);
    case WinType::Blackman:
      return 0.42f - 0.5f * std::cos(x) + 0.08f * std::cos(2.0f * x);
    default:
      return 1.0f;
  }
}

struct Spectrum {
  std::vector<float> freq_mhz;
  std::vector<float> db;
  float peak_freq_mhz = 0.0f;
  float peak_db = -120.0f;
};

void compute_spectrum(const std::vector<float>& si,
                      const std::vector<float>& sq, double fs, size_t fft_size,
                      WinType win, Spectrum& out) {
  const size_t avail = std::min(si.size(), sq.size());
  if (avail < 16 || fft_size < 16) {
    out.freq_mhz.clear();
    out.db.clear();
    return;
  }
  const size_t m = std::min(avail, fft_size);
  std::vector<std::complex<float>> a(fft_size, {0.0f, 0.0f});
  float win_sum = 0.0f;
  for (size_t k = 0; k < m; k++) {
    const float w = window_val(win, k, m);
    win_sum += w;
    a[k] = {(si[k] / kFullScale) * w, (sq[k] / kFullScale) * w};
  }
  fft(a, false);

  const float norm = std::max(win_sum, 1.0f);
  out.freq_mhz.resize(fft_size);
  out.db.resize(fft_size);
  out.peak_db = -200.0f;
  out.peak_freq_mhz = 0.0f;

  for (size_t k = 0; k < fft_size; k++) {
    const size_t src = (k + fft_size / 2) % fft_size;
    const float f = static_cast<float>(
        (static_cast<double>(k) - static_cast<double>(fft_size) / 2.0) * fs /
        static_cast<double>(fft_size) / 1e6);
    const float mag = std::abs(a[src]) / norm;
    const float val = 20.0f * std::log10(mag + 1e-7f);
    out.freq_mhz[k] = f;
    out.db[k] = val;
    if (val > out.peak_db) {
      out.peak_db = val;
      out.peak_freq_mhz = f;
    }
  }
}

void compute_autocorr(const std::vector<float>& si,
                      const std::vector<float>& sq, std::vector<float>& out,
                      size_t max_lag = 128) {
  const size_t n = std::min(si.size(), sq.size());
  if (n < 32) {
    out.clear();
    return;
  }
  const size_t L = std::min(max_lag, n / 2);
  const size_t M = std::min<size_t>(n - L, 512);
  out.resize(L);

  double r0 = 0.0;
  for (size_t k = 0; k < M; k++) {
    r0 +=
        static_cast<double>(si[k]) * si[k] + static_cast<double>(sq[k]) * sq[k];
  }
  if (r0 < 1e-9) {
    std::fill(out.begin(), out.end(), 0.0f);
    return;
  }

  for (size_t lag = 0; lag < L; lag++) {
    double re = 0.0, im = 0.0;
    for (size_t k = 0; k < M; k++) {
      const double a = si[k + lag], b = sq[k + lag];
      const double c = si[k], d = sq[k];
      re += a * c + b * d;
      im += b * c - a * d;
    }
    out[lag] = static_cast<float>(std::hypot(re, im) / r0);
  }
}

// Быстрая кросс-корреляция RX с TX-эталоном через БПФ
void compute_xcorr_tx(const std::vector<float>& rx_i,
                      const std::vector<float>& rx_q,
                      const std::vector<float>& tx_i,
                      const std::vector<float>& tx_q, std::vector<float>& out,
                      size_t& peak_idx, float& peak_val) {
  out.clear();
  peak_idx = 0;
  peak_val = 0.0f;
  if (rx_i.size() < 32 || tx_i.size() < 8) return;

  const size_t nt = std::min<size_t>(tx_i.size(), 1024);
  const size_t nr = std::min<size_t>(rx_i.size(), 4096 - nt);
  if (nr <= nt) return;

  size_t m = 1;
  while (m < nr + nt) m <<= 1;

  std::vector<std::complex<float>> a(m, {0.0f, 0.0f});
  std::vector<std::complex<float>> b(m, {0.0f, 0.0f});
  double er = 0.0, et = 0.0;
  for (size_t k = 0; k < nr; k++) {
    a[k] = {rx_i[k], rx_q[k]};
    er += static_cast<double>(rx_i[k]) * rx_i[k] +
          static_cast<double>(rx_q[k]) * rx_q[k];
  }
  for (size_t k = 0; k < nt; k++) {
    b[k] = {tx_i[k], tx_q[k]};
    et += static_cast<double>(tx_i[k]) * tx_i[k] +
          static_cast<double>(tx_q[k]) * tx_q[k];
  }
  const double denom =
      std::sqrt(et * er * (static_cast<double>(nt) / nr)) + 1e-9;

  fft(a, false);
  fft(b, false);
  for (size_t k = 0; k < m; k++) {
    a[k] *= std::conj(b[k]);
  }
  fft(a, true);

  const size_t valid = nr - nt + 1;
  out.resize(valid);
  for (size_t k = 0; k < valid; k++) {
    const float v = static_cast<float>(std::abs(a[k]) / denom);
    out[k] = v;
    if (v > peak_val) {
      peak_val = v;
      peak_idx = k;
    }
  }
}

void split_iq(const std::vector<int16_t>& iq, std::vector<float>& i,
              std::vector<float>& q) {
  const size_t n = iq.size() / 2;
  i.resize(n);
  q.resize(n);
  for (size_t k = 0; k < n; k++) {
    i[k] = static_cast<float>(iq[2 * k]);
    q[k] = static_cast<float>(iq[2 * k + 1]);
  }
}

struct Waterfall {
  std::vector<float> grid;
  float f_min = -1.0f;
  float f_max = 1.0f;

  Waterfall() : grid(kWfRows * kWfCols, -110.0f) {}
  void clear() { std::fill(grid.begin(), grid.end(), -110.0f); }

  void push(const Spectrum& s) {
    if (s.db.empty()) return;
    f_min = s.freq_mhz.front();
    f_max = s.freq_mhz.back();
    std::memmove(grid.data() + kWfCols, grid.data(),
                 static_cast<size_t>((kWfRows - 1) * kWfCols) * sizeof(float));
    const size_t n = s.db.size();
    for (int c = 0; c < kWfCols; c++) {
      const size_t b0 = (static_cast<size_t>(c) * n) / kWfCols;
      const size_t b1 =
          std::max(b0 + 1, (static_cast<size_t>(c + 1) * n) / kWfCols);
      float mx = -140.0f;
      for (size_t b = b0; b < std::min(b1, n); b++) {
        if (s.db[b] > mx) mx = s.db[b];
      }
      grid[c] = mx;
    }
  }
};

struct RxMetrics {
  float dc_i = 0.0f;
  float dc_q = 0.0f;
  float power_dbfs = -120.0f;
  float peak_amp = 0.0f;
  float papr_db = 0.0f;
  bool clipping = false;
  float evm_pct = 0.0f;
  float est_snr_db = 0.0f;
};

void compute_metrics(const std::vector<float>& raw_i,
                     const std::vector<float>& raw_q,
                     const std::vector<float>& con_x,
                     const std::vector<float>& con_y, RxMetrics& m) {
  const size_t n = raw_i.size();
  if (n == 0) {
    m = {};
    return;
  }
  double sum_i = 0.0, sum_q = 0.0, sum_p = 0.0;
  float pk = 0.0f;
  for (size_t k = 0; k < n; k++) {
    const float i = raw_i[k];
    const float q = raw_q[k];
    sum_i += i;
    sum_q += q;
    sum_p += static_cast<double>(i) * i + static_cast<double>(q) * q;
    pk = std::max(pk, std::max(std::fabs(i), std::fabs(q)));
  }
  m.dc_i = static_cast<float>(sum_i / n);
  m.dc_q = static_cast<float>(sum_q / n);
  const float rms = std::sqrt(static_cast<float>(sum_p / n));
  m.peak_amp = pk;
  m.clipping = (pk >= 32000.0f);
  m.power_dbfs = 20.0f * std::log10(rms / kFullScale + 1e-7f);
  m.papr_db =
      (rms > 1e-3f) ? 20.0f * std::log10((pk * std::sqrt(2.0f)) / rms) : 0.0f;

  if (!con_x.empty()) {
    double r2 = 0.0;
    for (size_t k = 0; k < con_x.size(); k++) {
      r2 += con_x[k] * con_x[k] + con_y[k] * con_y[k];
    }
    const float ref = std::sqrt(static_cast<float>(r2 / con_x.size()));
    if (ref > 1e-4f) {
      const float target = ref / std::sqrt(2.0f);
      double err2 = 0.0;
      for (size_t k = 0; k < con_x.size(); k++) {
        const float di = con_x[k] - ((con_x[k] >= 0.0f) ? target : -target);
        const float dq = con_y[k] - ((con_y[k] >= 0.0f) ? target : -target);
        err2 += di * di + dq * dq;
      }
      const float evm =
          std::sqrt(static_cast<float>(err2 / con_x.size())) / ref;
      m.evm_pct = evm * 100.0f;
      m.est_snr_db = -20.0f * std::log10(evm + 1e-4f);
    }
  }
}

std::string bits_to_ascii(const std::vector<uint8_t>& bits, size_t max_chars) {
  std::string out;
  const size_t n_bytes = std::min(bits.size() / 8, max_chars);
  for (size_t b = 0; b < n_bytes; b++) {
    unsigned char ch = 0;
    for (int k = 0; k < 8; k++) {
      ch = static_cast<unsigned char>((ch << 1) | (bits[b * 8 + k] & 1));
    }
    out.push_back((ch >= 32 && ch <= 126) ? static_cast<char>(ch) : '.');
  }
  return out;
}

// ==================== ГРАФИКИ ====================

void plot_constellation(const char* id, const std::vector<float>& x,
                        const std::vector<float>& y, float marker_sz,
                        const ImVec4& color, bool lock_unit,
                        ImPlotCond cond = ImPlotCond_Once) {
  if (ImPlot::BeginPlot(id, ImVec2(-1, -1),
                        ImPlotFlags_Equal | ImPlotFlags_NoTitle)) {
    ImPlot::SetupAxes("I", "Q", ImPlotAxisFlags_None, ImPlotAxisFlags_None);
    const double lim = lock_unit ? 1.6 : 18000.0;
    ImPlot::SetupAxisLimits(ImAxis_X1, -lim, lim, cond);
    ImPlot::SetupAxisLimits(ImAxis_Y1, -lim, lim, cond);
    if (!x.empty()) {
      ImPlot::PlotScatter("I/Q", x.data(), y.data(), static_cast<int>(x.size()),
                          marker_spec(ImPlotMarker_Circle, marker_sz, color));
    }
    ImPlot::EndPlot();
  }
}

void plot_spectrum(const char* id, const Spectrum& s,
                   const std::vector<float>* avg_db,
                   const std::vector<float>* peak_db, bool show_fill,
                   bool auto_y, float y_min, float y_max, bool show_peak_tag,
                   const Palette& pal, ImPlotCond cond = ImPlotCond_Once) {
  if (ImPlot::BeginPlot(id, ImVec2(-1, -1), ImPlotFlags_NoTitle)) {
    ImPlot::SetupAxes("f, МГц", "дБFS", ImPlotAxisFlags_None,
                      auto_y ? ImPlotAxisFlags_AutoFit : ImPlotAxisFlags_None);
    if (!s.freq_mhz.empty()) {
      ImPlot::SetupAxisLimits(ImAxis_X1, s.freq_mhz.front(), s.freq_mhz.back(),
                              cond);
    }
    if (!auto_y) {
      ImPlot::SetupAxisLimits(ImAxis_Y1, y_min, y_max, cond);
    }
    ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_Horizontal);

    if (!s.db.empty()) {
      const int n = static_cast<int>(s.db.size());
      if (show_fill) {
        ImPlot::PlotShaded("##fill", s.freq_mhz.data(), s.db.data(), n, -140.0,
                           fill_spec(pal.ch1, 0.14f));
      }
      ImPlot::PlotLine("Текущий", s.freq_mhz.data(), s.db.data(), n,
                       line_spec(pal.ch1, 1.4f));

      if (avg_db && avg_db->size() == s.db.size()) {
        ImPlot::PlotLine("Средний", s.freq_mhz.data(), avg_db->data(), n,
                         line_spec(pal.avg, 1.5f));
      }
      if (peak_db && peak_db->size() == s.db.size()) {
        ImPlot::PlotLine("Peak", s.freq_mhz.data(), peak_db->data(), n,
                         line_spec(pal.peak, 1.1f));
      }
      if (show_peak_tag) {
        ImPlot::PlotScatter("##pk", &s.peak_freq_mhz, &s.peak_db, 1,
                            marker_spec(ImPlotMarker_Diamond, 4.5f, pal.alert));
        ImPlot::Annotation(s.peak_freq_mhz, s.peak_db, pal.alert,
                           ImVec2(8, -10), true, "%.3f МГц | %.1f дБ",
                           s.peak_freq_mhz, s.peak_db);
      }
    }
    ImPlot::EndPlot();
  }
}

void plot_scope(const char* id, const std::vector<float>& si,
                const std::vector<float>& sq, double fs, int max_samples,
                bool show_env, bool trigger, const Palette& pal,
                ImPlotCond cond = ImPlotCond_Once) {
  if (ImPlot::BeginPlot(id, ImVec2(-1, -1), ImPlotFlags_NoTitle)) {
    ImPlot::SetupAxes("t, мкс", "амплитуда", ImPlotAxisFlags_None,
                      ImPlotAxisFlags_None);
    ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, (max_samples * 1e6) / fs, cond);
    ImPlot::SetupAxisLimits(ImAxis_Y1, -20000.0, 20000.0, cond);
    ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_Horizontal);

    if (!si.empty()) {
      size_t start = 0;
      if (trigger && si.size() > 8) {
        const size_t search = std::min(si.size() - 1, si.size() / 2);
        for (size_t k = 1; k < search; k++) {
          if (si[k - 1] <= 0.0f && si[k] > 0.0f) {
            start = k;
            break;
          }
        }
      }
      const size_t count =
          std::min(si.size() - start, static_cast<size_t>(max_samples));
      const double dt = 1e6 / fs;

      ImPlot::PlotLine("I", si.data() + start, static_cast<int>(count), dt, 0.0,
                       line_spec(pal.ch1, 1.4f));
      ImPlot::PlotLine("Q", sq.data() + start, static_cast<int>(count), dt, 0.0,
                       line_spec(pal.ch2, 1.4f));
      if (show_env) {
        static std::vector<float> env;
        env.resize(count);
        for (size_t k = 0; k < count; k++) {
          env[k] = std::hypot(si[start + k], sq[start + k]);
        }
        ImPlot::PlotLine("|s|", env.data(), static_cast<int>(count), dt, 0.0,
                         line_spec(pal.ch3, 1.2f));
      }
    }
    ImPlot::EndPlot();
  }
}

void plot_waterfall(const char* id, const Waterfall& wf, float min_db,
                    float max_db, ImPlotColormap cmap) {
  ImPlot::PushColormap(cmap);
  const float avail_w = ImGui::GetContentRegionAvail().x;
  const float scale_w = 58.0f;
  if (ImPlot::BeginPlot(id, ImVec2(std::max(100.0f, avail_w - scale_w), -1),
                        ImPlotFlags_NoLegend | ImPlotFlags_NoTitle)) {
    ImPlot::SetupAxes("f, МГц", "кадры", ImPlotAxisFlags_None,
                      ImPlotAxisFlags_None);
    ImPlot::SetupAxisLimits(ImAxis_X1, wf.f_min, wf.f_max, ImPlotCond_Always);
    ImPlot::SetupAxisLimits(ImAxis_Y1, 0, kWfRows, ImPlotCond_Always);
    ImPlot::PlotHeatmap("##wf", wf.grid.data(), kWfRows, kWfCols, min_db,
                        max_db, nullptr, ImPlotPoint(wf.f_min, 0),
                        ImPlotPoint(wf.f_max, kWfRows));
    ImPlot::EndPlot();
  }
  ImGui::SameLine();
  ImPlot::ColormapScale("##wf_scale", min_db, max_db, ImVec2(scale_w - 6, -1),
                        "%.0f");
  ImPlot::PopColormap();
}

void plot_eye(const char* id, const std::vector<float>& data, size_t sps,
              size_t offset, const ImVec4& col) {
  if (ImPlot::BeginPlot(id, ImVec2(-1, -1),
                        ImPlotFlags_NoLegend | ImPlotFlags_NoTitle)) {
    ImPlot::SetupAxes("отсчёт (2T)", "амплитуда", ImPlotAxisFlags_AutoFit,
                      ImPlotAxisFlags_AutoFit);
    const size_t span = 2 * std::max<size_t>(sps, 2) + 1;
    if (data.size() >= span + offset) {
      static std::vector<float> x_axis;
      x_axis.resize(span);
      for (size_t k = 0; k < span; k++) x_axis[k] = static_cast<float>(k);

      ImVec4 tr = col;
      tr.w = 0.35f;
      const ImPlotSpec spec = line_spec(tr, 1.2f);
      int traces = 0;
      for (size_t pos = offset; pos + span <= data.size() && traces < 40;
           pos += sps, traces++) {
        ImPlot::PlotLine("##eye", x_axis.data(), data.data() + pos,
                         static_cast<int>(span), spec);
      }
    }
    ImPlot::EndPlot();
  }
}

void apply_preset(std::array<bool, kPlotCount>& vis, int preset) {
  vis.fill(false);
  switch (preset) {
    case 0:  // Эфир (базовый)
      vis[kPlotRxSpec] = true;
      vis[kPlotWaterfall] = true;
      vis[kPlotRxConst] = true;
      vis[kPlotRxScope] = true;
      break;
    case 1:  // QPSK / Модуляция
      vis[kPlotRxConst] = true;
      vis[kPlotEyeI] = true;
      vis[kPlotEyeQ] = true;
      vis[kPlotInstFreq] = true;
      vis[kPlotTrend] = true;
      vis[kPlotHistAdc] = true;
      break;
    case 2:  // TX vs RX
      vis[kPlotTxConst] = true;
      vis[kPlotRxConst] = true;
      vis[kPlotTxScope] = true;
      vis[kPlotRxScope] = true;
      vis[kPlotTxSpec] = true;
      vis[kPlotRxSpec] = true;
      break;
    case 3:  // Поиск пакета / Корреляция
      vis[kPlotRxScope] = true;
      vis[kPlotXcorrTx] = true;
      vis[kPlotAutocorr] = true;
      vis[kPlotAmpPhase] = true;
      break;
    case 4:  // Спектроанализатор
      vis[kPlotRxSpec] = true;
      vis[kPlotWaterfall] = true;
      break;
    case 5:  // Все графики
      vis.fill(true);
      break;
    default:
      break;
  }
}

}  // namespace

void run_gui(SharedData& sh) {
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
    std::cerr << "SDL_Init failed: " << SDL_GetError() << std::endl;
    return;
  }
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);

  SDL_Window* window = SDL_CreateWindow(
      "PlutoSDR Analyzer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1600,
      960, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
  if (!window) {
    std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << std::endl;
    SDL_Quit();
    return;
  }
  SDL_GLContext gl_context = SDL_GL_CreateContext(window);
  if (!gl_context) {
    std::cerr << "SDL_GL_CreateContext failed: " << SDL_GetError() << std::endl;
    SDL_DestroyWindow(window);
    SDL_Quit();
    return;
  }
  SDL_GL_SetSwapInterval(1);

  glewExperimental = GL_TRUE;
  if (glewInit() != GLEW_OK) {
    std::cerr << "Failed to initialize GLEW" << std::endl;
    SDL_GL_DeleteContext(gl_context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return;
  }

  ImGui::CreateContext();
  ImPlot::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.IniFilename = nullptr;

  const char* font_candidates[] = {
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
      "/usr/share/fonts/TTF/DejaVuSans.ttf"};
  for (const char* path : font_candidates) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
      io.Fonts->AddFontFromFileTTF(path, 15.0f, nullptr,
                                   io.Fonts->GetGlyphRangesCyrillic());
      break;
    }
  }

  ThemeId current_theme = ThemeId::Graphite;
  Palette pal = apply_theme(current_theme);

  ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
  ImGui_ImplOpenGL3_Init("#version 330");

  // --- Состояние окон и графиков ---
  std::array<bool, kPlotCount> plot_vis{};
  for (int i = 0; i < kPlotCount; i++) plot_vis[i] = kPlotMeta[i].default_on;
  int solo_plot = -1;
  int grid_cols_mode = 0;  // 0 = авто, 1..4 = фикс.
  bool show_sidebar = true;
  bool show_bottom = true;

  // --- Данные TX ---
  bool tx_loaded = false;
  size_t sps = 10;
  double fs = 2e6;
  std::vector<uint8_t> tx_bits;
  std::vector<float> sym_i, sym_q, wave_i, wave_q;
  Spectrum tx_spec;

  // --- Данные RX и DSP ---
  uint64_t last_rx_seq = 0;
  std::vector<int16_t> rx_raw;
  std::vector<float> rx_raw_i, rx_raw_q;
  std::vector<float> rx_i, rx_q;
  std::vector<float> rx_amp, rx_phase, inst_freq_khz;
  std::vector<float> autocorr, xcorr_tx;
  size_t xcorr_peak_idx = 0;
  float xcorr_peak_val = 0.0f;

  std::deque<std::vector<float>> pers_x, pers_y;
  std::vector<float> con_x, con_y;
  std::vector<uint8_t> rx_demod_bits;
  Spectrum rx_spec;
  std::vector<float> avg_db, peak_db;
  Waterfall waterfall;
  RxMetrics metrics;

  // История мощности и EVM (последние 200 кадров)
  constexpr size_t kHistMax = 200;
  std::vector<float> hist_pwr, hist_evm;

  // --- Параметры управления ---
  bool paused = false;
  bool step_once = false;

  float ui_rx_freq_mhz = static_cast<float>(sh.rx_freq_hz.load() / 1e6);
  float ui_tx_freq_mhz = static_cast<float>(sh.tx_freq_hz.load() / 1e6);
  float ui_rx_gain = static_cast<float>(sh.rx_gain_db.load());
  float ui_tx_gain = static_cast<float>(sh.tx_gain_db.load());
  bool ui_tx_enabled = sh.tx_enabled.load();
  bool hw_synced = false;

  bool remove_dc = true;
  bool normalize_iq = false;
  bool decimate = true;
  int offset = 0;
  float phase_deg = 0.0f;
  float cfo_hz = 0.0f;
  int persistence = 3;
  float marker_size = 2.8f;

  int fft_idx = 2;
  const int fft_sizes[] = {256, 512, 1024, 2048, 4096};
  const char* fft_labels[] = {"256", "512", "1024", "2048", "4096"};
  int win_idx = 0;
  const char* win_labels[] = {"Hann", "Hamming", "Blackman", "Rect"};
  bool spec_fill = true;
  bool spec_show_avg = true;
  bool spec_show_peak = true;
  bool spec_peak_tag = true;
  float ema_alpha = 0.25f;
  bool spec_auto_y = false;
  float spec_ymin = -105.0f;
  float spec_ymax = -5.0f;

  int cmap_idx = 1;
  const ImPlotColormap cmaps[] = {ImPlotColormap_Viridis, ImPlotColormap_Plasma,
                                  ImPlotColormap_Hot, ImPlotColormap_Greys,
                                  ImPlotColormap_Jet};
  const char* cmap_labels[] = {"Viridis", "Plasma", "Hot", "Greys", "Jet"};
  float wf_min_db = -95.0f;
  float wf_max_db = -20.0f;

  int scope_samples = 400;
  bool scope_env = false;
  bool scope_trigger = true;

  std::string export_status;

  auto reset_accum = [&] {
    peak_db.clear();
    avg_db.clear();
    waterfall.clear();
    pers_x.clear();
    pers_y.clear();
    hist_pwr.clear();
    hist_evm.clear();
  };

  auto export_csv = [&] {
    std::ofstream f("rx_snapshot.csv");
    if (f) {
      f << "index,I,Q\n";
      for (size_t k = 0; k < rx_raw_i.size(); k++) {
        f << k << "," << rx_raw_i[k] << "," << rx_raw_q[k] << "\n";
      }
      export_status =
          "rx_snapshot.csv (" + std::to_string(rx_raw_i.size()) + " отсч.)";
      sh.push_log("Экспорт: " + export_status);
    } else {
      export_status = "Ошибка записи CSV";
    }
  };

  auto rate_t0 = std::chrono::steady_clock::now();
  size_t rate_buf0 = 0;
  double buf_rate = 0.0;

  bool running = true;
  while (running && !sh.stop) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      ImGui_ImplSDL2_ProcessEvent(&event);
      if (event.type == SDL_QUIT) running = false;
      if (event.type == SDL_KEYDOWN && !io.WantTextInput) {
        if (event.key.keysym.sym == SDLK_SPACE) paused = !paused;
        if (event.key.keysym.sym == SDLK_r) reset_accum();
        if (event.key.keysym.sym == SDLK_ESCAPE && solo_plot >= 0) {
          solo_plot = -1;
        }
      }
    }

    const auto now = std::chrono::steady_clock::now();
    const double dt_rate = std::chrono::duration<double>(now - rate_t0).count();
    if (dt_rate >= 0.5) {
      const size_t cur_buf = sh.buffers.load();
      buf_rate = static_cast<double>(cur_buf - rate_buf0) / dt_rate;
      rate_buf0 = cur_buf;
      rate_t0 = now;
    }

    if (!hw_synced && (sh.sdr_ok.load() || sh.sdr_tx_ok.load())) {
      ui_rx_freq_mhz = static_cast<float>(sh.rx_freq_hz.load() / 1e6);
      ui_tx_freq_mhz = static_cast<float>(sh.tx_freq_hz.load() / 1e6);
      hw_synced = true;
    }

    if (!tx_loaded) {
      std::lock_guard<std::mutex> lk(sh.mtx);
      if (sh.tx_ready) {
        tx_bits = sh.tx_bits;
        split_iq(sh.tx_sym, sym_i, sym_q);
        split_iq(sh.tx_wave, wave_i, wave_q);
        sps = std::max<size_t>(sh.sps, 1);
        fs = sh.sample_rate;
        compute_spectrum(wave_i, wave_q, fs, 1024, WinType::Hann, tx_spec);
        tx_loaded = true;
      }
    }

    const uint64_t seq = sh.rx_seq.load(std::memory_order_relaxed);
    const bool new_rx = (!paused || step_once) && (seq != last_rx_seq);
    if (new_rx) {
      step_once = false;
      last_rx_seq = seq;
      {
        std::lock_guard<std::mutex> lk(sh.mtx);
        rx_raw = sh.rx;
      }
      split_iq(rx_raw, rx_raw_i, rx_raw_q);
    }

    const size_t n_rx = rx_raw_i.size();
    rx_i.resize(n_rx);
    rx_q.resize(n_rx);

    float mean_i = 0.0f, mean_q = 0.0f;
    if (remove_dc && n_rx > 0) {
      double si = 0.0, sq = 0.0;
      for (size_t k = 0; k < n_rx; k++) {
        si += rx_raw_i[k];
        sq += rx_raw_q[k];
      }
      mean_i = static_cast<float>(si / n_rx);
      mean_q = static_cast<float>(sq / n_rx);
    }

    const float phi0 = phase_deg * kPi / 180.0f;
    const float dphi = static_cast<float>(2.0 * kPi * cfo_hz / fs);
    double p_sum = 0.0;
    for (size_t k = 0; k < n_rx; k++) {
      const float i0 = rx_raw_i[k] - mean_i;
      const float q0 = rx_raw_q[k] - mean_q;
      const float ang = phi0 + dphi * static_cast<float>(k);
      const float cs = std::cos(ang);
      const float sn = std::sin(ang);
      const float ri = i0 * cs - q0 * sn;
      const float rq = i0 * sn + q0 * cs;
      rx_i[k] = ri;
      rx_q[k] = rq;
      p_sum += static_cast<double>(ri) * ri + static_cast<double>(rq) * rq;
    }

    if (normalize_iq && n_rx > 0) {
      const float rms = std::sqrt(static_cast<float>(p_sum / n_rx));
      if (rms > 1e-4f) {
        const float inv = 1.0f / rms;
        for (size_t k = 0; k < n_rx; k++) {
          rx_i[k] *= inv;
          rx_q[k] *= inv;
        }
      }
    }

    auto need = [&](PlotId id) {
      return (solo_plot == id) || (solo_plot < 0 && plot_vis[id]);
    };

    // Ленивые вычисления по активным графикам
    if (need(kPlotAmpPhase)) {
      rx_amp.resize(n_rx);
      rx_phase.resize(n_rx);
      for (size_t k = 0; k < n_rx; k++) {
        rx_amp[k] = std::hypot(rx_i[k], rx_q[k]);
        rx_phase[k] = std::atan2(rx_q[k], rx_i[k]) * (180.0f / kPi);
      }
    }

    if (need(kPlotInstFreq) && n_rx > 1) {
      inst_freq_khz.resize(n_rx - 1);
      const float scale = static_cast<float>(fs / (2.0 * kPi * 1e3));
      for (size_t k = 1; k < n_rx; k++) {
        const float re = rx_i[k] * rx_i[k - 1] + rx_q[k] * rx_q[k - 1];
        const float im = rx_q[k] * rx_i[k - 1] - rx_i[k] * rx_q[k - 1];
        inst_freq_khz[k - 1] = std::atan2(im, re) * scale;
      }
    }

    if (n_rx >= 16 &&
        (need(kPlotRxSpec) || need(kPlotWaterfall) || show_bottom)) {
      const size_t fft_n = static_cast<size_t>(fft_sizes[fft_idx]);
      compute_spectrum(rx_i, rx_q, fs, fft_n, static_cast<WinType>(win_idx),
                       rx_spec);
      if (new_rx) {
        if (avg_db.size() != rx_spec.db.size()) {
          avg_db = rx_spec.db;
          peak_db = rx_spec.db;
        } else {
          for (size_t k = 0; k < rx_spec.db.size(); k++) {
            avg_db[k] =
                ema_alpha * rx_spec.db[k] + (1.0f - ema_alpha) * avg_db[k];
            if (rx_spec.db[k] > peak_db[k]) peak_db[k] = rx_spec.db[k];
          }
        }
        waterfall.push(rx_spec);
      }
    }

    if (need(kPlotAutocorr) && (new_rx || autocorr.empty())) {
      compute_autocorr(rx_i, rx_q, autocorr, 128);
    }

    if (need(kPlotXcorrTx) && (new_rx || xcorr_tx.empty())) {
      compute_xcorr_tx(rx_i, rx_q, wave_i, wave_q, xcorr_tx, xcorr_peak_idx,
                       xcorr_peak_val);
    }

    const int max_off = static_cast<int>(sps) - 1;
    offset = std::clamp(offset, 0, max_off);
    const size_t step = decimate ? sps : 1;
    const size_t start = decimate ? static_cast<size_t>(offset) : 0;

    std::vector<float> frame_x, frame_y;
    rx_demod_bits.clear();
    for (size_t k = start; k < n_rx; k += step) {
      frame_x.push_back(rx_i[k]);
      frame_y.push_back(rx_q[k]);
      if (rx_demod_bits.size() < 256) {
        rx_demod_bits.push_back(rx_i[k] < 0.0f ? 1 : 0);
        rx_demod_bits.push_back(rx_q[k] < 0.0f ? 1 : 0);
      }
    }

    if (new_rx || pers_x.empty()) {
      pers_x.push_back(frame_x);
      pers_y.push_back(frame_y);
    } else {
      pers_x.back() = frame_x;
      pers_y.back() = frame_y;
    }
    while (static_cast<int>(pers_x.size()) > persistence) {
      pers_x.pop_front();
      pers_y.pop_front();
    }
    con_x.clear();
    con_y.clear();
    for (size_t b = 0; b < pers_x.size(); b++) {
      con_x.insert(con_x.end(), pers_x[b].begin(), pers_x[b].end());
      con_y.insert(con_y.end(), pers_y[b].begin(), pers_y[b].end());
    }

    compute_metrics(rx_raw_i, rx_raw_q, frame_x, frame_y, metrics);
    if (new_rx) {
      hist_pwr.push_back(metrics.power_dbfs);
      hist_evm.push_back(metrics.evm_pct);
      if (hist_pwr.size() > kHistMax) hist_pwr.erase(hist_pwr.begin());
      if (hist_evm.size() > kHistMax) hist_evm.erase(hist_evm.begin());
    }

    // ==================== UI ====================
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("SDR_Workstation", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_MenuBar);

    // --- Верхнее меню ---
    if (ImGui::BeginMenuBar()) {
      if (ImGui::BeginMenu("Файл")) {
        if (ImGui::MenuItem("Экспорт RX буфера в CSV")) export_csv();
        if (ImGui::MenuItem("Сбросить накопления", "R")) reset_accum();
        ImGui::Separator();
        if (ImGui::MenuItem("Выход")) running = false;
        ImGui::EndMenu();
      }
      if (ImGui::BeginMenu("Графики")) {
        if (ImGui::BeginMenu("Пресеты")) {
          if (ImGui::MenuItem("Эфир (базовый)")) {
            solo_plot = -1;
            apply_preset(plot_vis, 0);
          }
          if (ImGui::MenuItem("QPSK / Модуляция")) {
            solo_plot = -1;
            apply_preset(plot_vis, 1);
          }
          if (ImGui::MenuItem("TX vs RX")) {
            solo_plot = -1;
            apply_preset(plot_vis, 2);
          }
          if (ImGui::MenuItem("Поиск пакета / Корреляция")) {
            solo_plot = -1;
            apply_preset(plot_vis, 3);
          }
          if (ImGui::MenuItem("Только Спектр + Waterfall")) {
            solo_plot = -1;
            apply_preset(plot_vis, 4);
          }
          if (ImGui::MenuItem("Включить все")) {
            solo_plot = -1;
            apply_preset(plot_vis, 5);
          }
          if (ImGui::MenuItem("Выключить все")) {
            solo_plot = -1;
            plot_vis.fill(false);
          }
          ImGui::EndMenu();
        }
        ImGui::Separator();
        for (int i = 0; i < kPlotCount; i++) {
          ImGui::MenuItem(kPlotMeta[i].name, nullptr, &plot_vis[i]);
        }
        ImGui::EndMenu();
      }
      if (ImGui::BeginMenu("Вид")) {
        ImGui::MenuItem("Боковая панель", nullptr, &show_sidebar);
        ImGui::MenuItem("Нижняя панель (лог / биты)", nullptr, &show_bottom);
        ImGui::Separator();
        if (ImGui::BeginMenu("Тема оформления")) {
          if (ImGui::MenuItem("Графит (осциллограф)", nullptr,
                              current_theme == ThemeId::Graphite)) {
            current_theme = ThemeId::Graphite;
            pal = apply_theme(current_theme);
          }
          if (ImGui::MenuItem("Светлая (лабораторная)", nullptr,
                              current_theme == ThemeId::LabLight)) {
            current_theme = ThemeId::LabLight;
            pal = apply_theme(current_theme);
          }
          if (ImGui::MenuItem("Фосфор (CRT)", nullptr,
                              current_theme == ThemeId::Phosphor)) {
            current_theme = ThemeId::Phosphor;
            pal = apply_theme(current_theme);
          }
          ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Колонки сетки")) {
          const char* col_opts[] = {"Авто", "1", "2", "3", "4"};
          for (int k = 0; k < 5; k++) {
            if (ImGui::MenuItem(col_opts[k], nullptr, grid_cols_mode == k)) {
              grid_cols_mode = k;
            }
          }
          ImGui::EndMenu();
        }
        ImGui::EndMenu();
      }
      ImGui::EndMenuBar();
    }

    // --- Компактная инструментальная строка ---
    {
      const bool online = sh.sdr_ok.load();
      ImGui::TextColored(online ? pal.ok : pal.alert, "%s",
                         online ? "[ONLINE]" : "[OFFLINE]");
      ImGui::SameLine();
      if (ImGui::Button(paused ? "Продолжить" : "Пауза")) paused = !paused;
      ImGui::SameLine();
      if (ImGui::Button("Шаг")) {
        paused = true;
        step_once = true;
      }
      ImGui::SameLine();
      if (ImGui::Button("Сброс")) reset_accum();

      ImGui::SameLine();
      ImGui::TextColored(pal.muted, "|");
      ImGui::SameLine();
      ImGui::TextUnformatted("Сетка:");
      ImGui::SameLine();
      const char* col_short[] = {"Авто", "1", "2", "3"};
      for (int k = 0; k < 4; k++) {
        if (k > 0) ImGui::SameLine(0, 2);
        const bool sel = (grid_cols_mode == k);
        if (sel)
          ImGui::PushStyleColor(
              ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_ButtonActive]);
        if (ImGui::SmallButton(col_short[k])) grid_cols_mode = k;
        if (sel) ImGui::PopStyleColor();
      }

      if (solo_plot >= 0) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Вернуть сетку (Esc)")) solo_plot = -1;
      }

      ImGui::SameLine();
      ImGui::TextColored(pal.muted, "|");
      ImGui::SameLine();
      ImGui::Text(
          "RX %.2f / TX %.2f МГц  |  Fs %.2f Msps  |  %.1f дБFS  |  EVM %.1f%% "
          "(SNR %.1f дБ)  |  %.0f buf/s",
          sh.rx_freq_hz.load() / 1e6, sh.tx_freq_hz.load() / 1e6, fs / 1e6,
          metrics.power_dbfs, metrics.evm_pct, metrics.est_snr_db, buf_rate);
      if (metrics.clipping) {
        ImGui::SameLine();
        ImGui::TextColored(pal.alert, "CLIPPING");
      }
    }
    ImGui::Separator();

    // --- Левый инспектор ---
    if (show_sidebar) {
      ImGui::BeginChild("##inspector", ImVec2(280, 0), true);
      if (ImGui::BeginTabBar("##side_tabs")) {
        // Вкладка 1: Включение/выключение графиков
        if (ImGui::BeginTabItem("Графики")) {
          ImGui::TextColored(pal.muted, "Пресеты:");
          if (ImGui::SmallButton("Эфир")) {
            solo_plot = -1;
            apply_preset(plot_vis, 0);
          }
          ImGui::SameLine();
          if (ImGui::SmallButton("QPSK")) {
            solo_plot = -1;
            apply_preset(plot_vis, 1);
          }
          ImGui::SameLine();
          if (ImGui::SmallButton("TX/RX")) {
            solo_plot = -1;
            apply_preset(plot_vis, 2);
          }
          ImGui::SameLine();
          if (ImGui::SmallButton("Корр.")) {
            solo_plot = -1;
            apply_preset(plot_vis, 3);
          }
          if (ImGui::SmallButton("Спектр+WF")) {
            solo_plot = -1;
            apply_preset(plot_vis, 4);
          }
          ImGui::SameLine();
          if (ImGui::SmallButton("Все")) {
            solo_plot = -1;
            apply_preset(plot_vis, 5);
          }
          ImGui::SameLine();
          if (ImGui::SmallButton("Скрыть")) {
            solo_plot = -1;
            plot_vis.fill(false);
          }
          ImGui::Separator();

          const char* last_cat = "";
          for (int i = 0; i < kPlotCount; i++) {
            if (strcmp(last_cat, kPlotMeta[i].category) != 0) {
              if (i > 0) ImGui::Spacing();
              ImGui::TextColored(pal.muted, "%s", kPlotMeta[i].category);
              last_cat = kPlotMeta[i].category;
            }
            if (ImGui::Checkbox(kPlotMeta[i].name, &plot_vis[i])) {
              if (solo_plot == i && !plot_vis[i]) solo_plot = -1;
            }
          }
          ImGui::EndTabItem();
        }

        // Вкладка 2: Железо + DSP
        if (ImGui::BeginTabItem("SDR / DSP")) {
          ImGui::TextColored(pal.muted, "PlutoSDR");
          if (ImGui::Checkbox("Передача TX", &ui_tx_enabled)) {
            sh.tx_enabled.store(ui_tx_enabled);
          }
          if (ImGui::SliderFloat("RX Gain", &ui_rx_gain, 0.0f, 73.0f,
                                 "%.1f дБ")) {
            sh.rx_gain_db.store(ui_rx_gain);
            sh.rx_hw_dirty.store(true);
          }
          if (ImGui::SliderFloat("TX Gain", &ui_tx_gain, 0.0f, 89.0f,
                                 "%.1f дБ")) {
            sh.tx_gain_db.store(ui_tx_gain);
            sh.tx_hw_dirty.store(true);
          }
          ImGui::SetNextItemWidth(135);
          ImGui::InputFloat("RX МГц", &ui_rx_freq_mhz, 1.0f, 10.0f, "%.3f");
          ImGui::SameLine();
          if (ImGui::Button("OK##rxf")) {
            sh.rx_freq_hz.store(static_cast<double>(ui_rx_freq_mhz) * 1e6);
            sh.rx_hw_dirty.store(true);
          }
          ImGui::SetNextItemWidth(135);
          ImGui::InputFloat("TX МГц", &ui_tx_freq_mhz, 1.0f, 10.0f, "%.3f");
          ImGui::SameLine();
          if (ImGui::Button("OK##txf")) {
            sh.tx_freq_hz.store(static_cast<double>(ui_tx_freq_mhz) * 1e6);
            sh.tx_hw_dirty.store(true);
          }

          ImGui::Separator();
          ImGui::TextColored(pal.muted, "Обработка приёма");
          ImGui::Checkbox("Убрать DC", &remove_dc);
          ImGui::Checkbox("Нормировка RMS", &normalize_iq);
          ImGui::Checkbox("Децимация SPS", &decimate);
          ImGui::SliderInt("Offset", &offset, 0, max_off);
          ImGui::SliderFloat("Фаза", &phase_deg, -180.0f, 180.0f, "%.1f°");
          ImGui::SliderFloat("CFO", &cfo_hz, -5000.0f, 5000.0f, "%.0f Гц");
          if (ImGui::Button("Сброс фазы/CFO")) {
            phase_deg = 0.0f;
            cfo_hz = 0.0f;
          }
          ImGui::SliderInt("Накопление I/Q", &persistence, 1, 15);
          ImGui::SliderFloat("Точки I/Q", &marker_size, 1.5f, 6.0f, "%.1f");
          ImGui::EndTabItem();
        }

        // Вкладка 3: Параметры анализаторов
        if (ImGui::BeginTabItem("Оси / FFT")) {
          ImGui::TextColored(pal.muted, "Спектр");
          if (ImGui::Combo("FFT", &fft_idx, fft_labels, 5)) {
            avg_db.clear();
            peak_db.clear();
          }
          ImGui::Combo("Окно", &win_idx, win_labels, 4);
          ImGui::Checkbox("Заливка", &spec_fill);
          ImGui::Checkbox("Среднее EMA", &spec_show_avg);
          if (spec_show_avg) {
            ImGui::SliderFloat("Alpha", &ema_alpha, 0.05f, 1.0f, "%.2f");
          }
          ImGui::Checkbox("Peak Hold", &spec_show_peak);
          ImGui::Checkbox("Маркер пика", &spec_peak_tag);
          ImGui::Checkbox("Авто Y", &spec_auto_y);
          if (!spec_auto_y) {
            ImGui::DragFloatRange2("Y (дБ)", &spec_ymin, &spec_ymax, 1.0f,
                                   -140.0f, 10.0f, "%.0f", "%.0f");
          }

          ImGui::Separator();
          ImGui::TextColored(pal.muted, "Waterfall");
          ImGui::Combo("Палитра", &cmap_idx, cmap_labels, 5);
          ImGui::DragFloatRange2("WF (дБ)", &wf_min_db, &wf_max_db, 1.0f,
                                 -140.0f, 10.0f, "%.0f", "%.0f");

          ImGui::Separator();
          ImGui::TextColored(pal.muted, "Осциллограф");
          ImGui::SliderInt("Отсчётов", &scope_samples, 64, 1920);
          ImGui::Checkbox("Огибающая |s|", &scope_env);
          ImGui::Checkbox("Триггер I", &scope_trigger);

          ImGui::Separator();
          if (ImGui::Button("Экспорт RX в CSV", ImVec2(-1, 0))) export_csv();
          if (!export_status.empty()) {
            ImGui::TextWrapped("%s", export_status.c_str());
          }
          ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
      }
      ImGui::EndChild();
      ImGui::SameLine();
    }

    // --- Правая рабочая область (Сетка графиков + нижняя панель) ---
    ImGui::BeginChild("##workspace", ImVec2(0, 0), false);
    const float bottom_h = show_bottom ? 155.0f : 0.0f;
    const float plots_h =
        std::max(180.0f, ImGui::GetContentRegionAvail().y - bottom_h -
                             (show_bottom ? 6.0f : 0.0f));

    // Список активных графиков
    std::vector<PlotId> active;
    if (solo_plot >= 0 && solo_plot < kPlotCount) {
      active.push_back(static_cast<PlotId>(solo_plot));
    } else {
      for (int i = 0; i < kPlotCount; i++) {
        if (plot_vis[i]) active.push_back(static_cast<PlotId>(i));
      }
    }

    // Рендер отдельного графика по его ID
    auto render_plot_body = [&](PlotId id) {
      switch (id) {
        case kPlotRxSpec:
          plot_spectrum("##p_rxspec", rx_spec,
                        spec_show_avg ? &avg_db : nullptr,
                        spec_show_peak ? &peak_db : nullptr, spec_fill,
                        spec_auto_y, spec_ymin, spec_ymax, spec_peak_tag, pal);
          break;
        case kPlotWaterfall:
          plot_waterfall("##p_wf", waterfall, wf_min_db, wf_max_db,
                         cmaps[cmap_idx]);
          break;
        case kPlotRxConst:
          plot_constellation("##p_rxcon", con_x, con_y, marker_size, pal.ch1,
                             normalize_iq);
          break;
        case kPlotRxScope:
          plot_scope("##p_rxscope", rx_i, rx_q, fs, scope_samples, scope_env,
                     scope_trigger, pal);
          break;
        case kPlotEyeI:
          plot_eye("##p_eyei", rx_i, sps, static_cast<size_t>(offset), pal.ch1);
          break;
        case kPlotEyeQ:
          plot_eye("##p_eyeq", rx_q, sps, static_cast<size_t>(offset), pal.ch2);
          break;
        case kPlotAmpPhase:
          if (ImPlot::BeginPlot("##p_ap", ImVec2(-1, -1),
                                ImPlotFlags_NoTitle)) {
            ImPlot::SetupAxes("отсчёт", "значение", ImPlotAxisFlags_AutoFit,
                              ImPlotAxisFlags_AutoFit);
            ImPlot::SetupLegend(ImPlotLocation_NorthEast,
                                ImPlotLegendFlags_Horizontal);
            if (!rx_amp.empty()) {
              const int cnt = static_cast<int>(
                  std::min<size_t>(rx_amp.size(), scope_samples));
              ImPlot::PlotLine("|s(t)|", rx_amp.data(), cnt, 1.0, 0.0,
                               line_spec(pal.ch3, 1.4f));
              ImPlot::PlotLine("Фаза (°)", rx_phase.data(), cnt, 1.0, 0.0,
                               line_spec(pal.ch2, 1.1f));
            }
            ImPlot::EndPlot();
          }
          break;
        case kPlotInstFreq:
          if (ImPlot::BeginPlot("##p_ifreq", ImVec2(-1, -1),
                                ImPlotFlags_NoTitle)) {
            ImPlot::SetupAxes("отсчёт", "кГц", ImPlotAxisFlags_AutoFit,
                              ImPlotAxisFlags_AutoFit);
            if (!inst_freq_khz.empty()) {
              const int cnt = static_cast<int>(
                  std::min<size_t>(inst_freq_khz.size(), scope_samples));
              ImPlot::PlotLine("dPhi/dt", inst_freq_khz.data(), cnt, 1.0, 0.0,
                               line_spec(pal.ch1, 1.3f));
            }
            ImPlot::EndPlot();
          }
          break;
        case kPlotHistAdc:
          if (ImPlot::BeginPlot("##p_hist", ImVec2(-1, -1),
                                ImPlotFlags_NoTitle)) {
            ImPlot::SetupAxes("уровень АЦП", "отсчёты", ImPlotAxisFlags_AutoFit,
                              ImPlotAxisFlags_AutoFit);
            ImPlot::SetupLegend(ImPlotLocation_NorthEast,
                                ImPlotLegendFlags_Horizontal);
            if (!rx_raw_i.empty()) {
              ImPlot::PlotHistogram("I", rx_raw_i.data(),
                                    static_cast<int>(rx_raw_i.size()), 48, 1.0,
                                    ImPlotRange(), fill_spec(pal.ch1, 0.50f));
              ImPlot::PlotHistogram("Q", rx_raw_q.data(),
                                    static_cast<int>(rx_raw_q.size()), 48, 1.0,
                                    ImPlotRange(), fill_spec(pal.ch2, 0.45f));
            }
            ImPlot::EndPlot();
          }
          break;
        case kPlotAutocorr:
          if (ImPlot::BeginPlot("##p_ac", ImVec2(-1, -1),
                                ImPlotFlags_NoTitle)) {
            ImPlot::SetupAxes("лаг (отсчёты)", "|R(t)| / R(0)",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_None);
            ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, 1.05, ImPlotCond_Always);
            if (!autocorr.empty()) {
              ImPlot::PlotLine("|R|", autocorr.data(),
                               static_cast<int>(autocorr.size()), 1.0, 0.0,
                               line_spec(pal.ch2, 1.4f));
            }
            ImPlot::EndPlot();
          }
          break;
        case kPlotXcorrTx:
          if (ImPlot::BeginPlot("##p_xc", ImVec2(-1, -1),
                                ImPlotFlags_NoTitle)) {
            ImPlot::SetupAxes("смещение в буфере", "норм. корреляция",
                              ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
            if (!xcorr_tx.empty()) {
              ImPlot::PlotLine("|RX*TX|", xcorr_tx.data(),
                               static_cast<int>(xcorr_tx.size()), 1.0, 0.0,
                               line_spec(pal.ch3, 1.4f));
              const float px = static_cast<float>(xcorr_peak_idx);
              ImPlot::PlotScatter(
                  "##xcpk", &px, &xcorr_peak_val, 1,
                  marker_spec(ImPlotMarker_Diamond, 5.0f, pal.alert));
              ImPlot::Annotation(px, xcorr_peak_val, pal.alert, ImVec2(8, -10),
                                 true, "пик @ %zu (%.2f)", xcorr_peak_idx,
                                 xcorr_peak_val);
            }
            ImPlot::EndPlot();
          }
          break;
        case kPlotTrend:
          if (ImPlot::BeginPlot("##p_trend", ImVec2(-1, -1),
                                ImPlotFlags_NoTitle)) {
            ImPlot::SetupAxes("кадр", "дБFS / %", ImPlotAxisFlags_AutoFit,
                              ImPlotAxisFlags_AutoFit);
            ImPlot::SetupLegend(ImPlotLocation_NorthEast,
                                ImPlotLegendFlags_Horizontal);
            if (!hist_pwr.empty()) {
              ImPlot::PlotLine("Мощность (дБFS)", hist_pwr.data(),
                               static_cast<int>(hist_pwr.size()), 1.0, 0.0,
                               line_spec(pal.ch1, 1.4f));
              ImPlot::PlotLine("EVM (%)", hist_evm.data(),
                               static_cast<int>(hist_evm.size()), 1.0, 0.0,
                               line_spec(pal.peak, 1.4f));
            }
            ImPlot::EndPlot();
          }
          break;
        case kPlotTxConst:
          plot_constellation("##p_txcon", sym_i, sym_q, 4.5f, pal.ch3, false);
          break;
        case kPlotTxScope:
          plot_scope("##p_txscope", wave_i, wave_q, fs,
                     static_cast<int>(wave_i.size()), false, false, pal);
          break;
        case kPlotTxSpec:
          plot_spectrum("##p_txspec", tx_spec, nullptr, nullptr, true, true,
                        -120, 0, true, pal);
          break;
        default:
          break;
      }
    };

    // Сетка активных графиков
    ImGui::BeginChild("##plot_area", ImVec2(0, plots_h), false);
    if (active.empty()) {
      ImGui::TextColored(pal.muted,
                         "Нет активных графиков. Включите нужные в панели "
                         "слева или в меню «Графики».");
    } else {
      const int n_act = static_cast<int>(active.size());
      int cols = grid_cols_mode;
      if (cols == 0) {
        if (n_act == 1)
          cols = 1;
        else if (n_act <= 4)
          cols = 2;
        else if (n_act <= 9)
          cols = 3;
        else
          cols = 4;
      }
      cols = std::clamp(cols, 1, n_act);
      const int rows = (n_act + cols - 1) / cols;
      const float avail_y = ImGui::GetContentRegionAvail().y;
      const float cell_h =
          std::max(225.0f, (avail_y - static_cast<float>(rows - 1) * 4.0f) /
                               static_cast<float>(rows));

      if (ImGui::BeginTable("##plot_grid", cols,
                            ImGuiTableFlags_SizingStretchSame |
                                ImGuiTableFlags_NoSavedSettings)) {
        for (int idx = 0; idx < n_act; idx++) {
          ImGui::TableNextColumn();
          const PlotId id = active[idx];

          ImGui::PushID(static_cast<int>(id));
          ImGui::BeginChild("##cell", ImVec2(0, cell_h), true,
                            ImGuiWindowFlags_NoScrollbar |
                                ImGuiWindowFlags_NoScrollWithMouse);

          ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.hdr_bg);
          ImGui::BeginChild("##hdr", ImVec2(0, 24), false,
                            ImGuiWindowFlags_NoScrollbar);
          ImGui::SetCursorPosY(3.0f);
          ImGui::SetCursorPosX(6.0f);
          ImGui::TextUnformatted(kPlotMeta[id].name);

          const float right_x = ImGui::GetWindowWidth() - 68.0f;
          ImGui::SameLine(std::max(120.0f, right_x));
          ImGui::SetCursorPosY(2.0f);
          if (ImGui::SmallButton(solo_plot == id ? "Сетка" : "Max")) {
            solo_plot = (solo_plot == id) ? -1 : static_cast<int>(id);
          }
          ImGui::SameLine(0, 3);
          if (ImGui::SmallButton("x")) {
            plot_vis[id] = false;
            if (solo_plot == id) solo_plot = -1;
          }
          ImGui::EndChild();
          ImGui::PopStyleColor();

          ImGui::BeginChild("##body", ImVec2(0, 0), false,
                            ImGuiWindowFlags_NoScrollbar);
          render_plot_body(id);
          ImGui::EndChild();

          ImGui::EndChild();
          ImGui::PopID();
        }
        ImGui::EndTable();
      }
    }
    ImGui::EndChild();

    // --- Нижняя панель (Телеметрия / Биты / Лог) ---
    if (show_bottom) {
      ImGui::BeginChild("##bottom_drawer", ImVec2(0, 0), true);
      if (ImGui::BeginTabBar("##bot_tabs")) {
        if (ImGui::BeginTabItem("Биты / ASCII")) {
          ImGui::TextColored(pal.ch3, "TX (%zu бит): \"%s\"", tx_bits.size(),
                             bits_to_ascii(tx_bits, 80).c_str());
          ImGui::TextColored(pal.ch1, "RX QPSK (%zu бит): \"%s\"",
                             rx_demod_bits.size(),
                             bits_to_ascii(rx_demod_bits, 80).c_str());
          std::string bit_str;
          const size_t show_b = std::min<size_t>(rx_demod_bits.size(), 128);
          for (size_t k = 0; k < show_b; k++) {
            if (k > 0 && k % 8 == 0) bit_str.push_back(' ');
            bit_str.push_back(rx_demod_bits[k] ? '1' : '0');
          }
          ImGui::TextColored(pal.muted, "RX биты: %s", bit_str.c_str());
          ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Телеметрия")) {
          if (ImGui::BeginTable("##tele_tbl", 4,
                                ImGuiTableFlags_BordersInnerV |
                                    ImGuiTableFlags_RowBg |
                                    ImGuiTableFlags_SizingStretchSame)) {
            auto pair_row = [](const char* k1, const std::string& v1,
                               const char* k2, const std::string& v2) {
              ImGui::TableNextRow();
              ImGui::TableSetColumnIndex(0);
              ImGui::TextUnformatted(k1);
              ImGui::TableSetColumnIndex(1);
              ImGui::TextUnformatted(v1.c_str());
              ImGui::TableSetColumnIndex(2);
              ImGui::TextUnformatted(k2);
              ImGui::TableSetColumnIndex(3);
              ImGui::TextUnformatted(v2.c_str());
            };
            pair_row("Режим / URI",
                     sh.mode + " | " + sh.uri_rx + " " + sh.uri_tx,
                     "RX буферы / отсчётов",
                     std::to_string(sh.buffers.load()) + " / " +
                         std::to_string(rx_raw_i.size()));
            pair_row("TX отпр. / ошибки",
                     std::to_string(sh.tx_sent.load()) + " / " +
                         std::to_string(sh.tx_failed.load()),
                     "TimeDiff (мкс)",
                     std::to_string(sh.last_time_diff_ns.load() / 1000.0));
            pair_row("DC Offset (I / Q)",
                     std::to_string(metrics.dc_i) + " / " +
                         std::to_string(metrics.dc_q),
                     "Peak / PAPR (дБ)",
                     std::to_string(metrics.peak_amp) + " / " +
                         std::to_string(metrics.papr_db));
            pair_row("Пик спектра",
                     std::to_string(rx_spec.peak_freq_mhz) + " МГц (" +
                         std::to_string(rx_spec.peak_db) + " дБFS)",
                     "FPS GUI", std::to_string(static_cast<int>(io.Framerate)));
            ImGui::EndTable();
          }
          ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Лог")) {
          ImGui::BeginChild("##log_list", ImVec2(0, 0), false);
          {
            std::lock_guard<std::mutex> lk(sh.mtx);
            for (const auto& line : sh.logs) {
              ImGui::TextUnformatted(line.c_str());
            }
          }
          if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
            ImGui::SetScrollHereY(1.0f);
          }
          ImGui::EndChild();
          ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
      }
      ImGui::EndChild();
    }

    ImGui::EndChild();
    ImGui::End();

    ImGui::Render();
    int w, h;
    SDL_GL_GetDrawableSize(window, &w, &h);
    glViewport(0, 0, w, h);
    glClearColor(pal.clear.x, pal.clear.y, pal.clear.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(window);
  }

  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL2_Shutdown();
  ImPlot::DestroyContext();
  ImGui::DestroyContext();
  SDL_GL_DeleteContext(gl_context);
  SDL_DestroyWindow(window);
  SDL_Quit();
}
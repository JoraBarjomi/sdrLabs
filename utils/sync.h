#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct SyncResult {
  bool found = false;
  size_t peak_idx = 0;
  double peak_val = 0.0;
  double dc_i = 0.0;
  double dc_q = 0.0;
  double dphi_sym = 0.0;   // сдвиг фазы за 1 символ (рад)
  double phase_rad = 0.0;  // начальная фаза в начале преамбулы (рад)
};

inline SyncResult find_barker(const int16_t* iq, size_t n_samples, size_t sps,
                              double threshold = 0.65) {
  static constexpr int kBarker[13] = {1, 1, 1,  1, 1,  -1, -1,
                                      1, 1, -1, 1, -1, 1};
  // Разности соседних символов Баркера: b[m] * b[m+1] (сумма = 0 -> гасит DC)
  static constexpr int kDiff[12] = {1, 1, 1, 1, -1, 1, -1, 1, -1, -1, -1, -1};

  SyncResult res{};
  const size_t span = 12 * sps;
  if (!iq || n_samples <= span) return res;

  // 1. Убираем постоянную составляющую (DC / LO leakage)
  double sum_i = 0.0, sum_q = 0.0;
  for (size_t k = 0; k < n_samples; k++) {
    sum_i += iq[2 * k];
    sum_q += iq[2 * k + 1];
  }
  res.dc_i = sum_i / static_cast<double>(n_samples);
  res.dc_q = sum_q / static_cast<double>(n_samples);

  // 2. Дифференциальная корреляция (устойчива к CFO)
  double best_re = 0.0, best_im = 0.0;
  for (size_t i = 0; i + span < n_samples; i++) {
    double re = 0.0, im = 0.0, energy = 0.0;
    for (size_t m = 0; m < 12; m++) {
      const size_t i0 = 2 * (i + m * sps);
      const size_t i1 = 2 * (i + (m + 1) * sps);
      const double r0 = iq[i0] - res.dc_i, q0 = iq[i0 + 1] - res.dc_q;
      const double r1 = iq[i1] - res.dc_i, q1 = iq[i1 + 1] - res.dc_q;

      const double d = kDiff[m];
      re += d * (r1 * r0 + q1 * q0);
      im += d * (q1 * r0 - r1 * q0);
      energy += 0.5 * (r0 * r0 + q0 * q0 + r1 * r1 + q1 * q1);
    }
    if (energy < 1000.0) continue;  // отсекаем пустой шум АЦП
    const double corr = std::hypot(re, im) / (energy + 1e-9);
    if (corr > res.peak_val) {
      res.peak_val = corr;
      res.peak_idx = i;
      best_re = re;
      best_im = im;
    }
  }

  if (res.peak_val < threshold) return res;
  res.found = true;

  // 3. Оценка CFO из угла дифференциальной суммы
  res.dphi_sym = std::atan2(best_im, best_re);

  // 4. Оценка стартовой фазы (с учётом поворота эталона b*(1+j) на 45°)
  double ph_re = 0.0, ph_im = 0.0;
  for (size_t m = 0; m < 13; m++) {
    const size_t idx = 2 * (res.peak_idx + m * sps);
    const double si = iq[idx] - res.dc_i;
    const double sq = iq[idx + 1] - res.dc_q;
    const double ang = -static_cast<double>(m) * res.dphi_sym;
    const double cs = std::cos(ang), sn = std::sin(ang);
    const double ri = si * cs - sq * sn;
    const double rq = si * sn + sq * cs;
    const double b = kBarker[m];
    ph_re += b * (ri + rq);
    ph_im += b * (rq - ri);
  }
  res.phase_rad = std::atan2(ph_im, ph_re);
  return res;
}

inline std::string decode_qpsk_ascii(const int16_t* iq, size_t n_samples,
                                     size_t sps, const SyncResult& sync,
                                     size_t payload_bytes) {
  const size_t payload_syms = payload_bytes * 4;
  const size_t total_syms = 13 + payload_syms;
  if (!sync.found || sync.peak_idx + (total_syms - 1) * sps >= n_samples) {
    return "";
  }

  std::vector<uint8_t> bits;
  bits.reserve(payload_bytes * 8);

  double phi = sync.phase_rad + 13.0 * sync.dphi_sym;
  double dphi = sync.dphi_sym;

  for (size_t k = 13; k < total_syms; k++) {
    const size_t idx = 2 * (sync.peak_idx + k * sps);
    const double si = iq[idx] - sync.dc_i;
    const double sq = iq[idx + 1] - sync.dc_q;

    const double cs = std::cos(-phi), sn = std::sin(-phi);
    const double ri = si * cs - sq * sn;
    const double rq = si * sn + sq * cs;

    // Демодуляция QPSK (0 -> +1, 1 -> -1)
    bits.push_back(ri < 0.0 ? 1 : 0);
    bits.push_back(rq < 0.0 ? 1 : 0);

    // Подстройка фазы/CFO по ближайшей точке созвездия (DD-PLL)
    const double dec_i = (ri >= 0.0) ? 1.0 : -1.0;
    const double dec_q = (rq >= 0.0) ? 1.0 : -1.0;
    const double err =
        std::atan2(rq * dec_i - ri * dec_q, ri * dec_i + rq * dec_q);
    dphi += 0.03 * err;
    phi += dphi + 0.25 * err;
  }

  std::string out;
  out.reserve(payload_bytes);
  for (size_t b = 0; b < payload_bytes; b++) {
    uint8_t ch = 0;
    for (int bit = 0; bit < 8; bit++) {
      ch = static_cast<uint8_t>((ch << 1) | bits[b * 8 + bit]);
    }
    out.push_back((ch >= 32 && ch <= 126) ? static_cast<char>(ch) : '.');
  }
  return out;
}